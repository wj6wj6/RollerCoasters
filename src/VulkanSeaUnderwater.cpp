/************************************************************************
     File:        VulkanSeaUnderwater.cpp

     Comment:     Step 8d of the move to Vulkan (docs/adr/0022): what
                  VulkanSea draws with the camera under the water, as
                  OpenGL's PostEffects::drawParticles() and
                  applyUnderwater() draw it (PostEffects.cpp, to compare):

                    1. the specks of sea snow and the bubbles, points
                       added into the scene (depth tested, not written)
                    2. after the sea, the scene copied again (copyScene):
                       the fog reads it, and the shafts its depth
                    3. the shaft map: waterShaftField() at four depths
                       into each of two pictures (SeaPlan::shaftMap)
                    4. the light shafts, marched through the shaft map
                       and the sun's shadow maps, at half size
                    5. their depth-aware blur, across into a second
                       picture, then down from it into the first
                    6. the fog over the scene, red swallowed first, with
                       the shafts added

                  Each of 3 to 6 is a full screen pass: a picture drawn,
                  then a barrier, and the next pass reads it.

*************************************************************************/
#include "VulkanSea.h"

#include "MatrixMath.h"
#include "SeaPlan.h"
#include "shaders/SpirV.h"

using namespace VulkanResources;

//************************************************************************
//
// * The programs and the points, once
//========================================================================
bool VulkanSea::startUnderwater(std::string &error)
{
    // two sets a frame for the shaft map (near and far depths), the blur
    // (across and down; two more for the ambient occlusion's, step 9b) and
    // the particles (the specks and the bubbles; the rain's streaks, 9c)
    if (!makeProgram(m_shaftMap, SeaGlsl::Program::ShaftMap, 2, error) ||
        !makeProgram(m_shafts, SeaGlsl::Program::Shafts, 1, error) ||
        !makeProgram(m_shaftBlur, SeaGlsl::Program::ShaftBlur, 4, error) ||
        !makeProgram(m_fog, SeaGlsl::Program::Underwater, 1, error) ||
        !makeProgram(m_particles, SeaGlsl::Program::Particles, 3, error))
        return false;
    const VkFormat none = VK_FORMAT_UNDEFINED;
    if (!makePipeline(m_shaftMap,
                      quadShape(SpirV::seaQuadVert, sizeof(SpirV::seaQuadVert), SpirV::shaftMapFrag,
                                sizeof(SpirV::shaftMapFrag)),
                      kHdrFormat, none, false, error) ||
        !makePipeline(m_shafts,
                      quadShape(SpirV::seaQuadVert, sizeof(SpirV::seaQuadVert), SpirV::shaftsFrag,
                                sizeof(SpirV::shaftsFrag)),
                      kHdrFormat, none, false, error) ||
        !makePipeline(m_shaftBlur,
                      quadShape(SpirV::seaQuadVert, sizeof(SpirV::seaQuadVert),
                                SpirV::shaftBlurFrag, sizeof(SpirV::shaftBlurFrag)),
                      kHdrFormat, none, false, error) ||
        !makePipeline(m_fog,
                      quadShape(SpirV::seaQuadVert, sizeof(SpirV::seaQuadVert),
                                SpirV::underwaterFrag, sizeof(SpirV::underwaterFrag)),
                      kHdrFormat, none, false, error))
        return false;

    // The points: each a vec4 (OpenGL's glVertex3f gives w 1, glVertex4f
    // its own), drawn as points, tested against the scene's depth without
    // writing it, added to what is there.
    PipelineSetup points;
    points.vertexCode = SpirV::particlesVert;
    points.vertexBytes = sizeof(SpirV::particlesVert);
    points.fragmentCode = SpirV::particlesFrag;
    points.fragmentBytes = sizeof(SpirV::particlesFrag);
    points.binding = {0, 4 * sizeof(float), VK_VERTEX_INPUT_RATE_VERTEX};
    points.attributes = {{0, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 0}};
    points.topology = VK_PRIMITIVE_TOPOLOGY_POINT_LIST;
    points.depthWrite = false;
    points.blend = PipelineSetup::Blend::Add;
    if (!makePipeline(m_particles, points, kHdrFormat, m_depthFormat, true, error))
        return false;
    // Step 9c: the rain's streaks, the same but lines (OpenGL's GL_LINES:
    // each two vertices one line, a pixel wide)
    PipelineSetup lines = points;
    lines.topology = VK_PRIMITIVE_TOPOLOGY_LINE_LIST;
    lines.layout = m_particles.layout;
    lines.colorFormat = kHdrFormat;
    lines.depthFormat = m_depthFormat;
    lines.depthTest = true;
    if (!VulkanResources::makePipeline(m_device, lines, m_rainLines, error))
        return false;

    // the specks' seeds (w 1), then the bubbles, in one buffer
    const std::vector<float> seeds = SeaPlan::specks();
    const std::vector<float> bubbles = SeaPlan::bubbles(m_bubbleSources);
    std::vector<float> vertices;
    vertices.reserve(seeds.size() / 3 * 4 + bubbles.size());
    for (size_t i = 0; i + 2 < seeds.size(); i += 3)
        vertices.insert(vertices.end(), {seeds[i], seeds[i + 1], seeds[i + 2], 1.0f});
    vertices.insert(vertices.end(), bubbles.begin(), bubbles.end());
    m_bubbles = static_cast<uint32_t>(bubbles.size() / 4);
    const std::vector<float> rain = SeaPlan::rainSeeds();
    m_rainFirst = static_cast<uint32_t>(vertices.size() / 4);
    vertices.insert(vertices.end(), rain.begin(), rain.end());
    return deviceBuffer(*m_renderer, vertices.data(), vertices.size() * sizeof(float),
                        VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                        VK_PIPELINE_STAGE_2_VERTEX_ATTRIBUTE_INPUT_BIT,
                        VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT, m_points, m_pointsMemory, error);
}

// The shaft map's two pictures (the same size always) and the shafts' two
// at half the window's (OpenGL's m_rays and m_halfB).
bool VulkanSea::makeUnderwaterPictures(VkExtent2D half, std::string &error)
{
    const VkImageUsageFlags use = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    const uint32_t texels = static_cast<uint32_t>(SeaPlan::kShaftTexels);
    m_shaftNear.extent = m_shaftFar.extent = {texels, texels};
    m_rays.extent = m_raysAcross.extent = half;
    for (Picture *picture : {&m_shaftNear, &m_shaftFar, &m_rays, &m_raysAcross})
        if (!makeImage(*m_renderer, kHdrFormat, picture->extent.width, picture->extent.height, 1,
                       use, VK_IMAGE_ASPECT_COLOR_BIT, picture->colour, error))
            return false;
    return true;
}

//************************************************************************
//
// * The numbers, each frame (applyUnderwater's and drawParticles')
//========================================================================
void VulkanSea::fillUnderwater(int frame)
{
    const SunLight::Plan &plan = m_sun->plan();
    const SkyState &sky = plan.sky;
    float viewProjection[16], invViewProjection[16], invProjection[16], vulkanProjection[16];
    multiply(m_projection, m_view, viewProjection);
    // OpenGL's: the shaders turn a depth d (0..1) into -1..1 by 2 d - 1, as
    // OpenGL's depth range does; Vulkan's depth in these pictures is the
    // same 0..1 number (depthZeroToOne), so OpenGL's inverse fits as it is
    if (!invert(viewProjection, invViewProjection))
        identity(invViewProjection);
    if (!invert(m_projection, invProjection))
        identity(invProjection);
    depthZeroToOne(m_projection, vulkanProjection);
    const SeaPlan::ShaftMap map = SeaPlan::shaftMap(sky.lightDir, m_eye, m_waterLevel);
    const float size = SeaPlan::kShaftMapSize;
    const auto set = [frame](Program &program, int copy) {
        return program.sets[static_cast<size_t>(frame * program.copies + copy)].mapped;
    };

    for (int copy = 0; copy < 2; ++copy) // the near depths, the far ones
    {
        const Block b{m_shaftMap.port, set(m_shaftMap, copy), m_uniformError};
        b.floats("uMapCenter", map.centre, 2);
        b.number("uMapSize", size);
        b.number("uTime", m_time);
        b.floats("uDepths", copy == 0 ? map.nearDepths : map.farDepths, 4);
    }
    {
        const Block b{m_shafts.port, set(m_shafts, 0), m_uniformError};
        b.floats("uMapCenter", map.centre, 2);
        b.number("uMapSize", size);
        b.integer("uShadowsOn", m_sun->fineOn() ? 1 : 0);
        b.floats("uLightMatrix", plan.fine.matrix, 16);
        b.integer("uFarOn", m_sun->coarseOn() ? 1 : 0);
        b.floats("uFarMatrix", plan.coarse.matrix, 16);
        b.floats("uInvViewProj", invViewProjection, 16);
        b.floats("uCamPos", m_eye, 3);
        b.floats("uLightDir", sky.lightDir, 3);
        b.floats("uLightColor", sky.lightColor, 3);
        b.number("uWaterLevel", m_waterLevel);
        b.number("uTime", m_time);
        b.integer("uHeadOn", plan.headlightOn ? 1 : 0);
        b.floats("uHeadPos", plan.headPos, 3);
        b.floats("uHeadDir", plan.headDir, 3);
        b.integer("uSteps", m_underwaterPlan.shaftSteps);
    }
    for (int copy = 0; copy < 2; ++copy) // across, then down
    {
        const Block b{m_shaftBlur.port, set(m_shaftBlur, copy), m_uniformError};
        const float across = SeaPlan::kShaftBlurRadius / static_cast<float>(m_rays.extent.width);
        const float down = SeaPlan::kShaftBlurRadius / static_cast<float>(m_rays.extent.height);
        const float step[2] = {copy == 0 ? across : 0.0f, copy == 0 ? 0.0f : down};
        b.floats("uInvProj", invProjection, 16);
        b.floats("uStep", step, 2);
    }
    {
        float shallow[3], deep[3];
        SeaPlan::waterColours(m_waterLevel, m_eye, sky, shallow, deep);
        const Block b{m_fog.port, set(m_fog, 0), m_uniformError};
        b.floats("uInvViewProj", invViewProjection, 16);
        b.floats("uCamPos", m_eye, 3);
        b.floats("uShallowColor", shallow, 3);
        b.floats("uDeepColor", deep, 3);
        b.floats("uLightDir", sky.lightDir, 3);
        b.floats("uLightColor", sky.lightColor, 3);
        b.number("uWaterLevel", m_waterLevel);
    }
    float colours[2][3];
    SeaPlan::particleColours(sky.day, colours[0], colours[1]);
    for (int copy = 0; copy < 2; ++copy) // the specks, the bubbles
    {
        const Block b{m_particles.port, set(m_particles, copy), m_uniformError};
        b.floats("glProjectionMatrix", vulkanProjection, 16);
        b.floats("glModelViewMatrix", m_view, 16);
        b.floats("uCamPos", m_eye, 3);
        b.number("uTime", m_time);
        b.number("uBox", 36.0f);
        // Without largePoints a shader may only write a point size of 1:
        // a scale of 0 makes particles.vert's clamp(..., 1.0, 24.0) give 1.
        b.number("uPointScale",
                 m_renderer->largePoints()
                     ? SeaPlan::pointScale(m_projection, static_cast<int>(m_scene.extent.height))
                     : 0.0f);
        b.number("uWaterLevel", m_waterLevel);
        b.integer("uMode", copy);
        b.floats("uColor", colours[copy], 3);
    }
}

//************************************************************************
//
// * The drawing
//========================================================================
// Inside the scene's rendering, after the drawers: the specks (set 0),
// then the bubbles (set 1), from the one buffer.
void VulkanSea::recordParticles(VkCommandBuffer commands, int frame)
{
    if (m_particles.pipeline == VK_NULL_HANDLE || m_points == VK_NULL_HANDLE)
        return;
    vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_particles.pipeline);
    const VkDeviceSize offset = 0;
    vkCmdBindVertexBuffers(commands, 0, 1, &m_points, &offset);
    const uint32_t specks = static_cast<uint32_t>(SeaPlan::kSpecks); // (where the bubbles start)
    // (Particles: the first of each, RenderPlan::particles, as OpenGL's)
    const uint32_t specksDrawn =
        static_cast<uint32_t>(RenderPlan::particleCount(SeaPlan::kSpecks, m_particlesPlan));
    const uint32_t bubblesDrawn = static_cast<uint32_t>(
        RenderPlan::particleCount(static_cast<int>(m_bubbles), m_particlesPlan));
    for (int copy = 0; copy < 2; ++copy)
    {
        const uint32_t count = copy == 0 ? specksDrawn : bubblesDrawn;
        if (count == 0)
            continue;
        vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_particles.layout, 0, 1,
                                &m_particles.sets[static_cast<size_t>(frame * 3 + copy)].set, 0,
                                nullptr);
        vkCmdDraw(commands, count, 1, copy == 0 ? 0 : specks, 0);
    }
    m_particlesDrawn = static_cast<int>(specksDrawn + bubblesDrawn);
}

void VulkanSea::drawParticlesOver(VkCommandBuffer commands, int frame)
{
    beginOverScene(commands);
    recordParticles(commands, frame);
    vkCmdEndRendering(commands);
}

void VulkanSea::beginOverScene(VkCommandBuffer commands)
{
    // the scene's colour as the last pass left it (the occlusion's
    // multiply, the water on land: its writes finish before these blend
    // in), and its depth, tested again (its writes visible to the tests)
    imageBarrier(
        commands, m_scene.colour.image, 1, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
        VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
        VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
    const VkPipelineStageFlags2 tests =
        VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
    imageBarrier(commands, m_scene.depth.image, 1, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
                 VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, tests,
                 VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, tests,
                 VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
                     VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                 VK_IMAGE_ASPECT_DEPTH_BIT);
    VkRenderingAttachmentInfo colour{};
    colour.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    colour.imageView = m_scene.colour.view;
    colour.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    colour.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    colour.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    VkRenderingAttachmentInfo depth = colour;
    depth.imageView = m_scene.depth.view;
    depth.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
    VkRenderingInfo rendering{};
    rendering.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    rendering.renderArea = {{0, 0}, m_scene.extent};
    rendering.layerCount = 1;
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachments = &colour;
    rendering.pDepthAttachment = &depth;
    vkCmdBeginRendering(commands, &rendering);
    const VkViewport viewport{0.0f,
                              0.0f,
                              static_cast<float>(m_scene.extent.width),
                              static_cast<float>(m_scene.extent.height),
                              0.0f,
                              1.0f};
    vkCmdSetViewport(commands, 0, 1, &viewport);
    const VkRect2D scissor{{0, 0}, m_scene.extent};
    vkCmdSetScissor(commands, 0, 1, &scissor);
}

// The rain: the streaks' two ends a line (OpenGL's GL_LINES, a pixel
// wide), with the particles' third set (mode 2).
void VulkanSea::recordRain(VkCommandBuffer commands, int frame)
{
    if (m_rainLines == VK_NULL_HANDLE || m_points == VK_NULL_HANDLE || m_rainWanted <= 0)
        return;
    vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_rainLines);
    const VkDeviceSize offset = 0;
    vkCmdBindVertexBuffers(commands, 0, 1, &m_points, &offset);
    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_particles.layout, 0, 1,
                            &m_particles.sets[static_cast<size_t>(frame * 3 + 2)].set, 0, nullptr);
    vkCmdDraw(commands, static_cast<uint32_t>(2 * m_rainWanted), 1, m_rainFirst, 0);
    m_rainDrawn = m_rainWanted;
}

void VulkanSea::quadPass(VkCommandBuffer commands, int frame, Program &program, int copy,
                         Picture &target, int &passes)
{
    // what was there is not kept (UNDEFINED), but last read (this frame's
    // earlier pass, or last frame's) must end first
    imageBarrier(commands, target.colour.image, 1, VK_IMAGE_LAYOUT_UNDEFINED,
                 VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                 0, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                 VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
    VkRenderingAttachmentInfo colour{};
    colour.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    colour.imageView = target.colour.view;
    colour.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    colour.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE; // every pixel drawn over
    colour.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    VkRenderingInfo rendering{};
    rendering.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    rendering.renderArea = {{0, 0}, target.extent};
    rendering.layerCount = 1;
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachments = &colour;
    vkCmdBeginRendering(commands, &rendering);
    const VkViewport viewport{0.0f,
                              0.0f,
                              static_cast<float>(target.extent.width),
                              static_cast<float>(target.extent.height),
                              0.0f,
                              1.0f};
    vkCmdSetViewport(commands, 0, 1, &viewport);
    const VkRect2D scissor{{0, 0}, target.extent};
    vkCmdSetScissor(commands, 0, 1, &scissor);
    vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, program.pipeline);
    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, program.layout, 0, 1,
                            &program.sets[static_cast<size_t>(frame * program.copies + copy)].set,
                            0, nullptr);
    const VkDeviceSize offset = 0;
    vkCmdBindVertexBuffers(commands, 0, 1, &m_quad, &offset);
    vkCmdDraw(commands, 6, 1, 0, 0);
    vkCmdEndRendering(commands);
    // then read by the next pass
    imageBarrier(commands, target.colour.image, 1, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                 VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                 VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                 VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                 VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    ++passes;
}

// After the sea: steps 2 to 6 above. The scene's colour is left to be
// drawn into, as prepare() has it after the sea.
void VulkanSea::drawUnderwater(VkCommandBuffer commands, int frame)
{
    copyScene(commands);
    quadPass(commands, frame, m_shaftMap, 0, m_shaftNear, m_underwaterPasses);
    quadPass(commands, frame, m_shaftMap, 1, m_shaftFar, m_underwaterPasses);
    quadPass(commands, frame, m_shafts, 0, m_rays, m_underwaterPasses);
    quadPass(commands, frame, m_shaftBlur, 0, m_raysAcross, m_underwaterPasses);
    quadPass(commands, frame, m_shaftBlur, 1, m_rays, m_underwaterPasses);

    // the fog, over the scene (all of it: it reads the copy)
    VkRenderingAttachmentInfo colour{};
    colour.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    colour.imageView = m_scene.colour.view;
    colour.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    colour.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    colour.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    VkRenderingInfo rendering{};
    rendering.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    rendering.renderArea = {{0, 0}, m_scene.extent};
    rendering.layerCount = 1;
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachments = &colour;
    vkCmdBeginRendering(commands, &rendering);
    const VkViewport viewport{0.0f,
                              0.0f,
                              static_cast<float>(m_scene.extent.width),
                              static_cast<float>(m_scene.extent.height),
                              0.0f,
                              1.0f};
    vkCmdSetViewport(commands, 0, 1, &viewport);
    const VkRect2D scissor{{0, 0}, m_scene.extent};
    vkCmdSetScissor(commands, 0, 1, &scissor);
    vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_fog.pipeline);
    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_fog.layout, 0, 1,
                            &m_fog.sets[static_cast<size_t>(frame)].set, 0, nullptr);
    const VkDeviceSize offset = 0;
    vkCmdBindVertexBuffers(commands, 0, 1, &m_quad, &offset);
    vkCmdDraw(commands, 6, 1, 0, 0);
    vkCmdEndRendering(commands);
    ++m_underwaterPasses;
}

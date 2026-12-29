/************************************************************************
     File:        VulkanSeaPost.cpp

     Comment:     Step 9a of the move to Vulkan (docs/adr/0022): the full
                  screen passes VulkanSea draws after the scene, as
                  OpenGL's PostEffects::copyScene() (the night glow) and
                  finish() (the bloom and the god rays) draw them
                  (PostEffects.cpp, to compare):

                    the night glow   above the sea at night, right after
                                     the scene's copy: what lies under
                                     the water (by its depth) into a
                                     quarter size picture, blurred twice;
                                     the sea reads it (uMurk)
                    the bloom        once the scene is finished: its bright
                                     part into a half size picture, then
                                     blurred three times, each wider
                    the god rays     marched from each pixel towards the
                                     sun through the scene's depth, into
                                     another half size picture

                  A blur is two passes, as OpenGL's blur(): across from
                  the picture into a second one, then down from that one
                  back into the first. So every pass reads what the last
                  one drew: a barrier between each (quadPass). The last
                  pass, into the window, adds the bloom and the rays.

                  Step 9b, right after the scene, as OpenGL's applySSAO()
                  and applyWetGround():

                    the ambient     from the scene's depth (read, then
                    occlusion       tested against again: a barrier each
                                    way), how much of the sky each pixel
                                    sees, at half size in the bloom's
                                    picture (free until the bloom); blurred
                                    with the shafts' blur, which keeps
                                    edges; then multiplied into the scene
                                    (a pipeline that blends: Multiply)
                    the wet ground  the scene copied (the reflections read
                                    it), then the rain's film and puddles
                                    laid over it by their alpha (Over),
                                    where the scene's alpha (sun.frag: how
                                    open each surface is to the sky) lets
                                    the rain reach

*************************************************************************/
#include "VulkanSea.h"

#include "MatrixMath.h"
#include "SeaPlan.h"
#include "shaders/SpirV.h"

using namespace VulkanResources;

namespace
{
// The blur's sets in a frame: two for each of the bloom's blurs (across,
// down), then two for each of the glow's.
constexpr int kBlurSets = 2 * (SeaPlan::kBloomBlurs + SeaPlan::kMurkBlurs);
} // namespace

//************************************************************************
//
// * The programs, once
//========================================================================
PipelineSetup VulkanSea::wetShape()
{
    PipelineSetup over = quadShape(SpirV::seaQuadVert, sizeof(SpirV::seaQuadVert), SpirV::wetFrag,
                                   sizeof(SpirV::wetFrag));
    over.blend = PipelineSetup::Blend::Over;
    return over;
}

// (step 10d: the traced reflections added, OpenGL's glBlendFunc(GL_ONE,
// GL_ONE))
PipelineSetup VulkanSea::materialsShape()
{
    PipelineSetup add = quadShape(SpirV::seaQuadVert, sizeof(SpirV::seaQuadVert),
                                  SpirV::materialsFrag, sizeof(SpirV::materialsFrag));
    add.blend = PipelineSetup::Blend::Add;
    return add;
}

bool VulkanSea::startPost(std::string &error)
{
    if (!makeProgram(m_bright, SeaGlsl::Program::Bright, 1, error) ||
        !makeProgram(m_blur, SeaGlsl::Program::Blur, kBlurSets, error) ||
        !makeProgram(m_murkCopy, SeaGlsl::Program::Murk, 1, error) ||
        !makeProgram(m_godRays, SeaGlsl::Program::Rays, 1, error) ||
        !makeProgram(m_ssao, SeaGlsl::Program::Ssao, 1, error) ||
        !makeProgram(m_aoApply, SeaGlsl::Program::AoApply, 1, error) ||
        !makeProgram(m_wet, SeaGlsl::Program::Wet, 1, error) ||
        !makeProgram(m_materials, SeaGlsl::Program::Materials, 1, error))
        return false;
    const VkFormat none = VK_FORMAT_UNDEFINED;
    // (step 9b: the multiply into the scene and the wet ground blend)
    PipelineSetup multiply = quadShape(SpirV::seaQuadVert, sizeof(SpirV::seaQuadVert),
                                       SpirV::aoApplyFrag, sizeof(SpirV::aoApplyFrag));
    multiply.blend = PipelineSetup::Blend::Multiply;
    return makePipeline(m_bright,
                        quadShape(SpirV::seaQuadVert, sizeof(SpirV::seaQuadVert), SpirV::brightFrag,
                                  sizeof(SpirV::brightFrag)),
                        kHdrFormat, none, false, error) &&
           makePipeline(m_blur,
                        quadShape(SpirV::seaQuadVert, sizeof(SpirV::seaQuadVert), SpirV::blurFrag,
                                  sizeof(SpirV::blurFrag)),
                        kHdrFormat, none, false, error) &&
           makePipeline(m_murkCopy,
                        quadShape(SpirV::seaQuadVert, sizeof(SpirV::seaQuadVert), SpirV::murkFrag,
                                  sizeof(SpirV::murkFrag)),
                        kHdrFormat, none, false, error) &&
           makePipeline(m_godRays,
                        quadShape(SpirV::seaQuadVert, sizeof(SpirV::seaQuadVert), SpirV::raysFrag,
                                  sizeof(SpirV::raysFrag)),
                        kHdrFormat, none, false, error) &&
           makePipeline(m_ssao,
                        quadShape(SpirV::seaQuadVert, sizeof(SpirV::seaQuadVert), SpirV::ssaoFrag,
                                  sizeof(SpirV::ssaoFrag)),
                        kHdrFormat, none, false, error) &&
           makePipeline(m_aoApply, multiply, kHdrFormat, none, false, error) &&
           makePipeline(m_wet, wetShape(), kHdrFormat, none, false, error) &&
           makePipeline(m_materials, materialsShape(), kHdrFormat, none, false, error);
}

// The bloom's two pictures at half the window's size, the glow's two at a
// quarter (OpenGL's m_halfA, m_halfB, m_murk and m_murkTmp; RGBA16F as
// all of OpenGL's).
bool VulkanSea::makePostPictures(VkExtent2D half, VkExtent2D quarter, std::string &error)
{
    const VkImageUsageFlags use = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    m_bloom.extent = m_bloomAcross.extent = half;
    m_murk.extent = m_murkAcross.extent = quarter;
    for (Picture *picture : {&m_bloom, &m_bloomAcross, &m_murk, &m_murkAcross})
        if (!makeImage(*m_renderer, kHdrFormat, picture->extent.width, picture->extent.height, 1,
                       use, VK_IMAGE_ASPECT_COLOR_BIT, picture->colour, error))
            return false;
    return true;
}

//************************************************************************
//
// * The numbers, each frame (SeaUniforms has which goes where)
//========================================================================
void VulkanSea::fillPost(int frame, const SeaUniforms::Frame &scene)
{
    const SkyState &sky = scene.sky;
    // (the glow only for the sea to read: with Water on, and not with World >
    // Reflect: Sky, whose water reads no scene, as OpenGL's)
    m_murkWanted = m_on && !m_skyMapped && SeaPlan::murkWanted(sky, m_underwater);
    const LightingFrame &weather = m_sun->frame();
    m_wetWanted =
        SeaPlan::wetWanted(weather.wetness, m_underwater, SeaPlan::orthographic(m_projection));
    // the rain's streaks (step 9c; drawRain), drawn after the water on land
    m_rainWanted =
        SeaPlan::rainWanted(weather.rain, m_underwater || scene.dryEye,
                            SeaPlan::orthographic(m_projection))
            ? RenderPlan::particleCount(SeaPlan::rainStreaks(weather.rain), m_particlesPlan)
            : 0;
    if (m_rainWanted > 0)
    {
        // the streaks round the camera: the particles' third set
        const Block to = block(m_particles, frame, 2);
        float vulkanProjection[16];
        depthZeroToOne(m_projection, vulkanProjection);
        to.floats("glProjectionMatrix", vulkanProjection, 16);
        to.floats("glModelViewMatrix", m_view, 16);
        SeaUniforms::particles(to, scene, SeaUniforms::Points::Rain);
    }
    m_rayPlan = m_godRaysOn ? SeaPlan::godRays(sky, m_projection, m_view, m_underwater, scene.width,
                                               scene.height)
                            : SeaPlan::GodRays();
    SeaUniforms::bright(block(m_bright, frame), scene);
    // each blur: across, then down; the bloom's sets first, then the night
    // glow's
    const auto along = [](int copy) {
        return copy % 2 == 0 ? SeaUniforms::Along::Across : SeaUniforms::Along::Down;
    };
    for (int copy = 0; copy < kBlurSets; ++copy)
    {
        const int index = copy / 2;
        const bool bloom = index < SeaPlan::kBloomBlurs;
        const VkExtent2D size = bloom ? m_bloom.extent : m_murk.extent;
        SeaUniforms::blur(block(m_blur, frame, copy),
                          bloom ? SeaPlan::kBloomRadii[index]
                                : SeaPlan::kMurkRadii[index - SeaPlan::kBloomBlurs],
                          static_cast<int>(size.width), static_cast<int>(size.height), along(copy));
    }
    if (m_traced) // the special materials' traced reflections (step 10d)
        SeaUniforms::materials(block(m_materials, frame), scene, m_sun->plan());
    SeaUniforms::murk(block(m_murkCopy, frame), scene);
    SeaUniforms::godRays(block(m_godRays, frame), m_rayPlan);
    SeaUniforms::ssao(block(m_ssao, frame), scene, m_ssaoPlan);
    for (int copy = 2; copy < 4; ++copy) // the occlusion's blur
        SeaUniforms::depthBlur(block(m_shaftBlur, frame, copy), scene, SeaPlan::kAoBlurRadius,
                               static_cast<int>(m_bloom.extent.width),
                               static_cast<int>(m_bloom.extent.height), along(copy));
    // (its reflections traced by Water Reflections, or by rays: ADR 0037)
    SeaUniforms::wetGround(block(m_wet, frame), scene, weather.wetness, weather.rain,
                           m_reflectionsPlan.screenSpace || wetByRays(), m_cloudsPlan);
    // the last pass adds the bloom and the rays (no colour: no rays)
    SeaUniforms::composite(block(m_tonemap, frame), scene, m_bloomOn, m_rayPlan);
}

//************************************************************************
//
// * The drawing
//========================================================================
void VulkanSea::clearPicture(VkCommandBuffer commands, Picture &target)
{
    imageBarrier(commands, target.colour.image, 1, VK_IMAGE_LAYOUT_UNDEFINED,
                 VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                 0, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                 VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
    VkRenderingAttachmentInfo colour{};
    colour.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    colour.imageView = target.colour.view;
    colour.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    colour.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR; // (to 0: black)
    colour.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    VkRenderingInfo rendering{};
    rendering.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    rendering.renderArea = {{0, 0}, target.extent};
    rendering.layerCount = 1;
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachments = &colour;
    vkCmdBeginRendering(commands, &rendering); // nothing drawn: only cleared
    vkCmdEndRendering(commands);
    imageBarrier(commands, target.colour.image, 1, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                 VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                 VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                 VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                 VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
}

// Right after the scene is copied, before the sea reads the glow (OpenGL's
// copyScene(true)): the copy (colour and depth) into the quarter size
// picture, then blurred twice.
void VulkanSea::drawMurk(VkCommandBuffer commands, int frame)
{
    if (!m_murkWanted)
        return;
    quadPass(commands, frame, m_murkCopy, 0, m_murk, m_murkPasses);
    for (int i = 0; i < SeaPlan::kMurkBlurs; ++i)
    {
        const int copy = 2 * (SeaPlan::kBloomBlurs + i);
        quadPass(commands, frame, m_blur, copy, m_murkAcross, m_murkPasses);
        quadPass(commands, frame, m_blur, copy + 1, m_murk, m_murkPasses);
    }
}

// Once the scene is finished and readable, its colour and depth (OpenGL's
// finish(), before the last pass).
void VulkanSea::drawBloom(VkCommandBuffer commands, int frame)
{
    if (m_bloomOn)
    {
        quadPass(commands, frame, m_bright, 0, m_bloom, m_bloomPasses);
        for (int i = 0; i < SeaPlan::kBloomBlurs; ++i)
        {
            quadPass(commands, frame, m_blur, 2 * i, m_bloomAcross, m_bloomPasses);
            quadPass(commands, frame, m_blur, 2 * i + 1, m_bloom, m_bloomPasses);
        }
    }
    // Video Settings > God Rays, on its own since ADR 0032
    if (m_rayPlan.drawn)
    {
        int rays = 0;
        quadPass(commands, frame, m_godRays, 0, m_rays, rays);
        m_godRaysDrawn = rays > 0;
    }
}

//************************************************************************
//
// * Right after the scene (step 9b)
//========================================================================
void VulkanSea::overScene(VkCommandBuffer commands, int frame, Program &program, int &passes)
{
    // blended with what the scene's colour holds: the writes before (the
    // drawers', or the last pass over it) finish first
    imageBarrier(
        commands, m_scene.colour.image, 1, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
        VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
        VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
    VkRenderingAttachmentInfo colour{};
    colour.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    colour.imageView = m_scene.colour.view;
    colour.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    colour.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD; // (kept: blended with)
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
    const bool rays = &program != &m_wet || wetByRays();
    bindProgram(commands, frame, program, 0, program.pipeline,
                rays ? program.rayPipeline : VK_NULL_HANDLE);
    const VkDeviceSize offset = 0;
    vkCmdBindVertexBuffers(commands, 0, 1, &m_quad, &offset);
    vkCmdDraw(commands, 6, 1, 0, 0);
    vkCmdEndRendering(commands);
    ++passes;
}

// OpenGL's applySSAO(): the occlusion at half size into the bloom's
// picture, blurred across and down by the scene's depth, multiplied into
// the scene.
void VulkanSea::drawAmbientOcclusion(VkCommandBuffer commands, int frame)
{
    if (!m_ssaoOn || !m_ssaoPlan.on) // (SSAO Off: no passes)
        return;
    // (known only now: whether this frame's light could be traced)
    SeaUniforms::aoApply(block(m_aoApply, frame), static_cast<int>(m_bloom.extent.width),
                         static_cast<int>(m_bloom.extent.height),
                         m_lightTraced ? SeaPlan::kAoStrengthTraced : SeaPlan::kAoStrength);
    const VkPipelineStageFlags2 tests =
        VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
    // the scene's depth from being tested against to being read ...
    imageBarrier(commands, m_scene.depth.image, 1, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
                 VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, tests,
                 VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
                 VK_IMAGE_ASPECT_DEPTH_BIT);
    quadPass(commands, frame, m_ssao, 0, m_bloom, m_aoPasses);
    quadPass(commands, frame, m_shaftBlur, 2, m_bloomAcross, m_aoPasses);
    quadPass(commands, frame, m_shaftBlur, 3, m_bloom, m_aoPasses);
    // ... and back (the sea, the particles and the copies use it so), once
    // the blur has read it
    imageBarrier(commands, m_scene.depth.image, 1, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                 VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                 0, tests,
                 VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
                     VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                 VK_IMAGE_ASPECT_DEPTH_BIT);
    overScene(commands, frame, m_aoApply, m_aoPasses);
}

// Step 10d, OpenGL's applyMaterialReflections(): the scene (the water in
// it) copied, its colour and depth read with the materials' picture, the
// reflections traced and added to the scene.
void VulkanSea::drawMaterialReflections(VkCommandBuffer commands, int frame)
{
    if (!m_traced)
        return;
    copyScene(commands);
    // the materials' picture: drawn into by the scene and the water, now read
    imageBarrier(commands, m_material.colour.image, 1, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                 VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                 VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                 VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                 VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    overScene(commands, frame, m_materials, m_materialPasses);
}

void VulkanSea::materialBarrier(VkCommandBuffer commands)
{
    imageBarrier(
        commands, m_material.colour.image, 1, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
        VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
        VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
}

// OpenGL's applyWetGround(): the scene copied (the reflections read the
// copy), then the wet film over the scene.
void VulkanSea::drawWetGround(VkCommandBuffer commands, int frame)
{
    if (!m_wetWanted)
        return;
    copyScene(commands);
    int passes = 0;
    overScene(commands, frame, m_wet, passes);
    m_wetDrawn = passes > 0;
}

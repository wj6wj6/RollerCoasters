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
bool VulkanSea::startPost(std::string &error)
{
    if (!makeProgram(m_bright, SeaGlsl::Program::Bright, 1, error) ||
        !makeProgram(m_blur, SeaGlsl::Program::Blur, kBlurSets, error) ||
        !makeProgram(m_murkCopy, SeaGlsl::Program::Murk, 1, error) ||
        !makeProgram(m_godRays, SeaGlsl::Program::Rays, 1, error))
        return false;
    const VkFormat none = VK_FORMAT_UNDEFINED;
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
                        kHdrFormat, none, false, error);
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
// * The numbers, each frame (copyScene's and finish()'s)
//========================================================================
void VulkanSea::fillPost(int frame)
{
    const SkyState &sky = m_sun->plan().sky;
    const int width = static_cast<int>(m_scene.extent.width);
    const int height = static_cast<int>(m_scene.extent.height);
    m_murkWanted = SeaPlan::murkWanted(sky, m_underwater);
    m_rayPlan = m_bloomOn ? SeaPlan::godRays(sky, m_projection, m_view, m_underwater, width, height)
                          : SeaPlan::GodRays();
    const auto set = [frame](Program &program, int copy) {
        return program.sets[static_cast<size_t>(frame * program.copies + copy)].mapped;
    };
    const float texel[2] = {1.0f / static_cast<float>(width), 1.0f / static_cast<float>(height)};
    {
        const Block b{m_bright.port, set(m_bright, 0), m_uniformError};
        b.floats("uTexel", texel, 2);
    }
    // each blur: across (the picture's width), then down (its height); the
    // bloom's sets first, then the night glow's
    const auto blur = [&](int index, float radius, VkExtent2D size) {
        const float across[2] = {radius / static_cast<float>(size.width), 0.0f};
        const float down[2] = {0.0f, radius / static_cast<float>(size.height)};
        Block{m_blur.port, set(m_blur, 2 * index), m_uniformError}.floats("uStep", across, 2);
        Block{m_blur.port, set(m_blur, 2 * index + 1), m_uniformError}.floats("uStep", down, 2);
    };
    for (int i = 0; i < SeaPlan::kBloomBlurs; ++i)
        blur(i, SeaPlan::kBloomRadii[i], m_bloom.extent);
    for (int i = 0; i < SeaPlan::kMurkBlurs; ++i)
        blur(SeaPlan::kBloomBlurs + i, SeaPlan::kMurkRadii[i], m_murk.extent);
    {
        float invProjection[16], worldY[4];
        if (!invert(m_projection, invProjection))
            identity(invProjection);
        SeaPlan::worldHeightRow(m_view, worldY);
        const Block b{m_murkCopy.port, set(m_murkCopy, 0), m_uniformError};
        b.floats("uInvProj", invProjection, 16);
        b.floats("uWorldY", worldY, 4);
        b.number("uWaterLevel", m_waterLevel);
        b.floats("uTexel", texel, 2);
    }
    {
        const Block b{m_godRays.port, set(m_godRays, 0), m_uniformError};
        b.floats("uSunUV", m_rayPlan.sunUv, 2);
        b.number("uAspect", m_rayPlan.aspect);
    }
    // the last pass adds them (no colour: no rays)
    const Block b{m_tonemap.port, m_tonemap.sets[static_cast<size_t>(frame)].mapped,
                  m_uniformError};
    b.integer("uBloomOn", m_bloomOn ? 1 : 0);
    b.floats("uRayColor", m_rayPlan.colour, 3);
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
    if (!m_bloomOn)
        return;
    quadPass(commands, frame, m_bright, 0, m_bloom, m_bloomPasses);
    for (int i = 0; i < SeaPlan::kBloomBlurs; ++i)
    {
        quadPass(commands, frame, m_blur, 2 * i, m_bloomAcross, m_bloomPasses);
        quadPass(commands, frame, m_blur, 2 * i + 1, m_bloom, m_bloomPasses);
    }
    if (m_rayPlan.drawn)
    {
        int rays = 0;
        quadPass(commands, frame, m_godRays, 0, m_rays, rays);
        m_godRaysDrawn = rays > 0;
    }
}

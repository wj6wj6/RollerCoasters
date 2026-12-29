/************************************************************************
     File:        VulkanSea.cpp

     Comment:     See VulkanSea.h. PostEffects.cpp has OpenGL's, to
                  compare: renderAdvancedFrame() and the steps it calls
                  (beginReflection, beginScene, drawSky, copyScene,
                  drawWater, drawSurfaceWater, finish).

*************************************************************************/
#include "VulkanSea.h"

#include "MatrixMath.h"
#include "BlockMesh.h"
#include "SeaPlan.h"
#include "shaders/SpirV.h"

#include <cmath>
#include <cstddef>
#include <cstring>

using namespace VulkanResources;

namespace
{
const int kFrames = VulkanRenderer::kMaxFramesInFlight;

// A float as a 16-bit one, rounded to the nearest (as OpenGL turns the
// coast's GL_FLOAT data into its GL_RGBA16F texture).
uint16_t toHalf(float value)
{
    uint32_t bits;
    std::memcpy(&bits, &value, sizeof(bits));
    const uint32_t sign = (bits >> 16) & 0x8000u;
    const int exponent = static_cast<int>((bits >> 23) & 0xffu) - 127 + 15;
    uint32_t mantissa = bits & 0x7fffffu;
    if (((bits >> 23) & 0xffu) == 0xffu) // infinity, not a number
        return static_cast<uint16_t>(sign | 0x7c00u | (mantissa ? 0x200u : 0u));
    if (exponent >= 31)
        return static_cast<uint16_t>(sign | 0x7c00u);
    if (exponent <= 0) // too small for a normal half: a denormal one, or zero
    {
        if (exponent < -10)
            return static_cast<uint16_t>(sign);
        mantissa |= 0x800000u;
        const uint32_t shift = static_cast<uint32_t>(14 - exponent);
        uint32_t half = mantissa >> shift;
        const uint32_t rest = mantissa & ((1u << shift) - 1u), middle = 1u << (shift - 1u);
        if (rest > middle || (rest == middle && (half & 1u)))
            ++half;
        return static_cast<uint16_t>(sign | half);
    }
    uint32_t half = sign | (static_cast<uint32_t>(exponent) << 10) | (mantissa >> 13);
    const uint32_t rest = mantissa & 0x1fffu;
    if (rest > 0x1000u || (rest == 0x1000u && (half & 1u)))
        ++half; // (a carry into the exponent is right too)
    return static_cast<uint16_t>(half);
}

// The full screen quad as OpenGL's fullscreenQuad() gives its corners,
// in two triangles.
const float kQuad[12] = {-1.0f, -1.0f, 1.0f, -1.0f, -1.0f, 1.0f,
                         1.0f,  -1.0f, 1.0f, 1.0f,  -1.0f, 1.0f};

// The samplers the shaders name, and what each reads.
enum Source
{
    kCoast,
    kBlank2d,
    kBlank3d,
    kCopyColour,
    kCopyDepth,
    kReflectionColour,
    kShadowMap,
    kSceneColour,
    kHeights,  // the height maps (VulkanWaves), else the blank 3D one
    kWaveGrid, // the wave equation's grid now (VulkanWaves), else the blank one
    // under the water (step 8d)
    kShaftNear,
    kShaftFar,
    kRays,         // the light shafts (blurred, for the fog)
    kRaysAcross,   // ... blurred across, for the blur down
    kFarShadowMap, // the sun's coarse map (the fine one when it has none)
    // after the scene (step 9a)
    kSceneDepth,  // the finished scene's depth (the god rays)
    kBloom,       // the bloom: its bright part, blurred
    kBloomAcross, // ... blurred across, for the blur down
    kMurk,        // the night glow: what is under the sea, blurred
    kMurkAcross,  // ... blurred across
    // step 10d
    kMaterial, // what the light shader left for the materials' traced reflections
    kWakeMap,  // ADR 0045: what of a sleeping map has been woken
    kUnknown
};
// What a program's sampler reads, in its set `copy`: by its name, but for
// two that OpenGL binds to other pictures in some passes.
Source sourceOf(SeaGlsl::Program program, const std::string &name, int copy)
{
    // the fog reads the scene as it was before it (the copy after the sea)
    if (program == SeaGlsl::Program::Underwater && name == "uScene")
        return kCopyColour;
    // the blur: across from the shafts into the second picture, then down
    // from it back into the shafts' (OpenGL's bilateralBlur); sets 2 and 3
    // the same for the ambient occlusion (in the bloom's pictures, as
    // OpenGL's in m_halfA and m_halfB), by the scene's depth (step 9b)
    if (program == SeaGlsl::Program::ShaftBlur && name == "uSrc")
    {
        const bool shafts = copy < 2;
        if (copy % 2 == 0)
            return shafts ? kRays : kBloom;
        return shafts ? kRaysAcross : kBloomAcross;
    }
    if (program == SeaGlsl::Program::ShaftBlur && name == "uDepth" && copy >= 2)
        return kSceneDepth;
    // step 9b: the SSAO reads the scene's depth (right after the scene,
    // before any copy), its multiply the occlusion in the bloom's picture
    if (program == SeaGlsl::Program::Ssao && name == "uDepth")
        return kSceneDepth;
    if (program == SeaGlsl::Program::AoApply && name == "uAO")
        return kBloom;
    // step 9a: each blur across from its picture into the second, then down
    // from that one back (OpenGL's blur()); the bloom's sets first, then the
    // night glow's
    if (program == SeaGlsl::Program::Blur && name == "uSrc")
    {
        const bool bloom = copy < 2 * SeaPlan::kBloomBlurs;
        if (copy % 2 == 0)
            return bloom ? kBloom : kMurk;
        return bloom ? kBloomAcross : kMurkAcross;
    }
    // the night glow is made from the scene's copy (its depth by name)
    if (program == SeaGlsl::Program::Murk && name == "uSrc")
        return kCopyColour;
    // the god rays read the finished scene (its depth, not the copy's)
    // (and the last pass, for where on a sleeping map a pixel lies: ADR 0045)
    if ((program == SeaGlsl::Program::Rays || program == SeaGlsl::Program::Tonemap) &&
        name == "uDepth")
        return kSceneDepth;
    static const struct
    {
        const char *name;
        Source source;
    } kSources[] = {{"uCoastSdf", kCoast},
                    {"uHeightMaps", kHeights},
                    {"uWaveState", kWaveGrid},
                    {"uRefraction", kCopyColour},
                    {"uDepth", kCopyDepth},
                    {"uReflection", kReflectionColour},
                    {"uShadowMap", kShadowMap},
                    {"uScene", kSceneColour},
                    {"uBloom", kBloom},
                    {"uRays", kRays}, // (the god rays: m_rays, as OpenGL's)
                    {"uShaftNear", kShaftNear},
                    {"uShaftFar", kShaftFar},
                    {"uShafts", kRays},
                    {"uFarShadowMap", kFarShadowMap},
                    // the night's glow under the sea (step 9a)
                    {"uMurk", kMurk},
                    // the special materials' picture (step 10d)
                    {"uMaterial", kMaterial},
                    {"uWakeMap", kWakeMap}};
    for (const auto &s : kSources)
        if (name == s.name)
            return s.source;
    return kUnknown;
}
} // namespace

VulkanSea::~VulkanSea()
{
    stop();
}

namespace
{
// The floats in one element of a uniform of this type (0: not floats).
int floatsIn(const std::string &type)
{
    return type == "float"  ? 1
           : type == "vec2" ? 2
           : type == "vec3" ? 3
           : type == "vec4" ? 4
           : type == "mat4" ? 16
                            : 0;
}
} // namespace

void VulkanSea::Block::floats(const char *name, const float *values, int count) const
{
    const SeaGlsl::Member *m = m_port.member(name);
    const int each = m ? floatsIn(m->type) : 0;
    if (!m || each == 0 || count != each * m->count)
    {
        if (m_error.empty())
            m_error = std::string(name) +
                      (m ? " is not " + std::to_string(count) + " floats" : " is not in the block");
        return;
    }
    // an array's elements each on 16 bytes (std140), a single one as it is
    const size_t bytes = sizeof(float) * static_cast<size_t>(each);
    const size_t stride = m->count > 1 ? (bytes + 15) / 16 * 16 : bytes;
    for (int i = 0; i < m->count; ++i)
        std::memcpy(m_to + m->offset + stride * static_cast<size_t>(i), values + each * i, bytes);
}

void VulkanSea::Block::integer(const char *name, int value) const
{
    const SeaGlsl::Member *m = m_port.member(name);
    if (!m || (m->type != "int" && m->type != "bool") || m->count != 1)
    {
        if (m_error.empty())
            m_error = std::string(name) + (m ? " is not one int" : " is not in the block");
        return;
    }
    std::memcpy(m_to + m->offset, &value, sizeof(value));
}

VulkanSea::Block VulkanSea::block(const Program &program, int frame, int copy)
{
    return Block(program.port,
                 program.sets[static_cast<size_t>(frame * program.copies + copy)].mapped,
                 m_uniformError);
}

namespace
{
PipelineSetup seaShape()
{
    PipelineSetup sea;
    sea.vertexCode = SpirV::seaVert;
    sea.vertexBytes = sizeof(SpirV::seaVert);
    sea.fragmentCode = SpirV::seaFrag;
    sea.fragmentBytes = sizeof(SpirV::seaFrag);
    sea.fragmentFlag = true; // kOpenSea in both the raster and ray variants
    sea.binding = {0, 4 * sizeof(float), VK_VERTEX_INPUT_RATE_VERTEX};
    sea.attributes = {{0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0},
                      {1, 0, VK_FORMAT_R32_SFLOAT, 3 * sizeof(float)},
                      {2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 0},
                      {3, 0, VK_FORMAT_R32G32B32_SFLOAT, 0}};
    // (step 10d: its colour into the materials' picture too, as OpenGL's
    // gl_FragColor goes to both draw buffers: "no material")
    sea.secondFormat = VulkanSea::kMaterialFormat;
    return sea;
}
} // namespace

bool VulkanSea::start(VulkanRenderer &renderer, VulkanSun &sun, std::string &error)
{
    stop();
    if (renderer.device() == VK_NULL_HANDLE || !sun.started())
    {
        error = "VulkanSea::start: the renderer and the sun start first";
        return false;
    }
    m_renderer = &renderer;
    m_device = renderer.device();
    m_sun = &sun;
    m_average.start(renderer);
    const bool ok =
        chooseDepthFormat(error) && makeTextures(error) && m_waves.start(renderer, error) &&
        makeProgram(m_sky, SeaGlsl::Program::Sky, 2, error) && // the reflection's and the scene's
        // the sea's, and the water on land's (step 8e: uIsland 1)
        makeProgram(m_water, SeaGlsl::Program::Water, 2, error) &&
        makeProgram(m_tonemap, SeaGlsl::Program::Tonemap, 1, error) &&
        deviceBuffer(renderer, kQuad, sizeof(kQuad), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                     VK_PIPELINE_STAGE_2_VERTEX_ATTRIBUTE_INPUT_BIT,
                     VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT, m_quad, m_quadMemory, error) &&
        makePipeline(m_sky, skyShape(), kHdrFormat, m_depthFormat, false, error) &&
        makeSkyBehind(error);
    if (ok)
    {
        // the sea: x, y, z a corner and its cell's width (OpenGL's
        // glTexCoord1f: s, then 0, 0, 1 as Vulkan fills a vec4 from one
        // float), drawn with the depth test as OpenGL's. The shader has
        // the water on land's inputs too (its second texture coordinate
        // and normal), which the sea never reads: given the corner again.
        if (makePipeline(m_water, seaShape(), kHdrFormat, m_depthFormat, true, error) &&
            makeLandWaterPipeline(error) && startUnderwater(error) && startPost(error))
            return true;
    }
    stop();
    return false;
}

// The water on land (step 8e): the same shaders and set layout as the
// sea's, the blocks' packed vertices (BlockMesh::PackedVertex, as
// BlockMesh::drawWindow gives OpenGL them: glTexCoordPointer, the second
// unit's from extra, glNormalPointer of bytes) and OpenGL's
// glDepthFunc(GL_LEQUAL) (PostEffects::drawSurfaceWater).
PipelineSetup VulkanSea::landWaterShape() const
{
    PipelineSetup land;
    land.vertexCode = SpirV::seaVert;
    land.vertexBytes = sizeof(SpirV::seaVert);
    land.fragmentCode = SpirV::seaFrag;
    land.fragmentBytes = sizeof(SpirV::seaFrag);
    land.binding = {0, sizeof(BlockMesh::PackedVertex), VK_VERTEX_INPUT_RATE_VERTEX};
    land.attributes = {
        {0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(BlockMesh::PackedVertex, pos)},
        {1, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(BlockMesh::PackedVertex, uv)},
        {2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(BlockMesh::PackedVertex, extra)},
        {3, 0, VK_FORMAT_R8G8B8A8_SNORM, offsetof(BlockMesh::PackedVertex, normal)}};
    land.layout = m_water.layout;
    land.colorFormat = kHdrFormat;
    land.depthFormat = m_depthFormat;
    land.depthCompare = VK_COMPARE_OP_LESS_OR_EQUAL;
    land.secondFormat = kMaterialFormat; // (as the sea's)
    land.cullAsSet = true;
    return land;
}

bool VulkanSea::makeLandWaterPipeline(std::string &error)
{
    destroyPipeline(m_device, m_landWater);
    return VulkanResources::makePipeline(m_device, landWaterShape(), m_landWater, error);
}

// ADR 0037, stage 2: the sea, the water on land, the wet ground and the
// special materials once more, tracing what they mirror with rays. Beside
// their own set 0 they read set 1, the sun's for the scene's pass (the light
// where a ray lands, the scene it is shot through), and set 2, every picture
// it can land on.
bool VulkanSea::makeRayPipelines(std::string &error)
{
    if (m_landWaterRays != VK_NULL_HANDLE)
        return true; // (the last one made)
    for (Program *program : {&m_water, &m_wet, &m_materials})
        if (program->rayLayout == VK_NULL_HANDLE)
        {
            const VkDescriptorSetLayout sets[3] = {program->setLayout, m_sun->layout(),
                                                   m_sun->rays().pictureLayout()};
            VkPipelineLayoutCreateInfo layout{};
            layout.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
            layout.setLayoutCount = 3;
            layout.pSetLayouts = sets;
            const VkResult result =
                vkCreatePipelineLayout(m_device, &layout, nullptr, &program->rayLayout);
            if (result != VK_SUCCESS)
            {
                error = failed("vkCreatePipelineLayout", result);
                return false;
            }
        }
    const auto make = [&](const Program &program, PipelineSetup shape, const uint32_t *code,
                          size_t bytes, VkPipeline &pipeline) {
        destroyPipeline(m_device, pipeline);
        shape.fragmentCode = code;
        shape.fragmentBytes = bytes;
        shape.layout = program.rayLayout;
        shape.colorFormat = kHdrFormat;
        return VulkanResources::makePipeline(m_device, shape, pipeline, error);
    };
    PipelineSetup sea = seaShape(), wet = wetShape(), materials = materialsShape();
    sea.depthFormat = m_depthFormat;
    wet.depthTest = materials.depthTest = false;
    return make(m_water, sea, SpirV::seaRaysFrag, sizeof(SpirV::seaRaysFrag),
                m_water.rayPipeline) &&
           make(m_wet, wet, SpirV::wetRaysFrag, sizeof(SpirV::wetRaysFrag), m_wet.rayPipeline) &&
           make(m_materials, materials, SpirV::materialsRaysFrag, sizeof(SpirV::materialsRaysFrag),
                m_materials.rayPipeline) &&
           make(m_water, landWaterShape(), SpirV::seaRaysFrag, sizeof(SpirV::seaRaysFrag),
                m_landWaterRays);
}

void VulkanSea::bindProgram(VkCommandBuffer commands, int frame, const Program &program, int copy,
                            VkPipeline plain, VkPipeline rays) const
{
    const bool traced = m_raysTraced && rays != VK_NULL_HANDLE;
    const VkPipelineLayout layout = traced ? program.rayLayout : program.layout;
    vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, traced ? rays : plain);
    const VkDescriptorSet sets[3] = {
        program.sets[static_cast<size_t>(frame * program.copies + copy)].set,
        m_sun->set(frame, VulkanSun::kScenePass), m_sun->rays().pictureSet(frame)};
    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, traced ? 3 : 1,
                            sets, 0, nullptr);
}

// The sky in the scene and its reflection: the materials' picture there
// too, 0 written into it (OpenGL draws the sky before glDrawBuffers(2),
// then clears the second to nothing; SeaGlsl::port()).
PipelineSetup VulkanSea::skyShape()
{
    PipelineSetup sky = quadShape(SpirV::seaQuadVert, sizeof(SpirV::seaQuadVert), SpirV::skyFrag,
                                  sizeof(SpirV::skyFrag));
    sky.secondFormat = kMaterialFormat;
    return sky;
}

// Step 10n (ADR 0030): the scene's sky drawn last of the ground, where the
// depth is still the clear's 1 (OpenGL's glDepthRange(1, 1) and GL_LEQUAL:
// here the viewport's depth range, set when it is drawn), not written.
bool VulkanSea::makeSkyBehind(std::string &error)
{
    PipelineSetup behind = skyShape();
    behind.layout = m_sky.layout;
    behind.colorFormat = kHdrFormat;
    behind.depthFormat = m_depthFormat;
    behind.depthTest = true;
    behind.depthWrite = false;
    behind.depthCompare = VK_COMPARE_OP_LESS_OR_EQUAL;
    return VulkanResources::makePipeline(m_device, behind, m_skyBehind, error);
}

PipelineSetup VulkanSea::quadShape(const uint32_t *vertex, size_t vertexBytes,
                                   const uint32_t *fragment, size_t fragmentBytes)
{
    PipelineSetup setup;
    setup.vertexCode = vertex;
    setup.vertexBytes = vertexBytes;
    setup.fragmentCode = fragment;
    setup.fragmentBytes = fragmentBytes;
    setup.binding = {0, 2 * sizeof(float), VK_VERTEX_INPUT_RATE_VERTEX};
    setup.attributes = {{0, 0, VK_FORMAT_R32G32_SFLOAT, 0}}; // glVertex: z 0, w 1
    return setup;
}

//************************************************************************
//
// * The pictures' depth format
//========================================================================
// One the card can draw depth into, copy and sample (the sea reads the
// scene's depth from the copy), in the order the window's is chosen, as
// OpenGL's pictures take the window's kind of depth. Without a stencil
// (step 10h: the window's has one now): the sea's pictures need none, and
// a stencil's half would make every copy and read name both.
bool VulkanSea::chooseDepthFormat(std::string &error)
{
    const VkFormatFeatureFlags needed =
        VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT |
        VK_FORMAT_FEATURE_TRANSFER_SRC_BIT | VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
    for (VkFormat format :
         {VK_FORMAT_D32_SFLOAT, VK_FORMAT_X8_D24_UNORM_PACK32, VK_FORMAT_D16_UNORM})
        if ((m_renderer->formatFeatures(format) & needed) == needed)
        {
            m_depthFormat = format;
            return true;
        }
    error = "no depth format the card can draw, copy and sample";
    return false;
}

//************************************************************************
//
// * The coast's distance field, two blank pictures, the samplers
//========================================================================
bool VulkanSea::makeTextures(std::string &error)
{
    const uint32_t size = static_cast<uint32_t>(m_coastArea.size);
    const VkImageUsageFlags read = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    if (!makeImage(*m_renderer, VK_FORMAT_R16G16B16A16_SFLOAT, size, size, 1, read,
                   VK_IMAGE_ASPECT_COLOR_BIT, m_coast, error) ||
        !makeImage(*m_renderer, VK_FORMAT_R8G8B8A8_UNORM, 1, 1, 1, read, VK_IMAGE_ASPECT_COLOR_BIT,
                   m_blank2d, error) ||
        !makeImage(*m_renderer, VK_FORMAT_R8_UNORM, kWakeSize, kWakeSize, 1, read,
                   VK_IMAGE_ASPECT_COLOR_BIT, m_wakeMap, error) ||
        !makeImage(*m_renderer, VK_FORMAT_R8G8B8A8_UNORM, 1, 1, 1, read, VK_IMAGE_ASPECT_COLOR_BIT,
                   m_blank3d, error, VK_IMAGE_TYPE_3D))
        return false;

    // The field in half floats, through a buffer the processor writes.
    const std::vector<float> field = SeaPlan::coastField(m_coastArea);
    std::vector<uint16_t> halves(field.size());
    for (size_t i = 0; i < field.size(); ++i)
        halves[i] = toHalf(field[i]);
    const VkDeviceSize bytes = halves.size() * sizeof(uint16_t);
    VkBuffer staging = VK_NULL_HANDLE;
    VkDeviceMemory stagingMemory = VK_NULL_HANDLE;
    if (!m_renderer->makeBuffer(bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                    VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                                staging, stagingMemory, error))
        return false;
    void *mapped = nullptr;
    bool ok = vkMapMemory(m_device, stagingMemory, 0, bytes, 0, &mapped) == VK_SUCCESS;
    if (ok)
    {
        std::memcpy(mapped, halves.data(), static_cast<size_t>(bytes));
        vkUnmapMemory(m_device, stagingMemory);
        ok = m_renderer->runNow(
            [&](VkCommandBuffer commands) {
                for (Image *image : {&m_coast, &m_blank2d, &m_blank3d, &m_wakeMap})
                    imageBarrier(commands, image->image, 1, VK_IMAGE_LAYOUT_UNDEFINED,
                                 VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_NONE, 0,
                                 VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                                 VK_ACCESS_2_TRANSFER_WRITE_BIT);
                VkBufferImageCopy region{};
                region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
                region.imageExtent = {size, size, 1};
                vkCmdCopyBufferToImage(commands, staging, m_coast.image,
                                       VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
                // (the blank ones: zeros, never read while 8a leaves them unused)
                const VkClearColorValue zero{};
                const VkImageSubresourceRange all{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
                for (Image *image : {&m_blank2d, &m_blank3d, &m_wakeMap})
                    vkCmdClearColorImage(commands, image->image,
                                         VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &zero, 1, &all);
                // read by the sea's vertex shader (the coastal rollers) too
                for (Image *image : {&m_coast, &m_blank2d, &m_blank3d, &m_wakeMap})
                    imageBarrier(commands, image->image, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                 VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                                 VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                                 VK_ACCESS_2_TRANSFER_WRITE_BIT,
                                 VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT |
                                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                                 VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
            },
            error);
    }
    else
        error = "vkMapMemory failed for the coast's field";
    destroyBuffer(m_device, staging, stagingMemory);
    if (!ok)
        return false;

    // OpenGL's GL_LINEAR and GL_NEAREST, both GL_CLAMP_TO_EDGE
    VkSamplerCreateInfo sampler{};
    sampler.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    sampler.magFilter = sampler.minFilter = VK_FILTER_LINEAR;
    sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    sampler.addressModeU = sampler.addressModeV = sampler.addressModeW =
        VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    VkResult result = vkCreateSampler(m_device, &sampler, nullptr, &m_linear);
    sampler.magFilter = sampler.minFilter = VK_FILTER_NEAREST;
    if (result == VK_SUCCESS)
        result = vkCreateSampler(m_device, &sampler, nullptr, &m_nearest);
    if (result != VK_SUCCESS)
    {
        error = failed("vkCreateSampler", result);
        return false;
    }
    return true;
}

//************************************************************************
//
// * A program: its set's layout, a set and uniform buffer for each copy
//========================================================================
// Binding 0 the block of uniforms, then each sampler, as SeaGlsl::port()
// numbered them; both stages may read any of them.
bool VulkanSea::makeProgram(Program &program, SeaGlsl::Program which, int copies,
                            std::string &error)
{
    program.which = which;
    program.port = SeaGlsl::port(which);
    program.copies = copies;
    if (!program.port.error.empty())
    {
        error = "SeaGlsl::port: " + program.port.error;
        return false;
    }
    std::vector<VkDescriptorSetLayoutBinding> bindings(1 + program.port.samplers.size());
    for (size_t b = 0; b < bindings.size(); ++b)
    {
        bindings[b].binding = static_cast<uint32_t>(b);
        bindings[b].descriptorType =
            b == 0 ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        bindings[b].descriptorCount = 1;
        bindings[b].stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
        if (b > 0 && sourceOf(which, program.port.samplers[b - 1].name, 0) == kUnknown)
        {
            error = "VulkanSea: nothing for the sampler " + program.port.samplers[b - 1].name;
            return false;
        }
    }
    VkDescriptorSetLayoutCreateInfo layout{};
    layout.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    layout.bindingCount = static_cast<uint32_t>(bindings.size());
    layout.pBindings = bindings.data();
    VkResult result = vkCreateDescriptorSetLayout(m_device, &layout, nullptr, &program.setLayout);
    VkPipelineLayoutCreateInfo pipelineLayout{};
    pipelineLayout.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    pipelineLayout.setLayoutCount = 1;
    pipelineLayout.pSetLayouts = &program.setLayout;
    if (result == VK_SUCCESS)
        result = vkCreatePipelineLayout(m_device, &pipelineLayout, nullptr, &program.layout);

    const uint32_t sets = static_cast<uint32_t>(kFrames * copies);
    const uint32_t samplers = static_cast<uint32_t>(program.port.samplers.size());
    const VkDescriptorPoolSize sizes[] = {
        {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, sets},
        {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, sets * samplers}};
    VkDescriptorPoolCreateInfo pool{};
    pool.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pool.maxSets = sets;
    pool.poolSizeCount = samplers > 0 ? 2 : 1;
    pool.pPoolSizes = sizes;
    if (result == VK_SUCCESS)
        result = vkCreateDescriptorPool(m_device, &pool, nullptr, &program.pool);
    if (result != VK_SUCCESS)
    {
        error = failed("vkCreateDescriptorSetLayout / PipelineLayout / DescriptorPool", result);
        return false;
    }

    // One uniform buffer a set, kept mapped (each frame in flight its own).
    program.sets.resize(sets);
    for (Program::Set &set : program.sets)
    {
        const VkDeviceSize bytes = program.port.blockSize;
        if (!m_renderer->makeBuffer(bytes, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
                                    VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                        VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                                    set.buffer, set.memory, error))
            return false;
        void *mapped = nullptr;
        result = vkMapMemory(m_device, set.memory, 0, VK_WHOLE_SIZE, 0, &mapped);
        set.mapped = static_cast<unsigned char *>(mapped);
        VkDescriptorSetAllocateInfo allocate{};
        allocate.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        allocate.descriptorPool = program.pool;
        allocate.descriptorSetCount = 1;
        allocate.pSetLayouts = &program.setLayout;
        if (result == VK_SUCCESS)
            result = vkAllocateDescriptorSets(m_device, &allocate, &set.set);
        if (result != VK_SUCCESS)
        {
            error = failed("vkMapMemory / vkAllocateDescriptorSets", result);
            return false;
        }
        std::memset(set.mapped, 0, static_cast<size_t>(bytes));
        VkDescriptorBufferInfo info{set.buffer, 0, bytes};
        VkWriteDescriptorSet write{};
        write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        write.dstSet = set.set;
        write.dstBinding = 0;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        write.pBufferInfo = &info;
        vkUpdateDescriptorSets(m_device, 1, &write, 0, nullptr);
    }
    return true;
}

bool VulkanSea::makePipeline(Program &program, PipelineSetup shape, VkFormat colour, VkFormat depth,
                             bool depthTest, std::string &error)
{
    destroyPipeline(m_device, program.pipeline);
    program.pipelineFormat = colour;
    shape.layout = program.layout;
    shape.colorFormat = colour;
    shape.depthFormat = depth;
    shape.depthTest = depthTest;
    return VulkanResources::makePipeline(m_device, shape, program.pipeline, error);
}

//************************************************************************
//
// * The pictures, at the window's size (the reflection at half)
//========================================================================
bool VulkanSea::makePictures(VkExtent2D extent, std::string &error)
{
    const VkImageUsageFlags drawn = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    const VkImageUsageFlags depth = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    const VkImageUsageFlags read = VK_IMAGE_USAGE_SAMPLED_BIT;
    const VkImageUsageFlags from = VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    const VkImageUsageFlags to = VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    const VkImageAspectFlags c = VK_IMAGE_ASPECT_COLOR_BIT, d = VK_IMAGE_ASPECT_DEPTH_BIT;
    // (the under water and post pictures: OpenGL's width / 2, at least 2 wide)
    const VkExtent2D half{extent.width / 2 > 0 ? extent.width / 2 : 1,
                          extent.height / 2 > 0 ? extent.height / 2 : 1};
    // (a quarter: (width + 3) / 4, as OpenGL's)
    const VkExtent2D quarter{
        static_cast<uint32_t>(SeaPlan::quarterSize(static_cast<int>(extent.width))),
        static_cast<uint32_t>(SeaPlan::quarterSize(static_cast<int>(extent.height)))};
    m_scene.extent = m_copy.extent = m_material.extent = extent;
    if (!makeMirror(extent, error) ||
        !makeImage(*m_renderer, kHdrFormat, extent.width, extent.height, 1,
                   drawn | read | from | to, c, m_scene.colour, error) ||
        // (read by the god rays, step 9a)
        !makeImage(*m_renderer, m_depthFormat, extent.width, extent.height, 1, depth | from | read,
                   d, m_scene.depth, error) ||
        !makeImage(*m_renderer, kHdrFormat, extent.width, extent.height, 1, to | read, c,
                   m_copy.colour, error) ||
        !makeImage(*m_renderer, m_depthFormat, extent.width, extent.height, 1, to | read, d,
                   m_copy.depth, error) ||
        // (step 10d: the materials' picture, read by their traced reflections)
        !makeImage(*m_renderer, kMaterialFormat, extent.width, extent.height, 1, drawn | read, c,
                   m_material.colour, error) ||
        !makeUnderwaterPictures(half, error) || !makePostPictures(half, quarter, error))
        return false;
    writeSets();
    m_freshPictures = true;
    return true;
}

// The mirrored picture alone, its share of the window as Water Reflections
// says (SeaPlan::reflectionSize, as OpenGL's): made again by itself when
// only the level changes.
bool VulkanSea::makeMirror(VkExtent2D extent, std::string &error)
{
    m_mirrorDivisor = m_reflectionsPlan.divisor;
    const VkExtent2D mirror{static_cast<uint32_t>(SeaPlan::reflectionSize(
                                static_cast<int>(extent.width), m_mirrorDivisor)),
                            static_cast<uint32_t>(SeaPlan::reflectionSize(
                                static_cast<int>(extent.height), m_mirrorDivisor))};
    m_reflection.extent = mirror;
    return makeImage(*m_renderer, kHdrFormat, mirror.width, mirror.height, 1,
                     VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                     VK_IMAGE_ASPECT_COLOR_BIT, m_reflection.colour, error) &&
           makeImage(*m_renderer, m_depthFormat, mirror.width, mirror.height, 1,
                     VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, VK_IMAGE_ASPECT_DEPTH_BIT,
                     m_reflection.depth, error);
}

void VulkanSea::dropPicture(Picture &picture)
{
    destroyImage(m_device, picture.colour);
    destroyImage(m_device, picture.depth);
    picture.extent = VkExtent2D{};
}

void VulkanSea::dropPictures()
{
    for (Picture *picture :
         {&m_reflection, &m_scene, &m_copy, &m_shaftNear, &m_shaftFar, &m_rays, &m_raysAcross,
          &m_bloom, &m_bloomAcross, &m_murk, &m_murkAcross, &m_material})
    {
        dropPicture(*picture);
    }
}

// Every set's samplers, the pictures as they now are (after they are made
// again for a new size). All are read in SHADER_READ_ONLY_OPTIMAL: the
// barriers in prepare() leave them so before they are read.
void VulkanSea::writeSets()
{
    m_sunMaps = m_sun->mapsMade(); // (the sun's maps as they are now)
    ++m_setWrites;
    for (Program *program :
         {&m_sky, &m_water, &m_tonemap, &m_shaftMap, &m_shafts, &m_shaftBlur, &m_fog, &m_particles,
          &m_bright, &m_blur, &m_murkCopy, &m_godRays, &m_ssao, &m_aoApply, &m_wet, &m_materials})
        for (size_t index = 0; index < program->sets.size(); ++index)
            for (size_t s = 0; s < program->port.samplers.size(); ++s)
            {
                const Program::Set &set = program->sets[index];
                const int copy = static_cast<int>(index) % program->copies;
                VkDescriptorImageInfo image{m_linear, VK_NULL_HANDLE,
                                            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
                switch (sourceOf(program->which, program->port.samplers[s].name, copy))
                {
                case kCoast:
                    image.imageView = m_coast.view;
                    break;
                case kBlank2d:
                    image.imageView = m_blank2d.view;
                    break;
                case kWakeMap:
                    image.imageView = m_wakeMap.view;
                    break;
                case kBlank3d:
                    image.imageView = m_blank3d.view;
                    break;
                case kCopyColour:
                    image.imageView = m_copy.colour.view;
                    break;
                case kCopyDepth:
                    image.sampler = m_nearest;
                    image.imageView = m_copy.depth.view;
                    break;
                case kReflectionColour:
                    image.imageView = m_reflection.colour.view;
                    break;
                case kShadowMap: // the sun's fine map, with its comparing sampler
                    image.sampler = m_sun->sampler();
                    image.imageView = m_sun->fineView();
                    break;
                case kSceneColour:
                    image.imageView = m_scene.colour.view;
                    break;
                case kHeights: // (writeWaveSet() puts the waves' in each frame)
                    image.imageView = m_blank3d.view;
                    break;
                case kWaveGrid:
                    image.imageView = m_blank2d.view;
                    break;
                case kShaftNear:
                    image.imageView = m_shaftNear.colour.view;
                    break;
                case kShaftFar:
                    image.imageView = m_shaftFar.colour.view;
                    break;
                case kRays:
                    image.imageView = m_rays.colour.view;
                    break;
                case kRaysAcross:
                    image.imageView = m_raysAcross.colour.view;
                    break;
                case kFarShadowMap:
                    image.sampler = m_sun->sampler();
                    image.imageView = m_sun->hasCoarseMap() ? m_sun->farView() : m_sun->fineView();
                    break;
                case kSceneDepth:
                    image.sampler = m_nearest;
                    image.imageView = m_scene.depth.view;
                    break;
                case kBloom:
                    image.imageView = m_bloom.colour.view;
                    break;
                case kBloomAcross:
                    image.imageView = m_bloomAcross.colour.view;
                    break;
                case kMurk:
                    image.imageView = m_murk.colour.view;
                    break;
                case kMurkAcross:
                    image.imageView = m_murkAcross.colour.view;
                    break;
                case kMaterial: // (OpenGL's: GL_NEAREST)
                    image.sampler = m_nearest;
                    image.imageView = m_material.colour.view;
                    break;
                case kUnknown:
                    break;
                }
                VkWriteDescriptorSet write{};
                write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
                write.dstSet = set.set;
                write.dstBinding = static_cast<uint32_t>(s + 1);
                write.descriptorCount = 1;
                write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
                write.pImageInfo = &image;
                vkUpdateDescriptorSets(m_device, 1, &write, 0, nullptr);
            }
}

// The waves' pictures in this frame's sets for the sea and the water on
// land (the second copy): the grid's changes
// each step (its two pictures take turns), and either may not be made yet.
// This frame's set is not in use (its fence was waited for), so it can be
// written now.
void VulkanSea::writeWaveSet(int frame)
{
    for (int copy = 0; copy < m_water.copies; ++copy)
        writeWaveSet(m_water.sets[static_cast<size_t>(frame * m_water.copies + copy)]);
}

void VulkanSea::writeWaveSet(const Program::Set &set)
{
    for (size_t s = 0; s < m_water.port.samplers.size(); ++s)
    {
        const Source source = sourceOf(SeaGlsl::Program::Water, m_water.port.samplers[s].name, 0);
        if (source != kHeights && source != kWaveGrid)
            continue;
        VkDescriptorImageInfo image{m_linear, VK_NULL_HANDLE,
                                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        if (source == kHeights)
        {
            image.imageView = m_waves.heightView();
            image.sampler = m_waves.heightSampler();
            if (image.imageView == VK_NULL_HANDLE)
            {
                image.imageView = m_blank3d.view;
                image.sampler = m_linear;
            }
        }
        else
        {
            // the grid's pictures stay in GENERAL (the compute shaders
            // write them too)
            image.imageView = m_waves.gridView();
            image.sampler = m_waves.gridSampler();
            image.imageLayout = VK_IMAGE_LAYOUT_GENERAL;
            if (image.imageView == VK_NULL_HANDLE)
            {
                image.imageView = m_blank2d.view;
                image.sampler = m_linear;
                image.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            }
        }
        VkWriteDescriptorSet write{};
        write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        write.dstSet = set.set;
        write.dstBinding = static_cast<uint32_t>(s + 1);
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        write.pImageInfo = &image;
        vkUpdateDescriptorSets(m_device, 1, &write, 0, nullptr);
    }
}

//************************************************************************
//
// * The sea's meshes: SeaPlan's quads and its finer mesh, as triangles
//========================================================================
namespace
{
bool makeSeaMesh(VulkanRenderer &renderer, const std::vector<float> &vertices,
                 const std::vector<uint32_t> &indices, VkBuffer &vertexBuffer,
                 VkDeviceMemory &vertexMemory, VkBuffer &indexBuffer, VkDeviceMemory &indexMemory,
                 std::string &error)
{
    return deviceBuffer(renderer, vertices.data(), vertices.size() * sizeof(float),
                        VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                        VK_PIPELINE_STAGE_2_VERTEX_ATTRIBUTE_INPUT_BIT,
                        VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT, vertexBuffer, vertexMemory, error) &&
           deviceBuffer(renderer, indices.data(), indices.size() * sizeof(uint32_t),
                        VK_BUFFER_USAGE_INDEX_BUFFER_BIT, VK_PIPELINE_STAGE_2_INDEX_INPUT_BIT,
                        VK_ACCESS_2_INDEX_READ_BIT, indexBuffer, indexMemory, error);
}
} // namespace

bool VulkanSea::makeMesh(float waterLevel, std::string &error)
{
    for (Mesh *mesh : {&m_coarseMesh, &m_fineMesh})
    {
        destroyBuffer(m_device, mesh->vertices, mesh->vertexMemory);
        destroyBuffer(m_device, mesh->indices, mesh->indexMemory);
        *mesh = Mesh();
    }
    m_hasMesh = false;

    // The quads (the Gerstner waves'), each as two triangles, split along
    // the diagonal from its second to its fourth corner: 0 1 3, 1 2 3, as
    // Mesa splits OpenGL's GL_QUADS (the waves bend a quad, and the split
    // shows in its shape). Their cells' widths are not read: 0.
    const std::vector<float> corners = SeaPlan::surfaceQuads(waterLevel);
    const uint32_t quads = static_cast<uint32_t>(corners.size() / 12);
    std::vector<float> vertices;
    vertices.reserve(corners.size() / 3 * 4);
    for (size_t i = 0; i + 2 < corners.size(); i += 3)
        vertices.insert(vertices.end(), {corners[i], corners[i + 1], corners[i + 2], 0.0f});
    std::vector<uint32_t> indices;
    indices.reserve(static_cast<size_t>(quads) * 6);
    for (uint32_t q = 0; q < quads; ++q)
        for (uint32_t corner : {0u, 1u, 3u, 1u, 2u, 3u})
            indices.push_back(q * 4 + corner);
    if (!makeSeaMesh(*m_renderer, vertices, indices, m_coarseMesh.vertices,
                     m_coarseMesh.vertexMemory, m_coarseMesh.indices, m_coarseMesh.indexMemory,
                     error))
        return false;
    m_coarseMesh.indexCount = static_cast<uint32_t>(indices.size());
    m_coarseMesh.quads = static_cast<int>(quads);

    // The finer mesh: OpenGL draws each row as a triangle strip, whose
    // triangles are its vertices i, i + 1, i + 2, the odd ones as
    // i + 1, i, i + 2 (here as a list, in the same order), then
    // the skirts as quads, split as above.
    const SeaPlan::FineSurface fine = SeaPlan::fineSurface(waterLevel);
    indices.clear();
    uint32_t first = 0;
    for (int row = 0; row < fine.rows; ++row)
    {
        for (uint32_t i = 0; i + 2 < static_cast<uint32_t>(fine.rowVertices); ++i)
        {
            // (every other one turned round, as a strip does, so all of
            // them face the same way)
            const bool odd = (i & 1u) != 0;
            for (uint32_t corner : {odd ? 1u : 0u, odd ? 0u : 1u, 2u})
                indices.push_back(first + i + corner);
        }
        first += static_cast<uint32_t>(fine.rowVertices);
    }
    for (int q = 0; q < fine.quads; ++q)
        for (uint32_t corner : {0u, 1u, 3u, 1u, 2u, 3u})
            indices.push_back(first + static_cast<uint32_t>(q) * 4 + corner);
    if (!makeSeaMesh(*m_renderer, fine.vertices, indices, m_fineMesh.vertices,
                     m_fineMesh.vertexMemory, m_fineMesh.indices, m_fineMesh.indexMemory, error))
        return false;
    m_fineMesh.indexCount = static_cast<uint32_t>(indices.size());
    m_fineMesh.quads = static_cast<int>(indices.size() / 6);

    m_meshLevel = waterLevel;
    m_hasMesh = true;
    return true;
}

//************************************************************************
//
// * Each frame
//========================================================================
void VulkanSea::set(const float glProjection[16], const float glView[16], float waterLevel,
                    float time)
{
    std::memcpy(m_projection, glProjection, sizeof(m_projection));
    std::memcpy(m_view, glView, sizeof(m_view));
    m_waterLevel = waterLevel;
    m_time = time;
    float invView[16];
    if (!invert(m_view, invView))
        identity(invView);
    for (int k = 0; k < 3; ++k)
        m_eye[k] = invView[12 + k];
    // (as OpenGL's: only with Water on, and never from the top view)
    m_underwater = m_on && !SeaPlan::orthographic(glProjection) && m_eye[1] < waterLevel;
    // The camera mirrored in the water: y -> 2 h - y, then the view.
    float mirror[16];
    identity(mirror);
    mirror[5] = -1.0f;
    mirror[13] = 2.0f * waterLevel;
    multiply(m_view, mirror, m_mirrorView);
    const float mirrored[3] = {m_eye[0], 2.0f * waterLevel - m_eye[1], m_eye[2]};
    if (m_sun)
    {
        m_sun->setPass(VulkanSun::kReflectionPass, mirrored, waterLevel);
        // (step 10d: the scene's materials traced on it afterwards, but
        // never from under the water, nor from above, as OpenGL's; and only
        // with the pass to trace them)
        const bool traceable = m_materials.pipeline != VK_NULL_HANDLE && !m_underwater &&
                               !SeaPlan::orthographic(glProjection);
        m_sun->setPass(VulkanSun::kScenePass, m_eye, -1e9f, traceable);
    }
}

// (ADR 0037: by rays the sea needs it only for the streaks the shore's lamps
// draw on it at night)
bool VulkanSea::mirrorRead() const
{
    return m_reflectionsPlan.mirror && !m_skyMapped &&
           (!waterByRays() || m_sun->plan().sky.night > 0.0f);
}

// Every program's uniforms for this frame (SeaUniforms, as PostEffects'):
// the sky's and the sea's here, the others' beside what draws them.
void VulkanSea::fillUniforms(int frame)
{
    const SunLight::Plan &plan = m_sun->plan();
    SeaUniforms::Frame scene = SeaUniforms::frame(
        plan.sky, m_projection, m_view, static_cast<int>(m_scene.extent.width),
        static_cast<int>(m_scene.extent.height), m_time, m_waterLevel, m_underwater);
    scene.coast[0] = m_coastArea.x;
    scene.coast[1] = m_coastArea.z;
    scene.coast[2] = m_coastArea.span;
    scene.coast[3] = 1.0f / static_cast<float>(m_coastArea.size);
    scene.tunnel = m_sun->frame().tunnel;
    scene.dryEye = m_sun->frame().dryEye;
    scene.wake = m_wake;
    scene.era = m_era;
    // the reflection's sky, the scene's
    SeaUniforms::sky(block(m_sky, frame, 0), plan.sky, m_projection, m_mirrorView, m_time,
                     m_cloudsPlan);
    SeaUniforms::sky(block(m_sky, frame, 1), plan.sky, m_projection, m_view, m_time, m_cloudsPlan);

    float vulkanProjection[16], x, z;
    depthZeroToOne(m_projection, vulkanProjection);
    SeaPlan::gridCentre(scene.invView, m_waterLevel, SeaPlan::orthographic(m_projection), x, z);
    SeaPlan::snapCentre(fineMesh(), x, z);
    const WaterWaves::SurfaceUniforms waves = m_waves.uniforms();
    SeaUniforms::Water water;
    // How hard it rains (step 8e): the sun's frame's (LightingFrame::rain,
    // which greys the sky as SunLight::plan has it)
    water.rain = plan.sky.overcast;
    water.shadowsOn = m_sun->shadowPasses() > 0;
    water.traced = m_reflectionsPlan.screenSpace || waterByRays(); // (ADR 0037: or by rays)
    water.mirrored = mirrorRead();
    water.skyMapped = m_skyMapped;
    water.clouds = m_cloudsPlan;
    for (int copy = 0; copy < 2; ++copy) // the sea, the water on land
    {
        const Block to = block(m_water, frame, copy);
        to.floats("glProjectionMatrix", vulkanProjection, 16);
        to.floats("glModelViewMatrix", m_view, 16);
        SeaUniforms::waterGrid(to, x, z);
        SeaUniforms::waves(to, waves);
        water.island = copy == 1;
        SeaUniforms::water(to, scene, plan, water);
    }
    if (m_underwater)
        fillUnderwater(frame, scene);
    fillPost(frame, scene);
}

//************************************************************************
//
// * What a frame needs made first, at the window's size and the settings
//   given: the pictures it is drawn into, the sea's mesh, the waves'
//   pictures. Nothing to do from then on, until one of them changes.
//========================================================================
bool VulkanSea::ready(VkExtent2D window, float waterLevel)
{
    if (!on() || m_sky.pipeline == VK_NULL_HANDLE || m_water.pipeline == VK_NULL_HANDLE)
        return false;
    if (window.width == 0 || window.height == 0)
        return false;
    // (Render Scale: the pictures smaller than the window, record()'s tone
    // map stretching the scene's over it through the linear sampler)
    VkExtent2D extent{static_cast<uint32_t>(
                          RenderPlan::renderSize(static_cast<int>(window.width), m_renderScale)),
                      static_cast<uint32_t>(
                          RenderPlan::renderSize(static_cast<int>(window.height), m_renderScale))};
    if (m_dlss.ready(*m_renderer, m_sample > 0 ? 0 : m_dlssMode,
                     m_dlssMode == VulkanDlss::motionOnly ? extent : window))
        extent = m_dlss.input();
    std::string error;
    if (extent.width != m_scene.extent.width || extent.height != m_scene.extent.height)
    {
        // a new size: the old pictures may still be read by frames in flight
        m_renderer->waitIdle();
        dropPictures();
        if (!makePictures(extent, error))
        {
            dropPictures();
            m_error = "No sea pictures: " + error;
            return false;
        }
    }
    else if (m_reflectionsPlan.mirror && m_mirrorDivisor != m_reflectionsPlan.divisor)
    {
        // the mirrored picture's share (Water Reflections): that picture
        // alone made again (with Off it is not drawn and keeps its size),
        // the sets that read it written again
        m_renderer->waitIdle();
        dropPicture(m_reflection);
        if (!makeMirror(extent, error))
        {
            dropPictures();
            m_error = "No sea pictures: " + error;
            return false;
        }
        writeSets();
    }
    else if (m_sunMaps != m_sun->mapsMade())
    {
        // the sun's maps made again (Shadows, VulkanSun::setShadowSizes),
        // maybe in a frame this skipped: frames in flight may still read
        // the sets
        m_renderer->waitIdle();
        writeSets();
    }
    if (!m_hasMesh || m_meshLevel != waterLevel)
    {
        m_renderer->waitIdle();
        if (!makeMesh(waterLevel, error))
        {
            m_error = "No sea mesh: " + error;
            return false;
        }
    }
    m_error.clear();
    // (the waves' the first time a model needs them; with Water off none)
    if (m_on)
        m_waves.ready();
    for (Drawer *drawer : m_drawers)
        if (drawer)
            drawer->readyScene(kHdrFormat, m_depthFormat);
    // (ADR 0037: why they cannot be made is kept, and not tried again)
    if (m_wantRays && m_sun->mirrorsOn() && m_rayError.empty())
        makeRayPipelines(m_rayError);
    m_sun->readyLight(extent);
    if (m_sample > 0 && m_averageError.empty())
        m_average.ready(extent, m_averageError);
    readyTonemap();
    return true;
}

// The last pass draws into the window: a pipeline for its colour format.
void VulkanSea::readyTonemap()
{
    const VkFormat format = m_renderer->colorFormat();
    if (format == m_tonemap.pipelineFormat)
        return;
    if (m_tonemap.pipeline != VK_NULL_HANDLE)
        m_renderer->waitIdle();
    std::string error;
    // (and the scene's depth into the window's, whatever is there: tonemap.frag)
    PipelineSetup tone = quadShape(SpirV::tonemapVert, sizeof(SpirV::tonemapVert),
                                   SpirV::tonemapFrag, sizeof(SpirV::tonemapFrag));
    tone.depthCompare = VK_COMPARE_OP_ALWAYS;
    if (makePipeline(m_tonemap, tone, format, m_renderer->depthFormat(), true, error))
        m_toneError.clear();
    else
        m_toneError = "No tone mapping: " + error;
}

// What has been woken since the last frame, onto the card.
void VulkanSea::fillWakeMap(VkCommandBuffer commands, int frame)
{
    if (!m_wake.on || !m_wake.painted || m_wake.version == m_wakeVersion ||
        m_wake.size != static_cast<int>(kWakeSize))
        return;
    constexpr VkDeviceSize kBytes = kWakeSize * kWakeSize;
    if (m_wakeBuffers.empty())
    {
        m_wakeBuffers.assign(static_cast<size_t>(kFrames), VK_NULL_HANDLE);
        m_wakeMemory.assign(static_cast<size_t>(kFrames), VK_NULL_HANDLE);
        m_wakeMapped.assign(static_cast<size_t>(kFrames), nullptr);
    }
    const auto at = static_cast<size_t>(frame);
    if (!m_wakeMapped[at])
    {
        std::string error; // (without it the map only stays as it is)
        if (!m_renderer->makeBuffer(kBytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                                    VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                        VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                                    m_wakeBuffers[at], m_wakeMemory[at], error) ||
            vkMapMemory(m_device, m_wakeMemory[at], 0, kBytes, 0, &m_wakeMapped[at]) != VK_SUCCESS)
        {
            m_wakeMapped[at] = nullptr;
            return;
        }
    }
    std::memcpy(m_wakeMapped[at], m_wake.painted, static_cast<size_t>(kBytes));
    m_wakeVersion = m_wake.version;
    imageBarrier(commands, m_wakeMap.image, 1, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                 VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                 VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                 VK_ACCESS_2_TRANSFER_WRITE_BIT);
    VkBufferImageCopy region{};
    region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.imageExtent = {kWakeSize, kWakeSize, 1};
    vkCmdCopyBufferToImage(commands, m_wakeBuffers[at], m_wakeMap.image,
                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
    imageBarrier(commands, m_wakeMap.image, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                 VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                 VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                 VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
}

bool VulkanSea::prepare(VkCommandBuffer commands, int frame)
{
    m_prepared[frame] = false;
    m_drew = false;
    m_sceneDraws = 0;
    m_skyBehindDrawn = false;
    m_particlesDrawn = m_underwaterPasses = 0;
    m_landWaterDraws = 0;
    m_landWaterCopied = false;
    m_bloomPasses = m_murkPasses = 0;
    m_godRaysDrawn = false;
    m_mirrorDrawn = false;
    m_aoPasses = 0;
    m_wetDrawn = false;
    m_rainDrawn = m_seeThroughDraws = 0;
    m_materialPasses = 0;
    m_firstScene = true;
    if (!ready(m_renderer->extent(), m_waterLevel))
        return false;
    const VkExtent2D extent = m_scene.extent;

    float projection[16];
    std::memcpy(projection, m_projection, sizeof(projection));
    if (m_dlss.active())
        m_dlss.jitter(m_projection, m_view);

    // 0. the waves (ready() has made their pictures): the wave equation's
    // passes due now, round where the camera looks (OpenGL:
    // WaterSurface::simulate in drawWater;
    // its own frame buffers, so before or after the scene is the same);
    // with Water off none (the water on land reads neither)
    if (m_on)
    {
        float invView[16], x, z;
        if (!invert(m_view, invView))
            identity(invView);
        SeaPlan::gridCentre(invView, m_waterLevel, SeaPlan::orthographic(m_projection), x, z);
        m_waves.record(commands, m_time, x, z);
    }
    writeWaveSet(frame);
    // (before the uniforms: the traced reflections' are filled only then)
    m_traced = m_sun->materialsTraced();
    // ADR 0037: rays, where the sun built a scene for them this frame
    m_raysTraced = m_wantRays && m_sun->mirrorsOn() && !m_underwater &&
                   !SeaPlan::orthographic(m_projection) && m_rayError.empty() &&
                   makeRayPipelines(m_rayError);
    fillUniforms(frame);
    fillWakeMap(commands, frame);
    // pictures made anew that may be read before they are drawn into (the
    // last pass reads the bloom and the rays even when this frame draws
    // neither, the sea the glow): black, and readable
    if (m_freshPictures)
    {
        for (Picture *picture : {&m_bloom, &m_rays, &m_murk})
            clearPicture(commands, *picture);
        m_freshPictures = false;
    }

    // 1. the reflection (OpenGL: beginReflection to endReflection), then
    // read by the sea (with Water off only cleared: the water on land's
    // shader still names it). F3 times each phase as OpenGL's drawAdvanced
    // does (step 10j): the reflection only when it is drawn (not under
    // the water, nor with Reflect: Sky, which only clears it).
    {
        m_mirrorDrawn = m_on && !m_underwater && mirrorRead();
        const VulkanRenderer::TimeScope timed(m_mirrorDrawn ? m_renderer : nullptr, commands,
                                              PerfStage::Reflection);
        drawScene(commands, frame, VulkanSun::kReflectionPass, m_reflection);
    }
    imageBarrier(commands, m_reflection.colour.image, 1, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                 VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                 VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                 VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                 VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);

    // 1b. ADR 0037: the light from all round on what the scene will show,
    // traced (not under the water, where the sea's own light is, nor for the
    // Top camera)
    m_lightTraced = m_sun->traceLight(commands, frame, m_projection, m_view, extent,
                                      !m_underwater && !SeaPlan::orthographic(m_projection));

    // 2. the scene (beginScene, drawSky, the ground and the objects)
    {
        const VulkanRenderer::TimeScope timed(m_renderer, commands, PerfStage::Scene);
        drawScene(commands, frame, VulkanSun::kScenePass, m_scene);
    }

    // 2b. the ambient occlusion multiplied into it (applySSAO), the wet
    // ground over it (applyWetGround), then under the water the specks
    // and bubbles (drawParticles; in a rendering of their own: the
    // scene's draws into the materials' picture too, theirs not). From
    // here to the window (record()) F3's Post, as OpenGL's.
    const VulkanRenderer::TimeScope post(m_renderer, commands, PerfStage::Post);
    if (m_sample == 0) // (Path Tracing finds the corners' dark by itself)
        drawAmbientOcclusion(commands, frame);
    drawWetGround(commands, frame);
    // Keep the underwater passes: the cutouts in RealmLand's SEA_GLASS
    // leave the depth of what is visible through them for fog and shafts.
    if (m_underwater && !m_sun->frame().dryEye)
        drawParticlesOver(commands, frame);

    // 3. its colour and depth copied for the sea to look through
    // (copyScene: glBlitFramebuffer), and at night the glow under the sea
    // made from the copy (step 9a); with Water off neither
    if (m_on)
    {
        copyScene(commands);
        drawMurk(commands, frame);
    }

    // 4. the sea over the scene, with the depth test (drawWater)
    VkRenderingAttachmentInfo colour{};
    colour.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    colour.imageView = m_scene.colour.view;
    colour.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    colour.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    colour.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    // (and the materials' picture, kept for their traced reflections only
    // when they are traced: OpenGL's coverMaterials, the water's colour
    // over what the scene left there)
    VkRenderingAttachmentInfo pictures[2] = {colour, colour};
    pictures[1].imageView = m_material.colour.view;
    if (!m_traced)
    {
        pictures[1].loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        pictures[1].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    }
    VkRenderingAttachmentInfo depth = colour;
    depth.imageView = m_scene.depth.view;
    depth.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
    // only when some pond, stream or fall is in view: else neither the
    // copy of the picture for it nor the depth kept for that copy
    float glClip[16];
    multiply(m_projection, m_view, glClip);
    bool landWater = false;
    for (Drawer *drawer : m_drawers)
        landWater = landWater || (drawer && drawer->hasLandWater(glClip));
    // (read after the sea only when copied again: for the water on land,
    // and under the water for the fog, and for the materials' traced
    // reflections, 10d; or by the god rays, step 9a; or tested by the
    // rain, 9c)
    // Tonemap still writes the depth for world-space HUD occlusion when
    // Expedition has disabled the legacy wake sampler.
    const bool readDepth = m_rayPlan.drawn || m_wake.on || m_era.on || m_dlss.active();
    const bool rain = m_rainWanted > 0 && m_rainLines != VK_NULL_HANDLE;
    depth.storeOp = m_underwater || landWater || readDepth || rain || m_traced
                        ? VK_ATTACHMENT_STORE_OP_STORE
                        : VK_ATTACHMENT_STORE_OP_DONT_CARE;
    VkRenderingInfo rendering{};
    rendering.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    rendering.renderArea = {{0, 0}, extent};
    rendering.layerCount = 1;
    rendering.colorAttachmentCount = 2;
    rendering.pColorAttachments = pictures;
    rendering.pDepthAttachment = &depth;
    const VkViewport viewport{
        0.0f, 0.0f, static_cast<float>(extent.width), static_cast<float>(extent.height),
        0.0f, 1.0f};
    const VkRect2D scissor{{0, 0}, extent};
    m_seaQuads = 0;
    if (m_on)
    {
        const VulkanRenderer::TimeScope water(m_renderer, commands, PerfStage::Water);
        materialBarrier(commands);
        vkCmdBeginRendering(commands, &rendering);
        vkCmdSetViewport(commands, 0, 1, &viewport);
        vkCmdSetScissor(commands, 0, 1, &scissor);
        bindProgram(commands, frame, m_water, 0, m_water.pipeline,
                    waterByRays() ? m_water.rayPipeline : VK_NULL_HANDLE);
        const Mesh &mesh = fineMesh() ? m_fineMesh : m_coarseMesh;
        m_seaQuads = mesh.quads;
        const VkDeviceSize offset = 0;
        vkCmdBindVertexBuffers(commands, 0, 1, &mesh.vertices, &offset);
        vkCmdBindIndexBuffer(commands, mesh.indices, 0, VK_INDEX_TYPE_UINT32);
        vkCmdDrawIndexed(commands, mesh.indexCount, 1, 0, 0, 0);
        vkCmdEndRendering(commands);
    }

    // 5. the water on land (drawSurfaceWater): the scene copied again
    // first, the sea in it, so the ponds and streams see the sea through
    // them too; drawn as the sea is, with the second copy of its uniforms
    // (uIsland) and the depth tested less or equal
    if (landWater && m_landWater != VK_NULL_HANDLE)
    {
        const VulkanRenderer::TimeScope water(m_renderer, commands, PerfStage::Water);
        // With the eye in it (a fall, a pond) the faces seen from outside
        // come first, the others with those in the picture they look through:
        // a fall is seen from under the pond beside it.
        bool within = false;
        for (Drawer *drawer : m_drawers)
            within = within || (drawer && drawer->roundLandWater(m_eye));
        for (int side = 0; side < (within ? 2 : 1); ++side)
        {
            copyScene(commands);
            m_landWaterCopied = true;
            depth.storeOp = (within && side == 0) || m_underwater || readDepth || rain || m_traced
                                ? VK_ATTACHMENT_STORE_OP_STORE
                                : VK_ATTACHMENT_STORE_OP_DONT_CARE;
            materialBarrier(commands);
            vkCmdBeginRendering(commands, &rendering);
            vkCmdSetViewport(commands, 0, 1, &viewport);
            vkCmdSetScissor(commands, 0, 1, &scissor);
            bindProgram(commands, frame, m_water, 1, m_landWater,
                        waterByRays() ? m_landWaterRays : VK_NULL_HANDLE);
            vkCmdSetCullMode(commands, !within     ? VK_CULL_MODE_NONE
                                       : side == 0 ? VK_CULL_MODE_BACK_BIT
                                                   : VK_CULL_MODE_FRONT_BIT);
            // (the sea's pictures keep OpenGL's rows: VulkanTerrain::frontOf)
            vkCmdSetFrontFace(commands, BlockMesh::counterClockwiseFront(m_view, m_projection)
                                            ? VK_FRONT_FACE_CLOCKWISE
                                            : VK_FRONT_FACE_COUNTER_CLOCKWISE);
            for (Drawer *drawer : m_drawers)
                if (drawer && drawer->hasLandWater(glClip))
                    m_landWaterDraws += drawer->recordLandWater(commands, glClip);
            vkCmdEndRendering(commands);
        }
    }

    // 5a. the special materials' reflections traced on the scene, the
    // water in it (applyMaterialReflections: after the water, so the rails
    // over the sea mirror the sea, not the sea bed under it)
    drawMaterialReflections(commands, frame);

    // 5b. the rain's streaks (drawRain), tested against everything, the
    // sea and the ponds included
    if (rain)
    {
        beginOverScene(commands);
        recordRain(commands, frame);
        vkCmdEndRendering(commands);
    }

    // 6. under the water: the shafts and the fog (applyUnderwater)
    if (m_underwater)
        drawUnderwater(commands, frame);

    // then read by the bloom and the last pass, in the window's rendering
    imageBarrier(commands, m_scene.colour.image, 1, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                 VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                 VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                 VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                 VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    // 6b. ADR 0037, stage 4: the average of this picture and those before it
    // in its place (Path Tracing; a failure is not tried again every frame)
    if (m_sample > 0 && m_averageError.empty())
        m_average.add(commands, frame, m_scene.colour, extent, m_sample, m_averageError);

    // 7. the bloom and the god rays (finish()); the rays read the depth too
    // (the sea's and the ponds' in it: kept above), so it changes from
    // being tested to being read
    // (always: the last pass has it among its pictures, though it reads it
    // only while some of a map sleeps)
    imageBarrier(
        commands, m_scene.depth.image, 1, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
        VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
        VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
        VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, VK_IMAGE_ASPECT_DEPTH_BIT);
    drawBloom(commands, frame);
    std::memcpy(m_projection, projection, sizeof(projection));
    // Only this frame's set is safe to change. Restore it on the first
    // ordinary frame after DLSS, including after a failed evaluation.
    VkImageView result = VK_NULL_HANDLE;
    if (m_dlss.active())
        result = m_dlss.evaluate(commands, frame, m_scene.colour, m_scene.depth, m_depthFormat,
                                 m_nearest, [&](const VulkanDlss::Motion &motion) {
                                     for (Drawer *drawer : m_drawers)
                                         if (drawer)
                                             drawer->recordMotion(motion);
                                 });
    if (result || m_reconstructed[frame])
    {
        VkDescriptorImageInfo image{m_linear, result ? result : m_scene.colour.view,
                                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkWriteDescriptorSet write{};
        write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        write.dstSet = m_tonemap.sets[static_cast<size_t>(frame)].set;
        write.dstBinding = 1; // tonemap.frag uScene
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        write.pImageInfo = &image;
        vkUpdateDescriptorSets(m_device, 1, &write, 0, nullptr);
        m_reconstructed[frame] = result != VK_NULL_HANDLE;
    }
    m_prepared[frame] = true;
    m_drew = true;
    return true;
}

// The scene's colour and depth copied (OpenGL's glBlitFramebuffer). Each
// picture's use changes, each change with its barrier: the scene's from
// drawn to copied from, the copy's from read (last frame's sea, or this
// frame's) to copied into.
void VulkanSea::copyScene(VkCommandBuffer commands)
{
    const VkExtent2D extent = m_scene.extent;
    const VkImageAspectFlags depthAspect = VK_IMAGE_ASPECT_DEPTH_BIT;
    const VkPipelineStageFlags2 tests =
        VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
    const VkAccessFlags2 depthUse = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
                                    VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    imageBarrier(commands, m_scene.colour.image, 1, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                 VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                 VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                 VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_COPY_BIT,
                 VK_ACCESS_2_TRANSFER_READ_BIT);
    imageBarrier(commands, m_scene.depth.image, 1, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
                 VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, tests,
                 VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_COPY_BIT,
                 VK_ACCESS_2_TRANSFER_READ_BIT, depthAspect);
    imageBarrier(commands, m_copy.colour.image, 1, VK_IMAGE_LAYOUT_UNDEFINED,
                 VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                 VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
    imageBarrier(commands, m_copy.depth.image, 1, VK_IMAGE_LAYOUT_UNDEFINED,
                 VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                 VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, depthAspect);
    VkImageCopy region{};
    region.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.dstSubresource = region.srcSubresource;
    region.extent = {extent.width, extent.height, 1};
    vkCmdCopyImage(commands, m_scene.colour.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                   m_copy.colour.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
    region.srcSubresource.aspectMask = region.dstSubresource.aspectMask = depthAspect;
    vkCmdCopyImage(commands, m_scene.depth.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                   m_copy.depth.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
    imageBarrier(commands, m_copy.colour.image, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                 VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_COPY_BIT,
                 VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                 VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    imageBarrier(commands, m_copy.depth.image, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                 VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_COPY_BIT,
                 VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                 VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, depthAspect);
    // (back to being drawn into: the copy only read them, so the sea's
    // drawing waits for the copy to finish, no memory to make visible)
    imageBarrier(commands, m_scene.colour.image, 1, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                 VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_COPY_BIT, 0,
                 VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                 VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
    imageBarrier(commands, m_scene.depth.image, 1, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                 VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_COPY_BIT, 0, tests,
                 depthUse, depthAspect);
}

// One of the two pictures of the scene: cleared, the sky, then the
// drawers. Last frame's uses of the picture (read by the sea or the last
// pass, copied from) end before this frame's drawing starts.
void VulkanSea::drawScene(VkCommandBuffer commands, int frame, int pass, Picture &target)
{
    const bool reflection = pass == VulkanSun::kReflectionPass;
    const VkPipelineStageFlags2 tests =
        VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
    imageBarrier(commands, target.colour.image, 1, VK_IMAGE_LAYOUT_UNDEFINED,
                 VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COPY_BIT |
                     (m_dlss.active() ? VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT : 0),
                 0, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                 VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
    // (the scene's depth: last frame's god rays may still read it, step 9a)
    imageBarrier(commands, target.depth.image, 1, VK_IMAGE_LAYOUT_UNDEFINED,
                 VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
                 tests | VK_PIPELINE_STAGE_2_COPY_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT |
                     (m_dlss.active()
                          ? VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_BLIT_BIT
                          : 0),
                 VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, tests,
                 VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
                     VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                 VK_IMAGE_ASPECT_DEPTH_BIT);
    // (the materials' picture: last frame's traced reflections may still
    // read it, the reflection's drawing into its corner may still write)
    imageBarrier(
        commands, m_material.colour.image, 1, VK_IMAGE_LAYOUT_UNDEFINED,
        VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
        VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
        VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);

    // cleared to black and the far end, as OpenGL's glClear
    VkRenderingAttachmentInfo colour{};
    colour.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    colour.imageView = target.colour.view;
    colour.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    colour.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    colour.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    colour.clearValue.color.float32[3] = 1.0f;
    // Step 10d: the materials' picture drawn into at once, cleared to
    // nothing (OpenGL's beginMaterials: 0, after the sky, which writes
    // none). Every pipeline drawn here names it (PipelineSetup::
    // secondFormat): kept only in the scene, and only when traced; the
    // reflection draws into its corner and keeps nothing.
    VkRenderingAttachmentInfo pictures[2] = {colour, colour};
    pictures[1].imageView = m_material.colour.view;
    pictures[1].clearValue.color.float32[3] = 0.0f;
    pictures[1].storeOp =
        !reflection && m_traced ? VK_ATTACHMENT_STORE_OP_STORE : VK_ATTACHMENT_STORE_OP_DONT_CARE;
    VkRenderingAttachmentInfo depth{};
    depth.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    depth.imageView = target.depth.view;
    depth.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
    depth.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    // (the scene's is copied and drawn over by the sea; the reflection's
    // is not needed after it)
    depth.storeOp = reflection ? VK_ATTACHMENT_STORE_OP_DONT_CARE : VK_ATTACHMENT_STORE_OP_STORE;
    depth.clearValue.depthStencil.depth = 1.0f;
    VkRenderingInfo rendering{};
    rendering.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    rendering.renderArea = {{0, 0}, target.extent};
    rendering.layerCount = 1;
    rendering.colorAttachmentCount = 2;
    rendering.pColorAttachments = pictures;
    rendering.pDepthAttachment = &depth;
    vkCmdBeginRendering(commands, &rendering);
    // (under the water OpenGL draws no reflection: 8c; nor with Water off,
    // nor at Water Reflections Off or with World > Reflect: Sky, whose
    // water reads the sky map: only cleared)
    if (!(reflection && !m_mirrorDrawn))
    {
        const VkViewport viewport{0.0f,
                                  0.0f,
                                  static_cast<float>(target.extent.width),
                                  static_cast<float>(target.extent.height),
                                  0.0f,
                                  1.0f};
        vkCmdSetViewport(commands, 0, 1, &viewport);
        const VkRect2D scissor{{0, 0}, target.extent};
        vkCmdSetScissor(commands, 0, 1, &scissor);
        // Step 10n (ADR 0030): in the scene, the sky after the ground, so
        // its shader no longer runs under the island; the reflection keeps
        // it first (its ground clipped at the water: little to save)
        const bool behind = !reflection && m_ground > 0 && m_skyBehind != VK_NULL_HANDLE;
        auto drawSky = [&]() {
            if (behind)
            {
                VkViewport far = viewport;
                far.minDepth = 1.0f; // every corner at the far end
                vkCmdSetViewport(commands, 0, 1, &far);
                vkCmdSetScissor(commands, 0, 1, &scissor);
            }
            vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS,
                              behind ? m_skyBehind : m_sky.pipeline);
            vkCmdBindDescriptorSets(
                commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_sky.layout, 0, 1,
                &m_sky.sets[static_cast<size_t>(frame * 2 + (reflection ? 0 : 1))].set, 0, nullptr);
            const VkDeviceSize offset = 0;
            vkCmdBindVertexBuffers(commands, 0, 1, &m_quad, &offset);
            vkCmdDraw(commands, 6, 1, 0, 0);
        };
        if (!behind)
            drawSky();

        ScenePass scene;
        scene.pass = pass;
        if (reflection)
            scene.clipBelowY = m_waterLevel;
        multiply(m_projection, reflection ? m_mirrorView : m_view, scene.glClip);
        depthZeroToOne(scene.glClip, scene.clip);
        scene.extent = target.extent;
        if (!reflection && m_dlssMode > 0 && m_dlss.active())
            scene.mipBias = std::log2(static_cast<float>(scene.extent.width) /
                                      static_cast<float>(m_renderer->extent().width)) -
                            1.0f;
        if (m_projection[11] == -1.0f && (reflection || !m_dlss.active()))
        {
            scene.depthScale = (1.0f - m_projection[10]) * 0.5f;
            scene.depthOffset = m_projection[14] * 0.5f;
        }
        scene.colorFormat = kHdrFormat;
        scene.depthFormat = m_depthFormat;
        scene.first = m_firstScene;
        m_firstScene = false;
        for (size_t i = 0; i < m_drawers.size(); ++i)
        {
            if (behind && i == m_ground)
            {
                drawSky();
                m_skyBehindDrawn = true;
            }
            if (m_drawers[i])
                m_sceneDraws += m_drawers[i]->recordScene(commands, frame, scene);
        }
        if (behind && m_ground == m_drawers.size())
        {
            drawSky();
            m_skyBehindDrawn = true;
        }
        // the glass after everything solid, and in the reflection the
        // water on land too (OpenGL's drawObjects: drawWater there, only
        // drawGlass in the scene, whose water the sea's shader draws)
        for (Drawer *drawer : m_drawers)
            if (drawer)
                m_seeThroughDraws += drawer->recordSeeThrough(commands, frame, scene, reflection);
    }
    vkCmdEndRendering(commands);
}

void VulkanSea::record(VkCommandBuffer commands, int frame, VkExtent2D extent)
{
    if (!m_prepared[frame])
        return;
    readyTonemap();
    if (m_tonemap.pipeline == VK_NULL_HANDLE)
    {
        m_drew = false; // drawn into its pictures, but not into the window
        return;
    }
    const VkViewport viewport{
        0.0f, 0.0f, static_cast<float>(extent.width), static_cast<float>(extent.height),
        0.0f, 1.0f};
    vkCmdSetViewport(commands, 0, 1, &viewport);
    const VkRect2D scissor{{0, 0}, extent};
    vkCmdSetScissor(commands, 0, 1, &scissor);
    // (the last pass: still F3's Post, step 10j)
    const VulkanRenderer::TimeScope post(m_renderer, commands, PerfStage::Post);
    vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_tonemap.pipeline);
    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_tonemap.layout, 0, 1,
                            &m_tonemap.sets[static_cast<size_t>(frame)].set, 0, nullptr);
    const VkDeviceSize offset = 0;
    vkCmdBindVertexBuffers(commands, 0, 1, &m_quad, &offset);
    vkCmdDraw(commands, 6, 1, 0, 0);
}

void VulkanSea::dropProgram(Program &program)
{
    destroyPipeline(m_device, program.pipeline);
    destroyPipeline(m_device, program.rayPipeline);
    if (program.rayLayout != VK_NULL_HANDLE)
        vkDestroyPipelineLayout(m_device, program.rayLayout, nullptr);
    for (Program::Set &set : program.sets)
        destroyBuffer(m_device, set.buffer, set.memory);
    program.sets.clear();
    if (program.pool != VK_NULL_HANDLE)
        vkDestroyDescriptorPool(m_device, program.pool, nullptr); // and its sets
    if (program.layout != VK_NULL_HANDLE)
        vkDestroyPipelineLayout(m_device, program.layout, nullptr);
    if (program.setLayout != VK_NULL_HANDLE)
        vkDestroyDescriptorSetLayout(m_device, program.setLayout, nullptr);
    program = Program();
}

void VulkanSea::stop()
{
    if (m_device == VK_NULL_HANDLE)
        return;
    m_renderer->waitIdle();
    m_dlss.stop();
    m_average.stop();
    m_averageError.clear();
    dropPictures();
    for (Program *program :
         {&m_sky, &m_water, &m_tonemap, &m_shaftMap, &m_shafts, &m_shaftBlur, &m_fog, &m_particles,
          &m_bright, &m_blur, &m_murkCopy, &m_godRays, &m_ssao, &m_aoApply, &m_wet, &m_materials})
        dropProgram(*program);
    destroyPipeline(m_device, m_landWater);
    destroyPipeline(m_device, m_landWaterRays);
    m_raysTraced = false;
    m_lightTraced = false;
    m_rayError.clear();
    destroyPipeline(m_device, m_rainLines);
    destroyPipeline(m_device, m_skyBehind);
    m_skyBehindDrawn = false;
    m_landWaterDraws = 0;
    m_landWaterCopied = false;
    m_rainWanted = m_rainDrawn = m_seeThroughDraws = 0;
    m_rainFirst = 0;
    destroyBuffer(m_device, m_quad, m_quadMemory);
    destroyBuffer(m_device, m_points, m_pointsMemory);
    m_bubbles = 0;
    m_particlesDrawn = m_underwaterPasses = 0;
    m_bloomPasses = m_murkPasses = 0;
    m_godRaysDrawn = false;
    m_aoPasses = 0;
    m_wetDrawn = false;
    m_traced = false;
    m_materialPasses = 0;
    m_freshPictures = false;
    for (Mesh *mesh : {&m_coarseMesh, &m_fineMesh})
    {
        destroyBuffer(m_device, mesh->vertices, mesh->vertexMemory);
        destroyBuffer(m_device, mesh->indices, mesh->indexMemory);
        *mesh = Mesh();
    }
    m_waves.stop();
    for (Image *image : {&m_coast, &m_blank2d, &m_blank3d, &m_wakeMap})
        destroyImage(m_device, *image);
    for (size_t i = 0; i < m_wakeBuffers.size(); ++i)
        destroyBuffer(m_device, m_wakeBuffers[i], m_wakeMemory[i]); // (unmaps it, too)
    m_wakeBuffers.clear();
    m_wakeMemory.clear();
    m_wakeMapped.clear();
    m_wakeVersion = 0;
    for (VkSampler sampler : {m_linear, m_nearest})
        if (sampler != VK_NULL_HANDLE)
            vkDestroySampler(m_device, sampler, nullptr);
    m_linear = m_nearest = VK_NULL_HANDLE;
    m_depthFormat = VK_FORMAT_UNDEFINED;
    m_hasMesh = false;
    m_seaQuads = m_sceneDraws = 0;
    m_uniformError.clear();
    m_error.clear();
    m_toneError.clear();
    m_drew = false;
    m_underwater = false;
    for (bool &prepared : m_prepared)
        prepared = false;
    m_device = VK_NULL_HANDLE;
    m_renderer = nullptr;
    m_sun = nullptr;
}

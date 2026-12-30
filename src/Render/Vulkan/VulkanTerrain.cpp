/************************************************************************
     File:        VulkanTerrain.cpp

     Comment:     See VulkanTerrain.h. start() makes the objects in the
                  order each needs the ones before; stop() lets them go in
                  the opposite order.

*************************************************************************/
#include "VulkanTerrain.h"

#include "Frustum.h"
#include "LandTextures.h"
#include "MatrixMath.h"
#include "PixelArt.h"
#include "shaders/SpirV.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>

using namespace VulkanResources;

namespace
{
// Where the material's tag sits in the push constants: after the shadow
// pass's matrix (blocksSun.vert's `layout(offset = 64)`)
const uint32_t kMaterialOffset = 16 * sizeof(float);
// (blocksSun.vert packs a pattern above the largest material's number)
static_assert(Materials::Count <= 16);
const uint32_t kGlowOffset = kMaterialOffset + 4 * sizeof(float);

bool swayingQuad(const BlockMesh::PackedVertex *p)
{
    return p[0].extra[1] > 0 || p[1].extra[1] > 0 || p[2].extra[1] > 0 || p[3].extra[1] > 0;
}
} // namespace

VulkanTerrain::~VulkanTerrain()
{
    stop();
}

bool VulkanTerrain::start(VulkanRenderer &renderer, std::string &error, VulkanSun *sun,
                          std::vector<Picture> pictures)
{
    m_renderer = &renderer;
    m_device = renderer.device();
    m_sun = sun && sun->layout() != VK_NULL_HANDLE ? sun : nullptr;
    const VkFormat format = renderer.colorFormat();
    if (!makeTextures(std::move(pictures), error) || !makeLayouts(error) ||
        (format != VK_FORMAT_UNDEFINED && !makePipeline(format, error)) ||
        (m_sun && !makeShadowPipeline(error)))
    {
        stop();
        return false;
    }
    return true;
}

//************************************************************************
//
// * The textures: one image each, with all its mip levels (the built-in
//   pictures when none are given), and which sampler each reads with
//========================================================================
bool VulkanTerrain::uploadPictures(std::vector<Picture> pictures, std::string &error)
{
    if (pictures.empty())
    {
        pictures.resize(LandTextures::TEXTURE_COUNT);
        for (int t = 0; t < LandTextures::TEXTURE_COUNT; ++t)
        {
            pictures[static_cast<size_t>(t)].pixels = LandTextures::make(t);
            pictures[static_cast<size_t>(t)].repeat = LandTextures::repeatsVertically(t);
        }
    }
    std::vector<VulkanResources::Picture> levels(pictures.size());
    m_samplers.clear();
    m_solid.assign(pictures.size(), false);
    // (ADR 0037: where rays pass through them; new pictures, new holes)
    dropRays();
    ++m_pictureVersion;
    if (m_renderer->rayTracing())
    {
        std::vector<VulkanRays::Picture> cut;
        for (const Picture &picture : pictures)
            cut.push_back({&picture.pixels, picture.repeat});
        m_holes = VulkanRays::holes(cut);
    }
    for (size_t t = 0; t < pictures.size(); ++t)
    {
        // step 10l: no texel under half opaque, so the discard never throws
        // any of it away (ADR 0028's PixelArt::uploadedSolid(), with a pack
        // judged again here as there)
        m_solid[t] = PixelArt::solid(pictures[t].pixels);
        // step 10b: an animal's skin, as Mobs::upload gives it to OpenGL:
        // only its own level, so far away it is read texel by texel too
        if (pictures[t].crisp)
            levels[t].levels.push_back(std::move(pictures[t].pixels));
        else
            levels[t].levels = PixelArt::mipmaps(std::move(pictures[t].pixels));
        levels[t].width = levels[t].height =
            static_cast<uint32_t>(PixelArt::sizeOf(levels[t].levels[0]));
        m_samplers.push_back(pictures[t].crisp ? &m_clamp
                                               : (pictures[t].repeat ? &m_repeat : &m_clampT));
    }
    std::vector<Image> images;
    const bool uploaded = uploadImages(*m_renderer, levels, images, error);
    m_textures.resize(images.size());
    for (size_t t = 0; t < images.size(); ++t)
        m_textures[t].image = images[t];
    return uploaded;
}

bool VulkanTerrain::makeTextures(std::vector<Picture> pictures, std::string &error)
{
    if (!uploadPictures(std::move(pictures), error))
        return false;

    // PixelArt::uploadInto's filtering: nearest up close (crisp pixels),
    // nearest within a level but blended between two levels far away
    // (GL_NEAREST_MIPMAP_LINEAR); wrapping across, and down too except for
    // the side textures, whose top row must stay at the top; neither way
    // for the skins (step 10b), as Mobs::upload clamps them.
    for (VkSampler *sampler : {&m_repeat, &m_clampT, &m_clamp})
    {
        VkSamplerCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
        info.magFilter = VK_FILTER_NEAREST;
        info.minFilter = VK_FILTER_NEAREST;
        info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
        info.addressModeU = sampler == &m_clamp ? VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE
                                                : VK_SAMPLER_ADDRESS_MODE_REPEAT;
        info.addressModeV = sampler == &m_repeat ? VK_SAMPLER_ADDRESS_MODE_REPEAT
                                                 : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        info.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
        info.maxLod = VK_LOD_CLAMP_NONE; // as many levels as the image has
        const VkResult result = vkCreateSampler(m_device, &info, nullptr, sampler);
        if (result != VK_SUCCESS)
        {
            error = failed("vkCreateSampler", result);
            return false;
        }
    }
    return true;
}

// Points texture t's set at its image, with its sampler.
void VulkanTerrain::writeTextureSet(size_t t)
{
    m_sets.invalidateDetail(t);
    m_sets.pointAt(m_textures[t].set, {*m_samplers[t], m_textures[t].image.view,
                                       VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL});
}

//************************************************************************
//
// * Step 10i: a texture pack's pictures (or the built-in ones again) in
//   place of the ones start() was given, as LandWorld::draw() uploads a
//   new pack into the same texture names: the card finishes with the old
//   images, the new ones go up, and each texture's set is pointed at its
//   new image (the sets, the layouts and the pipelines stay).
//========================================================================
bool VulkanTerrain::setPictures(std::vector<Picture> pictures, std::string &error)
{
    if (!m_sets.started())
    {
        error = "VulkanTerrain::setPictures: not started";
        return false;
    }
    const size_t count =
        pictures.empty() ? static_cast<size_t>(LandTextures::TEXTURE_COUNT) : pictures.size();
    if (count != m_textures.size())
    {
        error = "VulkanTerrain::setPictures: " + std::to_string(count) + " pictures for " +
                std::to_string(m_textures.size()) + " textures";
        return false;
    }
    m_renderer->waitIdle(); // the frames in flight may still read the old ones
    for (Texture &texture : m_textures)
        destroyImage(m_device, texture.image);
    if (!uploadPictures(std::move(pictures), error))
        return false; // (the caller stops drawing with Vulkan: as any failure)
    for (size_t t = 0; t < m_textures.size(); ++t)
        writeTextureSet(t);
    return true;
}

//************************************************************************
//
// * Descriptor sets: the frame's data (set 0) and each texture (set 1)
//========================================================================
bool VulkanTerrain::makeLayouts(std::string &error)
{
    if (!m_sets.start(*m_renderer, static_cast<uint32_t>(m_textures.size()), error))
        return false;
    // A set for each texture, written once: binding one is OpenGL's
    // glBindTexture.
    for (size_t t = 0; t < m_textures.size(); ++t)
    {
        if (!m_sets.addPicture(m_textures[t].set, error))
            return false;
        writeTextureSet(t);
    }

    // Step 7: with the sun, its set too (set 2), and a matrix pushed for
    // the shadow maps (world to the map's clip space); after it (step 10c)
    // what the draw is made of, for the sun's shader. One layout serves
    // every pipeline here; each uses what it needs of it.
    VkPushConstantRange light{};
    if (m_sun)
    {
        light.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
        light.size = kGlowOffset + sizeof(m_glow);
    }
    return m_sets.makeLayout(m_sun ? m_sun->layout() : VK_NULL_HANDLE, light, error);
}

//************************************************************************
//
// * The pipelines: lit by the fixed lights, by the sun, into a shadow map
//========================================================================
// BlockMesh::PackedVertex as BlockMesh::Arena::draw() hands it to OpenGL
// (glVertexPointer, glTexCoordPointer, glNormalPointer with GL_BYTE,
// glColorPointer with GL_UNSIGNED_BYTE, and texture unit 1's coordinate,
// the four extras).
static PipelineSetup blockVertices()
{
    PipelineSetup setup;
    setup.binding = {0, sizeof(BlockMesh::PackedVertex), VK_VERTEX_INPUT_RATE_VERTEX};
    setup.attributes = {{0, 0, VK_FORMAT_R32G32B32_SFLOAT,
                         static_cast<uint32_t>(offsetof(BlockMesh::PackedVertex, pos))},
                        {1, 0, VK_FORMAT_R32G32_SFLOAT,
                         static_cast<uint32_t>(offsetof(BlockMesh::PackedVertex, uv))},
                        {2, 0, VK_FORMAT_R8G8B8A8_SNORM,
                         static_cast<uint32_t>(offsetof(BlockMesh::PackedVertex, normal))},
                        {3, 0, VK_FORMAT_R8G8B8A8_UNORM,
                         static_cast<uint32_t>(offsetof(BlockMesh::PackedVertex, color))},
                        {4, 0, VK_FORMAT_R32G32B32A32_SFLOAT,
                         static_cast<uint32_t>(offsetof(BlockMesh::PackedVertex, extra))}};
    return setup;
}

bool VulkanTerrain::makePipeline(VkFormat colorFormat, std::string &error)
{
    m_pipelineFormat = colorFormat;
    PipelineSetup setup = blockVertices();
    setup.attributes.pop_back(); // blocks.vert does not read the extras
    setup.vertexCode = SpirV::blocksVert;
    setup.vertexBytes = sizeof(SpirV::blocksVert);
    setup.fragmentCode = SpirV::blocksFrag;
    setup.fragmentBytes = sizeof(SpirV::blocksFrag);
    setup.layout = m_sets.layout();
    setup.colorFormat = colorFormat;
    setup.depthFormat = m_renderer->depthFormat();
    setup.stencil = m_stencil; // (step 10h: the floor of the planar shadows, or not)
    if (!VulkanResources::makePipeline(m_device, setup, m_pipeline, error) ||
        !makeSeeThroughPipelines(setup, m_basicSeeDepth, m_basicSeeColour, error))
        return false;
    // Step 10l: the solid textures' with their backs culled (ADR 0029, as
    // OpenGL culls them with Lighting off too); blocks.frag keeps its
    // alpha test, as OpenGL's fixed pipeline keeps its own
    if (m_cullSolidBacks)
    {
        PipelineSetup solid = setup;
        solid.cullBacks = true;
        if (!VulkanResources::makePipeline(m_device, solid, m_solidPipeline, error))
            return false;
    }
    if (!m_sun)
        return true;
    // Step 7: the same vertices, all of them, lit at each pixel by the sun
    setup = blockVertices();
    setup.vertexCode = SpirV::blocksSunVert;
    setup.vertexBytes = sizeof(SpirV::blocksSunVert);
    m_windowRays = raysOn(); // (ADR 0037: its shadows traced)
    VulkanSun::Shader light = VulkanSun::lightShader(true, false, m_windowRays);
    setup.fragmentCode = light.code; // (into the window: no second picture)
    setup.fragmentBytes = light.bytes;
    setup.layout = m_sets.layout();
    setup.colorFormat = colorFormat;
    setup.depthFormat = m_renderer->depthFormat();
    setup.stencil = m_stencil;
    if (!VulkanResources::makePipeline(m_device, setup, m_sunPipeline, error) ||
        !makeSeeThroughPipelines(setup, m_windowSeeDepth, m_windowSeeColour, error))
        return false;
    // Step 10l: the solid textures' without any discard (ADR 0028: nothing
    // is cut below the water in the window, so no clipping either)
    light = VulkanSun::lightShader(true, true, m_windowRays);
    setup.fragmentCode = light.code;
    setup.fragmentBytes = light.bytes;
    setup.cullBacks = m_cullSolidBacks;
    return VulkanResources::makePipeline(m_device, setup, m_sunSolidPipeline, error);
}

// Step 9c, the see-through blocks as LandWorld::drawSeeThrough draws them
// (BlockMesh::Arena::drawSeeThrough): first only their depth (the colour
// masked), so only the face nearest the eye is blended, not the faces
// inside a pond or behind a pane; then their colour where the depth is
// equal, not written again, laid over the picture by their own alpha (the
// fragment shader's kSeeThrough), the picture's alpha kept. Step 10e: the
// window's too; the fixed lights' blocks.frag has no alpha test with
// kSeeThrough (OpenGL's fixed pipeline draws them with it off), in both.
bool VulkanTerrain::makeSeeThroughPipelines(PipelineSetup setup, VkPipeline &depth,
                                            VkPipeline &colour, std::string &error)
{
    const bool basic = setup.fragmentCode == SpirV::blocksFrag;
    // (drawn with the objects, not the floor, as TrainView's drawStuff()
    // draws them: no planar shadow on the water, step 10h)
    setup.stencil = PipelineSetup::Stencil::Object;
    setup.colorWrite = false;
    setup.fragmentFlag = basic;
    // (the depth alone: no rays for a colour nobody sees, ADR 0037)
    const VulkanSun::Shader coloured = {setup.fragmentCode, setup.fragmentBytes};
    if (!basic)
    {
        const VulkanSun::Shader plain =
            VulkanSun::lightShader(setup.secondFormat == VK_FORMAT_UNDEFINED, false, false);
        setup.fragmentCode = plain.code;
        setup.fragmentBytes = plain.bytes;
    }
    if (!VulkanResources::makePipeline(m_device, setup, depth, error))
        return false;
    setup.fragmentCode = coloured.code;
    setup.fragmentBytes = coloured.bytes;
    setup.colorWrite = true;
    setup.fragmentFlag = true;
    setup.depthWrite = false;
    setup.depthCompare = VK_COMPARE_OP_LESS_OR_EQUAL;
    setup.blend = PipelineSetup::Blend::OverKeepAlpha;
    return VulkanResources::makePipeline(m_device, setup, colour, error);
}

// Step 8a: the sun's pipeline drawing into the sea's HDR pictures.
bool VulkanTerrain::makeHdrPipeline(VkFormat colorFormat, VkFormat depthFormat, std::string &error)
{
    m_hdrFormat = colorFormat;
    PipelineSetup setup = blockVertices();
    setup.vertexCode = SpirV::blocksSunVert;
    setup.vertexBytes = sizeof(SpirV::blocksSunVert);
    m_hdrRays = raysOn();
    VulkanSun::Shader light = VulkanSun::lightShader(false, false, m_hdrRays);
    setup.fragmentCode = light.code;
    setup.fragmentBytes = light.bytes;
    setup.layout = m_sets.layout();
    setup.colorFormat = colorFormat;
    setup.depthFormat = depthFormat;
    // (step 10d: the sea's materials' picture too, sun.frag's second output)
    setup.secondFormat = VulkanSea::kMaterialFormat;
    // (and the see-through blocks', step 9c: the alpha kept is how open
    // the picture is to the rain)
    if (!VulkanResources::makePipeline(m_device, setup, m_hdrPipeline, error) ||
        !makeSeeThroughPipelines(setup, m_seeDepthPipeline, m_seeColourPipeline, error))
        return false;
    // Step 10l: the solid textures' (ADR 0028). Without the discard the
    // mirrored picture is cut below the water by the card's clipping
    // (blocksSun.vert's clip distance), where the card can clip so; where
    // it cannot they keep the discard, and only their backs are culled.
    const bool clips = m_renderer->clipDistance();
    if (!clips && !m_cullSolidBacks)
        return true;
    if (clips)
    {
        setup.vertexCode = SpirV::blocksSunClipVert;
        setup.vertexBytes = sizeof(SpirV::blocksSunClipVert);
        light = VulkanSun::lightShader(false, true, m_hdrRays);
        setup.fragmentCode = light.code;
        setup.fragmentBytes = light.bytes;
    }
    setup.cullBacks = m_cullSolidBacks;
    return VulkanResources::makePipeline(m_device, setup, m_hdrSolidPipeline, error);
}

// Depth alone, into the sun's maps: OpenGL's shadow pass, with its
// glPolygonOffset(1.5, 4).
bool VulkanTerrain::makeShadowPipeline(std::string &error)
{
    PipelineSetup setup = blockVertices();
    // where it is, its texture coordinates and its colour's alpha: the
    // normal and the extras (2, 4) are not read
    setup.attributes = {setup.attributes[0], setup.attributes[1], setup.attributes[3]};
    setup.vertexCode = SpirV::shadowBlocksVert;
    setup.vertexBytes = sizeof(SpirV::shadowBlocksVert);
    setup.fragmentCode = SpirV::shadowBlocksFrag;
    setup.fragmentBytes = sizeof(SpirV::shadowBlocksFrag);
    setup.layout = m_sets.layout();
    setup.depthFormat = m_sun->shadowFormat();
    setup.depthBias = true;
    if (!VulkanResources::makePipeline(m_device, setup, m_shadowPipeline, error))
        return false;
    // Same clip matrix, bias and two-sided rasterization. Without a hole
    // there is no need to interpolate UVs or execute a fragment shader.
    PipelineSetup opaque = setup;
    opaque.attributes.resize(1);
    opaque.vertexCode = SpirV::shadowModelsVert;
    opaque.vertexBytes = sizeof(SpirV::shadowModelsVert);
    opaque.fragmentCode = nullptr;
    opaque.fragmentBytes = 0;
    if (!VulkanResources::makePipeline(m_device, opaque, m_opaqueShadow, error))
        return false;
    // ADR 0037: the camera's depth for the rays, with the backs left out that
    // the scene leaves out. A camera inside a trunk sees through its bark.
    if (!m_cullSolidBacks || !m_sun->canTrace())
        return true;
    setup.cullBacks = true;
    return VulkanResources::makePipeline(m_device, setup, m_depthSolidPipeline, error);
}

//************************************************************************
//
// * The island's vertices, once
//========================================================================
namespace
{
// Quads to triangles: vertices 0 1 2 3 of a quad become 0 1 2 and 0 2 3, the
// way OpenGL splits GL_QUADS. The same numbers serve every draw, which adds
// its own first vertex to each (vertexOffset).
std::vector<uint32_t> quadIndices(int quads)
{
    std::vector<uint32_t> indices;
    indices.reserve(static_cast<size_t>(quads) * 6);
    for (uint32_t quad = 0; quad < static_cast<uint32_t>(quads); ++quad)
        for (uint32_t corner : {0u, 1u, 2u, 0u, 2u, 3u})
            indices.push_back(quad * 4 + corner);
    return indices;
}
} // namespace

// The blocks, plants, water and glass lie one after another from `base` on;
// each range remembers where its vertices start in the whole. `longest`: the
// most vertices one draw takes, which the index buffer has to reach.
bool VulkanTerrain::chunkOf(const LandWorld::PackedChunk &packed, int base, int &longest,
                            Chunk &chunk, std::string &error)
{
    for (int k = 0; k < 3; ++k)
    {
        chunk.lo[k] = packed.lo[k];
        chunk.hi[k] = packed.hi[k];
    }
    const BlockMesh::Mesh *meshes[4] = {&packed.solid, &packed.plant, &packed.water, &packed.glass};
    std::vector<Range> *ranges[4] = {&chunk.solid, &chunk.plant, &chunk.water, &chunk.glass};
    for (int pass = 0; pass < 4; ++pass)
    {
        const std::vector<BlockMesh::PackedVertex> &memory = meshes[pass]->memory;
        for (const BlockMesh::Range &range : meshes[pass]->ranges)
        {
            if (range.count < 4)
                continue; // not one whole quad: nothing to draw
            if (range.first < 0 || static_cast<size_t>(range.first) > memory.size() ||
                static_cast<size_t>(range.count) > memory.size() - static_cast<size_t>(range.first))
            {
                error = "Terrain range exceeds its vertex buffer";
                return false;
            }
            // A texture can change with the pack. Cache only the vertex
            // test here, and consult the current texture at draw time.
            const auto start = memory.begin() + range.first;
            const bool full = pass == 0 && std::all_of(start, start + range.count,
                                                       [](const BlockMesh::PackedVertex &v) {
                                                           return v.color[3] == 255;
                                                       });
            ranges[pass]->push_back(
                {range.texture, base + range.first, range.count, range.material, full});
            longest = (std::max)(longest, range.count);
        }
        base += static_cast<int>(meshes[pass]->memory.size());
    }
    // (a chunk with water has its vertices: the box is always found)
    BlockMesh::bounds(packed.water.memory, BlockMesh::kWaterMotion, chunk.waterLo, chunk.waterHi);
    BlockMesh::bounds(packed.plant.memory, 0.0f, chunk.plantLo, chunk.plantHi);
    for (const BlockMesh::PackedVertex &vertex : packed.plant.memory)
        chunk.sways = chunk.sways || vertex.extra[1] > 0.0f;
    return true;
}

bool VulkanTerrain::upload(const std::vector<LandWorld::PackedChunk> &chunks, std::string &error)
{
    if (m_device == VK_NULL_HANDLE)
    {
        error = "VulkanTerrain is not started";
        return false;
    }
    m_renderer->waitIdle(); // the old buffers may still be read
    dropWorld();
    dropMoving(); // back to an island: the moving things' buffers go too

    // Every chunk's blocks, plants and water, one after another; each
    // range remembers where its vertices start in the whole.
    std::vector<BlockMesh::PackedVertex> vertices;
    int longest = 0; // the most vertices one draw takes: the index buffer's length
    for (const LandWorld::PackedChunk &packed : chunks)
    {
        Chunk chunk;
        if (!chunkOf(packed, static_cast<int>(vertices.size()), longest, chunk, error))
            return false;
        for (const BlockMesh::Mesh *mesh :
             {&packed.solid, &packed.plant, &packed.water, &packed.glass})
            vertices.insert(vertices.end(), mesh->memory.begin(), mesh->memory.end());
        m_hasWater = m_hasWater || !chunk.water.empty();
        m_hasGlass = m_hasGlass || !chunk.glass.empty();
        if (!chunk.solid.empty() || !chunk.plant.empty() || !chunk.water.empty() ||
            !chunk.glass.empty())
            m_chunks.push_back(std::move(chunk));
    }
    if (vertices.empty() || longest < 4)
    {
        m_chunks.clear();
        m_hasWater = m_hasGlass = false;
        return true; // nothing to draw (and a buffer cannot be 0 bytes)
    }

    for (size_t i = 0; i < m_chunks.size(); ++i)
        m_selected.push_back(static_cast<int>(i));
    const std::vector<uint32_t> indices = quadIndices(longest / 4);
    m_vertexBytes = vertices.size() * sizeof(BlockMesh::PackedVertex);
    if (!deviceBuffer(*m_renderer, vertices.data(), m_vertexBytes,
                      VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VulkanRays::inputUsage(*m_renderer),
                      VK_PIPELINE_STAGE_2_VERTEX_ATTRIBUTE_INPUT_BIT |
                          VulkanRays::inputStages(*m_renderer),
                      VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT | VulkanRays::inputAccess(*m_renderer),
                      m_vertexBuffer, m_vertexMemory, error) ||
        !deviceBuffer(*m_renderer, indices.data(), indices.size() * sizeof(uint32_t),
                      VK_BUFFER_USAGE_INDEX_BUFFER_BIT, VK_PIPELINE_STAGE_2_INDEX_INPUT_BIT,
                      VK_ACCESS_2_INDEX_READ_BIT, m_indexBuffer, m_indexMemory, error))
    {
        dropWorld();
        return false;
    }
    return true;
}

//************************************************************************
//
// * ADR 0045: a map in pieces
//========================================================================
namespace
{
// What one frame copies at most, of what is wanted at once (four large
// children together); the rest a quarter of it a frame. The largest chunk of
// blocks is about 3 MB.
// (Whole quads: the rays' table of them goes beside, two words for each.)
constexpr size_t kStagingVertices = (12u << 20) / sizeof(BlockMesh::PackedVertex) / 4 * 4;
constexpr size_t kQuadBytes = 2 * sizeof(uint32_t);
// The triangles whose shapes one frame builds, and how long they are kept
// when no rays are asked for (a dive, or a setting tried out).
constexpr uint32_t kBuiltTriangles = 400000;
constexpr int kKeptFrames = 120;

// How much ground two boxes share (not counting an edge that only touches).
float sharedGround(const float aLo[3], const float aHi[3], const float bLo[3], const float bHi[3])
{
    const float x = (std::min)(aHi[0], bHi[0]) - (std::max)(aLo[0], bLo[0]);
    const float z = (std::min)(aHi[2], bHi[2]) - (std::max)(aLo[2], bLo[2]);
    return x > 1.0f && z > 1.0f ? x * z : 0.0f;
}

// (Land3D::tagSails(): these turn in the vertex shader, and a shape stands
// still: they are drawn, and left out of it)
bool isSail(const BlockMesh::PackedVertex &vertex)
{
    return vertex.normal[3] >= 8 && vertex.normal[3] <= 11;
}
// Past this far a leaf's hole is a pixel or less: the rays take it as filled.
constexpr float kHolesSeen = 250.0f;
constexpr float kSailReach = 130.0f; // how far one may turn from where it is built
} // namespace

bool VulkanTerrain::beginStream(size_t vertices, int pieces, int quads, std::string &error)
{
    if (m_device == VK_NULL_HANDLE)
    {
        error = "VulkanTerrain is not started";
        return false;
    }
    m_renderer->waitIdle();
    dropWorld();
    dropMoving();
    vertices = vertices / 4 * 4;
    // (a shape's indices are these too: no piece is larger than the staging)
    quads = (std::max)(quads, static_cast<int>(kStagingVertices / 4));
    const std::vector<uint32_t> indices = quadIndices(quads);
    const VkBufferUsageFlags traced = VulkanRays::inputUsage(*m_renderer);
    m_vertexBytes = vertices * sizeof(BlockMesh::PackedVertex);
    bool ok =
        m_renderer->makeBuffer(
            m_vertexBytes,
            VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | traced,
            VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, m_vertexBuffer, m_vertexMemory, error) &&
        deviceBuffer(*m_renderer, indices.data(), indices.size() * sizeof(uint32_t),
                     VK_BUFFER_USAGE_INDEX_BUFFER_BIT | traced,
                     VK_PIPELINE_STAGE_2_INDEX_INPUT_BIT | VulkanRays::inputStages(*m_renderer),
                     VK_ACCESS_2_INDEX_READ_BIT | VulkanRays::inputAccess(*m_renderer),
                     m_indexBuffer, m_indexMemory, error);
    if (traced != 0)
        ok = ok && m_renderer->makeBuffer(vertices / 4 * kQuadBytes,
                                          VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
                                              VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT |
                                              VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                                          VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, m_streamQuads,
                                          m_streamQuadMemory, error);
    for (Staging &staging : m_staging)
    {
        const VkDeviceSize bytes =
            kStagingVertices * sizeof(BlockMesh::PackedVertex) + kStagingVertices / 4 * kQuadBytes;
        ok = ok && m_renderer->makeBuffer(bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                                          VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                              VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                                          staging.buffer, staging.memory, error);
        if (!ok)
            break;
        const VkResult result = vkMapMemory(m_device, staging.memory, 0, bytes, 0, &staging.mapped);
        if (result != VK_SUCCESS)
        {
            error = failed("vkMapMemory", result);
            ok = false;
        }
    }
    if (!ok)
    {
        dropWorld();
        return false;
    }
    m_streaming = true;
    m_indexQuads = quads;
    m_free = {{0, vertices}};
    m_pieceSpans.assign(static_cast<size_t>(pieces), Span());
    m_pieceRays.assign(static_cast<size_t>(pieces), PieceRays());
    m_holds.assign(static_cast<size_t>(pieces), 0);
    m_chunks.assign(static_cast<size_t>(pieces), Chunk());
    m_marks.assign(static_cast<size_t>(pieces), 0);
    for (Chunk &chunk : m_chunks)
        settle(chunk, false);
    return true;
}

bool VulkanTerrain::takeSpan(size_t count, size_t &first)
{
    // Keep the large tail intact when a retired hole is a closer fit.
    auto best = m_free.end();
    for (auto it = m_free.begin(); it != m_free.end(); ++it)
        if (it->count >= count && (best == m_free.end() || it->count < best->count))
        {
            best = it;
            if (it->count == count)
                break;
        }
    if (best == m_free.end())
        return false;
    first = best->first;
    best->first += count;
    best->count -= count;
    if (best->count == 0)
        m_free.erase(best);
    m_streamUsed += count;
    return true;
}

void VulkanTerrain::giveSpan(const Span &span)
{
    m_streamUsed -= span.count;
    const auto next = std::lower_bound(m_free.begin(), m_free.end(), span.first,
                                       [](const Span &a, size_t at) { return a.first < at; });
    const size_t i = static_cast<size_t>(next - m_free.begin());
    m_free.insert(m_free.begin() + static_cast<std::ptrdiff_t>(i), span);
    // joined with the free ones it touches
    if (i + 1 < m_free.size() && m_free[i].first + m_free[i].count == m_free[i + 1].first)
    {
        m_free[i].count += m_free[i + 1].count;
        m_free.erase(m_free.begin() + static_cast<std::ptrdiff_t>(i + 1));
    }
    if (i > 0 && m_free[i - 1].first + m_free[i - 1].count == m_free[i].first)
    {
        m_free[i - 1].count += m_free[i].count;
        m_free.erase(m_free.begin() + static_cast<std::ptrdiff_t>(i));
    }
}

bool VulkanTerrain::putPiece(int number, const LandWorld::PackedChunk &chunk, bool pace)
{
    if (!m_streaming)
        return false;
    const size_t piece = static_cast<size_t>(number);
    const size_t count = (chunk.solid.memory.size() + chunk.plant.memory.size() +
                          chunk.water.memory.size() + chunk.glass.memory.size() + 3) /
                         4 * 4;
    if (count == 0)
    {
        dropPiece(number);
        return true;
    }
    size_t first = 0;
    // Pace live uploads at 3 MiB, but always allow one whole large piece.
    // Initial loading can use the entire staging buffer.
    const size_t limit = pace && m_waiting ? kStagingVertices / 4 : kStagingVertices;
    if (count > kStagingVertices || m_waiting + count > limit || !takeSpan(count, first))
        return false;
    int longest = 0;
    Chunk made;
    std::string wrong; // (a piece that is wrong in itself: the coarser one stays)
    if (!chunkOf(chunk, 0, longest, made, wrong) || longest > m_indexQuads * 4)
    {
        giveSpan({first, count});
        return false;
    }
    // The solid blocks in the order the rays want them: those without holes,
    // those with, and what turns, which is in no shape. (A range of the mill's
    // is cut in two for it.) The other vertices as they are.
    auto *const staging =
        static_cast<unsigned char *>(m_staging[VulkanRenderer::kMaxFramesInFlight].mapped);
    auto *const out = reinterpret_cast<BlockMesh::PackedVertex *>(staging) + m_waiting;
    auto *const words = reinterpret_cast<uint32_t *>(
        staging + kStagingVertices * sizeof(BlockMesh::PackedVertex) + m_waiting / 4 * kQuadBytes);
    size_t placed = 0;
    enum class Of
    {
        All,
        Still,
        Sails
    };
    // Many chunks reach from the sea bed to the treetops. The bounds of a
    // texture range are much tighter, especially for the mirrored view.
    const auto place = [&](std::vector<Range> &to, const Range &range,
                           const BlockMesh::PackedVertex *from, Of of) {
        Range next = range;
        next.first = static_cast<int>(first + placed);
        next.count = 0;
        float sway = 0;
        const uint32_t word = VulkanRays::quadWord(range.texture, range.material);
        for (int q = 0; q + 4 <= range.count; q += 4)
        {
            const BlockMesh::PackedVertex *const quad = from + q;
            if (of != Of::All && isSail(quad[0]) != (of == Of::Sails))
                continue;
            for (int k = 0; k < 3; ++k)
            {
                if (next.count == 0)
                    next.lo[k] = next.hi[k] = quad[0].pos[k];
                for (int j = 0; j < 4; ++j)
                {
                    next.lo[k] = (std::min)(next.lo[k], quad[j].pos[k]);
                    next.hi[k] = (std::max)(next.hi[k], quad[j].pos[k]);
                }
            }
            for (int j = 0; j < 4; ++j)
                sway = (std::max)(sway, quad[j].extra[1]);
            std::memcpy(out + placed, quad, 4 * sizeof(*quad));
            if (m_streamQuads != VK_NULL_HANDLE)
            {
                const uint32_t pair[2] = {static_cast<uint32_t>(first + placed), word};
                std::memcpy(words + placed / 2, pair, sizeof(pair));
            }
            placed += 4;
            next.count += 4;
        }
        if (next.count == 0)
            return;
        if (of == Of::Sails)
            for (int k : {0, 1})
            {
                next.lo[k] -= kSailReach;
                next.hi[k] += kSailReach;
            }
        else if (&to == &made.plant)
            for (int k : {0, 2})
            {
                next.lo[k] -= 1.4f * sway;
                next.hi[k] += 1.4f * sway;
            }
        to.push_back(next);
    };
    const auto placeAll = [&](std::vector<Range> &ranges, const BlockMesh::Mesh &mesh, int base) {
        const std::vector<Range> were = std::move(ranges);
        ranges.clear();
        for (const Range &range : were)
            place(ranges, range, mesh.memory.data() + (range.first - base), Of::All);
    };
    PieceRays rays;
    const std::vector<Range> solid = std::move(made.solid);
    made.solid.clear();
    bool sails = false;
    for (const BlockMesh::PackedVertex &vertex : chunk.solid.memory)
        sails = sails || isSail(vertex);
    for (const bool opaque : {true, false})
    {
        const size_t before = placed;
        for (const Range &range : solid)
            if ((range.texture < m_solid.size() && m_solid[range.texture]) == opaque)
                place(made.solid, range, chunk.solid.memory.data() + range.first,
                      sails ? Of::Still : Of::All);
        (opaque ? rays.opaque : rays.cutout) = static_cast<uint32_t>((placed - before) / 4);
    }
    if (sails)
        for (const Range &range : solid)
            place(made.solid, range, chunk.solid.memory.data() + range.first, Of::Sails);
    int base = static_cast<int>(chunk.solid.memory.size());
    rays.plantFirst = static_cast<uint32_t>((first + placed) / 4);
    placeAll(made.plant, chunk.plant, base);
    rays.plantCount = static_cast<uint32_t>((first + placed) / 4) - rays.plantFirst;
    base += static_cast<int>(chunk.plant.memory.size());
    placeAll(made.water, chunk.water, base);
    base += static_cast<int>(chunk.water.memory.size());
    placeAll(made.glass, chunk.glass, base);
    made.shown = m_chunks[piece].shown;
    made.covers = m_chunks[piece].covers;
    made.casts = m_chunks[piece].casts;
    made.fade = m_chunks[piece].fade;
    made.pattern = m_chunks[piece].pattern;
    made.paired = m_chunks[piece].paired;
    dropPiece(number);
    if (placed > 0)
        m_copies.push_back({m_waiting * sizeof(BlockMesh::PackedVertex),
                            first * sizeof(BlockMesh::PackedVertex),
                            placed * sizeof(BlockMesh::PackedVertex)});
    m_waiting += count;
    m_hasWater = m_hasWater || !made.water.empty();
    m_hasGlass = m_hasGlass || !made.glass.empty();
    m_chunks[piece] = std::move(made);
    m_pieceSpans[piece] = {first, count};
    rays.first = static_cast<uint32_t>(first / 4);
    rays.stamp = ++m_stamp;
    rays.pictures = m_pictureVersion;
    m_pieceRays[piece] = rays;
    m_residents.push_back(number);
    m_holds[piece] = static_cast<int>(m_residents.size());
    if (m_chunks[piece].shown)
        ++m_streamVersion;
    return true;
}

void VulkanTerrain::dropPiece(int number)
{
    const size_t piece = static_cast<size_t>(number);
    if (!m_streaming || !m_holds[piece])
        return;
    m_leaving[m_leavingNow].push_back(m_pieceSpans[piece]);
    const bool shown = m_chunks[piece].shown;
    m_chunks[piece] = Chunk();
    settle(m_chunks[piece], false);
    m_pieceSpans[piece] = Span();
    if (m_pieceRays[piece].built)
    {
        m_store->drop(number);
        --m_streamShapes;
    }
    m_pieceRays[piece] = PieceRays();
    const int last = m_residents.back();
    m_residents[static_cast<size_t>(m_holds[piece] - 1)] = last;
    m_holds[static_cast<size_t>(last)] = m_holds[piece];
    m_residents.pop_back();
    m_holds[piece] = 0;
    if (shown)
        ++m_streamVersion;
}

void VulkanTerrain::setRegionGlow(const std::array<float, 7> &glow, float windows)
{
    std::copy(glow.begin(), glow.end(), m_glow);
    m_glow[7] = windows;
}

void VulkanTerrain::setMill(size_t index, float x, float y, float angle)
{
    // Sun has its own lights. In that pass only, the first four unused
    // fixed-light vectors carry the hubs and the planar rotation.
    if (!m_streaming || !m_sun || !m_sun->on() || index >= 4)
        return;
    float *mill = index < 3 ? m_next.lightDirection[index] : m_next.lightDiffuse[0];
    mill[0] = x;
    mill[1] = y;
    mill[2] = cosf(angle);
    mill[3] = sinf(angle);
}

//************************************************************************
//
// * Which pieces are drawn, and how one gives way to another
//========================================================================
void VulkanTerrain::settle(Chunk &chunk, bool shown)
{
    chunk.shown = chunk.covers = chunk.casts = shown;
    chunk.fade = shown ? 1.0f : 0.0f;
    chunk.pattern = 0.0f;
}

// What a change's pieces look like as far as it has come.
void VulkanTerrain::dress(const Fade &fade)
{
    // In the pattern's own steps of a sixteenth, which lie between the
    // shader's thresholds: no rounding (each layer has its material added to
    // the number, blocksSun.vert) can leave a pixel to both or to neither.
    const float share = std::round((fade.turned ? 1.0f - fade.left : fade.left) * 16.0f) / 16.0f;
    const float pattern = 1.0f + (std::min)(share, 0.99f); // (all of it: over every threshold)
    const bool ready = traceable(fade.to);
    const bool old = fade.left > 0.5f || !ready;
    const bool paired = ready && traceable(fade.from);
    for (const bool leaving : {true, false})
        for (int number : leaving ? fade.from : fade.to)
        {
            Chunk &chunk = m_chunks[static_cast<size_t>(number)];
            chunk.shown = true;
            chunk.covers = !leaving;
            chunk.casts = leaving == old;
            chunk.paired = paired;
            chunk.fade = leaving ? fade.left : 1.0f - fade.left;
            chunk.pattern = leaving == fade.turned ? -pattern : pattern;
        }
}

// None of them let go of meanwhile (too little room, or out of date).
bool VulkanTerrain::stillWhole(const Fade &fade) const
{
    const auto here = [this](int number) { return holdsPiece(number); };
    return std::all_of(fade.from.begin(), fade.from.end(), here) &&
           std::all_of(fade.to.begin(), fade.to.end(), here);
}

// Whether the rays, where there are any, would meet these pieces.
bool VulkanTerrain::traceable(const std::vector<int> &numbers) const
{
    return !m_raysMade || !m_raysCaughtUp ||
           std::all_of(numbers.begin(), numbers.end(), [this](int number) {
               const PieceRays &rays = m_pieceRays[static_cast<size_t>(number)];
               return rays.built || rays.opaque + rays.cutout == 0;
           });
}

void VulkanTerrain::showPieces(const std::vector<int> &numbers, float dt)
{
    // Only the last and the next pieces are visited, not every possible one.
    enum : unsigned char
    {
        Next = 1, // among `numbers`
        Cast = 2, // cast the shadows until now
        Kept = 4  // in the new m_selected
    };
    const auto at = [this](int number) -> Chunk & { return m_chunks[static_cast<size_t>(number)]; };
    const auto mark = [this](int number) -> unsigned char & {
        return m_marks[static_cast<size_t>(number)];
    };
    m_marks.resize(m_chunks.size(), 0);
    std::vector<int> next;
    next.reserve(numbers.size());
    for (int number : numbers)
        if (holdsPiece(number) && !(mark(number) & Next))
        {
            mark(number) |= Next;
            next.push_back(number);
        }
    for (int number : m_selected)
        if (at(number).casts)
            mark(number) |= Cast;
    const bool faded = !m_fades.empty();

    if (dt < 0.0f || m_selected.empty() || m_crossFadeSeconds <= 0.0f)
    {
        m_fades.clear();
        for (int number : m_selected)
            settle(at(number), false);
        for (int number : next)
            settle(at(number), true);
    }
    else
    {
        const float step = dt / m_crossFadeSeconds;
        const auto finish = [&](const Fade &fade) {
            for (int number : fade.from)
                settle(at(number), false);
            for (int number : fade.to)
                settle(at(number), holdsPiece(number));
        };
        const auto wanted = [&](int number) { return (mark(number) & Next) != 0; };
        for (size_t i = 0; i < m_fades.size();)
        {
            Fade &fade = m_fades[i];
            const bool whole = stillWhole(fade);
            // (the train reverses, the eye comes back over the edge)
            if (whole && std::all_of(fade.from.begin(), fade.from.end(), wanted) &&
                std::none_of(fade.to.begin(), fade.to.end(), wanted))
            {
                fade.from.swap(fade.to);
                fade.left = 1.0f - fade.left;
                fade.turned = !fade.turned;
            }
            fade.left -= step;
            if (whole && fade.left > 1e-4f)
            {
                dress(fade);
                ++i;
                continue;
            }
            finish(fade);
            if (&fade != &m_fades.back())
                fade = std::move(m_fades.back());
            m_fades.pop_back();
        }

        // What is still not as asked for, put together by the ground it shares
        // (the numbers do not say which piece lies in which). The ride's own
        // pieces lie over the others and replace none.
        std::vector<int> changes;
        for (int number : m_selected)
            if (at(number).covers && !(mark(number) & Next))
            {
                if (number >= m_ridePieces)
                    settle(at(number), false);
                else
                    changes.push_back(number);
            }
        const size_t leaving = changes.size();
        for (int number : next)
            if (!at(number).covers)
            {
                if (number >= m_ridePieces)
                    settle(at(number), true);
                else
                    changes.push_back(number);
            }
        std::vector<size_t> group(changes.size());
        std::vector<float> under(changes.size(), 0.0f); // the ground another one covers now
        for (size_t i = 0; i < group.size(); ++i)
            group[i] = i;
        const auto rootOf = [&group](size_t i) {
            while (group[i] != i)
                i = group[i] = group[group[i]];
            return i;
        };
        for (size_t i = leaving; i < changes.size(); ++i)
            for (size_t j = 0; j < leaving; ++j)
            {
                const Chunk &in = at(changes[i]), &out = at(changes[j]);
                const float shared = sharedGround(in.lo, in.hi, out.lo, out.hi);
                if (shared <= 0.0f)
                    continue;
                under[i] += shared;
                group[rootOf(i)] = rootOf(j);
            }
        std::vector<Fade> starting(changes.size());
        std::vector<char> how(changes.size(), 0); // 1: at once, 2: not yet
        for (size_t i = 0; i < changes.size(); ++i)
        {
            const Chunk &chunk = at(changes[i]);
            const size_t root = rootOf(i);
            (i < leaving ? starting[root].from : starting[root].to).push_back(changes[i]);
            if (chunk.shown && chunk.pattern != 0.0f)
                how[root] = 2;
            // Bare ground (a piece out of date was let go of): nothing there
            // to give way, and in part of its pixels one would see through.
            const float ground = (chunk.hi[0] - chunk.lo[0]) * (chunk.hi[2] - chunk.lo[2]);
            if (i >= leaving && under[i] < 0.99f * ground && how[root] == 0)
                how[root] = 1;
        }
        for (size_t i = 0; i < starting.size(); ++i)
        {
            Fade &fade = starting[i];
            if (how[i] == 2 || (fade.from.empty() && fade.to.empty()))
                continue;
            fade.left = 1.0f - step;
            if (how[i] == 1 || fade.left <= 1e-4f)
            {
                finish(fade);
                continue;
            }
            dress(fade);
            m_fades.push_back(std::move(fade));
        }
    }

    std::vector<int> selected;
    selected.reserve(next.size() + m_selected.size());
    bool casts = false; // others than until now
    for (const std::vector<int> *from : {&next, &m_selected})
        for (int number : *from)
        {
            const Chunk &chunk = at(number);
            if (mark(number) & Kept)
                continue;
            mark(number) |= Kept;
            casts = casts || chunk.casts != ((mark(number) & Cast) != 0);
            if (chunk.shown)
                selected.push_back(number);
        }
    for (const std::vector<int> *from : {&next, &m_selected})
        for (int number : *from)
            mark(number) = 0;
    m_selected = std::move(selected);
    m_fadingCount = 0;
    for (const Fade &fade : m_fades)
        m_fadingCount += static_cast<int>(fade.from.size() + fade.to.size());
    if (casts)
        ++m_streamVersion;
    if (casts || faded || !m_fades.empty())
        ++m_fadeStamp;
}

void VulkanTerrain::copyBatch(VkCommandBuffer commands, VkBuffer staging)
{
    // All destinations are new spans or have retired after every reader's
    // fence. The copies wait for the last frame's vertices to be read all the
    // same (an execution dependency, nothing to flush): the validation layer
    // takes an indexed draw to read the whole of its vertex buffer, and calls
    // a copy to any other part of it a hazard.
    VkMemoryBarrier2 read{};
    read.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
    read.srcStageMask = VK_PIPELINE_STAGE_2_VERTEX_ATTRIBUTE_INPUT_BIT;
    read.dstStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
    VkDependencyInfo before{};
    before.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    before.memoryBarrierCount = 1;
    before.pMemoryBarriers = &read;
    vkCmdPipelineBarrier2(commands, &before);
    vkCmdCopyBuffer(commands, staging, m_vertexBuffer, static_cast<uint32_t>(m_copies.size()),
                    m_copies.data());
    VkBufferMemoryBarrier2 written[2] = {};
    VkBufferMemoryBarrier2 &b = written[0];
    b.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2;
    b.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
    b.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    b.dstStageMask =
        VK_PIPELINE_STAGE_2_VERTEX_ATTRIBUTE_INPUT_BIT | VulkanRays::inputStages(*m_renderer);
    b.dstAccessMask = VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT | VulkanRays::inputAccess(*m_renderer);
    b.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.buffer = m_vertexBuffer;
    b.size = VK_WHOLE_SIZE;
    VkDependencyInfo dependency{};
    dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    dependency.bufferMemoryBarrierCount = 1;
    dependency.pBufferMemoryBarriers = written;
    if (m_streamQuads != VK_NULL_HANDLE)
    {
        // the same quads' words, from behind the vertices
        const auto wordsOf = [](VkDeviceSize vertexBytes) {
            return vertexBytes / sizeof(BlockMesh::PackedVertex) / 4 * kQuadBytes;
        };
        for (VkBufferCopy &copy : m_copies)
            copy = {kStagingVertices * sizeof(BlockMesh::PackedVertex) + wordsOf(copy.srcOffset),
                    wordsOf(copy.dstOffset), wordsOf(copy.size)};
        vkCmdCopyBuffer(commands, staging, m_streamQuads, static_cast<uint32_t>(m_copies.size()),
                        m_copies.data());
        written[1] = b;
        written[1].buffer = m_streamQuads;
        written[1].dstStageMask = VulkanRays::inputStages(*m_renderer);
        written[1].dstAccessMask = VulkanRays::inputAccess(*m_renderer);
        dependency.bufferMemoryBarrierCount = 2;
    }
    vkCmdPipelineBarrier2(commands, &dependency);
    m_copies.clear();
    m_waiting = 0;
}

void VulkanTerrain::recordCopies(VkCommandBuffer commands, int frame)
{
    if (!m_streaming)
        return;
    // what was let go of kMaxFramesInFlight frames ago is read by none now
    m_leavingNow = (m_leavingNow + 1) % (VulkanRenderer::kMaxFramesInFlight + 1);
    for (const Span &span : m_leaving[m_leavingNow])
        giveSpan(span);
    m_leaving[m_leavingNow].clear();
    if (!m_copies.empty())
    {
        std::swap(m_staging[frame], m_staging[VulkanRenderer::kMaxFramesInFlight]);
        copyBatch(commands, m_staging[frame].buffer);
    }
    m_waiting = 0;
    if (m_store->started())
        recordShapes(commands);
}

bool VulkanTerrain::copyNow(std::string &error)
{
    if (!m_streaming || m_copies.empty())
        return true;
    // runNow waits for this batch's fence. It uses the writable slot,
    // independent of the frame slots, even when a loading screen is drawing.
    return m_renderer->runNow(
        [&](VkCommandBuffer commands) {
            copyBatch(commands, m_staging[VulkanRenderer::kMaxFramesInFlight].buffer);
        },
        error);
}

void VulkanTerrain::dropStream()
{
    for (Staging &staging : m_staging)
    {
        destroyBuffer(m_device, staging.buffer, staging.memory); // (unmapped with its memory)
        staging = Staging();
    }
    destroyBuffer(m_device, m_streamQuads, m_streamQuadMemory);
    m_streaming = false;
    m_pieceRays.clear();
    m_selected.clear();
    m_fades.clear();
    m_fadingCount = 0;
    m_marks.clear();
    m_streamUsed = 0;
    m_free.clear();
    m_pieceSpans.clear();
    m_holds.clear();
    m_residents.clear();
    for (std::vector<Span> &leaving : m_leaving)
        leaving.clear();
    m_waiting = 0;
    m_copies.clear();
}

//************************************************************************
//
// * ADR 0037: the island for rays
//========================================================================
// Two shapes: the blocks, and the plants apart (a mask of their own, so a
// plant's own pixels need not meet the plants). In the first the blocks
// with no holes come first, as a geometry the card may decide alone, then
// the leaves and other cut-outs, each hit of which the shader looks up:
// which texture, and where in it, from the table of quads.
void VulkanTerrain::rayQuads(std::vector<uint32_t> &quads, std::vector<uint32_t> &indices,
                             uint32_t ends[3]) const
{
    uint32_t gardenVertex = 0;
    const auto take = [&](const Range &range, bool garden) {
        const uint32_t word = VulkanRays::quadWord(range.texture, range.material);
        for (int first = range.first; first + 4 <= range.first + range.count; first += 4)
        {
            const uint32_t v = static_cast<uint32_t>(first);
            // The tour flowers arrive alongside the animals, even outside the show.
            // Only their tips carry sway. Classify the whole quad, not its texture
            // (a pack may replace the picture with one without holes).
            if (m_moving)
            {
                if (swayingQuad(m_movingVertices.data() + v) != garden)
                    continue;
            }
            quads.push_back(v);
            quads.push_back(word);
            // The compute shader writes the garden corners consecutively.
            const uint32_t base = garden ? gardenVertex : v;
            if (garden)
                gardenVertex += 4;
            for (uint32_t corner : {0u, 1u, 2u, 0u, 2u, 3u})
                indices.push_back(base + corner);
        }
    };
    for (int kind = 0; kind < 3; ++kind)
    {
        for (const Chunk &chunk : m_chunks)
            for (const Range &range : kind < 2 || m_moving ? chunk.solid : chunk.plant)
                if (range.texture < m_solid.size() &&
                    (kind == 2 || m_solid[range.texture] == (kind == 0)))
                    take(range, m_moving && kind == 2);
        ends[kind] = static_cast<uint32_t>(quads.size() / 2);
    }
}

bool VulkanTerrain::makeRays(VulkanRays &rays, std::string &error)
{
    if (m_streaming)
        return makeStreamRays(rays, error);
    if (m_raysMade || (!m_moving && m_vertexBuffer == VK_NULL_HANDLE))
        return true;
    dropRays();
    m_rays = &rays;
    if (m_moving)
    {
        // its shape is made every frame (addRays()); the holes once
        m_raysMade = rays.table(m_holes.data(), m_holes.size() * sizeof(uint32_t), m_holeBuffer,
                                m_holeMemory, error) &&
                     m_plantRays->makeMoving(*m_renderer, error);
        if (!m_raysMade)
            dropRays();
        return m_raysMade;
    }
    std::vector<uint32_t> quads, indices;
    uint32_t ends[3];
    rayQuads(quads, indices, ends);
    m_raysMade = true;
    if (quads.empty())
        return true; // (water alone)

    VkBuffer indexBuffer = VK_NULL_HANDLE; // the build's alone
    VkDeviceMemory indexMemory = VK_NULL_HANDLE;
    bool ok = deviceBuffer(*m_renderer, indices.data(), indices.size() * sizeof(uint32_t),
                           VulkanRays::kInputUsage,
                           VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR,
                           VK_ACCESS_2_SHADER_READ_BIT, indexBuffer, indexMemory, error) &&
              rays.table(quads.data(), quads.size() * sizeof(uint32_t), m_quadBuffer, m_quadMemory,
                         error) &&
              rays.table(m_holes.data(), m_holes.size() * sizeof(uint32_t), m_holeBuffer,
                         m_holeMemory, error);
    if (ok)
    {
        VulkanRays::Triangles whole;
        whole.vertices = rays.addressOf(m_vertexBuffer);
        whole.stride = sizeof(BlockMesh::PackedVertex);
        whole.vertexCount = static_cast<uint32_t>(m_vertexBytes / sizeof(BlockMesh::PackedVertex));
        const VkDeviceAddress firstIndex = rays.addressOf(indexBuffer);
        const auto piece = [&](uint32_t from, uint32_t to, bool holes) {
            VulkanRays::Triangles t = whole;
            t.indices = firstIndex + static_cast<VkDeviceSize>(from) * 6 * sizeof(uint32_t);
            t.triangles = (to - from) * 2;
            t.holes = holes;
            return t;
        };
        // (only the pieces there are: the trestles have no holes)
        std::vector<VulkanRays::Triangles> blocks;
        if (ends[0] > 0)
            blocks.push_back(piece(0, ends[0], false));
        if (ends[1] > ends[0])
            blocks.push_back(piece(ends[0], ends[1], true));
        if (!blocks.empty())
            ok = rays.make(blocks, m_blockShape, error);
        // (chunk after chunk, as rayQuads() takes them)
        std::vector<VulkanPlantRays::Patch> patches;
        uint32_t next = ends[1];
        for (const Chunk &chunk : m_chunks)
        {
            VulkanPlantRays::Patch patch;
            patch.first = next;
            for (const Range &range : chunk.plant)
                patch.count += range.texture < m_solid.size() ? range.count / 4 : 0;
            next += patch.count;
            std::copy(chunk.plantLo, chunk.plantLo + 3, patch.lo);
            std::copy(chunk.plantHi, chunk.plantHi + 3, patch.hi);
            patch.sways = chunk.sways;
            // (counted from the plants' first quad)
            patch.first -= ends[1];
            patches.push_back(patch);
        }
        const VkDeviceAddress plantQuads =
            rays.addressOf(m_quadBuffer) +
            static_cast<VkDeviceSize>(ends[1]) * 2 * sizeof(uint32_t);
        ok = ok && m_plantRays->make(*m_renderer, whole.vertices, plantQuads, patches, error);
        m_blockObject.vertices = whole.vertices;
        m_blockObject.vertexStride = whole.stride;
        m_blockObject.quads = rays.addressOf(m_quadBuffer);
        m_blockObject.holes = rays.addressOf(m_holeBuffer);
        m_plantObject = m_blockObject;
        m_blockObject.cutoutQuad = ends[0];
    }
    destroyBuffer(m_device, indexBuffer, indexMemory);
    if (!ok)
        dropRays();
    return ok;
}

void VulkanTerrain::addRays(VulkanRays &rays, VkCommandBuffer commands, int frame)
{
    if (!m_raysMade)
        return;
    std::vector<VkDescriptorImageInfo> pictures;
    pictures.reserve(m_textures.size());
    for (size_t t = 0; t < m_textures.size(); ++t)
        pictures.push_back(
            {*m_samplers[t], m_textures[t].image.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL});
    m_blockObject.picture = m_plantObject.picture = rays.pictures(pictures);
    if (m_moving)
    {
        addMovingRays(rays, commands, frame);
        return;
    }
    if (m_streaming)
    {
        addStreamRays(rays, commands);
        return;
    }
    rays.add(m_blockShape, VulkanRays::kSolid | (m_ride ? VulkanRays::kRide : 0u), m_blockObject);
    m_plantRays->add(rays, commands, m_sun->eye(), m_sun->seconds(), m_plantObject);
}

// What moves, as it stands this frame: its boxes made again in the frame's
// own commands. (Too little to matter if it cannot be: no shadow, no reflection.)
void VulkanTerrain::addMovingRays(VulkanRays &rays, VkCommandBuffer commands, int frame)
{
    const VkBuffer vertices = vertexBuffer(frame);
    auto &words = m_movingQuads;
    auto &indices = m_movingIndices;
    words.clear();
    indices.clear();
    words.reserve(m_movingVertices.size() / 2);
    indices.reserve(m_movingVertices.size() / 4 * 6);
    uint32_t ends[3];
    rayQuads(words, indices, ends);
    if (vertices == VK_NULL_HANDLE || words.empty())
        return;
    const size_t quadBytes = words.size() * sizeof(uint32_t);
    const size_t indexBytes = indices.size() * sizeof(uint32_t);
    const uint32_t plants = ends[2] - ends[1];
    const size_t bytes = quadBytes + indexBytes + plants * 4 * 3 * sizeof(float);
    MovingTable &table = m_movingTables[frame];
    if (bytes > table.capacity)
    {
        destroyBuffer(m_device, table.buffer, table.memory);
        table = MovingTable();
        if (!m_renderer->makeBuffer(static_cast<VkDeviceSize>(bytes * 2),
                                    VulkanRays::kInputUsage | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                                    VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                        VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                                    table.buffer, table.memory, m_movingError))
            return;
        const VkResult result =
            vkMapMemory(m_device, table.memory, 0, VK_WHOLE_SIZE, 0, &table.mapped);
        if (result != VK_SUCCESS)
        {
            m_movingError = failed("vkMapMemory", result);
            destroyBuffer(m_device, table.buffer, table.memory);
            table = MovingTable();
            return;
        }
        table.capacity = bytes * 2;
    }
    std::memcpy(table.mapped, words.data(), quadBytes);
    std::memcpy(static_cast<char *>(table.mapped) + quadBytes, indices.data(), indexBytes);
    const VkDeviceAddress quads = rays.addressOf(table.buffer);
    const VkDeviceAddress firstVertex = rays.addressOf(vertices);
    std::vector<VulkanRays::Triangles> pieces;
    for (uint32_t k = 0; k < 2; ++k) // solid ones, then those with holes (the skins)
    {
        const uint32_t from = k == 0 ? 0 : ends[0];
        if (ends[k] == from)
            continue; // (none: its indices would start past the last one)
        VulkanRays::Triangles t;
        t.vertices = firstVertex;
        t.stride = sizeof(BlockMesh::PackedVertex);
        t.vertexCount = static_cast<uint32_t>(m_movingVertices.size());
        t.indices = quads + quadBytes + static_cast<VkDeviceSize>(from) * 6 * sizeof(uint32_t);
        t.triangles = (ends[k] - from) * 2;
        t.holes = k == 1;
        pieces.push_back(t);
    }
    VulkanRays::Object object;
    object.vertices = firstVertex;
    object.vertexStride = sizeof(BlockMesh::PackedVertex);
    object.quads = quads;
    object.holes = rays.addressOf(m_holeBuffer);
    object.cutoutQuad = ends[0];
    object.picture = m_blockObject.picture;
    if (!pieces.empty() && rays.makeNow(commands, frame, pieces, m_movingShape, m_movingError))
        rays.add(m_movingShape.shapes[frame], VulkanRays::kMovers, object);

    if (plants)
    {
        object.quads += static_cast<VkDeviceSize>(ends[1]) * 2 * sizeof(uint32_t);
        object.cutoutQuad = 0;
        VulkanRays::Triangles flowers;
        flowers.vertices = quads + quadBytes + indexBytes;
        flowers.stride = 3 * sizeof(float);
        flowers.vertexCount = plants * 4;
        flowers.indices =
            quads + quadBytes + static_cast<VkDeviceSize>(ends[1]) * 6 * sizeof(uint32_t);
        flowers.triangles = plants * 2;
        flowers.holes = true;
        m_plantRays->bendMoving(commands, firstVertex, object.quads, flowers.vertices, plants,
                                m_sun->seconds());
        if (rays.makeNow(commands, frame, {flowers}, m_gardenShape, m_movingError))
            rays.add(m_gardenShape.shapes[frame], VulkanRays::kPlants, object);
    }
}

//************************************************************************
//
// * ADR 0045: a map in pieces for rays
//========================================================================
// A shape for each piece, in the numbers the pieces have. Here only what they
// all share; the shapes themselves are built in the frames' own commands.
bool VulkanTerrain::makeStreamRays(VulkanRays &rays, std::string &error)
{
    if (!m_streamRayError.empty())
    {
        // (once: asked again, it is tried again, as VulkanSun does)
        error = m_streamRayError;
        m_streamRayError.clear();
        m_raysUnasked = kKeptFrames;
        return false;
    }
    m_raysUnasked = 0;
    if (m_raysMade)
        return true;
    dropRays();
    m_rays = &rays;
    if (!rays.table(m_holes.data(), m_holes.size() * sizeof(uint32_t), m_holeBuffer, m_holeMemory,
                    error) ||
        !m_store->start(*m_renderer, static_cast<int>(m_chunks.size()), error))
    {
        dropRays();
        return false;
    }
    m_streamAddress = rays.addressOf(m_vertexBuffer);
    m_streamQuadAddress = rays.addressOf(m_streamQuads);
    m_indexAddress = rays.addressOf(m_indexBuffer);
    if (!m_plantRays->beginStream(*m_renderer, m_streamAddress, m_streamQuadAddress, m_indexAddress,
                                  error))
    {
        dropRays();
        return false;
    }
    m_blockObject = VulkanRays::Object();
    m_blockObject.vertices = m_streamAddress;
    m_blockObject.vertexStride = sizeof(BlockMesh::PackedVertex);
    m_blockObject.holes = rays.addressOf(m_holeBuffer);
    m_plantObject = m_blockObject;
    m_raysMade = true;
    return true;
}

// Whether all that is shown has its shape, once after they were asked for;
// `wait`: build them now, while a world loads.
bool VulkanTerrain::raysReady(bool wait, std::string &error)
{
    if (!m_streaming || m_raysCaughtUp || !m_raysMade)
        return true;
    if (!wait)
        return false;
    m_renderer->waitIdle();
    if (!copyNow(error))
        return false;
    while (!m_raysCaughtUp && m_streamRayError.empty())
        if (!m_renderer->runNow(
                [&](VkCommandBuffer commands) {
                    m_store->frame(commands);
                    buildShapes(commands);
                },
                error))
            return false;
    return m_raysCaughtUp;
}

// In each frame, after its copies: what is new gets its shape, and when no
// rays were asked for in a while all of them go.
void VulkanTerrain::recordShapes(VkCommandBuffer commands)
{
    m_store->frame(commands);
    if (++m_raysUnasked <= kKeptFrames)
    {
        buildShapes(commands);
        return;
    }
    m_raysUnasked = kKeptFrames;
    m_raysCaughtUp = false;
    if (m_streamShapes == 0)
        return;
    for (int number : m_residents)
        if (PieceRays &rays = m_pieceRays[static_cast<size_t>(number)]; rays.built)
        {
            m_store->drop(number);
            rays.built = false;
        }
    m_streamShapes = 0;
}

void VulkanTerrain::buildShapes(VkCommandBuffer commands)
{
    m_orders.clear();
    uint32_t triangles = 0;
    bool left = false;
    const auto order = [&](int number) {
        PieceRays &rays = m_pieceRays[static_cast<size_t>(number)];
        const uint32_t quads = rays.opaque + rays.cutout;
        if (rays.built || quads == 0)
            return;
        if (triangles > 0 && triangles + quads * 2 > kBuiltTriangles)
        {
            left = true;
            return;
        }
        triangles += quads * 2;
        rays.built = true;
        ++m_streamShapes;
        VulkanRays::Store::Order next;
        next.number = number;
        const auto piece = [&](uint32_t first, uint32_t count, bool holes) {
            if (count == 0)
                return;
            VulkanRays::Triangles t;
            t.vertices = m_streamAddress +
                         static_cast<VkDeviceSize>(first) * 4 * sizeof(BlockMesh::PackedVertex);
            t.stride = sizeof(BlockMesh::PackedVertex);
            t.vertexCount = count * 4;
            t.indices = m_indexAddress; // (0 1 2 0 2 3 from its own first vertex on)
            t.triangles = count * 2;
            t.holes = holes;
            next.pieces.push_back(t);
        };
        // (put there with other pictures: which had holes then is not what has
        // now, so the shader looks at them all)
        const bool sorted = rays.pictures == m_pictureVersion;
        if (!sorted)
        {
            rays.cutout = quads;
            rays.opaque = 0;
        }
        piece(rays.first, rays.opaque, false);
        piece(rays.first + rays.opaque, rays.cutout, true);
        m_orders.push_back(std::move(next));
    };
    for (int number : m_selected) // what is seen before what may be
        order(number);
    m_raysCaughtUp = m_raysCaughtUp || !left;
    for (int number : m_residents)
        order(number);
    if (m_orders.empty() || m_store->make(commands, m_orders, m_streamRayError))
        return;
    // (no room: the shadow maps from the next frame on)
    for (const VulkanRays::Store::Order &made : m_orders)
        if (!m_store->shape(made.number).made())
        {
            m_pieceRays[static_cast<size_t>(made.number)].built = false;
            --m_streamShapes;
        }
}

void VulkanTerrain::addStreamRays(VulkanRays &rays, VkCommandBuffer commands)
{
    const float *const eye = m_sun->eye();
    m_plantPieces.clear();
    for (int number : m_selected)
    {
        // Of two that change places the rays meet one, or both would shade each
        // other; but those from the pixels of either meet that one, or the
        // half in the pixels of the other would lie in the shadow of ground
        // that is not drawn there, and change all at once half way.
        const Chunk &chunk = m_chunks[static_cast<size_t>(number)];
        const PieceRays &piece = m_pieceRays[static_cast<size_t>(number)];
        const uint32_t halves = chunk.pattern == 0.0f || !chunk.paired ? kRaysKept | kRaysRest
                                : chunk.pattern > 0.0f                 ? kRaysKept
                                                                       : kRaysRest;
        const bool met = chunk.casts || (chunk.pattern != 0.0f && chunk.paired);
        if (piece.built && met)
        {
            VulkanRays::Object object = m_blockObject;
            object.quads =
                m_streamQuadAddress + static_cast<VkDeviceSize>(piece.first) * kQuadBytes;
            object.cutoutQuad = piece.opaque;
            float away = 0.0f;
            for (int k = 0; k < 3; ++k)
            {
                const float off =
                    (std::max)((std::max)(chunk.lo[k] - eye[k], eye[k] - chunk.hi[k]), 0.0f);
                away += off * off;
            }
            rays.add(m_store->shape(number),
                     (chunk.casts ? VulkanRays::kSolid : 0u) | halves |
                         (number >= m_ridePieces ? VulkanRays::kRide : 0u),
                     object, away > kHolesSeen * kHolesSeen);
        }
        if (piece.plantCount > 0 && chunk.casts)
        {
            VulkanPlantRays::Piece plants;
            plants.number = number;
            plants.stamp = piece.stamp;
            plants.patch.first = piece.plantFirst;
            plants.patch.count = piece.plantCount;
            plants.patch.sways = chunk.sways;
            std::copy(chunk.plantLo, chunk.plantLo + 3, plants.patch.lo);
            std::copy(chunk.plantHi, chunk.plantHi + 3, plants.patch.hi);
            m_plantPieces.push_back(plants);
        }
    }
    m_plantRays->follow(m_plantPieces, m_sun->eye());
    m_plantRays->add(rays, commands, m_sun->eye(), m_sun->seconds(), m_plantObject);
}

// (with the card idle)
void VulkanTerrain::dropRays()
{
    m_raysMade = m_raysCaughtUp = false;
    m_store->stop();
    m_streamShapes = 0;
    for (PieceRays &piece : m_pieceRays)
        piece.built = false;
    if (!m_rays)
        return;
    m_rays->picturesChanged();
    m_rays->drop(m_movingShape);
    m_rays->drop(m_gardenShape);
    for (MovingTable &table : m_movingTables)
    {
        destroyBuffer(m_device, table.buffer, table.memory);
        table = MovingTable();
    }
    m_rays->drop(m_blockShape);
    m_plantRays->drop();
    destroyBuffer(m_device, m_quadBuffer, m_quadMemory);
    destroyBuffer(m_device, m_holeBuffer, m_holeMemory);
    m_rays = nullptr;
}

void VulkanTerrain::dropWorld()
{
    dropRays();
    dropStream();
    if (m_vertexBuffer != VK_NULL_HANDLE)
        vkDestroyBuffer(m_device, m_vertexBuffer, nullptr);
    if (m_vertexMemory != VK_NULL_HANDLE)
        vkFreeMemory(m_device, m_vertexMemory, nullptr);
    if (m_indexBuffer != VK_NULL_HANDLE)
        vkDestroyBuffer(m_device, m_indexBuffer, nullptr);
    if (m_indexMemory != VK_NULL_HANDLE)
        vkFreeMemory(m_device, m_indexMemory, nullptr);
    m_vertexBuffer = m_indexBuffer = VK_NULL_HANDLE;
    m_vertexMemory = m_indexMemory = VK_NULL_HANDLE;
    m_indexQuads = 0;
    m_vertexBytes = 0;
    m_motionSequence = 0;
    m_visible.clear();
    m_chunks.clear();
    m_hasWater = m_hasGlass = false;
    for (bool &recorded : m_recorded)
        recorded = false; // (nothing for seeThrough() until record() again)
}

//************************************************************************
//
// * Step 10b: what moves, written again each frame
//========================================================================
void VulkanTerrain::setMoving(const LandWorld::PackedChunk &chunk)
{
    if (m_device == VK_NULL_HANDLE)
        return;
    if (!m_moving)
    {
        m_renderer->waitIdle(); // an island's buffers may still be read
        dropWorld();
        m_moving = true;
    }
    m_previousRanges.clear();
    m_previousMoving.clear();
    if (m_keepMoving && !m_chunks.empty())
    {
        m_previousRanges.swap(m_chunks.front().solid);
        m_previousMoving.swap(m_movingVertices);
    }
    m_keepMoving = false;
    m_visible.clear();
    m_selected.clear();
    m_chunks.clear();
    Chunk moving;
    for (int k = 0; k < 3; ++k)
    {
        moving.lo[k] = chunk.lo[k];
        moving.hi[k] = chunk.hi[k];
    }
    int longest = 0;
    for (const BlockMesh::Range &range : chunk.solid.ranges)
        if (range.count >= 4)
        {
            moving.solid.push_back({range.texture, range.first, range.count, range.material});
            longest = (std::max)(longest, range.count);
        }
    if (!moving.solid.empty())
        m_chunks.push_back(std::move(moving));
    m_movingVertices = chunk.solid.memory;
    m_vertexBytes = m_movingVertices.size() * sizeof(BlockMesh::PackedVertex);
    ++m_movingVersion; // every frame in flight's copy is out of date
    // The index buffer is shared by the frames in flight and read where it
    // is on the card, so it is made again (after waiting) only when a range
    // is longer than it reaches: rarely, as the moving things stay as many.
    if (longest > m_indexQuads * 4)
    {
        m_renderer->waitIdle();
        if (m_indexBuffer != VK_NULL_HANDLE)
            vkDestroyBuffer(m_device, m_indexBuffer, nullptr);
        if (m_indexMemory != VK_NULL_HANDLE)
            vkFreeMemory(m_device, m_indexMemory, nullptr);
        m_indexBuffer = VK_NULL_HANDLE;
        m_indexMemory = VK_NULL_HANDLE;
        m_indexQuads = 0;
        const int quads = longest / 4 * 2; // room to grow
        const std::vector<uint32_t> indices = quadIndices(quads);
        if (deviceBuffer(*m_renderer, indices.data(), indices.size() * sizeof(uint32_t),
                         VK_BUFFER_USAGE_INDEX_BUFFER_BIT, VK_PIPELINE_STAGE_2_INDEX_INPUT_BIT,
                         VK_ACCESS_2_INDEX_READ_BIT, m_indexBuffer, m_indexMemory, m_movingError))
            m_indexQuads = quads;
        else
            m_chunks.clear(); // nothing drawn; movingError() says why
    }
    if (!m_chunks.empty())
        m_selected.push_back(0);
}

// Lets go of the moving things (the card is idle): their buffers, their
// vertices and what went wrong with them.
void VulkanTerrain::dropMoving()
{
    for (MovingBuffer &buffer : m_movingBuffers)
    {
        destroyBuffer(m_device, buffer.buffer, buffer.memory); // (unmapped with its memory)
        buffer = MovingBuffer();
    }
    m_moving = m_keepMoving = false;
    m_previousRanges.clear();
    std::vector<BlockMesh::PackedVertex>().swap(m_previousMoving);
    std::vector<BlockMesh::PackedVertex>().swap(m_movingVertices);
    m_movingError.clear();
}

// The vertices a frame in flight draws: the island's, on the card; or the
// moving things', copied into this frame in flight's own buffer the first
// time one of its passes asks for them (its fence was waited for, so the
// card is done with what it held), and read by the card from where they
// are (host visible, as VulkanSeaLife's boxes): too few bytes, changing too
// often, to be worth a copy onto the card.
VkBuffer VulkanTerrain::vertexBuffer(int frame)
{
    if (!m_moving)
        return m_vertexBuffer;
    if (m_movingVertices.empty() || m_indexBuffer == VK_NULL_HANDLE)
        return VK_NULL_HANDLE;
    MovingBuffer &buffer = m_movingBuffers[frame];
    if (buffer.version == m_movingVersion)
        return buffer.buffer;
    const size_t current = m_movingVertices.size() * sizeof(BlockMesh::PackedVertex);
    const size_t previous = m_previousMoving.size() * sizeof(BlockMesh::PackedVertex);
    const size_t bytes = current + previous;
    if (bytes > buffer.capacity)
    {
        destroyBuffer(m_device, buffer.buffer, buffer.memory);
        buffer = MovingBuffer();
        if (!m_renderer->makeBuffer(
                static_cast<VkDeviceSize>(bytes * 2),
                VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VulkanRays::inputUsage(*m_renderer),
                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                buffer.buffer, buffer.memory, m_movingError))
            return VK_NULL_HANDLE;
        const VkResult result =
            vkMapMemory(m_device, buffer.memory, 0, VK_WHOLE_SIZE, 0, &buffer.mapped);
        if (result != VK_SUCCESS)
        {
            m_movingError = failed("vkMapMemory", result);
            destroyBuffer(m_device, buffer.buffer, buffer.memory);
            buffer = MovingBuffer();
            return VK_NULL_HANDLE;
        }
        buffer.capacity = bytes * 2;
    }
    std::memcpy(buffer.mapped, m_movingVertices.data(), current);
    if (previous)
        std::memcpy(static_cast<char *>(buffer.mapped) + current, m_previousMoving.data(),
                    previous);
    buffer.version = m_movingVersion;
    m_movingError.clear(); // drawn, whatever failed before
    return buffer.buffer;
}

//************************************************************************
//
// * Each frame
//========================================================================
void VulkanTerrain::set(const float glViewProjection[16], const BlockMesh::Lights &lights)
{
    std::memcpy(m_glViewProjection, glViewProjection, sizeof(m_glViewProjection));
    m_next = frameData(glViewProjection, lights);
}

void VulkanTerrain::record(VkCommandBuffer commands, int frame, VkExtent2D extent)
{
    m_chunksDrawn = 0;
    m_drawCalls = 0;
    m_materialDraws = 0;
    m_solidDraws = 0;
    const VkFormat format = m_renderer ? m_renderer->colorFormat() : VK_FORMAT_UNDEFINED;
    // (ADR 0037: and when the shadows turn from maps to rays or back)
    if (format != VK_FORMAT_UNDEFINED && m_sets.layout() != VK_NULL_HANDLE &&
        (format != m_pipelineFormat || (m_sun && m_sun->on() && raysOn() != m_windowRays)))
    {
        if (m_pipeline != VK_NULL_HANDLE || m_sunPipeline != VK_NULL_HANDLE)
            m_renderer->waitIdle();
        for (VkPipeline *pipeline :
             {&m_pipeline, &m_sunPipeline, &m_windowSeeDepth, &m_windowSeeColour, &m_basicSeeDepth,
              &m_basicSeeColour, &m_solidPipeline, &m_sunSolidPipeline})
            destroyPipeline(m_device, *pipeline);
        std::string error;
        makePipeline(format, error); // none: no terrain until the format changes again
    }
    // Lighting: Sun (step 7) or the fixed lights
    const bool sunLit = m_sun && m_sun->on() && m_sunPipeline != VK_NULL_HANDLE;
    m_recorded[frame] = false;
    if (m_pipeline == VK_NULL_HANDLE || !uploaded())
        return;
    m_recorded[frame] = true; // (for seeThrough(), later in this frame)
    m_windowSunLit = sunLit;

    // This frame in flight's uniform buffer: its fence was waited for.
    m_sets.write(frame, VulkanSun::kMainPass, m_next);
    if (!begin(commands, frame, VulkanSun::kMainPass, sunLit ? m_sunPipeline : m_pipeline, sunLit,
               extent))
        return;
    const VulkanRenderer::TimeScope timed(m_renderer, commands, m_part); // (F3, step 10j)
    Pipelines pipelines;
    pipelines.cutout = sunLit ? m_sunPipeline : m_pipeline;
    pipelines.solid = sunLit ? m_sunSolidPipeline : m_solidPipeline;
    pipelines.front = frontOf(m_next.viewProjection);
    pipelines.sunLit = sunLit;
    drawChunks(commands, m_glViewProjection, pipelines);
}

void VulkanTerrain::readyScene(VkFormat colorFormat, VkFormat depthFormat)
{
    if (!m_sun || !m_sun->on() || m_sets.layout() == VK_NULL_HANDLE ||
        (colorFormat == m_hdrFormat && raysOn() == m_hdrRays))
        return;
    if (m_hdrPipeline != VK_NULL_HANDLE)
        m_renderer->waitIdle();
    destroyPipeline(m_device, m_hdrPipeline);
    destroyPipeline(m_device, m_seeDepthPipeline);
    destroyPipeline(m_device, m_seeColourPipeline);
    destroyPipeline(m_device, m_hdrSolidPipeline);
    std::string error;
    makeHdrPipeline(colorFormat, depthFormat, error); // none: not drawn in them
}

// Step 8a: into one of the sea's pictures, lit by the sun, with the pass's
// camera: its clip space is OpenGL's turned to Vulkan's depth but not
// turned over (the sea's pictures keep OpenGL's rows, see VulkanSea).
int VulkanTerrain::recordScene(VkCommandBuffer commands, int frame,
                               const VulkanSea::ScenePass &pass)
{
    if (pass.first)
    {
        m_drawCalls = 0; // the frame's first picture (no reflection under the water)
        m_materialDraws = 0;
        m_solidDraws = 0;
    }
    m_visible.clear();
    if (!m_sun || !m_sun->on() || !uploaded() || m_sets.layout() == VK_NULL_HANDLE)
        return 0;
    readyScene(pass.colorFormat, pass.depthFormat);
    if (m_hdrPipeline == VK_NULL_HANDLE)
        return 0;
    FrameData data = m_next;
    std::memcpy(data.viewProjection, pass.clip, sizeof(data.viewProjection));
    // The sun shader has its own lights. Use the otherwise unused ambient
    // slot to preserve the projection's depth terms before view translation.
    if (m_streaming && pass.depthScale > 0)
    {
        data.ambient[0] = pass.depthScale;
        data.ambient[1] = pass.depthOffset;
        data.ambient[3] = -1.0f;
    }
    m_sets.write(frame, pass.pass, data);
    const int before = m_drawCalls;
    if (!begin(commands, frame, pass.pass, m_hdrPipeline, true, pass.extent))
        return 0;
    const VulkanRenderer::TimeScope timed(m_renderer, commands, m_part);
    Pipelines pipelines;
    pipelines.mipBias = pass.mipBias;
    pipelines.clipBelowY = pass.clipBelowY;
    pipelines.cutout = m_hdrPipeline;
    pipelines.solid = m_hdrSolidPipeline;
    pipelines.front = frontOf(pass.clip);
    drawChunks(commands, pass.glClip, pipelines);
    return m_drawCalls - before;
}

// Replay only moving batches in the main view. The fragment shader rejects
// pixels that did not win the depth test, including holes in cutout foliage.
void VulkanTerrain::recordMotion(const VulkanDlss::Motion &motion)
{
    if (!m_sun)
        return;
    const float seconds = m_sun->seconds();
    const float prior = m_previousSeconds;
    m_previousSeconds = seconds;
    const bool continuous = m_motionSequence + 1 == motion.sequence;
    m_motionSequence = motion.sequence;
    m_keepMoving = m_moving;
    if (motion.reset || !continuous || m_visible.empty() || !m_indexBuffer)
        return;
    const auto vertices = vertexBuffer(motion.frame);
    if (!vertices)
        return;
    const auto cmd = motion.commands;
    const VkBuffer streams[] = {vertices, vertices};
    // 128-byte push limit: the previous depth row isn't needed for XY motion.
    float data[32]{};
    std::memcpy(data, motion.current, 16 * sizeof(float));
    for (int col = 0; col < 4; ++col)
    {
        data[16 + col] = motion.previous[4 * col];
        data[20 + col] = motion.previous[4 * col + 1];
        data[24 + col] = motion.previous[4 * col + 3];
    }
    data[28] = seconds;
    data[29] = prior;
    data[30] = m_moving ? 1.0f : 0.0f;
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, motion.terrain);
    vkCmdPushConstants(cmd, motion.layout,
                       VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(data),
                       data);
    vkCmdBindIndexBuffer(cmd, m_indexBuffer, 0, VK_INDEX_TYPE_UINT32);
    const VkDeviceSize stride = sizeof(BlockMesh::PackedVertex);
    // (the animals of two islands are two batches of the same picture: each
    // goes with the first of the last frame's that no other one has)
    std::vector<bool> taken(m_previousRanges.size(), false);
    for (const Chunk *chunk : m_visible)
    {
        if (!m_moving && !chunk->sways)
            continue;
        for (const auto &range : m_moving ? chunk->solid : chunk->plant)
        {
            const VkDeviceSize first = static_cast<VkDeviceSize>(range.first) * stride;
            VkDeviceSize offsets[] = {first, first};
            if (m_moving)
            {
                // A changing particle count may shift every later batch.
                size_t was = 0;
                while (was < m_previousRanges.size() &&
                       (taken[was] || m_previousRanges[was].texture != range.texture ||
                        m_previousRanges[was].count != range.count))
                    ++was;
                if (was == m_previousRanges.size())
                    continue;
                taken[was] = true;
                offsets[1] =
                    m_vertexBytes + static_cast<VkDeviceSize>(m_previousRanges[was].first) * stride;
            }
            vkCmdBindVertexBuffers(cmd, 0, 2, streams, offsets);
            vkCmdDrawIndexed(cmd, static_cast<uint32_t>(range.count / 4 * 6), 1, 0, 0, 0);
        }
    }
}

// Step 9c, after recordScene into the same picture (its pass's uniform
// buffer written there): the glass, and with `withWater` the water. The
// draws are gathered once and drawn twice: the depth, then the colour.
int VulkanTerrain::recordSeeThrough(VkCommandBuffer commands, int frame,
                                    const VulkanSea::ScenePass &pass, bool withWater)
{
    if (!(m_hasGlass || (withWater && m_hasWater)) || !m_sun || !m_sun->on() || !uploaded() ||
        m_seeDepthPipeline == VK_NULL_HANDLE || m_seeColourPipeline == VK_NULL_HANDLE ||
        pass.colorFormat != m_hdrFormat)
        return 0; // (the sea floor has neither: nothing bound for it)
    if (!gatherSeeThrough(pass.glClip, withWater) ||
        !begin(commands, frame, pass.pass, m_seeDepthPipeline, true, pass.extent))
        return 0;
    const VulkanRenderer::TimeScope timed(m_renderer, commands, PerfStage::Water);
    const int draws = replaySeeThrough(commands);
    // (the same layout: the sets stay bound)
    vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_seeColourPipeline);
    return draws + replaySeeThrough(commands);
}

bool VulkanTerrain::gatherSeeThrough(const float glClip[16], bool withWater)
{
    const Frustum view(glClip);
    m_draws.clear();
    const bool patterns = m_sun && m_sun->on(); // (the fixed lights' shader knows none)
    for (int number : m_selected)
        if (const Chunk &chunk = m_chunks[static_cast<size_t>(number)];
            chunk.shown && (patterns || chunk.casts) && view.sees(chunk.lo, chunk.hi))
        {
            const float fade = patterns ? chunk.pattern : 0.0f;
            if (withWater)
                for (const Range &range : chunk.water)
                    m_draws.push_back({range.texture, range.first, range.count, range.material,
                                       range.fullAlpha, fade});
            for (const Range &range : chunk.glass)
                m_draws.push_back({range.texture, range.first, range.count, range.material,
                                   range.fullAlpha, fade});
        }
    // sorted by texture as drawChunks' (BlockMesh::Arena::draw's order)
    std::sort(m_draws.begin(), m_draws.end(), [](const Draw &a, const Draw &b) {
        return a.texture != b.texture ? a.texture < b.texture : a.first < b.first;
    });
    return !m_draws.empty();
}

// Step 10e, into the window after everything solid (TrainView's last
// draw: LandWorld::drawWater, the glass and the water), with this frame's
// main pass numbers record() wrote, lit as it lit the rest.
void VulkanTerrain::recordWindowSeeThrough(VkCommandBuffer commands, int frame, VkExtent2D extent)
{
    m_windowSeeThroughDraws = 0;
    const bool recorded = m_recorded[frame];
    m_recorded[frame] = false; // used: the next frame's record() must come first again
    const VkPipeline depth = m_windowSunLit ? m_windowSeeDepth : m_basicSeeDepth;
    const VkPipeline colour = m_windowSunLit ? m_windowSeeColour : m_basicSeeColour;
    if (!recorded || !(m_hasGlass || m_hasWater) || depth == VK_NULL_HANDLE ||
        colour == VK_NULL_HANDLE || !gatherSeeThrough(m_glViewProjection, true) ||
        !begin(commands, frame, VulkanSun::kMainPass, depth, m_windowSunLit, extent))
        return;
    const VulkanRenderer::TimeScope timed(m_renderer, commands, PerfStage::Water);
    m_windowSeeThroughDraws = replaySeeThrough(commands);
    vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, colour);
    m_windowSeeThroughDraws += replaySeeThrough(commands);
}

int VulkanTerrain::replaySeeThrough(VkCommandBuffer commands)
{
    int draws = 0;
    unsigned int bound = ~0u;
    float pushedMaterial = -1.0f, pushedFade = 0.0f;
    for (const Draw &draw : m_draws)
    {
        if (draw.texture >= m_textures.size())
            continue;
        if (draw.texture != bound)
        {
            vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_sets.layout(), 1,
                                    1, &m_textures[draw.texture].set, 0, nullptr);
            bound = draw.texture;
        }
        pushMaterial(commands, draw.material, draw.pattern, pushedMaterial, pushedFade);
        vkCmdDrawIndexed(commands, static_cast<uint32_t>(draw.count / 4 * 6), 1, 0, draw.first, 0);
        ++draws;
    }
    return draws;
}

// Step 10c: what the next draws are made of (blocksSun.vert hands it to
// sun.frag), pushed only when it changes: a texture's ranges all carry its
// one material (LandWorld's landMaterials()), so about once a texture; and the
// pattern of those that change places (Chunk::pattern), else 0.
// `pushedMaterial` starts as -1, which no tag is: the first draw always pushes.
void VulkanTerrain::pushMaterial(VkCommandBuffer commands, float material, float fade,
                                 float &pushedMaterial, float &pushedFade) const
{
    if (!m_sun || (material == pushedMaterial && fade == pushedFade))
        return; // (without the sun the layout has no push constants)
    const float tag[4] = {material, fade, 0.0f, 0.0f};
    vkCmdPushConstants(commands, m_sets.layout(), VK_SHADER_STAGE_VERTEX_BIT, kMaterialOffset,
                       sizeof(tag), tag);
    pushedMaterial = material;
    pushedFade = fade;
}

bool VulkanTerrain::hasLandWater(const float glClip[16]) const
{
    if (m_vertexBuffer == VK_NULL_HANDLE || !m_hasWater)
        return false;
    const Frustum view(glClip);
    for (int number : m_selected)
        if (const Chunk &chunk = m_chunks[static_cast<size_t>(number)];
            chunk.casts && !chunk.water.empty() && view.sees(chunk.waterLo, chunk.waterHi))
            return true;
    return false;
}

bool VulkanTerrain::roundLandWater(const float eye[3]) const
{
    if (m_vertexBuffer == VK_NULL_HANDLE || !m_hasWater)
        return false;
    for (int number : m_selected)
        if (const Chunk &chunk = m_chunks[static_cast<size_t>(number)];
            chunk.casts && !chunk.water.empty() &&
            BlockMesh::maybeInWater(eye, chunk.waterLo, chunk.waterHi))
            return true;
    return false;
}

// The water's faces of the chunks `glClip` sees (LandWorld::
// drawWaterSurface), in BlockMesh::Arena::draw's order as drawChunks has
// it. The sea's pipeline and set are bound: only the vertices here, the
// textures the water's display lists bind in OpenGL unread by its shader.
int VulkanTerrain::recordLandWater(VkCommandBuffer commands, const float glClip[16])
{
    if (m_vertexBuffer == VK_NULL_HANDLE || !m_hasWater)
        return 0;
    const Frustum view(glClip);
    m_draws.clear();
    for (int number : m_selected)
        if (const Chunk &chunk = m_chunks[static_cast<size_t>(number)];
            chunk.casts && !chunk.water.empty() && view.sees(chunk.waterLo, chunk.waterHi))
            for (const Range &range : chunk.water)
                m_draws.push_back({range.texture, range.first, range.count, range.material});
    std::sort(m_draws.begin(), m_draws.end(), [](const Draw &a, const Draw &b) {
        return a.texture != b.texture ? a.texture < b.texture : a.first < b.first;
    });
    if (m_draws.empty())
        return 0;
    const VkDeviceSize offset = 0;
    vkCmdBindVertexBuffers(commands, 0, 1, &m_vertexBuffer, &offset);
    vkCmdBindIndexBuffer(commands, m_indexBuffer, 0, VK_INDEX_TYPE_UINT32);
    for (const Draw &draw : m_draws)
        vkCmdDrawIndexed(commands, static_cast<uint32_t>(draw.count / 4 * 6), 1, 0, draw.first, 0);
    return static_cast<int>(m_draws.size());
}

bool VulkanTerrain::begin(VkCommandBuffer commands, int frame, int pass, VkPipeline pipeline,
                          bool sunLit, VkExtent2D extent)
{
    const VkBuffer vertices = vertexBuffer(frame);
    if (vertices == VK_NULL_HANDLE)
        return false;
    vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
    if (sunLit)
    {
        vkCmdPushConstants(commands, m_sets.layout(), VK_SHADER_STAGE_VERTEX_BIT, kGlowOffset,
                           sizeof(m_glow), m_glow);
        const VkDescriptorSet sunSet = m_sun->set(frame, pass);
        vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_sets.layout(), 2, 1,
                                &sunSet, 0, nullptr);
    }
    VkViewport viewport{
        0.0f, 0.0f, static_cast<float>(extent.width), static_cast<float>(extent.height),
        0.0f, 1.0f};
    vkCmdSetViewport(commands, 0, 1, &viewport);
    VkRect2D scissor{{0, 0}, extent};
    vkCmdSetScissor(commands, 0, 1, &scissor);
    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_sets.layout(), 0, 1,
                            &m_sets.frameSet(frame, pass), 0, nullptr);
    const VkDeviceSize offset = 0;
    vkCmdBindVertexBuffers(commands, 0, 1, &vertices, &offset);
    vkCmdBindIndexBuffer(commands, m_indexBuffer, 0, VK_INDEX_TYPE_UINT32);
    return true;
}

// Step 10l (ADR 0029): which way round a face's front is, as OpenGL's
// counterClockwiseFront() picks glFrontFace. Vulkan names the turn as seen
// in the picture as stored (its rows from the top), so a window's camera
// (turned over into Vulkan's clip space, see vulkanFromOpenGL) and the
// sea's pictures (OpenGL's rows kept) agree on one rule: counter-clockwise
// when the clip space's determinant is positive, clockwise when a mirror
// (the reflection) or a depth running backwards (Top's ortho) turns it.
VkFrontFace VulkanTerrain::frontOf(const float clip[16])
{
    static const float identity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    // (counterClockwiseFront: the determinant negative)
    return BlockMesh::counterClockwiseFront(identity, clip) ? VK_FRONT_FACE_CLOCKWISE
                                                            : VK_FRONT_FACE_COUNTER_CLOCKWISE;
}

void VulkanTerrain::drawChunks(VkCommandBuffer commands, const float glClip[16],
                               const Pipelines &pipelines)
{
    // The chunks in view (LandWorld::draw's test), the blocks and then the
    // plants, as OpenGL draws them. Within each, the draws sorted by
    // texture, then by first vertex: chunk order within a texture (the
    // chunks lie in the buffer in their order), as BlockMesh::Arena::draw
    // sorts them, so each texture is bound once. std::sort with that tie
    // break gives stable_sort's order without its scratch memory.
    const Frustum view(glClip);
    m_visible.clear();
    for (int number : m_selected)
        if (const Chunk &chunk = m_chunks[static_cast<size_t>(number)];
            chunk.shown && (pipelines.sunLit || chunk.casts) &&
            (!m_streaming || chunk.hi[1] >= pipelines.clipBelowY) && view.sees(chunk.lo, chunk.hi))
            m_visible.push_back(&chunk);
    m_chunksDrawn = static_cast<int>(m_visible.size());
    VkPipeline pipeline = pipelines.cutout; // begin() bound it
    for (int pass = 0; pass < 2; ++pass)
    {
        m_draws.clear();
        for (const Chunk *chunk : m_visible)
        {
            const float fade = pipelines.sunLit ? chunk->pattern : 0.0f;
            for (const Range &range : pass == 0 ? chunk->solid : chunk->plant)
                if (!m_streaming ||
                    (range.hi[1] >= pipelines.clipBelowY && view.sees(range.lo, range.hi)))
                    m_draws.push_back({range.texture, range.first, range.count, range.material,
                                       range.fullAlpha, fade});
        }
        std::sort(m_draws.begin(), m_draws.end(), [](const Draw &a, const Draw &b) {
            if (a.texture != b.texture)
                return a.texture < b.texture;
            if ((a.pattern != 0.0f) != (b.pattern != 0.0f))
                return a.pattern == 0.0f;
            return a.first < b.first;
        });
        unsigned int bound = ~0u;
        float pushedMaterial = -1.0f, pushedFade = 0.0f;
        for (const Draw &draw : m_draws)
        {
            if (draw.texture >= m_textures.size())
                continue;
            // Step 10l: settled blocks of a texture with no cut-out use the
            // solid pipeline (Early-Z, backs culled); cross-fading draws and
            // plants use the cut-out pipeline for screen-door Bayer discard.
            const bool solid = pass == 0 && m_solid[draw.texture] && draw.pattern == 0.0f;
            const VkPipeline want =
                solid && pipelines.solid != VK_NULL_HANDLE ? pipelines.solid : pipelines.cutout;
            if (want != pipeline)
            {
                vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, want);
                if (want == pipelines.solid && m_cullSolidBacks) // (its dynamic state)
                    vkCmdSetFrontFace(commands, pipelines.front);
                pipeline = want;
            }
            if (draw.texture != bound)
            {
                const auto &picture = m_textures[draw.texture];
                const VkDescriptorSet set =
                    m_samplers[draw.texture] == &m_clamp
                        ? picture.set
                        : m_sets.detailed(draw.texture, picture.set, picture.image.view,
                                          m_samplers[draw.texture] == &m_repeat, pipelines.mipBias);
                vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_sets.layout(),
                                        1, 1, &set, 0, nullptr);
                bound = draw.texture;
            }
            pushMaterial(commands, draw.material, draw.pattern, pushedMaterial, pushedFade);
            if (draw.material > 0.0f)
                ++m_materialDraws;
            // 6 indices for each 4 vertices, read from index 0, each one
            // plus this range's first vertex
            vkCmdDrawIndexed(commands, static_cast<uint32_t>(draw.count / 4 * 6), 1, 0, draw.first,
                             0);
            ++m_drawCalls;
            if (pipeline == pipelines.solid)
                ++m_solidDraws;
        }
    }
}

// The blocks (not the plants, as OpenGL's shadow pass) of the chunks the
// light sees, sorted by texture as record() sorts them: the leaves' holes
// need their texture.
int VulkanTerrain::recordShadow(VkCommandBuffer commands, int frame,
                                const VulkanSun::ShadowPass &pass)
{
    // (step 10m: the stamp on the coarse map is the train alone)
    if (m_shadowPipeline == VK_NULL_HANDLE || !uploaded() || pass.onlyTrain)
        return 0;
    const VulkanRenderer::TimeScope timed(m_renderer, commands, m_part);
    vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_shadowPipeline);
    vkCmdPushConstants(commands, m_sets.layout(), VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(pass.clip),
                       pass.clip);
    const VkBuffer vertices = vertexBuffer(frame);
    if (vertices == VK_NULL_HANDLE)
        return 0;
    const VkDeviceSize offset = 0;
    vkCmdBindVertexBuffers(commands, 0, 1, &vertices, &offset);
    vkCmdBindIndexBuffer(commands, m_indexBuffer, 0, VK_INDEX_TYPE_UINT32);
    const Frustum light(pass.glClip);
    m_draws.clear();
    // Opaque ranges need only depth. Coalesce adjacent runs across texture
    // boundaries without dropping off-camera casters or changing the holes
    // in cut-out foliage. The light's frustum is independent of the eye's.
    const bool opaque = m_streaming && !pass.camera && m_opaqueShadow;
    if (opaque)
        vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_opaqueShadow);
    int draws = 0;
    for (int number : m_selected)
    {
        const Chunk &chunk = m_chunks[static_cast<size_t>(number)];
        // (the camera's own depth, for its rays, is of what the camera sees)
        if (!(pass.camera ? chunk.shown : chunk.casts) || !light.sees(chunk.lo, chunk.hi))
            continue;
        const float fade = pass.camera ? chunk.pattern : 0.0f;
        if (pass.camera && m_moving)
        {
            // Like static plants, the garden must stay out of rayDepth.
            // shadowBlocks.vert would write its unbent silhouette and
            // sun.frag would skip tracing the ground behind that ghost.
            // A texture range may also contain ordinary moving geometry.
            for (const Range &range : chunk.solid)
            {
                int start = range.first;
                const int end = range.first + range.count;
                for (int v = start; v + 3 < end; v += 4)
                {
                    if (!swayingQuad(m_movingVertices.data() + v))
                        continue;
                    if (v > start)
                        m_draws.push_back({range.texture, start, v - start, range.material});
                    start = v + 4;
                }
                if (start < end)
                    m_draws.push_back({range.texture, start, end - start, range.material});
            }
            continue;
        }
        int first = 0, count = 0;
        const auto flush = [&] {
            if (!count)
                return;
            vkCmdDrawIndexed(commands, static_cast<uint32_t>(count / 4 * 6), 1, 0, first, 0);
            ++draws;
            count = 0;
        };
        for (const Range &range : chunk.solid)
        {
            if (m_streaming && !light.sees(range.lo, range.hi))
                continue;
            if (opaque && range.fullAlpha && range.texture < m_solid.size() &&
                m_solid[range.texture])
            {
                if (first + count != range.first || count + range.count > m_indexQuads * 4)
                    flush();
                if (!count)
                    first = range.first;
                count += range.count;
            }
            else
                m_draws.push_back({range.texture, range.first, range.count, range.material,
                                   range.fullAlpha, fade});
        }
        flush();
        // Keep the trestles' original map shadows without RT, on the stream's
        // too. The camera depth and traced shadows must never see an unbent
        // copy.
        if ((m_ride || (m_streaming && number >= m_ridePieces)) && !pass.camera && !raysOn())
            for (const Range &range : chunk.plant)
                if (!m_streaming || light.sees(range.lo, range.hi))
                    m_draws.push_back({range.texture, range.first, range.count, range.material});
    }
    if (opaque)
        vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_shadowPipeline);
    std::sort(m_draws.begin(), m_draws.end(), [](const Draw &a, const Draw &b) {
        return a.texture != b.texture ? a.texture < b.texture : a.first < b.first;
    });
    unsigned int bound = ~0u;
    float pushedMaterial = -1.0f, pushedFade = 0.0f;
    pushMaterial(commands, 0.0f, 0.0f, pushedMaterial, pushedFade); // (the material is not read)
    const bool cull = pass.camera && m_depthSolidPipeline != VK_NULL_HANDLE;
    VkPipeline pipeline = m_shadowPipeline;
    for (const Draw &draw : m_draws)
    {
        if (draw.texture >= m_textures.size())
            continue;
        // (as drawChunks() swaps them)
        const bool solid = m_solid[draw.texture];
        const VkPipeline want = !pass.camera && solid && draw.fullAlpha ? m_opaqueShadow
                                : cull && solid && draw.pattern == 0.0f ? m_depthSolidPipeline
                                                                        : m_shadowPipeline;
        if (want != pipeline)
        {
            vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, want);
            if (want == m_depthSolidPipeline)
                vkCmdSetFrontFace(commands, frontOf(pass.clip));
            pipeline = want;
        }
        pushMaterial(commands, 0.0f, draw.pattern, pushedMaterial, pushedFade);
        if (want != m_opaqueShadow && draw.texture != bound)
        {
            vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_sets.layout(), 1,
                                    1, &m_textures[draw.texture].set, 0, nullptr);
            bound = draw.texture;
        }
        vkCmdDrawIndexed(commands, static_cast<uint32_t>(draw.count / 4 * 6), 1, 0, draw.first, 0);
        ++draws;
    }
    return draws;
}

void VulkanTerrain::stop()
{
    if (m_device == VK_NULL_HANDLE)
        return;
    m_renderer->waitIdle();
    dropWorld();
    dropMoving();
    destroyPipeline(m_device, m_pipeline);
    destroyPipeline(m_device, m_sunPipeline);
    destroyPipeline(m_device, m_opaqueShadow);
    destroyPipeline(m_device, m_shadowPipeline);
    destroyPipeline(m_device, m_depthSolidPipeline);
    destroyPipeline(m_device, m_hdrPipeline);
    for (VkPipeline *pipeline : {&m_solidPipeline, &m_sunSolidPipeline, &m_hdrSolidPipeline})
        destroyPipeline(m_device, *pipeline);
    destroyPipeline(m_device, m_seeDepthPipeline);
    destroyPipeline(m_device, m_seeColourPipeline);
    for (VkPipeline *pipeline :
         {&m_windowSeeDepth, &m_windowSeeColour, &m_basicSeeDepth, &m_basicSeeColour})
        destroyPipeline(m_device, *pipeline);
    for (bool &recorded : m_recorded)
        recorded = false;
    m_windowSeeThroughDraws = 0;
    m_sets.stop();
    for (VkSampler sampler : {m_repeat, m_clampT, m_clamp})
        if (sampler != VK_NULL_HANDLE)
            vkDestroySampler(m_device, sampler, nullptr);
    for (Texture &texture : m_textures)
    {
        destroyImage(m_device, texture.image);
    }
    m_textures.clear();
    m_samplers.clear();
    m_pipelineFormat = m_hdrFormat = VK_FORMAT_UNDEFINED;
    m_repeat = m_clampT = m_clamp = VK_NULL_HANDLE;
    m_device = VK_NULL_HANDLE;
    m_renderer = nullptr;
    m_sun = nullptr;
}

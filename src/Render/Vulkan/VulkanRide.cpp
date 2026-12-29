/************************************************************************
     File:        VulkanRide.cpp

     Comment:     See VulkanRide.h. start() makes the objects in the order
                  each needs the ones before; stop() lets them go in the
                  opposite order.

*************************************************************************/
#include "VulkanRide.h"

#include "ClassicFrame.h"
#include "ControlPointShape.h"
#include "Materials.h"
#include "MatrixMath.h"
#include "PixelArt.h"
#include "SeaPlan.h"
#include "shaders/SpirV.h"

#include <algorithm>
#include <cstddef>
#include <cstring>

using namespace VulkanResources;

// One vertex layout for both: position, normal, texture coordinates.
static_assert(sizeof(TrackVertex) == 32 && sizeof(TrainModel::Vertex) == 32,
              "models.vert reads 32-byte vertices");
static_assert(offsetof(TrackVertex, normal) == offsetof(TrainModel::Vertex, normal) &&
                  offsetof(TrackVertex, texCoord) == offsetof(TrainModel::Vertex, texCoord),
              "the track's and the train's vertices are laid out alike");

// TrackMesh::triangles()' in pieces for the frustum, none of which is both iron
// and ballast (from `gravel` on).
static std::vector<TrackSpans::Span> spansOf(const TrackMesh &mesh,
                                             const std::vector<uint32_t> &indices, uint32_t wood,
                                             uint32_t gravel)
{
    const std::vector<uint32_t> rest(indices.begin() + gravel, indices.end());
    std::vector<TrackSpans::Span> spans =
        TrackSpans::build(mesh.vertices(), {indices.begin(), indices.begin() + gravel}, wood,
                          static_cast<uint32_t>(mesh.plateVertexCount() / 4) * 6,
                          static_cast<uint32_t>(TrackMesh::kPlateBoxes));
    for (TrackSpans::Span span : TrackSpans::build(mesh.vertices(), rest, 0, 0, 1))
    {
        span.first += gravel;
        span.end += gravel;
        spans.push_back(span);
    }
    return spans;
}

VulkanRide::~VulkanRide()
{
    stop();
}

bool VulkanRide::start(VulkanRenderer &renderer, std::string &error, VulkanSun *sun,
                       TrackPictures track)
{
    stop();
    if (renderer.device() == VK_NULL_HANDLE)
    {
        error = "VulkanRide::start: the renderer has not started";
        return false; // and nothing kept: setTrack() still refuses
    }
    m_renderer = &renderer;
    m_device = renderer.device();
    m_sun = sun && sun->layout() != VK_NULL_HANDLE ? sun : nullptr;
    // A window that starts minimised has no swapchain yet, so no format:
    // record() makes the pipeline once there is one (as VulkanTerrain).
    const VkFormat format = renderer.colorFormat();
    if (!makeTextures(std::move(track), error) || !makeLayouts(error) ||
        (format != VK_FORMAT_UNDEFINED && !makePipeline(format, error)) ||
        (m_sun && !makeShadowPipeline(error)) || !makeTrain(error))
    {
        stop(); // nothing half made left behind
        return false;
    }
    return true;
}

//************************************************************************
//
// * The pictures: white, the track's three, the train's
//========================================================================
bool VulkanRide::uploadPictures(TrackPictures track, std::string &error)
{
    std::vector<Picture> pictures(kTrainPictures);
    pictures[kWhite].width = pictures[kWhite].height = 1;
    pictures[kWhite].levels = {{255, 255, 255, 255}};
    // TrackRenderer's: square, with PixelArt::mipmaps' levels (the same box
    // filter its own upload uses); the built-in ones where none are given
    const std::vector<unsigned char> wood =
        track.wood.empty() ? trackWoodPixels() : std::move(track.wood);
    const std::vector<unsigned char> iron =
        track.iron.empty() ? trackIronPixels() : std::move(track.iron);
    const std::vector<unsigned char> gravel =
        track.gravel.empty() ? trackGravelPixels() : std::move(track.gravel);
    for (int k : {kWood, kIron, kGravel})
    {
        Picture &picture = pictures[static_cast<size_t>(k)];
        picture.levels = PixelArt::mipmaps(k == kWood ? wood : k == kIron ? iron : gravel);
        picture.width = picture.height = static_cast<uint32_t>(PixelArt::sizeOf(picture.levels[0]));
    }
    // TrainModel's: one level each (GL_TEXTURE_MAX_LEVEL 0), any shape
    for (const TrainModel::Picture &p : TrainModel::pictures())
    {
        Picture picture;
        picture.width = static_cast<uint32_t>(p.width);
        picture.height = static_cast<uint32_t>(p.height);
        picture.levels = {p.rgba};
        pictures.push_back(std::move(picture));
    }
    std::vector<Image> images;
    const bool uploaded = uploadImages(*m_renderer, pictures, images, error);
    m_textures.resize(images.size());
    for (size_t t = 0; t < images.size(); ++t)
        m_textures[t].image = images[t];
    return uploaded;
}

bool VulkanRide::makeTextures(TrackPictures track, std::string &error)
{
    if (!uploadPictures(std::move(track), error))
        return false;

    // TrackRenderer: nearest up close, nearest within a level but blended
    // between two levels far away, wrapping. TrainModel: nearest, one
    // level, clamped to the edge.
    for (VkSampler *sampler : {&m_repeat, &m_clamp})
    {
        const bool repeat = sampler == &m_repeat;
        VkSamplerCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
        info.magFilter = VK_FILTER_NEAREST;
        info.minFilter = VK_FILTER_NEAREST;
        info.mipmapMode = repeat ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
        const VkSamplerAddressMode mode =
            repeat ? VK_SAMPLER_ADDRESS_MODE_REPEAT : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        info.addressModeU = info.addressModeV = info.addressModeW = mode;
        info.maxLod = repeat ? VK_LOD_CLAMP_NONE : 0.0f;
        const VkResult result = vkCreateSampler(m_device, &info, nullptr, sampler);
        if (result != VK_SUCCESS)
        {
            error = failed("vkCreateSampler", result);
            return false;
        }
    }
    return true;
}

// Points texture t's set at its image: the track's wrap and blend
// between levels, the white one and the train's are clamped.
VkDescriptorImageInfo VulkanRide::pictureOf(size_t t) const
{
    return {isTrack(static_cast<int>(t)) ? m_repeat : m_clamp, m_textures[t].image.view,
            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
}

void VulkanRide::writeTextureSet(size_t t)
{
    m_sets.invalidateDetail(t);
    m_sets.pointAt(m_textures[t].set, pictureOf(t));
}

//************************************************************************
//
// * Step 10i: a texture pack's pictures for the track, and the train's
//   again (TrainModel::setTexturePack() changed them), as
//   VulkanTerrain::setPictures() does it
//========================================================================
bool VulkanRide::setPictures(TrackPictures track, std::string &error)
{
    if (!m_sets.started())
    {
        error = "VulkanRide::setPictures: not started";
        return false;
    }
    const size_t count = static_cast<size_t>(kTrainPictures) + TrainModel::pictures().size();
    if (count != m_textures.size())
    {
        error = "VulkanRide::setPictures: the train has a different number of pictures";
        return false;
    }
    m_renderer->waitIdle(); // the frames in flight may still read the old ones
    for (Texture &texture : m_textures)
        destroyImage(m_device, texture.image);
    if (m_rays)
        m_rays->picturesChanged();
    if (!uploadPictures(std::move(track), error))
        return false; // (the caller stops drawing with Vulkan: as any failure)
    for (size_t t = 0; t < m_textures.size(); ++t)
        writeTextureSet(t);
    return true;
}

//************************************************************************
//
// * Descriptor sets (as VulkanTerrain's) and the push constants
//========================================================================
bool VulkanRide::makeLayouts(std::string &error)
{
    if (!m_sets.start(*m_renderer, static_cast<uint32_t>(m_textures.size()), error))
        return false;

    // Phase 3e: a buffer for each frame in flight the classic rain's lines
    // are copied into (three floats a point), kept mapped.
    for (RainBuffer &rain : m_rainBuffers)
    {
        if (!m_renderer->makeBuffer(
                static_cast<VkDeviceSize>(SeaPlan::kRainStreaks) * 6 * sizeof(float),
                VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                rain.buffer, rain.memory, error))
            return false;
        const VkResult result =
            vkMapMemory(m_device, rain.memory, 0, VK_WHOLE_SIZE, 0, &rain.mapped);
        if (result != VK_SUCCESS)
        {
            error = failed("vkMapMemory", result);
            return false;
        }
    }

    for (size_t t = 0; t < m_textures.size(); ++t)
    {
        if (!m_sets.addPicture(m_textures[t].set, error))
            return false;
        writeTextureSet(t);
    }

    // The push constants: both shaders read them (the vertex shader the
    // matrix and colour, the fragment shader whether to cut out), so the
    // range names both stages.
    VkPushConstantRange constants{};
    constants.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    constants.offset = 0;
    constants.size = sizeof(PartConstants);
    // Step 7: with the sun, its set too (set 2).
    return m_sets.makeLayout(m_sun ? m_sun->layout() : VK_NULL_HANDLE, constants, error);
}

//************************************************************************
//
// * The pipelines: as the terrain's, with the 32-byte vertices
//========================================================================
// TrackVertex / TrainModel::Vertex as their bindMesh() hand them to OpenGL
// (glVertexPointer, glNormalPointer, glTexCoordPointer, floats).
static PipelineSetup modelVertices()
{
    PipelineSetup setup;
    setup.binding = {0, sizeof(TrackVertex), VK_VERTEX_INPUT_RATE_VERTEX};
    setup.attributes = {
        {0, 0, VK_FORMAT_R32G32B32_SFLOAT, static_cast<uint32_t>(offsetof(TrackVertex, position))},
        {1, 0, VK_FORMAT_R32G32B32_SFLOAT, static_cast<uint32_t>(offsetof(TrackVertex, normal))},
        {2, 0, VK_FORMAT_R32G32_SFLOAT, static_cast<uint32_t>(offsetof(TrackVertex, texCoord))}};
    return setup;
}

bool VulkanRide::makePipeline(VkFormat colorFormat, std::string &error)
{
    m_pipelineFormat = colorFormat;
    PipelineSetup setup = modelVertices();
    setup.vertexCode = SpirV::modelsVert;
    setup.vertexBytes = sizeof(SpirV::modelsVert);
    setup.fragmentCode = SpirV::modelsFrag;
    setup.fragmentBytes = sizeof(SpirV::modelsFrag);
    setup.layout = m_sets.layout();
    setup.colorFormat = colorFormat;
    setup.depthFormat = m_renderer->depthFormat();
    // (step 10h: one of the objects, no planar shadow under it, as
    // TrainView's drawStuff() draws it after setupObjects())
    setup.stencil = PipelineSetup::Stencil::Object;
    if (!VulkanResources::makePipeline(m_device, setup, m_pipeline, error))
        return false;
    // Step 10h: one colour, where the camera's clip matrix puts it, depth
    // neither tested nor written: the horizon over the clear colour (the
    // island and the rest drawn over it), and the planar shadows over the
    // floor (blended, where the stencil is 1: OpenGL's setupShadows()).
    PipelineSetup flat = modelVertices();
    flat.attributes.resize(1);
    flat.vertexCode = SpirV::shadowModelsVert;
    flat.vertexBytes = sizeof(SpirV::shadowModelsVert);
    flat.fragmentCode = SpirV::flatFrag;
    flat.fragmentBytes = sizeof(SpirV::flatFrag);
    flat.layout = m_sets.layout();
    flat.colorFormat = colorFormat;
    flat.depthFormat = m_renderer->depthFormat();
    flat.depthTest = false;
    if (!VulkanResources::makePipeline(m_device, flat, m_horizonPipeline, error))
        return false;
    // ADR 0032: the classic sea, blended over what is under it, behind
    // what stands over it, and (with a stencil) no planar shadow on it, the
    // island's floor above it keeping its own (setupUnder())
    PipelineSetup sea = flat;
    sea.depthTest = true;
    sea.depthWrite = false;
    sea.blend = PipelineSetup::Blend::Over;
    if (m_renderer->hasStencil())
        sea.stencil = PipelineSetup::Stencil::Under;
    if (!VulkanResources::makePipeline(m_device, sea, m_seaPipeline, error))
        return false;
    // Phase 3e: the classic rain, as the sea blended, behind what stands in
    // front, as lines (OpenGL's GL_LINES, a pixel wide), from points of
    // three floats, wherever the stencil says
    PipelineSetup rain = sea;
    rain.topology = VK_PRIMITIVE_TOPOLOGY_LINE_LIST;
    rain.binding.stride = 3 * sizeof(float);
    rain.attributes[0].offset = 0;
    rain.stencil = PipelineSetup::Stencil::Off;
    if (!VulkanResources::makePipeline(m_device, rain, m_rainPipeline, error))
        return false;
    if (m_renderer->hasStencil())
    {
        flat.blend = PipelineSetup::Blend::Over;
        flat.stencil = PipelineSetup::Stencil::Shadow;
        if (!VulkanResources::makePipeline(m_device, flat, m_planarPipeline, error))
            return false;
    }
    if (!m_sun)
        return true;
    // Step 7: lit at each pixel by the sun
    setup.vertexCode = SpirV::modelsSunVert;
    setup.vertexBytes = sizeof(SpirV::modelsSunVert);
    m_windowRays = raysOn(); // (ADR 0037: its shadows traced)
    const VulkanSun::Shader light = VulkanSun::lightShader(true, false, m_windowRays);
    setup.fragmentCode = light.code; // (into the window: no second picture)
    setup.fragmentBytes = light.bytes;
    return VulkanResources::makePipeline(m_device, setup, m_sunPipeline, error);
}

// Step 8a: the sun's pipeline drawing into the sea's HDR pictures.
bool VulkanRide::makeHdrPipeline(VkFormat colorFormat, VkFormat depthFormat, std::string &error)
{
    m_hdrFormat = colorFormat;
    PipelineSetup setup = modelVertices();
    setup.vertexCode = SpirV::modelsSunVert;
    setup.vertexBytes = sizeof(SpirV::modelsSunVert);
    m_hdrRays = raysOn();
    const VulkanSun::Shader light = VulkanSun::lightShader(false, false, m_hdrRays);
    setup.fragmentCode = light.code;
    setup.fragmentBytes = light.bytes;
    setup.layout = m_sets.layout();
    setup.colorFormat = colorFormat;
    setup.depthFormat = depthFormat;
    // (step 10d: the sea's materials' picture too, sun.frag's second output)
    setup.secondFormat = VulkanSea::kMaterialFormat;
    return VulkanResources::makePipeline(m_device, setup, m_hdrPipeline, error);
}

// Depth alone, into the sun's maps, with no fragment shader: where each
// triangle is, nothing more (OpenGL's shadow pass draws no pictures here).
bool VulkanRide::makeShadowPipeline(std::string &error)
{
    PipelineSetup setup = modelVertices();
    setup.attributes.resize(1); // where it is: shadowModels.vert reads no more
    setup.vertexCode = SpirV::shadowModelsVert;
    setup.vertexBytes = sizeof(SpirV::shadowModelsVert);
    setup.layout = m_sets.layout();
    setup.depthFormat = m_sun->shadowFormat();
    setup.depthBias = true;
    return VulkanResources::makePipeline(m_device, setup, m_shadowPipeline, error);
}

//************************************************************************
//
// * The train's shapes, once; the track's, when it changes
//========================================================================
bool VulkanRide::makeTrain(std::string &error)
{
    // the train's shapes, then the control point's (step 10g) after them
    std::vector<TrainModel::Vertex> vertices = TrainModel::vertices();
    m_pointsFirst = static_cast<int>(vertices.size());
    const std::vector<TrainModel::Vertex> &point = ControlPointShape::vertices();
    vertices.insert(vertices.end(), point.begin(), point.end());
    // and the horizon's quad (step 10h), already in world coordinates
    m_horizonFirst = static_cast<int>(vertices.size());
    float corners[4][3];
    ClassicFrame::horizonCorners(corners);
    for (const float (&corner)[3] : corners)
    {
        TrainModel::Vertex v{};
        for (int k = 0; k < 3; ++k)
            v.position[k] = corner[k];
        v.normal[1] = 1.0f;
        vertices.push_back(v);
    }
    // Quads to triangles, the terrain's way: the same numbers for every
    // part, each draw adding its own first vertex (vertexOffset).
    std::vector<uint32_t> indices;
    for (uint32_t quad = 0; quad < static_cast<uint32_t>(vertices.size() / 4); ++quad)
        for (uint32_t corner : {0u, 1u, 2u, 0u, 2u, 3u})
            indices.push_back(quad * 4 + corner);
    m_longestPart = static_cast<int>(vertices.size());
    return deviceBuffer(*m_renderer, vertices.data(), vertices.size() * sizeof(vertices[0]),
                        VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VulkanRays::inputUsage(*m_renderer),
                        VK_PIPELINE_STAGE_2_VERTEX_ATTRIBUTE_INPUT_BIT |
                            VulkanRays::inputStages(*m_renderer),
                        VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT |
                            VulkanRays::inputAccess(*m_renderer),
                        m_trainVertices, m_trainVertexMemory, error) &&
           deviceBuffer(*m_renderer, indices.data(), indices.size() * sizeof(uint32_t),
                        VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VulkanRays::inputUsage(*m_renderer),
                        VK_PIPELINE_STAGE_2_INDEX_INPUT_BIT | VulkanRays::inputStages(*m_renderer),
                        VK_ACCESS_2_INDEX_READ_BIT | VulkanRays::inputAccess(*m_renderer),
                        m_trainIndexBuffer, m_trainIndexMemory, error);
}

// The caller already bound the track buffers. In depth and planar passes
// the shader takes clip * model. The colour pass takes the model alone.
int VulkanRide::recordOpening(VkCommandBuffer commands, PartConstants constants, const float *clip)
{
    int material = -1;
    for (const auto &r : m_ranges)
    {
        if (clip)
            std::memcpy(constants.model, clip, sizeof(constants.model));
        else
        {
            identity(constants.model);
            const int texture = r.iron ? kIron : kWood;
            if (texture != material)
            {
                material = texture;
                vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_sets.layout(),
                                        1, 1, &m_textures[static_cast<size_t>(material)].set, 0,
                                        nullptr);
                constants.options[3] = r.iron ? Materials::tag(Materials::Steel) : 0.f;
            }
        }
        if (r.x != 0 || r.y != 0 || r.z != 0)
        {
            translate(constants.model, r.x + r.pivotX, r.y + r.pivotY, r.z + r.pivotZ);
            rotate(constants.model, r.yaw, 0, 1, 0);
            scale(constants.model, r.size, r.size, r.size);
            translate(constants.model, -r.pivotX, -r.pivotY, -r.pivotZ);
        }
        vkCmdPushConstants(commands, m_sets.layout(),
                           VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                           sizeof(constants), &constants);
        vkCmdDrawIndexed(commands, static_cast<uint32_t>(r.indices), 1,
                         static_cast<uint32_t>(r.index), 0, 0);
    }
    return static_cast<int>(m_ranges.size());
}

bool VulkanRide::setTrack(const TrackMesh &mesh, std::string &error)
{
    if (m_renderer == nullptr)
    {
        error = "VulkanRide::setTrack before start";
        return false;
    }
    // The card may still be drawing frames in flight with the old buffers.
    m_renderer->waitIdle();
    dropTrack();
    const std::vector<TrackVertex> &vertices = mesh.vertices();
    std::vector<uint32_t> indices;
    int wood = 0;
    mesh.triangles(indices, wood);
    if (vertices.empty() || indices.empty())
        return true; // no track
    if (!deviceBuffer(*m_renderer, vertices.data(), vertices.size() * sizeof(TrackVertex),
                      VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VulkanRays::inputUsage(*m_renderer),
                      VK_PIPELINE_STAGE_2_VERTEX_ATTRIBUTE_INPUT_BIT |
                          VulkanRays::inputStages(*m_renderer),
                      VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT | VulkanRays::inputAccess(*m_renderer),
                      m_trackVertices, m_trackVertexMemory, error) ||
        !deviceBuffer(*m_renderer, indices.data(), indices.size() * sizeof(uint32_t),
                      VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VulkanRays::inputUsage(*m_renderer),
                      VK_PIPELINE_STAGE_2_INDEX_INPUT_BIT | VulkanRays::inputStages(*m_renderer),
                      VK_ACCESS_2_INDEX_READ_BIT | VulkanRays::inputAccess(*m_renderer),
                      m_trackIndexBuffer, m_trackIndexMemory, error))
    {
        dropTrack();
        return false;
    }
    m_trackIndices = static_cast<uint32_t>(indices.size());
    m_woodIndices = static_cast<uint32_t>(wood);
    m_gravelFirst = m_trackIndices - static_cast<uint32_t>(mesh.gravelIndexCount());
    m_spans = spansOf(mesh, indices, m_woodIndices, m_gravelFirst);
    m_opening = mesh.opening();
    m_trackVertexCount = static_cast<int>(vertices.size());
    return true;
}

//************************************************************************
//
// * ADR 0045: rails beside the track
//========================================================================
bool VulkanRide::setSidings(const std::vector<std::vector<ControlPoint>> &sidings,
                            TrackSplineType spline, bool adaptive, std::string &error)
{
    if (m_renderer == nullptr)
    {
        error = "VulkanRide::setSidings before start";
        return false;
    }
    std::vector<Siding> now;
    bool ok = true;
    for (const std::vector<ControlPoint> &points : sidings)
    {
        const auto known =
            std::find_if(m_sidings.begin(), m_sidings.end(), [&](const Siding &siding) {
                return siding.spline == spline && siding.adaptive == adaptive &&
                       std::equal(siding.points.begin(), siding.points.end(), points.begin(),
                                  points.end(), [](const Pnt3f &a, const ControlPoint &b) {
                                      return a.x == b.pos.x && a.y == b.pos.y && a.z == b.pos.z;
                                  });
            });
        if (known != m_sidings.end())
        {
            now.push_back(std::move(*known));
            m_sidings.erase(known);
            continue;
        }
        Siding siding;
        siding.spline = spline;
        siding.adaptive = adaptive;
        ok = makeSiding(points, siding, error);
        if (!ok)
            break;
        if (siding.indices > 0)
            now.push_back(std::move(siding));
    }
    for (Siding &siding : m_sidings)
    {
        siding.frames = VulkanRenderer::kMaxFramesInFlight + 1;
        if (siding.shapes >= 0)
        {
            for (int part = 0; part < kSidingParts; ++part)
                m_sidingShapes.drop(siding.shapes + part);
            m_sidingNumbers.push_back(siding.shapes);
            siding.shapes = -1;
        }
        m_leftOut.push_back(std::move(siding));
    }
    m_sidings.swap(now);
    return ok;
}

bool VulkanRide::makeSiding(const std::vector<ControlPoint> &points, Siding &siding,
                            std::string &error)
{
    CTrack track;
    track.points = points;
    track.open = true;
    for (const ControlPoint &p : points)
        siding.points.push_back(p.pos);
    TrackMesh mesh;
    mesh.update(track, siding.spline, siding.adaptive);
    const std::vector<TrackVertex> &vertices = mesh.vertices();
    std::vector<uint32_t> indices;
    int wood = 0;
    mesh.triangles(indices, wood);
    if (vertices.empty() || indices.empty())
        return true; // too short for rails
    // deviceBuffer waits on a fence for each array, including all previously
    // submitted rendering on the queue. Let this frame upload both instead.
    siding.indexOffset = vertices.size() * sizeof(TrackVertex);
    const VkDeviceSize bytes = siding.indexOffset + indices.size() * sizeof(uint32_t);
    if (!m_renderer->makeBuffer(bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                    VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                                siding.staging, siding.stagingMemory, error) ||
        !m_renderer->makeBuffer(
            bytes,
            VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT |
                VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VulkanRays::inputUsage(*m_renderer),
            VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, siding.vertices, siding.vertexMemory, error))
    {
        dropSiding(siding);
        return false;
    }
    void *mapped = nullptr;
    const VkResult result = vkMapMemory(m_device, siding.stagingMemory, 0, bytes, 0, &mapped);
    if (result != VK_SUCCESS)
    {
        error = failed("vkMapMemory", result);
        dropSiding(siding);
        return false;
    }
    std::memcpy(mapped, vertices.data(), static_cast<size_t>(siding.indexOffset));
    std::memcpy(static_cast<unsigned char *>(mapped) + siding.indexOffset, indices.data(),
                indices.size() * sizeof(uint32_t));
    vkUnmapMemory(m_device, siding.stagingMemory);
    siding.indices = static_cast<uint32_t>(indices.size());
    siding.wood = static_cast<uint32_t>(wood);
    siding.gravel = siding.indices - static_cast<uint32_t>(mesh.gravelIndexCount());
    siding.spans = spansOf(mesh, indices, siding.wood, siding.gravel);
    siding.samples = static_cast<int>(mesh.railSamples().size());
    siding.uniform = mesh.uniformSampleCount();
    return true;
}

void VulkanRide::recordSidingCopies(VkCommandBuffer commands, int frame)
{
    // sidings left out, once the frames that drew them are done
    for (Siding &siding : m_leftOut)
        if (--siding.frames <= 0)
            dropSiding(siding);
    m_leftOut.erase(std::remove_if(m_leftOut.begin(), m_leftOut.end(),
                                   [](const Siding &siding) { return siding.frames <= 0; }),
                    m_leftOut.end());

    bool copied = false;
    for (Siding &siding : m_sidings)
    {
        if (!siding.staging)
            continue;
        if (siding.copiedIn == frame)
            destroyBuffer(m_device, siding.staging, siding.stagingMemory);
        if (siding.copiedIn >= 0)
            continue;
        const VkBufferCopy region{0, 0, siding.indexOffset + siding.indices * sizeof(uint32_t)};
        vkCmdCopyBuffer(commands, siding.staging, siding.vertices, 1, &region);
        siding.copiedIn = frame;
        copied = true;
    }
    if (!copied)
    {
        buildSidingShapes(commands);
        return;
    }
    VkMemoryBarrier2 barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
    barrier.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
    barrier.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    barrier.dstStageMask = VK_PIPELINE_STAGE_2_VERTEX_ATTRIBUTE_INPUT_BIT |
                           VK_PIPELINE_STAGE_2_INDEX_INPUT_BIT |
                           VulkanRays::inputStages(*m_renderer);
    barrier.dstAccessMask = VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_2_INDEX_READ_BIT |
                            VulkanRays::inputAccess(*m_renderer);
    VkDependencyInfo dependency{};
    dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    dependency.memoryBarrierCount = 1;
    dependency.pMemoryBarriers = &barrier;
    vkCmdPipelineBarrier2(commands, &dependency);
    buildSidingShapes(commands);
}

std::array<VulkanRide::SidingPart, VulkanRide::kSidingParts> VulkanRide::partsOf(
    const Siding &siding)
{
    return {{{0, siding.wood, kWood, 0.0f},
             {siding.wood, siding.gravel, kIron, Materials::tag(Materials::Steel)},
             {siding.gravel, siding.indices, kGravel, 0.0f}}};
}

// Those without their shapes yet, a few a frame. (No room for more of them: they
// are drawn, and cast their shadow by the maps.)
void VulkanRide::buildSidingShapes(VkCommandBuffer commands)
{
    if (!m_sidingShapes.started())
        return;
    m_sidingShapes.frame(commands);
    std::vector<VulkanRays::Store::Order> orders;
    for (Siding &siding : m_sidings)
    {
        if (siding.shapes >= 0 || siding.copiedIn < 0 || m_sidingNumbers.empty())
            continue;
        siding.shapes = m_sidingNumbers.back();
        m_sidingNumbers.pop_back();
        VulkanRays::Triangles t;
        t.vertices = m_rays->addressOf(siding.vertices);
        t.stride = sizeof(TrackVertex);
        t.vertexCount = static_cast<uint32_t>(siding.indexOffset / sizeof(TrackVertex));
        int number = siding.shapes;
        for (const SidingPart &part : partsOf(siding))
        {
            t.indices = t.vertices + siding.indexOffset + part.first * sizeof(uint32_t);
            t.triangles = (part.end - part.first) / 3;
            if (t.triangles > 0)
                orders.push_back({number, {t}});
            ++number;
        }
        if (orders.size() >= 48)
            break;
    }
    std::string why;
    if (!orders.empty())
        m_sidingShapes.make(commands, orders, why);
}

void VulkanRide::dropSiding(Siding &siding)
{
    destroyBuffer(m_device, siding.vertices, siding.vertexMemory);
    destroyBuffer(m_device, siding.staging, siding.stagingMemory);
}

int VulkanRide::sidingSamples(bool uniform) const
{
    int count = 0;
    for (const Siding &siding : m_sidings)
        count += uniform ? siding.uniform : siding.samples;
    return count;
}

int VulkanRide::drawSidings(VkCommandBuffer commands, const float *glClip, Of of) const
{
    int draws = 0;
    for (const Siding &siding : m_sidings)
    {
        const VkDeviceSize offset = 0;
        vkCmdBindVertexBuffers(commands, 0, 1, &siding.vertices, &offset);
        vkCmdBindIndexBuffer(commands, siding.vertices, siding.indexOffset, VK_INDEX_TYPE_UINT32);
        const uint32_t first = of == Of::Iron ? siding.wood : of == Of::Gravel ? siding.gravel : 0;
        const uint32_t end = of == Of::Wood   ? siding.wood
                             : of == Of::Iron ? siding.gravel
                                              : siding.indices;
        if (end > first)
            draws += drawSpans(commands, siding.spans, glClip, first, end);
    }
    return draws;
}

//************************************************************************
//
// * ADR 0037: the track and the train for rays
//========================================================================
// As recordShadow() draws them: without the skins' see-through layer.
bool VulkanRide::castsRays(const TrainModel::Part &part) const
{
    return !part.cutout && part.first >= 0 && part.count >= 4 &&
           part.first <= m_longestPart - part.count;
}

bool VulkanRide::makeRays(VulkanRays &rays, std::string &error)
{
    m_rays = &rays;
    if (!m_sidingShapes.started())
    {
        if (!m_sidingShapes.start(*m_renderer, kSidingsTraced * kSidingParts, error, 8u << 20,
                                  8u << 20))
            return false;
        m_sidingNumbers.clear();
        for (int i = kSidingsTraced; i-- > 0;)
            m_sidingNumbers.push_back(i * kSidingParts);
        for (Siding &siding : m_sidings)
            siding.shapes = -1;
    }
    if (m_trackIndices > 0)
    {
        VulkanRays::Triangles track;
        track.vertices = rays.addressOf(m_trackVertices);
        track.stride = sizeof(TrackVertex);
        track.vertexCount = static_cast<uint32_t>(m_trackVertexCount);
        track.indices = rays.addressOf(m_trackIndexBuffer);
        track.triangles = m_woodIndices / 3;
        VulkanRays::Triangles iron = track;
        iron.indices += static_cast<VkDeviceSize>(m_woodIndices) * sizeof(uint32_t);
        iron.triangles = (m_gravelFirst - m_woodIndices) / 3;
        VulkanRays::Triangles gravel = track;
        gravel.indices += static_cast<VkDeviceSize>(m_gravelFirst) * sizeof(uint32_t);
        gravel.triangles = (m_trackIndices - m_gravelFirst) / 3;
        if ((track.triangles > 0 && !m_woodShape.made() &&
             !rays.make({track}, m_woodShape, error)) ||
            (iron.triangles > 0 && !m_ironShape.made() && !rays.make({iron}, m_ironShape, error)) ||
            (gravel.triangles > 0 && !m_gravelShape.made() &&
             !rays.make({gravel}, m_gravelShape, error)))
            return false;
    }
    for (const TrainModel::Part &part : m_parts)
    {
        if (!castsRays(part))
            continue;
        VulkanRays::Shape &shape = m_partShapes[{part.first, part.count}];
        if (shape.made())
            continue; // (every cart's the same: a handful of shapes in all)
        VulkanRays::Triangles t;
        t.stride = sizeof(TrainModel::Vertex);
        t.vertices = rays.addressOf(m_trainVertices) +
                     static_cast<VkDeviceSize>(part.first) * sizeof(TrainModel::Vertex);
        t.vertexCount = static_cast<uint32_t>(part.count);
        t.indices = rays.addressOf(m_trainIndexBuffer);
        t.triangles = static_cast<uint32_t>(part.count / 4 * 2);
        if (!rays.make({t}, shape, error))
            return false;
    }
    return true;
}

void VulkanRide::addRays(VulkanRays &rays, VkCommandBuffer commands, int frame)
{
    (void)commands; // (nothing here changes its shape)
    (void)frame;
    // for the reflections: the pictures, and what draw() pushes for each
    std::vector<VkDescriptorImageInfo> pictures;
    for (size_t t = 0; t < m_textures.size(); ++t)
        pictures.push_back(pictureOf(t));
    const uint32_t firstPicture = rays.pictures(pictures);
    VulkanRays::Object object;
    if (drawsTrack() && m_trackIndices > 0)
    {
        object.vertices = rays.addressOf(m_trackVertices);
        object.vertexStride = sizeof(TrackVertex);
        object.indices = rays.addressOf(m_trackIndexBuffer);
        object.picture = firstPicture + kWood;
        rays.add(m_woodShape, VulkanRays::kSolid | VulkanRays::kRide, object);
        const uint64_t indices = object.indices;
        if (m_trackIndices > m_gravelFirst)
        {
            object.indices = indices + static_cast<uint64_t>(m_gravelFirst) * sizeof(uint32_t);
            object.picture = firstPicture + kGravel;
            rays.add(m_gravelShape, VulkanRays::kSolid | VulkanRays::kRide, object);
        }
        object.indices = indices + static_cast<uint64_t>(m_woodIndices) * sizeof(uint32_t);
        object.picture = firstPicture + kIron;
        object.material = Materials::tag(Materials::Steel);
        rays.add(m_ironShape, VulkanRays::kSolid | VulkanRays::kRide, object);
    }
    for (const Siding &siding : m_sidings)
    {
        if (siding.shapes < 0 || !drawsTrack())
            continue;
        int number = siding.shapes;
        object.vertices = rays.addressOf(siding.vertices);
        object.vertexStride = sizeof(TrackVertex);
        for (const SidingPart &part : partsOf(siding))
        {
            object.indices = object.vertices + siding.indexOffset + part.first * sizeof(uint32_t);
            object.picture = firstPicture + static_cast<uint32_t>(part.picture);
            object.material = part.material;
            rays.add(m_sidingShapes.shape(number++), VulkanRays::kSolid | VulkanRays::kRide,
                     object);
        }
    }
    if (m_parts.empty() || m_trainVertices == VK_NULL_HANDLE)
        return;
    const VkDeviceAddress train = rays.addressOf(m_trainVertices);
    object.vertexStride = sizeof(TrainModel::Vertex);
    object.indices = rays.addressOf(m_trainIndexBuffer);
    for (const TrainModel::Part &part : m_parts)
    {
        const auto shape = m_partShapes.find({part.first, part.count});
        if (!castsRays(part) || shape == m_partShapes.end())
            continue;
        object.vertices = train + static_cast<VkDeviceSize>(part.first) * object.vertexStride;
        const size_t picture = part.picture < 0 ? static_cast<size_t>(kWhite)
                                                : static_cast<size_t>(kTrainPictures) +
                                                      static_cast<size_t>(part.picture);
        if (picture >= m_textures.size())
            continue; // (as draw() leaves it out)
        object.picture = firstPicture + static_cast<uint32_t>(picture);
        object.colour = 0xff000000u | static_cast<uint32_t>(part.colour[0]) |
                        static_cast<uint32_t>(part.colour[1]) << 8 |
                        static_cast<uint32_t>(part.colour[2]) << 16;
        object.glow = part.glow;
        object.warm = part.warm;
        object.skyLight = part.sky;
        object.material = Materials::tag(static_cast<Materials::Id>(part.material));
        rays.add(shape->second, part.model, VulkanRays::kSolid | VulkanRays::kRide, object);
    }
}

void VulkanRide::dropTrack()
{
    if (m_rays)
    {
        m_rays->drop(m_woodShape);
        m_rays->drop(m_ironShape);
        m_rays->drop(m_gravelShape);
    }
    m_trackVertexCount = 0;
    destroyBuffer(m_device, m_trackVertices, m_trackVertexMemory);
    destroyBuffer(m_device, m_trackIndexBuffer, m_trackIndexMemory);
    m_spans.clear();
    m_trackIndices = m_woodIndices = m_gravelFirst = 0;
    m_opening = {};
    m_ranges.clear();
}

//************************************************************************
//
// * Each frame
//========================================================================
void VulkanRide::setTrain(const std::vector<TrainModel::Part> &parts)
{
    m_parts = parts;
}

void VulkanRide::setPoints(const std::vector<TrainModel::Part> &points)
{
    m_points = points;
}

void VulkanRide::set(const float glViewProjection[16], const BlockMesh::Lights &lights)
{
    m_next = frameData(glViewProjection, lights);
    // (until their overlays draw this frame, if they do)
    m_horizonDraws = m_planarDraws = m_seaDraws = m_rainDrawn = 0;
    m_rainLines = nullptr; // (classicRain() gives this frame's, if it rains)
}

// The window's pipelines (the ride's, the sun's, the horizon's and the
// planar shadows') for the window's colour format: made again when it
// changes, or first made once there is one (a window that starts minimised
// has none). Whichever of record(), recordHorizon() and recordPlanarShadows()
// comes first in a frame makes them, as the horizon is drawn before the ride
// and without it (Fly over an island with no track).
void VulkanRide::windowPipelines()
{
    const VkFormat format = m_renderer ? m_renderer->colorFormat() : VK_FORMAT_UNDEFINED;
    // (ADR 0037: and when the shadows turn from maps to rays or back)
    const bool other = m_sun && m_sun->on() && raysOn() != m_windowRays;
    if (format == VK_FORMAT_UNDEFINED || (format == m_pipelineFormat && !other) ||
        m_sets.layout() == VK_NULL_HANDLE)
        return;
    if (m_pipeline != VK_NULL_HANDLE || m_sunPipeline != VK_NULL_HANDLE ||
        m_horizonPipeline != VK_NULL_HANDLE || m_planarPipeline != VK_NULL_HANDLE ||
        m_seaPipeline != VK_NULL_HANDLE || m_rainPipeline != VK_NULL_HANDLE)
        m_renderer->waitIdle();
    destroyPipeline(m_device, m_pipeline);
    destroyPipeline(m_device, m_sunPipeline);
    destroyPipeline(m_device, m_horizonPipeline);
    destroyPipeline(m_device, m_planarPipeline);
    destroyPipeline(m_device, m_seaPipeline);
    destroyPipeline(m_device, m_rainPipeline);
    std::string error;
    makePipeline(format, error); // none: nothing drawn until the format changes again
}

void VulkanRide::record(VkCommandBuffer commands, int frame, VkExtent2D extent)
{
    m_drawCalls = 0;
    m_trackDraws = 0;
    m_materialDraws = 0;
    windowPipelines();
    if (m_pipeline == VK_NULL_HANDLE || (!drawsTrack() && m_parts.empty() && m_points.empty()))
        return;
    // Lighting: Sun (step 7) or the fixed lights
    const bool sunLit = m_sun && m_sun->on() && m_sunPipeline != VK_NULL_HANDLE;

    // This frame in flight's uniform buffer: its fence was waited for.
    m_sets.write(frame, VulkanSun::kMainPass, m_next);
    draw(commands, frame, VulkanSun::kMainPass, sunLit ? m_sunPipeline : m_pipeline, sunLit,
         extent);
}

void VulkanRide::readyScene(VkFormat colorFormat, VkFormat depthFormat)
{
    if (!m_sun || !m_sun->on() || m_sets.layout() == VK_NULL_HANDLE ||
        (colorFormat == m_hdrFormat && raysOn() == m_hdrRays))
        return;
    if (m_hdrPipeline != VK_NULL_HANDLE)
        m_renderer->waitIdle();
    destroyPipeline(m_device, m_hdrPipeline);
    std::string error;
    makeHdrPipeline(colorFormat, depthFormat, error); // none: not drawn in them
}

// Replace the camera-only velocity at visible train pixels.
void VulkanRide::recordMotion(const VulkanDlss::Motion &motion)
{
    if (!motion.reset && m_motionSequence + 1 == motion.sequence && !m_parts.empty() &&
        m_parts.size() == m_previousParts.size() && m_trainVertices)
    {
        const auto commands = motion.commands;
        vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, motion.train);
        const VkDeviceSize offset = 0;
        vkCmdBindVertexBuffers(commands, 0, 1, &m_trainVertices, &offset);
        vkCmdBindIndexBuffer(commands, m_trainIndexBuffer, 0, VK_INDEX_TYPE_UINT32);
        for (size_t i = 0; i < m_parts.size(); ++i)
        {
            const auto &now = m_parts[i];
            const auto &old = m_previousParts[i];
            if (now.first != old.first || now.count != old.count || now.first < 0 ||
                now.count < 4 || now.first > m_longestPart - now.count)
                continue;
            float clip[32];
            multiply(motion.current, now.model, clip);
            multiply(motion.previous, old.model, clip + 16);
            vkCmdPushConstants(commands, motion.layout,
                               VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                               sizeof(clip), clip);
            vkCmdDrawIndexed(commands, static_cast<uint32_t>(now.count / 4 * 6), 1, 0, now.first,
                             0);
        }
    }
    m_motionSequence = motion.sequence;
    m_previousParts = m_parts;
}

// Step 8a: into one of the sea's pictures, lit by the sun, with the pass's
// camera (Vulkan's depth, OpenGL's rows: see VulkanSea).
int VulkanRide::recordScene(VkCommandBuffer commands, int frame, const VulkanSea::ScenePass &pass)
{
    if (pass.first)
    {
        m_drawCalls = 0; // the frame's first picture (no reflection under the water)
        m_trackDraws = 0;
        m_materialDraws = 0;
    }
    if (!m_sun || !m_sun->on() || m_sets.layout() == VK_NULL_HANDLE ||
        (!drawsTrack() && m_parts.empty() && m_points.empty()))
        return 0;
    readyScene(pass.colorFormat, pass.depthFormat);
    if (m_hdrPipeline == VK_NULL_HANDLE)
        return 0;
    VulkanResources::FrameData data = m_next;
    std::memcpy(data.viewProjection, pass.clip, sizeof(data.viewProjection));
    m_sets.write(frame, pass.pass, data);
    const int before = m_drawCalls;
    draw(commands, frame, pass.pass, m_hdrPipeline, true, pass.extent, pass.glClip, pass.mipBias);
    return m_drawCalls - before;
}

// Each pass has its own frustum. Coalesce adjacent visible spans into
// one indexed draw, never crossing a material boundary in the colour pass.
int VulkanRide::drawSpans(VkCommandBuffer commands, const std::vector<TrackSpans::Span> &spans,
                          const float *glClip, uint32_t first, uint32_t end) const
{
    if (!glClip)
    {
        vkCmdDrawIndexed(commands, end - first, 1, first, 0, 0);
        return 1;
    }
    return TrackSpans::visible(spans, glClip, first, end, [&](uint32_t offset, uint32_t count) {
        vkCmdDrawIndexed(commands, count, 1, offset, 0, 0);
    });
}

void VulkanRide::draw(VkCommandBuffer commands, int frame, int pass, VkPipeline pipeline,
                      bool sunLit, VkExtent2D extent, const float *glClip, float mipBias)
{
    vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
    if (sunLit)
    {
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
    const VkShaderStageFlags stages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    const VkDeviceSize offset = 0;
    auto texture = [&](int t) {
        const size_t index = static_cast<size_t>(t);
        const auto &picture = m_textures[index];
        const VkDescriptorSet set =
            isTrack(t) ? m_sets.detailed(index, picture.set, picture.image.view, true, mipBias)
                       : picture.set;
        vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_sets.layout(), 1, 1,
                                &set, 0, nullptr);
    };

    // The track: already in world coordinates, white, three materials (the
    // wood, the ballast, then the iron: polished steel, step 10c), as
    // TrackRenderer::draw.
    if (drawsTrack())
    {
        const VulkanRenderer::TimeScope timed(m_renderer, commands, PerfStage::Track); // (F3, 10j)
        const int beforeTrack = m_drawCalls;
        const auto bindTrack = [&] {
            if (m_trackIndices == 0)
                return; // (only sidings)
            vkCmdBindVertexBuffers(commands, 0, 1, &m_trackVertices, &offset);
            vkCmdBindIndexBuffer(commands, m_trackIndexBuffer, 0, VK_INDEX_TYPE_UINT32);
        };
        PartConstants still{};
        for (int k = 0; k < 16; ++k)
            still.model[k] = k % 5 == 0 ? 1.0f : 0.0f;
        still.colour[0] = still.colour[1] = still.colour[2] = still.colour[3] = 1.0f;
        still.light[0] = 1.0f; // (the open sky, as glow(0) leaves it)
        bindTrack();
        if (!m_ranges.empty())
        {
            m_drawCalls += recordOpening(commands, still, nullptr);
            ++m_materialDraws;
        }
        else
        {
            vkCmdPushConstants(commands, m_sets.layout(), stages, 0, sizeof(still), &still);
            texture(kWood);
            if (m_trackIndices > 0)
                m_drawCalls += drawSpans(commands, m_spans, glClip, 0, m_woodIndices);
            m_drawCalls += drawSidings(commands, glClip, Of::Wood);
            texture(kGravel);
            m_drawCalls += drawSidings(commands, glClip, Of::Gravel);
            if (m_trackIndices > m_gravelFirst)
            {
                bindTrack();
                m_drawCalls += drawSpans(commands, m_spans, glClip, m_gravelFirst, m_trackIndices);
            }
            texture(kIron);
            still.options[3] = Materials::tag(Materials::Steel);
            vkCmdPushConstants(commands, m_sets.layout(), stages, 0, sizeof(still), &still);
            int iron = drawSidings(commands, glClip, Of::Iron);
            if (m_trackIndices > 0)
            {
                bindTrack();
                iron += drawSpans(commands, m_spans, glClip, m_woodIndices, m_gravelFirst);
            }
            m_drawCalls += iron;
            m_materialDraws += iron;
        }
        m_trackDraws += m_drawCalls - beforeTrack;
    }

    // The train: each part its own matrix and colour, pushed just before
    // its draw (vkCmdPushConstants records them into the command buffer,
    // so the next part's do not change this one's). Then the control
    // points the same way, their shape after the train's in its buffer.
    if ((!m_parts.empty() || !m_points.empty()) && m_trainVertices != VK_NULL_HANDLE)
    {
        const VulkanRenderer::TimeScope timed(m_renderer, commands, PerfStage::Train);
        vkCmdBindVertexBuffers(commands, 0, 1, &m_trainVertices, &offset);
        vkCmdBindIndexBuffer(commands, m_trainIndexBuffer, 0, VK_INDEX_TYPE_UINT32);
        int bound = -2;
        for (int list = 0; list < 2; ++list)
            for (const TrainModel::Part &listed : list == 0 ? m_parts : m_points)
            {
                TrainModel::Part part = listed;
                if (list == 1)
                    part.first += m_pointsFirst;
                if (part.first < 0 || part.count < 4 || part.first > m_longestPart - part.count)
                    continue;
                const int picture = part.picture < 0 ? kWhite : kTrainPictures + part.picture;
                if (picture >= static_cast<int>(m_textures.size()))
                    continue;
                if (picture != bound)
                {
                    texture(picture);
                    bound = picture;
                }
                PartConstants constants{};
                std::memcpy(constants.model, part.model, sizeof(constants.model));
                for (int k = 0; k < 3; ++k)
                    constants.colour[k] = part.colour[k] / 255.0f;
                constants.colour[3] = 1.0f;
                constants.options[0] = part.cutout ? 1.0f : 0.0f;
                constants.options[1] = part.glow; // the sun's shader lets it shine
                constants.options[2] = part.warm; // ... and lights it a little in the dark
                constants.options[3] = Materials::tag(static_cast<Materials::Id>(part.material));
                constants.light[0] = part.sky; // (step 10h: dim in a tunnel)
                vkCmdPushConstants(commands, m_sets.layout(), stages, 0, sizeof(constants),
                                   &constants);
                vkCmdDrawIndexed(commands, static_cast<uint32_t>(part.count / 4 * 6), 1, 0,
                                 part.first, 0);
                ++m_drawCalls;
                if (part.material != Materials::Plain)
                    ++m_materialDraws;
            }
    }
}

// The track, and the train when the pass wants it, without the skins'
// see-through layer: as OpenGL's shadow pass (TrainModel::draw with
// shadowPass, TrackRenderer::draw with doingShadows) draws them. Each
// draw's matrix is the map's clip space times its part's, multiplied here.
int VulkanRide::recordShadow(VkCommandBuffer commands, int frame, const VulkanSun::ShadowPass &pass)
{
    (void)frame;
    if (m_shadowPipeline == VK_NULL_HANDLE)
        return 0;
    vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_shadowPipeline);
    const VkShaderStageFlags stages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    const VkDeviceSize offset = 0;
    int draws = 0;
    PartConstants constants{};
    if (drawsTrack() && !pass.onlyTrain) // (step 10m: the stamp is the train alone)
    {
        const VulkanRenderer::TimeScope timed(m_renderer, commands, PerfStage::Track);
        if (m_trackIndices > 0)
        {
            vkCmdBindVertexBuffers(commands, 0, 1, &m_trackVertices, &offset);
            vkCmdBindIndexBuffer(commands, m_trackIndexBuffer, 0, VK_INDEX_TYPE_UINT32);
        }
        if (pass.cascade == 0 && !m_ranges.empty())
            draws += recordOpening(commands, constants, pass.clip);
        else
        {
            std::memcpy(constants.model, pass.clip, sizeof(constants.model)); // world coordinates
            vkCmdPushConstants(commands, m_sets.layout(), stages, 0, sizeof(constants), &constants);
            if (m_trackIndices > 0)
                draws += drawSpans(commands, m_spans, pass.glClip, 0, m_trackIndices);
            draws += drawSidings(commands, pass.glClip, Of::All);
        }
    }
    if (pass.train && !m_parts.empty() && m_trainVertices != VK_NULL_HANDLE)
    {
        const VulkanRenderer::TimeScope timed(m_renderer, commands, PerfStage::Train);
        vkCmdBindVertexBuffers(commands, 0, 1, &m_trainVertices, &offset);
        vkCmdBindIndexBuffer(commands, m_trainIndexBuffer, 0, VK_INDEX_TYPE_UINT32);
        for (const TrainModel::Part &part : m_parts)
        {
            if (part.cutout || part.first < 0 || part.count < 4 ||
                part.first > m_longestPart - part.count)
                continue;
            multiply(pass.clip, part.model, constants.model);
            vkCmdPushConstants(commands, m_sets.layout(), stages, 0, sizeof(constants), &constants);
            vkCmdDrawIndexed(commands, static_cast<uint32_t>(part.count / 4 * 6), 1, 0, part.first,
                             0);
            ++draws;
        }
    }
    return draws;
}

// Step 10h: the horizon, a quad at y = 0 out to ClassicFrame::kHorizonExtent
// (after the control point's in the train's vertex buffer), in its colour.
// ADR 0032: the same quad raised to the sea's height and widened
// (ClassicFrame::kSeaScale) is the classic sea.
void VulkanRide::recordHorizon(VkCommandBuffer commands, VkExtent2D extent, bool sea)
{
    (sea ? m_seaDraws : m_horizonDraws) = 0;
    windowPipelines();
    const VkPipeline pipeline = sea ? m_seaPipeline : m_horizonPipeline;
    if (pipeline == VK_NULL_HANDLE || m_trainVertices == VK_NULL_HANDLE)
        return;
    vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
    VkViewport viewport{
        0.0f, 0.0f, static_cast<float>(extent.width), static_cast<float>(extent.height),
        0.0f, 1.0f};
    vkCmdSetViewport(commands, 0, 1, &viewport);
    VkRect2D scissor{{0, 0}, extent};
    vkCmdSetScissor(commands, 0, 1, &scissor);
    PartConstants constants{};
    std::memcpy(constants.model, m_next.viewProjection, sizeof(constants.model));
    for (int k = 0; k < 3; ++k)
        constants.colour[k] = ClassicFrame::kHorizonColour[k];
    constants.colour[3] = 1.0f;
    if (sea)
    {
        float raised[16];
        identity(raised);
        raised[0] = raised[10] = ClassicFrame::kSeaScale; // (ClassicFrame::seaCorners())
        raised[13] = m_seaLevel;
        multiply(m_next.viewProjection, raised, constants.model);
        for (int k = 0; k < 4; ++k)
            constants.colour[k] = ClassicFrame::kSeaColour[k];
    }
    const VkShaderStageFlags stages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    vkCmdPushConstants(commands, m_sets.layout(), stages, 0, sizeof(constants), &constants);
    const VkDeviceSize offset = 0;
    vkCmdBindVertexBuffers(commands, 0, 1, &m_trainVertices, &offset);
    vkCmdBindIndexBuffer(commands, m_trainIndexBuffer, 0, VK_INDEX_TYPE_UINT32);
    vkCmdDrawIndexed(commands, 6, 1, 0, m_horizonFirst, 0);
    (sea ? m_seaDraws : m_horizonDraws) = 1;
}

// Step 10h: the track, and the train without its skins' see-through layer
// (as recordShadow() and OpenGL's shadow pass draw them), each draw's matrix
// the camera's times the squash onto y = 0 times its part's, half-see-
// through black, where the stencil says the floor is.
void VulkanRide::recordPlanarShadows(VkCommandBuffer commands, VkExtent2D extent)
{
    m_planarDraws = 0;
    windowPipelines();
    if (m_planarPipeline == VK_NULL_HANDLE)
        return;
    vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_planarPipeline);
    VkViewport viewport{
        0.0f, 0.0f, static_cast<float>(extent.width), static_cast<float>(extent.height),
        0.0f, 1.0f};
    vkCmdSetViewport(commands, 0, 1, &viewport);
    VkRect2D scissor{{0, 0}, extent};
    vkCmdSetScissor(commands, 0, 1, &scissor);
    float flattened[16];
    multiply(m_next.viewProjection, ClassicFrame::kSquish, flattened);
    PartConstants constants{};
    for (int k = 0; k < 4; ++k)
        constants.colour[k] = ClassicFrame::kShadowColour[k];
    const VkShaderStageFlags stages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    const VkDeviceSize offset = 0;
    if (drawsTrack())
    {
        if (m_trackIndices > 0)
        {
            vkCmdBindVertexBuffers(commands, 0, 1, &m_trackVertices, &offset);
            vkCmdBindIndexBuffer(commands, m_trackIndexBuffer, 0, VK_INDEX_TYPE_UINT32);
        }
        if (!m_ranges.empty())
            m_planarDraws += recordOpening(commands, constants, flattened);
        else
        {
            std::memcpy(constants.model, flattened, sizeof(constants.model)); // world coordinates
            vkCmdPushConstants(commands, m_sets.layout(), stages, 0, sizeof(constants), &constants);
            if (m_trackIndices > 0)
                m_planarDraws += drawSpans(commands, m_spans, nullptr, 0, m_trackIndices);
            m_planarDraws += drawSidings(commands, nullptr, Of::All);
        }
    }
    if (!m_parts.empty() && m_trainVertices != VK_NULL_HANDLE)
    {
        vkCmdBindVertexBuffers(commands, 0, 1, &m_trainVertices, &offset);
        vkCmdBindIndexBuffer(commands, m_trainIndexBuffer, 0, VK_INDEX_TYPE_UINT32);
        for (const TrainModel::Part &part : m_parts)
        {
            if (part.cutout || part.first < 0 || part.count < 4 ||
                part.first > m_longestPart - part.count)
                continue;
            multiply(flattened, part.model, constants.model);
            vkCmdPushConstants(commands, m_sets.layout(), stages, 0, sizeof(constants), &constants);
            vkCmdDrawIndexed(commands, static_cast<uint32_t>(part.count / 4 * 6), 1, 0, part.first,
                             0);
            ++m_planarDraws;
        }
    }
}

// Phase 3e: the classic rain's lines copied into this frame in flight's
// buffer (its fence was waited for), drawn in ClassicFrame's colour with
// the camera's clip matrix (they are in world coordinates).
void VulkanRide::recordRain(VkCommandBuffer commands, int frame, VkExtent2D extent)
{
    m_rainDrawn = 0;
    windowPipelines();
    RainBuffer &buffer = m_rainBuffers[frame];
    if (m_rainPipeline == VK_NULL_HANDLE || buffer.mapped == nullptr || m_rainLines == nullptr)
        return;
    const size_t most = static_cast<size_t>(SeaPlan::kRainStreaks) * 6;
    const size_t floats = (std::min)(m_rainLines->size() / 6 * 6, most);
    if (floats == 0)
        return;
    std::memcpy(buffer.mapped, m_rainLines->data(), floats * sizeof(float));
    vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_rainPipeline);
    VkViewport viewport{
        0.0f, 0.0f, static_cast<float>(extent.width), static_cast<float>(extent.height),
        0.0f, 1.0f};
    vkCmdSetViewport(commands, 0, 1, &viewport);
    VkRect2D scissor{{0, 0}, extent};
    vkCmdSetScissor(commands, 0, 1, &scissor);
    PartConstants constants{};
    std::memcpy(constants.model, m_next.viewProjection, sizeof(constants.model));
    for (int k = 0; k < 4; ++k)
        constants.colour[k] = ClassicFrame::kRainColour[k];
    const VkShaderStageFlags stages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    vkCmdPushConstants(commands, m_sets.layout(), stages, 0, sizeof(constants), &constants);
    const VkDeviceSize offset = 0;
    vkCmdBindVertexBuffers(commands, 0, 1, &buffer.buffer, &offset);
    vkCmdDraw(commands, static_cast<uint32_t>(floats / 3), 1, 0, 0);
    m_rainDrawn = static_cast<int>(floats / 6);
}

void VulkanRide::stop()
{
    if (m_device == VK_NULL_HANDLE)
        return;
    m_renderer->waitIdle();
    dropTrack();
    m_sidingShapes.stop();
    for (std::vector<Siding> *const all : {&m_sidings, &m_leftOut})
    {
        for (Siding &siding : *all)
            dropSiding(siding);
        all->clear();
    }
    for (auto &part : m_partShapes)
        m_rays->drop(part.second);
    m_partShapes.clear();
    if (m_rays)
        m_rays->picturesChanged();
    m_rays = nullptr;
    destroyBuffer(m_device, m_trainVertices, m_trainVertexMemory);
    destroyBuffer(m_device, m_trainIndexBuffer, m_trainIndexMemory);
    destroyPipeline(m_device, m_pipeline);
    destroyPipeline(m_device, m_sunPipeline);
    destroyPipeline(m_device, m_shadowPipeline);
    destroyPipeline(m_device, m_hdrPipeline);
    destroyPipeline(m_device, m_horizonPipeline);
    destroyPipeline(m_device, m_planarPipeline);
    destroyPipeline(m_device, m_seaPipeline);
    destroyPipeline(m_device, m_rainPipeline);
    for (RainBuffer &rain : m_rainBuffers)
    {
        destroyBuffer(m_device, rain.buffer, rain.memory); // (unmapped with its memory)
        rain = RainBuffer();
    }
    m_rainLines = nullptr;
    m_rainDrawn = 0;
    m_sets.stop();
    for (VkSampler sampler : {m_repeat, m_clamp})
        if (sampler != VK_NULL_HANDLE)
            vkDestroySampler(m_device, sampler, nullptr);
    for (Texture &texture : m_textures)
        destroyImage(m_device, texture.image);
    m_textures.clear();
    m_parts.clear();
    m_previousParts.clear();
    m_points.clear();
    m_pointsFirst = m_horizonFirst = 0;
    m_horizonDraws = m_planarDraws = m_seaDraws = 0;
    m_trackShown = true;
    m_longestPart = 0;
    m_pipelineFormat = m_hdrFormat = VK_FORMAT_UNDEFINED;
    m_repeat = m_clamp = VK_NULL_HANDLE;
    m_device = VK_NULL_HANDLE;
    m_renderer = nullptr;
    m_sun = nullptr;
}

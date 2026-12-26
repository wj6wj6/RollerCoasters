/************************************************************************
     File:        OceanWorld.cpp

     Comment:     The sea floor as the program sees it: built on a thread of its own
                  or read from its save, turned into vertex buffers, and drawn
                  with its sea life. What it is made of is in SeaBuild.h, its
                  faces in SeaMesh.h. See OceanWorld.h.

*************************************************************************/

#ifdef _WIN32
#include <windows.h>
#endif
#include <glad/glad.h>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <math.h>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "OceanWorld.h"
#include "BlockMesh.h"
#include "Frustum.h"
#include "GrandTour.h"
#include "PixelArt.h"
#include "ReefFish.h"
#include "SeaBuild.h"
#include "SeaCreatures.h"
#include "SeaGrid.h"
#include "SeaMesh.h"
#include "SeaTextures.h"
#include "TexturePack.h"
#include "WorldSave.h"
#include "WorldShape.h"

using namespace Sea;
using GrandTour::kDemoCount;
using GrandTour::kLandStart;
using GrandTour::sampleRide;
using GrandTour::trackPoint;

namespace
{
// Extra lighting data for what follows: glow, no sway, no crystal light,
// full sky light.
void setGlow(float glow)
{
    glMultiTexCoord4f(GL_TEXTURE1, glow, 0.0f, 0.0f, 1.0f);
}
} // namespace

// The blocks and their meshes, made on a thread of their own so the window
// keeps drawing meanwhile; prepare() turns them into vertex buffers.
struct OceanWorld::Build
{
    std::thread worker;
    std::atomic<bool> done{false};
    std::atomic<int> permille{0};
    std::vector<Chunk> chunks; // the boxes; the lists are made from the meshes below
    std::vector<Batches> solids, plants;
    Batches beyond = Batches(kTextureCount);
    std::vector<unsigned char> solid; // per block: kept for solidAt()

    ~Build()
    {
        if (worker.joinable())
            worker.join();
    }
    void run();
};

// The sea life's corners in the world, as one vertex buffer: each box's 24
// (SeaCreatures::kCube) drawn as quads, a run of them for each picture
// (seaLife() sorts them so; the glow is each vertex's).
struct OceanWorld::LifeMesh
{
    struct Run
    {
        int picture;
        GLint first;
        GLsizei count;
    };
    std::vector<LifeVertex> vertices; // lifeVertices()
    std::vector<Run> runs;
    float top = 0.0f; // the highest of them
    GLuint buffer = 0;
    size_t capacity = 0;          // bytes the buffer holds
    std::vector<GLuint> textures; // one for each life picture, 0 for none
    float show = -1;
    float time = 0.0f;     // when the vertices were made
    bool fresh = false;    // they are, for `time` and the pictures
    bool uploaded = false; // ... and in `buffer`
    void forget()
    {
        buffer = 0;
        capacity = 0;
        textures.clear();
        fresh = false;
        uploaded = false;
    }
    void release()
    {
        if (buffer != 0)
            glDeleteBuffers(1, &buffer);
        for (GLuint texture : textures)
            if (texture != 0)
                glDeleteTextures(1, &texture);
        forget();
    }
};

OceanWorld::OceanWorld() : m_built(false)
{
}

OceanWorld::~OceanWorld()
{
}

float OceanWorld::seaFloor(float x, float z)
{
    const int bx = blockOf(x), bz = blockOf(z);
    const float cx = centerOf(bx), cz = centerOf(bz);
    const float edge = -WorldShape::inland(cx, cz);
    if (edge < 0.0f)
        return 0.0f; // under the island
    return static_cast<float>(seaBedTop(cx, cz, edge) + 1) * kBlock;
}

bool OceanWorld::solidAt(float x, float y, float z) const
{
    const int bx = blockOf(x), j = blockOf(y), bz = blockOf(z);
    if (m_solid.empty() || !Grid::inside(bx, j, bz))
        return false;
    return m_solid[Grid::index(bx, j, bz)] != 0;
}

bool OceanWorld::leftToIsland(float x, float z)
{
    // as buildTerrain decides it, for the block holding (x, z)
    return WorldShape::inland(centerOf(blockOf(x)), centerOf(blockOf(z))) > 0.0f;
}

float OceanWorld::waterLevel()
{
    return kWaterLevel;
}

void OceanWorld::releaseResources()
{
    BlockMesh::forgetShader();
    m_build.reset(); // the meshes are made again with the lists
    m_built = false;
    m_chunks.clear();
    m_far = BlockMesh::Mesh();
    m_arena.forget();
    m_textures.clear();
    if (m_lifeMesh)
        m_lifeMesh->forget();
    m_lifeUploadStale = true; // uploaded again into the new context
}

void OceanWorld::unload()
{
    m_build.reset(); // waits for a build under way
    m_arena.release();
    m_chunks.clear();
    m_far = BlockMesh::Mesh();
    std::vector<unsigned char>().swap(m_solid);
    m_built = false;
    if (m_lifeMesh)
        m_lifeMesh->release();
    m_lifeMesh.reset();
    std::vector<Box>().swap(m_life); // give the memory back, not only the size
}

std::vector<float> OceanWorld::demoTrack()
{
    std::vector<float> xyz;
    for (int i = 0; i < kDemoCount; ++i)
        for (int k = 0; k < 3; ++k)
            xyz.push_back(trackPoint(i, k));
    return xyz;
}

std::vector<float> OceanWorld::rideSamples()
{
    return sampleRide();
}

int OceanWorld::landStart()
{
    return kLandStart;
}

void OceanWorld::shadowBounds(float lo[3], float hi[3])
{
    lo[0] = -275.0f * kScale;
    lo[1] = -45.0f;
    lo[2] = -200.0f * kScale;
    hi[0] = 270.0f * kScale;
    hi[1] = 45.0f;
    hi[2] = 285.0f * kScale;
}

const std::vector<float> &OceanWorld::bubbleSources()
{
    static const float sources[][3] = {
        {-98.0f, -38.0f, 228.0f},  {-84.0f, -38.0f, 224.0f},   {190.0f, -37.0f, -30.0f},
        {222.0f, -38.0f, 40.0f},   {160.0f, -24.0f, 30.0f},    {20.0f, -38.0f, 172.0f},
        {60.0f, -38.0f, 206.0f},   {22.0f, -18.0f, 252.0f},    {-190.0f, -36.0f, 150.0f},
        {-200.0f, -28.0f, -70.0f}, {-150.0f, -22.0f, -150.0f}, {245.0f, -38.0f, 110.0f},
        {-60.0f, -38.0f, 176.0f},  {-100.0f, -38.0f, 204.0f}};
    // in the first layout's units: scaled out, the depths kept
    static std::vector<float> list;
    if (list.empty())
        for (const float *p : sources)
        {
            list.push_back(p[0] * kScale);
            list.push_back(p[1]);
            list.push_back(p[2] * kScale);
        }
    return list;
}

int OceanWorld::rideObstructions(const std::vector<float> &path)
{
    Grid g;
    buildWorld(g);

    // The room the train takes: 3 units either side of the centre line, from
    // just under the sleepers to above the rider's head. Plants are thinner
    // than their cell but sway, and may not come within reach of a sleeper.
    const float trainReach = 3.0f;
    const float plantReach = 2.2f;
    const float plantInset = 0.6f - 2.0f;
    int count = 0;
    for (size_t i = 0; i + 2 < path.size(); i += 3)
    {
        const float x = path[i], y = path[i + 1], z = path[i + 2];
        bool hit = false;
        for (int bx = blockOf(x - 6.0f); bx <= blockOf(x + 6.0f) && !hit; ++bx)
            for (int bz = blockOf(z - 6.0f); bz <= blockOf(z + 6.0f) && !hit; ++bz)
                for (int j = blockOf(y - 0.3f); j <= blockOf(y + 5.0f) && !hit; ++j)
                {
                    if (!Grid::inside(bx, j, bz))
                        continue;
                    const size_t cell = Grid::index(bx, j, bz);
                    const int block = g.block[cell];
                    const bool plant = block == AIR && g.plant[cell] != NO_PLANT;
                    if (block == ISLAND || (block == AIR && !plant))
                        continue;
                    const float inset = plant ? plantInset : 0.0f;
                    const float x0 = static_cast<float>(bx) * kBlock + inset;
                    const float z0 = static_cast<float>(bz) * kBlock + inset;
                    const float nx = fmaxf(x0, fminf(x, x0 + kBlock - 2.0f * inset));
                    const float nz = fmaxf(z0, fminf(z, z0 + kBlock - 2.0f * inset));
                    const float reach = plant ? plantReach : trainReach;
                    if ((x - nx) * (x - nx) + (z - nz) * (z - nz) < reach * reach)
                        hit = true;
                }
        if (hit)
            ++count;
    }
    return count;
}

void OceanWorld::setTexturePack(std::shared_ptr<const TexturePack::Pack> pack)
{
    m_pack = std::move(pack);
    m_texturesStale = true;
    m_lifeStale = true;       // the fish and turtles too: read again,
    m_lifeUploadStale = true; // and uploaded at the next draw()
}

std::vector<OceanWorld::Picture> OceanWorld::pictures() const
{
    std::vector<Picture> list(kTextureCount);
    for (int t = 0; t < kTextureCount; ++t)
    {
        Picture &picture = list[static_cast<size_t>(t)];
        if (t == AIR || t == ISLAND || t == plantTexture(NO_PLANT))
        {
            picture.pixels = PixelArt::blank();
            picture.used = false;
            continue;
        }
        TexturePack::Pack::Use use;
        const char *blocks = packBlocks(t, use);
        if (!(m_pack && *blocks != '\0' && m_pack->standIn(blocks, use, picture.pixels)))
            picture.pixels = builtInPicture(t);
        picture.repeat = t == plantTexture(KELP) || t == SAND;
    }
    return list;
}

// Puts each slot's picture (pictures()) into its texture: new names when
// fresh, otherwise into the names the display lists already bind, so
// nothing has to be built again.
void OceanWorld::uploadTextures(bool fresh)
{
    if (fresh)
        m_textures.assign(kTextureCount, 0);
    const std::vector<Picture> list = pictures();
    for (int t = 0; t < kTextureCount; ++t)
    {
        const Picture &picture = list[static_cast<size_t>(t)];
        if (!picture.used)
            continue;
        if (fresh)
            m_textures[static_cast<size_t>(t)] = PixelArt::upload(picture.pixels, picture.repeat);
        else
            PixelArt::uploadInto(m_textures[static_cast<size_t>(t)], picture.pixels,
                                 picture.repeat);
    }
    m_texturesStale = false;
}

namespace
{
// What the sea floor's save must have been made by (WorldSave.h).
std::string saveKey()
{
    return std::string("ocean ") + OceanWorld::buildStamp() + " | " + WorldShape::buildStamp() +
           " | " + PixelArt::buildStamp() + " | " + std::to_string(kSizeXZ) + "x" +
           std::to_string(kSizeY);
}

bool loadGrid(Grid &g)
{
    WorldSave::Reader save;
    return save.open("ocean", saveKey()) && save.layer(g.block) && save.layer(g.plant) &&
           save.layer(g.sky) && save.layer(g.glow) && save.layer(g.warm) && save.done();
}

void saveGrid(const Grid &g)
{
    WorldSave::Writer save(saveKey());
    save.layer(g.block);
    save.layer(g.plant);
    save.layer(g.sky);
    save.layer(g.glow);
    save.layer(g.warm);
    save.finish("ocean");
}
} // namespace

std::string OceanWorld::buildStamp()
{
    return __DATE__ " " __TIME__ " | " + Sea::buildStamps();
}

void OceanWorld::Build::run()
{
    // Read the sea floor from its save; make it (and save it) only when
    // there is none from this build.
    Grid g;
    if (!loadGrid(g))
    {
        g = Grid();
        buildWorld(g);
        saveGrid(g);
    }
    permille = 700;

    // In chunks of 16 x 16 columns, each with the box round its blocks, so
    // only the chunks in view are drawn.
    const int chunkSize = 16;
    for (int cx = -kHalf; cx < kHalf; cx += chunkSize)
        for (int cz = -kHalf; cz < kHalf; cz += chunkSize)
        {
            Batches chunkSolid(kTextureCount);
            Batches chunkPlant(kTextureCount);
            int low = kMaxY + 1, high = kMinY - 1;
            for (int bx = cx; bx < cx + chunkSize && bx < kHalf; ++bx)
                for (int bz = cz; bz < cz + chunkSize && bz < kHalf; ++bz)
                    for (int j = kMinY; j <= kMaxY; ++j)
                    {
                        const int b = g.get(bx, j, bz);
                        const bool isPlant =
                            b == AIR && g.plant[Grid::index(bx, j, bz)] != NO_PLANT;
                        if ((b == AIR || b == ISLAND) && !isPlant)
                            continue;
                        low = j < low ? j : low;
                        high = j > high ? j : high;
                        if (isPlant && g.plant[Grid::index(bx, j, bz)] == GLOW_BUD)
                            addSeaPickle(g, bx, j, bz, chunkPlant);
                        else if (isPlant)
                            addPlant(g, bx, j, bz, chunkPlant);
                        else
                            addBlockFaces(g, bx, j, bz, chunkSolid);
                    }
            if (high < low)
                continue;
            Chunk chunk;
            chunk.lo[0] = static_cast<float>(cx) * kBlock;
            chunk.lo[1] = static_cast<float>(low) * kBlock;
            chunk.lo[2] = static_cast<float>(cz) * kBlock;
            chunk.hi[0] = static_cast<float>(cx + chunkSize) * kBlock;
            chunk.hi[1] = static_cast<float>(high + 1) * kBlock + 2.0f; // kelp sways
            chunk.hi[2] = static_cast<float>(cz + chunkSize) * kBlock;
            chunks.push_back(chunk);
            solids.push_back(std::move(chunkSolid));
            plants.push_back(std::move(chunkPlant));
        }
    addFarFloor(beyond);
    solid.resize(g.block.size());
    for (size_t i = 0; i < g.block.size(); ++i)
        solid[i] = g.block[i] != AIR ? 1 : 0;
    // The reef's fish paths too, here behind the loading screen: worked out
    // on the first frame that drew the sea life they held it up a moment
    // (about 0.15 s on Windows) just after the loading screen went.
    theReef();
    permille = 1000;
    done = true;
}

void OceanWorld::packBuild(std::vector<BlockMesh::PackedChunk> &chunks)
{
    // the textures by number: each range keeps its batch's slot
    std::vector<unsigned int> numbers(kTextureCount);
    for (int t = 0; t < kTextureCount; ++t)
        numbers[static_cast<size_t>(t)] = static_cast<unsigned int>(t);
    BlockMesh::PackedChunk beyond;
    beyond.solid = BlockMesh::pack(m_build->beyond, numbers, oceanMaterials());
    // its box: round its vertices (OpenGL draws it without asking)
    for (int k = 0; k < 3; ++k)
    {
        beyond.lo[k] = 1e30f;
        beyond.hi[k] = -1e30f;
    }
    for (const BlockMesh::PackedVertex &v : beyond.solid.memory)
        for (int k = 0; k < 3; ++k)
        {
            beyond.lo[k] = fminf(beyond.lo[k], v.pos[k]);
            beyond.hi[k] = fmaxf(beyond.hi[k], v.pos[k]);
        }
    chunks.push_back(std::move(beyond));
    for (size_t i = 0; i < m_build->chunks.size(); ++i)
    {
        BlockMesh::PackedChunk chunk;
        for (int k = 0; k < 3; ++k)
        {
            chunk.lo[k] = m_build->chunks[i].lo[k];
            chunk.hi[k] = m_build->chunks[i].hi[k];
        }
        chunk.solid = BlockMesh::pack(m_build->solids[i], numbers, oceanMaterials());
        chunk.plant = BlockMesh::pack(m_build->plants[i], numbers, oceanMaterials());
        chunks.push_back(std::move(chunk));
    }
    if (!m_build->solid.empty())
        m_solid = std::move(m_build->solid);
    m_build.reset(); // the meshes are packed now
    m_built = true;
}

void OceanWorld::begin()
{
    if (m_built || m_build)
        return;
    m_build.reset(new Build);
    m_build->worker = std::thread(&Build::run, m_build.get());
}

bool OceanWorld::takePacked(std::vector<BlockMesh::PackedChunk> &chunks)
{
    begin();
    if (m_built)
        return true;
    if (!m_build->done)
        return false;
    m_build->worker.join();
    packBuild(chunks);
    return true;
}

bool OceanWorld::prepare()
{
    if (m_built)
        return true;
    std::vector<BlockMesh::PackedChunk> packed;
    if (!takePacked(packed))
        return false;

    // The packed meshes into the arena, each range's texture number
    // turned into its OpenGL name: the vertices VulkanTerrain is given.
    uploadTextures(true);
    for (BlockMesh::PackedChunk &chunk : packed)
        for (BlockMesh::Mesh *mesh : {&chunk.solid, &chunk.plant})
            for (BlockMesh::Range &range : mesh->ranges)
                range.texture = m_textures[range.texture];
    m_chunks.resize(packed.size() - 1);
    for (size_t i = 1; i < packed.size(); ++i)
    {
        Chunk &chunk = m_chunks[i - 1];
        for (int k = 0; k < 3; ++k)
        {
            chunk.lo[k] = packed[i].lo[k];
            chunk.hi[k] = packed[i].hi[k];
        }
        chunk.solid = m_arena.add(std::move(packed[i].solid));
        chunk.plant = m_arena.add(std::move(packed[i].plant));
    }
    m_farTop = packed[0].hi[1];
    m_far = m_arena.add(std::move(packed[0].solid)); // last, as before
    m_arena.compact();                               // one buffer: one bind a pass
    return true;
}

float OceanWorld::progress() const
{
    if (m_built)
        return 1.0f;
    return m_build ? static_cast<float>(m_build->permille.load()) / 1000.0f : 0.0f;
}

void OceanWorld::draw(bool shadowPass, float time, float clipBelowY, bool life, float show)
{
    glPushAttrib(GL_ENABLE_BIT | GL_CURRENT_BIT | GL_TEXTURE_BIT);
    while (!prepare())
        std::this_thread::sleep_for(std::chrono::milliseconds(1)); // a caller that cannot wait
    if (m_texturesStale)
        uploadTextures(false);
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    // the fixed pipeline (the classic sea floor, ADR 0032) cuts the plants
    // out here, as LandWorld::draw() does; the shader does it itself
    GLint program = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &program);
    if (program == 0)
    {
        glEnable(GL_ALPHA_TEST);
        glAlphaFunc(GL_GREATER, 0.5f);
    }
    // In view, and not wholly below what the pass clips away (a chunk's box
    // reaches 2 units over its highest block: the kelp sways sideways only).
    const Frustum view = Frustum::current();
    auto shows = [&](const Chunk &c) { return c.hi[1] >= clipBelowY && view.sees(c.lo, c.hi); };
    m_visible.clear();
    if (m_farTop >= clipBelowY)
        m_visible.push_back(&m_far);
    for (const Chunk &c : m_chunks)
        if (shows(c))
            m_visible.push_back(&c.solid);
    // The blocks' backs are not drawn where their texture is solid, as on
    // the island (ADR 0029; LandWindingCheck checks the sea floor's faces
    // too). The shadow maps still take both sides.
    m_arena.draw(m_visible, BlockMesh::drawWindow(),
                 shadowPass ? BlockMesh::Faces::Both : BlockMesh::Faces::CullSolidBacks);
    if (!shadowPass)
    {
        m_visible.clear();
        for (const Chunk &c : m_chunks)
            if (shows(c))
                m_visible.push_back(&c.plant);
        m_arena.draw(m_visible, BlockMesh::drawWindow());
        glBindTexture(GL_TEXTURE_2D, 0);
        glDisable(GL_TEXTURE_2D);
        if (life)
            drawSeaLife(time, clipBelowY, show);
    }
    glPopAttrib();
}

// Each picture the sea life wears into a texture of its own (nearest
// texel, no mip levels, as the game draws its creatures).
void OceanWorld::uploadLifePictures()
{
    if (!m_lifeMesh)
        m_lifeMesh.reset(new LifeMesh);
    LifeMesh &mesh = *m_lifeMesh;
    const std::vector<SeaCreatures::Picture> &pictures = lifePictures();
    mesh.textures.resize(pictures.size(), 0);
    for (size_t i = 0; i < pictures.size(); ++i)
    {
        const SeaCreatures::Picture &picture = pictures[i];
        GLuint &texture = mesh.textures[i];
        if (picture.width == 0)
        {
            if (texture != 0)
                glDeleteTextures(1, &texture);
            texture = 0;
            continue;
        }
        if (texture == 0)
            glGenTextures(1, &texture);
        glBindTexture(GL_TEXTURE_2D, texture);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, picture.width, picture.height, 0, GL_RGBA,
                     GL_UNSIGNED_BYTE, picture.rgba.data());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
    }
    glBindTexture(GL_TEXTURE_2D, 0);
    mesh.fresh = false;
    m_lifeUploadStale = false;
}

// OpenGL draws the sea life from seaLife()'s boxes, worked out once for a
// time (the passes of a frame share it), put in the world's coordinates
// into one vertex buffer (lifeVertices), then one draw for each picture:
// some 6000 boxes each with its own glMultMatrixf and glBegin cost several
// milliseconds of the processor's time a pass. Not into the shadow maps;
// not at all in a pass that clips away everything below clipBelowY while
// every box is under it (the mirrored picture, but for the seconds a
// dolphin leaps clear of the water).
void OceanWorld::drawSeaLife(float time, float clipBelowY, float show)
{
    if (m_lifeUploadStale || !m_lifeMesh)
        uploadLifePictures();
    LifeMesh &mesh = *m_lifeMesh;
    if (!mesh.fresh || mesh.time != time || mesh.show != show)
    {
        mesh.show = show;
        seaLife(time, m_life, &m_lifePictures, show);
        mesh.top = lifeVertices(m_life, mesh.vertices);
        mesh.runs.clear();
        for (size_t i = 0; i < m_life.size(); ++i)
        {
            if (mesh.runs.empty() || mesh.runs.back().picture != m_life[i].picture)
                mesh.runs.push_back({m_life[i].picture, static_cast<GLint>(i * 24), 0});
            mesh.runs.back().count += 24;
        }
        mesh.time = time;
        mesh.fresh = true;
        mesh.uploaded = false;
    }
    if (mesh.runs.empty() || mesh.top < clipBelowY)
        return;
    if (mesh.buffer == 0)
        glGenBuffers(1, &mesh.buffer);
    glBindBuffer(GL_ARRAY_BUFFER, mesh.buffer);
    if (!mesh.uploaded)
    {
        // a fresh store each time (the card may still be drawing the last)
        const size_t bytes = mesh.vertices.size() * sizeof(LifeVertex);
        if (bytes > mesh.capacity)
            mesh.capacity = bytes;
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(mesh.capacity), nullptr,
                     GL_STREAM_DRAW);
        glBufferSubData(GL_ARRAY_BUFFER, 0, static_cast<GLsizeiptr>(bytes), mesh.vertices.data());
        mesh.uploaded = true;
    }

    // Fixed lights (no shader): the pictures' see-through texels cut away
    // as the light shader cuts them; with a shader its alpha is the sky's
    // openness, not to be tested.
    GLint program = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &program);
    if (program == 0)
        glAlphaFunc(GL_GREATER, 0.5f);
    glDisable(GL_CULL_FACE);
    auto at = [](size_t offset) {
        return reinterpret_cast<const void *>(static_cast<std::uintptr_t>(offset));
    };
    const GLsizei stride = static_cast<GLsizei>(sizeof(LifeVertex));
    glPushClientAttrib(GL_CLIENT_VERTEX_ARRAY_BIT);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_NORMAL_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);
    glVertexPointer(3, GL_FLOAT, stride, at(offsetof(LifeVertex, pos)));
    glNormalPointer(GL_FLOAT, stride, at(offsetof(LifeVertex, normal)));
    glColorPointer(4, GL_UNSIGNED_BYTE, stride, at(offsetof(LifeVertex, colour)));
    // texture unit 1 gets (glow, 0, 0, 1), as setGlow() gave it
    glClientActiveTexture(GL_TEXTURE1);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glTexCoordPointer(1, GL_FLOAT, stride, at(offsetof(LifeVertex, glow)));
    glClientActiveTexture(GL_TEXTURE0);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glTexCoordPointer(2, GL_FLOAT, stride, at(offsetof(LifeVertex, uv)));
    for (const LifeMesh::Run &run : mesh.runs)
    {
        const GLuint texture =
            run.picture >= 0 && static_cast<size_t>(run.picture) < mesh.textures.size()
                ? mesh.textures[static_cast<size_t>(run.picture)]
                : 0;
        // Every face is drawn, as the game draws its creatures: a fin (a
        // box a hair thick, Life::box) whose picture is on one face only
        // shows it from the other side too, through that side's
        // see-through face.
        if (texture != 0)
        {
            glEnable(GL_TEXTURE_2D);
            if (program == 0)
                glEnable(GL_ALPHA_TEST);
        }
        else
        {
            glDisable(GL_TEXTURE_2D);
            glDisable(GL_ALPHA_TEST);
        }
        glBindTexture(GL_TEXTURE_2D, texture);
        glDrawArrays(GL_QUADS, run.first, run.count);
    }
    glPopClientAttrib();
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_ALPHA_TEST);
    setGlow(0.0f); // drawing from arrays leaves the current value undefined
}

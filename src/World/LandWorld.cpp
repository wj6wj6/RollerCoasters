/************************************************************************
     File:        LandWorld.cpp

     Comment:     The island as the program sees it: built on a thread of its own or
                  read from its save, turned into vertex buffers, and drawn. What
                  it is made of is in LandBuild.h, its faces in LandMesh.h. See
                  LandWorld.h.

*************************************************************************/

#ifdef _WIN32
#include <windows.h>
#endif
#include <glad/glad.h>

#include <chrono>
#include <cstdint>
#include <math.h>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "LandWorld.h"
#include "BlockMesh.h"
#include "Frustum.h"
#include "LandBuild.h"
#include "LandGrid.h"
#include "LandMesh.h"
#include "LandScene.h"
#include "LandTextures.h"
#include "Mobs.h"
#include "OceanWorld.h"
#include "PixelArt.h"
#include "Isles.h"
#include "StormIsle.h"
#include "TexturePack.h"
#include "WaterFlow.h"
#include "WorldSave.h"
#include "WorldShape.h"

using namespace Land;

LandWorld::LandWorld(Isle isle) : m_isle(isle)
{
}

LandWorld::~LandWorld()
{
}

void LandWorld::releaseResources()
{
    BlockMesh::forgetShader(); // the blocks shader went with the context too
    // The vertex buffers are gone with the old context; the grids are kept,
    // so only the meshes are made again (a trimmed grid is read again first).
    for (Scene *s : {m_scenery.get(), m_flat.get()})
        if (s)
        {
            s->stop();
            s->chunks.clear();
            s->packed = 0;
            s->arena.forget();
            s->built = false;
            s->chunksMeshed = 0;
            if (s->trimmed)
            {
                s->gridReady = false;
                s->gridPermille = 0;
                s->grid = Grid();
                s->trimmed = false;
            }
        }
    m_textures.clear();
    m_mobSkins = Mobs::Skins(); // the names went with the old context
    m_trestles.clear();
    m_supportPath.clear();
    if (m_supports)
    {
        m_supports->arena.forget();
        m_supports->built = false;
    }
}

void LandWorld::unload(bool flat)
{
    std::unique_ptr<Scene> &slot = flat ? m_flat : m_scenery;
    if (!slot)
        return;
    slot->stop();
    slot->arena.release();
    slot.reset();
    if (!flat)
    {
        // the trestles stood on that island's ground, the animals too
        m_moving.reset();
        m_movingBuilt = false;
        m_trestles.clear();
        m_supportPath.clear();
        if (m_supports)
        {
            m_supports->arena.release();
            m_supports->built = false;
        }
    }
}

bool LandWorld::loaded(bool flat) const
{
    return (flat ? m_flat : m_scenery) != nullptr;
}

bool LandWorld::solidAt(bool flat, float x, float y, float z) const
{
    const Scene *s = flat ? m_flat.get() : m_scenery.get();
    if (!s || !s->gridReady)
        return false;
    // Only the grid's own blocks: get() takes everything under its lowest
    // layer for stone (so the faces there are not drawn), but under the
    // island's grid out at sea is open water, whose sea bed is the sea's
    // (OceanWorld::solidAt()).
    const int bx = blockOf(x), j = blockOf(y), bz = blockOf(z);
    if (!Grid::inside(bx, j, bz))
        return false;
    const int b = s->grid.get(bx, j, bz);
    return b != AIR && b != WATER;
}

void LandWorld::shadowBounds(float lo[3], float hi[3])
{
    lo[0] = kGridLo[0];
    lo[1] = static_cast<float>(kMinY) * kBlock;
    lo[2] = kGridLo[1];
    hi[0] = kGridHi[0];
    hi[1] = static_cast<float>(kMaxY + 1) * kBlock;
    hi[2] = kGridHi[1];
}

namespace
{
// The scenery for the checks below, built once: it is the same every time,
// and building it takes a few seconds (in a debug build much longer).
static Extras checkedExtras;

static const Grid &checkedScenery()
{
    static std::unique_ptr<Grid> grid;
    if (!grid)
    {
        grid.reset(new Grid);
        buildScenery(*grid, checkedExtras);
    }
    return *grid;
}
} // namespace

std::vector<std::string> LandWorld::landmarks()
{
    checkedScenery();
    std::vector<std::string> names;
    for (const char *name : checkedExtras.landmarks)
        names.push_back(name);
    // the ones the moving things and the plants keep their own flags for
    if (checkedExtras.hasGrove)
        names.push_back("cherry grove");
    if (checkedExtras.hasMeadow)
        names.push_back("giant oak");
    if (checkedExtras.hasTemple)
        names.push_back("jungle temple");
    return names;
}

int LandWorld::rideObstructions(const std::vector<float> &path)
{
    const Grid &g = checkedScenery();

    // The room the train takes: 3 units either side of the centre line, from
    // just under the sleepers to above the riders' raised hands. Plants are
    // smaller than their cell but sway.
    const float trainReach = 3.0f;
    const float plantReach = 2.2f;
    int count = 0;
    for (size_t i = 0; i + 2 < path.size(); i += 3)
    {
        const float x = path[i], y = path[i + 1], z = path[i + 2];
        bool hit = false;
        for (int bx = blockOf(x - 4.0f); bx <= blockOf(x + 4.0f) && !hit; ++bx)
            for (int bz = blockOf(z - 4.0f); bz <= blockOf(z + 4.0f) && !hit; ++bz)
                for (int j = blockOf(y - 0.3f); j <= blockOf(y + 5.0f) && !hit; ++j)
                {
                    if (!Grid::inside(bx, j, bz))
                        continue;
                    const size_t cell = Grid::index(bx, j, bz);
                    const bool plant = g.block[cell] == AIR && g.plant[cell] != NO_PLANT;
                    if (g.block[cell] == AIR && !plant)
                        continue;
                    const float inset = plant ? 0.3f : 0.0f;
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

int LandWorld::waterNearRide(const std::vector<float> &path)
{
    const Grid &g = checkedScenery();
    // the same room the scenery keeps free of water, round the given path
    const std::vector<unsigned char> zone = waterZone(path);
    int count = 0;
    for (size_t i = 0; i < zone.size(); ++i)
        if (zone[i] && g.block[i] == WATER)
            ++count;
    return count;
}

namespace
{
const char *saveName(bool flat, LandWorld::Isle isle)
{
    constexpr const char *kNames[] = {"island", "storm", "frost", "ember", "canyon", "elder"};
    return flat ? "flat" : kNames[static_cast<int>(isle)];
}

// What a save of this island must have been made by (WorldSave.h): the
// files that shape it, built when they were.
std::string saveKey(bool flat, LandWorld::Isle isle)
{
    return std::string(saveName(flat, isle)) + " " + __DATE__ " " __TIME__ + " | " +
           Land::buildStamps() + " | " + OceanWorld::buildStamp() + " | " +
           WorldShape::buildStamp() + " | " + StormIsle::buildStamp() + " | " +
           Isles::buildStamp() + " | " + WaterFlow::buildStamp() + " | " + PixelArt::buildStamp() +
           " | " + std::to_string(kSizeX) + "x" + std::to_string(kSizeY) + "x" +
           std::to_string(kSizeZ);
}

std::vector<std::vector<unsigned char> *> gridLayers(Grid &g)
{
    return {&g.block, &g.plant, &g.sky, &g.warm, &g.cool, &g.carved, &g.level, &g.biome};
}

void saveExtras(WorldSave::Writer &save, const Extras &e)
{
    save.number(static_cast<std::uint32_t>(e.animals.size()));
    for (const Animal &a : e.animals)
    {
        save.raw(&a.x, sizeof(a.x));
        save.raw(&a.z, sizeof(a.z));
        save.raw(&a.kind, sizeof(a.kind));
        save.raw(&a.phase, sizeof(a.phase));
    }
    save.raw(e.mill, sizeof(e.mill));
    save.raw(&e.hasMill, sizeof(e.hasMill));
    save.raw(e.grove, sizeof(e.grove));
    save.raw(&e.hasGrove, sizeof(e.hasGrove));
    save.raw(e.meadow, sizeof(e.meadow));
    save.raw(&e.hasMeadow, sizeof(e.hasMeadow));
    save.raw(e.temple, sizeof(e.temple));
    save.raw(&e.hasTemple, sizeof(e.hasTemple));
}

bool loadExtras(WorldSave::Reader &save, Extras &e)
{
    std::uint32_t count = 0;
    if (!save.number(count) || count > 100000u)
        return false;
    e.animals.resize(count);
    for (Animal &a : e.animals)
        if (!save.raw(&a.x, sizeof(a.x)) || !save.raw(&a.z, sizeof(a.z)) ||
            !save.raw(&a.kind, sizeof(a.kind)) || !save.raw(&a.phase, sizeof(a.phase)))
            return false;
    return save.raw(e.mill, sizeof(e.mill)) && save.raw(&e.hasMill, sizeof(e.hasMill)) &&
           save.raw(e.grove, sizeof(e.grove)) && save.raw(&e.hasGrove, sizeof(e.hasGrove)) &&
           save.raw(e.meadow, sizeof(e.meadow)) && save.raw(&e.hasMeadow, sizeof(e.hasMeadow)) &&
           save.raw(e.temple, sizeof(e.temple)) && save.raw(&e.hasTemple, sizeof(e.hasTemple));
}

bool loadGrid(Grid &g, Extras &e, bool flat, LandWorld::Isle isle)
{
    WorldSave::Reader save;
    if (!save.open(saveName(flat, isle), saveKey(flat, isle)))
        return false;
    for (std::vector<unsigned char> *layer : gridLayers(g))
        if (!save.layer(*layer))
            return false;
    return loadExtras(save, e) && save.done();
}

void saveGrid(Grid &g, const Extras &e, bool flat, LandWorld::Isle isle)
{
    WorldSave::Writer save(saveKey(flat, isle));
    for (std::vector<unsigned char> *layer : gridLayers(g))
        save.layer(*layer);
    saveExtras(save, e);
    save.finish(saveName(flat, isle));
}
} // namespace

// The faces of the blocks and plants of one chunk.
bool LandWorld::Scene::meshChunk(int column, int row, MeshedChunk &chunk) const
{
    const int cx = kMinBX + column * kChunk, cz = kMinBZ + row * kChunk;
    chunk.solids.resize(LandTextures::TEXTURE_COUNT);
    chunk.plants.resize(LandTextures::TEXTURE_COUNT);
    chunk.water.resize(LandTextures::TEXTURE_COUNT);
    chunk.glass.resize(LandTextures::TEXTURE_COUNT);
    int low = kMaxY + 1, high = kMinY - 1;
    for (int bx = cx; bx < cx + kChunk && bx < kMaxBX; ++bx)
        for (int bz = cz; bz < cz + kChunk && bz < kMaxBZ; ++bz)
            for (int j = kMinY; j <= kMaxY; ++j)
            {
                const size_t cell = Grid::index(bx, j, bz);
                const int b = grid.block[cell];
                if (b == AIR && grid.plant[cell] == NO_PLANT)
                    continue;
                if (b == AIR && !garden.empty() && garden.count(cell))
                    continue; // drawn with the moving things, even outside Auto Ride
                low = j < low ? j : low;
                // (a lava surface may rise into the cell above)
                const int reach = b == LAVA ? j + 1 : j;
                high = reach > high ? reach : high;
                if (b == WATER)
                {
                    addWaterFaces(grid, bx, j, bz, chunk.water);
                    if (grid.plant[cell] == LILY_PAD)
                        addLilyPad(grid, bx, j, bz, chunk.plants);
                }
                else if (b == WINDOW)
                    addGlassFaces(grid, bx, j, bz, chunk.glass);
                else if (b == LAVA)
                    addLavaFaces(grid, bx, j, bz, chunk.solids);
                else if (b == DOOR)
                    addDoor(grid, bx, j, bz, chunk.solids);
                else if (b != AIR)
                    addBlockFaces(grid, bx, j, bz, chunk.solids);
                else if (grid.plant[cell] == SNOW_LAYER)
                    addSnowLayer(grid, bx, j, bz, chunk.solids);
                else if (grid.plant[cell] == FENCE)
                    addFence(grid, bx, j, bz, chunk.solids);
                else if (grid.plant[cell] == LAMP)
                    addLantern(grid, bx, j, bz, chunk.solids);
                else if (grid.plant[cell] >= STAIRS && grid.plant[cell] <= POT)
                    addShape(grid, bx, j, bz, chunk.solids);
                else
                    addPlant(grid, bx, j, bz, chunk.plants);
            }
    if (high < low)
        return false;
    chunk.lo[0] = static_cast<float>(cx) * kBlock;
    chunk.lo[1] = static_cast<float>(low) * kBlock;
    chunk.lo[2] = static_cast<float>(cz) * kBlock;
    chunk.hi[0] = static_cast<float>(cx + kChunk) * kBlock;
    chunk.hi[1] = static_cast<float>(high + 1) * kBlock + 1.0f; // plants sway a little
    chunk.hi[2] = static_cast<float>(cz + kChunk) * kBlock;
    chunk.hasWater =
        BlockMesh::bounds(chunk.water, BlockMesh::kWaterMotion, chunk.waterLo, chunk.waterHi);
    return true;
}

// Runs on the worker thread: reads the grid from its save, or makes it and
// saves it, unless it is already there; then meshes it chunk by chunk and
// hands each chunk over.
void LandWorld::buildScene(Scene &s, bool flat)
{
    if (!s.gridReady)
    {
        s.fromSave = true;
        if (loadGrid(s.grid, s.extras, flat, s.isle))
        {
            if (!flat && s.isle == Isle::Home)
            {
                placeForagers(s.grid, s.extras.foragers);
                s.prepareGarden();
            }
            s.gridPermille = 1000;
            s.gridReady = true;
        }
        s.fromSave = false;
    }
    if (!s.gridReady)
    {
        s.grid = Grid();
        s.extras = Extras();
        if (flat)
            buildFlat(s.grid);
        else
        {
            BuildProgress progress;
            progress.permille = &s.gridPermille;
            progress.cancel = &s.cancel;
            if (s.isle == Isle::Storm)
                buildStorm(s.grid, s.extras, progress);
            else if (s.isle != Isle::Home)
                buildIsle(static_cast<int>(s.isle), s.grid, s.extras, progress);
            else
                buildScenery(s.grid, s.extras, progress);
        }
        if (s.cancel)
            return; // half built: made again from the start next time
        saveGrid(s.grid, s.extras, flat, s.isle);
        if (!flat && s.isle == Isle::Home)
        {
            placeForagers(s.grid, s.extras.foragers);
            s.prepareGarden();
        }
        s.gridPermille = 1000;
        s.gridReady = true;
    }

    if (s.blocksOnly)
        return;
    for (int cx = 0; cx < kChunksX; ++cx)
        for (int cz = 0; cz < kChunksZ; ++cz)
        {
            if (s.cancel)
                return;
            MeshedChunk chunk;
            const bool any = s.meshChunk(cx, cz, chunk);
            ++s.chunksMeshed;
            if (!any)
                continue; // nothing in it
            std::lock_guard<std::mutex> hold(s.lock);
            s.meshed.push_back(std::move(chunk));
        }
    std::lock_guard<std::mutex> hold(s.lock);
    s.meshingDone = true;
}

void LandWorld::begin(bool flat)
{
    std::unique_ptr<Scene> &slot = flat ? m_flat : m_scenery;
    if (!slot)
        slot.reset(new Scene(m_isle));
    if (!slot->built && !slot->worker.joinable())
        slot->worker = std::thread(&LandWorld::buildScene, std::ref(*slot), flat);
}

void LandWorld::beginGrid()
{
    if (!m_scenery)
        m_scenery.reset(new Scene(m_isle));
    m_scenery->blocksOnly = true;
    begin(false);
}

bool LandWorld::gridReady() const
{
    return m_scenery && m_scenery->gridReady;
}

Land::Grid &LandWorld::grid()
{
    return m_scenery->grid;
}

const Land::Grid &LandWorld::grid() const
{
    return m_scenery->grid;
}

namespace
{
// A meshed chunk as packed vertices, each range with its LandTextures number.
LandWorld::PackedChunk packed(const MeshedChunk &meshed)
{
    std::vector<unsigned int> numbers(LandTextures::TEXTURE_COUNT);
    for (int t = 0; t < LandTextures::TEXTURE_COUNT; ++t)
        numbers[static_cast<size_t>(t)] = static_cast<unsigned int>(t);
    LandWorld::PackedChunk chunk;
    for (int k = 0; k < 3; ++k)
    {
        chunk.lo[k] = meshed.lo[k];
        chunk.hi[k] = meshed.hi[k];
    }
    chunk.solid = BlockMesh::pack(meshed.solids, numbers, landMaterials());
    chunk.plant = BlockMesh::pack(meshed.plants, numbers, landMaterials());
    chunk.water = BlockMesh::pack(meshed.water, numbers, landMaterials());
    chunk.glass = BlockMesh::pack(meshed.glass, numbers, landMaterials());
    return chunk;
}
} // namespace

LandWorld::PackedChunk LandWorld::meshChunk(int cx, int cz) const
{
    MeshedChunk chunk;
    if (!gridReady() || !m_scenery->meshChunk(cx, cz, chunk))
        return PackedChunk();
    return packed(chunk);
}

bool LandWorld::takePacked(bool flat, float seconds, std::vector<PackedChunk> &chunks)
{
    begin(flat);
    Scene &s = *(flat ? m_flat : m_scenery);
    if (s.built)
        return true;
    const auto until = std::chrono::steady_clock::now() +
                       std::chrono::microseconds(static_cast<long long>(seconds * 1e6f));
    for (;;)
    {
        std::vector<MeshedChunk> ready;
        bool finished;
        {
            std::lock_guard<std::mutex> hold(s.lock);
            ready.swap(s.meshed);
            finished = s.meshingDone;
        }
        for (size_t i = 0; i < ready.size(); ++i)
        {
            chunks.push_back(packed(ready[i]));
            ++s.packed;
            if (std::chrono::steady_clock::now() > until && i + 1 < ready.size())
            {
                // out of time: give the rest back for the next call (as prepare() does)
                std::lock_guard<std::mutex> hold(s.lock);
                s.meshed.insert(
                    s.meshed.begin(),
                    std::make_move_iterator(ready.begin() + static_cast<std::ptrdiff_t>(i) + 1),
                    std::make_move_iterator(ready.end()));
                return false;
            }
        }
        if (finished && ready.empty())
        {
            s.worker.join();
            s.built = true; // nothing more to hand over (there are no vertex buffers)
            s.trim();
            return true;
        }
        if (finished)
            continue; // the last chunks came with the flag
        if (std::chrono::steady_clock::now() > until)
            return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

bool LandWorld::prepare(bool flat, float seconds)
{
    begin(flat);
    Scene &s = *(flat ? m_flat : m_scenery);
    if (s.built)
        return true;

    if (m_textures.empty())
    {
        m_textures.assign(LandTextures::TEXTURE_COUNT, 0);
        for (int t = 0; t < LandTextures::TEXTURE_COUNT; ++t)
            m_textures[static_cast<size_t>(t)] =
                PixelArt::upload(pictureOf(t), LandTextures::repeatsVertically(t));
        m_texturesStale = false;
    }

    // Turn the chunks meshed so far into vertex buffers, for as long as the
    // caller can wait.
    const auto until = std::chrono::steady_clock::now() +
                       std::chrono::microseconds(static_cast<long long>(seconds * 1e6f));
    for (;;)
    {
        std::vector<MeshedChunk> ready;
        bool finished;
        {
            std::lock_guard<std::mutex> hold(s.lock);
            ready.swap(s.meshed);
            finished = s.meshingDone;
        }
        for (size_t i = 0; i < ready.size(); ++i)
        {
            LandChunk chunk;
            for (int k = 0; k < 3; ++k)
            {
                chunk.lo[k] = ready[i].lo[k];
                chunk.hi[k] = ready[i].hi[k];
                chunk.waterLo[k] = ready[i].waterLo[k];
                chunk.waterHi[k] = ready[i].waterHi[k];
            }
            chunk.hasWater = ready[i].hasWater;
            chunk.solid = s.arena.compile(ready[i].solids, m_textures, landMaterials());
            chunk.plant = s.arena.compile(ready[i].plants, m_textures, landMaterials());
            chunk.water = s.arena.compile(ready[i].water, m_textures, landMaterials());
            chunk.glass = s.arena.compile(ready[i].glass, m_textures, landMaterials());
            s.chunks.push_back(std::move(chunk));
            if (std::chrono::steady_clock::now() > until && i + 1 < ready.size())
            {
                // out of time: give the rest back for the next frame
                std::lock_guard<std::mutex> hold(s.lock);
                s.meshed.insert(
                    s.meshed.begin(),
                    std::make_move_iterator(ready.begin() + static_cast<std::ptrdiff_t>(i) + 1),
                    std::make_move_iterator(ready.end()));
                return false;
            }
        }
        if (finished && ready.empty())
        {
            s.worker.join();
            s.arena.compact(); // one buffer: one bind a pass
            s.built = true;
            s.trim();
            return true;
        }
        if (finished)
            continue; // the last chunks were handed over with the flag
        if (std::chrono::steady_clock::now() > until)
            return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

float LandWorld::progress(bool flat) const
{
    const Scene *s = (flat ? m_flat : m_scenery).get();
    if (!s)
        return 0.0f;
    if (s->built)
        return 1.0f;
    // making the grid is most of the work; meshing and the lists the rest
    const float grid = static_cast<float>(s->gridPermille.load()) / 1000.0f;
    const float meshed =
        static_cast<float>(s->chunksMeshed.load()) / static_cast<float>(kChunkCount);
    const float lists =
        static_cast<float>(s->chunks.size() + static_cast<size_t>(s->packed.load())) /
        static_cast<float>(kChunkCount);
    return 0.7f * grid + 0.2f * meshed + 0.1f * fminf(1.0f, lists * 1.25f);
}

bool LandWorld::loadingSave(bool flat) const
{
    const Scene *s = (flat ? m_flat : m_scenery).get();
    return s && s->fromSave;
}

LandWorld::Scene &LandWorld::scene(bool flat)
{
    // a caller that cannot wait: finish the build now
    while (!prepare(flat, 1.0f))
    {
    }
    return *(flat ? m_flat : m_scenery);
}

void LandWorld::setTexturePack(std::shared_ptr<const TexturePack::Pack> pack)
{
    m_pack = std::move(pack);
    m_texturesStale = true;
    m_mobsStale = true;
}

Mobs::Picture LandWorld::skinPicture(int skin) const
{
    Mobs::Picture picture;
    if (!m_pack || !m_pack->entityPicture(Mobs::packNames(skin), Mobs::validator(skin),
                                          picture.width, picture.height, picture.rgba))
        picture = Mobs::builtin(skin);
    return picture;
}

void LandWorld::uploadMobSkins()
{
    for (int skin = 0; skin < Mobs::SKIN_COUNT; ++skin)
        Mobs::upload(m_mobSkins, skin, skinPicture(skin));
    m_mobsStale = false;
}

LandWorld::MovingPicture LandWorld::movingPicture(int texture) const
{
    MovingPicture picture;
    if (texture >= 0 && texture < kMovingSkins)
    {
        picture.pixels = pictureOf(texture);
        picture.repeat = LandTextures::repeatsVertically(texture);
    }
    else if (texture >= kMovingSkins && texture < kMovingWhite)
    {
        const int skin = texture - kMovingSkins;
        picture.pixels = Mobs::square(skinPicture(skin), skin).rgba;
        picture.crisp = true;
    }
    else
    {
        picture.pixels.assign(2 * 2 * 4, 255); // white, 2 x 2
        picture.crisp = true;
    }
    return picture;
}

PixelArt::Image LandWorld::pictureOf(int texture) const
{
    PixelArt::Image picture;
    if (m_pack && m_pack->landTexture(texture, picture))
        return picture;
    return LandTextures::make(texture);
}

void LandWorld::draw(bool flat, bool shadowPass, float time, float show)
{
    glPushAttrib(GL_ENABLE_BIT | GL_CURRENT_BIT | GL_TEXTURE_BIT);
    // a new pack: its pictures go into the same texture names, which the
    // meshes bind, so nothing has to be built again
    if (m_texturesStale && !m_textures.empty())
    {
        for (int t = 0; t < LandTextures::TEXTURE_COUNT; ++t)
            PixelArt::uploadInto(m_textures[static_cast<size_t>(t)], pictureOf(t),
                                 LandTextures::repeatsVertically(t));
        m_texturesStale = false;
    }
    const Scene &s = scene(flat);
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    const Frustum view = Frustum::current();
    m_chunksDrawn = 0;
    // the fixed pipeline cuts the leaves and plants out here; the shader
    // does it itself, and uses the alpha it writes for something else (how
    // open a surface is to the rain), so the test stays off under it
    GLint program = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &program);
    if (program == 0)
    {
        glEnable(GL_ALPHA_TEST);
        glAlphaFunc(GL_GREATER, 0.5f);
    }
    m_visible.clear();
    for (const LandChunk &c : s.chunks)
        if (view.sees(c.lo, c.hi))
        {
            m_visible.push_back(&c.solid);
            ++m_chunksDrawn;
        }
    // The blocks' backs are not drawn where their texture is solid (ADR
    // 0029; LandWindingCheck keeps their faces wound so). The shadow maps
    // still take both sides, as their depth bias was set for.
    s.arena.draw(m_visible, BlockMesh::drawWindow(),
                 shadowPass ? BlockMesh::Faces::Both : BlockMesh::Faces::CullSolidBacks);
    if (!shadowPass)
    {
        // the plants after all the blocks, as before
        m_visible.clear();
        for (const LandChunk &c : s.chunks)
            if (view.sees(c.lo, c.hi))
                m_visible.push_back(&c.plant);
        s.arena.draw(m_visible, BlockMesh::drawWindow());
        if (!flat)
            drawMoving(time, show);
    }
    glDisable(GL_ALPHA_TEST);
    setGlow(0.0f);
    glPopAttrib();
}

void LandWorld::drawWater(bool flat)
{
    drawSeeThrough(flat, true);
}

void LandWorld::drawGlass(bool flat)
{
    drawSeeThrough(flat, false);
}

void LandWorld::drawSeeThrough(bool flat, bool withWater)
{
    if (!(flat ? m_flat : m_scenery) || !(flat ? m_flat : m_scenery)->built)
        return;
    const Scene &s = flat ? *m_flat : *m_scenery;
    const Frustum view = Frustum::current();
    m_visible.clear();
    for (const LandChunk &c : s.chunks)
        if (view.sees(c.lo, c.hi))
        {
            if (withWater)
                m_visible.push_back(&c.water);
            m_visible.push_back(&c.glass);
        }
    // (the target's alpha is left as it was for the post effects; the
    // current values too, the glow included)
    s.arena.drawSeeThrough(m_visible, BlockMesh::drawWindow());
}

void LandWorld::drawWaterSurface(bool flat)
{
    if (!(flat ? m_flat : m_scenery) || !(flat ? m_flat : m_scenery)->built)
        return;
    const Scene &s = flat ? *m_flat : *m_scenery;
    const Frustum view = Frustum::current();
    m_visible.clear();
    for (const LandChunk &c : s.chunks)
        if (c.hasWater && view.sees(c.waterLo, c.waterHi))
            m_visible.push_back(&c.water);
    s.arena.draw(m_visible, BlockMesh::drawWindow());
}

bool LandWorld::waterInView(bool flat) const
{
    if (!(flat ? m_flat : m_scenery) || !(flat ? m_flat : m_scenery)->built)
        return false;
    const Scene &s = flat ? *m_flat : *m_scenery;
    const Frustum view = Frustum::current();
    for (const LandChunk &c : s.chunks)
        if (c.hasWater && view.sees(c.waterLo, c.waterHi))
            return true;
    return false;
}

bool LandWorld::waterRound(bool flat, const float eye[3]) const
{
    const Scene *s = (flat ? m_flat : m_scenery).get();
    if (!s || !s->built)
        return false;
    for (const LandChunk &c : s->chunks)
        if (c.hasWater && BlockMesh::maybeInWater(eye, c.waterLo, c.waterHi))
            return true;
    return false;
}

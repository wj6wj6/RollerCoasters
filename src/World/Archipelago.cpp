/************************************************************************
     File:        Archipelago.cpp

     Comment:     See Archipelago.h.

*************************************************************************/
#include "Archipelago.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <set>

#include "LandGrid.h"
#include "LandMesh.h"
#include "LandScene.h"
#include "LandTextures.h"
#include "OceanWorld.h"
#include "StormIsle.h"

using namespace Land;

namespace
{
const float kPieceSize = static_cast<float>(kChunk) * kBlock;

// The sea bed's faces round each of the other islands: how far out from its
// middle, and how wide a step of it is (as OceanWorld's blocks).
constexpr float kBedReach = 480.0f;
constexpr float kBedStep = 5.0f;

void move(BlockMesh::PackedChunk &chunk, float x, float z)
{
    for (BlockMesh::Mesh *mesh : {&chunk.solid, &chunk.plant, &chunk.water, &chunk.glass})
        for (BlockMesh::PackedVertex &v : mesh->memory)
        {
            v.pos[0] += x;
            v.pos[2] += z;
        }
    chunk.lo[0] += x;
    chunk.hi[0] += x;
    chunk.lo[2] += z;
    chunk.hi[2] += z;
}

void addFace(std::vector<Vertex> &out, const Face &face, const float at[3], const float size[3],
             const float repeat[2])
{
    for (int c = 0; c < 4; ++c)
    {
        Vertex v;
        for (int k = 0; k < 3; ++k)
        {
            v.pos[k] = at[k] + static_cast<float>(face.corner[c][k]) * size[k];
            v.normal[k] = static_cast<float>(face.normal[k]);
            v.color[k] = 0.95f;
        }
        v.uv[0] = face.uv[c][0] * repeat[0];
        v.uv[1] = face.uv[c][1] * repeat[1];
        v.extra[0] = v.extra[1] = v.extra[2] = 0.0f;
        v.extra[3] = 1.0f;
        out.push_back(v);
    }
}

// A box from `lo` to `hi`, its texture a block's size.
void addBox(std::vector<Vertex> &out, const float lo[3], const float hi[3])
{
    for (int f = 0; f < 6; ++f)
    {
        const int axis = kFaces[f].normal[0] ? 0 : kFaces[f].normal[1] ? 1 : 2;
        const bool upper = kFaces[f].normal[axis] > 0;
        float at[3], size[3];
        for (int k = 0; k < 3; ++k)
        {
            at[k] = k == axis && upper ? hi[k] : lo[k];
            size[k] = k == axis ? 0.0f : hi[k] - lo[k];
        }
        const float repeat[2] = {(axis == 0 ? size[2] : size[0]) / kBlock,
                                 (axis == 1 ? size[2] : size[1]) / kBlock};
        addFace(out, kFaces[f], at, size, repeat);
    }
}

// The sea lamps, in the lighthouse island's coordinates: a rock up from the
// bed, dressed stone on it, a post and the lantern.
void addSeaLamps(Batches &batches)
{
    for (int i = 0; i < Archipelago::kSeaLamps; ++i)
    {
        float lamp[3];
        Archipelago::seaLamp(i, lamp);
        const float bed = Archipelago::seaBed(lamp[0], lamp[2]);
        const float x = lamp[0] - Archipelago::middleX(Archipelago::STORM);
        const float z = lamp[2] - Archipelago::middleZ(Archipelago::STORM);
        const auto box = [&](int texture, float half, float from, float to, float dx, float dz) {
            const float lo[3] = {x + dx - half, from, z + dz - half};
            const float hi[3] = {x + dx + half, to, z + dz + half};
            addBox(batches[static_cast<size_t>(texture)], lo, hi);
        };
        const float turn = i % 2 == 1 ? 1.0f : -1.0f;
        box(LandTextures::STONE, 6.25f, bed, 0.0f, 0.0f, 0.0f);
        box(LandTextures::MOSSY, 3.75f, bed, 1.5f, 5.0f * turn, 3.0f);
        box(LandTextures::MOSSY_BRICKS, 3.75f, 0.0f, 3.5f, 0.0f, 0.0f);
        box(LandTextures::STONE_BRICKS, 2.5f, 3.5f, 6.0f, 0.0f, 0.0f);
        box(LandTextures::DARK_OAK_SIDE, 0.75f, 6.0f, lamp[1] - 1.5f, 0.0f, 0.0f);
        box(LandTextures::STONE_BRICKS, 2.0f, lamp[1] - 2.0f, lamp[1] - 1.5f, 0.0f, 0.0f);
        box(LandTextures::WOOL_YELLOW, 1.25f, lamp[1] - 1.5f, lamp[1] + 1.5f, 0.0f, 0.0f);
        box(LandTextures::SPRUCE_PLANKS, 2.0f, lamp[1] + 1.5f, lamp[1] + 2.25f, 0.0f, 0.0f);
    }
}

// The old line's halt: boards on posts over a rock, a roof over the back of
// them, and a lantern; and what the sea has left of the bridge that broke.
void addHalt(Batches &batches)
{
    const float x0 = Archipelago::middleX(Archipelago::STORM);
    const float z0 = Archipelago::middleZ(Archipelago::STORM);
    float at[3];
    Archipelago::halt(at);
    const float x = at[0] - x0, z = at[2] - z0, top = at[1];
    const float bed = Archipelago::seaBed(at[0], at[2]);
    const auto box = [&](int texture, float ax, float ay, float az, float bx, float by, float bz) {
        const float lo[3] = {x + ax, ay, z + az}, hi[3] = {x + bx, by, z + bz};
        addBox(batches[static_cast<size_t>(texture)], lo, hi);
    };
    // (the rails go by on the side of -x and -z)
    box(LandTextures::STONE, -1.25f, bed, -1.25f, 8.75f, 0.0f, 8.75f);
    box(LandTextures::MOSSY, 2.5f, bed, 2.5f, 10.0f, 1.25f, 7.5f);
    box(LandTextures::STONE, 5.0f, bed, 5.0f, 11.25f, 2.5f, 10.0f);
    box(LandTextures::SPRUCE_PLANKS, -3.75f, top - 0.6f, -3.75f, 3.75f, top, 3.75f);
    for (int i = 0; i < 4; ++i)
    {
        const float px = i % 2 == 1 ? 2.5f : -3.75f, pz = i >= 2 ? 2.5f : -3.75f;
        box(LandTextures::DARK_OAK_SIDE, px, bed, pz, px + 1.25f, top - 0.6f, pz + 1.25f);
    }
    for (int i = 0; i < 2; ++i)
        box(LandTextures::DARK_OAK_SIDE, i ? 3.0f : -1.0f, top, i ? -1.0f : 3.0f,
            i ? 3.75f : -0.25f, top + 6.25f, i ? -0.25f : 3.75f);
    box(LandTextures::DARK_OAK_SIDE, 3.0f, top, 3.0f, 3.75f, top + 6.25f, 3.75f);
    box(LandTextures::SPRUCE_PLANKS, -1.75f, top + 6.25f, -1.75f, 4.5f, top + 6.85f, 4.5f);
    // a bench, and the lantern on its post
    box(LandTextures::SPRUCE_PLANKS, 0.5f, top + 1.0f, 2.0f, 2.8f, top + 1.4f, 3.4f);
    box(LandTextures::DARK_OAK_SIDE, 2.9f, top, -3.6f, 3.6f, top + 5.5f, -2.9f);
    box(LandTextures::WOOL_YELLOW, 2.4f, top + 5.5f, -4.1f, 4.1f, top + 7.5f, -2.4f);
    box(LandTextures::SPRUCE_PLANKS, 2.1f, top + 7.5f, -4.4f, 4.4f, top + 8.1f, -2.1f);

    // the bridge: posts in twos, broken off at one height and another
    constexpr float kLeft[5][3] = {{14.0f, 5.0f, 3.0f},
                                   {30.0f, 2.5f, 0.8f},
                                   {47.0f, 1.0f, 2.0f},
                                   {64.0f, 1.8f, 3.2f},
                                   {80.0f, 3.6f, 5.0f}};
    for (const float (&post)[3] : kLeft)
        for (int side = 0; side < 2; ++side)
        {
            float px = 0.0f, pz = 0.0f;
            Archipelago::onTheWay(post[0], side ? 2.6f : -2.6f, px, pz);
            const float lo[3] = {px - x0 - 0.6f, Archipelago::seaBed(px, pz), pz - z0 - 0.6f};
            const float hi[3] = {px - x0 + 0.6f, post[1 + side], pz - z0 + 0.6f};
            addBox(batches[static_cast<size_t>(LandTextures::DARK_OAK_SIDE)], lo, hi);
        }
}

// The terraces of sand going down from an island's shore to the deep sea bed:
// a strip of level sand at a time, and the steps between them.
void addBed(int isle, std::vector<Vertex> &sand)
{
    const int half = static_cast<int>(kBedReach / kBedStep);
    const int across = 2 * half;
    const float left = Isles::kMiddleX - kBedReach, top = Isles::kMiddleZ - kBedReach;
    std::vector<float> height(static_cast<size_t>(across) * static_cast<size_t>(across));
    const auto at = [&](int x, int z) -> float & {
        return height[static_cast<size_t>(x) * static_cast<size_t>(across) +
                      static_cast<size_t>(z)];
    };
    for (int x = 0; x < across; ++x)
        for (int z = 0; z < across; ++z)
        {
            const float wx = left + (static_cast<float>(x) + 0.5f) * kBedStep;
            const float wz = top + (static_cast<float>(z) + 0.5f) * kBedStep;
            const float bed = Isles::bed(isle, wx, wz);
            at(x, z) = bed < 0.0f ? bed : -kBlock * 2.0f; // (under the island: its own depth)
        }
    for (int z = 0; z < across; ++z)
        for (int x = 0; x < across;)
        {
            const float y = at(x, z);
            int end = x + 1;
            while (end < across && at(end, z) == y)
                ++end;
            const float corner[3] = {left + static_cast<float>(x) * kBedStep, y,
                                     top + static_cast<float>(z) * kBedStep};
            const float size[3] = {static_cast<float>(end - x) * kBedStep, 0.0f, kBedStep};
            const float repeat[2] = {size[0] / kBlock, kBedStep / kBlock};
            addFace(sand, kFaces[2], corner, size, repeat);
            x = end;
        }
    for (int x = 0; x < across; ++x)
        for (int z = 0; z < across; ++z)
            for (int f : {0, 1, 4, 5})
            {
                const int nx = x + kFaces[f].normal[0], nz = z + kFaces[f].normal[2];
                if (nx < 0 || nz < 0 || nx >= across || nz >= across || at(nx, nz) >= at(x, z))
                    continue;
                const float corner[3] = {left + static_cast<float>(x) * kBedStep, at(nx, nz),
                                         top + static_cast<float>(z) * kBedStep};
                const float size[3] = {kBedStep, at(x, z) - at(nx, nz), kBedStep};
                const float repeat[2] = {kBedStep / kBlock, size[1] / kBlock};
                addFace(sand, kFaces[f], corner, size, repeat);
            }
}

// ... and what stands in the sea on the way to the lighthouse island.
BlockMesh::PackedChunk bedMesh(int isle)
{
    Batches batches(LandTextures::TEXTURE_COUNT);
    if (isle != Archipelago::HOME)
        addBed(isle, batches[LandTextures::SAND]);
    if (isle == Archipelago::STORM)
    {
        addSeaLamps(batches);
        addHalt(batches);
    }
    std::vector<unsigned int> numbers(LandTextures::TEXTURE_COUNT);
    for (size_t t = 0; t < numbers.size(); ++t)
        numbers[t] = static_cast<unsigned int>(t);
    BlockMesh::PackedChunk chunk;
    chunk.solid = BlockMesh::pack(batches, numbers, landMaterials());
    BlockMesh::bounds(chunk.solid.memory, 0.0f, chunk.lo, chunk.hi);
    return chunk;
}

bool nothing(const BlockMesh::PackedChunk &chunk)
{
    return chunk.solid.memory.empty() && chunk.plant.memory.empty() && chunk.water.memory.empty() &&
           chunk.glass.memory.empty();
}

// What people built: track goes round it, not through it.
bool isBuilding(int block)
{
    switch (block)
    {
    case PLANKS:
    case ROOF:
    case WINDOW:
    case DOOR:
    case SPRUCE_PLANKS:
    case STONE_BRICKS:
    case MOSSY_BRICKS:
    case DARK_OAK_LOG:
    case GOLD_BLOCK:
    case IRON_BLOCK:
    case DIAMOND_BLOCK:
        return true;
    default:
        return false;
    }
}
} // namespace

float Archipelago::middleX(int isle)
{
    return Isles::originX(isle);
}

float Archipelago::middleZ(int isle)
{
    return Isles::originZ(isle);
}

void Archipelago::place(int which, float ground[3], float mark[3])
{
    const Isles::Site &at = Isles::site(which);
    const float x = Isles::siteX(which), z = Isles::siteZ(which);
    ground[0] = mark[0] = middleX(at.isle) + x;
    ground[2] = mark[2] = middleZ(at.isle) + z;
    ground[1] = at.flat > 0.0f || at.beacon ? at.level : fmaxf(0.0f, Isles::ground(at.isle, x, z));
    mark[1] = (at.flat > 0.0f || at.beacon ? at.level : 0.0f) + at.top;
}

void Archipelago::seaLamp(int which, float at[3])
{
    // how far along the straight way from the first rails' end to the old
    // station, and how far to its side
    constexpr float kPlaces[kSeaLamps][2] = {{130.0f, 28.0f},  {265.0f, -44.0f}, {400.0f, 66.0f},
                                             {530.0f, -70.0f}, {660.0f, 38.0f},  {790.0f, -62.0f},
                                             {905.0f, 44.0f}};
    const float along = kPlaces[which][0], side = kPlaces[which][1];
    onTheWay(along, side, at[0], at[2]);
    at[1] = 14.0f;
}

void Archipelago::onTheWay(float along, float side, float &x, float &z)
{
    x = -147.0f - 0.749f * along + 0.6625f * side;
    z = 274.0f + 0.6625f * along + 0.749f * side;
}

void Archipelago::halt(float at[3])
{
    onTheWay(355.0f, 52.6f, at[0], at[2]);
    at[1] = 6.25f;
}

float Archipelago::inland(float x, float z)
{
    float best = WorldShape::inland(x, z);
    for (int which = HOME + 1; which < ISLES; ++which)
    {
        const float lx = x - middleX(which), lz = z - middleZ(which);
        // (it is never more than this: most of them need not be asked)
        const float most = 392.0f - fmaxf(fabsf(lx - Isles::kMiddleX), fabsf(lz - Isles::kMiddleZ));
        if (most > best)
            best = fmaxf(best, Isles::inland(which, lx, lz));
    }
    return best;
}

int Archipelago::isleAt(float x, float z)
{
    for (int which = 0; which < ISLES; ++which)
    {
        const float lx = x - middleX(which), lz = z - middleZ(which);
        if (Grid::insideColumn(blockOf(lx), blockOf(lz)) && Isles::inland(which, lx, lz) > 0.0f)
            return which;
    }
    return -1;
}

SeaPlan::CoastArea Archipelago::coastArea()
{
    SeaPlan::CoastArea area;
    area.x = -940.0f;
    area.z = 990.0f;
    area.span = 3280.0f;
    area.size = 656; // (5 units a texel, as the one island's)
    area.inland = inland;
    return area;
}

float Archipelago::seaBed(float x, float z)
{
    float best = OceanWorld::seaFloor(x, z);
    for (int which = HOME + 1; which < ISLES; ++which)
    {
        const float lx = x - middleX(which), lz = z - middleZ(which);
        if (fmaxf(fabsf(lx - Isles::kMiddleX), fabsf(lz - Isles::kMiddleZ)) < kBedReach)
            best = fmaxf(best, Isles::bed(which, lx, lz));
    }
    return best;
}

Archipelago::Archipelago()
{
    for (int which = 0; which < ISLES; ++which)
        m_isles[which] = std::make_unique<LandWorld>(static_cast<LandWorld::Isle>(which));
    for (Size(&levels)[kLevels] : m_size)
        for (int level = 0; level < kLevels; ++level)
        {
            const int wide = kChunk << level;
            levels[level].x = (kSizeX + wide - 1) / wide;
            levels[level].z = (kSizeZ + wide - 1) / wide;
            levels[level].first = m_pieceCount;
            m_pieceCount += levels[level].x * levels[level].z;
        }
    m_pieceCount += ISLES; // the sea bed
    m_versions = std::vector<std::atomic<uint32_t>>(static_cast<size_t>(m_pieceCount));
    m_empty.assign(static_cast<size_t>(m_pieceCount), 0);
}

Archipelago::~Archipelago()
{
    {
        std::lock_guard<std::mutex> hold(m_lock);
        m_quit = true;
    }
    m_wake.notify_all();
    if (m_worker.joinable())
        m_worker.join();
}

int Archipelago::numberOf(const Piece &piece) const
{
    const Size &size = m_size[piece.isle][piece.level];
    return size.first + piece.cx * size.z + piece.cz;
}

void Archipelago::setTexturePack(const std::shared_ptr<const TexturePack::Pack> &pack)
{
    for (const std::unique_ptr<LandWorld> &isle : m_isles)
        isle->setTexturePack(pack);
}

//************************************************************************
//
// * Getting ready
//========================================================================
void Archipelago::begin()
{
    for (const std::unique_ptr<LandWorld> &isle : m_isles)
        isle->beginGrid();
}

bool Archipelago::prepare(const std::atomic<bool> &cancel)
{
    begin();
    for (const std::unique_ptr<LandWorld> &isle : m_isles)
        while (!isle->gridReady())
        {
            if (cancel)
                return false;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    m_prepared = 1;
    std::vector<std::thread> threads;
    for (int which = 0; which < ISLES; ++which)
        for (int level = 1; level < kLevels; ++level)
            threads.emplace_back([this, which, level] {
                m_coarse[which][level - 1].build(m_isles[which]->grid(), 1 << level);
            });
    for (std::thread &thread : threads)
        thread.join();
    if (cancel)
        return false;
    m_prepared = 2;
    m_worker = std::thread(&Archipelago::work, this);
    m_ready = true;
    return true;
}

float Archipelago::progress() const
{
    // (LandWorld::progress() gives 0.7 for a grid that is there)
    float grids = 0.0f;
    for (const std::unique_ptr<LandWorld> &isle : m_isles)
        grids += fminf(1.0f, isle->progress(false) / 0.7f);
    return 0.9f * grids / static_cast<float>(ISLES) + 0.05f * static_cast<float>(m_prepared.load());
}

bool Archipelago::loadingSave() const
{
    return m_isles[HOME]->loadingSave(false);
}

std::vector<Archipelago::Mesh> Archipelago::coarseMeshes() const
{
    std::vector<Mesh> meshes;
    for (int which = 0; which < ISLES; ++which)
        for (int level = 1; level < kLevels; ++level)
            for (int cx = 0; cx < m_size[which][level].x; ++cx)
                for (int cz = 0; cz < m_size[which][level].z; ++cz)
                {
                    Mesh mesh;
                    mesh.number = numberOf({which, level, cx, cz});
                    if (!m_coarse[which][level - 1].mesh(cx, cz, mesh.chunk))
                        continue;
                    move(mesh.chunk, middleX(which), middleZ(which));
                    meshes.push_back(std::move(mesh));
                }
    for (int which = HOME + 1; which < ISLES; ++which)
    {
        Mesh bed;
        bed.number = bedNumber(which);
        bed.chunk = bedMesh(which);
        move(bed.chunk, middleX(which), middleZ(which));
        meshes.push_back(std::move(bed));
    }
    return meshes;
}

std::vector<Archipelago::Mesh> Archipelago::meshesRound(const float eye[3])
{
    std::vector<Mesh> meshes;
    for (int which = 0; which < ISLES; ++which)
        for (int cx = 0; cx < m_size[which][0].x; ++cx)
            for (int cz = 0; cz < m_size[which][0].z; ++cz)
            {
                // (whole pieces of the next level at a time, as choose())
                const Piece fine{which, 1, cx / 2, cz / 2};
                if (distanceTo(eye, fine) > kFullReach && !landmark(fine))
                    continue;
                Mesh mesh = make({which, 0, cx, cz});
                m_empty[static_cast<size_t>(mesh.number)] = nothing(mesh.chunk) ? 1 : 0;
                if (!m_empty[static_cast<size_t>(mesh.number)])
                    meshes.push_back(std::move(mesh));
            }
    return meshes;
}

//************************************************************************
//
// * The thread
//========================================================================
// How far over the ground from the eye to the piece's square.
float Archipelago::distanceTo(const float eye[3], const Piece &piece)
{
    const float size = kPieceSize * static_cast<float>(1 << piece.level);
    const float x0 = middleX(piece.isle) + kGridLo[0] + static_cast<float>(piece.cx) * size;
    const float z0 = middleZ(piece.isle) + kGridLo[1] + static_cast<float>(piece.cz) * size;
    const float dx = eye[0] - fmaxf(x0, fminf(eye[0], x0 + size));
    const float dz = eye[2] - fmaxf(z0, fminf(eye[2], z0 + size));
    return sqrtf(dx * dx + dz * dz);
}

bool Archipelago::landmark(const Piece &piece)
{
    // (all of it: a part left to the simpler cells stands beside the rest)
    const float size = kPieceSize * static_cast<float>(1 << piece.level);
    for (int i = 0; i < Isles::SITES; ++i)
    {
        if (Isles::site(i).isle != piece.isle || !Isles::site(i).beacon)
            continue;
        const float round = i == Isles::ELDER_TREE ? 62.0f : 16.0f;
        const float x = Isles::siteX(i) - kGridLo[0] - static_cast<float>(piece.cx) * size;
        const float z = Isles::siteZ(i) - kGridLo[1] - static_cast<float>(piece.cz) * size;
        if (x > -round && x < size + round && z > -round && z < size + round)
            return true;
    }
    return false;
}

void Archipelago::ask(const float eye[3], std::vector<Piece> &wanted)
{
    std::sort(wanted.begin(), wanted.end(), [&](const Piece &a, const Piece &b) {
        return distanceTo(eye, a) > distanceTo(eye, b);
    });
    {
        std::lock_guard<std::mutex> hold(m_lock);
        const auto coming = [&](const Piece &piece) {
            const int number = numberOf(piece);
            const auto same = [&](const Mesh &mesh) { return mesh.number == number; };
            return number == m_making || std::any_of(m_made.begin(), m_made.end(), same) ||
                   std::any_of(m_leftOver.begin(), m_leftOver.end(), same);
        };
        wanted.erase(std::remove_if(wanted.begin(), wanted.end(), coming), wanted.end());
        m_queue = wanted;
        if (m_queue.empty())
            return;
    }
    m_wake.notify_one();
}

void Archipelago::work()
{
    for (;;)
    {
        Piece piece;
        {
            std::unique_lock<std::mutex> hold(m_lock);
            m_making = -1;
            m_wake.wait(hold, [&] { return m_quit || !m_queue.empty() || !m_again.empty(); });
            if (m_quit)
                return;
            std::vector<Piece> &from = m_again.empty() ? m_queue : m_again;
            piece = from.back();
            from.pop_back();
            m_making = numberOf(piece);
        }
        Mesh mesh = make(piece);
        std::lock_guard<std::mutex> hold(m_lock);
        m_made.push_back(std::move(mesh));
    }
}

Archipelago::Mesh Archipelago::make(const Piece &piece) const
{
    Mesh mesh;
    mesh.number = numberOf(piece);
    std::shared_lock<std::shared_mutex> reading(m_blocks);
    mesh.version = m_versions[static_cast<size_t>(mesh.number)];
    mesh.chunk = m_isles[piece.isle]->meshChunk(piece.cx, piece.cz);
    move(mesh.chunk, middleX(piece.isle), middleZ(piece.isle));
    return mesh;
}

void Archipelago::take(std::vector<Mesh> &meshes, size_t most)
{
    {
        std::lock_guard<std::mutex> hold(m_lock);
        for (Mesh &mesh : m_made)
            m_leftOver.push_back(std::move(mesh));
        m_made.clear();
    }
    size_t used = 0;
    while (used < m_leftOver.size() && meshes.size() < most)
    {
        Mesh &mesh = m_leftOver[used++];
        const size_t number = static_cast<size_t>(mesh.number);
        if (mesh.version != m_versions[number])
            continue; // (carved since: made again already)
        m_empty[number] = nothing(mesh.chunk) ? 1 : 0;
        meshes.push_back(std::move(mesh));
    }
    m_leftOver.erase(m_leftOver.begin(), m_leftOver.begin() + static_cast<std::ptrdiff_t>(used));
}

//************************************************************************
//
// * Asking after the blocks
//========================================================================
int Archipelago::blockAt(float x, float y, float z) const
{
    if (!m_ready)
        return AIR;
    for (int which = 0; which < ISLES; ++which)
    {
        const int bx = blockOf(x - middleX(which)), bz = blockOf(z - middleZ(which));
        const int j = blockOf(y);
        if (Grid::inside(bx, j, bz))
            return m_isles[which]->grid().get(bx, j, bz);
    }
    return AIR;
}

bool Archipelago::solidAt(float x, float y, float z) const
{
    const int b = blockAt(x, y, z);
    return b != AIR && b != WATER;
}

bool Archipelago::builtUp(float x, float y, float z) const
{
    // (what the sea has left of the old pier is only in the way of itself)
    if (StormIsle::inland(x - middleX(STORM), z - middleZ(STORM)) < 3.0f &&
        StormIsle::inland(x - middleX(STORM), z - middleZ(STORM)) > -120.0f)
        return false;
    for (int i = 0; i < kSeaLamps; ++i)
    {
        float lamp[3];
        seaLamp(i, lamp);
        if (fabsf(x - lamp[0]) < 4.5f && fabsf(z - lamp[2]) < 4.5f && y < lamp[1] + 3.0f)
            return true;
    }
    float at[3];
    halt(at);
    if (fabsf(x - at[0]) < 6.0f && fabsf(z - at[2]) < 6.0f && y < at[1] + 9.0f)
        return true;
    // the towers and the temple, whatever they are built of
    for (int i = 0; i < Isles::SITES; ++i)
    {
        const Isles::Site &tower = Isles::site(i);
        if ((!tower.beacon && i != Isles::LOST_TEMPLE) || i == Isles::LIGHTHOUSE)
            continue;
        const float dx = x - middleX(tower.isle) - Isles::siteX(i);
        const float dz = z - middleZ(tower.isle) - Isles::siteZ(i);
        const float round = i == Isles::LOST_TEMPLE ? 33.0f : 19.0f;
        if (dx * dx + dz * dz < round * round && y < tower.level + tower.top + 14.0f)
            return true;
    }
    return isBuilding(blockAt(x, y, z));
}

float Archipelago::ground(float x, float z) const
{
    if (m_ready)
        for (int which = 0; which < ISLES; ++which)
        {
            const float lx = x - middleX(which), lz = z - middleZ(which);
            const int bx = blockOf(lx), bz = blockOf(lz);
            if (!Grid::insideColumn(bx, bz) || (which == HOME && !onIsland(bx, bz)))
                continue;
            const Grid &grid = m_isles[which]->grid();
            for (int j = kMaxY; j >= kMinY; --j)
            {
                const int b = grid.get(bx, j, bz);
                // (a lake's surface, but not the sea's)
                if (b != AIR && (b != WATER || j > 0) && !isGrowth(b))
                    return static_cast<float>(j + 1) * kBlock;
            }
        }
    return seaBed(x, z);
}

//************************************************************************
//
// * Making way for new track
//========================================================================
Archipelago::Cleared Archipelago::carve(const std::vector<float> &path)
{
    Cleared cleared;
    if (!m_ready || path.size() < 3)
        return cleared;
    std::unique_lock<std::shared_mutex> writing(m_blocks);
    for (int which = 0; which < ISLES; ++which)
    {
        Grid &grid = m_isles[which]->grid();
        std::set<size_t> cells;
        struct Growth
        {
            int bx, j, bz;
            int fromX, fromZ; // where the rails cut it
        };
        std::vector<Growth> trees; // to follow
        const auto want = [&](int bx, int j, int bz, int fromX, int fromZ) {
            const int b = grid.get(bx, j, bz);
            const size_t cell = Grid::index(bx, j, bz);
            if ((b == AIR && grid.plant[cell] == NO_PLANT) || b == WATER)
                return;
            if (cells.insert(cell).second && isGrowth(b))
                trees.push_back({bx, j, bz, fromX, fromZ});
        };
        for (size_t i = 0; i + 2 < path.size(); i += 3)
        {
            const float x = path[i] - middleX(which), z = path[i + 2] - middleZ(which);
            const float y = path[i + 1];
            if (x < kGridLo[0] - kCarveRadius || x > kGridHi[0] + kCarveRadius ||
                z < kGridLo[1] - kCarveRadius || z > kGridHi[1] + kCarveRadius)
                continue;
            for (int bx = blockOf(x - kCarveRadius); bx <= blockOf(x + kCarveRadius); ++bx)
                for (int bz = blockOf(z - kCarveRadius); bz <= blockOf(z + kCarveRadius); ++bz)
                {
                    const float dx = centerOf(bx) - x, dz = centerOf(bz) - z;
                    const float out = sqrtf(dx * dx + dz * dz);
                    if (out > kCarveRadius)
                        continue;
                    // a rounded roof over the train's room
                    const float roof = kCarveAbove - 0.09f * out * out;
                    for (int j = blockOf(y - kCarveBelow + kBlock * 0.5f); centerOf(j) < y + roof;
                         ++j)
                        if (Grid::inside(bx, j, bz) && centerOf(j) > y - kCarveBelow)
                            want(bx, j, bz, bx, bz);
                }
        }
        // ... and more of it among leaves, for the camera behind the train.
        constexpr float kLeavesRadius = 9.0f, kLeavesAbove = 17.0f;
        for (size_t i = 0; i + 2 < path.size(); i += 6)
        {
            const float x = path[i] - middleX(which), z = path[i + 2] - middleZ(which);
            const float y = path[i + 1];
            for (int bx = blockOf(x - kLeavesRadius); bx <= blockOf(x + kLeavesRadius); ++bx)
                for (int bz = blockOf(z - kLeavesRadius); bz <= blockOf(z + kLeavesRadius); ++bz)
                    if (Grid::insideColumn(bx, bz) &&
                        hypotf(centerOf(bx) - x, centerOf(bz) - z) < kLeavesRadius)
                        for (int j = blockOf(y); centerOf(j) < y + kLeavesAbove; ++j)
                            if (Grid::inside(bx, j, bz) && isGrowth(grid.get(bx, j, bz)))
                                want(bx, j, bz, bx, bz);
        }
        // A tree cut anywhere goes whole, crown and all; but not the wood its
        // crown touches, nor the great one that carries a lamp.
        constexpr int kWidestTree = 8;
        const float oldX = Isles::siteX(Isles::ELDER_TREE), oldZ = Isles::siteZ(Isles::ELDER_TREE);
        const size_t kMostOfATree = 6000;
        while (!trees.empty() && cells.size() < kMostOfATree + path.size() * 40)
        {
            const Growth at = trees.back();
            trees.pop_back();
            if (abs(at.bx - at.fromX) > kWidestTree || abs(at.bz - at.fromZ) > kWidestTree ||
                (which == Isles::ELDER &&
                 hypotf(centerOf(at.bx) - oldX, centerOf(at.bz) - oldZ) < 70.0f))
                continue;
            const int bx = at.bx, j = at.j, bz = at.bz;
            for (int dx = -1; dx <= 1; ++dx)
                for (int dj = -1; dj <= 1; ++dj)
                    for (int dz = -1; dz <= 1; ++dz)
                        if (Grid::inside(bx + dx, j + dj, bz + dz) &&
                            isGrowth(grid.get(bx + dx, j + dj, bz + dz)) &&
                            dx * dx + dj * dj + dz * dz <= 1)
                            want(bx + dx, j + dj, bz + dz, at.fromX, at.fromZ);
        }
        std::vector<Cleared::Cell> &kept = cleared.cells[which];
        for (size_t cell : cells)
        {
            kept.push_back({cell, grid.block[cell], grid.plant[cell], grid.level[cell],
                            grid.sky[cell], grid.warm[cell], grid.cool[cell]});
            grid.block[cell] = AIR;
            grid.plant[cell] = NO_PLANT;
            grid.level[cell] = 0;
        }
        light(grid, kept);
        changed(which, kept);
    }
    return cleared;
}

void Archipelago::restore(const Cleared &cleared)
{
    if (!m_ready)
        return;
    std::unique_lock<std::shared_mutex> writing(m_blocks);
    for (int which = 0; which < ISLES; ++which)
    {
        Grid &grid = m_isles[which]->grid();
        for (const Cleared::Cell &cell : cleared.cells[which])
        {
            grid.block[cell.index] = cell.block;
            grid.plant[cell.index] = cell.plant;
            grid.level[cell.index] = cell.level;
            grid.sky[cell.index] = cell.sky;
            grid.warm[cell.index] = cell.warm;
            grid.cool[cell.index] = cell.cool;
        }
        changed(which, cleared.cells[which]);
    }
}

// The daylight in the cleared cells: what reaches them from the open ones
// round them, one step less for each cell further in.
void Archipelago::light(Grid &grid, const std::vector<Cleared::Cell> &cells)
{
    const size_t up = kSizeZ, along = static_cast<size_t>(kSizeY) * kSizeZ;
    for (const Cleared::Cell &cell : cells)
        grid.sky[cell.index] = 0;
    bool more = true;
    for (int pass = 0; more && pass < 16; ++pass)
    {
        more = false;
        for (const Cleared::Cell &cell : cells)
        {
            const size_t i = cell.index;
            int best = grid.sky[i];
            const auto from = [&](size_t beside, int lost) {
                if (grid.block[beside] == AIR)
                    best = (std::max)(best, static_cast<int>(grid.sky[beside]) - lost);
            };
            // (none past the grid's edge: the next number is another column)
            const size_t z = i % kSizeZ, y = i / kSizeZ % kSizeY, x = i / along;
            if (y + 1 < kSizeY)
                from(i + up, grid.sky[i + up] == 15 ? 0 : 1); // straight down it loses nothing
            if (y > 0)
                from(i - up, 1);
            if (z + 1 < kSizeZ)
                from(i + 1, 1);
            if (z > 0)
                from(i - 1, 1);
            if (x + 1 < kSizeX)
                from(i + along, 1);
            if (x > 0)
                from(i - along, 1);
            if (best > grid.sky[i])
            {
                grid.sky[i] = static_cast<unsigned char>(best);
                more = true;
            }
        }
    }
}

// The pieces with a cell among `cells`, or beside one, are made again.
void Archipelago::changed(int isle, const std::vector<Cleared::Cell> &cells)
{
    std::set<std::pair<int, int>> pieces;
    for (const Cleared::Cell &cell : cells)
    {
        const int z = static_cast<int>(cell.index % kSizeZ);
        const int x = static_cast<int>(cell.index / (static_cast<size_t>(kSizeY) * kSizeZ));
        for (int dx = -1; dx <= 1; ++dx)
            for (int dz = -1; dz <= 1; ++dz)
                if (x + dx >= 0 && x + dx < kSizeX && z + dz >= 0 && z + dz < kSizeZ)
                    pieces.insert({(x + dx) / kChunk, (z + dz) / kChunk});
    }
    if (pieces.empty())
        return;
    {
        std::lock_guard<std::mutex> hold(m_lock);
        for (const std::pair<int, int> &at : pieces)
        {
            const Piece piece{isle, 0, at.first, at.second};
            const int number = numberOf(piece);
            ++m_versions[static_cast<size_t>(number)];
            m_again.erase(
                std::remove_if(m_again.begin(), m_again.end(),
                               [&](const Piece &other) { return numberOf(other) == number; }),
                m_again.end());
            m_again.push_back(piece);
        }
    }
    m_wake.notify_one();
}

bool Archipelago::supports(const std::vector<float> &path, BlockMesh::PackedChunk &out,
                           const std::vector<float> &others)
{
    if (!m_ready || path.size() < 6)
        return false;
    // (a stretch is far shorter than the way between two islands)
    const size_t half = path.size() / 6 * 3;
    const auto away = [&](int which) {
        const float dx = path[half] - middleX(which) - (which == HOME ? 0.0f : Isles::kMiddleX);
        const float dz = path[half + 2] - middleZ(which) - (which == HOME ? 0.0f : Isles::kMiddleZ);
        return dx * dx + dz * dz;
    };
    int which = HOME;
    for (int other = HOME + 1; other < ISLES; ++other)
        which = away(other) < away(which) ? other : which;
    std::vector<float> local = path, beside = others;
    for (std::vector<float> *all : {&local, &beside})
        for (size_t i = 0; i + 2 < all->size(); i += 3)
        {
            (*all)[i] -= middleX(which);
            (*all)[i + 2] -= middleZ(which);
        }
    out = BlockMesh::PackedChunk();
    if (!m_isles[which]->supportsPacked(local, out, beside))
        return false;
    move(out, middleX(which), middleZ(which));
    return true;
}

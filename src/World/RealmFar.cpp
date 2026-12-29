/************************************************************************
     File:        RealmFar.cpp

     Comment:     See RealmFar.h.

*************************************************************************/
#include "RealmFar.h"

#include <algorithm>
#include <climits>
#include <functional>
#include <thread>

#include "LandBuild.h"
#include "LandMesh.h"
#include "LandTextures.h"
#include "PixelArt.h"
#include "RealmRails.h"
#include "WorldSave.h"

using namespace Land;

namespace Realm
{
namespace
{
int floorDiv(int a, int b)
{
    return a >= 0 ? a / b : -((-a + b - 1) / b);
}

// How many of its eight finer blocks a cell needs to be there. Ground needs
// half, so its height stays right on average. What stands on it is thin: a
// roof, a wall or the rim of a crown is seldom half of any cell, and with the
// same rule woods lose their edges and houses their eaves, all of which jump
// back when one comes near. Bamboo is thinner still. (Only in cells of 2 and
// 4 blocks: beyond, what was let in here would swell the woods.)
int wanted(int step, int filled, int standing, int bamboo)
{
    if (step > 4)
        return 4;
    if (bamboo * 2 >= filled)
        return 2;
    return standing * 2 >= filled ? 3 : 4;
}

// Not the land itself, but what grows or was built on it.
bool stands(int b)
{
    switch (b)
    {
    case ROOF:
    case PLANKS:
    case SPRUCE_PLANKS:
    case OAK_LOG:
    case BIRCH_LOG:
    case SPRUCE_LOG:
    case MANGROVE_LOG:
    case DARK_OAK_LOG:
    case STONE_BRICKS:
    case MOSSY_BRICKS:
    case WINDOW:
    case DOOR:
    case MUSHROOM_CAP:
    case MUSHROOM_STEM:
        return true;
    default:
        return isLeafBlock(b);
    }
}

// One column of cells from the finer blocks in it: `block(a, j, c)` for a and
// c 0 or 1, j a finer layer. `out` from layer `low` up, `tall` of them.
template <class Block>
void gather(int low, int tall, int step, const Block &block, unsigned char *out)
{
    // What the cell over this one is: the column is filled down, but for
    // an opening as high as a house (under an arch, a giant tree's crown).
    int count[BLOCK_COUNT] = {};
    int above = 0, open = 0;
    const int opening = (std::max)(2, 8 / step);
    for (int y = tall - 1; y >= 0; --y)
    {
        // (from the top down, so the first of several alike wins: the grass
        // and not the dirt under it)
        int seen[8], kinds = 0, filled = 0, most = 0, pane = 0;
        int standing = 0, bamboo = 0;
        for (int j = 1; j >= 0; --j)
            for (int a = 0; a < 2; ++a)
                for (int c = 0; c < 2; ++c)
                {
                    const int b = block(a, 2 * (low + y) + j, c);
                    if (b == AIR)
                        continue;
                    ++filled;
                    standing += stands(b) ? 1 : 0;
                    bamboo += b == LEAVES_BAMBOO ? 1 : 0;
                    // (a pane's picture has holes: a wall of them seen from
                    // afar is the wall round them)
                    if (b == WINDOW || b == DOOR)
                    {
                        pane = b;
                        continue;
                    }
                    if (count[b] == 0)
                        seen[kinds++] = b;
                    // (what the eye meets is on top: a roof is one block thick
                    // over its planks, the grass over its dirt)
                    count[b] += block(a, 2 * (low + y) + j + 1, c) == AIR ? 7 : 1 + 2 * j;
                    if (most == 0 || count[b] > count[most])
                        most = b;
                }
        for (int k = 0; k < kinds; ++k)
            count[seen[k]] = 0;
        int cell = 0;
        if (filled > 0 && filled >= wanted(step, filled, standing, bamboo))
        {
            cell = most != 0 ? most : (pane != 0 ? ICE : above);
            open = 0;
        }
        else if (above != 0) // under a crown: more of what is there
        {
            cell = most != 0 ? most : above;
            if (++open == opening)
            {
                // (it goes on: what was filled of it is let go of)
                for (int k = 1; k < opening; ++k)
                    out[y + k] = 0;
                cell = 0;
                open = 0;
            }
        }
        out[y] = static_cast<unsigned char>(cell);
        above = cell;
    }
}

// A chunk's block as the far land has it, with two things kept as plants that
// are too large to leave out: the steps and slabs roofs are tiled with (houses
// had the colour of the boards under them), and the canes of bamboo (a grove
// was leaves afloat).
int farBlock(const Chunk &chunk, int x, int j, int z)
{
    const int b = chunk.get(x, j, z);
    if (b != AIR || j >= chunk.low + chunk.tall)
        return b;
    const size_t cell = chunk.cell(x, j, z);
    const int plant = chunk.plant[cell];
    if (plant == STAIRS || plant == SLAB)
        return kShapeBlocks[(chunk.level[cell] >> 4) & 7];
    return plant == BAMBOO || plant == BAMBOO_TOP ? static_cast<int>(LEAVES_BAMBOO) : b;
}

std::string saveKey()
{
    return std::string("realm-ages-5 " __DATE__ " " __TIME__ " | ") + landStamp() + " | " +
           sitesStamp() + " | " + buildStamp() + " | " + RealmRails::buildStamp() + " | " +
           buildStamps() + " | " + PixelArt::buildStamp();
}

template <class Work> void inParallel(int count, const std::atomic<bool> &cancel, const Work &work)
{
    std::atomic<int> next{0};
    const auto run = [&] {
        for (int i = next++; i < count && !cancel; i = next++)
            work(i);
    };
    std::vector<std::thread> threads;
    const unsigned int cores = (std::min)(16u, (std::max)(1u, std::thread::hardware_concurrency()));
    for (unsigned int i = 1; i < cores; ++i)
        threads.emplace_back(run);
    run();
    for (std::thread &thread : threads)
        thread.join();
}
} // namespace

bool FarLand::prepare(const Land3D &land, const std::atomic<bool> &cancel)
{
    const std::string key = saveKey();
    m_loading = true;
    const bool saved = load(key);
    m_loading = false;
    if (!saved)
    {
        for (int level = 1; level < kLevels; ++level)
        {
            const int side = across(level);
            m_pieces[level].assign(static_cast<size_t>(side) * static_cast<size_t>(side), Piece());
            inParallel(side * side, cancel, [&](int i) {
                if (level == 1)
                {
                    fromChunks(land, i / side, i % side);
                    ++m_done;
                }
                else
                    fromBelow(level, i / side, i % side);
                m_pieces[level][static_cast<size_t>(i)].index();
            });
            if (cancel)
                return false;
        }
        save(key);
    }
    m_done = 1600;
    return !cancel;
}

void FarLand::Piece::add(int x, int z, uint32_t bit, const std::vector<unsigned char> &column)
{
    const auto first = cells.begin() + (x * kCells + z) * tall;
    if (std::equal(column.begin(), column.end(), first))
        return;
    alternate.push_back(static_cast<unsigned char>(x));
    alternate.push_back(static_cast<unsigned char>(z));
    alternate.push_back(static_cast<unsigned char>(bit));
    alternate.insert(alternate.end(), column.begin(), column.end());
}

bool FarLand::Piece::index()
{
    if (alternate.empty())
        return true;
    offsets.assign(kCells * kCells, 0);
    const size_t stride = static_cast<size_t>(tall) + 3;
    if (alternate.size() % stride)
        return false;
    for (size_t i = 0; i < alternate.size(); i += stride)
    {
        const int x = alternate[i], z = alternate[i + 1];
        if (x >= kCells || z >= kCells)
            return false;
        offsets[static_cast<size_t>(x * kCells + z)] = static_cast<uint32_t>(i + 2);
    }
    return true;
}

uint32_t FarLand::Piece::mask(int x, int z) const
{
    if (offsets.empty())
        return 0;
    const auto offset = offsets[static_cast<size_t>(x * kCells + z)];
    return offset ? alternate[offset] : 0;
}

uint32_t FarLand::bridgeMask(int level, int cx, int cz) const
{
    const Piece &own = piece(level, cx, cz);
    uint32_t mask = 0;
    for (size_t i = 2; i < own.alternate.size(); i += static_cast<size_t>(own.tall) + 3)
        mask |= own.alternate[i];
    // A face at a seam depends on one column in the next piece.
    for (int i = 0; i < kCells; ++i)
    {
        if (cx > 0)
            mask |= piece(level, cx - 1, cz).mask(kCells - 1, i);
        if (cz > 0)
            mask |= piece(level, cx, cz - 1).mask(i, kCells - 1);
        if (cx + 1 < across(level))
            mask |= piece(level, cx + 1, cz).mask(0, i);
        if (cz + 1 < across(level))
            mask |= piece(level, cx, cz + 1).mask(i, 0);
    }
    return mask;
}

void FarLand::fromChunks(const Land3D &land, int cx, int cz)
{
    std::shared_ptr<const Chunk> chunks[2][2], broken[2][2];
    int low = INT_MAX, high = INT_MIN;
    for (int a = 0; a < 2; ++a)
        for (int c = 0; c < 2; ++c)
        {
            chunks[a][c] = land.passing(kFirstChunk + 2 * cx + a, kFirstChunk + 2 * cz + c);
            const auto &chunk = *chunks[a][c];
            if (Land3D::bridgeMask(chunk.cx, chunk.cz))
                broken[a][c] = land.passing(chunk.cx, chunk.cz, Land3D::kWeathered);
            // (as high as either age is: a wood may have grown over a ruin)
            for (const auto &age : {chunks[a][c], broken[a][c]})
                if (age)
                {
                    low = (std::min)(low, age->low);
                    high = (std::max)(high, age->low + age->tall - 1);
                }
        }
    Piece &to = m_pieces[1][static_cast<size_t>(cx * across(1) + cz)];
    to.low = floorDiv(low, 2);
    to.tall = floorDiv(high, 2) - to.low + 1;
    to.cells.resize(static_cast<size_t>(kCells) * kCells * static_cast<size_t>(to.tall));
    std::vector<unsigned char> column(static_cast<size_t>(to.tall));
    for (int x = 0; x < kCells; ++x)
        for (int z = 0; z < kCells; ++z)
        {
            const Chunk &from = *chunks[x / 16][z / 16];
            gather(
                to.low, to.tall, 2,
                [&](int a, int j, int c) {
                    return farBlock(from, 2 * (x % 16) + a, j, 2 * (z % 16) + c);
                },
                &to.cells[static_cast<size_t>(x * kCells + z) * static_cast<size_t>(to.tall)]);
            if (const auto &other = broken[x / 16][z / 16])
            {
                gather(
                    to.low, to.tall, 2,
                    [&](int a, int j, int c) {
                        return farBlock(*other, 2 * (x % 16) + a, j, 2 * (z % 16) + c);
                    },
                    column.data());
                to.add(x, z, Land3D::bridgeMask(from.cx, from.cz), column);
            }
        }
}

void FarLand::fromBelow(int level, int cx, int cz)
{
    int low = INT_MAX, high = INT_MIN;
    for (int k = 0; k < 4; ++k)
    {
        const Piece &from = piece(level - 1, 2 * cx + k / 2, 2 * cz + k % 2);
        low = (std::min)(low, from.low);
        high = (std::max)(high, from.low + from.tall - 1);
    }
    Piece &to = m_pieces[level][static_cast<size_t>(cx * across(level) + cz)];
    to.low = floorDiv(low, 2);
    to.tall = floorDiv(high, 2) - to.low + 1;
    to.cells.resize(static_cast<size_t>(kCells) * kCells * static_cast<size_t>(to.tall));
    std::vector<unsigned char> column(static_cast<size_t>(to.tall));
    for (int x = 0; x < kCells; ++x)
        for (int z = 0; z < kCells; ++z)
        {
            gather(
                to.low, to.tall, 1 << level,
                [&](int a, int j, int c) {
                    return at(level - 1, 2 * (cx * kCells + x) + a, j, 2 * (cz * kCells + z) + c);
                },
                &to.cells[static_cast<size_t>(x * kCells + z) * static_cast<size_t>(to.tall)]);
            const Piece &from = piece(level - 1, 2 * cx + x / 16, 2 * cz + z / 16);
            if (from.offsets.empty())
                continue;
            uint32_t mask = 0;
            for (int a = 0; a < 2; ++a)
                for (int c = 0; c < 2; ++c)
                    mask |= from.mask(2 * (x % 16) + a, 2 * (z % 16) + c);
            if (!mask)
                continue;
            gather(
                to.low, to.tall, 1 << level,
                [&](int a, int j, int c) {
                    return at(level - 1, 2 * (cx * kCells + x) + a, j, 2 * (cz * kCells + z) + c,
                              mask);
                },
                column.data());
            to.add(x, z, mask, column);
        }
}

int FarLand::at(int level, int x, int y, int z, uint32_t broken) const
{
    const int side = across(level) * kCells;
    if (x < 0 || z < 0 || x >= side || z >= side)
        return STONE; // (no faces at the edge of the map)
    const Piece &in = piece(level, x / kCells, z / kCells);
    if (y < in.low)
        return STONE;
    if (y >= in.low + in.tall)
        return 0;
    if (broken && (in.mask(x % kCells, z % kCells) & broken))
    {
        const auto offset = in.offsets[static_cast<size_t>(x % kCells * kCells + z % kCells)];
        return in.alternate[offset + 1 + static_cast<size_t>(y - in.low)];
    }
    return in.cells[static_cast<size_t>(x % kCells * kCells + z % kCells) *
                        static_cast<size_t>(in.tall) +
                    static_cast<size_t>(y - in.low)];
}

float FarLand::top(float x, float z) const
{
    const float size = 2.0f * kBlock, corner = static_cast<float>(kFirstChunk) * kChunkSize;
    const int cx = static_cast<int>(floorf((x - corner) / size));
    const int cz = static_cast<int>(floorf((z - corner) / size));
    const int side = across(1) * kCells;
    if (cx < 0 || cz < 0 || cx >= side || cz >= side || m_pieces[1].empty())
        return -220.0f;
    const Piece &in = piece(1, cx / kCells, cz / kCells);
    int y = in.low + in.tall - 1;
    const uint32_t mask = m_broken;
    while (y > in.low && at(1, cx, y, cz, mask) == 0)
        --y;
    return static_cast<float>(y + 1) * size;
}

size_t FarLand::bytes() const
{
    size_t sum = 0;
    for (const std::vector<Piece> &level : m_pieces)
        for (const Piece &each : level)
            sum +=
                each.cells.size() + each.alternate.size() + each.offsets.size() * sizeof(uint32_t);
    return sum;
}

BlockMesh::PackedChunk FarLand::mesh(int level, int cx, int cz) const
{
    thread_local Batches batches(LandTextures::TEXTURE_COUNT);
    for (std::vector<Vertex> &v : batches)
        v.clear();
    const float size = kBlock * static_cast<float>(1 << level);
    const float corner = static_cast<float>(kFirstChunk) * kChunkSize;
    const Piece &own = piece(level, cx, cz);
    const int x0 = cx * kCells, z0 = cz * kCells, pieces = across(level);
    // (down to where the ground beside it is)
    int from = own.low;
    for (const auto &way : {std::pair<int, int>(1, 0), {-1, 0}, {0, 1}, {0, -1}})
    {
        const int nx = cx + way.first, nz = cz + way.second;
        if (nx >= 0 && nz >= 0 && nx < pieces && nz < pieces)
            from = (std::min)(from, piece(level, nx, nz).low);
    }
    int least = INT_MAX, most = INT_MIN;
    // What of a cell's face there is to see: its block, 0 for nothing.
    const uint32_t mask = m_broken;
    const auto seen = [&](const Face &f, int x, int y, int z) {
        const int b = at(level, x, y, z, mask);
        if (b == 0)
            return 0;
        const int nx = x + f.normal[0], nz = z + f.normal[2];
        if (at(level, nx, y + f.normal[1], nz, mask) == 0)
            return b;
        // (two cells down where the piece beside it begins)
        const bool border = nx < x0 || nz < z0 || nx >= x0 + kCells || nz >= z0 + kCells;
        return border && at(level, nx, y + 2, nz, mask) == 0 ? b : 0;
    };
    // Faces alike side by side in one, along the way their picture repeats.
    for (const Face &f : kFaces)
    {
        const bool alongX = f.normal[0] == 0;
        for (int across = 0; across < kCells; ++across)
            for (int y = from; y < own.low + own.tall; ++y)
                for (int i = 0; i < kCells;)
                {
                    const auto cell = [&](int k) {
                        return alongX ? seen(f, x0 + k, y, z0 + across)
                                      : seen(f, x0 + across, y, z0 + k);
                    };
                    const int b = cell(i);
                    int n = 1;
                    while (b != 0 && i + n < kCells && cell(i + n) == b)
                        ++n;
                    const int x = x0 + (alongX ? i : across), z = z0 + (alongX ? across : i);
                    i += n;
                    if (b == 0)
                        continue;
                    least = (std::min)(least, y);
                    most = (std::max)(most, y);
                    const float shade =
                        static_cast<float>(PixelArt::hash(x * 7 + y, z, 401u) % 100u);
                    const int side = f.normal[1] > 0 ? 0 : (f.normal[1] < 0 ? 1 : 2);
                    std::vector<Vertex> &to = batches[static_cast<size_t>(textureOf(b, side))];
                    for (int c = 0; c < 4; ++c)
                    {
                        Vertex v;
                        const int wide = alongX ? n : 1, deep = alongX ? 1 : n;
                        v.pos[0] = corner + static_cast<float>(x + f.corner[c][0] * wide) * size;
                        v.pos[1] = static_cast<float>(y + f.corner[c][1]) * size;
                        v.pos[2] = corner + static_cast<float>(z + f.corner[c][2] * deep) * size;
                        for (int k = 0; k < 3; ++k)
                        {
                            v.normal[k] = static_cast<float>(f.normal[k]);
                            v.color[k] = 0.87f + 0.001f * shade;
                        }
                        v.uv[0] = f.uv[c][0] * static_cast<float>(n);
                        v.uv[1] = f.uv[c][1];
                        v.extra[0] = blockGlow(b);
                        v.extra[1] = v.extra[2] = 0.0f;
                        // (a step's foot is a little darker, as the smooth
                        // light of the blocks has it)
                        const bool foot = f.normal[1] == 0 && f.corner[c][1] == 0;
                        v.extra[3] = foot ? 0.8f : 1.0f;
                        v.foliage = isLeafBlock(b) ? 1.0f : 0.0f;
                        to.push_back(v);
                    }
                }
    }
    BlockMesh::PackedChunk out;
    if (most < least)
        return out;
    static const std::vector<unsigned int> numbers = [] {
        std::vector<unsigned int> all(LandTextures::TEXTURE_COUNT);
        for (size_t t = 0; t < all.size(); ++t)
            all[t] = static_cast<unsigned int>(t);
        return all;
    }();
    out.solid = BlockMesh::pack(batches, numbers, landMaterials());
    const float wide = sizeOf(level);
    out.lo[0] = corner + static_cast<float>(cx) * wide;
    out.lo[1] = static_cast<float>(least) * size;
    out.lo[2] = corner + static_cast<float>(cz) * wide;
    out.hi[0] = out.lo[0] + wide;
    out.hi[1] = static_cast<float>(most + 1) * size;
    out.hi[2] = out.lo[2] + wide;
    return out;
}

bool FarLand::load(const std::string &key)
{
    WorldSave::Reader save;
    if (!save.open("realm", key))
        return false;
    for (int level = 1; level < kLevels; ++level)
    {
        const auto count = static_cast<size_t>(across(level)) * static_cast<size_t>(across(level));
        std::vector<std::int32_t> sizes(2 * count);
        if (!save.raw(sizes.data(), sizes.size() * sizeof(sizes[0])))
            return false;
        size_t sum = 0;
        for (size_t i = 0; i < count; ++i)
        {
            if (sizes[2 * i + 1] < 0 || sizes[2 * i + 1] > 1000)
                return false;
            sum += static_cast<size_t>(sizes[2 * i + 1]) * kCells * kCells;
        }
        std::vector<unsigned char> all(sum);
        if (!save.layer(all))
            return false;
        m_pieces[level].assign(count, Piece());
        size_t next = 0;
        for (size_t i = 0; i < count; ++i)
        {
            Piece &each = m_pieces[level][i];
            each.low = sizes[2 * i];
            each.tall = sizes[2 * i + 1];
            const size_t cells = static_cast<size_t>(each.tall) * kCells * kCells;
            each.cells.assign(all.begin() + static_cast<std::ptrdiff_t>(next),
                              all.begin() + static_cast<std::ptrdiff_t>(next + cells));
            next += cells;
            uint32_t bytes = 0;
            if (!save.number(bytes) || bytes > cells + 3 * kCells * kCells)
                return false;
            each.alternate.resize(bytes);
            if (!save.layer(each.alternate) || !each.index())
                return false;
        }
    }
    return save.done();
}

void FarLand::save(const std::string &key) const
{
    WorldSave::Writer save(key);
    for (int level = 1; level < kLevels; ++level)
    {
        std::vector<unsigned char> all;
        for (const Piece &each : m_pieces[level])
        {
            const std::int32_t sizes[2] = {each.low, each.tall};
            save.raw(sizes, sizeof(sizes));
            all.insert(all.end(), each.cells.begin(), each.cells.end());
        }
        save.layer(all);
        for (const Piece &each : m_pieces[level])
        {
            save.number(static_cast<uint32_t>(each.alternate.size()));
            save.layer(each.alternate);
        }
    }
    save.finish("realm");
}
} // namespace Realm

/************************************************************************
     File:        RealmLand.h

     Comment:     The map of Light the Archipelago in blocks, a chunk (32 x 32
                  columns, 80 units) at a time: any chunk can be made by
                  itself, always the same, from the shape of the land
                  (Realm.h), what people built on it (RealmSites), the old
                  railway's bridges and tunnels (RealmRails) and the trees
                  whose crowns reach into it. Only the chunks asked for lately
                  are kept, so the memory they take has nothing to do with how
                  large the map is.

                  Where the player's rails go through the ground (cut()) the
                  chunks round there are made again with that room cleared.

                  There are two of it (WorldEra): the Past with its cities and
                  grand stations, and what is left of them after centuries.
                  They differ only along the old railway and at the places
                  people built, so turning the ages (setWorldEra()) makes just
                  the chunks there again. An age is told by the same bits as
                  the broken bridges, so all that asks for a mask of those
                  (FarLand, Archipelago) shows the right one by itself.

                  Any thread may ask. No OpenGL here, nor Vulkan.

*************************************************************************/
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <vector>

#include "BlockMesh.h"
#include "LandGrid.h"
#include "Realm.h"
#include "RealmRails.h"

namespace Realm
{
constexpr int kChunkBlocks = 32;
constexpr float kChunkSize = static_cast<float>(kChunkBlocks) * WorldShape::kLandBlock; // 80 units
constexpr int kChunksAcross = 80;                                                       // -40 to 39
constexpr int kFirstChunk = -kChunksAcross / 2;

// What a site's builder changed of the ground: the cells of each column.
struct Stamp
{
    struct Cell
    {
        std::int16_t j;
        unsigned char block, plant, level;
    };
    int x0 = 0, z0 = 0, wide = 0, deep = 0;
    std::vector<std::uint32_t> first; // of each column's cells, and the end
    std::vector<Cell> cells;
    int low = 0, high = 0;
    // The highest layer one may stand on: over it is only a hall's roof, which
    // does not count as the ground (Land3D::ground()).
    int walk = 1 << 20;
    bool landmark = true; // else new track may go through it (building())
    bool open = false;    // no tree of the woods grows in it
    bool over(int bx, int bz) const
    {
        return bx >= x0 && bz >= z0 && bx < x0 + wide && bz < z0 + deep;
    }
    size_t column(int bx, int bz) const
    {
        return static_cast<size_t>(bx - x0) * static_cast<size_t>(deep) +
               static_cast<size_t>(bz - z0);
    }
};
// All of them in both ages (RealmSites.cpp); some tens of milliseconds each. For
// a thread. What the years did not change is the same stamp in both. The first
// Realm::SITES are the sites', then the stations', then the streets between.
struct Built
{
    std::vector<std::shared_ptr<const Stamp>> past, ruined;
    const std::vector<std::shared_ptr<const Stamp>> &of(WorldEra era) const
    {
        return era == WorldEra::Past ? past : ruined;
    }
};
Built buildSites(const std::atomic<bool> &cancel);
// Where the two ages may differ but along the rails: rectangles of blocks.
struct Quarter
{
    int x0, z0, x1, z1; // (up to but not including x1 and z1)
};
const std::vector<Quarter> &quarters();
// The room a site's builder needs: its half width in blocks, and how far over
// its level it builds.
struct Room
{
    int half, up;
};
Room roomOf(int site);

// The shape of every column of an extent and `margin` more round it.
struct Plot : Land::Extent
{
    Plot(const Land::Extent &extent, int margin);
    const Column &at(int bx, int bz) const
    {
        return columns_[column(bx, bz)];
    }
    int top(int bx, int bz) const // the ground's highest layer
    {
        return static_cast<int>(floorf(at(bx, bz).height / Land::kBlock));
    }
    float steep(int bx, int bz) const; // layers down to the lowest beside it
    std::vector<int> rails;            // RealmRails::samplesNear all of it
    std::vector<Column> columns_;
};
// Fills a grid with the bare ground and the water of its columns. Ruined: the
// fields nobody has worked for centuries are meadows.
void fillGround(Land::Grid &g, const Plot &plot, WorldEra era = WorldEra::Past);

struct Chunk
{
    int cx = 0, cz = 0;
    int low = 0, tall = 0; // layers low to low + tall - 1; under them all is rock
    std::vector<unsigned char> block, plant, level;
    std::vector<Ground> kind; // of each column

    static size_t column(int x, int z)
    {
        return static_cast<size_t>(x) * kChunkBlocks + static_cast<size_t>(z);
    }
    size_t cell(int x, int j, int z) const
    {
        return (static_cast<size_t>(x) * static_cast<size_t>(tall) + static_cast<size_t>(j - low)) *
                   kChunkBlocks +
               static_cast<size_t>(z);
    }
    int get(int x, int j, int z) const
    {
        return j < low ? Land::STONE : (j >= low + tall ? Land::AIR : block[cell(x, j, z)]);
    }
};

class Land3D
{
  public:
    // South-facing sails of Windmill Hill and the wheat fields (RealmSites).
    // Identify the hubs from the built blocks, including the local ground height.
    struct Mill
    {
        int x, y, z;
    };
    const std::vector<Mill> &mills() const
    {
        return m_mills;
    }
    // Mark the near faces for blocksSun.vert on their way to the card.
    void tagSails(BlockMesh::PackedChunk &chunk) const;

    // The sites, once (for a loading thread). False when cancelled.
    bool prepare(const std::atomic<bool> &cancel);

    std::shared_ptr<const Chunk> chunk(int cx, int cz) const;
    // One bit per crossing. The bypasses stay overgrown even after the last
    // repair, and with that bit goes all else that the years did (WorldEra).
    // Zero is the intact railway, and the Past.
    static constexpr uint32_t kOvergrown = 1u << RealmRails::CROSSINGS;
    static constexpr uint32_t kWeathered = 2 * kOvergrown - 1;
    static uint32_t gapBit(int gap)
    {
        return gap < 0 ? 0 : gap >= RealmRails::CROSSINGS ? kOvergrown : 1u << gap;
    }
    // The bit whose setting changes a chunk's blocks, 0: none does. Where a
    // crossing is, its own: with it the ground round it ages, and is as it was
    // when the crossing is whole. Elsewhere along the rails and where people
    // built, kOvergrown. `light`: instead, of the broken rails alone, all bits
    // whose carriers' light reaches it.
    static uint32_t bridgeMask(int cx, int cz, bool light = false);
    void setBridgeBreaks(uint32_t mask, std::vector<int> &changed);
    uint32_t bridgeBreaks() const
    {
        return m_broken;
    }
    // The age it shows: Past until told otherwise. The Past has every bridge;
    // for the Ruined world whichever were broken are, or all of them if none
    // was. `changed`: the chunks (numbers) to be made again; the others stay
    // as they are kept.
    WorldEra worldEra() const
    {
        return m_broken & kOvergrown ? WorldEra::Ruined : WorldEra::Past;
    }
    void setWorldEra(WorldEra era, std::vector<int> &changed);
    // The age of a chunk under a mask (see bridgeMask()).
    static WorldEra eraOf(int cx, int cz, uint32_t mask)
    {
        return mask & bridgeMask(cx, cz) ? WorldEra::Ruined : WorldEra::Past;
    }

    // The same for one who goes through the whole map: made, and not kept.
    std::shared_ptr<const Chunk> passing(int cx, int cz, uint32_t mask = 0) const
    {
        return make(cx, cz, mask);
    }
    // Only when it is there already.
    std::shared_ptr<const Chunk> held(int cx, int cz) const;

    int blockAt(float x, float y, float z) const;
    // The ground, a building's roof on it or a lake; the sea bed off land.
    float ground(float x, float z) const;
    // ... and what a post under `from` stands on: under a bridge, in water.
    float footing(float x, float z, float from) const;
    static int biomeAt(float x, float z); // Land::Biome; -1 at sea
    // Part of a site's own building?
    bool building(float x, float y, float z) const;

    // The room a train needs along `path` (x, y, z, about a unit apart)
    // cleared, the trees in it gone; until restore(). -1 when the ground is
    // nowhere near it. `changed`: the chunks (numbers) this changes.
    int cut(std::vector<float> path, std::vector<int> &changed);
    void restore(int cut, std::vector<int> &changed);

    // A chunk's blocks as faces, with its light and its flowers.
    BlockMesh::PackedChunk mesh(int cx, int cz) const;

    static int chunkOf(float v)
    {
        return static_cast<int>(floorf(v / kChunkSize));
    }
    static int number(int cx, int cz)
    {
        return (cx - kFirstChunk) * kChunksAcross + cz - kFirstChunk;
    }
    static bool onMap(int cx, int cz)
    {
        return cx >= kFirstChunk && cz >= kFirstChunk && cx < kFirstChunk + kChunksAcross &&
               cz < kFirstChunk + kChunksAcross;
    }

  private:
    struct Cut
    {
        std::vector<float> path;
        float lo[2], hi[2];
    };
    // The bits that change a chunk: `blocks` what is in it, `light` the glow of
    // the railway's lamps on it, `mesh` anything that is drawn of it.
    struct Coverage
    {
        uint32_t blocks = 0, light = 0, mesh = 0;
    };
    static const Coverage &coverageOf(int number);
    std::shared_ptr<const Chunk> make(int cx, int cz, uint32_t mask) const;
    // What people built there, in the age it shows.
    const std::vector<std::shared_ptr<const Stamp>> &stampsAt(int bx, int bz) const;
    void touched(const Cut &cut, std::vector<int> &changed) const;

    Built m_built;
    std::vector<Mill> m_mills;
    // Adjacent mesh workers need many of the same nine chunks. Serialize
    // misses of the same chunk without blocking collision lookups in held().
    mutable std::array<std::mutex, 64> m_buildLocks;
    mutable std::mutex m_lock; // what follows
    struct Kept
    {
        std::shared_ptr<const Chunk> chunk;
        std::uint64_t used = 0;
    };
    mutable std::map<int, Kept> m_kept;
    mutable std::uint64_t m_clock = 0;
    std::map<int, std::shared_ptr<const Cut>> m_cuts;
    int m_nextCut = 0;
    std::atomic<uint32_t> m_broken{0};
    int m_version = 0; // of m_cuts
};

// How high the platforms beside rails `y` high are.
float platformOver(float y);

const char *landStamp();
const char *sitesStamp();
} // namespace Realm

/************************************************************************
     File:        RealmFar.h

     Comment:     The map of Light the Archipelago made simpler, for seeing
                  it from far away: its blocks gathered into cells of 2, 4, 8
                  and 16 blocks on a side (levels 1 to 4), a cell there when at
                  least half of it is ground, trees or buildings, and
                  everything under it filled (no caves, but great openings
                  stay). Drawn at twice the distance, a cell twice as large
                  looks as large as a block, for a quarter of the faces.

                  A piece is 32 x 32 cells at every level, so 80 units wide at
                  level 0 (a Realm::Chunk) and 1,280 at level 4. All levels of
                  the whole map are kept in memory (some tens of MB); they are
                  worked out once and saved with the worlds (WorldSave.h).
                  No OpenGL here, nor Vulkan.

*************************************************************************/
#pragma once

#include <atomic>
#include <string>
#include <vector>

#include "BlockMesh.h"
#include "RealmLand.h"

namespace Realm
{
class FarLand
{
  public:
    static constexpr int kLevels = 5; // with the blocks themselves, level 0

    // How many pieces of a level lie side by side.
    static constexpr int across(int level)
    {
        return kChunksAcross >> level;
    }
    static constexpr float sizeOf(int level) // of a piece, in units
    {
        return kChunkSize * static_cast<float>(1 << level);
    }

    // From its save, or from every chunk of the land and then saved. For a
    // loading thread, which others help. False when cancelled.
    bool prepare(const Land3D &land, const std::atomic<bool> &cancel);
    float progress() const
    {
        return static_cast<float>(m_done.load()) / 1600.0f;
    }
    bool loadingSave() const
    {
        return m_loading;
    }

    // The faces of the piece (cx, cz) of a level, counted from 0 at the map's
    // corner. Those at its border reach a little under the land beside it,
    // which may be shown at another level, whose steps are others.
    BlockMesh::PackedChunk mesh(int level, int cx, int cz) const;
    // The highest there, at the finest of them: for a sight line.
    float top(float x, float z) const;
    size_t bytes() const;
    void setBridgeBreaks(uint32_t mask)
    {
        m_broken = mask;
    }
    uint32_t bridgeMask(int level, int cx, int cz) const;

  private:
    struct Piece
    {
        int low = 0, tall = 0; // layers of cells; under them all is filled
        std::vector<unsigned char> cells;
        // Only columns that actually differ after gathering. Each record
        // is x, z, gap bit and tall bytes. Offsets are rebuilt on load.
        std::vector<unsigned char> alternate;
        std::vector<uint32_t> offsets;
        void add(int x, int z, uint32_t mask, const std::vector<unsigned char> &column);
        bool index();
        uint32_t mask(int x, int z) const;
    };
    static constexpr int kCells = 32;
    const Piece &piece(int level, int cx, int cz) const
    {
        return m_pieces[level][static_cast<size_t>(cx * across(level) + cz)];
    }
    // The cell of a level at (x, y, z), x and z counted from the map's corner;
    // a block, 0 for none.
    int at(int level, int x, int y, int z, uint32_t broken = 0) const;
    std::atomic<uint32_t> m_broken{0};
    void fromChunks(const Land3D &land, int cx, int cz);
    void fromBelow(int level, int cx, int cz);
    bool load(const std::string &key);
    void save(const std::string &key) const;

    std::vector<Piece> m_pieces[kLevels]; // (none at level 0)
    std::atomic<int> m_done{0};
    std::atomic<bool> m_loading{false};
};
} // namespace Realm

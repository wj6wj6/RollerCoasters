/************************************************************************
     File:        Archipelago.h

     Comment:     The map of Light the Archipelago: the Grand Tour's island
                  and, round the sea to the west and the south of it, the
                  other large ones (Isles.h), each a LandWorld of its own in
                  its own coordinates, put in its place here.
                  Everything a caller gives or gets is in the coordinates of
                  the whole sea.

                  What is drawn of them is cut into pieces of three kinds:
                  the blocks themselves, a chunk (40 units) at a time, only
                  near the camera; and the same land made simpler (Coarse),
                  cells of 2 and of 4 blocks, always there for what is
                  further away. choose() says which pieces to show from a
                  place, and has the ones it misses made on a thread;
                  take() hands over what that thread has finished. The
                  renderer keeps them on the card (VulkanTerrain's stream).

                  New track may go through a hill: carve() clears its way,
                  restore() puts the hill back. No OpenGL here, nor Vulkan.

*************************************************************************/
#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <thread>
#include <vector>

#include "Isles.h"
#include "LandCoarse.h"
#include "LandWorld.h"
#include "SeaPlan.h"

class Archipelago
{
  public:
    enum Isle
    {
        HOME = Isles::HOME,
        STORM = Isles::STORM,
        ISLES = Isles::COUNT
    };
    // Where 0, 0 of an island's own coordinates lies (whole blocks from the
    // first's).
    static float middleX(int isle);
    static float middleZ(int isle);
    // A named place (Isles::SiteName) in the whole sea's coordinates: its
    // middle on the ground, and its mark (a tower's lamp) over it.
    static void place(int which, float ground[3], float mark[3]);
    // The dead lamps on their rocks in the sea between the first islands, now
    // this and now that side of the straight way: the middle of a lantern.
    static constexpr int kSeaLamps = 7;
    static void seaLamp(int which, float at[3]);
    // The old halt on its rock beside the old line: the middle of its boards.
    static void halt(float at[3]);
    // Along the straight way from the first rails' end to the old station,
    // and to its side (positive: left), in x and z.
    static void onTheWay(float along, float side, float &x, float &z);
    // Distance from the nearest shore: positive on land.
    static float inland(float x, float z);
    // The island there; -1 in the sea.
    static int isleAt(float x, float z);
    // Where the sea's rollers find both shores (SeaPlan::coastField).
    static SeaPlan::CoastArea coastArea();
    // The sea bed there (off the islands).
    static float seaBed(float x, float z);

    Archipelago();
    ~Archipelago();
    Archipelago(const Archipelago &) = delete;
    Archipelago &operator=(const Archipelago &) = delete;

    // Starts reading the islands from their saves, or making them, on
    // threads of their own; prepare() waits for them and works the simpler
    // ones out (for a loading thread; false when cancel was set meanwhile).
    void begin();
    bool prepare(const std::atomic<bool> &cancel);
    bool ready() const
    {
        return m_ready;
    }
    float progress() const; // 0 to 1
    bool loadingSave() const;
    LandWorld &isle(int which)
    {
        return *m_isles[which];
    }
    void setTexturePack(const std::shared_ptr<const TexturePack::Pack> &pack);

    // The block (Land::Block) at a place, AIR over the sea.
    int blockAt(float x, float y, float z) const;
    // Not for the camera or the train to go through.
    bool solidAt(float x, float y, float z) const;
    // The top of the ground (not the trees on it, but their trunks' foot,
    // buildings' roofs and the lakes' surfaces count), or of the sea bed.
    float ground(float x, float z) const;

    // A piece of land as drawn: level 0 the blocks, 1 and 2 the simpler
    // ones.
    struct Piece
    {
        int isle = 0, level = 0, cx = 0, cz = 0;
    };
    static constexpr int kLevels = 3;
    // How near the blocks themselves are drawn, and the finer of the simpler
    // ones; the blocks are kept a little further out than they are fetched.
    static constexpr float kFullReach = 300.0f, kKeepReach = 380.0f, kFineReach = 800.0f;

    // A number for each piece there can be, 0 to pieceCount() - 1.
    int pieceCount() const
    {
        return m_pieceCount;
    }
    int numberOf(const Piece &piece) const;
    // ... the last of them the sea bed round each island (the one round the
    // first is OceanWorld's: the sea lamps, for it)
    int bedNumber(int isle) const
    {
        return m_pieceCount - ISLES + isle;
    }

    struct Mesh
    {
        int number = 0;
        uint32_t version = 0;
        BlockMesh::PackedChunk chunk; // empty: nothing is there
    };
    // The simpler pieces, all of them, once ready (for the loading thread).
    std::vector<Mesh> coarseMeshes() const;
    // The blocks round `eye`, made here and now (for the loading thread).
    std::vector<Mesh> meshesRound(const float eye[3]);

    // What to show from `eye`: `held(number)` says whether the caller has
    // that piece on the card. The blocks wanted and not held are asked of
    // the thread, nearest first. `dropped` gets the ones held that are too
    // far away by now to keep.
    // `coming(number)`: taken already and about to be held, so not asked for.
    template <class Held, class Coming>
    void choose(const float eye[3], const Held &held, const Coming &coming, std::vector<int> &shown,
                std::vector<int> &dropped);
    // What the thread has finished since, no more than `most` pieces.
    void take(std::vector<Mesh> &meshes, size_t most);

    // Clears the room a train needs along `path` (x, y, z for each, about a
    // unit apart): the ground it goes through, and whole trees that stand in
    // the way. What it changed, for restore(). The pieces round it are made
    // again. Nothing at all when `path` touches nothing.
    struct Cleared
    {
        struct Cell
        {
            size_t index;
            unsigned char block, plant, level, sky, warm, cool;
        };
        std::vector<Cell> cells[ISLES];
        bool empty() const
        {
            for (const std::vector<Cell> &each : cells)
                if (!each.empty())
                    return false;
            return true;
        }
    };
    Cleared carve(const std::vector<float> &path);
    void restore(const Cleared &cleared);
    // Is there a landmark's own building in that room (the lighthouse, a
    // house, the station)? It is not for track to go through.
    bool builtUp(float x, float y, float z) const;

    // The trestles a new stretch of track stands on, in the whole sea's
    // coordinates, their posts out of the way of the `others`. False when it
    // needs none.
    bool supports(const std::vector<float> &path, BlockMesh::PackedChunk &out,
                  const std::vector<float> &others = {});

  private:
    struct Size
    {
        int x = 0, z = 0; // pieces across at a level
        int first = 0;    // the number of the first
    };
    static float distanceTo(const float eye[3], const Piece &piece);
    // One of the great lamps' towers: drawn from its blocks however far it is,
    // being thinner than the simpler cells and what the player looks for over
    // the sea.
    static bool landmark(const Piece &piece);
    void ask(const float eye[3], std::vector<Piece> &wanted);
    void work();
    Mesh make(const Piece &piece) const;
    void changed(int isle, const std::vector<Cleared::Cell> &cells);
    void light(Land::Grid &grid, const std::vector<Cleared::Cell> &cells);

    std::unique_ptr<LandWorld> m_isles[ISLES];
    Land::Coarse m_coarse[ISLES][kLevels - 1];
    Size m_size[ISLES][kLevels];
    int m_pieceCount = 0;
    std::atomic<bool> m_ready{false};
    std::atomic<int> m_prepared{0}; // steps of prepare() done

    // The blocks: read by the thread and the game, written by carve() alone.
    mutable std::shared_mutex m_blocks;

    std::thread m_worker;
    std::mutex m_lock; // the ones below
    std::condition_variable m_wake;
    std::vector<Piece> m_queue; // what to make, the last first
    std::vector<Piece> m_again; // ... before those: what carve() changed
    std::vector<Mesh> m_made;
    int m_making = -1; // the number of the one the thread is at
    bool m_quit = false;
    std::vector<std::atomic<uint32_t>> m_versions; // carve() makes the old ones worthless
    std::vector<unsigned char> m_empty;            // nothing is in that piece (window's thread)
    std::vector<Piece> m_wanted;
    std::vector<Mesh> m_leftOver; // taken from the thread, not handed over yet
};

template <class Held, class Coming>
void Archipelago::choose(const float eye[3], const Held &held, const Coming &coming,
                         std::vector<int> &shown, std::vector<int> &dropped)
{
    shown.clear();
    dropped.clear();
    m_wanted.clear();
    if (!m_ready)
        return;
    for (int isle = 0; isle < ISLES; ++isle)
        if (held(bedNumber(isle)))
            shown.push_back(bedNumber(isle));
    const auto show = [&](const Piece &piece) {
        const int number = numberOf(piece);
        if (held(number))
            shown.push_back(number);
    };
    for (int isle = 0; isle < ISLES; ++isle)
        for (int x2 = 0; x2 < m_size[isle][2].x; ++x2)
            for (int z2 = 0; z2 < m_size[isle][2].z; ++z2)
            {
                const Piece wide{isle, 2, x2, z2};
                if (distanceTo(eye, wide) > kFineReach && !landmark(wide))
                {
                    show(wide);
                    // (one jump may have left its blocks behind)
                    for (int b = 0; b < 16; ++b)
                    {
                        const Piece full{isle, 0, x2 * 4 + b / 4, z2 * 4 + b % 4};
                        if (full.cx < m_size[isle][0].x && full.cz < m_size[isle][0].z &&
                            held(numberOf(full)))
                            dropped.push_back(numberOf(full));
                    }
                    continue;
                }
                for (int k = 0; k < 4; ++k)
                {
                    const Piece fine{isle, 1, x2 * 2 + k / 2, z2 * 2 + k % 2};
                    if (fine.cx >= m_size[isle][1].x || fine.cz >= m_size[isle][1].z)
                        continue;
                    const float away = landmark(fine) ? 0.0f : distanceTo(eye, fine);
                    bool whole = away <= kFullReach;
                    int blocks[4], count = 0;
                    for (int b = 0; b < 4; ++b)
                    {
                        const Piece full{isle, 0, fine.cx * 2 + b / 2, fine.cz * 2 + b % 2};
                        if (full.cx >= m_size[isle][0].x || full.cz >= m_size[isle][0].z)
                            continue;
                        const int number = numberOf(full);
                        if (m_empty[static_cast<size_t>(number)])
                            continue;
                        if (held(number))
                        {
                            blocks[count++] = number;
                            if (away > kKeepReach)
                                dropped.push_back(number);
                        }
                        else if (away <= kFullReach)
                        {
                            if (!coming(number))
                                m_wanted.push_back(full);
                            whole = false;
                        }
                    }
                    if (whole)
                        shown.insert(shown.end(), blocks, blocks + count);
                    else
                        show(fine);
                }
            }
    ask(eye, m_wanted);
}

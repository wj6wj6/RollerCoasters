/************************************************************************
     File:        Archipelago.h

     Comment:     The map of Light the Archipelago as the game and the
                  renderer use it: 6,400 units on a side, seven regions
                  (Realm.h), the old era's railway all through it
                  (RealmRails.h).

                  What is drawn is cut into pieces of five levels: the blocks
                  themselves (RealmLand, a chunk of 80 units at a time) only
                  near the camera, and the same land in cells of 2, 4, 8 and 16
                  blocks (RealmFar), each level twice as far out as the one
                  before. The two widest are always there; choose() says which
                  pieces to show from a place, and has the ones it misses made
                  on threads; take() hands over what those have finished. The
                  renderer keeps them on the card (VulkanTerrain's stream). So
                  what a frame costs, and the memory, hang on how far one sees
                  each level, not on how large the map is.

                  New track may go through a hill: carve() clears its way,
                  restore() puts the hill back. No OpenGL here, nor Vulkan.

*************************************************************************/
#pragma once

#include <array>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "LandWorld.h"
#include "Realm.h"
#include "RealmFar.h"
#include "RealmLand.h"
#include "SeaPlan.h"

class Archipelago
{
  public:
    // Half the map's side, the middle being 0, 0.
    static constexpr float kHalf = 3200.0f;

    // A named place (Realm::SiteName): its middle on the ground, and its mark
    // (a tower's lamp) over it.
    static void place(int which, float ground[3], float mark[3]);
    // The dead lamps beside the old railway where it goes over the sea: the
    // middle of each lantern.
    struct SeaLamp
    {
        float at[3];
        float foot;       // the bridge's side they stand on
        uint32_t gap = 0; // bit of the crossing carrying this lamp
    };
    static const std::vector<SeaLamp> &seaLamps();
    // Game thread. Zero for the Past, otherwise kOvergrown plus one bit
    // (1u << crossing) for every EraLayer::broken(crossing).
    static constexpr uint32_t kOvergrown = Realm::Land3D::kOvergrown;
    static constexpr uint32_t kWeathered = Realm::Land3D::kWeathered;
    void setBridgeBreaks(uint32_t brokenMask);
    // Which of the two ages the whole map shows: the Past, whole, or what the
    // years left (with the bridges already broken, or all of them). Both are in
    // one save: FarLand keeps each cell's two states side by side, told apart
    // by the bits above, so neither age's cache can be taken for the other's.
    // Only the pieces that differ are made again; the old ones stay on show
    // until then.
    void setPastEra(bool past)
    {
        const uint32_t broken = bridgeBreaks();
        setBridgeBreaks(past ? 0 : (broken ? broken | kOvergrown : kWeathered));
    }
    bool pastEra() const
    {
        return bridgeBreaks() == 0;
    }
    uint32_t bridgeBreaks() const
    {
        return m_land.bridgeBreaks();
    }
    // Where the sea's rollers find a shore (SeaPlan::coastField).
    static SeaPlan::CoastArea coastArea();
    // The bare ground, the sea bed's too.
    static float bareGround(float x, float z);

    // The scene reads these on the game thread each frame. The original windows
    // reflect nearby lamps but have no light of their own. EraLayer can opt
    // into lit panes and fade both them and lanterns with the same gain.
    struct Lighting
    {
        std::array<float, Realm::REGIONS> regionGlow = {1, 1, 1, 1, 1, 1, 1};
        float windowEmission = 0.0f;
    };
    Lighting lighting;

    Archipelago();
    ~Archipelago();
    Archipelago(const Archipelago &) = delete;
    Archipelago &operator=(const Archipelago &) = delete;

    // Builds the towns and reads the far land from its save, or works it out
    // (for a loading thread, which others help; false when cancel was set
    // meanwhile).
    bool prepare(const std::atomic<bool> &cancel);
    bool ready() const
    {
        return m_ready;
    }
    float progress() const; // 0 to 1
    bool loadingSave() const
    {
        return m_far.loadingSave();
    }

    // The block (Land::Block) at a place, AIR over the sea.
    int blockAt(float x, float y, float z) const;
    // Not for the camera or the train to go through.
    bool solidAt(float x, float y, float z) const;
    // The top of the ground (not the trees on it, but buildings' roofs and the
    // lakes' surfaces count), or of the sea bed.
    float ground(float x, float z) const;

    // A piece of land as drawn: level 0 the blocks, 1 to 4 the simpler ones;
    // cx, cz counted from the map's corner.
    struct Piece
    {
        int level = 0, cx = 0, cz = 0;
    };
    static constexpr int kLevels = Realm::FarLand::kLevels;
    // The levels made only where they are wanted; the others always are there.
    static constexpr int kStreamed = 3;
    // How near a level is drawn instead of the next; what is held is kept a
    // little further out. A cell is about 9 pixels wide where its level begins
    // (1080 rows, 60 degrees): a tree or a house is whole before it is large
    // enough to be watched changing.
    static constexpr float kReaches[kLevels - 1] = {500.0f, 960.0f, 1600.0f, 2900.0f};
    static constexpr float kKeep = 1.15f;
    // All of them nearer than that, for a card with less room (kLeastReach to
    // 1): the land is coarser sooner, but whole. For the thread choose() is
    // called from.
    static constexpr float kLeastReach = 0.5f;
    void setReach(float share)
    {
        m_reach = fmaxf(kLeastReach, fminf(1.0f, share));
    }
    float reach(int level) const
    {
        return kReaches[level] * m_reach;
    }

    // A number for each piece there can be, 0 to pieceCount() - 1; the last is
    // for what stands along the old railway (the sea lamps).
    static int pieceCount();
    static int numberOf(const Piece &piece);
    static Piece pieceOf(int number);

    struct Mesh
    {
        int number = 0;
        uint32_t version = 0;
        BlockMesh::PackedChunk chunk;
    };
    // The pieces that are always there, once ready (for the loading thread).
    std::vector<Mesh> widePieces() const;
    // The others wanted from `eye`, made here and now (for the same).
    std::vector<Mesh> piecesRound(const float eye[3]) const;

    // What to show from `eye`: `held(number)` says whether the caller has
    // that piece on the card. Those wanted and not held are asked of the
    // threads, what matters most to the eye first. `dropped` gets the ones
    // held that are too far away by now to keep.
    // `coming(number)`: taken already and about to be held, so not asked for.
    template <class Held, class Coming>
    void choose(const float eye[3], const Held &held, const Coming &coming, std::vector<int> &shown,
                std::vector<int> &dropped, float keep = kKeep,
                const std::vector<int> *residents = nullptr);
    // A finished piece may have been superseded or left behind while it
    // waited for space in this frame's upload.
    bool current(const Mesh &mesh, const float eye[3]) const;
    // What the threads have finished since, no more than `most` pieces.
    void take(std::vector<Mesh> &meshes, size_t most);
    // Nothing more to make for the last choose()?
    bool idle();

    // Clears the room a train needs along `path` (x, y, z for each, about a
    // unit apart): the ground it goes through, and whole trees that stand in
    // the way; the pieces round it are made again. A number for restore();
    // -1 when `path` touches nothing.
    int carve(const std::vector<float> &path);
    void restore(int cut);
    // Is there a landmark's own building in that room (the lighthouse, a
    // house, the station)? It is not for track to go through.
    bool builtUp(float x, float y, float z) const;

    // The trestles a new stretch of track stands on, their posts out of the
    // way of the `others`. False when it needs none.
    bool supports(const std::vector<float> &path, BlockMesh::PackedChunk &out,
                  const std::vector<float> &others = {});

    const Realm::Land3D &land() const
    {
        return m_land;
    }
    const Realm::FarLand &farLand() const
    {
        return m_far;
    }

  private:
    float distanceTo(const float eye[3], const Piece &piece) const;
    // The children of a piece (those of the next finer level in it) belong
    // there rather than itself?
    bool finer(const float eye[3], const Piece &piece) const
    {
        return piece.level > 0 && distanceTo(eye, piece) < reach(piece.level - 1);
    }
    template <class Held, class Coming>
    void show(const float eye[3], const Piece &piece, bool drawn, const Held &held,
              const Coming &coming, std::vector<int> &shown);
    void ask(const float eye[3], const std::vector<Piece> &wanted);
    void work();
    Mesh make(const Piece &piece) const;
    void changed(const std::vector<int> &chunks);

    Realm::Land3D m_land;
    Realm::FarLand m_far;
    LandWorld m_trestles; // only for supports()
    float m_reach = 1.0f;
    std::atomic<bool> m_ready{false};
    std::atomic<int> m_prepared{0}; // steps of prepare() done

    std::vector<std::thread> m_workers;
    std::mutex m_lock; // the ones below
    std::condition_variable m_wake;
    std::vector<Piece> m_queue; // what to make, the last first
    std::vector<Piece> m_again; // ... before those: what carve() changed
    std::deque<Mesh> m_made;
    size_t m_making = 0;
    bool m_quit = false;
    std::vector<std::atomic<uint32_t>> m_versions; // carve() makes the old ones worthless
    // Bridge edits invalidate all versions but only resident pieces need
    // replacement. Unseen pieces will be made on demand in the new era.
    struct BridgePiece
    {
        int number;
        uint32_t mask;
    };
    std::vector<BridgePiece> m_farBridges;
    std::vector<int> m_bridgeEdits;
    std::vector<Piece> m_wanted;
    std::vector<uint32_t> m_pending; // queued results, indexed by piece number
};

template <class Held, class Coming>
void Archipelago::show(const float eye[3], const Piece &piece, bool drawn, const Held &held,
                       const Coming &coming, std::vector<int> &shown)
{
    if (finer(eye, piece))
    {
        // (all four or none: they stand in for this one)
        bool all = true;
        Piece parts[4];
        for (int k = 0; k < 4; ++k)
        {
            parts[k] = {piece.level - 1, 2 * piece.cx + k / 2, 2 * piece.cz + k % 2};
            const int number = numberOf(parts[k]);
            if (held(number))
                continue;
            all = false;
            if (!coming(number))
                m_wanted.push_back(parts[k]);
        }
        for (const Piece &part : parts)
            show(eye, part, drawn && all, held, coming, shown);
        if (all)
            return;
    }
    if (drawn)
        shown.push_back(numberOf(piece));
}

template <class Held, class Coming>
void Archipelago::choose(const float eye[3], const Held &held, const Coming &coming,
                         std::vector<int> &shown, std::vector<int> &dropped, float keep,
                         const std::vector<int> *residents)
{
    shown.clear();
    dropped.clear();
    m_wanted.clear();
    if (!m_ready)
        return;
    shown.push_back(pieceCount() - 1);
    constexpr int kTop = kLevels - 1;
    for (int cx = 0; cx < Realm::FarLand::across(kTop); ++cx)
        for (int cz = 0; cz < Realm::FarLand::across(kTop); ++cz)
        {
            const Piece widest{kTop, cx, cz};
            show(eye, widest, held(numberOf(widest)), held, coming, shown);
        }
    const auto consider = [&](int number) {
        const Piece piece = pieceOf(number);
        if (distanceTo(eye, {piece.level + 1, piece.cx / 2, piece.cz / 2}) >
            reach(piece.level) * keep)
            dropped.push_back(number);
    };
    const int end = numberOf({kStreamed, 0, 0});
    if (residents)
    {
        for (int number : *residents)
            if (number < end)
                consider(number);
    }
    else
    {
        for (int number = 0; number < end; ++number)
            if (held(number))
                consider(number);
    }
    if (!m_bridgeEdits.empty())
    {
        std::lock_guard<std::mutex> hold(m_lock);
        for (int number : m_bridgeEdits)
        {
            if (!held(number))
                continue;
            const Piece piece = pieceOf(number);
            if (piece.level < kStreamed &&
                !finer(eye, {piece.level + 1, piece.cx / 2, piece.cz / 2}))
                dropped.push_back(number);
            else if (std::none_of(m_again.begin(), m_again.end(), [number](const Piece &other) {
                         return numberOf(other) == number;
                     }))
                m_again.push_back(piece);
        }
        m_bridgeEdits.clear();
        m_wake.notify_all();
    }
    ask(eye, m_wanted);
}

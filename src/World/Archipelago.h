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

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

#include "Frustum.h"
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
        float mountX, mountZ; // inner end of the bracket under the deck
        float foot;           // the bridge's side they stand on
        uint32_t gap = 0;     // bit of the crossing carrying this lamp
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
    // Enables quadtree selection and priority scheduling without building the
    // world save or starting worker threads (for deterministic unit tests).
    void enableSchedulingOnly()
    {
        m_ready = true;
    }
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
        float need = 0.0f; // sortByNeed()'s priorityOf()
    };
    // The pieces that are always there, once ready (for the loading thread).
    std::vector<Mesh> widePieces() const;
    // The others wanted from `eye`, made here and now (for the same).
    std::vector<Mesh> piecesRound(const float eye[3]) const;

    // What the eye is about, for what to make first: which way it looks and is
    // carried. All zeros: only how near a piece is counts.
    struct View
    {
        float look[3] = {};
        float velocity[3] = {}; // units a second
        float glClip[16] = {};  // projection x view, where hasClip says so
        bool hasClip = false;   // (else about 70 degrees to each side)
        bool prefetch = true;   // what it will want in kLookahead seconds, too
    };
    static constexpr float kLookahead = 2.0f;
    static constexpr float kMostAhead = 260.0f; // units
    // What is drawn finer stays so a little further out than where it begins:
    // at the very edge a head that bobs would change it to and fro.
    static constexpr float kStay = 1.03f;

    // What to show from `eye`: `held(number)` says whether the caller has
    // that piece on the card. Those wanted and not held are asked of the
    // threads, what matters most to the eye first. `dropped` gets the ones
    // held that are too far away by now to keep.
    // `coming(number)`: taken already and about to be held, so not asked for.
    template <class Held, class Coming>
    void choose(const float eye[3], const Held &held, const Coming &coming, std::vector<int> &shown,
                std::vector<int> &dropped, float keep = kKeep,
                const std::vector<int> *residents = nullptr, const View *view = nullptr);
    // The smaller the sooner. The four that together stand in for a coarser
    // one have the same: three of them alone show nothing.
    float priorityOf(const float eye[3], const Piece &piece, const View *view = nullptr) const;
    void sortByNeed(std::vector<Mesh> &meshes, const float eye[3], const View *view) const;
    // What the last choose() asked for, the first to be made first.
    const std::vector<int> &lastAsked() const
    {
        return m_lastAsked;
    }
    // Those among its `dropped` that an edit made worthless.
    const std::vector<int> &outdated() const
    {
        return m_outdated;
    }
    // A finished piece may have been superseded or left behind while it
    // waited for space in this frame's upload.
    bool current(const Mesh &mesh, const float eye[3], const View *view = nullptr) const;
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
    // A View, worked out once for all the pieces it is asked about.
    struct Aim
    {
        float ahead[3];         // where the eye will be
        bool moves = false;     // that is somewhere else
        float look[2] = {0, 0}; // over the ground, of length 1 (or 0: up or down)
        float way[2] = {0, 0};
        float haste = 0.0f; // 0 to 1
        std::optional<Frustum> frustum;
    };
    Aim aimOf(const float eye[3], const View *view) const;
    float priorityOf(const float eye[3], const Piece &piece, const Aim &aim) const;
    // The children of a piece (those of the next finer level in it) belong
    // there rather than itself?
    bool finer(const float eye[3], const Piece &piece, float stay = 1.0f) const
    {
        return piece.level > 0 && distanceTo(eye, piece) < reach(piece.level - 1) * stay;
    }
    // Drawn as its children by the last choose()?
    bool split(const Piece &piece) const
    {
        return m_split[static_cast<size_t>(numberOf(piece))] != 0;
    }
    void join(const Piece &piece);
    // By priority, those of the same four side by side.
    static bool sooner(float a, int numberA, float b, int numberB);
    void wantPiece(const Piece &piece);
    template <class Held, class Coming>
    void show(const float eye[3], const Piece &piece, bool drawn, float stay, const Held &held,
              const Coming &coming, std::vector<int> &shown);
    template <class Held, class Coming>
    void prefetch(const float ahead[3], const Piece &piece, const Held &held, const Coming &coming);
    void ask(const float eye[3], const Aim &aim, const std::vector<Piece> &wanted);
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
    std::vector<unsigned char> m_wantedMark; // 1: among them
    std::vector<unsigned char> m_split;      // 1: drawn as its children by the last choose()
    std::vector<int> m_lastAsked, m_outdated;
    std::vector<uint32_t> m_pending; // queued results, indexed by piece number
};

inline void Archipelago::wantPiece(const Piece &piece)
{
    unsigned char &marked = m_wantedMark[static_cast<size_t>(numberOf(piece))];
    if (!marked)
        m_wanted.push_back(piece);
    marked = 1;
}

inline void Archipelago::join(const Piece &piece)
{
    if (!split(piece))
        return;
    m_split[static_cast<size_t>(numberOf(piece))] = 0;
    for (int k = 0; k < 4; ++k)
        join({piece.level - 1, 2 * piece.cx + k / 2, 2 * piece.cz + k % 2});
}

template <class Held, class Coming>
void Archipelago::show(const float eye[3], const Piece &piece, bool drawn, float stay,
                       const Held &held, const Coming &coming, std::vector<int> &shown)
{
    if (finer(eye, piece, split(piece) ? stay : 1.0f))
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
                wantPiece(parts[k]);
        }
        for (const Piece &part : parts)
            show(eye, part, drawn && all, stay, held, coming, shown);
        m_split[static_cast<size_t>(numberOf(piece))] = drawn && all;
        if (all)
            return;
    }
    else
        join(piece);
    if (drawn)
        shown.push_back(numberOf(piece));
}

template <class Held, class Coming>
void Archipelago::prefetch(const float ahead[3], const Piece &piece, const Held &held,
                           const Coming &coming)
{
    if (!finer(ahead, piece))
        return;
    for (int k = 0; k < 4; ++k)
    {
        const Piece part{piece.level - 1, 2 * piece.cx + k / 2, 2 * piece.cz + k % 2};
        const int number = numberOf(part);
        if (!held(number) && !coming(number))
            wantPiece(part);
        prefetch(ahead, part, held, coming);
    }
}

template <class Held, class Coming>
void Archipelago::choose(const float eye[3], const Held &held, const Coming &coming,
                         std::vector<int> &shown, std::vector<int> &dropped, float keep,
                         const std::vector<int> *residents, const View *view)
{
    shown.clear();
    dropped.clear();
    for (const Piece &w : m_wanted)
        m_wantedMark[static_cast<size_t>(numberOf(w))] = 0;
    m_wanted.clear();
    m_lastAsked.clear();
    m_outdated.clear();
    if (!m_ready)
        return;
    shown.push_back(pieceCount() - 1);
    // (not where the caller has no room to keep what is no longer near enough)
    const float stay = fminf(kStay, fmaxf(1.0f, keep));
    constexpr int kTop = kLevels - 1;
    for (int cx = 0; cx < Realm::FarLand::across(kTop); ++cx)
        for (int cz = 0; cz < Realm::FarLand::across(kTop); ++cz)
        {
            const Piece widest{kTop, cx, cz};
            show(eye, widest, held(numberOf(widest)), stay, held, coming, shown);
        }
    const Aim aim = aimOf(eye, view);
    if (aim.moves)
        for (int cx = 0; cx < Realm::FarLand::across(kTop); ++cx)
            for (int cz = 0; cz < Realm::FarLand::across(kTop); ++cz)
                prefetch(aim.ahead, {kTop, cx, cz}, held, coming);
    const auto parentOf = [](const Piece &piece) {
        return Piece{piece.level + 1, piece.cx / 2, piece.cz / 2};
    };
    const auto consider = [&](int number) {
        const Piece piece = pieceOf(number), parent = parentOf(piece);
        const float gone = reach(piece.level) * keep;
        if (distanceTo(eye, parent) > gone && !(aim.moves && distanceTo(aim.ahead, parent) <= gone))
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
            if (piece.level < kStreamed && !split(parentOf(piece)) &&
                !finer(eye, parentOf(piece)) && !(aim.moves && finer(aim.ahead, parentOf(piece))))
            {
                dropped.push_back(number);
                m_outdated.push_back(number);
            }
            else if (std::none_of(m_again.begin(), m_again.end(), [number](const Piece &other) {
                         return numberOf(other) == number;
                     }))
                m_again.push_back(piece);
        }
        m_bridgeEdits.clear();
        m_wake.notify_all();
    }
    ask(eye, aim, m_wanted);
}

/************************************************************************
     File:        Archipelago.cpp

     Comment:     See Archipelago.h.

*************************************************************************/
#include "Archipelago.h"

#include <algorithm>
#include <cmath>
#include <tuple>

#include "LandBuild.h"
#include "LandGrid.h"
#include "LandMesh.h"
#include "LandTextures.h"
#include "RealmRails.h"

using namespace Land;

constexpr float Archipelago::kReaches[];

namespace
{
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

// The sea lamps: a bracket out from the bridge, a post on it and the lantern.
BlockMesh::PackedChunk lampMesh(uint32_t broken)
{
    Batches batches(LandTextures::TEXTURE_COUNT);
    for (const Archipelago::SeaLamp &lamp : Archipelago::seaLamps())
    {
        if (lamp.gap & broken)
            continue;
        const float x = lamp.at[0], y = lamp.at[1], z = lamp.at[2];
        const auto box = [&](int texture, float half, float from, float to) {
            const float lo[3] = {x - half, from, z - half}, hi[3] = {x + half, to, z + half};
            addBox(batches[static_cast<size_t>(texture)], lo, hi);
        };
        // The post is 7.4 units out, beyond the ~6-unit half width of the deck.
        const float lo[] = {(std::min)(x, lamp.mountX) - 0.8f, lamp.foot - 4.8f,
                            (std::min)(z, lamp.mountZ) - 0.8f};
        const float hi[] = {(std::max)(x, lamp.mountX) + 0.8f, lamp.foot - 2.6f,
                            (std::max)(z, lamp.mountZ) + 0.8f};
        addBox(batches[LandTextures::DARK_OAK_SIDE], lo, hi);
        box(LandTextures::STONE_BRICKS, 1.5f, lamp.foot - 7.0f, lamp.foot);
        box(LandTextures::MOSSY_BRICKS, 1.9f, lamp.foot - 1.6f, lamp.foot - 0.5f);
        box(LandTextures::DARK_OAK_SIDE, 0.5f, lamp.foot, y - 1.3f);
        box(LandTextures::SPRUCE_PLANKS, 1.3f, y - 1.7f, y - 1.3f);
        box(LandTextures::WOOL_YELLOW, 0.95f, y - 1.3f, y + 1.1f);
        box(LandTextures::SPRUCE_PLANKS, 1.4f, y + 1.1f, y + 1.7f);
    }
    std::vector<unsigned int> numbers(LandTextures::TEXTURE_COUNT);
    for (size_t t = 0; t < numbers.size(); ++t)
        numbers[t] = static_cast<unsigned int>(t);
    BlockMesh::PackedChunk chunk;
    chunk.solid = BlockMesh::pack(batches, numbers, landMaterials());
    BlockMesh::bounds(chunk.solid.memory, 0.0f, chunk.lo, chunk.hi);
    return chunk;
}

constexpr int across(int level)
{
    return Realm::FarLand::across(level);
}
} // namespace

void Archipelago::place(int which, float ground[3], float mark[3])
{
    const Realm::Site &at = Realm::site(which);
    ground[0] = mark[0] = at.x;
    ground[2] = mark[2] = at.z;
    ground[1] = at.flat > 0.0f ? at.level : fmaxf(at.level, bareGround(at.x, at.z));
    mark[1] = at.level + at.top;
}

const std::vector<Archipelago::SeaLamp> &Archipelago::seaLamps()
{
    static const std::vector<SeaLamp> lamps = [] {
        constexpr float kApart = 145.0f, kAside = 7.4f, kHigh = 8.5f;
        std::vector<SeaLamp> all;
        float last = -kApart;
        int line = -1;
        for (const RealmRails::Sample &s : RealmRails::samples())
        {
            if (s.line != line)
                last = s.along - 0.5f * kApart;
            line = s.line;
            if (s.along - last < kApart || s.carrier == RealmRails::GLASS || s.y < 0.0f ||
                Realm::inland(s.x, s.z) > -25.0f)
                continue;
            last = s.along;
            const float side = all.size() % 2 == 1 ? kAside : -kAside;
            SeaLamp lamp;
            lamp.at[0] = s.x - s.wayZ * side;
            lamp.at[1] = s.y + kHigh;
            lamp.at[2] = s.z + s.wayX * side;
            lamp.foot = s.y;
            lamp.mountX = s.x - s.wayZ * side * 0.42f;
            lamp.mountZ = s.z + s.wayX * side * 0.42f;
            lamp.gap = Realm::Land3D::gapBit(RealmRails::gapAt(s));
            all.push_back(lamp);
        }
        return all;
    }();
    return lamps;
}

SeaPlan::CoastArea Archipelago::coastArea()
{
    SeaPlan::CoastArea area;
    area.x = area.z = 0.0f;
    area.span = 2.0f * kHalf + 160.0f;
    area.size = 1024; // (6.4 units a texel)
    area.inland = Realm::inland;
    return area;
}

float Archipelago::bareGround(float x, float z)
{
    thread_local std::vector<int> rails;
    RealmRails::samplesNear(x, z, 0.1f, rails);
    return floorf(Realm::shape(x, z, rails).height / kBlock + 1.0f) * kBlock;
}

Archipelago::Archipelago()
    : m_versions(static_cast<size_t>(pieceCount())), m_wantedMark(m_versions.size()),
      m_split(m_versions.size()), m_pending(m_versions.size())
{
    for (auto &version : m_versions)
        version = 0;
    LandWorld::Footing footing;
    footing.top = [this](float x, float z, float from) { return m_land.footing(x, z, from); };
    footing.biome = Realm::Land3D::biomeAt;
    m_trestles.standOn(std::move(footing));
}

Archipelago::~Archipelago()
{
    {
        std::lock_guard<std::mutex> hold(m_lock);
        m_quit = true;
    }
    m_wake.notify_all();
    for (std::thread &worker : m_workers)
        worker.join();
}

int Archipelago::numberOf(const Piece &piece)
{
    int first = 0;
    for (int level = 0; level < piece.level; ++level)
        first += across(level) * across(level);
    return first + piece.cx * across(piece.level) + piece.cz;
}

int Archipelago::pieceCount()
{
    return numberOf({kLevels - 1, across(kLevels - 1), 0}) + 1;
}

Archipelago::Piece Archipelago::pieceOf(int number)
{
    int level = 0;
    while (level < kLevels - 1 && number >= across(level) * across(level))
        number -= across(level) * across(level), ++level;
    return {level, number / across(level), number % across(level)};
}

//************************************************************************
//
// * Getting ready
//========================================================================
bool Archipelago::prepare(const std::atomic<bool> &cancel)
{
    if (!m_land.prepare(cancel))
        return false;
    m_prepared = 1;
    if (!m_far.prepare(m_land, cancel))
        return false;
    // Index only changes that survived the LOD reduction, including the
    // seam on a neighbour. A tunnel flip never scans the far cell arrays.
    m_farBridges.clear();
    for (int level = 1; level < kLevels; ++level)
        for (int x = 0; x < across(level); ++x)
            for (int z = 0; z < across(level); ++z)
                if (const uint32_t mask = m_far.bridgeMask(level, x, z))
                    m_farBridges.push_back({numberOf({level, x, z}), mask});
    m_prepared = 2;
    // (half of the processor's threads: the game's, the driver's and the sound's
    // want some too)
    const unsigned int workers = std::clamp(std::thread::hardware_concurrency() / 2, 1u, 8u);
    for (unsigned int i = 0; i < workers && m_workers.size() < workers; ++i)
        m_workers.emplace_back(&Archipelago::work, this);
    m_ready = true;
    return true;
}

float Archipelago::progress() const
{
    return 0.08f * static_cast<float>(m_prepared.load()) + 0.74f * m_far.progress();
}

std::vector<Archipelago::Mesh> Archipelago::widePieces() const
{
    std::vector<Mesh> meshes;
    for (int level = kStreamed; level < kLevels; ++level)
        for (int cx = 0; cx < across(level); ++cx)
            for (int cz = 0; cz < across(level); ++cz)
                meshes.push_back(make({level, cx, cz}));
    meshes.push_back(make(pieceOf(pieceCount() - 1)));
    return meshes;
}

std::vector<Archipelago::Mesh> Archipelago::piecesRound(const float eye[3]) const
{
    std::vector<Piece> wanted;
    for (int level = 0; level < kStreamed; ++level)
        for (int cx = 0; cx < across(level); ++cx)
            for (int cz = 0; cz < across(level); ++cz)
                if (finer(eye, {level + 1, cx / 2, cz / 2}))
                    wanted.push_back({level, cx, cz});
    std::vector<Mesh> meshes(wanted.size());
    std::atomic<size_t> next{0};
    const auto run = [&] {
        for (size_t i = next++; i < wanted.size(); i = next++)
            meshes[i] = make(wanted[i]);
    };
    std::vector<std::thread> threads;
    for (unsigned int i = 1; i < (std::min)(8u, std::thread::hardware_concurrency()); ++i)
        threads.emplace_back(run);
    run();
    for (std::thread &thread : threads)
        thread.join();
    return meshes;
}

//************************************************************************
//
// * The threads
//========================================================================
// How far over the ground from the eye to the piece's square, and how high over
// the land. Round a great lamp it is less: its tower is thinner than the
// simpler cells, and what the player looks for from afar.
float Archipelago::distanceTo(const float eye[3], const Piece &piece) const
{
    const float size = Realm::FarLand::sizeOf(piece.level);
    const float x0 = static_cast<float>(piece.cx) * size - kHalf;
    const float z0 = static_cast<float>(piece.cz) * size - kHalf;
    const float dx = eye[0] - fmaxf(x0, fminf(eye[0], x0 + size));
    const float dz = eye[2] - fmaxf(z0, fminf(eye[2], z0 + size));
    // Cloud Peak rises above the normal 400-unit ceiling. Keep the block
    // level at the observatory even when the camera climbs to 750.
    const bool peak = x0 <= Realm::kPeakX + 600 && x0 + size >= Realm::kPeakX - 600 &&
                      z0 <= Realm::kPeakZ + 600 && z0 + size >= Realm::kPeakZ - 600;
    const float up = fmaxf(0.0f, eye[1] - (peak ? 800.0f : 400.0f));
    const float away = sqrtf(dx * dx + dz * dz + up * up);
    if (away < reach(0))
        return away;
    static const std::vector<const Realm::Site *> beacons = [] {
        std::vector<const Realm::Site *> all;
        for (int i = 0; i < Realm::SITES; ++i)
            if (Realm::site(i).beacon)
                all.push_back(&Realm::site(i));
        return all;
    }();
    constexpr float kRound = 24.0f, kNearer = 0.45f;
    for (const Realm::Site *beacon : beacons)
        if (beacon->x > x0 - kRound && beacon->x < x0 + size + kRound && beacon->z > z0 - kRound &&
            beacon->z < z0 + size + kRound)
            return away * kNearer;
    return away;
}

Archipelago::Aim Archipelago::aimOf(const float eye[3], const View *view) const
{
    Aim aim;
    std::copy(eye, eye + 3, aim.ahead);
    if (!view)
        return aim;
    const float level = hypotf(view->look[0], view->look[2]);
    if (level > 1e-4f)
        for (int k : {0, 1})
            aim.look[k] = view->look[2 * k] / level;
    const float speed = hypotf(view->velocity[0], view->velocity[2]);
    if (speed > 1.0f)
    {
        const float far = view->prefetch ? fminf(speed * kLookahead, kMostAhead * m_reach) : 0.0f;
        for (int k : {0, 1})
        {
            aim.way[k] = view->velocity[2 * k] / speed;
            aim.ahead[2 * k] += aim.way[k] * far;
        }
        aim.haste = fminf(1.0f, speed / 80.0f);
        aim.moves = far > 2.0f;
    }
    if (view->hasClip)
        aim.frustum.emplace(view->glClip);
    return aim;
}

float Archipelago::priorityOf(const float eye[3], const Piece &piece, const View *view) const
{
    return priorityOf(eye, piece, aimOf(eye, view));
}

float Archipelago::priorityOf(const float eye[3], const Piece &piece, const Aim &aim) const
{
    // By the place of the piece all four stand in for.
    const Piece whole =
        piece.level + 1 < kLevels ? Piece{piece.level + 1, piece.cx / 2, piece.cz / 2} : piece;
    const float size = Realm::FarLand::sizeOf(whole.level);
    const float x0 = static_cast<float>(whole.cx) * size - kHalf;
    const float z0 = static_cast<float>(whole.cz) * size - kHalf;
    const float need = (distanceTo(eye, whole) + 40.0f) / Realm::FarLand::sizeOf(piece.level);

    const float to[2] = {x0 + 0.5f * size - eye[0], z0 + 0.5f * size - eye[2]};
    const float away = fmaxf(hypotf(to[0], to[1]), 1e-3f);
    const auto towards = [&](const float way[2]) {
        return (to[0] * way[0] + to[1] * way[1]) / away;
    };
    // What is on the screen is three times as urgent as what is just beside
    // it, that three times as what is behind.
    const float side = towards(aim.look);
    const float lo[3] = {x0, -240.0f, z0}, hi[3] = {x0 + size, 820.0f, z0 + size};
    const bool looks = aim.look[0] != 0.0f || aim.look[1] != 0.0f;
    const bool seen =
        aim.frustum ? aim.frustum->sees(lo, hi) : looks && (away < 0.75f * size || side > 0.35f);
    float wait = seen ? 1.0f / 3.0f : 2.0f - side;
    if (whole.level > piece.level && !finer(eye, whole))
        wait *= 3.0f; // (only for later: it goes to the card at leisure)
    return need * wait * (1.0f - 0.3f * aim.haste * fmaxf(0.0f, towards(aim.way)));
}

bool Archipelago::sooner(float a, int numberA, float b, int numberB)
{
    if (a != b)
        return a < b;
    const Piece one = pieceOf(numberA), other = pieceOf(numberB);
    return std::make_tuple(one.level, one.cx / 2, one.cz / 2, numberA) <
           std::make_tuple(other.level, other.cx / 2, other.cz / 2, numberB);
}

void Archipelago::sortByNeed(std::vector<Mesh> &meshes, const float eye[3], const View *view) const
{
    const Aim aim = aimOf(eye, view);
    for (Mesh &mesh : meshes)
        mesh.need = priorityOf(eye, pieceOf(mesh.number), aim);
    std::sort(meshes.begin(), meshes.end(), [](const Mesh &a, const Mesh &b) {
        return sooner(a.need, a.number, b.need, b.number);
    });
}

void Archipelago::ask(const float eye[3], const Aim &aim, const std::vector<Piece> &wanted)
{
    // Score each piece once, outside the workers' lock. A jump can ask for
    // hundreds at a time, including ones already waiting to be uploaded.
    struct Request
    {
        int number;
        float priority;
    };
    std::vector<Request> requests;
    requests.reserve(wanted.size());
    for (const Piece &piece : wanted)
        requests.push_back({numberOf(piece), priorityOf(eye, piece, aim)});
    std::sort(requests.begin(), requests.end(), [](const Request &a, const Request &b) {
        return sooner(a.priority, a.number, b.priority, b.number);
    });
    for (const Request &request : requests)
        m_lastAsked.push_back(request.number);
    {
        std::lock_guard<std::mutex> hold(m_lock);
        m_queue.clear();
        for (auto it = requests.rbegin(); it != requests.rend(); ++it) // (the last first)
            if (!m_pending[static_cast<size_t>(it->number)])
                m_queue.push_back(pieceOf(it->number));
        if (m_queue.empty())
            return;
    }
    m_wake.notify_all();
}

bool Archipelago::idle()
{
    std::lock_guard<std::mutex> hold(m_lock);
    return m_queue.empty() && m_again.empty() && m_making == 0 && m_made.empty();
}

void Archipelago::work()
{
    for (;;)
    {
        Piece piece;
        {
            std::unique_lock<std::mutex> hold(m_lock);
            m_wake.wait(hold, [&] { return m_quit || !m_queue.empty() || !m_again.empty(); });
            if (m_quit)
                return;
            std::vector<Piece> &from = m_again.empty() ? m_queue : m_again;
            piece = from.back();
            from.pop_back();
            ++m_making;
            ++m_pending[static_cast<size_t>(numberOf(piece))];
        }
        Mesh mesh = make(piece);
        std::lock_guard<std::mutex> hold(m_lock);
        --m_making;
        m_made.push_back(std::move(mesh));
    }
}

Archipelago::Mesh Archipelago::make(const Piece &piece) const
{
    Mesh mesh;
    mesh.number = numberOf(piece);
    mesh.version = m_versions[static_cast<size_t>(mesh.number)];
    if (mesh.number == pieceCount() - 1)
    {
        mesh.chunk = lampMesh(bridgeBreaks());
        return mesh;
    }
    mesh.chunk = piece.level == 0
                     ? m_land.mesh(piece.cx + Realm::kFirstChunk, piece.cz + Realm::kFirstChunk)
                     : m_far.mesh(piece.level, piece.cx, piece.cz);
    // The unused fourth normal byte identifies the region of each lantern
    // (+) or window (-). Do this on the worker, per face, so a large piece
    // crossing a region boundary still responds to both regions.
    for (BlockMesh::Mesh *part : {&mesh.chunk.solid, &mesh.chunk.glass})
        for (const BlockMesh::Range &range : part->ranges)
        {
            if (range.texture != LandTextures::WINDOW &&
                range.texture != LandTextures::LANTERN_SMALL)
                continue;
            for (int i = range.first; i < range.first + range.count; i += 4)
            {
                auto *v = part->memory.data() + i;
                const int region = Realm::regionAt((v[0].pos[0] + v[2].pos[0]) * 0.5f,
                                                   (v[0].pos[2] + v[2].pos[2]) * 0.5f);
                const int tag = (region + 1) * (range.texture == LandTextures::WINDOW ? -1 : 1);
                for (int k = 0; k < 4; ++k)
                    v[k].normal[3] = static_cast<signed char>(tag);
            }
        }
    return mesh;
}

bool Archipelago::current(const Mesh &mesh, const float eye[3], const View *view) const
{
    if (mesh.version != m_versions[static_cast<size_t>(mesh.number)])
        return false;
    const Piece piece = pieceOf(mesh.number);
    if (piece.level >= kStreamed)
        return true;
    const Piece parent{piece.level + 1, piece.cx / 2, piece.cz / 2};
    return finer(eye, parent, split(parent) ? kStay : 1.0f) ||
           finer(aimOf(eye, view).ahead, parent);
}

void Archipelago::take(std::vector<Mesh> &meshes, size_t most)
{
    std::lock_guard<std::mutex> hold(m_lock);
    while (!m_made.empty() && meshes.size() < most)
    {
        Mesh &mesh = m_made.front();
        const size_t number = static_cast<size_t>(mesh.number);
        --m_pending[number];
        if (mesh.version == m_versions[number])
            meshes.push_back(std::move(mesh));
        m_made.pop_front();
    }
}

//************************************************************************
//
// * Asking after the blocks
//========================================================================
int Archipelago::blockAt(float x, float y, float z) const
{
    return m_ready ? m_land.blockAt(x, y, z) : static_cast<int>(AIR);
}

bool Archipelago::solidAt(float x, float y, float z) const
{
    const int b = blockAt(x, y, z);
    return b != AIR && b != WATER;
}

bool Archipelago::builtUp(float x, float y, float z) const
{
    return m_ready && m_land.building(x, y, z);
}

float Archipelago::ground(float x, float z) const
{
    return m_ready ? m_land.ground(x, z) : bareGround(x, z);
}

//************************************************************************
//
// * Making way for new track
//========================================================================
void Archipelago::setBridgeBreaks(uint32_t brokenMask)
{
    brokenMask &= kWeathered;
    const uint32_t delta = brokenMask ^ bridgeBreaks();
    if (!delta)
        return;
    std::vector<int> pieces;
    m_land.setBridgeBreaks(brokenMask, pieces);
    m_far.setBridgeBreaks(brokenMask);
    if (m_ready)
        for (const BridgePiece &piece : m_farBridges)
            if (piece.mask & delta)
                pieces.push_back(piece.number);
    if (std::any_of(seaLamps().begin(), seaLamps().end(),
                    [delta](const SeaLamp &lamp) { return (lamp.gap & delta) != 0; }))
        pieces.push_back(pieceCount() - 1);

    for (int number : pieces)
        ++m_versions[static_cast<size_t>(number)];
    if (m_ready)
    {
        m_bridgeEdits.insert(m_bridgeEdits.end(), pieces.begin(), pieces.end());
        std::sort(m_bridgeEdits.begin(), m_bridgeEdits.end());
        m_bridgeEdits.erase(std::unique(m_bridgeEdits.begin(), m_bridgeEdits.end()),
                            m_bridgeEdits.end());
    }
}

int Archipelago::carve(const std::vector<float> &path)
{
    if (!m_ready || path.size() < 3)
        return -1;
    std::vector<int> chunks;
    const int cut = m_land.cut(path, chunks);
    changed(chunks);
    return cut;
}

void Archipelago::restore(int cut)
{
    if (!m_ready || cut < 0)
        return;
    std::vector<int> chunks;
    m_land.restore(cut, chunks);
    changed(chunks);
}

void Archipelago::changed(const std::vector<int> &chunks)
{
    if (chunks.empty())
        return;
    {
        std::lock_guard<std::mutex> hold(m_lock);
        for (int number : chunks)
        {
            ++m_versions[static_cast<size_t>(number)];
            const Piece piece = pieceOf(number);
            const auto same = [&](const Piece &other) { return numberOf(other) == number; };
            m_again.erase(std::remove_if(m_again.begin(), m_again.end(), same), m_again.end());
            m_again.push_back(piece);
        }
    }
    m_wake.notify_all();
}

bool Archipelago::supports(const std::vector<float> &path, BlockMesh::PackedChunk &out,
                           const std::vector<float> &others)
{
    return m_trestles.supportsPacked(path, out, others);
}

/************************************************************************
     File:        VulkanScene.cpp

     Comment:     See VulkanScene.h.

*************************************************************************/
#include "VulkanScene.h"

#include "BlockMesh.h"
#include "LandGrid.h"
#include "LandMoving.h"
#include "MatrixMath.h"
#include "SeaPlan.h"
#include "TrackRenderer.H"
#include "TourShow.h"
#include "TrackSampling.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <thread>

namespace
{
// Step 10i: the island's pictures (and the trestles'), by LandTextures'
// numbers, as LandWorld::draw() uploads them: the texture pack's where it
// has one (LandWorld::setTexturePack).
std::vector<VulkanTerrain::Picture> islandPictures(const LandWorld &world)
{
    std::vector<VulkanTerrain::Picture> pictures(LandTextures::TEXTURE_COUNT);
    for (int t = 0; t < LandTextures::TEXTURE_COUNT; ++t)
    {
        pictures[static_cast<size_t>(t)].pixels = world.pictureOf(t);
        pictures[static_cast<size_t>(t)].repeat = LandTextures::repeatsVertically(t);
    }
    return pictures;
}

// ADR 0045: the leaves of the far land (Archipelago's levels 1 and up). One of
// its cells is a whole clump of leaves, so there is nothing to see through its
// holes but the sky behind the wood, which sparkled there. Their pictures
// again without holes, after the others: drawn, shadowed and traced as solid
// blocks, which costs less too. (The holes have the leaves' colour already:
// LandTextures' makeLeaves().)
const std::vector<unsigned int> &leafTextures()
{
    static const std::vector<unsigned int> leaves = [] {
        std::vector<unsigned int> all;
        for (int b = 1; b < Land::BLOCK_COUNT; ++b)
            if (Land::isLeafBlock(b))
                all.push_back(static_cast<unsigned int>(Land::textureOf(b, 0)));
        return all;
    }();
    return leaves;
}

std::vector<VulkanTerrain::Picture> islesPictures(const LandWorld &world)
{
    std::vector<VulkanTerrain::Picture> pictures = islandPictures(world);
    for (const unsigned int leaf : leafTextures())
    {
        VulkanTerrain::Picture closed = pictures[leaf];
        for (size_t alpha = 3; alpha < closed.pixels.size(); alpha += 4)
            closed.pixels[alpha] = 255;
        pictures.push_back(std::move(closed));
    }
    return pictures;
}

void closeLeaves(BlockMesh::PackedChunk &chunk)
{
    const std::vector<unsigned int> &leaves = leafTextures();
    for (BlockMesh::Range &range : chunk.solid.ranges)
        for (size_t i = 0; i < leaves.size(); ++i)
            if (range.texture == leaves[i])
            {
                range.texture = static_cast<unsigned int>(LandTextures::TEXTURE_COUNT + i);
                break;
            }
}

// Step 10b: the moving things' pictures, by LandWorld::movingPicture's
// numbers (step 10i: the texture pack's too, as for the island).
std::vector<VulkanTerrain::Picture> movingPictures(const LandWorld &world)
{
    std::vector<VulkanTerrain::Picture> pictures;
    for (int t = 0; t < LandWorld::kMovingTextures; ++t)
    {
        LandWorld::MovingPicture picture = world.movingPicture(t);
        VulkanTerrain::Picture vk;
        vk.pixels = std::move(picture.pixels);
        vk.repeat = picture.repeat;
        vk.crisp = picture.crisp;
        pictures.push_back(std::move(vk));
    }
    return pictures;
}

// The sea floor's (OceanWorld::pictures: the pack's too).
std::vector<VulkanTerrain::Picture> seaFloorPictures(const OceanWorld &ocean)
{
    std::vector<VulkanTerrain::Picture> pictures;
    for (OceanWorld::Picture &picture : ocean.pictures())
        pictures.push_back({std::move(picture.pixels), picture.repeat});
    return pictures;
}

// The track's (trackPictures: the pack's planks and iron).
VulkanRide::TrackPictures trackPicturesOf(const TexturePack::Pack *pack)
{
    VulkanRide::TrackPictures track;
    trackPictures(pack, track.wood, track.iron);
    return track;
}
} // namespace

bool VulkanScene::start(VulkanRenderer &renderer, const Setup &setup, std::string &error)
{
    choose(setup);
    return startPieces(renderer, error);
}

// What it has, and (step 10i) whose pictures (none: the built-in ones), as
// TrainView::setTexturePack() gives them to OpenGL's worlds.
void VulkanScene::choose(const Setup &setup)
{
    m_setup = setup;
    if (m_setup.archipelago)
        m_setup.seaFloor = false; // (its sea bed is land under water)
    m_pack = setup.pack;
    m_seaPiece.resetDlss();
    m_world.setTexturePack(m_pack);
    m_ocean.setTexturePack(m_pack);
    if (m_setup.archipelago && !m_isles)
    {
        m_isles = std::make_unique<Archipelago>();
        if (m_expedition.grade.on)
            m_isles->lighting = m_expedition.lighting;
    }
}

bool VulkanScene::startPieces(VulkanRenderer &renderer, std::string &error)
{
    const Setup &setup = m_setup;
    m_renderer = &renderer;
    for (VulkanRenderer::Mark *mark : {&m_sceneBegin, &m_sceneEnd, &m_shadowsBegin, &m_shadowsEnd})
        mark->setRenderer(&renderer);
    // step 10j: F3 lists the sea floor as the ocean, the trestles as the
    // supports (OpenGL's drawUnderwater, drawSupports)
    m_seaFloor.setPart(PerfStage::Ocean);
    m_trestles.setPart(PerfStage::Supports);
    m_trestles.setRide(true);
    if (m_cancel)
        return false; // (left before anything started)
    // The sun goes first: the terrain and the ride make pipelines with its
    // set and its maps' format. Without it they keep the fixed lights. The
    // sea after it, as it is lit by it (and without it there is none).
    std::string why;
    // (its maps at the Shadows level's sizes from the start)
    m_sun.setShadowSizes(setup.shadowFineSize, setup.shadowFarSize);
    if ((setup.island || setup.ride) && !m_sun.start(renderer, why))
        m_sunStatus = "No sun: " + why;
    if (!nextPiece(true))
    {
        stop();
        return false;
    }
    // step 10m (ADR 0030): a far train stamped on the cached coarse map, as
    // renderAdvancedFrame() has AdvancedLighting do
    m_sun.setStampFarTrain(true);
    m_sun.setBakeCloudShadows(true); // step 10n (ADR 0030), as OpenGL
    why.clear();
    // step 8d: the bubbles rise from the sea floor's vents (as OpenGL's)
    m_seaPiece.setBubbleSources(OceanWorld::bubbleSources());
    if (m_isles)
        m_seaPiece.setCoastArea(Archipelago::coastArea());
    if (m_sun.started() && !m_seaPiece.start(renderer, m_sun, why))
        m_seaStatus = "No sea: " + why;
    if (!nextPiece(true))
    {
        stop();
        return false;
    }
    VulkanSun *sun = m_sun.started() ? &m_sun : nullptr;
    // (the flat island has no trestles and nothing that moves)
    const bool scenery = setup.island && !setup.flat;
    // step 10h: the island (and what moves on it, as LandWorld::draw()
    // draws them together) is the floor the planar shadows fall on; the
    // trestles are objects, as drawStuff() draws them
    m_terrain.setFloor(true);
    m_movers.setFloor(true);
    m_seaFloor.setUnderFloor(); // (ADR 0032: with Lighting off, under the island)
    // step 10l (ADR 0029): the island's and the sea floor's solid blocks
    // drawn without their backs, as LandWorld::draw() and OceanWorld::draw()
    m_terrain.setCullSolidBacks(true);
    m_seaFloor.setCullSolidBacks(true);
    if (nextPiece(!setup.island ||
                  m_terrain.start(renderer, error, sun,
                                  m_isles ? islesPictures(m_world) : islandPictures(m_world))) &&
        nextPiece(!setup.ride ||
                  m_ride.start(renderer, error, sun, trackPicturesOf(m_pack.get()))) &&
        nextPiece(!scenery || !setup.ride ||
                  m_trestles.start(renderer, error, sun, islandPictures(m_world))) &&
        nextPiece(!scenery || m_movers.start(renderer, error, sun, movingPictures(m_world))))
    {
        m_started = true;
        return true;
    }
    stop(); // what did start, let go of again
    return false;
}

// One more of the pieces has `started` (for the loading screen); whether to
// go on to the next.
bool VulkanScene::nextPiece(bool started)
{
    ++m_pieces;
    return started && !m_cancel;
}

void VulkanScene::stop()
{
    m_seaPiece.stop(); // before the renderer: their objects belong to the device
    m_life.stop();
    m_seaFloor.stop();
    m_ride.stop();
    m_trestles.stop();
    m_movers.stop();
    m_terrain.stop();
    m_sun.stop(); // after the ones that draw into its maps
    m_travel = Travel();
    for (VulkanRenderer::Mark *mark : {&m_sceneBegin, &m_sceneEnd, &m_shadowsBegin, &m_shadowsEnd})
        mark->setRenderer(nullptr);
    m_renderer = nullptr;
}

//************************************************************************
//
// * Step 10i: a texture pack chosen while playing (nullptr: the built-in
//   pictures again), into every piece that has started, as
//   TrainView::setTexturePack() gives it to OpenGL's worlds and track
//========================================================================
bool VulkanScene::setTexturePack(std::shared_ptr<const TexturePack::Pack> pack, std::string &error)
{
    if (pack == m_pack)
        return true;
    m_pack = std::move(pack);
    m_still.forget();
    m_seaPiece.resetDlss();
    m_world.setTexturePack(m_pack);
    m_ocean.setTexturePack(m_pack);
    const bool scenery = m_setup.island && !m_setup.flat;
    std::string why;
    bool ok =
        (!m_setup.island ||
         m_terrain.setPictures(m_isles ? islesPictures(m_world) : islandPictures(m_world), why)) &&
        (!m_setup.ride || m_ride.setPictures(trackPicturesOf(m_pack.get()), why)) &&
        (!scenery || !m_setup.ride || m_trestles.setPictures(islandPictures(m_world), why)) &&
        (!scenery || m_movers.setPictures(movingPictures(m_world), why)) &&
        (!m_seaFloorStarted || m_seaFloor.setPictures(seaFloorPictures(m_ocean), why)) &&
        (!m_seaFloorStarted || m_life.setPictures(m_ocean.lifePictures(), why));
    if (!ok)
        error = "The texture pack could not go onto the card: " + why;
    return ok;
}

void VulkanScene::setTrack(const CTrack &track, TrackSplineType spline, bool adaptive)
{
    m_still.forget();
    if (m_isles)
    {
        // (a stretch at a time while the train runs: nothing is started
        // again for it, and it may not take long)
        m_track = track;
        m_spline = spline;
        ++m_railsVersion;
        std::string error;
        m_rideStatus.clear();
        if (!m_ride.setSidings(track.sidings, spline, adaptive, error))
            m_rideStatus = "No track: " + error;
        m_railSamples = m_ride.sidingSamples(false);
        m_uniformSamples = m_ride.sidingSamples(true);
        return;
    }
    m_seaPiece.resetDlss();
    m_track = track;
    m_spline = spline;
    TrackMesh mesh;
    mesh.update(track, spline, adaptive);
    m_railSamples = static_cast<int>(mesh.railSamples().size());
    m_uniformSamples = mesh.uniformSampleCount();
    std::string error;
    m_rideStatus.clear();
    if (!m_ride.setTrack(mesh, error))
        m_rideStatus = "No track: " + error;
    // a new track on the scenery stands on trestles of its own, from the
    // island's grid kept for it (before the island is done, build() does it)
    if (m_islandDone && m_setup.keepWorld)
        standTrack();
}

// Step 10a: the track's trestles stand on the scenery's grid; none on the
// flat island, or before the grid is there.
void VulkanScene::standTrack()
{
    std::vector<LandWorld::PackedChunk> trestles(1);
    std::string error;
    if (m_setup.flat || m_isles)
        return; // (not started; and the islands' go in with their pieces)
    if (!m_setup.ride || !m_world.supportsPacked(pathEveryUnit(m_track, m_spline), trestles[0]))
        trestles.clear();
    if (!m_trestles.upload(trestles, error) && m_islandStatus.empty())
        m_islandStatus = "No trestles: " + error;
}

float VulkanScene::islandProgress() const
{
    if (m_isles)
        return m_islandDone ? 1.0f : m_isles->progress();
    return m_islandDone ? 1.0f : m_world.progress(m_setup.flat);
}

bool VulkanScene::loadingSave() const
{
    if (m_isles)
        return !m_islandDone && m_isles->loadingSave();
    return !m_islandDone && m_world.loadingSave(m_setup.flat);
}

// Step 8c: the sea floor goes with the sea, so it is started (its pictures,
// its life) and built only once the sea is first shown: not at all with the
// water off. (ADR 0032: Lighting: Basic draws it too, in the fixed lights.)
bool VulkanScene::seaFloorWanted(const Frame &frame) const
{
    return m_setup.seaFloor && m_seaPiece.started() && frame.water;
}

void VulkanScene::startSeaFloor()
{
    m_seaFloorTried = true;
    std::string error;
    // (the creatures wear the texture pack's pictures, as OceanWorld's do)
    m_seaFloorStarted = m_seaFloor.start(*m_renderer, error, &m_sun, seaFloorPictures(m_ocean)) &&
                        m_life.start(*m_renderer, m_sun, error) &&
                        m_life.setPictures(m_ocean.lifePictures(), error);
    if (!m_seaFloorStarted)
    {
        m_seaFloor.stop(); // what did start, let go of again
        m_life.stop();
        m_seaFloorError = "No sea floor: " + error;
        m_seaFloorDone = true;
    }
}

//************************************************************************
//
// * ADR 0045: the islands in pieces
//========================================================================
namespace
{
// Room for the pieces round the camera (Archipelago::kReaches), the wide ones
// that always are there and the trestles: about 530 MB. That is what the
// heaviest place on the map needs, the woods by the tea terraces; the median
// is a third of it. A card without the room is given half, then a quarter, and
// sees each level less far (steerReach()). The most a draw takes: one chunk's
// faces of one texture.
constexpr size_t kStreamVertices = 12000000;
constexpr int kStreamQuads = 60000;
} // namespace

// What a piece still wants on its way to the card.
void VulkanScene::dress(Archipelago::Mesh &mesh) const
{
    if (Archipelago::pieceOf(mesh.number).level == 0)
        m_isles->land().tagSails(mesh.chunk);
    else
        closeLeaves(mesh.chunk);
}

bool VulkanScene::startIsles(std::string &error)
{
    if (!m_isles->prepare(m_cancel))
    {
        error = "the world was left while it loaded";
        return false;
    }
    m_extraShown.assign(static_cast<size_t>(kExtraPieces), 0);
    m_extraWaiting.clear();
    m_travel = Travel();
    m_streamRoom = kStreamVertices;
    while (!m_terrain.beginStream(m_streamRoom, m_isles->pieceCount() + kExtraPieces, kStreamQuads,
                                  error))
    {
        m_streamRoom /= 2;
        if (m_streamRoom < kStreamVertices / 4)
            return false;
        error.clear();
    }
    m_terrain.setRidePieces(m_isles->pieceCount());
    m_isles->setReach(m_reach = m_streamRoom == kStreamVertices ? 1.0f : 0.7f);
    const auto put = [&](std::vector<Archipelago::Mesh> meshes) {
        for (Archipelago::Mesh &mesh : meshes)
        {
            if (m_cancel)
                return false;
            dress(mesh);
            if (!m_terrain.putPiece(mesh.number, mesh.chunk) &&
                (!m_terrain.copyNow(error) || !m_terrain.putPiece(mesh.number, mesh.chunk)))
                return error.empty(); // (no room for more: what is there does)
        }
        return m_terrain.copyNow(error);
    };
    if (!put(m_isles->widePieces()) || !put(m_isles->piecesRound(m_firstEye)))
        return false;
    return true;
}

// How far out each level is shown, by the room there is: a little nearer in
// each frame in which it is nearly full, slowly out again where it is not.
void VulkanScene::steerReach()
{
    const float used = static_cast<float>(m_terrain.streamVerticesUsed()) /
                       static_cast<float>((std::max)(m_streamRoom, size_t(1)));
    if (used > 0.94f)
        m_reach -= 0.01f;
    else if (used < 0.8f)
        m_reach += 0.001f;
    m_reach = (std::max)(Archipelago::kLeastReach, (std::min)(1.0f, m_reach));
    m_isles->setReach(m_reach);
}

// Where the camera went since the last frame. Returns the seconds the pieces
// have to change places in, VulkanTerrain::kAtOnce after a cut to elsewhere.
float VulkanScene::follow(const Frame &frame)
{
    const auto now = std::chrono::steady_clock::now();
    Travel &last = m_travel;
    // The scene's own clock, so that a demo played in even steps comes out
    // the same; while that stands still (frozen, paused) the real one.
    float passed = frame.seconds - last.seconds;
    if (!(passed > 1e-4f && passed < 0.5f))
        passed = std::chrono::duration<float>(now - last.at).count();
    passed = std::clamp(passed, 0.0f, 0.1f);
    float moved[3];
    for (int k = 0; k < 3; ++k)
        moved[k] = frame.eye[k] - last.eye[k];
    // (no ride is as fast: another place, all of the picture new at once)
    const float far = std::hypot(moved[0], moved[1], moved[2]);
    const bool elsewhere = !last.known || far > (std::max)(60.0f, passed * 1000.0f);
    // Boarding or stepping off is a cut over a few units: no speed either.
    if (elsewhere || frame.cameraId != last.camera || far > passed * 1000.0f + 1.0f)
        std::fill(last.velocity, last.velocity + 3, 0.0f);
    else if (passed > 1e-4f)
        for (int k = 0; k < 3; ++k)
            last.velocity[k] +=
                (moved[k] / passed - last.velocity[k]) * (1.0f - std::exp(-10.0f * passed));
    std::copy(frame.eye, frame.eye + 3, last.eye);
    last.seconds = frame.seconds;
    last.camera = frame.cameraId;
    last.at = now;
    last.known = true;
    return elsewhere ? VulkanTerrain::kAtOnce : passed;
}

// The pieces for where the camera is: those far behind let go of, those the
// thread has made put on the card, and which are drawn.
void VulkanScene::streamIsles(const Frame &frame)
{
    if (!m_isles || !m_isles->ready())
        return;
    const float passed = follow(frame);
    const auto held = [this](int number) { return m_terrain.holdsPiece(number); };
    steerReach();
    // (from there down to 70%, or it would drop and ask for the same again)
    const size_t used = m_terrain.streamVerticesUsed();
    m_crowded = used > m_streamRoom / 10 * (m_crowded ? 7 : 8);
    Archipelago::View view;
    std::copy(frame.look, frame.look + 3, view.look);
    std::copy(m_travel.velocity, m_travel.velocity + 3, view.velocity);
    multiply(frame.projection, frame.view, view.glClip);
    view.hasClip = frame.pixelWidth > 0 && frame.pixelHeight > 0;
    view.prefetch = !m_crowded;

    // (trestles that found no room when they were laid)
    while (!m_extraWaiting.empty() &&
           putExtraPiece(m_extraWaiting.front().first, m_extraWaiting.front().second))
        m_extraWaiting.erase(m_extraWaiting.begin());
    const size_t first = m_newPieces.size();
    m_isles->take(m_newPieces, 32);
    for (size_t i = first; i < m_newPieces.size(); ++i)
        dress(m_newPieces[i]);
    // Discard late work after a jump or an edit. A piece already resident
    // can be a replacement after carving; it must be invalidated if stale.
    m_newPieces.erase(std::remove_if(m_newPieces.begin(), m_newPieces.end(),
                                     [&](const Archipelago::Mesh &mesh) {
                                         if (m_isles->current(mesh, frame.eye, &view))
                                             return false;
                                         // A stale replacement never removes the permanent
                                         // coarse fallback or the sea lamps.
                                         if (mesh.number < Archipelago::numberOf(
                                                               {Archipelago::kStreamed, 0, 0}) &&
                                             held(mesh.number))
                                             m_terrain.dropPiece(mesh.number);
                                         return true;
                                     }),
                      m_newPieces.end());
    m_isles->sortByNeed(m_newPieces, frame.eye, &view);
    size_t put = 0;
    while (put < m_newPieces.size() &&
           m_terrain.putPiece(m_newPieces[put].number, m_newPieces[put].chunk,
                              m_newPieces[put].need > kUrgent))
        ++put;
    m_newPieces.erase(m_newPieces.begin(), m_newPieces.begin() + static_cast<std::ptrdiff_t>(put));
    if (put == 0 && !m_newPieces.empty())
        std::rotate(m_newPieces.begin(), m_newPieces.begin() + 1, m_newPieces.end());
    const auto coming = [this](int number) {
        return std::any_of(m_newPieces.begin(), m_newPieces.end(),
                           [&](const Archipelago::Mesh &mesh) { return mesh.number == number; });
    };
    // Evict the hysteresis band first, before fragmentation can starve
    // incoming children. The actual cut and its parents stay resident.
    m_isles->choose(frame.eye, held, coming, m_shownPieces, m_droppedPieces,
                    m_crowded ? 1.0f : Archipelago::kKeep, &m_terrain.residents(), &view);
    for (int extra = 0; extra < kExtraPieces; ++extra)
        if (m_extraShown[static_cast<size_t>(extra)])
            m_shownPieces.push_back(m_isles->pieceCount() + extra);
    // (of what an edit changed nothing old may stay to be drawn again)
    for (int number : m_isles->outdated())
        m_terrain.dropPiece(number);
    m_terrain.showPieces(m_shownPieces, passed);
    // What is still giving way to others is asked about again next frame,
    // unless there is no room at all.
    const bool full = m_terrain.streamVerticesUsed() > m_streamRoom / 20 * 19;
    for (int number : m_droppedPieces)
        if (full || !m_terrain.pieceShown(number))
            m_terrain.dropPiece(number);
}

void VulkanScene::setExtraPiece(int number, const BlockMesh::PackedChunk &chunk)
{
    if (!m_isles || !m_islandDone || number < 0 || number >= kExtraPieces)
        return;
    m_extraWaiting.erase(std::remove_if(m_extraWaiting.begin(), m_extraWaiting.end(),
                                        [&](const auto &other) { return other.first == number; }),
                         m_extraWaiting.end());
    if (!putExtraPiece(number, chunk))
        m_extraWaiting.push_back({number, chunk}); // (streamIsles() tries again)
}

bool VulkanScene::putExtraPiece(int number, const BlockMesh::PackedChunk &chunk)
{
    if (!m_terrain.putPiece(m_isles->pieceCount() + number, chunk))
        return false;
    // (vines alone, without a post, are something to draw too)
    m_extraShown[static_cast<size_t>(number)] =
        chunk.solid.memory.empty() && chunk.plant.memory.empty() ? 0 : 1;
    return true;
}

bool VulkanScene::build(const Frame &frame, float seconds)
{
    if (!m_islandDone || (frame.water && !m_seaFloorDone))
        m_still.forget(); // (more of the world is on its way)
    // The island: handed over by the building thread a little each frame
    // (so the window keeps drawing), then copied to the card in one go.
    if (m_isles && !m_islandDone)
    {
        std::string error;
        m_islandStatus.clear();
        if (!startIsles(error))
            m_islandStatus = "No islands: " + error;
        else
            streamIsles(frame);
        m_islandDone = true;
    }
    else if (m_setup.island && !m_islandDone)
    {
        if (m_world.takePacked(m_setup.flat, seconds, m_packed))
        {
            std::string error;
            m_islandStatus.clear();
            if (!m_terrain.upload(m_packed, error))
                m_islandStatus = "No island: " + error;
            std::vector<LandWorld::PackedChunk>().swap(m_packed);
            // step 10a: the track's trestles stand on its grid, so they are
            // worked out before it is let go of (a failure kept after the
            // island's own, if any)
            standTrack();
            // step 10b: what moves keeps what it needs of the island
            if (!m_setup.flat) // (nothing moves on the flat island)
                m_moving = m_world.moving();
            if (!m_setup.keepWorld && !m_loading) // (else finishLoad())
                m_world.unload(m_setup.flat);     // its blocks are on the card now
            m_islandDone = true;
        }
        else
        {
            char text[64];
            std::snprintf(text, sizeof(text), "Building the island %.0f%%",
                          100.0f * m_world.progress(m_setup.flat));
            m_islandStatus = text;
        }
    }
    // Step 8c: the sea floor, the same way once its thread is done (while
    // the sea is shown).
    const bool seaFloor = seaFloorWanted(frame);
    if (seaFloor && !m_seaFloorTried)
        startSeaFloor();
    if (seaFloor && m_seaFloorStarted && !m_seaFloorDone)
    {
        std::vector<BlockMesh::PackedChunk> packed;
        if (m_ocean.takePacked(packed))
        {
            std::string error;
            m_seaFloorStatus.clear();
            if (!m_seaFloor.upload(packed, error))
                m_seaFloorError = "No sea floor: " + error;
            if (!m_setup.keepWorld && !m_loading)
                m_ocean.unload(); // its blocks are on the card now
            m_seaFloorDone = true;
        }
        else
        {
            char text[64];
            std::snprintf(text, sizeof(text), "Building the sea floor %.0f%%",
                          100.0f * m_ocean.progress());
            m_seaFloorStatus = text;
        }
    }
    return (!m_setup.island || m_islandDone) && (!seaFloor || m_seaFloorDone);
}

//************************************************************************
//
// * The whole world on a thread of its own (VulkanGame::loadWorld)
//========================================================================
void VulkanScene::beginLoad(const Order &order)
{
    choose(order.setup);
    m_loading = true;
    std::copy(order.frame.eye, order.frame.eye + 3, m_firstEye);
    if (m_setup.island && !m_isles)
        m_world.begin(m_setup.flat);
    if (m_setup.seaFloor && order.frame.water)
        m_ocean.begin();
}

bool VulkanScene::load(VulkanRenderer &renderer, const Order &order, std::string &error)
{
    if (!startPieces(renderer, error)) // (beginLoad() has chosen)
        return false;
    setTrack(order.track, order.spline, order.adaptive);
    nextPiece(true);
    const bool waits = m_setup.island; // (takePacked() waits for its thread)
    while (!m_cancel && !build(order.frame, 0.02f))
    {
        m_floorBuilt = m_ocean.progress();
        if (!waits || m_islandDone)
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    m_floorBuilt = 1.0f;
    nextPiece(true);
    // what frame() and the overlays' prepare() make the first time
    if (!m_cancel)
    {
        Frame first = order.frame;
        first.track = &order.track;
        // (the train's meshes are made the first time they are asked for)
        std::vector<TrainModel::Part> train;
        TrainModel::parts(order.track, order.spline, first.seconds, train);
        first.train = &train;
        first.points = nullptr;
        showRide(first);
        const auto ready = [&](const Frame &frame, int sample) {
            m_sun.setSample(sample);
            m_seaPiece.setSample(sample);
            useSettings(frame);
            placeMovers(frame);
            gatherPieces(frame);
            // (one that cannot be made is told by the frame, which tries again)
            if (!m_cancel)
                m_seaPiece.ready(order.window, OceanWorld::waterLevel());
        };
        // Path Tracing: what it draws with once the time is frozen, or the
        // game would stop for it there; then what the first frame wants.
        if (first.pathTracing && m_sun.canTrace())
        {
            Frame still = first;
            still.frozen = true;
            traceAll(still);
            ready(still, 1);
        }
        nextPiece(true);
        traceAll(first);
        ready(first, 0);
    }
    nextPiece(true);
    if (!m_cancel)
        return true;
    stop();
    error = "the world was left while it loaded";
    return false;
}

void VulkanScene::finishLoad()
{
    m_loading = false;
    if (m_setup.keepWorld || m_isles)
        return;
    m_world.unload(m_setup.flat);
    m_ocean.unload();
}

float VulkanScene::loadProgress() const
{
    if (!m_loading)
        return 1.0f;
    const float pieces = static_cast<float>(m_pieces.load()) / static_cast<float>(kPieces);
    return 0.5f * (m_setup.island ? islandProgress() : 1.0f) + 0.1f * m_floorBuilt +
           0.4f * (std::min)(1.0f, pieces);
}

const char *VulkanScene::loadStage() const
{
    // as a sandbox game says it: reading the save, making a new world, or
    // turning the blocks into something to draw; then what is still to do
    const float island = m_setup.island ? islandProgress() : 1.0f;
    if (island < 0.7f)
        return loadingSave() ? "Loading world" : "Generating terrain";
    if (!m_started)
        return "Preparing the graphics card";
    if (island < 1.0f)
        return "Building terrain";
    return m_floorBuilt < 1.0f ? "Building the sea floor" : "Preparing the graphics card";
}

const std::string &VulkanScene::buildStatus() const
{
    return !m_islandStatus.empty() || m_seaFloorStatus.empty() ? m_islandStatus : m_seaFloorStatus;
}

// Step 7: the sun's frame, as TrainView fills it for OpenGL (Lighting on,
// the headlight on as TrainView has it by default, step 10a): the hour, the
// casters' box (the island and the track), the shadow maps centred a
// little ahead of the camera, and the train for the coarse map. With the
// sea (step 8a) as renderAdvancedFrame() adds to it: the water's height,
// the camera above or below it; HDR colour whenever the sea's pictures are
// drawn (with Water, Bloom or SSAO on, step 9b).
LightingFrame VulkanScene::sunFrame(const Frame &in, bool riding, bool sea) const
{
    float length =
        std::sqrt(in.look[0] * in.look[0] + in.look[1] * in.look[1] + in.look[2] * in.look[2]);
    length = length > 0.0f ? length : 1.0f;
    if (in.lighting)
    {
        // TrainView's frame, with what renderAdvancedFrame() adds: the maps
        // centred a little ahead of the camera, the water's height and the
        // camera under it only with the sea (and never from Top), HDR with
        // the sea's pictures
        LightingFrame frame = *in.lighting;
        if (m_isles && m_expedition.grade.on)
            frame.rain = in.rain;
        frame.guideCue = in.show;
        if (m_isles) // the coarse map again when other pieces are shown
            frame.staticSceneKey ^=
                (m_terrain.streamVersion() * 64 + m_railsVersion) * 0x9e3779b97f4a7c15ull;
        frame.awakening = TourShow::awakening(frame.guideCue);
        frame.hasFocus = true;
        for (int k = 0; k < 3; ++k)
            frame.focus[k] = in.eye[k] + in.look[k] / length * kShadowReach * 0.55f;
        frame.hdr = m_post;
        if (sea && m_post)
        {
            frame.waterLevel = OceanWorld::waterLevel();
            frame.cameraUnderwater = !frame.orthographic && in.eye[1] < frame.waterLevel;
        }
        else
        {
            frame.waterLevel = -1e9f;
            frame.cameraUnderwater = false;
        }
        return frame;
    }
    LightingFrame frame;
    frame.timeOfDay = in.hour;
    frame.guideCue = in.show;
    frame.awakening = TourShow::awakening(frame.guideCue);
    frame.shadows = true;
    frame.headlight = true;
    frame.time = in.seconds;
    // step 8e: the rain greys the sky, the light and the haze (SunLight::
    // plan), and the sea takes it from there; step 9b: the wet ground darkens
    // and turns glossy (sun.frag), and is mirrored over (VulkanSea)
    frame.rain = in.rain;
    frame.wetness = in.wetness;
    // step 10c: the special materials, as TrainView has them by default
    // (Reflections Screen: traced on screen by the sea's pass, step 10d;
    // without the sea's pictures, or under the water, the sky)
    frame.materials = in.materials ? in.materials : &m_defaults;
    frame.materialReflections = static_cast<int>(Materials::Reflections::Screen);
    // What casts a shadow now: the island once it is on the card, the
    // track and the train while they are shown.
    const bool islandIn = m_setup.island && m_terrain.uploaded();
    const bool rideIn = riding && in.showRide;
    float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
    if (m_setup.island)
        LandWorld::shadowBounds(lo, hi);
    // step 8c: with the sea, the sea floor's too (the islet, ruins and
    // wreck), as TrainView adds them with Water on
    const bool seaFloorIn = sea && m_seaFloor.uploaded();
    if (seaFloorIn)
    {
        float seaLo[3], seaHi[3];
        OceanWorld::shadowBounds(seaLo, seaHi);
        for (int k = 0; k < 3; ++k)
        {
            lo[k] = (std::min)(lo[k], seaLo[k]);
            hi[k] = (std::max)(hi[k], seaHi[k]);
        }
    }
    if (rideIn)
        for (const ControlPoint &point : in.track->points)
        {
            const float c[3] = {point.pos.x, point.pos.y, point.pos.z};
            for (int k = 0; k < 3; ++k)
            {
                lo[k] = (std::min)(lo[k], c[k] - 6.0f);
                hi[k] = (std::max)(hi[k], c[k] + 6.0f);
            }
        }
    for (int k = 0; k < 3; ++k)
        if (lo[k] <= hi[k])
        {
            frame.casterMin[k] = lo[k];
            frame.casterMax[k] = hi[k];
        }
    // Their fingerprint: the coarse map is drawn again when the island
    // arrives or the ride is shown or hidden, even with the time stopped.
    frame.staticSceneKey = 4u | (seaFloorIn ? 8u : 0u) | (islandIn ? 2u : 0u) | (rideIn ? 1u : 0u);
    frame.hasFocus = true;
    for (int k = 0; k < 3; ++k)
        frame.focus[k] = in.eye[k] + in.look[k] / length * kShadowReach * 0.55f;
    frame.hasTrain = rideIn &&
                     TrainModel::shadowSphere(*in.track, m_spline, frame.trainCenter,
                                              frame.trainRadius, frame.trainKey) &&
                     TrainModel::pose(*in.track, m_spline, frame.trainPosition, frame.trainForward,
                                      frame.trainUp);
    if (sea)
    {
        frame.waterLevel = OceanWorld::waterLevel();
        frame.cameraUnderwater = in.eye[1] < frame.waterLevel;
    }
    frame.hdr = m_post;
    return frame;
}

// ADR 0037, stage 4: with Path Tracing and the time frozen, all that rays can
// do, while the camera moves too: what it stops on is lit alike.
void VulkanScene::traceAll(Frame &in)
{
    if (in.pathTracing && in.frozen)
        in.rayShadows = in.rayReflections = in.rayLight = true;
}

// ADR 0037, stage 4: which picture of an average this frame is (0: none),
// from everything the picture depends on. What the world is made of is not
// among it: setTrack(), setTexturePack() and the rest begin again themselves.
int VulkanScene::sampleOf(const Frame &in)
{
    // (not from above, where no rays are traced, nor while the control
    // points are shown, which are dragged about)
    // (nor when they cannot be averaged: one alone is all grain)
    const bool wanted = in.pathTracing && in.frozen && in.sun && m_sun.canTrace() &&
                        m_seaPiece.started() && m_seaPiece.averageError().empty() &&
                        in.pixelWidth > 0 && in.pixelHeight > 0 && in.points == nullptr &&
                        !m_stone && m_ripples.empty() && !SeaPlan::orthographic(in.projection);
    if (!wanted)
        return m_still.next(false, in.projection, in.view, {});
    const auto flag = [](bool on) { return on ? 1.0f : 0.0f; };
    std::vector<float> rest = {in.hour,
                               in.show,
                               in.seconds,
                               static_cast<float>(in.pixelWidth),
                               static_cast<float>(in.pixelHeight),
                               static_cast<float>(in.renderScale),
                               flag(in.water),
                               static_cast<float>(in.waves),
                               flag(in.skyMapped),
                               flag(in.showRide),
                               flag(in.train != nullptr),
                               flag(in.trestles),
                               flag(in.reflections.mirror),
                               static_cast<float>(in.reflections.divisor),
                               flag(in.reflections.screenSpace),
                               static_cast<float>(in.underwater.shaftSteps),
                               in.particles.share,
                               flag(in.clouds.drawn),
                               flag(in.clouds.fine),
                               in.rain,
                               in.wetness,
                               in.track ? in.track->trainU : 0.0f};
    if (in.materials)
        rest.push_back(static_cast<float>(in.materials->version()));
    if (m_isles) // (other pieces are shown, or change places: another picture)
    {
        rest.push_back(static_cast<float>(m_terrain.streamVersion() & 0xffffffu));
        rest.push_back(static_cast<float>(m_terrain.fadeStamp() & 0xffffffu));
    }
    if (in.lighting)
    {
        const LightingFrame &l = *in.lighting;
        rest.insert(rest.end(), {flag(l.shadows), flag(l.headlight), flag(l.materials != nullptr),
                                 static_cast<float>(l.materialReflections)});
        for (int part = 0; part < 4; ++part) // (16 bits of it a number)
            for (const uint64_t key : {l.trainKey, l.staticSceneKey})
                rest.push_back(static_cast<float>(key >> (part * 16) & 0xffffu));
    }
    return m_still.next(true, in.projection, in.view, rest);
}

void VulkanScene::setEraLook(const EraLayer::Look &look, float rain, float fog, float clouds,
                             float aurora, bool useEraGrading)
{
    if (!useEraGrading && !m_expedition.grade.on)
        return;
    m_expedition = {};
    if (useEraGrading)
    {
        auto &lighting = m_expedition.lighting;
        auto &grade = m_expedition.grade;
        grade.on = true;
        for (int i = 0; i < Realm::REGIONS; ++i)
        {
            const float glow = std::clamp(look.windowGlow[i], 0.0f, 1.0f);
            lighting.regionGlow[static_cast<size_t>(i)] = glow;
            lighting.windowEmission = (std::max)(lighting.windowEmission, glow);
            grade.warmth += glow;
            m_expedition.mechanismSpeed[static_cast<size_t>(i)] = look.mechanismSpeed[i];
        }
        // Continuous across region borders. Each pane still uses only its own region.
        grade.warmth /= Realm::REGIONS;
        m_expedition.rain = std::clamp(rain, 0.0f, 1.0f);
        grade.mist = 0.09f * (1.0f - grade.warmth) + 0.06f * m_expedition.rain +
                     0.12f * std::clamp(fog, 0.0f, 1.0f) + 0.04f * std::clamp(clouds, 0.0f, 1.0f);
        // (thicker than on any day of the journey: the test mode's)
        grade.mist += 0.9f * std::clamp(fog - 0.65f, 0.0f, 0.35f);
        grade.aurora = std::clamp(aurora, 0.0f, 1.0f);
        grade.shade = std::clamp(look.shade, 0.0f, 1.0f);
    }
    if (m_isles)
        m_isles->lighting = m_expedition.lighting;
}

void VulkanScene::dropStoneAt(float worldX, float worldZ, float strength)
{
    if (!(strength > 0) || !std::isfinite(worldX) || !std::isfinite(worldZ) ||
        m_ripples.size() >= 512)
        return;
    auto drop = WaterWaves::stone(worldX, worldZ);
    drop.strength *= (std::min)(strength, 1.0f);
    m_ripples.push_back(drop);
}

void VulkanScene::dropQueuedStone(const Frame &frame, const float viewProjection[16])
{
    float inverse[16];
    m_stone = false;
    if (frame.pixelWidth <= 0 || frame.pixelHeight <= 0 || !invert(viewProjection, inverse))
        return;
    // the pixel, or the middle of the picture when it is not over the window
    const bool over = m_stoneX >= 0.0 && m_stoneY >= 0.0;
    const double nx = over ? 2.0 * m_stoneX / frame.pixelWidth - 1.0 : 0.0;
    const double ny = over ? 1.0 - 2.0 * m_stoneY / frame.pixelHeight : 0.0;
    // the pixel at the near and the far plane (OpenGL's depth, -1 to 1)
    double ends[2][3];
    for (int e = 0; e < 2; ++e)
    {
        const double clip[4] = {nx, ny, e == 0 ? -1.0 : 1.0, 1.0};
        double p[4] = {0.0, 0.0, 0.0, 0.0};
        for (int r = 0; r < 4; ++r)
            for (int c = 0; c < 4; ++c)
                p[r] += static_cast<double>(inverse[c * 4 + r]) * clip[c];
        for (int k = 0; k < 3; ++k)
            ends[e][k] = p[3] != 0.0 ? p[k] / p[3] : 0.0;
    }
    const double direction[3] = {ends[1][0] - ends[0][0], ends[1][1] - ends[0][1],
                                 ends[1][2] - ends[0][2]};
    float x = 0.0f, z = 0.0f;
    if (WaterWaves::hitWater(ends[0], direction, OceanWorld::waterLevel(), x, z))
        m_seaPiece.addDrop(WaterWaves::stone(x, z));
}

// The settings into the pieces they belong to, and what is drawn with them.
void VulkanScene::useSettings(const Frame &in)
{
    m_sun.setOn(in.sun);
    // Video Settings > Shadows: the maps made again at another level's
    // sizes, before the sea is asked whether it draws (it needs the sun)
    if (m_sun.started())
        m_sun.setShadowSizes(in.shadowFineSize, in.shadowFarSize);
    m_sun.setCloudShadows(in.clouds.drawn); // Clouds Off: no cloud shadows
    m_seaPiece.setOn(in.water);
    m_seaPiece.setBloom(in.bloom);
    m_seaPiece.setGodRays(in.godRays);
    m_seaPiece.setSsao(in.ssao);
    m_seaPiece.setWaterDetail(in.reflections, in.underwater);
    m_seaPiece.setEffectDetail(in.ssaoPlan, in.particles, in.clouds);
    m_seaPiece.setRenderScale(in.renderScale);
    const int temporal =
        in.dlss ? in.dlss : (in.frameGeneration && !in.frozen ? VulkanDlss::motionOnly : 0);
    m_seaPiece.setDlss(in.sun ? temporal : 0, in.cameraId);
    m_seaPiece.setWaves(in.waves);
    m_seaPiece.setSkyMapped(in.skyMapped);
    // the sea's pictures (with Water, Bloom or SSAO: step 9b), and the sea
    // in them; both need the sun
    m_post = m_seaPiece.on();
    m_sea = m_seaPiece.water();
    m_under = m_sea && m_seaFloorStarted;
}

// The track, the train and the points into the ride; true when there is a
// track to ride, shown or not.
bool VulkanScene::showRide(const Frame &in)
{
    const bool riding = m_setup.ride && in.track && in.track->points.size() >= 4;
    m_rideShown = riding && in.showRide;
    if (m_setup.ride)
    {
        // the track and the train only while shown; the control points
        // with a track of any length, shown or not (they cast no shadow)
        m_ride.showTrack(m_rideShown);
        m_ride.setShow(in.show);
        m_ride.setTrain(m_rideShown && in.train ? *in.train : std::vector<TrainModel::Part>());
        m_ride.setPoints(in.points ? *in.points : std::vector<TrainModel::Part>());
    }
    return riding;
}

// Step 10b: where the moving things are now, on the run's clock, as
// LandWorld::draw is given it.
void VulkanScene::placeMovers(const Frame &in)
{
    if (!m_moving && !m_isles)
        return;
    // Integrate the speed. Multiplying absolute time would make a mill
    // jump backwards on stopping, then race through its entire idle time.
    const float speed = m_expedition.mechanismSpeed[Realm::GLIMMER];
    if (!m_expedition.grade.on)
        m_mechanismTime = in.seconds;
    else if (m_lastMotion < 0 || in.seconds < m_lastMotion)
        m_mechanismTime = in.seconds * speed;
    else
        m_mechanismTime += (in.seconds - m_lastMotion) * speed;
    m_lastMotion = in.seconds;
    if (m_isles)
    {
        // All four south-facing mills are in Glimmer. Their blades are
        // already part of the streamed blocks, including the reflection.
        const auto &mills = m_isles->land().mills();
        const float angle = m_expedition.grade.on ? 0.38f * m_mechanismTime : 0;
        for (size_t i = 0; i < mills.size() && i < 4; ++i)
            m_terrain.setMill(i, Land::centerOf(mills[i].x), Land::centerOf(mills[i].y), angle);
        return;
    }
    Land::movingPacked(*m_moving, in.seconds, m_movingNow, in.show, m_mechanismTime);
    m_movers.setMoving(m_movingNow);
}

// What casts a shadow (into the sun's maps, and for its rays), and what the
// sea draws in its pictures, in order.
void VulkanScene::gatherPieces(const Frame &in)
{
    VulkanTerrain *trestles =
        m_rideShown && in.trestles && m_trestles.uploaded() ? &m_trestles : nullptr;
    VulkanTerrain *movers = m_movers.uploaded() ? &m_movers : nullptr;
    m_sun.setCasters(
        {&m_terrain, trestles, m_rideShown ? &m_ride : nullptr, m_under ? &m_seaFloor : nullptr},
        m_under ? &m_life : nullptr);
    // ADR 0037: what is not a shape for rays yet made one, once all are known
    // (what moves, the animals and the fish, is in no shadow map: for rays
    // only, and the fish for their shadows only)
    m_sun.setRayMovers({movers, m_under && in.rayShadows ? &m_life : nullptr});
    m_sun.setRayShadows(in.rayShadows && in.sun);
    m_sun.setRayLight(in.rayLight && in.sun);
    m_seaPiece.setRayReflections(in.rayReflections);
    // (no scene for them where nothing mirrors, or the sea could not make
    // their pipelines: the materials are then lit as without them. While it
    // loads the materials are not known yet: made ready for them)
    m_sun.setRayReflections(in.rayReflections && in.sun && m_seaPiece.rayError().empty() &&
                            (m_loading || in.reflections.mirror || m_sun.materialsMirror()));
    m_sun.readyRays(m_loading);
    // OpenGL's order: drawGround() (the island, what moves on it),
    // drawUnderwater() (the sea floor, its life), the sky (step 10n: only
    // where these four left the far depth), then drawObjects()
    const bool ride = m_rideShown || (m_setup.ride && m_ride.hasPoints());
    m_seaPiece.setDrawers({&m_terrain, movers, m_under ? &m_seaFloor : nullptr,
                           m_under ? &m_life : nullptr, trestles, ride ? &m_ride : nullptr},
                          4);
}

std::vector<VulkanRenderer::Overlay *> VulkanScene::frame(const Frame &given,
                                                          VulkanRenderer::Overlay *gui)
{
    Frame in = given;
    // ADR 0037, stage 4
    const int sample = sampleOf(given);
    m_sun.setSample(sample);
    m_seaPiece.setSample(sample);
    traceAll(in);
    if (sample > 0)
    {
        std::memcpy(in.projection, m_still.projection(), sizeof(in.projection));
        std::memcpy(in.view, m_still.view(), sizeof(in.view));
        // (a pixel of the scene's picture, which Render Scale makes smaller)
        StillPicture::shift(sample, RenderPlan::renderSize(in.pixelWidth, in.renderScale),
                            RenderPlan::renderSize(in.pixelHeight, in.renderScale), in.projection);
    }
    if (m_isles)
    {
        streamIsles(in);
        m_terrain.setRegionGlow(m_isles->lighting.regionGlow, m_isles->lighting.windowEmission);
        m_seaPiece.setEraGrade(m_expedition.grade);
        m_seaPiece.setWake(m_expedition.wake(in.wake));
        if (m_expedition.grade.on)
            in.rain = m_expedition.rain;
    }
    const bool riding = showRide(in);
    float viewProjection[16];
    multiply(in.projection, in.view, viewProjection);
    // (the Top camera has the one light, as TrainView's drawFrame() sets it)
    BlockMesh::Lights lights = BlockMesh::basicLights(SeaPlan::orthographic(in.projection));
    // (phase 3e: and the headlight with them, without the sun)
    if (!in.sun)
        lights.spot = in.headlight;
    if (m_terrain.uploaded())
        m_terrain.set(viewProjection, lights);
    if (m_trestles.uploaded())
        m_trestles.set(viewProjection, lights);
    m_ride.set(viewProjection, lights);
    useSettings(in);
    if (m_sea && m_stone)
        dropQueuedStone(in, viewProjection);
    // Step 8e: with the wave equation, the train where it runs through the
    // sea and the rain's drops round the camera stir its grid
    // (TrainView::stirWater).
    if (m_sea)
    {
        if (WaterWaves::usesGrid(in.waves))
        {
            for (const auto &ripple : m_ripples)
                m_seaPiece.addDrop(ripple);
            m_drops += static_cast<int>(m_ripples.size());
        }
        std::vector<float> vehicles;
        if (riding && in.showRide && WaterWaves::usesGrid(in.waves))
            TrainModel::vehiclePositions(*in.track, m_spline, vehicles);
        const float camera[2] = {in.eye[0], in.eye[2]};
        std::vector<WaterWaves::Drop> drops;
        m_stir.update(in.seconds, in.waves, vehicles, OceanWorld::waterLevel(), in.rain, camera,
                      drops);
        for (const WaterWaves::Drop &drop : drops)
            m_seaPiece.addDrop(drop);
        m_drops += static_cast<int>(drops.size());
    }
    m_ripples.clear(); // (not kept for when the sea is shown again)
    if (m_sun.on())
    {
        LightingFrame light = sunFrame(in, riding, m_sea);
        if (m_isles && m_sea)
            SeaPlan::setTunnel(light, in.eye,
                               (m_isles->bridgeBreaks() & Archipelago::kOvergrown) != 0);
        m_sun.set(light, in.eye);
    }
    if (m_post)
        m_seaPiece.set(in.projection, in.view, OceanWorld::waterLevel(), in.seconds);
    if (m_seaFloor.uploaded())
        m_seaFloor.set(viewProjection, lights);
    m_life.set(in.seconds, in.show);
    placeMovers(in);
    if (m_moving)
        m_movers.set(viewProjection, lights);
    // the sun's shadow maps first (VulkanSun::prepare), then the island,
    // the ride in it (the depth buffer sorts them out), then the interface
    // over both. With the sea, it draws the island and the ride itself, into
    // its own pictures (VulkanSea::prepare), and its last pass puts them
    // into the window.
    // Step 8c: with the sea, the sea floor casts shadows after the island
    // and the ride, and is drawn after the island and before the ride, with
    // its life (OpenGL's drawUnderwater()).
    // Step 10a: the trestles with the ride, after the island (as
    // TrainView's drawSupports()).
    // Step 10b: what moves right after the island, as LandWorld::draw()
    // draws it, in the reflection too; it is not drawn into the shadow
    // maps (OpenGL's shadow pass leaves it out).
    // (drawn for the control points alone too: then it casts nothing, and
    // the trestles stay with the track)
    VulkanRenderer::Overlay *ride =
        m_rideShown || (m_setup.ride && m_ride.hasPoints()) ? &m_ride : nullptr;
    VulkanTerrain *trestles =
        m_rideShown && in.trestles && m_trestles.uploaded() ? &m_trestles : nullptr;
    VulkanTerrain *movers = m_movers.uploaded() ? &m_movers : nullptr;
    gatherPieces(in);
    if (m_post)
        return {&m_copies, &m_sun, &m_seaPiece, gui};
    // step 10e: the glass and the water on land last, blended over
    // everything solid (TrainView's order)
    // Step 10h, Lighting off (ClassicFrame.h): the Fly camera's horizon
    // first, under everything; the planar shadows after everything, as
    // drawFrame() draws them after drawStuff().
    const bool basic = !m_sun.on();
    VulkanRenderer::Overlay *horizon =
        basic && m_setup.ride && in.horizon ? &m_ride.horizon() : nullptr;
    VulkanRenderer::Overlay *shadows =
        basic && m_rideShown && in.planarShadows ? &m_ride.planarShadows() : nullptr;
    // ADR 0032 (ClassicFrame::seaWanted): with Water, the sea floor in the
    // fixed lights after the island (its fish need the sun), and the sea's
    // plane after everything see-through, as drawFrame() draws them
    const bool classicSea = basic && in.water && m_setup.ride;
    VulkanTerrain *seaFloor =
        classicSea && m_seaFloorStarted && m_seaFloor.uploaded() ? &m_seaFloor : nullptr;
    VulkanRenderer::Overlay *seaPlane =
        classicSea ? &m_ride.classicSea(OceanWorld::waterLevel()) : nullptr;
    // phase 3e: the rain last of all, over the planar shadows, as drawFrame()
    VulkanRenderer::Overlay *rain = basic && m_setup.ride && in.rainLines && !in.rainLines->empty()
                                        ? &m_ride.classicRain(*in.rainLines)
                                        : nullptr;
    // (F3, step 10j: the phases as TrainView's drawFrame() times them)
    return {&m_copies,
            &m_sun,
            &m_sceneBegin,
            horizon,
            &m_terrain,
            movers,
            seaFloor,
            trestles,
            ride,
            &m_terrain.seeThrough(),
            seaPlane,
            &m_sceneEnd,
            shadows ? &m_shadowsBegin : nullptr,
            shadows,
            shadows ? &m_shadowsEnd : nullptr,
            rain,
            gui};
}

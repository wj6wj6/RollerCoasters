/************************************************************************
     File:        LandWorld.h

     Comment:     The island the ride tours, built from 2.5 unit blocks
                  like a sandbox game world:

                  * a snow mountain the ride spirals up on a ledge, with
                    a spruce forest on its lower slopes and a stream that
                    steps down its west side into the sea in columns of
                    still, see-through water blocks,
                  * badlands with banded clay and a canyon cut down to
                    sea level, so the sea (and its reflections) fills it;
                    a pond on the plateau spills into it as a waterfall,
                  * a volcano with a lava lake in its crater and lava
                    rivers running down to the shore,
                  * rocky crags with ore in the stone and a mine tunnel
                    lit by lanterns and crystals,
                  * meadows with oak, birch and cherry trees, flowers and
                    tall grass, a pond, giant mushrooms, a village with a
                    windmill and a wheat field, and grazing animals,
                  * a floating island with a waterfall, and hot-air
                    balloons.

                  The blocks are carved away around the demo ride
                  (OceanWorld::demoTrack()) for all three spline types,
                  which gives cuttings, ledges and tunnels; see
                  rideObstructions(). Where the track is in the air,
                  drawSupports() stands it on wooden trestles.

                  Built once into vertex buffers (BlockMesh) with the same baked
                  lighting as OceanWorld: sky light that fades in tunnels,
                  the glow of lava, lanterns and crystals, and ambient
                  occlusion in the corners. Everything that moves (windmill,
                  animals, balloons) is drawn every frame from boxes. The
                  clouds are the sky's (PostEffects).

                  The flat variant is the plain grass island the track
                  editor works on: level ground and a few trees.

*************************************************************************/
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "BlockMesh.h"
#include "LandTextures.h"
#include "Mobs.h"
#include "PixelArt.h"

namespace TexturePack
{
class Pack;
}

class Frustum;

namespace Land
{
struct Grid; // LandGrid.h
}

class LandWorld
{
  public:
    // Which scenery it holds: the Grand Tour's island, or one of the others
    // of Light the Archipelago, in coordinates of its own (Archipelago.h puts
    // it in its place in the sea). In Isles::Which's order.
    enum class Isle
    {
        Home,
        Storm,
        Frost,
        Ember,
        Canyon,
        Elder
    };
    explicit LandWorld(Isle isle = Isle::Home);
    ~LandWorld();

    // Call when the OpenGL context was recreated: the old names are gone.
    // The blocks are kept; only their vertex buffers are made again.
    void releaseResources();

    // Let go of one island altogether, its blocks and its vertex buffers
    // (deleted in the current context), as a block game unloads a world it
    // has left. The next prepare() reads it from its save again.
    void unload(bool flat);
    bool loaded(bool flat) const;

    // Starts building the island on a thread of its own, if it is neither
    // there nor being built: what prepare() and takePacked() do first, for a
    // caller with other work to do meanwhile (VulkanScene::beginLoad).
    void begin(bool flat);

    // Gets the island ready to draw without holding up the window: the
    // first call starts building it on a thread of its own (the scenery
    // takes a second or two, many more in a Debug build); each call then
    // turns what is built into vertex buffers for up to the given seconds.
    // True once it is all ready. draw() builds whatever is left at once.
    bool prepare(bool flat, float seconds);

    // For a renderer without OpenGL (VulkanTerrain, step 5 of the move to
    // Vulkan): the island's chunks as packed meshes in memory, a range's
    // texture being its LandTextures number. Like prepare(): the first
    // call starts the build on its thread, each call hands over what is
    // meshed by then (waiting up to `seconds` for more), and it is true
    // once every chunk has been handed over. No OpenGL; use one LandWorld
    // either for this or for drawing, not both.
    using PackedChunk = BlockMesh::PackedChunk;

    // For a map of several islands (Archipelago), which has chunks meshed as
    // they are wanted instead of all of them: beginGrid() makes the scenery's
    // blocks (or reads their save) on a thread and stops there; once
    // gridReady(), grid() is there to be read (and changed: the tunnels of
    // new track), and meshChunk() gives one chunk as takePacked() would have,
    // empty when nothing is in it. Any thread may mesh while none changes it.
    void beginGrid();
    bool gridReady() const;
    Land::Grid &grid();
    const Land::Grid &grid() const;
    // cx, cz: which chunk, from 0 (kChunksX, kChunksZ of LandScene.h)
    PackedChunk meshChunk(int cx, int cz) const;
    bool takePacked(bool flat, float seconds, std::vector<PackedChunk> &chunks);

    // How far the island is from ready, 0..1, for a loading screen (which
    // may ask from another thread than takePacked()'s, once begin() is done).
    float progress(bool flat) const;

    // True while the island is being read from its save (WorldSave.h)
    // rather than generated.
    bool loadingSave(bool flat) const;

    // Draws the island. flat: the level editor island instead of the
    // scenery. shadowPass: only the solid blocks, for the shadow map.
    // time (seconds) moves the water and the animals.
    void draw(bool flat, bool shadowPass, float time, float show = -1);

    // The see-through water blocks (streams, falls, ponds). Call after
    // everything else is drawn, outside the shadow pass: they are blended
    // over what is behind them.
    void drawWater(bool flat);

    // The same water's faces only (no textures, colour or blending), for a
    // caller that draws them with its own shader: the sea's (PostEffects).
    void drawWaterSurface(bool flat);
    // Would drawWaterSurface() draw anything for the current OpenGL
    // matrices: is some pond, stream or fall's box in view? The post
    // effects copy the whole picture for that water only when it is.
    bool waterInView(bool flat) const;
    // May `eye` be in that water (BlockMesh::maybeInWater)?
    bool waterRound(bool flat, const float eye[3]) const;
    // The see-through glass only, as drawWater() draws it, for when the
    // water is drawn with drawWaterSurface().
    void drawGlass(bool flat);

    // Stands the track on wooden trestles, one every 16 units along it
    // wherever it is above the water and well above the ground; off the
    // island the posts go down to the sea bed. path: points along the whole
    // track about a unit apart, x, y, z for each. The trestles are worked
    // out again only when the path changes.
    void drawSupports(const std::vector<float> &path, bool shadowPass);

    // The same trestles as one packed mesh in memory (its solid), for a
    // renderer without OpenGL (step 10a of the move to Vulkan), a range's
    // texture being its LandTextures number, as takePacked() gives them.
    // False, with nothing set, until the scenery's grid is complete (they
    // stand on it) or when there are none. Like takePacked(), for a
    // LandWorld that is not drawn with OpenGL (drawSupports() would plan
    // and build its own again after it).
    // (`others`: more track below or above, which gets none here but whose
    // room their posts keep out of)
    bool supportsPacked(const std::vector<float> &path, PackedChunk &out,
                        const std::vector<float> &others = {});

    // Step 10b of the move to Vulkan: what moves on the scenery island (the
    // windmill's sails, the animals, the hot-air balloons, the cherry
    // petals), as quads both renderers draw. What they need of the island
    // (where the windmill, the grove and the animals are, the ground under
    // each animal) is copied out of it, so a renderer can keep drawing them
    // after the island's blocks are let go. Null until the scenery's grid is
    // complete. No OpenGL.
    struct Moving;
    std::shared_ptr<const Moving> moving();
    // Where they all are at `time` (seconds), as one packed mesh (its
    // solid) in world space; a range's texture is one of the numbers below.
    // The box round them in lo and hi. No OpenGL.
    static void movingPacked(const Moving &moving, float time, PackedChunk &out, float show = -1);
    // The textures' numbers: LandTextures' own, then the animals' skins
    // (kMovingSkins + Mobs::Skin), then plain white (the petals, the
    // burner's flame), kMovingTextures in all.
    static const int kMovingSkins = LandTextures::TEXTURE_COUNT;
    static const int kMovingWhite = kMovingSkins + Mobs::SKIN_COUNT;
    static const int kMovingTextures = kMovingWhite + 1;
    // A texture's picture, as OpenGL is given it (the texture pack's where
    // it has one): square RGBA; whether it wraps down as well as across;
    // and crisp: the skins' nearest texel, no mip levels, clamped both ways.
    struct MovingPicture
    {
        PixelArt::Image pixels;
        bool repeat = false;
        bool crisp = false;
    };
    MovingPicture movingPicture(int texture) const;
    // Step 10i: an island texture's picture (LandTextures number), as
    // draw() uploads it: the texture pack's where it has one
    // (setTexturePack), else the built-in one. Vulkan's island and
    // trestles are given the same.
    PixelArt::Image pictureOf(int texture) const;

    // How many chunks of the island the last draw() drew (the others were
    // out of view).
    int chunksDrawn() const
    {
        return m_chunksDrawn;
    }

    // Swaps the island's textures for a texture pack's, where it has them
    // (nullptr: all built in). Takes effect at the next draw().
    void setTexturePack(std::shared_ptr<const TexturePack::Pack> pack);

    // A box around the blocks that cast shadows.
    static void shadowBounds(float lo[3], float hi[3]);

    // Is there a block (not water) at (x, y, z) of the scenery's or the flat
    // island's grid? False until that grid is complete, and outside the grid
    // (below its lowest layer the sea floor is OceanWorld's). For keeping
    // the Chase camera out of the rock.
    bool solidAt(bool flat, float x, float y, float z) const;

    // For tests: how many of the given points (x, y, z for each, a path the
    // train follows) have a block or a plant within the train's reach. The
    // demo ride gives 0 for every spline type.
    static int rideObstructions(const std::vector<float> &path);

    // For tests: how many water blocks lie near the given path (x, y, z for
    // each point): within 6 units sideways, from 6 below to 10 above, so
    // beside, under or over the track. The demo ride gives 0.
    static int waterNearRide(const std::vector<float> &path);

    // For tests: the scenery's landmarks as they were built, one name each
    // ("house" for each of the village's houses; "camp", "church",
    // "windmill", ...). A landmark left out for want of room (a building
    // moved onto the ground another needed) is missing from it.
    static std::vector<std::string> landmarks();

  private:
    struct Trestle
    {
        float x, z, yaw; // centre under the track, and which way it runs
        float top;       // the bottom of the sleepers
        float foot[2];   // across the track, where each post meets the ground
        float ground[2]; // and how high that ground is
        bool post[2];    // a post would pass through other track: left out
    };
    float postGround(float x, float z, float from) const;
    float seaBed(float x, float z) const; // off this island
    bool onLand(int bx, int bz) const;    // ... or on it
    int biomeAt(float x, float z) const;
    Isle m_isle;
    void planSupports(const std::vector<float> &path);
    struct TrestleRuns;    // which trestles stand together, and where the lanterns hang
    struct DressedTrestle; // one trestle and its parts
    float vineRoom(const float at[3]) const;
    void addSleeperVines(BlockMesh::Batches &batches) const;
    BlockMesh::Batches supportBatches() const;
    std::vector<Trestle> m_trestles;
    std::vector<float> m_supportPath;
    std::vector<float> m_supportOthers; // more track to keep out of the way of
    struct Supports;                    // their mesh
    std::unique_ptr<Supports> m_supports;

    struct Scene;
    static void buildScene(Scene &scene, bool flat);
    Scene &scene(bool flat);
    // the moving things with OpenGL, from movingPacked()'s mesh, made again
    // only for another time (the reflection draws the same as the view)
    void drawMoving(float time, float show);
    std::shared_ptr<const Moving> m_moving;
    PackedChunk m_movingMesh;
    float m_movingTime = -1.0f, m_movingShow = -1.0f;
    bool m_movingBuilt = false;

    std::unique_ptr<Scene> m_scenery;
    std::unique_ptr<Scene> m_flat;
    // drawWater() and drawGlass(): the glass, and the water as well
    void drawSeeThrough(bool flat, bool withWater);

    std::vector<unsigned int> m_textures;
    std::shared_ptr<const TexturePack::Pack> m_pack;
    bool m_texturesStale = false;
    // the animals' pictures, uploaded when first drawn and for a new pack
    Mobs::Skins m_mobSkins;
    bool m_mobsStale = true;
    void uploadMobSkins();
    // a skin's picture: the pack's, or the built-in one
    Mobs::Picture skinPicture(int skin) const;
    int m_chunksDrawn = 0;
    // the chunk meshes a pass draws, handed to the island's Arena at once
    std::vector<const BlockMesh::Mesh *> m_visible;
};

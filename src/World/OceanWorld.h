/************************************************************************
     File:        OceanWorld.h

     Comment:     The blocky sea floor around the island and everything on
                  it, for the underwater ride:

                  * terraced sand and stone sea bed that drops from a
                    shallow shelf by the island to deep water,
                  * rocky outcrops, arches and spires,
                  * coral reefs with branching coral trees and giant clams,
                    a kelp forest, sea grass, anemones and starfish,
                  * the ruins of a sunken colonnade with lamp-lit gates
                    and a stepped temple,
                  * a wrecked ship with gold in its hold,
                  * a rocky islet with a long tunnel through it, lit only
                    by glowing crystals,
                  * ring gates where the ride dives and where it surfaces,
                  * sea life, all of it a block game's: fish roaming the
                    reefs and the sand, each alone on its own way,
                    turtles, squid, glow squid and leaping dolphins.

                  The world is a grid of 5 x 5 x 5 blocks. It is built once
                  into vertex buffers (BlockMesh), with Minecraft-like smooth lighting
                  baked into the vertices: sky light fades inside the
                  tunnel and under overhangs, crystals light their
                  surroundings, and corners get ambient occlusion. All
                  textures are pixel art generated in code: the blocks
                  32 x 32 in the island's style (LandTextures), the
                  plants 16 x 16.

                  The extra lighting data goes to the shader through
                  texture unit 1's coordinate (see AdvancedLighting):
                  x = glow, y = sway, z = crystal light, w = sky light.

                  demoTrack() returns a ride that dives off the island,
                  passes the reef, the kelp, the ruins and the wreck, runs
                  through the tunnel and climbs back out, and then tours
                  the island (LandWorld). Blocks are carved away around
                  that ride and plants keep clear of it, for all three
                  spline types (see rideObstructions()).

*************************************************************************/
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "BlockMesh.h"
#include "SeaCreatures.h"

namespace TexturePack
{
class Pack;
}

class OceanWorld
{
  public:
    OceanWorld();
    ~OceanWorld();

    // Call when the OpenGL context was recreated: the old names are gone.
    void releaseResources();

    // Let go of the sea floor altogether (its vertex buffers are deleted in
    // the current context); the next prepare() reads it from its save again.
    void unload();
    bool loaded() const
    {
        return m_built || m_build != nullptr;
    }

    // Starts building the sea floor on a thread of its own, if it is neither
    // there nor being built (as LandWorld::begin).
    void begin();

    // Gets the sea floor ready to draw without holding up the window: the
    // first call starts building it on a thread of its own (or reading it
    // from its save, WorldSave.h); the call after it is built makes the
    // vertex buffers. True once it is all ready. draw() waits for whatever
    // is left.
    bool prepare();

    // How far the sea floor is from ready, 0..1, for a loading screen.
    float progress() const;

    // Draws the sea floor and everything on it. shadowPass: only the solid
    // blocks, for the shadow map. time (seconds) moves the fish; the passes
    // of one frame should give the same time, so the sea life is worked out
    // once (drawSeaLife). clipBelowY: the pass shows nothing below this
    // height (the mirrored picture for the water, whose light shader clips
    // away everything under the water, LightingFrame::clipBelowY), so what
    // lies wholly below it is left out: most of the sea floor, and the sea
    // life unless a dolphin leaps clear of the water. life false: without
    // the fish (Lighting: Classic, ADR 0032, as Vulkan's fixed lights have none).
    void draw(bool shadowPass, float time, float clipBelowY = -1e9f, bool life = true,
              float show = -1);

    // Step 8c of the move to Vulkan (docs/adr/0022): what draw() draws, as
    // data without OpenGL, for VulkanTerrain and VulkanSeaLife. OpenGL
    // draws from the same data.
    //
    // The sea floor's chunks as packed meshes, a range's texture being its
    // number in pictures(); the first is the sea bed beyond the grid (the
    // box round it is its own). Like prepare(): the first call starts the
    // build on its thread; true once it is built and every chunk handed
    // over. Use one OceanWorld either for this or for drawing, not both.
    bool takePacked(std::vector<BlockMesh::PackedChunk> &chunks);

    // The picture of each texture number: the texture pack's where it has
    // one (setTexturePack), else the built-in one; a blank one for the
    // numbers nothing is drawn with (used false). repeat: it wraps down
    // as well as across (the kelp and the sand).
    struct Picture
    {
        std::vector<unsigned char> pixels; // PixelArt's square RGBA
        bool repeat = false;
        bool used = true;
    };
    std::vector<Picture> pictures() const;

    // The sea life at `time` (seconds): every fish, turtle, squid, glow
    // squid and dolphin, each a few boxes. A box is the corners lo and hi in
    // its own coordinates, which `model` takes to the world's (column
    // major, as glMultMatrixf), with one colour (white under a picture) and
    // how much it glows by itself (the glow squid). Its faces face out, each
    // with its own normal, in SeaCreatures::kCube's order.
    //
    // With `pictures` (lifePictures()), the creatures a texture pack has a
    // picture of are built as the block game builds them (SeaCreatures.h)
    // and wear it: `picture` says which, and its corners lie in it at
    // u = netU[0] + du . (netU[1], netU[2], netU[3]) across and
    // v = netV[0] + dv . (netV[1], netV[2], netV[3]) down (0..1, du and dv
    // from SeaCreatures::kCube). The rest keep their plain boxes (picture
    // -1, the nets 0): the fish and the turtles a few boxes of their own,
    // the squid and the dolphins their models' boxes in plain colours. The
    // boxes come sorted by picture, plain ones first,
    // so each picture is one run of them.
    struct Box
    {
        float model[16];
        float lo[3], hi[3];
        unsigned char colour[3];
        float glow;
        int picture = -1;
        float netU[4] = {0, 0, 0, 0}, netV[4] = {0, 0, 0, 0};
    };
    static void seaLife(float time, std::vector<Box> &out,
                        const std::vector<SeaCreatures::Picture> *pictures = nullptr,
                        float show = -1);

    // Whether a box stops the sun's rays (ADR 0037): not what burns or flashes,
    // nor the tunnel's glass, nor a flat fin whose picture says where it is.
    static bool castsShadow(const Box &box);

    // The pictures the sea life can wear, from a texture pack's entity
    // folder (nullptr: none): the cod, the salmon, the pufferfish and the
    // turtle as they are (pictures 0 to 3), then each variety of tropical
    // fish (4 to 25) its shape's base with a pattern laid over, tinted with
    // the variety's two colours, then the squid, the glow squid and the
    // dolphin as they are (26 to 28). One for every picture number seaLife() gives;
    // an empty one (width 0) where the pack has none, or has it in a size
    // its layout does not fit, and that creature keeps its plain boxes.
    static std::vector<SeaCreatures::Picture> lifePictures(const TexturePack::Pack *pack);
    static constexpr size_t builtInLifePictures = 4;
    // Pack slots followed by the TNT net, minecart, glass and cinematic atlas shared by GL and Vulkan.
    const std::vector<SeaCreatures::Picture> &lifePictures();
    // A point of the corner of a box, and where it lies in its picture
    // (u, v), as seaLife()'s nets give it: corner c (0..23) of SeaCreatures::kCube.
    static void boxCorner(const Box &box, int c, float position[3], float uv[2]);

    // The sea life as OpenGL draws it (drawSeaLife): every box's 24
    // corners, SeaCreatures::kCube's faces, already in the world's
    // coordinates (the box's matrix applied by the processor, not one
    // glMultMatrixf a box), so all of them are one vertex buffer and one
    // draw for each picture. normal: the face's, turned by the inverse
    // transpose of the matrix as OpenGL's normal matrix turned it, length
    // 1; uv: where it lies in its picture (boxCorner's; 0 for a plain box);
    // glow goes to texture unit 1's x, as setGlow() gave it. Returns the
    // highest corner's height.
    struct LifeVertex
    {
        float pos[3];
        float normal[3];
        float uv[2];
        unsigned char colour[4];
        float glow;
    };
    static float lifeVertices(const std::vector<Box> &boxes, std::vector<LifeVertex> &out);

    // Swaps the sea floor's textures for a texture pack's, where it has
    // them (nullptr: all built in). Takes effect at the next draw().
    void setTexturePack(std::shared_ptr<const TexturePack::Pack> pack);

    // Where bubbles rise from: x, y, z for each source.
    static const std::vector<float> &bubbleSources();

    // A box around the blocks that cast shadows (the islet, ruins and wreck).
    static void shadowBounds(float lo[3], float hi[3]);

    // Control points of the demo ride: x, y, z for each point, in order.
    // The underwater part comes first, then the part on the island.
    static std::vector<float> demoTrack();

    // The control point where the demo ride comes back ashore.
    static int landStart();

    // Closely spaced points along the demo ride, x, y, z for each: the whole
    // loop as a linear, a cardinal and a B-spline curve, one after another
    // (a third of the points each). LandWorld shapes the island around them.
    static std::vector<float> rideSamples();

    // When this file and every other that shapes the sea floor or the ride
    // (Sea::buildStamps()) was compiled, for the key of a saved world
    // (WorldSave.h).
    static std::string buildStamp();

    // Height of the water surface.
    static float waterLevel();

    // Is there a block of the sea floor at (x, y, z)? False until it is
    // built. For keeping the Chase camera out of the rock.
    bool solidAt(float x, float y, float z) const;

    // Height of the terraced sea bed at (x, z), off the island: where the
    // posts of a track over the sea stand.
    static float seaFloor(float x, float z);

    // Is the sea bed at (x, z) left for the island to draw? The sea's
    // blocks are twice the island's, so near the shore one of them can be
    // left to the island while part of it is not on the island.
    static bool leftToIsland(float x, float z);

    // For tests: how many of the given points (x, y, z for each, a path the
    // train follows) have a block or a plant within the train's reach. The
    // demo ride gives 0 for every spline type.
    static int rideObstructions(const std::vector<float> &path);

  private:
    // The sea life at `time`: worked out and put into a vertex buffer once
    // for each time, drawn with one call for each picture (none while all
    // of it is below clipBelowY).
    void drawSeaLife(float time, float clipBelowY, float show);
    void uploadLifePictures();
    // The finished build's meshes, packed: each chunk's, the sea bed's
    // beyond the grid first (takePacked, prepare).
    void packBuild(std::vector<BlockMesh::PackedChunk> &chunks);

    std::vector<unsigned char> m_solid; // per block of the grid: 1 where it is solid
    bool m_built;
    struct Chunk
    {
        BlockMesh::Mesh solid, plant;
        float lo[3], hi[3];
    };
    std::vector<Chunk> m_chunks;                       // drawn only when in view
    BlockMesh::Mesh m_far;                             // the sea bed beyond the grid, always drawn
    float m_farTop = 1e30f;                            // its highest vertex
    BlockMesh::Arena m_arena;                          // their vertices, in one buffer once built
    std::vector<const BlockMesh::Mesh *> m_visible;    // what a pass draws
    std::vector<Box> m_life;                           // drawSeaLife's, kept with its memory
    std::vector<SeaCreatures::Picture> m_lifePictures; // from m_pack
    bool m_lifeStale = true;                           // m_lifePictures to read again
    bool m_lifeUploadStale = true;                     // ... and to upload again (OpenGL)
    struct LifeMesh;                                   // its vertex buffer and textures
    std::unique_ptr<LifeMesh> m_lifeMesh;
    std::vector<unsigned int> m_textures;
    std::shared_ptr<const TexturePack::Pack> m_pack;
    bool m_texturesStale = false;
    void uploadTextures(bool fresh);
    struct Build;
    std::unique_ptr<Build> m_build; // while it is being built
};

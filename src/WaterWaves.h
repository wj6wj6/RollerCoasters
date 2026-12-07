/************************************************************************
     File:        WaterWaves.h

     Comment:     How the sea's surface moves, apart from drawing it
                  (WaterSurface.* runs the same maths on the graphics
                  card). Three models, picked in World > Waves:

                  * Gerstner: the eight Gerstner (sine) waves PostEffects
                    has always drawn.
                  * Height Map: the course's height map sequence (200
                    pictures of a patch of sea, looping), as a 3D texture
                    b(u, v, w) that repeats in all three directions, laid
                    over the sea in three layers of different size,
                    direction and speed and added up:
                      H(x, z, t) = sum_i a_i (b(A_i (x, z) + B_i, At_i t + Bt_i) - mean).
                  * Wave Equation: d2h/dt2 = c^2 (d2h/dx2 + d2h/dz2),
                    solved on a grid with the five-point Laplacian and
                    Verlet steps, h(t+dt) = h + damping (h - h(t-dt)) +
                    k (sum of the four neighbours - 4 h), k = (c dt / dx)^2.
                    Stones dropped with the mouse or a key, the train
                    going into and out of the sea and the rain disturb it.

                  The grid follows the camera, moved in whole cells so a
                  ripple stays where it is in the world.

*************************************************************************/
#pragma once

#include <string>
#include <vector>

enum class WaveModel
{
    Gerstner = 0,
    HeightMap = 1,
    Equation = 2,
    // the three together (the default): the Gerstner waves' swell, the
    // height maps' two smaller layers over it as finer chop, and the wave
    // equation's ripples (stones, the train, the rain) on top
    Blend = 3
};

namespace WaterWaves
{

constexpr int kModels = 4;

// "Gerstner", "Height Map", "Wave Equation", "Blend"
const char *name(WaveModel model);
// the next model, round to the first after the last
WaveModel next(WaveModel model);
// the model numbered 0 to 3; Gerstner for anything else
WaveModel fromIndex(int index);
// What a model reads: the height maps (Height Map, Blend); the wave
// equation's grid, which stones, the train and the rain stir (Wave
// Equation, Blend); the finer mesh (Height Map and Wave Equation alone:
// Blend moves the Gerstner waves' mesh, its finer detail only shading it).
inline bool usesHeightMaps(WaveModel model)
{
    return model == WaveModel::HeightMap || model == WaveModel::Blend;
}
inline bool usesGrid(WaveModel model)
{
    return model == WaveModel::Equation || model == WaveModel::Blend;
}
inline bool fineMesh(WaveModel model)
{
    return model == WaveModel::HeightMap || model == WaveModel::Equation;
}

//************************************************************************
// Height maps
//========================================================================

// The frames of a height map sequence: `count` square pictures `size` texels
// a side, grey (0 low, 255 high), one after the other.
struct HeightFrames
{
    int size = 0;
    int count = 0;
    std::vector<unsigned char> texels;
    // the mean of every texel, 0 to 1 (the still water's height)
    float mean = 0.5f;

    bool empty() const
    {
        return count == 0;
    }
    // texel (x, z) of a frame, 0 to 1; x, z and the frame wrap round
    float at(int frame, int x, int z) const;
    // trilinear, wrapping in all three directions as the GL_REPEAT 3D
    // texture does: u, v across a frame (1 = once across), w through
    // the sequence (1 = once through)
    float sample(float u, float v, float w) const;
};

// Cuts the frames out of a grey atlas `columns` frames wide, read row by row,
// the first `count` of them. False when the picture is not that shape.
bool fromAtlas(const unsigned char *grey, int width, int height, int columns, int count,
               HeightFrames &out);

// The course's sequence as it comes, 000.png, 001.png, ... in `folder`, all
// the same square size; false (with `error`) when there is no 000.png or a
// frame is unreadable.
bool loadSequence(const std::string &folder, HeightFrames &out, std::string &error);

// The atlas shipped in assets/heightmaps/ (made from the course's sequence).
bool loadAtlas(const std::string &path, int columns, int count, HeightFrames &out,
               std::string &error);

// A small stand-in sequence (moving bumps), so the model still works when
// neither is there.
HeightFrames fallbackFrames();

// One layer: b at A (x, z) + B and At t + Bt, times `amplitude`. A turns
// (x, z) by `angle` (radians) and shrinks it so one copy of the picture
// covers `tile` world units; the whole sequence plays in `loopSeconds`.
struct HeightLayer
{
    float tile;
    float angle;
    float offsetU;
    float offsetV;
    float loopSeconds;
    float phase; // where in the sequence it starts, 0 to 1
    float amplitude;
};
constexpr int kHeightLayers = 3;
const HeightLayer &heightLayer(int index);

// The layer's A as a 2 x 2 matrix (row major: u = a[0] x + a[1] z,
// v = a[2] x + a[3] z).
void layerMatrix(const HeightLayer &layer, float a[4]);

// Height of the surface above the still water at (x, z), t seconds in.
float heightAt(const HeightFrames &frames, float x, float z, float t);

// The sequence the sea shows: the course's beside the program if it is there
// (HeightMap/000.png ...), else the atlas made from it (assets/heightmaps/),
// else fallbackFrames(). `source` says which (a path, or "built-in").
HeightFrames surfaceFrames(std::string &source);

// The sequence's mip levels for the 3D texture, made here rather than by
// each API (glGenerateMipmap, vkCmdBlitImage), which filter in their own
// ways, so OpenGL and Vulkan sample the same numbers: each level halves
// every side (rounded down, at least 1), each texel the rounded mean of
// the 2 x 2 x 2 texels it covers (fewer along a side already 1). The first
// is the frames themselves; the last is 1 x 1 x 1.
struct HeightLevel
{
    int size = 0;  // texels along x and z
    int count = 0; // frames
    std::vector<unsigned char> texels;
};
std::vector<HeightLevel> heightLevels(const HeightFrames &frames);

//************************************************************************
// Wave equation
//========================================================================

constexpr int kGridCells = 1024;  // cells along each side
constexpr float kGridCell = 0.5f; // world units a cell
constexpr float kStepSeconds = 1.0f / 60.0f;
constexpr float kWaveSpeed = 7.0f;  // c, world units a second
constexpr float kDamping = 0.996f;  // of the velocity, each step
constexpr int kSpongeCells = 48;    // the edge that soaks waves up
constexpr int kMostStepsAFrame = 4; // a slow frame slows the water down

// k = (c dt / dx)^2; the steps are stable while it is below 0.5.
float courantSquared();

// A disturbance: the surface at (x, z) moved by `strength` world units at
// the middle, falling off as a cosine bump to nothing at `radius`.
struct Drop
{
    float x;
    float z;
    float radius;
    float strength;
};

// The grid: heights now and one step before, kept as the graphics card
// keeps them (row after row, `cells` a side). The checks run it on the
// processor to see the same numbers the shader works with.
class WaveGrid
{
  public:
    explicit WaveGrid(int cells = kGridCells);

    int cells() const
    {
        return m_cells;
    }
    float height(int x, int z) const;
    // world position of the corner of cell (0, 0)
    float originX() const
    {
        return m_originX;
    }
    float originZ() const
    {
        return m_originZ;
    }

    // Moves the grid so (x, z) is in its middle, snapped to whole cells.
    // Gives how many cells everything moved (what was at cell i is now at
    // i - shiftX); a jump further than the grid clears it.
    void follow(float x, float z, int &shiftX, int &shiftZ);
    // as follow(), but only works out where the grid would be
    static void snap(float x, float z, int cells, float &originX, float &originZ);

    void addDrop(const Drop &drop);
    void step(float k = courantSquared(), float damping = kDamping);
    void clear();
    // sum of h^2 over the grid (how much is still moving)
    double energy() const;

  private:
    void shift(int dx, int dz);
    int m_cells;
    float m_originX = 0.0f;
    float m_originZ = 0.0f;
    bool m_placed = false;
    std::vector<float> m_now;
    std::vector<float> m_before;
};

// Where a drop lands in a grid whose corner is at (originX, originZ):
// centre and radius in cells.
void dropInCells(const Drop &drop, float originX, float originZ, float &cx, float &cz,
                 float &radius);

// The train going through the surface. Each vehicle that is touching the
// water pushes it aside as it goes (a wake); going in or out makes a splash.
class TrainSplash
{
  public:
    // positions: x, y, z of each vehicle (at its wheels); the step's
    // seconds. Appends what it does to `drops`.
    void update(const std::vector<float> &positions, float waterLevel, float seconds,
                std::vector<Drop> &drops);
    void reset()
    {
        m_last.clear();
    }

  private:
    std::vector<float> m_last;
};

// Rain landing on the grid: about `rain` (0 to 1) times 60 drops a second
// within `reach` of (x, z). `seed` is the random state, kept by the caller.
void rainDrops(float rain, float seconds, float x, float z, float reach, unsigned &seed,
               std::vector<Drop> &drops);

// What stirs the wave equation's grid each frame, as TrainView does it
// with World > Waves on Wave Equation or Blend (step 8e of the move to Vulkan: the
// Vulkan preview stirs its grid with the same): the train (TrainSplash)
// and the rain round the camera, over the time since the last frame (at
// most a quarter of a second). With another wave model nothing stirs it
// and the train's last positions are forgotten.
class Stir
{
  public:
    // time: the frame's clock (seconds); vehicles: TrainModel::
    // vehiclePositions(); camera: where the camera is (x, z). Appends the
    // drops to `drops`.
    void update(float time, WaveModel model, const std::vector<float> &vehicles, float waterLevel,
                float rain, const float camera[2], std::vector<Drop> &drops);

  private:
    TrainSplash m_train;
    unsigned m_rainSeed = 12345u;
    float m_lastTime = -1.0f; // when the water was last stirred
};

// Where a line of sight (origin, direction) meets the still water at
// `level`; false when it never does (level or going away from it).
bool hitWater(const double origin[3], const double direction[3], float level, float &x, float &z);

// A stone dropped at (x, z).
Drop stone(float x, float z);

//************************************************************************
// The graphics card's grid (WaterSurface for OpenGL, VulkanWaves)
//========================================================================

// What the card does to its grid in one frame, in this order: clear both
// of its pictures (still water), add the drops (a pass for each eight),
// then `passes` passes over the grid: the first moves its contents by
// (shiftX, shiftZ) cells (what was at cell i is then at i - shift), and
// the first `steps` of them each take one step.
struct GridFrame
{
    bool clear = false;
    int shiftX = 0, shiftZ = 0;
    int steps = 0;
    int passes = 0;
    // each drop in the grid's cells as its pictures hold them before the
    // move (centre x, z, radius, at least 1; strength), eight to a pass
    std::vector<float> drops;
    bool idle() const // nothing to do
    {
        return !clear && passes == 0 && drops.empty();
    }
};

// When and where the card's grid steps, the same for both APIs: the grid
// follows the camera in whole cells, fixed steps of kStepSeconds as the
// time since the last frame holds (at most kMostStepsAFrame, then the
// water slows down), the drops gathered since.
// With sleeps set (Blend) the grid sleeps, taking no steps, from the start
// and once kQuietSeconds have passed with no drop (the ripples have all but
// died away: kDamping alone leaves 6% of them); the next drop wakes it from
// still water.
constexpr float kQuietSeconds = 12.0f;
class GridSchedule
{
  public:
    void setSleeps(bool sleeps)
    {
        m_sleeps = sleeps;
        m_asleep = sleeps;
        m_quiet = 0.0f;
    }
    // no ripples now: the sea's shaders leave the grid out (uWaveGrid.z 0)
    bool asleep() const
    {
        return m_asleep;
    }
    // Starts again from still water (a new model, new pictures).
    void restart()
    {
        m_clear = true;
    }
    // ... and forgets the time, so the first frame takes no steps.
    void restartTime()
    {
        m_lastTime = -1.0f;
    }
    // A disturbance for the next frame (at most 512 wait).
    void addDrop(const Drop &drop);
    void dropAll()
    {
        m_drops.clear();
    }
    // The frame at `time` (seconds) with the grid round (x, z).
    GridFrame frame(float time, float x, float z);
    // where the grid's corner is now
    float originX() const
    {
        return m_originX;
    }
    float originZ() const
    {
        return m_originZ;
    }

  private:
    std::vector<Drop> m_drops;
    bool m_placed = false;
    bool m_clear = true;
    float m_originX = 0.0f;
    float m_originZ = 0.0f;
    float m_lastTime = -1.0f;
    float m_owed = 0.0f; // seconds not yet stepped
    bool m_sleeps = false;
    bool m_asleep = false;
    float m_quiet = 0.0f; // seconds since the last drop
};

// The numbers the sea's shaders take for the surface (kWaterSurface*Glsl,
// WaterSurface.h): uWaveModel (0 when the model's pictures are missing),
// the height map layers (uLayerA, uLayerB, uLayerAmp), uHeightMean,
// uHeightTexels and uWaveGrid.
struct SurfaceUniforms
{
    int model = 0;
    float layerA[kHeightLayers * 4];
    float layerB[kHeightLayers * 4];
    float layerAmp[kHeightLayers];
    float heightMean = 0.5f;
    float heightTexels = 1.0f;
    float grid[4]; // corner x, z; 1 / the grid's size; a cell
};
// gridAwake false: the grid sleeps (GridSchedule::asleep), grid[2] 0.
SurfaceUniforms surfaceUniforms(int model, float heightMean, int heightSize, float originX,
                                float originZ, bool gridAwake = true);

} // namespace WaterWaves

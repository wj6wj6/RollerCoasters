/************************************************************************
     File:        TrainModel.h

     Comment:     The roller coaster train, as a block game would have it:
                  a furnace minecart in front (its fire lit, glowing) and
                  five minecarts behind it, each following the track on
                  its own, with a player sitting in each as players sit
                  in a minecart. Everything is in the game's pixels, a
                  sixteenth of the island's blocks, so the carts and the
                  riders are the size they would be in that world, and
                  their pictures are laid out the game's way: a texture
                  pack's player skins, minecart and furnace fit them (the
                  built-in ones are drawn in the same layout). The riders
                  react to the ride: hands forward over the rim on the
                  climbs, arms up on the drops (a third of them keep
                  holding on), leaning out on the curves, looking round
                  and now and then waving on the level. Static geometry is
                  cached in a vertex buffer and car transforms are cached
                  across render passes, working with both the fixed pipeline
                  and the lighting shader (the furnace uses its glow).

                  There is a second train. On a track with two ends
                  (CTrack::open: Light the Archipelago's) a grand old steam
                  train runs in place of the carts: a locomotive with a
                  boiler, a tall chimney, a cowcatcher, a lantern and an
                  enclosed cab, and long wooden coaches with lit windows
                  under a clerestory roof (ADR 0045's train that grows: a
                  coach for each vehicle after the first). Its front is at
                  trainU; each of its bodies rests on two trucks that follow
                  the rails, so that no two touch in the tightest bend, and
                  its wheels and rods turn as far as it has gone. It is not
                  subdivided. carBoxes() is what of it one runs into.

                  Step 6 of the move to Vulkan (docs/adr/0022): what draw()
                  draws is first worked out as data, without OpenGL: the
                  vertices (vertices()), the pictures (pictures()) and a
                  list of parts (parts()), each a range of the vertices with
                  its picture, colour and its own matrix. draw() hands them
                  to OpenGL; VulkanRide hands the same to Vulkan.

                  Smooth Train (docs/adr/0036): the same shapes as control
                  cages, made round by Catmull-Clark subdivision
                  (SubdivisionSurface). vertices() holds every level, so
                  setSubdivision() only changes which ranges parts() names
                  and nothing goes onto the card again.
*************************************************************************/
#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "EditOverlay.h"
#include "Track.H"
#include "Utilities/Pnt3f.H"

namespace TexturePack
{
class Pack;
}

namespace TrainModel
{
// World frame and track curvature for one vehicle of the train.
struct CarPlacement
{
    float frame[16] = {};
    float climb = 0.0f;
    float turn = 0.0f;
    // The grand train's: its trucks, each on the rails under it (the
    // locomotive's small wheels, then its drivers; a coach's front, its rear).
    float trucks[2][16] = {};
};

// Cached placements for all vehicles (furnace minecart + five passenger carts),
// reused across passes until trainU, the spline type or control points change.
struct PlacementCache
{
    static constexpr int kVehicleCount = 6;
    bool valid = false;
    float trainU = 0.0f;
    TrackSplineType splineType = TRACK_SPLINE_BSPLINE;
    std::vector<Pnt3f> points;
    CarPlacement cars[kVehicleCount] = {};
    bool grand = false; // the train of a track with two ends
    // How far its wheels have turned, radians: the drivers, and the small ones.
    float driven = 0.0f, rolled = 0.0f;

    // Recomputes vehicle frames only when trainU, splineType or control point
    // positions changed. Returns true when recomputed, false on a cache hit.
    bool update(const CTrack &track, TrackSplineType spline);
};

// One corner of the train's shapes, in a part's own coordinates.
struct Vertex
{
    float position[3] = {};
    float normal[3] = {};
    float texCoord[2] = {};
};

// A picture as drawn or read, RGBA, row 0 at the top.
struct Picture
{
    int width = 0, height = 0;
    std::vector<unsigned char> rgba;
};

// Shared by the locomotive and the independently animated TNT cart.
// The floor is 16 x 2 x 20 pixels. Four 16 x 8 x 2 panels surround it.
struct CartPanel
{
    int turns;
    float z;
};
inline constexpr CartPanel cartPanels[] = {{0, 8}, {1, 6}, {2, 8}, {3, 6}};
Picture cartPicture(const TexturePack::Pack *pack);

// Where pictures() keeps each: the riders' skins, then the minecart's,
// then the furnace's faces, then the grand train's.
const int kSkinPictures = PlacementCache::kVehicleCount - 1;
const int kCartPicture = kSkinPictures;
const int kFurnacePicture = kCartPicture + 1;  // front (lit), side, top
const int kGrandPicture = kFurnacePicture + 3; // the grand train's paints, all in one
const int kPictureCount = kGrandPicture + 1;

// One piece of the train to draw: quads `first` to `first + count` of
// vertices(), with `picture` (-1: none, the colour alone) times `colour`,
// and `model` taking its coordinates to the world's (column major, as
// glMultMatrixf takes it). `cutout`: the skin's see-through outer layer,
// left out where the picture's alpha is under a half, and not in shadows.
// `glow`: how much it shines by itself, and `warm`: the faint warm light
// on it, as from a lantern on each car (it shows only in the dark), which
// only the lighting shader reads (Lighting on).
struct Part
{
    int first = 0, count = 0;
    int picture = -1;
    unsigned char colour[3] = {255, 255, 255};
    bool cutout = false;
    float glow = 0.0f;
    float warm = 0.0f;
    int vehicle = 0;  // which car it belongs to (setSkyLight())
    int material = 0; // a Materials::Id
    // How much of the sky its car sees (setSkyLight(), as parts() found
    // it; step 10h): the lighting shader's sky light on it, so a cart in a
    // tunnel does not mirror the open sky.
    float sky = 1.0f;
    float model[16] = {};
};

// How often the train's shapes are subdivided (Catmull-Clark), 0 to
// kMaxSubdivision; 0, the block game's boxes, until set. Each step has four
// times the faces of the one before.
const int kMaxSubdivision = 3;
void setSubdivision(int level);

// How many of the vehicles there are, the furnace cart first; how big the
// last one is (0 to 1: a cart that is only just coming); and whether someone
// sits in it. All of them, whole and full, until set (ADR 0045: a train that
// grows by those who get on).
void setVehicles(int count, float last = 1.0f, bool seated = true);
// In which of them someone sits at all (bit 1 is the first cart): everywhere,
// until set. For a train that empties seat by seat.
constexpr unsigned int kAllSeated = ~0u;
void setSeated(unsigned int cars);
// What each vehicle of the grand train is, the locomotive first: 0 a coach, else
// one more than the HandWorks::CarKind it is. All coaches, until set.
void setKinds(const std::vector<int> &kinds);
// Such a car (a CarKind) that stands by itself, its middle halfway between those
// two places on its rails; and as something solid.
void waitingCar(int kind, const Pnt3f &front, const Pnt3f &rear, std::vector<Part> &out);

// One of the riders not in a cart: their hips at the origin of `hips`
// (column major, looking along its third axis), legs down (`sitting` 0) to
// forward as in a cart (1), one arm waving (0 to 1), animated by `time`.
// Added to the parts of a train.
void person(int who, const float hips[16], float sitting, float waving, float time,
            std::vector<Part> &out);
float hipHeight(); // standing, over the ground

// Someone on their feet, or off them: what they are doing.
enum class Pose
{
    Idle,
    Walk,
    Run,
    Jump,  // in the air, by themselves
    Glide, // hanging from a paraglider
    Swim
};
// ... with `hips` upright at hipHeight() over the feet, whatever the pose.
// `stridePhase` (0 to 2 pi) is how far into a stride of two steps they are and
// `speed01` how much of a run it is (PlayerController::stridePhase() and
// poseSpeed()): the legs swing about the hips one against the other, each arm
// against the leg on its side, as wide as they go fast, and stand side by side
// at rest. `time` only moves what moves at rest.
void personPose(int who, const float hips[16], Pose pose, float stridePhase, float speed01,
                float time, std::vector<Part> &out);
// Where the hips of the rider of vehicle `car` are, as parts() last had it.
void seat(int car, float hips[16]);

// How many triangles the whole train is, subdivided that often.
int triangles(int level);

// Ride > Cage: the subdivided train's mesh lines and the control cages they
// come from, over the scene; nothing when it is not subdivided.
void paintCage(const CTrack &track, TrackSplineType splineType, float time,
               EditOverlay::Painter &painter);

// Every part's vertices, of every subdivision, made once; no OpenGL.
const std::vector<Vertex> &vertices();

// The pictures, kPictureCount of them: the texture pack's where it has them
// (setTexturePack), else the built-in ones. No OpenGL.
const std::vector<Picture> &pictures();

// The parts of the train at track.trainU, in the order draw() draws them:
// for each vehicle the cart, the coupling to the next, then the furnace or
// the rider (legs, body, head, arms; each inner layer before its outer
// one). `time` (seconds) animates the riders. No OpenGL.
void parts(const CTrack &track, TrackSplineType splineType, float time, std::vector<Part> &out);

// Draws the train with its first car at track.trainU. In the shadow pass
// only the shapes are drawn, without colours. `time` (seconds) animates
// the riders.
void draw(const CTrack &track, TrackSplineType splineType, bool shadowPass, float time);

// Uses a texture pack's player skins, minecart and furnace where it has
// them (nullptr: all built in). Takes effect at the next draw().
void setTexturePack(std::shared_ptr<const TexturePack::Pack> pack);

// How much of the sky each vehicle sees (0..1, the furnace cart first, as
// vehiclePositions() lists them): the lighting shader's sky light for it,
// as the blocks round it have theirs. 1 (open sky) until set.
void setSkyLight(const float (&perVehicle)[PlacementCache::kVehicleCount]);

// Forgets the texture and buffer names, after the GL context they lived in is gone.
void releaseTextures();

// From the front of the lead car to the middle of the last car,
// along the track: the minecarts'.
float length();

// The grand train: how long the locomotive is, and each coach with the gap
// before it; from its front to its end with so many vehicles, along the track.
constexpr float kGrandEngine = 15.4f, kGrandCoach = 12.6f;
constexpr float grandLength(int vehicles)
{
    return kGrandEngine + kGrandCoach * static_cast<float>(vehicles - 1);
}
constexpr float kGrandHalfWidth = 2.75f;                // of a car; its roof a little more
constexpr float kGrandBottom = 0.75f, kGrandTop = 6.9f; // of what is solid, over the track

// A part of the grand train as one box: its middle, its own directions (each
// of length 1) and how far it reaches along them (x: `side`, y: `up`, z:
// `forward`). For PlayerController::setBoxes().
struct CarBox
{
    Pnt3f at, side, up, forward, half;
    int vehicle = 0;
};
// Those of the vehicles there are (setVehicles()), always in the same order;
// none on a loop.
void carBoxes(const CTrack &track, TrackSplineType splineType, std::vector<CarBox> &out);

CarBox waitingBox(const Pnt3f &front, const Pnt3f &rear);

// How high above the rails the riders' heads reach (world units).
float riderTop();

// Where each vehicle is (x, y, z of each, at its wheels), the furnace cart
// first, as draw() puts them; the grand train's each at its middle.
void vehiclePositions(const CTrack &track, TrackSplineType splineType, std::vector<float> &out);

// A sphere round all the cars and their riders, and a fingerprint of where
// the cars are: what the coarse shadow map needs to know of the train
// (LightingFrame's trainCenter, trainRadius, trainKey). False, with
// nothing set, when there is no train.
bool shadowSphere(const CTrack &track, TrackSplineType splineType, float centre[3], float &radius,
                  uint64_t &key);

// Where the train is (at trainU, its lead car's wheels), which way it
// goes, and its up (perpendicular to that, the side kept level): what
// the headlight needs (LightingFrame's trainPosition, trainForward,
// trainUp): the grand train's so that it shines from its lantern. False,
// with nothing set, when there is no train.
bool pose(const CTrack &track, TrackSplineType splineType, float position[3], float forward[3],
          float up[3]);

// The track parameter `distance` further back along the track from u.
float parameterBehind(const CTrack &track, float u, float distance, TrackSplineType splineType);
} // namespace TrainModel

/************************************************************************
     File:        TrainModel.cpp

     Comment:     See TrainModel.h. Every car is modelled facing +z with
                  the top of the rails at y = 0, in a block game's pixels
                  (kPx world units, the island's blocks being 16 of them),
                  so the carts and the riders are the size they would be
                  in such a world. The grand train is in world units, by
                  the heavy track's measures (RailNetwork::Bed).
*************************************************************************/
#include "TrainModel.h"

#include "Materials.h"
#include "MatrixMath.h"
#include "PixelArt.h"
#include "RailNetwork.h"
#include "SubdivisionSurface.h"
#include "TexturePack.h"
#include "TrackRenderer.H"

#include <algorithm>
#include <atomic>
#include <array>
#include <cstddef>
#include <glad/glad.h>
#include <initializer_list>
#include <map>
#include <math.h>
#include <string>
#include <utility>
#include <vector>

namespace
{
// A furnace minecart pushing five minecarts, a block game's player sitting
// in each as they sit in a minecart.
const int kCarts = 5;
const int kVehicles = 1 + kCarts;
static_assert(kVehicles == TrainModel::PlacementCache::kVehicleCount,
              "PlacementCache vehicle count must match kVehicles");
// One pixel of the train: a 2.5 unit block's, a quarter bigger, so the carts
// (16 pixels wide, 4 units) stand a little wider than the rails' outer
// edges (TrackRenderer) as a block game's minecarts do on its rails.
constexpr float kPx = 1.25f * 2.5f / 16.0f;
// Along the track, centre to centre: a cart is 20 pixels (3.9 units) long.
const float kEngineToCart = 4.6f;
const float kCartToCart = 4.6f;
// How far the carts' floors ride above the track's line, in pixels: just
// on top of the rails.
const float kRide = 2.7f;
// How high the riders' hips sit above the carts' bottoms, in pixels.
const float kHips = 4.2f;

bool gShadowPass = false;
bool gFixedPipeline = false;

void colour(int r, int g, int b)
{
    if (!gShadowPass)
        glColor3ub(static_cast<GLubyte>(r), static_cast<GLubyte>(g), static_cast<GLubyte>(b));
}

// How much of the sky each vehicle sees (setSkyLight()), and the one being
// drawn.
float gSkyLight[kVehicles] = {1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
float gCarSky = 1.0f;

// What the lighting shader reads from texture unit 1: how much the surface
// glows by itself, and the warm light on it (the rest: no sway, no crystal
// light, and the sky light where the car is: in a tunnel a cart lit as under
// the open sky mirrored the whole sky and shone pale against the dark rock).
void glow(float amount, float warm = 0.0f)
{
    glMultiTexCoord4f(GL_TEXTURE1, amount, -warm, 0.0f, gCarSky);
}

// A faint warm light on the train and its riders, as from a lantern on
// each car: it shows only in the dark (the shader's spill), so at night the
// train is not a black shape against the sea, and by day it is not seen.
const float kRideLight = 0.12f;

// ---------------------------------------------------------------------
// Pictures
// ---------------------------------------------------------------------
using TrainModel::Picture;

Picture blankPicture(int width, int height)
{
    Picture p;
    p.width = width;
    p.height = height;
    p.rgba.assign(static_cast<size_t>(width * height * 4), 0);
    return p;
}

void put(Picture &p, int x, int y, int r, int g, int b, int a = 255)
{
    if (x < 0 || y < 0 || x >= p.width || y >= p.height)
        return;
    unsigned char *t = &p.rgba[static_cast<size_t>((y * p.width + x) * 4)];
    const int c[4] = {r, g, b, a};
    for (int k = 0; k < 4; ++k)
        t[k] = static_cast<unsigned char>(c[k] < 0 ? 0 : (c[k] > 255 ? 255 : c[k]));
}

struct Colour
{
    int r, g, b;
};

// A rectangle of a colour with a little noise in it, the same every time.
void fill(Picture &p, int x0, int y0, int w, int h, Colour c, int noise, unsigned int seed)
{
    for (int y = y0; y < y0 + h; ++y)
        for (int x = x0; x < x0 + w; ++x)
        {
            const int n = noise > 0 ? static_cast<int>(PixelArt::hash(x, y, seed) %
                                                       static_cast<unsigned int>(2 * noise + 1)) -
                                          noise
                                    : 0;
            put(p, x, y, c.r + n, c.g + n, c.b + n);
        }
}

// The whole net of a box laid out as a block game lays out its models'
// pictures (see skinBox()): the top and bottom, then the four sides.
void fillNet(Picture &p, int u, int v, int w, int h, int d, Colour c, int noise, unsigned int seed)
{
    fill(p, u + d, v, 2 * w, d, c, noise, seed);
    fill(p, u, v + d, 2 * (d + w), h, c, noise, seed);
}

// A built-in player skin, 64 x 64 in the layout block games use, so a
// texture pack's player pictures fit the same model: hair, a face with
// eyes and a mouth, a shirt with short sleeves, trousers and shoes.
Picture builtinSkin(int who)
{
    const Colour skins[4] = {{214, 160, 122}, {240, 196, 160}, {150, 98, 66}, {196, 140, 100}};
    const Colour hairs[5] = {
        {60, 40, 26}, {28, 26, 30}, {204, 160, 76}, {140, 64, 36}, {96, 60, 40}};
    const Colour shirts[6] = {{40, 160, 170}, {196, 54, 54},  {236, 186, 52},
                              {84, 156, 76},  {136, 84, 186}, {226, 226, 226}};
    const Colour trousers[4] = {{52, 56, 140}, {64, 64, 72}, {110, 78, 48}, {38, 92, 112}};
    const Colour skin = skins[who % 4], hair = hairs[(who * 3 + 1) % 5];
    const Colour shirt = shirts[who % 6], legs = trousers[(who + who / 3) % 4];
    const unsigned int seed = 500u + static_cast<unsigned int>(who) * 17u;
    Picture p = blankPicture(64, 64);
    // head: skin, hair on the top, the back and the upper sides and brow
    fillNet(p, 0, 0, 8, 8, 8, skin, 4, seed);
    fill(p, 8, 0, 8, 8, hair, 6, seed + 1);  // top
    fill(p, 0, 8, 32, 2, hair, 6, seed + 2); // the hairline all round
    fill(p, 24, 8, 8, 8, hair, 6, seed + 3); // back
    fill(p, 0, 10, 2, 3, hair, 6, seed + 4); // sideburns
    fill(p, 22, 10, 2, 3, hair, 6, seed + 5);
    put(p, 9, 12, 250, 250, 250); // eyes: white, then the pupil
    put(p, 10, 12, 60, 60, 120);
    put(p, 14, 12, 250, 250, 250);
    put(p, 13, 12, 60, 60, 120);
    fill(p, 11, 14, 2, 1, Colour{skin.r - 50, skin.g - 50, skin.b - 40}, 0, 0); // nose
    fill(p, 10, 15, 4, 1, Colour{150, 70, 60}, 0, 0);                           // mouth
    // body, arms (sleeves then hands) and legs (trousers then shoes), the
    // left limbs in their own places as in the newer layout
    fillNet(p, 16, 16, 8, 12, 4, shirt, 8, seed + 6);
    const int arms[2][2] = {{40, 16}, {32, 48}};
    for (const int *limb : arms)
    {
        fillNet(p, limb[0], limb[1], 4, 12, 4, skin, 4, seed + 7);
        fill(p, limb[0] + 4, limb[1], 4, 4, shirt, 8, seed + 8);
        fill(p, limb[0], limb[1] + 4, 16, 4, shirt, 8, seed + 9);
    }
    const int legs2[2][2] = {{0, 16}, {16, 48}};
    for (const int *limb : legs2)
    {
        fillNet(p, limb[0], limb[1], 4, 12, 4, legs, 6, seed + 10);
        fill(p, limb[0], limb[1] + 13, 16, 3, Colour{60, 56, 54}, 4, seed + 11);
        fill(p, limb[0] + 8, limb[1], 4, 4, Colour{60, 56, 54}, 4, seed + 12);
    }
    return p;
}

// A minecart's picture, 64 x 32 in the layout block games use: the side
// panels (a 16 x 8 face with its 2 pixel edges) at the top left, the floor
// and its underside below them. Iron, darker at the rims, riveted.
Picture builtinMinecart()
{
    Picture p = blankPicture(64, 32);
    const Colour iron{150, 154, 160}, rim{96, 100, 108}, floor{126, 128, 132}, under{44, 44, 48};
    fill(p, 0, 0, 36, 10, rim, 6, 601u);
    fill(p, 3, 3, 14, 6, iron, 6, 602u); // the panel inside its rim
    fill(p, 21, 3, 14, 6, iron, 6, 603u);
    for (int x : {4, 9, 14})
    {
        put(p, x, 4, 210, 214, 220);
        put(p, x + 18, 4, 210, 214, 220);
    }
    fill(p, 0, 10, 44, 18, under, 4, 604u);
    fill(p, 2, 12, 20, 16, floor, 6, 605u);
    for (int y = 12; y < 28; y += 4)
        fill(p, 2, y, 20, 1, rim, 4, 606u + static_cast<unsigned int>(y)); // floor plates
    return p;
}

// A furnace's faces, 16 x 16: stone, the front with its fire lit.
Picture builtinFurnace(int face)
{
    Picture p = blankPicture(16, 16);
    fill(p, 0, 0, 16, 16, Colour{116, 116, 116}, 14, 611u + static_cast<unsigned int>(face));
    for (int k = 0; k < 16; ++k)
    {
        put(p, k, 0, 80, 80, 80);
        put(p, k, 15, 80, 80, 80);
        put(p, 0, k, 80, 80, 80);
        put(p, 15, k, 80, 80, 80);
    }
    if (face == 0)
    {
        fill(p, 4, 7, 8, 6, Colour{30, 26, 24}, 4, 621u);
        fill(p, 5, 9, 6, 4, Colour{250, 150, 40}, 20, 622u);
        fill(p, 6, 11, 4, 2, Colour{255, 226, 120}, 10, 623u);
        fill(p, 3, 3, 10, 2, Colour{70, 70, 70}, 6, 624u);
    }
    return p;
}

unsigned int uploadPicture(unsigned int texture, const Picture &p)
{
    if (texture == 0)
        glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, p.width, p.height, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                 p.rgba.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
    return texture;
}

// The pack's pictures this module uses, by what they are of: a player's
// skin (wide arms; 64 x 64, or 64 x 32 from older packs), a minecart's.
bool skinFits(int w, int h)
{
    return w >= 64 && w % 64 == 0 && (h == w || h * 2 == w);
}
bool cartFits(int w, int h)
{
    return w >= 64 && w % 64 == 0 && h * 2 == w;
}
const char *const kSkinNames[] = {
    "player/wide/steve|steve", "player/wide/alex",  "player/wide/ari",
    "player/wide/efe",         "player/wide/kai",   "player/wide/makena",
    "player/wide/noor",        "player/wide/sunny", "player/wide/zuri"};
const int kSkinNameCount = 9;

static_assert(kCarts == TrainModel::kSkinPictures, "a skin for each rider");

Picture grandPicture();

// The pictures (made without OpenGL) and their OpenGL textures, by the
// numbers TrainModel.h gives them.
struct Textures
{
    std::shared_ptr<const TexturePack::Pack> pack;
    bool stale = true; // the pictures must be made (again)
    std::vector<Picture> pictures;
    int skinRows[kCarts] = {}; // 64, or 32 for an old skin
    bool uploaded = false;     // the textures hold the pictures
    unsigned int ids[TrainModel::kPictureCount] = {};
} gTextures;

void makePictures()
{
    Textures &t = gTextures;
    t.pictures.assign(TrainModel::kPictureCount, Picture());
    // the pack's player skins, in turn, each rider a different one;
    // without them the built-in ones
    std::vector<Picture> packSkins;
    if (t.pack)
        for (int k = 0; k < kSkinNameCount; ++k)
        {
            Picture p;
            if (t.pack->entityPicture(kSkinNames[k], skinFits, p.width, p.height, p.rgba))
                packSkins.push_back(std::move(p));
        }
    for (int k = 0; k < kCarts; ++k)
    {
        const Picture p = packSkins.empty() ? builtinSkin(k)
                                            : packSkins[static_cast<size_t>(k) % packSkins.size()];
        t.skinRows[k] = p.height * 64 / p.width;
        t.pictures[static_cast<size_t>(k)] = p;
    }
    t.pictures[TrainModel::kCartPicture] = TrainModel::cartPicture(t.pack.get());
    const char *const faces[3] = {"furnace_front_on|furnace_front_lit|furnace_front",
                                  "furnace_side", "furnace_top"};
    for (int f = 0; f < 3; ++f)
    {
        PixelArt::Image image;
        Picture p;
        if (t.pack && t.pack->standIn(faces[f], TexturePack::Pack::Use::SOLID, image))
        {
            p.width = p.height = PixelArt::sizeOf(image);
            p.rgba = image;
        }
        else
            p = builtinFurnace(f);
        t.pictures[static_cast<size_t>(TrainModel::kFurnacePicture + f)] = p;
    }
    t.pictures[TrainModel::kGrandPicture] = grandPicture();
    t.stale = false;
    t.uploaded = false;
}

void uploadTextures()
{
    Textures &t = gTextures;
    if (t.stale)
        makePictures();
    for (int k = 0; k < TrainModel::kPictureCount; ++k)
        t.ids[k] = uploadPicture(t.ids[k], t.pictures[static_cast<size_t>(k)]);
    t.uploaded = true;
}

// ---------------------------------------------------------------------
// Static geometry in a single vertex buffer
// ---------------------------------------------------------------------
using TrainVertex = TrainModel::Vertex;

struct MeshRange
{
    GLint first = 0;
    GLsizei count = 0;
};

struct RiderRanges
{
    MeshRange legInner[2]; // each by itself, straight down from the hip
    MeshRange legOuter[2];
    MeshRange legsInner;
    MeshRange legsOuter;
    MeshRange bodyInner;
    MeshRange bodyOuter;
    MeshRange headInner;
    MeshRange headOuter;
    MeshRange armInner[2];
    MeshRange armOuter[2];
};

// Where each shape is in the vertices, for one smoothness.
struct Shapes
{
    MeshRange minecart;
    MeshRange coupling;
    MeshRange furnaceSides;
    MeshRange furnaceTop;
    MeshRange furnaceFront;
    RiderRanges rider[2]; // 0: 64-row skin with outer layers, 1: 32-row skin
};

struct StaticMesh
{
    std::vector<TrainVertex> vertices; // every level's, one after the other
    // each quad's two triangles, 0 1 2 and 0 2 3 as Vulkan has them: how
    // OpenGL splits a GL_QUADS is the driver's choice, and on a rounded
    // shape the split shows in the shading
    std::vector<unsigned int> indices;
    unsigned int buffer = 0;
    unsigned int indexBuffer = 0;
    bool bufferStale = true;
    Shapes shapes[TrainModel::kMaxSubdivision + 1]; // 0: the block game's boxes
} gMesh;

// How often the train's shapes are subdivided (setSubdivision()).
// (set each frame by the window's thread, read by a loading one too)
std::atomic<int> gSubdivision{0};
// (and so is how much of a train there is: setVehicles())
std::atomic<int> gVehicles{kVehicles};
std::atomic<float> gLastSize{1.0f};
std::atomic<bool> gLastSeated{true};
std::atomic<unsigned int> gSeated{TrainModel::kAllSeated}; // setSeated()

TrainModel::PlacementCache gPlacement;

void appendQuad(std::vector<TrainVertex> &out, float nx, float ny, float nz, const float (&c)[4][5],
                float texW, float texH)
{
    for (const float *k : c)
    {
        TrainVertex v;
        v.position[0] = k[0] * kPx;
        v.position[1] = k[1] * kPx;
        v.position[2] = k[2] * kPx;
        v.normal[0] = nx;
        v.normal[1] = ny;
        v.normal[2] = nz;
        v.texCoord[0] = k[3] / texW;
        v.texCoord[1] = k[4] / texH;
        out.push_back(v);
    }
}

// A box in pixels, its faces cut from a picture laid out the block games'
// way: a box w wide, h tall and d deep at (u, v) has its top and bottom in
// the row from v, d tall, and its sides in the row under it, h tall
// (right, front, left, back). texW, texH: the picture's size in pixels of
// that layout (64 x 64 for a skin).
void appendSkinBox(std::vector<TrainVertex> &out, float x0, float y0, float z0, float x1, float y1,
                   float z1, float u, float v, float w, float h, float d, float texW, float texH)
{
    const float a0 = u, a1 = u + d, a2 = u + d + w, a3 = u + 2 * d + w, a4 = u + 2 * d + 2 * w;
    const float r0 = v, r1 = v + d, r2 = v + d + h;
    appendQuad(
        out, 0, 0, 1,
        {{x0, y0, z1, a1, r2}, {x1, y0, z1, a2, r2}, {x1, y1, z1, a2, r1}, {x0, y1, z1, a1, r1}},
        texW, texH);
    appendQuad(
        out, 0, 0, -1,
        {{x1, y0, z0, a3, r2}, {x0, y0, z0, a4, r2}, {x0, y1, z0, a4, r1}, {x1, y1, z0, a3, r1}},
        texW, texH);
    appendQuad(
        out, -1, 0, 0,
        {{x0, y0, z0, a0, r2}, {x0, y0, z1, a1, r2}, {x0, y1, z1, a1, r1}, {x0, y1, z0, a0, r1}},
        texW, texH);
    appendQuad(
        out, 1, 0, 0,
        {{x1, y0, z1, a2, r2}, {x1, y0, z0, a3, r2}, {x1, y1, z0, a3, r1}, {x1, y1, z1, a2, r1}},
        texW, texH);
    appendQuad(
        out, 0, 1, 0,
        {{x0, y1, z1, a1, r1}, {x1, y1, z1, a2, r1}, {x1, y1, z0, a2, r0}, {x0, y1, z0, a1, r0}},
        texW, texH);
    appendQuad(out, 0, -1, 0,
               {{x0, y0, z0, a2, r1},
                {x1, y0, z0, a2 + w, r1},
                {x1, y0, z1, a2 + w, r0},
                {x0, y0, z1, a2, r0}},
               texW, texH);
}

// A box whose six faces all show one rectangle (u0, v0)-(u1, v1) of the
// picture, for the minecart's panels and the furnace's faces.
void appendPanelBox(std::vector<TrainVertex> &out, float x0, float y0, float z0, float x1, float y1,
                    float z1, const float (&r)[4], float texW, float texH)
{
    const float u0 = r[0], v0 = r[1], u1 = r[2], v1 = r[3];
    appendQuad(
        out, 0, 0, 1,
        {{x0, y0, z1, u0, v1}, {x1, y0, z1, u1, v1}, {x1, y1, z1, u1, v0}, {x0, y1, z1, u0, v0}},
        texW, texH);
    appendQuad(
        out, 0, 0, -1,
        {{x1, y0, z0, u0, v1}, {x0, y0, z0, u1, v1}, {x0, y1, z0, u1, v0}, {x1, y1, z0, u0, v0}},
        texW, texH);
    appendQuad(
        out, -1, 0, 0,
        {{x0, y0, z0, u0, v1}, {x0, y0, z1, u1, v1}, {x0, y1, z1, u1, v0}, {x0, y1, z0, u0, v0}},
        texW, texH);
    appendQuad(
        out, 1, 0, 0,
        {{x1, y0, z1, u0, v1}, {x1, y0, z0, u1, v1}, {x1, y1, z0, u1, v0}, {x1, y1, z1, u0, v0}},
        texW, texH);
    appendQuad(
        out, 0, 1, 0,
        {{x0, y1, z1, u0, v1}, {x1, y1, z1, u1, v1}, {x1, y1, z0, u1, v0}, {x0, y1, z0, u0, v0}},
        texW, texH);
    appendQuad(
        out, 0, -1, 0,
        {{x0, y0, z0, u0, v1}, {x1, y0, z0, u1, v1}, {x1, y0, z1, u1, v0}, {x0, y0, z1, u0, v0}},
        texW, texH);
}

// ---------------------------------------------------------------------
// The smooth train (docs/adr/0036): each shape's control cage and what
// Catmull-Clark subdivision makes of it
// ---------------------------------------------------------------------
namespace Smooth = SubdivisionSurface;

// How a shape is built: after `level` steps of subdivision (0: the block
// game's own box), or, with `cage`, the control cage of that level's shape.
struct Build
{
    int level = 0;
    bool cage = false;
};

void appendMesh(std::vector<TrainVertex> &out, const Smooth::Mesh &mesh)
{
    const std::vector<std::array<Smooth::Point, 4>> normals = Smooth::normals(mesh);
    for (size_t f = 0; f < mesh.faces.size(); ++f)
        for (size_t c = 0; c < 4; ++c)
        {
            const Smooth::Face &face = mesh.faces[f];
            const Smooth::Point &p = mesh.points[static_cast<size_t>(face.corner[c])];
            TrainVertex v;
            for (size_t k = 0; k < 3; ++k)
            {
                v.position[k] = p[k] * kPx;
                v.normal[k] = normals[f][c][k];
            }
            v.texCoord[0] = face.uv[c][0];
            v.texCoord[1] = face.uv[c][1];
            out.push_back(v);
        }
}

// The cage subdivided, filling the box the cage fills: the smooth shape
// shrinks inside its cage, so the cage is taken that much bigger.
Smooth::Mesh smoothShape(const Smooth::Mesh &cage, const Build &build)
{
    Smooth::Mesh mesh = Smooth::subdivide(cage, build.level);
    Smooth::Point low, high;
    Smooth::bounds(cage, low, high);
    if (!build.cage)
    {
        Smooth::fit(mesh, low, high);
        return mesh;
    }
    // the bigger cage itself
    Smooth::Point from, to;
    Smooth::bounds(mesh, from, to);
    Smooth::Mesh bigger = cage;
    for (Smooth::Point &p : bigger.points)
        for (size_t k = 0; k < 3; ++k)
            p[k] = low[k] + (p[k] - from[k]) * (high[k] - low[k]) / (to[k] - from[k]);
    return bigger;
}

// A box's side cut into pieces of about four pixels, a limb's thickness: a
// long box comes out as a capsule, not as an egg.
std::vector<float> cuts(float from, float to)
{
    const int pieces = (std::max)(1, static_cast<int>((to - from) / 4.0f + 0.25f));
    std::vector<float> at;
    for (int i = 0; i <= pieces; ++i)
        at.push_back(from + (to - from) * static_cast<float>(i) / static_cast<float>(pieces));
    return at;
}

// Where a corner is on its side of the box (low..high), seen from outside:
// 0..1 to the right and 0..1 down, as the pictures run.
std::array<float, 2> placeOnSide(int side, const Smooth::Point &p, const Smooth::Point &low,
                                 const Smooth::Point &high)
{
    float t[3];
    for (size_t k = 0; k < 3; ++k)
        t[k] = (p[k] - low[k]) / (high[k] - low[k]);
    switch (side)
    {
    case Smooth::Left:
        return {t[2], 1.0f - t[1]};
    case Smooth::Right:
        return {1.0f - t[2], 1.0f - t[1]};
    case Smooth::Bottom:
        return {t[0], 1.0f - t[2]};
    case Smooth::Top:
        return {t[0], t[2]};
    case Smooth::Back:
        return {1.0f - t[0], 1.0f - t[1]};
    default:
        return {t[0], 1.0f - t[1]};
    }
}

// appendSkinBox() with the box as a cage: the same part of the picture on
// each side.
void appendSmoothSkinBox(std::vector<TrainVertex> &out, const Build &build,
                         const Smooth::Point &low, const Smooth::Point &high, float u, float v,
                         float w, float h, float d, float texW, float texH)
{
    Smooth::Mesh cage =
        Smooth::cellCage(cuts(low[0], high[0]), cuts(low[1], high[1]), cuts(low[2], high[2]));
    // each side's rectangle: left, top, width, height
    const float rects[6][4] = {
        {u, v + d, d, h}, {u + d + w, v + d, d, h},     {u + d + w, v, w, d},
        {u + d, v, w, d}, {u + 2 * d + w, v + d, w, h}, {u + d, v + d, w, h}};
    for (Smooth::Face &face : cage.faces)
        for (size_t c = 0; c < 4; ++c)
        {
            const float (&r)[4] = rects[face.tag];
            const std::array<float, 2> at =
                placeOnSide(face.tag, cage.points[static_cast<size_t>(face.corner[c])], low, high);
            face.uv[c] = {(r[0] + r[2] * at[0]) / texW, (r[1] + r[3] * at[1]) / texH};
        }
    appendMesh(out, smoothShape(cage, build));
}

// The minecart as one tub: the outside, the rim, the inside and both sides
// of the floor in one closed cage, its pictures as the panels' (buildShapes()).
void appendSmoothCart(std::vector<TrainVertex> &out, const Build &build, float texW, float texH)
{
    Smooth::Mesh cage =
        Smooth::cellCage({-8, -6, 6, 8}, {0, 2, 10}, {-10, -8, 8, 10},
                         [](int i, int j, int k) { return i != 1 || j != 1 || k != 1; });
    for (Smooth::Face &face : cage.faces)
    {
        Smooth::Point middle = {};
        for (int corner : face.corner)
            for (size_t k = 0; k < 3; ++k)
                middle[k] += 0.25f * cage.points[static_cast<size_t>(corner)][k];
        const bool upright = face.tag != Smooth::Top && face.tag != Smooth::Bottom;
        const bool alongX = face.tag == Smooth::Back || face.tag == Smooth::Front;
        const bool inside = upright && fabsf(middle[alongX ? 2 : 0]) < (alongX ? 9.0f : 7.0f);
        for (size_t c = 0; c < 4; ++c)
        {
            const Smooth::Point &p = cage.points[static_cast<size_t>(face.corner[c])];
            float u = 0.0f, v = 0.0f;
            if (upright)
            {
                // along the wall as seen, on the panel's front or back; the
                // edge of the floor under it has the panel's rim
                const float along = placeOnSide(face.tag, p, {-8, 0, -10}, {8, 10, 10})[0];
                u = (inside ? 20.0f : 2.0f) + 16.0f * along;
                v = middle[1] > 2.0f ? 12.0f - p[1] : 2.0f - p[1];
            }
            else if (face.tag == Smooth::Bottom)
            {
                u = 32.0f + p[0];
                v = 20.0f + 0.8f * p[2];
            }
            else if (middle[1] < 5.0f) // the floor, inside
            {
                u = 10.0f + p[0];
                v = 20.0f + 0.8f * p[2];
            }
            else // the rim: along it, and across from the outside in
            {
                const bool ends = fabsf(middle[2]) > 8.0f;
                u = 10.0f + (ends ? p[0] : 0.8f * p[2]);
                v = ends ? fabsf(p[2]) - 8.0f : fabsf(p[0]) - 6.0f;
            }
            face.uv[c] = {u / texW, v / texH};
        }
    }
    appendMesh(out, smoothShape(cage, build));
}

// A box with the whole picture on every side (the furnace; the coupling
// has none), as a cage of one block, its edges creases so it stays blocky.
Smooth::Mesh smoothBlock(const Smooth::Point &low, const Smooth::Point &high, float sharpness)
{
    Smooth::Mesh cage = Smooth::cellCage({low[0], high[0]}, {low[1], high[1]}, {low[2], high[2]});
    for (Smooth::Face &face : cage.faces)
        for (size_t c = 0; c < 4; ++c)
        {
            face.uv[c] =
                placeOnSide(face.tag, cage.points[static_cast<size_t>(face.corner[c])], low, high);
            // (each edge from both its faces: the same crease)
            cage.creases.push_back({face.corner[c], face.corner[(c + 1) % 4], sharpness});
        }
    return cage;
}

// The faces of a shape (four vertices each) that come from the wanted sides
// of its cage; sides: each face's.
void appendSides(std::vector<TrainVertex> &out, const std::vector<TrainVertex> &shape,
                 const std::vector<int> &sides, const std::vector<int> &wanted)
{
    for (size_t f = 0; f < sides.size(); ++f)
        if (std::find(wanted.begin(), wanted.end(), sides[f]) != wanted.end())
            out.insert(out.end(), shape.begin() + static_cast<std::ptrdiff_t>(f * 4),
                       shape.begin() + static_cast<std::ptrdiff_t>(f * 4 + 4));
}

void translateVertices(std::vector<TrainVertex> &verts, size_t start, float dx, float dy, float dz)
{
    for (size_t i = start; i < verts.size(); ++i)
    {
        verts[i].position[0] += dx;
        verts[i].position[1] += dy;
        verts[i].position[2] += dz;
    }
}

void rotateY90Vertices(std::vector<TrainVertex> &verts, size_t start, int turns)
{
    const int k = ((turns % 4) + 4) % 4;
    if (k == 0)
        return;
    auto rot = [k](float v[3]) {
        const float x = v[0], z = v[2];
        if (k == 1)
        {
            v[0] = z;
            v[2] = -x;
        }
        else if (k == 2)
        {
            v[0] = -x;
            v[2] = -z;
        }
        else
        {
            v[0] = -z;
            v[2] = x;
        }
    };
    for (size_t i = start; i < verts.size(); ++i)
    {
        rot(verts[i].position);
        rot(verts[i].normal);
    }
}

// Applies T(tx, 0, 0) * Ry(yawDeg) * Rx(pitchDeg) to a rider's fixed sitting leg.
void transformLegVertices(std::vector<TrainVertex> &verts, size_t start, float tx, float yawDeg,
                          float pitchDeg)
{
    const float degToRad = 3.14159265358979323846f / 180.0f;
    const float cp = cosf(pitchDeg * degToRad), sp = sinf(pitchDeg * degToRad);
    const float cy = cosf(yawDeg * degToRad), sy = sinf(yawDeg * degToRad);
    auto rot = [cp, sp, cy, sy](float v[3]) {
        const float x1 = v[0];
        const float y1 = v[1] * cp - v[2] * sp;
        const float z1 = v[1] * sp + v[2] * cp;
        v[0] = x1 * cy + z1 * sy;
        v[1] = y1;
        v[2] = -x1 * sy + z1 * cy;
    };
    for (size_t i = start; i < verts.size(); ++i)
    {
        rot(verts[i].position);
        verts[i].position[0] += tx;
        rot(verts[i].normal);
    }
}

MeshRange makeRange(size_t start, size_t end)
{
    return {static_cast<GLint>(start), static_cast<GLsizei>(end - start)};
}

// How long the furnace's and the coupling's edges stay sharp: rounded, but
// still a block and a bar.
const float kBlockSharpness = 1.5f;

// Every shape of the train, added to `v`.
Shapes buildShapes(std::vector<TrainVertex> &v, const Build &build)
{
    Shapes shapes;
    const bool smooth = build.level > 0;
    // a box of a rider, plain or smooth
    const auto skinBox = [&v, &build, smooth](float x0, float y0, float z0, float x1, float y1,
                                              float z1, float u, float tv, float w, float h,
                                              float d, float texW, float texH) {
        if (smooth)
            appendSmoothSkinBox(v, build, {x0, y0, z0}, {x1, y1, z1}, u, tv, w, h, d, texW, texH);
        else
            appendSkinBox(v, x0, y0, z0, x1, y1, z1, u, tv, w, h, d, texW, texH);
    };

    // Minecart: 16 pixels wide and 20 long, kRide pixels above the rails.
    {
        const size_t start = v.size();
        const float tw = 64.0f, th = 32.0f;
        const float edge[4] = {2, 0, 18, 2};
        if (smooth)
            appendSmoothCart(v, build, tw, th);
        else
        {
            appendQuad(
                v, 0, 1, 0,
                {{-8, 2, 10, 2, 28}, {8, 2, 10, 18, 28}, {8, 2, -10, 18, 12}, {-8, 2, -10, 2, 12}},
                tw, th);
            appendQuad(v, 0, -1, 0,
                       {{-8, 0, -10, 24, 12},
                        {8, 0, -10, 40, 12},
                        {8, 0, 10, 40, 28},
                        {-8, 0, 10, 24, 28}},
                       tw, th);
            appendPanelBox(v, -8, 0, -10, 8, 2, -9.99f, edge, tw, th);
            appendPanelBox(v, -8, 0, 9.99f, 8, 2, 10, edge, tw, th);
            appendPanelBox(v, -8, 0, -10, -7.99f, 2, 10, edge, tw, th);
            appendPanelBox(v, 7.99f, 0, -10, 8, 2, 10, edge, tw, th);
            for (const auto &panel : TrainModel::cartPanels)
            {
                const size_t sideStart = v.size();
                appendSkinBox(v, -8, 2, panel.z, 8, 10, panel.z + 2, 0, 0, 16, 8, 2, tw, th);
                rotateY90Vertices(v, sideStart, panel.turns);
            }
        }
        translateVertices(v, start, 0.0f, kRide * kPx, 0.0f);
        shapes.minecart = makeRange(start, v.size());
    }

    // Coupling bar between cars.
    {
        const size_t start = v.size();
        const float none[4] = {0, 0, 1, 1};
        if (smooth)
            appendMesh(v, smoothShape(smoothBlock({-0.6f, -0.6f, -16.0f}, {0.6f, 0.6f, -10.0f},
                                                  kBlockSharpness),
                                      build));
        else
            appendPanelBox(v, -0.6f, -0.6f, -16.0f, 0.6f, 0.6f, -10.0f, none, 1.0f, 1.0f);
        translateVertices(v, start, 0.0f, (kRide + 1.0f) * kPx, 0.0f);
        shapes.coupling = makeRange(start, v.size());
    }

    // Furnace inside the leading cart.
    {
        const float whole[4] = {0, 0, 16, 16};
        const float s = 6.0f;
        const float yOff = (kRide + 2.0f) * kPx;
        // smooth: one block, its faces sorted into the three pictures
        std::vector<TrainVertex> block;
        std::vector<int> sides;
        if (smooth)
        {
            const Smooth::Mesh mesh =
                smoothShape(smoothBlock({-s, 0, -s}, {s, 2 * s, s}, kBlockSharpness), build);
            appendMesh(block, mesh);
            for (const Smooth::Face &face : mesh.faces)
                sides.push_back(face.tag);
        }

        size_t start = v.size();
        if (smooth)
            appendSides(v, block, sides,
                        {Smooth::Left, Smooth::Right, Smooth::Bottom, Smooth::Back});
        else
            appendPanelBox(v, -s, 0, -s, s, 2 * s, s, whole, 16.0f, 16.0f);
        translateVertices(v, start, 0.0f, yOff, 0.0f);
        shapes.furnaceSides = makeRange(start, v.size());

        start = v.size();
        if (smooth)
            appendSides(v, block, sides, {Smooth::Top});
        else
            appendQuad(v, 0, 1, 0,
                       {{-s, 2 * s + 0.02f, s, 0, 16},
                        {s, 2 * s + 0.02f, s, 16, 16},
                        {s, 2 * s + 0.02f, -s, 16, 0},
                        {-s, 2 * s + 0.02f, -s, 0, 0}},
                       16.0f, 16.0f);
        translateVertices(v, start, 0.0f, yOff, 0.0f);
        shapes.furnaceTop = makeRange(start, v.size());

        start = v.size();
        if (smooth)
            appendSides(v, block, sides, {Smooth::Front});
        else
            appendQuad(v, 0, 0, 1,
                       {{-s, 0, s + 0.02f, 0, 16},
                        {s, 0, s + 0.02f, 16, 16},
                        {s, 2 * s, s + 0.02f, 16, 0},
                        {-s, 2 * s, s + 0.02f, 0, 0}},
                       16.0f, 16.0f);
        translateVertices(v, start, 0.0f, yOff, 0.0f);
        shapes.furnaceFront = makeRange(start, v.size());
    }

    // Riders: layout 0 for 64x64 skins (outer layers and separate left limbs),
    // layout 1 for older 64x32 skins.
    for (int layout = 0; layout < 2; ++layout)
    {
        const bool layers = layout == 0;
        const float th = layers ? 64.0f : 32.0f;
        RiderRanges &r = shapes.rider[layout];

        size_t start = v.size();
        for (int k = 0; k < 2; ++k)
        {
            const float s = k == 0 ? -1.0f : 1.0f;
            const float u = k == 0 || !layers ? 0.0f : 16.0f;
            const float tv = k == 0 || !layers ? 16.0f : 48.0f;
            const size_t legStart = v.size();
            skinBox(-2, -12, -2, 2, 0, 2, u, tv, 4, 12, 4, 64.0f, th);
            transformLegVertices(v, legStart, 1.9f * s * kPx, -18.0f * s, -81.0f);
        }
        r.legsInner = makeRange(start, v.size());

        if (layers)
        {
            start = v.size();
            for (int k = 0; k < 2; ++k)
            {
                const float s = k == 0 ? -1.0f : 1.0f;
                const size_t legStart = v.size();
                skinBox(-2.25f, -12.25f, -2.25f, 2.25f, 0.25f, 2.25f, 0, k == 0 ? 32.0f : 48.0f, 4,
                        12, 4, 64.0f, th);
                transformLegVertices(v, legStart, 1.9f * s * kPx, -18.0f * s, -81.0f);
            }
            r.legsOuter = makeRange(start, v.size());
        }

        // The same legs of someone on their feet: neither turned nor moved, as
        // turning those above upright would cross them.
        for (int k = 0; k < 2; ++k)
        {
            start = v.size();
            skinBox(-2, -12, -2, 2, 0, 2, k == 0 || !layers ? 0.0f : 16.0f,
                    k == 0 || !layers ? 16.0f : 48.0f, 4, 12, 4, 64.0f, th);
            r.legInner[k] = makeRange(start, v.size());
            if (!layers)
                continue;
            start = v.size();
            skinBox(-2.25f, -12.0f, -2.25f, 2.25f, 0.25f, 2.25f, 0, k == 0 ? 32.0f : 48.0f, 4, 12,
                    4, 64.0f, th);
            r.legOuter[k] = makeRange(start, v.size());
        }

        start = v.size();
        skinBox(-4, 0, -2, 4, 12, 2, 16, 16, 8, 12, 4, 64.0f, th);
        r.bodyInner = makeRange(start, v.size());
        if (layers)
        {
            start = v.size();
            skinBox(-4.25f, -0.25f, -2.25f, 4.25f, 12.25f, 2.25f, 16, 32, 8, 12, 4, 64.0f, th);
            r.bodyOuter = makeRange(start, v.size());
        }

        start = v.size();
        skinBox(-4, 0, -4, 4, 8, 4, 0, 0, 8, 8, 8, 64.0f, th);
        r.headInner = makeRange(start, v.size());
        start = v.size();
        skinBox(-4.5f, -0.5f, -4.5f, 4.5f, 8.5f, 4.5f, 32, 0, 8, 8, 8, 64.0f, th);
        r.headOuter = makeRange(start, v.size());

        for (int k = 0; k < 2; ++k)
        {
            const float u = k == 0 || !layers ? 40.0f : 32.0f;
            const float tv = k == 0 || !layers ? 16.0f : 48.0f;
            const float x0 = k == 0 ? -3.0f : -1.0f;
            start = v.size();
            skinBox(x0, -10, -2, x0 + 4, 2, 2, u, tv, 4, 12, 4, 64.0f, th);
            r.armInner[k] = makeRange(start, v.size());
            if (layers)
            {
                start = v.size();
                skinBox(x0 - 0.25f, -10.25f, -2.25f, x0 + 4.25f, 2.25f, 2.25f,
                        k == 0 ? 40.0f : 48.0f, k == 0 ? 32.0f : 48.0f, 4, 12, 4, 64.0f, th);
                r.armOuter[k] = makeRange(start, v.size());
            }
        }
    }
    return shapes;
}

void makeGrandTrain(std::vector<TrainVertex> &v);

void ensureMesh()
{
    if (!gMesh.vertices.empty())
        return;
    for (int level = 0; level <= TrainModel::kMaxSubdivision; ++level)
        gMesh.shapes[level] = buildShapes(gMesh.vertices, {level, false});
    makeGrandTrain(gMesh.vertices);
    gMesh.bufferStale = true;
}

bool bindMesh()
{
    ensureMesh();
    if (gMesh.vertices.empty())
        return false;

    const size_t quads = gMesh.vertices.size() / 4;
    if (gMesh.indices.size() != quads * 6)
    {
        gMesh.indices.clear();
        gMesh.indices.reserve(quads * 6);
        for (size_t quad = 0; quad < quads; ++quad)
            for (unsigned int corner : {0u, 1u, 2u, 0u, 2u, 3u})
                gMesh.indices.push_back(static_cast<unsigned int>(quad * 4) + corner);
        gMesh.bufferStale = true;
    }

    const char *base = reinterpret_cast<const char *>(gMesh.vertices.data());
    if (GLAD_GL_VERSION_1_5)
    {
        if (gMesh.buffer == 0)
        {
            GLuint buffers[2] = {};
            glGenBuffers(2, buffers);
            gMesh.buffer = buffers[0];
            gMesh.indexBuffer = buffers[1];
            gMesh.bufferStale = true;
        }
        glBindBuffer(GL_ARRAY_BUFFER, gMesh.buffer);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, gMesh.indexBuffer);
        if (gMesh.bufferStale)
        {
            glBufferData(GL_ARRAY_BUFFER,
                         static_cast<GLsizeiptr>(gMesh.vertices.size() * sizeof(TrainVertex)),
                         gMesh.vertices.data(), GL_STATIC_DRAW);
            glBufferData(GL_ELEMENT_ARRAY_BUFFER,
                         static_cast<GLsizeiptr>(gMesh.indices.size() * sizeof(unsigned int)),
                         gMesh.indices.data(), GL_STATIC_DRAW);
            gMesh.bufferStale = false;
        }
        base = nullptr;
    }

    const GLsizei stride = static_cast<GLsizei>(sizeof(TrainVertex));
    glClientActiveTexture(GL_TEXTURE0);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_NORMAL_ARRAY);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glVertexPointer(3, GL_FLOAT, stride, base + offsetof(TrainVertex, position));
    glNormalPointer(GL_FLOAT, stride, base + offsetof(TrainVertex, normal));
    glTexCoordPointer(2, GL_FLOAT, stride, base + offsetof(TrainVertex, texCoord));
    return true;
}

void drawRange(const MeshRange &r)
{
    if (r.count <= 0)
        return;
    // from the index buffer bound, or the memory (bindMesh())
    const size_t first = static_cast<size_t>(r.first / 4 * 6);
    const void *indices = gMesh.indexBuffer != 0
                              ? reinterpret_cast<const void *>(first * sizeof(unsigned int))
                              : static_cast<const void *>(gMesh.indices.data() + first);
    glDrawElements(GL_TRIANGLES, r.count / 4 * 6, GL_UNSIGNED_INT, indices);
}

// The see-through layer of a skin (a hat, a jacket's collar): cut out where
// it is see-through, which the lighting shader does by itself; the fixed
// pipeline needs the alpha test for it.
void drawOuterRange(const MeshRange &r)
{
    if (gShadowPass || r.count <= 0)
        return;
    if (gFixedPipeline)
    {
        glEnable(GL_ALPHA_TEST);
        glAlphaFunc(GL_GREATER, 0.5f);
    }
    drawRange(r);
    if (gFixedPipeline)
        glDisable(GL_ALPHA_TEST);
}

void bind(unsigned int texture)
{
    if (!gShadowPass)
        glBindTexture(GL_TEXTURE_2D, texture);
}

// ---------------------------------------------------------------------
// The grand train's shapes: in world units, the rails' tops at
// RailNetwork::Bed::kRailTop, each about the middle of its own frame
// (CarPlacement), facing +z as the carts do
// ---------------------------------------------------------------------
using Bed = RailNetwork::Bed;

// One picture of 4 x 4 paints, each 16 x 16 pixels.
enum Paint
{
    Green,
    Black,
    Brass,
    Red,
    Planks,
    Panel,
    Canvas,
    Cream,
    Pane,
    Fire,
    Lamp,
    Velvet,
    Coal,
    Bright,
    Spokes,
    Bellows
};
constexpr int kPaint = 16;
constexpr float kPaintPixels = 1.0f / kPx; // to a unit: as the riders' are

Picture grandPicture()
{
    Picture p = blankPicture(4 * kPaint, 4 * kPaint);
    const auto x0 = [](int paint) { return paint % 4 * kPaint; };
    const auto y0 = [](int paint) { return paint / 4 * kPaint; };
    const Colour colours[] = {{34, 78, 58},    {50, 52, 58},    {214, 166, 70},  {160, 44, 36},
                              {112, 62, 34},   {140, 82, 44},   {74, 76, 82},    {226, 208, 168},
                              {255, 206, 120}, {255, 150, 44},  {255, 240, 196}, {150, 38, 44},
                              {34, 32, 34},    {176, 180, 188}, {58, 30, 28},    {44, 42, 46}};
    const int noises[] = {4, 5, 9, 6, 7, 7, 6, 5, 8, 18, 6, 7, 12, 8, 4, 4};
    for (int k = 0; k < 16; ++k)
        fill(p, x0(k), y0(k), kPaint, kPaint, colours[k], noises[k],
             701u + static_cast<unsigned int>(k));
    // boards: upright on the coaches' sides, with a dark joint every four
    for (int i = 3; i < kPaint; i += 4)
    {
        fill(p, x0(Planks) + i, y0(Planks), 1, kPaint, Colour{70, 36, 20}, 4, 721u);
        fill(p, x0(Panel), y0(Panel) + i, kPaint, 1, Colour{104, 58, 32}, 4, 722u);
        fill(p, x0(Bellows) + i, y0(Bellows), 1, kPaint, Colour{22, 20, 24}, 2, 723u);
        fill(p, x0(Canvas), y0(Canvas) + i, kPaint, 1, Colour{62, 64, 70}, 3, 724u);
    }
    // a window of two by three panes in a dark frame, brighter low down
    // where the lamps are
    for (int y = 0; y < kPaint; ++y)
        for (int x = 0; x < kPaint; ++x)
        {
            const bool frame = x == 0 || x == 15 || y == 0 || y == 15;
            const bool bar = x == 7 || x == 8 || y == 5 || y == 10;
            if (frame)
                put(p, x0(Pane) + x, y0(Pane) + y, 96, 54, 28);
            else if (bar)
                put(p, x0(Pane) + x, y0(Pane) + y, 122, 72, 36);
            else if (y > 10)
                put(p, x0(Pane) + x, y0(Pane) + y, 255, 222, 150);
        }
    // the grate: dark bars over the fire, white hot at the bottom
    for (int y = 0; y < kPaint; ++y)
        for (int x = 0; x < kPaint; ++x)
        {
            if (y > 9 && PixelArt::hash(x, y, 731u) % 3 != 0)
                put(p, x0(Fire) + x, y0(Fire) + y, 255, 224, 120);
            if (x % 4 == 0 || y == 0 || y == 15)
                put(p, x0(Fire) + x, y0(Fire) + y, 40, 30, 28);
        }
    // a wheel's side: rim, twelve spokes, hub
    for (int y = 0; y < kPaint; ++y)
        for (int x = 0; x < kPaint; ++x)
        {
            const float dx = static_cast<float>(x) - 7.5f, dy = static_cast<float>(y) - 7.5f;
            const float r = hypotf(dx, dy);
            const float turn = atan2f(dy, dx) * 6.0f / 3.14159265f;
            const bool spoke = fabsf(turn - roundf(turn)) < 0.2f;
            if (r > 6.4f)
                put(p, x0(Spokes) + x, y0(Spokes) + y, 168, 172, 180);
            else if (r < 2.0f)
                put(p, x0(Spokes) + x, y0(Spokes) + y, 214, 166, 70);
            else if (spoke)
                put(p, x0(Spokes) + x, y0(Spokes) + y, 176, 52, 42);
        }
    return p;
}

Pnt3f minus(const Pnt3f &a, const Pnt3f &b)
{
    return Pnt3f(a.x - b.x, a.y - b.y, a.z - b.z);
}

float dot(const Pnt3f &a, const Pnt3f &b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

float size(const Pnt3f &v)
{
    return sqrtf(dot(v, v));
}

// Adds to one shape at a time.
class Smith
{
  public:
    explicit Smith(std::vector<TrainVertex> &out) : m_out(out), m_start(out.size())
    {
    }
    // What was added since the last time.
    MeshRange done()
    {
        const MeshRange range = makeRange(m_start, m_out.size());
        m_start = m_out.size();
        return range;
    }

    // Four corners, counter-clockwise from the outside, from the lower left.
    // `whole`: the paint once over it all, else in pieces no larger than it.
    void face(const Pnt3f &a, const Pnt3f &b, const Pnt3f &c, const Pnt3f &d, Paint paint,
              bool whole = false)
    {
        const Pnt3f across = minus(b, a), up = minus(d, a);
        Pnt3f normal = across * up;
        if (dot(normal, normal) < 1.0e-12f)
            normal = across * minus(c, a);
        normal.normalize();
        const float wide = (std::max)(size(across), size(minus(c, d))) * kPaintPixels;
        const float tall = (std::max)(size(up), size(minus(c, b))) * kPaintPixels;
        const int nx = whole ? 1 : (std::max)(1, static_cast<int>(ceilf(wide / kPaint - 0.05f)));
        const int ny = whole ? 1 : (std::max)(1, static_cast<int>(ceilf(tall / kPaint - 0.05f)));
        const float w = whole ? kPaint : (std::min)(1.0f * kPaint, wide / static_cast<float>(nx));
        const float h = whole ? kPaint : (std::min)(1.0f * kPaint, tall / static_cast<float>(ny));
        const auto at = [&](int i, int j) {
            const float s = static_cast<float>(i) / static_cast<float>(nx);
            const float t = static_cast<float>(j) / static_cast<float>(ny);
            return a * ((1.0f - s) * (1.0f - t)) + b * (s * (1.0f - t)) + c * (s * t) +
                   d * ((1.0f - s) * t);
        };
        for (int j = 0; j < ny; ++j)
            for (int i = 0; i < nx; ++i)
            {
                corner(at(i, j), normal, paint, 0.0f, h);
                corner(at(i + 1, j), normal, paint, w, h);
                corner(at(i + 1, j + 1), normal, paint, w, 0.0f);
                corner(at(i, j + 1), normal, paint, 0.0f, 0.0f);
            }
    }

    void box(float x0, float y0, float z0, float x1, float y1, float z1, Paint paint)
    {
        const Pnt3f p[8] = {Pnt3f(x0, y0, z0), Pnt3f(x1, y0, z0), Pnt3f(x1, y1, z0),
                            Pnt3f(x0, y1, z0), Pnt3f(x0, y0, z1), Pnt3f(x1, y0, z1),
                            Pnt3f(x1, y1, z1), Pnt3f(x0, y1, z1)};
        block(p, paint);
    }
    // On both sides of the middle: from x0 to x1, and from -x1 to -x0.
    void boxes(float x0, float y0, float z0, float x1, float y1, float z1, Paint paint)
    {
        box(x0, y0, z0, x1, y1, z1, paint);
        box(-x1, y0, z0, -x0, y1, z1, paint);
    }
    // A bar from a to b, so wide and so high.
    void bar(const Pnt3f &a, const Pnt3f &b, float wide, float high, Paint paint)
    {
        Pnt3f along = minus(b, a), side, up;
        along.normalize();
        makeTrackFrame(along, side, up);
        side = side * (0.5f * wide);
        up = up * (0.5f * high);
        const Pnt3f p[8] = {
            minus(minus(a, side), up), minus(a + side, up), a + side + up, minus(a, side) + up,
            minus(minus(b, side), up), minus(b + side, up), b + side + up, minus(b, side) + up};
        block(p, paint);
    }

    // Round, from a to b, as thick as r0 there and r1 there; closed at the ends
    // it has a cap on.
    void tube(const Pnt3f &a, const Pnt3f &b, float r0, float r1, int sides, Paint paint, bool capA,
              bool capB, Paint cap)
    {
        Pnt3f along = minus(b, a), side, up;
        const float length = size(along);
        along.normalize();
        makeTrackFrame(along, side, up);
        const float lean = (r0 - r1) / length;
        const auto way = [&](int i) {
            const float t = 6.2831853f * static_cast<float>(i) / static_cast<float>(sides);
            return side * cosf(t) + up * sinf(t);
        };
        const float w = (std::min)(1.0f * kPaint, 6.2831853f * (std::max)(r0, r1) * kPaintPixels /
                                                      static_cast<float>(sides));
        const float h = (std::min)(1.0f * kPaint, length * kPaintPixels);
        for (int i = 0; i < sides; ++i)
        {
            const Pnt3f from = way(i), to = way(i + 1);
            Pnt3f n0 = from + along * lean, n1 = to + along * lean;
            n0.normalize();
            n1.normalize();
            // (on round the paint, and back at its edge)
            const float u = fmodf(static_cast<float>(i) * w, (std::max)(1.0f, kPaint - w));
            corner(a + from * r0, n0, paint, u, h);
            corner(a + to * r0, n1, paint, u + w, h);
            corner(b + to * r1, n1, paint, u + w, 0.0f);
            corner(b + from * r1, n0, paint, u, 0.0f);
        }
        if (capA)
            disc(a, along * -1.0f, r0, sides, cap);
        if (capB)
            disc(b, along, r1, sides, cap);
    }
    // The paint once over a round plate that looks along `normal`; `sides` even.
    void disc(const Pnt3f &at, const Pnt3f &normal, float radius, int sides, Paint paint)
    {
        Pnt3f side, up;
        makeTrackFrame(normal, side, up);
        const auto rim = [&](int i) {
            const float t = 6.2831853f * static_cast<float>(i) / static_cast<float>(sides);
            const float c = cosf(t), s = sinf(t);
            corner(at + side * (radius * c) + up * (radius * s), normal, paint,
                   (0.5f + 0.49f * c) * kPaint, (0.5f - 0.49f * s) * kPaint);
        };
        for (int i = 0; i < sides; i += 2)
        {
            corner(at, normal, paint, 0.5f * kPaint, 0.5f * kPaint);
            rim(i);
            rim(i + 1);
            rim(i + 2);
        }
    }

    // A roof: its right half's outline (x, y) from the eaves up to the ridge
    // or the last flat piece, the same on the left, from z0 to z1.
    void roof(const std::vector<std::pair<float, float>> &half, float z0, float z1, Paint paint)
    {
        for (size_t i = 0; i + 1 < half.size(); ++i)
        {
            const float ax = half[i].first, ay = half[i].second;
            const float bx = half[i + 1].first, by = half[i + 1].second;
            face(Pnt3f(ax, ay, z1), Pnt3f(ax, ay, z0), Pnt3f(bx, by, z0), Pnt3f(bx, by, z1), paint);
            face(Pnt3f(-ax, ay, z0), Pnt3f(-ax, ay, z1), Pnt3f(-bx, by, z1), Pnt3f(-bx, by, z0),
                 paint);
            face(Pnt3f(-ax, ay, z1), Pnt3f(ax, ay, z1), Pnt3f(bx, by, z1), Pnt3f(-bx, by, z1),
                 paint);
            face(Pnt3f(ax, ay, z0), Pnt3f(-ax, ay, z0), Pnt3f(-bx, by, z0), Pnt3f(bx, by, z0),
                 paint);
        }
        const float x = half.back().first, y = half.back().second;
        face(Pnt3f(-x, y, z1), Pnt3f(x, y, z1), Pnt3f(x, y, z0), Pnt3f(-x, y, z0), paint);
        const float ex = half.front().first, ey = half.front().second;
        face(Pnt3f(-ex, ey, z0), Pnt3f(ex, ey, z0), Pnt3f(ex, ey, z1), Pnt3f(-ex, ey, z1), paint);
    }
    // A thin plate on both sides, with the paint once over it: a window.
    void panes(float x, float y0, float z0, float y1, float z1, Paint paint)
    {
        face(Pnt3f(x, y0, z1), Pnt3f(x, y0, z0), Pnt3f(x, y1, z0), Pnt3f(x, y1, z1), paint, true);
        face(Pnt3f(-x, y0, z0), Pnt3f(-x, y0, z1), Pnt3f(-x, y1, z1), Pnt3f(-x, y1, z0), paint,
             true);
    }

  private:
    // p: the four corners at one end, counter-clockwise seen from the other,
    // then those at that.
    void block(const Pnt3f (&p)[8], Paint paint)
    {
        face(p[4], p[5], p[6], p[7], paint);
        face(p[1], p[0], p[3], p[2], paint);
        face(p[5], p[1], p[2], p[6], paint);
        face(p[0], p[4], p[7], p[3], paint);
        face(p[7], p[6], p[2], p[3], paint);
        face(p[0], p[1], p[5], p[4], paint);
    }
    void corner(const Pnt3f &at, const Pnt3f &normal, Paint paint, float u, float v)
    {
        TrainVertex vertex;
        vertex.position[0] = at.x;
        vertex.position[1] = at.y;
        vertex.position[2] = at.z;
        vertex.normal[0] = normal.x;
        vertex.normal[1] = normal.y;
        vertex.normal[2] = normal.z;
        // (not quite to the edge: there the next paint begins)
        const auto within = [](float t) { return fminf(fmaxf(t, 0.02f), kPaint - 0.02f); };
        vertex.texCoord[0] = (static_cast<float>(paint % 4 * kPaint) + within(u)) / (4 * kPaint);
        vertex.texCoord[1] = (static_cast<float>(paint / 4 * kPaint) + within(v)) / (4 * kPaint);
        m_out.push_back(vertex);
    }

    std::vector<TrainVertex> &m_out;
    size_t m_start;
};

// Along the locomotive: how far each thing is behind its front.
constexpr float kEngineMiddle = 7.4f; // where its frame is
constexpr float kEngineRests[2] = {3.2f, 11.6f};
constexpr float kDrivers = 9.5f, kDriversApart = 2.6f; // the driving wheels
constexpr float kDriver = 1.2f, kSmall = 0.65f;        // the wheels' radii
constexpr float kCrank = 0.6f, kRod = 3.4f;            // of the drivers; the main rod's length
constexpr float kCoachRests = 3.6f;                    // from a coach's middle to its trucks
constexpr float kAxles = 1.0f;                         // from a truck's middle
constexpr float kCoachHalf = 5.65f;                    // to the end of its vestibules
constexpr float kFloor = 1.75f;
constexpr float kGrandHips = 2.2f, kGrandSeat = -0.7f; // where the riders have theirs

struct GrandShapes
{
    MeshRange engine, engineIron, engineBrass, cabPanes, fire, lamp;
    MeshRange engineTruck, driver, sideRod[2], mainRod[2];
    MeshRange coach, coachIron, coachBrass, coachPanes, coachInside;
    MeshRange truck, axle, coupler, gangway;
} gGrand;

// Two wheels and what is between them, about their axle.
void makeAxle(Smith &smith, float radius, int sides, bool cranks)
{
    const auto x = [](float at) { return Pnt3f(at, 0.0f, 0.0f); };
    for (const float s : {-1.0f, 1.0f})
    {
        smith.tube(x(s * (Bed::kGauge - 0.18f)), x(s * (Bed::kGauge + 0.18f)), radius, radius,
                   sides, Bright, false, true, Spokes);
        // the flange, inside the rail
        smith.tube(x(s * (Bed::kGauge - 0.27f)), x(s * (Bed::kGauge - 0.18f)), radius + 0.10f,
                   radius + 0.10f, sides, Black, true, true, Black);
        if (cranks)
        {
            // (a quarter turn apart, so that it never stands on both)
            const float y = s < 0.0f ? 0.0f : kCrank, z = s < 0.0f ? kCrank : 0.0f;
            smith.tube(Pnt3f(s * (Bed::kGauge + 0.18f), y, z), Pnt3f(s * 2.24f, y, z), 0.15f, 0.15f,
                       8, Bright, false, true, Bright);
        }
    }
    smith.tube(x(-Bed::kGauge), x(Bed::kGauge), 0.16f, 0.16f, 8, Black, false, false, Black);
}

void makeEngine(Smith &smith)
{
    // z of what is so far behind the front
    const auto at = [](float behind) { return kEngineMiddle - behind; };
    const auto p = [&at](float x, float y, float behind) { return Pnt3f(x, y, at(behind)); };
    constexpr float kAxis = 3.65f; // the boiler's

    // painted: the boiler, the cab, the boards along it
    smith.tube(p(0, kAxis, 9.3f), p(0, kAxis, 6.4f), 1.55f, 1.55f, 20, Green, false, false, Green);
    smith.box(-1.75f, 3.2f, at(10.7f), 1.75f, 5.1f, at(9.2f), Green); // the firebox
    smith.boxes(1.3f, 3.08f, at(10.6f), 2.6f, 3.22f, at(2.4f), Black);
    smith.boxes(2.6f, 2.96f, at(10.6f), 2.68f, 3.26f, at(2.4f), Red);
    smith.box(-2.5f, 1.85f, at(2.35f), 2.5f, 2.55f, at(1.95f), Red); // the front beam
    smith.box(-1.2f, 1.9f, at(14.6f), 1.2f, 3.1f, at(2.3f), Black);  // the frame
    // the cab: below, posts and above, round its windows; and its floor
    smith.box(-2.55f, 2.9f, at(14.4f), 2.55f, 3.05f, at(10.6f), Planks);
    smith.boxes(2.55f, 2.2f, at(14.4f), 2.7f, 4.15f, at(10.6f), Green);
    smith.boxes(2.55f, 4.15f, at(11.2f), 2.7f, 5.45f, at(10.6f), Green);
    smith.boxes(2.55f, 4.15f, at(14.4f), 2.7f, 5.45f, at(13.6f), Green);
    smith.boxes(2.55f, 5.45f, at(14.4f), 2.7f, 6.0f, at(10.6f), Green);
    smith.box(-2.55f, 3.05f, at(10.75f), 2.55f, 6.0f, at(10.6f), Green);
    smith.box(-2.55f, 2.2f, at(14.4f), 2.55f, 4.3f, at(14.25f), Green); // open over the bunker
    smith.boxes(2.15f, 4.3f, at(14.4f), 2.55f, 6.0f, at(14.25f), Green);
    smith.roof({{3.0f, 5.95f}, {2.95f, 6.1f}, {2.1f, 6.6f}, {1.0f, 6.85f}}, at(14.75f), at(10.1f),
               Canvas);
    smith.box(-0.6f, 6.85f, at(13.2f), 0.6f, 7.02f, at(11.8f), Black); // its hatch
    smith.box(-1.85f, 2.2f, at(14.8f), 1.85f, 3.9f, at(14.4f), Black); // the bunker
    smith.box(-1.65f, 3.9f, at(14.75f), 1.65f, 4.15f, at(14.4f), Coal);
    gGrand.engine = smith.done();

    // iron: smokebox, chimney, cowcatcher
    smith.tube(p(0, kAxis, 6.4f), p(0, kAxis, 2.6f), 1.62f, 1.62f, 20, Black, true, true, Black);
    smith.tube(p(0, kAxis, 2.6f), p(0, kAxis, 2.42f), 1.3f, 1.2f, 20, Black, false, true, Black);
    smith.box(-1.0f, 2.0f, at(6.2f), 1.0f, 3.0f, at(2.7f), Black); // its saddle
    smith.tube(p(0, 5.0f, 5.9f), p(0, 5.4f, 5.9f), 0.8f, 0.58f, 14, Black, false, false, Black);
    smith.tube(p(0, 5.4f, 5.9f), p(0, 6.5f, 5.9f), 0.52f, 0.56f, 14, Black, false, false, Black);
    smith.tube(p(0, 6.5f, 5.9f), p(0, 7.0f, 5.9f), 0.56f, 0.88f, 14, Black, false, true, Coal);
    // the lantern's case, on the smokebox's door: low, so that whoever drives
    // sees the rails over it
    smith.box(-0.5f, 4.32f, at(2.5f), 0.5f, 4.42f, at(1.72f), Black);
    smith.box(-0.45f, 5.14f, at(2.5f), 0.45f, 5.24f, at(1.74f), Black);
    smith.boxes(0.38f, 4.42f, at(2.5f), 0.45f, 5.14f, at(1.8f), Black);
    // (its bars: from the beam down and forward to a point between the rails)
    for (int i = -4; i <= 4; ++i)
    {
        const float x = 0.5f * static_cast<float>(i);
        smith.bar(p(0.95f * x, 2.0f, 1.95f), p(1.08f * x, 0.92f, 0.12f + 0.62f * fabsf(x)), 0.16f,
                  0.16f, Red);
    }
    for (const float s : {-1.0f, 1.0f})
        smith.bar(p(s * 2.3f, 0.92f, 1.45f), p(0, 0.92f, 0.1f), 0.2f, 0.2f, Red);
    gGrand.engineIron = smith.done();

    // brass: the rims and bands, domes, a bell, rails to hold on to
    smith.tube(p(0, 6.98f, 5.9f), p(0, 7.12f, 5.9f), 0.95f, 0.95f, 14, Brass, true, false, Brass);
    smith.tube(p(0, kAxis, 2.66f), p(0, kAxis, 2.56f), 1.66f, 1.66f, 20, Brass, true, true, Black);
    for (const float s : {6.4f, 7.5f, 8.6f})
        smith.tube(p(0, kAxis, s + 0.14f), p(0, kAxis, s), 1.6f, 1.6f, 20, Brass, true, true,
                   Brass);
    smith.tube(p(0, 5.0f, 7.9f), p(0, 5.75f, 7.9f), 0.62f, 0.58f, 14, Brass, false, false, Brass);
    smith.tube(p(0, 5.75f, 7.9f), p(0, 6.1f, 7.9f), 0.58f, 0.22f, 14, Brass, false, true, Brass);
    smith.tube(p(0, 5.0f, 9.5f), p(0, 5.7f, 9.5f), 0.3f, 0.3f, 10, Brass, false, true, Brass);
    smith.tube(p(0, 5.55f, 7.05f), p(0, 5.95f, 7.05f), 0.32f, 0.12f, 10, Brass, true, true, Brass);
    smith.boxes(0.33f, 5.1f, at(7.1f), 0.39f, 5.95f, at(7.0f), Brass);
    for (const float s : {-1.0f, 1.0f})
        smith.bar(p(s * 1.72f, 4.35f, 10.6f), p(s * 1.72f, 4.35f, 3.0f), 0.08f, 0.08f, Brass);
    smith.boxes(2.7f, 4.05f, at(14.4f), 2.74f, 4.15f, at(10.6f), Brass);
    smith.boxes(2.7f, 5.45f, at(14.4f), 2.74f, 5.55f, at(10.6f), Brass);
    gGrand.engineBrass = smith.done();

    smith.panes(2.62f, 4.15f, at(13.6f), 5.45f, at(11.2f), Pane);
    smith.face(p(1.75f, 4.3f, 10.58f), p(2.5f, 4.3f, 10.58f), p(2.5f, 5.5f, 10.58f),
               p(1.75f, 5.5f, 10.58f), Pane, true);
    smith.face(p(-2.5f, 4.3f, 10.58f), p(-1.75f, 4.3f, 10.58f), p(-1.75f, 5.5f, 10.58f),
               p(-2.5f, 5.5f, 10.58f), Pane, true);
    gGrand.cabPanes = smith.done();

    // the fire: behind the round grate in front, and on the firebox's sides
    smith.disc(p(0, 3.4f, 2.4f), Pnt3f(0, 0, 1), 0.8f, 14, Fire);
    smith.panes(1.77f, 3.45f, at(10.45f), 4.35f, at(9.4f), Fire);
    gGrand.fire = smith.done();

    smith.disc(p(0, 4.78f, 1.8f), Pnt3f(0, 0, 1), 0.36f, 12, Lamp);
    smith.panes(0.46f, 4.55f, at(2.35f), 5.02f, at(1.95f), Lamp);
    gGrand.lamp = smith.done();

    // the drivers' truck (its middle at kDrivers), with the cylinders
    const float y = Bed::kRailTop + kDriver;
    const auto z = [](float behind) { return kDrivers - behind; };
    smith.boxes(1.0f, 1.5f, z(13.2f), 1.25f, 2.2f, z(5.4f), Black);
    for (const float s : {-1.0f, 1.0f})
    {
        smith.tube(Pnt3f(s * 2.25f, y, z(5.2f)), Pnt3f(s * 2.25f, y, z(3.7f)), 0.46f, 0.46f, 12,
                   Black, true, true, Brass);
        smith.bar(Pnt3f(s * 2.25f, y + 0.3f, z(6.9f)), Pnt3f(s * 2.25f, y + 0.3f, z(5.2f)), 0.1f,
                  0.1f, Bright);
        smith.bar(Pnt3f(s * 2.25f, y, z(6.1f)), Pnt3f(s * 2.25f, y, z(5.2f)), 0.12f, 0.12f, Bright);
        smith.bar(Pnt3f(s * 1.2f, y, z(4.5f)), Pnt3f(s * 2.0f, y, z(4.5f)), 0.8f, 0.5f, Black);
    }
    gGrand.engineTruck = smith.done();
    makeAxle(smith, kDriver, 18, true);
    gGrand.driver = smith.done();
    for (int k = 0; k < 2; ++k)
    {
        // each about the middle driver's pin
        const float s = k == 0 ? -1.0f : 1.0f;
        smith.box(s * 1.98f - 0.05f, -0.13f, -kDriversApart, s * 1.98f + 0.05f, 0.13f,
                  kDriversApart, Bright);
        for (const float pin : {-kDriversApart, 0.0f, kDriversApart})
            smith.box(s * 1.98f - 0.07f, -0.24f, pin - 0.24f, s * 1.98f + 0.07f, 0.24f, pin + 0.24f,
                      Bright);
        gGrand.sideRod[k] = smith.done();
        smith.box(s * 2.16f - 0.05f, -0.12f, 0.0f, s * 2.16f + 0.05f, 0.12f, kRod, Bright);
        smith.box(s * 2.16f - 0.07f, -0.25f, -0.25f, s * 2.16f + 0.07f, 0.25f, 0.25f, Brass);
        smith.box(s * 2.25f - 0.14f, -0.25f, kRod - 0.25f, s * 2.25f + 0.14f, 0.25f, kRod + 0.25f,
                  Bright);
        gGrand.mainRod[k] = smith.done();
    }
}

void makeCoach(Smith &smith)
{
    constexpr float kIn = 2.55f, kOut = 2.7f, kEnd = 4.65f, kEaves = 6.0f;
    constexpr float kSill = 3.4f, kHead = 5.75f; // of the windows
    // From the middle to each end: a wide opening, a post, a window, ...
    constexpr float kOpen = 1.15f, kWindow = 1.25f, kPost = 0.33f;
    smith.boxes(kIn, kFloor - 0.2f, -kEnd, kOut, kSill, kEnd, Planks);
    smith.boxes(kIn, kHead, -kEnd, kOut, kEaves, kEnd, Cream);
    for (const float s : {-1.0f, 1.0f})
    {
        const auto z = [&](float a, float b) {
            smith.boxes(kIn, kSill, (std::min)(s * a, s * b), kOut, kHead, (std::max)(s * a, s * b),
                        Planks);
        };
        const float first = kOpen + kPost, second = first + kWindow + kPost;
        z(kOpen, first);
        z(first + kWindow, second);
        z(second + kWindow, kEnd);
        // the end wall, the vestibule narrower than the body, and its door
        const float wall = s * kEnd, end = s * kCoachHalf;
        smith.box(-kIn, kFloor, (std::min)(wall, wall - s * 0.12f), kIn, kEaves,
                  (std::max)(wall, wall - s * 0.12f), Planks);
        smith.box(-1.85f, kFloor - 0.2f, (std::min)(wall, end), 1.85f, 5.8f, (std::max)(wall, end),
                  Panel);
        smith.roof({{1.95f, 5.8f}, {1.85f, 5.95f}, {1.0f, 6.3f}}, (std::min)(wall, end + s * 0.05f),
                   (std::max)(wall, end + s * 0.05f), Canvas);
    }
    // the roof, and the clerestory along it
    smith.roof({{2.95f, kEaves - 0.02f}, {2.92f, 6.12f}, {2.1f, 6.45f}, {1.2f, 6.6f}}, -kEnd - 0.1f,
               kEnd + 0.1f, Canvas);
    smith.box(-1.1f, 6.55f, -kEnd + 0.3f, 1.1f, 6.98f, kEnd - 0.3f, Planks);
    smith.roof({{1.35f, 6.96f}, {1.3f, 7.04f}, {0.6f, 7.16f}}, -kEnd + 0.1f, kEnd - 0.1f, Canvas);
    gGrand.coach = smith.done();

    smith.box(-2.4f, 1.45f, -5.3f, 2.4f, 1.6f, 5.3f, Black);
    smith.boxes(2.1f, 1.2f, -5.3f, 2.3f, 1.6f, 5.3f, Black);
    smith.box(-1.7f, 1.25f, -5.75f, 1.7f, 1.75f, -5.3f, Black); // the beams at its ends
    smith.box(-1.7f, 1.25f, 5.3f, 1.7f, 1.75f, 5.75f, Black);
    for (const float s : {-1.0f, 1.0f}) // the rods that hold its middle up
    {
        smith.bar(Pnt3f(s * 2.2f, 1.25f, -2.3f), Pnt3f(s * 2.2f, 0.95f, -0.9f), 0.1f, 0.1f, Black);
        smith.bar(Pnt3f(s * 2.2f, 0.95f, -0.9f), Pnt3f(s * 2.2f, 0.95f, 0.9f), 0.1f, 0.1f, Black);
        smith.bar(Pnt3f(s * 2.2f, 0.95f, 0.9f), Pnt3f(s * 2.2f, 1.25f, 2.3f), 0.1f, 0.1f, Black);
        smith.box(-1.9f, 1.55f, s * 5.15f - 0.4f, 1.9f, 1.65f, s * 5.15f + 0.4f, Black);
        for (const float end : {-5.15f, 5.15f}) // steps up to the doors
            smith.box(s * 2.1f - 0.25f, 1.0f, end - 0.35f, s * 2.1f + 0.25f, 1.1f, end + 0.35f,
                      Black);
    }
    gGrand.coachIron = smith.done();

    smith.boxes(kOut, kSill - 0.12f, -kEnd, kOut + 0.05f, kSill, kEnd, Brass);
    smith.boxes(kOut, kHead, -kEnd, kOut + 0.05f, kHead + 0.1f, kEnd, Brass);
    smith.boxes(kOut, 1.9f, -kEnd, kOut + 0.05f, 2.0f, kEnd, Brass);
    for (const float x : {-1.7f, 1.7f})
        for (const float s : {-1.0f, 1.0f})
            smith.box(x - 0.05f, 2.4f, s * 5.7f - 0.05f, x + 0.05f, 4.6f, s * 5.7f + 0.05f, Brass);
    gGrand.coachBrass = smith.done();

    for (const float s : {-1.0f, 1.0f})
        for (const float from : {kOpen + kPost, kOpen + 2.0f * kPost + kWindow})
        {
            const float a = s * from, b = s * (from + kWindow);
            smith.panes(2.62f, kSill, (std::min)(a, b), kHead, (std::max)(a, b), Pane);
        }
    for (int i = -3; i <= 3; ++i) // the clerestory's
    {
        const float z = 1.2f * static_cast<float>(i);
        smith.panes(1.12f, 6.64f, z - 0.45f, 6.92f, z + 0.45f, Pane);
    }
    smith.panes(1.87f, 3.7f, 4.95f, 5.2f, 5.4f, Pane); // the vestibules'
    smith.panes(1.87f, 3.7f, -5.4f, 5.2f, -4.95f, Pane);
    gGrand.coachPanes = smith.done();

    // inside: the floor, the ceiling, benches down both sides
    smith.box(-kIn, kFloor - 0.15f, -kEnd, kIn, kFloor, kEnd, Panel);
    smith.box(-kIn, kEaves - 0.1f, -kEnd, kIn, kEaves - 0.04f, -0.6f, Cream);
    smith.box(-kIn, kEaves - 0.1f, 0.6f, kIn, kEaves - 0.04f, kEnd, Cream);
    smith.boxes(1.15f, kFloor, -kEnd + 0.15f, 2.5f, 2.55f, kEnd - 0.15f, Velvet);
    smith.box(-0.6f, kFloor, kGrandSeat - 1.0f, 0.6f, 3.3f, kGrandSeat - 0.75f, Velvet);
    for (const float s : {-1.0f, 1.0f}) // two walls across, so that one sees no further
        smith.box(-kIn, kFloor, s * 1.45f - 0.05f, kIn, kEaves, s * 1.45f + 0.05f, Panel);
    gGrand.coachInside = smith.done();

    // a truck: its sides, its springs, what the coach rests on
    smith.boxes(1.86f, 1.05f, -1.6f, 2.02f, 1.4f, 1.6f, Black);
    smith.box(-2.0f, 1.2f, -0.35f, 2.0f, 1.45f, 0.35f, Black);
    for (const float axle : {-kAxles, kAxles})
        smith.boxes(1.84f, 1.1f, axle - 0.28f, 2.1f, 1.6f, axle + 0.28f, Black);
    gGrand.truck = smith.done();
    makeAxle(smith, kSmall, 14, false);
    gGrand.axle = smith.done();

    // from car to car, about the middle of the gap
    smith.box(-0.2f, 1.35f, -1.1f, 0.2f, 1.62f, 1.1f, Black);
    gGrand.coupler = smith.done();
    smith.box(-1.2f, 1.7f, -0.72f, 1.2f, 5.5f, 0.72f, Bellows);
    gGrand.gangway = smith.done();
}

// ---------------------------------------------------------------------
// The riders
// ---------------------------------------------------------------------
// How a rider sits at this moment, worked out from the track under their
// cart (TrainModel::draw()), so they react to the ride: hands forward on
// the climbs, arms up on the drops, leaning out on the curves, looking
// round on the level and now and then waving. Degrees.
struct Bearing
{
    float arm[2];    // each arm (right, left) raised forward from hanging down: 90 forward, 180 up
    float spread[2]; // and out to the side
    float lean;      // the upper body to the side (positive: to +x)
    float pitch;     // and back (negative) or forward
    float headYaw;   // the head turned
    float headPitch; // and tilted up (negative) or down
};

// The legs of someone who does not sit in a cart: each (right, left) raised
// forward from hanging down, how far its foot is turned out, and how far apart
// the hips hold them, in pixels.
struct Legs
{
    float forward[2] = {0.0f, 0.0f};
    float out = 0.0f;
    float apart = 2.2f;
};

// A part (TrainModel::Part) for a range of the mesh, unless it is empty.
void addPart(std::vector<TrainModel::Part> &out, const MeshRange &range, int picture,
             const float model[16], bool cutout = false)
{
    if (range.count <= 0)
        return;
    TrainModel::Part part;
    part.first = range.first;
    part.count = range.count;
    part.picture = picture;
    part.cutout = cutout;
    part.warm = kRideLight;
    for (int k = 0; k < 16; ++k)
        part.model[k] = model[k];
    out.push_back(part);
}

// A player as a block game draws one, sitting in a minecart: the head 8
// pixels square, the body 8 x 12 x 4, each arm and leg 4 x 12 x 4, with the
// skin's outer layer (hair, hats, sleeves) a little bigger round them; the
// legs forward and a little apart as a rider's are. The hips are at the
// origin of `hips`. The upper body turns about the hips, the head about the
// neck, the arms about the shoulders: each part's matrix is the one it
// hangs from times its own turn, as glPushMatrix / glRotatef built them
// before (MatrixMath's translate and rotate do the same sums).
void addRider(std::vector<TrainModel::Part> &out, const Shapes &shapes, int who,
              const Bearing &pose, const float hips[16], const Legs *stands = nullptr)
{
    const RiderRanges &r = shapes.rider[gTextures.skinRows[who] > 32 ? 0 : 1];
    // legs: forward, splayed a little (fixed transforms baked into the mesh),
    // or each about its own hip
    if (!stands)
    {
        addPart(out, r.legsInner, who, hips);
        addPart(out, r.legsOuter, who, hips, true);
    }
    for (int k = 0; stands && k < 2; ++k)
    {
        const float s = k == 0 ? -1.0f : 1.0f;
        float leg[16];
        for (int i = 0; i < 16; ++i)
            leg[i] = hips[i];
        translate(leg, stands->apart * s * kPx, 0.0f, 0.0f);
        rotate(leg, -stands->out * s, 0.0f, 1.0f, 0.0f);
        rotate(leg, -stands->forward[k], 1.0f, 0.0f, 0.0f);
        addPart(out, r.legInner[k], who, leg);
        addPart(out, r.legOuter[k], who, leg, true);
    }

    float body[16];
    for (int k = 0; k < 16; ++k)
        body[k] = hips[k];
    rotate(body, pose.lean, 0.0f, 0.0f, -1.0f);
    rotate(body, pose.pitch, 1.0f, 0.0f, 0.0f);
    addPart(out, r.bodyInner, who, body);
    addPart(out, r.bodyOuter, who, body, true);

    float head[16];
    for (int k = 0; k < 16; ++k)
        head[k] = body[k];
    translate(head, 0.0f, 12.0f * kPx, 0.0f);
    rotate(head, pose.headYaw, 0.0f, 1.0f, 0.0f);
    rotate(head, pose.headPitch, 1.0f, 0.0f, 0.0f);
    addPart(out, r.headInner, who, head);
    addPart(out, r.headOuter, who, head, true);

    // arms, about the shoulders
    for (int k = 0; k < 2; ++k)
    {
        const float s = k == 0 ? -1.0f : 1.0f;
        float arm[16];
        for (int i = 0; i < 16; ++i)
            arm[i] = body[i];
        translate(arm, 5.0f * s * kPx, 10.0f * kPx, 0.0f);
        rotate(arm, pose.spread[k] * s, 0.0f, 0.0f, 1.0f);
        rotate(arm, -pose.arm[k], 1.0f, 0.0f, 0.0f);
        addPart(out, r.armInner[k], who, arm);
        addPart(out, r.armOuter[k], who, arm, true);
    }
}

// How a cart's rider sits, from the track under it: climb is the slope it
// points along (the y of its unit direction), turn how fast that direction
// swings to the side (positive: to +x) per unit along the track.
Bearing poseFor(int who, float climb, float turn, float time)
{
    // how steeply the cart climbs or drops, 0..1
    const float up = fminf(fmaxf((climb - 0.08f) / 0.25f, 0.0f), 1.0f);
    const float down = fminf(fmaxf((-climb - 0.08f) / 0.27f, 0.0f), 1.0f);
    const float level = 1.0f - fmaxf(up, down);
    const float phase = static_cast<float>((who * 37) % 17);
    // some keep their hands forward on the rim even on the drops
    const bool brave = who % 3 != 1;
    const float thrill = down * (brave ? 1.0f : 0.2f);
    Bearing p;
    for (int arm = 0; arm < 2; ++arm)
    {
        // at rest the arms reach forward over the rim; on the drops up
        const float sway = sinf(time * 5.0f + phase + static_cast<float>(arm) * 1.9f) * 10.0f;
        p.arm[arm] = 68.0f - 8.0f * up + (168.0f - 68.0f) * thrill + sway * thrill;
        p.spread[arm] = 4.0f + 16.0f * thrill;
    }
    // on the level now and then one waves
    const float wave = level * fmaxf(sinf(time * 0.6f + phase) - 0.7f, 0.0f) / 0.3f;
    const int hand = who % 2;
    p.arm[hand] += (150.0f - p.arm[hand]) * wave;
    p.spread[hand] += (18.0f + sinf(time * 7.0f + phase) * 12.0f - p.spread[hand]) * wave;
    // leaning out on a curve, as it throws them, but not over the side
    p.lean = fminf(fmaxf(-turn * 200.0f, -12.0f), 12.0f);
    p.pitch = 6.0f * up - 10.0f * down;
    // they look up the climbs, round them on the level
    p.headYaw = level * sinf(time * 0.45f + phase) * 32.0f;
    p.headPitch = -16.0f * up + 6.0f * down;
    return p;
}

void makeGrandTrain(std::vector<TrainVertex> &v)
{
    Smith smith(v);
    makeEngine(smith);
    makeCoach(smith);
}

// ---------------------------------------------------------------------
// The carts
// ---------------------------------------------------------------------
// What the next parts are made of, for the light shader (Materials.h).
void material(int id)
{
    if (!gShadowPass)
        glMultiTexCoord1f(GL_TEXTURE2, Materials::tag(static_cast<Materials::Id>(id)));
}

// Where the rider of a cart has their hips: sitting on its floor, a little
// back so the legs fit.
void seatOf(const TrainModel::CarPlacement &place, bool grand, float hips[16])
{
    for (int k = 0; k < 16; ++k)
        hips[k] = place.frame[k];
    if (grand)
    {
        translate(hips, 0.0f, kGrandHips, kGrandSeat);
        return;
    }
    translate(hips, 0.0f, (kRide + kHips) * kPx, -4.5f * kPx);
}

// A cart, the coupling to the one behind (a short dark bar) unless it is
// the last, and in it the furnace (the first) or a rider.
void addVehicle(std::vector<TrainModel::Part> &out, const Shapes &shapes, int car,
                const TrainModel::CarPlacement &place, float time)
{
    const bool last = car == gVehicles - 1;
    float frame[16];
    const float size = last ? gLastSize.load() : 1.0f;
    for (int k = 0; k < 16; ++k)
        frame[k] = place.frame[k] * (k < 12 ? size : 1.0f);
    addPart(out, shapes.minecart, TrainModel::kCartPicture, frame);
    out.back().material = Materials::Iron;
    if (!last)
    {
        addPart(out, shapes.coupling, -1, place.frame);
        out.back().material = Materials::Iron;
        unsigned char *c = out.back().colour;
        c[0] = 50;
        c[1] = 50;
        c[2] = 56;
    }
    if (car == 0)
    {
        // The furnace inside the leading cart, as in a furnace minecart: a
        // block three quarters the size, its lit front looking ahead and
        // glowing.
        addPart(out, shapes.furnaceSides, TrainModel::kFurnacePicture + 1, place.frame);
        addPart(out, shapes.furnaceTop, TrainModel::kFurnacePicture + 2, place.frame);
        addPart(out, shapes.furnaceFront, TrainModel::kFurnacePicture, place.frame);
        out.back().glow = 0.9f;
        out.back().warm = 0.0f; // (its own fire, not the lantern's light)
        return;
    }
    if ((last && !gLastSeated) || (gSeated >> car & 1u) == 0)
        return;
    float hips[16];
    seatOf(place, false, hips);
    addRider(out, shapes, car - 1, poseFor(car - 1, place.climb, place.turn, time), hips);
}

// A part of the grand train.
TrainModel::Part &addGrand(std::vector<TrainModel::Part> &out, const MeshRange &range,
                           const float model[16], int made = Materials::Plain)
{
    addPart(out, range, TrainModel::kGrandPicture, model);
    out.back().material = made;
    return out.back();
}

// `model` with something of its frame turned about an axle there, or moved.
struct Turned
{
    float model[16];
    Turned(const float frame[16], float y, float z, float angle = 0.0f)
    {
        for (int k = 0; k < 16; ++k)
            model[k] = frame[k];
        translate(model, 0.0f, y, z);
        rotate(model, angle * 57.29578f, 1.0f, 0.0f, 0.0f);
    }
};

void addTruck(std::vector<TrainModel::Part> &out, const float frame[16], float rolled)
{
    addGrand(out, gGrand.truck, frame, Materials::Iron);
    for (const float axle : {-kAxles, kAxles})
        addGrand(out, gGrand.axle, Turned(frame, Bed::kRailTop + kSmall, axle, rolled).model,
                 Materials::Iron);
}

void addEngine(std::vector<TrainModel::Part> &out, const TrainModel::CarPlacement &place)
{
    addGrand(out, gGrand.engine, place.frame);
    addGrand(out, gGrand.engineIron, place.frame, Materials::Iron);
    addGrand(out, gGrand.engineBrass, place.frame, Materials::Gold);
    addGrand(out, gGrand.cabPanes, place.frame).glow = 0.55f;
    TrainModel::Part &fire = addGrand(out, gGrand.fire, place.frame);
    fire.glow = 0.95f;
    fire.warm = 0.0f; // (its own fire, not the lantern's light)
    addGrand(out, gGrand.lamp, place.frame).glow = 1.0f;
    addTruck(out, place.trucks[0], gPlacement.rolled);

    const float *const truck = place.trucks[1];
    const float y = Bed::kRailTop + kDriver, turned = gPlacement.driven;
    addGrand(out, gGrand.engineTruck, truck, Materials::Iron);
    for (const float axle : {kDriversApart, 0.0f, -kDriversApart})
        addGrand(out, gGrand.driver, Turned(truck, y, axle, turned).model, Materials::Iron);
    for (int k = 0; k < 2; ++k)
    {
        // where the pins are: as makeAxle() has them, turned
        const float py = kCrank * (k == 0 ? -sinf(turned) : cosf(turned));
        const float pz = kCrank * (k == 0 ? cosf(turned) : sinf(turned));
        addGrand(out, gGrand.sideRod[k], Turned(truck, y + py, pz).model, Materials::Steel);
        addGrand(out, gGrand.mainRod[k], Turned(truck, y + py, pz, asinf(py / kRod)).model,
                 Materials::Steel);
    }
}

// A coach, what couples it to the car before it, and who sits in it.
void addCoach(std::vector<TrainModel::Part> &out, const Shapes &shapes, int car, float time)
{
    const bool last = car == gVehicles - 1;
    const float size = last ? gLastSize.load() : 1.0f;
    TrainModel::CarPlacement place = gPlacement.cars[car];
    for (int k = 0; k < 12; ++k)
    {
        place.frame[k] *= size;
        place.trucks[0][k] *= size;
        place.trucks[1][k] *= size;
    }
    addGrand(out, gGrand.coach, place.frame);
    addGrand(out, gGrand.coachIron, place.frame, Materials::Iron);
    addGrand(out, gGrand.coachBrass, place.frame, Materials::Gold);
    addGrand(out, gGrand.coachPanes, place.frame).glow = 0.6f;
    TrainModel::Part &inside = addGrand(out, gGrand.coachInside, place.frame);
    inside.warm = 0.7f; // (its lamps burn)
    inside.glow = 0.12f;
    for (const auto &truck : place.trucks)
        addTruck(out, truck, gPlacement.rolled);

    // between the end of the one before and the front of this one
    const float (&before)[16] = gPlacement.cars[car - 1].frame,
                (&here)[16] = gPlacement.cars[car].frame;
    const float back = car == 1 ? TrainModel::kGrandEngine - kEngineMiddle - 0.6f : kCoachHalf;
    const Pnt3f a(before[12] - before[8] * back, before[13] - before[9] * back,
                  before[14] - before[10] * back);
    const Pnt3f b(here[12] + here[8] * kCoachHalf, here[13] + here[9] * kCoachHalf,
                  here[14] + here[10] * kCoachHalf);
    Pnt3f forward = minus(a, b), side, up;
    forward.normalize();
    makeTrackFrame(forward, side, up);
    const Pnt3f middle = (a + b) * 0.5f;
    const float between[16] = {side.x,   side.y,   side.z,    0.0f,      up.x,      up.y,
                               up.z,     0.0f,     forward.x, forward.y, forward.z, 0.0f,
                               middle.x, middle.y, middle.z,  1.0f};
    addGrand(out, gGrand.coupler, between, Materials::Iron);
    if (car > 1 && size >= 1.0f)
        addGrand(out, gGrand.gangway, between);

    if ((last && !gLastSeated) || (gSeated >> car & 1u) == 0)
        return;
    float hips[16];
    seatOf(gPlacement.cars[car], true, hips);
    Bearing pose = poseFor(car - 1, place.climb, place.turn, time);
    // (indoors: no arms through the roof, hands on their knees)
    for (float &arm : pose.arm)
        arm = fminf(arm, 62.0f);
    addRider(out, shapes, car - 1, pose, hips);
}

// Every vehicle where gPlacement has it, made of these shapes.
void addTrain(std::vector<TrainModel::Part> &out, const Shapes &shapes, float time)
{
    for (int car = 0; car < gVehicles; ++car)
    {
        const size_t first = out.size();
        if (!gPlacement.grand)
            addVehicle(out, shapes, car, gPlacement.cars[car], time);
        else if (car == 0)
            addEngine(out, gPlacement.cars[0]);
        else
            addCoach(out, shapes, car, time);
        for (size_t k = first; k < out.size(); ++k)
        {
            out[k].vehicle = car;
            out[k].sky = gSkyLight[car];
        }
    }
}

// Which corners of the quads are the same point, and which of their edges
// the same edge, so paintCage() draws each once.
class Welded
{
  public:
    // Finds them, if there are more vertices than last time.
    void update(const std::vector<TrainVertex> &vertices)
    {
        if (m_point.size() == vertices.size())
            return;
        std::map<std::array<float, 3>, int> points;
        std::map<std::pair<int, int>, int> edges;
        m_point.clear();
        m_edge.clear();
        for (const TrainVertex &v : vertices)
            m_point.push_back(
                points
                    .emplace(std::array<float, 3>{v.position[0], v.position[1], v.position[2]},
                             static_cast<int>(points.size()))
                    .first->second);
        for (size_t i = 0; i < m_point.size(); ++i)
        {
            const size_t next = i % 4 == 3 ? i - 3 : i + 1;
            m_edge.push_back(edges
                                 .emplace(std::minmax({m_point[i], m_point[next]}),
                                          static_cast<int>(edges.size()))
                                 .first->second);
        }
        m_pointDrawn.assign(points.size(), 0);
        m_edgeDrawn.assign(edges.size(), 0);
        m_part = 0;
    }

    // A new part: nothing of it is drawn yet.
    void start()
    {
        ++m_part;
    }

    // The first time this part asks for the corner, or the edge from it to
    // its quad's next one?
    bool newPoint(int corner)
    {
        return first(m_pointDrawn, m_point, corner);
    }
    bool newEdge(int corner)
    {
        return first(m_edgeDrawn, m_edge, corner);
    }

  private:
    bool first(std::vector<unsigned int> &drawn, const std::vector<int> &number, int corner) const
    {
        unsigned int &last = drawn[static_cast<size_t>(number[static_cast<size_t>(corner)])];
        const bool isNew = last != m_part;
        last = m_part;
        return isNew;
    }

    std::vector<int> m_point, m_edge;                    // the numbers, for each vertex
    std::vector<unsigned int> m_pointDrawn, m_edgeDrawn; // the part that last drew it
    unsigned int m_part = 0;
};

// The track parameter `distance` further back along the track from u.
float stepBack(const CTrack &track, float u, float distance, TrackSplineType splineType)
{
    const float period = static_cast<float>(track.points.size());
    const float step = 0.004f;
    float remaining = distance;
    Pnt3f here = track.evaluatePosition(u, splineType);
    for (int i = 0; i < 20000 && remaining > 0.0f; ++i)
    {
        float next = u - step;
        if (next < 0.0f)
            next += period;
        const Pnt3f there = track.evaluatePosition(next, splineType);
        const float dx = there.x - here.x, dy = there.y - here.y, dz = there.z - here.z;
        const float length = sqrtf(dx * dx + dy * dy + dz * dz);
        if (length >= remaining && length > 1.0e-6f)
        {
            u -= step * (remaining / length);
            if (u < 0.0f)
                u += period;
            return u;
        }
        remaining -= length;
        u = next;
        here = there;
    }
    return u;
}

// Along a track with two ends, back from a place: the grand train's. Where the
// rails begin it goes straight on, so that its cars never come together.
class Back
{
  public:
    Back(const CTrack &track, TrackSplineType spline)
        : m_track(track), m_spline(spline), m_u((std::max)(track.firstU(), track.trainU)),
          m_at(track.evaluatePosition(m_u, spline))
    {
    }
    // The place `distance` behind the first; to be asked for from the nearest on.
    Pnt3f at(float distance)
    {
        // (steps of a quarter of a unit or so: far shorter ones would add up
        // the rounding of places thousands of units away)
        constexpr float kStep = 1.0f / 16.0f;
        while (m_u > m_track.firstU())
        {
            const float next = (std::max)(m_track.firstU(), m_u - kStep);
            const Pnt3f there = m_track.evaluatePosition(next, m_spline);
            const float length = size(minus(there, m_at));
            if (m_gone + length > distance)
            {
                const float t = (distance - m_gone) / length;
                return place(m_u + (next - m_u) * t);
            }
            m_gone += length;
            m_u = next;
            m_at = there;
        }
        m_forward = tangent(m_u);
        return minus(m_at, m_forward * (distance - m_gone));
    }
    const Pnt3f &forward() const // there
    {
        return m_forward;
    }
    Pnt3f tangent(float u) const
    {
        Pnt3f way = m_track.evaluateTangent(
            (std::min)(m_track.lastU() - 0.002f, (std::max)(m_track.firstU() + 0.002f, u)),
            m_spline);
        way.normalize();
        return way;
    }

  private:
    Pnt3f place(float u)
    {
        m_forward = tangent(u);
        return m_track.evaluatePosition(u, m_spline);
    }

    const CTrack &m_track;
    TrackSplineType m_spline;
    float m_u, m_gone = 0.0f;
    Pnt3f m_at, m_forward;
};

void setFrame(float frame[16], const Pnt3f &forward, const Pnt3f &at)
{
    Pnt3f side, up;
    makeTrackFrame(forward, side, up);
    const float values[16] = {side.x,    side.y,    side.z,    0.0f, up.x, up.y, up.z, 0.0f,
                              forward.x, forward.y, forward.z, 0.0f, at.x, at.y, at.z, 1.0f};
    for (int k = 0; k < 16; ++k)
        frame[k] = values[k];
}

// The grand train: each body on the line between the two places it rests at,
// its trucks where the rails have them.
void placeGrand(TrainModel::PlacementCache &cache, const CTrack &track, TrackSplineType spline)
{
    using TrainModel::kGrandCoach;
    using TrainModel::kGrandEngine;
    const bool again = cache.valid && cache.grand;
    const Pnt3f was(cache.cars[0].trucks[0][12], cache.cars[0].trucks[0][13],
                    cache.cars[0].trucks[0][14]);
    Back back(track, spline);
    {
        TrainModel::CarPlacement &engine = cache.cars[0];
        const Pnt3f front = back.at(kEngineRests[0]);
        setFrame(engine.trucks[0], back.forward(), front); // (at its small wheels)
        const Pnt3f first = back.at(kDrivers - kDriversApart);
        const Pnt3f rear = back.at(kEngineRests[1]);
        const Pnt3f last = back.at(kDrivers + kDriversApart);
        Pnt3f way = minus(front, rear), drives = minus(first, last);
        way.normalize();
        drives.normalize();
        setFrame(engine.frame, way, (front + rear) * 0.5f);
        setFrame(engine.trucks[1], drives, (first + last) * 0.5f);
        engine.climb = engine.turn = 0.0f;
        // as far as its wheels have come, unless it was put somewhere else
        const Pnt3f moved = minus(front, was);
        if (again && size(moved) < 30.0f)
        {
            const float *const f = engine.trucks[0];
            const float on = dot(moved, Pnt3f(f[8], f[9], f[10]));
            constexpr float kRound = 6.2831853f;
            cache.driven = remainderf(cache.driven + on / kDriver, kRound);
            cache.rolled = remainderf(cache.rolled + on / kSmall, kRound);
        }
    }
    for (int car = 1; car < kVehicles; ++car)
    {
        TrainModel::CarPlacement &coach = cache.cars[car];
        const float middle = kGrandEngine + kGrandCoach * (static_cast<float>(car) - 0.5f);
        const Pnt3f front = back.at(middle - kCoachRests);
        const Pnt3f ahead = back.forward();
        setFrame(coach.trucks[0], ahead, front);
        const Pnt3f rear = back.at(middle + kCoachRests);
        const Pnt3f behind = back.forward();
        setFrame(coach.trucks[1], behind, rear);
        Pnt3f way = minus(front, rear);
        way.normalize();
        setFrame(coach.frame, way, (front + rear) * 0.5f);
        coach.climb = way.y;
        coach.turn =
            ((ahead.x - behind.x) * coach.frame[0] + (ahead.y - behind.y) * coach.frame[1] +
             (ahead.z - behind.z) * coach.frame[2]) /
            (2.0f * kCoachRests);
    }
}
} // namespace

TrainModel::Picture TrainModel::cartPicture(const TexturePack::Pack *pack)
{
    Picture cart;
    if (!pack || !pack->entityPicture("minecart/minecart|minecart", cartFits, cart.width,
                                      cart.height, cart.rgba))
        return builtinMinecart();
    return cart;
}

bool TrainModel::PlacementCache::update(const CTrack &track, TrackSplineType spline)
{
    if (track.points.size() < 4)
    {
        valid = false;
        return false;
    }
    bool same = valid && trainU == track.trainU && splineType == spline &&
                points.size() == track.points.size();
    for (size_t i = 0; same && i < points.size(); ++i)
    {
        const Pnt3f &a = track.points[i].pos, &b = points[i];
        same = a.x == b.x && a.y == b.y && a.z == b.z;
    }
    if (same)
        return false;

    trainU = track.trainU;
    splineType = spline;
    points.resize(track.points.size());
    for (size_t i = 0; i < track.points.size(); ++i)
        points[i] = track.points[i].pos;

    if (track.open)
    {
        placeGrand(*this, track, spline);
        valid = grand = true;
        return true;
    }
    grand = false;
    const float period = static_cast<float>(track.points.size());
    float u = track.trainU;
    for (int car = 0; car < kVehicles; ++car)
    {
        if (car > 0)
            u = stepBack(track, u, car == 1 ? kEngineToCart : kCartToCart, spline);
        const Pnt3f position = track.evaluatePosition(u, spline);
        Pnt3f forward = track.evaluateTangent(u, spline);
        Pnt3f side;
        Pnt3f up;
        makeTrackFrame(forward, side, up);
        CarPlacement &dst = cars[car];
        const float frame[16] = {side.x,     side.y,     side.z,     0.0f,      up.x,      up.y,
                                 up.z,       0.0f,       forward.x,  forward.y, forward.z, 0.0f,
                                 position.x, position.y, position.z, 1.0f};
        for (int k = 0; k < 16; ++k)
            dst.frame[k] = frame[k];

        if (car == 0)
        {
            dst.climb = 0.0f;
            dst.turn = 0.0f;
        }
        else
        {
            // how the track bends under the cart, for its rider: its
            // slope, and how fast it turns to the side over the next stretch
            float ahead = u + 0.05f;
            if (ahead >= period)
                ahead -= period;
            Pnt3f next = track.evaluateTangent(ahead, spline);
            next.normalize();
            Pnt3f dir = forward;
            dir.normalize();
            const Pnt3f there = track.evaluatePosition(ahead, spline);
            const float dx = there.x - position.x, dy = there.y - position.y,
                        dz = there.z - position.z;
            const float stretch = fmaxf(sqrtf(dx * dx + dy * dy + dz * dz), 0.01f);
            dst.climb = dir.y;
            dst.turn = ((next.x - dir.x) * side.x + (next.y - dir.y) * side.y +
                        (next.z - dir.z) * side.z) /
                       stretch;
        }
    }
    valid = true;
    return true;
}

float TrainModel::length()
{
    return kEngineToCart + static_cast<float>(kCarts - 1) * kCartToCart;
}

float TrainModel::riderTop()
{
    // the hips where draw() seats them, the body 12 pixels and the head 8
    // with its outer layer half a pixel over it
    return (kRide + kHips + 12.0f + 8.5f) * kPx;
}

void TrainModel::vehiclePositions(const CTrack &track, TrackSplineType splineType,
                                  std::vector<float> &out)
{
    out.clear();
    // the same placements draw() uses, worked out once a frame
    gPlacement.update(track, splineType);
    if (!gPlacement.valid)
        return;
    for (const CarPlacement &car : gPlacement.cars)
    {
        out.push_back(car.frame[12]);
        out.push_back(car.frame[13]);
        out.push_back(car.frame[14]);
    }
}

bool TrainModel::shadowSphere(const CTrack &track, TrackSplineType splineType, float centre[3],
                              float &radius, uint64_t &key)
{
    std::vector<float> cars;
    vehiclePositions(track, splineType, cars);
    if (cars.empty())
        return false;
    float lo[3] = {cars[0], cars[1], cars[2]}, hi[3] = {cars[0], cars[1], cars[2]};
    for (size_t i = 0; i + 2 < cars.size(); i += 3)
        for (int k = 0; k < 3; ++k)
        {
            lo[k] = fminf(lo[k], cars[i + k]);
            hi[k] = fmaxf(hi[k], cars[i + k]);
        }
    float half = 0.0f;
    for (int k = 0; k < 3; ++k)
    {
        centre[k] = 0.5f * (lo[k] + hi[k]);
        half += 0.25f * (hi[k] - lo[k]) * (hi[k] - lo[k]);
    }
    // (each cart reaches a few units round its wheels, riders above)
    radius = sqrtf(half) + riderTop() + 3.0f;
    if (gPlacement.grand) // (from the middle of a car to a corner of its roof)
        radius = sqrtf(half) + 11.5f;
    key = 14695981039346656037ull; // FNV-1a over the cars' positions
    const unsigned char *bytes = reinterpret_cast<const unsigned char *>(cars.data());
    for (size_t i = 0; i < cars.size() * sizeof(float); ++i)
    {
        key ^= bytes[i];
        key *= 1099511628211ull;
    }
    // (a smoother train casts another shadow; the plain one's key is as it was)
    key ^= static_cast<uint64_t>(gSubdivision) << 32;
    // (nor do fewer carts cast the same one: none of it with all of them)
    key ^= static_cast<uint64_t>(kVehicles - gVehicles) << 40;
    key ^= static_cast<uint64_t>(~gSeated & ((1u << kVehicles) - 1u)) << 48;
    return true;
}

void TrainModel::carBoxes(const CTrack &track, TrackSplineType splineType, std::vector<CarBox> &out)
{
    out.clear();
    if (!track.open)
        return;
    gPlacement.update(track, splineType);
    if (!gPlacement.valid)
        return;
    const auto add = [&out](int car, float front, float rear, float top) {
        const float *const f = gPlacement.cars[car].frame;
        CarBox box;
        box.vehicle = car;
        box.side = Pnt3f(f[0], f[1], f[2]);
        box.up = Pnt3f(f[4], f[5], f[6]);
        box.forward = Pnt3f(f[8], f[9], f[10]);
        box.half = Pnt3f(kGrandHalfWidth, 0.5f * (top - kGrandBottom), 0.5f * (front - rear));
        box.at = Pnt3f(f[12], f[13], f[14]) + box.up * (0.5f * (top + kGrandBottom)) +
                 box.forward * (0.5f * (front + rear));
        out.push_back(box);
    };
    // the locomotive's boiler, over which one sees, and its cab
    add(0, kEngineMiddle - 0.4f, kEngineMiddle - 10.6f, 5.25f);
    add(0, kEngineMiddle - 10.6f, kEngineMiddle - 14.7f, kGrandTop);
    for (int car = 1; car < gVehicles; ++car)
        add(car, kCoachHalf, -kCoachHalf, kGrandTop);
}

bool TrainModel::pose(const CTrack &track, TrackSplineType splineType, float position[3],
                      float forward[3], float up[3])
{
    if (track.points.size() < 4)
        return false;
    const Pnt3f at = track.evaluatePosition(track.trainU, splineType);
    Pnt3f ahead = track.evaluateTangent(track.trainU, splineType);
    ahead.normalize();
    // the side is level, up perpendicular to the way it goes
    Pnt3f side(ahead.z, 0.0f, -ahead.x);
    float length = sqrtf(side.x * side.x + side.z * side.z);
    if (length < 0.0001f)
    {
        side = Pnt3f(-ahead.y, ahead.x, 0.0f);
        length = sqrtf(side.x * side.x + side.y * side.y);
    }
    if (length > 0.0001f)
        side = side * (1.0f / length);
    Pnt3f top(ahead.y * side.z - ahead.z * side.y, ahead.z * side.x - ahead.x * side.z,
              ahead.x * side.y - ahead.y * side.x);
    top.normalize();
    // (the headlight is put before and over this as the minecart has it:
    // headlightPose(); the grand train's lantern is higher, and further back,
    // but not so far that its beam falls on its own cowcatcher)
    const Pnt3f from = track.open ? at + top * 3.2f + ahead * -2.6f : at;
    const float values[3][3] = {
        {from.x, from.y, from.z}, {ahead.x, ahead.y, ahead.z}, {top.x, top.y, top.z}};
    for (int k = 0; k < 3; ++k)
    {
        position[k] = values[0][k];
        forward[k] = values[1][k];
        up[k] = values[2][k];
    }
    return true;
}

float TrainModel::parameterBehind(const CTrack &track, float u, float distance,
                                  TrackSplineType splineType)
{
    return stepBack(track, u, distance, splineType);
}

void TrainModel::setTexturePack(std::shared_ptr<const TexturePack::Pack> pack)
{
    gTextures.pack = std::move(pack);
    gTextures.stale = true;
}

void TrainModel::setSkyLight(const float (&perVehicle)[PlacementCache::kVehicleCount])
{
    for (int car = 0; car < kVehicles; ++car)
        gSkyLight[car] = fmaxf(0.0f, fminf(1.0f, perVehicle[car]));
}

void TrainModel::setSubdivision(int level)
{
    gSubdivision = (std::min)((std::max)(level, 0), kMaxSubdivision);
}

void TrainModel::setVehicles(int count, float last, bool seated)
{
    gVehicles = (std::min)((std::max)(count, 1), kVehicles);
    gLastSize = last;
    gLastSeated = seated;
}

void TrainModel::setSeated(unsigned int cars)
{
    gSeated = cars;
}

void TrainModel::person(int who, const float hips[16], float sitting, float waving, float time,
                        std::vector<Part> &out)
{
    ensureMesh();
    if (gTextures.stale)
        makePictures();
    Bearing pose = poseFor(who, 0.0f, 0.0f, time);
    for (int arm = 0; arm < 2; ++arm)
    {
        // hanging down beside them, or over the rim
        pose.arm[arm] = 68.0f * sitting + 4.0f * sinf(time * 1.7f + static_cast<float>(arm));
        pose.spread[arm] = 5.0f;
    }
    pose.arm[who % 2] += (165.0f - pose.arm[who % 2]) * waving;
    pose.spread[who % 2] += (10.0f + 24.0f * sinf(time * 8.0f) - pose.spread[who % 2]) * waving;
    pose.headYaw *= 0.4f;
    Legs legs; // (sitting: as those in the carts have them)
    legs.forward[0] = legs.forward[1] = 81.0f * sitting;
    legs.out = 18.0f * sitting;
    legs.apart += (1.9f - legs.apart) * sitting;
    addRider(out, gMesh.shapes[gSubdivision], who, pose, hips, &legs);
}

void TrainModel::personPose(int who, const float hips[16], Pose pose, float stridePhase,
                            float speed01, float time, std::vector<Part> &out)
{
    ensureMesh();
    if (gTextures.stale)
        makePictures();
    speed01 = fminf(fmaxf(speed01, 0.0f), 1.0f);
    const float swing = sinf(stridePhase);
    const float breath = sinf(time * 1.7f);
    float frame[16];
    for (int k = 0; k < 16; ++k)
        frame[k] = hips[k];
    Bearing up = {{1.5f * breath, -1.5f * breath}, {4.0f, 4.0f}, 0.0f, 0.0f, 0.0f, 0.0f};
    Legs legs;
    switch (pose)
    {
    case Pose::Idle:
        up.headYaw = 14.0f * sinf(time * 0.45f);
        break;
    case Pose::Walk:
    case Pose::Run: {
        // wide at once and then little wider, and nothing at rest
        const float wide = 42.0f * (1.0f - (1.0f - speed01) * (1.0f - speed01));
        const float runs = fminf(fmaxf((speed01 - 0.6f) / 0.4f, 0.0f), 1.0f);
        for (int k = 0; k < 2; ++k)
        {
            const float s = k == 0 ? 1.0f : -1.0f;
            legs.forward[k] = s * swing * wide;
            up.arm[k] += 12.0f * runs - s * swing * wide * 0.85f;
        }
        up.pitch = 3.0f * speed01 + 6.0f * runs;
        up.headPitch = -up.pitch;
        // the feet stay on the ground: between two straight legs the hips are
        // lower
        translate(frame, 0.0f, -12.0f * kPx * (1.0f - cosf(legs.forward[0] * 0.01745329f)), 0.0f);
        break;
    }
    case Pose::Jump:
        for (int k = 0; k < 2; ++k)
        {
            legs.forward[k] = k == 0 ? -8.0f : -22.0f;
            up.arm[k] = 160.0f + 4.0f * sinf(time * 6.0f + static_cast<float>(k));
            up.spread[k] = -20.0f; // (raised, it is the other way that is out)
        }
        break;
    case Pose::Glide:
        rotate(frame, 10.0f, 1.0f, 0.0f, 0.0f);
        for (int k = 0; k < 2; ++k)
        {
            const float sways = 4.0f * sinf(time * 1.9f + 1.3f * static_cast<float>(k));
            legs.forward[k] = -16.0f + sways;
            up.arm[k] = 176.0f; // (up to the bars)
            up.spread[k] = -7.0f;
        }
        up.headPitch = -8.0f;
        break;
    case Pose::Swim: {
        // on their front, the more the faster; at rest treading water
        const float prone = 38.0f + 36.0f * speed01;
        rotate(frame, prone, 1.0f, 0.0f, 0.0f);
        for (int k = 0; k < 2; ++k)
        {
            const float s = k == 0 ? 1.0f : -1.0f;
            legs.forward[k] = -4.0f + s * swing * (14.0f + 8.0f * speed01);
            up.arm[k] = 118.0f + 34.0f * cosf(stridePhase);
            up.spread[k] = 26.0f - 20.0f * sinf(stridePhase);
        }
        up.headPitch = -0.7f * prone;
        break;
    }
    }
    addRider(out, gMesh.shapes[gSubdivision], who, up, frame, &legs);
}

float TrainModel::hipHeight()
{
    return 12.0f * kPx;
}

void TrainModel::seat(int car, float hips[16])
{
    seatOf(gPlacement.cars[(std::min)((std::max)(car, 0), kVehicles - 1)], gPlacement.grand, hips);
}

int TrainModel::triangles(int level)
{
    ensureMesh();
    const Shapes &shapes = gMesh.shapes[(std::min)((std::max)(level, 0), kMaxSubdivision)];
    const auto quads = [](std::initializer_list<const MeshRange *> ranges) {
        int count = 0;
        for (const MeshRange *range : ranges)
            count += range->count / 4;
        return count;
    };
    int total = kVehicles * quads({&shapes.minecart}) +
                (kVehicles - 1) * quads({&shapes.coupling}) +
                quads({&shapes.furnaceSides, &shapes.furnaceTop, &shapes.furnaceFront});
    if (gTextures.stale)
        makePictures(); // which layout each rider's skin wants
    for (int rows : gTextures.skinRows)
    {
        const RiderRanges &r = shapes.rider[rows > 32 ? 0 : 1];
        total +=
            quads({&r.legsInner, &r.legsOuter, &r.bodyInner, &r.bodyOuter, &r.headInner,
                   &r.headOuter, &r.armInner[0], &r.armInner[1], &r.armOuter[0], &r.armOuter[1]});
    }
    return total * 2;
}

void TrainModel::paintCage(const CTrack &track, TrackSplineType splineType, float time,
                           EditOverlay::Painter &painter)
{
    if (gSubdivision == 0 || track.open) // (the grand train has none)
        return;
    // the cages of the level shown, made when first asked for: the train's
    // parts again, from the cages' shapes
    static std::vector<TrainVertex> cages[kMaxSubdivision + 1];
    static Shapes cageShapes[kMaxSubdivision + 1];
    std::vector<TrainVertex> &cage = cages[gSubdivision];
    if (cage.empty())
        cageShapes[gSubdivision] = buildShapes(cage, {gSubdivision, true});
    std::vector<Part> mesh, control;
    parts(track, splineType, time, mesh);
    if (mesh.empty())
        return;
    addTrain(control, cageShapes[gSubdivision], time);

    // Only the vehicle that looks biggest in the window, and the next one if
    // it stands clear of it: with no depth, the lines of cars one behind the
    // other are a tangle. Measured by the corners of the cages that are in
    // the window: a car beside the eye is huge, but not to be seen.
    struct Seen
    {
        float left = 1.0e9f, right = -1.0e9f, top = 1.0e9f, bottom = -1.0e9f;
        float size() const
        {
            return right < left ? 0.0f : hypotf(right - left, bottom - top);
        }
    };
    Seen cars[kVehicles];
    for (const Part &part : control)
        for (int i = part.first; i < part.first + part.count; ++i)
        {
            float world[3], x = 0.0f, y = 0.0f;
            transformPoint(part.model, cage[static_cast<size_t>(i)].position, world);
            if (!painter.toScreen(world, x, y) || !painter.inWindow(x, y))
                continue;
            Seen &seen = cars[part.vehicle];
            seen.left = (std::min)(seen.left, x);
            seen.right = (std::max)(seen.right, x);
            seen.top = (std::min)(seen.top, y);
            seen.bottom = (std::max)(seen.bottom, y);
        }
    int biggest = 0, second = -1;
    for (int car = 1; car < kVehicles; ++car)
        if (cars[car].size() > cars[biggest].size())
            biggest = car;
    if (cars[biggest].size() <= 0.0f)
        return; // none in the window
    for (int car = 0; car < kVehicles; ++car)
        if (car != biggest && cars[car].size() > 0.0f &&
            (second < 0 || cars[car].size() > cars[second].size()))
            second = car;
    if (second >= 0)
    {
        const Seen &a = cars[biggest], &b = cars[second];
        const float apart =
            hypotf(a.left + a.right - b.left - b.right, a.top + a.bottom - b.top - b.bottom) * 0.5f;
        if (apart < 0.6f * (a.bottom - a.top))
            second = -1;
    }
    const auto shown = [biggest, second](int car) { return car == biggest || car == second; };

    // The edges of the faces that look at the camera, each once a part. On
    // the screen y runs down, so those faces go round the other way: a
    // negative area.
    static Welded meshPoints, cagePoints[kMaxSubdivision + 1];
    meshPoints.update(gMesh.vertices);
    cagePoints[gSubdivision].update(cage);
    struct Corner
    {
        float x, y;
    };
    const auto edges = [&painter, &shown](const std::vector<Part> &list,
                                          const std::vector<TrainVertex> &vertices, Welded &welded,
                                          float width, ui::Color c, float shortest, float dots) {
        for (const Part &part : list)
        {
            if (part.cutout ||
                !shown(part.vehicle)) // (the skin's outer layer: the same lines again)
                continue;
            welded.start();
            for (int first = part.first; first < part.first + part.count; first += 4)
            {
                Corner at[4] = {};
                bool seen = true;
                for (int k = 0; k < 4 && seen; ++k)
                {
                    float world[3];
                    transformPoint(part.model, vertices[static_cast<size_t>(first + k)].position,
                                   world);
                    seen = painter.toScreen(world, at[k].x, at[k].y);
                }
                if (!seen || (at[2].x - at[0].x) * (at[3].y - at[1].y) -
                                     (at[2].y - at[0].y) * (at[3].x - at[1].x) >=
                                 0.0f)
                    continue;
                for (int k = 0; k < 4; ++k)
                {
                    const Corner &a = at[k], &b = at[(k + 1) % 4];
                    if (welded.newEdge(first + k) && hypotf(b.x - a.x, b.y - a.y) >= shortest)
                        painter.flatLine(a.x, a.y, b.x, b.y, width, c);
                    if (dots > 0.0f && welded.newPoint(first + k))
                        painter.flatDot(a.x, a.y, dots, c, true);
                }
            }
        }
    };
    // the subdivided mesh in thin cyan (lines closer than a few pixels
    // would only be a haze), its cage over it in yellow with a dark outline
    edges(mesh, gMesh.vertices, meshPoints, 1.0f, EditOverlay::colour(0.25f, 0.9f, 1.0f, 0.9f),
          4.0f, 0.0f);
    Welded &corners = cagePoints[gSubdivision];
    edges(control, cage, corners, 4.0f, EditOverlay::colour(0.0f, 0.0f, 0.0f), 2.0f, 7.0f);
    edges(control, cage, corners, 2.0f, EditOverlay::colour(1.0f, 0.85f, 0.1f), 2.0f, 5.0f);
}

void TrainModel::releaseTextures()
{
    // the names went with the old context; made again at the next draw
    const std::shared_ptr<const TexturePack::Pack> pack = gTextures.pack;
    gTextures = Textures();
    gTextures.pack = pack;
    gMesh.buffer = gMesh.indexBuffer = 0;
    gMesh.bufferStale = true;
}

const std::vector<TrainModel::Vertex> &TrainModel::vertices()
{
    ensureMesh();
    return gMesh.vertices;
}

const std::vector<TrainModel::Picture> &TrainModel::pictures()
{
    if (gTextures.stale)
        makePictures();
    return gTextures.pictures;
}

void TrainModel::parts(const CTrack &track, TrackSplineType splineType, float time,
                       std::vector<Part> &out)
{
    out.clear();
    if (track.points.size() < 4)
        return;
    gPlacement.update(track, splineType);
    if (!gPlacement.valid)
        return;
    ensureMesh();
    if (gTextures.stale)
        makePictures(); // which layout each rider's skin wants
    addTrain(out, gMesh.shapes[gSubdivision], time);
}

void TrainModel::draw(const CTrack &track, TrackSplineType splineType, bool shadowPass, float time)
{
    static std::vector<Part> list; // kept, so its memory is too
    parts(track, splineType, time, list);
    if (list.empty())
        return;
    gShadowPass = shadowPass;
    if (!gTextures.uploaded || gTextures.stale)
        uploadTextures();
    GLint program = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &program);
    gFixedPipeline = program == 0;

    glPushAttrib(GL_CURRENT_BIT | GL_ENABLE_BIT | GL_TEXTURE_BIT);
    glPushClientAttrib(GL_CLIENT_VERTEX_ARRAY_BIT);
    if (!shadowPass)
    {
        glEnable(GL_TEXTURE_2D);
        glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    }
    if (bindMesh())
    {
        for (const Part &part : list)
        {
            gCarSky = part.sky;
            bind(part.picture < 0 ? 0 : gTextures.ids[part.picture]);
            colour(part.colour[0], part.colour[1], part.colour[2]);
            glow(part.glow, part.warm);
            material(part.material);
            glPushMatrix();
            glMultMatrixf(part.model);
            const MeshRange range{part.first, part.count};
            if (part.cutout)
                drawOuterRange(range);
            else
                drawRange(range);
            glPopMatrix();
        }
        if (gMesh.buffer != 0)
        {
            glBindBuffer(GL_ARRAY_BUFFER, 0);
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
        }
    }
    gCarSky = 1.0f;
    glow(0.0f);
    material(Materials::Plain);
    glBindTexture(GL_TEXTURE_2D, 0);
    glPopClientAttrib();
    glPopAttrib();
}

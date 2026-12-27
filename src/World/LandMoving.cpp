/************************************************************************
     File:        LandMoving.cpp

     Comment:     What moves on the island (step 10b of the move to Vulkan): the
                  windmill's sails, the animals, the hot-air balloons and the
                  cherry petals. See LandWorld.h.

*************************************************************************/

#ifdef _WIN32
#include <windows.h>
#endif
#include <glad/glad.h>

#include <cmath>
#include <cstddef>
#include <math.h>
#include <memory>
#include <utility>
#include <vector>

#include "LandScene.h"
#include "BlockMesh.h"
#include "LandGrid.h"
#include "LandTextures.h"
#include "LandWorld.h"
#include "MatrixMath.h"
#include "Mobs.h"
#include "PixelArt.h"
#include "TourShow.h"

using namespace Land;
using PixelArt::hash;

namespace Land
{
void setGlow(float glow)
{
    glMultiTexCoord4f(GL_TEXTURE1, glow, 0.0f, 0.0f, 1.0f);
}
} // namespace Land

namespace
{
// Step 10b of the move to Vulkan: the moving things used to be drawn here
// with glBegin(GL_QUADS), placed by OpenGL's matrix stack (glTranslatef,
// glRotatef). Now the same boxes become quads in world space, each matrix
// a plain one (MatrixMath) the program keeps, so OpenGL and Vulkan draw
// the same vertices.
struct Paint
{
    BlockMesh::Batches &out; // one batch for each texture number
    const float *model;      // where the box is, column major
    int texture;             // its batch: LandWorld::kMoving... numbering
    float colour[3];
    float glow; // the extra lighting data's first channel (setGlow())
};

Paint paint(BlockMesh::Batches &out, const float model[16], int texture, int r, int g, int b,
            float glow = 0.0f)
{
    return Paint{out,
                 model,
                 texture,
                 {static_cast<float>(r) / 255.0f, static_cast<float>(g) / 255.0f,
                  static_cast<float>(b) / 255.0f},
                 glow};
}

void face(const Paint &p, float nx, float ny, float nz, const float (&corners)[4][3],
          const float (&uv)[4][2])
{
    const float normal[3] = {nx, ny, nz};
    std::vector<BlockMesh::Vertex> &batch = p.out[static_cast<size_t>(p.texture)];
    for (int c = 0; c < 4; ++c)
    {
        BlockMesh::Vertex v;
        transformPoint(p.model, corners[c], v.pos);
        transformNormal(p.model, normal, v.normal);
        v.uv[0] = uv[c][0];
        v.uv[1] = uv[c][1];
        for (int k = 0; k < 3; ++k)
            v.color[k] = p.colour[k];
        // the glow, no sway or crystal light, all the sky's light: what
        // setGlow() gives (the old drawing left the plants' last values for
        // the sails, the animals and the first balloon)
        v.extra[0] = p.glow;
        v.extra[1] = v.extra[2] = 0.0f;
        v.extra[3] = 1.0f;
        batch.push_back(v);
    }
}

// A box's six faces, its texture's picture at the scale of a block on
// every face, as on the blocks (and unread for the plain white).
void box(const Paint &p, float x0, float y0, float z0, float x1, float y1, float z1)
{
    const float k = 1.0f / kBlock;
    face(p, 0, 0, 1, {{x0, y0, z1}, {x1, y0, z1}, {x1, y1, z1}, {x0, y1, z1}},
         {{x0 * k, 1.0f - y0 * k},
          {x1 * k, 1.0f - y0 * k},
          {x1 * k, 1.0f - y1 * k},
          {x0 * k, 1.0f - y1 * k}});
    face(p, 0, 0, -1, {{x1, y0, z0}, {x0, y0, z0}, {x0, y1, z0}, {x1, y1, z0}},
         {{x1 * k, 1.0f - y0 * k},
          {x0 * k, 1.0f - y0 * k},
          {x0 * k, 1.0f - y1 * k},
          {x1 * k, 1.0f - y1 * k}});
    face(p, 0, 1, 0, {{x0, y1, z1}, {x1, y1, z1}, {x1, y1, z0}, {x0, y1, z0}},
         {{x0 * k, z1 * k}, {x1 * k, z1 * k}, {x1 * k, z0 * k}, {x0 * k, z0 * k}});
    face(p, 0, -1, 0, {{x0, y0, z0}, {x1, y0, z0}, {x1, y0, z1}, {x0, y0, z1}},
         {{x0 * k, z0 * k}, {x1 * k, z0 * k}, {x1 * k, z1 * k}, {x0 * k, z1 * k}});
    face(p, 1, 0, 0, {{x1, y0, z1}, {x1, y0, z0}, {x1, y1, z0}, {x1, y1, z1}},
         {{z1 * k, 1.0f - y0 * k},
          {z0 * k, 1.0f - y0 * k},
          {z0 * k, 1.0f - y1 * k},
          {z1 * k, 1.0f - y1 * k}});
    face(p, -1, 0, 0, {{x0, y0, z0}, {x0, y0, z1}, {x0, y1, z1}, {x0, y1, z0}},
         {{z0 * k, 1.0f - y0 * k},
          {z1 * k, 1.0f - y0 * k},
          {z1 * k, 1.0f - y1 * k},
          {z0 * k, 1.0f - y1 * k}});
}

// A sheep's wool, as often as the block game's sheep grow each colour:
// mostly white, now and then light grey, grey, black or brown. Chosen by
// the animal's phase, so a sheep keeps its colour.
const float *woolColour(float phase)
{
    static const float kWool[5][3] = {{1.0f, 1.0f, 1.0f},
                                      {0.62f, 0.62f, 0.6f},
                                      {0.32f, 0.32f, 0.34f},
                                      {0.13f, 0.13f, 0.14f},
                                      {0.5f, 0.34f, 0.22f}};
    const unsigned int h = hash(static_cast<int>(phase * 1000.0f), 0, 451u) % 100u;
    return kWool[h < 82u ? 0 : (h < 87u ? 1 : (h < 92u ? 2 : (h < 97u ? 3 : 4)))];
}

// A hot-air balloon: a stepped envelope of wool in two colours, oak ropes
// and a basket of planks, as blocks a block game has; model: where it is.
void balloon(BlockMesh::Batches &out, const float model[16], int woolA, int woolB)
{
    const float rings[7][2] = {{2.2f, 0.0f}, {4.2f, 1.6f},  {5.6f, 3.6f}, {6.0f, 6.0f},
                               {5.4f, 8.6f}, {4.0f, 10.8f}, {2.2f, 12.4f}};
    for (int i = 0; i < 7; ++i)
    {
        const float r = rings[i][0];
        const float top = i < 6 ? rings[i + 1][1] : 13.6f;
        box(paint(out, model, i % 2 == 0 ? woolA : woolB, 242, 242, 242), -r, rings[i][1], -r, r,
            top, r);
    }
    for (int k = 0; k < 4; ++k)
    {
        const float x = (k % 2 == 0) ? -1.1f : 1.0f;
        const float z = k < 2 ? -1.1f : 1.0f;
        box(paint(out, model, LandTextures::OAK_SIDE, 242, 242, 242), x, -3.4f, z, x + 0.1f, 0.0f,
            z + 0.1f);
    }
    box(paint(out, model, LandTextures::PLANKS, 242, 242, 242), -1.3f, -5.0f, -1.3f, 1.3f, -3.4f,
        1.3f);
    // the burner's flame
    box(paint(out, model, LandWorld::kMovingWhite, 255, 200, 90, 1.2f), -0.4f, -1.2f, -0.4f, 0.4f,
        -0.5f, 0.4f);
}
} // namespace

namespace
{
// Moving meshes are two-sided in both renderers. Four adjoining strips
// form the notched silhouette without overlapping front and back faces.
void cherryPetal(const Paint &pink, float r, float w)
{
    const auto strip = [&](float left, float right, float nearZ, float farZ) {
        constexpr float uv[4][2] = {};
        face(pink, 0, 1, 0,
             {{left, 0, farZ}, {right, 0, farZ}, {right, 0, nearZ}, {left, 0, nearZ}}, uv);
    };
    strip(-r, -0.6f * r, -0.6f * w, 0.6f * w);
    strip(-0.6f * r, 0.6f * r, -w, w);
    strip(0.6f * r, r, -w, -0.2f * w);
    strip(0.6f * r, r, 0.2f * w, w);
}

// Sample contact once while the block grid is resident. Both kinds of
// petals then play forward or backward without keeping simulation state.
template <typename Petal> float firstContact(const Grid &g, const Petal &petal, float start)
{
    for (int tick = 0;; ++tick)
    {
        const float age = start + static_cast<float>(tick) / 120.0f;
        float px, py, pz;
        petal.position(age, px, py, pz);
        const int block = g.get(blockOf(px), blockOf(py), blockOf(pz));
        if (py <= kMinY * kBlock || (block != AIR && !isGrowth(block)))
            return age;
    }
}

constexpr float groveEntry = 56.82f, gustInterval = 0.095f;
constexpr int gustCount = 27, lowPetals = 8;

struct FallingPetal
{
    float x, y, z, phase, speed, period;
    float windX = 0.58f, windZ = 0;

    void position(float age, float &px, float &py, float &pz) const
    {
        // Leave the leaf gently, then drift with a slow curl in the breeze.
        const float sway = phase + age * (1.1f + 0.25f * sinf(phase));
        const float drift = age * age / (age + 0.8f);
        px = x + windX * drift + 0.85f * (sinf(sway) - sinf(phase));
        pz = z + windZ * drift + 0.65f * (cosf(sway) - cosf(phase));
        py = y - speed * (0.4f * age + 0.6f * drift);
    }
};

std::vector<FallingPetal> fallingPetals(const Grid &g, float x, float z)
{
    // Pick exposed undersides instead of raining from a plane over the lake.
    std::vector<FallingPetal> leaves;
    for (int bx = blockOf(x - kGroveRadius); bx <= blockOf(x + kGroveRadius); ++bx)
        for (int bz = blockOf(z - kGroveRadius); bz <= blockOf(z + kGroveRadius); ++bz)
        {
            const float dx = centerOf(bx) - x, dz = centerOf(bz) - z;
            if (dx * dx + dz * dz > kGroveRadius * kGroveRadius)
                continue;
            for (int j = g.top(bx, bz) + 2; j <= kMaxY; ++j)
                if (g.get(bx, j, bz) == LEAVES_CHERRY && g.get(bx, j - 1, bz) == AIR)
                {
                    leaves.push_back({centerOf(bx), static_cast<float>(j) * kBlock - 0.16f,
                                      centerOf(bz), 0, 0, 0});
                    break;
                }
        }
    std::vector<FallingPetal> result;
    if (leaves.empty())
        return result;
    result.reserve(220);
    for (int i = 0; i < 220; ++i)
    {
        auto p = leaves[hash(i, 0, 501u) % leaves.size()];
        p.phase = static_cast<float>(hash(i, 1, 501u) % 6283u) * 0.001f;
        p.speed = 1.45f + 0.22f * static_cast<float>(i % 5);
        p.x += 0.9f * sinf(p.phase);
        p.z += 0.9f * cosf(p.phase);
        // A cross-breeze carries some canopy petals into the open rail cut.
        // Keep their origins on actual leaves and let terrain intercept them.
        if (i % 3 == 1)
        {
            float rail[3];
            TourShow::railPoint(
                groveEntry + gustInterval * (gustCount - 1) * static_cast<float>(i) / 220, rail);
            const float targetX = rail[0] + 2 * sinf(p.phase);
            const float targetZ = rail[2] + 2 * cosf(p.phase);
            float best = 12 * 12;
            for (const auto &leaf : leaves)
            {
                const float dx = targetX - leaf.x, dz = targetZ - leaf.z;
                const float distance = dx * dx + dz * dz;
                if (distance >= best || leaf.y < rail[1] + 4)
                    continue;
                best = distance;
                p.x = leaf.x + 0.8f * sinf(p.phase);
                p.y = leaf.y;
                p.z = leaf.z + 0.8f * cosf(p.phase);
                const float travel = fmaxf(2, (p.y - rail[1] - 1) / p.speed);
                p.windX = (targetX - p.x) / travel;
                p.windZ = (targetZ - p.z) / travel;
            }
        }
        p.period = firstContact(g, p, 0.0f);
        result.push_back(p);
    }
    return result;
}

struct LiftedPetal
{
    float arrival, seed, x, y, z, sideX, sideZ;
    int index;
    float landing = 0;

    void position(float age, float &px, float &py, float &pz) const
    {
        const float phase = seed * 2.4f;
        // Low petals stay over the sleepers until the nose reaches them.
        // Stagger the gust so the air never clears a uniform stripe.
        const bool low = index < lowPetals;
        const float start = (low ? -0.09f : -0.29f) + 0.07f * sinf(seed);
        const float lift = TourShow::fade(age, start, 0.13f);
        const float spread = (low ? 0.65f : 1.65f) * (1 + sinf(phase)) + (low ? 2.3f : 4.4f) * lift;
        // The train's fast eddy relaxes into a slower flutter after the gust.
        const float wake = fmaxf(0.0f, age - 0.13f);
        const float wind = age - 0.55f * wake * wake / (wake + 0.45f);
        px = x + spread * sideX + 0.92f * sinf(phase + wind * 3);
        pz = z + spread * sideZ + 0.92f * cosf(phase + wind * 2);
        py = y - 1.65f * age + lift * 1.5f;
    }
};
} // namespace

struct LandWorld::Moving
{
    std::vector<FallingPetal> falling;
    std::vector<LiftedPetal> petals;
    bool hasMill = false;
    float mill[3] = {0.0f, 0.0f, 0.0f}; // the hub of the windmill's sails
    struct Grazer
    {
        float x, z; // the spot it wanders round
        int kind;   // Mobs::Kind
        float phase;
        // the ground it stands on in each column it can reach (a window of
        // columns from bx0, bz0, `columns` across x), NaN off the grid
        int bx0, bz0, columns;
        std::vector<float> ground;
    };
    std::vector<Grazer> animals;
    std::vector<Forager> foragers;
};

namespace
{
// How far an animal wanders from its spot (drawn below): 4.5 + 2 across x,
// 4.5 across z, so a block more each way is room enough.
const float kRoamX = 6.5f + kBlock, kRoamZ = 4.5f + kBlock;
} // namespace

std::shared_ptr<const LandWorld::Moving> LandWorld::moving()
{
    const Scene *tour = sceneOf(WorldKind::GrandTour);
    if (!tour || !tour->gridReady)
        return nullptr;
    if (m_moving)
        return m_moving;
    const Grid &g = tour->grid;
    const Extras &e = tour->extras;
    std::shared_ptr<Moving> out = std::make_shared<Moving>();
    out->hasMill = e.hasMill;
    for (int k = 0; k < 3; ++k)
    {
        out->mill[k] = e.mill[k];
    }
    for (const Animal &a : e.animals)
    {
        Moving::Grazer m;
        m.x = a.x;
        m.z = a.z;
        m.kind = a.kind;
        m.phase = a.phase;
        m.bx0 = blockOf(a.x - kRoamX);
        m.bz0 = blockOf(a.z - kRoamZ);
        m.columns = blockOf(a.x + kRoamX) - m.bx0 + 1;
        const int rows = blockOf(a.z + kRoamZ) - m.bz0 + 1;
        for (int r = 0; r < rows; ++r)
            for (int c = 0; c < m.columns; ++c)
            {
                const int bx = m.bx0 + c, bz = m.bz0 + r;
                m.ground.push_back(Grid::insideColumn(bx, bz)
                                       ? static_cast<float>(g.top(bx, bz) + 1) * kBlock
                                       : NAN);
            }
        out->animals.push_back(std::move(m));
    }
    if (e.hasGrove)
    {
        out->falling = fallingPetals(g, e.grove[0], e.grove[2]);
        out->petals.reserve(gustCount * 22);
        for (int group = 0; group < gustCount; ++group)
        {
            const float arrival = groveEntry + gustInterval * static_cast<float>(group);
            float p[3], ahead[3];
            TourShow::railPoint(arrival, p);
            TourShow::railPoint(arrival + 0.03f, ahead);
            const float dx = ahead[0] - p[0], dz = ahead[2] - p[2];
            const float length = fmaxf(0.001f, std::hypot(dx, dz));
            for (int i = 0; i < 22; ++i)
            {
                const float seed = static_cast<float>(hash(group, i, 503u) % 10000u) * 0.017f;
                const float side = (i % 2 != 0 ? -1.f : 1.f) / length;
                const float height = i < lowPetals ? 0.94f + 0.42f * cosf(seed * 4.7f)
                                                   : 3.05f + 1.95f * cosf(seed * 4.7f);
                const float along = 1.8f * sinf(seed * 1.3f) / length;
                LiftedPetal petal{arrival,           seed,      p[0] + along * dx, p[1] + height,
                                  p[2] + along * dz, side * dz, -side * dx,        i};
                petal.landing = firstContact(g, petal, 0.13f);
                out->petals.push_back(petal);
            }
        }
    }
    out->foragers = e.foragers;
    m_moving = out;
    return m_moving;
}

void LandWorld::movingPacked(const Moving &m, float time, PackedChunk &out, float show)
{
    BlockMesh::Batches batches(static_cast<size_t>(kMovingTextures));
    float model[16];

    // the windmill's sails: an oak shaft and frames with white wool sails,
    // as blocks a block game has
    if (m.hasMill)
    {
        translation(m.mill[0], m.mill[1], m.mill[2], model);
        box(paint(batches, model, LandTextures::OAK_SIDE, 242, 242, 242), -0.5f, -0.5f, -3.4f, 0.5f,
            0.5f, 0.3f); // the shaft, back to the tower
        rotate(model, time * 22.0f, 0.0f, 0.0f, 1.0f);
        for (int blade = 0; blade < 4; ++blade)
        {
            float arm[16];
            rotation(90.0f * static_cast<float>(blade), 0.0f, 0.0f, 1.0f, arm);
            multiply(model, arm, arm);
            box(paint(batches, arm, LandTextures::PLANKS, 242, 242, 242), -0.22f, 0.0f, -0.05f,
                0.22f, 11.5f, 0.3f);
            box(paint(batches, arm, LandTextures::WOOL_WHITE, 242, 242, 242), 0.22f, 2.0f, 0.0f,
                2.9f, 11.0f, 0.16f);
        }
    }

    // animals wander around their spot, facing the way they walk
    for (const Moving::Grazer &a : m.animals)
    {
        const float t = time * 0.16f + a.phase;
        const float x = a.x + sinf(t) * 4.5f + sinf(t * 0.37f + a.phase) * 2.0f;
        const float z = a.z + cosf(t * 0.83f) * 4.5f;
        const int c = blockOf(x) - a.bx0, r = blockOf(z) - a.bz0;
        const size_t at = static_cast<size_t>(r * a.columns + c);
        if (c < 0 || c >= a.columns || r < 0 || at >= a.ground.size() || isnan(a.ground[at]))
            continue; // off the grid
        const float vx = cosf(t) * 4.5f + cosf(t * 0.37f + a.phase) * 0.74f;
        const float vz = -sinf(t * 0.83f) * 3.7f;
        translation(x, a.ground[at], z, model);
        rotate(model, atan2f(vx, vz) * 57.29578f, 0.0f, 1.0f, 0.0f);
        scale(model, kBlock / 16.0f, kBlock / 16.0f, kBlock / 16.0f); // the game's pixels
        Mobs::quads(a.kind, sinf(time * 5.0f + a.phase), woolColour(a.phase), model, kMovingSkins,
                    batches);
    }

    // Distance to the train, independent of camera, frame rate and seek history.
    float train[3] = {};
    if (show >= 0)
        TourShow::railPoint(show, train);
    const auto proximity = [&](float x, float y, float z) {
        if (show < 0)
            return 0.f;
        return 1.f -
               TourShow::fade(std::hypot(train[0] - x, train[1] - y, train[2] - z), 9.f, 37.f);
    };
    for (const auto &a : m.foragers)
    {
        const float t = time * 0.8f + a.phase;
        float size = a.kind == Mobs::CHICKEN ? 0.19f : kBlock / 16;
        float yaw = 90.f + t * 57.29578f;
        float hop = 0;
        if (a.kind >= Mobs::PANDA)
        {
            yaw = 22 * sinf(t) + (a.kind == Mobs::PANDA  ? -37.f
                                  : a.kind == Mobs::GOAT ? -133.f
                                  : a.kind == Mobs::FROG ? 98.f
                                                         : 65.f);
            if (a.kind == Mobs::FROG)
            {
                size = 0.24f;
                const float cycle = time * 0.58f + a.phase;
                const float flight = fminf(1.f, (cycle - floorf(cycle)) * 2.f);
                hop = 8.f * flight * (1.f - flight);
            }
            if (a.kind == Mobs::PANDA)
                size = 0.135f;
            if (a.kind == Mobs::GOAT)
                size = 0.18f;
            if (a.kind == Mobs::STRIDER)
                size = 0.22f;
        }
        const float alert = proximity(a.x, a.y, a.z);
        if (alert > 0)
        {
            const float face = atan2f(train[0] - a.x, train[2] - a.z);
            if (a.kind == Mobs::PANDA || a.kind == Mobs::CHICKEN)
                yaw += alert * 65.f * sinf(face - yaw * 0.017453293f);
            if (a.kind == Mobs::GOAT || a.kind == Mobs::FROG)
            {
                // Peak before the engine passes. Squared distance gives an
                // approximately parabolic hop without hovering at the apex.
                float ahead[3];
                TourShow::railPoint(show + 0.23f, ahead);
                const float dx = ahead[0] - a.x, dy = ahead[1] - a.y, dz = ahead[2] - a.z;
                const float jump = fmaxf(0, 1 - (dx * dx + dy * dy + dz * dz) / 529.f);
                hop = hop * (1 - alert) + alert * jump * (a.kind == Mobs::GOAT ? 3.2f : 2.4f);
            }
        }
        translation(a.x + 0.35f * sinf(t), a.y + hop, a.z + 0.35f * cosf(t), model);
        rotate(model, yaw, 0, 1, 0);
        scale(model, size, size, size);
        Mobs::quads(a.kind, 0.3f * sinf(5 * time + a.phase), woolColour(a.phase), model,
                    kMovingSkins, batches);
    }

    // Stagger each flock along the open parts of the orchard and bamboo trail.
    // Wings beat independently while the body follows the tangent of its orbit.
    auto flock = [&](float x, float y, float z, bool bees, int count, float slope) {
        for (int i = 0; i < count; ++i)
        {
            const float n = static_cast<float>(i);
            const float phase = n * 2.4f + x;
            const float t = time * (bees ? 1.4f : 1.1f) + phase;
            const float side = i % 2 != 0 ? 1.f : -1.f;
            const float radius = bees ? 1.45f : 2.1f;
            const float offset = n * 4.6f;
            // Follow the bend of the opening, with space for the wings on either side.
            const float px = x + (bees ? side * 5.8f + offset * slope : offset);
            const float pz = z + (bees ? offset : side * 5.6f + offset * slope);
            const float scatter = proximity(px, y, pz);
            const float away = side * scatter * (bees ? 0.9f : 1.4f);
            translation(px + radius * sinf(t) + (bees ? away : 0),
                        y + scatter * (bees ? 2.f : 4.6f) + 0.8f * sinf(t * 1.8f) +
                            1.1f * cosf(phase),
                        pz + radius * cosf(t) + (bees ? 0 : away), model);
            rotate(model, 90.f + t * 57.29578f, 0, 1, 0);
            rotate(model, bees ? 0.f : 28.f, 1, 0, 0);
            const float size = bees ? 0.16f : 0.24f;
            scale(model, size, size, size);
            Mobs::quads(bees ? Mobs::BEE : Mobs::RED_PARROT + i % 3,
                        sinf(time * (bees ? 34.f : 17.f) + phase), woolColour(phase), model,
                        kMovingSkins, batches);
        }
    };
    flock(-48, 17, -178, true, 8, 0.29f);
    flock(-39, 19, -138, true, 5, -0.12f);
    flock(333, 32, -461, false, 7, -0.055f);
    flock(374, 35, -461, false, 8, 0.4f);

    // hot-air balloons, bobbing where the ride gets a good look at them
    const float spots[3][3] = {
        {-25.0f, 156.0f, 210.0f}, {375.0f, 93.0f, 240.0f}, {75.0f, 87.0f, -375.0f}};
    const int paints[3][2] = {{LandTextures::WOOL_RED, LandTextures::WOOL_WHITE},
                              {LandTextures::WOOL_BLUE, LandTextures::WOOL_YELLOW},
                              {LandTextures::WOOL_ORANGE, LandTextures::WOOL_PURPLE}};
    for (int i = 0; i < 3; ++i)
    {
        const float fi = static_cast<float>(i);
        translation(spots[i][0] + sinf(time * 0.11f + fi * 2.0f) * 9.0f,
                    spots[i][1] + sinf(time * 0.4f + fi) * 2.5f,
                    spots[i][2] + cosf(time * 0.09f + fi) * 9.0f, model);
        rotate(model, time * 4.0f + fi * 40.0f, 0.0f, 1.0f, 0.0f);
        balloon(batches, model, paints[i][0], paints[i][1]);
    }

    // cherry blossom drifting down through the grove, carried by the breeze
    if (!m.falling.empty())
    {
        // Seeking the tour must restore the breeze too, independent of loading time.
        const float breeze = show >= 0 ? static_cast<float>(TourShow::elapsedAt(show)) : time;
        for (size_t n = 0; n < m.falling.size(); ++n)
        {
            const auto &p = m.falling[n];
            const int i = static_cast<int>(n);
            const float age = fmodf(breeze + static_cast<float>(i) * 0.73f, p.period);
            float x, y, z;
            p.position(age, x, y, z);
            const int tone = static_cast<int>(hash(i, 2, 501u) % 30u);
            translation(x, y, z, model);
            const float spin = (i % 2 != 0 ? -1.0f : 1.0f) * (55.0f + 14.0f * p.speed);
            rotate(model, p.phase * 57.3f + age * spin, 0, 1, 0);
            rotate(model, 55.0f + 48.0f * sinf(p.phase + age * 2.1f), 1, 0, 0);
            cherryPetal(paint(batches, model, kMovingWhite, 246, 170 + tone, 206 + tone / 2, 0.08f),
                        0.16f, 0.12f);
        }
    }

    for (const LiftedPetal &petal : m.petals)
    {
        const float age = show - petal.arrival;
        if (age <= -1.15f)
            break; // ordered by arrival
        if (age >= petal.landing)
            continue;
        float x, y, z;
        petal.position(age, x, y, z);
        translation(x, y, z, model);
        const float spin =
            (petal.index % 2 != 0 ? -1.0f : 1.0f) * (155.0f + 35.0f * sinf(petal.seed));
        rotate(model, petal.seed * 73 + age * spin, 1, 0, 1);
        rotate(model, 24.0f * sinf(petal.seed + age * 2.5f), 0, 1, 0);
        const float r = (0.135f + 0.055f * sinf(petal.seed)) * TourShow::fade(age, -1.15f, -0.65f);
        const int i = petal.index;
        cherryPetal(
            paint(batches, model, kMovingWhite, 255, 139 + i % 5 * 19, 194 + i % 4 * 12, 0.15f), r,
            0.72f * r);
    }

    // packed as the blocks are, each batch's texture its own number
    std::vector<unsigned int> numbers(static_cast<size_t>(kMovingTextures));
    for (size_t t = 0; t < numbers.size(); ++t)
        numbers[t] = static_cast<unsigned int>(t);
    out = PackedChunk();
    out.solid = BlockMesh::pack(batches, numbers);
    for (int k = 0; k < 3; ++k)
    {
        out.lo[k] = out.solid.memory.empty() ? 0.0f : 1.0e30f;
        out.hi[k] = out.solid.memory.empty() ? 0.0f : -1.0e30f;
    }
    for (const BlockMesh::PackedVertex &v : out.solid.memory)
        for (int k = 0; k < 3; ++k)
        {
            out.lo[k] = fminf(out.lo[k], v.pos[k]);
            out.hi[k] = fmaxf(out.hi[k], v.pos[k]);
        }
}

// OpenGL draws the mesh straight from the program's memory (vertex arrays,
// no buffer: it changes every frame), as the Arena reads a page it keeps
// in memory, with the texture each number stands for; the plain white
// with texturing off, as before (the light shader reads texture 0 as white).
void LandWorld::drawMoving(float time, float show)
{
    if (!m_moving)
        moving();
    if (!m_moving)
        return;
    if (!m_movingBuilt || time != m_movingTime || show != m_movingShow)
    {
        movingPacked(*m_moving, time, m_movingMesh, show);
        m_movingShow = show;
        m_movingTime = time;
        m_movingBuilt = true;
    }
    if (m_mobsStale || m_mobSkins.texture[0] == 0)
        uploadMobSkins();
    const BlockMesh::Mesh &mesh = m_movingMesh.solid;
    if (mesh.memory.empty())
        return;
    if (GLAD_GL_VERSION_1_5)
        glBindBuffer(GL_ARRAY_BUFFER, 0);
    const GLsizei stride = static_cast<GLsizei>(sizeof(BlockMesh::PackedVertex));
    const char *base = reinterpret_cast<const char *>(mesh.memory.data());
    glPushClientAttrib(GL_CLIENT_VERTEX_ARRAY_BIT);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_NORMAL_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);
    glClientActiveTexture(GL_TEXTURE1);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glTexCoordPointer(4, GL_FLOAT, stride, base + offsetof(BlockMesh::PackedVertex, extra));
    glClientActiveTexture(GL_TEXTURE0);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glTexCoordPointer(2, GL_FLOAT, stride, base + offsetof(BlockMesh::PackedVertex, uv));
    glVertexPointer(3, GL_FLOAT, stride, base + offsetof(BlockMesh::PackedVertex, pos));
    glNormalPointer(GL_BYTE, stride, base + offsetof(BlockMesh::PackedVertex, normal));
    glColorPointer(4, GL_UNSIGNED_BYTE, stride, base + offsetof(BlockMesh::PackedVertex, color));
    for (const BlockMesh::Range &range : mesh.ranges)
    {
        const int t = static_cast<int>(range.texture);
        if (t >= kMovingWhite)
        {
            glBindTexture(GL_TEXTURE_2D, 0);
            glDisable(GL_TEXTURE_2D);
        }
        else
        {
            glEnable(GL_TEXTURE_2D);
            glBindTexture(GL_TEXTURE_2D, t < kMovingSkins ? m_textures[static_cast<size_t>(t)]
                                                          : m_mobSkins.texture[t - kMovingSkins]);
        }
        glDrawArrays(GL_QUADS, range.first, range.count);
    }
    glPopClientAttrib();
    glBindTexture(GL_TEXTURE_2D, 0);
    glDisable(GL_TEXTURE_2D);
}

// Ray-traced indirect light in Vulkan (ADR 0037, stage 3: VulkanRayLight, rayLight.frag), on a card
// that can trace rays (lavapipe, Mesa's Vulkan in software, can). A white floor in the open, a red wall
// standing on it in the sun, and a room with one side open, all of them painted as if they saw all of
// the sky (which the blocks' own light would say):
//   1. out in the open the light is what it was: the same sky, all of it
//   2. the floor before the sunlit wall turns red, the farther from it the less; a shadow is
//      darkest at the foot of what casts it, where the least of the sky is seen
//   3. deep in the room it is dark
//   4. the light is smooth, not grainy, once a few frames are added up, and after the camera moved
//      the light from before is used again where the same things are seen
//   5. so it is in a picture an odd number of pixels wide, or made anew at another size; what is
//      under water keeps the light it had
//   6. switched off, or on a card without ray tracing, the picture is the old one to the pixel;
//      while it is on the sea leaves its ambient occlusion out; the traced shadows are the same with
//      the scene's depth to look at
//   7. Path Tracing (stage 4: rayPath.frag, VulkanAverage): the average of many pictures shows the
//      same, the light in the open what it was, without grain, with smooth edges; the more pictures
//      the smoother; the same pictures again give the same average, and the picture after them is the
//      old one
// The validation layer finds nothing wrong in any of it.
//
// Skipped without a Vulkan card or a screen unless --require; --require-validation also fails it
// without the validation layer. --save <prefix> writes the pictures as <prefix>-<name>.ppm.
#include "BlockMesh.h"
#include "Materials.h"
#include "MatrixMath.h"
#include "StillPicture.h"
#include "SunLight.h"
#include "VulkanProbe.h"
#include "VulkanRenderer.h"
#include "VulkanSea.h"
#include "VulkanSun.h"
#include "VulkanTerrain.h"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

namespace
{
const int kWidth = 640, kHeight = 480;
const float kHour = 10.0f; // the sun from +x, +y and a little +z
int failures = 0;

using Picture = std::vector<unsigned char>;

void expect(bool ok, const char *what)
{
    std::printf("%s: %s\n", ok ? "ok" : "FAILED", what);
    if (!ok)
        ++failures;
}

//************************************************************************
//
// * The little world
//========================================================================
// A flat quad: a corner, its two sides, the way it faces.
void addQuad(const float corner[3], const float a[3], const float b[3], const float normal[3],
             const float paint[3], std::vector<BlockMesh::Vertex> &out)
{
    const float shares[4][2] = {{0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f}};
    // (counter-clockwise seen from where it faces, or it is a back)
    const float turn = (a[1] * b[2] - a[2] * b[1]) * normal[0] +
                       (a[2] * b[0] - a[0] * b[2]) * normal[1] +
                       (a[0] * b[1] - a[1] * b[0]) * normal[2];
    for (int i = 0; i < 4; ++i)
    {
        const float *share = shares[turn > 0.0f ? i : 3 - i];
        BlockMesh::Vertex v;
        for (int k = 0; k < 3; ++k)
        {
            v.pos[k] = corner[k] + a[k] * share[0] + b[k] * share[1];
            v.normal[k] = normal[k];
            v.color[k] = paint[k];
        }
        v.uv[0] = share[0];
        v.uv[1] = share[1];
        v.extra[0] = v.extra[1] = v.extra[2] = 0.0f;
        v.extra[3] = 1.0f; // (all of the sky, says the paint)
        out.push_back(v);
    }
}

// A box from lo to hi, its faces out; or, for the room, in and out both and
// no face towards +z.
void addBox(const float lo[3], const float hi[3], const float paint[3], bool room,
            std::vector<BlockMesh::Vertex> &out)
{
    for (int axis = 0; axis < 3; ++axis)
        for (int side = 0; side < 2; ++side)
        {
            if (room && axis == 2 && side == 1)
                continue;
            const int u = (axis + 1) % 3, w = (axis + 2) % 3;
            float corner[3] = {lo[0], lo[1], lo[2]};
            corner[axis] = side ? hi[axis] : lo[axis];
            float a[3] = {}, b[3] = {}, normal[3] = {};
            a[u] = hi[u] - lo[u];
            b[w] = hi[w] - lo[w];
            normal[axis] = side ? 1.0f : -1.0f;
            addQuad(corner, a, b, normal, paint, out);
            if (room)
            {
                corner[axis] += side ? -0.5f : 0.5f; // (half a unit thick)
                normal[axis] = -normal[axis];
                addQuad(corner, a, b, normal, paint, out);
            }
        }
}

std::vector<BlockMesh::PackedChunk> world()
{
    const float white[3] = {0.8f, 0.8f, 0.8f}, red[3] = {0.9f, 0.12f, 0.1f};
    std::vector<BlockMesh::Vertex> quads;
    const float corner[3] = {-120.0f, 0.0f, -120.0f}, across[3] = {240.0f, 0.0f, 0.0f},
                along[3] = {0.0f, 0.0f, 240.0f}, up[3] = {0.0f, 1.0f, 0.0f};
    addQuad(corner, across, along, up, white, quads);
    const float wallLo[3] = {-7.0f, 0.0f, -30.0f}, wallHi[3] = {-6.0f, 10.0f, 10.0f};
    addBox(wallLo, wallHi, red, false, quads);
    const float roomLo[3] = {14.0f, 0.02f, -24.0f}, roomHi[3] = {24.0f, 6.0f, 0.0f};
    addBox(roomLo, roomHi, white, true, quads);
    BlockMesh::PackedChunk chunk;
    BlockMesh::Batches solid(1);
    solid[0] = std::move(quads);
    chunk.solid = BlockMesh::pack(solid, {0u});
    for (int k = 0; k < 3; ++k)
    {
        chunk.lo[k] = -120.0f;
        chunk.hi[k] = 120.0f;
    }
    std::vector<BlockMesh::PackedChunk> chunks;
    chunks.push_back(std::move(chunk));
    return chunks;
}

std::vector<VulkanTerrain::Picture> pictures()
{
    std::vector<VulkanTerrain::Picture> made(1);
    made[0].pixels.assign(16 * 16 * 4, 255);
    made[0].repeat = true;
    return made;
}

struct Camera
{
    float eye[3], at[3];
    float projection[16], view[16], viewProjection[16];
};

Camera camera(float ex, float ey, float ez, float ax, float ay, float az)
{
    Camera c;
    const float eye[3] = {ex, ey, ez}, at[3] = {ax, ay, az}, up[3] = {0.0f, 1.0f, 0.0f};
    for (int k = 0; k < 3; ++k)
    {
        c.eye[k] = eye[k];
        c.at[k] = at[k];
    }
    perspective(60.0f, static_cast<float>(kWidth) / kHeight, 0.5f, 3000.0f, c.projection);
    lookAt(eye, at, up, c.view);
    multiply(c.projection, c.view, c.viewProjection);
    return c;
}

// Where a point of the world is in the picture, in pixels.
void pixelOf(const Camera &cam, float x, float y, float z, int &px, int &py)
{
    const float *m = cam.viewProjection;
    float clip[4];
    for (int r = 0; r < 4; ++r)
        clip[r] = m[r] * x + m[4 + r] * y + m[8 + r] * z + m[12 + r];
    px = static_cast<int>((clip[0] / clip[3] * 0.5f + 0.5f) * kWidth);
    py = static_cast<int>((0.5f - clip[1] / clip[3] * 0.5f) * kHeight);
}

//************************************************************************
//
// * Drawing
//========================================================================
bool capture(VulkanRenderer &renderer, const std::vector<VulkanRenderer::Overlay *> &overlays,
             Picture &rgba, std::string &error)
{
    const float black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    if (!renderer.captureNext())
    {
        error = "the swapchain's pictures cannot be copied from";
        return false;
    }
    uint32_t width = 0, height = 0;
    for (int i = 0; i < 5; ++i)
    {
        if (!renderer.drawFrame(black, error, VulkanRenderer::Workload(), overlays))
            return false;
        if (renderer.captured(rgba, width, height))
        {
            if (width == static_cast<uint32_t>(kWidth) && height == static_cast<uint32_t>(kHeight))
                return true;
            error = "the picture is " + std::to_string(width) + "x" + std::to_string(height);
            return false;
        }
    }
    error = "no frame was read back";
    return false;
}

struct Run
{
    VulkanRenderer::Info info;
    bool can = false, traced = false, tracedOff = true;
    bool underReady = true; // a scene for its rays under the water
    int occlusion[2] = {};  // the sea's passes for it: without the light, with it
    std::string rayError, uniformError;
    Picture few, fewAgain, many;
    int averaged = 0;
    int afterGap = 0; // after two pictures, one missing and three more
    std::string averageError;
    Picture off, on, moved, settled, offAgain, rayShadows;
    Picture occluded[2];                // with the occlusion: without the light, with it
    Picture insideOff, inside, outside; // from inside the wall, and from before it
    Picture odd, even;                  // drawn smaller, the width an odd number of pixels or not
    Picture wetOff, wetOn; // the floor and the walls' feet under water, seen from above
};

struct Stage
{
    VulkanRenderer renderer;
    VulkanSun sun;
    VulkanTerrain terrain;
    VulkanSea sea;
};

const Camera kLooking = camera(2.0f, 26.0f, 36.0f, 2.0f, 0.0f, -6.0f);
// (in the red wall itself, 0.7 behind its side, and before it)
const Camera kInside = camera(-6.7f, 5.0f, -12.0f, 10.0f, 0.0f, -12.0f);
const Camera kOutside = camera(-5.9f, 5.0f, -12.0f, 10.0f, 0.0f, -12.0f);
const Camera kAside = camera(3.0f, 26.0f, 36.5f, 3.0f, 0.0f, -6.0f);

bool draw(bool allow, Run &run, std::string &error)
{
    glfwDefaultWindowHints();
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    GLFWwindow *window = glfwCreateWindow(kWidth, kHeight, "RayLightCheck", nullptr, nullptr);
    if (!window)
    {
        error = "no Vulkan window";
        return false;
    }
    bool ok = false;
    {
        const auto stage = std::make_unique<Stage>();
        VulkanRenderer &renderer = stage->renderer;
        VulkanSun &sun = stage->sun;
        VulkanTerrain &terrain = stage->terrain;
        VulkanSea &sea = stage->sea;
        renderer.allowRayTracing(allow);
        terrain.setCullSolidBacks(true); // (as the island)
        ok = renderer.start(window, error) && sun.start(renderer, error) &&
             terrain.start(renderer, error, &sun, pictures()) && sea.start(renderer, sun, error) &&
             terrain.upload(world(), error);
        run.can = ok && sun.canTrace();
        sea.setBloom(false);
        sea.setGodRays(false);
        sea.setSsao(false);
        bool under = false; // the camera, under the water
        float level = -1e9f;
        // `frames` of them, the last one kept
        // (average: of all of them, as Path Tracing has it)
        bool average = false;
        int missing = 0; // this one of them was never drawn
        const auto shoot = [&](const Camera &given, bool light, bool shadows, int frames,
                               Picture &into) {
            for (int i = 0; i < frames; ++i)
            {
                Camera cam = given;
                const int sample = average ? i + 1 + (missing > 0 && i + 1 >= missing ? 1 : 0) : 0;
                if (average)
                {
                    StillPicture::shift(sample, kWidth, kHeight, cam.projection);
                    multiply(cam.projection, cam.view, cam.viewProjection);
                }
                sun.setSample(sample);
                sea.setSample(sample);
                terrain.set(cam.viewProjection, BlockMesh::basicLights(false));
                LightingFrame frame;
                frame.timeOfDay = kHour;
                frame.shadows = true;
                frame.time = 3.0f;
                frame.cameraUnderwater = under;
                for (int k = 0; k < 3; ++k)
                {
                    frame.casterMin[k] = -60.0f;
                    frame.casterMax[k] = 60.0f;
                }
                frame.staticSceneKey = 5;
                frame.hasFocus = true;
                frame.hdr = true;
                frame.waterLevel = level;
                sun.set(frame, cam.eye);
                sun.setCloudShadows(false);
                sea.setOn(false);
                sea.set(cam.projection, cam.view, -1e9f, frame.time);
                sun.setCasters({&terrain});
                sun.setRayShadows(shadows);
                sun.setRayLight(light);
                sun.readyRays();
                sea.setDrawers({&terrain}, 1);
                const float black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
                if (i + 1 < frames)
                {
                    if (!renderer.drawFrame(black, error, VulkanRenderer::Workload(), {&sun, &sea}))
                        return false;
                }
                else if (!capture(renderer, {&sun, &sea}, into, error))
                    return false;
            }
            return true;
        };
        ok = ok && shoot(kLooking, false, false, 1, run.off);
        ok = ok && shoot(kLooking, true, false, 40, run.on);
        run.traced = sea.lightTraced();
        ok = ok && shoot(kAside, true, false, 1, run.moved);
        ok = ok && shoot(kAside, true, false, 40, run.settled);
        sea.setSsao(true);
        Picture unused;
        ok = ok && shoot(kLooking, true, false, 40, run.occluded[1]);
        run.occlusion[1] = sea.aoPasses();
        ok = ok && shoot(kLooking, false, false, 1, run.occluded[0]);
        run.occlusion[0] = sea.aoPasses();
        under = true;
        ok = ok && shoot(kLooking, true, false, 1, unused);
        run.underReady = sun.lightOn();
        under = false;
        sea.setSsao(false);
        average = true;
        ok = ok && shoot(kLooking, true, true, 4, run.few) &&
             shoot(kLooking, true, true, 4, run.fewAgain) &&
             shoot(kLooking, true, true, 48, run.many);
        run.averaged = sea.averaged();
        run.averageError = sea.averageError();
        missing = 3;
        ok = ok && shoot(kLooking, true, true, 5, unused);
        run.afterGap = sea.averaged();
        missing = 0;
        average = false;
        ok = ok && shoot(kLooking, false, false, 1, run.offAgain);
        run.tracedOff = sea.lightTraced();
        ok = ok && shoot(kLooking, false, true, 1, run.rayShadows);
        ok = ok && shoot(kInside, false, false, 1, run.insideOff) &&
             shoot(kInside, true, false, 40, run.inside) &&
             shoot(kOutside, true, false, 40, run.outside);
        // Smaller pictures made anew: what the frames in flight name must
        // not be the old ones, the light on or, at once after, off.
        sea.setRenderScale(93);
        ok = ok && shoot(kLooking, true, false, 60, run.odd);
        sea.setRenderScale(90);
        ok = ok && shoot(kLooking, true, false, 60, run.even);
        sea.setRenderScale(70);
        ok = ok && shoot(kLooking, true, false, 1, unused) &&
             shoot(kLooking, false, false, 4, unused);
        sea.setRenderScale(100);
        level = 2.0f;
        ok = ok && shoot(kLooking, false, false, 1, run.wetOff) &&
             shoot(kLooking, true, false, 20, run.wetOn);
        run.rayError = sun.rayError();
        run.uniformError = sea.uniformError();
        sea.stop();
        terrain.stop();
        sun.stop();
        renderer.stop();
        run.info = renderer.info();
    }
    glfwDestroyWindow(window);
    return ok;
}

void save(const std::string &path, const Picture &rgba)
{
    std::ofstream file(path, std::ios::binary);
    file << "P6\n" << kWidth << " " << kHeight << "\n255\n";
    for (size_t i = 0; i < rgba.size(); i += 4)
        file.write(reinterpret_cast<const char *>(&rgba[i]), 3);
}

//************************************************************************
//
// * Looking
//========================================================================
int apart(const Picture &a, size_t i, const Picture &b, size_t j)
{
    int most = 0;
    for (size_t k = 0; k < 3; ++k)
        most = (std::max)(most, std::abs(a[i + k] - b[j + k]));
    return most;
}

// The colour round a spot on the floor, 5 x 5 pixels, and how much it varies.
struct Spot
{
    double rgb[3] = {};
    double grain = 0.0;
    double sum() const
    {
        return rgb[0] + rgb[1] + rgb[2];
    }
};
Spot floorAt(const Picture &picture, float x, float z, const Camera &cam = kLooking)
{
    int px, py;
    pixelOf(cam, x, 0.0f, z, px, py);
    Spot spot;
    double squares = 0.0;
    for (int j = -2; j <= 2; ++j)
        for (int i = -2; i <= 2; ++i)
            for (int k = 0; k < 3; ++k)
            {
                const double v = picture[static_cast<size_t>(((py + j) * kWidth + px + i) * 4 + k)];
                spot.rgb[k] += v / 25.0;
                squares += k == 1 ? v * v / 25.0 : 0.0;
            }
    spot.grain = std::sqrt((std::max)(squares - spot.rgb[1] * spot.rgb[1], 0.0));
    return spot;
}
double redness(const Spot &spot)
{
    return spot.rgb[0] / spot.rgb[1];
}
// How much darker the second is, on average over the picture.
double darkened(const Picture &before, const Picture &after)
{
    double sum = 0.0;
    for (size_t i = 0; i < before.size() && i < after.size(); ++i)
        sum += static_cast<double>(before[i]) - after[i];
    return sum / (kWidth * kHeight * 3.0);
}
int differing(const Picture &a, const Picture &b, int tolerance)
{
    int count = 0;
    for (size_t i = 0; i + 3 < a.size() && i + 3 < b.size(); i += 4)
        count += apart(a, i, b, i) > tolerance;
    return count;
}
} // namespace

int main(int argc, char **argv)
{
    bool require = false, requireValidation = false;
    std::string prefix;
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "--require") == 0)
            require = true;
        else if (std::strcmp(argv[i], "--require-validation") == 0)
            requireValidation = true;
        else if (std::strcmp(argv[i], "--save") == 0 && i + 1 < argc)
            prefix = argv[++i];
    }
    const auto skip = [&](const std::string &why) {
        std::printf("%s: %s\n", require ? "FAILED" : "skipped", why.c_str());
        return require ? 1 : 0;
    };
    if (volkInitialize() != VK_SUCCESS)
        return skip("no Vulkan loader");
    const VulkanProbe::Report probe = VulkanProbe::probe();
    if (probe.chosen < 0)
        return skip(probe.error);
    glfwInitVulkanLoader(vkGetInstanceProcAddr);
    if (!glfwInit())
        return skip("no window system (GLFW)");
    std::string error;
    Run with, without;
    const bool drew = draw(true, with, error);
    if (!drew)
        std::printf("Vulkan: %s\n", error.c_str());
    error.clear();
    const bool drewWithout = draw(false, without, error);
    if (!drewWithout)
        std::printf("Vulkan without ray tracing: %s\n", error.c_str());
    glfwTerminate();
    expect(drew && drewWithout, "Vulkan drew the little world");
    std::printf("Vulkan on %s, validation %s; ray tracing: %s\n", with.info.gpu.c_str(),
                with.info.validation ? "on" : "not installed", with.can ? "yes" : "no");
    if (requireValidation)
        expect(with.info.validation, "the validation layer was on");
    if (with.info.validation)
        expect(with.info.validationErrors + without.info.validationErrors == 0,
               "the validation layer found no errors");
    expect(with.uniformError.empty(), "every uniform was one its shader has");
    if (!drew || !drewWithout)
        return 1;
    if (!prefix.empty())
    {
        save(prefix + "-off.ppm", with.off);
        save(prefix + "-on.ppm", with.on);
        save(prefix + "-moved.ppm", with.moved);
        save(prefix + "-shadows.ppm", with.rayShadows);
        save(prefix + "-few.ppm", with.few);
        save(prefix + "-many.ppm", with.many);
        save(prefix + "-odd.ppm", with.odd);
        save(prefix + "-even.ppm", with.even);
        save(prefix + "-wet-off.ppm", with.wetOff);
        save(prefix + "-wet-on.ppm", with.wetOn);
    }
    expect(!without.can && !without.traced && without.on == without.off &&
               without.off == with.off && without.rayError.empty(),
           "without ray tracing the switch changes nothing");
    if (!with.can)
    {
        expect(!require || with.info.gpu.find("llvmpipe") == std::string::npos,
               "lavapipe traces rays");
        return failures > 0 ? 1 : 0;
    }
    if (!with.rayError.empty())
        std::printf("rays: %s\n", with.rayError.c_str());
    expect(with.traced && !with.tracedOff && with.rayError.empty(),
           "the light is traced when switched on, and only then");
    expect(!with.underReady, "under the water no scene is put together for it");
    expect(with.offAgain == with.off, "switched off again: the same picture as before");
    const double occluded = darkened(with.off, with.occluded[0]),
                 occludedLess = darkened(with.on, with.occluded[1]);
    std::printf("the ambient occlusion takes %.3f, while the light is traced %.3f\n", occluded,
                occludedLess);
    expect(with.occlusion[0] > 0 && with.occlusion[1] == with.occlusion[0] && occludedLess > 0.0 &&
               occludedLess < occluded * 0.75,
           "the ambient occlusion darkens less while it is on");

    const Spot openOff = floorAt(with.off, 6.0f, 18.0f), openOn = floorAt(with.on, 6.0f, 18.0f);
    std::printf("in the open: %.1f %.1f %.1f, traced %.1f %.1f %.1f\n", openOff.rgb[0],
                openOff.rgb[1], openOff.rgb[2], openOn.rgb[0], openOn.rgb[1], openOn.rgb[2]);
    double most = 0.0;
    for (int k = 0; k < 3; ++k)
        most = (std::max)(most, std::fabs(openOn.rgb[k] - openOff.rgb[k]));
    expect(most < 6.0, "out in the open the light is as it was");
    const Spot byWall = floorAt(with.on, -5.0f, -8.0f), further = floorAt(with.on, 0.0f, -8.0f);
    const Spot wallOff = floorAt(with.off, -5.0f, -8.0f);
    std::printf("red against green before the wall: %.3f, 6 units off %.3f, untraced %.3f\n",
                redness(byWall), redness(further), redness(wallOff));
    expect(redness(byWall) > redness(further) + 0.01 && redness(further) > redness(wallOff),
           "the sunlit red wall colours the floor before it, the less the further");
    // (the room's own shadow, on the side towards the camera)
    const Spot shade = floorAt(with.on, 13.4f, -12.0f), shadeOff = floorAt(with.off, 13.4f, -12.0f);
    const Spot shadeOut = floorAt(with.on, 11.4f, -12.0f);
    std::printf("in the room's shadow: %.1f at its foot, %.1f 2 units further, untraced %.1f\n",
                shade.sum(), shadeOut.sum(), shadeOff.sum());
    expect(shade.sum() + 6.0 < shadeOut.sum() && shadeOut.sum() < shadeOff.sum(),
           "a shadow is darkest at the foot of what casts it");
    const Spot room = floorAt(with.on, 19.0f, -9.0f), roomOff = floorAt(with.off, 19.0f, -9.0f);
    const Spot door = floorAt(with.on, 19.0f, -4.0f);
    std::printf("in the room: %.1f, nearer its door %.1f, untraced %.1f; grain in the shadow %.2f, "
                "in the room %.2f\n",
                room.sum(), door.sum(), roomOff.sum(), shadeOut.grain, room.grain);
    expect(room.sum() < door.sum() && room.sum() < roomOff.sum() * 0.75,
           "it is dark in the room, the more the deeper");
    expect(shadeOut.grain < 3.0 && room.grain < 3.0, "the light is smooth");
    const Spot inside = floorAt(with.inside, 11.4f, -12.0f, kInside),
               outside = floorAt(with.outside, 11.4f, -12.0f, kOutside),
               insideOff = floorAt(with.insideOff, 11.4f, -12.0f, kInside);
    std::printf("the same shadow seen from inside the wall: %.1f, from before it %.1f, untraced "
                "%.1f\n",
                inside.sum(), outside.sum(), insideOff.sum());
    expect(std::fabs(inside.sum() - outside.sum()) < 9.0 && inside.sum() + 15.0 < insideOff.sum(),
           "a camera inside a block, which it sees through, finds the light behind it");
    const int fresh = differing(with.moved, with.settled, 8);
    std::printf("the frame after the camera moved: %d pixels unlike those settled there\n", fresh);
    expect(fresh < kWidth * kHeight / 200, "the camera moved: the light from before is still used");
    const int shadows = differing(with.rayShadows, with.off, 24);
    const int lit = differing(with.on, with.off, 4);
    std::printf("traced shadows: %d pixels unlike the maps'; the light changed %d\n", shadows, lit);
    expect(shadows < kWidth * kHeight / 100,
           "the traced shadows with the scene's depth to look at");

    // Path Tracing
    if (!with.averageError.empty())
        std::printf("the average: %s\n", with.averageError.c_str());
    expect(with.averaged == 48 && with.averageError.empty() && with.few == with.fewAgain,
           "the pictures are averaged, and the same ones give the same average");
    std::printf("three pictures after a missing one: %d averaged\n", with.afterGap);
    expect(with.afterGap == 3, "a frame that was not drawn begins the average again, once");
    const Spot openPath = floorAt(with.many, 6.0f, 18.0f),
               wallPath = floorAt(with.many, -5.0f, -8.0f);
    const Spot furtherPath = floorAt(with.many, 0.0f, -8.0f);
    const Spot roomPath = floorAt(with.many, 19.0f, -9.0f),
               doorPath = floorAt(with.many, 19.0f, -4.0f);
    const Spot shadePath = floorAt(with.many, 11.4f, -12.0f),
               shadeFew = floorAt(with.few, 11.4f, -12.0f);
    std::printf(
        "path traced: in the open %.1f %.1f %.1f; red against green %.3f, 6 units off %.3f; "
        "in the room %.1f, nearer its door %.1f; grain in the shadow %.2f, of 4 pictures "
        "%.2f, in the room %.2f\n",
        openPath.rgb[0], openPath.rgb[1], openPath.rgb[2], redness(wallPath), redness(furtherPath),
        roomPath.sum(), doorPath.sum(), shadePath.grain, shadeFew.grain, roomPath.grain);
    most = 0.0;
    for (int k = 0; k < 3; ++k)
        most = (std::max)(most, std::fabs(openPath.rgb[k] - openOff.rgb[k]));
    expect(most < 6.0 && redness(wallPath) > redness(furtherPath) + 0.01 &&
               roomPath.sum() < doorPath.sum() && roomPath.sum() < roomOff.sum() * 0.75,
           "it shows the open as it was, the red floor and the dark room");
    expect(shadePath.grain < 5.0 && shadePath.grain < shadeFew.grain * 0.45,
           "the more pictures the smoother");
    // Edges, the red wall's (left of the room, which is grainy yet): how many
    // neighbours are far apart.
    const auto steps = [](const Picture &picture) {
        int count = 0;
        for (int y = 0; y < kHeight; ++y)
            for (int x = 1; x < kWidth / 2; ++x)
            {
                const size_t i = static_cast<size_t>(y * kWidth + x) * 4;
                count += apart(picture, i, picture, i - 4) > 130;
            }
        return count;
    };
    const int hard = steps(with.on), soft = steps(with.many);
    std::printf("steps from one pixel to the next: %d, averaged %d\n", hard, soft);
    expect(soft * 4 < hard * 3, "its edges are smooth");
    // What is under water, the floor before the red wall and the wall's foot.
    int wetPixels = 0, wetApart = 0;
    const auto look = [&](float x, float y, float z) {
        int px, py;
        pixelOf(kLooking, x, y, z, px, py);
        const size_t at = static_cast<size_t>((py * kWidth + px) * 4);
        ++wetPixels;
        wetApart += apart(with.wetOff, at, with.wetOn, at) > 1;
    };
    for (float z = -24.0f; z < 8.0f; z += 0.25f)
    {
        for (float x = -5.8f; x < -3.0f; x += 0.1f)
            look(x, 0.0f, z);
        for (float y = 0.1f; y < 1.8f; y += 0.1f)
            look(-6.0f, y, z);
    }
    std::printf("under water by the wall: %d of %d spots lit by it; %d pixels in all\n", wetApart,
                wetPixels, differing(with.wetOn, with.wetOff, 4));
    expect(wetPixels > 5000 && wetApart == 0, "what is under water keeps the light it had");
    const Spot oddFoot = floorAt(with.odd, 13.4f, -12.0f),
               evenFoot = floorAt(with.even, 13.4f, -12.0f);
    std::printf(
        "at the shadow's foot, an odd number of pixels wide: %.1f, an even one: %.1f; %d unlike\n",
        oddFoot.sum(), evenFoot.sum(), differing(with.odd, with.even, 12));
    expect(std::fabs(oddFoot.sum() - evenFoot.sum()) < 4.0,
           "a picture an odd number of pixels wide: the light stays where it is");
    return failures > 0 ? 1 : 0;
}

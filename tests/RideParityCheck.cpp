// Step 6 of the move to Vulkan (docs/adr/0022): the track and the train must look the same drawn
// by OpenGL and by Vulkan. A small looping track is drawn from a camera beside the train, lit
// with TrainView's fixed lights (Lighting off), at two moments of the ride, by
//   1. OpenGL, as TrainView draws them (TrackRenderer::draw, TrainModel::draw), and
//   2. Vulkan (VulkanRide, from TrackMesh::triangles and TrainModel::parts, read back with
//      VulkanRenderer::captureNext),
// and the two are compared pixel by pixel. Also checks, without a card, the data both are drawn
// from: MatrixMath::rotation against glRotatef's matrix, the track's triangles (every quad of
// the sleepers, plates and rail strips, the wood first) and the train's parts (whole quads,
// pictures that exist, as many as draw() draws), and replacing the track on the card. Step 10g:
// a third shot with the control points (ControlPoint::draw against VulkanRide::setPoints). Step
// 10h: each part carries its car's sky light (TrainModel::setSkyLight). A fourth shot draws the
// smooth train (TrainModel::setSubdivision, docs/adr/0036).
//
// On Linux CI that is llvmpipe and lavapipe under Xvfb, with the validation layer when it is
// installed. A computer without a Vulkan card, or without a screen, skips the drawing unless
// --require (tests/linux passes it); --require-validation also fails it without the layer.
// --save <prefix> writes <prefix>-opengl-<n>.ppm and -vulkan-<n>.ppm, to look at.
#include "BlockMesh.h"
#include "ControlPointShape.h"
#include "MatrixMath.h"
#include "Track.H"
#include "TrackRenderer.H"
#include "TrainModel.h"
#include "VulkanProbe.h"
#include "VulkanRenderer.h"
#include "VulkanRide.h"

#ifdef _WIN32
#include <windows.h>
#endif
#include <glad/glad.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

namespace
{
const int kWidth = 640, kHeight = 480;
const float kSky[4] = {0.0f, 0.0f, 0.3f, 0.0f}; // TrainView's clear colour, Lighting off
const TrackSplineType kSpline = TRACK_SPLINE_BSPLINE;
// Two moments of the ride: where the train is and how far the riders' animation is. Step 10g:
// the second again with the control points shown (Edit on), the third one selected.
const int kShots = 4;
const float kTrainU[kShots] = {1.3f, 5.5f, 5.5f, 5.5f};
const float kTime[kShots] = {2.5f, 9.9f, 9.9f, 9.9f};
const int kPointsShot = 2, kSelected = 2;
// ... and with the smooth train (TrainModel::setSubdivision, docs/adr/0036)
const int kSmoothShot = 3;
int failures = 0;

void expect(bool ok, const char *what)
{
    std::printf("%s: %s\n", ok ? "ok" : "FAILED", what);
    if (!ok)
        ++failures;
}

// Eight points round a loop of radius 40 that rises and falls three times.
CTrack loopTrack()
{
    CTrack track;
    track.points.clear();
    for (int i = 0; i < 8; ++i)
    {
        const float a = static_cast<float>(i) * 6.2831853f / 8.0f;
        track.points.push_back(ControlPoint(
            Pnt3f(40.0f * std::cos(a), 6.0f + 4.0f * std::sin(3.0f * a), 40.0f * std::sin(a))));
    }
    return track;
}

struct Camera
{
    float projection[16], view[16], viewProjection[16];
};

// From outside the loop and above, looking at the second car: the furnace
// cart, a rider and the track either side in view.
Camera camera(const CTrack &track)
{
    std::vector<float> at;
    TrainModel::vehiclePositions(track, kSpline, at);
    const float centre[3] = {at[3], at[4] + 1.0f, at[5]};
    const float eye[3] = {centre[0] * 1.35f + 3.0f, centre[1] + 7.0f, centre[2] * 1.35f - 4.0f};
    const float up[3] = {0.0f, 1.0f, 0.0f};
    Camera c;
    perspective(50.0f, static_cast<float>(kWidth) / kHeight, 1.0f, 400.0f, c.projection);
    lookAt(eye, centre, up, c.view);
    multiply(c.projection, c.view, c.viewProjection);
    return c;
}

void savePpm(const std::string &path, const std::vector<unsigned char> &rgba)
{
    std::ofstream file(path, std::ios::binary);
    file << "P6\n" << kWidth << " " << kHeight << "\n255\n";
    for (size_t i = 0; i < rgba.size(); i += 4)
        file.write(reinterpret_cast<const char *>(&rgba[i]), 3);
}

// How many pixels differ by more than `tolerance` in a colour channel, and the most any differs.
int differing(const std::vector<unsigned char> &a, const std::vector<unsigned char> &b,
              int tolerance, int &most)
{
    int count = 0;
    most = 0;
    for (size_t i = 0; i + 3 < a.size() && i + 3 < b.size(); i += 4)
    {
        int worst = 0;
        for (int c = 0; c < 3; ++c)
            worst = (std::max)(worst, std::abs(int(a[i + c]) - int(b[i + c])));
        most = (std::max)(most, worst);
        if (worst > tolerance)
            ++count;
    }
    return count;
}

// Pixels that are not the clear colour.
int drawnOn(const std::vector<unsigned char> &rgba)
{
    int count = 0;
    for (size_t i = 0; i + 3 < rgba.size(); i += 4)
        count += !(rgba[i] < 8 && rgba[i + 1] < 8 && rgba[i + 2] > 60 && rgba[i + 2] < 90);
    return count;
}

// TrainView::drawFrame's lights when Lighting is off, set after the camera
// (as TerrainParityCheck sets them).
void fixedLights()
{
    glEnable(GL_COLOR_MATERIAL);
    glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);
    glEnable(GL_LIGHTING);
    glEnable(GL_LIGHT0);
    glEnable(GL_LIGHT1);
    glEnable(GL_LIGHT2);
    const GLfloat position1[] = {0, 1, 1, 0}, position2[] = {1, 0, 0, 0},
                  position3[] = {0, -1, 0, 0};
    const GLfloat yellow[] = {0.5f, 0.5f, .1f, 1.0}, white[] = {1.0f, 1.0f, 1.0f, 1.0};
    const GLfloat blue[] = {.1f, .1f, .3f, 1.0}, gray[] = {.3f, .3f, .3f, 1.0};
    glLightfv(GL_LIGHT0, GL_POSITION, position1);
    glLightfv(GL_LIGHT0, GL_DIFFUSE, white);
    glLightfv(GL_LIGHT0, GL_AMBIENT, gray);
    glLightfv(GL_LIGHT1, GL_POSITION, position2);
    glLightfv(GL_LIGHT1, GL_DIFFUSE, yellow);
    glLightfv(GL_LIGHT2, GL_POSITION, position3);
    glLightfv(GL_LIGHT2, GL_DIFFUSE, blue);
}

std::vector<unsigned char> readBack()
{
    glFinish();
    std::vector<unsigned char> upsideDown(static_cast<size_t>(kWidth) * kHeight * 4), rgba;
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadBuffer(GL_BACK);
    glReadPixels(0, 0, kWidth, kHeight, GL_RGBA, GL_UNSIGNED_BYTE, upsideDown.data());
    rgba.resize(upsideDown.size());
    const size_t row = static_cast<size_t>(kWidth) * 4;
    for (int y = 0; y < kHeight; ++y)
        std::memcpy(&rgba[y * row], &upsideDown[(kHeight - 1 - y) * row], row);
    return rgba;
}

// MatrixMath's rotate (what TrainModel builds the parts' matrices with)
// against OpenGL's own glRotatef, for a few angles and axes, the largest
// difference in any entry.
float rotationDifference()
{
    const float turns[][4] = {
        {30.0f, 0, 0, 1}, {-75.0f, 1, 0, 0}, {120.0f, 0, 1, 0}, {47.0f, 1, 2, -3}};
    float worst = 0.0f;
    glMatrixMode(GL_MODELVIEW);
    for (const auto &t : turns)
    {
        glLoadIdentity();
        glTranslatef(1.0f, -2.0f, 3.0f);
        glRotatef(t[0], t[1], t[2], t[3]);
        float opengl[16], ours[16];
        glGetFloatv(GL_MODELVIEW_MATRIX, opengl);
        translation(1.0f, -2.0f, 3.0f, ours);
        rotate(ours, t[0], t[1], t[2], t[3]);
        for (int k = 0; k < 16; ++k)
            worst = (std::max)(worst, std::fabs(opengl[k] - ours[k]));
    }
    return worst;
}

// OpenGL: the track and the train as TrainView draws them, at each shot.
bool drawOpenGL(CTrack track, std::vector<unsigned char> (&shots)[kShots], float &rotationError,
                std::string &error)
{
    glfwDefaultWindowHints();
    glfwWindowHint(GLFW_DEPTH_BITS, 24);
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    GLFWwindow *window =
        glfwCreateWindow(kWidth, kHeight, "RideParityCheck OpenGL", nullptr, nullptr);
    if (!window)
    {
        error = "no OpenGL window";
        return false;
    }
    glfwMakeContextCurrent(window);
    if (!gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress)) ||
        !GLAD_GL_VERSION_2_0)
    {
        error = "OpenGL 2.0 functions not found";
        glfwDestroyWindow(window);
        return false;
    }
    int width = 0, height = 0;
    glfwGetFramebufferSize(window, &width, &height);
    if (width != kWidth || height != kHeight)
    {
        error =
            "the OpenGL window is not " + std::to_string(kWidth) + "x" + std::to_string(kHeight);
        glfwDestroyWindow(window);
        return false;
    }
    rotationError = rotationDifference();
    GLenum glError = GL_NO_ERROR;
    {
        TrackRenderer rails;
        for (int shot = 0; shot < kShots; ++shot)
        {
            track.trainU = kTrainU[shot];
            const Camera cam = camera(track);
            glViewport(0, 0, kWidth, kHeight);
            glClearColor(kSky[0], kSky[1], kSky[2], kSky[3]);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            glMatrixMode(GL_PROJECTION);
            glLoadMatrixf(cam.projection);
            glMatrixMode(GL_MODELVIEW);
            glLoadMatrixf(cam.view);
            fixedLights();
            TrainModel::setSubdivision(shot == kSmoothShot ? 2 : 0);
            glEnable(GL_DEPTH_TEST);
            rails.draw(track, kSpline, false);
            TrainModel::draw(track, kSpline, false, kTime[shot]);
            // the control points as TrainView::drawStuff() draws them
            if (shot == kPointsShot)
                for (size_t i = 0; i < track.points.size(); ++i)
                {
                    unsigned char colour[3];
                    ControlPointShape::colour(static_cast<int>(i) == kSelected, colour);
                    glColor3ubv(colour);
                    track.points[i].draw();
                }
            shots[shot] = readBack();
        }
        TrainModel::setSubdivision(0);
        glError = glGetError();
        rails.releaseResources();
    }
    TrainModel::releaseTextures();
    glfwMakeContextCurrent(nullptr);
    glfwDestroyWindow(window);
    if (glError != GL_NO_ERROR)
    {
        error = "OpenGL error " + std::to_string(glError);
        return false;
    }
    return true;
}

// Vulkan: a window with no OpenGL, the renderer and VulkanRide, each shot read back.
bool drawVulkan(CTrack track, std::vector<unsigned char> (&shots)[kShots],
                VulkanRenderer::Info &info, int &draws, bool &replaced, std::string &error)
{
    glfwDefaultWindowHints();
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    GLFWwindow *window =
        glfwCreateWindow(kWidth, kHeight, "RideParityCheck Vulkan", nullptr, nullptr);
    if (!window)
    {
        error = "no Vulkan window";
        return false;
    }
    bool ok = false;
    {
        VulkanRenderer renderer;
        VulkanRide ride;
        TrackMesh mesh;
        mesh.update(track, kSpline);
        // The track put on, taken off (an empty mesh) and put on again: the
        // way it is replaced when a control point moves.
        if (renderer.start(window, error) && ride.start(renderer, error) &&
            ride.setTrack(mesh, error) && ride.hasTrack() && ride.setTrack(TrackMesh(), error) &&
            !ride.hasTrack() && ride.setTrack(mesh, error) && ride.hasTrack())
        {
            replaced = true;
            ok = true;
            std::vector<TrainModel::Part> parts, points;
            for (int shot = 0; shot < kShots && ok; ++shot)
            {
                // After the first shot's frames went to the card: the
                // track replaced while frames may still be in flight
                // (setTrack waits for the card first).
                if (shot > 0 && !ride.setTrack(mesh, error))
                {
                    replaced = ok = false;
                    break;
                }
                track.trainU = kTrainU[shot];
                TrainModel::setSubdivision(shot == kSmoothShot ? 2 : 0);
                TrainModel::parts(track, kSpline, kTime[shot], parts);
                ride.setTrain(parts);
                if (shot == kPointsShot)
                    ControlPointShape::parts(track, kSelected, points);
                else
                    points.clear();
                ride.setPoints(points);
                ride.set(camera(track).viewProjection, BlockMesh::basicLights(false));
                if (!renderer.captureNext())
                {
                    error = "the swapchain's pictures cannot be copied from";
                    ok = false;
                    break;
                }
                uint32_t width = 0, height = 0;
                bool got = false;
                for (int i = 0; i < 5 && !got; ++i)
                {
                    if (!renderer.drawFrame(kSky, error, VulkanRenderer::Workload(), {&ride}))
                        break;
                    got = renderer.captured(shots[shot], width, height);
                }
                if (got && (width != static_cast<uint32_t>(kWidth) ||
                            height != static_cast<uint32_t>(kHeight)))
                {
                    error = "the Vulkan picture is " + std::to_string(width) + "x" +
                            std::to_string(height);
                    got = false;
                }
                else if (!got && error.empty())
                    error = "no frame was read back";
                ok = got;
                draws = ride.drawCalls();
            }
        }
        TrainModel::setSubdivision(0);
        ride.stop();
        renderer.stop();
        info = renderer.info();
    }
    glfwDestroyWindow(window);
    return ok;
}
} // namespace

int main(int argc, char **argv)
{
    bool require = false, requireValidation = false;
    std::string save;
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "--require") == 0)
            require = true;
        else if (std::strcmp(argv[i], "--require-validation") == 0)
            requireValidation = true;
        else if (std::strcmp(argv[i], "--save") == 0 && i + 1 < argc)
            save = argv[++i];
    }
    auto skip = [&](const std::string &why) {
        std::printf("%s: %s\n", require ? "FAILED" : "skipped", why.c_str());
        // what was checked before (the data) still counts
        return require || failures > 0 ? 1 : 0;
    };

    // The data both renderers draw from, without OpenGL.
    const CTrack track = loopTrack();
    {
        TrackMesh mesh;
        mesh.update(track, kSpline);
        std::vector<uint32_t> indices;
        int wood = 0;
        mesh.triangles(indices, wood);
        const size_t vertices = mesh.vertices().size();
        const int quads = (mesh.sleeperVertexCount() + mesh.plateVertexCount()) / 4 +
                          TrackMesh::kRailStrips * (mesh.railStripVertexCount() / 2 - 1);
        bool inside = true;
        for (uint32_t index : indices)
            inside = inside && index < vertices;
        std::printf("track: %zu vertices, %zu indices (%d of them wood)\n", vertices,
                    indices.size(), wood);
        expect(vertices > 0 && static_cast<int>(indices.size()) == quads * 6 && inside,
               "the track's triangles cover every quad of its mesh, two triangles each");
        expect(wood == mesh.sleeperVertexCount() / 4 * 6,
               "the sleepers' (wood) triangles come first");

        std::vector<TrainModel::Part> parts;
        TrainModel::parts(track, kSpline, kTime[0], parts);
        const int shapes = static_cast<int>(TrainModel::vertices().size());
        const std::vector<TrainModel::Picture> &pictures = TrainModel::pictures();
        bool whole = !parts.empty();
        for (const TrainModel::Part &part : parts)
            whole = whole && part.first >= 0 && part.count >= 4 && part.count % 4 == 0 &&
                    part.first + part.count <= shapes && part.picture >= -1 &&
                    part.picture < static_cast<int>(pictures.size());
        bool pictured = static_cast<int>(pictures.size()) == TrainModel::kPictureCount;
        for (const TrainModel::Picture &picture : pictures)
            pictured = pictured && picture.width > 0 && picture.height > 0 &&
                       picture.rgba.size() == size_t(picture.width) * picture.height * 4;
        std::printf("train: %zu parts over %d vertices, %zu pictures\n", parts.size(), shapes,
                    pictures.size());
        expect(whole, "every part of the train is whole quads of the shared vertices");
        expect(pictured, "the train's pictures are all there, RGBA");

        // Step 10h: each part carries its car's sky light (setSkyLight), which Vulkan pushes
        // with it as OpenGL's glow() passes it in texture unit 1; 1 (open sky) by default.
        bool open = !parts.empty();
        for (const TrainModel::Part &part : parts)
            open = open && part.sky == 1.0f;
        const float tunnel[TrainModel::PlacementCache::kVehicleCount] = {0.1f, 0.2f, 0.3f,
                                                                         0.4f, 0.5f, 2.0f};
        TrainModel::setSkyLight(tunnel);
        std::vector<TrainModel::Part> dim;
        TrainModel::parts(track, kSpline, kTime[0], dim);
        bool carried = !dim.empty();
        for (const TrainModel::Part &part : dim)
            carried = carried && part.vehicle >= 0 &&
                      part.vehicle < TrainModel::PlacementCache::kVehicleCount &&
                      part.sky == (std::min)(tunnel[part.vehicle], 1.0f);
        const float sky[TrainModel::PlacementCache::kVehicleCount] = {1, 1, 1, 1, 1, 1};
        TrainModel::setSkyLight(sky);
        expect(open && carried, "each part carries its car's sky light (at most 1)");
    }

    if (volkInitialize() != VK_SUCCESS)
        return skip("no Vulkan loader");
    const VulkanProbe::Report probe = VulkanProbe::probe();
    if (probe.chosen < 0)
        return skip(probe.error);
    glfwInitVulkanLoader(vkGetInstanceProcAddr);
    if (!glfwInit())
        return skip("no window system (GLFW)");

    std::vector<unsigned char> opengl[kShots], vk[kShots];
    std::string error;
    float rotationError = 1.0f;
    const bool glDrew = drawOpenGL(track, opengl, rotationError, error);
    if (!glDrew)
        std::printf("OpenGL: %s\n", error.c_str());
    VulkanRenderer::Info info;
    int draws = 0;
    bool replaced = false;
    error.clear();
    const bool vkDrew = drawVulkan(track, vk, info, draws, replaced, error);
    if (!vkDrew)
        std::printf("Vulkan: %s\n", error.c_str());
    glfwTerminate();
    expect(glDrew, "OpenGL drew the ride");
    if (glDrew)
    {
        std::printf("MatrixMath::rotate vs glRotatef: %g at most\n", rotationError);
        expect(rotationError < 1e-5f, "MatrixMath::rotate makes glRotatef's matrix");
    }
    expect(replaced, "VulkanRide's track was replaced, taken off and put back, and replaced again "
                     "after drawing");
    expect(vkDrew, "Vulkan drew the ride");
    std::printf("Vulkan on %s, %s, validation %s; %d draws in the last shot\n", info.gpu.c_str(),
                info.format.c_str(), info.validation ? "on" : "not installed", draws);
    if (requireValidation)
        expect(info.validation, "the validation layer was on");
    if (info.validation)
        expect(info.validationErrors == 0, "the validation layer found no errors");

    for (int shot = 0; shot < kShots; ++shot)
    {
        const std::string n = std::to_string(shot);
        if (!save.empty() && !opengl[shot].empty())
            savePpm(save + "-opengl-" + n + ".ppm", opengl[shot]);
        if (!save.empty() && !vk[shot].empty())
            savePpm(save + "-vulkan-" + n + ".ppm", vk[shot]);
        if (!glDrew || !vkDrew)
            continue;
        const int total = kWidth * kHeight;
        int most = 0;
        const int different = differing(opengl[shot], vk[shot], 2, most);
        const int drawn = drawnOn(opengl[shot]);
        std::printf("shot %d: %d of %d pixels drawn on; OpenGL vs Vulkan: %d differ by more than "
                    "2 (the most %d)\n",
                    shot, drawn, total, different, most);
        char what[96];
        std::snprintf(what, sizeof(what), "shot %d: the track and the train fill the picture",
                      shot);
        expect(drawn * 10 >= total, what);
        std::snprintf(what, sizeof(what), "shot %d: OpenGL and Vulkan drew the same ride", shot);
        expect(different * 200 <= total, what);
    }
    if (glDrew && vkDrew)
    {
        // the points showed, in both (the same moment without them before)
        int most = 0;
        const int glPoints = differing(opengl[kPointsShot - 1], opengl[kPointsShot], 2, most);
        const int vkPoints = differing(vk[kPointsShot - 1], vk[kPointsShot], 2, most);
        std::printf("control points: %d pixels changed in OpenGL, %d in Vulkan\n", glPoints,
                    vkPoints);
        expect(glPoints > 500 && vkPoints > 500, "the control points show, in both");
        // and the smooth train is another picture than the boxes
        const int glSmooth = differing(opengl[kPointsShot - 1], opengl[kSmoothShot], 2, most);
        const int vkSmooth = differing(vk[kPointsShot - 1], vk[kSmoothShot], 2, most);
        std::printf("smooth train: %d pixels changed in OpenGL, %d in Vulkan\n", glSmooth,
                    vkSmooth);
        expect(glSmooth > 500 && vkSmooth > 500, "the smooth train shows, in both");
    }

    std::printf("%s\n", failures == 0 ? "RideParityCheck passed" : "RideParityCheck FAILED");
    return failures == 0 ? 0 : 1;
}

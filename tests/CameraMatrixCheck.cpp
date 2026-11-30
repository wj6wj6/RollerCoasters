// Checks the camera matrices the program now builds itself (MatrixMath.h; step 1 of the move to
// Vulkan) by what they do to points, not by their formulas: the perspective puts the near and
// far planes at depth -1 and 1 and the edge of the field of view at the edge of the picture;
// lookAt puts the eye at the origin and what it looks at straight ahead (-z), with up still up;
// ortho maps its box onto -1..1; rotationX and translation do what glRotatef and glTranslatef
// do; the Vulkan form of a projection turns y over and depth into 0..1. Then the real World
// (ArcBallCam) and Fly (FlyCam) cameras: the point the ball orbits sits straight ahead at the
// camera's distance, and the Fly camera's eye is the origin with the way it faces ahead.
#include "ArcBallCam.H"
#include "FlyCam.H"
#include "TestViewport.h"

#include <cmath>
#include <cstdio>

namespace
{
int failures = 0;

void expect(bool ok, const char *what)
{
    std::printf("%s: %s\n", ok ? "ok" : "FAILED", what);
    if (!ok)
        ++failures;
}

bool near(float a, float b, float tolerance = 1e-4f)
{
    return std::fabs(a - b) <= tolerance * (1.0f + std::fabs(b));
}

// m * (x, y, z, 1), divided by w: where the point lands.
void apply(const float m[16], float x, float y, float z, float out[3], float *w = nullptr)
{
    float r[4];
    for (int row = 0; row < 4; ++row)
        r[row] = m[row] * x + m[4 + row] * y + m[8 + row] * z + m[12 + row];
    for (int i = 0; i < 3; ++i)
        out[i] = r[i] / r[3];
    if (w)
        *w = r[3];
}

bool lands(const float m[16], float x, float y, float z, float ex, float ey, float ez)
{
    float p[3];
    apply(m, x, y, z, p);
    return near(p[0], ex) && near(p[1], ey) && near(p[2], ez);
}
} // namespace

int main()
{
    const float pi = 3.14159265f;

    {
        // 60 degrees from bottom to top, twice as wide as high, 0.5 to 3000 ahead.
        float m[16];
        perspective(60.0f, 2.0f, 0.5f, 3000.0f, m);
        const float t = std::tan(30.0f * pi / 180.0f);
        const float depth10 = -m[10] + m[14] / 10.0f; // depth of anything 10 ahead
        expect(lands(m, 0, 0, -0.5f, 0, 0, -1), "perspective: the near plane is depth -1");
        expect(lands(m, 0, 0, -3000.0f, 0, 0, 1), "perspective: the far plane is depth 1");
        expect(lands(m, 0, 10 * t, -10, 0, 1, depth10) && lands(m, 0, -10 * t, -10, 0, -1, depth10),
               "perspective: the top and bottom of the field of view are y 1 and -1");
        expect(lands(m, 20 * t, 0, -10, 1, 0, depth10),
               "perspective: the picture is aspect times as wide");
        float a[3], b[3], w = 0;
        apply(m, 1, 0, -10, a, &w);
        apply(m, 1, 0, -20, b);
        expect(near(w, 10.0f) && near(b[0], a[0] / 2.0f),
               "perspective: w is the distance ahead, so twice as far looks half as big");
    }

    {
        float m[16];
        const float eye[3] = {10, 5, 3}, at[3] = {10, 5, -7}, up[3] = {0, 1, 0};
        lookAt(eye, at, up, m);
        expect(lands(m, 10, 5, 3, 0, 0, 0), "lookAt: the eye goes to the origin");
        expect(lands(m, 10, 5, -7, 0, 0, -10), "lookAt: what it looks at is straight ahead (-z)");
        expect(lands(m, 10, 6, 3, 0, 1, 0) && lands(m, 11, 5, 3, 1, 0, 0),
               "lookAt: up stays up and the right stays right");

        const float eye2[3] = {0, 0, 0}, at2[3] = {1, 0, 0}, tilted[3] = {0.2f, 1, 0};
        lookAt(eye2, at2, tilted, m);
        float p[3];
        apply(m, 0, 1, 0, p);
        expect(lands(m, 1, 0, 0, 0, 0, -1) && p[1] > 0.0f && near(p[2], 0.0f),
               "lookAt: an up that leans towards the view is straightened");
        float rows = 0;
        for (int r = 0; r < 3; ++r)
            for (int s = 0; s < 3; ++s)
            {
                const float dot = m[r] * m[s] + m[4 + r] * m[4 + s] + m[8 + r] * m[8 + s];
                rows += std::fabs(dot - (r == s ? 1.0f : 0.0f));
            }
        expect(rows < 1e-5f, "lookAt: the camera's axes are at right angles and one long");
    }

    {
        float m[16];
        ortho(-4, 6, -1, 3, 2, 12, m);
        expect(lands(m, -4, -1, -2, -1, -1, -1) && lands(m, 6, 3, -12, 1, 1, 1),
               "ortho: the corners of its box are the corners of -1..1");
        expect(lands(m, 1, 1, -5, 0, 0, -0.4f) && lands(m, 1, 1, -50, 0, 0, 8.6f),
               "ortho: nothing shrinks with distance");
        // The Top view's box runs from 230 in front to 400 behind.
        ortho(-1, 1, -1, 1, 230, -400, m);
        expect(lands(m, 0, 0, -230, 0, 0, -1) && lands(m, 0, 0, 400, 0, 0, 1),
               "ortho: a far plane behind the camera turns depth round (the Top view)");
    }

    {
        float m[16];
        rotationX(-90.0f, m);
        expect(lands(m, 0, 1, 0, 0, 0, -1) && lands(m, 0, 0, 1, 0, 1, 0) &&
                   lands(m, 1, 0, 0, 1, 0, 0),
               "rotationX(-90) turns +y onto -z and +z onto +y, as glRotatef(-90, 1, 0, 0)");
        rotationX(30.0f, m);
        expect(lands(m, 0, 1, 0, 0, std::cos(pi / 6), std::sin(pi / 6)),
               "rotationX turns counter-clockwise looking down the axis");
        float t[16], both[16];
        translation(1, 2, 3, t);
        expect(lands(t, 4, 5, 6, 5, 7, 9), "translation moves every point by the same amount");
        rotationX(90.0f, m);
        multiply(m, t, both);
        expect(lands(both, 0, 0, 0, 1, -3, 2), "multiply(a, b) does b first, then a");
    }

    {
        float gl[16], vk[16];
        perspective(70.0f, 1.5f, 1.0f, 100.0f, gl);
        vulkanFromOpenGL(gl, vk);
        float a[3], b[3];
        apply(gl, 3, 2, -10, a);
        apply(vk, 3, 2, -10, b);
        expect(near(b[0], a[0]) && near(b[1], -a[1]) && near(b[2], (a[2] + 1.0f) / 2.0f),
               "Vulkan form: x the same, y turned over, depth -1..1 squeezed into 0..1");
        expect(lands(vk, 0, 0, -1, 0, 0, 0) && lands(vk, 0, 0, -100, 0, 0, 1),
               "Vulkan form: the near plane is depth 0 and the far plane depth 1");
    }

    TestViewport viewport(800, 400);
    {
        ArcBallCam ball;
        ball.setup(&viewport, 40.0f, 250.0f, 0.4f, -0.3f, 0.0f);
        CameraMatrices camera;
        ball.matrices(camera);
        expect(lands(camera.view, 0, 0, 0, 0, 0, -250),
               "World camera: the point the ball orbits is straight ahead at its distance");
        float p[3];
        apply(camera.projection, 0, 0, -250, p);
        expect(near(p[0], 0) && near(p[1], 0) && p[2] > -1 && p[2] < 1,
               "World camera: that point is in the middle of the picture, between near and far");
        float scale = 0;
        for (int i = 0; i < 3; ++i)
            scale += camera.view[i] * camera.view[i];
        expect(near(scale, 1.0f), "World camera: the view turns without stretching");
    }
    {
        FlyCam fly;
        fly.setup(&viewport, 75.0f);
        fly.setPose(12, 40, -6, 90.0f, 0.0f); // facing +x (positive yaw turns right of -z)
        CameraMatrices camera;
        fly.matrices(camera);
        expect(lands(camera.view, 12, 40, -6, 0, 0, 0), "Fly camera: its eye is the origin");
        expect(lands(camera.view, 22, 40, -6, 0, 0, -10),
               "Fly camera: the way it faces is straight ahead");
        expect(lands(camera.view, 12, 41, -6, 0, 1, 0), "Fly camera: the sky is up");
        float p[3];
        apply(camera.projection, 0, std::tan(37.5f * pi / 180.0f) * 10.0f, -10, p);
        expect(near(p[1], 1.0f), "Fly camera: its field of view reaches the top of the picture");
    }

    std::printf("%s\n", failures == 0 ? "CameraMatrixCheck passed" : "CameraMatrixCheck FAILED");
    return failures == 0 ? 0 : 1;
}

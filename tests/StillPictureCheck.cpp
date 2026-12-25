// When Path Tracing averages its pictures (StillPicture.h, ADR 0037 stage 4): only while nothing
// changes, from the first again after anything did, with a camera that eases to its place taken as
// arrived; and the part of a pixel each picture is moved by: all over the pixel, evenly.
#include "StillPicture.h"

#include "MatrixMath.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace
{
int failures = 0;

void expect(bool ok, const char *what)
{
    std::printf("%s: %s\n", ok ? "ok" : "FAILED", what);
    if (!ok)
        ++failures;
}
} // namespace

int main()
{
    float projection[16], view[16];
    perspective(60.0f, 1.5f, 0.5f, 2000.0f, projection);
    const float eye[3] = {10.0f, 20.0f, 30.0f}, at[3] = {0.0f, 0.0f, 0.0f},
                up[3] = {0.0f, 1.0f, 0.0f};
    lookAt(eye, at, up, view);
    const std::vector<float> rest = {12.0f, 640.0f, 480.0f};
    const int settle = StillPicture::kSettle;

    StillPicture still;
    bool ok = true;
    for (int i = 0; i < settle; ++i)
        ok = ok && still.next(true, projection, view, rest) == 0;
    expect(ok, "nothing is averaged until the picture has stood still for a moment");
    for (int i = 1; i <= 50; ++i)
        ok = ok && still.next(true, projection, view, rest) == i && still.samples() == i;
    expect(ok, "then each frame is one more");

    // a camera easing the last bit, always a little nearer
    float easing[16];
    for (int i = 0; i < 16; ++i)
        easing[i] = view[i];
    easing[12] += StillPicture::kNear * 0.5f;
    expect(still.next(true, projection, easing, rest) == 51 && still.view()[12] == view[12],
           "a camera all but at rest is, and the first one is kept");
    // moving on slowly does not go unseen: it is held against the first
    ok = false;
    for (int i = 0; i < 4; ++i)
    {
        easing[12] += StillPicture::kNear * 0.4f;
        ok = ok || still.next(true, projection, easing, rest) == 0;
    }
    expect(ok, "one that creeps away begins anew");

    const auto settled = [&] {
        still.forget();
        for (int i = 0; i < settle + 3; ++i)
            still.next(true, projection, view, rest);
        return still.samples() == 3;
    };
    ok = settled();
    std::vector<float> other = rest;
    other[0] = 12.5f;
    expect(ok && still.next(true, projection, view, other) == 0, "another hour: from the start");
    ok = settled();
    still.forget();
    expect(ok && still.samples() == 0 && still.next(true, projection, view, rest) == 0,
           "another world: from the start");
    ok = settled();
    expect(ok && still.next(false, projection, view, rest) == 0 && still.samples() == 0 &&
               still.next(true, projection, view, rest) == 0,
           "the time goes on: none, and from the start when it is frozen again");

    // The shifts: within the pixel, their middle its middle, a quarter of
    // them in each quarter of it.
    const int width = 640, height = 480, count = 256;
    int quarter[4] = {};
    double sum[2] = {};
    bool inside = true;
    for (int s = 1; s <= count; ++s)
    {
        float moved[16];
        for (int i = 0; i < 16; ++i)
            moved[i] = projection[i];
        StillPicture::shift(s, width, height, moved);
        // a point before the camera, in pixels
        const float p[4] = {1.0f, 2.0f, -10.0f, 1.0f};
        float a[4] = {}, b[4] = {};
        for (int r = 0; r < 4; ++r)
            for (int c = 0; c < 4; ++c)
            {
                a[r] += projection[c * 4 + r] * p[c];
                b[r] += moved[c * 4 + r] * p[c];
            }
        const float x = (b[0] / b[3] - a[0] / a[3]) * 0.5f * static_cast<float>(width);
        const float y = (b[1] / b[3] - a[1] / a[3]) * 0.5f * static_cast<float>(height);
        inside = inside && std::fabs(x) < 0.502f && std::fabs(y) < 0.502f &&
                 std::fabs(b[2] / b[3] - a[2] / a[3]) < 1e-6f;
        sum[0] += static_cast<double>(x);
        sum[1] += static_cast<double>(y);
        ++quarter[(x > 0.0f ? 1 : 0) + (y > 0.0f ? 2 : 0)];
    }
    for (const int n : quarter)
        inside = inside && std::abs(n - count / 4) <= 6;
    expect(inside && std::fabs(sum[0] / count) < 0.01 && std::fabs(sum[1] / count) < 0.01,
           "the shifts fill the pixel evenly, wherever the point is");

    std::printf("%s\n", failures ? "StillPictureCheck FAILED" : "StillPictureCheck passed");
    return failures ? 1 : 0;
}

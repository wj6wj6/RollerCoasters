#include "TourAudio.h"
#include "TourShow.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

int main()
{
    using Block = std::array<std::int16_t, TourAudio::frames * 2>;
    Block a{}, b{};
    for (double cue : {12.0, 36.12, 41.1, 61.45, 81.2, 93.68, 117.12})
    {
        const double t = TourShow::elapsedAt(cue);
        TourAudio::render(t, a.data());
        TourAudio::render(t + 1, b.data());
        TourAudio::render(t, b.data());
        if (a != b || std::all_of(a.begin(), a.end(), [](int x) { return std::abs(x) < 100; }))
            return 1;
    }
    TourAudio::render(TourShow::elapsedAt(36.12) + 0.05, a.data());
    double left = 0, right = 0;
    for (int i = 0; i < TourAudio::frames; ++i)
    {
        left += std::abs(a[2 * i]);
        right += std::abs(a[2 * i + 1]);
    }
    if (left <= right)
        return 1;
    for (double t : {-1.0, TourShow::elapsedAt(TourShow::duration)})
    {
        TourAudio::render(t, a.data());
        if (a != Block{})
            return 1;
    }
    std::puts("Stereo, replay and tour boundaries passed");
    return 0;
}

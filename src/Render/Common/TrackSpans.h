#pragma once
#include "Frustum.h"
#include <algorithm>
#include <cstdint>
#include <vector>

namespace TrackSpans
{
struct Span
{
    uint32_t first, end;
    float lo[3], hi[3];
};

template <class Vertex>
std::vector<Span> build(const std::vector<Vertex> &vertices, const std::vector<uint32_t> &indices,
                        uint32_t wood, uint32_t plates, uint32_t plateBoxes)
{
    // Bound the actual indexed triangles once at upload. Keep the ordering
    // and both buffers intact for the opening animation and ray tracing.
    std::vector<Span> result;
    const auto spans = [&](uint32_t first, uint32_t end, uint32_t step) {
        while (first < end)
        {
            Span span{first, first + (std::min)(end - first, step), {}, {}};
            for (uint32_t i = first; i < span.end; ++i)
            {
                const auto &p = vertices[indices[i]].position;
                for (int k = 0; k < 3; ++k)
                {
                    if (i == first || p[k] < span.lo[k])
                        span.lo[k] = p[k];
                    if (i == first || p[k] > span.hi[k])
                        span.hi[k] = p[k];
                }
            }
            result.push_back(span);
            first = span.end;
        }
    };
    const uint32_t rails = wood + plates;
    spans(0, wood, 24 * 36);
    spans(wood, rails, 24 * 36 * (std::max)(1u, plateBoxes));
    spans(rails, static_cast<uint32_t>(indices.size()), 96 * 6);
    return result;
}

// Both ends of the requested interval are span boundaries.
template <class Emit>
int visible(const std::vector<Span> &spans, const float glClip[16], uint32_t first, uint32_t end,
            Emit emit)
{
    const Frustum view(glClip);
    int draws = 0;
    uint32_t begin = first, limit = first;
    const auto flush = [&]() {
        if (limit > begin)
        {
            emit(begin, limit - begin);
            ++draws;
            begin = limit;
        }
    };
    for (const auto &span : spans)
    {
        if (span.first >= end)
            break;
        if (span.end <= first || !view.sees(span.lo, span.hi))
            continue;
        if (limit != span.first)
        {
            flush();
            begin = span.first;
        }
        limit = span.end;
    }
    flush();
    return draws;
}

} // namespace TrackSpans

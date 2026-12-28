// The five rides of Dragon Express against the blocks they go through: nothing solid, in no
// world, comes within reach of the train on any way of any fork, both ways of a fork are apart and
// leave the rest of the track as it is, and what is to be photographed stands free.
#include "LandWorld.h"
#include "OceanWorld.h"
#include "QuestCourse.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>

#include "Expect.h"

namespace
{
void expect(bool ok, const std::string &what)
{
    ::expect(ok, what.c_str());
}

constexpr TrackSplineType kSpline = TRACK_SPLINE_BSPLINE;

struct Worlds
{
    OceanWorld sea;
    LandWorld land[kWorldKinds]; // each has one of them
};

void build(Worlds &worlds)
{
    std::vector<std::thread> builders;
    builders.emplace_back([&worlds] {
        std::vector<BlockMesh::PackedChunk> chunks;
        worlds.sea.begin();
        while (!worlds.sea.takePacked(chunks))
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
    });
    for (int kind = 0; kind < kWorldKinds; ++kind)
    {
        // (only the worlds a ride is in)
        bool ridden = false;
        for (int stage = 0; stage < QuestCourse::kStages; ++stage)
            ridden = ridden || QuestCourse::course(stage).world == static_cast<WorldKind>(kind);
        if (ridden)
            builders.emplace_back([&worlds, kind] {
                std::vector<LandWorld::PackedChunk> chunks;
                worlds.land[kind].begin(static_cast<WorldKind>(kind));
                while (!worlds.land[kind].takePacked(static_cast<WorldKind>(kind), 1.0f, chunks))
                    chunks.clear();
            });
    }
    for (std::thread &builder : builders)
        builder.join();
}

bool solidAt(const Worlds &worlds, WorldKind kind, const Pnt3f &p)
{
    return worlds.land[static_cast<int>(kind)].solidAt(kind, p.x, p.y, p.z) ||
           worlds.sea.solidAt(p.x, p.y, p.z);
}

// Three units to either side, from the sleepers to the riders' raised hands.
bool blocked(const Worlds &worlds, WorldKind kind, const Pnt3f &p)
{
    for (const float y : {-0.3f, 2.2f, 4.7f})
    {
        if (solidAt(worlds, kind, Pnt3f(p.x, p.y + y, p.z)))
            return true;
        for (int i = 0; i < 8; ++i)
        {
            const float turn = 0.7853982f * static_cast<float>(i);
            if (solidAt(worlds, kind,
                        Pnt3f(p.x + 3.0f * std::cos(turn), p.y + y, p.z + 3.0f * std::sin(turn))))
                return true;
        }
    }
    return false;
}

float apart(const Pnt3f &a, const Pnt3f &b)
{
    return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) +
                     (a.z - b.z) * (a.z - b.z));
}

void checkStage(const Worlds &worlds, int stage)
{
    const QuestCourse::Course &course = QuestCourse::course(stage);
    CTrack left, right;
    left.points = QuestCourse::points(stage, 0u);
    right.points = QuestCourse::points(stage, ~0u);
    int hits = 0, samples = 0;
    constexpr float kStep = 0.02f; // of a parameter: a unit or two
    for (const CTrack *const track : {&left, &right})
        for (float u = 0.0f; u < static_cast<float>(track->points.size()); u += kStep, ++samples)
        {
            const Pnt3f at = track->evaluatePosition(u, kSpline);
            if (!blocked(worlds, course.world, at))
                continue;
            if (++hits <= 3)
                std::printf("  blocked at %.2f: %.1f %.1f %.1f\n", static_cast<double>(u),
                            static_cast<double>(at.x), static_cast<double>(at.y),
                            static_cast<double>(at.z));
        }
    std::printf("  %-13s %d of %d places blocked\n", course.name, hits, samples);
    expect(hits == 0, std::string(course.name) + ": nothing in the train's way");

    bool same = left.points.size() == right.points.size(), parted = true;
    for (float u = 0.0f; same && u < static_cast<float>(left.points.size()); u += kStep)
    {
        bool within = false;
        for (const QuestCourse::Fork &fork : course.forks)
            within = within || (u > fork.from() - 0.01f && u < fork.to() + 0.01f);
        same = within ||
               apart(left.evaluatePosition(u, kSpline), right.evaluatePosition(u, kSpline)) < 0.01f;
    }
    for (const QuestCourse::Fork &fork : course.forks)
    {
        const float middle = 0.5f * (fork.from() + fork.to());
        parted = parted && apart(left.evaluatePosition(middle, kSpline),
                                 right.evaluatePosition(middle, kSpline)) > 9.0f;
    }
    expect(same, std::string(course.name) + ": the ways only differ between the points");
    expect(parted, std::string(course.name) + ": the ways of each fork are well apart");

    bool free = course.sights.size() == static_cast<size_t>(QuestCourse::kPages);
    for (const QuestCourse::Sight &sight : course.sights)
        free = free && !solidAt(worlds, course.world, sight.at);
    expect(free, std::string(course.name) + ": three things to photograph, none inside a rock");
}
} // namespace

int main()
{
    static Worlds worlds;
    build(worlds);
    // (or the check would prove nothing)
    expect(blocked(worlds, WorldKind::GrandTour, Pnt3f(-150.0f, 30.0f, 60.0f)),
           "the snow mountain is there");
    for (int stage = 0; stage < QuestCourse::kStages; ++stage)
        checkStage(worlds, stage);
    return failures == 0 ? 0 : 1;
}

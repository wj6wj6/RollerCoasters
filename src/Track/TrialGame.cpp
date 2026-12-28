/************************************************************************
     File:        TrialGame.cpp

     Comment:     See TrialGame.h.

*************************************************************************/

#include "TrialGame.h"

#include <algorithm>
#include <math.h>
#include <sstream>
#include <stdio.h>

#include "CanyonShape.h"
#include "TrainModel.h"

namespace
{

const float kPi = 3.14159265f;

// The station's four points lie this far from its middle along the track.
const float kStationAt[TrialGame::kStationPoints] = {-18.0f, -6.0f, 6.0f, 18.0f};
// The train's front waits this far before the middle, and is let go this far
// beyond it.
const float kWaitAt = -6.0f, kLetGoAt = 9.0f;
// The last of a stretch, where the next station's brakes have the train.
const float kBrakes = 12.0f;
// How near a crystal a rider's head must pass.
const float kReach = 6.0f;
const float kHead = 3.5f; // above the rails

// Each trial's crystals, and a track that takes them all under par: found
// by trying many near a first guess, so they leave some room to every limit.
// A place along a trial's stretch: how far along (0 to 1), how far from the
// middle of the island, how high.
struct Spot
{
    float along, radius, height;
};

struct Setting
{
    TrialGame::Trial trial;
    std::vector<Spot> crystals, solution;
};

const std::vector<Setting> &settings()
{
    static const std::vector<Setting> all = {
        {{"First Drop", "A butte stands on the straight way down.",
          "Turn before the rock, then ease out of the drop.", 10.0f, 6, 185.0f},
         {{0.50f, 137.0f, 43.0f}, {0.74f, 160.0f, 33.0f}},
         {{0.21f, 152.0f, 47.0f},
          {0.37f, 142.0f, 42.0f},
          {0.60f, 138.0f, 38.0f},
          {0.71f, 159.0f, 31.0f}}},
        {{"Over the Wall", "No way round this one: go over it.",
          "Height costs speed. Too low hits, too sharp flies off.", 44.0f, 6, 198.0f},
         {{0.50f, 168.0f, 52.0f}, {0.77f, 166.0f, 24.0f}},
         {{0.24f, 166.0f, 23.0f},
          {0.47f, 165.0f, 53.0f},
          {0.64f, 166.0f, 49.0f},
          {0.76f, 166.0f, 22.0f}}},
        {{"Switchback", "Two cliffs, one from each side.",
          "Climb first: slow trains take tight bends.", 40.0f, 7, 202.0f},
         {{0.34f, 185.0f, 44.0f}, {0.51f, 165.0f, 51.0f}, {0.68f, 147.0f, 53.0f}},
         {{0.32f, 184.0f, 37.0f},
          {0.45f, 181.0f, 51.0f},
          {0.53f, 164.0f, 51.0f},
          {0.64f, 152.0f, 51.0f},
          {0.71f, 150.0f, 47.0f}}},
        {{"Mouse Hole", "The only gap is down at the foot of the wall.",
          "A deep dive needs a round bottom: 4.5 g is the limit.", 10.0f, 7, 190.0f},
         {{0.34f, 161.0f, 29.0f}, {0.52f, 165.0f, 11.0f}, {0.75f, 162.0f, 26.0f}},
         {{0.31f, 162.0f, 26.0f},
          {0.35f, 160.0f, 22.0f},
          {0.51f, 163.0f, 6.0f},
          {0.69f, 165.0f, 19.0f},
          {0.79f, 162.0f, 25.0f}}},
        {{"Thread the Needle", "Up through the window, then under the bridge.",
          "Shape the top like a thrown ball and it will hold.", 38.0f, 7, 189.0f},
         {{0.36f, 164.0f, 51.0f}, {0.53f, 172.0f, 45.0f}, {0.72f, 160.0f, 30.0f}},
         {{0.19f, 165.0f, 37.0f},
          {0.34f, 162.0f, 48.0f},
          {0.50f, 174.0f, 44.0f},
          {0.67f, 163.0f, 25.0f},
          {0.79f, 163.0f, 33.0f}}},
        {{"Long Way Home", "Over the ridge, round the crag, up to the top.",
          "Spend speed on height, but keep enough to arrive.", 44.0f, 8, 196.0f},
         {{0.30f, 166.0f, 56.0f},
          {0.46f, 154.0f, 69.0f},
          {0.62f, 138.0f, 72.0f},
          {0.82f, 160.0f, 64.0f}},
         {{0.19f, 166.0f, 42.0f},
          {0.31f, 165.0f, 56.0f},
          {0.47f, 154.0f, 66.0f},
          {0.65f, 135.0f, 73.0f},
          {0.82f, 161.0f, 68.0f}}},
    };
    return all;
}

Pnt3f placeOf(int number, const Spot &spot)
{
    const float a = CanyonShape::angleAlong(number, spot.along);
    return Pnt3f(cosf(a) * spot.radius, spot.height, sinf(a) * spot.radius);
}

std::vector<ControlPoint> pointsOf(int number, const std::vector<Spot> &spots)
{
    std::vector<ControlPoint> out;
    for (const Spot &spot : spots)
        out.emplace_back(placeOf(number, spot));
    return out;
}

float apart(const Pnt3f &a, const Pnt3f &b)
{
    const float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
    return sqrtf(x * x + y * y + z * z);
}

bool rock(float x, float y, float z)
{
    return CanyonShape::rockAt(x, y, z);
}

} // namespace

const TrialGame::Trial &TrialGame::trial(int number)
{
    return settings()[static_cast<size_t>(number)].trial;
}

TrialGame::TrialGame() : m_records(static_cast<size_t>(kTrials))
{
    placeCrystals();
}

//************************************************************************
//
// * The circuit
//========================================================================
Pnt3f TrialGame::stationForward(int number)
{
    const float a = CanyonShape::stationAngle(number);
    return Pnt3f(-sinf(a), 0.0f, cosf(a));
}

Pnt3f TrialGame::stationPosition(int number)
{
    const float a = CanyonShape::stationAngle(number);
    return Pnt3f(cosf(a) * CanyonShape::kRingRadius, CanyonShape::stationHeight(number),
                 sinf(a) * CanyonShape::kRingRadius);
}

std::vector<ControlPoint> TrialGame::draft(int number)
{
    // evenly round the ring and evenly down or up: through whatever is there
    std::vector<Spot> spots;
    const float from = CanyonShape::stationHeight(number),
                to = CanyonShape::stationHeight(number + 1);
    for (const float along : {0.26f, 0.42f, 0.58f, 0.74f})
        spots.push_back(Spot{along, CanyonShape::kRingRadius, from + (to - from) * along});
    return pointsOf(number, spots);
}

std::vector<ControlPoint> TrialGame::solution(int number)
{
    return pointsOf(number, settings()[static_cast<size_t>(number)].solution);
}

std::vector<ControlPoint> TrialGame::laid(int number) const
{
    const Record &record = m_records[static_cast<size_t>(number)];
    return record.points.empty() ? draft(number) : record.points;
}

void TrialGame::compose(CTrack &track) const
{
    track.points.clear();
    for (int section = 0; section < kTrials; ++section)
    {
        const Pnt3f middle = stationPosition(section), way = stationForward(section);
        for (const float at : kStationAt)
            track.points.emplace_back(
                Pnt3f(middle.x + way.x * at, middle.y, middle.z + way.z * at));
        for (const ControlPoint &point : laid(section))
            track.points.push_back(point);
    }
    track.trainU = stationParameter(track, m_number);
}

int TrialGame::firstPointOf(int number) const
{
    int first = kStationPoints;
    for (int section = 0; section < number; ++section)
        first += kStationPoints + static_cast<int>(laid(section).size());
    return first;
}

int TrialGame::firstPoint() const
{
    return firstPointOf(m_number);
}

int TrialGame::pointCount(const CTrack &track) const
{
    // (the other stretches are as they were laid; this one is what is left)
    int others = kTrials * kStationPoints;
    for (int section = 0; section < kTrials; ++section)
        if (section != m_number)
            others += static_cast<int>(laid(section).size());
    return static_cast<int>(track.points.size()) - others;
}

bool TrialGame::movable(const CTrack &track, int point) const
{
    const int first = firstPoint();
    return building() && point >= first && point < first + pointCount(track);
}

bool TrialGame::mayInsert(const CTrack &track, int before, std::string &why) const
{
    const int first = firstPoint(), count = pointCount(track);
    if (!building() || before < first || before > first + count)
        why = "Add points between the two stations";
    else if (count >= trial(m_number).maxPoints)
        why = "All " + std::to_string(count) + " points are laid: move or delete one";
    else
        return true;
    return false;
}

bool TrialGame::mayRemove(const CTrack &track, int point, std::string &why) const
{
    if (!movable(track, point))
        why = "The stations stay where they are";
    else if (pointCount(track) <= kMinPoints)
        why = "At least " + std::to_string(kMinPoints) + " points have to stay";
    else
        return true;
    return false;
}

Pnt3f TrialGame::held(const Pnt3f &position) const
{
    float radius = sqrtf(position.x * position.x + position.z * position.z);
    const float middle = CanyonShape::angleAlong(m_number, 0.5f);
    float off = radius > 1.0f ? atan2f(position.z, position.x) - middle : 0.0f;
    off -= 2.0f * kPi * floorf(off / (2.0f * kPi) + 0.5f);
    // (clear of the stations' own points, the outermost of which is there)
    const float most = 0.5f * (CanyonShape::stationAngle(1) - CanyonShape::stationAngle(0)) -
                       atan2f(kStationAt[kStationPoints - 1] + 2.0f, CanyonShape::kRingRadius);
    off = (std::max)(-most, (std::min)(most, off));
    radius = (std::max)(CanyonShape::kInnerRadius, (std::min)(CanyonShape::kOuterRadius, radius));
    return Pnt3f(cosf(middle + off) * radius, (std::max)(3.0f, (std::min)(120.0f, position.y)),
                 sinf(middle + off) * radius);
}

float TrialGame::stationParameter(const CTrack &track, int number)
{
    // the points are the stations' and the player's by turns: found by where
    // they are, so any circuit of this game will do. (Half way between a
    // station's two middle points the curve is at its middle; the train's
    // front waits kWaitAt from it, a point's distance back.)
    const Pnt3f middle = stationPosition(number), way = stationForward(number);
    const auto station = [&](size_t i) { // all of it, not a point laid close to its first
        for (size_t k = 0; k < static_cast<size_t>(kStationPoints); ++k)
        {
            const float at = kStationAt[k];
            const Pnt3f place(middle.x + way.x * at, middle.y, middle.z + way.z * at);
            if (apart(track.points[i + k].pos, place) >= 0.5f)
                return false;
        }
        return true;
    };
    for (size_t i = 0; i + static_cast<size_t>(kStationPoints) <= track.points.size(); ++i)
        if (station(i))
            return static_cast<float>(i) + 1.0f;
    return 0.0f;
}

void TrialGame::enter(int number, CTrack &track)
{
    m_number = (std::max)(0, (std::min)(kTrials - 1, number));
    m_phase = Phase::Build;
    m_hasTrace = false;
    m_wreck.clear();
    placeCrystals();
    compose(track);
    m_looked.clear(); // another stretch, though the circuit may be the same
    look(track);
}

void TrialGame::restart(CTrack &track)
{
    m_records[static_cast<size_t>(m_number)].points.clear();
    enter(m_number, track);
}

//************************************************************************
//
// * Building
//========================================================================
RidePhysics::Course TrialGame::stretch(const CTrack &track, int number) const
{
    // From where the train waits to where it waits in the next station
    const float from = stationParameter(track, number);
    const float period = static_cast<float>(track.points.size());
    float to = stationParameter(track, (number + 1) % kTrials);
    if (to < from)
        to += period;
    RidePhysics::Course course = RidePhysics::courseOf(track, kSpline, from, to, rock);
    course.start = 0.0f;
    course.launched = kLetGoAt - kWaitAt;
    course.finish = course.length() - kBrakes;
    return course;
}

void TrialGame::look(const CTrack &track)
{
    bool same = m_looked.size() == track.points.size();
    for (size_t i = 0; same && i < m_looked.size(); ++i)
        same = m_looked[i].x == track.points[i].pos.x && m_looked[i].y == track.points[i].pos.y &&
               m_looked[i].z == track.points[i].pos.z;
    if (same)
        return;
    m_looked.clear();
    for (const ControlPoint &point : track.points)
        m_looked.push_back(point.pos);
    m_course = stretch(track, m_number);
    m_hasTrace = false;
    // the stretch as it is laid now is the one to come back to
    if (building())
    {
        const int first = firstPoint(), count = pointCount(track);
        if (count >= kMinPoints && first + count <= static_cast<int>(track.points.size()))
            m_records[static_cast<size_t>(m_number)].points.assign(
                track.points.begin() + first, track.points.begin() + first + count);
    }
}

bool TrialGame::blocked() const
{
    return std::any_of(m_course.samples.begin(), m_course.samples.end(),
                       [](const RidePhysics::Sample &s) { return s.blocked; });
}

void TrialGame::placeCrystals()
{
    m_crystals.clear();
    for (const Spot &spot : settings()[static_cast<size_t>(m_number)].crystals)
        m_crystals.push_back(Crystal{placeOf(m_number, spot), false});
}

int TrialGame::crystalsTaken() const
{
    return static_cast<int>(std::count_if(m_crystals.begin(), m_crystals.end(),
                                          [](const Crystal &c) { return c.taken; }));
}

int TrialGame::stars() const
{
    int all = 0;
    for (const Record &record : m_records)
        all += record.stars();
    return all;
}

//************************************************************************
//
// * Riding
//========================================================================
void TrialGame::startRide(CTrack &track, int number, float entry)
{
    m_section = number;
    m_ride.begin(
        stretch(track, number), trial(number).launch, TrainModel::PlacementCache::kVehicleCount,
        TrainModel::length() / static_cast<float>(TrainModel::PlacementCache::kVehicleCount - 1),
        entry);
    m_wreck.clear();
    m_since = 0.0f;
    track.trainU = m_ride.parameter();
}

void TrialGame::launch(CTrack &track)
{
    look(track);
    placeCrystals();
    m_phase = Phase::Ride;
    m_lap = false;
    m_hasTrace = true;
    m_earnedShort = m_earnedCrystals = false;
    startRide(track, m_number);
}

bool TrialGame::lapOpen() const
{
    return std::all_of(m_records.begin(), m_records.end(),
                       [](const Record &record) { return record.passed; });
}

void TrialGame::launchLap(CTrack &track)
{
    look(track);
    m_crystals.clear();
    m_phase = Phase::Lap;
    m_lap = true;
    m_hasTrace = false;
    startRide(track, 0);
}

void TrialGame::rebuild(CTrack &track)
{
    m_phase = Phase::Build;
    m_wreck.clear();
    placeCrystals();
    track.trainU = stationParameter(track, m_number);
}

void TrialGame::takeCrystals(const CTrack &track)
{
    if (m_phase != Phase::Ride)
        return;
    std::vector<float> cars;
    TrainModel::vehiclePositions(track, kSpline, cars);
    for (Crystal &crystal : m_crystals)
        for (size_t i = 0; i + 2 < cars.size(); i += 3)
            if (apart(crystal.position, Pnt3f(cars[i], cars[i + 1] + kHead, cars[i + 2])) < kReach)
                crystal.taken = true;
}

void TrialGame::decide(CTrack &track)
{
    using RidePhysics::Outcome;
    const Outcome outcome = m_ride.outcome();
    if (outcome == Outcome::Arrived)
    {
        if (m_phase == Phase::Lap)
        {
            if (m_section + 1 == kTrials)
                m_phase = Phase::LapDone;
            return; // (advance() takes it on through the station)
        }
        m_phase = Phase::Passed;
        m_earnedShort = m_course.length() <= trial(m_number).par;
        m_earnedCrystals = crystalsTaken() == static_cast<int>(m_crystals.size());
        Record &record = m_records[static_cast<size_t>(m_number)];
        record.passed = true;
        record.short_ = record.short_ || m_earnedShort;
        record.crystals = record.crystals || m_earnedCrystals;
        return;
    }
    m_phase = Phase::Failed;
    if (outcome == Outcome::RolledBack)
        return; // it stays on the rails
    std::vector<RidePhysics::Wreck::Frame> cars;
    float side = 0.0f;
    const float spacing =
        TrainModel::length() / static_cast<float>(TrainModel::PlacementCache::kVehicleCount - 1);
    for (int car = 0; car < TrainModel::PlacementCache::kVehicleCount; ++car)
    {
        const RidePhysics::Sample s =
            m_ride.course().at(m_ride.distance() - static_cast<float>(car) * spacing);
        cars.push_back({s.side.x, s.side.y, s.side.z, 0.0f, s.up.x, s.up.y, s.up.z, 0.0f,
                        s.forward.x, s.forward.y, s.forward.z, 0.0f, s.position.x, s.position.y,
                        s.position.z, 1.0f});
        if (car == m_ride.failedCar())
            side = s.bend.x * s.side.x + s.bend.y * s.side.y + s.bend.z * s.side.z;
    }
    m_wreck.begin(cars, m_ride.speed(), outcome, side);
}

void TrialGame::advance(float seconds, CTrack &track)
{
    seconds = (std::min)(seconds, 0.1f); // (a hitch is no reason to jump)
    if (riding())
    {
        // in small pieces, so no crystal is passed between two of them
        while (seconds > 0.0f && riding())
        {
            const float piece = (std::min)(seconds, 1.0f / 60.0f);
            seconds -= piece;
            if (m_ride.outcome() == RidePhysics::Outcome::Arrived)
            {
                // the lap: through the station, which launches it again
                if (m_ride.glide(piece, false))
                    startRide(track, m_section + 1, m_ride.speed());
                track.trainU = m_ride.parameter();
                continue;
            }
            m_ride.advance(piece);
            track.trainU = m_ride.parameter();
            takeCrystals(track);
            if (m_ride.outcome() != RidePhysics::Outcome::Riding)
                decide(track);
        }
        return;
    }
    if (m_phase == Phase::Build)
        return;
    m_since += seconds;
    if (m_ride.outcome() == RidePhysics::Outcome::Arrived)
    {
        m_ride.glide(seconds, true);
        track.trainU = m_ride.parameter();
    }
    if (m_wreck.active() && m_since < 12.0f)
        m_wreck.advance(seconds, rock);
}

const char *TrialGame::reason() const
{
    switch (m_ride.outcome())
    {
    case RidePhysics::Outcome::RolledBack:
        return "TOO SLOW: ROLLED BACK";
    case RidePhysics::Outcome::Flew:
        return "FLEW OFF THE CREST";
    case RidePhysics::Outcome::Crushed:
        return "CRUSHED IN THE DIP";
    case RidePhysics::Outcome::Tipped:
        return "TIPPED OVER IN THE BEND";
    case RidePhysics::Outcome::HitRock:
        return "HIT THE ROCK";
    default:
        return "";
    }
}

std::string TrialGame::advice() const
{
    char text[96] = "";
    const double speed = static_cast<double>(m_ride.speed());
    switch (m_ride.outcome())
    {
    case RidePhysics::Outcome::RolledBack:
        return "Lower the hill, or drop further before it.";
    case RidePhysics::Outcome::Flew:
        snprintf(text, sizeof(text), "%.1f g at speed %.0f: make the crest rounder or higher.",
                 static_cast<double>(m_ride.vertical()), speed);
        break;
    case RidePhysics::Outcome::Crushed:
        snprintf(text, sizeof(text), "%.1f g at speed %.0f: pull out of the dive more gently.",
                 static_cast<double>(m_ride.vertical()), speed);
        break;
    case RidePhysics::Outcome::Tipped:
        snprintf(text, sizeof(text), "%.1f g sideways at speed %.0f: turn wider, or higher up.",
                 fabs(static_cast<double>(m_ride.lateral())), speed);
        break;
    case RidePhysics::Outcome::HitRock:
        return "Red track runs into rock: lead it round, over or through.";
    default:
        break;
    }
    return text;
}

//************************************************************************
//
// * The records as text
//========================================================================
std::string TrialGame::write() const
{
    std::ostringstream out;
    out << "# Track trials: trial, passed, short, crystals, points, then x y z of each\n";
    for (int i = 0; i < kTrials; ++i)
    {
        const Record &r = record(i);
        out << i + 1 << ' ' << r.passed << ' ' << r.short_ << ' ' << r.crystals << ' '
            << r.points.size();
        for (const ControlPoint &p : r.points)
            out << ' ' << p.pos.x << ' ' << p.pos.y << ' ' << p.pos.z;
        out << '\n';
    }
    return out.str();
}

void TrialGame::read(const std::string &text)
{
    std::istringstream lines(text);
    std::string line;
    const int here = m_number;
    while (std::getline(lines, line))
    {
        std::istringstream in(line);
        int number = 0, passed = 0, isShort = 0, crystals = 0, count = 0;
        if (!(in >> number >> passed >> isShort >> crystals >> count) || number < 1 ||
            number > kTrials)
            continue;
        Record r;
        r.passed = passed == 1;
        r.short_ = r.passed && isShort == 1;
        r.crystals = r.passed && crystals == 1;
        bool good = count >= kMinPoints && count <= trial(number - 1).maxPoints;
        m_number = number - 1; // (held() asks which stretch)
        for (int i = 0; good && i < count; ++i)
        {
            float p[3];
            good = static_cast<bool>(in >> p[0] >> p[1] >> p[2]);
            if (good)
                r.points.emplace_back(held(Pnt3f(p[0], p[1], p[2])));
        }
        if (!good)
            r.points.clear();
        if (r.passed && r.points.empty())
            r = Record(); // (a lap needs the track it was passed with)
        m_records[static_cast<size_t>(number - 1)] = r;
    }
    m_number = here;
}

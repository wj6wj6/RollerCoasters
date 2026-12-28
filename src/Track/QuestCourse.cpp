/************************************************************************
     File:        QuestCourse.cpp

     Comment:     See QuestCourse.h.

*************************************************************************/

#include "QuestCourse.h"

#include "GrandTour.h"

namespace
{
using QuestCourse::Course;
using QuestCourse::Fork;
using QuestCourse::Sight;
using QuestCourse::Sign;
using QuestCourse::Subject;

struct Point
{
    float x, y, z;
};

constexpr Point kMeadow[] = {
    {-34.0f, 14.0f, -262.0f},  {-86.0f, 18.0f, -262.0f},  {-138.0f, 40.0f, -260.0f},
    {-188.0f, 66.0f, -256.0f}, {-232.0f, 82.0f, -245.0f}, {-268.0f, 64.0f, -215.0f},
    {-284.0f, 28.0f, -170.0f}, {-276.0f, 12.0f, -120.0f}, {-240.0f, 32.0f, -84.0f},
    {-190.0f, 58.0f, -76.0f},  {-140.0f, 56.0f, -86.0f},  {-100.0f, 40.0f, -110.0f},
    {-80.0f, 20.0f, -152.0f},  {-88.0f, 30.0f, -196.0f},  {-112.0f, 56.0f, -236.0f},
    {-146.0f, 52.0f, -286.0f}, {-160.0f, 22.0f, -334.0f}, {-140.0f, 8.0f, -380.0f},
    {-94.0f, 14.0f, -406.0f},  {-46.0f, 44.0f, -402.0f},  {-6.0f, 64.0f, -376.0f},
    {36.0f, 46.0f, -346.0f},   {82.0f, 14.0f, -338.0f},   {130.0f, 12.0f, -330.0f},
    {172.0f, 38.0f, -312.0f},  {194.0f, 76.0f, -272.0f},  {184.0f, 98.0f, -228.0f},
    {144.0f, 100.0f, -200.0f}, {100.0f, 90.0f, -206.0f},  {64.0f, 74.0f, -236.0f},
    {54.0f, 58.0f, -278.0f},   {74.0f, 46.0f, -318.0f},   {114.0f, 38.0f, -334.0f},
    {148.0f, 32.0f, -312.0f},  {152.0f, 28.0f, -280.0f},  {116.0f, 26.0f, -264.0f},
    {70.0f, 24.0f, -262.0f},   {18.0f, 16.0f, -262.0f}};
constexpr Point kMeadowOther1[] = {
    {-255.5f, 46.0f, -53.7f}, {-189.3f, 72.0f, -42.0f}, {-128.0f, 70.0f, -54.2f}};
constexpr Point kMeadowOther2[] = {{-172.0f, 56.0f, -324.0f},
                                   {-172.0f, 78.0f, -374.0f},
                                   {-120.0f, 62.0f, -420.0f},
                                   {-56.0f, 26.0f, -430.0f},
                                   {-4.0f, 34.0f, -396.0f}};
constexpr Point kMeadowOther3[] = {
    {84.4f, 96.0f, -171.3f}, {32.0f, 80.0f, -215.5f}, {16.3f, 64.0f, -282.6f}};
constexpr Point kCanyon[] = {
    {95.1f, 14.0f, 140.9f},   {63.7f, 24.0f, 157.6f},    {29.9f, 48.0f, 169.4f},
    {-6.0f, 70.0f, 171.9f},   {-44.5f, 70.0f, 166.1f},   {-80.7f, 74.0f, 151.9f},
    {-110.6f, 90.0f, 131.8f}, {-134.0f, 102.0f, 104.7f}, {-151.0f, 108.0f, 73.6f},
    {-161.1f, 74.0f, 40.2f},  {-167.9f, 16.0f, 5.9f},    {-167.4f, 52.0f, -29.5f},
    {-159.5f, 84.0f, -64.4f}, {-140.9f, 82.0f, -95.1f},  {-116.7f, 38.0f, -120.8f},
    {-89.0f, 12.0f, -142.5f}, {-58.1f, 42.0f, -159.7f},  {-26.9f, 86.0f, -169.9f},
    {-0.0f, 84.0f, -174.0f},  {26.9f, 96.0f, -169.9f},   {57.5f, 82.0f, -157.9f},
    {90.1f, 46.0f, -144.2f},  {122.3f, 64.0f, -126.6f},  {159.2f, 98.0f, -107.4f},
    {198.8f, 102.0f, -84.4f}, {231.7f, 58.0f, -45.0f},   {246.0f, 22.0f, 0.0f},
    {238.0f, 32.0f, 44.0f},   {204.0f, 72.0f, 76.0f},    {160.0f, 102.0f, 72.0f},
    {112.0f, 112.0f, 50.0f},  {60.0f, 106.0f, 36.0f},    {6.0f, 108.0f, 30.0f},
    {-46.0f, 104.0f, 24.0f},  {-94.0f, 100.0f, 6.0f},    {-116.0f, 100.0f, -32.0f},
    {-90.0f, 102.0f, -68.0f}, {-38.0f, 108.0f, -72.0f},  {16.0f, 112.0f, -60.0f},
    {68.0f, 106.0f, -46.0f},  {116.0f, 78.0f, -30.0f},   {158.0f, 36.0f, -2.0f},
    {190.0f, 14.0f, 40.0f},   {200.0f, 26.0f, 88.0f},    {178.0f, 40.0f, 132.0f},
    {140.0f, 18.0f, 148.0f}};
constexpr Point kCanyonOther1[] = {
    {-4.5f, 70.0f, 137.9f}, {-35.7f, 70.0f, 133.3f}, {-65.0f, 74.0f, 121.7f}};
constexpr Point kCanyonOther2[] = {{-0.0f, 80.0f, -134.0f},
                                   {16.1f, 92.0f, -131.4f},
                                   {42.4f, 78.0f, -120.8f},
                                   {72.7f, 42.0f, -108.1f}};
constexpr Point kCanyonOther3[] = {{100.5f, 122.0f, 82.0f},
                                   {53.7f, 116.0f, 69.4f},
                                   {2.2f, 118.0f, 63.8f},
                                   {-53.9f, 114.0f, 57.1f}};
constexpr Point kReefOther1[] = {
    {414.8f, -9.0f, -29.8f}, {522.0f, -15.0f, -71.0f}, {604.0f, -12.5f, 42.5f}};
constexpr Point kReefOther2[] = {
    {125.0f, -19.0f, 424.0f}, {-30.7f, -19.0f, 424.0f}, {-188.1f, -18.0f, 429.1f}};
constexpr Point kVolcano[] = {
    {-70.0f, 14.0f, 284.0f},   {-118.0f, 20.0f, 280.0f}, {-164.0f, 44.0f, 262.0f},
    {-206.0f, 70.0f, 232.0f},  {-240.0f, 90.0f, 190.0f}, {-252.0f, 110.0f, 140.0f},
    {-248.0f, 130.0f, 90.0f},  {-232.0f, 150.0f, 40.0f}, {-200.0f, 168.0f, 2.0f},
    {-158.0f, 184.0f, -10.0f}, {-122.0f, 196.0f, 10.0f}, {-104.0f, 200.0f, 46.0f},
    {-88.0f, 184.0f, 76.0f},   {-56.0f, 138.0f, 92.0f},  {-20.0f, 90.0f, 92.0f},
    {12.0f, 92.0f, 82.0f},     {44.0f, 50.0f, 98.0f},    {50.0f, 12.0f, 142.0f},
    {32.0f, 8.0f, 196.0f},     {28.0f, 14.0f, 244.0f},   {44.0f, 40.0f, 290.0f},
    {90.0f, 72.0f, 312.0f},    {144.0f, 102.0f, 302.0f}, {184.0f, 122.0f, 262.0f},
    {190.0f, 124.0f, 210.0f},  {168.0f, 112.0f, 168.0f}, {140.0f, 100.0f, 140.0f},
    {108.0f, 102.0f, 106.0f},  {98.0f, 96.0f, 60.0f},    {126.0f, 66.0f, 24.0f},
    {180.0f, 46.0f, 20.0f},    {232.0f, 24.0f, 30.0f},   {272.0f, 16.0f, 14.0f},
    {288.0f, 40.0f, -34.0f},   {276.0f, 82.0f, -88.0f},  {238.0f, 100.0f, -120.0f},
    {196.0f, 102.0f, -126.0f}, {150.0f, 96.0f, -116.0f}, {112.0f, 66.0f, -60.0f},
    {70.0f, 58.0f, -20.0f},    {24.0f, 64.0f, -6.0f},    {-14.0f, 62.0f, 26.0f},
    {-24.0f, 68.0f, 70.0f},    {-22.0f, 80.0f, 118.0f},  {-14.0f, 90.0f, 170.0f},
    {-6.0f, 94.0f, 222.0f},    {-6.0f, 70.0f, 266.0f},   {-26.0f, 34.0f, 290.0f}};
constexpr Point kVolcanoOther1[] = {
    {-270.4f, 98.0f, 205.2f}, {-285.9f, 118.0f, 142.7f}, {-281.3f, 138.0f, 83.3f}};
constexpr Point kVolcanoOther2[] = {
    {15.9f, 50.0f, 315.6f}, {85.5f, 82.0f, 349.7f}, {161.8f, 112.0f, 335.5f}};
constexpr Point kVolcanoOther3[] = {{197.5f, 112.0f, -92.0f},
                                    {171.0f, 106.0f, -89.3f},
                                    {138.1f, 76.0f, -38.2f},
                                    {87.8f, 68.0f, 9.0f}};
constexpr Point kSea[] = {
    {-40.0f, 14.0f, 300.0f},   {-90.0f, 16.0f, 304.0f},   {-140.0f, 36.0f, 306.0f},
    {-190.0f, 66.0f, 300.0f},  {-238.0f, 84.0f, 282.0f},  {-276.0f, 58.0f, 250.0f},
    {-300.0f, 20.0f, 204.0f},  {-308.0f, 12.0f, 154.0f},  {-306.0f, 34.0f, 104.0f},
    {-300.0f, 66.0f, 54.0f},   {-304.0f, 52.0f, 2.0f},    {-312.0f, 18.0f, -50.0f},
    {-310.0f, 12.0f, -102.0f}, {-298.0f, 40.0f, -154.0f}, {-282.0f, 72.0f, -206.0f},
    {-250.0f, 60.0f, -254.0f}, {-204.0f, 24.0f, -288.0f}, {-152.0f, 12.0f, -302.0f},
    {-100.0f, 32.0f, -304.0f}, {-50.0f, 62.0f, -298.0f},  {0.0f, 50.0f, -296.0f},
    {50.0f, 18.0f, -300.0f},   {100.0f, 14.0f, -304.0f},  {150.0f, 44.0f, -298.0f},
    {196.0f, 80.0f, -276.0f},  {234.0f, 92.0f, -242.0f},  {262.0f, 74.0f, -200.0f},
    {282.0f, 34.0f, -154.0f},  {296.0f, 12.0f, -104.0f},  {306.0f, 30.0f, -52.0f},
    {312.0f, 64.0f, 0.0f},     {310.0f, 56.0f, 52.0f},    {304.0f, 20.0f, 104.0f},
    {298.0f, 12.0f, 154.0f},   {284.0f, 38.0f, 206.0f},   {258.0f, 74.0f, 254.0f},
    {214.0f, 70.0f, 288.0f},   {164.0f, 30.0f, 304.0f},   {112.0f, 12.0f, 306.0f},
    {60.0f, 12.0f, 300.0f},    {10.0f, 12.0f, 298.0f}};
constexpr Point kSeaOther1[] = {
    {-265.8f, 20.0f, 192.6f}, {-272.1f, 12.0f, 151.8f}, {-270.1f, 34.0f, 106.9f}};
constexpr Point kSeaOther2[] = {
    {-188.2f, 24.0f, -255.7f}, {-146.5f, 12.0f, -266.4f}, {-101.4f, 32.0f, -268.0f}};
constexpr Point kSeaOther3[] = {
    {293.6f, 74.0f, -217.2f}, {315.9f, 34.0f, -166.0f}, {331.0f, 12.0f, -112.2f}};
constexpr Point kSeaOther4[] = {
    {285.4f, 74.0f, 277.4f}, {230.9f, 70.0f, 319.8f}, {170.3f, 30.0f, 339.5f}};

template <size_t count> std::vector<Pnt3f> list(const Point (&from)[count])
{
    std::vector<Pnt3f> out;
    for (const Point &p : from)
        out.push_back(Pnt3f(p.x, p.y, p.z));
    return out;
}

template <size_t count>
Fork fork(int first, const Point (&other)[count], bool otherLeft, Sign left, Sign right)
{
    Fork f;
    f.first = first;
    f.other = list(other);
    f.otherLeft = otherLeft;
    f.left = left;
    f.right = right;
    return f;
}

Sight sight(Subject subject, const Point &at, float towardX, float towardZ, float radius, float u)
{
    Sight s;
    s.subject = subject;
    s.at = Pnt3f(at.x, at.y, at.z);
    s.towardX = towardX;
    s.towardZ = towardZ;
    s.radius = radius;
    s.u = u;
    return s;
}

// A whole round, from one end of the station to the other.
void round(Course &course, std::vector<Pnt3f> points)
{
    course.points = std::move(points);
    course.from = 0.3f;
    course.to = static_cast<float>(course.points.size()) - 0.5f;
}

Course meadow()
{
    Course c;
    c.name = "Windmill Bay";
    c.line = "A dragon is after the sun. Follow it!";
    c.hour = 9.5f;
    round(c, list(kMeadow));
    c.forks = {fork(8, kMeadowOther1, false, Sign::Danger, Sign::Danger),
               fork(16, kMeadowOther2, true, Sign::Speed, Sign::Camera),
               fork(28, kMeadowOther3, true, Sign::Camera, Sign::Bow)};
    c.sights = {sight(Subject::Balloon, {-150, 64, -128}, -1, 1, 7, 9.5f),
                sight(Subject::Raft, {-104, 3.5f, -352}, -1, -1, 6, 16.5f),
                sight(Subject::Chicken, {118, 82, -168}, 1, -1, 7, 27.0f)};
    c.stars[0] = 1500;
    c.stars[1] = 4000;
    c.layout = 73u;
    return c;
}

Course canyon()
{
    Course c;
    c.name = "Red Canyon";
    c.line = "Its shadow went over the canyon.";
    c.world = WorldKind::Canyon;
    c.hour = 15.0f;
    round(c, list(kCanyon));
    c.forks = {fork(3, kCanyonOther1, false, Sign::Danger, Sign::Danger),
               fork(18, kCanyonOther2, false, Sign::Camera, Sign::Bow),
               fork(30, kCanyonOther3, true, Sign::Danger, Sign::Danger)};
    c.sights = {sight(Subject::Miner, {-176, 69, -104}, -1, 1, 6, 12.0f),
                sight(Subject::Engine, {112, 9, -122}, -1, -1, 8, 21.0f),
                sight(Subject::Eagle, {4, 134, -6}, 1, 1, 7, 31.5f)};
    c.stars[0] = 3000;
    c.stars[1] = 7500;
    c.layout = 188u;
    return c;
}

Course reef()
{
    Course c;
    c.name = "The Deep";
    c.line = "It dived. So do we!";
    c.hour = 13.0f;
    // the Grand Tour's way under the sea, as far as the crystal cave
    for (int i = 0; i < GrandTour::kDemoCount; ++i)
        c.points.push_back(Pnt3f(GrandTour::trackPoint(i, 0), GrandTour::trackPoint(i, 1),
                                 GrandTour::trackPoint(i, 2)));
    c.from = 1.0f;
    c.to = 17.0f;
    c.slowest = 33.0f;
    c.forks = {fork(4, kReefOther1, true, Sign::Camera, Sign::Bow),
               fork(11, kReefOther2, false, Sign::Danger, Sign::Danger)};
    c.sights = {sight(Subject::Turtle, {500, -10, -20}, -1, 0, 7, 4.6f),
                sight(Subject::Chest, {505, -27, 375}, 1, -1, 6, 8.2f),
                sight(Subject::Whale, {-10, -20, 398}, 1, 0, 11, 11.8f)};
    c.stars[0] = 2000;
    c.stars[1] = 4800;
    c.layout = 94u;
    return c;
}

Course volcano()
{
    Course c;
    c.name = "Snow and Fire";
    c.line = "Up the mountain, to its nest.";
    c.hour = 17.6f;
    round(c, list(kVolcano));
    c.forks = {fork(4, kVolcanoOther1, true, Sign::Danger, Sign::Danger),
               fork(20, kVolcanoOther2, false, Sign::Bow, Sign::Speed),
               fork(36, kVolcanoOther3, true, Sign::Danger, Sign::Danger)};
    c.sights = {sight(Subject::Yeti, {-83, 118, 70}, -1, -1, 8, 11.5f),
                sight(Subject::Nest, {145, 78, 145}, 1, 1, 7, 25.0f),
                sight(Subject::Shadow, {250, 88, -70}, 1, 1, 9, 33.5f)};
    c.stars[0] = 3800;
    c.stars[1] = 7800;
    c.layout = 384u;
    return c;
}

Course sea()
{
    Course c;
    c.name = "Last Light";
    c.line = "Beat the dragon, or it stays night!";
    c.hour = 21.5f;
    round(c, list(kSea));
    c.slowest = 24.0f;
    c.forks = {fork(6, kSeaOther1, false, Sign::Danger, Sign::Danger),
               fork(16, kSeaOther2, false, Sign::Danger, Sign::Danger),
               fork(26, kSeaOther3, true, Sign::Danger, Sign::Danger),
               fork(35, kSeaOther4, true, Sign::Danger, Sign::Danger)};
    c.sights = {sight(Subject::Ship, {-150, 8, 345}, 1, 0, 9, 1.5f),
                sight(Subject::Lighthouse, {-345, 14, -90}, 1, 0, 12, 11.2f),
                sight(Subject::Leap, {115, 0, -340}, 1, 0, 10, 21.5f)};
    c.stars[0] = 11000;
    c.stars[1] = 13800;
    c.layout = 355u;
    return c;
}
} // namespace

const char *QuestCourse::name(Subject subject)
{
    static const char *const names[] = {"Balloon",    "Raft party",  "Giant chicken", "Eagle",
                                        "Old engine", "Miner",       "Sea turtle",    "Treasure",
                                        "Whale",      "Yeti",        "Eggs",          "The dragon",
                                        "Lighthouse", "Pirate ship", "Night whale"};
    return names[static_cast<int>(subject)];
}

const Course &QuestCourse::course(int stage)
{
    static const std::vector<Course> all = {meadow(), canyon(), reef(), volcano(), sea()};
    return all[static_cast<size_t>(stage)];
}

std::vector<ControlPoint> QuestCourse::points(int stage, unsigned int ways)
{
    const Course &c = course(stage);
    std::vector<Pnt3f> at = c.points;
    for (size_t i = 0; i < c.forks.size(); ++i)
    {
        const Fork &f = c.forks[i];
        const bool right = (ways >> i & 1u) != 0;
        if (right == f.otherLeft)
            continue; // (the way the track itself goes)
        for (size_t k = 0; k < f.other.size(); ++k)
            at[(static_cast<size_t>(f.first) + k) % at.size()] = f.other[k];
    }
    std::vector<ControlPoint> out;
    for (const Pnt3f &p : at)
        out.push_back(ControlPoint(p));
    return out;
}

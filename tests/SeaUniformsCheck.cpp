// SeaUniforms (docs/adr/0040), without a card: each of SeaGlsl's programs is given every uniform
// its shaders have, once, with as many numbers as it holds, and nothing they do not have. So a
// uniform added to a shader and forgotten in SeaUniforms fails here by name. (In the program
// itself it would only stay 0: OpenGL and Vulkan are given their numbers by the same functions,
// so they would be wrong alike, and SeaParityCheck would pass.) Also the rules worked out there
// for both: what the water mirrors, and the water on land never seen from below.
#include "MatrixMath.h"
#include "SeaGlsl.h"
#include "SeaPlan.h"
#include "SeaUniforms.h"

#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace
{
int failures = 0;

void fail(const std::string &what)
{
    std::printf("FAIL: %s\n", what.c_str());
    ++failures;
}

// Keeps what it is given, by name.
class Record final : public SeaUniforms::Setter
{
  public:
    void floats(const char *name, const float *values, int count) const override
    {
        if (integers.count(name) > 0 ||
            !numbers.emplace(name, std::vector<float>(values, values + count)).second)
            twice.push_back(name);
    }
    void integer(const char *name, int value) const override
    {
        if (numbers.count(name) > 0 || !integers.emplace(name, value).second)
            twice.push_back(name);
    }
    mutable std::map<std::string, std::vector<float>> numbers;
    mutable std::map<std::string, int> integers;
    mutable std::vector<std::string> twice;
};

int floatsIn(const std::string &type)
{
    return type == "float"  ? 1
           : type == "vec2" ? 2
           : type == "vec3" ? 3
           : type == "vec4" ? 4
           : type == "mat4" ? 16
                            : 0;
}

SeaUniforms::Frame frameOf(bool orthographic, bool underwater)
{
    float projection[16], view[16];
    identity(projection);
    projection[11] = orthographic ? 0.0f : -1.0f;
    projection[15] = orthographic ? 1.0f : 0.0f;
    projection[14] = orthographic ? 0.0f : -0.2f;
    identity(view);
    view[13] = underwater ? 5.0f : -5.0f; // (the eye at y -5 or 5)
    return SeaUniforms::frame(SkyState(), projection, view, 640, 480, 3.0f, -1.0f, underwater);
}

void checkProgram(const char *name, SeaGlsl::Program program,
                  const std::function<void(const SeaUniforms::Setter &)> &fill)
{
    const SeaGlsl::Port port = SeaGlsl::port(program);
    Record given;
    fill(given);
    for (const std::string &uniform : given.twice)
        fail(std::string(name) + ": " + uniform + " is set twice");
    for (const SeaGlsl::Member &m : port.block)
    {
        // (OpenGL's own; VulkanSea sets them)
        if (m.name == "glProjectionMatrix" || m.name == "glModelViewMatrix")
            continue;
        const int floats = floatsIn(m.type) * m.count;
        if (floats == 0 && ((m.type != "int" && m.type != "bool") || m.count != 1))
        {
            fail(std::string(name) + ": " + m.name + " is a " + m.type +
                 " no Setter can give (floats, or one int)");
            continue;
        }
        const auto numbers = given.numbers.find(m.name);
        if (floats > 0 ? numbers == given.numbers.end() : given.integers.count(m.name) == 0)
            fail(std::string(name) + ": " + m.name + " is not set");
        else if (floats > 0 && numbers->second.size() != static_cast<size_t>(floats))
            fail(std::string(name) + ": " + m.name + " is given " +
                 std::to_string(numbers->second.size()) + " floats, not " + std::to_string(floats));
    }
    for (const auto &n : given.numbers)
        if (!port.member(n.first))
            fail(std::string(name) + ": the shaders have no " + n.first);
    for (const auto &n : given.integers)
        if (!port.member(n.first))
            fail(std::string(name) + ": the shaders have no " + n.first);
}
} // namespace

int main()
{
    using SeaGlsl::Program;
    using SeaUniforms::Along;
    using SeaUniforms::Points;
    using SeaUniforms::Setter;
    const SeaUniforms::Frame above = frameOf(false, false);
    const SeaUniforms::Frame below = frameOf(false, true);
    const SunLight::Plan plan;
    const RenderPlan::Clouds clouds;

    checkProgram("Sky", Program::Sky, [&](const Setter &to) {
        SeaUniforms::sky(to, above.sky, above.projection, above.view, above.time, clouds);
    });
    checkProgram("Water", Program::Water, [&](const Setter &to) {
        SeaUniforms::water(to, above, plan, SeaUniforms::Water());
        SeaUniforms::waterGrid(to, 1.0f, 2.0f);
        SeaUniforms::waves(to, WaterWaves::surfaceUniforms(0, 0.5f, 256, 0.0f, 0.0f));
    });
    checkProgram("Tonemap", Program::Tonemap, [&](const Setter &to) {
        SeaUniforms::composite(to, above, true, SeaPlan::GodRays());
    });
    checkProgram("ShaftMap", Program::ShaftMap,
                 [&](const Setter &to) { SeaUniforms::shaftMap(to, below, false); });
    checkProgram("Shafts", Program::Shafts, [&](const Setter &to) {
        SeaUniforms::shafts(to, below, plan, true, true, RenderPlan::Underwater());
    });
    checkProgram("ShaftBlur", Program::ShaftBlur, [&](const Setter &to) {
        SeaUniforms::depthBlur(to, below, 1.0f, 320, 240, Along::Across);
    });
    checkProgram("Underwater", Program::Underwater,
                 [&](const Setter &to) { SeaUniforms::fog(to, below); });
    checkProgram("Particles", Program::Particles,
                 [&](const Setter &to) { SeaUniforms::particles(to, below, Points::Specks); });
    checkProgram("Bright", Program::Bright,
                 [&](const Setter &to) { SeaUniforms::bright(to, above); });
    checkProgram("Blur", Program::Blur,
                 [&](const Setter &to) { SeaUniforms::blur(to, 1.0f, 320, 240, Along::Down); });
    checkProgram("Murk", Program::Murk, [&](const Setter &to) { SeaUniforms::murk(to, above); });
    checkProgram("Rays", Program::Rays,
                 [&](const Setter &to) { SeaUniforms::godRays(to, SeaPlan::GodRays()); });
    checkProgram("Ssao", Program::Ssao,
                 [&](const Setter &to) { SeaUniforms::ssao(to, above, RenderPlan::Ssao()); });
    checkProgram("AoApply", Program::AoApply, [&](const Setter &to) {
        SeaUniforms::aoApply(to, 320, 240, SeaPlan::kAoStrength);
    });
    checkProgram("Wet", Program::Wet, [&](const Setter &to) {
        SeaUniforms::wetGround(to, above, 1.0f, 1.0f, true, clouds);
    });
    checkProgram("Materials", Program::Materials,
                 [&](const Setter &to) { SeaUniforms::materials(to, above, plan); });

    // The same eye depth gives the same grade when diving, resurfacing or seeking.
    const auto gradeAt = [&](float depth, bool dive = false) {
        auto frame = below;
        frame.sky.tourDive = dive;
        frame.invView[13] = frame.waterLevel - depth;
        Record given;
        SeaUniforms::composite(given, frame, false, SeaPlan::GodRays());
        return given.numbers;
    };
    if (gradeAt(0).at("uEntry")[0] != 0 || gradeAt(-1, true).at("uEntry")[0] != 0 ||
        gradeAt(2, true).at("uEntry")[0] != 1 ||
        std::fabs(gradeAt(0.55f, true).at("uEntry")[0] - 0.5f) > 1e-5f)
        fail("dive lens follows camera depth only at the reef entrance");
    const auto air = gradeAt(0), sea = gradeAt(3), middle = gradeAt(1.5f);
    if (above.underwaterGrade() != 0 || air.at("uUnder")[0] != 0 || sea.at("uUnder")[0] != 1 ||
        gradeAt(5) != sea || gradeAt(0) != air || gradeAt(0.75f).at("uUnder")[0] != 0.15625f)
        fail("waterline grade endpoints and smoothstep");
    for (const char *name : {"uExposure", "uVibrance", "uUnder"})
        if (std::fabs(middle.at(name)[0] - (air.at(name)[0] + sea.at(name)[0]) * 0.5f) > 1e-5f)
            fail("waterline grade midpoint");

    // What the water mirrors, and from which side it is seen.
    const auto flag = [&](const SeaUniforms::Frame &frame, const SeaUniforms::Water &water,
                          const char *name) {
        Record given;
        SeaUniforms::water(given, frame, plan, water);
        return given.integers[name] != 0;
    };
    SeaUniforms::Water water;
    water.traced = true;
    if (!flag(above, water, "uSsrOn"))
        fail("the sea traces what is on screen");
    if (flag(frameOf(true, false), water, "uSsrOn"))
        fail("the Top camera's sea traces nothing");
    if (!flag(below, water, "uUnder"))
        fail("the sea is seen from below under the water");
    water.mirrored = true;
    if (!flag(above, water, "uPlanarOn"))
        fail("the sea reads the mirrored picture");
    water.skyMapped = true;
    if (flag(above, water, "uSsrOn") || !flag(above, water, "uSkyOnly"))
        fail("Reflect: Sky wins over the tracing");
    if (flag(above, water, "uPlanarOn"))
        fail("Reflect: Sky reads no mirrored picture");
    water.island = true;
    if (flag(below, water, "uUnder") || !flag(below, water, "uIsland"))
        fail("the water on land is never seen from below");

    if (failures == 0)
        std::printf("SeaUniformsCheck passed\n");
    return failures == 0 ? 0 : 1;
}

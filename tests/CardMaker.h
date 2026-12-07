// For the parity checks (SunParityCheck, SeaParityCheck, SceneryParityCheck):
// which maker's card (or which software renderer) a renderer's name is, so a
// run can tell when OpenGL and Vulkan drew on two different cards (a laptop
// with two, where each API picks its own) and allow them 2% rather than 1%.
#pragma once

#include <cctype>
#include <string>

inline std::string cardMaker(std::string name)
{
    for (char &c : name)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    const char *const makers[][2] = {
        {"nvidia", "nvidia"}, {"geforce", "nvidia"}, {"radeon", "amd"},   {"radv", "amd"},
        {"amd", "amd"},       {"intel", "intel"},    {"llvmpipe", "cpu"}, {"lavapipe", "cpu"}};
    for (const auto &m : makers)
        if (name.find(m[0]) != std::string::npos)
            return m[1];
    return name;
}

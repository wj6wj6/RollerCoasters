/************************************************************************
     File:        SavedOptions.h

     Comment:     The settings kept from one run to the next in
                  data/options.txt, one "name:value" a line as a block
                  game's options.txt. For now only which renderer draws
                  (Options > Lighting > Renderer); the keys have their own
                  file (KeyBinds.h).

                  Lines this version does not know are kept as they are,
                  so a newer version's settings survive a run of an older
                  one. Not a file yet (the first run): the defaults.

*************************************************************************/
#pragma once

#include <string>
#include <vector>

#include "AppControl.h"

struct SavedOptions
{
    static constexpr const char *kFile = "data/options.txt";

    // Vulkan (the default since step 10 of ADR 0022: it draws everything
    // OpenGL does, faster), or OpenGL. The command line's --renderer goes
    // first; a Vulkan that cannot start or stops drawing saves OpenGL
    // (main.cpp).
    AppControl::Renderer renderer = AppControl::Renderer::Vulkan;

    std::string save() const;
    void load(const std::string &text);
    bool loadFile(const std::string &path = kFile); // false when there is no file
    bool saveFile(const std::string &path = kFile) const;

  private:
    std::vector<std::string> m_otherLines; // lines this version does not know
};

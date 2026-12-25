/************************************************************************
     File:        SavedOptions.h

     Comment:     The settings kept from one run to the next in
                  data/options.txt, one "name:value" a line as a block
                  game's options.txt: which renderer draws, the Video
                  Settings (GraphicsSettings: the preset and its details)
                  and the frame-rate cap (Max FPS). The keys have their
                  own file (KeyBinds.h), the special materials' numbers
                  too (Materials.h).

                  Lines this version does not know are kept as they are,
                  so a newer version's settings survive a run of an older
                  one. Not a file yet (the first run): the defaults.

*************************************************************************/
#pragma once

#include <string>
#include <vector>

#include "AppControl.h"
#include "FramePacer.h"
#include "GraphicsSettings.h"

struct SavedOptions
{
    static constexpr const char *kFile = "data/options.txt";

    // Vulkan (the default since step 10 of ADR 0022: it draws everything
    // OpenGL does, faster), or OpenGL. The command line's --renderer goes
    // first; a Vulkan that cannot start or stops drawing saves OpenGL
    // (main.cpp).
    AppControl::Renderer renderer = AppControl::Renderer::Vulkan;
    // Options > Video Settings. The checks (--screenshot, --benchmark) do
    // not use them: they start from the defaults (High) unless told.
    GraphicsSettings graphics;
    // the file had the Video Settings: false on the first run, and when
    // only a version before them wrote it (main picks the preset then)
    bool graphicsSaved = false;
    // Frames a second at most while the scene keeps moving, as
    // "maxFps:60"; 0 ("maxFps:display") is the screen's rate (FramePacer).
    int maxFps = FramePacer::kDefault;

    std::string save() const;
    void load(const std::string &text);
    bool loadFile(const std::string &path = kFile); // false when there is no file
    bool saveFile(const std::string &path = kFile) const;

  private:
    std::vector<std::string> m_otherLines; // lines this version does not know
};

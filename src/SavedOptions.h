/************************************************************************
     File:        SavedOptions.h

     Comment:     The settings kept from one run to the next in
                  data/options.txt, one "name:value" a line as a block
                  game's options.txt: which renderer draws (Options >
                  Lighting > Renderer) and the frame-rate cap (Max FPS);
                  the keys have their own file (KeyBinds.h).

                  Lines this version does not know are kept as they are,
                  so a newer version's settings survive a run of an older
                  one. Not a file yet (the first run): the defaults.

*************************************************************************/
#pragma once

#include <string>
#include <vector>

#include "AppControl.h"
#include "FramePacer.h"

struct SavedOptions
{
    static constexpr const char *kFile = "data/options.txt";

    // OpenGL, or Vulkan (the preview until it can draw the world). The
    // command line's --renderer goes first (main.cpp).
    AppControl::Renderer renderer = AppControl::Renderer::OpenGL;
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

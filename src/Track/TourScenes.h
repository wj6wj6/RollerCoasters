/************************************************************************
     File:        TourScenes.h

     Comment:     The show along the Grand Tour (Auto Ride), scene by scene: each
                  function adds its boxes for the moment `t` of the show
                  (TourShow.h's seconds) to the sea life's. The dragon is in
                  TourDragon.cpp, the particles in TourSparks.cpp, the glass
                  gallery in TourGallery.cpp, the pictures in TourAtlas.cpp, the
                  light that leads the train in TourStory.cpp, the rest in
                  TourScenes.cpp.

*************************************************************************/
#pragma once

#include <array>
#include <vector>

#include "CaveLayout.h"
#include "SeaCreatures.h"
#include "SeaLife.h"
#include "TexturePack.h"

namespace TourShow
{

// Use the creature cube net for one solid block. The game world is Y-up,
// so +Y (the third tile on row zero) is the lid. Side labels face out.
SeaCreatures::Picture tntPicture(const TexturePack::Pack *pack);

SeaCreatures::Picture tourAtlas();

// Local -Z faces the train. The head leads the dive, then banks past the rider.
// Calm, it keeps its mouth closed.
void flyDragon(Sea::Life &life, float age, bool calm = false);

using ScenePoint = std::array<float, 3>;

// World-space triangles for the fine shadow map, independent of camera and FPS.
std::vector<ScenePoint> dragonShadow(float t);

void pathFrame(Sea::Life &life, const ScenePoint &p, const ScenePoint &q, bool pitch);

void mineChase(Sea::Life &life, float t, int tnt, int cart);

void tourArch(Sea::Life &life, float t);

void tourWhale(Sea::Life &life, float t);

void tourHall(Sea::Life &life, float t);

// Asymmetric geodes along the tunnel walls lead into the breakable seam.
void tourTunnel(Sea::Life &life, float t, const Sea::CaveLayout &cave);

// White spray thrown out from both rails and bubbles left behind below
// the surface. Each droplet has its own launch time in world space.
void tourSpray(Sea::Life &life, float t);

enum class BurstShape
{
    Ball,
    Star,
    Fan
};

// One firework: when and where it opens, in world space, so the reflections
// and the passenger view stay in sync. `colour` is a StoryColour.
struct Shell
{
    float time, x, y, z, radius;
    int colour;
    BurstShape shape;
};
constexpr int shellCount = 19;
Shell tourShell(int k);

void tourSparks(Sea::Life &life, float t);

// Cutout glass uses the same two-sided alpha test as fish fins. Repeat the
// glints on each tile of the unfolded box, leaving most texels transparent.
SeaCreatures::Picture galleryGlass();

void gallery(Sea::Life &life, float t, const std::vector<SeaCreatures::Picture> *pictures,
             const Sea::CaveLayout &cave);

} // namespace TourShow

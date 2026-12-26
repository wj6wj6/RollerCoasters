/************************************************************************
     File:        SeaTextures.h

     Comment:     The sea floor's pictures, one for each block and plant: the ones
                  drawn here and what a texture pack has in their place.

*************************************************************************/
#pragma once

#include <vector>

#include "PixelArt.h"
#include "TexturePack.h"

namespace Sea
{

// What each texture slot is made of, for the light shader (Materials.h).
const std::vector<float> &oceanMaterials();

// The built-in picture of each texture slot.
PixelArt::Image builtInPicture(int t);

// The block pictures of a texture pack that stand for each texture slot,
// best first, as in TexturePack.cpp's table ("name@colour" for a block that
// stands in, tinted). Empty: the built-in picture stays.
const char *packBlocks(int t, TexturePack::Pack::Use &use);

} // namespace Sea

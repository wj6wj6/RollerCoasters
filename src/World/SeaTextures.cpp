/************************************************************************
     File:        SeaTextures.cpp

     Comment:     The sea floor's pictures. The blocks share the island's 32 x 32
                  textures (LandTextures); the plants are 16 x 16 and drawn here,
                  texel by texel. See SeaTextures.h.

*************************************************************************/

#include <math.h>
#include <stdlib.h>
#include <vector>

#include "SeaTextures.h"
#include "LandTextures.h"
#include "Materials.h"
#include "PixelArt.h"
#include "SeaGrid.h"
#include "TexturePack.h"

namespace Sea
{

using PixelArt::hash;
using PixelArt::Image;
using PixelArt::set;

namespace
{
const int S = PixelArt::kSize;
} // namespace

const std::vector<float> &oceanMaterials()
{
    static const std::vector<float> tags = [] {
        using namespace Materials;
        std::vector<float> t(kTextureCount, 0.0f);
        t[GOLD] = tag(Gold);
        t[CRYSTAL] = tag(Gem);
        t[LANTERN] = tag(Glass);
        t[PRISMARINE] = tag(Prismarine);
        t[DARK_PRISMARINE] = tag(Prismarine);
        t[static_cast<size_t>(plantTexture(CRYSTAL_SPIKE))] = tag(Gem);
        return t;
    }();
    return tags;
}

namespace
{
int shadeOf(int x, int y, unsigned int seed, int range)
{
    return static_cast<int>(hash(x, y, seed) % static_cast<unsigned int>(2 * range + 1)) - range;
}

// Line of texels, for the plant shapes.
void line(Image &p, int x0, int y0, int x1, int y1, int r, int g, int b)
{
    const int steps = abs(x1 - x0) > abs(y1 - y0) ? abs(x1 - x0) : abs(y1 - y0);
    for (int i = 0; i <= steps; ++i)
    {
        const float t = steps == 0 ? 0.0f : static_cast<float>(i) / static_cast<float>(steps);
        const int x = x0 + static_cast<int>(floorf(static_cast<float>(x1 - x0) * t + 0.5f));
        const int y = y0 + static_cast<int>(floorf(static_cast<float>(y1 - y0) * t + 0.5f));
        set(p, x, y, r, g, b);
    }
}

Image makeSeagrass()
{
    Image p = PixelArt::blank();
    for (int k = 0; k < 5; ++k)
    {
        const int x0 = 1 + k * 3 + static_cast<int>(hash(k, 0, 101u) % 2u);
        const int height = 7 + static_cast<int>(hash(k, 1, 101u) % 8u);
        for (int i = 0; i < height; ++i)
        {
            const int y = S - 1 - i;
            const int x = x0 + ((i / 4) % 2 == 0 ? 0 : (k % 2 == 0 ? 1 : -1));
            const int s = shadeOf(x, y, 102u, 10);
            if (i >= height - 2)
                set(p, x, y, 120 + s, 196 + s, 110 + s); // lighter tip
            else
                set(p, x, y, 62 + s, 146 + s, 78 + s);
        }
    }
    return p;
}

Image makeKelp()
{
    // Tiles vertically: the stalk runs the full height, leaves alternate.
    Image p = PixelArt::blank();
    for (int y = 0; y < S; ++y)
    {
        const int s = shadeOf(7, y, 111u, 6);
        set(p, 7, y, 84 + s, 116 + s, 44 + s);
        set(p, 8, y, 96 + s, 128 + s, 50 + s);
    }
    for (int k = 0; k < 4; ++k)
    {
        const bool right = k % 2 == 0;
        const int y = k * 4;
        for (int i = 0; i < 4; ++i)
        {
            const int x = right ? 9 + i : 6 - i;
            const int s = shadeOf(x, y, 112u, 8);
            set(p, x, y + (i > 1 ? 1 : 0), 112 + s, 156 + s, 62 + s);
            set(p, x, y + 1 + (i > 1 ? 1 : 0), 98 + s, 140 + s, 54 + s);
        }
    }
    return p;
}

Image makeFanCoral(int r, int g, int b)
{
    Image p = PixelArt::blank();
    for (int k = 0; k < 7; ++k)
    {
        const float a = (-55.0f + 18.0f * static_cast<float>(k)) * 3.14159265f / 180.0f;
        const int x1 = 8 + static_cast<int>(floorf(sinf(a) * 7.0f + 0.5f));
        const int y1 = 15 - static_cast<int>(floorf(cosf(a) * 13.0f + 0.5f));
        line(p, 8, 15, x1, y1, r, g, b);
        set(p, x1, y1, r + 60, g + 70, b + 60); // tip
        // A side twig half way up.
        const int xm = (8 + x1) / 2;
        const int ym = (15 + y1) / 2;
        line(p, xm, ym, xm + (k < 3 ? -2 : 2), ym - 2, r + 16, g + 24, b + 20);
    }
    return p;
}

Image makeTubeCoral()
{
    Image p = PixelArt::blank();
    const int xs[4] = {1, 5, 9, 12};
    for (int k = 0; k < 4; ++k)
    {
        const int height = 7 + static_cast<int>(hash(k, 0, 121u) % 7u);
        for (int i = 0; i < height; ++i)
        {
            const int y = S - 1 - i;
            for (int dx = 0; dx < 3; ++dx)
            {
                const int s = shadeOf(xs[k] + dx, y, 122u, 8);
                if (i >= height - 2)
                    set(p, xs[k] + dx, y, 150, 210, 255); // pale rim
                else if (dx == 1 && i >= height - 4)
                    set(p, xs[k] + dx, y, 20, 40, 90); // dark opening
                else
                    set(p, xs[k] + dx, y, 52 + s, 108 + s, 214 + s);
            }
        }
    }
    return p;
}

Image makeCrystalSpike()
{
    Image p = PixelArt::blank();
    const int centers[3] = {8, 4, 12};
    const int heights[3] = {15, 9, 11};
    const int widths[3] = {3, 2, 2};
    for (int k = 0; k < 3; ++k)
        for (int i = 0; i < heights[k]; ++i)
        {
            const int y = S - 1 - i;
            const int w = widths[k] * (heights[k] - i) / heights[k];
            for (int dx = -w; dx <= w; ++dx)
            {
                const bool edge = dx == -w || dx == w;
                if (edge)
                    set(p, centers[k] + dx, y, 200, 250, 255);
                else
                    set(p, centers[k] + dx, y, 80, 210, 240);
            }
        }
    return p;
}

// A short stalk with a ring of pale tentacles.
Image makeAnemone()
{
    Image p = PixelArt::blank();
    for (int y = 11; y < S; ++y)
        for (int x = 5; x <= 10; ++x)
        {
            const int s = shadeOf(x, y, 181u, 8);
            set(p, x, y, 208 + s, 84 + s, 122 + s);
        }
    for (int k = 0; k < 8; ++k)
    {
        const int x0 = 4 + k;
        const int lean = k < 4 ? k - 4 : k - 3;
        const int height = 6 + static_cast<int>(hash(k, 0, 182u) % 4u);
        const int x1 = x0 + lean;
        const int y1 = 11 - height;
        line(p, x0, 11, x1, y1, 250, 150, 176);
        set(p, x1, y1, 255, 236, 200); // glowing tip
    }
    return p;
}

// A sea pickle's skin, laid out as a block game lays it out so a texture
// pack's sea_pickle fits the same model: the top of a pickle at columns
// 4-7 and the bottom at 8-11 of rows 1-4, the glowing sprouts at columns
// 0-3 and 12-15 of rows 0-4, and the sides in a band from row 5 down, four
// columns to a side.
Image makeGlowBud()
{
    Image p = PixelArt::blank();
    for (int y = 5; y < S; ++y)
        for (int x = 0; x < S; ++x)
        {
            const bool spot = hash(x, y, 431u) % 7u == 0u;
            const bool rim = x % 4 == 0 || x % 4 == 3;
            const int shade = y == 5 ? 30 : (spot ? -26 : (rim ? -12 : 0));
            set(p, x, y, 96 + shade, 132 + shade, 52 + shade / 2);
        }
    for (int y = 1; y < 5; ++y)
        for (int x = 0; x < 4; ++x)
        {
            const bool edge = x == 0 || x == 3 || y == 1 || y == 4;
            set(p, 4 + x, y, edge ? 104 : 140, edge ? 142 : 176, edge ? 58 : 82); // top
            set(p, 8 + x, y, 70, 98, 40);                                         // bottom
        }
    const int sprout[2][5] = {{1, 2, 1, 2, 1}, {2, 1, 2, 1, 2}};
    for (int k = 0; k < 2; ++k)
        for (int y = 0; y < 5; ++y)
        {
            const int x = (k == 0 ? 0 : 12) + sprout[k][y];
            set(p, x, y, 236, 250, 196);
            if (y < 2)
                set(p, x + (k == 0 ? 1 : -1), y, 200, 240, 150);
        }
    return p;
}

// Prismarine, as an ocean monument's stone: mottled teal and sea green;
// dark prismarine in dark teal panels with a lighter grid between them.
Image makePrismarine(bool dark)
{
    const int side = PixelArt::kFineSize;
    Image p = PixelArt::blank(side);
    for (int y = 0; y < side; ++y)
        for (int x = 0; x < side; ++x)
        {
            const int s = shadeOf(x / 2, y / 2, dark ? 613u : 617u, 18);
            if (dark)
            {
                const bool seam = x % 16 == 0 || y % 16 == 0;
                if (seam)
                    set(p, x, y, 60 + s / 2, 110 + s / 2, 96 + s / 2);
                else
                    set(p, x, y, 36 + s, 78 + s, 70 + s);
            }
            else
            {
                const unsigned int h = hash(x / 3, y / 3, 619u) % 5u;
                const int green = h == 0 ? 20 : (h == 1 ? -14 : 0);
                set(p, x, y, 92 + s - green, 156 + s + green, 140 + s);
            }
        }
    return p;
}

// A sea lantern: a pale glowing core in four quarters, a frame of sea
// green stone round it.
Image makeSeaLantern()
{
    const int side = PixelArt::kFineSize;
    Image p = PixelArt::blank(side);
    for (int y = 0; y < side; ++y)
        for (int x = 0; x < side; ++x)
        {
            const bool frame = x < 3 || x > 28 || y < 3 || y > 28;
            const bool cross = x == 15 || x == 16 || y == 15 || y == 16;
            const int s = shadeOf(x, y, 621u, 10);
            if (frame)
                set(p, x, y, 104 + s, 164 + s, 152 + s);
            else if (cross)
                set(p, x, y, 196 + s, 232 + s, 226 + s);
            else
            {
                const int cx = x < 16 ? 9 : 22, cy = y < 16 ? 9 : 22;
                const int d = (x - cx) * (x - cx) + (y - cy) * (y - cy);
                set(p, x, y, 236 - d * 2, 250 - d, 246 - d);
            }
        }
    return p;
}

// Chiseled stone bricks: a carved ring in the middle of a block of stone
// bricks, for the ruins' columns and gate posts.
Image makeChiseledBricks()
{
    Image p = LandTextures::stoneBricks(140, 146, 138, true, 623u);
    for (int y = 4; y < 28; ++y)
        for (int x = 4; x < 28; ++x)
        {
            const int dx = x - 16, dy = y - 16, d = dx * dx + dy * dy;
            const int s = shadeOf(x, y, 627u, 8);
            if (d >= 64 && d < 121)
                set(p, x, y, 92 + s, 98 + s, 92 + s); // the carved ring
            else if (d < 64 || (x > 5 && x < 26 && y > 5 && y < 26))
                set(p, x, y, 150 + s, 156 + s, 148 + s);
        }
    return p;
}
} // namespace

Image builtInPicture(int t)
{
    switch (t)
    {
    case SAND:
        return LandTextures::sand(226, 216, 180, 21u);
    case STONE:
        return LandTextures::stone(122, 127, 134, 31u);
    case CAVE_ROCK:
        return LandTextures::stone(68, 75, 90, 41u);
    case BRICK:
        return LandTextures::stoneBricks(146, 154, 144, true, 51u);
    case PILLAR:
        return makeChiseledBricks();
    case PLANKS:
        return LandTextures::planks(116, 82, 50, true); // wet, nailed
    case LOG:
        return LandTextures::bark(92, 66, 44, 81u);
    case CORAL_PINK:
        return LandTextures::coral(226, 96, 140, 501u);
    case CORAL_ORANGE:
        return LandTextures::coral(236, 142, 62, 511u);
    case CORAL_VIOLET:
        return LandTextures::coral(146, 92, 204, 521u);
    case CORAL_YELLOW:
        return LandTextures::coral(232, 204, 70, 531u);
    case CORAL_RED:
        return LandTextures::coral(214, 62, 58, 541u);
    case CRYSTAL:
        return LandTextures::crystal();
    case LANTERN:
        return makeSeaLantern();
    case GOLD:
        return LandTextures::gold();
    case PRISMARINE:
        return makePrismarine(false);
    case DARK_PRISMARINE:
        return makePrismarine(true);
    case GRASS:
        return LandTextures::make(LandTextures::GRASS_SIDE);
    case GRASS_TOP:
        return LandTextures::make(LandTextures::GRASS_TOP);
    default:
        break;
    }
    switch (t - BLOCK_COUNT)
    {
    case SEAGRASS:
        return makeSeagrass();
    case KELP:
        return makeKelp();
    case FAN_CORAL:
        return makeFanCoral(214, 72, 104);
    case FAN_CORAL_GOLD:
        return makeFanCoral(226, 170, 52);
    case FAN_CORAL_VIOLET:
        return makeFanCoral(150, 96, 214);
    case TUBE_CORAL:
        return makeTubeCoral();
    case ANEMONE:
        return makeAnemone();
    case GLOW_BUD:
        return makeGlowBud();
    case CRYSTAL_SPIKE:
        return makeCrystalSpike();
    default:
        return PixelArt::blank();
    }
}

const char *packBlocks(int t, TexturePack::Pack::Use &use)
{
    using Use = TexturePack::Pack::Use;
    use = Use::SOLID;
    switch (t)
    {
    case SAND:
        return "sand";
    case STONE:
        return "stone";
    case CAVE_ROCK:
        return "deepslate|cobbled_deepslate|andesite|stone_andesite";
    case BRICK:
        return "mossy_stone_bricks|stonebrick_mossy|stone_bricks|stonebrick";
    case PILLAR:
        return "chiseled_stone_bricks|stonebrick_carved|stone_bricks|stonebrick";
    case PLANKS:
        return "dark_oak_planks|planks_big_oak|oak_planks|planks_oak";
    case LOG:
        return "oak_log|log_oak";
    case CORAL_PINK:
        return "brain_coral_block";
    case CORAL_ORANGE:
        return "horn_coral_block@autumn|fire_coral_block@autumn";
    case CORAL_VIOLET:
        return "bubble_coral_block";
    case CORAL_YELLOW:
        return "horn_coral_block";
    case CORAL_RED:
        return "fire_coral_block";
    case CRYSTAL:
        return "amethyst_block|sea_lantern";
    case LANTERN:
        return "sea_lantern|glowstone";
    case GOLD:
        return "gold_block";
    case PRISMARINE:
        return "prismarine|prismarine_rough";
    case DARK_PRISMARINE:
        return "dark_prismarine|prismarine_dark";
    case GRASS:
        return "grass_block_side|grass_side";
    case GRASS_TOP:
        use = Use::GRASS;
        return "grass_block_top|grass_top";
    default:
        break;
    }
    use = Use::PLANT;
    switch (t - BLOCK_COUNT)
    {
    case SEAGRASS:
        return "seagrass|tall_seagrass_bottom";
    case KELP:
        return "kelp_plant|kelp";
    case FAN_CORAL:
        return "brain_coral_fan|brain_coral";
    case FAN_CORAL_GOLD:
        return "horn_coral_fan|horn_coral";
    case FAN_CORAL_VIOLET:
        return "bubble_coral_fan|bubble_coral";
    case TUBE_CORAL:
        return "tube_coral|tube_coral_fan";
    case ANEMONE:
        return "fire_coral|fire_coral_fan";
    case GLOW_BUD:
        return "sea_pickle";
    case CRYSTAL_SPIKE:
        return "amethyst_cluster|large_amethyst_bud";
    default:
        return "";
    }
}

} // namespace Sea

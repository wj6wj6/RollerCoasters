// Two levels of the same ground changing places (VulkanTerrain::Fade, ADR 0045):
// both are drawn, each in the pixels the other leaves out, so there is never a
// hole nor a blend, and the depth is that of what is seen. The pixels change
// sides one after another in the order of a 4 x 4 Bayer matrix.
// pattern: 1 + the share the leaving one keeps, minus that for the one that
// takes the rest.
bool leftOut(float pattern, vec2 pixel)
{
    const int kOrder[16] = int[16](0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5);
    ivec2 cell = ivec2(pixel) & 3;
    bool kept = float(kOrder[cell.y * 4 + cell.x]) + 0.5 < (abs(pattern) - 1.0) * 16.0;
    return pattern < 0.0 ? kept : !kept;
}

// What the rays from such a pixel meet of the land (VulkanTerrain::kRaysKept,
// kRaysRest): the level drawn there, not the other one, which would have
// bumps before this one's face and shade it.
const uint kRayKept = 32u;
const uint kRayRest = 64u;

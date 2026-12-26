// A shadow map in brief, for the traced shadows (VulkanShadowTiles,
// docs/adr/0041): for each square tile of it the depth nearest to the light
// and the one farthest from it. rayMaps.glsl reads a few of them to know at
// once whether anything stands over a wide spot, where the map itself would
// take thousands of texels. #version 460 for textureGather()'s component.
#version 460

layout(set = 0, binding = 0) uniform sampler2D map; // read as it is, no comparison

layout(push_constant) uniform Tiles
{
    int side; // map texels along a tile's side (even)
} tiles;

layout(location = 0) out vec2 nearestFarthest;

void main()
{
    ivec2 first = ivec2(gl_FragCoord.xy) * tiles.side;
    vec2 texel = 1.0 / vec2(textureSize(map, 0));
    vec2 found = vec2(1.0, 0.0);
    // (four texels at a time: a gather where four of them meet)
    for (int y = 1; y < tiles.side; y += 2)
        for (int x = 1; x < tiles.side; x += 2)
        {
            vec4 four = textureGather(map, vec2(first + ivec2(x, y)) * texel, 0);
            found.x = min(found.x, min(min(four.x, four.y), min(four.z, four.w)));
            found.y = max(found.y, max(max(four.x, four.y), max(four.z, four.w)));
        }
    nearestFarthest = found;
}

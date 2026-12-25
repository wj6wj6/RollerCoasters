// How far what asks for it sways (kelp, sea grass, flowers), the tips most:
// AdvancedLighting.cpp's kVertexShader does the same. #included by what draws
// the plants (blocksSun.vert) and by what moves them for the rays
// (plantSway.comp), so a plant and its ray-traced shadow bend alike.
// p: where the vertex stands still; sway: its second extra value, over 0.
vec3 plantSway(vec3 p, float sway, float seconds)
{
    float phase = seconds * 0.9 + p.x * 0.05 + p.z * 0.04;
    return vec3(sin(phase) * 1.4 * sway, 0.0, cos(phase * 0.8 + 1.3) * 1.0 * sway);
}

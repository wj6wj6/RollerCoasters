// The blocks' vertex shader for Vulkan when Lighting is Sun (VulkanTerrain.cpp,
// with VulkanSun's data); sun.frag lights each pixel. AdvancedLighting.cpp has
// OpenGL's (its kVertexShader), to compare: the same world position, normal and
// per-vertex extras handed on, and the plants swaying.
#version 450
#extension GL_GOOGLE_include_directive : require

// BlockMesh::PackedVertex, 44 bytes, this time with its four extras
layout(location = 0) in vec3 position; // world units
layout(location = 1) in vec2 atlas;    // texture coordinates
layout(location = 2) in vec4 normal;   // signed xyz, w is the regional light tag
layout(location = 3) in vec4 color;    // 4 bytes read as 0..1
// glow; sway (when positive) or warm light (as minus that); crystal light;
// sky light (1 out in the open, 0 deep in a cave)
layout(location = 4) in vec4 extraIn;

// set 0, as blocks.vert: only the camera is read here
layout(set = 0, binding = 0) uniform Frame
{
    mat4 viewProjection; // world to clip space, already flipped for Vulkan
    vec4 ambient;
    vec4 mills[4]; // unused fixed lights in this pass: hub xy, cos and sin
} frame;

// set 2, the sun's (VulkanSun::SunData); sun.frag describes it
layout(set = 2, binding = 0) uniform Sun
{
    mat4 fineMatrix;
    mat4 farMatrix;
    vec4 lightDirection;
    vec4 lightColour;
    vec4 skyAmbient;
    vec4 groundAmbient;
    vec4 fogColour;
    vec4 sunDirection;
    vec4 sunColour;
    vec4 camera; // .w: seconds, for the swaying
    vec4 fine;
    vec4 coarse;
    vec4 blockLight;
    vec4 scene; // .x: below this height cut away (the mirrored picture)
} sun;

layout(location = 0) out vec3 worldPosition;
layout(location = 1) out vec3 worldNormal;
layout(location = 2) out vec2 uv;
layout(location = 3) out vec4 colour;
layout(location = 4) out vec4 extra;
layout(location = 5) flat out float material;
// Over 0 all over a plant that sways but for its very foot. (Not to be read off
// extra.y: beside a lamp that runs from its foot's warm light, below 0, up to
// its tips' sway, and only the tips would pass for a plant.)
layout(location = 6) out vec3 plantWind;

// Step 10c: what the draw is made of (Materials::tag(), its range's in
// BlockMesh), pushed by VulkanTerrain after the shadow pass's matrix
layout(push_constant) uniform Draw
{
    layout(offset = 64) vec4 tag; // .x: the material; .y: crossFade.glsl's pattern, or 0
    layout(offset = 80) float regionGlow[7];
    float windowEmission;
} draw;

// LandWaterMotion.h's GLSL as it is (SunParityCheck checks it is): how the
// island's water moves (step 9c: its faces are drawn with this shader in
// the sea's mirrored picture).
// mark: the vertex's first extra value (water when below -0.25); p: where
// it is; t: the time. stirred: 0 to 0.4, how stirred up the surface is.
vec3 landWaterMotion(float mark, vec3 p, float t, out float stirred)
{
    stirred = 0.0;
    vec3 d = vec3(0.0);
    if (mark > -0.25)
        return d;
    float v = -mark;
    float kind = floor(v - 0.5 + 0.001); // 1: bobs, 2: sways
    stirred = clamp(v - 0.5 - kind, 0.0, 0.4);
    if (mod(kind, 2.0) > 0.5) {
        float bob = sin(p.x * 0.42 + t * 1.3) * cos(p.z * 0.37 - t * 1.05);
        bob = 0.6 * bob + 0.4 * sin(t * 0.7 + (p.x + p.z) * 0.08);
        float churn = 0.5 + 0.5 * sin(t * 6.0 + p.x * 1.7 + p.z * 1.3);
        d.y = 0.08 * (bob - 1.0) - stirred * 0.2 * churn;
    }
    if (kind > 1.5) {
        d.x = 0.12 * sin(p.z * 0.9 + p.y * 0.7 + t * 3.1);
        d.z = 0.12 * cos(p.x * 0.8 - p.y * 0.6 + t * 2.7);
    }
    return d;
}

#include "plantSway.glsl"

void main()
{
    vec3 world = position;
    vec3 faceNormal = normal.xyz;
    // Only near windmill sails are tagged 8..11. One rotation for the
    // whole rotor, even where its blocks straddle a chunk boundary.
    if (normal.w > 7.5 / 127.0 && normal.w < 11.5 / 127.0) {
        vec4 mill = frame.mills[int(round(normal.w * 127.0)) - 8];
        mat2 turn = mat2(mill.z, mill.w, -mill.w, mill.z);
        world.xy = mill.xy + turn * (world.xy - mill.xy);
        faceNormal.xy = turn * faceNormal.xy;
    }
    // Only what asks for it sways (kelp, sea grass, flowers), the tips most.
    float sway = extraIn.y;
    plantWind = vec3(0.0);
    if (sway > 0.0) {
        plantWind = plantSway(world, sway, sun.camera.w);
        world += plantWind;
        plantWind.y = 1.0;
    }
    // The island's water moves a little, as the sea does; the picture on
    // its surface drifts slowly (AdvancedLighting's kVertexShader).
    uv = atlas;
    if (extraIn.x < -0.25)
    {
        float stirred;
        world += landWaterMotion(extraIn.x, world, sun.camera.w, stirred);
        if (normal.y > 0.5)
            uv.x += sun.camera.w * 0.02;
    }
    // In the archipelago the camera can be kilometres from the origin.
    // Translate first, then derive z from the very same w used in the
    // divide. Keep world-space lighting, shadow and fog coordinates intact.
    if (frame.ambient.w < 0.0) {
        vec4 clip = frame.viewProjection * vec4(world - sun.camera.xyz, 0.0);
        clip.z = fma(frame.ambient.x, clip.w, frame.ambient.y);
        gl_Position = clip;
    } else {
        gl_Position = frame.viewProjection * vec4(world, 1.0);
    }
#ifdef CLIP_BELOW
    // Step 10l (ADR 0028): the mirrored picture's cut below the water done
    // by the card's clipping, as OpenGL's gl_ClipVertex and clip plane, so
    // sun.frag built with SUN_OPAQUE needs no discard for it
    gl_ClipDistance[0] = world.y - sun.scene.x;
#endif
    worldPosition = world;
    worldNormal = faceNormal;
    colour = color;
    extra = extraIn;
    // Archipelago::make tags only lanterns (+) and window panes (-).
    // Leave water marks, crystal light and all other worlds alone.
    if (normal.w != 0.0 && abs(normal.w) <= 7.5 / 127.0) {
        int region = int(round(abs(normal.w) * 127.0)) - 1;
        float gain = draw.regionGlow[region];
        float pane = normal.w < 0.0 ? draw.windowEmission : 0.0;
        extra.x = (extra.x + pane) * gain;
        colour.rgb *= mix(vec3(1.0), vec3(1.0, 0.77, 0.44), pane * gain);
        extra.y *= gain;
    }
    // (the pattern with it, as sun.frag takes it apart: the material in
    // quarters from 16 on, which no material reaches, the share after the point)
    material = draw.tag.x;
    if (draw.tag.y != 0.0)
        material = sign(draw.tag.y) * (15.0 + round(draw.tag.x * 4.0) + abs(draw.tag.y));
}

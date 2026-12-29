// The sun's data for this frame (VulkanSun::SunData, std140), #included by
// what is lit by the sun (sun.frag) and by what works out the light where a
// ray lands (rayReflection.glsl): the including file defines SUN_SET first.
layout(set = SUN_SET, binding = 0) uniform Sun
{
    mat4 fineMatrix;     // world to the fine shadow map's texture coordinates and depth
    mat4 farMatrix;      // ... the coarse one's, round it
    vec4 lightDirection; // towards the sun or the moon; .w: the water's level
    vec4 lightColour;    // .w: how overcast, 0 clear, 1 rain clouds
    vec4 skyAmbient;     // the light from the sky ...; .w: 1 with rayLight (ADR 0037)
    vec4 groundAmbient;  // ... and from the ground; .w: 1 with rayDepth
    vec4 fogColour;      // linear; .w: the fog's density
    vec4 sunDirection;   // .w: how much it is dusk
    vec4 sunColour;      // zero while the sun is down; .w: daylight, 1 by day
    vec4 camera;         // where it is; .w: seconds
    vec4 fine;           // normal offset, depth bias, texel; .w: 1 if drawn this frame, 2: shadows by rays,
                         // 3: ... which do not hold all the map does (VulkanSun::setCasters)
    vec4 coarse;         // the same for the coarse map; .w: 1 if it is used
    vec4 blockLight;     // the colour crystals and sea lanterns cast; .w: the picture's
                         // height, 0 when its rows are OpenGL's already (the sea's)
    vec4 scene;          // the pass (VulkanSun::Pass): below this height cut away;
                         // 1 for HDR out; 1 once the night is dark; wetness
    vec4 headPosition;   // the train's headlight (step 10a); .w: 1 when it is on
    vec4 headDirection;  // where it points
    vec4 guidePos;
    vec4 guideColor;
    vec4 headColour; // .w: which picture of an average this is (Path Tracing), 0 for none
    // Step 10c: the special materials (Materials.h), AdvancedLighting's
    // uZenith, uHorizon, uMatA and uMatB
    vec4 zenith;  // .w: 1 with the special materials on
    vec4 horizon; // .w: how they mirror (Materials::Reflections): 0 not, 1 the sky, 2 the sky
                  // and, traced by the sea's post pass (step 10d), what is on screen
    vec4 materialA[10]; // roughness, metallic, F0, clear coat (Materials::Count of them)
    vec4 materialB[10]; // sparkle, iridescence, emissive
    // Step 10n: the cloud shadows' map (VulkanSun::setBakeCloudShadows): x
    // and z of its corner, 1 / how far it reaches; .w: 1 while it holds
    // this frame's
    vec4 cloudArea;
    vec4 tunnel[66]; // SeaPlan::Tunnel, zero outside the archipelago
} sun;

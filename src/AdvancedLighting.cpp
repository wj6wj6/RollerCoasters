/************************************************************************
     File:        AdvancedLighting.cpp

     Comment:     Shadow mapping, per-pixel lighting, time of day and the
                  train headlight. See AdvancedLighting.h for an overview.

*************************************************************************/

#ifdef _WIN32
#include <windows.h>
#endif
#include <glad/glad.h>

#include <math.h>
#include <initializer_list>
#include <stdio.h>

#include "AdvancedLighting.h"
#include "MatrixMath.h"
#include "LandWaterMotion.h"
#include "SkyHorizon.h"
#include "UnderwaterOptics.h"

namespace
{

const int kShadowMapSize = 2048;
const int kFarShadowMapSize = 4096; // over kFarShadowReach: texels of about a third of a unit

// Pasted after "#version 120" and the island water's motion (LandWaterMotion.h).
const char *kVertexShader = R"GLSL(
// World space is recovered from the fixed function modelview matrix, so the
// existing glBegin/glEnd drawing code works unchanged.
uniform mat4 uInvView;
uniform mat4 uView;
uniform float uTime;
varying vec3 vWorldPos;
varying vec3 vWorldNormal;
varying vec4 vColor;
// emissive (negative on the island's water: -1 at its open surface, -0.5
// elsewhere); sway (when positive) or the warm light of lava and lanterns on
// a block that does not sway (as minus that); cool block light; sky light
varying vec4 vExtra;

void main()
{
    vec4 eyePos = gl_ModelViewMatrix * gl_Vertex;
    vec4 world = uInvView * eyePos;
    mat3 invViewRot = mat3(uInvView[0].xyz, uInvView[1].xyz, uInvView[2].xyz);
    vWorldNormal = invViewRot * (gl_NormalMatrix * gl_Normal);
    vColor = gl_Color;
    gl_TexCoord[0] = gl_MultiTexCoord0;
    // Texture unit 1's coordinate carries extra per-vertex data. Code that
    // never sets it gets (0, 0, 0, 1): no glow, no sway, full sky light.
    vExtra = gl_MultiTexCoord1;

    // Only what asks for it sways (the y of texture unit 1, below). Swaying
    // every green vertex up high, as for the old cone trees, also bent the
    // train's green cab and the riders' green shirts.

    // Kelp and sea grass sway in the current, the tips the most.
    float sway = gl_MultiTexCoord1.y;
    if (sway > 0.0) {
        float phase = uTime * 0.9 + world.x * 0.05 + world.z * 0.04;
        world.x += sin(phase) * 1.4 * sway;
        world.z += cos(phase * 0.8 + 1.3) * 1.0 * sway;
        eyePos = uView * world;
    }

    // The island's water moves a little, as the sea does (LandWaterMotion.h);
    // the picture on its surface drifts slowly.
    if (gl_MultiTexCoord1.x < -0.25) {
        float stirred;
        world.xyz += landWaterMotion(gl_MultiTexCoord1.x, world.xyz, uTime, stirred);
        eyePos = uView * world;
        if (vWorldNormal.y > 0.5)
            gl_TexCoord[0].s += uTime * 0.02;
    }

    vWorldPos = world.xyz;
    gl_Position = gl_ProjectionMatrix * eyePos;
}
)GLSL";

// Pasted after "#version 120" and the underwater optics (UnderwaterOptics.h).
const char *kFragmentShader = R"GLSL(
uniform mat4 uInvView;
uniform mat4 uLightMatrix;     // world -> shadow map texture coordinates
uniform sampler2DShadow uShadowMap;
uniform int uShadowsOn;
uniform float uShadowTexel;    // 1 / shadow map size
uniform float uNormalOffset;   // world units, pushes the lookup off the surface
uniform float uDepthBias;      // shadow map depth units
uniform mat4 uFarMatrix;       // the coarse cascade round the fine one
uniform sampler2DShadow uFarShadowMap;
uniform int uFarOn;
uniform float uFarTexel;
uniform float uFarNormalOffset;
uniform float uFarDepthBias;

uniform vec3 uLightDir;        // towards the sun or moon
uniform vec3 uLightColor;
uniform vec3 uSkyAmbient;
uniform vec3 uGroundAmbient;
uniform vec3 uFogColor;        // linear
uniform vec3 uSunDir;          // for the colour the fog takes (SkyHorizon.h)
uniform vec3 uSunColor;        // zero while the sun is down
uniform float uDusk;
uniform float uFogDensity;

uniform int uHeadlightOn;
uniform vec3 uHeadPos;
uniform vec3 uHeadDir;
uniform vec3 uHeadColor;

uniform int uHdr;              // 1: linear HDR out for the post effects
uniform float uClipY;          // reflections: nothing below the water
uniform sampler2D uTexture;    // unit 0; plain white when nothing is bound
uniform float uTime;
uniform float uWaterLevel;     // very low when there is no water
uniform vec3 uBlockLightColor; // glow cast by crystals
uniform float uWetness;        // 0 dry, 1 soaked by rain
uniform int uTranslucent;      // 1 while the see-through water and glass are drawn
uniform float uDaylight;       // 1 in full day, 0 at night

varying vec3 vWorldPos;
varying vec3 vWorldNormal;
varying vec4 vColor;
varying vec4 vExtra;

// Percentage closer filtering over a 12 tap spiral. Each tap is itself a
// hardware 2x2 comparison, so the edge comes out soft. edge: how near the
// edge of the map p lies (0.5 at it), 1 past its far plane.
float shadowIn(sampler2DShadow map, mat4 m, vec3 p, vec3 n, float offset, float bias, float texel,
               int taps, out float edge)
{
    vec4 sc = m * vec4(p + n * offset, 1.0);
    vec3 c = sc.xyz / sc.w;
    edge = max(abs(c.x - 0.5), abs(c.y - 0.5));
    if (c.z >= 1.0) {
        edge = 1.0;
        return 1.0;
    }
    c.z -= bias;
    float lit = 0.0;
    for (int i = 0; i < 12; ++i) {
        if (i >= taps)
            break;
        float a = float(i) * 2.39996;
        float r = sqrt((float(i) + 0.5) / float(taps)) * 1.8;
        vec2 o = vec2(cos(a), sin(a)) * (r * texel);
        lit += shadow2D(map, vec3(c.xy + o, c.z)).r;
    }
    return lit / float(taps);
}

// The fine map round the camera, and past its edge the coarse one, which
// fades out at its own edge; between them they blend, so no line shows
// where one hands over to the other.
float shadowAt(vec3 p, vec3 n)
{
    float edge;
    float fine = shadowIn(uShadowMap, uLightMatrix, p, n, uNormalOffset, uDepthBias, uShadowTexel,
                          12, edge);
    float toCoarse = smoothstep(0.42, 0.5, edge);
    if (toCoarse <= 0.0)
        return fine;
    float coarse = 1.0;
    if (uFarOn != 0) {
        float farEdge;
        coarse = shadowIn(uFarShadowMap, uFarMatrix, p, n, uFarNormalOffset, uFarDepthBias,
                          uFarTexel, 5, farEdge);
        coarse = mix(coarse, 1.0, smoothstep(0.44, 0.5, farEdge));
    }
    return mix(fine, coarse, toCoarse);
}

// A smooth value noise in 0..1, for the water running down wet walls.
float hash12(vec2 p)
{
    return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453);
}
float valueNoise(vec2 p)
{
    vec2 i = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash12(i), hash12(i + vec2(1.0, 0.0)), f.x),
               mix(hash12(i + vec2(0.0, 1.0)), hash12(i + vec2(1.0, 1.0)), f.x), f.y);
}

// wet: a film of water makes the surface smoother, so the highlight gets
// both tighter and much brighter. specScale tones down plastic specular on
// matte submerged surfaces.
vec3 blinnPhong(vec3 albedo, vec3 n, vec3 l, vec3 v, float wet, float specScale)
{
    float ndl = max(dot(n, l), 0.0);
    vec3 h = normalize(l + v);
    float spec = ndl > 0.0
                     ? pow(max(dot(n, h), 0.0), mix(48.0, 260.0, wet)) * mix(0.3, 1.8, wet) *
                           specScale
                     : 0.0;
    return albedo * ndl + vec3(spec);
}

void main()
{
    if (vWorldPos.y < uClipY)
        discard;
    vec3 n = normalize(vWorldNormal);
    if (vExtra.x < -0.25 && n.y > 0.5) {
        // the island's water: small ripples running over it catch the sun
        vec2 p = vWorldPos.xz;
        float a = cos((p.x + p.y) * 0.6 - uTime * 1.2) * 0.35;
        vec2 slope = vec2(cos(p.x * 0.9 + uTime * 1.6) * 0.5 + a, cos(p.y * 0.8 - uTime * 1.4) * 0.5 + a);
        n = normalize(vec3(-slope.x * 0.12, 1.0, -slope.y * 0.12));
    }
    vec3 cameraPos = uInvView[3].xyz;
    vec4 texel = texture2D(uTexture, gl_TexCoord[0].st);
    if (texel.a < 0.5)
        discard; // cut-out plants
    // leaves and plants: their colour's alpha is one step under full
    bool foliage = vColor.a > 0.99 && vColor.a < 0.999;
    vec4 base = vec4(vColor.rgb, foliage ? 1.0 : vColor.a) * texel;
    vec3 albedo = pow(base.rgb, vec3(2.2));

    // Wet surfaces are darker and glossy: whatever the rain reaches, and
    // always the band just above the water line. How open a surface is to
    // the sky (its sky light, 1 out in the open) says how much rain reaches
    // it: under eaves and trees less, in tunnels and indoors none. Walls are
    // wet in streaks where the water runs down them.
    float exposure = smoothstep(0.5, 0.95, vExtra.w);
    float wet = 0.0;
    if (vWorldPos.y > uWaterLevel) {
        float shore = 1.0 - smoothstep(0.2, 1.8, vWorldPos.y - uWaterLevel);
        float rain = uWetness * exposure * (0.6 + 0.4 * max(n.y, 0.0));
        if (abs(n.y) < 0.5) {
            float along = dot(vWorldPos.xz, vec2(-n.z, n.x));
            float run = valueNoise(vec2(along * 1.3, vWorldPos.y * 0.12 + uTime * 0.5));
            rain *= mix(0.7, 1.15, smoothstep(0.3, 0.75, run));
        }
        wet = max(rain, shore * 0.8);
        albedo *= mix(1.0, 0.6, wet);
    }

    float shadow = 1.0;
    if (uShadowsOn != 0)
        shadow = shadowAt(vWorldPos, n);

    vec3 l = normalize(uLightDir);
    vec3 lightVec = l;
    vec3 sun = uLightColor * shadow;
    vec3 skyAmbient = uSkyAmbient * vExtra.w;
    vec3 groundAmbient = uGroundAmbient * vExtra.w;
    float submerge = 0.0;
    if (vWorldPos.y < uWaterLevel) {
        // Under water sunlight bends steeper (Snell), loses red first and
        // focuses into moving coloured caustics. Transition softly near the
        // surface, tone caustics down on vertical walls so they do not stretch
        // like a planar texture, and gate by sky light so deep caves stay dark.
        float depth = uWaterLevel - vWorldPos.y;
        submerge = smoothstep(0.0, 0.9, depth);
        lightVec = normalize(mix(l, refractedLightDir(l), submerge));
        float skyOpen = smoothstep(0.05, 0.35, vExtra.w);
        float upWeight = mix(0.32, 1.0, smoothstep(0.0, 0.7, n.y));
        // (by day only: the moon is too faint to draw bright caustics, and
        // with them the shallows at night glowed turquoise as if lit)
        vec3 caustic = mix(vec3(1.0), causticsRgb(vWorldPos, l, uWaterLevel, uTime),
                           upWeight * skyOpen * submerge * uDaylight);
        sun *= mix(vec3(1.0), sunThroughWater(depth, l), submerge) * caustic;
        // the moon's light hardly reaches the sea bed: dark at night
        sun *= mix(1.0, mix(0.4, 1.0, uDaylight), submerge);
        vec3 tint = exp(-kWaterAbsorb * depth * 0.75) * vec3(0.75, 1.25, 1.55);
        skyAmbient *= mix(vec3(1.0), tint, submerge);
        groundAmbient = mix(groundAmbient, skyAmbient * vec3(0.38, 0.48, 0.54), submerge);
    }

    vec3 v = normalize(cameraPos - vWorldPos);
    vec3 ambient = mix(groundAmbient, skyAmbient, n.y * 0.5 + 0.5);
    vec3 color = albedo * ambient;
    color += blinnPhong(albedo, n, lightVec, v, wet, mix(1.0, 0.25, submerge)) * sun;
    if (foliage) {
        // Leaves and blades let the light through: against the sun a
        // crown's edge and the grass glow a warm yellow-green, and they
        // are lit softly all round (a crown is no smooth wall). Deep in
        // a crown, where little sky reaches, none comes through.
        // Only where the sun itself reaches the leaf (a leaf in the shade
        // of another crown glowed as if lit from inside), and mostly on
        // the side away from the sun, where the light comes out through it
        // (a face turned to the sun is lit, not shone through). A plant's
        // blades face every way, so they count as half turned away.
        float wrap = clamp((dot(n, lightVec) + 0.5) / 1.5, 0.0, 1.0) - max(dot(n, lightVec), 0.0);
        float away = n.y > 0.99 ? 0.5 : smoothstep(-0.2, 0.6, -dot(n, lightVec));
        float through = pow(max(dot(-v, lightVec), 0.0), 3.0) * smoothstep(0.3, 0.9, vExtra.w) *
                        mix(0.25, 1.0, away);
        vec3 sunThrough = uLightColor * mix(shadow, 1.0, 0.08) * (1.0 - submerge);
        color += albedo * sunThrough * (wrap * 0.35 + through * 1.3) * vec3(1.0, 1.06, 0.62);
    }
    // A wet surface mirrors a little of the sky, most seen at a glance:
    // the sheen of a post or a rock the waves have just washed, or a
    // wall in the rain, even with the sun behind it.
    // (not on plants that sway, which have no film of water on them)
    float glance = pow(1.0 - max(dot(n, v), 0.0), 3.0);
    float film = vExtra.y > 0.0 ? 0.0 : 1.0;
    color += skyAmbient * wet * film * (0.06 + 0.5 * glance);
    // Light sources look like ornaments by day and like lamps by night (and
    // in tunnels and under cover at any hour): how much the light they cast
    // shows depends on how dark it is where it falls, the sky light there
    // times the daylight; their own glow is kept stronger, as a lamp that is
    // lit still looks lit in the sun, only less so.
    float dark = 1.0 - uDaylight * vExtra.w;
    float spill = mix(0.1, 1.0, dark);
    float own = mix(0.45, 1.0, dark);
    float warm = max(-vExtra.y, 0.0);
    color += albedo * vec3(1.0, 0.62, 0.32) * warm * 1.6 * spill; // lava, lanterns
    color += albedo * uBlockLightColor * vExtra.z * spill;       // crystals, sea lanterns
    color += albedo * max(vExtra.x, 0.0) * 3.0 * own;

    if (uHeadlightOn != 0) {
        vec3 toLamp = uHeadPos - vWorldPos;
        float d = length(toLamp);
        vec3 l = toLamp / max(d, 0.0001);
        float cone = smoothstep(0.86, 0.965, dot(-l, uHeadDir));
        float falloff = (1.0 - smoothstep(60.0, 110.0, d)) / (1.0 + d * d * 0.006);
        vec3 lamp = blinnPhong(albedo, n, l, v, wet, mix(1.0, 0.35, submerge));
        color += lamp * uHeadColor * (cone * falloff);
    }

    float dist = length(cameraPos - vWorldPos) * uFogDensity;
    // into the sky at the horizon behind it: golden towards the setting
    // sun, rose to violet away from it
    vec3 fogColor = horizonSky(vWorldPos - cameraPos, uFogColor, uSunDir, uSunColor, uDusk);
    if (uHdr != 0) {
        // Tone mapping happens in the final post pass. The alpha of solid
        // surfaces carries how open they are to the rain, for the wet ground
        // pass; see-through ones keep their own, which blends them. Plants
        // that sway (grass, flowers) get no film: their blades are no wall.
        color = mix(fogColor, color, exp(-dist * dist));
        float rainMask = vExtra.y > 0.0 ? 0.002 : max(exposure, 0.002);
        gl_FragColor = vec4(color, uTranslucent != 0 ? base.a : rainMask);
        return;
    }

    // Soft shoulder so bright highlights do not clip to flat white.
    color = color / (1.0 + color * 0.25) * 1.25;
    color = mix(fogColor, color, exp(-dist * dist));

    gl_FragColor = vec4(pow(clamp(color, 0.0, 1.0), vec3(1.0 / 2.2)), base.a);
}
)GLSL";

GLuint compileShader(GLenum type, const char *const *parts, int count)
{
    GLuint shader = glCreateShader(type);
    glShaderSource(shader, count, parts, nullptr);
    glCompileShader(shader);
    GLint ok = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (ok != GL_TRUE)
    {
        char log[2048];
        glGetShaderInfoLog(shader, static_cast<GLsizei>(sizeof(log)), nullptr, log);
        fprintf(stderr, "AdvancedLighting: shader compile failed:\n%s\n", log);
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

} // namespace

AdvancedLighting::AdvancedLighting()
{
    invalidate();
}

void AdvancedLighting::invalidateFarShadow()
{
    m_farState.valid = false;
    m_plan.farNeedsUpdate = false;
}

void AdvancedLighting::invalidate()
{
    m_triedInit = false;
    m_ok = false;
    m_active = false;
    m_shadowMapValid = false;
    m_program = 0;
    m_shadowFbo = 0;
    m_shadowTexture = 0;
    m_shadowSize = kShadowMapSize;
    m_inShadowPass = false;
    m_cascade = 0;
    m_farState = FarShadowState();
    m_farFbo = 0;
    m_farTexture = 0;
    m_farSize = kFarShadowMapSize;
    m_previousFbo = 0;
    m_headOn = false;
    m_plan = SunLight::Plan();
}

void AdvancedLighting::releaseFramebuffer()
{
    for (unsigned int *fbo : {&m_shadowFbo, &m_farFbo})
        if (*fbo)
        {
            glDeleteFramebuffers(1, fbo);
            *fbo = 0;
        }
    for (unsigned int *texture : {&m_shadowTexture, &m_farTexture})
        if (*texture)
        {
            glDeleteTextures(1, texture);
            *texture = 0;
        }
}

// A depth texture with hardware comparison, so shadow2D() returns 0 or 1
// (bilinearly filtered between the four nearest texels), lit beyond its
// edge, and a framebuffer drawing into it. False if the framebuffer is not
// complete.
static bool makeShadowTarget(int size, unsigned int &texture, unsigned int &fbo)
{
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, size, size, 0, GL_DEPTH_COMPONENT,
                 GL_UNSIGNED_INT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
    const GLfloat border[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, border);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
    glBindTexture(GL_TEXTURE_2D, 0);

    GLint previous = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &previous);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, texture, 0);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
    const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(previous));
    if (status != GL_FRAMEBUFFER_COMPLETE)
    {
        fprintf(stderr, "AdvancedLighting: shadow framebuffer incomplete (0x%x)\n", status);
        return false;
    }
    return true;
}

bool AdvancedLighting::init()
{
    if (m_triedInit)
        return m_ok;
    m_triedInit = true;

    // Shaders and framebuffer objects need OpenGL 2.0 and 3.0 (or the extensions).
    if (!glCreateShader || !glGenFramebuffers || !glFramebufferTexture2D)
    {
        fprintf(stderr, "AdvancedLighting: OpenGL 3.0 is not available, using basic lighting\n");
        return false;
    }

    const char *vertexParts[3] = {"#version 120\n", kLandWaterMotionGlsl, kVertexShader};
    const char *fragmentParts[5] = {"#version 120\n", kOceanWavesGlsl, kUnderwaterOpticsGlsl,
                                    kSkyHorizonGlsl, kFragmentShader};
    GLuint vs = compileShader(GL_VERTEX_SHADER, vertexParts, 3);
    GLuint fs = compileShader(GL_FRAGMENT_SHADER, fragmentParts, 5);
    if (!vs || !fs)
    {
        if (vs)
            glDeleteShader(vs);
        if (fs)
            glDeleteShader(fs);
        return false;
    }

    m_program = glCreateProgram();
    glAttachShader(m_program, vs);
    glAttachShader(m_program, fs);
    glLinkProgram(m_program);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint linked = GL_FALSE;
    glGetProgramiv(m_program, GL_LINK_STATUS, &linked);
    if (linked != GL_TRUE)
    {
        char log[2048];
        glGetProgramInfoLog(m_program, static_cast<GLsizei>(sizeof(log)), nullptr, log);
        fprintf(stderr, "AdvancedLighting: shader link failed:\n%s\n", log);
        glDeleteProgram(m_program);
        m_program = 0;
        return false;
    }

    m_locInvView = glGetUniformLocation(m_program, "uInvView");
    m_locLightMatrix = glGetUniformLocation(m_program, "uLightMatrix");
    m_locShadowMap = glGetUniformLocation(m_program, "uShadowMap");
    m_locFarMatrix = glGetUniformLocation(m_program, "uFarMatrix");
    m_locFarShadowMap = glGetUniformLocation(m_program, "uFarShadowMap");
    m_locFarOn = glGetUniformLocation(m_program, "uFarOn");
    m_locFarTexel = glGetUniformLocation(m_program, "uFarTexel");
    m_locFarNormalOffset = glGetUniformLocation(m_program, "uFarNormalOffset");
    m_locFarDepthBias = glGetUniformLocation(m_program, "uFarDepthBias");
    m_locShadowsOn = glGetUniformLocation(m_program, "uShadowsOn");
    m_locShadowTexel = glGetUniformLocation(m_program, "uShadowTexel");
    m_locNormalOffset = glGetUniformLocation(m_program, "uNormalOffset");
    m_locDepthBias = glGetUniformLocation(m_program, "uDepthBias");
    m_locLightDir = glGetUniformLocation(m_program, "uLightDir");
    m_locLightColor = glGetUniformLocation(m_program, "uLightColor");
    m_locSkyAmbient = glGetUniformLocation(m_program, "uSkyAmbient");
    m_locGroundAmbient = glGetUniformLocation(m_program, "uGroundAmbient");
    m_locFogColor = glGetUniformLocation(m_program, "uFogColor");
    m_locSunDir = glGetUniformLocation(m_program, "uSunDir");
    m_locSunColor = glGetUniformLocation(m_program, "uSunColor");
    m_locDusk = glGetUniformLocation(m_program, "uDusk");
    m_locFogDensity = glGetUniformLocation(m_program, "uFogDensity");
    m_locHeadlightOn = glGetUniformLocation(m_program, "uHeadlightOn");
    m_locHeadPos = glGetUniformLocation(m_program, "uHeadPos");
    m_locHeadDir = glGetUniformLocation(m_program, "uHeadDir");
    m_locHeadColor = glGetUniformLocation(m_program, "uHeadColor");
    m_locHdr = glGetUniformLocation(m_program, "uHdr");
    m_locClipY = glGetUniformLocation(m_program, "uClipY");
    m_locTime = glGetUniformLocation(m_program, "uTime");
    m_locView = glGetUniformLocation(m_program, "uView");
    m_locTexture = glGetUniformLocation(m_program, "uTexture");
    m_locWaterLevel = glGetUniformLocation(m_program, "uWaterLevel");
    m_locBlockLightColor = glGetUniformLocation(m_program, "uBlockLightColor");
    m_locWetness = glGetUniformLocation(m_program, "uWetness");
    m_locTranslucent = glGetUniformLocation(m_program, "uTranslucent");
    m_locDaylight = glGetUniformLocation(m_program, "uDaylight");

    // Textured drawing code (glBindTexture on unit 0) keeps working through the
    // shader. Untextured code leaves the default texture object 0 bound, so
    // give that one a single white texel: multiplying by it changes nothing.
    {
        const GLubyte white[4] = {255, 255, 255, 255};
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, 0);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, white);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    }

    // The fine shadow map, and the coarse one round it; without the coarse
    // one (a GPU that cannot make it) the shadows fade out past the fine one.
    if (!makeShadowTarget(m_shadowSize, m_shadowTexture, m_shadowFbo))
    {
        releaseFramebuffer();
        glDeleteProgram(m_program);
        m_program = 0;
        return false;
    }
    if (!makeShadowTarget(m_farSize, m_farTexture, m_farFbo))
    {
        if (m_farFbo)
            glDeleteFramebuffers(1, &m_farFbo);
        if (m_farTexture)
            glDeleteTextures(1, &m_farTexture);
        m_farFbo = m_farTexture = 0;
    }

    m_ok = true;
    return true;
}

void AdvancedLighting::prepare(const LightingFrame &frame)
{
    m_shadowMapValid = false;
    m_plan.farUsed = false;
    m_plan.farNeedsUpdate = false;
    m_plan.farTrain = false;
    if (!m_ok)
        return;
    SunLight::plan(frame, m_shadowSize, m_farTexture ? m_farSize : 0, m_farState, m_plan);
}

void AdvancedLighting::beginShadowPass(int cascade)
{
    if (!m_ok)
        return;
    m_cascade = cascade == 1 && m_plan.farUsed ? 1 : 0;
    m_inShadowPass = true;
    const bool coarse = m_cascade == 1;

    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &m_previousFbo);
    glPushAttrib(GL_VIEWPORT_BIT | GL_ENABLE_BIT | GL_COLOR_BUFFER_BIT | GL_POLYGON_BIT |
                 GL_CURRENT_BIT | GL_DEPTH_BUFFER_BIT);
    glMatrixMode(GL_PROJECTION);
    glPushMatrix();
    glLoadMatrixf(coarse ? m_plan.coarse.projection : m_plan.fine.projection);
    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    glLoadMatrixf(coarse ? m_plan.coarse.view : m_plan.fine.view);

    glUseProgram(0);
    glBindFramebuffer(GL_FRAMEBUFFER, coarse ? m_farFbo : m_shadowFbo);
    glViewport(0, 0, coarse ? m_farSize : m_shadowSize, coarse ? m_farSize : m_shadowSize);
    glDepthMask(GL_TRUE);
    glClear(GL_DEPTH_BUFFER_BIT);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glDisable(GL_LIGHTING);
    glDisable(GL_BLEND);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(1.5f, 4.0f);
}

void AdvancedLighting::endShadowPass()
{
    if (!m_ok)
        return;
    m_inShadowPass = false;
    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(m_previousFbo));
    glMatrixMode(GL_PROJECTION);
    glPopMatrix();
    glMatrixMode(GL_MODELVIEW);
    glPopMatrix();
    glPopAttrib();
    if (m_cascade == 1)
    {
        m_farState.valid = true;
        m_plan.farNeedsUpdate = false;
    }
    else
        m_shadowMapValid = true;
}

void AdvancedLighting::begin(const LightingFrame &frame)
{
    if (!m_ok)
        return;

    float view[16];
    float invView[16];
    glGetFloatv(GL_MODELVIEW_MATRIX, view);
    if (!invert(view, invView))
        identity(invView);

    const SunLight::Plan &p = m_plan;
    glUseProgram(m_program);
    glUniformMatrix4fv(m_locInvView, 1, GL_FALSE, invView);
    glUniformMatrix4fv(m_locLightMatrix, 1, GL_FALSE, p.fine.matrix);
    glUniform1i(m_locShadowMap, 1);
    glUniform1i(m_locShadowsOn, (frame.shadows && m_shadowMapValid) ? 1 : 0);
    glUniform1f(m_locShadowTexel, p.fine.texel);
    glUniform1f(m_locNormalOffset, p.fine.normalOffset);
    glUniform1f(m_locDepthBias, p.fine.depthBias);
    glUniformMatrix4fv(m_locFarMatrix, 1, GL_FALSE, p.coarse.matrix);
    glUniform1i(m_locFarShadowMap, 2);
    glUniform1i(m_locFarOn, (frame.shadows && farShadowValid()) ? 1 : 0);
    glUniform1f(m_locFarTexel, 1.0f / static_cast<float>(m_farSize));
    glUniform1f(m_locFarNormalOffset, p.coarse.normalOffset);
    glUniform1f(m_locFarDepthBias, p.coarse.depthBias);
    glUniform3fv(m_locLightDir, 1, p.sky.lightDir);
    glUniform3fv(m_locLightColor, 1, p.sky.lightColor);
    glUniformMatrix4fv(m_locView, 1, GL_FALSE, view);
    glUniform1i(m_locHdr, frame.hdr ? 1 : 0);
    glUniform1f(m_locClipY, frame.clipBelowY);
    glUniform1f(m_locTime, frame.time);
    glUniform1i(m_locTexture, 0);
    glUniform3fv(m_locSkyAmbient, 1, p.skyAmbient);
    glUniform3fv(m_locGroundAmbient, 1, p.groundAmbient);
    glUniform3fv(m_locFogColor, 1, p.fogColor);
    glUniform3fv(m_locSunDir, 1, p.sky.sunDir);
    glUniform3fv(m_locSunColor, 1, p.sunColor);
    glUniform1f(m_locDusk, p.sky.dusk);
    glUniform1f(m_locFogDensity, p.fogDensity);
    glUniform1f(m_locWetness,
                frame.wetness < 0.0f ? 0.0f : (frame.wetness > 1.0f ? 1.0f : frame.wetness));
    glUniform1i(m_locTranslucent, 0);
    glUniform1f(m_locDaylight, p.daylight);
    glUniform1f(m_locWaterLevel, frame.waterLevel);
    const float crystalLight[3] = {0.12f, 0.55f, 0.75f};
    glUniform3fv(m_locBlockLightColor, 1, crystalLight);

    m_headOn = p.headlightOn;
    glUniform1i(m_locHeadlightOn, p.headlightOn ? 1 : 0);
    if (p.headlightOn)
    {
        glUniform3fv(m_locHeadPos, 1, p.headPos);
        glUniform3fv(m_locHeadDir, 1, p.headDir);
        glUniform3fv(m_locHeadColor, 1, p.headColor);
    }

    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, m_farTexture);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, m_shadowTexture);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, 0); // the white default texture
    m_active = true;
}

void AdvancedLighting::end()
{
    if (!m_active)
        return;
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);
    glUseProgram(0);
    m_active = false;
}

void AdvancedLighting::setTranslucent(bool translucent)
{
    if (m_active)
        glUniform1i(m_locTranslucent, translucent ? 1 : 0);
}

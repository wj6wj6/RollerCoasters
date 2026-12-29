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
#include "BlockMesh.h"
#include "MatrixMath.h"
#include "LandWaterMotion.h"
#include "Materials.h"
#include "SkyHorizon.h"
#include "SunGlsl.h"

namespace
{

// The cloud shadows' map (setBakeCloudShadows): 512 x 512 texels of 4 units,
// 2048 units across. The clouds' smallest noise cells are some 90 units
// across, smooth (cubic) within: read back bilinearly they differ from
// what the light shader works out by under a thousandth.
const int kCloudMapSize = 512;
const float kCloudTexel = 4.0f;
const int kCloudUnit = 3; // the texture unit the light shader reads it on

const char *kCloudVertex = R"GLSL(
void main()
{
    gl_Position = gl_Vertex;
}
)GLSL";

// Pasted after "#version 120" and the sky's (SkyHorizon.h): each texel's
// cloud shadow, at its centre.
const char *kCloudFragment = R"GLSL(
uniform vec2 uCloudOrigin; // world x and z of the map's corner
uniform float uCloudTexel; // world units a texel
uniform vec3 uSunDir;
uniform float uTime;
uniform float uOvercast;
void main()
{
    vec2 xz = uCloudOrigin + gl_FragCoord.xy * uCloudTexel;
    gl_FragColor = vec4(skyCloudShadow(vec3(xz.x, 0.0, xz.y), uSunDir, uTime, uOvercast));
}
)GLSL";

// Pasted after "#version 120" and the island water's motion (LandWaterMotion.h).
const char *kVertexShader = R"GLSL(
// World space is recovered from the fixed function modelview matrix, so the
// existing glBegin/glEnd drawing code works unchanged.
uniform mat4 uInvView;
uniform mat4 uView;
uniform float uTime;
varying vec3 vWorldPos;
varying vec3 plantWind;
varying vec3 vWorldNormal;
varying vec4 vColor;
// emissive (negative on the island's water: -1 at its open surface, -0.5
// elsewhere); sway (when positive) or the warm light of lava and lanterns on
// a block that does not sway (as minus that); cool block light; sky light
varying vec4 vExtra;
// what the surface is made of (Materials::tag(), texture unit 2's s): 0 none
varying float vMaterial;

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
    vMaterial = gl_MultiTexCoord2.x;

    // Only what asks for it sways (the y of texture unit 1, below). Swaying
    // every green vertex up high, as for the old cone trees, also bent the
    // train's green cab and the riders' green shirts.

    // Kelp and sea grass sway in the current, the tips the most.
    plantWind = vec3(0.0);
    float sway = gl_MultiTexCoord1.y;
    if (sway > 0.0) {
        float phase = uTime * 0.9 + world.x * 0.05 + world.z * 0.04;
        plantWind = vec3(sin(phase) * 1.4 * sway, 1.0, cos(phase * 0.8 + 1.3) * sway);
        world.xz += plantWind.xz;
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
    // the reflection's water plane (begin(): GL_CLIP_PLANE0, in eye space)
    gl_ClipVertex = eyePos;
    gl_Position = gl_ProjectionMatrix * eyePos;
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

// One program from the two shaders, or 0 with the reason printed.
GLuint linkProgram(GLuint vs, GLuint fs)
{
    GLuint program = glCreateProgram();
    glAttachShader(program, vs);
    glAttachShader(program, fs);
    glLinkProgram(program);
    GLint linked = GL_FALSE;
    glGetProgramiv(program, GL_LINK_STATUS, &linked);
    if (linked != GL_TRUE)
    {
        char log[2048];
        glGetProgramInfoLog(program, static_cast<GLsizei>(sizeof(log)), nullptr, log);
        fprintf(stderr, "AdvancedLighting: shader link failed:\n%s\n", log);
        glDeleteProgram(program);
        return 0;
    }
    return program;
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
    m_initStep = 0;
    m_ok = false;
    m_active = false;
    m_shadowMapValid = false;
    m_programs[kCutout] = m_programs[kOpaque] = 0;
    m_clipping = false;
    m_shadowFbo = 0;
    m_shadowTexture = 0;
    m_shadowSize = m_wantShadowSize;
    m_inShadowPass = false;
    m_cascade = 0;
    m_farState = FarShadowState();
    m_farFbo = 0;
    m_farTexture = 0;
    m_farBaseFbo = 0;
    m_farBaseTexture = 0;
    m_cloudProgram = 0;
    m_cloudFbo = 0;
    m_cloudTexture = 0;
    m_cloudArea[3] = 0.0f;
    m_farSize = m_wantFarSize;
    m_stamp = SunLight::TrainStamp();
    m_previousFbo = 0;
    m_headOn = false;
    m_plan = SunLight::Plan();
}

void AdvancedLighting::releaseFramebuffer()
{
    for (unsigned int *fbo : {&m_shadowFbo, &m_farFbo, &m_farBaseFbo, &m_cloudFbo})
        if (*fbo)
        {
            glDeleteFramebuffers(1, fbo);
            *fbo = 0;
        }
    for (unsigned int *texture :
         {&m_shadowTexture, &m_farTexture, &m_farBaseTexture, &m_cloudTexture})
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

AdvancedLighting::Uniforms AdvancedLighting::locate(unsigned int program)
{
    Uniforms u;
    u.invView = glGetUniformLocation(program, "uInvView");
    u.lightMatrix = glGetUniformLocation(program, "uLightMatrix");
    u.shadowMap = glGetUniformLocation(program, "uShadowMap");
    u.farMatrix = glGetUniformLocation(program, "uFarMatrix");
    u.farShadowMap = glGetUniformLocation(program, "uFarShadowMap");
    u.farOn = glGetUniformLocation(program, "uFarOn");
    u.farTexel = glGetUniformLocation(program, "uFarTexel");
    u.farNormalOffset = glGetUniformLocation(program, "uFarNormalOffset");
    u.farDepthBias = glGetUniformLocation(program, "uFarDepthBias");
    u.shadowsOn = glGetUniformLocation(program, "uShadowsOn");
    u.shadowTexel = glGetUniformLocation(program, "uShadowTexel");
    u.normalOffset = glGetUniformLocation(program, "uNormalOffset");
    u.depthBias = glGetUniformLocation(program, "uDepthBias");
    u.lightDir = glGetUniformLocation(program, "uLightDir");
    u.lightColor = glGetUniformLocation(program, "uLightColor");
    u.skyAmbient = glGetUniformLocation(program, "uSkyAmbient");
    u.groundAmbient = glGetUniformLocation(program, "uGroundAmbient");
    u.fogColor = glGetUniformLocation(program, "uFogColor");
    u.sunDir = glGetUniformLocation(program, "uSunDir");
    u.sunColor = glGetUniformLocation(program, "uSunColor");
    u.dusk = glGetUniformLocation(program, "uDusk");
    u.fogDensity = glGetUniformLocation(program, "uFogDensity");
    u.headlightOn = glGetUniformLocation(program, "uHeadlightOn");
    u.headPos = glGetUniformLocation(program, "uHeadPos");
    u.headDir = glGetUniformLocation(program, "uHeadDir");
    u.guidePos = glGetUniformLocation(program, "uGuidePos");
    u.guideColor = glGetUniformLocation(program, "uGuideColor");
    u.headColor = glGetUniformLocation(program, "uHeadColor");
    u.hdr = glGetUniformLocation(program, "uHdr");
    u.time = glGetUniformLocation(program, "uTime");
    u.view = glGetUniformLocation(program, "uView");
    u.texture = glGetUniformLocation(program, "uTexture");
    u.waterLevel = glGetUniformLocation(program, "uWaterLevel");
    u.blockLightColor = glGetUniformLocation(program, "uBlockLightColor");
    u.wetness = glGetUniformLocation(program, "uWetness");
    u.translucent = glGetUniformLocation(program, "uTranslucent");
    u.daylight = glGetUniformLocation(program, "uDaylight");
    u.materialsOn = glGetUniformLocation(program, "uMaterialsOn");
    u.matReflect = glGetUniformLocation(program, "uMatReflect");
    u.matA = glGetUniformLocation(program, "uMatA");
    u.matB = glGetUniformLocation(program, "uMatB");
    u.zenith = glGetUniformLocation(program, "uZenith");
    u.horizon = glGetUniformLocation(program, "uHorizon");
    u.night = glGetUniformLocation(program, "uNight");
    u.overcast = glGetUniformLocation(program, "uOvercast");
    u.cloudMap = glGetUniformLocation(program, "uCloudMap");
    u.cloudArea = glGetUniformLocation(program, "uCloudArea");
    return u;
}

void AdvancedLighting::deletePrograms()
{
    if (m_cloudProgram)
    {
        glDeleteProgram(m_cloudProgram);
        m_cloudProgram = 0;
    }
    for (unsigned int &program : m_programs)
        if (program)
        {
            glDeleteProgram(program);
            program = 0;
        }
}

bool AdvancedLighting::makeShadowMaps()
{
    if (!makeShadowTarget(m_shadowSize, m_shadowTexture, m_shadowFbo))
        return false;
    // (none at a Shadows level without it: RenderPlan::shadows)
    if (m_farSize <= 0 || !makeShadowTarget(m_farSize, m_farTexture, m_farFbo))
    {
        if (m_farFbo)
            glDeleteFramebuffers(1, &m_farFbo);
        if (m_farTexture)
            glDeleteTextures(1, &m_farTexture);
        m_farFbo = m_farTexture = 0;
    }
    // The coarse map without the train, for stamping it (setStampFarTrain);
    // without it, or without glCopyImageSubData (OpenGL 4.3) to copy it,
    // the train is drawn into the coarse map with the rest.
    if (m_farTexture && glCopyImageSubData &&
        !makeShadowTarget(m_farSize, m_farBaseTexture, m_farBaseFbo))
    {
        if (m_farBaseFbo)
            glDeleteFramebuffers(1, &m_farBaseFbo);
        if (m_farBaseTexture)
            glDeleteTextures(1, &m_farBaseTexture);
        m_farBaseFbo = m_farBaseTexture = 0;
    }
    return true;
}

void AdvancedLighting::releaseShadowMaps()
{
    for (unsigned int *fbo : {&m_shadowFbo, &m_farFbo, &m_farBaseFbo})
        if (*fbo)
        {
            glDeleteFramebuffers(1, fbo);
            *fbo = 0;
        }
    for (unsigned int *texture : {&m_shadowTexture, &m_farTexture, &m_farBaseTexture})
        if (*texture)
        {
            glDeleteTextures(1, texture);
            *texture = 0;
        }
}

void AdvancedLighting::setShadowSizes(int fineSize, int farSize)
{
    // no size: the maps stay as they are (Shadows Off asks for Low's small
    // ones, RenderPlan::shadows, and draws no passes: frame.shadows)
    if (fineSize <= 0)
        return;
    farSize = farSize > 0 ? farSize : 0;
    // asked for before: made, or fallen back to High (not tried again
    // every frame; only another size tries again)
    if (fineSize == m_wantShadowSize && farSize == m_wantFarSize)
        return;
    m_wantShadowSize = fineSize;
    m_wantFarSize = farSize;
    if (!m_ok)
    {
        // (made at these sizes by init())
        m_shadowSize = fineSize;
        m_farSize = farSize;
        return;
    }
    if (fineSize == m_shadowSize && farSize == farShadowSize())
        return;
    // made again: nothing is in them until their next passes
    releaseShadowMaps();
    m_shadowMapValid = false;
    invalidateFarShadow();
    m_stamp = SunLight::TrainStamp();
    if (!makeShadowMapsOrHigh())
    {
        releaseShadowMaps();
        m_ok = false; // the fixed pipeline from now on, as on a card that cannot
    }
}

// The maps at the sizes asked for, or if the card cannot (memory), at
// High's, which it made before the levels.
bool AdvancedLighting::makeShadowMapsOrHigh()
{
    m_shadowSize = m_wantShadowSize;
    m_farSize = m_wantFarSize;
    if (makeShadowMaps())
        return true;
    releaseShadowMaps();
    m_shadowSize = 2048;
    m_farSize = 4096;
    return makeShadowMaps();
}

bool AdvancedLighting::init()
{
    while (!initStep())
    {
    }
    return m_ok;
}

bool AdvancedLighting::initStep()
{
    constexpr int kDone = 3;
    if (m_initStep >= kDone)
        return true;
    const int step = m_initStep++;
    bool made = true;
    if (step == 0)
        made = canInit() && makeLightProgram(kCutout);
    else if (step == 1)
        made = makeLightProgram(kOpaque);
    else
    {
        made = m_ok = makeTargets();
        if (m_ok)
            makeCloudShadows(); // (without them it is lit all the same)
    }
    if (!made)
    {
        deletePrograms();
        m_initStep = kDone; // not tried again
    }
    return m_initStep >= kDone;
}

// Shaders and framebuffer objects need OpenGL 2.0 and 3.0 (or the extensions).
bool AdvancedLighting::canInit()
{
    if (glCreateShader && glGenFramebuffers && glFramebufferTexture2D)
        return true;
    fprintf(stderr, "AdvancedLighting: OpenGL 3.0 is not available, using basic lighting\n");
    return false;
}

// The light shader, with or without the cut-out: the same fragment shader.
bool AdvancedLighting::makeLightProgram(int k)
{
    const char *vertexParts[3] = {"#version 120\n", kLandWaterMotionGlsl, kVertexShader};
    const std::string fragment = SunGlsl::openGlFragment(k == kCutout);
    const char *fragmentPart = fragment.c_str();
    const GLuint vs = compileShader(GL_VERTEX_SHADER, vertexParts, 3);
    const GLuint fs = compileShader(GL_FRAGMENT_SHADER, &fragmentPart, 1);
    m_programs[k] = vs && fs ? linkProgram(vs, fs) : 0;
    if (vs)
        glDeleteShader(vs);
    if (fs)
        glDeleteShader(fs);
    if (m_programs[k])
        m_uniforms[k] = locate(m_programs[k]);
    return m_programs[k] != 0;
}

bool AdvancedLighting::makeTargets()
{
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
    if (makeShadowMapsOrHigh())
        return true;
    releaseFramebuffer();
    return false;
}

// The cloud shadows' map and the program that fills it; without them
// the light shader works the cloud shadows out itself.
void AdvancedLighting::makeCloudShadows()
{
    {
        const char *cloudVertex[2] = {"#version 120\n", kCloudVertex};
        const char *cloudFragment[3] = {"#version 120\n", kSkyHorizonGlsl, kCloudFragment};
        const GLuint cvs = compileShader(GL_VERTEX_SHADER, cloudVertex, 2);
        const GLuint cfs = compileShader(GL_FRAGMENT_SHADER, cloudFragment, 3);
        m_cloudProgram = cvs && cfs ? linkProgram(cvs, cfs) : 0;
        if (cvs)
            glDeleteShader(cvs);
        if (cfs)
            glDeleteShader(cfs);
    }
    if (m_cloudProgram)
    {
        glGenTextures(1, &m_cloudTexture);
        glBindTexture(GL_TEXTURE_2D, m_cloudTexture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R16F, kCloudMapSize, kCloudMapSize, 0, GL_RED, GL_FLOAT,
                     nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindTexture(GL_TEXTURE_2D, 0);
        GLint previous = 0;
        glGetIntegerv(GL_FRAMEBUFFER_BINDING, &previous);
        glGenFramebuffers(1, &m_cloudFbo);
        glBindFramebuffer(GL_FRAMEBUFFER, m_cloudFbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_cloudTexture,
                               0);
        const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
        glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(previous));
        if (status != GL_FRAMEBUFFER_COMPLETE)
        {
            fprintf(stderr, "AdvancedLighting: cloud shadow framebuffer incomplete (0x%x)\n",
                    status);
            glDeleteFramebuffers(1, &m_cloudFbo);
            glDeleteTextures(1, &m_cloudTexture);
            glDeleteProgram(m_cloudProgram);
            m_cloudFbo = m_cloudTexture = m_cloudProgram = 0;
        }
    }
}

void AdvancedLighting::prepare(const LightingFrame &frame)
{
    m_shadowMapValid = false;
    m_plan.farUsed = false;
    m_plan.farNeedsUpdate = false;
    m_plan.farTrain = false;
    m_stamp.needed = false;
    m_cloudArea[3] = m_cloudShadows ? 0.0f : -1.0f; // (-1: Clouds Off, none)
    if (!m_ok)
        return;
    SunLight::plan(frame, m_shadowSize, m_farTexture ? m_farSize : 0, m_farState, m_plan,
                   stamping());
    // The stamp again when the coarse map under it is drawn again, or the
    // train moves in it, or comes out of it (its shadow wiped off).
    if (stamping())
        m_stamp.update(m_plan, frame, m_farSize);
    if (m_bakeClouds && m_cloudShadows && m_cloudProgram)
        bakeCloudShadows(frame);
}

void AdvancedLighting::bakeCloudShadows(const LightingFrame &frame)
{
    // Round the focus (or the shadow casters' middle), its corner on the
    // texel grid, so a texel stays on the same ground as the camera moves.
    float middle[3];
    for (int i = 0; i < 3; ++i)
        middle[i] =
            frame.hasFocus ? frame.focus[i] : 0.5f * (frame.casterMin[i] + frame.casterMax[i]);
    const float reach = kCloudTexel * static_cast<float>(kCloudMapSize);
    const float x0 = floorf((middle[0] - reach * 0.5f) / kCloudTexel) * kCloudTexel;
    const float z0 = floorf((middle[2] - reach * 0.5f) / kCloudTexel) * kCloudTexel;

    GLint previousDraw = 0, previousRead = 0, previousProgram = 0;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &previousDraw);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &previousRead);
    glGetIntegerv(GL_CURRENT_PROGRAM, &previousProgram);
    glPushAttrib(GL_VIEWPORT_BIT | GL_ENABLE_BIT | GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glBindFramebuffer(GL_FRAMEBUFFER, m_cloudFbo);
    glViewport(0, 0, kCloudMapSize, kCloudMapSize);
    for (GLenum cap : {GL_DEPTH_TEST, GL_BLEND, GL_CULL_FACE, GL_SCISSOR_TEST, GL_STENCIL_TEST,
                       GL_ALPHA_TEST, GL_CLIP_PLANE0})
        glDisable(cap);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glUseProgram(m_cloudProgram);
    glUniform2f(glGetUniformLocation(m_cloudProgram, "uCloudOrigin"), x0, z0);
    glUniform1f(glGetUniformLocation(m_cloudProgram, "uCloudTexel"), kCloudTexel);
    glUniform3fv(glGetUniformLocation(m_cloudProgram, "uSunDir"), 1, m_plan.sky.sunDir);
    glUniform1f(glGetUniformLocation(m_cloudProgram, "uTime"), frame.time);
    glUniform1f(glGetUniformLocation(m_cloudProgram, "uOvercast"), m_plan.sky.overcast);
    glBegin(GL_QUADS);
    glVertex2f(-1.0f, -1.0f);
    glVertex2f(1.0f, -1.0f);
    glVertex2f(1.0f, 1.0f);
    glVertex2f(-1.0f, 1.0f);
    glEnd();
    glUseProgram(static_cast<GLuint>(previousProgram));
    // the frame buffers back before the draw buffer is (GL_COLOR_BUFFER_BIT):
    // the caller's may not suit this one
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(previousDraw));
    glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(previousRead));
    glPopAttrib();

    m_cloudArea[0] = x0;
    m_cloudArea[1] = z0;
    m_cloudArea[2] = 1.0f / reach;
    m_cloudArea[3] = 1.0f;
}

void AdvancedLighting::setStampFarTrain(bool on)
{
    if (on == m_stampTrain)
        return;
    // the coarse map is drawn into another texture now: draw it again
    m_stampTrain = on;
    m_farState.valid = false;
    m_stamp.hasTrain = false;
}

void AdvancedLighting::beginShadowPass(int cascade)
{
    if (!m_ok)
        return;
    m_cascade = cascade >= 1 && m_plan.farUsed ? (cascade == 2 && stamping() ? 2 : 1) : 0;
    m_inShadowPass = true;
    const bool coarse = m_cascade >= 1;

    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &m_previousFbo);
    // While stamping: the coarse map without the train goes into its own
    // texture; the stamp starts from a copy of it.
    GLuint target = coarse ? m_farFbo : m_shadowFbo;
    if (m_cascade == 1 && stamping())
        target = m_farBaseFbo;

    glPushAttrib(GL_VIEWPORT_BIT | GL_ENABLE_BIT | GL_COLOR_BUFFER_BIT | GL_POLYGON_BIT |
                 GL_CURRENT_BIT | GL_DEPTH_BUFFER_BIT | GL_SCISSOR_BIT);
    if (m_cascade == 2)
    {
        // Off the copy with the train where it was: the whole map when it
        // was drawn again this frame, else only round where the train was.
        // The train is then drawn only round where it is now.
        glDisable(GL_SCISSOR_TEST);
        glDepthMask(GL_TRUE);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, m_farBaseFbo);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, m_farFbo);
        if (m_stamp.whole)
            glBlitFramebuffer(0, 0, m_farSize, m_farSize, 0, 0, m_farSize, m_farSize,
                              GL_DEPTH_BUFFER_BIT, GL_NEAREST);
        else if (m_stamp.hasTrain)
        {
            const int *r = m_stamp.rect;
            glCopyImageSubData(m_farBaseTexture, GL_TEXTURE_2D, 0, r[0], r[1], 0, m_farTexture,
                               GL_TEXTURE_2D, 0, r[0], r[1], 0, r[2] - r[0], r[3] - r[1], 1);
        }
        if (m_plan.farTrain)
        {
            const int *r = m_stamp.trainRect;
            glEnable(GL_SCISSOR_TEST);
            glScissor(r[0], r[1], r[2] - r[0], r[3] - r[1]);
        }
    }
    glMatrixMode(GL_PROJECTION);
    glPushMatrix();
    glLoadMatrixf(coarse ? m_plan.coarse.projection : m_plan.fine.projection);
    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    glLoadMatrixf(coarse ? m_plan.coarse.view : m_plan.fine.view);

    glUseProgram(0);
    glBindFramebuffer(GL_FRAMEBUFFER, target);
    glViewport(0, 0, coarse ? m_farSize : m_shadowSize, coarse ? m_farSize : m_shadowSize);
    glDepthMask(GL_TRUE);
    if (m_cascade != 2)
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
    if (m_cascade == 2)
    {
        m_stamp.drawn(m_plan.farTrain);
    }
    else if (m_cascade == 1)
    {
        m_farState.valid = true;
        m_plan.farNeedsUpdate = false;
    }
    else
        m_shadowMapValid = true;
}

void AdvancedLighting::setUniforms(const Uniforms &u, const LightingFrame &frame,
                                   const float view[16], const float invView[16])
{
    const SunLight::Plan &p = m_plan;
    glUniformMatrix4fv(u.invView, 1, GL_FALSE, invView);
    glUniformMatrix4fv(u.lightMatrix, 1, GL_FALSE, p.fine.matrix);
    glUniform1i(u.shadowMap, 1);
    glUniform1i(u.shadowsOn, (frame.shadows && m_shadowMapValid) ? 1 : 0);
    glUniform1f(u.shadowTexel, p.fine.texel);
    glUniform1f(u.normalOffset, p.fine.normalOffset);
    glUniform1f(u.depthBias, p.fine.depthBias);
    glUniformMatrix4fv(u.farMatrix, 1, GL_FALSE, p.coarse.matrix);
    glUniform1i(u.farShadowMap, 2);
    glUniform1i(u.farOn, (frame.shadows && farShadowValid()) ? 1 : 0);
    glUniform1f(u.farTexel, p.coarse.texel);
    glUniform1f(u.farNormalOffset, p.coarse.normalOffset);
    glUniform1f(u.farDepthBias, p.coarse.depthBias);
    glUniform3fv(u.lightDir, 1, p.sky.lightDir);
    glUniform3fv(u.lightColor, 1, p.sky.lightColor);
    glUniformMatrix4fv(u.view, 1, GL_FALSE, view);
    glUniform1i(u.hdr, frame.hdr ? 1 : 0);
    glUniform1f(u.time, frame.time);
    glUniform1i(u.texture, 0);
    glUniform3fv(u.skyAmbient, 1, p.skyAmbient);
    glUniform3fv(u.groundAmbient, 1, p.groundAmbient);
    glUniform3fv(u.fogColor, 1, p.fogColor);
    glUniform3fv(u.sunDir, 1, p.sky.sunDir);
    glUniform3fv(u.sunColor, 1, p.sunColor);
    glUniform1f(u.dusk, p.sky.dusk);
    glUniform1f(u.fogDensity, SunLight::fogDensity(frame));
    glUniform1f(u.wetness,
                frame.wetness < 0.0f ? 0.0f : (frame.wetness > 1.0f ? 1.0f : frame.wetness));
    glUniform1i(u.translucent, 0);
    glUniform1f(u.daylight, p.daylight);
    glUniform1f(u.night, p.sky.night);
    glUniform1f(u.overcast, p.sky.overcast);
    glUniform1i(u.cloudMap, kCloudUnit);
    glUniform4fv(u.cloudArea, 1, m_cloudArea);
    glUniform1f(u.waterLevel, frame.waterLevel);
    const float crystalLight[3] = {0.12f, 0.55f, 0.75f};
    glUniform3fv(u.blockLightColor, 1, crystalLight);

    // Special materials: their numbers, and how their reflections are drawn
    // (the post pass traces them only in the pass that says so).
    const bool materials = frame.materials != nullptr;
    glUniform1i(u.materialsOn, materials ? 1 : 0);
    if (materials)
    {
        float a[Materials::Count * 4];
        float b[Materials::Count * 4];
        frame.materials->uniforms(a, b);
        glUniform4fv(u.matA, Materials::Count, a);
        glUniform4fv(u.matB, Materials::Count, b);
        int reflect = frame.materialReflections;
        if (reflect == static_cast<int>(Materials::Reflections::Screen) && !frame.materialsInPost)
            reflect = static_cast<int>(Materials::Reflections::Sky);
        glUniform1i(u.matReflect, reflect);
        glUniform3fv(u.zenith, 1, p.sky.zenith);
        glUniform3fv(u.horizon, 1, p.sky.horizon);
    }

    glUniform3fv(u.guidePos, 1, p.guidePos);
    glUniform3fv(u.guideColor, 1, p.guideColor);
    glUniform1i(u.headlightOn, p.headlightOn ? 1 : 0);
    if (p.headlightOn)
    {
        glUniform3fv(u.headPos, 1, p.headPos);
        glUniform3fv(u.headDir, 1, p.headDir);
        glUniform3fv(u.headColor, 1, p.headColor);
    }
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

    // both programs alike; the one with the cut-out stays bound, as anything
    // drawn through the shader may need it (BlockMesh switches per texture)
    for (int k : {kOpaque, kCutout})
    {
        glUseProgram(m_programs[k]);
        setUniforms(m_uniforms[k], frame, view, invView);
    }
    m_headOn = m_plan.headlightOn;
    BlockMesh::setCutoutPrograms(m_programs[kCutout], m_programs[kOpaque]);

    // The mirrored picture leaves out what is below the water: the plane
    // y = clipBelowY in world space, which glClipPlane() takes through the
    // modelview matrix of now (the camera's), into eye space, where the
    // vertex shader's gl_ClipVertex is.
    m_clipping = frame.clipBelowY > -1.0e8f;
    if (m_clipping)
    {
        const GLdouble plane[4] = {0.0, 1.0, 0.0, -static_cast<GLdouble>(frame.clipBelowY)};
        glClipPlane(GL_CLIP_PLANE0, plane);
        glEnable(GL_CLIP_PLANE0);
    }

    glActiveTexture(GL_TEXTURE0 + kCloudUnit);
    glBindTexture(GL_TEXTURE_2D, m_cloudTexture);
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
    if (m_clipping)
        glDisable(GL_CLIP_PLANE0);
    m_clipping = false;
    BlockMesh::setCutoutPrograms(0, 0);
    glActiveTexture(GL_TEXTURE0 + kCloudUnit);
    glBindTexture(GL_TEXTURE_2D, 0);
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
    if (!m_active)
        return;
    // in both programs; the one with the cut-out bound again after
    for (int k : {kOpaque, kCutout})
    {
        glUseProgram(m_programs[k]);
        glUniform1i(m_uniforms[k].translucent, translucent ? 1 : 0);
    }
}

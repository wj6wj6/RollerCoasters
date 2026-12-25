/************************************************************************
     File:        BlockMesh.cpp

     Comment:     See BlockMesh.h.
*************************************************************************/

#ifdef _WIN32
#include <windows.h>
#endif
#include <glad/glad.h>

#include <math.h>
#include <string.h>
#include <algorithm>
#include <cstddef>
#include <cstdio>

#include "BlockMesh.h"
#include "PixelArt.h"

namespace BlockMesh
{

namespace
{

signed char normalByte(float v)
{
    const float scaled = roundf(v * 127.0f);
    return static_cast<signed char>(scaled > 127.0f ? 127.0f
                                                    : (scaled < -127.0f ? -127.0f : scaled));
}

unsigned char colorByte(float v)
{
    const float scaled = roundf(v * 255.0f);
    return static_cast<unsigned char>(scaled > 255.0f ? 255.0f : (scaled < 0.0f ? 0.0f : scaled));
}

// The blocks shader for OpenGL: Lights's sums, in the GLSL 1.20 the rest
// of the program's shaders use; src/Render/shaders/blocks.vert and blocks.frag are
// the same for Vulkan. The vertices come in through the fixed attributes
// (gl_Vertex, gl_Normal, gl_Color, gl_MultiTexCoord0) that Arena::draw()
// sets. ftransform() puts each vertex exactly where the fixed pipeline
// would, so blocks drawn this way and things still drawn the old way
// (drawMoving's boxes, the water's two passes) meet without gaps.
const char *const kVertexShader = R"(#version 120
uniform bool lit;
uniform vec3 ambient;
uniform vec3 lightDirection[3];
uniform vec3 lightDiffuse[3];
// the lamp (Spot, phase 3e): position (w: 1 on), direction (w: cos of the
// cutoff), diffuse (w: the exponent), attenuation
uniform vec4 spotPosition;
uniform vec4 spotDirection;
uniform vec4 spotDiffuse;
uniform vec3 spotAttenuation;
varying vec2 uv;
varying vec4 color;
varying vec3 glow; // the lamp's light, added after the clamp
void main()
{
    gl_Position = ftransform();
    uv = gl_MultiTexCoord0.xy;
    vec4 c = gl_Color;
    glow = vec3(0.0);
    if (lit)
    {
        vec3 light = ambient;
        for (int i = 0; i < 3; ++i)
            light += lightDiffuse[i] * max(dot(gl_Normal, lightDirection[i]), 0.0);
        if (spotPosition.w > 0.5)
        {
            vec3 toLamp = spotPosition.xyz - gl_Vertex.xyz;
            float d = length(toLamp);
            toLamp /= max(d, 0.0001);
            float facing = dot(-toLamp, spotDirection.xyz);
            float spot = spotDirection.w <= -1.0
                             ? 1.0
                             : (facing >= spotDirection.w ? pow(max(facing, 0.0), spotDiffuse.w) : 0.0);
            float reach = spot / (spotAttenuation.x + spotAttenuation.y * d +
                                  spotAttenuation.z * d * d);
            glow = c.rgb * spotDiffuse.rgb * (reach * max(dot(gl_Normal, toLamp), 0.0));
        }
        c.rgb = min(c.rgb * light, 1.0);
    }
    color = c;
}
)";

const char *const kFragmentShader = R"(#version 120
uniform sampler2D blockTexture;
uniform bool textured;
varying vec2 uv;
varying vec4 color;
varying vec3 glow;
void main()
{
    vec4 c = vec4(color.rgb + glow, color.a);
    if (textured)
        c *= texture2D(blockTexture, uv); // GL_MODULATE
    gl_FragColor = c;
}
)";

struct Shader
{
    GLuint program = 0;
    bool failed = false; // did not build: said once, the fixed pipeline draws
    GLint lit = -1, ambient = -1, direction = -1, diffuse = -1, textured = -1;
    GLint spotPosition = -1, spotDirection = -1, spotDiffuse = -1, spotAttenuation = -1;
};
Shader g_shader;
bool g_useShader = true;
GLuint g_cutoutProgram = 0, g_opaqueProgram = 0; // setCutoutPrograms()

GLuint compile(GLenum type, const char *source)
{
    GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    GLint ok = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (ok != GL_TRUE)
    {
        char log[1024];
        glGetShaderInfoLog(shader, static_cast<GLsizei>(sizeof(log)), nullptr, log);
        std::fprintf(stderr, "BlockMesh: shader compile failed:\n%s\n", log);
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

bool makeShader()
{
    if (g_shader.program != 0)
        return true;
    if (g_shader.failed || !GLAD_GL_VERSION_2_0)
        return false;
    const GLuint vertex = compile(GL_VERTEX_SHADER, kVertexShader);
    const GLuint fragment = compile(GL_FRAGMENT_SHADER, kFragmentShader);
    GLuint program = 0;
    if (vertex && fragment)
    {
        program = glCreateProgram();
        glAttachShader(program, vertex);
        glAttachShader(program, fragment);
        glLinkProgram(program);
        GLint ok = GL_FALSE;
        glGetProgramiv(program, GL_LINK_STATUS, &ok);
        if (ok != GL_TRUE)
        {
            char log[1024];
            glGetProgramInfoLog(program, static_cast<GLsizei>(sizeof(log)), nullptr, log);
            std::fprintf(stderr, "BlockMesh: shader link failed:\n%s\n", log);
            glDeleteProgram(program);
            program = 0;
        }
    }
    if (vertex)
        glDeleteShader(vertex);
    if (fragment)
        glDeleteShader(fragment);
    if (!program)
    {
        g_shader.failed = true;
        return false;
    }
    g_shader.program = program;
    g_shader.lit = glGetUniformLocation(program, "lit");
    g_shader.ambient = glGetUniformLocation(program, "ambient");
    g_shader.direction = glGetUniformLocation(program, "lightDirection");
    g_shader.diffuse = glGetUniformLocation(program, "lightDiffuse");
    g_shader.textured = glGetUniformLocation(program, "textured");
    g_shader.spotPosition = glGetUniformLocation(program, "spotPosition");
    g_shader.spotDirection = glGetUniformLocation(program, "spotDirection");
    g_shader.spotDiffuse = glGetUniformLocation(program, "spotDiffuse");
    g_shader.spotAttenuation = glGetUniformLocation(program, "spotAttenuation");
    glUseProgram(program);
    glUniform1i(glGetUniformLocation(program, "blockTexture"), 0); // texture unit 0
    glUseProgram(0);
    return true;
}

// The inverse of a 3 x 3 matrix (column-major, as OpenGL's); false when it
// has none.
bool invert3(const float m[9], float out[9])
{
    const float a = m[0], b = m[3], c = m[6];
    const float d = m[1], e = m[4], f = m[7];
    const float g = m[2], h = m[5], i = m[8];
    const float A = e * i - f * h, B = -(d * i - f * g), C = d * h - e * g;
    const float det = a * A + b * B + c * C;
    if (fabsf(det) < 1e-12f)
        return false;
    const float k = 1.0f / det;
    // rows of the inverse, stored column-major
    const float r[9] = {A * k, -(b * i - c * h) * k, (b * f - c * e) * k,
                        B * k, (a * i - c * g) * k,  -(a * f - c * d) * k,
                        C * k, -(a * h - b * g) * k, (a * e - b * d) * k};
    for (int row = 0; row < 3; ++row)
        for (int col = 0; col < 3; ++col)
            out[col * 3 + row] = r[row * 3 + col];
    return true;
}

} // namespace

Lights basicLights(bool topView)
{
    Lights lights;
    // the light model's default 0.2 plus GL_LIGHT0's 0.3
    for (int k = 0; k < 3; ++k)
        lights.ambient[k] = 0.2f + 0.3f;
    const float s = 1.0f / sqrtf(2.0f);
    const float directions[3][3] = {{0.0f, s, s}, {1.0f, 0.0f, 0.0f}, {0.0f, -1.0f, 0.0f}};
    const float diffuse[3][3] = {{1.0f, 1.0f, 1.0f}, {0.5f, 0.5f, 0.1f}, {0.1f, 0.1f, 0.3f}};
    for (int i = 0; i < 3; ++i)
        for (int k = 0; k < 3; ++k)
        {
            lights.direction[i][k] = directions[i][k];
            lights.diffuse[i][k] = (topView && i > 0) ? 0.0f : diffuse[i][k];
        }
    return lights;
}

bool fixedLights(Lights &lights)
{
    lights = Lights();
    lights.on = glIsEnabled(GL_LIGHTING) == GL_TRUE;
    if (!lights.on)
        return true;
    GLint value = 0;
    if (!glIsEnabled(GL_COLOR_MATERIAL))
        return false;
    glGetIntegerv(GL_COLOR_MATERIAL_PARAMETER, &value);
    if (value != GL_AMBIENT_AND_DIFFUSE)
        return false;
    glGetIntegerv(GL_COLOR_MATERIAL_FACE, &value); // the front faces must follow the colour
    if (value != GL_FRONT_AND_BACK && value != GL_FRONT)
        return false;
    glGetIntegerv(GL_LIGHT_MODEL_TWO_SIDE, &value);
    if (value != 0)
        return false;
    float material[4];
    for (GLenum what : {GL_SPECULAR, GL_EMISSION})
    {
        glGetMaterialfv(GL_FRONT, what, material);
        if (material[0] != 0.0f || material[1] != 0.0f || material[2] != 0.0f)
            return false;
    }
    float model[4];
    glGetFloatv(GL_LIGHT_MODEL_AMBIENT, model);
    for (int k = 0; k < 3; ++k)
        lights.ambient[k] = model[k];
    // OpenGL keeps a light's direction in eye space (as glLightfv was given
    // it, times the modelview matrix then); the shader works in world space,
    // so back through the modelview matrix of now (the camera's).
    float modelview[16], m[9], inverse[9];
    glGetFloatv(GL_MODELVIEW_MATRIX, modelview);
    for (int col = 0; col < 3; ++col)
        for (int row = 0; row < 3; ++row)
            m[col * 3 + row] = modelview[col * 4 + row];
    if (!invert3(m, inverse))
        return false;
    GLint maxLights = 8;
    glGetIntegerv(GL_MAX_LIGHTS, &maxLights);
    int used = 0;
    for (int i = 0; i < maxLights; ++i)
    {
        const GLenum light = static_cast<GLenum>(GL_LIGHT0 + i);
        if (!glIsEnabled(light))
            continue;
        float position[4], ambient[4], diffuse[4];
        glGetLightfv(light, GL_POSITION, position);
        glGetLightfv(light, GL_AMBIENT, ambient);
        glGetLightfv(light, GL_DIFFUSE, diffuse);
        if (position[3] != 0.0f)
        {
            // a lamp at a point (phase 3e: the headlight): one, with no
            // ambient colour of its own
            if (lights.spot.on || position[3] != 1.0f || ambient[0] != 0.0f || ambient[1] != 0.0f ||
                ambient[2] != 0.0f)
                return false;
            Spot &spot = lights.spot;
            spot.on = true;
            float direction[3];
            glGetLightfv(light, GL_SPOT_DIRECTION, direction);
            glGetLightfv(light, GL_SPOT_CUTOFF, &spot.cutoff);
            glGetLightfv(light, GL_SPOT_EXPONENT, &spot.exponent);
            glGetLightfv(light, GL_CONSTANT_ATTENUATION, &spot.attenuation[0]);
            glGetLightfv(light, GL_LINEAR_ATTENUATION, &spot.attenuation[1]);
            glGetLightfv(light, GL_QUADRATIC_ATTENUATION, &spot.attenuation[2]);
            // back through the modelview matrix: the point less the
            // matrix's move, then turned back; the way only turned back
            const float moved[3] = {position[0] - modelview[12], position[1] - modelview[13],
                                    position[2] - modelview[14]};
            float length = 0.0f;
            for (int k = 0; k < 3; ++k)
            {
                spot.position[k] = inverse[0 * 3 + k] * moved[0] + inverse[1 * 3 + k] * moved[1] +
                                   inverse[2 * 3 + k] * moved[2];
                spot.direction[k] = inverse[0 * 3 + k] * direction[0] +
                                    inverse[1 * 3 + k] * direction[1] +
                                    inverse[2 * 3 + k] * direction[2];
                spot.diffuse[k] = diffuse[k];
                length += spot.direction[k] * spot.direction[k];
            }
            length = sqrtf(length);
            if (length <= 0.0f)
                return false;
            for (float &k : spot.direction)
                k /= length;
            continue;
        }
        if (used == 3)
            return false;
        const float length = sqrtf(position[0] * position[0] + position[1] * position[1] +
                                   position[2] * position[2]);
        if (length <= 0.0f)
            return false;
        for (int k = 0; k < 3; ++k)
        {
            lights.ambient[k] += ambient[k];
            lights.diffuse[used][k] = diffuse[k];
            lights.direction[used][k] =
                (inverse[0 * 3 + k] * position[0] + inverse[1 * 3 + k] * position[1] +
                 inverse[2 * 3 + k] * position[2]) /
                length;
        }
        ++used;
    }
    return true;
}

float cosCutoff(const Spot &spot)
{
    return spot.cutoff >= 180.0f ? -1.0f : cosf(spot.cutoff * 3.14159265f / 180.0f);
}

void setSpotLight(const Spot &spot)
{
    const GLenum light = static_cast<GLenum>(GL_LIGHT0 + kSpotLight);
    if (!spot.on)
    {
        glDisable(light);
        return;
    }
    const GLfloat position[4] = {spot.position[0], spot.position[1], spot.position[2], 1.0f};
    const GLfloat diffuse[4] = {spot.diffuse[0], spot.diffuse[1], spot.diffuse[2], 1.0f};
    const GLfloat none[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    glLightfv(light, GL_POSITION, position);
    glLightfv(light, GL_SPOT_DIRECTION, spot.direction);
    glLightf(light, GL_SPOT_CUTOFF, spot.cutoff);
    glLightf(light, GL_SPOT_EXPONENT, spot.exponent);
    glLightf(light, GL_CONSTANT_ATTENUATION, spot.attenuation[0]);
    glLightf(light, GL_LINEAR_ATTENUATION, spot.attenuation[1]);
    glLightf(light, GL_QUADRATIC_ATTENUATION, spot.attenuation[2]);
    glLightfv(light, GL_DIFFUSE, diffuse);
    glLightfv(light, GL_AMBIENT, none);
    glLightfv(light, GL_SPECULAR, none);
    glEnable(light);
}

void forgetShader()
{
    g_shader = Shader();
    g_cutoutProgram = g_opaqueProgram = 0; // AdvancedLighting's, gone with the context
}

void useShader(bool on)
{
    g_useShader = on;
}

void setCutoutPrograms(unsigned int cutout, unsigned int opaque)
{
    g_cutoutProgram = cutout;
    g_opaqueProgram = opaque;
}

Mesh pack(const Batches &batches, const std::vector<unsigned int> &textures,
          const std::vector<float> &materials)
{
    Mesh mesh;
    size_t total = 0;
    for (const std::vector<Vertex> &batch : batches)
        total += batch.size();
    mesh.memory.reserve(total);
    for (size_t t = 0; t < batches.size(); ++t)
    {
        const std::vector<Vertex> &batch = batches[t];
        if (batch.empty())
            continue;
        Range range;
        range.texture = t < textures.size() ? textures[t] : 0u;
        range.first = static_cast<int>(mesh.memory.size());
        range.count = static_cast<int>(batch.size());
        range.material = t < materials.size() ? materials[t] : 0.0f;
        mesh.ranges.push_back(range);
        for (const Vertex &v : batch)
        {
            PackedVertex p;
            for (int k = 0; k < 3; ++k)
            {
                p.pos[k] = v.pos[k];
                p.normal[k] = normalByte(v.normal[k]);
                p.color[k] = colorByte(v.color[k]);
            }
            p.normal[3] = 0;
            p.color[3] = v.foliage > 0.5f ? 254 : 255;
            p.uv[0] = v.uv[0];
            p.uv[1] = v.uv[1];
            for (int k = 0; k < 4; ++k)
                p.extra[k] = v.extra[k];
            mesh.memory.push_back(p);
        }
        mesh.last = batch.back();
    }
    return mesh;
}

size_t bytes(const Mesh &mesh)
{
    size_t count = 0;
    for (const Range &range : mesh.ranges)
        count += static_cast<size_t>(range.count);
    return count * sizeof(PackedVertex);
}

namespace
{
template <typename V> void grow(const V &v, bool &any, float lo[3], float hi[3])
{
    for (int k = 0; k < 3; ++k)
    {
        lo[k] = any ? (std::min)(lo[k], v.pos[k]) : v.pos[k];
        hi[k] = any ? (std::max)(hi[k], v.pos[k]) : v.pos[k];
    }
    any = true;
}

bool widen(bool any, float margin, float box[2][3], float lo[3], float hi[3])
{
    if (!any)
        return false;
    for (int k = 0; k < 3; ++k)
    {
        lo[k] = box[0][k] - margin;
        hi[k] = box[1][k] + margin;
    }
    return true;
}
} // namespace

bool bounds(const Batches &batches, float margin, float lo[3], float hi[3])
{
    bool any = false;
    float box[2][3];
    for (const std::vector<Vertex> &batch : batches)
        for (const Vertex &v : batch)
            grow(v, any, box[0], box[1]);
    return widen(any, margin, box, lo, hi);
}

bool bounds(const std::vector<PackedVertex> &vertices, float margin, float lo[3], float hi[3])
{
    bool any = false;
    float box[2][3];
    for (const PackedVertex &v : vertices)
        grow(v, any, box[0], box[1]);
    return widen(any, margin, box, lo, hi);
}

int windowFor(const char *vendor)
{
    return vendor && strstr(vendor, "NVIDIA") ? 0 : 1;
}

int drawWindow()
{
    static int window = -1;
    if (window < 0)
        window = windowFor(reinterpret_cast<const char *>(glGetString(GL_VENDOR)));
    return window;
}

namespace
{
// The determinant of a 4 x 4 matrix (its layout does not change it).
double determinant(const float m[16])
{
    double d = 0.0;
    for (int c = 0; c < 4; ++c)
    {
        // the 3 x 3 minor without row 0 and column c
        double minor[9];
        int k = 0;
        for (int col = 0; col < 4; ++col)
            if (col != c)
                for (int row = 1; row < 4; ++row)
                    minor[k++] = m[col * 4 + row];
        const double m3 = minor[0] * (minor[4] * minor[8] - minor[7] * minor[5]) -
                          minor[3] * (minor[1] * minor[8] - minor[7] * minor[2]) +
                          minor[6] * (minor[1] * minor[5] - minor[4] * minor[2]);
        d += ((c & 1) ? -1.0 : 1.0) * m[c * 4] * m3;
    }
    return d;
}
} // namespace

bool counterClockwiseFront(const float modelview[16], const float projection[16])
{
    // Where w > 0 the projection's divide keeps the turn of what the whole
    // transform makes of a face, so the sign of its determinant decides.
    // OpenGL's own projections (glFrustum, gluPerspective, glOrtho with
    // near < far) have a negative one, and a camera's modelview (turns and
    // moves) a positive one: together negative, the winding kept.
    return determinant(modelview) * determinant(projection) < 0.0;
}

Arena::Arena(int pageVertices) : m_pageVertices(pageVertices > 0 ? pageVertices : 1)
{
}

Mesh Arena::add(Mesh packed)
{
    Mesh mesh;
    mesh.last = packed.last;
    const int count = static_cast<int>(packed.memory.size());
    if (count == 0)
        return mesh;
    if (m_pages.empty() || m_pages.back().capacity - m_pages.back().used < count)
    {
        // a new page (also after compact(), which leaves no room)
        Page page;
        page.capacity = count > m_pageVertices ? count : m_pageVertices;
        page.group = static_cast<int>(m_pages.size());
        if (GLAD_GL_VERSION_1_5)
        {
            GLuint buffer = 0;
            glGenBuffers(1, &buffer);
            glBindBuffer(GL_ARRAY_BUFFER, buffer);
            glBufferData(GL_ARRAY_BUFFER,
                         static_cast<GLsizeiptr>(page.capacity) *
                             static_cast<GLsizeiptr>(sizeof(PackedVertex)),
                         nullptr, GL_STATIC_DRAW);
            glBindBuffer(GL_ARRAY_BUFFER, 0);
            page.buffer = buffer;
        }
        else
        {
            page.memory.reserve(static_cast<size_t>(page.capacity));
        }
        m_pages.push_back(std::move(page));
    }
    Page &page = m_pages.back();
    if (page.buffer != 0)
    {
        glBindBuffer(GL_ARRAY_BUFFER, page.buffer);
        glBufferSubData(
            GL_ARRAY_BUFFER,
            static_cast<GLintptr>(page.used) * static_cast<GLintptr>(sizeof(PackedVertex)),
            static_cast<GLsizeiptr>(count) * static_cast<GLsizeiptr>(sizeof(PackedVertex)),
            packed.memory.data());
        glBindBuffer(GL_ARRAY_BUFFER, 0);
    }
    else
    {
        page.memory.insert(page.memory.end(), packed.memory.begin(), packed.memory.end());
    }
    mesh.page = static_cast<int>(m_pages.size()) - 1;
    mesh.ranges = std::move(packed.ranges);
    for (Range &range : mesh.ranges)
        range.first += page.used;
    page.used += count;
    return mesh;
}

void Arena::compact()
{
    if (m_pages.empty() || !GLAD_GL_VERSION_3_1)
        return;
    int total = 0;
    bool single = true;
    for (const Page &page : m_pages)
    {
        if (page.buffer == 0)
            return; // in memory: nothing to give back
        total += page.used;
        single = single && page.buffer == m_pages[0].buffer;
    }
    if (single && capacity() == bytes())
        return; // already one buffer with no spare room
    const GLsizeiptr stride = static_cast<GLsizeiptr>(sizeof(PackedVertex));
    GLuint buffer = 0;
    glGenBuffers(1, &buffer);
    glBindBuffer(GL_COPY_WRITE_BUFFER, buffer);
    glBufferData(GL_COPY_WRITE_BUFFER, static_cast<GLsizeiptr>(total) * stride, nullptr,
                 GL_STATIC_DRAW);
    std::vector<GLuint> old;
    int base = 0;
    for (Page &page : m_pages)
    {
        glBindBuffer(GL_COPY_READ_BUFFER, page.buffer);
        glCopyBufferSubData(
            GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, static_cast<GLintptr>(page.base) * stride,
            static_cast<GLintptr>(base) * stride, static_cast<GLsizeiptr>(page.used) * stride);
        if (std::find(old.begin(), old.end(), page.buffer) == old.end())
            old.push_back(page.buffer);
        page.buffer = buffer;
        page.base = base;
        page.capacity = page.used;
        page.group = 0;
        base += page.used;
    }
    glBindBuffer(GL_COPY_READ_BUFFER, 0);
    glBindBuffer(GL_COPY_WRITE_BUFFER, 0);
    glDeleteBuffers(static_cast<GLsizei>(old.size()), old.data());
}

const Mesh *Arena::gather(const std::vector<const Mesh *> &meshes, int window) const
{
    m_items.clear();
    const Mesh *last = nullptr;
    for (size_t m = 0; m < meshes.size(); ++m)
    {
        const Mesh *mesh = meshes[m];
        if (!mesh || mesh->page < 0 || mesh->page >= static_cast<int>(m_pages.size()) ||
            mesh->ranges.empty())
            continue;
        const Page &page = m_pages[static_cast<size_t>(mesh->page)];
        for (const Range &range : mesh->ranges)
        {
            Item item;
            item.window = window > 0 ? static_cast<int>(m / static_cast<size_t>(window)) : 0;
            item.group = page.group;
            item.page = mesh->page;
            item.texture = range.texture;
            item.material = range.material;
            item.first = page.base + range.first;
            item.count = range.count;
            m_items.push_back(item);
        }
        last = mesh;
    }
    std::stable_sort(m_items.begin(), m_items.end(), [](const Item &a, const Item &b) {
        if (a.window != b.window)
            return a.window < b.window;
        if (a.group != b.group)
            return a.group < b.group;
        return a.texture != b.texture ? a.texture < b.texture : a.material < b.material;
    });
    return last;
}

std::vector<Arena::Call> Arena::plan(const std::vector<const Mesh *> &meshes, int window) const
{
    gather(meshes, window);
    std::vector<Call> calls;
    for (const Item &item : m_items)
    {
        if (calls.empty() || calls.back().buffer != item.group ||
            calls.back().texture != item.texture || calls.back().material != item.material)
        {
            Call call;
            call.buffer = item.group;
            call.texture = item.texture;
            call.material = item.material;
            calls.push_back(call);
        }
        calls.back().first.push_back(item.first);
        calls.back().count.push_back(item.count);
    }
    return calls;
}

void Arena::draw(const std::vector<const Mesh *> &meshes, int window, Faces faces) const
{
    const Mesh *last = gather(meshes, window);
    if (!last)
        return;
    const GLsizei stride = static_cast<GLsizei>(sizeof(PackedVertex));

    // The backs of the solid faces culled (Faces): the front picked for the
    // matrices of now, the state put back after.
    const bool cullSolid = faces == Faces::CullSolidBacks;
    const GLboolean wasCulling = cullSolid ? glIsEnabled(GL_CULL_FACE) : GL_FALSE;
    GLint oldFront = GL_CCW, oldCullMode = GL_BACK;
    if (cullSolid)
    {
        glGetIntegerv(GL_FRONT_FACE, &oldFront);
        glGetIntegerv(GL_CULL_FACE_MODE, &oldCullMode);
        float modelview[16], projection[16];
        glGetFloatv(GL_MODELVIEW_MATRIX, modelview);
        glGetFloatv(GL_PROJECTION_MATRIX, projection);
        glFrontFace(counterClockwiseFront(modelview, projection) ? GL_CCW : GL_CW);
        glCullFace(GL_BACK);
    }
    bool culling = wasCulling == GL_TRUE;

    // No shader bound (Lighting off): the blocks shader in place of the
    // fixed lights, given the lights OpenGL has now.
    bool shaded = false;
    GLint program = 0;
    if (GLAD_GL_VERSION_2_0)
    {
        glGetIntegerv(GL_CURRENT_PROGRAM, &program);
        Lights lights;
        if (g_useShader && program == 0 && fixedLights(lights) && makeShader())
        {
            glUseProgram(g_shader.program);
            glUniform1i(g_shader.lit, lights.on ? 1 : 0);
            glUniform3fv(g_shader.ambient, 1, lights.ambient);
            glUniform3fv(g_shader.direction, 3, &lights.direction[0][0]);
            glUniform3fv(g_shader.diffuse, 3, &lights.diffuse[0][0]);
            glUniform1i(g_shader.textured, glIsEnabled(GL_TEXTURE_2D) ? 1 : 0);
            const Spot &spot = lights.spot;
            glUniform4f(g_shader.spotPosition, spot.position[0], spot.position[1], spot.position[2],
                        spot.on ? 1.0f : 0.0f);
            glUniform4f(g_shader.spotDirection, spot.direction[0], spot.direction[1],
                        spot.direction[2], cosCutoff(spot));
            glUniform4f(g_shader.spotDiffuse, spot.diffuse[0], spot.diffuse[1], spot.diffuse[2],
                        spot.exponent);
            glUniform3fv(g_shader.spotAttenuation, 1, spot.attenuation);
            shaded = true;
        }
    }

    glPushClientAttrib(GL_CLIENT_VERTEX_ARRAY_BIT);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_NORMAL_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);
    glClientActiveTexture(GL_TEXTURE1);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glClientActiveTexture(GL_TEXTURE0);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);

    bool bound = false;
    float material = 0.0f; // texture unit 2's current coordinate
    // the lighting shader: without its cut-out for the solid textures
    const bool pickProgram = g_cutoutProgram != 0 && g_opaqueProgram != 0 &&
                             static_cast<GLuint>(program) == g_cutoutProgram;
    GLuint boundProgram = g_cutoutProgram;
    size_t i = 0;
    while (i < m_items.size())
    {
        // one buffer (or memory page): point the arrays at it once
        const int group = m_items[i].group;
        const Page &page = m_pages[static_cast<size_t>(m_items[i].page)];
        const char *base =
            page.buffer != 0 ? nullptr : reinterpret_cast<const char *>(page.memory.data());
        glBindBuffer(GL_ARRAY_BUFFER, page.buffer);
        bound = bound || page.buffer != 0;
        glVertexPointer(3, GL_FLOAT, stride, base + offsetof(PackedVertex, pos));
        glNormalPointer(GL_BYTE, stride, base + offsetof(PackedVertex, normal));
        glColorPointer(4, GL_UNSIGNED_BYTE, stride, base + offsetof(PackedVertex, color));
        glClientActiveTexture(GL_TEXTURE1);
        glTexCoordPointer(4, GL_FLOAT, stride, base + offsetof(PackedVertex, extra));
        glClientActiveTexture(GL_TEXTURE0);
        glTexCoordPointer(2, GL_FLOAT, stride, base + offsetof(PackedVertex, uv));

        while (i < m_items.size() && m_items[i].group == group)
        {
            // the ranges that come next with this texture, in one call
            const unsigned int texture = m_items[i].texture;
            const float itemMaterial = m_items[i].material;
            m_first.clear();
            m_count.clear();
            for (; i < m_items.size() && m_items[i].group == group &&
                   m_items[i].texture == texture && m_items[i].material == itemMaterial;
                 ++i)
            {
                m_first.push_back(m_items[i].first);
                m_count.push_back(m_items[i].count);
            }
            glBindTexture(GL_TEXTURE_2D, texture);
            if (pickProgram)
            {
                const GLuint wanted =
                    PixelArt::uploadedSolid(texture) ? g_opaqueProgram : g_cutoutProgram;
                if (wanted != boundProgram)
                {
                    glUseProgram(wanted);
                    boundProgram = wanted;
                }
            }
            if (itemMaterial != material)
            {
                material = itemMaterial;
                glMultiTexCoord1f(GL_TEXTURE2, material);
            }
            if (cullSolid && PixelArt::uploadedSolid(texture) != culling)
            {
                culling = !culling;
                if (culling)
                    glEnable(GL_CULL_FACE);
                else
                    glDisable(GL_CULL_FACE);
            }
            if (m_first.size() == 1 || !GLAD_GL_VERSION_1_4)
                for (size_t k = 0; k < m_first.size(); ++k)
                    glDrawArrays(GL_QUADS, m_first[k], m_count[k]);
            else
                glMultiDrawArrays(GL_QUADS, m_first.data(), m_count.data(),
                                  static_cast<GLsizei>(m_first.size()));
        }
    }

    if (bound)
        glBindBuffer(GL_ARRAY_BUFFER, 0);
    glPopClientAttrib();
    if (material != 0.0f)
        glMultiTexCoord1f(GL_TEXTURE2, 0.0f); // what is drawn next is not made of it
    if (shaded)
        glUseProgram(0);
    if (pickProgram && boundProgram != g_cutoutProgram)
        glUseProgram(g_cutoutProgram);
    if (cullSolid)
    {
        if (culling != (wasCulling == GL_TRUE))
        {
            if (wasCulling)
                glEnable(GL_CULL_FACE);
            else
                glDisable(GL_CULL_FACE);
        }
        glFrontFace(static_cast<GLenum>(oldFront));
        glCullFace(static_cast<GLenum>(oldCullMode));
    }

    // Drawing from arrays leaves these undefined; a display list left the
    // last vertex's, and what is drawn next may rely on that.
    const Vertex &v = last->last;
    glColor3fv(v.color);
    glMultiTexCoord4fv(GL_TEXTURE1, v.extra);
    glTexCoord2fv(v.uv);
    glNormal3fv(v.normal);
}

void Arena::release()
{
    std::vector<GLuint> names;
    for (const Page &page : m_pages)
        if (page.buffer != 0 && std::find(names.begin(), names.end(), page.buffer) == names.end())
            names.push_back(page.buffer); // merged pages share one
    if (!names.empty())
        glDeleteBuffers(static_cast<GLsizei>(names.size()), names.data());
    forget();
}

void Arena::forget()
{
    m_pages.clear();
    m_items.clear();
}

size_t Arena::bytes() const
{
    size_t count = 0;
    for (const Page &page : m_pages)
        count += static_cast<size_t>(page.used);
    return count * sizeof(PackedVertex);
}

size_t Arena::capacity() const
{
    size_t count = 0;
    for (const Page &page : m_pages)
        count += static_cast<size_t>(page.capacity);
    return count * sizeof(PackedVertex);
}

int Arena::buffers() const
{
    int count = 0;
    for (size_t i = 0; i < m_pages.size(); ++i)
        if (i == 0 || m_pages[i].group != m_pages[i - 1].group)
            ++count;
    return count;
}

void Arena::drawSeeThrough(const std::vector<const Mesh *> &meshes, int window) const
{
    glPushAttrib(GL_ENABLE_BIT | GL_CURRENT_BIT | GL_TEXTURE_BIT | GL_COLOR_BUFFER_BIT |
                 GL_DEPTH_BUFFER_BIT);
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    draw(meshes, window);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDepthMask(GL_FALSE);
    glDepthFunc(GL_LEQUAL);
    glEnable(GL_BLEND);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
    draw(meshes, window);
    glPopAttrib();
}

} // namespace BlockMesh

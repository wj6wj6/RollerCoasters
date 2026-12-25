/************************************************************************
     File:        MatrixMath.h

     Comment:     Tiny column-major 4x4 helpers (the layout used by
                  glLoadMatrixf / glGetFloatv and by GLSL's mat4).

                  The cameras build their matrices here (step 1 of the
                  move to Vulkan, docs/adr/0022) instead of asking OpenGL's
                  matrix stack (gluPerspective, gluLookAt, glOrtho):
                  Vulkan has no matrix stack, so a matrix must be plain
                  data the program owns and hands to a shader. No OpenGL
                  here; tests/CameraMatrixCheck.cpp checks what each
                  matrix does to points.

                  Column major: element (row r, column c) is m[c * 4 + r],
                  so the translation is m[12], m[13], m[14].

*************************************************************************/
#pragma once

#include <math.h>

// ---------------------------------------------------------------------
// Small column-major 4x4 helpers (same layout as glLoadMatrixf).
// ---------------------------------------------------------------------
inline void identity(float m[16])
{
    for (int i = 0; i < 16; ++i)
        m[i] = (i % 5 == 0) ? 1.0f : 0.0f;
}

inline void multiply(const float a[16], const float b[16], float out[16])
{
    float r[16];
    for (int col = 0; col < 4; ++col)
        for (int row = 0; row < 4; ++row)
        {
            float sum = 0.0f;
            for (int k = 0; k < 4; ++k)
                sum += a[k * 4 + row] * b[col * 4 + k];
            r[col * 4 + row] = sum;
        }
    for (int i = 0; i < 16; ++i)
        out[i] = r[i];
}

inline bool invert(const float m[16], float out[16])
{
    float inv[16];
    inv[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] +
             m[9] * m[7] * m[14] + m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
    inv[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] -
             m[8] * m[7] * m[14] - m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
    inv[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] +
             m[8] * m[7] * m[13] + m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
    inv[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] -
              m[8] * m[6] * m[13] - m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
    inv[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] -
             m[9] * m[3] * m[14] - m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
    inv[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] +
             m[8] * m[3] * m[14] + m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
    inv[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] -
             m[8] * m[3] * m[13] - m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
    inv[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] +
              m[8] * m[2] * m[13] + m[12] * m[1] * m[10] - m[12] * m[2] * m[9];
    inv[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] + m[5] * m[3] * m[14] +
             m[13] * m[2] * m[7] - m[13] * m[3] * m[6];
    inv[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] -
             m[4] * m[3] * m[14] - m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
    inv[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] +
              m[4] * m[3] * m[13] + m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
    inv[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] -
              m[4] * m[2] * m[13] - m[12] * m[1] * m[6] + m[12] * m[2] * m[5];
    inv[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] -
             m[5] * m[3] * m[10] - m[9] * m[2] * m[7] + m[9] * m[3] * m[6];
    inv[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] + m[4] * m[3] * m[10] +
             m[8] * m[2] * m[7] - m[8] * m[3] * m[6];
    inv[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] - m[4] * m[3] * m[9] -
              m[8] * m[1] * m[7] + m[8] * m[3] * m[5];
    inv[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] + m[4] * m[2] * m[9] +
              m[8] * m[1] * m[6] - m[8] * m[2] * m[5];

    const float det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
    if (fabsf(det) < 1e-12f)
        return false;
    const float invDet = 1.0f / det;
    for (int i = 0; i < 16; ++i)
        out[i] = inv[i] * invDet;
    return true;
}

// ---------------------------------------------------------------------
// Camera matrices. Each one takes a point from one space to the next:
//   world --view--> eye (camera at the origin, looking down -z, +y up)
//   eye --projection--> clip (OpenGL: x, y, z in -1..1 after dividing by w)
// ---------------------------------------------------------------------

// What a camera hands to whoever draws: both matrices of one view.
struct CameraMatrices
{
    float projection[16];
    float view[16];
};

// Moves every point by (x, y, z); glTranslatef's matrix.
inline void translation(float x, float y, float z, float m[16])
{
    identity(m);
    m[12] = x;
    m[13] = y;
    m[14] = z;
}

// Turns every point round the x axis by `degrees`, counter-clockwise looking
// down the axis towards the origin; glRotatef(degrees, 1, 0, 0)'s matrix.
inline void rotationX(float degrees, float m[16])
{
    const float a = degrees * 3.14159265358979f / 180.0f;
    const float c = cosf(a), s = sinf(a);
    identity(m);
    m[5] = c;
    m[6] = s;
    m[9] = -s;
    m[10] = c;
}

// Turns every point round the axis (x, y, z) by `degrees`, counter-clockwise
// looking down the axis towards the origin; glRotatef(degrees, x, y, z)'s
// matrix (the axis need not be of length 1). Step 6: the train's riders turn
// their arms and heads with it instead of glRotatef.
inline void rotation(float degrees, float x, float y, float z, float m[16])
{
    const float length = sqrtf(x * x + y * y + z * z);
    identity(m);
    if (length <= 0.0f)
        return;
    x /= length;
    y /= length;
    z /= length;
    const float a = degrees * 3.14159265358979f / 180.0f;
    const float c = cosf(a), s = sinf(a), t = 1.0f - c;
    m[0] = t * x * x + c;
    m[1] = t * x * y + s * z;
    m[2] = t * x * z - s * y;
    m[4] = t * x * y - s * z;
    m[5] = t * y * y + c;
    m[6] = t * y * z + s * x;
    m[8] = t * x * z + s * y;
    m[9] = t * y * z - s * x;
    m[10] = t * z * z + c;
}

// m = m x (x, y, z)'s translation, as glTranslatef does to the matrix on
// top of OpenGL's stack.
inline void translate(float m[16], float x, float y, float z)
{
    float t[16];
    translation(x, y, z, t);
    multiply(m, t, m);
}

// m = m x the rotation, as glRotatef does to the matrix on top of the stack.
inline void rotate(float m[16], float degrees, float x, float y, float z)
{
    float r[16];
    rotation(degrees, x, y, z, r);
    multiply(m, r, m);
}

// m = m x (x, y, z)'s scaling, as glScalef does to the matrix on top of the
// stack: each of the first three columns times its factor. Step 8c: the sea
// life's boxes are sized with it.
inline void scale(float m[16], float x, float y, float z)
{
    for (int row = 0; row < 4; ++row)
    {
        m[row] *= x;
        m[4 + row] *= y;
        m[8 + row] *= z;
    }
}

// Step 10b: a point through m (as OpenGL's matrix stack takes a vertex
// from the model to the world): m x (p, 1).
inline void transformPoint(const float m[16], const float p[3], float out[3])
{
    const float x = p[0], y = p[1], z = p[2]; // (out may be p)
    for (int k = 0; k < 3; ++k)
        out[k] = m[k] * x + m[4 + k] * y + m[8 + k] * z + m[12 + k];
}

// ... and a normal: turned by m's upper 3 x 3 and made 1 long again. Right
// for turns and for scalings the same along every axis, which is all the
// moving things are drawn with (a stretch would need the inverse transpose).
inline void transformNormal(const float m[16], const float n[3], float out[3])
{
    const float x = n[0], y = n[1], z = n[2]; // (out may be n)
    for (int k = 0; k < 3; ++k)
        out[k] = m[k] * x + m[4 + k] * y + m[8 + k] * z;
    const float length = sqrtf(out[0] * out[0] + out[1] * out[1] + out[2] * out[2]);
    if (length > 0.0f)
        for (int k = 0; k < 3; ++k)
            out[k] /= length;
}

// A camera at `eye` looking at `center`, with `up` showing which way is up;
// gluLookAt's matrix. Its rows are the camera's own axes (side, up, back), so
// it turns the world round the camera, after moving the camera to the origin.
inline void lookAt(const float eye[3], const float center[3], const float up[3], float m[16])
{
    float f[3] = {center[0] - eye[0], center[1] - eye[1], center[2] - eye[2]};
    float len = sqrtf(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
    if (len > 1e-6f)
        for (float &v : f)
            v /= len;
    // side = forward x up, then up again = side x forward, so the three are
    // at right angles even when `up` was not quite
    float s[3] = {f[1] * up[2] - f[2] * up[1], f[2] * up[0] - f[0] * up[2],
                  f[0] * up[1] - f[1] * up[0]};
    len = sqrtf(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]);
    if (len > 1e-6f)
        for (float &v : s)
            v /= len;
    const float u[3] = {s[1] * f[2] - s[2] * f[1], s[2] * f[0] - s[0] * f[2],
                        s[0] * f[1] - s[1] * f[0]};

    identity(m);
    m[0] = s[0];
    m[4] = s[1];
    m[8] = s[2];
    m[1] = u[0];
    m[5] = u[1];
    m[9] = u[2];
    m[2] = -f[0];
    m[6] = -f[1];
    m[10] = -f[2];
    m[12] = -(s[0] * eye[0] + s[1] * eye[1] + s[2] * eye[2]);
    m[13] = -(u[0] * eye[0] + u[1] * eye[1] + u[2] * eye[2]);
    m[14] = f[0] * eye[0] + f[1] * eye[1] + f[2] * eye[2];
}

// A box seen straight on: x l..r, y b..t and the distances n..f in front of
// the camera go to -1..1; glOrtho's matrix. Nothing shrinks with distance.
inline void ortho(float l, float r, float b, float t, float n, float f, float m[16])
{
    identity(m);
    m[0] = 2.0f / (r - l);
    m[5] = 2.0f / (t - b);
    m[10] = -2.0f / (f - n);
    m[12] = -(r + l) / (r - l);
    m[13] = -(t + b) / (t - b);
    m[14] = -(f + n) / (f - n);
}

// Every camera's far plane: past the sea's end (SeaPlan's kHorizon), so the
// sea runs all the way to the horizon. (What the depth buffer can tell apart
// hangs on the near plane: this far out it is hardly coarser than at 3000.)
constexpr float kFarPlane = 100000.0f;

// A camera that sees `fovYDegrees` from the bottom of the picture to the top,
// `aspect` = width / height, from `zNear` to `zFar` in front of it;
// gluPerspective's matrix. It copies the distance in front (-z) into w, so
// dividing by w later makes far things smaller: that division is the
// perspective.
inline void perspective(float fovYDegrees, float aspect, float zNear, float zFar, float m[16])
{
    const float f = 1.0f / tanf(fovYDegrees * 3.14159265358979f / 360.0f);
    for (int i = 0; i < 16; ++i)
        m[i] = 0.0f;
    m[0] = f / aspect;
    m[5] = f;
    m[10] = (zFar + zNear) / (zNear - zFar);
    m[11] = -1.0f;
    m[14] = 2.0f * zFar * zNear / (zNear - zFar);
}

// The same picture for Vulkan: its clip space has y pointing down the
// screen and depth 0..1 where OpenGL has y up and -1..1. Multiplying an
// OpenGL projection by this flips y and squeezes z into the upper half.
inline void vulkanFromOpenGL(const float glProjection[16], float out[16])
{
    float fix[16];
    identity(fix);
    fix[5] = -1.0f; // y' = -y
    fix[10] = 0.5f; // z' = z / 2 + w / 2
    fix[14] = 0.5f;
    multiply(fix, glProjection, out);
}

// The same but with y left as it is: for a picture another rendering
// reads (a shadow map, the sea's pictures), kept the way OpenGL lays it
// out, its first row at y = -1. The shaders made for OpenGL then read it
// with OpenGL's matrices and texture coordinates as they are.
inline void depthZeroToOne(const float glClip[16], float out[16])
{
    float fix[16];
    identity(fix);
    fix[10] = 0.5f;
    fix[14] = 0.5f;
    multiply(fix, glClip, out);
}

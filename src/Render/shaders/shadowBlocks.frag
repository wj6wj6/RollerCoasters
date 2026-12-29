// The blocks' cut-out in a shadow map; see shadowBlocks.vert. No colour is
// written (a shadow map has depth alone): a fragment is kept or thrown away.
#version 450
#extension GL_GOOGLE_include_directive : require
#include "crossFade.glsl"

layout(set = 1, binding = 0) uniform sampler2D blockTexture;

layout(location = 0) in vec2 uv;
layout(location = 1) in float alpha;
layout(location = 2) flat in float pattern;

void main()
{
    // glAlphaFunc(GL_GREATER, 0.5) on the colour times the texture
    // (and of two levels changing places, the other's pixels, as sun.frag)
    if (texture(blockTexture, uv).a * alpha <= 0.5 ||
        (pattern != 0.0 && leftOut(pattern, gl_FragCoord.xy)))
        discard;
}

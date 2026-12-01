
#include "gfx.h"

namespace GFX
{

// Fog.x: 1 = by depth, at the vertices (the original); > 1.5 = COOP, by distance and nothing drawn beyond Fog.x: at the
// pixels, since a distance is not linear along a big triangle
const std::string GFXEngine:: _stdPShaderText =
"\
#version 140\n\
layout(std140) uniform Parameters\
{\
    mat4 MProj;\
    mat4 MView;\
    vec3 Fog;\
    vec3 AlphaFog;\
    bool Textured;\
    bool Flat;\
    bool ATest;\
};\
uniform sampler2D texture;\
in vec4 smoothColor;\
flat in vec4 flatColor;\
in vec2 texCoords;\
in vec3 viewPos;\
void main()\
{\
    if (abs(Fog.x) > 1.5 && length(viewPos) > abs(Fog.x))\
        discard;\
    vec4 clr;\
    if (Flat) clr = flatColor; else clr = smoothColor;\
    if (Fog.x > 1.5)\
        clr.xyz *= 1.0 - clamp((length(viewPos) - Fog.y) / Fog.z, 0.0, 1.0);\
    if (AlphaFog.x > 1.5)\
        clr.w *= 1.0 - clamp((length(viewPos) - AlphaFog.y) / AlphaFog.z, 0.0, 1.0);\
    if (Textured)\
        gl_FragColor = texture2D(texture, texCoords) * clr;\
    else\
        gl_FragColor = clr;\
    if (ATest && gl_FragColor.w <= 0.0)\
        discard;\
}";


const std::string GFXEngine:: _stdVShaderText =
"\
#version 140\n\
layout(std140) uniform Parameters\
{\
    mat4 MProj;\
    mat4 MView;\
    vec3 Fog;\
    vec3 AlphaFog;\
    bool Textured;\
    bool Flat;\
    bool ATest;\
};\
attribute vec3 vPos;\
attribute vec4 vColor;\
attribute vec2 vUV;\
\
out vec4 smoothColor;\
flat out vec4 flatColor;\
out vec2 texCoords;\
out vec3 viewPos;\
void main()\
{\
    vec4 tformed = MView * vec4(vPos, 1.0);\
    viewPos = tformed.xyz;\
    gl_Position = MProj * tformed;\
\
    vec4 clr;\
    if (Fog.x > 0.0 && Fog.x < 1.5)\
    {\
        float fg = clamp((tformed.z - Fog.y) / Fog.z, 0.0, 1.0);\
        clr = vec4(mix(vColor.xyz, vec3(0.0), fg), vColor.w);\
    }\
    else\
    {\
        clr = vColor;\
    }\
    \
    if (AlphaFog.x > 0.0 && AlphaFog.x < 1.5)\
    {\
        clr.w *= 1.0 - clamp((tformed.z - AlphaFog.y) / AlphaFog.z, 0.0, 1.0);\
    }\
    flatColor = clr;\
    smoothColor = clr;\
    if (Textured) texCoords = vUV;\
}";
 
}
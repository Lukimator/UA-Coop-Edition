// Style Reforged: UA Reforged's ATMOSPHERE on the 1998 meshes (see ../rfatmos.h). Port of the legacy program of
// UA Reforged's system/atmos_gl.cpp (Amelia Aura, GPLv2), fitted to our std program (GLSL 1.40; our own distance
// fog of the wider view, Fog.x > 1.5, keeps working and fades to the haze too). Built the first time a level with
// the atmosphere is drawn; without it nothing here is called and the std program draws as always.
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#include <SDL2/SDL_opengl.h>
#if defined(__APPLE__) && defined(__MACH__)
#include <OpenGL/glext.h>
#else
#include <GL/glext.h>
#endif
#include "../log.h"
#include "../rfatmos.h"
#include "gfx.h"
#include "glfuncs.h"
#include "tform.h"

namespace GFX
{
namespace
{
#define ATM_PARAMS "\
#version 140\n\
layout(std140) uniform Parameters\n\
{\n\
    mat4 MProj;\n\
    mat4 MView;\n\
    vec3 Fog;\n\
    vec3 AlphaFog;\n\
    bool Textured;\n\
    bool Flat;\n\
    bool ATest;\n\
};\n"

const char *kAtmVS = ATM_PARAMS R"GLSL(
uniform mat3 AtmCamRot;    // view -> world rotation
uniform vec4 AtmFog;       // near haze: start, 1/range, max, -
uniform vec3 AtmGrade;     // multiplier on the baked shade
uniform vec3 AtmHaze[8];   // display colour per 45 deg sector, centre i at azimuth -180 + 45 i (atan2(x, z))
attribute vec3 vPos;
attribute vec4 vColor;
attribute vec2 vUV;
out vec4 smoothColor;
flat out vec4 flatColor;
out vec2 texCoords;
out vec3 viewPos;
out vec4 hazeV;            // rgb haze colour, a amount (the 1998 depth fog / near haze)
vec3 atmHazeAt(vec3 wdir)
{
    float t = (atan(wdir.x, wdir.z) * 57.2957795 + 180.0) / 45.0;
    float fl = floor(t);
    int i0 = int(fl) & 7;
    int i1 = (i0 + 1) & 7;
    return mix(AtmHaze[i0], AtmHaze[i1], t - fl);
}
void main()
{
    vec4 tformed = MView * vec4(vPos, 1.0);
    viewPos = tformed.xyz;
    gl_Position = MProj * tformed;
    vec4 clr = vec4(vColor.rgb * AtmGrade, vColor.w);
    float fg = 0.0;
    if (Fog.x > 0.0 && Fog.x < 1.5)
        fg = clamp((tformed.z - Fog.y) / Fog.z, 0.0, 1.0);
    float nh = AtmFog.z * clamp((tformed.z - AtmFog.x) * AtmFog.y, 0.0, 1.0);
    hazeV = vec4(atmHazeAt(AtmCamRot * tformed.xyz), max(fg, nh));
    if (AlphaFog.x > 0.0 && AlphaFog.x < 1.5)
        clr.w *= 1.0 - clamp((tformed.z - AlphaFog.y) / AlphaFog.z, 0.0, 1.0);
    flatColor = clr;
    smoothColor = clr;
    if (Textured) texCoords = vUV;
}
)GLSL";

const char *kAtmPS = ATM_PARAMS R"GLSL(
uniform sampler2D texture;
uniform float AtmWin;        // lit windows strength (facade atlases on night skies; 0 = off)
uniform sampler2D winSample; // unit 6: the facade's lit-window mask
in vec4 smoothColor;
flat in vec4 flatColor;
in vec2 texCoords;
in vec3 viewPos;
in vec4 hazeV;
void main()
{
    if (abs(Fog.x) > 1.5 && length(viewPos) > abs(Fog.x))
        discard;
    vec4 clr;
    if (Flat) clr = flatColor; else clr = smoothColor;
    float f = hazeV.a;
    if (Fog.x > 1.5)
        f = max(f, clamp((length(viewPos) - Fog.y) / Fog.z, 0.0, 1.0));
    if (AlphaFog.x > 1.5)
        clr.w *= 1.0 - clamp((length(viewPos) - AlphaFog.y) / AlphaFog.z, 0.0, 1.0);
    vec4 o = clr;
    if (Textured)
        o = texture2D(texture, texCoords) * clr;
    if (ATest && o.w <= 0.0)
        discard;
    if (AtmWin > 0.0 && Textured)
        o.rgb += texture2D(winSample, texCoords).rgb * AtmWin;
    o.rgb = mix(o.rgb, hazeV.rgb, f);
    gl_FragColor = o;
}
)GLSL";

bool Inv3(const mat3x3 &m, float out[9])
{
    double a = m.m00, b = m.m01, c = m.m02, d = m.m10, e = m.m11, f = m.m12, g = m.m20, h = m.m21, i = m.m22;
    double A = e * i - f * h, B = -(d * i - f * g), C = d * h - e * g;
    double det = a * A + b * B + c * C;
    if ( fabs(det) < 1e-12 )
        return false;
    double id = 1.0 / det;
    out[0] = A * id; out[1] = -(b * i - c * h) * id; out[2] = (b * f - c * e) * id;
    out[3] = B * id; out[4] = (a * i - c * g) * id;  out[5] = -(a * f - c * d) * id;
    out[6] = C * id; out[7] = -(a * h - b * g) * id; out[8] = (a * e - b * d) * id;
    return true;
}
}

// the 1998 meshes of a level with the atmosphere (not the sky, added light or smoke: emitters, their fade to
// black is a fade out)
bool GFXEngine::AtmosUse(uint32_t flags)
{
    if ( !RfAtmos::Active() || _glowReplay || (flags & (RFLAGS_SKY | RFLAGS_LUMTRACY | RFLAGS_FX_ALPHA)) )
        return false;
    if ( !_atmTried )
    {
        _atmTried = true;
        uint32_t vs = CompileShader(GL_VERTEX_SHADER, kAtmVS);
        uint32_t ps = CompileShader(GL_FRAGMENT_SHADER, kAtmPS);
        uint32_t id = Glext::GLCreateProgram();
        Glext::GLAttachShader(id, ps);
        Glext::GLAttachShader(id, vs);
        Glext::GLLinkProgram(id);
        // (no glGetProgramiv in our GL loader: a program that did not link has no uniforms)
        if ( Glext::GLGetUniformLocation(id, "AtmCamRot") < 0 )
        {
            ypa_log_out("COOP RFATMOS: program did not link (see the shader log above)\n");
            Glext::GLDeleteProgram(id);
            return false;
        }
        _atmStdProg = TShaderProg(id);
        BindVBOParameters(_atmStdProg);
        _atmLocCamRot = Glext::GLGetUniformLocation(id, "AtmCamRot");
        _atmLocWin = Glext::GLGetUniformLocation(id, "AtmWin");
        ypa_log_out("COOP RFATMOS: program ready\n");
    }
    return _atmStdProg.ID != 0;
}

// after SetRenderStates (the program is bound): the level's uniforms once, the camera when it turns
void GFXEngine::AtmosSetup(TRenderNode *nod)
{
    const RfAtmos::State &st = RfAtmos::Get();
    const uint32_t id = _atmStdProg.ID;
    if ( _atmGen != st.gen )
    {
        _atmGen = st.gen;
        for ( int i = 0; i < 8; ++i )
        {
            char nm[16];
            snprintf(nm, sizeof(nm), "AtmHaze[%d]", i);
            Glext::GLUniform3f(Glext::GLGetUniformLocation(id, nm), st.haze[i][0], st.haze[i][1], st.haze[i][2]);
        }
        Glext::GLUniform3f(Glext::GLGetUniformLocation(id, "AtmGrade"), st.grade[0], st.grade[1], st.grade[2]);
        Glext::GLUniform4f(Glext::GLGetUniformLocation(id, "AtmFog"), st.nearStart, 1.0f / st.nearRange, st.nearMax, 0.0f);
        Glext::GLUniform1i(Glext::GLGetUniformLocation(id, "winSample"), 6);
        Glext::GLUniform1f(_atmLocWin, 0.0f);
        _atmLastWin = 0.0f;
        memset(_atmLastInv, 0, sizeof(_atmLastInv));
    }
    if ( TF::TForm3D *view = TF::Engine.GetViewPoint() )
    {
        float inv[9];
        if ( Inv3(view->CalcSclRot, inv) && memcmp(inv, _atmLastInv, sizeof(inv)) != 0 )
        {
            memcpy(_atmLastInv, inv, sizeof(inv));
            Glext::GLUniformMatrix3fv(_atmLocCamRot, 1, GL_TRUE, inv);
        }
    }
    float win = AtmosWindows(nod);
    if ( win != _atmLastWin )
    {
        _atmLastWin = win;
        Glext::GLUniform1f(_atmLocWin, win);
    }
}

namespace
{
PFNGLACTIVETEXTUREPROC pAtmActiveTexture = NULL;

struct WinMask { GLuint src = 0, mask = 0; };
std::map<const ResBitmap *, WinMask> gWinMasks; // per level (freed when the level changes)
int gWinGen = -1;

float Ss(float e0, float e1, float x)
{
    float t = std::min(1.0f, std::max(0.0f, (x - e0) / (e1 - e0)));
    return t * t * (3.0f - 2.0f * t);
}

// Port of BuildWindowMask (UA Reforged atmos_gl.cpp): from the atlas's own GL texture (our HD ones too), read at
// level 0 and box-averaged down to ~256 px (the windows are 256 px art). Window = a dark block (~3x3) clearly darker
// than its surroundings (~8x8) inside a lit facade; ~17 % of the cells of an 80x56 grid lit, warm, a few cold. RGB8,
// mipmapped: a soft warm glow at range
GLuint BuildWindowMask(GLuint tex)
{
    GLint w0 = 0, h0 = 0;
    glBindTexture(GL_TEXTURE_2D, tex);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &w0);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &h0);
    if ( w0 < 16 || h0 < 16 || w0 > 4096 || h0 > 4096 )
        return 0;
    std::vector<uint8_t> src((size_t)w0 * h0 * 4);
    GLint packA = 4, unpackA = 4;
    glGetIntegerv(GL_PACK_ALIGNMENT, &packA);
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &unpackA);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, src.data());
    glPixelStorei(GL_PACK_ALIGNMENT, packA);
    int f = 1;
    while ( w0 / f > 256 && h0 / f > 256 )
        f <<= 1;
    const int w = w0 / f, h = h0 / f;
    // luminance (stored encoding = display), summed-area table for box means
    std::vector<double> sat((size_t)(w + 1) * (h + 1), 0.0);
    for ( int y = 0; y < h; ++y )
    {
        double row = 0.0;
        for ( int x = 0; x < w; ++x )
        {
            double l = 0.0;
            for ( int yy = 0; yy < f; ++yy )
                for ( int xx = 0; xx < f; ++xx )
                {
                    const uint8_t *p = &src[((size_t)(y * f + yy) * w0 + x * f + xx) * 4];
                    l += (0.299 * p[0] + 0.587 * p[1] + 0.114 * p[2]) / 255.0;
                }
            row += l / (f * f);
            sat[(size_t)(y + 1) * (w + 1) + x + 1] = sat[(size_t)y * (w + 1) + x + 1] + row;
        }
    }
    auto box = [&](int x, int y, int r) {
        int x0 = std::max(0, x - r), y0 = std::max(0, y - r), x1 = std::min(w, x + r + 1), y1 = std::min(h, y + r + 1);
        double s = sat[(size_t)y1 * (w + 1) + x1] - sat[(size_t)y0 * (w + 1) + x1] - sat[(size_t)y1 * (w + 1) + x0] +
                   sat[(size_t)y0 * (w + 1) + x0];
        return (float)(s / ((x1 - x0) * (y1 - y0)));
    };
    const int rs = std::max(1, w / 256);
    const int rb = std::max(4, 4 * w / 256);
    std::vector<uint8_t> out((size_t)w * h * 3);
    for ( int y = 0; y < h; ++y )
        for ( int x = 0; x < w; ++x )
        {
            float l = box(x, y, rs), lb = box(x, y, rb);
            float win = Ss(0.70f, 0.45f, l / (lb + 0.02f)) * Ss(0.34f, 0.14f, l) * Ss(0.10f, 0.20f, lb);
            float cu = floorf((x + 0.5f) / w * 80.0f), cv = floorf((y + 0.5f) / h * 56.0f);
            float hs = sinf(cu * 12.9898f + cv * 78.233f) * 43758.5453f;
            hs -= floorf(hs);
            float lit = Ss(0.79f, 0.85f, hs);
            float f7 = hs * 7.0f - floorf(hs * 7.0f);
            float wr = 1.0f, wg = 0.62f + 0.18f * f7, wb = 0.30f + 0.20f * f7;
            if ( hs > 0.975f ) { wr = 0.70f; wg = 0.82f; wb = 1.0f; }
            float k = std::min(1.0f, win * lit * 1.1f);
            uint8_t *o = &out[((size_t)y * w + x) * 3];
            o[0] = (uint8_t)(255.0f * std::min(1.0f, wr * k));
            o[1] = (uint8_t)(255.0f * std::min(1.0f, wg * k));
            o[2] = (uint8_t)(255.0f * std::min(1.0f, wb * k));
        }
    GLuint id = 0;
    glGenTextures(1, &id);
    glBindTexture(GL_TEXTURE_2D, id);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, w, h, 0, GL_RGB, GL_UNSIGNED_BYTE, out.data());
    glPixelStorei(GL_UNPACK_ALIGNMENT, unpackA);
    if ( Glext::GLGenerateMipmap )
        Glext::GLGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, Glext::GLGenerateMipmap ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return id;
}
}

// night skies: the lit-window mask of a facade atlas on unit 6 (built the first time the atlas is drawn in the level)
float GFXEngine::AtmosWindows(TRenderNode *nod)
{
    const RfAtmos::State &st = RfAtmos::Get();
    if ( gWinGen != st.gen )
    {
        for ( auto &kv : gWinMasks )
            if ( kv.second.mask )
                glDeleteTextures(1, &kv.second.mask);
        gWinMasks.clear();
        gWinGen = st.gen;
    }
    if ( st.windows <= 0.0f || !nod || !nod->Tex || !nod->Tex->facadeAtlas || !nod->Tex->hwTex )
        return 0.0f;
    if ( !pAtmActiveTexture )
        pAtmActiveTexture = (PFNGLACTIVETEXTUREPROC)SDL_GL_GetProcAddress("glActiveTexture");
    if ( !pAtmActiveTexture )
        return 0.0f;
    WinMask &m = gWinMasks[nod->Tex];
    if ( m.src != nod->Tex->hwTex ) // new, or the bitmap got another GL texture
    {
        if ( m.mask )
            glDeleteTextures(1, &m.mask);
        uint32_t t0 = SDL_GetTicks();
        m.src = nod->Tex->hwTex;
        m.mask = BuildWindowMask(m.src);
        glBindTexture(GL_TEXTURE_2D, _lastStates.Tex); // back to what the state cache thinks is bound
        ypa_log_out("COOP RFATMOS: window mask for a facade atlas (%dx%d): %s, %u ms\n", nod->Tex->width,
                    nod->Tex->height, m.mask ? "ok" : "none", SDL_GetTicks() - t0);
    }
    if ( !m.mask )
        return 0.0f;
    pAtmActiveTexture(GL_TEXTURE6);
    glBindTexture(GL_TEXTURE_2D, m.mask);
    pAtmActiveTexture(GL_TEXTURE0);
    return st.windows;
}
}

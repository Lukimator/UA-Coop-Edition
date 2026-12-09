// Style Reforged: UA Reforged's floor (port of system/ground.cpp, Amelia Aura, GPLv2; its ground pack: the detail
// materials, CC BY-NC 4.0, and the per-atlas class masks, made from the 1998 ground art, in DATA/REFORGED.pak).
//
// The 1998 floor is the sets' boden1-5 atlases (2x2 tiles, one per 300-unit sub-sector). This keeps the atlas (our HD
// one) as the macro colour and adds tileable world-space detail on top: per-atlas class masks (soil, scrub, asphalt,
// concrete, scorched, metal, rubble) pick a material (top two height-blended); albedo multiplier (mean 1), normal,
// roughness, metalness from texture arrays at two scales; a low-frequency variation; light = the sky's sun as a
// RATIO lit(detail normal) / lit(face normal) on the baked shade, plus a GGX specular that fades with distance.
// Fitted to our engine: GLSL 1.40 (the mip level computed by hand), our distance fog of the wider view, and the
// atmosphere of the sky (rfatmos.cpp: grade, haze colour instead of black, near haze).
//
// Data (cielos_webp.py / suelo_webp.py): data:hdui/rfground.txt (its pack.txt), rfgnd_alb.wbp / rfgnd_nrm.wbp
// (vertical strips of square layers, lossless), rfgnd_noise.png, rfgnd_s<set>_b<k>.png (class masks: A on top, B below).
// UA_RFGROUND=0: the 1998 floor.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <thread>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#include <SDL2/SDL_opengl.h>
#include <SDL2/SDL_image.h>
#if defined(__APPLE__) && defined(__MACH__)
#include <OpenGL/glext.h>
#else
#include <GL/glext.h>
#endif
#include "../fmtlib/printf.h"
#include "../log.h"
#include "../rfatmos.h"
#include "gfx.h"
#include "glfuncs.h"
#include "tform.h"

#ifndef GL_TEXTURE_2D_ARRAY
#define GL_TEXTURE_2D_ARRAY 0x8C1A
#endif
#ifndef GL_TEXTURE_MAX_ANISOTROPY_EXT
#define GL_TEXTURE_MAX_ANISOTROPY_EXT 0x84FE
#endif

namespace GFX
{
int GFXEngine::RfGroundSet = 0;

namespace
{
#define GND_PARAMS "\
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

const char *kGndVS = GND_PARAMS R"GLSL(
uniform mat3 CamRotInv;  // view -> world rotation
uniform vec3 CamPos;     // world
uniform vec4 AtmFog;     // near haze: start, 1/range, max, -
in vec3 vPos;
in vec4 vColor;
in vec2 vUV;
out vec4 smoothColor;
flat out vec4 flatColor;
out vec2 texCoords;
out vec3 wPos;
out vec3 viewPos;
out float vDepth;
out float hazeV;         // the 1998 depth fog / near haze (0 = none)
void main()
{
    vec4 tformed = MView * vec4(vPos, 1.0);
    gl_Position = MProj * tformed;
    viewPos = tformed.xyz;
    wPos = CamRotInv * tformed.xyz + CamPos;
    vDepth = tformed.z;
    float fg = 0.0;
    if (Fog.x > 0.0 && Fog.x < 1.5)
        fg = clamp((tformed.z - Fog.y) / Fog.z, 0.0, 1.0);
    hazeV = max(fg, AtmFog.z * clamp((tformed.z - AtmFog.x) * AtmFog.y, 0.0, 1.0));
    vec4 clr = vColor;
    if (AlphaFog.x > 0.0 && AlphaFog.x < 1.5)
        clr.w *= 1.0 - clamp((tformed.z - AlphaFog.y) / AlphaFog.z, 0.0, 1.0);
    flatColor = clr;
    smoothColor = clr;
    texCoords = vUV;
}
)GLSL";

const char *kGndPS = GND_PARAMS R"GLSL(
uniform sampler2D texSample;      // 0: the ground atlas (macro colour)
uniform sampler2D maskA;          // 1: class weights 0-3
uniform sampler2D maskB;          // 2: class weights 4-7
uniform sampler2DArray detAlb;    // 3: albedo multiplier x0.5 (rgb), height (a)
uniform sampler2DArray detNrm;    // 4: normal xy, roughness, metalness
uniform sampler2D macroNoise;     // 5: low-frequency variation
uniform vec3 CamPos;
uniform vec3 SunW;                // world, towards the sun
uniform vec3 Light;               // sunLin, ambLin, hemiHalf
uniform vec4 Tile;                // 1/fine, 1/coarse, cos, sin of the coarse rotation
uniform vec3 Strength;            // albedo, normal, specular
uniform float MacroVar;
uniform float MacroLod;           // bicubic floor level of the atlas
uniform vec2 Fade;                // view depth: normal/specular fade start, end
uniform vec4 ClassSpec[2];        // per-class specular strength
uniform int Layers;
uniform vec3 AtmGrade;            // the sky's colour grade (1 = none)
uniform vec3 AtmHaze[8];          // the sky's horizon colour per 45 deg sector (black = the 1998 fog)
in vec4 smoothColor;
flat in vec4 flatColor;
in vec2 texCoords;
in vec3 wPos;
in vec3 viewPos;
in float vDepth;
in float hazeV;
const float PI = 3.14159265;

vec3 toLin(vec3 c)
{
    return mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), step(0.04045, c));
}
vec3 toSrgb(vec3 c)
{
    c = clamp(c, 0.0, 1.0);
    return mix(c * 12.92, 1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055, step(0.0031308, c));
}
vec3 atmHazeAt(vec3 wdir)
{
    float t = (atan(wdir.x, wdir.z) * 57.2957795 + 180.0) / 45.0;
    float fl = floor(t);
    int i0 = int(fl) & 7;
    int i1 = (i0 + 1) & 7;
    return mix(AtmHaze[i0], AtmHaze[i1], t - fl);
}

// cubic B-spline of the atlas at one mip level, 4 bilinear taps, each clamped to the 2x2 atlas tile of the fragment
vec4 macroCubic(vec2 uv, float lod)
{
    int L = int(floor(lod));
    vec2 sz = vec2(textureSize(texSample, L));
    vec2 cell = floor(uv * 2.0);
    vec2 lo = cell * 0.5 + 0.75 / sz;
    vec2 hi = (cell + 1.0) * 0.5 - 0.75 / sz;
    vec2 st = uv * sz - 0.5;
    vec2 i = floor(st);
    vec2 f = st - i;
    vec2 f2 = f * f, f3 = f2 * f;
    vec2 w0 = (1.0 / 6.0) * (-f3 + 3.0 * f2 - 3.0 * f + 1.0);
    vec2 w1 = (1.0 / 6.0) * (3.0 * f3 - 6.0 * f2 + 4.0);
    vec2 w2 = (1.0 / 6.0) * (-3.0 * f3 + 3.0 * f2 + 3.0 * f + 1.0);
    vec2 w3 = (1.0 / 6.0) * f3;
    vec2 g0 = w0 + w1, g1 = w2 + w3;
    vec2 h0 = (i - 1.0 + w1 / g0 + 0.5) / sz;
    vec2 h1 = (i + 1.0 + w3 / g1 + 0.5) / sz;
    h0 = clamp(h0, lo, hi);
    h1 = clamp(h1, lo, hi);
    float fl = float(L);
    vec4 a = textureLod(texSample, vec2(h0.x, h0.y), fl);
    vec4 b = textureLod(texSample, vec2(h1.x, h0.y), fl);
    vec4 c = textureLod(texSample, vec2(h0.x, h1.y), fl);
    vec4 d = textureLod(texSample, vec2(h1.x, h1.y), fl);
    return g0.y * (g0.x * a + g1.x * b) + g1.y * (g0.x * c + g1.x * d);
}

float classWeight(vec4 a, vec4 b, int i)
{
    return i < 4 ? a[i] : b[i - 4];
}

void main()
{
    if (abs(Fog.x) > 1.5 && length(viewPos) > abs(Fog.x))
        discard;
    vec4 vc = Flat ? flatColor : smoothColor;
    vec2 uv = texCoords;

    // ---- macro: the atlas (its mip level by hand: no textureQueryLod in GLSL 1.40)
    vec2 tsz = vec2(textureSize(texSample, 0));
    vec2 ddx = dFdx(uv * tsz), ddy = dFdy(uv * tsz);
    float qlod = 0.5 * log2(max(max(dot(ddx, ddx), dot(ddy, ddy)), 1e-8));
    vec4 hw = texture(texSample, uv);
    vec4 macro = hw;
    float tm = clamp(qlod - MacroLod, 0.0, 1.0);    // 0 = magnified past the floor, 1 = minified
    if (tm < 1.0)
        macro = mix(macroCubic(uv, max(MacroLod, 0.0)), hw, tm);
    if (ATest && hw.w * vc.w <= 0.0)
        discard;

    // ---- geometry
    vec3 dpx = dFdx(wPos), dpy = dFdy(wPos);
    vec3 Ng = normalize(cross(dpx, dpy));
    if (dot(Ng, CamPos - wPos) < 0.0)
        Ng = -Ng;
    vec3 an = abs(Ng);
    vec2 p;
    vec3 U, V;
    if (an.y >= max(an.x, an.z)) { p = wPos.xz; U = vec3(1, 0, 0); V = vec3(0, 0, 1); }
    else if (an.x >= an.z)       { p = wPos.zy; U = vec3(0, 0, 1); V = vec3(0, 1, 0); }
    else                         { p = wPos.xy; U = vec3(1, 0, 0); V = vec3(0, 1, 0); }
    vec2 uv1 = p * Tile.x;
    mat2 R = mat2(Tile.z, Tile.w, -Tile.w, Tile.z);
    vec2 uv2 = R * (p * Tile.y) + vec2(0.37, 0.71);

    // ---- classes: top two of the atlas mask
    vec4 ma = texture(maskA, uv);
    vec4 mb = texture(maskB, uv);
    int c1 = 0, c2 = 0;
    float w1 = -1.0, w2 = -1.0;
    for (int i = 0; i < Layers; ++i)
    {
        float w = classWeight(ma, mb, i);
        if (w > w1) { w2 = w1; c2 = c1; w1 = w; c1 = i; }
        else if (w > w2) { w2 = w; c2 = i; }
    }
    w2 = max(w2, 0.0);

    vec4 a1 = texture(detAlb, vec3(uv1, float(c1)));
    vec4 a1c = texture(detAlb, vec3(uv2, float(c1)));
    vec4 n1 = texture(detNrm, vec3(uv1, float(c1)));
    vec4 n1c = texture(detNrm, vec3(uv2, float(c1)));
    float b1 = 1.0, b2 = 0.0;
    vec4 a2 = a1, a2c = a1c, n2 = n1, n2c = n1c;
    if (w2 > 0.02)
    {
        a2 = texture(detAlb, vec3(uv1, float(c2)));
        a2c = texture(detAlb, vec3(uv2, float(c2)));
        n2 = texture(detNrm, vec3(uv1, float(c2)));
        n2c = texture(detNrm, vec3(uv2, float(c2)));
        // height-aware blend: the higher material wins near the boundary
        float h1 = 0.6 * a1.a + 0.4 * a1c.a + w1 * 1.6;
        float h2 = 0.6 * a2.a + 0.4 * a2c.a + w2 * 1.6;
        float m = max(h1, h2) - 0.25;
        b1 = max(h1 - m, 0.0);
        b2 = max(h2 - m, 0.0);
        float s = b1 + b2;
        b1 /= s;
        b2 /= s;
    }
    vec3 m1 = (a1.rgb * 2.0) * mix(vec3(1.0), a1c.rgb * 2.0, 0.6);
    vec3 m2 = (a2.rgb * 2.0) * mix(vec3(1.0), a2c.rgb * 2.0, 0.6);
    vec3 mdet = m1 * b1 + m2 * b2;
    mat2 Rt = mat2(Tile.z, -Tile.w, Tile.w, Tile.z);
    vec2 t1 = (n1.xy * 2.0 - 1.0) + 0.6 * (Rt * (n1c.xy * 2.0 - 1.0));
    vec2 t2 = (n2.xy * 2.0 - 1.0) + 0.6 * (Rt * (n2c.xy * 2.0 - 1.0));
    vec2 txy = t1 * b1 + t2 * b2;
    float rough = mix(n1.z, n1c.z, 0.3) * b1 + mix(n2.z, n2c.z, 0.3) * b2;
    float metal = n1.w * b1 + n2.w * b2;
    float spec = ClassSpec[c1 / 4][c1 % 4] * b1 + ClassSpec[c2 / 4][c2 % 4] * b2;

    float fade = 1.0 - smoothstep(Fade.x, Fade.y, vDepth);
    txy *= Strength.y * fade;
    vec3 Uo = normalize(U - Ng * dot(U, Ng));
    vec3 Vo = normalize(V - Ng * dot(V, Ng));
    vec3 N = normalize(Ng + Uo * txy.x + Vo * txy.y);

    // ---- colour
    vec3 base = toLin(macro.rgb * vc.rgb);
    vec3 var = vec3(1.0);
    if (MacroVar > 0.0)
    {
        vec3 nz = texture(macroNoise, wPos.xz * (1.0 / 4800.0)).rgb;
        float v = (nz.r - 0.5) * 1.1 + (nz.g - 0.5) * 0.6 + (nz.b - 0.5) * 0.3;
        var = vec3(1.0 + MacroVar * 2.0 * v);
    }
    vec3 albedo = base * mix(vec3(1.0), mdet, Strength.x) * var;

    // ---- light: the sun as a ratio over the face (the baked shade stays the floor)
    vec3 up = vec3(0.0, -1.0, 0.0); // UA world y is DOWN
    float lg = Light.x * max(dot(Ng, SunW), 0.0) + Light.y + Light.z * dot(Ng, up);
    float ld = Light.x * max(dot(N, SunW), 0.0) + Light.y + Light.z * dot(N, up);
    float ratio = clamp(ld / max(lg, 1e-3), 0.25, 2.5);
    vec3 col = albedo * ratio;

    float specAmt = Strength.z * spec * fade;
    if (specAmt > 0.0)
    {
        vec3 Vd = normalize(CamPos - wPos);
        vec3 H = normalize(SunW + Vd);
        float NdL = max(dot(N, SunW), 0.0);
        float NdV = max(dot(N, Vd), 1e-4);
        float NdH = max(dot(N, H), 0.0);
        float VdH = max(dot(Vd, H), 0.0);
        float r = clamp(rough, 0.08, 1.0);
        float a2r = r * r * r * r;
        float dd = NdH * NdH * (a2r - 1.0) + 1.0;
        float D = a2r / (PI * dd * dd);
        float k = (r + 1.0) * (r + 1.0) / 8.0;
        float G = (NdL / (NdL * (1.0 - k) + k)) * (NdV / (NdV * (1.0 - k) + k));
        vec3 F0 = mix(vec3(0.04), clamp(base * 2.0, 0.0, 1.0), metal);
        vec3 F = F0 + (1.0 - F0) * pow(1.0 - VdH, 5.0);
        float shade = dot(vc.rgb, vec3(0.333));
        col += D * G * F / max(4.0 * NdL * NdV, 1e-4) * Light.x * NdL * specAmt * shade;
    }

    // ---- fog: the 1998 depth fog / near haze (vertex) or our distance fog (pixel), to the sky's horizon colour
    float f = hazeV;
    if (Fog.x > 1.5)
        f = max(f, clamp((length(viewPos) - Fog.y) / Fog.z, 0.0, 1.0));
    float a = hw.w * vc.w;
    if (AlphaFog.x > 1.5)
        a *= 1.0 - clamp((length(viewPos) - AlphaFog.y) / AlphaFog.z, 0.0, 1.0);
    gl_FragColor = vec4(mix(toSrgb(col) * AtmGrade, atmHazeAt(wPos - CamPos), f), a);
}
)GLSL";

typedef void (APIENTRY *PfnTexImage3D)(GLenum, GLint, GLint, GLsizei, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *);
PFNGLACTIVETEXTUREPROC pActive = NULL;

struct GroundPack
{
    bool tried = false, ok = false;
    GLuint detAlb = 0, detNrm = 0, noise = 0;
    int layers = 0;
    float tileFine = 48.0f, tileCoarse = 209.0f;
    float classSpec[8] = {0};
    std::map<int, std::pair<GLuint, GLuint>> masks; // set * 16 + atlas -> (A, B)
};
GroundPack &gPack = *new GroundPack(); // never destroyed (the engine is a static)

struct GndLoc
{
    int32_t CamRotInv = -1, CamPos = -1, SunW = -1, MacroLod = -1, Grade = -1, AtmFog = -1;
} gLoc;

const float kStrength[3] = {1.8f, 1.7f, 1.2f}; // albedo, normal, specular (UA Reforged's defaults)
const float kVar = 0.06f;
const float kMacroBias = -1.0f;                 // floor = the 1998 256 px level - 1 (512 of a 1024 HD atlas)
const float kFade[2] = {900.0f, 3200.0f};
// UA Reforged's V2 sun calibration (fit to the 1998 baked shade: a gentle key)
const float kSunLin = 0.2809f, kAmbLin = 0.4349f, kHemiHalf = 0.0f;

// COOP (09-12): GroundLoad decodes its pictures (2 big strips, the noise and 30 masks, one after another: ~0,4 s
// of the first Reforged level) on several threads first; LoadRgba takes them from here. GroundLoad's thread waits
// for them (nothing changes the file tree meanwhile). UA_HDPREFETCH=0: one after another as before.
std::map<std::string, SDL_Surface *> gPre;

SDL_Surface *LoadRgbaNow(const std::string &name);

void PrefetchRgba(const std::vector<std::string> &names)
{
    static const bool off = SDL_getenv("UA_HDPREFETCH") && SDL_getenv("UA_HDPREFETCH")[0] == '0';
    if ( off )
        return;
    std::vector<SDL_Surface *> got(names.size(), NULL);
    std::atomic<size_t> next(0);
    unsigned hw = std::thread::hardware_concurrency();
    int nt = (int)std::max(1u, std::min(8u, hw > 1 ? hw - 1 : 1u));
    std::vector<std::thread> th;
    for (int i = 0; i < nt; i++)
        th.emplace_back([&]() {
            for (size_t k; (k = next++) < names.size(); )
                got[k] = LoadRgbaNow(names[k]);
        });
    for (std::thread &t : th)
        t.join();
    for (size_t k = 0; k < names.size(); k++)
        gPre[names[k]] = got[k];
}

SDL_Surface *LoadRgba(const std::string &name)
{
    auto it = gPre.find(name);
    if ( it != gPre.end() )
    {
        SDL_Surface *s = it->second;
        gPre.erase(it);
        return s;
    }
    return LoadRgbaNow(name);
}

SDL_Surface *LoadRgbaNow(const std::string &name)
{
    std::vector<uint8_t> b;
    if ( !GFX::Engine.HdBytes(name, &b) || b.empty() )
        return NULL;
    SDL_Surface *s = IMG_Load_RW(SDL_RWFromConstMem(b.data(), b.size()), 1);
    if ( !s )
        return NULL;
    SDL_Surface *c = SDL_ConvertSurfaceFormat(s, SDL_PIXELFORMAT_ABGR8888, 0);
    SDL_FreeSurface(s);
    return c;
}

GLuint UploadArray(const std::string &name, int *layersOut, float aniso)
{
    static PfnTexImage3D texImage3D = (PfnTexImage3D)SDL_GL_GetProcAddress("glTexImage3D");
    if ( !texImage3D )
        return 0;
    SDL_Surface *c = LoadRgba(name);
    if ( !c )
        return 0;
    const int w = c->w, n = c->h / w;
    if ( n < 1 || c->h != n * w )
    {
        ypa_log_out("COOP RFGROUND: %s is not a strip of square layers (%dx%d)\n", name.c_str(), c->w, c->h);
        SDL_FreeSurface(c);
        return 0;
    }
    GLuint t = 0;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D_ARRAY, t);
    SDL_LockSurface(c);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, c->pitch / 4);
    texImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8, w, w, n, 0, GL_RGBA, GL_UNSIGNED_BYTE, c->pixels);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    SDL_UnlockSurface(c);
    SDL_FreeSurface(c);
    if ( Glext::GLGenerateMipmap )
        Glext::GLGenerateMipmap(GL_TEXTURE_2D_ARRAY);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, Glext::GLGenerateMipmap ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_REPEAT);
    if ( aniso > 1.0f )
        glTexParameterf(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAX_ANISOTROPY_EXT, aniso);
    glBindTexture(GL_TEXTURE_2D_ARRAY, 0);
    *layersOut = n;
    return t;
}

// 2D texture from rows y0..y0+h of a surface
GLuint Upload2D(SDL_Surface *c, int y0, int h, bool mips, bool repeat)
{
    GLuint t = 0;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    SDL_LockSurface(c);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, c->pitch / 4);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, c->w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, (uint8_t *)c->pixels + (size_t)y0 * c->pitch);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    SDL_UnlockSurface(c);
    if ( mips && Glext::GLGenerateMipmap )
        Glext::GLGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, (mips && Glext::GLGenerateMipmap) ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE);
    return t;
}

bool Inverse3(const mat3x3 &m, float out[9])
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

// the pack and the program, the first time a floor atlas is drawn with style Reforged (kept for good)
bool GFXEngine::GroundLoad()
{
    gPack.tried = true;
    pActive = (PFNGLACTIVETEXTUREPROC)SDL_GL_GetProcAddress("glActiveTexture");
    std::vector<uint8_t> b;
    if ( !pActive || !HdBytes("data:hdui/rfground.txt", &b) )
        return false;
    uint32_t t0 = SDL_GetTicks();
    std::string txt(b.begin(), b.end());
    size_t p = 0;
    while ( p < txt.size() )
    {
        size_t e = txt.find('\n', p);
        std::string line = txt.substr(p, e == std::string::npos ? std::string::npos : e - p);
        p = e == std::string::npos ? txt.size() : e + 1;
        float v, r, m, s, d, n;
        int ci;
        char name[64];
        if ( sscanf(line.c_str(), "tile_fine %f", &v) == 1 ) gPack.tileFine = v;
        else if ( sscanf(line.c_str(), "tile_coarse %f", &v) == 1 ) gPack.tileCoarse = v;
        else if ( sscanf(line.c_str(), "class %d %63s rough %f metal %f spec %f detail %f normal %f", &ci, name, &r, &m, &s, &d, &n) == 7
                  && ci >= 0 && ci < 8 )
            gPack.classSpec[ci] = s;
    }
    GLfloat aniso = 0.0f;
    glGetFloatv(0x84FF, &aniso); // GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT: max of the driver (0 = no extension)
    glGetError();
    {
        std::vector<std::string> pre = {"data:hdui/rfgnd_alb.wbp", "data:hdui/rfgnd_nrm.wbp", "data:hdui/rfgnd_noise.png"};
        for ( int set = 1; set <= 6; ++set )
            for ( int k = 1; k <= 5; ++k )
                if ( HdMayExist(fmt::sprintf("data:hdui/rfgnd_s%d_b%d.png", set, k)) )
                    pre.push_back(fmt::sprintf("data:hdui/rfgnd_s%d_b%d.png", set, k));
        PrefetchRgba(pre);
    }
    int la = 0, ln = 0;
    gPack.detAlb = UploadArray("data:hdui/rfgnd_alb.wbp", &la, std::min(aniso, 16.0f));
    gPack.detNrm = UploadArray("data:hdui/rfgnd_nrm.wbp", &ln, std::min(aniso, 16.0f));
    if ( SDL_Surface *c = LoadRgba("data:hdui/rfgnd_noise.png") )
    {
        gPack.noise = Upload2D(c, 0, c->h, true, true);
        SDL_FreeSurface(c);
    }
    int nmask = 0;
    for ( int set = 1; set <= 6; ++set )
        for ( int k = 1; k <= 5; ++k )
            if ( SDL_Surface *c = LoadRgba(fmt::sprintf("data:hdui/rfgnd_s%d_b%d.png", set, k)) )
            {
                if ( c->h == c->w * 2 )
                {
                    gPack.masks[set * 16 + k] = std::make_pair(Upload2D(c, 0, c->w, false, true), Upload2D(c, c->w, c->w, false, true));
                    nmask++;
                }
                SDL_FreeSurface(c);
            }
    for ( auto &kv : gPre ) // decoded and not asked for (none expected)
        if ( kv.second )
            SDL_FreeSurface(kv.second);
    gPre.clear();
    glBindTexture(GL_TEXTURE_2D, 0);
    _lastStates.Tex = 0; // unit 0's binding was touched
    if ( !gPack.detAlb || !gPack.detNrm || la != ln || !gPack.noise || !nmask )
    {
        ypa_log_out("COOP RFGROUND: the pack is incomplete, the 1998 floor stays\n");
        return false;
    }
    gPack.layers = std::min(la, 8);

    uint32_t vs = CompileShader(GL_VERTEX_SHADER, kGndVS);
    uint32_t ps = CompileShader(GL_FRAGMENT_SHADER, kGndPS);
    uint32_t id = Glext::GLCreateProgram();
    Glext::GLAttachShader(id, ps);
    Glext::GLAttachShader(id, vs);
    Glext::GLLinkProgram(id);
    if ( Glext::GLGetUniformLocation(id, "CamRotInv") < 0 ) // (no glGetProgramiv in our loader: not linked = no uniforms)
    {
        ypa_log_out("COOP RFGROUND: program did not link (see the shader log above), the 1998 floor stays\n");
        Glext::GLDeleteProgram(id);
        return false;
    }
    _gndProg = TShaderProg(id);
    BindVBOParameters(_gndProg);
    gLoc.CamRotInv = Glext::GLGetUniformLocation(id, "CamRotInv");
    gLoc.CamPos = Glext::GLGetUniformLocation(id, "CamPos");
    gLoc.SunW = Glext::GLGetUniformLocation(id, "SunW");
    gLoc.MacroLod = Glext::GLGetUniformLocation(id, "MacroLod");
    gLoc.Grade = Glext::GLGetUniformLocation(id, "AtmGrade");
    gLoc.AtmFog = Glext::GLGetUniformLocation(id, "AtmFog");

    Glext::GLUseProgram(id);
    Glext::GLUniform1i(Glext::GLGetUniformLocation(id, "texSample"), 0);
    Glext::GLUniform1i(Glext::GLGetUniformLocation(id, "maskA"), 1);
    Glext::GLUniform1i(Glext::GLGetUniformLocation(id, "maskB"), 2);
    Glext::GLUniform1i(Glext::GLGetUniformLocation(id, "detAlb"), 3);
    Glext::GLUniform1i(Glext::GLGetUniformLocation(id, "detNrm"), 4);
    Glext::GLUniform1i(Glext::GLGetUniformLocation(id, "macroNoise"), 5);
    Glext::GLUniform3f(Glext::GLGetUniformLocation(id, "Light"), kSunLin, kAmbLin, kHemiHalf);
    const float rot = 0.6283f;
    Glext::GLUniform4f(Glext::GLGetUniformLocation(id, "Tile"), 1.0f / gPack.tileFine, 1.0f / gPack.tileCoarse, cosf(rot), sinf(rot));
    Glext::GLUniform3f(Glext::GLGetUniformLocation(id, "Strength"), kStrength[0], kStrength[1], kStrength[2]);
    Glext::GLUniform1f(Glext::GLGetUniformLocation(id, "MacroVar"), kVar);
    Glext::GLUniform2f(Glext::GLGetUniformLocation(id, "Fade"), kFade[0], kFade[1]);
    Glext::GLUniform4f(Glext::GLGetUniformLocation(id, "ClassSpec[0]"), gPack.classSpec[0], gPack.classSpec[1], gPack.classSpec[2], gPack.classSpec[3]);
    Glext::GLUniform4f(Glext::GLGetUniformLocation(id, "ClassSpec[1]"), gPack.classSpec[4], gPack.classSpec[5], gPack.classSpec[6], gPack.classSpec[7]);
    Glext::GLUniform1i(Glext::GLGetUniformLocation(id, "Layers"), gPack.layers);
    Glext::GLUseProgram(_lastStates.Prog.ID);
    gPack.ok = true;
    ypa_log_out("COOP RFGROUND: ready: %d layers, %d masks, aniso %.0f, %u ms\n", gPack.layers, nmask, aniso, SDL_GetTicks() - t0);
    return true;
}

// a floor atlas draw of a set with masks, with style Reforged
bool GFXEngine::GroundUse(TRenderNode *nod, uint32_t flags)
{
    if ( _glowReplay || !(flags & RFLAGS_TEXTURED) || (flags & (RFLAGS_SKY | RFLAGS_LUMTRACY | RFLAGS_ZEROTRACY)) )
        return false;
    const ResBitmap *t = nod->Tex;
    if ( !t || !t->groundAtlas || !t->hwTex || Style() != 2 )
        return false;
    if ( !gPack.tried )
    {
        const char *env = getenv("UA_RFGROUND");
        if ( (env && !strcmp(env, "0")) || !GroundLoad() )
            return false;
    }
    return gPack.ok && gPack.masks.count(t->groundSet * 16 + t->groundAtlas) != 0;
}

// after SetRenderStates (the program is bound)
void GFXEngine::GroundSetup(TRenderNode *nod)
{
    const ResBitmap *t = nod->Tex;
    const std::pair<GLuint, GLuint> &mk = gPack.masks[t->groundSet * 16 + t->groundAtlas];
    const RfAtmos::State &st = RfAtmos::Get();
    static int seenGen = -1;
    static float lastInv[9] = {0};
    static float lastPos[3] = {1e30f, 0, 0};
    static int lastW = -1;
    if ( seenGen != st.gen ) // a new level: the sky's sun and atmosphere
    {
        seenGen = st.gen;
        const uint32_t id = _gndProg.ID;
        float s[3] = {st.sunDir[0], st.sunDir[1], st.sunDir[2]};
        float l = sqrtf(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]);
        Glext::GLUniform3f(gLoc.SunW, s[0] / l, s[1] / l, s[2] / l);
        float zero[3] = {0, 0, 0}, one[3] = {1, 1, 1};
        const float *g = st.active ? st.grade : one;
        Glext::GLUniform3f(gLoc.Grade, g[0], g[1], g[2]);
        for ( int i = 0; i < 8; ++i )
        {
            const float *h = st.active ? st.haze[i] : zero;
            Glext::GLUniform3f(Glext::GLGetUniformLocation(id, fmt::sprintf("AtmHaze[%d]", i).c_str()), h[0], h[1], h[2]);
        }
        Glext::GLUniform4f(gLoc.AtmFog, st.nearStart, 1.0f / st.nearRange, st.active ? st.nearMax : 0.0f, 0.0f);
    }
    if ( TF::TForm3D *view = TF::Engine.GetViewPoint() )
    {
        float inv[9];
        if ( Inverse3(view->CalcSclRot, inv) && memcmp(inv, lastInv, sizeof(inv)) != 0 )
        {
            memcpy(lastInv, inv, sizeof(inv));
            Glext::GLUniformMatrix3fv(gLoc.CamRotInv, 1, GL_TRUE, inv);
        }
        float pos[3] = {(float)view->CalcPos.x, (float)view->CalcPos.y, (float)view->CalcPos.z};
        if ( memcmp(pos, lastPos, sizeof(pos)) != 0 )
        {
            memcpy(lastPos, pos, sizeof(pos));
            Glext::GLUniform3f(gLoc.CamPos, pos[0], pos[1], pos[2]);
        }
    }
    // macro floor: the 1998 256 px level (+ bias), whatever the size (our HD atlas or not; > 256 px have mipmaps)
    if ( t->width != lastW )
    {
        lastW = t->width;
        Glext::GLUniform1f(gLoc.MacroLod, t->width > 256 ? log2f(t->width / 256.0f) + kMacroBias : 0.0f);
    }
    pActive(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, mk.first);
    pActive(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, mk.second);
    pActive(GL_TEXTURE3);
    glBindTexture(GL_TEXTURE_2D_ARRAY, gPack.detAlb);
    pActive(GL_TEXTURE4);
    glBindTexture(GL_TEXTURE_2D_ARRAY, gPack.detNrm);
    pActive(GL_TEXTURE5);
    glBindTexture(GL_TEXTURE_2D, gPack.noise);
    pActive(GL_TEXTURE0);
}
}

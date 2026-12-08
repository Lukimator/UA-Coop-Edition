// Style Reforged: UA Reforged's HD models (OBJ + PBR maps) drawn with its "V2" program. Port of the V2 parts of UA
// Reforged's system/gfx.cpp and system/stdshdr.cpp (Amelia Aura, GPLv2), fitted to GLSL 1.40 and to our
// atmosphere (gfx_atmos.cpp: the depth fog fades to the sky's horizon colour, plus the near haze) and our distance
// fog of the wider view. Only meshes with a TPbrMaterial (obj3d.cpp, rfmodels.cpp) reach it: every 1998 mesh keeps
// its program. Settings = Reforged's "High" (V2 FULL): sun 0.70 / ambient 0.20 (x the sky's tints), exposure 0.85,
// PBR Neutral without the toe, normal maps, far-v2 (small on screen: matte, dark rim, diffuse x1.9).
#include <algorithm>
#include <cmath>
#include <cstring>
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

#ifndef GL_COMPRESSED_RGB_S3TC_DXT1_EXT
#define GL_COMPRESSED_RGB_S3TC_DXT1_EXT 0x83F0
#endif
#ifndef GL_COMPRESSED_RGBA_S3TC_DXT5_EXT
#define GL_COMPRESSED_RGBA_S3TC_DXT5_EXT 0x83F3
#endif
#ifndef GL_COMPRESSED_SRGB_S3TC_DXT1_EXT
#define GL_COMPRESSED_SRGB_S3TC_DXT1_EXT 0x8C4C
#endif
#ifndef GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT5_EXT
#define GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT5_EXT 0x8C4F
#endif
#ifndef GL_COMPRESSED_RG_RGTC2
#define GL_COMPRESSED_RG_RGTC2 0x8DBD
#endif
#ifndef GL_COMPRESSED_RGBA_BPTC_UNORM
#define GL_COMPRESSED_RGBA_BPTC_UNORM 0x8E8C
#endif
#ifndef GL_COMPRESSED_SRGB_ALPHA_BPTC_UNORM
#define GL_COMPRESSED_SRGB_ALPHA_BPTC_UNORM 0x8E8D
#endif
#ifndef GL_SRGB8_ALPHA8
#define GL_SRGB8_ALPHA8 0x8C43
#endif
#ifndef GL_TEXTURE_MAX_ANISOTROPY_EXT
#define GL_TEXTURE_MAX_ANISOTROPY_EXT 0x84FE
#define GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT 0x84FF
#endif

namespace GFX
{
namespace
{
#define V2_PARAMS "\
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

const char *kV2VS = V2_PARAMS R"GLSL(
uniform mat3 AtmCamRot;    // view -> world rotation
uniform vec4 AtmFog;       // near haze: start, 1/range, max, -
uniform vec3 AtmHaze[8];   // display colour per 45 deg sector (black without the atmosphere)
in vec3 vPos;
in vec4 vColor;
in vec2 vUV;
in vec3 vNormal;
in vec4 vTangent;
out vec3 vsPos;
out vec3 vsNorm;
out vec4 vsTan;
out vec2 texCoords;
out vec4 baseColor;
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
    gl_Position = MProj * tformed;
    mat3 m = mat3(MView);
    mat3 nm = transpose(inverse(m));
    vsPos = tformed.xyz;
    vsNorm = nm * vNormal;
    // a mirroring model-view flips cross(N,T): keep the bitangent on the side the UVs say it is
    float det = dot(m[0], cross(m[1], m[2]));
    vsTan = vec4(m * vTangent.xyz, vTangent.w * sign(det));
    float fg = 0.0;
    if (Fog.x > 0.0 && Fog.x < 1.5)
        fg = clamp((tformed.z - Fog.y) / Fog.z, 0.0, 1.0);
    float nh = AtmFog.z * clamp((tformed.z - AtmFog.x) * AtmFog.y, 0.0, 1.0);
    hazeV = vec4(atmHazeAt(AtmCamRot * tformed.xyz), max(fg, nh));
    baseColor = vColor;
    if (AlphaFog.x > 0.0 && AlphaFog.x < 1.5)
        baseColor.w *= 1.0 - clamp((tformed.z - AlphaFog.y) / AlphaFog.z, 0.0, 1.0);
    texCoords = vUV;
}
)GLSL";

const char *kV2PS = V2_PARAMS R"GLSL(
uniform sampler2D texSample;
uniform sampler2D normSample;
uniform sampler2D ormSample;
uniform sampler2D emiSample;
uniform vec3 SunDir;     // view space, unit, towards the sun
uniform vec3 SunColor;   // linear, "albedo units"
uniform vec3 Ambient;    // linear
uniform int HasNormal;
uniform int HasOrm;
uniform int HasEmissive;
uniform vec2 RoughMetal;
uniform vec3 Emission;
uniform float Exposure;
uniform int AlbedoLinear;  // 1 = texSample is a GL sRGB texture (returns linear)
uniform float NormalScale;
uniform int NormalRG;      // 1 = BC5 (RG) normal map, z rebuilt
uniform vec4 FarLod;       // far-v2 x far fade: x rim darkening, y N.V where it starts, z N.V where full, w spec cut
uniform float FarGain;     // far-v2: gain on the diffuse terms (1 = off)
in vec3 vsPos;
in vec3 vsNorm;
in vec4 vsTan;
in vec2 texCoords;
in vec4 baseColor;
in vec4 hazeV;
out vec4 fragColor;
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
// Khronos PBR Neutral tone mapper, without the toe
vec3 neutralTonemap(vec3 color)
{
    const float startCompression = 0.8 - 0.04;
    const float desaturation = 0.15;
    float peak = max(color.r, max(color.g, color.b));
    if (peak < startCompression) return color;
    const float d = 1.0 - startCompression;
    float newPeak = 1.0 - d * d / (peak + d - startCompression);
    color *= newPeak / peak;
    float g = 1.0 - 1.0 / (desaturation * (peak - newPeak) + 1.0);
    return mix(color, newPeak * vec3(1.0), g);
}
void main()
{
    if (abs(Fog.x) > 1.5 && length(vsPos) > abs(Fog.x))
        discard;
    vec4 alb = vec4(baseColor.rgb, 1.0);
    vec3 albedo;
    if (AlbedoLinear != 0)
    {
        vec4 t = Textured ? texture(texSample, texCoords) : vec4(1.0);
        alb.w = t.w;
        albedo = toLin(baseColor.rgb) * t.rgb;
    }
    else
    {
        if (Textured)
            alb *= texture(texSample, texCoords);
        albedo = toLin(alb.rgb);
    }
    if (ATest && alb.w <= 0.0)
        discard;

    vec3 N = normalize(vsNorm);
    vec3 Ng = N;
    if (HasNormal != 0)
    {
        vec3 T = normalize(vsTan.xyz - N * dot(N, vsTan.xyz));
        vec3 B = cross(N, T) * vsTan.w;
        vec3 mm = texture(normSample, texCoords).xyz * 2.0 - 1.0;
        if (NormalRG != 0)
            mm.z = sqrt(max(0.0, 1.0 - dot(mm.xy, mm.xy)));
        mm.xy *= NormalScale;
        N = normalize(T * mm.x + B * mm.y + N * mm.z);
    }

    float rough = RoughMetal.x;
    float metal = RoughMetal.y;
    if (HasOrm != 0)
    {
        vec3 o = texture(ormSample, texCoords).rgb;
        rough *= o.g;
        metal *= o.b;
    }
    rough = clamp(rough, 0.045, 1.0);

    vec3 V = normalize(-vsPos);
    vec3 L = SunDir;
    vec3 H = normalize(L + V);
    float NdL = max(dot(N, L), 0.0);
    float NdV = max(dot(N, V), 1e-4);
    float NdH = max(dot(N, H), 0.0);
    float VdH = max(dot(V, H), 0.0);

    vec3 F0 = mix(vec3(0.04), albedo, metal);
    float a = rough * rough;
    float a2 = a * a;
    float dd = NdH * NdH * (a2 - 1.0) + 1.0;
    float D = a2 / (PI * dd * dd);
    float k = (rough + 1.0) * (rough + 1.0) / 8.0;
    float G = (NdL / (NdL * (1.0 - k) + k)) * (NdV / (NdV * (1.0 - k) + k));
    vec3 F = F0 + (1.0 - F0) * pow(1.0 - VdH, 5.0);
    vec3 specBrdf = D * G * F / max(4.0 * NdL * NdV, 1e-4);
    vec3 kd = (1.0 - F) * (1.0 - metal);
    vec3 Fa = F0 + (max(vec3(1.0 - rough), F0) - F0) * pow(1.0 - NdV, 5.0);

    float keep = mix(1.0 - FarLod.w, 1.0, metal); // metals keep theirs: it is their colour
    vec3 lit = kd * albedo * SunColor * NdL + albedo * (1.0 - metal) * Ambient;
    lit *= FarGain;
    lit += specBrdf * PI * SunColor * NdL * keep;
    lit += Fa * Ambient * keep;
    if (HasEmissive != 0)
        lit += toLin(texture(emiSample, texCoords).rgb) * Emission;
    if (FarLod.x > 0.0)
    {
        float ndvG = max(dot(Ng, V), 0.0);
        lit *= 1.0 - FarLod.x * (1.0 - smoothstep(FarLod.z, FarLod.y, ndvG));
    }
    lit *= Exposure;

    float f = hazeV.a;
    if (Fog.x > 1.5)
        f = max(f, clamp((length(vsPos) - Fog.y) / Fog.z, 0.0, 1.0));
    float aw = alb.w * baseColor.w;
    if (AlphaFog.x > 1.5)
        aw *= 1.0 - clamp((length(vsPos) - AlphaFog.y) / AlphaFog.z, 0.0, 1.0);
    fragColor = vec4(mix(toSrgb(neutralTonemap(lit)), hazeV.rgb, f), aw);
}
)GLSL";

// Reforged "High" (gfxsettings.cpp kNl*): sun direction and strengths, exposure, far-v2
const float kSunWorld[3] = {-0.551f, -0.695f, -0.462f};
const float kSunLin = 0.70f, kAmbLin = 0.20f, kExposure = 0.85f;
const float kFarPx0 = 64.0f, kFarPx1 = 160.0f;
const float kFarEdge = 0.7f, kFarEdgeN0 = 0.75f, kFarEdgeN1 = 0.35f;
const float kFarSpec = 1.0f, kFarGain = 1.9f;

PFNGLACTIVETEXTUREPROC pActiveTexture = NULL;
typedef void (APIENTRY *PfnCompressedTexImage2D)(GLenum, GLint, GLenum, GLsizei, GLsizei, GLint, GLsizei, const void *);
PfnCompressedTexImage2D pCompressedTexImage2D = NULL;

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

// far-v2 fade for one draw: 1 when the mesh is small on screen, 0 at close range
float FarFade(const TRenderNode *nod)
{
    if ( !nod->Mesh || !nod->Mesh->BoundBox.Inited )
        return 0.0f;
    const TBoundBox &bb = nod->Mesh->BoundBox;
    const mat4x4 &m = nod->TForm;
    vec3d c = m.Transform((bb.Min + bb.Max) * 0.5);
    if ( c.z <= 1.0 )
        return 0.0f;
    double r = (bb.Max - bb.Min).length() * 0.5 * sqrt(m.m10 * m.m10 + m.m11 * m.m11 + m.m12 * m.m12);
    Common::Point res = System::GetResolution();
    double D = 2.0 * r / c.z * 0.5 * res.y;
    if ( D >= kFarPx1 )
        return 0.0f;
    if ( D <= kFarPx0 )
        return 1.0f;
    float t = (float)((D - kFarPx0) / (kFarPx1 - kFarPx0));
    return 1.0f - t * t * (3.0f - 2.0f * t);
}

struct TexCaps { bool s3tc = false, s3tcSrgb = false, rgtc = false, bptc = false; };

bool ProbeCompressed(GLenum fmt, int blockBytes)
{
    if ( !pCompressedTexImage2D )
        return false;
    uint8_t blk[16] = {0};
    while ( glGetError() != GL_NO_ERROR ) {}
    pCompressedTexImage2D(GL_TEXTURE_2D, 0, fmt, 4, 4, 0, blockBytes, blk);
    GLint comp = 0;
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_COMPRESSED, &comp);
    return glGetError() == GL_NO_ERROR && comp;
}

void LoadGlProcs()
{
    if ( !pActiveTexture )
        pActiveTexture = (PFNGLACTIVETEXTUREPROC)SDL_GL_GetProcAddress("glActiveTexture");
    if ( !pCompressedTexImage2D )
        pCompressedTexImage2D = (PfnCompressedTexImage2D)SDL_GL_GetProcAddress("glCompressedTexImage2D");
}

float MaxAniso()
{
    static float a = -1.0f;
    if ( a < 0.0f )
    {
        a = 1.0f;
        const char *ext = (const char *)glGetString(GL_EXTENSIONS);
        if ( ext && strstr(ext, "GL_EXT_texture_filter_anisotropic") )
            glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &a);
        a = std::min(a, 8.0f);
    }
    return a;
}
}

int32_t GFXEngine::V2Loc(const char *name)
{
    auto it = _v2Loc.find(name);
    if ( it != _v2Loc.end() )
        return it->second;
    int32_t l = Glext::GLGetUniformLocation(_v2Prog.ID, name);
    _v2Loc[name] = l;
    return l;
}

bool GFXEngine::V2Use(TRenderNode *nod, uint32_t flags)
{
    if ( !nod->Pbr || _glowReplay || (flags & (RFLAGS_SKY | RFLAGS_LUMTRACY)) )
        return false;
    if ( !_v2Tried )
    {
        _v2Tried = true;
        LoadGlProcs();
        uint32_t vs = CompileShader(GL_VERTEX_SHADER, kV2VS);
        uint32_t ps = CompileShader(GL_FRAGMENT_SHADER, kV2PS);
        uint32_t id = Glext::GLCreateProgram();
        Glext::GLAttachShader(id, ps);
        Glext::GLAttachShader(id, vs);
        Glext::GLLinkProgram(id);
        if ( Glext::GLGetUniformLocation(id, "SunDir") < 0 || !pActiveTexture )
        {
            ypa_log_out("COOP RFMODELS: V2 program did not link (see the shader log above): HD models unlit\n");
            Glext::GLDeleteProgram(id);
            return false;
        }
        _v2Prog = TShaderProg(id);
        BindVBOParameters(_v2Prog);
        Glext::GLUseProgram(id);
        Glext::GLUniform1i(Glext::GLGetUniformLocation(id, "texSample"), 0);
        Glext::GLUniform1i(Glext::GLGetUniformLocation(id, "normSample"), 1);
        Glext::GLUniform1i(Glext::GLGetUniformLocation(id, "ormSample"), 2);
        Glext::GLUniform1i(Glext::GLGetUniformLocation(id, "emiSample"), 3);
        Glext::GLUseProgram(_lastStates.Prog.ID);
        ypa_log_out("COOP RFMODELS: V2 program ready\n");
    }
    return _v2Prog.ID != 0;
}

// after SetRenderStates (the program is bound)
void GFXEngine::V2Setup(TRenderNode *nod)
{
    const TPbrMaterial *pbr = nod->Pbr;
    const RfAtmos::State &st = RfAtmos::Get();

    Glext::GLVertexAttribPointer(_v2Prog.NormalLoc, 3, GL_FLOAT, GL_FALSE, sizeof(TVertex), (void *)offsetof(TVertex, Normal));
    Glext::GLVertexAttribPointer(_v2Prog.TangentLoc, 4, GL_FLOAT, GL_FALSE, sizeof(TVertex), (void *)offsetof(TVertex, Tangent));

    const int gen = st.active ? st.gen : -2;
    if ( _v2Gen != gen )
    {
        _v2Gen = gen;
        for ( int i = 0; i < 8; ++i )
        {
            char nm[16];
            snprintf(nm, sizeof(nm), "AtmHaze[%d]", i);
            if ( st.active )
                Glext::GLUniform3f(V2Loc(nm), st.haze[i][0], st.haze[i][1], st.haze[i][2]);
            else
                Glext::GLUniform3f(V2Loc(nm), 0.0f, 0.0f, 0.0f);
        }
        Glext::GLUniform4f(V2Loc("AtmFog"), st.nearStart, 1.0f / st.nearRange, st.active ? st.nearMax : 0.0f, 0.0f);
        Glext::GLUniform1f(V2Loc("Exposure"), kExposure);
        if ( st.active )
        {
            Glext::GLUniform3f(V2Loc("SunColor"), kSunLin * st.sunTint[0], kSunLin * st.sunTint[1], kSunLin * st.sunTint[2]);
            Glext::GLUniform3f(V2Loc("Ambient"), kAmbLin * st.ambTint[0], kAmbLin * st.ambTint[1], kAmbLin * st.ambTint[2]);
        }
        else
        {
            Glext::GLUniform3f(V2Loc("SunColor"), kSunLin, kSunLin, kSunLin);
            Glext::GLUniform3f(V2Loc("Ambient"), kAmbLin, kAmbLin, kAmbLin);
        }
    }

    vec3d sunW(kSunWorld[0], kSunWorld[1], kSunWorld[2]);
    if ( st.active )
        sunW = vec3d(st.sunDir[0], st.sunDir[1], st.sunDir[2]);
    vec3d sun = sunW;
    if ( TF::TForm3D *view = TF::Engine.GetViewPoint() )
    {
        sun = view->CalcSclRot.Transform(sunW);
        float inv[9];
        if ( Inv3(view->CalcSclRot, inv) )
            Glext::GLUniformMatrix3fv(V2Loc("AtmCamRot"), 1, GL_TRUE, inv);
    }
    sun.normalise();
    Glext::GLUniform3f(V2Loc("SunDir"), sun.x, sun.y, sun.z);

    const float hl = st.active ? st.hostLight : 1.0f;
    Glext::GLUniform3f(V2Loc("Emission"), pbr->Emission[0] * hl, pbr->Emission[1] * hl, pbr->Emission[2] * hl);
    Glext::GLUniform2f(V2Loc("RoughMetal"), pbr->Roughness, pbr->Metallic);
    Glext::GLUniform1f(V2Loc("NormalScale"), pbr->NormalScale);
    Glext::GLUniform1i(V2Loc("NormalRG"), (pbr->Normal && pbr->Normal->hwTexRG) ? 1 : 0);
    Glext::GLUniform1i(V2Loc("AlbedoLinear"), (nod->Tex && nod->Tex->hwTexSrgb) ? 1 : 0);
    const float f = FarFade(nod);
    Glext::GLUniform4f(V2Loc("FarLod"), kFarEdge * f, kFarEdgeN0, kFarEdgeN1, kFarSpec * f);
    Glext::GLUniform1f(V2Loc("FarGain"), 1.0f + (kFarGain - 1.0f) * f);

    const ResBitmap *maps[3] = {pbr->Normal, pbr->Orm, pbr->Emissive};
    const char *has[3] = {"HasNormal", "HasOrm", "HasEmissive"};
    static const uint8_t kDefaultTexel[3][4] = {{128, 128, 255, 255}, {255, 255, 255, 255}, {0, 0, 0, 255}};
    for ( int i = 0; i < 3; ++i )
    {
        GLuint t = (maps[i] && maps[i]->hwTex) ? maps[i]->hwTex : 0;
        Glext::GLUniform1i(V2Loc(has[i]), t ? 1 : 0);
        pActiveTexture(GL_TEXTURE1 + i);
        if ( !t )
        {
            if ( !_v2DefaultTex[i] )
            {
                glGenTextures(1, &_v2DefaultTex[i]);
                glBindTexture(GL_TEXTURE_2D, _v2DefaultTex[i]);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
                glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, kDefaultTexel[i]);
            }
            t = _v2DefaultTex[i];
        }
        glBindTexture(GL_TEXTURE_2D, t);
    }
    pActiveTexture(GL_TEXTURE0);
}

// ---------------------------------------------------------------------------
// Textures of the HD models: DDS (BC1/BC3/BC5/BC7 with their mip chain) and plain pictures
// ---------------------------------------------------------------------------
ResBitmap *GFXEngine::LoadDdsTexture(const std::string &path, bool srgb)
{
    FILE *f = fopen(path.c_str(), "rb");
    if ( !f )
        return NULL;
    std::vector<uint8_t> buf;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if ( sz > 148 )
    {
        buf.resize(sz);
        if ( fread(buf.data(), 1, sz, f) != (size_t)sz )
            buf.clear();
    }
    fclose(f);
    return LoadDdsTextureMem(buf.data(), buf.size(), path, srgb);
}

ResBitmap *GFXEngine::LoadDdsTextureMem(const uint8_t *data, size_t size, const std::string &name, bool srgb)
{
    LoadGlProcs();
    auto rd32 = [data](size_t o) -> uint32_t
    { return data[o] | (data[o + 1] << 8) | (data[o + 2] << 16) | ((uint32_t)data[o + 3] << 24); };
    if ( !data || size < 128 || memcmp(data, "DDS ", 4) != 0 || rd32(4) != 124 || !pCompressedTexImage2D )
        return NULL;

    static TexCaps caps;
    static bool capsDone = false;
    if ( !capsDone )
    {
        capsDone = true;
        GLuint t = 0;
        glGenTextures(1, &t);
        glBindTexture(GL_TEXTURE_2D, t);
        caps.s3tc = ProbeCompressed(GL_COMPRESSED_RGB_S3TC_DXT1_EXT, 8) && ProbeCompressed(GL_COMPRESSED_RGBA_S3TC_DXT5_EXT, 16);
        caps.s3tcSrgb = caps.s3tc && ProbeCompressed(GL_COMPRESSED_SRGB_S3TC_DXT1_EXT, 8);
        caps.rgtc = ProbeCompressed(GL_COMPRESSED_RG_RGTC2, 16);
        caps.bptc = ProbeCompressed(GL_COMPRESSED_RGBA_BPTC_UNORM, 16);
        glDeleteTextures(1, &t);
        glBindTexture(GL_TEXTURE_2D, _lastStates.Tex);
        ypa_log_out("COOP RFMODELS: compressed textures: s3tc %d s3tc_srgb %d rgtc %d bptc %d\n", caps.s3tc,
                    caps.s3tcSrgb, caps.rgtc, caps.bptc);
    }

    const int h = rd32(4 + 8), w = rd32(4 + 12);
    int levels = std::max(1, (int)rd32(4 + 24));
    const uint32_t fourcc = rd32(4 + 80);
    size_t off = 4 + 124;
    enum { F_NONE, F_BC1, F_BC3, F_BC5, F_BC7 } kind = F_NONE;
    if ( fourcc == 0x30315844 ) // 'DX10'
    {
        if ( size < off + 20 )
            return NULL;
        switch ( rd32(off) )
        {
        case 71: case 72: kind = F_BC1; break;
        case 77: case 78: kind = F_BC3; break;
        case 83: kind = F_BC5; break;
        case 98: case 99: kind = F_BC7; break;
        default: break;
        }
        off += 20;
    }
    else if ( fourcc == 0x31545844 ) kind = F_BC1;
    else if ( fourcc == 0x35545844 ) kind = F_BC3;
    else if ( fourcc == 0x32495441 || fourcc == 0x55354342 ) kind = F_BC5;

    GLenum fmt = 0;
    int blockBytes = 16;
    switch ( kind )
    {
    case F_BC1:
        if ( !caps.s3tc || (srgb && !caps.s3tcSrgb) ) break;
        fmt = srgb ? GL_COMPRESSED_SRGB_S3TC_DXT1_EXT : GL_COMPRESSED_RGB_S3TC_DXT1_EXT;
        blockBytes = 8;
        break;
    case F_BC3:
        if ( !caps.s3tc || (srgb && !caps.s3tcSrgb) ) break;
        fmt = srgb ? GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT5_EXT : GL_COMPRESSED_RGBA_S3TC_DXT5_EXT;
        break;
    case F_BC5:
        if ( !caps.rgtc ) break;
        fmt = GL_COMPRESSED_RG_RGTC2;
        break;
    case F_BC7:
        if ( !caps.bptc ) break;
        fmt = srgb ? GL_COMPRESSED_SRGB_ALPHA_BPTC_UNORM : GL_COMPRESSED_RGBA_BPTC_UNORM;
        break;
    default:
        break;
    }
    if ( !fmt || w <= 0 || h <= 0 || w > 16384 || h > 16384 )
    {
        ypa_log_out("COOP RFMODELS: '%s' format not supported here (fourcc %08x)\n", name.c_str(), fourcc);
        return NULL;
    }
    size_t need = off;
    for ( int i = 0, lw = w, lh = h; i < levels; ++i, lw = std::max(1, lw / 2), lh = std::max(1, lh / 2) )
        need += (size_t)((lw + 3) / 4) * ((lh + 3) / 4) * blockBytes;
    if ( need > size )
    {
        ypa_log_out("COOP RFMODELS: '%s' truncated\n", name.c_str());
        return NULL;
    }

    ResBitmap *bm = new ResBitmap();
    bm->width = w;
    bm->height = h;
    bm->hwTexSrgb = srgb && kind != F_BC5;
    bm->hwTexRG = kind == F_BC5;
    glGenTextures(1, &bm->hwTex);
    glBindTexture(GL_TEXTURE_2D, bm->hwTex);
    const bool mips = levels > 1;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, mips ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, levels - 1);
    if ( mips && MaxAniso() > 1.0f )
        glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, MaxAniso());
    for ( int i = 0, lw = w, lh = h; i < levels; ++i, lw = std::max(1, lw / 2), lh = std::max(1, lh / 2) )
    {
        GLsizei n = ((lw + 3) / 4) * ((lh + 3) / 4) * blockBytes;
        pCompressedTexImage2D(GL_TEXTURE_2D, i, fmt, lw, lh, 0, n, data + off);
        off += n;
    }
    glBindTexture(GL_TEXTURE_2D, _lastStates.Tex);
    return bm;
}

ResBitmap *GFXEngine::LoadRawTexture(SDL_Surface *src, std::vector<SDL_Surface *> *customMips, bool srgb)
{
    if ( !src )
        return NULL;
    SDL_Surface *conv = SDL_ConvertSurfaceFormat(src, SDL_PIXELFORMAT_ABGR8888, 0); // bytes R,G,B,A
    if ( !conv )
        return NULL;
    ResBitmap *bm = new ResBitmap();
    bm->width = src->w;
    bm->height = src->h;
    bm->hwTexSrgb = srgb;
    glGenTextures(1, &bm->hwTex);
    glBindTexture(GL_TEXTURE_2D, bm->hwTex);
    const int nCustom = customMips ? (int)customMips->size() : 0;
    const bool mips = Glext::GLGenerateMipmap != NULL || nCustom > 0;
    const GLint ifmt = srgb ? GL_SRGB8_ALPHA8 : GL_RGBA8;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, mips ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    if ( mips && MaxAniso() > 1.0f )
        glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, MaxAniso());
    GLint unpackA = 4;
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &unpackA);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    SDL_LockSurface(conv);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, conv->pitch / 4);
    glTexImage2D(GL_TEXTURE_2D, 0, ifmt, conv->w, conv->h, 0, GL_RGBA, GL_UNSIGNED_BYTE, conv->pixels);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    SDL_UnlockSurface(conv);
    SDL_FreeSurface(conv);
    for ( int i = 0; i < nCustom; ++i )
    {
        SDL_Surface *lv = SDL_ConvertSurfaceFormat((*customMips)[i], SDL_PIXELFORMAT_ABGR8888, 0);
        if ( !lv )
            continue;
        SDL_LockSurface(lv);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, lv->pitch / 4);
        glTexImage2D(GL_TEXTURE_2D, i + 1, ifmt, lv->w, lv->h, 0, GL_RGBA, GL_UNSIGNED_BYTE, lv->pixels);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
        SDL_UnlockSurface(lv);
        SDL_FreeSurface(lv);
    }
    if ( Glext::GLGenerateMipmap )
    {
        if ( nCustom > 0 )
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, nCustom);
        Glext::GLGenerateMipmap(GL_TEXTURE_2D);
        if ( nCustom > 0 )
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
    }
    else if ( nCustom > 0 )
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, nCustom);
    glPixelStorei(GL_UNPACK_ALIGNMENT, unpackA);
    glBindTexture(GL_TEXTURE_2D, _lastStates.Tex);
    return bm;
}
}

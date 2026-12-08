// COOP (Remastered): port of UA Reforged's reforge_fx.cpp particle sprites (see hdsprites.h). The pack's fx.txt is
// built in (kKinds / kMap); its textures are in DATA/HDUI.pak as FX_rf_<name>.png.
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include <algorithm>
#include <map>
#include <string>
#include <vector>
#include <SDL2/SDL.h>
#include "hdsprites.h"
#include "system/gfx.h"
#include "system/tform.h"
#include "skeleton.h"
#include "particle.h"
#include "area.h"
#include "bitmap.h"
#include "yw.h"
#include "world/consts.h"

namespace HdSprites
{

namespace
{

struct Kind
{
    const char *name, *png;
    int frames;
    bool additive;
    float spin, ground, gain, size;
    int variants;
    float glow, gfrac;
};
// fx.txt of the pack (all 4x4 sheets of 16 frames)
const Kind kKinds[] = {
    // name           png                   fr  add    spin ground gain  size var glow gfrac
    {"fire",        "FX_rf_fire.png",        16, true,  0.6f, 0.0f, 0.80f, 1.15f, 1, 1.0f, 1.0f},
    {"smoke",       "FX_rf_smoke.png",       16, false, 0.35f, 0.0f, 0.85f, 1.0f, 1, 1.0f, 1.0f},
    {"debris",      "FX_rf_debris.png",      16, false, 7.0f, 0.0f, 1.0f, 1.5f, 4, 1.0f, 1.0f},
    {"flash",       "FX_rf_flash.png",       16, true,  0.0f, 0.35f, 0.9f, 0.7f, 1, 0.55f, 0.3f},
    {"energy_myko", "FX_rf_energy_myko.png", 16, true,  1.5f, 0.0f, 1.0f, 1.05f, 1, 1.0f, 1.0f},
    {"energy_sulg", "FX_rf_energy_sulg.png", 16, true,  1.5f, 0.0f, 1.0f, 1.05f, 1, 1.0f, 1.0f},
};
const int kNKinds = sizeof(kKinds) / sizeof(kKinds[0]);
struct MapE { const char *bmp; int kind; };
const MapE kMap[] = {
    {"SMILEY1.ANM", 0}, {"SMILEY2.ANM", 0}, {"SMILEY3.ANM", 0}, {"SMILEY4.ANM", 0}, {"SMILEY5.ANM", 0},
    {"SMILEY6.ANM", 0}, {"SMILEY7.ANM", 0}, {"1807960A.ANM", 0}, {"1807960B.ANM", 0}, {"22089701.ANM", 0},
    {"22089702.ANM", 0}, {"22089703.ANM", 0}, {"22089704.ANM", 0}, {"16109602.ANM", 0}, {"16109603.ANM", 0},
    {"SMILEY8.ANM", 1}, {"SMILEY9.ANM", 1}, {"09079601.ANM", 1}, {"09079602.ANM", 1}, {"09079603.ANM", 1},
    {"DREHPRT4.ANM", 2}, {"DREHPRT2.ANM", 2},
    {"FX1.ILBM", 3}, {"FX2.ILBM", 3},
    {"BLITZL1.ANM", 4}, {"BLITZL2.ANM", 4}, {"BLITZL3.ANM", 4}, {"BRGBLTZ.ANM", 4}, {"25089701.ANM", 4},
    {"NLASERFL.ANM", 4}, {"GIGANT7.ANM", 4}, {"GIGANT8.ANM", 4}, {"GIGANT9.ANM", 4}, {"GIGANTA.ANM", 4},
    {"121096AA.ANM", 5}, {"121096BB.ANM", 5}, {"121096CC.ANM", 5}, {"121096DD.ANM", 5}, {"23079601.ANM", 5},
    {"24079601.ANM", 5}, {"24079602.ANM", 5}, {"24079603.ANM", 5},
};

const int kGroundLevels = 8;

int gOn = -1;
NC_STACK_ypaworld *gYw = NULL;
std::map<std::string, int> gMapIdx;
struct Built { bool tried = false; ResBitmap tex; std::vector<GFX::TMesh *> meshes; };
Built gBuilt[kNKinds];
bool gGroundTried = false;
ResBitmap gGroundTex;
GFX::TMesh *gGround[kGroundLevels] = {};
std::map<NC_STACK_particle *, std::vector<int> > gStageKinds;

std::string Upper(std::string s)
{
    size_t z = s.find('\0');
    if ( z != std::string::npos )
        s.resize(z);
    while ( !s.empty() && isspace((unsigned char)s.back()) )
        s.pop_back();
    for (char &c : s)
        c = toupper((unsigned char)c);
    size_t sl = s.find_last_of("/\\:");
    if ( sl != std::string::npos )
        s = s.substr(sl + 1);
    return s;
}

inline uint32_t Hash(uint32_t x)
{
    x ^= x >> 16; x *= 0x7feb352d; x ^= x >> 15; x *= 0x846ca68b; x ^= x >> 16;
    return x;
}

// Additive sprites are premultiplied on black. With gfx.blending = 0 (the default) the lumtracy pass blends
// SRC_ALPHA / ONE_MINUS_SRC_ALPHA: luminance as alpha there; ONE / ONE takes them as they are
void AdditivePixels(SDL_Surface *s)
{
    const bool lumAlpha = !GFX::GFXEngine::can_destblend && GFX::GFXEngine::can_srcblend;
    if ( !lumAlpha )
        return;
    SDL_LockSurface(s);
    for (int y = 0; y < s->h; ++y)
    {
        uint8_t *p = (uint8_t *)s->pixels + y * s->pitch;
        for (int x = 0; x < s->w; ++x, p += 4)
        {
            int e[3], mx = 0;
            for (int c = 0; c < 3; ++c)
            {
                e[c] = (p[c] * p[3] + 127) / 255;
                mx = std::max(mx, e[c]);
            }
            if ( mx <= 2 )
                p[0] = p[1] = p[2] = p[3] = 0;
            else
            {
                for (int c = 0; c < 3; ++c)
                    p[c] = (uint8_t)std::min(255, (e[c] * 255 + mx / 2) / mx);
                p[3] = (uint8_t)mx;
            }
        }
    }
    SDL_UnlockSurface(s);
}

bool LoadTex(const char *png, bool additive, ResBitmap *out)
{
    SDL_Surface *img = GFX::Engine.HdImage(std::string("data:hdui/") + png);
    if ( !img )
        return false;
    SDL_Surface *c = SDL_ConvertSurfaceFormat(img, SDL_PIXELFORMAT_RGBA32, 0); // our own copy (HdImage caches)
    if ( !c )
        return false;
    if ( additive )
        AdditivePixels(c);
    out->width = c->w;
    out->height = c->h;
    out->hwTex = GFX::Engine.FxTexture(c); // keeps it (cached by surface)
    return out->hwTex != 0;
}

GFX::TMesh *MakeQuad(ResBitmap *tex, float u0, float v0, float u1, float v1, uint32_t flags, const GFX::TGLColor &clr)
{
    GFX::TMesh *m = new GFX::TMesh();
    m->Vertexes.resize(4);
    const float px[4] = {-0.5, -0.5, 0.5, 0.5};
    const float py[4] = {0.5, -0.5, -0.5, 0.5};
    const float pu[4] = {u0, u0, u1, u1};
    const float pv[4] = {v0, v1, v1, v0};
    for (int i = 0; i < 4; ++i)
    {
        m->Vertexes[i].Pos = vec3f(px[i], py[i], 0.0);
        m->Vertexes[i].TexCoord.tu = pu[i];
        m->Vertexes[i].TexCoord.tv = pv[i];
        m->Vertexes[i].TexCoordId = i;
        m->Vertexes[i].Color = clr;
    }
    m->Indixes.assign({0, 2, 1, 0, 3, 2});
    m->Mat.Tex = tex;
    m->Mat.Flags = flags;
    m->RecalcBoundBox();
    GFX::Engine.MeshMakeVBO(m);
    return m;
}

Built *GetKind(int id)
{
    if ( id < 0 || id >= kNKinds )
        return NULL;
    Built &b = gBuilt[id];
    const Kind &k = kKinds[id];
    if ( !b.tried )
    {
        b.tried = true;
        if ( LoadTex(k.png, k.additive, &b.tex) )
        {
            const uint32_t flags = GFX::RFLAGS_TEXTURED | GFX::RFLAGS_LUMTRACY | (k.additive ? 0 : GFX::RFLAGS_FX_ALPHA);
            const GFX::TGLColor clr = k.additive ? GFX::TGLColor(k.gain, k.gain, k.gain, 1.0) : GFX::TGLColor(1.0, 1.0, 1.0, k.gain);
            const float eps = 0.5 / 1024.0;
            for (int i = 0; i < k.frames; ++i)
            {
                const int cx = i % 4, cy = i / 4;
                b.meshes.push_back(MakeQuad(&b.tex, cx / 4.0f + eps, cy / 4.0f + eps, (cx + 1) / 4.0f - eps, (cy + 1) / 4.0f - eps, flags, clr));
            }
        }
    }
    return b.meshes.empty() ? NULL : &b;
}

GFX::TMesh *GroundMesh(int level)
{
    if ( !gGroundTried )
    {
        gGroundTried = true;
        if ( LoadTex("FX_rf_ground.png", true, &gGroundTex) )
            for (int i = 0; i < kGroundLevels; ++i)
            {
                const float b = (float)(i + 1) / kGroundLevels;
                gGround[i] = MakeQuad(&gGroundTex, 0.0, 0.0, 1.0, 1.0, GFX::RFLAGS_TEXTURED | GFX::RFLAGS_LUMTRACY, GFX::TGLColor(b, b, b, 1.0));
            }
    }
    return gGround[std::max(0, std::min(level, kGroundLevels - 1))];
}

const std::vector<int> &StageKinds(NC_STACK_particle *gen)
{
    std::vector<int> &v = gStageKinds[gen];
    if ( v.size() != gen->_lifeStagesAdes.size() )
    {
        v.assign(gen->_lifeStagesAdes.size(), -1);
        for (size_t i = 0; i < v.size(); ++i)
        {
            NC_STACK_area *a = dynamic_cast<NC_STACK_area *>(gen->_lifeStagesAdes[i]);
            if ( !a )
                continue;
            NC_STACK_bitmap *b = a->_texImg ? a->_texImg : a->_tracyImg;
            if ( !b )
                continue;
            auto it = gMapIdx.find(Upper(b->getRsrc_name()));
            if ( it != gMapIdx.end() )
                v[i] = it->second;
        }
    }
    return v;
}

void Queue(GFX::TMesh *mesh, const mat4x4 &tf, float dist, area_arg_65 *rndr, float psize)
{
    GFX::TRenderNode &rend = GFX::Engine.AllocRenderNode();
    rend = GFX::TRenderNode(GFX::TRenderNode::TYPE_PARTICLE);
    rend.Distance = dist;
    rend.Flags = mesh->Mat.Flags | rndr->flags;
    rend.Tex = mesh->Mat.Tex;
    rend.Mesh = mesh;
    rend.TForm = tf;
    rend.TimeStamp = rndr->timeStamp;
    rend.FrameTime = rndr->frameTime;
    rend.FogStart = rndr->fadeStart;
    rend.FogLength = rndr->fadeLength;
    rend.ParticleSize = psize;
    GFX::Engine.QueueRenderMesh(&rend);
}

} // namespace

bool On()
{
    if ( gOn < 0 )
    {
        const char *e = getenv("UA_FXSPRITES");
        gOn = (e && e[0] == '0') ? 0 : 1;
        for (const MapE &m : kMap)
            gMapIdx[m.bmp] = m.kind;
    }
    return gOn == 1 && GFX::Engine.Reforged(); // 08-12: style Reforged only (its pack)
}

void SetWorld(NC_STACK_ypaworld *yw)
{
    gYw = yw;
}

bool RenderParticle(NC_STACK_particle *gen, size_t stage, int32_t age, uint32_t seed,
                    const vec3d &worldPos, float scale, area_arg_65 *rndr)
{
    if ( !On() || !gen )
        return false;
    const std::vector<int> &sk = StageKinds(gen);
    if ( stage >= sk.size() || sk[stage] < 0 )
        return false;
    Built *b = GetKind(sk[stage]);
    if ( !b )
        return false;
    const Kind &k = kKinds[sk[stage]];

    TF::TForm3D *view = rndr->ViewTForm;
    vec3d pos = view->CalcSclRot.Transform(worldPos - view->CalcPos);

    const uint32_t h = Hash(seed);
    const float t = gen->_lifeTime > 0 ? (float)age / (float)gen->_lifeTime : 0.0f;
    const int nv = std::max(1, std::min(k.variants, (int)b->meshes.size()));
    const int per = (int)b->meshes.size() / nv;
    int fr = (int)(t * per);
    fr = std::max(0, std::min(fr, per - 1)) + (int)((h >> 17) % nv) * per;
    GFX::TMesh *mesh = b->meshes[fr];

    const float a0 = (h & 0xffff) / 65535.0f * 6.2831853f;
    const float dir = (h & 0x10000) ? 1.0f : -1.0f;
    const float ang = a0 + dir * k.spin * age * 0.001f;
    const float s = std::min((float)(scale * k.size), (float)pos.length()); // never past its distance to the camera
    const float c = cosf(ang) * s, sn = sinf(ang) * s;
    Queue(mesh, mat4x4(c, -sn, 0.0, pos.x, sn, c, 0.0, pos.y, 0.0, 0.0, 1.0, pos.z, 0.0, 0.0, 0.0, 1.0), pos.length(), rndr, s);

    // light pool on the ground under a share (gfrac) of the flashes, brightest at birth
    const bool lit = k.gfrac >= 1.0f || ((h >> 8) & 0xff) < (uint32_t)(k.gfrac * 256.0f);
    if ( k.ground > 0.0f && gYw && lit )
    {
        const float gb = k.glow * powf(std::max(0.0f, 1.0f - t), 1.5f);
        GFX::TMesh *g = GroundMesh((int)(gb * kGroundLevels + 0.5f) - 1);
        if ( g && t < 0.85f && gb > 0.5f / kGroundLevels )
        {
            Common::Point cid = World::PositionToSectorID(worldPos);
            if ( cid.x >= 0 && cid.y >= 0 && cid.x < gYw->_mapSize.x && cid.y < gYw->_mapSize.y )
            {
                const float gy = gYw->_cells(cid.x, cid.y).height;
                const float above = gy - worldPos.y; // y is down: > 0 = above the ground
                if ( above > -50.0f && above < 900.0f )
                {
                    const float R = scale * k.ground * (1.0f - 0.6f * t);
                    vec3d gp = view->CalcSclRot.Transform(vec3d(worldPos.x, gy - 3.0, worldPos.z) - view->CalcPos);
                    vec3d ex = view->CalcSclRot.Transform(vec3d(R, 0.0, 0.0));
                    vec3d ez = view->CalcSclRot.Transform(vec3d(0.0, 0.0, R));
                    vec3d ey = view->CalcSclRot.Transform(vec3d(0.0, 1.0, 0.0));
                    Queue(g, mat4x4(ex.x, ez.x, ey.x, gp.x, ex.y, ez.y, ey.y, gp.y, ex.z, ez.z, ey.z, gp.z, 0.0, 0.0, 0.0, 1.0),
                          gp.length(), rndr, 0.0f);
                }
            }
        }
    }
    return true;
}

}

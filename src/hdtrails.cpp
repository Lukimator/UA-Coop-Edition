#include <stdio.h>
// COOP (Remastered): trails. Port of UA Reforged's reforge_trails.cpp (Amelia Aura, GPLv2): same pools, tuning and
// texture atlases; drawn by our own quad pass (GFXEngine::DrawHdFx) instead of Reforged's render nodes and GLOW.
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include <algorithm>
#include <string>
#include <vector>
#include "hdtrails.h"
#include "log.h"
#include "system/gfx.h"
#include "system/tform.h"
#include "ypabact.h"
#include "ypamissile.h"
#include "particle.h"
#include "area.h"
#include "bitmap.h"
#include "yw.h"
#include "yparobo.h"
#include "world/consts.h"

namespace HdTrails
{

namespace
{

enum Style { ST_NONE = 0, ST_MISSILE, ST_MISSILE_LITE, ST_SHELL, ST_ENERGY,
             ST_MISSILE_SMALL, ST_MISSILE_TINY }; // COOP (09-12): the small rockets (Firefly; Weasel, even less):
                                                  // the full smoke did not fit them
const int kFade = 4;
const int kSmokeFrames = 16;

const int kCapFlash = 96;
const int kCapTracer = 192;
const int kCapHead = 96;
const int kCapPuff = 1600;
const int kCapPuffL2 = 640;

struct Tune
{
    float mgLen, mgBurst, shellLen, wakeLen;
    float puffSpacing, puffLife, puffS0, puffS1, puffRise, muzzlePuffs;
    int capPuff;
};
const Tune kTune[4] = {
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    {180, 2, 100, 130, 0, 0, 0, 0, 0, 0, 0},
    {220, 2, 130, 170, 13, 1800, 14, 58, 8, 3, kCapPuffL2},
    {300, 3, 170, 230, 9, 4000, 16, 110, 18, 6, kCapPuff},
};

// Reforged pack trails.txt: weapon id (DATA/SCRIPTS) -> style. -1 = by missile type
// COOP (09-12): 33 (Hetzel) and 34 (Bronsteijn) without effects: their shot is drawn as beams at its sides and the
// energy wake (and launch flash) at the projectile itself, in the middle, read as a tracer between them
struct WStyle { int id; int st; };
const WStyle kWeapons[] = {
    {1, ST_MISSILE_TINY}, {2, ST_SHELL}, {3, ST_SHELL}, {4, ST_MISSILE_LITE}, {5, ST_NONE}, {6, ST_MISSILE},
    {7, ST_MISSILE}, {8, ST_MISSILE}, {10, ST_MISSILE_SMALL}, {12, ST_MISSILE_LITE}, {13, ST_SHELL}, {14, ST_MISSILE},
    {15, ST_MISSILE_LITE}, {16, ST_MISSILE_LITE}, {17, ST_NONE}, {18, ST_NONE}, {19, ST_MISSILE}, {20, ST_ENERGY},
    {22, ST_ENERGY}, {23, ST_ENERGY}, {24, ST_MISSILE_LITE}, {25, ST_NONE}, {26, ST_SHELL}, {27, ST_ENERGY},
    {28, ST_MISSILE_LITE}, {31, ST_MISSILE}, {32, ST_SHELL}, {33, ST_NONE}, {34, ST_NONE}, /* COOP (09-12): Hetzel, Bronsteijn */ {36, ST_MISSILE_LITE},
    {37, ST_SHELL}, {38, ST_NONE}, {49, ST_NONE}, {63, ST_ENERGY}, {64, ST_ENERGY}, {65, ST_ENERGY}, {66, ST_ENERGY},
    {68, ST_ENERGY}, {69, ST_ENERGY}, {70, ST_NONE}, {71, ST_ENERGY}, {72, ST_ENERGY}, {73, ST_NONE}, {80, ST_ENERGY},
    {81, ST_SHELL}, {82, ST_ENERGY}, {83, ST_ENERGY}, {84, ST_MISSILE}, {90, ST_MISSILE}, {91, ST_MISSILE},
    {92, ST_MISSILE}, {93, ST_MISSILE}, {94, ST_MISSILE}, {95, ST_ENERGY}, {96, ST_MISSILE}, {97, ST_ENERGY},
    {100, ST_SHELL}, {101, ST_SHELL}, {102, ST_SHELL}, {103, ST_SHELL}, {104, ST_SHELL}, {105, ST_SHELL},
    {106, ST_SHELL}, {107, ST_SHELL}, {108, ST_SHELL}, {111, ST_SHELL}, {112, ST_NONE}, {115, ST_ENERGY},
    {116, ST_SHELL}, {117, ST_ENERGY}, {120, ST_MISSILE}, {121, ST_MISSILE}, {122, ST_ENERGY}, {123, ST_SHELL},
};
// 1998 trail sprites our smoke replaces from level 2 (FIRESTORM's orange beads)
const char *kHide[] = {"070397AA.ANM", "070397AB.ANM", "070397AC.ANM"};

struct Flash { vec3d pos, dir; float size, age, life; int pal; uint32_t seed; bool live; };
struct Tracer { vec3d a, b; float len, width, speed, age, delay; int pal; bool live; };
struct Head { const void *key; vec3d pos, dir; float carry; int seen, style, pal, tint; uint32_t seed; };
struct Puff { vec3d pos, vel; float age, life, s0, s1, gain; int tint; uint32_t seed; bool live; };

int gLevel = -1;
int gStyle[256];
uint32_t gHideEpoch = 1;
std::vector<Flash> gFlash;
std::vector<Tracer> gTracer;
std::vector<Head> gHead;
std::vector<Puff> gPuff;
size_t gFlashN = 0, gTracerN = 0, gPuffN = 0;
int gFrame = 1;
int gLastTs = -1;
uint32_t gRng = 0x9e3779b9;

inline uint32_t Hash(uint32_t x)
{
    x ^= x >> 16; x *= 0x7feb352d; x ^= x >> 15; x *= 0x846ca68b; x ^= x >> 16;
    return x;
}
inline float Rnd() // NOT the game's generator
{
    gRng ^= gRng << 13; gRng ^= gRng >> 17; gRng ^= gRng << 5;
    return (gRng & 0xffffff) / 16777216.0f;
}

int PalForOwner(int owner)
{
    switch (owner)
    {
    case 2: return 4;          // Sulgogar
    case 3: return 3;          // Mykonian
    case 4: return 2;          // Taerkasten
    case 5: case 6: return 1;  // Black Sect, Ghorkov
    default: return 0;         // Resistance (and neutral)
    }
}
int TintForOwner(int owner)
{
    return (owner == 5 || owner == 6) ? 1 : (owner == 4 ? 2 : 0);
}

void InitOnce()
{
    if ( gLevel >= 0 )
        return;
    gLevel = 3; // = UA Reforged High
    if ( const char *e = getenv("UA_TRAILS") )
        gLevel = std::max(0, std::min(3, atoi(e)));
    for (int &s : gStyle)
        s = -1;
    for (const WStyle &w : kWeapons)
        gStyle[w.id] = w.st;
    gFlash.assign(kCapFlash, Flash());
    gTracer.assign(kCapTracer, Tracer());
    gHead.assign(kCapHead, Head());
    gPuff.assign(kCapPuff, Puff());
}

void ClearPools()
{
    if ( ++gHideEpoch == 0 )
        gHideEpoch = 1;
    for (Flash &f : gFlash) f.live = false;
    for (Tracer &t : gTracer) t.live = false;
    for (Head &h : gHead) h.key = NULL;
    for (Puff &p : gPuff) p.live = false;
}

int StyleFor(NC_STACK_ypamissile *m)
{
    int id = m->_vehicleID;
    if ( gStyle[id] >= 0 )
        return gStyle[id];
    switch (m->GetMissileType())
    {
    case NC_STACK_ypamissile::MISL_BOMB: return ST_NONE;
    case NC_STACK_ypamissile::MISL_GRENADE: return ST_SHELL;
    default: return ST_MISSILE;
    }
}

void AddFlash(const vec3d &pos, const vec3d &dir, float size, float life, int pal)
{
    Flash &f = gFlash[gFlashN++ % gFlash.size()];
    f.pos = pos; f.dir = dir; f.size = size; f.age = 0; f.life = life; f.pal = pal; f.seed = Hash(gRng += 0x6d2b79f5);
    f.live = true;
}

void AddTracer(const vec3d &a, const vec3d &b, float len, float width, float speed, float delay, int pal)
{
    Tracer &t = gTracer[gTracerN++ % gTracer.size()];
    t.a = a; t.b = b; t.len = len; t.width = width; t.speed = speed; t.age = 0; t.delay = delay; t.pal = pal;
    t.live = true;
}

void AddPuff(const vec3d &pos, const vec3d &vel, float life, float s0, float s1, float gain, int tint)
{
    const Tune &tu = kTune[gLevel];
    if ( tu.capPuff <= 0 )
        return;
    Puff &p = gPuff[gPuffN++ % tu.capPuff];
    p.pos = pos; p.vel = vel; p.age = 0; p.life = life; p.s0 = s0; p.s1 = s1; p.gain = gain; p.tint = tint;
    p.seed = Hash(gRng += 0x632be5ab); p.live = true;
}

Head *FindHead(const void *key, bool create)
{
    Head *freeSlot = NULL, *oldest = NULL;
    for (Head &h : gHead)
    {
        if ( h.key == key )
            return &h;
        if ( !h.key && !freeSlot )
            freeSlot = &h;
        if ( !oldest || h.seen < oldest->seen )
            oldest = &h;
    }
    if ( !create )
        return NULL;
    Head *h = freeSlot ? freeSlot : oldest;
    *h = Head();
    h->key = key;
    return h;
}

// ---- the atlases (same layout as Reforged's tr_hot.png 1024x1024, tr_smoke.png 512x512) ----
struct Rect { float u0, v0, u1, v1; };
Rect Px(float x0, float y0, float x1, float y1, float w, float h)
{
    const float e = 0.5f;
    return Rect{(x0 + e) / w, (y0 + e) / h, (x1 - e) / w, (y1 - e) / h};
}
Rect StarR(int pal, int v)  { return Px(v * 128, pal * 128, (v + 1) * 128, (pal + 1) * 128, 1024, 1024); }
Rect ConeR(int pal, int v)  { return Px(512 + v * 256, pal * 128, 512 + (v + 1) * 256, (pal + 1) * 128, 1024, 1024); }
Rect StreakR(int pal)       { return Px(0, 640 + pal * 32, 512, 640 + (pal + 1) * 32, 1024, 1024); }
Rect GlowR(int pal)         { return Px(512 + pal * 64, 640, 512 + (pal + 1) * 64, 704, 1024, 1024); }
Rect SmokeR(int i)          { return Px((i % 4) * 128, (i / 4) * 128, (i % 4 + 1) * 128, (i / 4 + 1) * 128, 512, 512); }

const float kTint[3][4] = {{0.50f, 0.49f, 0.47f, 0.75f}, {0.27f, 0.26f, 0.25f, 0.82f}, {0.46f, 0.48f, 0.51f, 0.75f}};

TF::TForm3D *gView = NULL;

bool InView(const vec3d &p)
{
    return p.z > GFX::Engine.GetProjectionNear() && p.z < GFX::Engine.GetProjectionFar();
}

// a quad: centre m, half axes X (u) and Y (v), in camera space
void Emit(const vec3d &m, const vec3d &X, const vec3d &Y, const Rect &r, int tex, float cr, float cg, float cb, float ca, float z)
{
    GFX::GFXEngine::HdTrailQuad q;
    // (px,py) of Reforged's mesh: (-.5,.5)->(u0,v0) (-.5,-.5)->(u0,v1) (.5,-.5)->(u1,v1) (.5,.5)->(u1,v0)
    const float px[4] = {-0.5f, 0.5f, 0.5f, -0.5f};
    const float py[4] = {-0.5f, -0.5f, 0.5f, 0.5f};
    for (int i = 0; i < 4; i++)
    {
        vec3d c = m + X * px[i] + Y * py[i];
        q.p[i] = vec3f(c.x, c.y, c.z);
        q.u[i] = px[i] < 0 ? r.u0 : r.u1;
        q.v[i] = py[i] > 0 ? r.v0 : r.v1;
    }
    q.tex = tex;
    q.r = cr; q.g = cg; q.b = cb; q.a = ca;
    q.z = z;
    GFX::Engine.HdTrailAdd(q);
}

float FadeK(int fi) { return (float)(fi + 1) / kFade; }
int FadeIdx(float k) { return std::max(0, std::min(kFade - 1, (int)(k * kFade + 0.5f) - 1)); }

void Billboard(const Rect &r, int tex, const float *clr, const vec3d &world, float size, float ang)
{
    vec3d p = gView->CalcSclRot.Transform(world - gView->CalcPos);
    if ( !InView(p) )
        return;
    const float d = p.length();
    const float s = std::min(size, d);
    const float c = cosf(ang) * s, sn = sinf(ang) * s;
    Emit(p, vec3d(c, sn, 0.0), vec3d(-sn, c, 0.0), r, tex, clr[0], clr[1], clr[2], clr[3], d);
}

void Ribbon(const Rect &r, const float *clr, const vec3d &a, const vec3d &b, float width)
{
    vec3d pa = gView->CalcSclRot.Transform(a - gView->CalcPos);
    vec3d pb = gView->CalcSclRot.Transform(b - gView->CalcPos);
    if ( !InView(pa) && !InView(pb) )
        return;
    vec3d ax = pb - pa;
    vec3d mid = (pa + pb) * 0.5;
    vec3d w = mid * ax;
    float wl = w.length();
    if ( wl < 1e-4 )
        return;
    const float d = mid.length();
    width = std::max(width, d * 0.0045f);
    w *= width / wl;
    Emit(mid, ax, w, r, 0, clr[0], clr[1], clr[2], clr[3], d);
}

void HotClr(float *c, int fi) { c[0] = c[1] = c[2] = 1.0f; c[3] = FadeK(fi); }

} // namespace

int Level()
{
    InitOnce();
    return GFX::Engine.Reforged() ? gLevel : 0; // 08-12: style Reforged only (its pack)
}

bool HideParticle(NC_STACK_particle *gen)
{
    if ( Level() < 2 || !gen )
        return false;
    if ( gen->_trailsHideEpoch != gHideEpoch || gen->_trailsHideStages != gen->_lifeStagesAdes.size() )
    {
        gen->_trailsHideEpoch = gHideEpoch;
        gen->_trailsHideStages = gen->_lifeStagesAdes.size();
        gen->_trailsHide = false;
        for (NC_STACK_ade *ade : gen->_lifeStagesAdes)
        {
            NC_STACK_area *a = dynamic_cast<NC_STACK_area *>(ade);
            NC_STACK_bitmap *b = a ? (a->_texImg ? a->_texImg : a->_tracyImg) : NULL;
            if ( !b )
                continue;
            std::string s = b->getRsrc_name();
            size_t z = s.find('\0');
            if ( z != std::string::npos )
                s.resize(z);
            while ( !s.empty() && isspace((unsigned char)s.back()) )
                s.pop_back();
            size_t sl = s.find_last_of("/\\:");
            if ( sl != std::string::npos )
                s = s.substr(sl + 1);
            for (char &c : s)
                c = toupper((unsigned char)c);
            for (const char *h : kHide)
                if ( s == h )
                    gen->_trailsHide = true;
        }
    }
    return gen->_trailsHide;
}

void Launch(NC_STACK_ypamissile *m, NC_STACK_ypabact *launcher, const vec3d &pos)
{
    if ( !Level() || !m )
        return;
    const int st = StyleFor(m);
    const int pal = PalForOwner(launcher ? launcher->_owner : m->_owner);
    vec3d dir = m->_fly_dir;
    const float dl = dir.length();
    dir = dl > 1e-4 ? dir / dl : vec3d(0.0, 0.0, 1.0);
    Head *h = FindHead(m, true);
    h->pos = pos; h->dir = dir; h->carry = 0; h->seen = gFrame; h->style = st;
    h->pal = pal; h->tint = TintForOwner(m->_owner); h->seed = Hash((uint32_t)(size_t)m ^ gRng);
    if ( st == ST_NONE )
        return;
    const Tune &tu = kTune[gLevel];
    switch (st)
    {
    case ST_SHELL:
        AddFlash(pos, dir, 85.0, 90.0, pal);
        for (int i = 0; i < (int)tu.muzzlePuffs; ++i)
            AddPuff(pos + dir * (10.0 + 18.0 * i), dir * (60.0 + 40.0 * Rnd()) + vec3d(0.0, -6.0 - tu.puffRise, 0.0),
                    tu.puffLife * 0.8f, 20.0, tu.puffS1 * 0.8f, 1.0, h->tint);
        break;
    case ST_ENERGY:
        AddFlash(pos, dir, 50.0, 70.0, pal);
        break;
    case ST_MISSILE_SMALL:
    case ST_MISSILE_TINY:
        AddFlash(pos, dir, 40.0, 60.0, pal);
        if ( gLevel >= 2 )
            AddPuff(pos - dir * 6.0, dir * -30.0, tu.puffLife * 0.5f, 12.0, tu.puffS1 * 0.4f, 1.0, h->tint);
        break;
    default:
        AddFlash(pos, dir, 60.0, 80.0, pal);
        if ( gLevel >= 2 )
            AddPuff(pos - dir * 6.0, dir * -30.0, tu.puffLife * 0.7f, 20.0, tu.puffS1 * 0.7f, 1.0, h->tint);
        break;
    }
}

void MissileMoved(NC_STACK_ypamissile *m)
{
    if ( !Level() || !m )
        return;
    Head *h = FindHead(m, false);
    if ( m->_status != BACT_STATUS_NORMAL )
    {
        if ( h )
            h->key = NULL;
        return;
    }
    const vec3d cur = m->_position;
    if ( !h ) // a missile we did not see launched (another player's, by network)
    {
        h = FindHead(m, true);
        h->style = StyleFor(m); h->pal = PalForOwner(m->_owner); h->tint = TintForOwner(m->_owner);
        h->pos = m->_old_pos; h->dir = vec3d(0.0, 0.0, 1.0); h->carry = 0;
        h->seed = Hash((uint32_t)(size_t)m ^ gRng);
    }
    vec3d seg = cur - h->pos;
    float sl = seg.length();
    if ( sl > 600.0 )
    {
        h->pos = cur; h->carry = 0; sl = 0;
    }
    if ( sl > 1e-3 )
        h->dir = seg / sl;
    h->seen = gFrame;
    const Tune &tu = kTune[gLevel];
    if ( gLevel >= 2 && (h->style == ST_MISSILE || h->style == ST_MISSILE_LITE || h->style == ST_MISSILE_SMALL || h->style == ST_MISSILE_TINY) && sl > 1e-3 )
    {
        const float sp = tu.puffSpacing * (h->style == ST_MISSILE_LITE ? 2.0f : h->style == ST_MISSILE_SMALL ? 3.0f : h->style == ST_MISSILE_TINY ? 5.0f : 1.0f);
        const float sc = h->style == ST_MISSILE_LITE ? 0.8f : h->style == ST_MISSILE_SMALL ? 0.5f : h->style == ST_MISSILE_TINY ? 0.35f : 1.0f;
        float at = sp - h->carry;
        while ( at <= sl )
        {
            vec3d p = h->pos + h->dir * at - h->dir * 5.0;
            vec3d vel(18.0 * (Rnd() - 0.5), -tu.puffRise * (0.6 + 0.8 * Rnd()), 18.0 * (Rnd() - 0.5));
            AddPuff(p, vel, tu.puffLife * (0.8f + 0.4f * Rnd()), tu.puffS0 * sc, tu.puffS1 * sc * (0.8f + 0.4f * Rnd()), 1.0,
                    h->tint);
            at += sp;
        }
        h->carry = sl - (at - sp);
    }
    h->pos = cur;
}

// the tracers of the unit I see from are thinner: their near end, just ahead of the camera, was a soft blot
// (UA_MGOWNWIDTH=<width> to try others; the others' are 6.5)
float OwnWidth()
{
    static float w = -1.0f;
    if ( w < 0.0f )
        w = SDL_getenv("UA_MGOWNWIDTH") ? (float)atof(SDL_getenv("UA_MGOWNWIDTH")) : 2.5f;
    return w;
}

void MgunShot(NC_STACK_ypabact *s, const vec3d &to, bool own)
{
    if ( !Level() || !s )
        return;
    vec3d muz = s->_position + s->_rotation.Transpose().Transform(s->_fire_pos);
    vec3d d = to - muz;
    float dl = d.length();
    if ( dl < 1.0 )
        return;
    d /= dl;
    const Tune &tu = kTune[gLevel];
    const int pal = PalForOwner(s->_owner);
    // COOP (09-12): the unit I see from: the muzzle is at the camera and its flash flashed the screen (Jaguar,
    // Tiger, Weasel...): no flash; the tracers start a little ahead (UA_MGOWNSTART=<distance> to try others)
    if ( own )
    {
        static float start = -1.0f;
        if ( start < 0.0f )
            start = SDL_getenv("UA_MGOWNSTART") ? (float)atof(SDL_getenv("UA_MGOWNSTART")) : 0.0f;
        if ( dl < start + 40.0f )
            return;
        muz += d * start;
        dl -= start;
        // UA_MGOWNFLASH=1 brings back the muzzle flash of my own unit, to compare
        static int flash = -1;
        if ( flash < 0 )
            flash = (SDL_getenv("UA_MGOWNFLASH") && atoi(SDL_getenv("UA_MGOWNFLASH"))) ? 1 : 0;
        if ( flash )
            AddFlash(muz - d * start, d, 40.0, 60.0, pal);
    }
    else
        AddFlash(muz, d, 40.0, 60.0, pal);
    const int n = (int)tu.mgBurst;
    for (int i = 0; i < n; ++i)
    {
        vec3d j(Rnd() - 0.5, Rnd() - 0.5, Rnd() - 0.5);
        AddTracer(muz, to + j * (dl * 0.025), tu.mgLen, own ? OwnWidth() : 6.5f, 2600.0, i * 75.0, pal);
    }
}

void Collect(int now, TF::TForm3D *view)
{
    if ( !view )
        return;
    if ( !Level() )
    {
        if ( gLevel >= 0 && gLastTs >= 0 )
        {
            ClearPools();
            gLastTs = -1;
        }
        return;
    }
    int32_t dtime = gLastTs < 0 ? 0 : now - gLastTs;
    if ( now < gLastTs ) // a new level (game time restarted)
    {
        ClearPools();
        dtime = 0;
    }
    gLastTs = now;
    gView = view;
    const float dt = (float)std::max(0, std::min(dtime, 250));
    const float fs = dt * 0.001f;
    const Tune &tu = kTune[gLevel];
    float clr[4];

    for (Flash &f : gFlash)
    {
        if ( !f.live )
            continue;
        f.age += dt;
        if ( f.age >= f.life )
        {
            f.live = false;
            continue;
        }
        const float t = f.age / f.life;
        const int fi = FadeIdx(1.0f - t * 0.75f);
        HotClr(clr, fi);
        const float sz = f.size * (0.75f + 0.5f * t) * (0.85f + 0.3f * ((f.seed >> 4 & 255) / 255.0f));
        Billboard(StarR(f.pal, f.seed & 3), 0, clr, f.pos, sz, (f.seed >> 12 & 1023) / 1023.0f * 6.283f);
        Ribbon(ConeR(f.pal, (f.seed >> 3) & 1), clr, f.pos - f.dir * (sz * 0.18f), f.pos + f.dir * (sz * 2.0f), sz * 0.9f);
    }

    for (Tracer &t : gTracer)
    {
        if ( !t.live )
            continue;
        t.age += dt;
        const float run = (t.age - t.delay) * 0.001f * t.speed;
        if ( run <= 0 )
            continue;
        vec3d ab = t.b - t.a;
        const float L = ab.length();
        if ( run - t.len >= L || L < 1.0 )
        {
            t.live = false;
            continue;
        }
        ab /= L;
        const float head = std::min(run, L), tail = std::max(0.0f, run - t.len);
        if ( head - tail < 1.0 )
            continue;
        HotClr(clr, kFade - 1);
        Ribbon(StreakR(t.pal), clr, t.a + ab * tail, t.a + ab * head, t.width);
    }

    for (Head &h : gHead)
    {
        if ( !h.key )
            continue;
        if ( h.seen < gFrame - 30 )
        {
            h.key = NULL;
            continue;
        }
        if ( h.seen < gFrame - 1 || h.style == ST_NONE )
            continue;
        const uint32_t fl = Hash(h.seed + gFrame);
        switch (h.style)
        {
        case ST_SHELL:
            HotClr(clr, kFade - 2);
            Ribbon(StreakR(h.pal), clr, h.pos - h.dir * tu.shellLen, h.pos, 6.0);
            break;
        case ST_ENERGY:
            HotClr(clr, kFade - 1);
            Ribbon(StreakR(h.pal), clr, h.pos - h.dir * tu.wakeLen, h.pos, 7.0);
            break;
        case ST_MISSILE_SMALL:
        case ST_MISSILE_TINY:
            HotClr(clr, kFade - 1 - (int)(fl & 1));
            Billboard(GlowR(h.pal), 0, clr, h.pos - h.dir * 4.0, 26.0f + 8.0f * ((fl >> 8 & 255) / 255.0f),
                      (fl >> 16 & 1023) / 1023.0f * 6.283f);
            HotClr(clr, kFade - 2);
            Ribbon(ConeR(h.pal, fl >> 3 & 1), clr, h.pos - h.dir * 3.0, h.pos - h.dir * 35.0, 10.0);
            break;
        default:
            HotClr(clr, kFade - 1 - (int)(fl & 1));
            Billboard(GlowR(h.pal), 0, clr, h.pos - h.dir * 6.0, 44.0f + 14.0f * ((fl >> 8 & 255) / 255.0f),
                      (fl >> 16 & 1023) / 1023.0f * 6.283f);
            HotClr(clr, kFade - 2);
            Ribbon(ConeR(h.pal, fl >> 3 & 1), clr, h.pos - h.dir * 4.0, h.pos - h.dir * 60.0, 18.0);
            break;
        }
    }

    for (int i = 0; i < tu.capPuff; ++i)
    {
        Puff &p = gPuff[i];
        if ( !p.live )
            continue;
        p.age += dt;
        if ( p.age >= p.life )
        {
            p.live = false;
            continue;
        }
        const float t = p.age / p.life;
        p.pos += p.vel * fs;
        p.vel *= std::max(0.0f, 1.0f - 1.6f * fs);
        p.vel.y -= tu.puffRise * 0.15f * fs;
        const float grow = 1.0f - (1.0f - t) * (1.0f - t);
        const float sz = p.s0 + (p.s1 - p.s0) * grow;
        const int fr = std::min(kSmokeFrames - 1, (int)(t * kSmokeFrames));
        Billboard(SmokeR(fr), 1, kTint[p.tint], p.pos, sz, (p.seed & 1023) / 1023.0f * 6.283f + ((p.seed & 1024) ? 0.3f : -0.3f) * t);
    }
    ++gFrame;
}


// ---------------------------------------------------------------------------------------------------------------
// UA_TRAILS_STAGE=1 (tests only): Reforged's scripted firing range (reforge_trails.cpp StageFrame), but next to the
// player's host station on any level (Reforged's level 97 is not public). Five lanes (Resistance, Ghorkov, Taerkasten,
// Mykonian, Sulgogar), one launcher each, firing at fixed ground points; the camera (UA_PERF_CAMPATH hook) frames it.
//    1.5 - 4.5 s MG bursts | 5 s cannon | 9 s missile | 13 s rockets | 17 - 24 s everything | 26 - 33 s close-up salvo
namespace
{
const int kOwner[5] = {1, 6, 4, 3, 2};
const int kMgun[5] = {49, 49, 49, 49, 112};
const int kShell[5] = {2, 26, 32, 66, 71};
const int kMissile[5] = {4, 24, 36, 69, 72};
const int kRocket[5] = {6, 31, 34, 64, 71};
const int kMix[5] = {7, 22, 33, 65, 72};
const int kStageEnd = 34000;
int gStage = -1;
int32_t gT0 = -1, gLastT = -1;
NC_STACK_ypabact *gLane[5] = {};
bool gCam = false;
vec3d gEye, gTgt, gBase;
bool gDone = false;

vec3d LanePos(int i) { vec3d p = gBase; p.x += (i - 2) * 220.0; p.y -= 30.0; p.z += 300.0; return p; }
NC_STACK_ypaworld *gYw = NULL;
vec3d LaneTgt(int i, int k)
{
    vec3d p = gBase; p.x += (i - 2) * 260.0 + (k % 3 - 1) * 60.0; p.z -= 900.0;
    Common::Point c = World::PositionToSectorID(p);
    if ( gYw && c.x >= 0 && c.y >= 0 && c.x < gYw->_mapSize.x && c.y < gYw->_mapSize.y )
        p.y = gYw->_cells(c.x, c.y).height;
    return p;
}

NC_STACK_ypabact *SpawnLane(NC_STACK_ypaworld *yw, const vec3d &pos)
{
    ypaworld_arg146 a;
    a.vehicle_id = 2;
    a.pos = pos;
    NC_STACK_ypabact *u = yw->ypaworld_func146(&a);
    if ( !u )
        return NULL;
    static uint32_t cmd = 0x7e0000;
    u->_commandID = cmd++;
    u->_owner = yw->_userRobo->_owner;
    u->_host_station = dynamic_cast<NC_STACK_yparobo *>(yw->_userRobo);
    yw->_userRobo->AddSubject(u);
    setState_msg st;
    st.newStatus = BACT_STATUS_NORMAL;
    st.setFlags = 0;
    st.unsetFlags = 0;
    u->SetState(&st);
    return u;
}

void Fire(NC_STACK_ypaworld *yw, int lane, int wid, const vec3d &tgt, int32_t ts, bool lob)
{
    NC_STACK_ypabact *l = gLane[lane];
    if ( !l )
        return;
    bact_arg79 a;
    vec3d d = tgt - l->_position;
    d.normalise();
    if ( lob )
    {
        d.y -= 0.18;
        d.normalise();
    }
    a.direction = d;
    a.start_point = vec3d(0.0, -12.0, 20.0);
    a.tgType = BACT_TGT_TYPE_CELL;
    Common::Point c = World::PositionToSectorID(tgt);
    a.target.pcell = (c.x >= 0 && c.y >= 0 && c.x < yw->_mapSize.x && c.y < yw->_mapSize.y) ? &yw->_cells(c.x, c.y) : NULL;
    a.tgt_pos = tgt;
    a.weapon = wid;
    a.g_time = ts;
    a.flags = 0;
    l->_weapon_time = 0;
    const uint8_t own = l->_owner;
    l->_owner = kOwner[lane];
    if ( a.target.pcell )
        l->LaunchMissile(&a);
    l->_owner = own;
}

void Mg(int lane, const vec3d &tgt, int32_t ts, float dtSec)
{
    NC_STACK_ypabact *l = gLane[lane];
    if ( !l )
        return;
    bact_arg105 a;
    vec3d d = tgt - l->_position;
    d.normalise();
    a.field_0 = d;
    a.field_C = dtSec;
    a.field_10 = ts;
    const uint8_t own = l->_owner;
    const int mg = l->_mgun;
    const int en = l->_energy;
    l->_owner = kOwner[lane];
    l->_mgun = kMgun[lane];
    l->FireMinigun(&a);
    l->_owner = own;
    l->_mgun = mg;
    l->_energy = en;
}
} // namespace

bool StageCamera(vec3d *eye, vec3d *target)
{
    if ( !gCam )
        return false;
    *eye = gEye;
    *target = gTgt;
    return true;
}

double StageTimeSec()
{
    return gLastT < 0 ? 0.0 : gLastT / 1000.0;
}

void StageFrame(NC_STACK_ypaworld *yw, int32_t ts)
{
    if ( gStage < 0 )
    {
        const char *v = getenv("UA_TRAILS_STAGE");
        gStage = (v && v[0] && v[0] != '0') ? 1 : 0;
    }
    if ( !gStage || gDone || !yw || !yw->_userRobo )
        return;
    gYw = yw;
    if ( gT0 < 0 )
    {
        gT0 = ts + 3000;
        // the range: 2 sectors east of the host station, in the air at its height (over the buildings);
        // the targets are on the ground (LaneTgt)
        gBase = yw->_userRobo->_position;
        gBase.x += 2 * World::CVSectorLength;
        if ( const char *b = getenv("UA_TRAILS_STAGE_BASE") ) // a fixed point (the same in UA Reforged's run)
            sscanf(b, "%lf,%lf,%lf", &gBase.x, &gBase.y, &gBase.z);
        for (int i = 0; i < 5; ++i)
            gLane[i] = SpawnLane(yw, LanePos(i));
        ypa_log_out("trails-stage: base %.0f %.0f %.0f, target ground %.0f%c", gBase.x, gBase.y, gBase.z, LaneTgt(2, 1).y, 10);
    }
    const int32_t t = ts - gT0;
    const int32_t prev = gLastT;
    gLastT = t;
    const float dts = prev < 0 ? 0.02f : std::max(1, t - prev) * 0.001f;
    auto at = [&](int32_t ms) { return prev < ms && t >= ms; };

    for (int i = 0; i < 5; ++i)
        if ( gLane[i] && t < kStageEnd )
        {
            gLane[i]->_position = LanePos(i);
            vec3d f = LaneTgt(i, 1) - gLane[i]->_position;
            f.y = 0.0;
            f.normalise();
            vec3d r = vec3d(0.0, 1.0, 0.0) * f;
            r.normalise();
            vec3d d = f * r;
            gLane[i]->_rotation = mat3x3(r.x, r.y, r.z, d.x, d.y, d.z, f.x, f.y, f.z);
            gLane[i]->_energy = gLane[i]->_energy_max;
        }

    gCam = true;
    if ( t < 26000 )
    {
        // behind the line and above, looking down range (y is down)
        gEye = gBase + vec3d(0.0, -180.0, 750.0);
        gTgt = gBase + vec3d(0.0, 250.0, -600.0);
    }
    else
    {
        // close-up beside the Resistance launcher, along the salvo
        gEye = LanePos(0) + vec3d(-160.0, -50.0, 180.0);
        gTgt = LaneTgt(0, 1);
    }

    for (int i = 0; i < 5; ++i)
    {
        if ( (t >= 1500 && t < 4500) || (t >= 17000 && t < 24000) )
            Mg(i, LaneTgt(i, 1), ts, dts);
        if ( at(5000 + i * 300) )
            Fire(yw, i, kShell[i], LaneTgt(i, 0), ts, true);
        if ( at(9000 + i * 300) )
            Fire(yw, i, kMissile[i], LaneTgt(i, 1), ts, false);
        for (int k = 0; k < 3; ++k)
            if ( at(13000 + i * 300 + k * 250) )
                Fire(yw, i, kRocket[i], LaneTgt(i, k), ts, false);
        for (int k = 0; k < 7; ++k)
        {
            const int ms = 17000 + k * 1000 + i * 170;
            if ( at(ms) )
            {
                const int kind = (k + i) % 4;
                const int wid = kind == 0 ? kShell[i] : kind == 1 ? kMissile[i] : kind == 2 ? kRocket[i] : kMix[i];
                Fire(yw, i, wid, LaneTgt(i, k), ts, kind == 0);
            }
        }
    }
    for (int k = 0; k < 8; ++k)
        if ( at(27000 + k * 150) )
            Fire(yw, 0, k < 6 ? 6 : 4, LaneTgt(0, k), ts, false);
    if ( t >= kStageEnd )
        gDone = true;
}

}

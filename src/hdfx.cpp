#include <stdlib.h>
#include <stdint.h>
#include <vector>
#include <algorithm>
#include <random>
#include <math.h>
#include "hdfx.h"
#include "hdsprites.h"
#include "log.h"
#include "system/gfx.h"
#include "system/tform.h"

namespace HdFx
{

struct Fx
{
    vec3d pos;
    float size;     // half size of the fire ball, world units
    int t0;         // game ms when it started
    int kind;
    float rot, spin;
    float drift;    // the smoke goes up (y grows downwards in the world)
};

static std::vector<Fx> s_fx;
static std::minstd_rand s_rnd(12345); // NOT the game's: the network game must not see it
static const size_t MAX_FX = 96;

static float rnd01() { return (s_rnd() % 10000) / 10000.0f; }

void Spawn(const vec3d &pos, float radius, int kind, int now)
{
    if ( !GFX::Engine.Remaster() )
        return;
    // 08-12 (Iván): off while UA Reforged's flipbooks draw the 1998 particles (HdSprites): next to its fireball
    // this layer only added a few sparks; with style Remastered (no Reforged) it is on.
    // Env UA_HDFX=1 / 0 forces it on / off (comparisons)
    static int forced = -2;
    if ( forced == -2 )
    {
        const char *e = getenv("UA_HDFX");
        forced = (e && e[0]) ? (e[0] != '0') : -1;
    }
    const bool on = forced >= 0 ? forced == 1 : !HdSprites::On();
    static int said = -1;
    if ( said != (int)on )
    {
        said = on;
        ypa_log_out("COOP HDFX: %s\n", on ? "on" : "off (UA Reforged's flipbooks)");
    }
    if ( !on )
        return;
    if ( s_fx.size() >= MAX_FX )
        s_fx.erase(s_fx.begin());
    Fx f;
    f.pos = pos;
    // 08-11: a shot on the ground or a building was far too big; a unit dying, half of what it was
    float base = kind == 3 ? 42.0f : kind == 4 ? 14.0f :
                 kind == 2 ? std::min(45.0f, std::max(22.0f, radius * 0.9f)) : std::max(60.0f, radius * 2.0f);
    if ( kind == 1 )
        base *= 1.8f;
    f.size = base * (0.85f + 0.3f * rnd01());
    f.t0 = now;
    f.kind = kind;
    f.rot = rnd01() * 6.2831853f;
    f.spin = (rnd01() - 0.5f) * 0.6f;
    f.drift = 0.04f + 0.03f * rnd01();
    s_fx.push_back(f);
}

void Clear()
{
    s_fx.clear();
}

void Collect(int now, TF::TForm3D *view)
{
    if ( !view )
    {
        return;
    }
    if ( s_fx.empty() )
        return;
    if ( !GFX::Engine.Remaster() )
    {
        s_fx.clear();
        return;
    }
    const float FIRE = 1100.0f, SMOKE = 4200.0f, FLASH = 140.0f; // ms
    auto cam = [&](const vec3d &p) { vec3d c = view->CalcSclRot.Transform(p - view->CalcPos); return vec3f(c.x, c.y, c.z); };


    size_t w = 0;
    for (size_t i = 0; i < s_fx.size(); i++)
    {
        Fx &f = s_fx[i];
        float age = (float)(now - f.t0);
        if ( age < 0 ) // the clock went back (a level loaded): forget it
            continue;
        float smokeDur = f.kind == 3 ? 260.0f : f.kind == 4 ? 300.0f : f.kind == 2 ? SMOKE * 0.3f : SMOKE * 0.8f;
        if ( age > smokeDur )
            continue;
        s_fx[w++] = f;
        if ( f.kind >= 3 ) // a bullet: orange spark on a unit, pale dust elsewhere
        {
            float t = age / smokeDur;
            vec3f c = cam(f.pos);
            if ( c.z > 1.0f )
            {
                GFX::GFXEngine::HdFxQuad q;
                q.c = c;
                if ( f.kind == 3 )
                {
                    q.atlas = 0; q.frame = 2;
                    q.s = f.size * (0.7f + 0.8f * t);
                    q.a = std::min(1.0f, 2.0f * (1.0f - t)); // full until the next bullet comes
                    q.r = 1.0f; q.g = 0.75f; q.b = 0.35f;
                    q.c.y -= 0.36f * q.s;
                }
                else
                {
                    q.atlas = 0; q.frame = 0; // a pale puff, added: dark smoke does not show on the dark ground
                    q.s = f.size * (0.8f + 0.5f * t); // 08-11: it read as a fire ball, smaller and fainter
                    q.a = 0.55f * (1.0f - t);
                    q.r = q.g = q.b = 0.7f;
                    q.c.y -= 0.36f * q.s;
                }
                GFX::Engine.HdFxAdd(q);
            }
            continue;
        }
        vec3d p = f.pos;
        float rot = f.rot + f.spin * age / 1000.0f;

        // smoke: rises, grows and fades (dark, it covers what is behind)
        {
            float t = age / smokeDur;
            vec3d sp = p; sp.y -= f.drift * age;
            vec3f c = cam(sp);
            if ( c.z > 1.0f )
            {
                GFX::GFXEngine::HdFxQuad q;
                q.c = c; q.atlas = 1; q.rot = rot;
                q.s = f.size * (f.kind == 2 ? 1.0f + 1.0f * t : 1.1f + 1.4f * t);
                q.frame = (uint8_t)std::min(15, (int)(t * 16));
                q.a = std::min(1.0f, age / 250.0f) * std::min(1.0f, (1.0f - t) * 1.6f) * 2.6f; // dense: the simulation's smoke is thin
                if ( q.a > 0.01f ) GFX::Engine.HdFxAdd(q);
            }
        }
        // fire ball: the light, added
        float fireDur = f.kind == 2 ? FIRE * 0.45f : FIRE;
        if ( age < fireDur )
        {
            float t = age / fireDur;
            vec3d fp = p; fp.y -= f.drift * age * 0.4f;
            vec3f c = cam(fp);
            if ( c.z > 1.0f )
            {
                GFX::GFXEngine::HdFxQuad q;
                q.c = c; q.atlas = 0; q.rot = rot;
                q.s = f.size * (0.7f + 0.6f * t);
                q.frame = (uint8_t)std::min(15, (int)(t * 16));
                q.a = 1.0f;
                GFX::Engine.HdFxAdd(q);
            }
        }
        // flash: a big soft light the first moment
        if ( age < FLASH )
        {
            vec3f c = cam(p);
            if ( c.z > 1.0f )
            {
                GFX::GFXEngine::HdFxQuad q;
                q.c = c; q.atlas = 0; q.rot = rot; q.frame = 2;
                q.s = f.size * (f.kind == 2 ? 1.3f : 2.2f);
                q.a = 0.55f * (1.0f - age / FLASH);
                q.r = 1.0f; q.g = 0.85f; q.b = 0.6f;
                GFX::Engine.HdFxAdd(q);
            }
        }
    }
    s_fx.resize(w);
}

}

#include <inttypes.h>
#include <string.h>
#include <math.h>
#include <iterator>
#include "env.h"
#include "includes.h"
#include "yw_internal.h"
#include "yw.h"
#include "yw_net.h"
#include "netdiag.h"

#include "font.h"

#include "yparobo.h"
#include "ypagun.h"
#include "windp.h"
#include "world/analyzer.h"

// COOP (Remastered HUD)
enum { HUDV_CABIN, HUDV_MG, HUDV_WEAPON, HUDV_LOCKED, HUDV_FLAT }; // COOP (Remastered)
void yw_RenderVector2DHud(NC_STACK_ypaworld *yw, UAskeleton::Data *wire, float posX, float posY, float m00, float m01, float m10, float m11, float scaleX, float scaleY, int role, SDL_Color flat);
SDL_Color yw_HudAccent(NC_STACK_ypaworld *yw);


extern uint32_t bact_id;



////////////////////////////////////////
GuiBase *dword_5BAFAC = NULL;
std::string dword_5BAF98;

////////////////////////////////////////

int dword_5BAF9C;




/////////////Asking//////////////////
GuiList lstvw2;

int dword_5BAFA0;
int dword_5BAFA4;
int dword_5BAFA8;



////////// exit menu/////////
GuiList exit_menu;

int dword_5C8B78;
int dword_5C8B7C;
int dword_5C8B80;
int dword_5C8B84;
int dword_5C8B88;



////////////////////////////////////////


squadMan squadron_manager;


/////////// INFO LOG //////////////

yw_infolog info_log;





//////////// Map //////////////

int dword_516510;
int dword_516514;
int dword_516518;
int dword_51651C;

float flt_5164F4 = 0.0;
float flt_516504 = 0.0;
float flt_51650C = 0.0;

float flt_516524;
float flt_51652C;
float flt_516528;
float flt_516530;

tehMap robo_map;

typedef int (*mapFunc)(NC_STACK_ypaworld *yw, int x, int y);

NC_STACK_ypaworld *dword_5BAA60; // For sort func


///////// up panel ///////////
energPanel up_panel;
static float s_barScale = 1.0; // COOP: see sb_0x451034__sub8
static int s_barW = 0;

// COOP (Remastered): the top bar is drawn in HD on the native layer (mock-up 5, style 11 per faction;
// pictures in DATA/HDUI/TOP_*). The gauges are recorded instead of
// emitting tiles and drawn after the bar (yw_DrawTopBarHd).
struct TopGaugeHd
{
    int kind = 0;   // 0 absorption, 1 station battery, 2 create, 3 beam
    int state = 2;  // 0 charging, 1 discharging, 2 no change, 3 switched off
    int c1 = 0;     // ENERGY.FON colour tile of the first fill (0..f1)
    float f1 = 0.0;
    int c2 = 0;     // colour tile of the second fill (f1..f2)
    float f2 = 0.0;
    std::string txt;
};
static TopGaugeHd s_topHd[4];
static int s_topHdN = 0;
static bool s_topHdRec = false;

static bool yw_TopHdOn()
{
    return GFX::Engine.Remaster() && GFX::Engine.HasHudLayer();
}

// COOP (Remastered): map in HD (mock-up 6 v14). The tiles have HD pictures (DATA/HDUI); the
// owner layer is drawn here as vectors: light tint, continuous territory outline and a fine grid
// between sectors of the same owner. Recorded when the map terrain is built (sb_0x4f6650__sub0) and
// drawn at the start of the map postDraw (sb_0x4f8f64), clipped to the map.
static struct
{
    bool on = false;
    bool owners = false; // the owners layer (second button of the map) is on
    int col0 = 0, row0 = 0; // map pixel at the top-left corner
    int w = 0, h = 0;
    int xpos = 0, ypos = 0; // centre-relative screen position of that corner
    int zoom = 0;
} s_mapHd;
static int s_scrHalfW = 0, s_scrHalfH = 0;

// COOP (Remastered, mock-up 6 v13): power of the power stations as a tab on the top edge of the
// sector: one segment per 32 of nominal power, filled with the effective one, + % at zoom 4.
// Gold = whole, orange = < 100 %, red = < 50 % (players rebuild them as soon as they lose something).
// Zoom 1-2: a status dot in the top right corner (zoom 1: only if damaged). Recorded in sb_0x4f8f64__sub2.
struct TPowerTabHd
{
    float x, y; // sector top-left, interface px
    int power, eff;
};
static std::vector<TPowerTabHd> s_powHd;
static int s_powHdS = 0;

static void yw_HudPill(float x0, float y0, float x1, float y1, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    // rounded look with three rectangles (cut corners)
    float c = std::min(2.0f, (y1 - y0) / 3);
    GFX::Engine.HudFillRectPx(x0 + c, y0, x1 - x0 - 2 * c, y1 - y0, r, g, b, a);
    GFX::Engine.HudFillRectPx(x0, y0 + c, c, y1 - y0 - 2 * c, r, g, b, a);
    GFX::Engine.HudFillRectPx(x1 - c, y0 + c, c, y1 - y0 - 2 * c, r, g, b, a);
}

static void yw_MapPowerHd()
{
    const int S = s_powHdS;
    std::vector<TPowerTabHd> tabs = s_powHd;
    // test UA_TESTPOWFAKE: 16 tabs from the first station, 1..8 squares whole (row 1) and damaged (row 2)
    static const bool fake = SDL_getenv("UA_TESTPOWFAKE") != NULL;
    if ( fake && !tabs.empty() )
    {
        TPowerTabHd t0 = tabs[0];
        tabs.clear();
        static const float fe[8] = {0.5f, 0.73f, 0.41f, 0.08f, 0.9f, 0.62f, 0.25f, 0.97f};
        for (int k = 0; k < 16; k++)
        {
            TPowerTabHd t = t0;
            t.x = t0.x + (k % 8) * S;
            t.y = t0.y + (k / 8) * S;
            t.power = (k % 8 + 1) * 32;
            t.eff = k < 8 ? t.power : (int)(t.power * fe[k % 8]);
            tabs.push_back(t);
        }
    }
    for (const TPowerTabHd &t : tabs)
    {
        if ( t.power <= 0 )
            continue;
        const float frac = std::min(1.0f, (float)t.eff / t.power);
        uint8_t col[3];
        if ( t.eff >= t.power )
            col[0] = 255, col[1] = 200, col[2] = 60;
        else if ( frac >= 0.5f )
            col[0] = 255, col[1] = 115, col[2] = 35;
        else
            col[0] = 240, col[1] = 55, col[2] = 40;
        const bool whole = t.eff >= t.power;

        if ( S <= 16 ) // zoom 1-2: the row of squares of Classic over the sector, one per 32 of power (15-11:
        {              // the yellow dot in the corner said nothing; Classic keeps its squares at every zoom)
            if ( S < 8 )
                continue;
            const int capS = std::max(1, (t.power + 31) / 32);
            const float effS = (float)t.eff / 32.0f; // lit squares
            const float gapS = (S == 8) ? 0.5f : 0.8f;
            const float shS = (S == 8) ? 1.6f : 2.4f;
            float swS = std::min((S == 8) ? 1.6f : 2.4f, (S - (capS - 1) * gapS) / capS);
            if ( swS < 0.6f )
                swS = 0.6f;
            const float twS = capS * swS + (capS - 1) * gapS;
            const float xS = t.x + S / 2.0f - twS / 2.0f, yS = t.y - shS / 2.0f;
            GFX::Engine.HudFillRectPx(xS - 0.7f, yS - 0.7f, twS + 1.4f, shS + 1.4f, 0, 0, 0, 220);
            for (int k = 0; k < capS; k++)
            {
                const float x = xS + k * (swS + gapS);
                GFX::Engine.HudFillRectPx(x, yS, swS, shS, 62, 70, 82, 255);
                const float f = std::max(0.0f, std::min(1.0f, effS - k));
                if ( f > 0 )
                    GFX::Engine.HudFillRectPx(x, yS, std::max(0.5f, swS * f), shS, col[0], col[1], col[2], 255);
            }
            continue;
        }

        // zoom 3-4: a tab on the top edge of the sector. The squares are always the same size and the tab grows
        // with their number: a station of 2 is half as long as one of 4 (15-11). Sized for 6 (the usual are
        // 4 and 6: BUILD.SCR 128 and 192); only a station of 7-8 squeezes its squares to fit. All in whole
        // native pixels: with fractional sizes the squares came out of different widths and uneven gaps.
        // Zoom 4: the % in its own row above the squares (on them it hid the lines between squares); the tab
        // is at least as wide as "100%", the squares centred under it
        const int cap = std::max(1, (t.power + 31) / 32);
        const float eff = (float)t.eff / 32.0f * cap / ((float)t.power / 32.0f); // in segments
        const bool big = S >= 64;
        const float nat = GFX::Engine.HudNativeScale(); // native px per interface px
        const float pad = big ? 2.3f : 2.7f, th = big ? 7.5f : 0.0f;
        const int gapN = std::max(1, (int)lroundf((big ? 1.0f : 0.7f) * nat));
        const int shN = std::max(2, (int)lroundf((big ? 4.5f : 3.3f) * nat));
        const int availN = (int)floorf((S - 5.3f - 2 * pad) * nat);
        int swN = (availN - 5 * gapN) / 6;
        if ( !big )
            swN = std::min(swN, (int)floorf(4.0f * nat));
        if ( cap > 6 )
            swN = std::min(swN, (availN - (cap - 1) * gapN) / cap);
        swN = std::max(1, swN);
        const int twN = cap * swN + (cap - 1) * gapN;
        const float sh = shN / nat, tw = twN / nat;
        // text of the % (zoom 4): glyphs made at the real pixel size (TOP_ch<N>, as the top bar); half an
        // outline of gap between letters (touching, the % trod on the 0; a whole outline looked too spread)
        const int N = std::min(64, std::max(8, (int)lroundf(8.0f * nat)));
        const float olN = std::max(1, (int)lroundf(2.5f * N / 18.0f)); // outline, native px
        const float adv = 1.5f * olN;
        auto txtWN = [&](const std::string &str) { // native px: inks + gaps + the outline of the ends
            float w = olN;
            for (char c : str)
                if ( SDL_Surface *g = GFX::Engine.HdTopChar(N, (uint8_t)c) )
                    w += g->w - adv;
            return w;
        };
        const std::string txt = fmt::sprintf("%d%%", (int)floorf(frac * 100.0f + 1e-4f));
        const float Wd = big ? std::max(tw, txtWN("100%") / nat + 1.0f) : tw;
        const float x0 = t.x + S / 2.0f - Wd / 2.0f, yT = t.y - (th + sh) / 2.0f;
        const float xsN = roundf((x0 + (Wd - tw) / 2) * nat), y0N = roundf((yT + th) * nat); // first square
        const float y0 = y0N / nat;

        if ( !whole ) // glow of the colour round the tab
            yw_HudPill(x0 - pad - 1.5f, yT - pad - 0.5f, x0 + Wd + pad + 1.5f, y0 + sh + pad + 0.5f, col[0], col[1], col[2], 70);
        // frame (blue of the skin when whole, the colour when damaged) and body
        if ( whole )
            yw_HudPill(x0 - pad, yT - pad + 0.7f, x0 + Wd + pad, y0 + sh + pad - 0.7f, 110, 170, 230, 230);
        else
            yw_HudPill(x0 - pad, yT - pad + 0.7f, x0 + Wd + pad, y0 + sh + pad - 0.7f, col[0], col[1], col[2], 235);
        const float bw = whole ? 0.7f : 1.2f;
        yw_HudPill(x0 - pad + bw, yT - pad + 0.7f + bw, x0 + Wd + pad - bw, y0 + sh + pad - 0.7f - bw,
                   whole ? 4 : (4 * 82 + col[0] * 18) / 100, whole ? 10 : (10 * 82 + col[1] * 18) / 100, whole ? 20 : (20 * 82 + col[2] * 18) / 100, 245);
        // segments: one black strip under all of them (the gaps show it), then each square, in native px
        auto rectN = [&](float xN, float yN, float wN, float hN, uint8_t r, uint8_t g, uint8_t b, uint8_t al) {
            GFX::Engine.HudFillRectPx(xN / nat, yN / nat, wN / nat, hN / nat, r, g, b, al);
        };
        rectN(xsN - 1, y0N - 1, twN + 2, shN + 2, 0, 0, 0, 235);
        const int hiN = std::max(1, (int)lroundf(shN * 0.35f)), loN = std::max(1, (int)lroundf(shN * 0.3f));
        for (int k = 0; k < cap; k++)
        {
            const float xN = xsN + k * (swN + gapN);
            rectN(xN, y0N, swN, shN, 62, 70, 82, 255);
            float f = std::max(0.0f, std::min(1.0f, eff - k));
            if ( f > 0 )
            {
                const float fwN = std::max(1, (int)lroundf(swN * f));
                rectN(xN, y0N, fwN, shN, col[0], col[1], col[2], 255);
                rectN(xN, y0N, fwN, hiN, (col[0] + 2 * 255) / 3, (col[1] + 2 * 255) / 3, (col[2] + 2 * 255) / 3, 255);
                rectN(xN, y0N + shN - loN, fwN, loN, col[0] / 2, col[1] / 2, col[2] / 2, 255);
            }
        }
        if ( big ) // the %, white with black outline, centred in its row above the segments
        {
            float pxN = roundf((x0 + Wd / 2) * nat - txtWN(txt) / 2);
            for (char c : txt)
            {
                SDL_Surface *g = GFX::Engine.HdTopChar(N, (uint8_t)c);
                if ( !g )
                    continue;
                float Y = roundf((yT + th / 2 - 0.3f) * nat - g->h / 2.0f); // whole native px: sharp
                GFX::Engine.HudImagePx(g, pxN / nat, Y / nat, g->w / nat, g->h / nat);
                pxN += g->w - adv;
            }
        }
    }
}

// COOP (Remastered, mock-up 6 v14): map cursors as smooth lines. Sector cursor 'B' = fine corners in
// the skin colour OUTSIDE the sector (inside they trod on the owner frame); squadron (0x84 selected,
// 0x85 possible) = ONE box with corners round the whole squadron + a dot under each unit.
// Recorded in sb_0x4f8f64__sub3, drawn after the map overlays (yw_MapCursorsHd).
Common::Point sub_4F681C(vec2d in);

struct TMapCurHd
{
    int kind; // 0 sector, 1 squadron, 2 a player's unit (coop: S = how many inside it, robo = the station)
    float x, y, S;
    uint8_t c[3];
    std::vector<vec2d> pts;
    bool robo = false;
};
static std::vector<TMapCurHd> s_curHd;

// COOP (Remastered): texts of the map (the "units / capacity" over an open beam gate) in the TTF font: font 31
// has no HD picture and its pixels, scaled up, read badly at any zoom (08-11)
struct TMapTxtHd { float x, y; std::string s; float lineH; float k; }; // lineH: height of the old font (bottom kept there); k: size by zoom
static std::vector<TMapTxtHd> s_txtHd;

static bool yw_MapCurHdOn()
{
    return yw_TopHdOn() && s_mapHd.on && !(robo_map.field_1E8 & 0x100);
}

static vec2d yw_MapScreenPt(float x, float z)
{
    Common::Point p = sub_4F681C( {x, z} );
    return vec2d(p.x + s_scrHalfW, p.y + s_scrHalfH);
}

static void yw_MapCurSector(float x, float z, int S)
{
    TMapCurHd c;
    c.kind = 0;
    vec2d p = yw_MapScreenPt(x, z);
    c.x = p.x;
    c.y = p.y;
    c.S = S;
    c.c[0] = 170, c.c[1] = 228, c.c[2] = 255;
    s_curHd.push_back(c);
}

static void yw_MapCurSquad(NC_STACK_ypabact *bact, bool selected)
{
    if ( !bact )
        return;
    TMapCurHd c;
    c.kind = 1;
    if ( selected )
        c.c[0] = 250, c.c[1] = 252, c.c[2] = 255;
    else
        c.c[0] = 150, c.c[1] = 230, c.c[2] = 170;
    c.pts.push_back( yw_MapScreenPt(bact->_position.x, bact->_position.z) );
    for ( NC_STACK_ypabact *kid : bact->_kidList )
        if ( kid->_status != BACT_STATUS_DEAD )
            c.pts.push_back( yw_MapScreenPt(kid->_position.x, kid->_position.z) );
    s_curHd.push_back(c);
}

static void yw_HudCorner(float px, float py, float sx, float sy, float ln, const uint8_t *c, float w)
{
    for (int pass = 0; pass < 2; pass++)
    {
        GFX::Engine.HudLinePx(px, py + sy * ln, px, py, pass, c[0], c[1], c[2], 255, w, 220);
        GFX::Engine.HudLinePx(px, py, px + sx * ln, py, pass, c[0], c[1], c[2], 255, w, 220);
    }
}

// COOP (Remastered): life of every host station on the map, under its icon, without selecting it
// (04-11). Green what is left, red what is lost, as the life squares over the units.
struct TMapRoboLifeHd { float x, y, w, f; };
static std::vector<TMapRoboLifeHd> s_roboLifeHd;

static void yw_MapRoboLifeHd()
{
    const float u = GFX::Engine.HudUnitPx();
    for (const TMapRoboLifeHd &l : s_roboLifeHd)
    {
        // 04-11: 20 % smaller (40 % less tall was too thin); the width follows the icon at every zoom
        // (a fixed minimum of 16 units made it too wide when zoomed out)
        float w = std::max(6 * u, l.w * 0.8f), h = std::max(2.0f, 4 * u * 0.8f), x0 = l.x - w / 2, y0 = l.y;
        float m = std::max(1.0f, u * 0.8f);
        GFX::Engine.HudFillRectPx(x0 - m, y0 - m, w + 2 * m, h + 2 * m, 0, 0, 0, 200);
        GFX::Engine.HudFillRectPx(x0, y0, w, h, 225, 45, 40, 255);
        if ( l.f > 0 )
            GFX::Engine.HudFillRectPx(x0, y0, w * l.f, h, 40, 220, 90, 255);
    }
    s_roboLifeHd.clear();
}

static void yw_MapTextsHd()
{
    for (const TMapTxtHd &t : s_txtHd)
    {
        float kx = 1, ky = 1;
        SDL_Surface *img = GFX::Engine.HudTextImage(t.s, 235, 245, 255, &kx, &ky);
        if ( !img )
            continue;
        const float w = img->w / kx * t.k, h = img->h / ky * t.k, u = GFX::Engine.HudUnitPx() * t.k;
        const float y = t.y + t.lineH - h; // taller than the old font: upwards, not over the gate
        GFX::Engine.HudFillRectPx(t.x - 3 * u, y - u, w + 6 * u, h + 2 * u, 0, 8, 14, 170);
        GFX::Engine.HudImagePx(img, t.x, y, w, h);
    }
}

// COOP (18-11): the box of a player's mark round one unit, in interface px from its point: as the chosen
// squadron's box (it fits the icon at every zoom), bigger for the station, 4 px more for each one inside
static void yw_MapCurPlayerBox(bool robo, int nest, float &hx, float &up, float &down)
{
    const float k = 1.0f / 1.5f;
    const float f = std::max(0.3f, std::min(1.0f, (float)(4 << s_mapHd.zoom) / 64.0f));
    // the station's icon is centred on its point (a unit's sits higher): a square just round it
    hx = (robo ? 24 : 20) * k * f + nest * 4 * k;
    up = (robo ? 24 : 26) * k * f + nest * 4 * k;
    down = (robo ? 24 : 16) * k * f + nest * 4 * k;
}

static void yw_MapCursorsHd()
{
    const float k = 1.0f / 1.5f; // mock-up px -> interface px
    for (const TMapCurHd &c : s_curHd)
    {
        if ( c.kind == 2 )
        {
            float hx, up, down;
            yw_MapCurPlayerBox(c.robo, (int)c.S, hx, up, down);
            const float f = std::max(0.3f, std::min(1.0f, (float)(4 << s_mapHd.zoom) / 64.0f));
            const float ln = std::max(3.0f, 8 * k * f);
            yw_HudCorner(c.x - hx, c.y - up, 1, 1, ln, c.c, 1.6f);
            yw_HudCorner(c.x + hx, c.y - up, -1, 1, ln, c.c, 1.6f);
            yw_HudCorner(c.x - hx, c.y + down, 1, -1, ln, c.c, 1.6f);
            yw_HudCorner(c.x + hx, c.y + down, -1, -1, ln, c.c, 1.6f);
        }
        else if ( c.kind == 0 )
        {
            float r = c.S / 2 + 3 * k, ln = std::max(3.0f, c.S * 0.2f);
            for (int sx = -1; sx <= 1; sx += 2)
                for (int sy = -1; sy <= 1; sy += 2)
                    yw_HudCorner(c.x + sx * r, c.y + sy * r, -sx, -sy, ln, c.c, 1.6f);
        }
        else if ( !c.pts.empty() )
        {
            float x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9;
            for (const vec2d &p : c.pts)
            {
                x0 = std::min(x0, (float)p.x); y0 = std::min(y0, (float)p.y);
                x1 = std::max(x1, (float)p.x); y1 = std::max(y1, (float)p.y);
            }
            // the size goes with the zoom (03-11: huge with the map far away); zoom 4 as the mock-up
            const float f = std::max(0.3f, std::min(1.0f, (float)(4 << s_mapHd.zoom) / 64.0f));
            const float kf = k * f;
            x0 -= 20 * kf; y0 -= 26 * kf; x1 += 20 * kf; y1 += 16 * kf;
            GFX::Engine.HudFillRectPx(x0, y0, x1 - x0, y1 - y0, c.c[0], c.c[1], c.c[2], 22);
            const float ln = std::max(3.0f, 10 * kf);
            yw_HudCorner(x0, y0, 1, 1, ln, c.c, 1.6f);
            yw_HudCorner(x1, y0, -1, 1, ln, c.c, 1.6f);
            yw_HudCorner(x0, y1, 1, -1, ln, c.c, 1.6f);
            yw_HudCorner(x1, y1, -1, -1, ln, c.c, 1.6f);
            if ( f >= 0.99f ) // the dot under each unit only close up (far away it covered the units)
                for (const vec2d &p : c.pts)
                {
                    GFX::Engine.HudFillRectPx(p.x - 2 * k - 0.7f, p.y + 6 * k - 0.7f, 4 * k + 1.4f, 6 * k + 1.4f, 0, 0, 0, 230);
                    GFX::Engine.HudFillRectPx(p.x - 2 * k, p.y + 6 * k, 4 * k, 6 * k, c.c[0], c.c[1], c.c[2], 255);
                }
        }
    }
}

static void yw_MapOwnersHd(NC_STACK_ypaworld *yw)
{
    if ( !s_mapHd.on || !s_mapHd.owners || !yw_TopHdOn() )
        return;

    static const uint8_t FAC[8][3] = {{150, 160, 166}, {70, 160, 255}, {60, 210, 90}, {235, 240, 245},
                                      {255, 196, 40}, {120, 120, 120}, {255, 60, 50}, {150, 160, 166}};
    const int z = s_mapHd.zoom;
    const int S = 4 << z;
    // 03-11: the outline was too thick and bright, it ate the sector (above all where owners mix):
    // thin, almost on the edge, softer colour and only a faint glow
    const float ins = (z >= 3) ? 1 : 0;
    const float bw = (z >= 3) ? 1.2f : 1.0f;
    float ox = s_mapHd.xpos + s_scrHalfW - s_mapHd.col0; // screen x of map pixel 0
    float oy = s_mapHd.ypos + s_scrHalfH - s_mapHd.row0;

    int cx0 = std::max(0, s_mapHd.col0 / S - 1), cy0 = std::max(0, s_mapHd.row0 / S - 1);
    int cx1 = std::min(yw->_mapSize.x - 1, (s_mapHd.col0 + s_mapHd.w) / S + 1);
    int cy1 = std::min(yw->_mapSize.y - 1, (s_mapHd.row0 + s_mapHd.h) / S + 1);

    auto seen = [&](int x, int y) -> bool
    {
        return yw->IsSector({x, y}) && (robo_map.MapViewMask & yw->_cells(x, y).view_mask);
    };
    auto other = [&](int x, int y, int own) -> bool
    {
        return !seen(x, y) || yw->_cells(x, y).owner != own;
    };

    // tint (and a light veil so the lines read over a bright sky)
    for (int cy = cy0; cy <= cy1; cy++)
        for (int cx = cx0; cx <= cx1; cx++)
        {
            if ( !seen(cx, cy) )
                continue;
            // as in Classic (MAPMISC): without owner only a 25 % black dither, no colour or frame; owner 7 nothing
            // (15-11: the blue veil and the grey frame made them grey, like the Black Sect)
            int own = yw->_cells(cx, cy).owner & 7;
            if ( own == 7 )
                continue;
            if ( !own )
            {
                GFX::Engine.HudFillRectPx(ox + cx * S, oy + cy * S, S, S, 0, 0, 0, 64);
                continue;
            }
            float X = ox + cx * S, Y = oy + cy * S;
            GFX::Engine.HudFillRectPx(X, Y, S, S, 4, 10, 20, 70); // lighter: the buildings read better
            GFX::Engine.HudFillRectPx(X, Y, S, S, FAC[own][0], FAC[own][1], FAC[own][2], z >= 3 ? 26 : 40);
        }

    // the lines are all horizontal or vertical: rectangles on the GPU (thickness in 900-line px)
    const float k = GFX::Engine.HudUnitPx();
    auto seg = [&](float x1, float y1, float x2, float y2, const uint8_t *c, uint8_t a, float t)
    {
        float hw = t * k * 0.5f;
        if ( y1 == y2 )
            GFX::Engine.HudFillRectPx(std::min(x1, x2) - hw + 0.5f, y1 - hw + 0.5f, fabs(x2 - x1) + 2 * hw, 2 * hw, c[0], c[1], c[2], a);
        else
            GFX::Engine.HudFillRectPx(x1 - hw + 0.5f, std::min(y1, y2) - hw + 0.5f, 2 * hw, fabs(y2 - y1) + 2 * hw, c[0], c[1], c[2], a);
    };
    // borders: each side stops at the inner corner if the next side is a border too, otherwise it goes on to
    // join the neighbour's outline (concave corners)
    for (int pass = 0; pass < 2; pass++)
        for (int cy = cy0; cy <= cy1; cy++)
            for (int cx = cx0; cx <= cx1; cx++)
            {
                if ( !seen(cx, cy) )
                    continue;
                int own = yw->_cells(cx, cy).owner & 7;
                const uint8_t *col = FAC[own];
                float X = ox + cx * S, Y = oy + cy * S;
                bool bt = other(cx, cy - 1, own), bb = other(cx, cy + 1, own), bl = other(cx - 1, cy, own), br = other(cx + 1, cy, own);
                float x0 = bl ? X + ins : X - ins, x1 = br ? X + S - 1 - ins : X + S - 1 + ins;
                float y0 = bt ? Y + ins : Y - ins, y1 = bb ? Y + S - 1 - ins : Y + S - 1 + ins;
                struct { bool b; float a, b2, c, d; } sides[4] = {
                    {bt, x0, Y + ins, x1, Y + ins}, {bb, x0, Y + S - 1 - ins, x1, Y + S - 1 - ins},
                    {bl, X + ins, y0, X + ins, y1}, {br, X + S - 1 - ins, y0, X + S - 1 - ins, y1}};
                for (auto &sg : sides)
                {
                    if ( !sg.b )
                        continue;
                    if ( own == 0 || own == 7 ) // no frame without owner (Classic)
                        continue;
                    if ( pass == 0 ) // glow: one faint layer
                        seg(sg.a, sg.b2, sg.c, sg.d, col, 22, bw * 2.2f);
                    else
                        seg(sg.a, sg.b2, sg.c, sg.d, col, 175, bw);
                }
                if ( pass == 1 && own && own != 7 && z >= 3 ) // fine grid between sectors of the same owner
                {
                    if ( !bt )
                        seg(X + ins, Y + ins, X + S - 1 - ins, Y + ins, col, 45, 1.0);
                    if ( !bl )
                        seg(X + ins, Y + ins, X + ins, Y + S - 1 - ins, col, 45, 1.0);
                }
            }

    // Cliffs (the cyan marks of a height step, legos 236-255 but 240) once more ON TOP: the tint and the
    // borders above lie on this native layer, over the 2D one of the legos, and hid them (25-11: hard
    // to see). Same tiles as the original map (sub_4F5CEC): a tile on each sector corner and 3 along each
    // edge, shifted half a tile; inside the tile, a band 8/3 of 16 wide
    if ( z < 2 || !(robo_map.field_1EC & 1) )
        return;
    const float T = S / 4.0f, u = T / 16.0f;
    static const uint8_t CLIFF[3] = {78, 175, 155}; // the muted teal of Classic (26-11: 165,232,255 4/16 wide with ticks, too rough)
    auto box = [&](float tx, float ty, float x0, float y0, float x1, float y1)
    {
        float w = std::max(1.0f, (x1 - x0) * u), h = std::max(1.0f, (y1 - y0) * u);
        GFX::Engine.HudFillRectPx(tx + x0 * u, ty + y0 * u, w, h, CLIFF[0], CLIFF[1], CLIFF[2], 255);
    };
    for (int sy = std::max(4, cy0 * 4); sy <= (cy1 + 1) * 4; sy++)
        for (int sx = std::max(4, cx0 * 4); sx <= (cx1 + 1) * 4; sx++)
        {
            int ax = sx & 3, ay = sy & 3, cx = sx / 4, cy = sy / 4;
            if ( ax && ay )
                continue; // inside a sector: buildings
            if ( !yw->IsSector({cx, cy}) || !(robo_map.MapViewMask & yw->_cells(cx, cy).view_mask) )
                continue;
            cellArea &c12 = yw->_cells(cx, cy);
            cellArea *c15, *c16, *c17;
            if ( ax )
            {
                c15 = &c12;
                c16 = c17 = &yw->_cells(cx, cy - 1);
            }
            else if ( ay )
            {
                c15 = c17 = &yw->_cells(cx - 1, cy);
                c16 = &c12;
            }
            else
            {
                c15 = &yw->_cells(cx - 1, cy);
                c16 = &yw->_cells(cx, cy - 1);
                c17 = &yw->_cells(cx - 1, cy - 1);
            }
            int m = 0;
            if ( fabs(c17->height - c16->height) >= 500.0 )
                m |= 1; // upper half, vertical
            if ( fabs(c15->height - c12.height) >= 500.0 )
                m |= 2; // lower half, vertical
            if ( fabs(c17->height - c15->height) >= 500.0 )
                m |= 4; // left half, horizontal
            if ( fabs(c16->height - c12.height) >= 500.0 )
                m |= 8; // right half, horizontal
            if ( !m )
                continue;
            float tx = ox + sx * T - T / 2, ty = oy + sy * T - T / 2;
            // band 8/3 of 16, no ticks: 2 px at zoom 3 like Classic (its tile is 8 px, here 12: 4/16 gave 3 px,
            // 2/16 gave 1 px; 26-11)
            const float a0 = 8 - 4 / 3.0f, a1 = 8 + 4 / 3.0f;
            if ( m & 1 )
                box(tx, ty, a0, 0, a1, a1);
            if ( m & 2 )
                box(tx, ty, a0, a0, a1, 16);
            if ( m & 4 )
                box(tx, ty, 0, a0, a1, a1);
            if ( m & 8 )
                box(tx, ty, a0, a0, 16, a1);
        }
}

// Layout in units of the 1080-line mock-up: U = interface px per unit, tx0 = first gauge, gw = gauge width
static const float TOPHD_GAP = 18.0;
static const float TOPHD_DY = -6.0; // the panel picture starts 6 units down: up to the very top (04-11: "a few pixels of gap")
static const float TOPHD_TXT = 22.0; // digit body in units (03-11: 18 did not read at the 50 % bar)
static void yw_TopHdLayout(int screenW, int screenH, float &U, float &tx0, float &gw)
{
    // the size of the mock-up at any resolution x 50 % (03-11: "far too big"; later: smaller still, the slider makes it bigger);
    // the «Energy bar size» setting multiplies it (Auto = 50 %, 150 % = 75 %...)
    int pct = GFX::Engine.BarScalePct();
    // Auto: never smaller (on screen) than at 1080 lines (15-11, laptop 1366x768: tiny; he set 150 %)
    U = screenH / 1080.0f * 0.5f * (pct > 0 ? pct / 100.0f : std::max(1.0f, 1080.0f / std::max(1, GFX::Engine.DisplayH())));
    float sw = screenW / U;
    gw = 380.0;
    if ( 4 * gw + 3 * TOPHD_GAP + 40.0f > sw )
        gw = std::max(120.0f, (sw - 40.0f - 3 * TOPHD_GAP) / 4.0f);
    tx0 = (sw - (4 * gw + 3 * TOPHD_GAP)) / 2.0f;
}

static void yw_DrawTopBarHd(NC_STACK_ypaworld *yw)
{
    if ( s_topHdN <= 0 || !yw_TopHdOn() || !yw->_userRobo )
        return;

    float U, tx0, gw;
    yw_TopHdLayout(yw->_screenSize.x, yw->_screenSize.y, U, tx0, gw);

    std::string f = "r";
    switch ( yw->_userRobo->_owner )
    {
    case 4: f = "t"; break;
    case 6: f = "g"; break;
    case 3: f = "m"; break;
    default: break;
    }

    auto img = [&](const std::string &n, float x, float y, float w, float h)
    {
        SDL_Surface *s = GFX::Engine.HdImage("data:hdui/" + n + ".png");
        if ( s && w > 0.0f && h > 0.0f )
            GFX::Engine.HudImagePx(s, x * U, (y + TOPHD_DY) * U, w * U, h * U);
    };
    // three pieces: left cap, stretched middle, right cap (units of the mock-up)
    auto three = [&](const std::string &n, float x, float y, float w, float h, float cap)
    {
        w = std::max(w, 2 * cap);
        img(n + "_l", x, y, cap, h);
        img(n + "_m", x + cap - 0.05f, y, w - 2 * cap + 0.1f, h);
        img(n + "_r", x + w - cap, y, cap, h);
    };

    // panel behind the four gauges (pictures with 20 units of margin for the shadow)
    float total = 4 * gw + 3 * TOPHD_GAP;
    three("TOP_" + f + "_pan", tx0 - 40, 6 - 20, total + 80, 98, 60);

    for (int i = 0; i < s_topHdN; i++)
    {
        const TopGaugeHd &g = s_topHd[i];
        float x = tx0 + (gw + TOPHD_GAP) * i;
        static const char *kinds[4] = {"abs", "bat", "mk", "beam"};

        // COOP, the station flies: that battery is only a reserve, with its own icon
        const char *kind = (g.kind == 3 && yw->CoopFlyOn()) ? "res" : kinds[g.kind];
        img("TOP_" + f + "_ico_" + kind + (g.state == 3 ? "_off" : ""), x, 13, 58, 44);
        // as the original (H_E_P): charging = blue up arrow at the top left, discharging = red down arrow at
        // the bottom right (03-11: both in the same spot did not read)
        // bigger than the mock-up (03-11: "tiny, they can hardly be seen")
        if ( g.state == 0 )
            img("TOP_up", x - 6, 6, 29, 29);
        else if ( g.state == 1 )
            img("TOP_dn", x + 35, 30, 29, 29);
        else if ( g.state != 2 )
            img("TOP_x", x + 42, 39, 15, 15);

        // tube: channel, then the second fill (grey = what it could get / will cost) behind the first one
        three("TOP_" + f + "_trg", x + 62, 18, gw - 62, 34, 19);
        float ix = x + 63, iw = gw - 64; // fill 1 unit inside the channel (03-11: border too thick)
        bool second = g.f2 > g.f1 && g.c2 >= 49 && g.c2 <= 57;
        if ( second )
            three(fmt::sprintf("TOP_fil_%d", g.c2), ix, 19, std::max(32.0f, iw * std::min(g.f2, 1.0f)), 32, 16);
        if ( g.f1 > 0.0f && g.c1 >= 49 && g.c1 <= 57 )
        {
            std::string n = fmt::sprintf("TOP_fil_%d", g.c1);
            float w1 = iw * std::min(g.f1, 1.0f);
            if ( second ) // COOP: straight cut where the grey (what the unit costs) starts, not a round end over it
            {
                w1 = std::max(w1, 16.0f);
                img(n + "_l", ix, 19, std::min(16.0f, w1), 32);
                if ( w1 > 16.0f )
                    img(n + "_m", ix + 16 - 0.05f, 19, w1 - 16 + 0.05f, 32);
            }
            else
                three(n, ix, 19, std::max(32.0f, w1), 32, 16);
        }

        // COOP: an enemy hit the station: its battery tube flashes red for a moment (lowering only because
        // it pays for units looked the same, 04-11)
        static const bool testHit = SDL_getenv("UA_TESTROBOHIT") != NULL; // test: for a capture of the flash
        if ( testHit )
            yw->_coopRoboHitTime = yw->_timeStamp ? yw->_timeStamp : 1;
        if ( g.kind == 1 && yw->_coopRoboHitTime && yw->_timeStamp - yw->_coopRoboHitTime < 450 )
        {
            float t = (yw->_timeStamp - yw->_coopRoboHitTime) / 450.0f;
            int a = (int)(190 * (1.0f - t));
            // capsule (round ends like the tube), not a rectangle over it (04-11)
            auto capsule = [&](float x0, float y0, float x1, float y1, uint8_t r, uint8_t gg, uint8_t b, uint8_t al)
            {
                const int K = 12; // points per half circle
                float rad = (y1 - y0) / 2.0f, cy = (y0 + y1) / 2.0f;
                float cl = x0 + rad, cr = std::max(cl, x1 - rad);
                float p[(K + 1) * 4];
                int n = 0;
                for (int k = 0; k <= K; k++) // right end, top to bottom
                {
                    float an = -1.5707963f + 3.1415927f * k / K;
                    p[n++] = (cr + rad * cosf(an)) * U; p[n++] = (cy + TOPHD_DY + rad * sinf(an)) * U;
                }
                for (int k = 0; k <= K; k++) // left end, bottom to top
                {
                    float an = 1.5707963f + 3.1415927f * k / K;
                    p[n++] = (cl + rad * cosf(an)) * U; p[n++] = (cy + TOPHD_DY + rad * sinf(an)) * U;
                }
                GFX::Engine.HudPolyFillPx(p, n / 2, r, gg, b, al);
            };
            // only what is left of the bar, not the empty part of the tube (06-11)
            if ( g.f1 > 0.0f )
                capsule(ix, 19, ix + std::max(32.0f, iw * std::min(g.f1, 1.0f)), 51, 255, 40, 30, a);
        }

        // text: digits and signs, white with a black outline (2 units each side in the picture).
        // COOP: drawn 1:1 from the pictures made at the real pixel size (TOP_ch<N>_*, N = 8..64 px of
        // native screen for the 18 units of the mock-up), on whole native pixels: sharp at any bar size
        const float nat = GFX::Engine.HudNativeScale(); // native px per interface px
        const int N = std::min(64, std::max(8, (int)lroundf(TOPHD_TXT * U * nat)));
        const float kN = N / TOPHD_TXT; // native px per unit in those pictures
        const float swU = std::max(1, (int)lroundf(2.5f * N / 18.0f)) / kN; // outline, units
        float tx = x + 74;
        char prev = 0;
        for (char c : g.txt)
        {
            if ( c == ' ' && prev == ' ' )
                continue;
            prev = c;
            SDL_Surface *s = GFX::Engine.HdTopChar(N, (uint8_t)c);
            if ( s )
            {
                float X = roundf((tx - swU) * U * nat), Y = roundf((35 + TOPHD_DY) * U * nat - s->h / 2.0f);
                GFX::Engine.HudImagePx(s, X / nat, Y / nat, s->w / nat, s->h / nat);
                tx += s->w / kN - swU; // one outline of gap: the glyphs fill their advance (ERASDEMI), «%» sat on the «0» (04-11)
                continue;
            }
            s = GFX::Engine.HdTopChar(0, (uint8_t)c);
            if ( !s )
                continue;
            float w = s->w / 4.0f, h = s->h / 4.0f;
            GFX::Engine.HudImagePx(s, (tx - 2) * U, (35 + TOPHD_DY - h / 2) * U, w * U, h * U);
            tx += w - 4;
        }
    }
}




///////// down panel /////////
GuiList gui_lstvw;

bzd bzda;

////////////////////////////////////////
////////////////////////////////////////





void NC_STACK_ypaworld::sb_0x4c87fc(const std::string &a2, GuiBase *lstvw)
{
    GuiWinOpen(&lstvw2);
    GuiWinToFront(&lstvw2);

    dword_5BAF98 = a2;
    dword_5BAFAC = lstvw;
    dword_5BAF9C = 3;
}

void NC_STACK_ypaworld::sub_449DE8(const std::string &a2)
{
    if ( !_isNetGame )
    {
        sb_0x4c87fc( Locale::Text::Advanced(Locale::ADV_RLYHELP) , &exit_menu);

        dword_5C8B78 = 13;

        _helpURL.clear();
        _helpSavedURL = a2;
    }
}


void create_squad_man(NC_STACK_ypaworld *yw)
{
    auto &fnt0 = yw->_guiTiles[0]->map;
    auto &fnt24 = yw->_guiTiles[24]->map;
    auto &fnt28 = yw->_guiTiles[28]->map;

    int f0c32_w = fnt0[32].w;
    int v6 = f0c32_w + fnt0[123].w;

    int v9 = yw->_fontBorderH + yw->_fontH;
    int v10 = yw->_fontBorderH;

    int v8 = f0c32_w + v6 + 5 * fnt24[49].w;
    int v11 = 4 * fnt0[65].w + v8 + fnt28[97].w + f0c32_w + 8;

    GuiList::tInit args;
    args.title = Locale::Text::WinName(Locale::WINNAME_FINDER);
    args.resizeable = true;
    args.numEntries = 0;
    args.shownEntries = 12;
    args.firstShownEntry = 0;
    args.selectedEntry = 0;
    args.maxShownEntries = 24;
    args.minShownEntries = 3;
    args.withIcon = false;
    args.entryHeight = yw->_fontH;
    args.entryWidth = v11;
    args.minEntryWidth = v11;
    args.maxEntryWidth = 32000;
    args.enabled = true;
    args.upperVborder = v10;
    args.lowerVborder = v9;
    args.closeChar = 73;

    if ( squadron_manager.Init(yw, args) )
    {
        squadron_manager.field_2CC = fnt28[65].w;
        squadron_manager.field_2D0 = fnt28[64].w + fnt28[97].w + yw->_fontBorderW;
        squadron_manager.field_2D8 = v8;
        squadron_manager.field_2DC = v6;
        squadron_manager.field_2D4 = fnt28[64].w + squadron_manager.field_2CC + squadron_manager.field_2D0;
    }
}



void sub_4C3A54(NC_STACK_ypaworld *yw)
{
    if ( yw->_userUnit )
    {
        if ( yw->_userUnit == yw->_userRobo || yw->_playerInHSGun )
        {
            bzda.field_1CC = 0x29;

            if ( bzda.field_8E0 )
            {
                bzda.field_1CC = 0x2B;

                // COOP: also while the copilot waits for its new squad (or the list would close)
                if ( yw->_activeCmdrRemapIndex != -1 || yw->_coopSquadsPending > 0 || yw->_cmdrIdToSelect != -1 )
                    bzda.field_1CC = 0x2F;
            }

            if ( bzda.field_8E4 )
                bzda.field_1CC |= 0x10;

            bzda.field_1D4 = 1;
        }
        else
        {
            bzda.field_1D4 = 1;
            bzda.field_1CC = 41;
        }

        if ( yw->_userRobo->_status == BACT_STATUS_DEAD )
            bzda.field_1CC = 0;
    }
    else
    {
        bzda.field_1D4 = 0;
        bzda.field_1CC = 0;
    }

    bzda.field_1D0 &= bzda.field_1CC;
    bzda.field_1D8 &= bzda.field_1D4;

    if ( !bzda.field_1D0 )
        bzda.field_1D0 = bzda.field_1CC & 1;
}

void sb_0x451034__sub8(NC_STACK_ypaworld *yw)
{
    up_panel = energPanel();

    TileMap *f30 = yw->_guiTiles[30];

    up_panel.field_1CC = f30->h;
    up_panel.field_1DC = f30->map[65].w;
    up_panel.flags = 0;
    up_panel.field_1D0 = up_panel.field_1DC + f30->map[84].w;
    up_panel.buttons.resize(4);


    // COOP: gfx.barscale -> the bar is laid out for a narrower screen, drawn on
    // its own surface and stretched; the click boxes are in screen pixels
    s_barScale = GFX::Engine.BarScale();
    s_barW = (int)(yw->_screenSize.x / s_barScale);

    int v8 = s_barW - 4 * (up_panel.field_1DC + f30->map[84].w);

    up_panel.field_1D8 = v8 / 4;
    up_panel.field_1D4 = v8 / 8;
    up_panel.field_1E0 = 2;
    up_panel.field_1E4 = up_panel.field_1D0 - up_panel.field_1DC - 4;

    up_panel.x = 0;
    up_panel.y = 0;
    up_panel.w = yw->_screenSize.x;
    up_panel.h = up_panel.field_1CC * s_barScale;

    for (int i = 0; i < 4; i++)
        up_panel.buttons[i] = ButtonBox((up_panel.field_1D4 + (up_panel.field_1D0 + up_panel.field_1D8) * i) * s_barScale,    0,
                                        up_panel.field_1D0 * s_barScale,   up_panel.h);

    if ( GFX::Engine.Remaster() ) // COOP: the HD bar (yw_DrawTopBarHd) is bigger: whole gauges are clickable
    {
        float U, tx0, gw;
        yw_TopHdLayout(yw->_screenSize.x, yw->_screenSize.y, U, tx0, gw);
        up_panel.h = (int)(66 * U + 0.5f);
        for (int i = 0; i < 4; i++)
            up_panel.buttons[i] = ButtonBox((tx0 + (gw + TOPHD_GAP) * i) * U, 0, gw * U, up_panel.h);
    }

    // COOP: windows (map, Squadron Manager, lists) start below the bar, whatever its size
    yw->_upScreenBorder = std::max((int)yw->_upScreenBorder, (int)up_panel.h);

    up_panel.cmdCommands.reserve(512);

    Input::Engine.AddClickBoxFront(&up_panel);
}


Common::Point sub_4F681C(vec2d in)
{
    if ( robo_map.field_1E8 & 0x100 )
    {
        float a1a = in.x - robo_map.field_1D8;
        float a2a = in.y - robo_map.field_1DC;

        in.x = robo_map.field_1D8 + robo_map.field_264 * a1a + flt_5164F4 * a2a;
        in.y = robo_map.field_1DC + flt_516504 * a1a + flt_51650C * a2a;
    }

    return Common::Point( robo_map.field_200 + dround(in.x / robo_map.field_1E0) - robo_map.field_1F0
                        , robo_map.field_204 + dround(-in.y / robo_map.field_1E4) - robo_map.field_1F4 );
}

// COOP: the name of this player (me) or of the other one. Both play the same
// owner, so netPlayers[bact->_owner] does not tell who is in a unit.
static const std::string &yw_coopPlayerName(NC_STACK_ypaworld *yw, bool me)
{
    static const std::string empty;
    UserData *usr = yw->_GameShell;

    if ( me )
    {
        static std::string mine; // COOP4: the copilots share netPlayers[0]
        mine = yw->CoopMyName();
        return mine;
    }

    for (size_t i = 0; i < usr->netPlayers.size(); i++)
    {
        if ( i != usr->netPlayerOwner && !usr->netPlayers[i].Name.empty() )
            return usr->netPlayers[i].Name;
    }
    return empty;
}

static bool yw_coopMarkColorAll(NC_STACK_ypaworld *yw, NC_STACK_ypabact *b, SDL_Color &c);

// COOP4: name of the player in a unit (from the host's roster; with 2 players as before)
static std::string yw_coopNameIn(NC_STACK_ypaworld *yw, NC_STACK_ypabact *bact, bool me)
{
    int s = yw->CoopPlayerIn(bact);
    if ( s >= 0 && s < NC_STACK_ypaworld::COOP_MAXPLAYERS && !yw->_coopRoster[s].empty() )
        return yw->_coopRoster[s];
    return yw_coopPlayerName(yw, me);
}

// COOP4: colour of the mark of the player in a unit: per player with more than 2, else our side's (as before)
static SDL_Color yw_coopColorIn(NC_STACK_ypaworld *yw, NC_STACK_ypabact *bact)
{
    if ( yw->CoopPlayerColors() )
    {
        int s = yw->CoopPlayerIn(bact);
        if ( s >= 0 )
            return NC_STACK_ypaworld::CoopPlayerColor(s);
    }
    return yw->GetColor(bact->_owner);
}

// COOP: the units of our side another player is in (UAMSG_VIEWER / driving)
template <typename F>
static void yw_coopForOtherPlayerUnits(NC_STACK_ypaworld *yw, F f)
{
    if ( !yw->_isCoop || !yw->_isNetGame || !yw->_userRobo )
        return;

    auto check = [&](NC_STACK_ypabact *b)
    {
        if ( (b->_status_flg & BACT_STFLAG_ISVIEW) && b != yw->_userUnit && b->_status != BACT_STATUS_DEAD
             && b->_owner == yw->_userRobo->_owner )
            f(b);
    };

    for ( NC_STACK_ypabact *station : yw->_unitsList )
    {
        check(station);

        for ( NC_STACK_ypabact *comm : station->_kidList )
        {
            check(comm);

            for ( NC_STACK_ypabact *unit : comm->_kidList )
                check(unit);
        }
    }
}

static bool s_mapLineSoft = false; // COOP: heading lines of the units on the map, thin and faint as in Classic

void sub_4F68FC(float a3, float a4, float a5, float a6, SDL_Color a7)
{
    if ( GFX::Engine.Remaster() && GFX::Engine.HasHudLayer() && s_scrHalfW > 0 ) // COOP: smooth, on the native layer
    {
        Common::Point p1 = sub_4F681C({a3, a4}), p2 = sub_4F681C({a5, a6});
        const bool hadClip = GFX::Engine.HudClipOn(); // inside the map: keep its clip (the power tabs went outside)
        if ( !hadClip )
            GFX::Engine.SetHudClipFromRaster();
        const float lw = s_mapLineSoft ? 0.9f : 1.3f;
        GFX::Engine.HudLinePx(p1.x + s_scrHalfW, p1.y + s_scrHalfH, p2.x + s_scrHalfW, p2.y + s_scrHalfH, 0, 0, 0, 0, 0, lw, s_mapLineSoft ? 50 : 150);
        GFX::Engine.HudLinePx(p1.x + s_scrHalfW, p1.y + s_scrHalfH, p2.x + s_scrHalfW, p2.y + s_scrHalfH, 1, a7.r, a7.g, a7.b, s_mapLineSoft ? 130 : 240, lw, 0);
        if ( !hadClip )
            GFX::Engine.ClearHudClip();
        return;
    }
    GFX::Engine.raster_func217(a7);
    GFX::Engine.raster_func201( Common::Line( sub_4F681C({a3, a4}), sub_4F681C({a5, a6}) )  );
}


void sub_4F6980(CmdStream *cur, float a1, float a2, char a3, int a4, int a5)
{
    Common::Point tmp = sub_4F681C( {a1, a2} );

    int v7 = tmp.x - a4 / 2 - robo_map.field_200;
    int v8 = tmp.y - a5 / 2 - robo_map.field_204;
    int v9 = v7 + a4;
    int v10 = v8 + a5;

    if ( v7 < robo_map.field_1F8 && v8 < robo_map.field_1FC && v9 > 0 && v10 > 0 )
    {
        int v11;

        if ( v7 >= 0 )
        {
            v11 = 0;
        }
        else
        {
            v11 = -v7;
            v7 = 0;
        }

        int v33;

        if ( v8 >= 0 )
        {
            v33 = 0;
        }
        else
        {
            v33 = -v8;
            v8 = 0;
        }

        int v34;

        if ( v9 <= robo_map.field_1F8 )
            v34 = 0;
        else
            v34 = robo_map.field_1F8 - v7;

        int v35;

        if ( v10 <= robo_map.field_1FC )
            v35 = 0;
        else
            v35 = robo_map.field_1FC - v8;

        FontUA::set_center_xpos(cur, robo_map.field_200 + v7);
        FontUA::set_center_ypos(cur, robo_map.field_204 + v8);

        if ( v33 )
        {
            FontUA::set_yoff(cur, v33);
        }
        else if ( v35 )
        {
            FontUA::set_yheight(cur, v35);
        }

        if ( v11 )
        {
            FontUA::set_xoff(cur, v11);
        }
        else if ( v34 )
        {
            FontUA::set_xwidth(cur, v34);
        }

        FontUA::store_u8(cur, a3);
    }
}

void sub_4F72E8(NC_STACK_ypaworld *yw, NC_STACK_ypabact *bact)
{
    if ( bact != yw->_userRobo && bact->_host_station != bact->_parent && bact->_parent )
    {
        SDL_Color clr;
        NC_STACK_ypabact *bct;

        if ( bact->_secndTtype == BACT_TGT_TYPE_UNIT )
        {
            clr = yw->GetColor(10);
            bct = bact->_secndT.pbact;
        }
        else
        {
            if ( !bact->_parent )
                return;

            clr = yw->GetColor(11);
            bct = bact->_parent;
        }

        sub_4F68FC(bact->_position.x, bact->_position.z, bct->_position.x, bct->_position.z, clr);
        return;
    }

    if ( bact->_secndTtype == BACT_TGT_TYPE_UNIT )
    {
        NC_STACK_ypabact *bct = bact->_secndT.pbact;

        sub_4F68FC(bact->_position.x, bact->_position.z, bct->_position.x, bct->_position.z,  yw->GetColor(10));
        return;
    }

    if ( bact->_secndTtype == BACT_TGT_TYPE_CELL )
    {
        sub_4F68FC(bact->_position.x, bact->_position.z, bact->_sencdTpos.x, bact->_sencdTpos.z, yw->GetColor(10));
    }
    else
    {
        if ( bact->_primTtype == BACT_TGT_TYPE_CELL )
        {
            sub_4F68FC(bact->_position.x, bact->_position.z, bact->_primTpos.x, bact->_primTpos.z, yw->GetColor(9));
        }
        else if ( bact->_primTtype == BACT_TGT_TYPE_UNIT )
        {
            sub_4F68FC(bact->_position.x, bact->_position.z, bact->_primT.pbact->_position.x, bact->_primT.pbact->_position.z, yw->GetColor(9));
        }

        if ( bact->_status_flg & BACT_STFLAG_WAYPOINT )
        {
            if ( bact->_status_flg & BACT_STFLAG_WAYPOINTCCL )
            {
                SDL_Color clr = yw->GetColor(9);

                for (int i = 1; i < bact->_waypoints_count; i++)
                    sub_4F68FC(bact->_waypoints[i - 1].x, bact->_waypoints[i - 1].z, bact->_waypoints[i].x, bact->_waypoints[i].z, clr);

                sub_4F68FC(bact->_waypoints[bact->_waypoints_count - 1].x, bact->_waypoints[bact->_waypoints_count - 1].z, bact->_waypoints[0].x, bact->_waypoints[0].z, clr);
            }
            else if ( bact->_waypoints_count > 0 )
            {
                SDL_Color clr = yw->GetColor(9);

                for (int i = bact->_current_waypoint; i < bact->_waypoints_count - 1; i++)
                    sub_4F68FC(bact->_waypoints[i].x, bact->_waypoints[i].z, bact->_waypoints[i + 1].x, bact->_waypoints[i + 1].z, clr);
            }
        }
    }
}

void  sb_0x4f8f64__sub1__sub0(NC_STACK_ypaworld *yw)
{
    for( NC_STACK_ypabact* &bact : yw->_unitsList )
    {
        if ( bact->_bact_type == BACT_TYPES_ROBO && bact != yw->_userRobo )
        {
            NC_STACK_yparobo *robo = dynamic_cast<NC_STACK_yparobo *>(bact);

            for (int i = 0; i < 8; i++)
            {
                int v10 = 0;

                switch ( i )
                {
                case 0:
                    if ( robo->_roboRadarValue > 0 )
                        v10 = robo->_roboRadarCellID;
                    break;

                case 1:
                    if ( robo->_roboSafetyValue > 0 )
                        v10 = robo->_roboSafetyCellID;
                    break;

                case 2:
                    if ( robo->_roboPowerValue > 0 )
                        v10 = robo->_roboPowerCellID;
                    break;

                case 3:
                    if ( robo->_roboEnemyValue > 0 )
                        v10 = robo->_roboEnemyCellID;
                    break;

                case 4:
                    if ( robo->_roboConqValue > 0 )
                        v10 = robo->_roboConqCellID;
                    break;

                case 5:
                    if ( robo->_roboPositionValue > 0 )
                        v10 = robo->_roboPositionCellID;
                    break;

                case 6:
                    if ( robo->_roboExploreValue > 0 )
                        v10 = robo->_roboExploreCellID;
                    break;

                case 7:
                    if ( robo->_roboDangerValue > 0 )
                        v10 = robo->_roboDangerCellID;
                    break;

                default:
                    break;
                }

                if ( v10 )
                {
                    vec2d secC = World::SectorIDToCenterPos2( {v10 % yw->_mapSize.x, v10 / yw->_mapSize.x} );

                    sub_4F68FC(bact->_position.x, bact->_position.z, secC.x, secC.y, yw->GetColor(i));
                }
            }


            if ( robo->_roboBuildingDuty )
            {
                vec2d secC = World::SectorIDToCenterPos2( {robo->_roboBuildingCellID % yw->_mapSize.x, robo->_roboBuildingCellID / yw->_mapSize.x} );

                if ( (yw->_timeStamp / 300) & 1 )
                    sub_4F68FC(bact->_position.x, bact->_position.z, secC.x, secC.y, yw->GetColor(0));
            }

            if ( robo->_roboVehicleDuty )
            {
                vec2d secC = World::SectorIDToCenterPos2( {robo->_roboVehicleCellID % yw->_mapSize.x, robo->_roboVehicleCellID / yw->_mapSize.x} );

                if ( (yw->_timeStamp / 300) & 1 )
                {
                    sub_4F68FC(bact->_position.x, bact->_position.z, secC.x, secC.y, yw->GetColor(7));
                }
            }
        }
    }
}

void sb_0x4f8f64__sub1(NC_STACK_ypaworld *yw)
{
    if ( robo_map.field_1E8 & 0x100 )
    {
        if ( yw->_userRobo != yw->_userUnit && yw->_userUnit->_parent )
        {
            sub_4F68FC(yw->_userUnit->_position.x, yw->_userUnit->_position.z, yw->_userUnit->_parent->_position.x, yw->_userUnit->_parent->_position.z, yw->GetColor(11));

            if ( yw->_userUnit->IsParentMyRobo() )
            {
                int v7 = 0;
                float a5, a6;

                if ( yw->_userUnit->_primTtype == BACT_TGT_TYPE_CELL )
                {
                    a5 = yw->_userUnit->_primTpos.x;
                    a6 = yw->_userUnit->_primTpos.z;
                    v7 = 1;
                }
                else if ( yw->_userUnit->_primTtype == BACT_TGT_TYPE_UNIT )
                {
                    a5 = yw->_userUnit->_primT.pbact->_position.x;
                    a6 = yw->_userUnit->_primT.pbact->_position.z;
                    v7 = 1;
                }

                if ( v7 )
                    sub_4F68FC(yw->_userUnit->_position.x, yw->_userUnit->_position.z, a5, a6, yw->GetColor(9));
            }
        }
    }
    else
    {
        // COOP: the Host Station flies there (lobby option): line and cross
        NC_STACK_yparobo *flyRobo = yw->CoopFlyOn() ? dynamic_cast<NC_STACK_yparobo *>(yw->_userRobo) : NULL;
        if ( flyRobo && flyRobo->_coopFlying && flyRobo->_status != BACT_STATUS_DEAD )
        {
            const vec3d &to = flyRobo->_coopFlyTarget;
            const float L = 260.0;
            sub_4F68FC(flyRobo->_position.x, flyRobo->_position.z, to.x, to.z, yw->GetColor(9));
            sub_4F68FC(to.x - L, to.z - L, to.x + L, to.z + L, yw->GetColor(9));
            sub_4F68FC(to.x - L, to.z + L, to.x + L, to.z - L, yw->GetColor(9));
        }

        if ( robo_map.field_1EC & 4 )
        {
            for (NC_STACK_ypabact* const comm: yw->_cmdrsRemap)
            {
                if (comm->_status != BACT_STATUS_DEAD)
                    sub_4F72E8(yw, comm);

                for( NC_STACK_ypabact* &kid : comm->_kidList )
                {
                    if ( kid->_status != BACT_STATUS_DEAD )
                        sub_4F72E8(yw, kid);
                }
            }
        }
        else
        {
            if ( yw->_activeCmdrRemapIndex != -1 )
            {
                NC_STACK_ypabact *tmp = yw->_cmdrsRemap[yw->_activeCmdrRemapIndex];

                if ( tmp->_status != BACT_STATUS_DEAD )
                    sub_4F72E8(yw, tmp);
            }
        }

        if ( yw->_userUnit )
        {
            sub_4F68FC(yw->_userUnit->_position.x, 0.0, yw->_userUnit->_position.x, -yw->_mapLength.y, yw->GetColor(13));
            sub_4F68FC(0.0, yw->_userUnit->_position.z, yw->_mapLength.x, yw->_userUnit->_position.z, yw->GetColor(13));
        }

        if ( robo_map.field_1E8 & 0x200 )
        {
            int wh = yw->_screenSize.x / 2;
            int hh = yw->_screenSize.y / 2;

            GFX::Engine.raster_func217( yw->GetColor(12) );
            
            GFX::Engine.raster_func201( {dword_516510 - wh,
                                         dword_516514 - hh,
                                         dword_516518 - wh,
                                         dword_516514 - hh} );
            GFX::Engine.raster_func201( {dword_516518 - wh,
                                         dword_516514 - hh,
                                         dword_516518 - wh,
                                         dword_51651C - hh} );
            GFX::Engine.raster_func201( {dword_516518 - wh,
                                         dword_51651C - hh,
                                         dword_516510 - wh,
                                         dword_51651C - hh} );
            GFX::Engine.raster_func201( {dword_516510 - wh,
                                         dword_51651C - hh,
                                         dword_516510 - wh,
                                         dword_516514 - hh} );
        }
    }

    // COOP 07-12 (GitHub issue #2): pings, in the colour of the player who made them: a fixed diamond and a square
    // that keeps opening out
    for (const NC_STACK_ypaworld::TCoopPing &p : yw->_coopPings)
    {
        const uint32_t age = SDL_GetTicks() - p.at;
        const SDL_Color c = NC_STACK_ypaworld::CoopPlayerColor(p.slot);
        const float D = 350.0;
        sub_4F68FC(p.x - D, p.z, p.x, p.z + D, c);
        sub_4F68FC(p.x, p.z + D, p.x + D, p.z, c);
        sub_4F68FC(p.x + D, p.z, p.x, p.z - D, c);
        sub_4F68FC(p.x, p.z - D, p.x - D, p.z, c);
        // (UA_TESTPING=...,mid: the pulse frozen half way, for screenshots)
        static const bool midTest = SDL_getenv("UA_TESTPING") && strstr(SDL_getenv("UA_TESTPING"), "mid");
        const float R = midTest ? 650.0f : 250.0 + 900.0 * (float)(age % 1000) / 1000.0;
        sub_4F68FC(p.x - R, p.z - R, p.x + R, p.z - R, c);
        sub_4F68FC(p.x + R, p.z - R, p.x + R, p.z + R, c);
        sub_4F68FC(p.x + R, p.z + R, p.x - R, p.z + R, c);
        sub_4F68FC(p.x - R, p.z + R, p.x - R, p.z - R, c);
    }

    if ( yw->_showDebugMode )
        sb_0x4f8f64__sub1__sub0(yw);
}


void sb_0x4f8f64__sub2__sub0(CmdStream *cur, float a1, float a2, char a3, int a4, int a5)
{
    Common::Point tmp = sub_4F681C( {a1, a2} );

    int v8 = tmp.x - a4 / 2 - robo_map.field_200;
    int v9 = tmp.y - a4 / 2 - robo_map.field_204;
    int v10 = v8 + a4;
    int v11 = v9 + a5;

    if ( v8 < robo_map.field_1F8 && v9 < robo_map.field_1FC && v10 > 0 && v11 > 0 )
    {
        int v31;
        if ( v8 >= 0 )
        {
            v31 = 0;
        }
        else
        {
            v31 = -v8;
            v8 = 0;
        }

        int v12;
        if ( v9 >= 0 )
        {
            v12 = 0;
        }
        else
        {
            v12 = -v9;
            v9 = 0;
        }

        int v30;
        if ( v10 <= robo_map.field_1F8 )
            v30 = 0;
        else
            v30 = robo_map.field_1F8 - v8;

        int v32;
        if ( v11 <= robo_map.field_1FC )
            v32 = a5;
        else
            v32 = robo_map.field_1FC - v9;

        FontUA::set_center_xpos(cur, robo_map.field_200 + v8);
        FontUA::set_center_ypos(cur, robo_map.field_204 + v9);


        if ( v12 )
            FontUA::set_yoff(cur, v12);

        if ( v32 )
            FontUA::set_yheight(cur, v32);

        if ( v31 )
        {
            FontUA::set_xoff(cur, v31);
        }
        else if ( v30 )
        {
            FontUA::set_xwidth(cur, v30);
        }

        FontUA::store_u8(cur, a3);
    }
}


void sb_0x4f8f64__sub2(NC_STACK_ypaworld *yw, CmdStream *cur)
{
    int a4 = 0, v4 = 0;  // COOP: initialized (read uninitialized on some paths: garbage at -O0 too)

    switch ( robo_map.field_1EE )
    {
    case 0:
        v4 = 16;
        a4 = 4;
        break;

    case 1:
        v4 = 17;
        a4 = 8;
        break;

    case 2:
        v4 = 18;
        a4 = 16;
        break;

    case 3:
        v4 = 19;
        a4 = 32;
        break;

    case 4:
        v4 = 20;
        a4 = 64;
        break;

    default:
        break;
    }

    if ( a4 >= 8 )
    {
        if ( robo_map.field_1EC & 1 )
        {
            FontUA::select_tileset(cur, v4);

            const bool powHd = yw_TopHdOn() && s_mapHd.on && !(robo_map.field_1E8 & 0x100); // COOP: yw_MapPowerHd
            s_powHd.clear();
            s_powHdS = a4;

            for ( const auto &ps : yw->_powerStations )
            {
                if ( ps.second.pCell )
                {
                    if ( ps.second.pCell->IsCanSee(yw->_userRobo->_owner) )
                    {
                        if ( ps.second.EffectivePower > 0 )
                        {
                            int v9 = 0;
                            
                            vec2d tmp = World::SectorIDToCenterPos2(ps.second.CellId);

                            if ( ps.second.EffectivePower <= 32)
                                v9 = 0x80;
                            else if ( ps.second.EffectivePower <= 64)
                                v9 = 0x81;
                            else if ( ps.second.EffectivePower <= 96)
                                v9 = 0x82;
                            else if ( ps.second.EffectivePower <= 128)
                                v9 = 0x83;
                            else if ( ps.second.EffectivePower <= 160)
                                v9 = 0x84;
                            else if ( ps.second.EffectivePower <= 192)
                                v9 = 0x85;
                            else if ( ps.second.EffectivePower <= 224)
                                v9 = 0x86;
                            else if ( ps.second.EffectivePower <= 256)
                                v9 = 0x87;

                            sub_4F6980(cur, tmp.x, tmp.y, 0x89, a4, a4);
                            if ( powHd )
                            {
                                Common::Point sp = sub_4F681C(tmp);
                                s_powHd.push_back({(float)(sp.x - a4 / 2 + s_scrHalfW), (float)(sp.y - a4 / 2 + s_scrHalfH),
                                                   ps.second.Power, ps.second.EffectivePower});
                            }
                            else
                                sb_0x4f8f64__sub2__sub0(cur, tmp.x, tmp.y, v9, a4, a4 / 8);
                        }
                    }
                }
            }

            for ( const TMapGem &gem : yw->_techUpgrades )
            {
                cellArea &cell = yw->SectorAt(gem.CellId);
                if ( cell.IsCanSee(yw->_userRobo->_owner) )
                {
                    int v13 = 1;

                    if ( cell.PurposeType == cellArea::PT_TECHUPGRADE )
                    {
                        if ( yw->_timeStamp / 300 & 1 )
                            v13 = 0;
                    }

                    if ( v13 )
                    {
                        vec2d tmp = World::SectorIDToCenterPos2( gem.CellId );
                        sub_4F6980(cur, tmp.x, tmp.y, 0x88, a4, a4);
                    }
                }
            }

            for ( const TMapGate &gate : yw->_levelInfo.Gates )
            {
                if ( gate.PCell->PurposeType == cellArea::PT_GATECLOSED )
                {
                    if ( gate.PCell->IsCanSee(yw->_userRobo->_owner) )
                    {
                        vec2d tmp = World::SectorIDToCenterPos2( gate.CellId );
                        sub_4F6980(cur, tmp.x, tmp.y, 0x93, a4, a4);
                    }

                    for ( const TMapKeySector &ks : gate.KeySectors )
                    {
                        if ( ks.PCell )
                        {
                            if ( ks.PCell->IsCanSee(yw->_userRobo->_owner) )
                            {
                                if ( ks.PCell->owner == yw->_userRobo->_owner || yw->_timeStamp / 300 & 1 )
                                {
                                    vec2d tmp = World::SectorIDToCenterPos2( ks.CellId );
                                    sub_4F6980(cur, tmp.x, tmp.y, 0x8A, a4, a4);
                                }
                            }
                        }
                    }
                }
                else if ( gate.PCell->PurposeType == cellArea::PT_GATEOPENED )
                {
                    if ( gate.PCell->IsCanSee(yw->_userRobo->_owner) )
                    {
                        if ( yw->_timeStamp / 300 & 1 )
                        {
                            vec2d tmp = World::SectorIDToCenterPos2( gate.CellId );
                            sub_4F6980(cur, tmp.x, tmp.y, 0x94, a4, a4);
                        }
                    }
                }
            }

            for (const TMapSuperItem &sitem : yw->_levelInfo.SuperItems)
            {
                int v29 = 0;
                int v61 = 0;

                if ( sitem.Type == TMapSuperItem::TYPE_BOMB )
                {
                    v29 = 0x8E;

                    if ( sitem.State == TMapSuperItem::STATE_INACTIVE )
                        v61 = 0x8B;
                    else if ( sitem.State == TMapSuperItem::STATE_ACTIVE ||
                              sitem.State == TMapSuperItem::STATE_STOPPED )
                        v61 = 0x8C;
                    else if ( sitem.State == TMapSuperItem::STATE_TRIGGED )
                        v61 = 0x8D;
                }
                else if ( sitem.Type == TMapSuperItem::TYPE_WAVE )
                {
                    v29 = 0x92;

                    if ( sitem.State == TMapSuperItem::STATE_INACTIVE )
                        v61 = 0x8F;
                    else if ( sitem.State == TMapSuperItem::STATE_ACTIVE ||
                              sitem.State == TMapSuperItem::STATE_STOPPED )
                        v61 = 0x90;
                    else if ( sitem.State == TMapSuperItem::STATE_TRIGGED )
                        v61 = 0x91;
                }

                if ( v61 )
                {
                    int v34 = 0;

                    if ( sitem.PCell->IsCanSee(yw->_userRobo->_owner) )
                    {
                        if ( sitem.PCell->owner == yw->_userRobo->_owner || yw->_timeStamp / 300 & 1 )
                            v34 = 1;
                    }

                    if ( v34 )
                    {
                        vec2d tmp = World::SectorIDToCenterPos2( sitem.CellId );
                        sub_4F6980(cur, tmp.x, tmp.y, v61, a4, a4);
                    }

                    if ( v29 )
                    {
                        for ( const TMapKeySector &ks : sitem.KeySectors )
                        {
                            if ( ks.PCell )
                            {
                                if ( ks.PCell->IsCanSee(yw->_userRobo->_owner) )
                                {
                                    if ( ks.PCell->owner == yw->_userRobo->_owner || yw->_timeStamp / 500 & 1 )
                                    {
                                        vec2d tmp = World::SectorIDToCenterPos2( ks.CellId );
                                        sub_4F6980(cur, tmp.x, tmp.y, v61, a4, a4);
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}

void sub_4F6DFC(NC_STACK_ypaworld *yw, CmdStream *cur, int height, int width, NC_STACK_ypabact *bact, int a6)
{
    if ( bact->_status != BACT_STATUS_DEAD && !bact->IsHiddenFor( yw->GetPlayerOwner() ) )
    {
        int v8 = 0;  // COOP: initialized (read uninitialized on some paths: garbage at -O0 too)

        if ( a6 )
        {
            if ( bact->_bact_type == BACT_TYPES_MISSLE )
                v8 = bact->_owner + 1;
            else
                v8 = yw->_vhclProtos[bact->_vehicleID].type_icon;
        }
        else
        {
            switch ( bact->_bact_type )
            {
            case BACT_TYPES_BACT:
                v8 = bact->_owner + 9;
                break;

            case BACT_TYPES_ROBO:
                switch ( robo_map.field_1EE )
                {
                case 0:
                case 1:
                    v8 = bact->_owner + 0x30;
                    break;

                case 2:
                    v8 = bact->_owner + 0x28;
                    break;

                case 3:
                    v8 = bact->_owner + 0x20;
                    break;

                case 4:
                    v8 = bact->_owner + 0x18;
                    break;
                }
                break;

            case BACT_TYPES_MISSLE:
                v8 = bact->_owner + 1;
                break;

            case BACT_TYPES_TANK:
            case BACT_TYPES_CAR:
                v8 = bact->_owner + 0x19;
                break;

            case BACT_TYPES_FLYER:
                v8 = bact->_owner + 0x11;
                break;

            case BACT_TYPES_UFO:
                v8 = bact->_owner + 0x21;
                break;

            case BACT_TYPES_GUN:
                v8 = bact->_owner + 0x29;
                break;

            default:
                v8 = 0x41;
                break;
            }
        }

        sub_4F6980(cur, bact->_position.x, bact->_position.z, v8, height, width);

        if ( bact->_bact_type == BACT_TYPES_ROBO && yw_TopHdOn() && s_mapHd.on && bact->_energy_max > 0 )
        {
            vec2d p = yw_MapScreenPt(bact->_position.x, bact->_position.z);
            float f = (float)bact->_energy / bact->_energy_max;
            static const float zk[5] = {0.4f, 0.5f, 0.65f, 0.8f, 1.0f}; // the station icon shrinks with the zoom
            const float k = zk[std::min(4, std::max(0, (int)robo_map.field_1EE))];
            s_roboLifeHd.push_back({(float)p.x, (float)p.y + height * k / 2.0f + 2 * GFX::Engine.HudUnitPx(), width * k, f < 0 ? 0 : (f > 1 ? 1 : f)});
        }

        if ( bact->_bact_type != BACT_TYPES_MISSLE && robo_map.field_1EE > 2 )
        {
            SDL_Color clr = yw->GetColor(bact->_owner);

            int v31 = 0;
            float v33, v35;

            float v21;
            float v22;
            float v23;
            float v24;
            float v25;

            if ( bact == yw->_userRobo )
            {
                v33 = bact->_viewer_rotation.m02;
                v35 = bact->_viewer_rotation.m22;

                if ( bact == yw->_userUnit )
                {
                    v21 = -380.0;
                    v22 = 380.0;

                    v23 = -300.0;
                    v24 = 600.0;
                    v25 = -300.0;

                    v31 = 1;

                    clr = yw->GetColor(13);
                }
                else
                {
                    v21 = -85.0;
                    v22 = 85.0;

                    v23 = 0.0;
                    v24 = 700.0;
                    v25 = 0.0;
                }
            }
            else if ( bact == yw->_userUnit )
            {
                v33 = yw->_viewerRotation.m02;
                v35 = yw->_viewerRotation.m22;

                v21 = -190.0;
                v22 = 190.0;

                v23 = -200.0;
                v24 = 400.0;
                v25 = -200.0;

                v31 = 1;

                clr = yw->GetColor(13);
            }
            else
            {
                v33 = bact->_rotation.m02;
                v35 = bact->_rotation.m22;

                v21 = -40.0;
                v22 = 40.0;

                v23 = 0.0;
                v24 = 350.0;
                v25 = 0.0;
            }

            float v30 = sqrt(POW2(v33) + POW2(v35));
            float v34, v36;

            if ( v30 <= 0.0 )
            {
                v36 = 1.0;
                v34 = 0.0;
            }
            else
            {
                v34 = v33 / v30;
                v36 = v35 / v30;
            }

            float v14 = -v34;

            float a3 = v36 * v21 + v14 * v23 + bact->_position.x;
            float v28 = v34 * v21 + v36 * v23 + bact->_position.z;
            float v16 = v36 * 0.0 + v14 * v24 + bact->_position.x;
            float v15 = v34 * 0.0 + v36 * v24 + bact->_position.z;

            s_mapLineSoft = !v31; // 03-11: the heading read more than the unit itself (not your view triangle)
            sub_4F68FC(a3, v28, v16, v15, clr);

            float v27 = v36 * v22 + v14 * v25 + bact->_position.x;
            float v29 = v34 * v22 + v36 * v25 + bact->_position.z;

            sub_4F68FC(v27, v29, v16, v15, clr);

            if ( v31 )
                sub_4F68FC(a3, v28, v27, v29, clr); // Also draw base of view triangle
            s_mapLineSoft = false;
        }

        if ( bact->_bact_type != BACT_TYPES_MISSLE && bact->_bact_type != BACT_TYPES_ROBO && bact->_owner == yw->_userRobo->_owner )
        {
            if ( robo_map.field_1EC & 4 && robo_map.field_1EE > 2 )
            {
                float v32 = (float)bact->_energy / (float)bact->_energy_max;
                int v19;

                if ( v32 > 0.25 )
                {
                    if ( v32 > 0.5 )
                    {
                        if ( v32 > 0.75 )
                            v19 = 0x83;
                        else
                            v19 = 0x82;
                    }
                    else
                    {
                        v19 = 0x81;
                    }
                }
                else
                {
                    v19 = 0x80;
                }

                sub_4F6980(cur, bact->_position.x, bact->_position.z, v19, height, width);
            }
        }
    }
}

NC_STACK_ypabact * sub_4D3C3C(NC_STACK_ypabact *bact)
{
    if ( !bact )
        return NULL;

    if ( !bact->_parent )
        return NULL;

    if ( bact->_parent != bact->_host_station )
        return bact->_parent;

    return bact;
}

void sub_4F7BE8(NC_STACK_ypaworld *yw, CmdStream *cur, NC_STACK_ypabact *bact, int a2, int a4, int a5, int a6)
{
    if ( bact )
    {
        FontUA::select_tileset(cur, a2);

        sub_4F6980(cur, bact->_position.x, bact->_position.z, a4, a5, a6);

        for( NC_STACK_ypabact* &kid : bact->_kidList )
        {
            if ( kid->_status != BACT_STATUS_DEAD )
                sub_4F6980(cur, kid->_position.x, kid->_position.z, a4, a5, a6);
        }
    }
}

int NC_STACK_ypaworld::sb_0x4f8f64__sub3__sub0(const Common::Point &sector)
{
    int enrg = 0;

    for( NC_STACK_ypabact* &v2 : _cells(sector).unitsList )
    {
        if ( v2->_status != BACT_STATUS_DEAD && v2->_status != BACT_STATUS_BEAM )
        {
            if ( v2->_bact_type != BACT_TYPES_ROBO && v2->_bact_type != BACT_TYPES_MISSLE && v2->_bact_type != BACT_TYPES_GUN )
                enrg += (v2->_energy_max + 99) / 100;
        }
    }

    return enrg;
}

void sb_0x4f8f64__sub3__sub1(NC_STACK_ypaworld *yw, const std::string &labl, int tileset_id, CmdStream *cur, int a4, int a5)
{
    int v8 = yw->_guiTiles[tileset_id]->GetWidth(labl);

    Common::Point tmp = sub_4F681C( World::SectorIDToPos2( {a4, a5} ) );

    int v9 = tmp.x - robo_map.field_200;
    int v10 = tmp.y - robo_map.field_204;

    if ( tmp.x - robo_map.field_200 > 0 && v10 > 0 && tmp.x - robo_map.field_200 + v8 < robo_map.field_1F8 && tmp.y - robo_map.field_204 + yw->_guiTiles[tileset_id]->h < robo_map.field_1FC )
    {
        if ( yw_TopHdOn() && !(robo_map.field_1E8 & 0x100) ) // the map in Remastered, not the radar
        {
            // full size only at the closest zoom (4); further out it covered the map (08-11)
            static const float ZOOMK[5] = {0.55f, 0.55f, 0.65f, 0.8f, 1.0f};
            const float k = ZOOMK[std::max(0, std::min(4, (int)robo_map.field_1EE))];
            s_txtHd.push_back({(float)(tmp.x + s_scrHalfW), (float)(tmp.y + s_scrHalfH), labl, (float)yw->_guiTiles[tileset_id]->h, k});
            return;
        }
        FontUA::select_tileset(cur, tileset_id);
        FontUA::set_center_xpos(cur, robo_map.field_200 + v9);
        FontUA::set_center_ypos(cur, robo_map.field_204 + v10);

        for ( uint8_t c : labl )
            FontUA::store_s8(cur, c);
    }
}

void sb_0x4f8f64__sub3(NC_STACK_ypaworld *yw, CmdStream *cur)
{
    int v111 = 0;  // COOP: initialized (read uninitialized on some paths: garbage at -O0 too)
    int a5 = 0;
    int a4 = 0;
    int v114 = 0;
    int v110 = 0;
    int v7 = 0;
    int v99 = 0;

    switch ( robo_map.field_1EE )
    {
    case 0:
        v111 = 4;
        v114 = 59;
        v110 = 16;
        a5 = yw->_guiTiles[59]->h;
        a4 = yw->_guiTiles[59]->map[1].w;
        v7 = 23;
        v99 = 19;
        break;

    case 1:
        v114 = 59;
        v111 = 8;
        v110 = 17;
        a5 = yw->_guiTiles[59]->h;
        a4 = yw->_guiTiles[59]->map[1].w;
        v7 = 23;
        v99 = 19;
        break;

    case 2:
        v111 = 16;
        v114 = 60;
        v110 = 18;
        a5 = yw->_guiTiles[60]->h;
        a4 = yw->_guiTiles[60]->map[1].w;
        v7 = 22;
        v99 = 18;
        break;

    case 3:
        v110 = 19;
        v111 = 32;
        v114 = 61;
        a5 = yw->_guiTiles[61]->h;
        a4 = yw->_guiTiles[61]->map[1].w;
        v7 = 21;
        v99 = 17;
        break;

    case 4:
        v110 = 20;
        v111 = 64;
        v114 = 28;
        a5 = yw->_guiTiles[28]->h;
        a4 = yw->_guiTiles[28]->map[1].w;
        v7 = 20;
        v99 = 16;
        break;
    }


    switch ( yw->_doAction )
    {
    case World::DOACTION_2:
        if ( !(robo_map.field_1E8 & 0x200) )
        {
            if ( yw->_guiActFlags & 0x20 )
            {
                FontUA::select_tileset(cur, v114);

                sub_4F6980(cur, yw->_bactOnMouse->_position.x, yw->_bactOnMouse->_position.z, 0x86, a4, a5);
            }
            else if ( yw->_guiActFlags & 0x10 && yw->_mouseGrabbed == false)
            {
                if ( yw->_cellOnMouse->owner == yw->_userRobo->_owner && yw->_cellOnMouse->IsCanSee(yw->_userRobo->_owner) )
                {
                    FontUA::select_tileset(cur, v114);

                    sub_4F6980(cur, yw->_cellMouseIsectPos.x, yw->_cellMouseIsectPos.z, 0x88, a4, a5);
                }
                else
                {
                    if ( yw_MapCurHdOn() )
                        yw_MapCurSector(yw->_cellOnMouse->CenterPos.x, yw->_cellOnMouse->CenterPos.z, v111);
                    else
                    {
                        FontUA::select_tileset(cur, v110);

                        sub_4F6980(cur, yw->_cellOnMouse->CenterPos.x, yw->_cellOnMouse->CenterPos.z, 66, v111, v111);
                    }
                }
            }
        }
        break;

    case World::DOACTION_5:
        FontUA::select_tileset(cur, v114);

        sub_4F6980(cur, yw->_bactOnMouse->_position.x, yw->_bactOnMouse->_position.z, 0x85, a4, a5);
        break;

    case World::DOACTION_6:
        FontUA::select_tileset(cur, v110);

        sub_4F6980(cur, yw->_cellOnMouse->CenterPos.x, yw->_cellOnMouse->CenterPos.z, 65, v111, v111);
        break;

    case World::DOACTION_8:
        if ( !(robo_map.field_1E8 & 0x200) )
        {
            if ( yw->_bactOnMouse )
            {
                if ( yw->_bactOnMouse == yw->_userRobo )
                {
                    int v22 = yw->_guiTiles[1]->h;

                    FontUA::select_tileset(cur, 1);

                    sub_4F6980(cur, yw->_bactOnMouse->_position.x, yw->_bactOnMouse->_position.z, v7, v22, v22);
                }
                else
                {
                    NC_STACK_ypabact *v25 = sub_4D3C3C(yw->_bactOnMouse);

                    if ( v25 )
                    {
                        if ( yw_MapCurHdOn() )
                            yw_MapCurSquad(v25, false);
                        else
                            sub_4F7BE8(yw, cur, v25, v114, 0x85, a4, a5);
                    }

                }
            }
        }
        break;

    case World::DOACTION_10:
        // COOP (Remastered): corners on the sector instead of the original's orange mark. Only drawn where the
        // station can land: the action is only set then (06-11)
        if ( yw_MapCurHdOn() )
            yw_MapCurSector(yw->_cellOnMouse->CenterPos.x, yw->_cellOnMouse->CenterPos.z, v111);
        else
        {
            FontUA::select_tileset(cur, v114);

            sub_4F6980(cur, yw->_cellMouseIsectPos.x, yw->_cellMouseIsectPos.z, 0x88, a4, a5);
        }
        break;

    default:
        break;
    }

    if ( bzda.field_1D0 & 0x20 )
    {
        FontUA::select_tileset(cur, 1);

        int v44 = yw->_guiTiles[1]->h;

        sub_4F6980(cur, yw->_userRobo->_position.x, yw->_userRobo->_position.z, v99, v44, v44);
    }
    else
    {
        if ( yw->_activeCmdrRemapIndex != -1 )
        {
            NC_STACK_ypabact *v47 = yw->_cmdrsRemap[yw->_activeCmdrRemapIndex];

            if ( v47 )
            {
                if ( yw_MapCurHdOn() )
                    yw_MapCurSquad(v47, true);
                else
                    sub_4F7BE8(yw, cur, v47, v114, 0x84, a4, a5);

                if ( v47->_primTtype == BACT_TGT_TYPE_CELL )
                {
                    if ( v47->_primT.pcell->owner != yw->_userRobo->_owner )
                    {
                        vec2d tmp = World::SectorIDToCenterPos2( World::PositionToSectorID(v47->_primTpos) );

                        if ( yw_MapCurHdOn() )
                            yw_MapCurSector(tmp.x, tmp.y, v111);
                        else
                        {
                            FontUA::select_tileset(cur, v110);

                            sub_4F6980(cur, tmp.x, tmp.y, 66, v111, v111);
                        }

                        FontUA::select_tileset(cur, v114);

                        sub_4F6980(cur, v47->_primTpos.x, v47->_primTpos.z, 0x88, a4, a5);
                    }
                    else
                    {
                        FontUA::select_tileset(cur, v114);

                        sub_4F6980(cur, v47->_primTpos.x, v47->_primTpos.z, 0x88, a4, a5);
                    }
                }
                else if ( v47->_primTtype == BACT_TGT_TYPE_UNIT )
                {
                    FontUA::select_tileset(cur, v114);

                    sub_4F6980(cur, v47->_primT.pbact->_position.x, v47->_primT.pbact->_position.z, 0x86, a4, a5);
                }

                if ( v47->_status_flg & BACT_STFLAG_WAYPOINT )
                {
                    if ( v47->_waypoints_count > 0 )
                    {
                        int v68;

                        if ( v47->_status_flg & BACT_STFLAG_WAYPOINTCCL )
                            v68 = 0;
                        else
                            v68 = v47->_current_waypoint;

                        for (int i = v68; i < v47->_waypoints_count; i++)
                        {
                            FontUA::select_tileset(cur, v114);

                            sub_4F6980(cur, v47->_waypoints[i].x, v47->_waypoints[i].z, 0x88, a4, a5);
                        }
                    }
                }
            }
        }
    }

    if ( yw->_userUnit )
    {
        static const bool testMarks = SDL_getenv("UA_TESTMARKS") != NULL; // tests: the marks without blinking
        if ( (yw->_timeStamp / 300 & 1) || testMarks )
        {
            FontUA::select_tileset(cur, v114);

            // COOP (Remastered): at zoom 4 (TYPE_NS) 0x89 is now "both players in the station" of the Squadron
            // Manager (two triangles, 15-11); the original one was the white triangle = 33 ("you are here")
            int viewer = (v114 == 28 && yw_TopHdOn()) ? 33 : 0x89;
            // COOP (18-11): in my own colour, as everywhere (the orange one recoloured)
            SDL_Color meC;
            if ( viewer == 33 && yw_coopMarkColorAll(yw, yw->_userUnit, meC) )
            {
                FontUA::set_tileRecolor(cur, meC.r, meC.g, meC.b);
                viewer = 136;
            }
            // COOP (Classic, 30-11): the original white triangle in my colour, as in Remastered
            else if ( !yw_TopHdOn() && yw->_isCoop && yw->_isNetGame && yw_coopMarkColorAll(yw, yw->_userUnit, meC) )
                FontUA::set_tileRecolor(cur, meC.r, meC.g, meC.b, true);
            sub_4F6980(cur, yw->_userUnit->_position.x, yw->_userUnit->_position.z, viewer, a4, a5);
        }
    }

    if ( yw->_lastMsgSender )
    {
        if ( yw->_timeStamp / 300 & 1 )
        {
            FontUA::select_tileset(cur, v114);

            sub_4F6980(cur, yw->_lastMsgSender->_position.x, yw->_lastMsgSender->_position.z, 0x8A, a4, a5);
        }
    }

    for ( const TMapGate &gate : yw->_levelInfo.Gates )
    {
        if ( gate.PCell->PurposeType == cellArea::PT_GATEOPENED )
        {
            int v81 = yw->sb_0x4f8f64__sub3__sub0(gate.CellId);

            int v85 = 1;

            if ( 2 * yw->_beamEnergyCapacity < 2 * v81 )
            {
                v85 = (yw->_timeStamp / 300) & 1; // FLASHING GATES TITLE
            }

            if ( v85 )
                sb_0x4f8f64__sub3__sub1(yw,  fmt::sprintf("%d / %d", 2 * v81, 2 * yw->_beamEnergyCapacity), 0x1F, cur, gate.CellId.x, gate.CellId.y);
        }
    }
}

void sb_0x4f8f64__sub0(NC_STACK_ypaworld *yw, CmdStream *cur)
{
    FontUA::select_tileset(cur, 10);
    FontUA::set_center_xpos(cur, robo_map.x + robo_map.field_234 + robo_map.field_244 - (yw->_screenSize.x / 2));
    FontUA::set_center_ypos(cur, robo_map.y + robo_map.h - (robo_map.field_230 + robo_map.field_240) - (yw->_screenSize.y / 2));

    if ( robo_map.field_1EC & 1 )
        FontUA::store_u8(cur, 97);
    else
        FontUA::store_u8(cur, 65);

    if ( robo_map.field_1EC & 2 )
        FontUA::store_u8(cur, 98);
    else
        FontUA::store_u8(cur, 66);

    if ( robo_map.field_1EC & 4 )
        FontUA::store_u8(cur, 100);
    else
        FontUA::store_u8(cur, 68);

    if ( robo_map.field_1ED == 1 )
        FontUA::store_u8(cur, 102);
    else
        FontUA::store_u8(cur, 70);

    if ( robo_map.field_1E8 & 0x40 )
        FontUA::store_u8(cur, 106);
    else
        FontUA::store_u8(cur, 74);

    if ( robo_map.field_1E8 & 0x80 )
        FontUA::store_u8(cur, 107);
    else
        FontUA::store_u8(cur, 75);
}

// COOP: on the map, a frame in our side's colour and the name next to the unit
// each player is in (mine and the other one's)
// COOP4: several players in one unit (the station when the level starts) = one frame and one name each; a
// name never goes over another name or another player's frame (two units close together: the names piled up)
struct TCoopMapWho
{
    std::string name;
    SDL_Color color;
};

struct TCoopMapBox
{
    int x0, y0, x1, y1;

    bool Hits(const TCoopMapBox &b) const { return x0 < b.x1 && b.x0 < x1 && y0 < b.y1 && b.y0 < y1; }
};

static std::vector<TCoopMapWho> yw_coopMapWho(NC_STACK_ypaworld *yw, NC_STACK_ypabact *bact, bool me)
{
    std::vector<TCoopMapWho> who;
    if ( yw->CoopPlayerColors() )
    {
        for (int s : yw->CoopPlayersIn(bact))
        {
            if ( s >= 0 && s < NC_STACK_ypaworld::COOP_MAXPLAYERS )
                who.push_back({yw->_coopRoster[s], NC_STACK_ypaworld::CoopPlayerColor(s)});
        }
    }
    if ( who.empty() ) // two players: as before
        who.push_back({yw_coopNameIn(yw, bact, me), yw_coopColorIn(yw, bact)});
    return who;
}

static int yw_coopMapMarkRadius(NC_STACK_ypabact *bact)
{
    return (bact->_bact_type == BACT_TYPES_ROBO) ? 12 : 7;
}

static bool yw_coopMapMarkAt(NC_STACK_ypabact *bact, Common::Point &p, int &x, int &y)
{
    p = sub_4F681C( bact->_position.XZ() );

    x = p.x - robo_map.field_200;
    y = p.y - robo_map.field_204;
    return x >= 0 && y >= 0 && x < robo_map.field_1F8 && y < robo_map.field_1FC;
}

static void yw_coopMapPlayerFrame(NC_STACK_ypabact *bact, const std::vector<TCoopMapWho> &who, std::vector<TCoopMapBox> &taken)
{
    Common::Point p;
    int x, y;
    if ( !yw_coopMapMarkAt(bact, p, x, y) )
        return;

    // Remastered: the corners of the chosen squadron's cursor (smooth, sized to the icon at each zoom: the raster
    // ones of a fixed radius trod on the bigger HD icons, 18-11)
    if ( yw_MapCurHdOn() )
    {
        const vec2d sp = yw_MapScreenPt(bact->_position.x, bact->_position.z);
        const bool robo = bact->_bact_type == BACT_TYPES_ROBO;
        int nest = 0;
        for (const TCoopMapWho &w : who)
        {
            TMapCurHd c;
            c.kind = 2;
            c.x = sp.x;
            c.y = sp.y;
            c.S = nest++;
            c.robo = robo;
            c.c[0] = w.color.r, c.c[1] = w.color.g, c.c[2] = w.color.b;
            s_curHd.push_back(c);
        }
        float hx, up, down;
        yw_MapCurPlayerBox(robo, nest - 1, hx, up, down);
        taken.push_back({x - (int)hx - 1, y - (int)up - 1, x + (int)hx + 2, y + (int)down + 2});
        return;
    }

    int r = yw_coopMapMarkRadius(bact);
    // only the corners, as the mark of the chosen unit, one inside the other (18-11: whole squares were too much)
    for (const TCoopMapWho &w : who)
    {
        const int l = std::max(3, r / 2);
        GFX::Engine.raster_func217( w.color );
        for (int sx = -1; sx <= 1; sx += 2)
            for (int sy = -1; sy <= 1; sy += 2)
            {
                const Common::Point c(p.x + sx * r, p.y + sy * r);
                GFX::Engine.raster_func201( Common::Line( c, {c.x - sx * l, c.y} ) );
                GFX::Engine.raster_func201( Common::Line( c, {c.x, c.y - sy * l} ) );
            }
        r += 2;
    }
    r -= 2;
    taken.push_back({x - r, y - r, x + r + 1, y + r + 1});
}

static void yw_coopMapPlayerNames(NC_STACK_ypaworld *yw, CmdStream *cur, NC_STACK_ypabact *bact, const std::vector<TCoopMapWho> &who, std::vector<TCoopMapBox> &taken)
{
    Common::Point p;
    int x, y;
    if ( !yw_coopMapMarkAt(bact, p, x, y) )
        return;

    int r = yw_coopMapMarkRadius(bact) + 2 * ((int)who.size() - 1);
    if ( yw_MapCurHdOn() ) // Remastered: outside the box of the corners (yw_coopMapPlayerFrame)
    {
        float hx, up, down;
        yw_MapCurPlayerBox(bact->_bact_type == BACT_TYPES_ROBO, (int)who.size() - 1, hx, up, down);
        r = (int)hx + 1;
    }
    TileMap *font = yw->_guiTiles[15];

    for (const TCoopMapWho &pl : who)
    {
        if ( pl.name.empty() )
            continue;

        // the width of the text as drawn (TTF): GetWidth falls short with it, and the old guess (x1.5 + a line) was so
        // wide that a name put on the left stood ~100 px away from its unit, "somewhere random on the map" (19-11)
        const int ttf = GFX::Engine.TextWidthPx(pl.name);
        const int w = ttf > 0 ? ttf + font->h / 2 : font->GetWidth(pl.name) * 3 / 2 + font->h;
        // on the right, else on the left; at the unit's height, else one or two lines below or above
        // (UA_TESTMAPLEFT=1: on the left first, to see that side in the tests)
        static const int rows[5] = {0, 1, -1, 2, -2};
        static const int firstSide = SDL_getenv("UA_TESTMAPLEFT") ? 1 : 0;
        bool placed = false;
        for (int side = firstSide; side < firstSide + 2 && !placed; side++)
        {
            for (int k = 0; k < 5 && !placed; k++)
            {
                const int tx = (side & 1) == 0 ? x + r + 3 : x - r - 3 - w;
                const int ty = y - font->h / 2 + rows[k] * font->h;
                if ( tx <= 0 || tx + w >= robo_map.field_1F8 || ty <= 0 || ty + font->h >= robo_map.field_1FC )
                    continue;

                const TCoopMapBox box = {tx, ty, tx + w, ty + font->h};
                bool hit = false;
                for (const TCoopMapBox &t : taken)
                {
                    if ( box.Hits(t) )
                    {
                        hit = true;
                        break;
                    }
                }
                if ( hit )
                    continue;

                taken.push_back(box);
                placed = true;

                FontUA::select_tileset(cur, 15);
                FontUA::set_center_xpos(cur, robo_map.field_200 + tx);
                FontUA::set_center_ypos(cur, robo_map.field_204 + ty);

                FontUA::set_txtColor(cur, pl.color.r, pl.color.g, pl.color.b);
                FontUA::FormateClippedText(font, cur, pl.name, w, 32);
            }
        }
    }
}

static void yw_coopMapPlayers(NC_STACK_ypaworld *yw, CmdStream *cur)
{
    if ( !yw->_isCoop || !yw->_isNetGame || !yw->_userUnit )
        return;

    struct TMark
    {
        NC_STACK_ypabact *bact;
        std::vector<TCoopMapWho> who;
    };
    std::vector<TMark> marks;

    yw_coopForOtherPlayerUnits(yw, [&](NC_STACK_ypabact *bact)
    {
        marks.push_back({bact, yw_coopMapWho(yw, bact, false)});
    });

    if ( yw->_userUnit->_status != BACT_STATUS_DEAD )
        marks.push_back({yw->_userUnit, yw_coopMapWho(yw, yw->_userUnit, true)});

    std::vector<TCoopMapBox> taken;
    for (const TMark &m : marks)
        yw_coopMapPlayerFrame(m.bact, m.who, taken);
    for (const TMark &m : marks)
        yw_coopMapPlayerNames(yw, cur, m.bact, m.who, taken);
}

void sb_0x4f8f64(NC_STACK_ypaworld *yw)
{
    int v41 = 0;

    int v39 = robo_map.field_1EE + 2;

    int a6 = 0;
    int setid = 59;
    switch ( robo_map.field_1EE )
    {
    case 0:
    case 1:
        setid = 59;
        break;

    case 2:
        setid = 60;
        break;

    case 3:
        setid = 61;
        break;

    case 4:
        a6 = 1;
        setid = 28;
        break;
    }

    int height = yw->_guiTiles[setid]->map[128].w;
    int width = yw->_guiTiles[setid]->h;

    robo_map.field_1F8 = robo_map.w - robo_map.field_24C;
    robo_map.field_1FC = robo_map.h - robo_map.field_250;

    robo_map.field_200 = robo_map.x + robo_map.field_244 - (yw->_screenSize.x / 2);
    robo_map.field_204 = robo_map.y + robo_map.field_23C - (yw->_screenSize.y / 2);

    Common::Rect rect;
    rect.left = robo_map.field_200;
    rect.right = robo_map.w - robo_map.field_24C + robo_map.field_200 - 1;
    rect.top = robo_map.y + robo_map.field_23C - (yw->_screenSize.y / 2);
    rect.bottom = robo_map.h - robo_map.field_250 + rect.top - 1;

    robo_map.field_1F0 = robo_map.field_1D8 / robo_map.field_1E0 - (robo_map.w - robo_map.field_24C) / 2;
    robo_map.field_1F4 = -(robo_map.field_1DC / robo_map.field_1E4 + (robo_map.h - robo_map.field_250) / 2);

    GFX::Engine.raster_func211(rect);

    s_scrHalfW = yw->_screenSize.x / 2;
    s_scrHalfH = yw->_screenSize.y / 2;
    if ( yw_TopHdOn() ) // COOP: everything of the map on the native layer stays inside it
    {
        GFX::Engine.SetHudClipFromRaster();
        yw_MapOwnersHd(yw);
    }

    int v33 = robo_map.field_1F0 >> v39;
    int v38 = robo_map.field_1F4 >> v39;
    int v43 = (robo_map.field_1F8 + robo_map.field_1F0) >> v39;
    int vii = (robo_map.field_1FC + robo_map.field_1F4) >> v39;

    if ( v33 < 1 )
        v33 = 1;

    if ( v38 < 1 )
        v38 = 1;

    if ( v43 >= yw->_mapSize.x )
        v43 = yw->_mapSize.x - 1;

    if ( vii >= yw->_mapSize.y )
        vii = yw->_mapSize.y - 1;

    robo_map.t1_cmdbuf_3.clear();
    
    sb_0x4f8f64__sub2(yw, &robo_map.t1_cmdbuf_3);

    FontUA::select_tileset(&robo_map.t1_cmdbuf_3, setid);

    sb_0x4f8f64__sub1(yw);

    for (int v42 = v38; v42 <= vii; v42++)
    {
        for (int j = v33; j <= v43; j++ )
        {
            if ( v41 < 2048 )
            {
                cellArea &cell = yw->_cells(j, v42);

                if ( robo_map.MapViewMask & cell.view_mask )
                {
                    for ( NC_STACK_ypabact* &bct : cell.unitsList )
                    {
                        if ( bct->_bact_type == BACT_TYPES_ROBO )
                        {
                            FontUA::select_tileset(&robo_map.t1_cmdbuf_3, 1);

                            sub_4F6DFC(yw, &robo_map.t1_cmdbuf_3, yw->_guiTiles[1]->h, yw->_guiTiles[1]->map[24].w, bct, 0);

                            FontUA::select_tileset(&robo_map.t1_cmdbuf_3, setid);

                            v41++;
                        }
                        else if ( bct->_bact_type == BACT_TYPES_GUN )
                        {
                            NC_STACK_ypagun *gn = (NC_STACK_ypagun *)bct;

                            if ( !gn->IsRoboGun() || bct == yw->_userUnit )
                            {
                                sub_4F6DFC(yw, &robo_map.t1_cmdbuf_3, height, width, bct, a6);
                                v41++;
                            }
                        }
                        else
                        {
                            sub_4F6DFC(yw, &robo_map.t1_cmdbuf_3, height, width, bct, a6);
                            v41++;
                        }
                    }

                }
            }
        }
    }

    if ( robo_map.field_1E8 & 0x200 )
    {
        const bool dragHd = yw_MapCurHdOn();
        TMapCurHd dragCur;
        dragCur.kind = 1;
        dragCur.c[0] = 150, dragCur.c[1] = 230, dragCur.c[2] = 170;

        for (int l = v38; l <= vii; l++ )
        {
            for (int m = v33; m <= v43; m++ )
            {
                if ( v41 < 2048 )
                {
                    cellArea &cell = yw->_cells(m, l);

                    if ( robo_map.MapViewMask & cell.view_mask )
                    {
                        for ( NC_STACK_ypabact* &bct : cell.unitsList )
                        {
                            if ( bct->_owner == yw->_userRobo->_owner
                                    && bct->_position.x > flt_516524
                                    && bct->_position.z > flt_516528
                                    && bct->_position.x < flt_51652C
                                    && bct->_position.z < flt_516530 )
                            {
                                if ( bct->_bact_type != BACT_TYPES_MISSLE && bct->_bact_type != BACT_TYPES_ROBO && bct->_bact_type != BACT_TYPES_GUN )
                                {
                                    if ( bct->_status != BACT_STATUS_CREATE && bct->_status != BACT_STATUS_BEAM && bct->_status != BACT_STATUS_DEAD )
                                    {
                                        if ( dragHd ) // COOP (Remastered): one box + dots, as a squadron
                                            dragCur.pts.push_back( yw_MapScreenPt(bct->_position.x, bct->_position.z) );
                                        else
                                            sub_4F6980(&robo_map.t1_cmdbuf_3, bct->_position.x, bct->_position.z, 0x85, height, width);
                                        v41++;
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        if ( dragHd && !dragCur.pts.empty() )
            s_curHd.push_back(dragCur);
    }
    yw_coopMapPlayers(yw, &robo_map.t1_cmdbuf_3);

    sb_0x4f8f64__sub3(yw, &robo_map.t1_cmdbuf_3);
    sb_0x4f8f64__sub0(yw, &robo_map.t1_cmdbuf_3);
    FontUA::set_end(&robo_map.t1_cmdbuf_3);

    GFX::Engine.ProcessDrawSeq(robo_map.t1_cmdbuf_3);

    if ( yw_TopHdOn() && s_mapHd.on ) // COOP: cursors and power tabs always on top (over the station and units)
    {
        GFX::Engine.raster_func211(rect); // the draw sequence may have moved or dropped the clip
        GFX::Engine.SetHudClipFromRaster();
        yw_MapRoboLifeHd();
        yw_MapCursorsHd();
        yw_MapPowerHd();
    }
    if ( !s_txtHd.empty() ) // also without the owners layer (s_mapHd.on needs it)
    {
        GFX::Engine.raster_func211(rect);
        GFX::Engine.SetHudClipFromRaster();
        yw_MapTextsHd();
    }
    s_roboLifeHd.clear();
    s_powHd.clear();
    s_curHd.clear();
    s_txtHd.clear();
    GFX::Engine.ClearHudClip();
}

void sub_4C157C(NC_STACK_ypaworld *yw)
{
    float v1 = (robo_map.h - robo_map.field_250) * robo_map.field_1E4;
    float v3 = (robo_map.w - robo_map.field_24C) * robo_map.field_1E0;

    float v6 = (yw->_mapSize.x * World::CVSectorLength);
    int v20 = robo_map.w - robo_map.field_248;

    int v17 = ((robo_map.field_1D8 - v3 * 0.5) * v20) / v6;
    int v19 = v20 * v3 / v6;



    if ( v19 >= robo_map.field_228 )
    {
        if ( v19 > v20 )
            v19 = v20;
    }
    else
    {
        v17 -= (robo_map.field_228 - v19) >> 1;
        v19 = robo_map.field_228;
    }

    if ( v17 < 0 )
        v17 = 0;

    if ( v17 + v19 > v20 )
        v17 = v20 - v19;

    robo_map.field_1CC = v20;
    robo_map.field_1CE = v17;
    robo_map.field_1D0 = v19;




    float v15 = -(robo_map.field_1DC + v1 * 0.5);
    float v14 = (yw->_mapSize.y * World::CVSectorLength);

    v20 = robo_map.h - robo_map.field_250;
    v19 = (v20 * v1 / v14);

    int v18 = ((v20 * v15) / v14);


    if ( v19 >= robo_map.field_228 )
    {
        if ( v19 > v20 )
            v19 = v20;
    }
    else
    {
        v18 -= (robo_map.field_228 - v19) >> 1;
        v19 = robo_map.field_228;
    }

    if ( v18 < 0 )
        v18 = 0;

    if ( v19 + v18 > v20 )
        v18 = v20 - v19;

    robo_map.field_1D2 = v20;
    robo_map.field_1D4 = v18;
    robo_map.field_1D6 = v19;
}

void sub_4C0C00(NC_STACK_ypaworld *yw)
{
    int v20 = robo_map.x - (yw->_screenSize.x / 2);
    int v21 = robo_map.y - (yw->_screenSize.y / 2);
    int v22 = robo_map.w;
    int v23 = robo_map.h;

    robo_map.buttons[0] = ButtonBox(robo_map.w - yw->_fontDefCloseW,     0,
                                    yw->_fontDefCloseW,    yw->_fontH);

    robo_map.buttons[2] = ButtonBox(robo_map.w - 2 * yw->_fontDefCloseW, 0,
                                    yw->_fontDefCloseW,    yw->_fontH);

    robo_map.buttons[1] = ButtonBox(0, 0,
                                    robo_map.buttons[2].x - robo_map.field_238, yw->_fontH);

    robo_map.buttons[9] = ButtonBox(robo_map.buttons[2].x - robo_map.field_238, 0,
                                    robo_map.field_238,       yw->_fontH);

    int v5 = robo_map.field_234 + robo_map.field_244;

    for (int i = 3; i < 9; i++)
    {
        robo_map.buttons[i] = ButtonBox(v5,  v23 - robo_map.field_240 - robo_map.field_230,
                                        robo_map.field_22C,  robo_map.field_230);

        v5 += robo_map.field_22C;
    }

    int v7;

    if ( robo_map.field_1E8 & 0x20 )
        v7 = 's'; //default fon
    else
        v7 = 'q'; //default fon (
    
    robo_map.cmdCommands.clear();

    GuiBase::FormateTitle(yw, v20, v21, v22, Locale::Text::WinName(Locale::WINNAME_MAP), &robo_map.cmdCommands, v7, robo_map.flags);

    FontUA::next_line(&robo_map.cmdCommands);
    FontUA::reset_tileset(&robo_map.cmdCommands, 13);

    FontUA::store_u8(&robo_map.cmdCommands, 65);

    FontUA::next_line(&robo_map.cmdCommands);
    FontUA::reset_tileset(&robo_map.cmdCommands, 12);

    int v13 = v23 - robo_map.field_250 - 1;
    while (v13 > yw->_fontVScrollH)
    {
        FontUA::store_u8(&robo_map.cmdCommands, 65);
        FontUA::next_line(&robo_map.cmdCommands);

        v13 -= yw->_fontVScrollH;
    }

    if ( v13 > 1 )
    {
        FontUA::set_yheight(&robo_map.cmdCommands, v13 - 1);
        FontUA::store_u8(&robo_map.cmdCommands, 65);
        FontUA::next_line(&robo_map.cmdCommands);
    }

    FontUA::reset_tileset(&robo_map.cmdCommands, 13);
    FontUA::store_u8(&robo_map.cmdCommands, 66);
    FontUA::next_line(&robo_map.cmdCommands);

    FontUA::include(&robo_map.cmdCommands, 0);
    FontUA::include(&robo_map.cmdCommands, 1);
    FontUA::include(&robo_map.cmdCommands, 2);
    FontUA::set_end(&robo_map.cmdCommands);
}

void sub_4C0FEC(NC_STACK_ypaworld *yw)
{
    int v1 = robo_map.x - (yw->_screenSize.x / 2);
    int v3 = robo_map.y + robo_map.h - robo_map.field_240 - (yw->_screenSize.y / 2);

    robo_map.buttons[13] = ButtonBox(0, robo_map.h - robo_map.field_240,
                                     robo_map.field_1CE, robo_map.field_240);

    robo_map.buttons[14] = ButtonBox(robo_map.field_1CE, robo_map.h - robo_map.field_240,
                                     robo_map.field_1D0, robo_map.field_240);

    robo_map.buttons[16] = ButtonBox(robo_map.w - robo_map.field_248,  robo_map.h - robo_map.field_240,
                                     robo_map.field_248,  robo_map.field_240);

    robo_map.buttons[15] = ButtonBox(robo_map.field_1D0 + robo_map.field_1CE,   robo_map.h - robo_map.field_240,
                                     robo_map.field_1CC - robo_map.field_1CE - robo_map.field_1D0,   robo_map.field_240);

    robo_map.t1_cmdbuf_2.clear();

    FontUA::select_tileset(&robo_map.t1_cmdbuf_2, 11);
    FontUA::set_center_xpos(&robo_map.t1_cmdbuf_2, v1);
    FontUA::set_center_ypos(&robo_map.t1_cmdbuf_2, v3);

    int v4 = robo_map.field_1CE;

    if ( v4 > 0 )
    {
        FontUA::store_u8(&robo_map.t1_cmdbuf_2, 65);
        if ( v4 > 1 )
        {
            FontUA::op17(&robo_map.t1_cmdbuf_2, v4);
            FontUA::store_u8(&robo_map.t1_cmdbuf_2, 66);
        }
    }

    FontUA::store_u8(&robo_map.t1_cmdbuf_2, 68);

    FontUA::op17(&robo_map.t1_cmdbuf_2, robo_map.field_1D0 + v4 - 1);

    FontUA::store_u8(&robo_map.t1_cmdbuf_2, 69);
    FontUA::store_u8(&robo_map.t1_cmdbuf_2, 70);


    int v11 = v4 + robo_map.field_1D0;
    if ( v11 < robo_map.field_1CC )
    {
        if ( v11 < robo_map.field_1CC - 1 )
        {
            FontUA::op17(&robo_map.t1_cmdbuf_2, robo_map.field_1CC - 1);

            FontUA::store_u8(&robo_map.t1_cmdbuf_2, 66);
        }
        FontUA::store_u8(&robo_map.t1_cmdbuf_2, 67);
    }

    FontUA::store_u8(&robo_map.t1_cmdbuf_2, 71);

    FontUA::set_end(&robo_map.t1_cmdbuf_2);
}

void sub_4C1214(NC_STACK_ypaworld *yw)
{
    int v2 = robo_map.x + robo_map.w - robo_map.field_248 - (yw->_screenSize.x / 2);
    int v3 = robo_map.y + robo_map.field_23C - (yw->_screenSize.y / 2);

    robo_map.buttons[10] = ButtonBox(robo_map.w - robo_map.field_248,    robo_map.field_23C,
                                     robo_map.field_248,   robo_map.field_1D4);

    robo_map.buttons[11] = ButtonBox(robo_map.w - robo_map.field_248,    robo_map.field_1D4 + robo_map.field_23C,
                                     robo_map.field_248,   robo_map.field_1D6);

    robo_map.buttons[12] = ButtonBox(robo_map.w - robo_map.field_248,    robo_map.field_1D6 + robo_map.field_1D4 + robo_map.field_23C,
                                     robo_map.field_248,   robo_map.field_1D2 - robo_map.field_1D4 - robo_map.field_1D6);

    robo_map.t1_cmdbuf_1.clear();

    FontUA::set_center_xpos(&robo_map.t1_cmdbuf_1, v2);
    FontUA::set_center_ypos(&robo_map.t1_cmdbuf_1, v3);


    if ( robo_map.field_1D4 > 0 )
    {
        FontUA::reset_tileset(&robo_map.t1_cmdbuf_1, 13);

        FontUA::store_u8(&robo_map.t1_cmdbuf_1, 67);
        FontUA::next_line(&robo_map.t1_cmdbuf_1);

        FontUA::reset_tileset(&robo_map.t1_cmdbuf_1, 12);

        int v9 = robo_map.field_1D4 - 1;

        while (v9 >= yw->_fontVScrollH )
        {
            FontUA::store_u8(&robo_map.t1_cmdbuf_1, 66);
            FontUA::next_line(&robo_map.t1_cmdbuf_1);

            v9 -= yw->_fontVScrollH;
        }

        if ( v9 > 0 )
        {
            FontUA::set_yheight(&robo_map.t1_cmdbuf_1, v9);
            FontUA::store_u8(&robo_map.t1_cmdbuf_1, 66);
            FontUA::next_line(&robo_map.t1_cmdbuf_1);
        }
    }

    if ( robo_map.field_1D6 > 0 )
    {
        FontUA::reset_tileset(&robo_map.t1_cmdbuf_1, 13);
        FontUA::store_u8(&robo_map.t1_cmdbuf_1, 69);

        FontUA::next_line(&robo_map.t1_cmdbuf_1);

        FontUA::reset_tileset(&robo_map.t1_cmdbuf_1, 12);


        int v14 = robo_map.field_1D6 - 1;

        while ( v14 > yw->_fontVScrollH )
        {
            FontUA::store_u8(&robo_map.t1_cmdbuf_1, 67);
            FontUA::next_line(&robo_map.t1_cmdbuf_1);

            v14 -= yw->_fontVScrollH;
        }

        if ( v14 > 1 )
        {
            FontUA::set_yheight(&robo_map.t1_cmdbuf_1, v14 - 1);
            FontUA::store_u8(&robo_map.t1_cmdbuf_1, 67);
            FontUA::next_line(&robo_map.t1_cmdbuf_1);
        }

        FontUA::reset_tileset(&robo_map.t1_cmdbuf_1, 13);

        FontUA::store_u8(&robo_map.t1_cmdbuf_1, 70);
        FontUA::next_line(&robo_map.t1_cmdbuf_1);
    }

    int v21 = robo_map.field_1D2 - robo_map.field_1D4 - robo_map.field_1D6;

    if ( v21 > 0 )
    {
        FontUA::reset_tileset(&robo_map.t1_cmdbuf_1, 12);

        while ( v21 > yw->_fontVScrollH )
        {
            FontUA::store_u8(&robo_map.t1_cmdbuf_1, 66);
            FontUA::next_line(&robo_map.t1_cmdbuf_1);

            v21 -= yw->_fontVScrollH;
        }

        if ( v21 > 1 )
        {
            FontUA::set_yheight(&robo_map.t1_cmdbuf_1, v21 - 1);

            FontUA::store_u8(&robo_map.t1_cmdbuf_1, 66);
            FontUA::next_line(&robo_map.t1_cmdbuf_1);
        }
        FontUA::reset_tileset(&robo_map.t1_cmdbuf_1, 13);

        FontUA::store_u8(&robo_map.t1_cmdbuf_1, 68);
        FontUA::next_line(&robo_map.t1_cmdbuf_1);
    }
    FontUA::set_end(&robo_map.t1_cmdbuf_1);
}



void sub_4F6114(NC_STACK_ypaworld *yw, int a2, CmdStream *cmdbuf, int a3, int a4, int a5, int a6, int a7, mapFunc ffunc, int xpos, int ypos)
{
    int v33;

    if ( a2 == 4)
        v33 = 2;
    else if ( a2 == 8)
        v33 = 3;
    else if ( a2 == 16 )
        v33 = 4;
    else if ( a2 == 32 )
        v33 = 5;
    else if ( a2 == 64 )
        v33 = 6;
    else
    {
        ypa_log_out("yw_maprnd.c/yw_RMapLego(): wrong size\n");

        FontUA::set_end(cmdbuf);
        return ;
    }

    FontUA::set_center_xpos(cmdbuf, xpos);
    FontUA::set_center_ypos(cmdbuf, ypos);

    int msk = a2 - 1;

    FontUA::reset_tileset(cmdbuf, a7);

    int row = a4;

    while (row < a6)
    {
        int v37 = 0;
        int col = a3;
        int v17 = row >> v33;

        if ( msk & row )
        {
            FontUA::set_yoff(cmdbuf, row & msk);

            row += a2 - (msk & row);
        }
        else
        {
            if ( a6 - row >= a2 )
            {
                row += a2;
            }
            else
            {
                FontUA::set_yheight(cmdbuf, a6 - row);

                row = a6;
            }
        }

        if ( col & msk )
        {
            int v37_4 = msk & col;

            int v21 = ffunc(yw, col >> v33, v17) & 0xFF;

            if ( v21 )
            {
                FontUA::set_xoff(cmdbuf, v37_4);
                FontUA::store_u8(cmdbuf, v21);

                v37 = 0;
            }
            else
            {
                v37 = a2 - v37_4;

                FontUA::add_xpos(cmdbuf, v37);
            }

            col += a2 - v37_4;
        }

        while ( col < a5 - a2 )
        {
            int v24 = ffunc(yw, col >> v33, v17) & 0xFF;

            if ( v24 )
            {
                FontUA::store_u8(cmdbuf, v24);

                v37 = 0;
            }
            else
            {
                if ( v37 <= 0 )
                {
                    v37 = a2;

                    FontUA::add_xpos(cmdbuf, v37);
                }
                else
                {
                    v37 += a2;

                    //pcur -= 2; //HACKY rewrite
                    cmdbuf->pop_back();
                    cmdbuf->pop_back();
                    FontUA::store_s16(cmdbuf, v37);
                }
            }

            col += a2;
        }

        if ( a5 - col > 0 )
        {
            int v28 = ffunc(yw, col >> v33, v17) & 0xFF;
            if ( v28 )
            {
                FontUA::set_xwidth(cmdbuf, a5 - col);
                FontUA::store_u8(cmdbuf, v28);
            }
        }
        FontUA::next_line(cmdbuf);

    }
}



int sub_4F60A4(NC_STACK_ypaworld *yw, int x, int y)
{
    if ( yw->IsSector( {x, y} ) )
    {
        if ( (robo_map.field_1EC & 3) && (robo_map.MapViewMask & yw->_cells(x, y).view_mask) )
            return 0;
        else
            return 9;
    }
    else
        return 9;
}

int sub_4F6048(NC_STACK_ypaworld *yw, int x, int y)
{
    if ( yw->IsSector( {x, y} ) )
    {
        cellArea &v4 = yw->_cells(x, y);

        if ( robo_map.MapViewMask & v4.view_mask )
        {
            if ( !v4.owner )
                return 8;
            else
                return v4.owner;
        }
    }

    return 0;
}

int sub_4F5FE0(NC_STACK_ypaworld *yw, int x, int y)
{
    if ( yw->IsSector( {x, y} ) )
    {
        cellArea &v6 = yw->_cells(x, y);

        if ( robo_map.MapViewMask & v6.view_mask )
            return yw->_secTypeArray[v6.type_id].GUIElementID;
    }

    return 0;
}

int sub_4F5CEC(NC_STACK_ypaworld *yw, int x, int y)
{
    int v9 = x / 4;
    int v8 = x & 3;
    int v7 = y / 4;
    int v27 = y & 3;

    if ( !yw->IsSector( {v9, v7} ) )
        return 0;

    cellArea &v12 = yw->_cells(v9, v7);

    if ( !(robo_map.MapViewMask & v12.view_mask) )
        return 0;

    if ( v8 && v27 )
    {
        if ( v12.SectorType == 1 )
        {
            TLego *v26 = &yw->_legoArray[ yw->GetLegoBld(&v12, 0, 0) ];
            int v25 = (16 * (v27 - 1) + v8 - 1 + v26->GUIElementID) & 0xFF;
            return v25;
        }
        else
        {
            TLego *v26 = &yw->_legoArray[ yw->GetLegoBld(&v12, v8 - 1, 2 - (v27 - 1))  ];
            return v26->GUIElementID;
        }
    }
    else
    {
        if ( v9 < 1 || v7 < 1 )
            return 1;

        int v13 = 0;

        cellArea *v15;
        cellArea *v16;
        cellArea *v17;

        if ( v8 )
        {
            v15 = &v12;
            v16 = &yw->_cells(v9, v7 - 1);
            v17 = &yw->_cells(v9, v7 - 1);
        }
        else if ( v27 )
        {
            v17 = &yw->_cells(v9 - 1, v7);
            v15 = &yw->_cells(v9 - 1, v7);
            v16 = &v12;
        }
        else
        {
            v15 = &yw->_cells(v9 - 1, v7);
            v16 = &yw->_cells(v9, v7 - 1);
            v17 = &yw->_cells(v9 - 1, v7 - 1);
        }


        if ( fabs(v17->height - v16->height) >= 500.0 )
            v13 = 1;

        if ( fabs(v15->height - v12.height) >= 500.0 )
            v13 |= 2;

        if ( fabs(v17->height - v15->height) >= 500.0 )
            v13 |= 4;

        if ( fabs(v16->height - v12.height) >= 500.0 )
            v13 |= 8;

        if ( v13 == 12 )
        {
            if ( v17->height <= v15->height )
                v13 = 0xFD;
            else
                v13 = 0xFC;
        }
        else if ( v13 == 3 )
        {
            if ( v17->height <= v16->height )
                v13 = 0xFF;
            else
                v13 = 0xFE;
        }

        int v22 = (v13 - 16) & 0xFF;
        return (v22 << 8) | v22;
    }
}

// Remaster (tests, UA_TESTUI): dumps to env:snaps/<name>_map.txt what the map draws
// (legos of each sub-sector, owners, sector type and units) for the HUD mock-ups.
void yw_testDumpMap(NC_STACK_ypaworld *yw, const std::string &name)
{
    FSMgr::FileHandle *f = uaOpenFileAlloc(fmt::sprintf("env:snaps/%s_map.txt", name.c_str()), "w");
    if ( !f )
        return;
    auto oldMask = robo_map.MapViewMask;
    robo_map.MapViewMask = 0xFF;
    f->printf("size %d %d\n", yw->_mapSize.x, yw->_mapSize.y);
    for (int y = 0; y < yw->_mapSize.y; y++)
        for (int x = 0; x < yw->_mapSize.x; x++)
        {
            cellArea &c = yw->_cells(x, y);
            f->printf("cell %d %d %d %d %d", x, y, (int)c.owner, (int)c.SectorType, sub_4F5FE0(yw, x, y));
            for (int sy = 0; sy < 4; sy++)
                for (int sx = 0; sx < 4; sx++)
                    f->printf(" %d", sub_4F5CEC(yw, x * 4 + sx, y * 4 + sy));
            f->printf("\n");
        }
    robo_map.MapViewMask = oldMask;
    auto unit = [&](NC_STACK_ypabact *b, const char *kind)
    {
        if ( b->_status == BACT_STATUS_DEAD )
            return;
        int icon = (b->_bact_type == BACT_TYPES_ROBO || b->_bact_type == BACT_TYPES_MISSLE) ? 0 : yw->_vhclProtos[b->_vehicleID].type_icon;
        f->printf("unit %s %d %d %.1f %.1f %.3f %.3f %.3f %d %d\n", kind, (int)b->_bact_type, (int)b->_owner,
                  b->_position.x, b->_position.z, b->_rotation.m02, b->_rotation.m22,
                  b->_energy_max > 0 ? (float)b->_energy / (float)b->_energy_max : 1.0f, icon, b == yw->_userRobo ? 1 : 0);
    };
    for (NC_STACK_ypabact *robo : yw->_unitsList)
    {
        unit(robo, "robo");
        for (NC_STACK_ypabact *cmd : robo->_kidList)
        {
            unit(cmd, "cmd");
            for (NC_STACK_ypabact *kid : cmd->_kidList)
                unit(kid, "kid");
        }
    }
    delete f;
}

void sb_0x4f6650__sub0(NC_STACK_ypaworld *yw, CmdStream *cmdbuf, int xpos, int ypos, int w, int h)
{
    float v7 = robo_map.field_1D8 / robo_map.field_1E0;
    float v8 = -robo_map.field_1DC / robo_map.field_1E4;
    int v9 = v7 - (w / 2);
    int v23 = w + v9;
    int v10 = v8 - (h / 2);
    int v22 = h + v10;

    sub_4F6114(yw, 4 << robo_map.field_1EE, cmdbuf, v9, v10, v23, v22, robo_map.field_1EE + 50, sub_4F60A4, xpos, ypos);

    if ( !(robo_map.field_1E8 & 0x100) ) // the map, not the radar
    {
        // COOP: Remastered. The HD layers on top (power of the stations, cursors, life of the host stations) do
        // not hang on the owners button: with it off the Classic squares and cursors came back (15-11)
        s_mapHd.on = yw_TopHdOn();
        s_mapHd.owners = s_mapHd.on && (robo_map.field_1EC & 2);
        if ( s_mapHd.on )
        {
            s_mapHd.col0 = v9;
            s_mapHd.row0 = v10;
            s_mapHd.w = w;
            s_mapHd.h = h;
            s_mapHd.xpos = xpos;
            s_mapHd.ypos = ypos;
            s_mapHd.zoom = robo_map.field_1EE;
        }
    }
    if ( (robo_map.field_1EC & 2) && !(yw_TopHdOn() && !(robo_map.field_1E8 & 0x100)) ) // (Remastered: vectors, yw_MapOwnersHd)
        sub_4F6114(yw, 4 << robo_map.field_1EE, cmdbuf, v9, v10, v23, v22, robo_map.field_1EE + 50, sub_4F6048, xpos, ypos);

    if ( robo_map.field_1EC & 1 )
    {
        switch ( robo_map.field_1EE )
        {
        case 0:
            sub_4F6114(yw, 4, cmdbuf, v9, v10, v23, v22, 43, sub_4F5FE0, xpos, ypos);
            break;

        case 1:
            sub_4F6114(yw, 8, cmdbuf, v9, v10, v23, v22, 44, sub_4F5FE0, xpos, ypos);
            break;

        case 2:
            sub_4F6114(yw, 4, cmdbuf, v9 + 2, v10 + 2, v23 + 2, v22 + 2, 42, sub_4F5CEC, xpos, ypos);
            break;

        case 3:
            sub_4F6114(yw, 8, cmdbuf, v9 + 4, v10 + 4, v23 + 4, v22 + 4, 41, sub_4F5CEC, xpos, ypos);
            break;

        case 4:
            sub_4F6114(yw, 16, cmdbuf, v9 + 8, v10 + 8, v23 + 8, v22 + 8, 40, sub_4F5CEC, xpos, ypos);
            break;
        }
    }
}

void sb_0x4f6650(NC_STACK_ypaworld *yw, CmdStream *cmdbuf, int x, int y)
{
    sb_0x4f6650__sub0(yw, cmdbuf, x, y, robo_map.w - robo_map.field_24C, robo_map.h - robo_map.field_250);
    FontUA::set_end(cmdbuf);
}

void sub_4C1814(NC_STACK_ypaworld *yw, int a2, int a3)
{
    float v15 = yw->_mapSize.x * World::CVSectorLength;
    float v12 = yw->_mapSize.y * World::CVSectorLength;

    float v4 = a2 * robo_map.field_1E0;
    float v13 = v4 * 0.5;

    if ( v4 <= v15 )
    {
        if ( robo_map.field_1D8 - v13 >= 0.0 )
        {
            if ( robo_map.field_1D8 + v13 > v15 )
                robo_map.field_1D8 = v15 - v13;
        }
        else
        {
            robo_map.field_1D8 = v13;
        }
    }
    else
    {
        robo_map.field_1D8 = v15 * 0.5;
    }

    float v8 = a3 * robo_map.field_1E4;
    float v14 = v8 * 0.5;

    if ( v8 > v12 )
    {
        robo_map.field_1DC = -v12 * 0.5;
    }
    else
    {
        if ( robo_map.field_1DC + v14 > 0.0 )
        {
            robo_map.field_1DC = -v8 * 0.5;
        }
        else
        {
            if ( robo_map.field_1DC - v14 < -v12 )
                robo_map.field_1DC = -v12 + v14;
        }
    }
}

void MapRoboUpdateMapInt(NC_STACK_ypaworld *yw)
{
    robo_map.buttons[17] = ButtonBox(robo_map.field_244,
                                     robo_map.field_23C,
                                     robo_map.w - robo_map.field_24C,
                                     robo_map.h - robo_map.field_250);

    int v15 = robo_map.x + robo_map.field_244 - (yw->_screenSize.x / 2);
    int v14 = robo_map.y + robo_map.field_23C - (yw->_screenSize.y / 2);

    robo_map.t1_cmdbuf_3.clear();
    sb_0x4f6650(yw, &robo_map.t1_cmdbuf_3, v15, v14);
}

void  sb_0x451034__sub2(NC_STACK_ypaworld *yw)
{
    robo_map.t1_cmdbuf_1.reserve(256);
    robo_map.t1_cmdbuf_2.reserve(256);
    robo_map.t1_cmdbuf_3.reserve(32768);

    robo_map.flags = (GuiBase::FLAG_WITH_HELP | GuiBase::FLAG_CLOSED | GuiBase::FLAG_WITH_CLOSE | GuiBase::FLAG_WITH_DRAGBAR);
    robo_map.field_228 = 8;
    robo_map.field_22C = yw->_guiTiles[10]->map[65].w;
    robo_map.field_230 = yw->_guiTiles[10]->h;
    robo_map.field_234 = 4;
    robo_map.field_238 = yw->_guiTiles[0]->map[113].w;
    robo_map.field_23C = yw->_fontH;
    robo_map.field_240 = yw->_fontHScrollH;
    robo_map.field_244 = yw->_guiTiles[12]->map[65].w;
    robo_map.field_248 = yw->_fontVBScrollW;
    robo_map.field_24C = robo_map.field_248 + robo_map.field_244;
    robo_map.field_250 = robo_map.field_240 + robo_map.field_23C;
    robo_map.field_210 = robo_map.field_248 + 7 * robo_map.field_22C + robo_map.field_244 + 8;
    robo_map.field_212 = robo_map.field_240 + robo_map.field_23C + 96;
    robo_map.field_214 = 32000;
    robo_map.field_216 = 32000;
    robo_map.x = 0;
    robo_map.y = yw->_upScreenBorder;
    robo_map.w = 2 * yw->_screenSize.x / 3;
    robo_map.h = 2 * yw->_screenSize.y / 3;
    robo_map.field_1EE = 4;
    robo_map.field_1EC = 7;
    robo_map.buttons.resize(18);

    robo_map.cmdCommands.reserve(512);
    robo_map.cmdInclude = {&robo_map.t1_cmdbuf_1, &robo_map.t1_cmdbuf_2, &robo_map.t1_cmdbuf_3};

    robo_map.postDraw = sb_0x4f8f64;

    if ( yw->_userRobo )
    {
        robo_map.field_1D8 = yw->_userRobo->_position.x;
        robo_map.field_1DC = yw->_userRobo->_position.z;
    }
    else
    {
        robo_map.field_1DC = -39000.0;
        robo_map.field_1D8 = 39000.0;
    }

    switch ( robo_map.field_1EE )
    {
    case 0:
        robo_map.field_1E4 = 300.0;
        robo_map.field_1E0 = 300.0;
        break;

    case 1:
        robo_map.field_1E4 = 150.0;
        robo_map.field_1E0 = 150.0;
        break;

    case 2:
        robo_map.field_1E4 = 75.0;
        robo_map.field_1E0 = 75.0;
        break;

    case 3:
        robo_map.field_1E4 = 37.5;
        robo_map.field_1E0 = 37.5;
        break;

    case 4:
        robo_map.field_1E4 = 18.75;
        robo_map.field_1E0 = 18.75;
        break;
    }

    robo_map.field_1ED = 0;
    robo_map.field_1E8 = 0;
    robo_map.MapViewMask = cellArea::ViewMask(1);

    robo_map.field_254 = 0.45;
    robo_map.field_258 = 0;
    robo_map.field_25C = 0.95;
    robo_map.field_260 = 0.6;

    robo_map.field_208 = yw->_screenSize.x - robo_map.field_210;
    robo_map.field_20A = yw->_screenSize.y - yw->_downScreenBorder - robo_map.field_212;
    robo_map.field_20C = robo_map.field_210;
    robo_map.field_20E = robo_map.field_212;

    sub_4C157C(yw);
    sub_4C0C00(yw);
    sub_4C0FEC(yw);
    sub_4C1214(yw);
    MapRoboUpdateMapInt(yw);
    sub_4C1814(yw, robo_map.field_1CC - robo_map.field_244, robo_map.field_1D2);
}


void sub_4C32A8(NC_STACK_ypaworld *yw, TMFWinStatus *status)
{
    if ( status->Valid )
    {
        if ( status->Rect.y < yw->_upScreenBorder
                || status->Rect.x + status->Rect.w > yw->_screenSize.x
                || status->Rect.y + status->Rect.h > yw->_screenSize.y - yw->_downScreenBorder )
        {
            status->Valid = false;
        }
    }

    if ( status->Valid )
    {
        if ( yw->_roboMapStatus.Data[4] < yw->_upScreenBorder
                || yw->_roboMapStatus.Data[3] + yw->_roboMapStatus.Data[5] > yw->_screenSize.x
                || yw->_roboMapStatus.Data[6] + yw->_roboMapStatus.Data[4] > yw->_screenSize.y - yw->_downScreenBorder )
            status->Valid = false;
    }
}

void sub_4C1970(NC_STACK_ypaworld *yw, int a2)
{
    if ( a2 == 1 )
        robo_map.field_1EE++;
    else if ( a2 == 2 )
        robo_map.field_1EE--;


    if ( robo_map.field_1EE > 4 )
        robo_map.field_1EE = 4;
    else if ( robo_map.field_1EE < 1 )
        robo_map.field_1EE = 1;

    switch ( robo_map.field_1EE )
    {
    case 0:
        robo_map.field_1E4 = 300.0;
        robo_map.field_1E0 = 300.0;
        break;

    case 1:
        robo_map.field_1E4 = 150.0;
        robo_map.field_1E0 = 150.0;
        break;

    case 2:
        robo_map.field_1E4 = 75.0;
        robo_map.field_1E0 = 75.0;
        break;

    case 3:
        robo_map.field_1E4 = 37.5;
        robo_map.field_1E0 = 37.5;
        break;

    case 4:
        robo_map.field_1E4 = 18.75;
        robo_map.field_1E0 = 18.75;
        break;
    }
}

int sb_0x451034__sub3(NC_STACK_ypaworld *yw)
{
    bzda = bzd();

    int v3 = yw->_screenSize.x - 11 * yw->_iconOrderW;
    bzda.field_8FC = v3 / 4;

    int v5;
    if ( yw->_screenSize.x >= 512 )
        v5 = 7 * yw->_guiTiles[0]->map[87].w;
    else
        v5 = 9 * yw->_guiTiles[0]->map[87].w;

    bzda.field_900 = 2 * v5;
    bzda.field_904 = bzda.field_8FC / 2;
    bzda.field_908 = yw->_iconOrderW + bzda.field_8FC + bzda.field_8FC / 2;
    bzda.field_90C = 2 * yw->_iconOrderW + bzda.field_908 + bzda.field_8FC;
    bzda.field_910 = 5 * yw->_iconOrderW + bzda.field_90C + bzda.field_8FC;
    bzda.field_914 = 1;
    bzda.field_918 = 0;
    bzda.flags = 0;
    bzda.buttons.resize(11);

    bzda.x = 0;
    bzda.y = yw->_screenSize.y - yw->_iconOrderH;
    bzda.w = yw->_screenSize.x;
    bzda.h = yw->_iconOrderH;

    for (int i = 0; i < 11; i++)
        bzda.buttons[i] = ButtonBox();

    bzda.cmdCommands.reserve(1088); 
    bzda.field_1D8 = 0;

    sub_4C3A54(yw);

    bzda.field_8EC = 0;
    bzda.field_8F0 = 0;
    bzda.field_8F4 = 0;
    bzda.field_8F8 = 0;

    if ( bzda.field_1D4 & 1 )
    {
        if ( !(bzda.field_1D8 & 1) )
        {
            bzda.field_1D8 |= 1;
            Input::Engine.AddClickBoxFront(&bzda);
        }
    }

    GuiList::tInit args;
    args.resizeable = false;
    args.numEntries = 8;
    args.shownEntries = 8;
    args.firstShownEntry = 0;
    args.selectedEntry = 0;
    args.maxShownEntries = 16;
    args.withIcon = false;
    args.entryHeight = yw->_fontH;
    args.entryWidth = bzda.field_900;
    args.enabled = true;
    args.vborder = yw->_fontBorderH;
    args.instantInput = true;
    args.keyboardInput = true;

    if ( !gui_lstvw.Init(yw, args) )
        return 0;


    sub_4C32A8(yw, &yw->_roboMapStatus);
    if ( yw->_roboFinderStatus.Valid )
    {
        if ( yw->_roboFinderStatus.Rect.y < yw->_upScreenBorder
                || yw->_roboFinderStatus.Rect.x + yw->_roboFinderStatus.Rect.w > yw->_screenSize.x
                || yw->_roboFinderStatus.Rect.h + yw->_roboFinderStatus.Rect.y > yw->_screenSize.y - yw->_downScreenBorder )
        {
            yw->_roboFinderStatus.Valid = false;
        }
    }

    sub_4C32A8(yw, &yw->_vhclMapStatus);
    if ( yw->_vhclFinderStatus.Valid )
    {
        if ( yw->_vhclFinderStatus.Rect.y < yw->_upScreenBorder
                || yw->_vhclFinderStatus.Rect.w + yw->_vhclFinderStatus.Rect.x > yw->_screenSize.x
                || yw->_vhclFinderStatus.Rect.h + yw->_vhclFinderStatus.Rect.y > yw->_screenSize.y - yw->_downScreenBorder )
        {
            yw->_vhclFinderStatus.Valid = false;
        }
    }

    if ( !yw->_roboMapStatus.Data[5] || !yw->_roboMapStatus.Data[6] )
        yw->_roboMapStatus.Valid = false;

    if ( !yw->_vhclMapStatus.Data[5] || !yw->_vhclMapStatus.Data[6] )
        yw->_vhclMapStatus.Valid = false;

    if ( yw->_roboMapStatus.Valid )
    {
        if ( yw->_roboMapStatus.IsOpen )
        {
            yw->GuiWinOpen(&robo_map);
            yw->GuiWinToFront(&robo_map);
        }
        else
            yw->GuiWinClose(&robo_map);

        robo_map.x = yw->_roboMapStatus.Rect.x;
        robo_map.y = yw->_roboMapStatus.Rect.y;
        robo_map.w = yw->_roboMapStatus.Rect.w;
        robo_map.h = yw->_roboMapStatus.Rect.h;
        robo_map.field_1EC = yw->_roboMapStatus.Data[0];
        robo_map.field_1ED = yw->_roboMapStatus.Data[1];
        robo_map.field_1EE = yw->_roboMapStatus.Data[2];
        robo_map.field_208 = yw->_roboMapStatus.Data[3];
        robo_map.field_20A = yw->_roboMapStatus.Data[4];
        robo_map.field_20C = yw->_roboMapStatus.Data[5];
        robo_map.field_20E = yw->_roboMapStatus.Data[6];

        sub_4C1970(yw, 0);
    }


    if ( yw->_roboFinderStatus.Valid )
    {
        if ( yw->_roboFinderStatus.IsOpen )
        {
            yw->GuiWinOpen(&squadron_manager);
            yw->GuiWinToFront(&squadron_manager);
        }
        else
            yw->GuiWinClose(&squadron_manager);

        squadron_manager.x = yw->_roboFinderStatus.Rect.x;
        squadron_manager.y = yw->_roboFinderStatus.Rect.y;
        squadron_manager.w = yw->_roboFinderStatus.Rect.w;
        squadron_manager.h = yw->_roboFinderStatus.Rect.h;

        squadron_manager.SetRect(yw, -2, -2);
    }

    return 1;
}

void NC_STACK_ypaworld::FFeedback_Init()
{
    _ffTimeStamp = 0;
    _ffEffectType = -1;
    _ffPeriod = 0;
    _ffMagnitude = 0;
}



void create_info_log(NC_STACK_ypaworld *yw)
{
    info_log = yw_infolog();

    GuiList::tInit args;
    args.title = Locale::Text::WinName(Locale::WINNAME_LOG);
    args.resizeable = true;
    args.numEntries = 1;
    args.shownEntries = 6;
    args.firstShownEntry = 0;
    args.selectedEntry = 0;
    args.maxShownEntries = 24;
    args.minShownEntries = 3;
    args.withIcon = false;
    args.entryHeight = yw->_fontH;
    args.entryWidth = 200;
    args.maxEntryWidth = 32000;
    args.minEntryWidth = 2 * (5 * yw->_guiTiles[0]->map[48].w);
    args.enabled = true;
    args.vborder = yw->_fontBorderH;
    args.closeChar = 74;

    if ( info_log.Init(yw, args) )
    {
        if ( yw->_timeStamp )
        {
            std::string tmp = fmt::sprintf("<%02d:%02d:%02d>", (yw->_timeStamp >> 10) / 60 / 60 % 24, (yw->_timeStamp >> 10) / 60 % 60, (yw->_timeStamp >> 10) % 60);
            std::string tmp2 = Locale::Text::Common(Locale::CMN_MISNCONT);
            sprintf(info_log.msgs[0].txt, tmp2.c_str(), tmp.c_str());
        }
        else
        {
            std::string tmp = Locale::Text::Common(Locale::CMN_WELCOME);
            strcpy(info_log.msgs[0].txt, tmp.c_str());
        }

        info_log.msgs[0].field_4 = yw->_timeStamp + 1;
        info_log.field_255C = 0;
        info_log.field_2560 = yw->_timeStamp;
        info_log.field_2564 = 0;
        info_log.field_250 = 127;
        info_log.field_248 = 6 * yw->_guiTiles[0]->map[48].w + 2 * yw->_guiTiles[0]->map[58].w + 12;
    }
}




void create_exit_menu(NC_STACK_ypaworld *yw)
{
    dword_5C8B7C = (yw->_fontH / 2) + yw->_fontH;
    dword_5C8B84 = yw->_fontH / 4;

    int tmp = yw->_guiTiles[0]->GetWidth("WWWWWWW");

    GuiList::tInit args;
    args.title = Locale::Text::WinName(Locale::WINNAME_EXIT);
    args.resizeable = false;
    args.numEntries = 5;
    args.shownEntries = 5;
    args.firstShownEntry = 0;
    args.selectedEntry = 0;
    args.maxShownEntries = 5;
    args.minShownEntries = 5;
    args.withIcon = false;
    args.entryHeight = dword_5C8B7C;
    args.entryWidth = (2 * tmp + 16);
    args.enabled = true;
    args.vborder = yw->_fontBorderH;
    args.staticItems = true;
    args.closeChar = 85;

    if ( exit_menu.Init(yw, args) )
    {
        int v5 = yw->_fontH + exit_menu.upperVborder + dword_5C8B84;

        dword_5C8B80 = 2 * yw->_guiTiles[0]->map[32].w + yw->_fontBorderW;
        dword_5C8B88 = exit_menu.entryWidth - 2 * dword_5C8B80;

        for (int i = 8; i < 13; i++)
        {
            exit_menu.buttons[i] = ButtonBox(dword_5C8B80, (i - 8) * dword_5C8B7C + v5,
                                             dword_5C8B88, yw->_fontH);
        }
    }
}


void sb_0x451034__sub5(NC_STACK_ypaworld *yw)
{
    int v2 = yw->_guiTiles[0]->GetWidth("WWWWWWW") * 3.5 + 16;

    GuiList::tInit args;
    args.title = " ";
    args.resizeable = false;
    args.numEntries = 3;
    args.shownEntries = 3;
    args.firstShownEntry = 0;
    args.selectedEntry = 0;
    args.maxShownEntries = 3;
    args.minShownEntries = 3;
    args.withIcon = false;
    args.entryHeight = yw->_fontH;
    args.entryWidth = v2;
    args.enabled = true;
    args.vborder = yw->_fontBorderH;
    args.staticItems = true;
    args.closeChar = 85;
    args.withHelp = false;

    if ( lstvw2.Init(yw, args) )
    {
        int v1 = yw->_fontH + lstvw2.upperVborder + 2 * lstvw2.entryHeight;

        dword_5BAFA8 = 2 * yw->_guiTiles[0]->map[32].w + yw->_fontBorderW;
        dword_5BAFA0 = (lstvw2.entryWidth - 2 * dword_5BAFA8) / 3;

        lstvw2.buttons.resize(10);

        lstvw2.buttons[8] = ButtonBox(dword_5BAFA8, v1, dword_5BAFA0, lstvw2.entryHeight);

        lstvw2.buttons[9] = ButtonBox(  lstvw2.entryWidth - dword_5BAFA8 - dword_5BAFA0,
                                        v1,
                                        dword_5BAFA0,
                                        lstvw2.entryHeight);

        dword_5BAFA4 = lstvw2.buttons[9].x - (dword_5BAFA0 + lstvw2.buttons[8].x);

        dword_5BAF9C = 0;
    }
}


void sb_0x451034__sub9(NC_STACK_ypaworld *yw)
{
    const std::array<std::string, 14> off_51825C
    {
        "wireless/bar.sklt",
        "wireless/compass.sklt",
        "wireless/frame.sklt",
        "wireless/arrow.sklt",
        "wireless/mgvis.sklt",
        "wireless/grenvis1.sklt",
        "wireless/rockvis1.sklt",
        "wireless/missvis1.sklt",
        "wireless/bombvis1.sklt",
        "wireless/grenvis2.sklt",
        "wireless/rockvis2.sklt",
        "wireless/missvis2.sklt",
        "wireless/bombvis2.sklt",
        "wireless/triangle.sklt"
    };

    sklt_wis *wis = &yw->_hud;

    *wis = sklt_wis();

    wis->field_0 = 1;

    Common::Env.SetPrefix("rsrc", "data:");

    for (int i = 0; i < 14; i++)
    {
        wis->sklts[i] = Nucleus::CInit<NC_STACK_sklt>({{NC_STACK_rsrc::RSRC_ATT_NAME, off_51825C.at(i)}});

        if ( wis->sklts[i] )
            wis->sklts_intern[i] = wis->sklts[i]->GetSkelet();
    }

    float CW, CH;
    GFX::Engine.getAspectCorrection(CW, CH, false);

    if ( yw->_screenSize.x >= 512 )
    {
        wis->field_9E = 8;
        wis->field_96 = 28;
        wis->field_92 = (float)yw->_guiTiles[0]->h / ((float)yw->_screenSize.y * CH);
        wis->field_8E = wis->field_92 * 14.0;
        wis->field_9A = 28;
    }
    else
    {
        wis->field_9E = 6;
        wis->field_96 = 18;
        wis->field_92 = (float)yw->_guiTiles[0]->h * 1.5 / ((float)yw->_screenSize.y * CH);
        wis->field_8E = wis->field_92 * 18.0;
        wis->field_9A = 18;
    }

    wis->field_72 = 0;
    wis->field_8A = (float)(yw->_guiTiles[51]->map[1].w * wis->field_9E + wis->field_9A + wis->field_96) / ((float)yw->_screenSize.x * CW);

    wis->field_72 = 1;
}

void sub_4DA874(NC_STACK_ypaworld *yw)
{
    exit_menu.Free();
}

void sub_46E16C(NC_STACK_ypaworld *yw)
{
    info_log.Free();
}

void sub_4C706C(NC_STACK_ypaworld *yw)
{
    squadron_manager.Free();
}

void sub_4C39A4(NC_STACK_ypaworld *yw)
{
    yw->GuiWinClose( &gui_lstvw );

    if ( bzda.field_1D8 & 1 )
    {
        bzda.field_1D8 &= 0xFFFFFFFE;
        Input::Engine.RemClickBox(&bzda);
    }

    gui_lstvw.Free();
}

void sub_4E1D24()
{
    Input::Engine.RemClickBox(&up_panel);
}

void sub_4E2B24(NC_STACK_ypaworld *yw)
{
    for (int i = 0; i < 14; i++)
    {
        if (yw->_hud.sklts[i])
        {
            yw->_hud.sklts[i]->Delete();
            yw->_hud.sklts[i] = NULL;
            yw->_hud.sklts_intern[i] = NULL;
        }
    }
}

void sub_4C8524(NC_STACK_ypaworld *yw)
{
    lstvw2.Free();
}

void NC_STACK_ypaworld::FFeedback_StopAll()
{
    Input::Engine.ForceFeedback(Input::FF_STATE_STOP, Input::FF_TYPE_ALL);
}

int sb_0x451034(NC_STACK_ypaworld *yw)
{
    if ( yw->_guiLoaded )
        return yw->_guiLoaded;

    yw->_guiDragging = false;
    yw->_guiDragElement = NULL;
    yw->_guiDragDefaultMouse = false;
    yw->_mouseCursorHidden = false;
    yw->_prevMousePos = Common::Point();
    yw->_bactPrevClicked = NULL;

    sb_0x451034__sub9(yw);
    sb_0x451034__sub8(yw);
    sb_0x451034__sub2(yw);
    create_squad_man(yw);
    create_info_log(yw);
    create_exit_menu(yw);
    sb_0x451034__sub5(yw);
    sb_0x451034__sub6(yw);

    yw->ypaworld_func139(&robo_map);
    yw->ypaworld_func139(&squadron_manager);
    yw->ypaworld_func139(&info_log);
    yw->ypaworld_func139(&exit_menu);
    yw->ypaworld_func139(&lstvw2);
    yw->ypaworld_func139(&netgame_wnd);

    if ( !sb_0x451034__sub3(yw) )
    {
        yw->ypaworld_func140(&lstvw2);
        yw->ypaworld_func140(&exit_menu);
        yw->ypaworld_func140(&info_log);
        yw->ypaworld_func140(&squadron_manager);
        yw->ypaworld_func140(&robo_map);
        yw->ypaworld_func140(&netgame_wnd);

        sub_4DA874(yw);
        sub_46E16C(yw);
        sub_4C706C(yw);
        return 0;
    }

    yw->_guiLoaded = true;

    if ( yw->_preferences & World::PREF_CDMUSICDISABLE )
    {
        SFXEngine::SFXe.SetMusicTrack(yw->_levelInfo.MusicTrack, yw->_levelInfo.MusicTrackMinDelay, yw->_levelInfo.MusicTrackMaxDelay);
        SFXEngine::SFXe.PlayMusicTrack();
    }

    return 1;
}


static void yw_DrawRatingsHd(NC_STACK_ypaworld *yw);
static void yw_DrawCreateListHd(NC_STACK_ypaworld *yw);

void sb_0x4d7c08__sub0__sub1()
{
    if ( bzda.IsOpen() )
    {
        GFX::Engine.ProcessDrawSeq(bzda.cmdCommands, &bzda.cmdInclude);

        if ( gui_lstvw.IsOpen() && !yw_TopHdOn() )
            GFX::Engine.ProcessDrawSeq(gui_lstvw.cmdCommands, &gui_lstvw.cmdInclude);
    }
}


// COOP (Remastered, 08-12): the big map (~21000 HD pieces a frame at 3440x1440, it halved the frame rate) is drawn
// into a texture and reused until something in it changes, and redrawn at least every 33 ms so the units move at
// 30 a second (the idea of UA Reforged, Amelia Aura: its map is only drawn again when something changes and its
// moving units up to 30 times a second). Changes: the window (place, size, zoom, scroll, layers, dragging), what
// its window commands draw, the mouse over it or a button down there. UA_MAPCACHE=0: drawn every frame as before
struct MapCacheKey
{
    int x = 0, y = 0, w = 0, h = 0, zoom = 0, layers = 0, flags = 0, sw = 0, sh = 0, mx = -1, my = -1, buttons = 0;
    float sx = 0, sy = 0;
    uint64_t body = 0;
    bool skin = false;
    int faction = 0;
    bool operator==(const MapCacheKey &k) const
    {
        return x == k.x && y == k.y && w == k.w && h == k.h && zoom == k.zoom && layers == k.layers && flags == k.flags &&
               sw == k.sw && sh == k.sh && mx == k.mx && my == k.my && buttons == k.buttons && sx == k.sx && sy == k.sy &&
               body == k.body && skin == k.skin && faction == k.faction;
    }
};
static MapCacheKey s_mapCacheKey;
// the key as it was before the map was drawn this frame: its unit layer (postDraw) rewrites one of the included
// streams, so a key taken after drawing never matched the next frame's (08-12: not one replay in 600 frames)
static MapCacheKey s_mapCacheKeyBefore, s_mapCacheKeyPrev;
static bool s_mapCacheStable = false; // the key is the same as the last frame's: worth capturing
static uint32_t s_mapCacheTime = 0;
static int s_mapCacheFails = 0;

static MapCacheKey MapCacheKeyNow(NC_STACK_ypaworld *yw)
{
    MapCacheKey k;
    k.x = robo_map.x; k.y = robo_map.y; k.w = robo_map.w; k.h = robo_map.h;
    k.zoom = robo_map.field_1EE; k.layers = robo_map.field_1EC; k.flags = robo_map.field_1E8;
    k.sx = robo_map.field_1D8; k.sy = robo_map.field_1DC;
    k.sw = yw->_screenSize.x; k.sh = yw->_screenSize.y;
    k.skin = GFX::Engine.HdSkin; k.faction = GFX::Engine.HudFaction;
    // what the window commands draw (frame, buttons, the terrain tiles)
    uint64_t h = 1469598103934665603ULL;
    auto mix = [&](const CmdStream &c){ for (uint8_t b : c) { h ^= b; h *= 1099511628211ULL; } h ^= c.size(); h *= 1099511628211ULL; };
    mix(robo_map.cmdCommands);
    for (const CmdStream *c : robo_map.cmdInclude)
        if ( c )
            mix(*c);
    k.body = h;
    // UA_MAPCACHEDIFF (tests): which stream of the map changes between two calls, and the first bytes that differ
    static const bool diff = SDL_getenv("UA_MAPCACHEDIFF") != NULL;
    if ( diff )
    {
        static std::vector<CmdStream> prev;
        static int calls = 0;
        std::vector<CmdStream> now;
        now.push_back(robo_map.cmdCommands);
        for (const CmdStream *c : robo_map.cmdInclude)
            now.push_back(c ? *c : CmdStream());
        if ( ++calls % 300 == 0 && prev.size() == now.size() )
            for (size_t i = 0; i < now.size(); i++)
                if ( now[i] != prev[i] )
                {
                    size_t j = 0;
                    while ( j < now[i].size() && j < prev[i].size() && now[i][j] == prev[i][j] ) j++;
                    std::string a, b;
                    for (size_t q = j > 8 ? j - 8 : 0; q < j + 24; q++)
                    {
                        a += q < prev[i].size() ? fmt::sprintf("%02x", prev[i][q]) : "--";
                        b += q < now[i].size() ? fmt::sprintf("%02x", now[i][q]) : "--";
                        if ( q + 1 == j ) { a += "|"; b += "|"; }
                    }
                    ypa_log_out("COOP MAP DIFF stream %d/%d size %d->%d at %d: %s / %s\n", (int)i, (int)now.size(), (int)prev[i].size(), (int)now[i].size(), (int)j, a.c_str(), b.c_str());
                }
        prev = now;
    }
    // the mouse over the map (in interface px), or a button down anywhere
    int mx = 0, my = 0;
    const uint32_t bt = SDL_GetMouseState(&mx, &my);
    const Common::Point p = GFX::Engine.ConvertPosTo2DStuff(Common::Point(mx, my));
    if ( bt || (p.x >= robo_map.x && p.x < robo_map.x + robo_map.w && p.y >= robo_map.y && p.y < robo_map.y + robo_map.h) )
    {
        k.mx = p.x; k.my = p.y; k.buttons = bt;
    }
    // UA_TESTMAPWIGGLE (tests): as if the mouse moved over the map every frame (for the cost of the cache misses)
    static const bool wiggle = SDL_getenv("UA_TESTMAPWIGGLE") != NULL;
    if ( wiggle )
    {
        static int n = 0;
        k.mx = n++; // MapCacheKeyNow runs once a frame (MapCacheFresh)
    }
    return k;
}

static bool MapCacheWanted()
{
    // UA_MAPCACHE=0: drawn every frame as before (level 15 at 3440x1440, map open, mouse still: 256 fps without
    // the cache, 497 with it; the mouse moving over the map: the same as without)
    static const bool off = SDL_getenv("UA_MAPCACHE") && !atoi(SDL_getenv("UA_MAPCACHE"));
    return !off && s_mapCacheFails <= 3;
}

// UA_HUDPARTS (tests): every 600 map frames, how many were replayed and why the others were drawn
static void MapCacheStat(int why)
{
    static const bool on = SDL_getenv("UA_HUDPARTS") != NULL;
    static int n[8], frames;
    if ( !on ) return;
    n[why]++;
    if ( ++frames < 600 ) return;
    ypa_log_out("COOP MAP CACHE stats: replay %d, no cache %d, time %d, window %d, body %d, mouse %d, other %d\n", n[0], n[1], n[2], n[3], n[4], n[5], n[6]);
    memset(n, 0, sizeof(n)); frames = 0;
}

static bool MapCacheFresh(NC_STACK_ypaworld *yw)
{
    s_mapCacheKeyPrev = s_mapCacheKeyBefore;
    s_mapCacheKeyBefore = MapCacheKeyNow(yw);
    // while it changes every frame (the mouse moving over the map, scrolling) it is drawn straight: a capture
    // that is not replayed costs more than drawing it
    s_mapCacheStable = s_mapCacheKeyBefore == s_mapCacheKeyPrev;
    if ( !GFX::Engine.HudCacheOk() )
        return MapCacheStat(1), false;
    if ( SDL_GetTicks() - s_mapCacheTime >= 33 )
        return MapCacheStat(2), false;
    const MapCacheKey &k = s_mapCacheKeyBefore, &o = s_mapCacheKey;
    if ( k == o )
        return MapCacheStat(0), true;
    if ( k.x != o.x || k.y != o.y || k.w != o.w || k.h != o.h || k.zoom != o.zoom || k.layers != o.layers || k.flags != o.flags || k.sx != o.sx || k.sy != o.sy )
        MapCacheStat(3);
    else if ( k.body != o.body )
        MapCacheStat(4);
    else if ( k.mx != o.mx || k.my != o.my || k.buttons != o.buttons )
        MapCacheStat(5);
    else
        MapCacheStat(6);
    return false;
}

static void MapCacheMade(NC_STACK_ypaworld *yw, bool ok)
{
    s_mapCacheKey = s_mapCacheKeyBefore;
    s_mapCacheTime = SDL_GetTicks();
    if ( !ok && s_mapCacheFails <= 3 && ++s_mapCacheFails > 3 )
        ypa_log_out("COOP MAP CACHE: the map draws outside the GPU pieces, drawn every frame from now on\n");
    if ( ok )
        s_mapCacheFails = 0;
}

// Tests: UA_TESTSWTILES=1 (Remastered): from 4 s of game, instead of the interface, every tileset drawn whole on a
// grey 2D layer, for each HUD faction and with the HD skin off and on, once the old way (tiles without HD picture
// on the 2D layer) and once as GPU pieces (SwTileGpu); the two shots compared pixel by pixel ("COOP SWTILES" in the
// log; pages that differ saved to env:snaps/swtiles_<set>_<faction>_<skin>_{a,b}.ppm). Exits at the end.
static void TestSaveRgb(const std::string &name, const uint8_t *buf, int w, int h)
{
    FSMgr::FileHandle *fil = uaOpenFileAlloc(fmt::sprintf("env:snaps/%s.ppm", name.c_str()), "wb");
    if ( !fil )
        return;
    fil->printf("P6\n#swtiles\n%d %d\n255\n", w, h);
    for (int j = 0; j < h; j++)
        fil->write(buf + 3 * w * (h - 1 - j), 3 * w);
    delete fil;
}

static bool TestSwTilesPage(NC_STACK_ypaworld *yw)
{
    static const bool on = SDL_getenv("UA_TESTSWTILES") != NULL;
    if ( !on || !GFX::Engine.Remaster() )
        return false;
    static int t0 = -1;
    if ( t0 < 0 ) t0 = yw->_timeStamp;
    if ( yw->_timeStamp - t0 < 4000 )
        return false;

    static std::vector<int> sets;
    static size_t combo = 0;
    static int frame = 0, gpuTiles = 0, bad = 0;
    static uint8_t *shotA = NULL;
    if ( sets.empty() )
    {
        for (size_t i = 0; i < yw->_guiTiles.size(); i++)
        {
            TileMap *t = yw->_guiTiles[i];
            if ( !t ) continue;
            bool any = false;
            for (int c = 1; c < 256; c++)
                any |= t->map[c].w > 0 && t->map[c].h > 0;
            if ( any ) sets.push_back(i);
        }
        ypa_log_out("COOP SWTILES: %d tilesets, %d pages\n", (int)sets.size(), (int)sets.size() * 8);
    }
    const size_t combos = sets.size() * 8;
    if ( combo >= combos )
    {
        std::string l;
        for (const auto &p : GFX::Engine.SwTileSeen)
            l += fmt::sprintf(" %d:%d", p.first, p.second);
        ypa_log_out("COOP SWTILES END: %d pages differ; tiles drawn as GPU pieces (set:code, %d):%s\n", bad, (int)GFX::Engine.SwTileSeen.size(), l.c_str());
        exit(0);
    }
    const int set = sets[combo / 8], faction = (combo / 2) % 4, skin = combo % 2;
    const bool old = frame < 4;
    GFX::Engine.SwTileOld = old;
    GFX::Engine.HudFaction = faction;
    GFX::Engine.HdSkin = skin;
    if ( frame == 0 )
        GFX::Engine.SwTileCount = 0;
    if ( frame == 4 || frame == 8 )
    {
        int w = 0, h = 0;
        uint8_t *b = GFX::Engine.MakeScreenCopy(&w, &h);
        if ( frame == 4 )
        {
            free(shotA);
            shotA = b;
        }
        else
        {
            int diff = 0, x0 = w, y0 = h, x1 = -1, y1 = -1;
            for (int j = 0; j < h; j++)
                for (int i = 0; i < w; i++)
                {
                    const uint8_t *pa = shotA + 3 * (j * w + i), *pb = b + 3 * (j * w + i);
                    int d = std::max(abs(pa[0] - pb[0]), std::max(abs(pa[1] - pb[1]), abs(pa[2] - pb[2])));
                    if ( d > 24 )
                    {
                        diff++;
                        x0 = std::min(x0, i); x1 = std::max(x1, i);
                        y0 = std::min(y0, h - 1 - j); y1 = std::max(y1, h - 1 - j);
                    }
                }
            ypa_log_out("COOP SWTILES set %d faction %d skin %d: gpu tiles %d, pixels different %d%s\n", set, faction, skin, gpuTiles, diff,
                        diff ? fmt::sprintf(" (box %d,%d-%d,%d)", x0, y0, x1, y1).c_str() : "");
            if ( diff )
            {
                bad++;
                TestSaveRgb(fmt::sprintf("swtiles_%d_%d_%d_a", set, faction, skin), shotA, w, h);
                TestSaveRgb(fmt::sprintf("swtiles_%d_%d_%d_b", set, faction, skin), b, w, h);
            }
            free(b);
            combo++;
            frame = -1;
        }
    }
    if ( frame == 7 )
        gpuTiles = GFX::Engine.SwTileCount;
    frame++;

    // the page: the whole tileset, row after row, on grey
    GFX::Engine.TestFill2D(96, 96, 96);
    TileMap *t = yw->_guiTiles[set];
    CmdStream buf;
    buf.reserve(4096);
    FontUA::select_tileset(&buf, set);
    int x = 8, y = 8, rowH = 0;
    for (int c = 1; c < 256; c++)
    {
        const int tw = t->map[c].w, th = t->map[c].h;
        if ( tw <= 0 || th <= 0 ) continue;
        if ( x + tw + 8 > yw->_screenSize.x ) { x = 8; y += rowH + 6; rowH = 0; }
        if ( y + th > yw->_screenSize.y ) break;
        FontUA::set_xpos(&buf, x);
        FontUA::set_ypos(&buf, y);
        FontUA::store_u8(&buf, c);
        x += tw + 6;
        rowH = std::max(rowH, th);
    }
    FontUA::set_end(&buf);
    GFX::Engine.ProcessDrawSeq(buf);
    return true;
}

// Tests: UA_HUDPARTS=1 logs where sb_0x4d7c08__sub0 (the 2D game interface) spends its CPU, every 600 frames
namespace HudParts
{
    static const bool on = SDL_getenv("UA_HUDPARTS") != NULL;
    enum { PRE, S4HUD, S4LIFE, S4CURS, S4PICK, S4MARKS, SUB4, MAP, SQUAD, OTHERWIN, SUB02, TIP, BAR, TOPBAR, SUB1, REST, N };
    static const char *names[N] = {"pre", "s4hud", "s4life", "s4curs", "s4pick", "s4marks", "s4draw", "map", "squad", "otherwin", "sub0+2", "tooltip", "bar", "topbar", "sub1", "rest"};
    static double acc[N];
    static uint64_t last;
    static int frames;
    static void Start() { if ( on ) last = SDL_GetPerformanceCounter(); }
    static void Mark(int i)
    {
        if ( !on ) return;
        uint64_t now = SDL_GetPerformanceCounter();
        acc[i] += (now - last) * 1000.0 / SDL_GetPerformanceFrequency();
        last = now;
    }
    static void Frame()
    {
        if ( !on || ++frames < 600 ) return;
        std::string l;
        for (int i = 0; i < N; i++) { l += fmt::sprintf(" %s %.3f", names[i], acc[i] / frames); acc[i] = 0; }
        ypa_log_out("COOP HUDPARTS ms/frame:%s\n", l.c_str());
        frames = 0;
    }
}

void sb_0x4d7c08__sub0(NC_STACK_ypaworld *yw)
{
    HudParts::Start();
    // COOP: for the blink detector of the HUD (HudWatch, gfx.cpp) and UA_TESTPIX, only when one of them is on
    static const bool flickerTests = SDL_getenv("UA_FLICKERWATCH") || SDL_getenv("UA_TESTPIX");
    if ( flickerTests )
    {
        static const NC_STACK_ypabact *lastUnit = NULL;
        static int unitSince = 0;
        if ( lastUnit != yw->_userUnit )
        {
            lastUnit = yw->_userUnit;
            unitSince = yw->_timeStamp;
        }
        int open = 0;
        for (GuiBase *g : yw->_guiActive)
            open += !(g->flags & 0x20);
        GFX::Engine.FlickerContext = fmt::sprintf("t %d ms, frame %d ms, unit type %d status %d (for %d ms), windows %d of %d, map %d zoom %d, create %d, net %d",
            (int)yw->_timeStamp, (int)yw->_frameTime, (int)yw->_userUnit->_bact_type, (int)yw->_userUnit->_status, (int)yw->_timeStamp - unitSince,
            open, (int)yw->_guiActive.size(), (int)robo_map.IsOpen(), (int)robo_map.field_1EE, (int)gui_lstvw.IsOpen(), (int)yw->_isNetGame);
    }

    if ( yw->_userUnit->_bact_type != BACT_TYPES_MISSLE )
    {
        GFX::Engine.HdSkin = yw_TopHdOn(); // COOP: window skin in HD (fonts 0, 6, 9, 11-13, 24, 25)

        // COOP (Remastered): build every HD atlas on the first frame of the game (each one loads up to 256
        // pictures: done the first time a font is shown, it was a hitch in the middle of the game)
        // COOP: the interface takes the colour of the faction we play (11a-d, see HdFactionTile); the first
        // frame with a faction builds its atlases
        if ( yw->_userRobo )
        {
            const int owner = yw->_userRobo->_owner;
            GFX::Engine.HudFaction = owner == 4 ? 1 : (owner == 6 ? 2 : (owner == 3 ? 3 : 0));
        }
        static int hdWarm = -1;
        if ( yw_TopHdOn() && hdWarm != GFX::Engine.HudFaction )
        {
            hdWarm = GFX::Engine.HudFaction;
            uint32_t t0 = SDL_GetTicks();
            static const int sets[] = {0, 1, 3, 4, 6, 8, 9, 10, 11, 12, 13, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 28,
                                       40, 41, 42, 43, 44, 50, 51, 52, 53, 54, 59, 60, 61};
            for (int ts : sets)
                GFX::Engine.HdTileAt(ts, 0);
            ypa_log_out("COOP HD: atlases ready in %d ms\n", (int)(SDL_GetTicks() - t0));
        }

        // COOP: log the hitches (frames over 80 ms) to find what causes them in a real game
        {
            static uint32_t last = 0, lastLog = 0;
            uint32_t now = SDL_GetTicks();
            if ( last && now - last > 80 && yw->_netDriver )
                NetDiag::SlowFrame(now - last);
            if ( last && now - last > 80 && now - lastLog > 2000 )
            {
                lastLog = now;
                ypa_log_out("COOP SLOW FRAME: %d ms (remaster %d, windows %d, map zoom %d)\n", (int)(now - last),
                            (int)GFX::Engine.Remaster(), (int)yw->_guiActive.size(), (int)robo_map.field_1EE);
            }
            last = now;
        }
        if ( TestSwTilesPage(yw) )
        {
            GFX::Engine.HdSkin = false;
            return;
        }
        HudParts::Mark(HudParts::PRE);
        sb_0x4d7c08__sub0__sub4(yw);
        HudParts::Mark(HudParts::SUB4);

        for(GuiBaseList::iterator it = yw->_guiActive.begin(); it != yw->_guiActive.end(); it++)
        {
            GuiBase *lstnode = *it;
            if ( !(lstnode->flags & 0x20) )
            {
                if ( lstnode->flags & GuiBase::FLAG_ICONIFED )
                {
                    GFX::Engine.ProcessDrawSeq(lstnode->iconString);
                }
                else
                {
                    // COOP (Remastered): a window hides what the native layer has below it
                    if ( GFX::Engine.Remaster() )
                        GFX::Engine.HudClearRect(lstnode->x, lstnode->y, lstnode->w, lstnode->h);

                    // COOP (Remastered, 08-12): the big map is drawn into a texture and reused (MapCacheFresh)
                    const bool mapCache = lstnode == &robo_map && GFX::Engine.Remaster() && MapCacheWanted();
                    if ( mapCache && MapCacheFresh(yw) )
                    {
                        GFX::Engine.HudCacheReplay();
                        HudParts::Mark(HudParts::MAP);
                        continue;
                    }
                    const bool mapCapture = mapCache && s_mapCacheStable;
                    if ( mapCapture )
                        GFX::Engine.HudCaptureBegin();

                    GFX::Engine.ProcessDrawSeq(lstnode->cmdCommands, &lstnode->cmdInclude);

                    if ( lstnode->postDraw )
                        lstnode->postDraw(yw);

                    if ( mapCapture )
                        MapCacheMade(yw, GFX::Engine.HudCaptureEnd(lstnode->x, lstnode->y, lstnode->w, lstnode->h));
                }
            }
            HudParts::Mark(lstnode == &robo_map ? HudParts::MAP : (lstnode == &squadron_manager ? HudParts::SQUAD : HudParts::OTHERWIN));
        }

        if ( yw->_userUnit->_status != BACT_STATUS_DEAD )
        {
            sb_0x4d7c08__sub0__sub0(yw);
            sb_0x4d7c08__sub0__sub2(yw);
        }
        HudParts::Mark(HudParts::SUB02);
        draw_tooltip(yw);
        HudParts::Mark(HudParts::TIP);
        if ( s_barScale > 1.0 )
            GFX::Engine.ProcessDrawSeqBar(up_panel.cmdCommands, s_barW, up_panel.field_1CC);
        else
            GFX::Engine.ProcessDrawSeq(up_panel.cmdCommands, &up_panel.cmdInclude);
        HudParts::Mark(HudParts::BAR);
        yw_DrawTopBarHd(yw);
        HudParts::Mark(HudParts::TOPBAR);
        sb_0x4d7c08__sub0__sub1();
        HudParts::Mark(HudParts::SUB1);
        if ( yw_TopHdOn() && bzda.IsOpen() && gui_lstvw.IsOpen() )
        {
            yw_DrawCreateListHd(yw);
            yw_DrawRatingsHd(yw);
        }
        GFX::Engine.HdSkin = false;
    }
    HudParts::Mark(HudParts::REST);
    HudParts::Frame();
}


void buy_list_update_sub(NC_STACK_ypaworld *yw, int a2, GuiList *lstvw, CmdStream *cur, char a5, const std::string &a6, int a7)
{
    int v33 = lstvw->entryWidth - 2 * yw->_fontBorderW;

    FontUA::ColumnItem v24[3];

    int v14;
    int v15;
    int v16;
    int v17;

    if ( a2 )
    {
        FontUA::set_txtColor(cur, yw->_iniColors[62].r, yw->_iniColors[62].g, yw->_iniColors[62].b);

        v14 = 9;
        v15 = 98;
        v16 = 99;
        v17 = 100;
    }
    else
    {
        FontUA::set_txtColor(cur, yw->_iniColors[61].r, yw->_iniColors[61].g, yw->_iniColors[61].b);

        v14 = 0;
        v16 = 102;
        v15 = 102;
        v17 = 102;
    }

    int v19 = yw->_guiTiles[v14]->map[48].w;

    v24[0].txt = a5;
    v24[0].fontID = 28;
    v24[0].width = squadron_manager.field_2CC;
    v24[0].prefixChar = 0;
    v24[0].postfixChar = 0;
    v24[0].spaceChar = 64;
    v24[0].flags = 4;

    v24[1].fontID = v14;
    v24[1].spaceChar = v16;
    v24[1].prefixChar = v15;
    v24[1].txt = a6;
    v24[1].flags = 37;
    v24[1].width = v33 - squadron_manager.field_2CC - 5 * v19;
    v24[1].postfixChar = 0;

    v24[2].txt = fmt::sprintf("%d", a7);
    v24[2].fontID = v14;
    v24[2].spaceChar = v16;
    v24[2].postfixChar = v17;
    v24[2].width = 5 * v19;
    v24[2].flags = 42;
    v24[2].prefixChar = 0;

    FontUA::select_tileset(cur, 0);

    FontUA::store_u8(cur, 123);

    FontUA::select_tileset(cur, v14);

    FontUA::op10(cur, squadron_manager.field_2CC);

    FontUA::store_u8(cur, v16);

    FontUA::add_xpos(cur, -squadron_manager.field_2CC);

    FormateColumnItem(yw, cur, 3, v24);

    FontUA::select_tileset(cur, 0);

    FontUA::store_u8(cur, 125);

    FontUA::next_line(cur);
}

float NC_STACK_ypaworld::sub_4498F4()
{
    float v3 = 1.0;

    if ( NetRules() ) // COOP campaign: no unit limit
    {
        if ( _levelUnitLimitType == 2 )
        {
            int v1 = _countUnitsPerOwner[_userRobo->_owner] - _levelUnitLimit;
            if ( v1 > 0 )
                v3 = (_levelUnitLimitArg * v1) * 0.01 + 1.0;
        }
    }

    return v3;
}

// COOP (Remastered): the create list drawn in HD in the faction style of the HUD (yw_DrawCreateListHd);
// the rows are recorded when the list is laid out, the clicks still go to the GuiList
struct TCreateRowHd { uint8_t icon; std::string name; int cost; bool sel; };
static std::vector<TCreateRowHd> s_createHd;

void gui_update_create_btn__sub0(NC_STACK_ypaworld *yw)
{
    gui_lstvw.itemBlock.clear();
    s_createHd.clear();
    Input::Engine.RemClickBox(&gui_lstvw);
    Input::Engine.AddClickBoxFront(&gui_lstvw);

    gui_lstvw.numEntries = bzda.field_8E8;
    gui_lstvw.selectedEntry = bzda.field_8F8;

    if ( gui_lstvw.maxShownEntries >= bzda.field_8E8 )
        gui_lstvw.shownEntries = bzda.field_8E8;
    else
        gui_lstvw.shownEntries = gui_lstvw.maxShownEntries;

    if ( gui_lstvw.firstShownEntries + gui_lstvw.shownEntries > gui_lstvw.numEntries )
        gui_lstvw.firstShownEntries = gui_lstvw.numEntries - gui_lstvw.shownEntries;

    gui_lstvw.SetRect(yw, -2, -2);

    gui_lstvw.x = bzda.field_904 + bzda.x;
    gui_lstvw.y = bzda.field_918 + bzda.y - gui_lstvw.h;

    gui_lstvw.ItemsPreLayout(yw, &gui_lstvw.itemBlock, 0, "uvw");

    for (int i = 0; i < gui_lstvw.shownEntries; i++ )
    {
        int v21 = 0;
        int v3 = i + gui_lstvw.firstShownEntries;

        if ( bzda.field_4DC[ v3 ].i == 1 )
        {
            int v5 = bzda.field_4DC[ v3 ].d;

            const World::TVhclProto &proto = yw->_vhclProtos[v5];

            int v17 = dround(yw->sub_4498F4() * 2 * proto.energy / 100.0);

            const std::string v8 = yw->GetVehicleName(proto);

            if ( v3 == gui_lstvw.selectedEntry )
                v21 = 1;

            buy_list_update_sub(yw, v21, &gui_lstvw, &gui_lstvw.itemBlock, proto.type_icon, v8, v17);
            s_createHd.push_back({(uint8_t)proto.type_icon, v8, v17, v21 != 0});
        }
        else if ( bzda.field_4DC[ v3 ].i == 2 )
        {
            int v9 = bzda.field_4DC[ v3 ].d;
            const World::TBuildingProto &v10 = yw->_buildProtos[v9];

            int v18 = dround(yw->sub_4498F4() * v10.Energy / 100.0);
            
            std::string v13;
            if ( yw->NetRules() )
                v13 = yw->GetBuildingName(v10, true);
            else
                v13 = yw->GetBuildingName(v10, false);
                
            if ( v3 == gui_lstvw.selectedEntry )
                v21 = 1;

            buy_list_update_sub(yw, v21, &gui_lstvw, &gui_lstvw.itemBlock, v10.TypeIcon, v13, v18);
            s_createHd.push_back({(uint8_t)v10.TypeIcon, v13, v18, v21 != 0});
        }
    }

    gui_lstvw.ItemsPostLayout(yw, &gui_lstvw.itemBlock, 0, "xyz");

    FontUA::set_end(&gui_lstvw.itemBlock);
}


void gui_update_create_btn(NC_STACK_ypaworld *yw, CmdStream *cur)
{
    if ( yw->_userUnit->_status == BACT_STATUS_DEAD )
    {
        bzda.buttons[0] = ButtonBox(); //create_btn

        FontUA::select_tileset(cur, 23);
        FontUA::store_u8(cur, 67);

        yw->GuiWinClose( &gui_lstvw );
    }
    else
    {
        bzda.buttons[0] = ButtonBox(bzda.field_904, bzda.field_918, yw->_iconOrderW, yw->_iconOrderH);

        if ( !(bzda.field_1CC & 0x16) )
        {
            bzda.buttons[0] = ButtonBox(); //create_btn

            FontUA::select_tileset(cur, 23);
            FontUA::store_u8(cur, 67);
        }
        else
        {
            if ( bzda.field_1D0 & 0x16 )
            {
                if ( gui_lstvw.IsOpen() )
                    gui_update_create_btn__sub0(yw);

                FontUA::select_tileset(cur, 22);
            }
            else
            {
                FontUA::select_tileset(cur, 21);
            }

            int v9 = bzda.field_1D0 & 0x16;

            if (v9 == 0x10)
                FontUA::store_u8(cur, 70);
            else if (v9 == 4)
                FontUA::store_u8(cur, 68);
            else if (v9 == 2)
                FontUA::store_u8(cur, 67);
            else
                FontUA::store_u8(cur, 67);
        }
    }
}

void gui_update_map_squad_btn(NC_STACK_ypaworld *yw, CmdStream *cur)
{
    if ( yw->_userUnit->_status == BACT_STATUS_DEAD )
    {
        FontUA::select_tileset(cur, 23);

        FontUA::store_u8(cur, 72);
        FontUA::store_u8(cur, 73);

        bzda.buttons[2] = ButtonBox(); //map_btn
        bzda.buttons[3] = ButtonBox(); //squad_btn

        yw->GuiWinClose( &robo_map );
        yw->GuiWinClose( &squadron_manager );
        yw->GuiWinClose( &info_log );
    }
    else
    {
        int v8 = bzda.field_908;

        for (int i = 2; i < 4; i++)
        {
            bzda.buttons[i] = ButtonBox(v8, bzda.field_918, yw->_iconOrderW, yw->_iconOrderH);

            v8 += yw->_iconOrderW;
        }

        if ( robo_map.IsClosed() )
            FontUA::select_tileset(cur, 21);
        else
            FontUA::select_tileset(cur, 22);

        FontUA::store_u8(cur, 72);

        if ( squadron_manager.IsClosed() )
            FontUA::select_tileset(cur, 21);
        else
            FontUA::select_tileset(cur, 22);

        FontUA::store_u8(cur, 73);
    }
}

void gui_update_player_panel(NC_STACK_ypaworld *yw, CmdStream *cur)
{
    int v35 = 0;

    if ( yw->_userRobo == yw->_userUnit )
    {
        if ( !yw->_cmdrsRemap.empty() )
            v35 = 0x80;

        if ( bzda.field_8DC )
            v35 |= 0x40;
    }
    else if ( yw->_userUnit->_status == BACT_STATUS_DEAD )
    {
        v35 = 0x90;
    }
    else if ( yw->_playerInHSGun )
    {
        v35 = 0x90;

        if ( bzda.field_8DC > 1 )
            v35 = 0xD0;
    }
    else if ( yw->_userUnit->IsParentMyRobo() )
    {
        v35 = 0x10;

        if ( yw->_userUnit->_bact_type == BACT_TYPES_GUN )
        {
            if ( !yw->_cmdrsRemap.empty() )
                v35 = 0x90;
        }
        else if ( yw->_cmdrsRemap.size() > 1 )
            v35 = 0x90;

        if ( !yw->_userUnit->_kidList.empty() )
            v35 |= 0x40;
    }
    else
    {
        v35 = 0x70;

        if ( yw->_userUnit->_bact_type == BACT_TYPES_GUN )
        {
            if ( !yw->_cmdrsRemap.empty() )
                v35 = 0xF0;
        }
        else if ( yw->_cmdrsRemap.size() > 1 )
            v35 = 0xF0;
    }

    if ( yw->_userRobo->_status == BACT_STATUS_DEAD )
        v35 = 0;

    if ( bzda.field_1CC & 8 )
    {
        bzda.buttons[1] = ButtonBox(bzda.field_90C, bzda.field_918, yw->_iconOrderW, yw->_iconOrderH); //into_vhcl_btn

        if ( bzda.field_1D0 & 8 )
            FontUA::select_tileset(cur, 22);
        else
            FontUA::select_tileset(cur, 21);

        FontUA::store_u8(cur, 69);
    }
    else
    {
        bzda.buttons[1] = ButtonBox();

        FontUA::select_tileset(cur, 23);
        FontUA::store_u8(cur, 69);
    }


    if ( v35 & 0x10 )
    {
        bzda.buttons[4] = ButtonBox(yw->_iconOrderW + bzda.field_90C, bzda.field_918, yw->_iconOrderW, yw->_iconOrderH); //to_host_btn

        if ( bzda.field_91C & 0x10 )
            FontUA::select_tileset(cur, 22);
        else
            FontUA::select_tileset(cur, 21);

        FontUA::store_u8(cur, 81);
    }
    else
    {
        bzda.buttons[4] = ButtonBox(); //to_host_btn

        FontUA::select_tileset(cur, 23);
        FontUA::store_u8(cur, 81);
    }

    if ( v35 & 0x20 )
    {
        bzda.buttons[5] = ButtonBox(bzda.field_90C + 2 * yw->_iconOrderW, bzda.field_918, yw->_iconOrderW, yw->_iconOrderH); //to_leader_btn

        if ( bzda.field_91C & 0x20 )
            FontUA::select_tileset(cur, 22);
        else
            FontUA::select_tileset(cur, 21);

        FontUA::store_u8(cur, 82);
    }
    else
    {
        bzda.buttons[5] = ButtonBox(); // to_leader_btn

        FontUA::select_tileset(cur, 23);
        FontUA::store_u8(cur, 82);
    }

    if ( v35 & 0x40 )
    {
        if ( !bzda.field_8DC || (yw->_userRobo != yw->_userUnit && !yw->_playerInHSGun) )
        {
            bzda.buttons[6] = ButtonBox(bzda.field_90C + 3 * yw->_iconOrderW, bzda.field_918, yw->_iconOrderW, yw->_iconOrderH); //turrets_btn

            if ( bzda.field_91C & 0x40 )
                FontUA::select_tileset(cur, 22);
            else
                FontUA::select_tileset(cur, 21);

            FontUA::store_u8(cur, 83);
        }
        else
        {
            bzda.buttons[6] = ButtonBox(bzda.field_90C + 3 * yw->_iconOrderW, bzda.field_918, yw->_iconOrderW, yw->_iconOrderH); //turrets_btn

            if ( bzda.field_91C & 0x40 )
                FontUA::select_tileset(cur, 22);
            else
                FontUA::select_tileset(cur, 21);

            FontUA::store_u8(cur, 66);
        }
    }
    else
    {
        bzda.buttons[6] = ButtonBox(); // turrets_btn

        FontUA::select_tileset(cur, 23);
        FontUA::store_u8(cur, 83);
    }

    if ( v35 & 0x80 )
    {
        bzda.buttons[7] = ButtonBox(4 * yw->_iconOrderW + bzda.field_90C, bzda.field_918, yw->_iconOrderW, yw->_iconOrderH); //next_squad_btn

        if ( bzda.field_91C & 0x80 )
            FontUA::select_tileset(cur, 22);
        else
            FontUA::select_tileset(cur, 21);

        FontUA::store_u8(cur, 84);
    }
    else
    {
        bzda.buttons[7] = ButtonBox(); //next_squad_btn

        FontUA::select_tileset(cur, 23);
        FontUA::store_u8(cur, 84);
    }
}

void gui_update_tools(NC_STACK_ypaworld *yw, CmdStream *cur)
{
    if ( yw->_userUnit->_status == BACT_STATUS_DEAD )
    {
        bzda.buttons[8] = ButtonBox(); // analyzer_btn

        FontUA::select_tileset(cur, 23);
        FontUA::store_u8(cur, 63);
    }
    else
    {
        bzda.buttons[8] = ButtonBox(bzda.field_910, bzda.field_918, yw->_iconOrderW, yw->_iconOrderH); // analyzer_btn

        if ( bzda.field_91C & 0x100 )
            FontUA::select_tileset(cur, 22);
        else
            FontUA::select_tileset(cur, 21);

        FontUA::store_u8(cur, 63);
    }

    bzda.buttons[9] = ButtonBox(yw->_iconOrderW + bzda.field_910, bzda.field_918, yw->_iconOrderH, yw->_iconOrderW); // help_btn

    if ( bzda.field_91C & 0x200 )
        FontUA::select_tileset(cur, 22);
    else
        FontUA::select_tileset(cur, 21);

    FontUA::store_u8(cur, 76);

    bzda.buttons[10] = ButtonBox(bzda.field_910 + 2 * yw->_iconOrderW,  bzda.field_918,  yw->_iconOrderW,  yw->_iconOrderH); // menu_btn

    if ( bzda.field_91C & 0x400 )
        FontUA::select_tileset(cur, 22);
    else
        FontUA::select_tileset(cur, 21);

    FontUA::store_u8(cur, 85);
}

static void yw_DrawCreateListHd(NC_STACK_ypaworld *yw)
{
    if ( s_createHd.empty() )
        return;
    SDL_Color acc = yw_HudAccent(yw);
    const float u = GFX::Engine.HudUnitPx();
    const float x0 = gui_lstvw.x, y0 = gui_lstvw.y, w = gui_lstvw.w, h = gui_lstvw.h;
    const float rowH = gui_lstvw.entryHeight, top = y0 + gui_lstvw.upperVborder;
    auto mix = [](uint8_t a, uint8_t b, float t) { return (uint8_t)(a + (b - a) * t); };

    // panel: dark glass with a thin line in the side's colour and its corners brighter (as the HUD windows)
    GFX::Engine.HudFillRectPx(x0, y0, w, h, 4, 10, 18, 215);
    const float m = std::max(1.0f, u);
    GFX::Engine.HudFillRectPx(x0, y0, w, m, acc.r, acc.g, acc.b, 150);
    GFX::Engine.HudFillRectPx(x0, y0 + h - m, w, m, acc.r, acc.g, acc.b, 150);
    GFX::Engine.HudFillRectPx(x0, y0, m, h, acc.r, acc.g, acc.b, 150);
    GFX::Engine.HudFillRectPx(x0 + w - m, y0, m, h, acc.r, acc.g, acc.b, 150);
    const float k = std::min(10 * u, std::min(w, h) / 3), t = 2 * m;
    const uint8_t br = mix(acc.r, 255, 0.35f), bg = mix(acc.g, 255, 0.35f), bb = mix(acc.b, 255, 0.35f);
    GFX::Engine.HudFillRectPx(x0, y0, k, t, br, bg, bb, 255);            GFX::Engine.HudFillRectPx(x0, y0, t, k, br, bg, bb, 255);
    GFX::Engine.HudFillRectPx(x0 + w - k, y0, k, t, br, bg, bb, 255);    GFX::Engine.HudFillRectPx(x0 + w - t, y0, t, k, br, bg, bb, 255);
    GFX::Engine.HudFillRectPx(x0, y0 + h - t, k, t, br, bg, bb, 255);    GFX::Engine.HudFillRectPx(x0, y0 + h - k, t, k, br, bg, bb, 255);
    GFX::Engine.HudFillRectPx(x0 + w - k, y0 + h - t, k, t, br, bg, bb, 255); GFX::Engine.HudFillRectPx(x0 + w - t, y0 + h - k, t, k, br, bg, bb, 255);

    // more entries than rows: the list keeps the place and the buttons of its scrollbar (GuiList), that
    // this panel covers; it is drawn here, in the style of the panel (07-11: no bar to be seen)
    const bool scrolls = gui_lstvw.numEntries > gui_lstvw.maxShownEntries;
    const float sbW = scrolls ? (float)yw->_fontVBScrollW : 0.0f;
    if ( scrolls )
    {
        const float sx = x0 + w - sbW;
        GFX::Engine.HudFillRectPx(sx, y0 + m, m, h - 2 * m, acc.r, acc.g, acc.b, 90);
        GFX::Engine.HudFillRectPx(sx + m, y0 + m, sbW - 2 * m, h - 2 * m, 0, 0, 0, 90);
        const float inset = std::max(1.0f, sbW * 0.2f);
        const bool held = (gui_lstvw.listFlags & GuiList::GLIST_FLAG_IN_SCROLLING) != 0;
        GFX::Engine.HudFillRectPx(sx + inset, y0 + gui_lstvw.btnStart + m, sbW - 2 * inset, std::max(4.0f * u, gui_lstvw.btnSize - 2 * m),
                                  held ? br : acc.r, held ? bg : acc.g, held ? bb : acc.b, held ? 255 : 210);
    }

    const float pad = 4 * u, icoW = squadron_manager.field_2CC;
    for (size_t i = 0; i < s_createHd.size(); i++)
    {
        const TCreateRowHd &r = s_createHd[i];
        float ry = top + i * rowH;
        if ( ry + rowH > y0 + h + 1 )
            break;
        if ( r.sel ) // chosen: band in the side's colour (the bar on the left looked odd, 04-11)
            GFX::Engine.HudFillRectPx(x0 + t, ry, w - 2 * t - sbW, rowH, acc.r, acc.g, acc.b, 70);
        else if ( i > 0 ) // thin separator
            GFX::Engine.HudFillRectPx(x0 + pad, ry, w - 2 * pad - sbW, std::max(1.0f, 0.6f * u), acc.r, acc.g, acc.b, 40);

        float cx = x0 + pad + 3 * u;
        if ( SDL_Surface *ico = GFX::Engine.HdTile(28, r.icon) )
        {
            float ih = rowH * 0.9f, iw = ih * ico->w / std::max(1, ico->h);
            GFX::Engine.HudImagePx(ico, cx + (icoW - iw) / 2, ry + (rowH - ih) / 2, iw, ih);
        }
        cx += icoW + pad;

        const uint8_t tr = r.sel ? 255 : mix(acc.r, 255, 0.55f), tg = r.sel ? 255 : mix(acc.g, 255, 0.55f), tb = r.sel ? 255 : mix(acc.b, 255, 0.55f);
        float kx = 1, ky = 1;
        if ( SDL_Surface *img = GFX::Engine.HudTextImage(r.name, tr, tg, tb, &kx, &ky) )
            GFX::Engine.HudImagePx(img, cx, ry + (rowH - img->h / ky) / 2, img->w / kx, img->h / ky);
        if ( SDL_Surface *img = GFX::Engine.HudTextImage(fmt::sprintf("%d", r.cost), tr, tg, tb, &kx, &ky) )
            GFX::Engine.HudImagePx(img, x0 + w - pad - 3 * u - sbW - img->w / kx, ry + (rowH - img->h / ky) / 2, img->w / kx, img->h / ky);
    }
}

// COOP (Remastered): squares of the ratings of the create list (sub_449970)
struct TRatingHd { float x, y; int n; };
static std::vector<TRatingHd> s_ratingHd;

static void yw_DrawRatingsHd(NC_STACK_ypaworld *yw)
{
    SDL_Color acc = yw_HudAccent(yw);
    float u = GFX::Engine.HudUnitPx();
    float tw = yw->_guiTiles[51]->map[1].w, th = yw->_guiTiles[51]->h;
    float sq = std::max(3.0f, std::min(tw, th) - 2 * u);
    for (const TRatingHd &r : s_ratingHd)
        for (int i = 0; i < r.n; i++)
        {
            float x0 = r.x + i * tw + (tw - sq) / 2, y0 = r.y + (th - sq) / 2;
            GFX::Engine.HudFillRectPx(x0 - u * 0.6f, y0 - u * 0.6f, sq + u * 1.2f, sq + u * 1.2f, 0, 0, 0, 230);
            GFX::Engine.HudFillRectPx(x0, y0, sq, sq, acc.r, acc.g, acc.b, 255);
            GFX::Engine.HudFillRectPx(x0, y0, sq, u, (acc.r + 255) / 2, (acc.g + 255) / 2, (acc.b + 255) / 2, 255);
        }
}

void sub_449970(NC_STACK_ypaworld *yw, CmdStream *cur, int a4, int a3, const std::string &a5, int a6, int a7)
{
    int v10, v22;

    if ( yw->_screenSize.x >= 512 )
    {
        v22 = a7 - 72;
        v10 = a4 + a7 - 72 + 16;
    }
    else
    {
        v22 = a7 - 56;
        v10 = a4 + a7 - 56 + 8;
    }

    FontUA::select_tileset(cur, 15);

    FontUA::set_xpos(cur, a4);
    FontUA::set_ypos(cur, a3);

    int v14 = yw->_fontH - yw->_guiTiles[51]->h;

    FontUA::ColumnItem arg;
    arg.txt = a5;
    arg.width = v22;
    arg.fontID = 15;
    arg.prefixChar = 0;
    arg.spaceChar = 32;
    arg.postfixChar = 0;
    arg.flags = 40;

    FormateTextAlignedClippedString(yw, cur, &arg);

    if ( yw_TopHdOn() )
    {
        // COOP (Remastered): the rating as squares in the side's colour on the native layer (the old
        // tile of font 51 has no HD picture and blinked between frames, 04-11)
        // recorded with the bar's commands (built in the update) and drawn every frame with them
        int x = v10 < 0 ? v10 + yw->_screenSize.x : v10;
        int y = (v14 / 2) + a3;
        if ( y < 0 )
            y += yw->_screenSize.y;
        s_ratingHd.push_back({(float)x, (float)y, a6});
        return;
    }

    FontUA::select_tileset(cur, 51);

    FontUA::set_xpos(cur, v10);
    FontUA::set_ypos(cur, (v14 / 2) + a3);

    for (int i = 0; i < a6; i++)
        FontUA::store_u8(cur, yw->_userRobo->_owner);
}

void ypaworld_func64__sub7__sub2__sub1__sub0(NC_STACK_ypaworld *yw, CmdStream *cur)
{
    if ( bzda.field_1D0 & 6 )
    {
        if ( bzda.field_8EC != -1 && !yw->_playerInHSGun )
        {
            World::TVhclProto *v4 = &yw->_vhclProtos[ bzda.field_2DC[ bzda.field_8EC ] ];
            int a6 = v4->job_fighttank / 2;
            int v26 = v4->job_fightflyer / 2;
            int v25 = v4->job_fighthelicopter / 2;
            int v28 = v4->job_conquer / 2;
            int v5 = v4->job_fightrobo / 2;
            int v29 = v4->job_reconnoitre / 2;

            if ( !a6 )
                a6 = 1;

            if ( !v5 )
                v5 = 1;

            if ( !v26 )
                v26 = 1;

            if ( !v25 )
                v25 = 1;

            if ( !v28 )
                v28 = 1;

            if ( !v29 )
                v29 = 1;

            int v29_4 = 4 * yw->_screenSize.x / 7;
            int v6 = yw->_screenSize.x - v29_4;

            int v30 = -(yw->_downScreenBorder + 7 * yw->_fontH);

            FontUA::set_txtColor(cur, yw->_iniColors[63].r, yw->_iniColors[63].g, yw->_iniColors[63].b);

            sub_449970(yw, cur, v29_4, v30,  Locale::Text::Advanced(Locale::ADV_VSROBO), v5, v6);

            v30 += yw->_fontH;

            sub_449970(yw, cur, v29_4, v30,  Locale::Text::Advanced(Locale::ADV_VSTANK), a6, v6);

            v30 += yw->_fontH;

            sub_449970(yw, cur, v29_4, v30,  Locale::Text::Advanced(Locale::ADV_VSPLANE), v26, v6);

            v30 += yw->_fontH;

            sub_449970(yw, cur, v29_4, v30,  Locale::Text::Advanced(Locale::ADV_VSHELI), v25, v6);

            v30 += yw->_fontH;

            sub_449970(yw, cur, v29_4, v30,  Locale::Text::Advanced(Locale::ADV_CAPTURE), v28, v6);

            v30 += yw->_fontH;

            sub_449970(yw, cur, v29_4, v30,  Locale::Text::Advanced(Locale::ADV_RECON), v29, v6);
        }
    }
}


void ypaworld_func64__sub7__sub2__sub1(NC_STACK_ypaworld *yw)
{
    sub_4C3A54(yw);

    bzda.cmdCommands.clear();
    s_ratingHd.clear();

    if ( bzda.field_1D4 & 1 )
    {
        int v20 = bzda.x - (yw->_screenSize.x / 2);
        int v21 = bzda.y - (yw->_screenSize.y / 2);

        if ( !(bzda.field_1D8 & 1) )
        {
            bzda.field_1D8 |= 1;
            Input::Engine.AddClickBoxFront(&bzda);
        }

        Input::Engine.RemClickBox(&bzda);
        Input::Engine.AddClickBoxFront(&bzda);

        FontUA::select_tileset(&bzda.cmdCommands, 21);
        FontUA::set_center_xpos(&bzda.cmdCommands, v20);
        FontUA::set_center_ypos(&bzda.cmdCommands, v21);


        if ( bzda.field_904 > 0 )
            FontUA::add_xpos(&bzda.cmdCommands, bzda.field_904);

        gui_update_create_btn(yw, &bzda.cmdCommands);

        if ( bzda.field_8FC > 0 )
            FontUA::add_xpos(&bzda.cmdCommands, bzda.field_8FC);

        gui_update_map_squad_btn(yw, &bzda.cmdCommands);

        if ( bzda.field_8FC > 0 )
            FontUA::add_xpos(&bzda.cmdCommands, bzda.field_8FC);

        gui_update_player_panel(yw, &bzda.cmdCommands);

        if ( bzda.field_8FC > 0 )
            FontUA::add_xpos(&bzda.cmdCommands, bzda.field_8FC);

        gui_update_tools(yw, &bzda.cmdCommands);

        if ( gui_lstvw.IsOpen() )
            ypaworld_func64__sub7__sub2__sub1__sub0(yw, &bzda.cmdCommands);
    }

    FontUA::set_end(&bzda.cmdCommands);

    if ( gui_lstvw.IsOpen() )
        gui_lstvw.Formate(yw);
}


NC_STACK_ypabact * ypaworld_func64__sub7__sub2__sub6(NC_STACK_ypaworld *yw)
{
    if ( !yw->_prevUnitId )
        return NULL;

    if ( yw->_prevUnitId == yw->_userRobo->_gid )
        return yw->_userRobo;

    for( NC_STACK_ypabact* &comm : yw->_userRobo->_kidList )
    {
        if ( comm->_status != BACT_STATUS_DEAD && comm->_status != BACT_STATUS_CREATE && comm->_status != BACT_STATUS_BEAM )
        {
            if ( yw->_prevUnitId == comm->_gid )
                return comm;

            for( NC_STACK_ypabact* &unit : comm->_kidList )
            {
                if ( unit->_status != BACT_STATUS_DEAD && unit->_status != BACT_STATUS_CREATE && unit->_status != BACT_STATUS_BEAM && yw->_prevUnitId == unit->_gid )
                    return unit;
            }
        }
    }

    return NULL;
}

void ypaworld_func64__sub7__sub2__sub7(NC_STACK_ypaworld *yw)
{
    if ( !yw->_userUnit->_parent || yw->_userUnit->_parent != yw->_userRobo )
    {
        if ( yw->_userUnit->_bact_type != BACT_TYPES_ROBO && yw->_userUnit->_bact_type != BACT_TYPES_MISSLE && yw->_userUnit->_bact_type != BACT_TYPES_GUN )
        {
            bact_arg109 v5;
            v5.field_0 = 2;
            v5.field_4 = yw->_userUnit->_parent;

            yw->CoopReorganize(yw->_userUnit, &v5); // COOP: the copilot may lead its squad too
        }
    }
}

int ypaworld_func64__sub7__sub2__sub3(NC_STACK_ypaworld *yw, TInputState *inpt)
{
    TClickBoxInf *winpt = &inpt->ClickInf;

    switch ( inpt->HotKeyID )
    {
    case 0:
        if ( bzda.field_1CC & 1 )
            bzda.field_1D0 = 1;
        break;

    case 1:
        if ( yw->_userUnit == yw->_userRobo )
        {
            if ( bzda.buttons[6] ) //turrets_btn
            {
                winpt->selected_btnID = 6;
                winpt->selected_btn = &bzda;
                winpt->flag |= TClickBoxInf::FLAG_BTN_UP;
            }
        }
        break;

    case 2:
        if ( bzda.field_1CC & 2 )
        {
            if ( bzda.field_1D0 & 0x16 )
            {
                bzda.field_1D0 = bzda.field_1CC & 1;
            }
            else
            {
                if ( !(bzda.field_1D0 & 2) || gui_lstvw.IsClosed() )
                {
                    yw->GuiWinOpen( &gui_lstvw );
                    gui_lstvw.listFlags |= (GuiList::GLIST_FLAG_IN_SELECT | GuiList::GLIST_FLAG_NO_SCROLL);
                }
                else
                {
                    yw->GuiWinClose( &gui_lstvw );
                }

                if ( bzda.field_8E0 <= bzda.field_8F8 )
                    bzda.field_1D0 = 16;
                else
                    bzda.field_1D0 = 2;

                return 0;
            }
        }
        break;

    case 3:
        if ( bzda.field_1CC & 4 )
        {
            if ( bzda.field_1D0 & 0x16 )
            {
                bzda.field_1D0 = bzda.field_1CC & 1;
            }
            else
            {
                if ( !(bzda.field_1D0 & 4) || gui_lstvw.IsClosed() )
                {
                    yw->GuiWinOpen( &gui_lstvw );
                    gui_lstvw.listFlags |= (GuiList::GLIST_FLAG_IN_SELECT | GuiList::GLIST_FLAG_NO_SCROLL);
                }
                else
                {
                    yw->GuiWinClose( &gui_lstvw );
                }

                bzda.field_1D0 = 4;
                return 0;
            }
        }
        break;

    case 4:
        if ( bzda.field_1CC & 8 )
        {
            winpt->selected_btn = &bzda;
            winpt->selected_btnID = 1;
            winpt->flag |= TClickBoxInf::FLAG_BTN_DOWN;
        }
        break;

    case 7:
        if ( bzda.field_1CC & 0x20 )
        {
            if ( bzda.field_1D0 & 0x20 )
                bzda.field_1D0 = bzda.field_1CC & 1;
            else
                bzda.field_1D0 = 32;
        }
        break;

    case 8:
        if ( yw->_userUnit->_status != BACT_STATUS_DEAD )
        {
            winpt->selected_btnID = 2;
            winpt->selected_btn = &bzda;
            winpt->flag |= TClickBoxInf::FLAG_BTN_DOWN;
        }
        break;

    case 9:
        if ( yw->_userUnit->_status != BACT_STATUS_DEAD )
        {
            winpt->selected_btnID = 3;
            winpt->selected_btn = &bzda;
            winpt->flag |= TClickBoxInf::FLAG_BTN_DOWN;
        }
        break;

    case 20:
        if ( bzda.buttons[7] ) //next_squad_btn
        {
            winpt->selected_btnID = 7;
            winpt->selected_btn = &bzda;
            winpt->flag |= TClickBoxInf::FLAG_BTN_UP;
        }
        break;

    case 21:
        if ( bzda.buttons[4] ) //to_host_btn
        {
            winpt->selected_btnID = 4;
            winpt->selected_btn = &bzda;
            winpt->flag |= TClickBoxInf::FLAG_BTN_UP;
        }
        break;

    case 22:
        if ( bzda.buttons[6] ) //turrets_btn
        {
            winpt->selected_btnID = 6;
            winpt->selected_btn = &bzda;
            winpt->flag |= TClickBoxInf::FLAG_BTN_UP;
        }
        break;

    case 23:
        if ( bzda.buttons[5] ) //to_leader_btn
        {
            winpt->selected_btnID = 5;
            winpt->selected_btn = &bzda;
            winpt->flag |= TClickBoxInf::FLAG_BTN_UP;
        }
        break;

    case 24:
        if ( yw->_userRobo->_status == BACT_STATUS_DEAD || bzda.field_1D0 & 1 )
        {
            if ( yw->_userRobo == yw->_userUnit || yw->_userRobo->_status == BACT_STATUS_DEAD )
            {
                if ( bzda.buttons[10] ) //menu_btn
                {
                    winpt->selected_btnID = 10;
                    winpt->selected_btn = &bzda;
                    winpt->flag |= TClickBoxInf::FLAG_BTN_UP;
                }
            }
            else
            {
                winpt->selected_btnID = 4;
                winpt->selected_btn = &bzda;
                winpt->flag |= TClickBoxInf::FLAG_BTN_UP;
                inpt->HotKeyID = -1;
            }
        }
        else
        {
            bzda.field_1D0 = 1;
        }
        break;

    case 25:
        if ( yw->_userUnit != yw->_userRobo )
        {
            if ( yw->_hud.field_0 )
                yw->_hud.field_0 = 0;
            else
                yw->_hud.field_0 = 1;
        }
        break;

    case 27:
        if ( info_log.IsClosed() )
        {
            yw->GuiWinOpen(&info_log);
            yw->GuiWinToFront(&info_log);
        }
        else
            yw->GuiWinClose(&info_log);
        break;

    case 28:
        if ( bzda.field_1D0 == 2 || bzda.field_1D0 == 4 || bzda.field_1D0 == 16 )
        {
            bzda.field_8F8++;
            if ( bzda.field_8F8 >= bzda.field_8E8 )
                bzda.field_8F8 = 0;

            if ( bzda.field_8F8 >= bzda.field_8E0 )
            {
                bzda.field_8F4 = bzda.field_8F8 - bzda.field_8E0;
                bzda.field_1D0 = 16;
                bzda.field_8EC = -1;
            }
            else
            {
                bzda.field_8EC = bzda.field_8F8;
                bzda.field_8F4 = -1;

                if ( !(bzda.field_1D0 & 4) )
                    bzda.field_1D0 = 2;
            }
        }
        return 0;

    case 29:
        if ( bzda.field_1D0 == 2 || bzda.field_1D0 == 4 || bzda.field_1D0 == 16 )
        {
            bzda.field_8F8--;

            if ( bzda.field_8F8 < 0 )
                bzda.field_8F8 = bzda.field_8E8 - 1;

            if ( bzda.field_8F8 >= bzda.field_8E0 )
            {
                bzda.field_8F4 = bzda.field_8F8 - bzda.field_8E0;
                bzda.field_8EC = -1;
                bzda.field_1D0 = 16;
            }
            else
            {
                bzda.field_8EC = bzda.field_8F8;
                bzda.field_8F4 = -1;

                if ( !(bzda.field_1D0 & 4) )
                    bzda.field_1D0 = 2;
            }
        }
        return 0;

    case 38:
    case 39:
    case 40:
    case 41:
    case 42:
        if ( yw->_activeCmdrRemapIndex != -1 )
        {
            int v16;

            switch ( inpt->HotKeyID )
            {
            case 38:
                v16 = 0;
                break;

            case 39:
                v16 = 25;
                break;

            case 40:
                v16 = 50;
                break;

            case 41:
                v16 = 75;
                break;

            case 42:
                v16 = 100;
                break;
            }

            yw->_cmdrsRemap[ yw->_activeCmdrRemapIndex ]->setBACT_aggression(v16);

            if ( yw->_coopCopilot )
                yw->CoopSendSimple(uamessage_coopOrder::ACTION_AGGRESSION, yw->_cmdrsRemap[ yw->_activeCmdrRemapIndex ]->_gid, v16);

            if ( yw->_GameShell )
                SFXEngine::SFXe.startSound(&yw->_GameShell->samples1_info, 3);
        }
        break;

    case 43:
        yw->sub_449DE8(Locale::Text::Help(Locale::HELP_GAMEPLAY));
        break;

    case 46:
        if ( yw->_userUnit->_status != BACT_STATUS_DEAD )
        {
            winpt->selected_btnID = 8;
            winpt->selected_btn = &bzda;
            winpt->flag |= TClickBoxInf::FLAG_BTN_UP;
        }
        break;

    default:
        break;
    }

    return 1;
}

NC_STACK_ypabact * NC_STACK_ypaworld::GetDefaultCmdr() const
{
    if ( _activeCmdrRemapIndex != -1 )
        return _cmdrsRemap.at( _activeCmdrRemapIndex );

    if ( !_cmdrsRemap.empty() )
        return _cmdrsRemap.front(); 
    
    return _userRobo;
}

NC_STACK_ypabact * NC_STACK_ypaworld::GetNextCmdrByCmdId(uint32_t cmdrId) const
{
    for (auto it = _cmdrsRemap.begin(); it != _cmdrsRemap.end(); ++it)
    {
        if ( cmdrId == (*it)->_commandID )
        {
            ++it;
            if (it != _cmdrsRemap.end())
                return *it;

            return _cmdrsRemap.front();
        }
    }
    
    return GetDefaultCmdr();
}

// COOP: a unit one may jump into: alive and not the one the other player is in
static bool yw_coopFreeToEnter(const NC_STACK_ypaworld *yw, const NC_STACK_ypabact *u)
{
    return u && u->_status != BACT_STATUS_CREATE && u->_status != BACT_STATUS_DEAD && u->_status != BACT_STATUS_BEAM
           && !yw->CoopTakenByOther(u);
}

// COOP: the unit asked for, or, if the other player is in it, the first free one of its squad (the jump to
// the next unit stopped at the one the other drove: "no entry", and one had to go through the station)
static NC_STACK_ypabact *yw_coopFreeInSquad(const NC_STACK_ypaworld *yw, NC_STACK_ypabact *want)
{
    if ( !want || want == yw->_userRobo || !yw->CoopTakenByOther(want) )
        return want;

    NC_STACK_ypabact *leader = want->IsParentMyRobo() ? want : want->_parent;
    if ( !leader || leader == yw->_userRobo )
        return NULL;

    if ( leader != yw->_userUnit && yw_coopFreeToEnter(yw, leader) )
        return leader;

    for ( NC_STACK_ypabact *k : leader->_kidList )
    {
        if ( k != yw->_userUnit && yw_coopFreeToEnter(yw, k) )
            return k;
    }
    return NULL;
}

NC_STACK_ypabact * NC_STACK_ypaworld::GetNextSquad() const
{
    if ( _userUnit == _userRobo || _playerInHSGun )
        return yw_coopFreeInSquad(this, GetDefaultCmdr());

    if ( _userUnit->_status == BACT_STATUS_DEAD )
    {
        NC_STACK_ypabact *next = NULL;
        for (NC_STACK_ypabact *comm : _cmdrsRemap)
        {
            if ( _vehicleTakenCommandId == comm->_commandID )
            {
                next = comm;
                break;
            }
        }

        if ( !next )
            next = GetDefaultCmdr();

        // COOP: nobody free left in that squad: to the station, not stuck in the dead unit
        NC_STACK_ypabact *freeOne = yw_coopFreeInSquad(this, next);
        return freeOne ? freeOne : _userRobo;
    }

    if ( _userUnit->_bact_type == BACT_TYPES_GUN )
        return yw_coopFreeInSquad(this, GetDefaultCmdr());

    return yw_coopFreeInSquad(this, GetNextCmdrByCmdId(_vehicleTakenCommandId));
}

void ypaworld_func64__sub7__sub2__sub2(NC_STACK_ypaworld *yw)
{
    if ( yw->_userUnit->_status != BACT_STATUS_DEAD )
    {
        if ( yw->_userUnit == yw->_userRobo )
        {
            yw->_roboMapStatus.Valid = true;
            yw->_roboMapStatus.IsOpen = robo_map.IsOpen();
            yw->_roboMapStatus.Rect.x = robo_map.x;
            yw->_roboMapStatus.Rect.y = robo_map.y;
            yw->_roboMapStatus.Rect.w = robo_map.w;
            yw->_roboMapStatus.Rect.h = robo_map.h;

            yw->_roboMapStatus.Data[0] = robo_map.field_1EC;
            yw->_roboMapStatus.Data[1] = robo_map.field_1ED;
            yw->_roboMapStatus.Data[2] = robo_map.field_1EE;
            yw->_roboMapStatus.Data[3] = robo_map.field_208;
            yw->_roboMapStatus.Data[4] = robo_map.field_20A;
            yw->_roboMapStatus.Data[5] = robo_map.field_20C;
            yw->_roboMapStatus.Data[6] = robo_map.field_20E;

            yw->_roboFinderStatus.Valid = true;
            yw->_roboFinderStatus.IsOpen = squadron_manager.IsOpen();
            yw->_roboFinderStatus.Rect.x = squadron_manager.x;
            yw->_roboFinderStatus.Rect.y = squadron_manager.y;
            yw->_roboFinderStatus.Rect.w = squadron_manager.w;
            yw->_roboFinderStatus.Rect.h = squadron_manager.h;
        }
        else
        {
            yw->_vhclMapStatus.Valid = true;
            yw->_vhclMapStatus.IsOpen = robo_map.IsOpen();
            yw->_vhclMapStatus.Rect.x = robo_map.x;
            yw->_vhclMapStatus.Rect.y = robo_map.y;
            yw->_vhclMapStatus.Rect.w = robo_map.w;
            yw->_vhclMapStatus.Rect.h = robo_map.h;

            yw->_vhclMapStatus.Data[0] = robo_map.field_1EC;
            yw->_vhclMapStatus.Data[1] = robo_map.field_1ED;
            yw->_vhclMapStatus.Data[2] = robo_map.field_1EE;
            yw->_vhclMapStatus.Data[3] = robo_map.field_208;
            yw->_vhclMapStatus.Data[4] = robo_map.field_20A;
            yw->_vhclMapStatus.Data[5] = robo_map.field_20C;
            yw->_vhclMapStatus.Data[6] = robo_map.field_20E;

            yw->_vhclFinderStatus.Valid = true;
            yw->_vhclFinderStatus.IsOpen = squadron_manager.IsOpen();
            yw->_vhclFinderStatus.Rect.x = squadron_manager.x;
            yw->_vhclFinderStatus.Rect.y = squadron_manager.y;
            yw->_vhclFinderStatus.Rect.w = squadron_manager.w;
            yw->_vhclFinderStatus.Rect.h = squadron_manager.h;
        }
    }
}

NC_STACK_ypabact * ypaworld_func64__sub7__sub2__sub5(NC_STACK_ypaworld *yw)
{
    if ( bzda.field_8F0 != -1 )
    {
        NC_STACK_yparobo *robo = dynamic_cast<NC_STACK_yparobo *>(yw->_userRobo);

        // Next gun after the current one (or the first one); past the last, the station.
        // COOP: skip the gun the other player is in.
        int idx = yw->_playerInHSGun ? bzda.field_8F0 + 1 : 0;

        for ( ; idx < bzda.field_8DC; idx++ )
        {
            NC_STACK_ypabact *gun = robo->GetGuns().at( bzda.field_1DC[ idx ] ).gun_obj;

            if ( yw->CoopTakenByOther(gun) )
                continue;

            bzda.field_8F0 = idx;
            yw->_playerInHSGun = true;
            return gun;
        }

        bzda.field_8F0 = 0;
        yw->_playerInHSGun = false;
        return yw->_userRobo;
    }
    return NULL;
}

NC_STACK_ypabact * ypaworld_func64__sub7__sub2__sub4(NC_STACK_ypaworld *yw)
{
    if ( yw->_userUnit->IsParentMyRobo() )
    {
        for ( NC_STACK_ypabact* &unit : yw->_userUnit->_kidList )
        {
            if ( yw_coopFreeToEnter(yw, unit) ) // COOP: not the one the other player is in
                return unit;
        }
    }
    else
    {
        World::RefBactList *lst = yw->_userUnit->_kidRef.PList();
        if (lst)
        {
            for( World::RefBactList::iterator it = std::next(yw->_userUnit->_kidRef.iter(), 1); it != lst->end(); it++) // Start from current unit in this list
            {
               if ( yw_coopFreeToEnter(yw, *it) ) // COOP: not the one the other player is in
                    return *it;
            }
        }
    }

    // (COOP: the leader, or with the other player in it, the first free one of the squad)
    if ( yw->_userUnit->_parent != yw->_userUnit->_host_station && yw->_userUnit->_parent )
        return yw_coopFreeInSquad(yw, yw->_userUnit->_parent);

    return NULL;
}

int sub_4C885C()
{
    if ( dword_5BAF9C == 3 )
    {
        if ( lstvw2.IsClosed() )
            dword_5BAF9C = 2;
    }
    return dword_5BAF9C;
}

void ypaworld_func64__sub7__sub2__sub8(NC_STACK_ypaworld *yw)
{
    if ( sub_4C885C() != 3 )
    {
        yw->GuiWinOpen( &exit_menu );
        exit_menu.Attach(yw->_guiActive);
    }
}

void ypaworld_func64__sub7__sub2__sub9(NC_STACK_ypaworld *yw)
{
    if ( sub_4C885C() != 3 )
        yw->GuiWinClose( &exit_menu );
}

void NC_STACK_ypaworld::SituationAnalyzer()
{
    yw_arg159 v38;
    v38.txt = World::GameAnalyzer::Analyze(this);
    v38.unit = 0;
    v38.Priority = 100;
    v38.MsgID = 0;

    ypaworld_func159(&v38);
}

void ypaworld_func64__sub7__sub2__sub0()
{
    bzda.field_8E8 = 0;

    for (int i = 0; i < bzda.field_8E0; i++)
    {
        bzda.field_4DC[i].i = 1;
        bzda.field_4DC[i].d = bzda.field_2DC[i];
    }

    bzda.field_8E8 += bzda.field_8E0;

    if ( !(bzda.field_1D0 & 4) )
    {
        for (int i = 0; i < bzda.field_8E4; i++)
        {
            bzda.field_4DC[i + bzda.field_8E0].i = 2;
            bzda.field_4DC[i + bzda.field_8E0].d = bzda.field_3DC[i];
        }

        bzda.field_8E8 += bzda.field_8E4;
    }

    if ( bzda.field_8E8 )
    {
        if ( bzda.field_8E8 == 1 )
        {
            bzda.field_8F8 = 0;
        }
        else if ( bzda.field_8E8 <= bzda.field_8F8 )
        {
            bzda.field_8F8 = bzda.field_8E8 - 1;
        }
    }
    else
    {
        bzda.field_8F8 = -1;
    }
}

void sb_0x4c66f8__sub0(NC_STACK_ypaworld *yw)
{
    if ( yw->_timeStamp - yw->_msgTimestampHSReturn > 35000 )
    {
        yw_arg159 arg159;
        arg159.unit = yw->_userRobo;
        arg159.Priority = 10;
        arg159.MsgID = 39;

        yw->ypaworld_func159(&arg159);
    }

    yw->_msgTimestampHSReturn = yw->_timeStamp;
}

// COOP diagnosis: why the player ends up in the host station (set by the caller)
const char *g_coopToStationWhy = NULL;

void sb_0x4c66f8(NC_STACK_ypaworld *yw, NC_STACK_ypabact *bact1, NC_STACK_ypabact *bact2)
{
    if ( yw->_isCoop && bact1 && bact1 == yw->_userRobo && bact1 != bact2 )
        log_netlog("COOP: %s goes to the station (%s) at %ds, was in unit %x type %d\n",
                   yw->_coopCopilot ? "copilot" : "station player",
                   g_coopToStationWhy ? g_coopToStationWhy : "click on the station / other",
                   yw->_timeStamp / 1000, bact2 ? bact2->_gid : 0, bact2 ? bact2->_bact_type : -1);
    g_coopToStationWhy = NULL;

    // COOP: the other player is in it (host: the copilot drives it; copilot: the host looks through it,
    // UAMSG_VIEWER). Without the second, the copilot went in, saw through it for a moment and was thrown
    // back to the station when the host's DENY came
    if ( bact1 != bact2 && bact1 != yw->_userRobo && yw->CoopTakenByOther(bact1) )
    {
        if ( yw->_GameShell )
            SFXEngine::SFXe.startSound(&yw->_GameShell->samples1_info, World::SOUND_ID_ERROR);
        return;
    }

    if ( bact1 != bact2 )
    {
        if ( bact1->_status != BACT_STATUS_CREATE && bact1->_status != BACT_STATUS_DEAD && bact1->_status != BACT_STATUS_BEAM )
        {
            yw->_hud.field_76 = yw->_timeStamp;

            bact2->setBACT_viewer(false);
            bact2->setBACT_inputting(false);

            bact1->setBACT_viewer(true);
            bact1->setBACT_inputting(true);

            yw->GuiWinClose( &gui_lstvw );

            if ( bzda.field_1CC & 1 )
            {
                if ( bzda.field_1D0 == 8 )
                    bzda.field_1D0 = 1;
            }

            if ( bact1 == yw->_userRobo )
            {
                yw->_mouseGrabbed = false;
                sb_0x4c66f8__sub0(yw);
            }
            else
            {
                yw_arg159 arg159;
                arg159.unit = yw->_userUnit;
                arg159.Priority = 33;
                arg159.MsgID = 17;

                yw->ypaworld_func159(&arg159);
            }

            yw->_guiDragDefaultMouse = false;
        }
    }
}



void  ypaworld_func64__sub7__sub2(NC_STACK_ypaworld *yw, TInputState *inpt)
{
    TClickBoxInf *winpt = &inpt->ClickInf;

    NC_STACK_ypabact *bact1 = NULL;
    NC_STACK_ypabact *bact2 = yw->_viewerBact;

    bzda.field_91C = 0;

    int a2a = 1;
    if ( bzda.field_1D4 & 1 )
    {
        switch ( inpt->HotKeyID )
        {
            case 31:
            {
                NC_STACK_ypabact *v9 = yw->GetLastMsgSender();

                if ( v9 )
                    bact1 = v9;
            }
            break;

            case 44:
                bact1 = ypaworld_func64__sub7__sub2__sub6(yw);
                break;

            case 45:
                ypaworld_func64__sub7__sub2__sub7(yw);
                break;

            default:
                if ( inpt->HotKeyID >= 0 )
                    a2a = ypaworld_func64__sub7__sub2__sub3(yw, inpt);

                break;
        }

        if ( yw->_userUnit->_status == BACT_STATUS_DEAD )
        {
            if ( yw->_fireBtnDownHappen )
            {
                bact1 = yw->GetNextSquad();
                inpt->Buttons.UnSet(0);
            }
        }

        if ( gui_lstvw.IsOpen() )
        {
            if ( yw->_kbdLastKeyHit == Input::KC_ESCAPE || yw->_kbdLastKeyHit == Input::KC_RETURN )
            {
                yw->GuiWinClose(&gui_lstvw);

                inpt->KbdLastDown = Input::KC_NONE;
                inpt->HotKeyID = -1;
                inpt->KbdLastHit = Input::KC_NONE;
            }
        }

        if ( yw->_userUnit == yw->_userRobo )
        {
            if ( robo_map.field_1E8 & 8 )
                robo_map.field_1E8 &= 0xFFFFFFF7;
        }
        else if ( !(robo_map.field_1E8 & 8) )
        {
            robo_map.field_1E8 |= 8;
        }

        ypaworld_func64__sub7__sub2__sub2(yw);

        if ( winpt->selected_btn == &bzda )
        {
            if ( winpt->selected_btnID != -1 )
            {
                if ( yw->_GameShell )
                {
                    if ( winpt->flag & TClickBoxInf::FLAG_BTN_DOWN )
                        SFXEngine::SFXe.startSound(&yw->_GameShell->samples1_info, 3);
                }
            }

            switch ( winpt->selected_btnID )
            {
            case 0:
                if ( !(winpt->flag & TClickBoxInf::FLAG_BTN_DOWN) )
                {
                    if ( winpt->flag & TClickBoxInf::FLAG_RM_DOWN )
                    {
                        if ( bzda.field_1D0 & 0x16 )
                        {
                            bzda.field_1D0 = bzda.field_1CC & 1;
                            yw->SetShowingTooltipWithHotkey(Locale::TIP_GUI_NEWSQUAD, 2);
                        }
                        else
                        {

                            if ( !(bzda.field_1D0 & 4) || gui_lstvw.IsClosed() )
                            {
                                yw->GuiWinOpen( &gui_lstvw );
                                gui_lstvw.listFlags |= (GuiList::GLIST_FLAG_IN_SELECT | GuiList::GLIST_FLAG_NO_SCROLL);
                            }
                            else
                            {
                                yw->GuiWinClose( &gui_lstvw );
                            }

                            a2a = 0;
                            bzda.field_1D0 = 4;
                        }
                    }
                    else
                        yw->SetShowingTooltipWithHotkey(Locale::TIP_GUI_NEWSQUAD, 2);

                }
                else if ( bzda.field_1D0 & 0x16 )
                {
                    bzda.field_1D0 = bzda.field_1CC & 1;

                    yw->SetShowingTooltipWithHotkey(Locale::TIP_GUI_NEWSQUAD, 2);
                }
                else
                {
                    if ( !(bzda.field_1D0 & 2) || gui_lstvw.IsClosed() )
                    {
                        yw->GuiWinOpen( &gui_lstvw );
                        gui_lstvw.listFlags |= (GuiList::GLIST_FLAG_IN_SELECT | GuiList::GLIST_FLAG_NO_SCROLL);
                    }
                    else
                    {
                        yw->GuiWinClose( &gui_lstvw );
                    }

                    if ( bzda.field_8E0 <= bzda.field_8F8 )
                        bzda.field_1D0 = 16;
                    else
                        bzda.field_1D0 = 2;

                    a2a = 0;
                    yw->SetShowingTooltipWithHotkey(Locale::TIP_GUI_NEWSQUAD, 2);
                }
                break;

            case 1: // Jump into vehicle
                if ( winpt->flag & TClickBoxInf::FLAG_BTN_DOWN )
                {
                    if ( bzda.field_1D0 & 8 )
                        bzda.field_1D0 = bzda.field_1CC & 1;
                    else
                        bzda.field_1D0 = 8;
                }

                yw->SetShowingTooltipWithHotkey(Locale::TIP_GUI_TAKECONTROL, 4);
                break;

            case 2: //MAP
            case 3: //SQUAD
                if ( winpt->flag & TClickBoxInf::FLAG_BTN_DOWN )
                {
                    if ( winpt->selected_btnID == 2 )
                    {
                        if (robo_map.IsClosed())
                        {
                            yw->GuiWinOpen(&robo_map);
                            yw->GuiWinToFront(&robo_map);
                        }
                        else
                            yw->GuiWinClose(&robo_map);
                    }
                    else if ( winpt->selected_btnID == 3 )
                    {
                        if (squadron_manager.IsClosed())
                        {
                            yw->GuiWinOpen(&squadron_manager);
                            yw->GuiWinToFront(&squadron_manager);
                        }
                        else
                            yw->GuiWinClose(&squadron_manager);
                    }
                }

                if ( winpt->selected_btnID == 2 )
                    yw->SetShowingTooltipWithHotkey(Locale::TIP_GUI_MAPWND, 8);
                else if ( winpt->selected_btnID == 3 )
                    yw->SetShowingTooltipWithHotkey(Locale::TIP_GUI_FINDERWND, 9);

                break;

            case 4: //Back to host station
                if ( winpt->flag & (TClickBoxInf::FLAG_BTN_DOWN | TClickBoxInf::FLAG_BTN_HOLD) )
                    bzda.field_91C |= 0x10;

                if ( winpt->flag & TClickBoxInf::FLAG_BTN_UP )
                {
                    bact1 = yw->_userRobo;
                    g_coopToStationWhy = "F4 key or station button";

                    if ( yw->_playerInHSGun )
                        bzda.field_1D0 = 1;
                }

                yw->SetShowingTooltipWithHotkey(Locale::TIP_GUI_GOTOHS, 21);
                break;

            case 5:
                if ( winpt->flag & (TClickBoxInf::FLAG_BTN_DOWN | TClickBoxInf::FLAG_BTN_HOLD) )
                    bzda.field_91C |= 0x20;

                if ( winpt->flag & TClickBoxInf::FLAG_BTN_UP )
                    bact1 = yw->_userUnit->_parent;

                yw->SetShowingTooltipWithHotkey(Locale::TIP_GUI_GOTOCMDR, 23);
                break;

            case 6: // Cycle through units in squad
                if ( winpt->flag & (TClickBoxInf::FLAG_BTN_DOWN | TClickBoxInf::FLAG_BTN_HOLD) )
                    bzda.field_91C |= 0x40;

                if ( yw->_userRobo == yw->_userUnit || yw->_playerInHSGun )
                {
                    if ( winpt->flag & TClickBoxInf::FLAG_BTN_UP )
                        bact1 = ypaworld_func64__sub7__sub2__sub5(yw);

                    yw->SetShowingTooltipWithHotkey(Locale::TIP_GUI_GOINTOGUNS, 22);
                }
                else
                {
                    if ( winpt->flag & TClickBoxInf::FLAG_BTN_UP )
                        bact1 = ypaworld_func64__sub7__sub2__sub4(yw);

                    yw->SetShowingTooltipWithHotkey(Locale::TIP_GUI_NEXTUNIT, 22);
                }
                break;

            case 7: //Cycle through squad leader
                if ( winpt->flag & (TClickBoxInf::FLAG_BTN_DOWN | TClickBoxInf::FLAG_BTN_HOLD) )
                    bzda.field_91C |= 0x80;

                if ( winpt->flag & TClickBoxInf::FLAG_BTN_UP )
                    bact1 = yw->GetNextSquad();

                yw->SetShowingTooltipWithHotkey(Locale::TIP_GUI_NEXTCMDR, 20);
                break;

            case 8:
                if ( winpt->flag & (TClickBoxInf::FLAG_BTN_DOWN | TClickBoxInf::FLAG_BTN_HOLD) )
                    bzda.field_91C |= 0x100;

                if ( winpt->flag & TClickBoxInf::FLAG_BTN_UP )
                    yw->SituationAnalyzer();

                yw->SetShowingTooltipWithHotkey(Locale::TIP_ANALYZER, 46);
                break;

            case 9:
                if ( winpt->flag & (TClickBoxInf::FLAG_BTN_DOWN | TClickBoxInf::FLAG_BTN_HOLD) )
                    bzda.field_91C |= 0x200;

                if ( winpt->flag & TClickBoxInf::FLAG_BTN_UP )
                {
                    yw->sub_449DE8(Locale::Text::Help(Locale::HELP_GAMEPLAY));
                }

                yw->SetShowingTooltipWithHotkey(Locale::TIP_ONLINEHELP, 43);
                break;

            case 10:
                if ( winpt->flag & (TClickBoxInf::FLAG_BTN_DOWN | TClickBoxInf::FLAG_BTN_HOLD) )
                    bzda.field_91C |= 0x400;

                if ( winpt->flag & TClickBoxInf::FLAG_BTN_UP )
                {
                    if ( exit_menu.IsClosed() )
                        ypaworld_func64__sub7__sub2__sub8(yw);
                    else
                        ypaworld_func64__sub7__sub2__sub9(yw);
                }

                yw->SetShowingTooltipWithHotkey(Locale::TIP_GUI_PAUSECANCEL, 24);
                break;

            default:
                break;
            }
        }

        if ( bzda.field_1D0 & 0x29 )
            yw->GuiWinClose(&gui_lstvw);

        if ( a2a )
        {
            gui_lstvw.InputHandle(yw, inpt);
            if ( gui_lstvw.IsOpen() )
            {
                if ( bzda.field_1D0 == 2 || bzda.field_1D0 == 4 || bzda.field_1D0 == 16)
                {
                    bzda.field_8F8 = gui_lstvw.selectedEntry;

                    if ( gui_lstvw.selectedEntry >= bzda.field_8E0 )
                    {
                        bzda.field_8F4 = gui_lstvw.selectedEntry - bzda.field_8E0;
                        bzda.field_8EC = -1;
                        bzda.field_1D0 = 16;
                    }
                    else
                    {
                        bzda.field_8F4 = -1;
                        bzda.field_8EC = gui_lstvw.selectedEntry;

                        if ( !(bzda.field_1D0 & 4) )
                            bzda.field_1D0 = 2;
                    }
                }
            }
        }
    }

    if ( bact1 )
    {
        if ( bact1 != bact2 )
            sb_0x4c66f8(yw, bact1, bact2);
    }

    ypaworld_func64__sub7__sub2__sub0();
    ypaworld_func64__sub7__sub2__sub1(yw);
}







void sub_4E1D6C(NC_STACK_ypaworld *yw, CmdStream *cur, int x, int y, uint8_t icon, uint8_t icon2, uint8_t icon3, float a6, float a7, const std::string &a8)
{
    if ( s_topHdRec ) // COOP: Remastered, drawn later by yw_DrawTopBarHd
    {
        if ( s_topHdN < 4 )
        {
            TopGaugeHd &g = s_topHd[s_topHdN++];
            int base;
            if ( icon >= 81 )      { g.kind = 0; base = 81; } // Q R S
            else if ( icon >= 77 ) { g.kind = 3; base = 77; } // M N O P
            else if ( icon >= 69 ) { g.kind = 2; base = 69; } // E F G H
            else                   { g.kind = 1; base = 65; } // A B C D
            g.state = icon - base;
            g.c1 = icon2;
            g.f1 = a6;
            g.c2 = icon3;
            g.f2 = a7;
            g.txt = a8;
        }
        return;
    }

    int v26 = (a6 * up_panel.field_1E4);
    int v25 = (a7 * up_panel.field_1E4);

    if ( !v26 && a6 > 0.0 )
        v26 = 1;

    if ( !v25 && a7 > 0.0 )
        v25 = 1;

    FontUA::select_tileset(cur, 30);
    FontUA::set_center_xpos(cur, x);
    FontUA::set_center_ypos(cur, y);

    FontUA::store_u8(cur, icon);

    FontUA::store_u8(cur, 84);

    if ( v26 > 0 || v25 > 0 )
    {
        int v13 = up_panel.field_1E0 + up_panel.field_1DC + x;

        FontUA::set_center_xpos(cur, v13);

        if ( v26 > 0 )
        {
            if ( v26 > 1 )
                FontUA::op11(cur, v26);

            FontUA::store_u8(cur, icon2);
        }

        if ( v25 > v26 )
        {
            if ( v25 > 1 )
                FontUA::op11(cur, v25);

            FontUA::store_u8(cur, icon3);
        }
    }

    if ( !a8.empty() )
    {
        FontUA::select_tileset(cur, 31);

        FontUA::set_center_xpos(cur, x + up_panel.field_1DC + 4);
        FontUA::set_ypos(cur, 0);

        cur->insert(cur->end(), a8.begin(), a8.end());

        //pcur += a8.size();
    }
}

void ypaworld_func64__sub7__sub7__sub0__sub0(NC_STACK_ypaworld *yw, CmdStream *cur, int x, int y, int a3, int a4, int a5, int a6, float a7)
{
    int icon = 0;  // COOP: initialized (read uninitialized on some paths: garbage at -O0 too)

    if ( a3 == -1 )
        icon = 82;
    else if ( a3 == 0 )
        icon = 83;
    else if ( a3 == 1 )
        icon = 81;

    int v11 = 0;
    switch ( yw->_userRobo->_pSector->owner )
    {
    case 1:
        v11 = 49;
        break;

    case 2:
        v11 = 50;
        break;

    case 3:
        v11 = 51;
        break;

    case 4:
        v11 = 52;
        break;

    case 5:
        v11 = 53;
        break;

    case 6:
        v11 = 54;
        break;

    case 7:
        v11 = 55;
        break;

    default:
        v11 = 0;
        break;
    }

    float a6a, a7a;

    if ( a4 <= 0 )
    {
        a7a = 0.0;
        a6a = 0.0;
    }
    else
    {
        a7a = a4 / 255.0;
        a6a = a7 * a7a;
    }

    std::string a1a;

    if ( a3 >= 0 )
    {
        if ( a5 )
        {
            a1a = fmt::sprintf("+%d   (%d%%)", a5, (int)(a7 * 100.0) );
        }
        else
        {
            a1a = fmt::sprintf("%d", 0);
        }
    }
    else
    {
        a1a = fmt::sprintf("%d", -a5);
    }

    sub_4E1D6C(yw, cur, x, y, icon, v11, 57, a6a, a7a, a1a);
}

void ypaworld_func64__sub7__sub7__sub0__sub1(NC_STACK_ypaworld *yw, CmdStream *cur, int x, int y, char a4, int a5, int a6, int a7)
{
    int v16 = 0;  // COOP: initialized (read uninitialized on some paths: garbage at -O0 too)
    if ( a4 & 1 )
    {
        if ( a5 == -1 )
        {
            v16 = 66;
        }
        else if ( a5 == 0 )
        {
            v16 = 67;
        }
        else if ( a5 == 1 )
        {
            v16 = 65;
        }
    }
    else
    {
        v16 = 68;
    }

    float a6a = (float)a6 / (float)a7;
    std::string a1a = fmt::sprintf("%d", a6 / 100);

    int v10;

    if ( a7 / 5 <= a6 )
    {
        v10 = 56;
    }
    else
    {
        v10 = 54;

        if ( yw->_timeStamp / 300 & 1 )
            a1a = "";
    }

    sub_4E1D6C(yw, cur, x, y, v16, v10, 0, a6a, 0.0, a1a);
}


void ypaworld_func64__sub7__sub7__sub0__sub2(NC_STACK_ypaworld *yw, CmdStream *cur, int a3, int a2, char a4, int a5, int a6, int a7)
{
    int v18 = 0;  // COOP: initialized (read uninitialized on some paths: garbage at -O0 too)
    if ( a4 & 4 )
    {
        if ( a5 == -1 )
            v18 = 70;
        else if ( a5 == 0 )
            v18 = 71;
        else if ( a5 == 1 )
            v18 = 69;
    }
    else
    {
        v18 = 72;
    }

    float v15 = (float)a7;
    int v9 = 57;
    float a7a = 0.0;
    float a6a = (float)a6 / v15;

    if ( bzda.field_1D0 & 0x16 )
    {
        if ( bzda.field_8F8 != -1 )
            a7a = yw->_updateMessage.energy / v15;
    }

    if ( a7a <= a6a )
    {
        float v10 = a6a;
        a6a -= a7a;
        a7a = v10;
    }
    else
    {
        a7a = a6a;
        v9 = 54;
        a6a = 0.0;
    }

    sub_4E1D6C(yw, cur, a3, a2, v18, 56, v9, a6a, a7a,  fmt::sprintf("%d", a6 / 100) );
}

void ypaworld_func64__sub7__sub7__sub0__sub3(NC_STACK_ypaworld *yw, CmdStream *cur, int x, int y, char a4, int a5, int a6, int a7)
{
    int v18 = 0;  // COOP: initialized (read uninitialized on some paths: garbage at -O0 too)
    if ( a4 & 8 )
    {
        if ( a5 == -1 )
            v18 = 78;
        else if ( a5 == 0 )
            v18 = 79;
        else if ( a5 == 1 )
            v18 = 77;
    }
    else
    {
        v18 = 80;
    }

    float v15 = (float)a7;
    int v9 = 57;
    float a7a = 0.0;
    float a6a = (float)a6 / v15;

    if ( bzda.field_1D0 & 0x20 )
        a7a = yw->_updateMessage.energy / v15;

    if ( a7a <= a6a )
    {
        float v10 = a6a;
        a6a -= a7a;
        a7a = v10;
    }
    else
    {
        a7a = a6a;
        v9 = 54;
        a6a = 0.0;
    }

    sub_4E1D6C(yw, cur, x, y, v18, 56, v9, a6a, a7a,  fmt::sprintf("%d", a6 / 100) );
}

void ypaworld_func64__sub7__sub7__sub0(NC_STACK_ypaworld *yw)
{
    up_panel.cmdCommands.clear();
    s_scrHalfW = yw->_screenSize.x / 2;
    s_scrHalfH = yw->_screenSize.y / 2;
    s_topHdN = 0;
    s_topHdRec = yw_TopHdOn();

    if ( yw->_userRobo->_status != BACT_STATUS_DEAD )
    {
        bool ownSurf = s_barScale > 1.0; // COOP: drawn on the bar surface
        int v3 = up_panel.x - (ownSurf ? s_barW : yw->_screenSize.x) / 2;
        int y = up_panel.y - (ownSurf ? up_panel.field_1CC : yw->_screenSize.y) / 2;
        int v41 = up_panel.field_1D8 + up_panel.field_1D0;

        NC_STACK_yparobo *robo = dynamic_cast<NC_STACK_yparobo *>(yw->_userRobo);

        int a4 = robo->getROBO_fillMode();
        int v29 = robo->getROBO_battVehicle();
        int v28 = robo->getROBO_battBeam();
        int v27 = robo->getROBO_loadFlags();
        int v26 = robo->getROBO_lossFlags();

        int v36 = yw->_userRobo->_energy_max;

        yw_arg176 arg176;
        arg176.owner = yw->_userRobo->_pSector->owner;

        yw->ypaworld_func176(&arg176);

        int v32 = yw->_userRobo->_pSector->energy_power;
        int v33 = yw->_userRobo->_pSector->energy_power * arg176.field_4;

        int idx = robo->getROBO_absReload();

        int v11 = 10 * idx / 100;
        int v38 = 10 * ( idx * arg176.field_4 ) / 100;

        int v13, v34, v37, v35;

        if ( yw->_userRobo->_owner == yw->_userRobo->_pSector->owner )
            v13 = v33 != 0;
        else if ( v33 )
            v13 = -1;
        else
            v13 = 0;

        if ( v27 & 1 )
            v34 = 1;
        else if ( v26 & 1 )
            v34 = -1;
        else
            v34 = 0;

        if ( v27 & 4 )
            v37 = 1;
        else if ( v26 & 4 )
            v37 = -1;
        else
            v37 = 0;

        if ( v27 & 8 )
            v35 = 1;
        else if ( v26 & 8 )
            v35 = -1;
        else
            v35 = 0;

        Input::Engine.RemClickBox(&up_panel);
        Input::Engine.AddClickBoxFront(&up_panel);

        int x = (up_panel.field_1D4 & 0xFFFF) + v3;

        ypaworld_func64__sub7__sub7__sub0__sub0(yw, &up_panel.cmdCommands, x, y, v13, v32, v38, v11, arg176.field_4);

        int v18 = v41 + x;
        ypaworld_func64__sub7__sub7__sub0__sub1(yw, &up_panel.cmdCommands, v18, y, a4, v34, yw->_userRobo->_energy, v36);

        int v20 = v41 + v18;
        ypaworld_func64__sub7__sub7__sub0__sub2(yw, &up_panel.cmdCommands, v20, y, a4, v37, v29, v36);
        ypaworld_func64__sub7__sub7__sub0__sub3(yw, &up_panel.cmdCommands, v41 + v20, y, a4, v35, v28, v36);
    }

    s_topHdRec = false;
    FontUA::set_end(&up_panel.cmdCommands);
}

void ypaworld_func64__sub7__sub7(NC_STACK_ypaworld *yw, TInputState *inpt)
{
    TClickBoxInf *winpt = &inpt->ClickInf;

    if ( winpt->selected_btn == &up_panel )
    {
        if ( yw->_GameShell )
        {
            if ( winpt->selected_btnID != -1 )
            {
                if ( winpt->flag & TClickBoxInf::FLAG_BTN_DOWN )
                    SFXEngine::SFXe.startSound(&yw->_GameShell->samples1_info, 3);
            }
        }

        if ( winpt->flag & TClickBoxInf::FLAG_BTN_UP )
        {
            NC_STACK_yparobo *robo = dynamic_cast<NC_STACK_yparobo *>(yw->_userRobo);

            int a4 = robo->getROBO_fillMode();

            if ( winpt->selected_btnID == 1 )
                a4 ^= 1;
            else if ( winpt->selected_btnID == 2 )
                a4 ^= 4;
            else if ( winpt->selected_btnID == 3 )
                a4 ^= 8;

            robo->setROBO_fillMode(a4);

            if ( yw->_coopCopilot )
                yw->CoopSendSimple(uamessage_coopOrder::ACTION_FILLMODE, 0, a4);
        }

        switch ( winpt->selected_btnID )
        {
        case 0:
            yw->SetShowingTooltip(Locale::TIP_ENERGY_RELOAD);
            break;

        case 1:
            yw->SetShowingTooltip(Locale::TIP_ENERGY_MAIN);
            break;

        case 2:
            yw->SetShowingTooltip(Locale::TIP_ENERGY_CREATION);
            break;

        case 3:
            yw->SetShowingTooltip(yw->CoopFlyOn() ? (int)NC_STACK_ypaworld::TIP_COOP_RESERVE : (int)Locale::TIP_ENERGY_TELEPORT);
            break;

        default:
            break;
        }
    }

    ypaworld_func64__sub7__sub7__sub0(yw);
}


char sub_4C7134(NC_STACK_ypaworld *yw, NC_STACK_ypabact *bact)
{
    uint8_t icon = yw->_vhclProtos[ bact->_vehicleID ].type_icon;

    if ( !icon )
        icon = 65;

    return icon;
}

void sub_4C7950(NC_STACK_ypaworld *yw, CmdStream *cur, int a4, int a3)
{
    if ( a4 > 0 && a3 > 0 )
    {
        if ( a4 + squadron_manager.field_2CC < yw->_screenSize.x )
        {
            if ( a3 + yw->_fontH < yw->_screenSize.y )
            {
                FontUA::select_tileset(cur, 28);

                FontUA::set_center_xpos(cur, a4 - (yw->_screenSize.x / 2));
                FontUA::set_center_ypos(cur, a3 - (yw->_screenSize.y / 2));

                FontUA::store_u8(cur, sub_4C7134(yw, squadron_manager.field_2BC));
            }
        }
    }
}

void ypaworld_func64__sub7__sub3__sub0__sub2(NC_STACK_ypaworld *yw, CmdStream *cur)
{
    FontUA::select_tileset(cur, 0);

    FontUA::store_u8(cur, 123);

    FontUA::op17(cur, squadron_manager.entryWidth - yw->_fontBorderW);

    FontUA::store_u8(cur, 32);
    FontUA::store_u8(cur, 125);

    FontUA::next_line(cur);
}


// COOP4: with more than 2 players, the colour of the OTHER player in a unit (Squadron Manager marks); false = the
// orange of before. In the unit I am in too (the station), the one that looks through it (UAMSG_VIEWER)
static bool yw_coopMarkColor(NC_STACK_ypaworld *yw, NC_STACK_ypabact *b, SDL_Color &c)
{
    if ( !b || !yw->CoopPlayerColors() )
        return false;
    std::vector<int> in = yw->CoopPlayersIn(b);
    if ( b == yw->_userUnit )
        in.erase(std::remove(in.begin(), in.end(), yw->CoopMySlot()), in.end());
    if ( in.empty() )
        return false;
    // several of them in it (the station): one colour each blink
    c = NC_STACK_ypaworld::CoopPlayerColor(in[(yw->_timeStamp / 600) % in.size()]);
    return true;
}

// COOP (18-11): the same with me too: my mark in my own colour (before, always blue), the station with several of
// us blinking through all their colours
static bool yw_coopMarkColorAll(NC_STACK_ypaworld *yw, NC_STACK_ypabact *b, SDL_Color &c)
{
    if ( !b || !yw->CoopPlayerColors() )
        return false;
    std::vector<int> in = yw->CoopPlayersIn(b);
    if ( b == yw->_userUnit && yw->CoopMySlot() >= 0 && std::find(in.begin(), in.end(), yw->CoopMySlot()) == in.end() )
        in.insert(in.begin(), yw->CoopMySlot());
    if ( in.empty() )
        return false;
    c = NC_STACK_ypaworld::CoopPlayerColor(in[(yw->_timeStamp / 600) % in.size()]);
    return true;
}

// COOP (Classic, 30-11): the Squadron Manager marks as in Remastered: the original white triangle ("you are here",
// tile 33), blinking, in the colour of whoever is in the unit, instead of the orange square in a corner frame.
// otherAt: where the other player is (the unit, or a gun of the station). False: no colour (the original white)
static bool yw_coopClassicMark(NC_STACK_ypaworld *yw, NC_STACK_ypabact *u, NC_STACK_ypabact *otherAt, SDL_Color &c)
{
    if ( !yw->_isCoop || !yw->_isNetGame )
        return false;
    static const SDL_Color orange = {255, 150, 40, 255}; // the other one, without player colours
    SDL_Color mine, other;
    const bool hasMine = u == yw->_userUnit && yw_coopMarkColorAll(yw, u, mine); // (me and whoever is with me)
    bool hasOther = false;
    if ( otherAt && (otherAt != u || u != yw->_userUnit) )
    {
        if ( !yw_coopMarkColor(yw, otherAt, other) )
            other = orange;
        hasOther = true;
    }
    if ( hasMine && hasOther )
        c = (yw->_timeStamp / 600) & 1 ? other : mine;
    else if ( hasMine || hasOther )
        c = hasMine ? mine : other;
    else
        return false;
    return true;
}

// tints (COOP4): characters of st drawn in a player's colour (op 23 before them, no width); tintWhites: their whites
// too (Classic: the white triangle, 30-11)
void sub_4514F0(TileMap *tyle, CmdStream *cur, const std::string &st, int a3, char a5, const std::map<size_t, SDL_Color> *tints = NULL, bool tintWhites = false)
{
    int wdth = 0;
    int char_num = 0;
    int neg_wdth = 0;

    for (size_t i = 0; i < st.size() && neg_wdth == 0; i++ )
    {
        uint8_t chr = (uint8_t)st[i];

        wdth += tyle->map[chr].w;

        if ( wdth <= a3 )
            char_num++;
        else
            neg_wdth = tyle->map[chr].w - (wdth - a3);
    }

    for (int i = 0; i < char_num; i++)
    {
        if ( tints )
        {
            auto t = tints->find(i);
            if ( t != tints->end() )
                FontUA::set_tileRecolor(cur, t->second.r, t->second.g, t->second.b, tintWhites);
        }
        cur->push_back( st[i] );
    }


    if ( neg_wdth <= 0 )
    {
        if ( wdth < a3 )
        {
            int v13 = a3 - wdth;

            while( v13 > 0 )
            {
                if ( v13 <= 255 )
                    FontUA::op10(cur, v13);
                else
                    FontUA::op10(cur, 255);

                v13 -= 255;

                FontUA::store_u8(cur, a5);
            }
        }
    }
    else
    {
        FontUA::set_xwidth(cur, neg_wdth);

        FontUA::store_u8(cur, st[char_num]);
    }
}

void ypaworld_func64__sub7__sub3__sub0__sub1(NC_STACK_ypaworld *yw, NC_STACK_ypabact *bact, CmdStream *cur)
{
    char v13[80];
    // COOP: the other player is in the station (bridge or one of its guns). BACT_STFLAG_ISVIEW is only set by the
    // other machine (UAMSG_VIEWER), so it also counts when we are in it too: before, "bact != _userUnit" left it
    // out exactly when both were inside and the two triangles (137) never came out (15-11)
    bool otherIn = yw->CoopTakenByOther(bact)
                   || (yw->_isCoop && yw->_isNetGame && (bact->_status_flg & BACT_STFLAG_ISVIEW));
    NC_STACK_ypabact *otherAt = otherIn ? bact : NULL; // COOP4: where, for its colour

    if ( !otherIn )
    {
        if ( NC_STACK_yparobo *robo = dynamic_cast<NC_STACK_yparobo *>(bact) )
        {
            for ( const World::TRoboGun &g : robo->_roboGuns )
            {
                NC_STACK_ypabact *gun = g.gun_obj;
                if ( gun && gun != yw->_userUnit
                     && (yw->CoopTakenByOther(gun) || (yw->_isCoop && yw->_isNetGame && (gun->_status_flg & BACT_STFLAG_ISVIEW))) )
                {
                    otherIn = true;
                    otherAt = gun;
                    break;
                }
            }
        }
    }

    // COOP (Remastered, mock-up 7 v3): blinking triangles in the icon's place instead of the frame:
    // blue = you, orange = the other one, both = one small triangle per player (HD tiles 33/136/137)
    const bool hdSquad = yw_TopHdOn();
    SDL_Color meC;
    const bool meColored = hdSquad && bact == yw->_userUnit && yw_coopMarkColorAll(yw, bact, meC); // COOP (18-11)
    SDL_Color classicC;
    bool classicColored = false;
    const bool blinkOn = (yw->_timeStamp / 300 & 1) || SDL_getenv("UA_TESTMARKS");
    if ( !hdSquad && (otherIn || bact == yw->_userUnit) && blinkOn
         && yw_coopClassicMark(yw, bact, otherIn ? otherAt : NULL, classicC) ) // COOP (Classic, 30-11)
    {
        v13[0] = 33;
        classicColored = true;
    }
    else if ( hdSquad && otherIn && blinkOn )
    {
        v13[0] = (char)(bact == yw->_userUnit && !meColored ? 137 : 136);
    }
    else if ( bact == yw->_userUnit && (yw->_timeStamp / 300 & 1 || (meColored && SDL_getenv("UA_TESTMARKS"))) )
    {
        v13[0] = (char)(meColored ? 136 : 33);
    }
    else if ( info_log.field_255C == bact->_gid && yw->_timeStamp - info_log.msgs[info_log.field_24C].field_4 < 10000 && yw->_timeStamp / 300 & 1 )
    {
        v13[0] = 34;
    }
    else
    {
        v13[0] = sub_4C7134(yw, bact);
    }
    v13[1] = 0;

    int v4;

    if ( bzda.field_1D0 & 0x20 )
        v4 = 9;
    else
        v4 = 0;

    FontUA::select_tileset(cur, 0);
    FontUA::store_u8(cur, 123);

    FontUA::select_tileset(cur, v4);
    FontUA::op17(cur, squadron_manager.entryWidth - yw->_fontBorderW);
    FontUA::store_u8(cur, 32);

    FontUA::select_tileset(cur, 0);
    FontUA::store_u8(cur, 125);
    FontUA::add_xpos(cur, -(squadron_manager.entryWidth - 2 * yw->_fontBorderW + 1));

    FontUA::select_tileset(cur, 28);

    SDL_Color otherC;
    const bool otherColored = otherIn && yw_coopMarkColor(yw, otherAt, otherC);
    std::map<size_t, SDL_Color> stTint;
    if ( classicColored )
        stTint[0] = classicC; // Classic: the white triangle in that colour
    else if ( meColored && (uint8_t)v13[0] == 136 )
        stTint[0] = meC; // me (and whoever is with me in it, blinking)
    else if ( otherColored && ((uint8_t)v13[0] == 136 || (uint8_t)v13[0] == 137) )
        stTint[0] = otherC;
    sub_4514F0(yw->_guiTiles[28], cur, v13, squadron_manager.entryWidth - 2 * yw->_fontBorderW, 64, &stTint, classicColored);

    FontUA::next_line(cur);
}

char ypaworld_func64__sub7__sub3__sub0__sub0__sub0(NC_STACK_ypabact *bact)
{
    if ( bact->_status == BACT_STATUS_NORMAL )
    {
        if ( bact->_status_flg & BACT_STFLAG_ESCAPE )
        {
            return 102;
        }
        else if ( bact->_secndTtype )
        {
            return 99;
        }
        else if ( bact->_primTtype )
        {
            return 98;
        }
    }
    else if ( bact->_status == BACT_STATUS_IDLE )
    {
        if ( bact->_status_flg & BACT_STFLAG_ESCAPE )
            return 102;
    }

    return 97;
}

void ypaworld_func64__sub7__sub3__sub0__sub0(NC_STACK_ypaworld *yw, NC_STACK_ypabact *bact, CmdStream *cur)
{
    std::string pv;
    
    int v46 = 0;
    NC_STACK_ypabact *v44 = NULL;

    if ( yw->_guiActFlags & 0x20 )
        v44 = yw->_bactOnMouse;

    pv += ypaworld_func64__sub7__sub3__sub0__sub0__sub0(bact);
    pv += '@'; //64

    int ttt = (yw->_timeStamp / 300) & 1;
    static const bool testMarks = SDL_getenv("UA_TESTMARKS") != NULL; // tests: the marks without blinking
    if ( testMarks )
        ttt = 1;

    // COOP (Remastered, mock-up 7 v3): the other player's unit blinks as an orange triangle (HD tile 136),
    // every unit has its life tube under the icon (128..131) and the mouse-over one a frame (132)
    const bool hdSquad = yw_TopHdOn();
    auto lifeCode = [](NC_STACK_ypabact *u) -> uint8_t
    {
        float f = u->_energy_max > 0 ? (float)u->_energy / (float)u->_energy_max : 0.0;
        return f > 0.75 ? 131 : (f > 0.5 ? 130 : (f > 0.25 ? 129 : 128)); // as the engine (map, hover)
    };
    int lifeX[64];
    uint8_t lifeC[64];
    int lifeN = 0;
    if ( hdSquad )
    {
        lifeX[lifeN] = squadron_manager.field_2D0;
        lifeC[lifeN++] = lifeCode(bact);
    }

    std::map<size_t, SDL_Color> pvTint; // COOP4: the marks of other players in their colours
    SDL_Color mc;
    // COOP (Classic, 30-11): the white triangle in the colour of the player in it (yw_coopClassicMark)
    auto classicMark = [&](NC_STACK_ypabact *u) -> bool
    {
        if ( hdSquad || !ttt || (u != yw->_userUnit && !yw->CoopTakenByOther(u)) )
            return false;
        if ( !yw_coopClassicMark(yw, u, yw->CoopTakenByOther(u) ? u : NULL, mc) )
            return false;
        pvTint[pv.size()] = mc;
        pv += '!'; //33
        return true;
    };
    if ( classicMark(bact) )
        ;
    else if ( hdSquad && ttt && yw->CoopTakenByOther(bact) )
    {
        if ( yw_coopMarkColor(yw, bact, mc) )
            pvTint[pv.size()] = mc;
        pv += (char)136;
    }
    else if ( bact == yw->_userUnit && ttt )
    {
        if ( hdSquad && yw_coopMarkColorAll(yw, bact, mc) ) // COOP (18-11): mine in my colour
        {
            pvTint[pv.size()] = mc;
            pv += (char)136;
        }
        else
            pv += '!'; //33
    }
    else if ( yw->_lastMsgSender == bact && ttt )
        pv += '"'; //34
    else
        pv += sub_4C7134(yw, bact);

    pv += '@'; //64

    if ( bact == v44 )
        v46 = squadron_manager.field_2D0;

    int v41 = squadron_manager.field_2D4;

    for ( NC_STACK_ypabact* &kid : bact->_kidList )
    {
        if ( kid->_status != BACT_STATUS_DEAD && kid->_status != BACT_STATUS_CREATE && kid->_status != BACT_STATUS_BEAM )
        {
            if ( classicMark(kid) )
                ;
            else if ( hdSquad && ttt && yw->CoopTakenByOther(kid) )
            {
                if ( yw_coopMarkColor(yw, kid, mc) )
                    pvTint[pv.size()] = mc;
                pv += (char)136;
            }
            else if ( kid == yw->_userUnit && ttt )
            {
                if ( hdSquad && yw_coopMarkColorAll(yw, kid, mc) ) // COOP (18-11): mine in my colour
                {
                    pvTint[pv.size()] = mc;
                    pv += (char)136;
                }
                else
                    pv += '!'; //33
            }
            else if ( kid == yw->_lastMsgSender && ttt )
                pv += '"'; //34
            else
                pv += sub_4C7134(yw, kid); 

            if ( kid == v44 )
                v46 = v41;

            if ( hdSquad && lifeN < 64 )
            {
                lifeX[lifeN] = v41;
                lifeC[lifeN++] = lifeCode(kid);
            }

            v41 += squadron_manager.field_2CC;

            if ( pv.size() >= 60 )
                break;
        }
    }

    int v22;
    if ( yw->_activeCmdrRemapIndex == -1 || bact != yw->_cmdrsRemap[ yw->_activeCmdrRemapIndex ] || bzda.field_1D0 & 0x20 )
        v22 = 0;
    else
        v22 = 9;

    FontUA::select_tileset(cur, 0);
    FontUA::store_u8(cur, 123);

    FontUA::select_tileset(cur, v22);
    FontUA::op17(cur, squadron_manager.entryWidth - yw->_fontBorderW);
    FontUA::store_u8(cur, 32);

    FontUA::select_tileset(cur, 0);
    FontUA::store_u8(cur, 125);

    FontUA::add_xpos(cur, -(squadron_manager.entryWidth - 2 * yw->_fontBorderW + 1));

    FontUA::select_tileset(cur, 28);

    sub_4514F0(yw->_guiTiles[28], cur, pv, squadron_manager.entryWidth - 2 * yw->_fontBorderW, 64, &pvTint, !hdSquad);

    if ( hdSquad )
    {
        if ( v46 )
        {
            lifeX[lifeN < 64 ? lifeN : 63] = v46;
            lifeC[lifeN < 64 ? lifeN : 63] = 132;
            lifeN = std::min(lifeN + 1, 64);
        }
        v46 = 0;
        const int rowW = squadron_manager.entryWidth - 2 * yw->_fontBorderW;
        for (int i = 0; i < lifeN; i++)
        {
            if ( squadron_manager.entryWidth - squadron_manager.field_2CC - yw->_fontBorderW > lifeX[i] )
            {
                FontUA::add_xpos(cur, -rowW + lifeX[i]);
                FontUA::store_u8(cur, lifeC[i]);
                FontUA::add_xpos(cur, rowW - lifeX[i] - yw->_guiTiles[28]->map[lifeC[i]].w);
            }
        }
    }

    if ( v46 )
    {
        if ( squadron_manager.entryWidth - squadron_manager.field_2CC - yw->_fontBorderW > v46 )
        {
            FontUA::add_xpos(cur, -(squadron_manager.entryWidth - 2 * yw->_fontBorderW));
            FontUA::add_xpos(cur, v46);

            float v40 = (float)v44->_energy / (float)v44->_energy_max;

            if ( v40 > 0.25 )
            {
                if ( v40 > 0.5 )
                {
                    if ( v40 > 0.75 )
                        FontUA::store_u8(cur, 131);
                    else
                        FontUA::store_u8(cur, 130);
                }
                else
                {
                    FontUA::store_u8(cur, 129);
                }
            }
            else
            {
                FontUA::store_u8(cur, 128);
            }
        }
    }

    FontUA::next_line(cur);
}

void ypaworld_func64__sub7__sub3__sub0__sub3(NC_STACK_ypaworld *yw, CmdStream *cur)
{
    int v23 = squadron_manager.entryWidth - yw->_fontBorderW;

    if ( yw->_activeCmdrRemapIndex == -1 || bzda.field_1D0 & 0x20 )
    {
        FontUA::select_tileset(cur, 0);
        FontUA::store_u8(cur, '{');
    }
    else
    {
        int v5 = yw->_cmdrsRemap[ yw->_activeCmdrRemapIndex ]->_aggr;
        FontUA::select_tileset(cur, 0);
        FontUA::store_u8(cur, '{');
        FontUA::store_u8(cur, ' ');

        FontUA::select_tileset(cur, 25);
        FontUA::store_u8(cur, 49);

        if (v5 < 25)
            FontUA::select_tileset(cur, 24);

        FontUA::store_u8(cur, 50);

        if (v5 >= 25 && v5 < 50)
            FontUA::select_tileset(cur, 24);

        FontUA::store_u8(cur, 51);

        if (v5 >= 50 && v5 < 75)
            FontUA::select_tileset(cur, 24);

        FontUA::store_u8(cur, 52);

        if (v5 >= 75 && v5 < 100)
            FontUA::select_tileset(cur, 24);

        FontUA::store_u8(cur, 53);

        FontUA::select_tileset(cur, 0);

        FontUA::set_txtColor(cur, yw->_iniColors[60].r, yw->_iniColors[60].g, yw->_iniColors[60].b);

        FontUA::FormateClippedText(yw->_guiTiles[0], cur, fmt::sprintf(" %d", yw->_activeCmdrKidsCount + 1) , 4 * yw->_guiTiles[0]->map[65].w, 32);

        FontUA::store_u8(cur, ' ');

        FontUA::select_tileset(cur, 0);
    }

    FontUA::op17(cur, v23);
    FontUA::store_u8(cur, ' ');
    FontUA::store_u8(cur, '}');

    FontUA::next_line(cur);

    FontUA::reset_tileset(cur, 28);

    FontUA::set_yoff(cur, yw->_guiTiles[28]->h - yw->_fontBorderH);

    FontUA::store_u8(cur, 38);

    FontUA::op17(cur, squadron_manager.entryWidth - yw->_fontBorderW);

    FontUA::store_u8(cur, 47);
    FontUA::store_u8(cur, 61);
}



void ypaworld_func64__sub7__sub3__sub0(NC_STACK_ypaworld *yw, TInputState *inpt)
{
    TClickBoxInf *winpt = &inpt->ClickInf;
    
    squadron_manager.itemBlock.clear();

    squadron_manager.ItemsPreLayout(yw, &squadron_manager.itemBlock, 0, "{ }");

    FontUA::select_tileset(&squadron_manager.itemBlock, 28);

    for (int i = 0; i < squadron_manager.shownEntries; i++)
    {
        NC_STACK_ypabact *v8 = squadron_manager.squads[i];

        if ( v8 )
        {
            if ( v8 == yw->_userRobo )
            {
                ypaworld_func64__sub7__sub3__sub0__sub1(yw, v8, &squadron_manager.itemBlock);
            }
            else
            {
                if ( v8->IsParentMyRobo() )
                    ypaworld_func64__sub7__sub3__sub0__sub0(yw, v8, &squadron_manager.itemBlock);
                else
                    ypaworld_func64__sub7__sub3__sub0__sub2(yw, &squadron_manager.itemBlock);
            }
        }
        else
        {
            ypaworld_func64__sub7__sub3__sub0__sub2(yw, &squadron_manager.itemBlock);
        }
    }

    ypaworld_func64__sub7__sub3__sub0__sub3(yw, &squadron_manager.itemBlock);

    if ( squadron_manager.field_2A8 & 1 )
    {
        if ( squadron_manager.field_2C8 != winpt->move.ScreenPos.x || squadron_manager.field_2CA != winpt->move.ScreenPos.y )
        {
            sub_4C7950(yw, &squadron_manager.itemBlock, squadron_manager.field_2C4, squadron_manager.field_2C6);

            if ( squadron_manager.field_2A8 & 2 )
                sub_4C7950(yw, &squadron_manager.itemBlock, squadron_manager.field_2C4 + squadron_manager.field_2CC / 4, squadron_manager.field_2C6 + (yw->_fontH / 4) );
        }
    }

    FontUA::set_end(&squadron_manager.itemBlock);
}

void sub_4C707C(NC_STACK_ypaworld *yw)
{
    squadron_manager.squads.fill(NULL);

    if ( (size_t)(squadron_manager.firstShownEntries + squadron_manager.shownEntries) >= yw->_cmdrsRemap.size() + 1 )
    {
        squadron_manager.firstShownEntries = yw->_cmdrsRemap.size() + 1 - squadron_manager.shownEntries;

        if ( squadron_manager.firstShownEntries < 0 )
            squadron_manager.firstShownEntries = 0;
    }

    int v5 = squadron_manager.firstShownEntries;
    for (int i = 0; i < (int)yw->_cmdrsRemap.size() + 1; i++ )
    {
        NC_STACK_ypabact *v6;

        if ( i )
            v6 = yw->_cmdrsRemap.at(i - 1);
        else
            v6 = yw->_userRobo;

        if ( i >= v5 && i - v5 < squadron_manager.shownEntries )
            squadron_manager.squads[i - v5] = v6;
    }

    squadron_manager.numEntries = yw->_cmdrsRemap.size() + 1;
}


bool NC_STACK_ypaworld::ypaworld_func64__sub7__sub3__sub2()
{
    // The squad list may have shrunk while dragging (a squad died, or in coop the other
    // player regrouped / the copilot restored its station): then the drag is over.
    // Before, the out-of-range index aborted the game (crash of the copilot 02-11).
    if ( squadron_manager.field_2B4 < 0 || squadron_manager.field_2B4 >= (int)_cmdrsRemap.size() )
        return false;

    NC_STACK_ypabact *bct = _cmdrsRemap[squadron_manager.field_2B4];
    if ( !bct )
        return false;

    if ( bct == squadron_manager.field_2BC )
    {
        if (bct->_status != BACT_STATUS_DEAD && bct->_status != BACT_STATUS_CREATE && bct->_status != BACT_STATUS_BEAM )
            return true;
    }


    for ( NC_STACK_ypabact* &kid : bct->_kidList )
    {
        if ( kid == squadron_manager.field_2BC )
        {
            if ( kid->_status != BACT_STATUS_DEAD && kid->_status != BACT_STATUS_CREATE && kid->_status != BACT_STATUS_BEAM )
                return true;
        }
    }
    return false;
}

void ypaworld_func64__sub7__sub3__sub3(NC_STACK_ypaworld *yw, TClickBoxInf *winpt)
{
    if ( winpt->selected_btn != &squadron_manager
            || winpt->selected_btnID < 8
            || squadron_manager.numEntries <= (int32_t)(winpt->selected_btnID - 8 + squadron_manager.firstShownEntries)
            || squadron_manager.squads[ winpt->selected_btnID - 8 ] == 0
            || squadron_manager.squads[ winpt->selected_btnID - 8 ] == yw->_userRobo )
    {
        if ( squadron_manager.field_2A8 & 2 )
        {
            if ( squadron_manager.field_2BC->_host_station != squadron_manager.field_2BC->_parent )
            {
                NC_STACK_ypabact *v3 = NULL;

                World::RefBactList *kidlist = squadron_manager.field_2BC->_kidRef.PList();
                if (kidlist)
                {
                    World::RefBactList::iterator it = squadron_manager.field_2BC->_kidRef;

                    while(it != kidlist->end())
                    {
                        NC_STACK_ypabact *itbact = *it;
                        it++;

                        bact_arg109 arg109;

                        if ( v3 )
                        {
                            arg109.field_4 = itbact;
                            arg109.field_0 = 4;
                        }
                        else
                        {
                            arg109.field_4 = NULL;
                            arg109.field_0 = 3;

                            v3 = itbact;
                        }
                        yw->CoopReorganize(v3, &arg109);
                    }
                }
            }
        }
        else
        {
            bact_arg109 arg109;
            arg109.field_4 = NULL;
            arg109.field_0 = 3;

            yw->CoopReorganize(squadron_manager.field_2BC, &arg109);
        }
        yw->_activeCmdrID = squadron_manager.field_2BC->_commandID;
        sub_4C707C(yw);
        yw->sub_4C40AC();
    }
    else
    {
        NC_STACK_ypabact *v6 = squadron_manager.squads[ winpt->selected_btnID - 8 ];
        int v7;
        if ( squadron_manager.field_2BC->IsParentMyRobo() )
            v7 = v6 == squadron_manager.field_2BC;
        else
            v7 = v6 == squadron_manager.field_2BC->_parent;

        if ( !v7 )
        {
            if ( squadron_manager.field_2A8 & 2 )
            {
                if ( squadron_manager.field_2BC->_host_station != squadron_manager.field_2BC->_parent )
                {
                    World::RefBactList *kidlist = squadron_manager.field_2BC->_kidRef.PList();
                    if (kidlist)
                    {
                        World::RefBactList::iterator it = squadron_manager.field_2BC->_kidRef;
                        while ( it != kidlist->end() )
                        {
                            NC_STACK_ypabact *itbact = *it;
                            it++;

                            bact_arg109 arg109;
                            arg109.field_0 = 1;
                            arg109.field_4 = v6;
                            yw->CoopReorganize(itbact, &arg109);
                        }
                    }
                }
                else
                {
                    bact_arg109 arg109;
                    arg109.field_0 = 1;
                    arg109.field_4 = v6;
                    yw->CoopReorganize(squadron_manager.field_2BC, &arg109);
                }
            }
            else
            {
                bact_arg109 arg109;
                arg109.field_0 = 4;
                arg109.field_4 = squadron_manager.field_2BC;
                yw->CoopReorganize(v6, &arg109);
            }
            yw->_activeCmdrID = v6->_commandID;
            sub_4C707C(yw);
            yw->sub_4C40AC();
        }
    }
}

void NC_STACK_ypaworld::ypaworld_func64__sub7__sub3__sub4(NC_STACK_ypabact *bact)
{
    if ( bact->_status == BACT_STATUS_NORMAL )
    {
        if ( bact->_status_flg & BACT_STFLAG_ESCAPE )
            SetShowingTooltip(Locale::TIP_FINDER_ESCAPE);
        else if ( bact->_secndTtype )
            SetShowingTooltip(Locale::TIP_FINDER_FIGHTING);
        else if ( bact->_primTtype )
            SetShowingTooltip(Locale::TIP_FINDER_MOVE);
    }
    else if (bact->_status == BACT_STATUS_IDLE)
        SetShowingTooltip(Locale::TIP_FINDER_WAITORDER);
}

NC_STACK_ypabact * NC_STACK_ypaworld::sub_4C7B0C(int sqid, int a3)
{
    NC_STACK_ypabact *v3 = squadron_manager.squads[sqid];

    if ( !v3 )
    {
        squadron_manager.field_2B0 = -1;
        squadron_manager.field_2AC = -1;
        return NULL;
    }

    if ( v3 == _userRobo )
    {
        squadron_manager.field_2B0 = -1;
        squadron_manager.field_2AC = -1;
        return _userRobo;
    }

    squadron_manager.field_2B0 = -1;
    squadron_manager.field_2AC = squadron_manager.firstShownEntries + sqid - 1;

    if ( a3 > squadron_manager.field_2D0 && a3 < squadron_manager.field_2D0 + squadron_manager.field_2CC )
        return v3;

    int v5 = a3 - squadron_manager.field_2D4;
    if ( v5 < 0 )
    {
        squadron_manager.field_2B0 = -1;
        squadron_manager.field_2AC = -1;
        return NULL;
    }

    squadron_manager.field_2B0 = v5 / squadron_manager.field_2CC;

    int v6 = squadron_manager.field_2B0;

    for(NC_STACK_ypabact * &bact : v3->_kidList)
    {
        if (bact->_status != BACT_STATUS_DEAD && bact->_status != BACT_STATUS_CREATE && bact->_status != BACT_STATUS_BEAM)
        {
            v6--;
            if (v6 == -1)
            {
                return bact;
            }
        }
    }

    squadron_manager.field_2B0 = -1;
    squadron_manager.field_2AC = -1;
    return NULL;
}

int NC_STACK_ypaworld::ypaworld_func64__sub7__sub3__sub1(TClickBoxInf *winpt)
{
    if ( winpt->selected_btnID < 8 )
        return 0;
    if ( bzda.field_1D0 & 8 )
        return 0;
    if ( (int32_t)(winpt->selected_btnID - 8 + squadron_manager.firstShownEntries) >= squadron_manager.numEntries )
        return 0;

    NC_STACK_ypabact *v5 = sub_4C7B0C(winpt->selected_btnID - 8, winpt->move.BtnPos.x);

    if ( !v5 )
        return 0;

    if ( robo_map.IsOpen() )
    {
        if ( winpt->flag & TClickBoxInf::FLAG_RM_DOWN )
        {
            robo_map.field_1D8 = v5->_position.x;
            robo_map.field_1ED = 0;
            robo_map.field_1DC = v5->_position.z;

            sub_4C1814(this, robo_map.field_1CC - robo_map.field_244, robo_map.field_1D2);
        }
    }

    if ( v5 == _userRobo )
        return 0;

    squadron_manager.field_2B4 = squadron_manager.field_2AC;
    squadron_manager.field_2B8 = squadron_manager.field_2B0;
    squadron_manager.field_2C8 = winpt->move.ScreenPos.x;
    squadron_manager.field_2BC = v5;

    if ( v5->IsParentMyRobo() )
    {
        squadron_manager.field_2C0 = -(winpt->move.BtnPos.x - squadron_manager.field_2D0);
    }
    else
    {
        int v11 = winpt->move.BtnPos.x - squadron_manager.field_2D4;
        squadron_manager.field_2C0 = -(v11 % squadron_manager.field_2CC);
    }

    squadron_manager.field_2C2 = -winpt->move.BtnPos.y;
    squadron_manager.field_2CA = winpt->move.ScreenPos.y;
    return 1;
}

void NC_STACK_ypaworld::SquadManager_InputHandle(TInputState *inpt)
{
    if ( squadron_manager.flags & (GuiBase::FLAG_CLOSED | GuiBase::FLAG_ICONIFED) )
    {
        squadron_manager.field_2A8 &= 0xFFFFFFFE;
        squadron_manager.InputHandle(this, inpt);
    }
    else
    {
        TClickBoxInf *winpt = &inpt->ClickInf;
        sub_4C707C(this);

        if ( squadron_manager.field_2A8 & 1 )
        {
            if ( ypaworld_func64__sub7__sub3__sub2() && (winpt->flag & (TClickBoxInf::FLAG_LM_HOLD | TClickBoxInf::FLAG_RM_HOLD)) != (TClickBoxInf::FLAG_LM_HOLD | TClickBoxInf::FLAG_RM_HOLD) )
            {
                if ( winpt->flag & (TClickBoxInf::FLAG_LM_HOLD | TClickBoxInf::FLAG_RM_HOLD) )
                {
                    squadron_manager.field_2C4 = winpt->move.ScreenPos.x + squadron_manager.field_2C0;
                    squadron_manager.field_2C6 = winpt->move.ScreenPos.y + squadron_manager.field_2C2;
                }
                else
                {
                    ypaworld_func64__sub7__sub3__sub3(this, winpt);
                    squadron_manager.field_2A8 &= 0xFFFFFFFC;
                }
            }
            else
            {
                squadron_manager.field_2A8 &= 0xFFFFFFFC;
            }
        }
        else if ( inpt->ClickInf.selected_btn == &squadron_manager )
        {
            if ( inpt->ClickInf.selected_btnID == 7 )
            {
                if ( winpt->flag & TClickBoxInf::FLAG_BTN_UP )
                {
                    sub_449DE8(Locale::Text::Help(Locale::HELP_FINDERWND));
                }
                SetShowingTooltip(Locale::TIP_ONLINEHELP);
            }
            if ( winpt->selected_btnID == 6 && this->_activeCmdrRemapIndex != -1 && !(bzda.field_1D0 & 0x20) )
            {
                int v9 = (winpt->move.BtnPos.x - squadron_manager.field_2DC) / _guiTiles[24]->map[49].w;

                if ( v9 >= 0 && v9 <= 4 )
                {
                    if ( winpt->flag & TClickBoxInf::FLAG_BTN_DOWN )
                    {
                        _cmdrsRemap[_activeCmdrRemapIndex]->setBACT_aggression(25 * v9);

                        if ( _coopCopilot )
                            CoopSendSimple(uamessage_coopOrder::ACTION_AGGRESSION, _cmdrsRemap[_activeCmdrRemapIndex]->_gid, 25 * v9);

                        if ( _GameShell )
                            SFXEngine::SFXe.startSound(&_GameShell->samples1_info, 3);
                    }
                }

                switch ( v9 )
                {
                case 0:
                    SetShowingTooltipWithHotkey(Locale::TIP_GUI_AGGR_0, 38);
                    break;

                case 1:
                    SetShowingTooltipWithHotkey(Locale::TIP_GUI_AGGR_1, 39);
                    break;

                case 2:
                    SetShowingTooltipWithHotkey(Locale::TIP_GUI_AGGR_2, 40);
                    break;

                case 3:
                    SetShowingTooltipWithHotkey(Locale::TIP_GUI_AGGR_3, 41);
                    break;

                case 4:
                    SetShowingTooltipWithHotkey(Locale::TIP_GUI_AGGR_4, 42);
                    break;

                default:
                    break;
                }

                if ( winpt->move.BtnPos.x >= squadron_manager.field_2D8 )
                    SetShowingTooltip(Locale::TIP_COUNTINSQUAD);
            }

            if ( winpt->flag & (TClickBoxInf::FLAG_RM_DOWN | TClickBoxInf::FLAG_LM_DOWN) )
            {
                if ( ypaworld_func64__sub7__sub3__sub1(winpt) )
                {
                    squadron_manager.field_2A8 &= 0xFFFFFFFC;
                    squadron_manager.field_2A8 |= 1;

                    if ( winpt->flag & TClickBoxInf::FLAG_RM_DOWN )
                        squadron_manager.field_2A8 |= 3;

                    squadron_manager.field_2C4 = winpt->move.ScreenPos.x + squadron_manager.field_2C0;
                    squadron_manager.field_2C6 = winpt->move.ScreenPos.y + squadron_manager.field_2C2;
                }
            }
            if ( squadron_manager.mouseItem != -1 )
            {
                int v17 = squadron_manager.mouseItem - squadron_manager.firstShownEntries;

                if ( v17 >= 0 && v17 < squadron_manager.maxShownEntries )
                {
                    NC_STACK_ypabact *v18 = squadron_manager.squads[v17];
                    if ( v18 )
                    {
                        if ( winpt->move.BtnPos.x < squadron_manager.field_2D0 )
                            ypaworld_func64__sub7__sub3__sub4(v18);
                    }
                }
            }
        }

        squadron_manager.InputHandle(this, inpt);
        squadron_manager.Formate(this);
        ypaworld_func64__sub7__sub3__sub0(this, inpt);
    }
}


void sub_4C1FBC()
{
    ButtonBox &pMapInter = robo_map.buttons[17];

    int v0 = -(pMapInter.x + robo_map.x + (pMapInter.w / 2));
    int v3 = -(pMapInter.y + robo_map.y + (pMapInter.h / 2));
    flt_516524 = (float)(v0 + dword_516510) * robo_map.field_1E0 + robo_map.field_1D8;
    flt_51652C = (float)(v0 + dword_516518) * robo_map.field_1E0 + robo_map.field_1D8;
    flt_516528 = robo_map.field_1DC - (float)(v3 + dword_516514) * robo_map.field_1E4;
    flt_516530 = robo_map.field_1DC - (float)(v3 + dword_51651C) * robo_map.field_1E4;

    if ( flt_516524 > flt_51652C )
    {
        float v4 = flt_516524;
        flt_516524 = flt_51652C;
        flt_51652C = v4;
    }

    if ( flt_516528 > flt_516530 )
    {
        float v5 = flt_516528;
        flt_516528 = flt_516530;
        flt_516530 = v5;
    }
}

void ypaworld_func64__sub7__sub1__sub0(NC_STACK_ypaworld *yw)
{
    int v8 = 0;

    int v22 = flt_516524 / World::CVSectorLength;
    int v6 = -flt_516530 / World::CVSectorLength;
    int v24 = flt_51652C / World::CVSectorLength;
    int v23 = -flt_516528 / World::CVSectorLength;

    if ( v22 >= yw->_mapSize.x )
        v22 = yw->_mapSize.x - 1;
    else if ( v22 < 1 )
        v22 = 1;

    if ( v24 >= yw->_mapSize.x )
        v24 = yw->_mapSize.x - 1;
    else if ( v24 < 1 )
        v24 = 1;

    if ( v6 >= yw->_mapSize.y )
        v6 = yw->_mapSize.y - 1;
    else if ( v6 < 1 )
        v6 = 1;

    if ( v23 >= yw->_mapSize.y )
        v23 = yw->_mapSize.y - 1;
    else if ( v23 < 1 )
        v23 = 1;

    NC_STACK_ypabact *v13 = NULL;

    for (int i = v6; i <= v23; i++)
    {
        for (int j = v22; j <= v24; j++)
        {
            cellArea &cll = yw->_cells(j, i);

            if ( robo_map.MapViewMask & cll.view_mask )
            {
                for ( NC_STACK_ypabact* &bct : cll.unitsList )
                {
                    if ( bct->_owner == yw->_userRobo->_owner )
                    {
                        if ( bct->_position.x > flt_516524 && bct->_position.z > flt_516528 && bct->_position.x < flt_51652C && bct->_position.z < flt_516530 )
                        {
                            if ( bct->_bact_type != BACT_TYPES_MISSLE && bct->_bact_type != BACT_TYPES_GUN )
                            {
                                if ( bct->_status != BACT_STATUS_CREATE && bct->_status != BACT_STATUS_BEAM && bct->_status != BACT_STATUS_DEAD )
                                {

                                    if ( v13 )
                                    {
                                        if ( bct->_bact_type != BACT_TYPES_ROBO )
                                        {
                                            bact_arg109 arg109;
                                            arg109.field_4 = bct;
                                            arg109.field_0 = 4;

                                            yw->CoopReorganize(v13, &arg109);

                                            v8 = 0;
                                        }
                                    }
                                    else
                                    {
                                        if ( bct->_bact_type == BACT_TYPES_ROBO )
                                        {
                                            if ( bct == yw->_userRobo )
                                                v8 = 1;
                                        }
                                        else
                                        {
                                            v13 = bct;

                                            bact_arg109 arg109;
                                            arg109.field_4 = NULL;
                                            arg109.field_0 = 3;

                                            yw->CoopReorganize(v13, &arg109);

                                            v8 = 0;
                                        }
                                    }


                                }
                            }
                        }
                    }
                }
            }

        }
    }

    if ( v8 )
        bzda.field_1D0 = bzda.field_1CC & 0x20;

    if ( v13 )
        yw->_activeCmdrID = v13->_commandID;

    yw->sub_4C40AC();
}

void  RoboMap_InputHandle(NC_STACK_ypaworld *yw, TInputState *inpt)
{
    if ( robo_map.IsClosed() )
    {
        robo_map.field_1E8 &= 0xFFFFFDE8;
    }
    else
    {
        robo_map.MapViewMask = cellArea::ViewMask( yw->_userRobo->_owner );

        TClickBoxInf *winpt = &inpt->ClickInf;

        static const bool testMapAll = SDL_getenv("UA_TESTMAPALL") != NULL; // tests: whole map seen (map pictures)
        if ( yw->_showDebugMode || testMapAll )
            robo_map.MapViewMask = -1;

        switch ( inpt->HotKeyID )
        {
        case 10:
            winpt->selected_btn = &robo_map;
            winpt->selected_btnID = 3;
            winpt->flag |= TClickBoxInf::FLAG_BTN_DOWN;
            break;

        case 11:
            winpt->selected_btn = &robo_map;
            winpt->selected_btnID = 4;
            winpt->flag |= TClickBoxInf::FLAG_BTN_DOWN;
            break;

        case 12:
            winpt->selected_btn = &robo_map;
            winpt->selected_btnID = 5;
            winpt->flag |= TClickBoxInf::FLAG_BTN_DOWN;
            break;

        case 14:
            winpt->selected_btn = &robo_map;
            winpt->selected_btnID = 6;
            winpt->flag |= TClickBoxInf::FLAG_BTN_DOWN;
            break;

        case 16:
            winpt->selected_btn = &robo_map;
            winpt->selected_btnID = 7;
            winpt->flag |= TClickBoxInf::FLAG_BTN_UP;
            break;

        case 17:
            winpt->selected_btn = &robo_map;
            winpt->selected_btnID = 8;
            winpt->flag |= TClickBoxInf::FLAG_BTN_UP;
            break;

        case 18:
            winpt->selected_btn = &robo_map;
            winpt->selected_btnID = 9;
            winpt->flag |= TClickBoxInf::FLAG_BTN_UP;
            break;

        default:
            break;
        }

        if ( robo_map.field_1E8 & 1 )
        {
            if ( winpt->flag & TClickBoxInf::FLAG_LM_HOLD )
            {
                int v15 = winpt->move.ScreenPos.x + robo_map.field_218;
                int v16 = winpt->move.ScreenPos.y + robo_map.field_21A;

                if ( v15 < robo_map.field_210 )
                    v15 = robo_map.field_210;
                else if ( v15 > robo_map.field_214 )
                    v15 = robo_map.field_214;

                if ( v16 < robo_map.field_212 )
                    v16 = robo_map.field_212;
                else if ( v16 > robo_map.field_216 )
                    v16 = robo_map.field_216;

                if ( v15 + robo_map.x >= yw->_screenSize.x )
                    v15 = yw->_screenSize.x - robo_map.x;

                if ( robo_map.y + v16 >= yw->_screenSize.y - yw->_downScreenBorder )
                    v16 = yw->_screenSize.y - yw->_downScreenBorder - robo_map.y;

                robo_map.h = v16;
                robo_map.w = v15;
            }
            else
            {
                robo_map.field_1E8 &= 0xFFFFFFFE;
                yw->_guiDragDefaultMouse = false;
            }
        }
        else if ( robo_map.field_1E8 & 2 )
        {
            if ( winpt->flag & TClickBoxInf::FLAG_LM_HOLD )
            {
                robo_map.field_1ED = 0;
                robo_map.field_1D8 = (yw->_mapSize.x * World::CVSectorLength) / (float)robo_map.field_1CC * (float)(winpt->move.ScreenPos.x - robo_map.field_21C ) + robo_map.field_220;
            }
            else
            {
                robo_map.field_1E8 &= 0xFFFFFFFD;
                yw->_guiDragDefaultMouse = false;
            }
        }
        else if ( robo_map.field_1E8 & 4 )
        {
            if ( winpt->flag & TClickBoxInf::FLAG_LM_HOLD )
            {
                robo_map.field_1ED = 0;
                robo_map.field_1DC = robo_map.field_224 - (yw->_mapSize.y * World::CVSectorLength) / (float)robo_map.field_1D2 * (float)(winpt->move.ScreenPos.y - robo_map.field_21E);
            }
            else
            {
                robo_map.field_1E8 &= 0xFFFFFFFB;
                yw->_guiDragDefaultMouse = false;
            }
        }
        else if ( robo_map.field_1E8 & 0x10 )
        {
            if ( winpt->flag & TClickBoxInf::FLAG_RM_HOLD )
            {
                robo_map.field_1ED = 0;
                robo_map.field_1D8 = robo_map.field_220 + (float)(robo_map.field_21C - winpt->move.ScreenPos.x) * robo_map.field_1E0;
                robo_map.field_1DC = robo_map.field_224 - (float)(robo_map.field_21E - winpt->move.ScreenPos.y) * robo_map.field_1E4;
            }
            else
            {
                int v25 = abs(robo_map.field_21C - winpt->move.ScreenPos.x);
                int v27 = abs(robo_map.field_21E - winpt->move.ScreenPos.y);

                if ( v25 <= 1 && v27 <= 1 )
                {
                    yw->_activeCmdrRemapIndex = -1;
                    yw->_activeCmdrID = 0;

                    if ( bzda.field_1D0 & 0x28 )
                        bzda.field_1D0 = bzda.field_1CC & 1;
                }
                robo_map.field_1E8 &= 0xFFFFFFEF;
                yw->_guiDragDefaultMouse = false;
            }
        }
        else if ( robo_map.field_1E8 & 0x200 )
        {
            dword_516518 = winpt->move.ScreenPos.x;
            dword_51651C = winpt->move.ScreenPos.y;

            sub_4C1FBC();

            if ( !(winpt->flag & TClickBoxInf::FLAG_LM_HOLD) )
            {
                if ( abs(dword_516518 - dword_516510) <= 5 || abs(dword_51651C - dword_516514) <= 5 )
                {
                    robo_map.field_1E8 &= 0xFFFFFDFF;
                    winpt->flag |= TClickBoxInf::FLAG_LM_DOWN;
                }
                else
                {
                    bzda.field_1D0 = 1;
                    robo_map.field_1E8 &= 0xFFFFFDFF;
                    ypaworld_func64__sub7__sub1__sub0(yw);
                }
            }
        }
        else if ( winpt->selected_btn == &robo_map )
        {
            if ( winpt->flag & TClickBoxInf::FLAG_RM_DOWN )
            {
                if ( winpt->selected_btnID == 17 )
                {
                    robo_map.field_220 = robo_map.field_1D8;
                    robo_map.field_21C = winpt->move.ScreenPos.x;
                    robo_map.field_21E = winpt->move.ScreenPos.y;
                    robo_map.field_224 = robo_map.field_1DC;
                    robo_map.field_1E8 |= 0x10;
                    yw->_guiDragDefaultMouse = true;
                }
            }

            if ( winpt->flag & TClickBoxInf::FLAG_LM_DOWN )
            {
                if ( winpt->selected_btnID == 17 )
                {
                    robo_map.field_1E8 |= 0x200;
                    dword_516510 = winpt->move.ScreenPos.x;
                    dword_516514 = winpt->move.ScreenPos.y;
                    dword_516518 = dword_516510;
                    dword_51651C = dword_516514;

                    sub_4C1FBC();

                    winpt->flag &= ~TClickBoxInf::FLAG_LM_DOWN;
                }
            }

            if ( winpt->selected_btnID > 1 && winpt->selected_btnID <= 9 )
            {
                if ( winpt->flag & TClickBoxInf::FLAG_BTN_DOWN )
                {
                    if ( yw->_GameShell )
                        SFXEngine::SFXe.startSound(&yw->_GameShell->samples1_info, 3);
                }
            }

            if ( winpt->flag & TClickBoxInf::FLAG_BTN_DOWN )
            {
                switch ( winpt->selected_btnID )
                {
                case 16:
                    robo_map.field_218 = robo_map.w - winpt->ldw_pos.ScreenPos.x;
                    robo_map.field_21A = robo_map.h - winpt->ldw_pos.ScreenPos.y;

                    robo_map.field_1E8 |= 1;
                    yw->_guiDragDefaultMouse = true;
                    break;

                case 14:
                    robo_map.field_21C = winpt->ldw_pos.ScreenPos.x;
                    robo_map.field_220 = robo_map.field_1D8;
                    robo_map.field_1E8 |= 2;
                    yw->_guiDragDefaultMouse = true;
                    break;

                case 11:
                    robo_map.field_21E = winpt->ldw_pos.ScreenPos.y;
                    robo_map.field_224 = robo_map.field_1DC;
                    robo_map.field_1E8 |= 4;
                    yw->_guiDragDefaultMouse = true;
                    break;

                case 3:
                    if ( robo_map.field_1EC & 1 )
                        robo_map.field_1EC &= 0xFE;
                    else
                        robo_map.field_1EC |= 1;

                    sub_4C1970(yw, 0);
                    break;

                case 4:
                    if ( robo_map.field_1EC & 2 )
                        robo_map.field_1EC &= 0xFD;
                    else
                        robo_map.field_1EC |= 2;

                    sub_4C1970(yw, 0);
                    break;

                case 5:
                    if ( robo_map.field_1EC & 4 )
                        robo_map.field_1EC &= 0xFB;
                    else
                        robo_map.field_1EC |= 4;

                    sub_4C1970(yw, 0);
                    break;

                case 6:
                    robo_map.field_1ED = robo_map.field_1ED != 1;
                    break;

                default:
                    break;
                }
            }

            switch ( winpt->selected_btnID )
            {
            case 13:
                if ( winpt->flag & (TClickBoxInf::FLAG_BTN_DOWN | TClickBoxInf::FLAG_BTN_HOLD) )
                {
                    robo_map.field_220 = robo_map.field_1D8;
                    robo_map.field_1ED = 0;
                    robo_map.field_1D8 = yw->_mapSize.x * World::CVSectorLength / (-1.0 * (float)robo_map.field_1CC) + robo_map.field_1D8;
                }
                break;

            case 15:
                if ( winpt->flag & (TClickBoxInf::FLAG_BTN_DOWN | TClickBoxInf::FLAG_BTN_HOLD) )
                {
                    robo_map.field_220 = robo_map.field_1D8;
                    robo_map.field_1ED = 0;
                    robo_map.field_1D8 = yw->_mapSize.x * World::CVSectorLength / (float)robo_map.field_1CC + robo_map.field_1D8;
                }
                break;

            case 10:
                if ( winpt->flag & (TClickBoxInf::FLAG_BTN_DOWN | TClickBoxInf::FLAG_BTN_HOLD) )
                {
                    robo_map.field_224 = robo_map.field_1DC;
                    robo_map.field_1ED = 0;
                    robo_map.field_1DC = robo_map.field_1DC - yw->_mapSize.y * World::CVSectorLength / (-1.0 * (float)robo_map.field_1D2);
                }
                break;

            case 12:
                if ( winpt->flag & (TClickBoxInf::FLAG_BTN_DOWN | TClickBoxInf::FLAG_BTN_HOLD) )
                {
                    robo_map.field_224 = robo_map.field_1DC;
                    robo_map.field_1ED = 0;
                    robo_map.field_1DC = robo_map.field_1DC - yw->_mapSize.y * World::CVSectorLength / (float)robo_map.field_1D2;
                }
                break;

            case 9:
                if ( winpt->flag & (TClickBoxInf::FLAG_BTN_DOWN | TClickBoxInf::FLAG_BTN_HOLD) )
                    robo_map.field_1E8 |= 0x20;

                if ( winpt->flag & TClickBoxInf::FLAG_BTN_UP )
                {
                    int tmp1, tmp2, tmp3, tmp4;
                    tmp1 = robo_map.field_208;
                    tmp2 = robo_map.field_20A;
                    tmp3 = robo_map.field_20C;
                    tmp4 = robo_map.field_20E;

                    robo_map.field_208 = robo_map.x;
                    robo_map.field_20A = robo_map.y;
                    robo_map.field_20C = robo_map.w;
                    robo_map.field_20E = robo_map.h;

                    robo_map.x = tmp1;
                    robo_map.y = tmp2;
                    robo_map.w = tmp3;
                    robo_map.h = tmp4;
                }
                break;

            case 2:
                if ( winpt->flag & (TClickBoxInf::FLAG_BTN_DOWN | TClickBoxInf::FLAG_BTN_HOLD) )
                    robo_map.flags |= GuiBase::FLAG_HELP_DOWN;

                if ( winpt->flag & TClickBoxInf::FLAG_BTN_UP )
                {
                    robo_map.flags &= ~GuiBase::FLAG_HELP_DOWN;
                    yw->sub_449DE8(Locale::Text::Help(Locale::HELP_MAPWND)); //MAKE ME
                }

                yw->SetShowingTooltip(Locale::TIP_ONLINEHELP);
                break;

            case 7:
                if ( winpt->flag & (TClickBoxInf::FLAG_BTN_DOWN | TClickBoxInf::FLAG_BTN_HOLD) )
                    robo_map.field_1E8 |= 0x40;

                if ( winpt->flag & TClickBoxInf::FLAG_BTN_UP )
                    sub_4C1970(yw, 1);

                break;

            case 8:
                if ( winpt->flag & (TClickBoxInf::FLAG_BTN_DOWN | TClickBoxInf::FLAG_BTN_HOLD) )
                    robo_map.field_1E8 |= 0x80;

                if ( winpt->flag & TClickBoxInf::FLAG_BTN_UP )
                    sub_4C1970(yw, 2);

                break;

            default:
                break;
            }

            switch ( winpt->selected_btnID )
            {
            case 3:
                yw->SetShowingTooltipWithHotkey(Locale::TIP_MAP_DETAIL, 10);
                break;

            case 4:
                yw->SetShowingTooltipWithHotkey(Locale::TIP_MAP_OWNERS, 11);
                break;

            case 5:
                yw->SetShowingTooltipWithHotkey(Locale::TIP_MAP_EINFO, 12);
                break;

            case 6:
                yw->SetShowingTooltipWithHotkey(Locale::TIP_MAP_LOCKVIEWER, 14);
                break;

            case 7:
                yw->SetShowingTooltipWithHotkey(Locale::TIP_MAP_ZOOMIN, 16);
                break;

            case 8:
                yw->SetShowingTooltipWithHotkey(Locale::TIP_MAP_ZOOMOUT, 17);
                break;

            case 9:
                yw->SetShowingTooltipWithHotkey(Locale::TIP_MAP_SIZE, 18);
                break;

            default:
                break;
            }
        }
    }
}

void ypaworld_func64__sub7__sub0__sub0__sub0(NC_STACK_ypaworld *yw, CmdStream *cur, int id)
{
    int v5 = id + info_log.field_254 + info_log.firstShownEntries;

    if ( v5 >= 64 )
        v5 -= 64;
    else if ( v5 < 0 )
        v5 += 64;

    FontUA::store_u8(cur, 123);

    FontUA::FormateClippedText(yw->_guiTiles[0], cur, info_log.msgs[v5].txt, info_log.entryWidth - 2 * yw->_fontBorderW, 32);

    FontUA::store_u8(cur, 125);
    FontUA::next_line(cur);
}

void ypaworld_func64__sub7__sub0__sub0(NC_STACK_ypaworld *yw)
{
    info_log.itemBlock.clear();
    
    info_log.ItemsPreLayout(yw, &info_log.itemBlock, 0, "{ }");

    for (int i = 0; i < info_log.shownEntries; i++ )
        ypaworld_func64__sub7__sub0__sub0__sub0(yw, &info_log.itemBlock, i);

    info_log.ItemsPostLayout(yw, &info_log.itemBlock, 0, "xyz");

    FontUA::set_end(&info_log.itemBlock);
}

void ypaworld_func64__sub7__sub0(NC_STACK_ypaworld *yw, TInputState *inpt)
{
    if ( info_log.flags & (GuiBase::FLAG_CLOSED | GuiBase::FLAG_ICONIFED) )
    {
        info_log.InputHandle(yw, inpt);
    }
    else
    {
        info_log.InputHandle(yw, inpt);
        info_log.Formate(yw);
        ypaworld_func64__sub7__sub0__sub0(yw);
    }
}


GuiBase * ypaworld_func64__sub7__sub6__sub1()
{
    return dword_5BAFAC;
}

void NC_STACK_ypaworld::NetSendExitMsg(uint8_t normExit)
{
    uamessage_exit exMsg;
    exMsg.msgID = UAMSG_EXIT;
    exMsg.owner = _GameShell->netPlayerOwner;
    exMsg.norm = normExit;

    NetBroadcastMessage(&exMsg, sizeof(exMsg), true);
    if ( (_isCoop || _coopCampaign) && _netDriver ) // COOP 24-11: out now, before the disconnect ("quit" for the others)
        _netDriver->FlushBroadcastBuffer();

    _GameShell->sentAQ = false;
}

void sub_451714(TileMap *, CmdStream *cur, const std::string &txt, int a2, uint8_t a4)
{
    if ( a2 > 0 )
    {
        FontUA::copy_position(cur);

        int v6 = a2;
        while (v6 > 0)
        {
            if ( v6 <= 255 )
                FontUA::op10(cur, v6);
            else
                FontUA::op10(cur, 255);

            FontUA::store_u8(cur, a4);

            v6 -= 255;
        }

        FontUA::add_txt(cur, a2, 4, txt);
    }
}


void sub_4DA8DC(NC_STACK_ypaworld *yw, CmdStream *cur, int a4, int a3, const std::string &a5)
{
    std::string v5 = a5;

    FontUA::set_yheight(cur, dword_5C8B84);

    FontUA::store_u8(cur, 123);
    FontUA::store_u8(cur, 32);
    FontUA::store_u8(cur, 32);

    FontUA::op17(cur, dword_5C8B80 + dword_5C8B88);
    FontUA::store_u8(cur, 32);

    FontUA::store_u8(cur, 32);
    FontUA::store_u8(cur, 32);
    FontUA::store_u8(cur, 125);

    FontUA::next_line(cur);

    FontUA::store_u8(cur, 123);
    FontUA::store_u8(cur, 32);
    FontUA::store_u8(cur, 32);

    int v11;

    if ( a4 )
        v11 = 4;
    else if ( a3 )
        v11 = 8;
    else
        v11 = 3;

    FontUA::select_tileset(cur, v11);
    FontUA::store_u8(cur, 98);

    if ( a4 )
        v5 = " ";

    if ( a3 )
    {
        FontUA::set_flag(cur, 0x10);
    }

    sub_451714(yw->_guiTiles[v11], cur, v5, dword_5C8B88 - 2 * yw->_fontBorderW, 32);

    FontUA::unset_flag(cur, 0x10);

    FontUA::store_u8(cur, 100);

    FontUA::select_tileset(cur, 0);

    FontUA::store_u8(cur, 32);
    FontUA::store_u8(cur, 32);
    FontUA::store_u8(cur, 125);

    FontUA::next_line(cur);

    FontUA::set_yheight(cur, dword_5C8B84);

    FontUA::store_u8(cur, 123);
    FontUA::store_u8(cur, 32);
    FontUA::store_u8(cur, 32);

    FontUA::op17(cur, dword_5C8B80 + dword_5C8B88);
    FontUA::store_u8(cur, 32);

    FontUA::store_u8(cur, 32);
    FontUA::store_u8(cur, 32);
    FontUA::store_u8(cur, 125);

    FontUA::next_line(cur);
}



void ypaworld_func64__sub7__sub6__sub3(NC_STACK_ypaworld *yw, int a2, int a4)
{
    exit_menu.itemBlock.clear();
    exit_menu.ItemsPreLayout(yw, &exit_menu.itemBlock, 0, "{ }");

    FontUA::set_txtColor(&exit_menu.itemBlock, yw->_iniColors[68].r, yw->_iniColors[68].g, yw->_iniColors[68].b);

    sub_4DA8DC(yw, &exit_menu.itemBlock, a4 & 0x100, a2 & 0x100, Locale::Text::Common(Locale::CMN_EXITMISN));
    sub_4DA8DC(yw, &exit_menu.itemBlock, a4 & 0x200, a2 & 0x200, Locale::Text::Common(Locale::CMN_SAVE));
    sub_4DA8DC(yw, &exit_menu.itemBlock, a4 & 0x400, a2 & 0x400, Locale::Text::Common(Locale::CMN_LOAD));
    sub_4DA8DC(yw, &exit_menu.itemBlock, a4 & 0x800, a2 & 0x800, Locale::Text::Common(Locale::CMN_RESTART));
    sub_4DA8DC(yw, &exit_menu.itemBlock, a4 & 0x1000, a2 & 0x1000, Locale::Text::Common(Locale::CMN_CONTINUE));

    exit_menu.ItemsPostLayout(yw, &exit_menu.itemBlock, 0, "xyz");

    FontUA::set_end(&exit_menu.itemBlock);
}


void NC_STACK_ypaworld::ypaworld_func64__sub7__sub6(TInputState *inpt)
{
    if ( exit_menu.IsClosed() )
    {
        if ( _levelInfo.State != TLevelInfo::STATE_PLAYING )
        {
            if ( _levelInfo.State == TLevelInfo::STATE_SAVE )
            {
                yw_arg159 v18;
                v18.unit = 0;
                v18.Priority = 10;
                v18.txt = Locale::Text::Feedback(Locale::FEEDBACK_GAMESAVED);
                v18.MsgID = 0;

                ypaworld_func159(&v18);
            }

            _levelInfo.State = TLevelInfo::STATE_PLAYING;
        }
    }
    else
    {
        if ( _levelInfo.State != TLevelInfo::STATE_PAUSED )
        {
            _levelInfo.State = TLevelInfo::STATE_PAUSED;

            if ( _GameShell )
            {
                _hasSGMSave = UserData::IsHasSGM(_GameShell->UserName, 0);

                if ( UserData::IsHasRestartForLevel(_GameShell->UserName, _levelInfo.LevelID) )
                    _hasRSTSave = true;
                else
                    _hasRSTSave = false;
            }
        }
    }

    if ( ypaworld_func64__sub7__sub6__sub1() == &exit_menu )
    {
        int v7 = sub_4C885C();

        if ( v7 == 1 )
        {
            switch ( dword_5C8B78 )
            {
            case 8:
                // COOP campaign, copilot, the station dead (mission lost): the host ends the level for everyone,
                // so all go back to the shared map (before, the copilot left the session alone)
                if ( CoopCopilotAskEnd() )
                    break;

                // COOP campaign (station machine): tell the copilot, both go back to
                // the lobby once it confirms (main loop); the session stays open
                if ( !CoopRequestEnd(TLevelInfo::STATE_ABORTED, 0) )
                {
                    _levelInfo.State = TLevelInfo::STATE_ABORTED;

                    if ( _isNetGame )
                        NetSendExitMsg(1);
                }

                break;

            case 9:
                _levelInfo.State = TLevelInfo::STATE_SAVE;
                break;

            case 10:
                _levelInfo.State = TLevelInfo::STATE_LOAD;
                break;

            case 11:
                CoopHostRestart();
                break;

            case 13:
                _helpURL = _helpSavedURL;
                _helpSavedURL.clear();
                break;

            default:
                break;
            }

            dword_5BAF9C = 0;
        }
        else if ( v7 == 2 )
        {
            dword_5BAF9C = 0;
        }
    }

    if ( exit_menu.IsClosed() )
    {
        exit_menu.InputHandle(this, inpt);
    }
    else
    {
        TClickBoxInf *winpt = &inpt->ClickInf;

        int a2 = 0;
        int a4 = 0;

        if ( !_hasSGMSave )
            a4 = 1024;

        if ( !_hasRSTSave )
            a4 |= 0x800;

        if ( _userUnit->_status == BACT_STATUS_DEAD )
            a4 |= 0x200;

        if ( _isNetGame )
            a4 |= 0xE00;

        // COOP campaign: the station player may restart the level (both start it again)
        if ( _coopCampaign && !_coopCopilot )
            a4 &= ~0x800;

        if ( inpt->ClickInf.selected_btn == &exit_menu )
        {
            if ( _GameShell )
            {
                if ( inpt->ClickInf.selected_btnID >= 8 )
                {
                    if ( winpt->flag & TClickBoxInf::FLAG_BTN_DOWN )
                        SFXEngine::SFXe.startSound(&_GameShell->samples1_info, 3);
                }
            }

            switch ( inpt->ClickInf.selected_btnID )
            {
            case 7:
                if ( winpt->flag & TClickBoxInf::FLAG_BTN_UP )
                    sub_449DE8(Locale::Text::Help(Locale::HELP_GAMEMENU));

                SetShowingTooltip(Locale::TIP_ONLINEHELP);
                break;

            case 8:
                if ( winpt->flag & (TClickBoxInf::FLAG_BTN_DOWN | TClickBoxInf::FLAG_BTN_HOLD) )
                    a2 |= 0x100;

                if ( winpt->flag & TClickBoxInf::FLAG_BTN_UP )
                {
                    dword_5C8B78 = 8;

                    if ( sub_4C885C() != 3 )
                        GuiWinClose( &exit_menu );

                    sb_0x4c87fc( Locale::Text::Advanced(Locale::ADV_RLYEXIT) , &exit_menu);
                }
                break;

            case 9:
                if ( !(a4 & 0x200) )
                {
                    if ( winpt->flag & (TClickBoxInf::FLAG_BTN_DOWN | TClickBoxInf::FLAG_BTN_HOLD) )
                        a2 |= 0x200;

                    if ( winpt->flag & TClickBoxInf::FLAG_BTN_UP )
                    {
                        dword_5C8B78 = 9;

                        if ( sub_4C885C() != 3 )
                            GuiWinClose( &exit_menu );

                        sb_0x4c87fc( Locale::Text::Advanced(Locale::ADV_RLYSAVE) , &exit_menu);
                    }
                }
                break;

            case 10:
                if ( !(a4 & 0x400) )
                {
                    if ( winpt->flag & (TClickBoxInf::FLAG_BTN_DOWN | TClickBoxInf::FLAG_BTN_HOLD) )
                        a2 |= 0x400;

                    if ( winpt->flag & TClickBoxInf::FLAG_BTN_UP )
                    {
                        dword_5C8B78 = 10;

                        if ( sub_4C885C() != 3 )
                            GuiWinClose( &exit_menu );

                        sb_0x4c87fc( Locale::Text::Advanced(Locale::ADV_RLYLOAD) , &exit_menu);
                    }
                }
                break;

            case 11:
                if ( !(a4 & 0x800) )
                {
                    if ( winpt->flag & (TClickBoxInf::FLAG_BTN_DOWN | TClickBoxInf::FLAG_BTN_HOLD) )
                        a2 |= 0x800;

                    if ( winpt->flag & TClickBoxInf::FLAG_BTN_UP )
                    {
                        dword_5C8B78 = 11;

                        if ( sub_4C885C() != 3 )
                            GuiWinClose( &exit_menu );

                        sb_0x4c87fc(Locale::Text::Advanced(Locale::ADV_RLYRESTART) , &exit_menu);
                    }
                }
                break;

            case 12:
                if ( winpt->flag & (TClickBoxInf::FLAG_BTN_DOWN | TClickBoxInf::FLAG_BTN_HOLD) )
                    a2 |= 0x1000;

                if ( winpt->flag & TClickBoxInf::FLAG_BTN_UP )
                    GuiWinClose( &exit_menu );

                break;

            default:
                break;
            }
        }
        exit_menu.InputHandle(this, inpt);
        exit_menu.Formate(this);

        ypaworld_func64__sub7__sub6__sub3(this, a2, a4);
    }
}




void sub_4C8534(NC_STACK_ypaworld *yw, CmdStream *cur, const std::string &a2)
{
    FontUA::store_u8(cur, 123);
    FontUA::store_u8(cur, 32);
    FontUA::store_u8(cur, 32);

    sub_451714(yw->_guiTiles[0], cur, a2, lstvw2.entryWidth - 2 * dword_5BAFA8, 32);

    FontUA::store_u8(cur, 32);
    FontUA::store_u8(cur, 32);
    FontUA::store_u8(cur, 125);

    FontUA::next_line(cur);
}

void ypaworld_func64__sub7__sub4__sub0__sub0(NC_STACK_ypaworld *yw, CmdStream *cur, int a3)
{
    FontUA::store_u8(cur, 123);
    FontUA::store_u8(cur, 32);
    FontUA::store_u8(cur, 32);

    int v8;

    if ( a3 & 0x100 )
    {
        FontUA::set_flag(cur, 0x10);
        v8 = 8;
    }
    else
    {
        v8 = 3;
    }

    FontUA::select_tileset(cur, v8);

    FontUA::store_u8(cur, 98);

    sub_451714(yw->_guiTiles[v8], cur, Locale::Text::Common(Locale::CMN_OK), dword_5BAFA0 - 2 * yw->_fontBorderW, 32);

    FontUA::unset_flag(cur, 0x10);

    FontUA::store_u8(cur, 100);

    FontUA::select_tileset(cur, 0);

    FontUA::op10(cur, dword_5BAFA4);

    FontUA::store_u8(cur, 32);

    if ( a3 & 0x200 )
    {
        FontUA::set_flag(cur, 0x10);
        v8 = 8;
    }
    else
    {
        v8 = 3;
    }

    FontUA::select_tileset(cur, v8);

    FontUA::store_u8(cur, 98);

    sub_451714(yw->_guiTiles[v8], cur, Locale::Text::Common(Locale::CMN_CANCEL), dword_5BAFA0 - 2 * yw->_fontBorderW, 32);

    FontUA::unset_flag(cur, 0x10);

    FontUA::store_u8(cur, 100);

    FontUA::select_tileset(cur, 0);

    FontUA::store_u8(cur, 32);
    FontUA::store_u8(cur, 32);

    FontUA::store_u8(cur, 125);

    FontUA::next_line(cur);
}

void NC_STACK_ypaworld::ypaworld_func64__sub7__sub4__sub0(int a2)
{
    lstvw2.itemBlock.clear();
    lstvw2.ItemsPreLayout(this, &lstvw2.itemBlock, 0, "{ }");

    FontUA::set_txtColor(&lstvw2.itemBlock, _iniColors[60].r, _iniColors[60].g, _iniColors[60].b);

    sub_4C8534(this, &lstvw2.itemBlock, dword_5BAF98);
    sub_4C8534(this, &lstvw2.itemBlock, " ");

    FontUA::set_txtColor(&lstvw2.itemBlock, _iniColors[68].r, _iniColors[68].g, _iniColors[68].b);

    ypaworld_func64__sub7__sub4__sub0__sub0(this, &lstvw2.itemBlock, a2);
    lstvw2.ItemsPostLayout(this, &lstvw2.itemBlock, 0, "xyz");

    FontUA::set_end(&lstvw2.itemBlock);
}

void NC_STACK_ypaworld::ypaworld_func64__sub7__sub4(TInputState *inpt)
{
    if ( lstvw2.IsClosed() )
    {
        lstvw2.InputHandle(this, inpt);
    }
    else
    {
        TClickBoxInf *winpt = &inpt->ClickInf;

        int a1_1 = 0;

        if ( _kbdLastKeyHit == Input::KC_RETURN )
        {
            GuiWinClose( &lstvw2 );

            dword_5BAF9C = 1;

            inpt->KbdLastHit = Input::KC_NONE;
            inpt->KbdLastDown = Input::KC_NONE;
            inpt->HotKeyID = -1;
        }
        else if ( _kbdLastKeyHit == Input::KC_ESCAPE )
        {
            GuiWinClose( &lstvw2 );

            dword_5BAF9C = 2;

            inpt->KbdLastHit = Input::KC_NONE;
            inpt->KbdLastDown = Input::KC_NONE;
            inpt->HotKeyID = -1;
        }
        else if ( inpt->ClickInf.selected_btn == &lstvw2 )
        {
            if ( _GameShell )
            {
                if ( inpt->ClickInf.selected_btnID >= 8 )
                {
                    if ( winpt->flag & TClickBoxInf::FLAG_BTN_DOWN )
                        SFXEngine::SFXe.startSound(&_GameShell->samples1_info, 3);
                }
            }

            if ( winpt->selected_btnID == 8 )
            {
                if ( winpt->flag & (TClickBoxInf::FLAG_BTN_DOWN | TClickBoxInf::FLAG_BTN_HOLD) )
                    a1_1 = 0x100;

                if ( winpt->flag & TClickBoxInf::FLAG_BTN_UP )
                {
                    GuiWinClose( &lstvw2 );
                    dword_5BAF9C = 1;
                }
            }
            else if ( winpt->selected_btnID == 9 )
            {
                if ( winpt->flag & (TClickBoxInf::FLAG_BTN_DOWN | TClickBoxInf::FLAG_BTN_HOLD) )
                    a1_1 = 0x200;

                if ( winpt->flag & TClickBoxInf::FLAG_BTN_UP )
                {
                    GuiWinClose( &lstvw2 );
                    dword_5BAF9C = 2;
                }
            }
        }

        lstvw2.InputHandle(this, inpt);
        lstvw2.Formate(this);
        ypaworld_func64__sub7__sub4__sub0(a1_1);
    }
}


void NC_STACK_ypaworld::ypaworld_func64__sub7(TInputState *inpt)
{
    TClickBoxInf *winpt = &inpt->ClickInf;

    if ( _userUnit->_bact_type != BACT_TYPES_MISSLE )
    {
        if ( winpt->flag & TClickBoxInf::FLAG_OK )
        {
            for(GuiBaseList::iterator it = _guiActive.begin(); it != _guiActive.end(); it++)
            {
                GuiBase *llst = *it;

                if ( llst->flags & GuiBase::FLAG_WITH_ICON )
                {
                    if ( llst->flags & GuiBase::FLAG_ICONIFED )
                        llst->iconString[2] = 1;
                }

                if ( llst->flags & GuiBase::FLAG_WITH_CLOSE )
                {
                    if ( !( llst->flags & (GuiBase::FLAG_ICONIFED | GuiBase::FLAG_CLOSED) ) )
                        llst->flags &= ~GuiBase::FLAG_CLOSE_DOWN;
                }
            }

            if ( inpt->ClickInf.selected_btn )
            {
                GuiBase *v9 = (GuiBase *)inpt->ClickInf.selected_btn->pobject;
                if ( v9 )
                {
                    if ( v9->flags & 1 )
                    {
                        if ( winpt->flag & (TClickBoxInf::FLAG_BTN_DOWN | TClickBoxInf::FLAG_BTN_HOLD) )
                            v9->iconString[2] = 2;

                        if ( winpt->flag & TClickBoxInf::FLAG_BTN_UP )
                        {
                            v9->flags &= 0xFFFFFFFE;

                            Input::Engine.RemClickBox(&v9->iconBox);
                            Input::Engine.AddClickBoxFront(v9);

                            v9->Attach(_guiActive);
                        }
                    }
                    else
                    {
                        if ( winpt->flag & TClickBoxInf::FLAG_LM_DOWN )
                        {
                            Input::Engine.RemClickBox(v9);
                            Input::Engine.AddClickBoxFront(v9);

                            v9->Attach(_guiActive);
                        }

                        if ( v9->flags & 0x10 )
                        {
                            if ( winpt->selected_btnID == 0)
                            {
                                if ( winpt->flag & (TClickBoxInf::FLAG_BTN_DOWN | TClickBoxInf::FLAG_BTN_HOLD) )
                                    v9->flags |= 0x40;

                                if ( winpt->flag & TClickBoxInf::FLAG_BTN_DOWN )
                                {
                                    if ( _GameShell )
                                        SFXEngine::SFXe.startSound(&_GameShell->samples1_info, 3);
                                }

                                if ( winpt->flag & TClickBoxInf::FLAG_BTN_UP )
                                {
                                    Input::Engine.RemClickBox(v9);

                                    if ( v9->flags & 4 )
                                    {
                                        Input::Engine.AddClickBoxFront(&v9->iconBox);

                                        v9->flags |= 1;
                                    }
                                    else
                                    {
                                        v9->flags |= 0x20;
                                    }

                                    v9->Attach(_guiActive);
                                }
                            }
                        }

                        if ( v9->flags & 8 )
                        {
                            if ( winpt->flag & TClickBoxInf::FLAG_BTN_DOWN )
                            {
                                if ( winpt->selected_btnID == 1 )
                                {
                                    _guiDragDefaultMouse = true;
                                    _guiDragElement = v9;
                                    _guiDragging = true;
                                    _guiDragPos.x = winpt->ldw_pos.BoxPos.x;
                                    _guiDragPos.y = winpt->ldw_pos.BoxPos.y;
                                }
                            }
                        }
                    }
                }
            }

            if ( _guiDragging )
            {
                if ( winpt->flag & TClickBoxInf::FLAG_LM_HOLD )
                {
                    int v13 = winpt->move.ScreenPos.x - _guiDragPos.x;
                    int v15 = winpt->move.ScreenPos.y - _guiDragPos.y;

                    if ( v13 >= 0 )
                    {
                        if ( _guiDragElement->w + v13 > _screenSize.x )
                            v13 = _screenSize.x - _guiDragElement->w;
                    }
                    else
                    {
                        v13 = 0;
                    }

                    if ( v15 >= _upScreenBorder )
                    {
                        if ( _guiDragElement->h + v15 > _screenSize.y - _downScreenBorder )
                            v15 = _screenSize.y - _downScreenBorder - _guiDragElement->h;
                    }
                    else
                    {
                        v15 = _upScreenBorder;
                    }

                    _guiDragElement->y = v15;
                    _guiDragElement->x = v13;

                    int16_t tmp = v13 - (_screenSize.x / 2);
                    _guiDragElement->cmdCommands[5] = (tmp >>  8) & 0xFF ; //HACKY UPDATE!
                    _guiDragElement->cmdCommands[6] = tmp & 0xFF ;

                    tmp = v15 - (_screenSize.y / 2); 
                    _guiDragElement->cmdCommands[9] = (tmp >>  8) & 0xFF ; //HACKY UPDATE!
                    _guiDragElement->cmdCommands[10] = tmp & 0xFF ;
                }
            }

            if ( _guiDragging )
            {
                if ( !(winpt->flag & TClickBoxInf::FLAG_LM_HOLD) )
                {
                    _guiDragDefaultMouse = false;
                    _guiDragging = false;
                }
            }

            if ( _isNetGame )
                ypaworld_func64__sub7__sub5(this, inpt);

            ypaworld_func64__sub7__sub4(inpt);
            ypaworld_func64__sub7__sub6(inpt);
            RoboMap_InputHandle(this, inpt);
            SquadManager_InputHandle(inpt);
            ypaworld_func64__sub7__sub0(this, inpt);
            ypaworld_func64__sub7__sub7(this, inpt);
        }
        ypaworld_func64__sub7__sub2(this, inpt);
    }
}










NC_STACK_ypabact * NC_STACK_ypaworld::GetLastMsgSender()
{
    if ( !info_log.field_255C )
        return NULL;

    for (NC_STACK_ypabact *comm : _cmdrsRemap)
    {
        NC_STACK_ypabact *found = NULL;
        
        if ( info_log.field_255C == comm->_gid )
        {
            found = comm;
        }
        else
        {
            for (NC_STACK_ypabact *bact : comm->_kidList)
            {
                if ( bact->_status != BACT_STATUS_DEAD && 
                     bact->_status != BACT_STATUS_CREATE && 
                     bact->_status != BACT_STATUS_BEAM && 
                     bact->_gid == info_log.field_255C )
                {
                    found = bact;
                    break;
                }
            }
        }

        if (found)
        {
            if ( (_timeStamp - info_log.field_2560) > 10000 )
                return NULL;
            
            return found;
        }
    }

    return NULL;
}

bool sub_4C3E34(NC_STACK_ypabact* const &a1, NC_STACK_ypabact* const &a2)
{
    return (a1->_commandID & 0xFFFFFF) < (a2->_commandID & 0xFFFFFF);
}


void NC_STACK_ypaworld::sub_4C40AC()
{
    // COOP: the station owner never answered (no energy, refused): the next click makes a new squad
    if ( _coopSquadsPending > 0 && (int32_t)(SDL_GetTicks() - _coopSquadsUntil) >= 0 )
    {
        _coopSquadsPending = 0;
        if ( bzda.field_1D0 == 4 && _activeCmdrID == 0 )
            bzda.field_1D0 = 2;
    }

    _cmdrsRemap.clear();
    _cmdrsRemap.reserve(128);
    if ( _userRobo )
    {
        for ( NC_STACK_ypabact * &bact : _userRobo->GetKidList())
        {
            if (bact->_status != BACT_STATUS_DEAD && bact->_status != BACT_STATUS_BEAM && bact->_bact_type != BACT_TYPES_GUN)
                _cmdrsRemap.push_back(bact);
        }
    }

    std::sort(_cmdrsRemap.begin(), _cmdrsRemap.end(), sub_4C3E34);

    if ( !_cmdrsRemap.empty() )
    {
        bool selected = false;
        if (_cmdrIdToSelect != -1)
        {
            for (size_t i = 0; i < _cmdrsRemap.size(); i++)
            {
                if (_cmdrIdToSelect == (int32_t)_cmdrsRemap[i]->_commandID)
                {
                    _activeCmdrRemapIndex = i;
                    _activeCmdrID = _cmdrIdToSelect;
                    selected = true;
                    break;
                }
            }     
        }
        
        if (!selected)
        {
            if ( _activeCmdrID == 0 )
            {
                _activeCmdrRemapIndex = -1; // nobody chosen: an index of another list may be left (see below)

                // COOP: not while the copilot waits for its new squad: the last one is somebody else's and
                // the next units went into it (copilot 05-11)
                static const bool testOld = SDL_getenv("UA_TESTCOPCREATE") && atoi(SDL_getenv("UA_TESTCOPCREATE")) == 2;
                if ( (bzda.field_1D0 & 6) && (_coopSquadsPending <= 0 || testOld) )
                {
                    _activeCmdrID = _cmdrsRemap.back()->_commandID;
                    _activeCmdrRemapIndex = _cmdrsRemap.size() - 1;
                }
            }
            else
            {
                _activeCmdrRemapIndex = -1;

                for (size_t i = 0; i < _cmdrsRemap.size(); i++)
                {
                    if (_activeCmdrID == _cmdrsRemap[i]->_commandID)
                    {
                        _activeCmdrRemapIndex = i;
                        break;
                    }
                }                
            }
        }
    }
    else
    {
        _activeCmdrRemapIndex = -1;
    }
    
    _cmdrIdToSelect = -1;

    // COOP: an index left from a level before, in a shorter list, crashed here when joining a level again
    // in the same run (copilot 06-11, 0xc0000005 reading 0xffffffffffffffff)
    if ( _activeCmdrRemapIndex < -1 || _activeCmdrRemapIndex >= (int)_cmdrsRemap.size() )
    {
        ypa_log_out("COOP: selected squad index %d out of the list (%d)\n", _activeCmdrRemapIndex, (int)_cmdrsRemap.size());
        _activeCmdrRemapIndex = -1;
    }

    if ( _activeCmdrRemapIndex == -1 )
    {
        _activeCmdrKidsCount = 0;
    }
    else
    {
        _activeCmdrKidsCount = 0;
        for ( NC_STACK_ypabact* &bact : _cmdrsRemap[ _activeCmdrRemapIndex ]->_kidList )
        {
            if (bact->_status != BACT_STATUS_DEAD && bact->_status != BACT_STATUS_BEAM && bact->_bact_type != BACT_TYPES_GUN)
                _activeCmdrKidsCount++;
        }
    }
    _lastMsgSender = GetLastMsgSender();
}

void ypaworld_func64__sub14(NC_STACK_ypaworld *yw)
{
    if ( robo_map.IsOpen() )
    {
        sub_4C157C(yw);
        sub_4C1814(yw, robo_map.field_1CC - robo_map.field_244, robo_map.field_1D2);
        sub_4C0C00(yw);
        sub_4C0FEC(yw);
        sub_4C1214(yw);
        MapRoboUpdateMapInt(yw);
    }
}

void ypaworld_func64__sub8(NC_STACK_ypaworld *yw)
{
    if ( robo_map.IsOpen() )
    {
        if ( !(robo_map.field_1E8 & 0x16) && robo_map.field_1ED == 1 )
        {
            if ( yw->_viewerBact )
            {
                robo_map.field_1D8 = yw->_viewerBact->_position.x;
                robo_map.field_1DC = yw->_viewerBact->_position.z;

                sub_4C1814(yw, robo_map.field_1CC - robo_map.field_244, robo_map.field_1D2);
            }
        }
        robo_map.field_1E8 &= 0xFFFFFF1F;
    }
}



int sub_4C3C88(const void *a1, const void *a2)
{
    uint8_t aa1 = *(const uint8_t *)a1;
    uint8_t aa2 = *(const uint8_t *)a2;

    const World::TVhclProto &v4 = dword_5BAA60->_vhclProtos[aa1];
    const World::TVhclProto &v5 = dword_5BAA60->_vhclProtos[aa2];

    int v7, v8;

    switch ( v4.model_id )
    {
    case BACT_TYPES_BACT:
        v7 = 1;
        break;

    case BACT_TYPES_TANK:
    case BACT_TYPES_CAR:
        v7 = 0;
        break;

    case BACT_TYPES_ROBO:
        v7 = 5;
        break;

    case BACT_TYPES_FLYER:
        v7 = 2;
        break;

    case BACT_TYPES_UFO:
        v7 = 3;
        break;

    case BACT_TYPES_GUN:
        v7 = 4;
        break;

    case BACT_TYPES_MISSLE:
    case BACT_TYPES_ZEPP:
        v7 = 10;
        break;

    default:
        v7 = 0;
        break;
    }

    switch ( v5.model_id )
    {
    case BACT_TYPES_BACT:
        v8 = 1;
        break;

    case BACT_TYPES_TANK:
    case BACT_TYPES_CAR:
        v8 = 0;
        break;

    case BACT_TYPES_ROBO:
        v8 = 5;
        break;

    case BACT_TYPES_FLYER:
        v8 = 2;
        break;

    case BACT_TYPES_UFO:
        v8 = 3;
        break;

    case BACT_TYPES_GUN:
        v8 = 4;
        break;

    case BACT_TYPES_MISSLE:
    case BACT_TYPES_ZEPP:
        v8 = 10;
        break;

    default:
        v8 = 0;
        break;
    }

    if ( v7 < v8 )
        return -1;
    else if ( v7 > v8)
        return 1;
    else if ( v7 == v8 )
    {
        if ( v4.energy > v5.energy )
            return 1;
        else if (v4.energy < v5.energy)
            return -1;
    }

    return 0;
}

void ypaworld_func64__sub16(NC_STACK_ypaworld *yw)
{
    int v6 = 0;

    if ( yw->_userRobo )
        v6 = 1 << yw->_userRobo->_owner;

    int v3 = 0;
    int i = 0;
    for (World::TVhclProto &proto : yw->_vhclProtos)
    {
        if ( v6 & proto.disable_enable_bitmask )
        {
            bzda.field_2DC[v3] = i;
            v3++;
        }
        i++;
    }

    bzda.field_8E0 = v3;

    dword_5BAA60 = yw;

    qsort(bzda.field_2DC, v3, 1, sub_4C3C88);

    if ( !v3 )
    {
        bzda.field_8EC = -1;
    }
    else
    {
        if ( v3 == 1 )
        {
            bzda.field_8EC = 0;
        }
        else if ( v3 <= bzda.field_8EC )
        {
            bzda.field_8EC = v3 - 1;
        }
    }
}

int sub_4C3D6C(const void *a1, const void *a2)
{

    uint8_t aa1 = *(const uint8_t *)a1;
    uint8_t aa2 = *(const uint8_t *)a2;

    World::TBuildingProto *v3 = &dword_5BAA60->_buildProtos[aa1];
    World::TBuildingProto *v4 = &dword_5BAA60->_buildProtos[aa2];

    int v6, v8;

    if ( v3->ModelID == 1 )
        v6 = 0;
    else if ( v3->ModelID == 2 )
        v6 = 2;
    else if ( v3->ModelID == 3 )
        v6 = 1;
    else
        v6 = 10;

    if ( v4->ModelID == 1 )
        v8 = 0;
    else if ( v4->ModelID == 2 )
        v8 = 2;
    else if ( v4->ModelID == 3 )
        v8 = 1;
    else
        v8 = 10;

    if ( v6 >= v8 )
    {
        if ( v6 <= v8 )
        {
            if ( v3->Energy >= v4->Energy )
                return v3->Energy > v4->Energy;
            else
                return -1;
        }
        else
        {
            return 1;
        }
    }
    else
    {
        return -1;
    }
    return 0;
}


void ypaworld_func64__sub17(NC_STACK_ypaworld *yw)
{
    int v6 = 0;

    if ( yw->_userRobo )
        v6 = 1 << yw->_userRobo->_owner;

    int v3 = 0;

    int i = 0;
    for (const World::TBuildingProto &proto : yw->_buildProtos)
    {
        if ( v6 & proto.EnableMask )
        {
            bzda.field_3DC[v3] = i;
            v3++;
        }
        i++;
    }

    bzda.field_8E4 = v3;

    dword_5BAA60 = yw;

    qsort(bzda.field_3DC, v3, 1, sub_4C3D6C);

    if ( !v3 )
    {
        bzda.field_8F4 = -1;
    }
    else
    {
        if ( v3 == 1 )
        {
            bzda.field_8F4 = 0;
        }
        else if ( v3 <= bzda.field_8F4 )
        {
            bzda.field_8F4 = v3 - 1;
        }
    }
}

void ypaworld_func64__sub15(NC_STACK_ypaworld *yw)
{
    NC_STACK_yparobo *robo = dynamic_cast<NC_STACK_yparobo *>(yw->_userRobo);

    int v4 = 0;
    int i = 0;

    for(World::TRoboGun &gun : robo->GetGuns())
    {
        if ( gun.gun_obj )
        {
            bzda.field_1DC[v4] = i;

            if ( gun.gun_obj == yw->_userUnit )
                bzda.field_8F0 = v4;

            v4++;
        }
        i++;
    }

    bzda.field_8DC = v4;

    if ( !v4 )
    {
        bzda.field_8F0 = -1;
    }
    else
    {
        if ( v4 == 1 )
        {
            bzda.field_8F0 = 0;
        }
        else if ( v4 <= bzda.field_8F0 )
        {
            bzda.field_8F0 = v4 - 1;
        }
    }
}

void NC_STACK_ypaworld::VoiceMessagePlayFile(const std::string &flname, NC_STACK_ypabact *unit, int priority)
{
    _voiceMessage.Reset();

    std::string oldRsrc = Common::Env.SetPrefix("rsrc", "data:");

    std::string filename = "sounds/speech/";
    std::string locName = Locale::Text::GetLocaleName();

    if ( !locName.empty() )
        filename += locName + "/";
    else
        filename += "language/";

    filename += flname;

    if ( !uaFileExist("rsrc:" + filename) )
    {
        filename = "sounds/speech/language/";
        filename += flname;
    }

    NC_STACK_wav *v23 = Nucleus::CInit<NC_STACK_wav>( {{NC_STACK_rsrc::RSRC_ATT_NAME, filename}} );

    Common::Env.SetPrefix("rsrc", oldRsrc);

    if ( v23 )
    {        
        _voiceMessage.Carrier.Sounds[0].Pitch = 0;
        _voiceMessage.Carrier.Sounds[0].Volume = priority + 500;

        if ( v23 )
            _voiceMessage.Carrier.Sounds[0].PSample = v23->GetSampleData();
        else
            _voiceMessage.Carrier.Sounds[0].PSample = NULL;

        _voiceMessage.Priority = priority;
        _voiceMessage.Sample = v23;
        _voiceMessage.Unit = unit;

        VoiceMessageCalcPositionToUnit();

        _voiceMessage.Carrier.Vector = _userUnit->_fly_dir * _userUnit->_fly_dir_length;
        SFXEngine::SFXe.startSound(&_voiceMessage.Carrier, 0);
    }
}
void NC_STACK_ypaworld::VoiceMessagePlayMsg(NC_STACK_ypabact *unit, int priority, int msgID)
{
    if ( _voiceMessage.Priority < 0 || _voiceMessage.Priority < priority )
    {

        struct TMsgVals
        {
            int v1 = 0;
            int type = 0;
            int v3 = 0;
            int v4 = 0;
            int num = 0;
            
            TMsgVals() {};
            
            TMsgVals(int p1, int t, int p2, int p3, int n)
            : v1(p1), type(t), v3(p2), v4(p3), num(n) {};
            
        } msgvals;

        switch ( msgID )
        {
        case 1:
            msgvals = TMsgVals(1, 0, 1, 2, 2);
            break;
        case 5:
            msgvals = TMsgVals(1, 0, 3, 2, 2);
            break;
        case 6:
            msgvals = TMsgVals(1, 0, 2, 3, 1);
            break;
        case 7:
            msgvals = TMsgVals(1, 0, 2, 2, 2);
            break;
        case 8:
            msgvals = TMsgVals(1, 0, 2, 6, 2);
            break;
        case 9:
            msgvals = TMsgVals(1, 0, 2, 5, 1);
            break;
        case 10:
            msgvals = TMsgVals(1, 0, 2, 1, 1);
            break;
        case 11:
            msgvals = TMsgVals(1, 0, 3, 3, 1);
            break;
        case 12:
            msgvals = TMsgVals(2, 1, 2, 6, 2);
            break;
        case 13:
            msgvals = TMsgVals(2, 1, 2, 1, 1);
            break;
        case 14:
            msgvals = TMsgVals(1, 0, 1, 1, 2);
            break;
        case 15:
            msgvals = TMsgVals(1, 0, 1, 3, 2);
            break;
        case 16:
            msgvals = TMsgVals(1, 0, 1, 4, 2);
            break;
        case 17:
            msgvals = TMsgVals(1, 0, 1, 5, 1);
            break;
        case 18:
            msgvals = TMsgVals(1, 0, 2, 4, 1);
            break;
        case 19:
            msgvals = TMsgVals(1, 0, 3, 1, 1);
            break;
        case 22:
            msgvals = TMsgVals(1, 0, 1, 6, 1);
            break;
        case 23:
            msgvals = TMsgVals(2, 1, 1, 1, 1);
            break;
        case 24:
            msgvals = TMsgVals(2, 1, 1, 2, 1);
            break;
        case 25:
            msgvals = TMsgVals(2, 1, 1, 3, 1);
            break;
        case 26:
            msgvals = TMsgVals(2, 1, 1, 4, 1);
            break;
        case 27:
            msgvals = TMsgVals(2, 1, 1, 5, 1);
            break;
        case 28:
            msgvals = TMsgVals(2, 1, 1, 6, 1);
            break;
        case 29:
            msgvals = TMsgVals(2, 1, 1, 7, 1);
            break;
        case 30:
            msgvals = TMsgVals(2, 1, 1, 8, 1);
            break;
        case 31:
            msgvals = TMsgVals(2, 2, 1, 8, 1);
            break;
        case 32:
            msgvals = TMsgVals(2, 3, 1, 8, 1);
            break;
        case 33:
            msgvals = TMsgVals(2, 1, 1, 9, 1);
            break;
        case 34:
            msgvals = TMsgVals(2, 2, 1, 9, 1);
            break;
        case 35:
            msgvals = TMsgVals(2, 3, 1, 9, 1);
            break;
        case 36:
            msgvals = TMsgVals(2, 1, 1, 10, 1);
            break;
        case 37:
            msgvals = TMsgVals(2, 2, 1, 10, 1);
            break;
        case 38:
            msgvals = TMsgVals(2, 3, 1, 10, 1);
            break;
        case 39:
            msgvals = TMsgVals(3, 0, 1, 7, 1);
            break;
        case 40:
            msgvals = TMsgVals(2, 1, 2, 3, 1);
            break;
        case 41:
            msgvals = TMsgVals(2, 1, 2, 4, 2);
            break;
        case 42:
            msgvals = TMsgVals(2, 1, 2, 5, 2);
            break;
        case 43:
            msgvals = TMsgVals(2, 1, 2, 7, 3);
            break;
        case 44:
            msgvals = TMsgVals(2, 1, 2, 8, 2);
            break;
        case 45:
            msgvals = TMsgVals(1, 0, 3, 4, 1);
            if ( !unit )
                return;
            break;
        case 46:
            msgvals = TMsgVals(2, 4, 1, 1, 1);
            break;
        case 47:
            msgvals = TMsgVals(3, 0, 0, 1, 1);
            priority++;
            break;
        case 48:
            msgvals = TMsgVals(3, 0, 0, 2, 2);
            priority += 2;
            break;
        case 49:
            msgvals = TMsgVals(3, 0, 0, 3, 3);
            priority += 3;
            break;
        case 50:
            msgvals = TMsgVals(3, 0, 0, 5, 1);
            priority++;
            break;
        case 51:
            msgvals = TMsgVals(3, 0, 0, 7, 1);
            priority += 3;
            break;
        case 52:
            msgvals = TMsgVals(3, 0, 0, 8, 1);
            priority += 4;
            break;
        case 53:
            msgvals = TMsgVals(3, 0, 0, 9, 1);
            priority += 5;
            break;
        case 54:
            msgvals = TMsgVals(3, 0, 1, 1, 1);
            priority++;
            break;
        case 55:
            msgvals = TMsgVals(3, 0, 1, 2, 1);
            priority += 2;
            break;
        case 56:
            msgvals = TMsgVals(3, 0, 1, 3, 1);
            priority += 3;
            break;
        case 59:
            msgvals = TMsgVals(3, 0, 1, 8, 1);
            priority++;
            break;
        case 60:
            msgvals = TMsgVals(3, 0, 0, 4, 1);
            priority += 4;
            break;
        case 61:
            msgvals = TMsgVals(3, 0, 1, 0, 1);
            priority += 6;
            break;
        case 63:
            msgvals = TMsgVals(3, 0, 3, 0, 1);
            priority += 13;
            break;
        case 64:
            msgvals = TMsgVals(3, 0, 0, 6, 1);
            priority += 2;
            break;
        case 65:
            msgvals = TMsgVals(3, 0, 1, 4, 1);
            priority += 4;
            break;
        case 66:
            msgvals = TMsgVals(3, 0, 1, 6, 1);
            priority += 5;
            break;
        case 67:
            msgvals = TMsgVals(2, 1, 1, 11, 1);
            break;
        case 68:
            msgvals = TMsgVals(2, 2, 1, 8, 1);
            break;
        case 69:
            msgvals = TMsgVals(2, 3, 1, 8, 1);
            break;
        case 70:
            msgvals = TMsgVals(2, 4, 1, 5, 1);
            break;
        case 71:
            msgvals = TMsgVals(2, 4, 1, 8, 1);
            break;
        case 72:
            msgvals = TMsgVals(2, 4, 1, 6, 1);
            break;
        case 73:
            msgvals = TMsgVals(2, 4, 1, 7, 1);
            break;
        case 74:
            msgvals = TMsgVals(2, 4, 1, 9, 1);
            break;
        case 75:
            msgvals = TMsgVals(2, 4, 1, 12, 1);
            break;
        case 76:
            msgvals = TMsgVals(2, 4, 1, 10, 1);
            break;
        case 77:
            msgvals = TMsgVals(2, 4, 1, 11, 1);
            break;
        case 78:
            msgvals = TMsgVals(2, 1, 1, 12, 1);
            break;
        case 79:
            msgvals = TMsgVals(2, 4, 1, 2, 1);
            break;
        case 80:
            msgvals = TMsgVals(2, 1, 1, 13, 1);
            break;
        case 81:
            msgvals = TMsgVals(2, 4, 1, 3, 1);
            break;
        case 82:
            msgvals = TMsgVals(2, 4, 1, 4, 1);
            break;
        case 83:
            msgvals = TMsgVals(2, 5, 1, 2, 1);
            break;
        case 84:
            msgvals = TMsgVals(2, 5, 1, 1, 1);
            break;
        case 85:
            msgvals = TMsgVals(2, 5, 1, 3, 1);
            break;
        case 86:
            msgvals = TMsgVals(2, 5, 1, 4, 1);
            break;
        case 87:
            msgvals = TMsgVals(2, 5, 1, 7, 1);
            break;
        case 88:
            msgvals = TMsgVals(2, 5, 1, 6, 1);
            break;
        case 89:
            msgvals = TMsgVals(2, 5, 1, 8, 1);
            break;
        case 90:
            msgvals = TMsgVals(2, 5, 1, 9, 1);
            break;
        case 91:
            msgvals = TMsgVals(2, 5, 1, 5, 1);
            break;
        case 92:
            msgvals = TMsgVals(2, 5, 1, 10, 1);
            break;
        case 93:
            msgvals = TMsgVals(4, 1, 1, 1, 1);
            break;
        case 94:
            msgvals = TMsgVals(3, 0, 1, 9, 1);
            priority += 2;
            break;
        case 95:
            msgvals = TMsgVals(3, 0, 2, 0, 1);
            priority += 3;
            break;
        case 96:
            msgvals = TMsgVals(3, 0, 2, 1, 1);
            priority += 4;
            break;
        case 97:
            msgvals = TMsgVals(3, 0, 2, 2, 1);
            priority += 5;
            break;
        case 98:
            msgvals = TMsgVals(3, 0, 2, 3, 1);
            priority += 6;
            break;
        case 99:
            msgvals = TMsgVals(3, 0, 2, 4, 1);
            priority += 7;
            break;
        case 100:
            msgvals = TMsgVals(3, 0, 2, 5, 1);
            priority += 8;
            break;
        case 101:
            msgvals = TMsgVals(3, 0, 2, 6, 1);
            priority += 9;
            break;
        case 102:
            msgvals = TMsgVals(3, 0, 2, 7, 1);
            priority += 10;
            break;
        case 103:
            msgvals = TMsgVals(3, 0, 2, 8, 1);
            priority += 11;
            break;
        case 104:
            msgvals = TMsgVals(3, 0, 2, 9, 1);
            priority += 12;
            break;
        
        default:
            break;
        }
        
        if ( msgvals.v1 )
        {
            if ( !unit )
                unit = _userRobo;

            if ( !unit || !_userUnit ) // no player's station (level being torn down)
                return;
            
            int vo_type = msgvals.type;

            if ( msgvals.v1 == 1 )
            {
                vo_type = _vhclProtos[unit->_vehicleID].vo_type;

                if ( !vo_type )
                    vo_type = 11;
            }

            int v16 = 1;
            
            if ( msgvals.num > 1 )
                v16 = rand() % msgvals.num + 1;

            VoiceMessagePlayFile(fmt::sprintf("%x%x%x%x%x.wav", msgvals.v1, vo_type, msgvals.v3, msgvals.v4, v16), unit, priority);
        }
    }
}

void sb_0x4d7c08__sub0__sub0(NC_STACK_ypaworld *yw)
{
    
    CmdStream buf;
    buf.reserve(1024);

    if ( yw->_isNetGame )
    {
        if ( yw->_netEvent.EventType )
        {
            uint32_t timeDelay;
            std::string str;
            
            if ( yw->_netEvent.EventType == 1 )
            {
                str = Locale::Text::Advanced(Locale::ADV_VICTORY);
                timeDelay = 40000;
            }
            else if ( yw->_netEvent.EventType > 1 && yw->_netEvent.EventType <= 4 )
            {
                str = fmt::sprintf( Locale::Text::Advanced(Locale::ADV_DEFEATED) , yw->_netEvent.PlayerName);

                timeDelay = 20000;
            }
            else
            {
                timeDelay = 0;
            }

            if ( !str.empty() && yw->_timeStamp - yw->_netEvent.TimeStamp < timeDelay )
            {
                if ( yw->_timeStamp / 300 & 1 )
                {
                    FontUA::select_tileset(&buf, 15);
                    FontUA::set_xpos(&buf, 0);
                    FontUA::set_ypos(&buf, yw->_screenSize.y / 3);

                    FontUA::set_txtColor(&buf, 255, 255, 255);

                    FontUA::FormateCenteredSkipableItem(yw->_guiTiles[15], &buf, str, yw->_screenSize.x);
                }
            }
            else
            {
                yw->_netEvent.EventType = 0;
            }
        }
    }

    if ( sb_0x4d7c08__sub0__sub0__sub0(yw) )
        return;

    int v10;

    if ( info_log.field_254 <= info_log.msg_count )
        v10 = info_log.msg_count - info_log.field_254;
    else
        v10 = info_log.msg_count + 64 - info_log.field_254;

    if ( v10 > 10 )
        v10 = 10;

    FontUA::select_tileset(&buf, 15);

    // COOP (Remastered; Classic as the original): the messages are drawn over the windows, and with the map (or
    // another window) at the top-left their first lines wrote over its title bar (03-11). They start under it
    int msgY = up_panel.h + yw->_fontH / 2;
    if ( yw_TopHdOn() )
    {
        const int blockH = (v10 + 1) * yw->_fontH;
        GuiBase *wins[] = { &robo_map, &squadron_manager, &info_log };
        for ( int pass = 0; pass < 2; pass++ ) // a window may move the block onto the title of another
            for ( GuiBase *w : wins )
            {
                if ( w->IsClosed() || w->x > yw->_screenSize.x / 2 || w->x + w->w < 16 )
                    continue;
                const int titleBottom = w->y + yw->_fontH;
                if ( w->y < msgY + blockH && titleBottom > msgY )
                    msgY = titleBottom + 2;
            }
    }
    FontUA::set_ypos(&buf, msgY);


    int v11 = (info_log.msg_count - v10) % 64;

    if ( v11 < 0 )
        v11 += 64;

    int v28 = 0;
    int v27 = 0;

    while ( 1 )
    {
        if ( v11 >= 64 )
            v11 = 0;

        inflog_msg *v14 = &info_log.msgs[v11];

        if ( v14->field_8 > 0 )
        {
            if ( !v27 )
            {
                v27 = 1;

                int v15;

                if ( v11 > info_log.msg_count )
                    v15 = info_log.msg_count + 64 - v11;
                else
                    v15 = info_log.msg_count - v11;

                v15 = (v15 + 1) / 2;

                if ( !v15 )
                    v15 = 1;

                v14->field_8 -= yw->_frameTime * v15;
            }

            if ( v14->field_4 )
                v28 = v14->field_4;
            else
                v28 += 200;

            int v18 = yw->_timeStamp - v28;

            int v19;

            if ( v18 < 200 )
            {
                v19 = 100 * v18 / 200;

                if ( v19 < 0 )
                    v19 = 0;
                else if ( v19 > 100 )
                    v19 = 100;
            }
            else
            {
                v19 = 100;
            }

            if ( v19 > 0 )
            {
                FontUA::set_xpos(&buf, 16);
                FontUA::set_txtColor(&buf, yw->_iniColors[64].r, yw->_iniColors[64].g, yw->_iniColors[64].b);
                // Output ingame messages. From analyzer and other.
                FontUA::TextRelWidthItem(yw->_guiTiles[15], &buf, v14->txt, v19, 4);

                FontUA::next_line(&buf);
            }
        }

        if ( v11 == info_log.msg_count )
            break;

        v11++;
    }

    FontUA::set_end(&buf);

    GFX::Engine.ProcessDrawSeq(buf);
}



void wis_color(NC_STACK_ypaworld *yw, float x1, float y1, float x2, float y2, SDL_Color *out1, SDL_Color *out2)
{
    float v7 = yw->_hud.field_86 * 2.0 + -1.5;

    float v18 = fabs(v7 - x1);
    float v17 = fabs(v7 - x2);

    if ( v18 > 0.5 )
        v18 = 0.5;

    if ( v17 > 0.5 )
        v17 = 0.5;

    float v8 = v18 * 2.0;
    int v9 = (yw->_hud.cl2_g - yw->_hud.cl1_g) * v8 + yw->_hud.cl1_g;
    int v10 = (yw->_hud.cl2_r - yw->_hud.cl1_r) * v8 + yw->_hud.cl1_r;
    int v11 = (yw->_hud.cl2_b - yw->_hud.cl1_b) * v8 + yw->_hud.cl1_b;

    *out1 = GFX::Engine.Color(v10, v9, v11);

    float v12 = 2.0 * v17;
    int v13 = (yw->_hud.cl2_g - yw->_hud.cl1_g) * v12 + yw->_hud.cl1_g;
    int v14 = (yw->_hud.cl2_r - yw->_hud.cl1_r) * v12 + yw->_hud.cl1_r;
    int v15 = (yw->_hud.cl2_b - yw->_hud.cl1_b) * v12 + yw->_hud.cl1_b;
    *out2 = GFX::Engine.Color(v13, v14, v15);
}




void yw_RenderVector2D(NC_STACK_ypaworld *yw, UAskeleton::Data *wire, float posX, float posY, float m00, float m01, float m10, float m11, float scaleX, float scaleY, SDL_Color coloooor, wis_color_func color_func, wis_color_func color_func2, bool aspectCorrection)
{
    float CW = 1.0, CH = 1.0;

    if (aspectCorrection)
        GFX::Engine.getAspectCorrection(CW, CH, false);

    if ( wire )
    {
        GFX::Engine.raster_func217(coloooor);

        for (size_t i = 0; i < wire->POO.size(); i++)
        {
            float tmpx = wire->POO[i].x * 0.001;
            float tmpz = -wire->POO[i].z * 0.001;

            wire->tformedVertex[i].x = (tmpx * m00 + tmpz * m01) * scaleX * CW + posX;
            wire->tformedVertex[i].y = (tmpx * m10 + tmpz * m11) * scaleY * CH + posY;
        }

        for (size_t i = 0; i < wire->polygons.size(); i++)
        {
            UAskeleton::Polygon *poly = &wire->polygons[i];

            if (poly->num_vertices >= 2)
            {
                Common::FLine v29;
                v29.x1 = wire->tformedVertex[ poly->v[0] ].x;
                v29.y1 = wire->tformedVertex[ poly->v[0] ].y;
                v29.x2 = wire->tformedVertex[ poly->v[1] ].x;
                v29.y2 = wire->tformedVertex[ poly->v[1] ].y;

                if ( color_func )
                {
                    SDL_Color v32 = coloooor;
                    SDL_Color v31 = coloooor;

                    color_func(yw,  v29.x1 - posX,   v29.y1 - posY,   v29.x2 - posX,   v29.y2 - posY, &v32, &v31);

                    GFX::Engine.raster_func217(v32);
                }
                else if ( color_func2 )
                {
                    SDL_Color v34 = coloooor;
                    SDL_Color v33 = coloooor;

                    color_func2(yw, v29.x1, v29.y1, v29.x2, v29.y2, &v34, &v33);


                    GFX::Engine.raster_func217(v34);
                }

                GFX::Engine.raster_func200(v29);
            }
        }
    }
}

void yw_RenderInfoVehicleWire(NC_STACK_ypaworld *yw, sklt_wis *wis, World::TVhclProto *vhcl, float a4, float a5, float a6, float life = 1.0f)
{
    SDL_Color color_25 = yw->GetColor(25);
    SDL_Color color_34 = yw->GetColor(34);

    UAskeleton::Data *wairufureimu = NULL;

    wis_color_func func = NULL;

    if ( wis->field_72 )
        func = wis_color;

    if ( vhcl->wireframe )
        wairufureimu = vhcl->wireframe->GetSkelet();

    if ( wairufureimu )
    {
        float v15 = wis->field_92 * 6.0 * 0.8;

        float a9 = 0.1;

        if ( a6 < 1.4 )
            a9 = a6 * 0.1;

        yw->_hud.cl1_r = color_34.r;
        yw->_hud.cl1_g = color_34.g;
        yw->_hud.cl1_b = color_34.b;
        yw->_hud.cl2_r = color_25.r;
        yw->_hud.cl2_b = color_25.b;
        yw->_hud.cl2_g = color_25.g;

        if ( GFX::Engine.Remaster() ) // COOP: clean wire in the side's colour (mock-up 9 v25)
        {
            SDL_Color acc = yw_HudAccent(yw);
            SDL_Color lc{ (uint8_t)(acc.r + (255 - acc.r) * 0.45), (uint8_t)(acc.g + (255 - acc.g) * 0.45), (uint8_t)(acc.b + (255 - acc.b) * 0.45), 235 };
            // COOP: little life left -> the outline blinks red with the heartbeat (field_86 runs faster the less
            // life there is, as the colour sweep of the original wire)
            if ( life < 0.3f && wis->field_86 < 0.5f )
                lc = SDL_Color{ 255, 55, 45, 245 };
            yw_RenderVector2DHud(yw, wairufureimu, a4, a5, 1.0, 0.0, 0.0, 1.0, a9, v15, HUDV_FLAT, lc);
        }
        else
            yw_RenderVector2D(yw, wairufureimu, a4, a5, 1.0, 0.0, 0.0, 1.0, a9, v15, color_34, NULL, func, true);
    }
}



void sub_4E4F80(NC_STACK_ypaworld *yw, sklt_wis *wis, CmdStream *cur, float x, float y, int value, int maxval, int valCH, int valBG, const std::string &txt1, const std::string &txt2, int flag = 0)
{
    int wnd_xpos = 0;
    int wnd_xpos2 = 0;
    int wnd_ypos = 0;
    int wnd_ypos2 = 0;

    int wnd_vis = 0;

    if ( robo_map.IsOpen() )
    {
        wnd_xpos = robo_map.x - (yw->_screenSize.x / 2);
        wnd_xpos2 = robo_map.w + wnd_xpos;
        wnd_ypos = robo_map.y - (yw->_screenSize.y / 2);
        wnd_ypos2 = robo_map.h + wnd_ypos;

        wnd_vis = 1;
    }

    int v51 = (yw->_screenSize.x / 2) * x;
    int v50 = (yw->_screenSize.y / 2) * y;

    int v49 = yw->_guiTiles[51]->map[valCH].w * wis->field_9E;


    FontUA::set_txtColor(cur, yw->_iniColors[65].r, yw->_iniColors[65].g, yw->_iniColors[65].b);

    v51 -= (wis->field_9A + wis->field_96 + v49) / 2;

    if ( !txt1.empty() )
    {
        int v19 = (wis->field_96 / 2) + v51;
        int v20 = v50;

        if ( !wnd_vis || v19 <= wnd_xpos || v19 >= wnd_xpos2 || v20 <= wnd_ypos || v20 >= wnd_ypos2 )
        {
            FontUA::select_tileset(cur, 15);

            FontUA::set_center_xpos(cur, v51);
            FontUA::set_center_ypos(cur, v50 - (yw->_fontH / 2));

            FontUA::TextRelWidthItem(yw->_guiTiles[15], cur, txt1, 100, 4);
        }
    }

    v51 += wis->field_96;

    if ( GFX::Engine.Remaster() )
    {
        // COOP (Remastered, mock-up 9 v25): EGY / AMR in 10 segments that fill little by little,
        // RLD as a thin continuous bar; DMG (flag 1|2) has no bar, as in the original
        if ( (flag & 3) != 3 && maxval > 0 )
        {
            float cx = v51 + yw->_screenSize.x / 2.0f, cy = v50 + yw->_screenSize.y / 2.0f;
            int midx = v51 + v49 / 2;
            if ( !wnd_vis || midx <= wnd_xpos || midx >= wnd_xpos2 || v50 <= wnd_ypos || v50 >= wnd_ypos2 )
            {
                float u = GFX::Engine.HudUnitPx();
                float frac = (float)value / maxval;
                frac = frac < 0 ? 0 : (frac > 1 ? 1 : frac);
                SDL_Color acc = yw_HudAccent(yw);
                SDL_Color col;
                const bool life = valCH == 2;
                if ( life ) // energy: green what is left and red what is lost, as the life squares over the units (04-11)
                    col = SDL_Color{40, 220, 90, 255};
                else
                    col = acc;

                float u2 = 2 * u;
                cx += u2;
                float w = v49 - 2 * u2;
                if ( valBG == 3 ) // reload: thin bar, brighter when ready
                {
                    float h = 3 * u;
                    float t[8] = {cx - u, cy - h / 2 - u, cx + w + u, cy - h / 2 - u, cx + w + u, cy + h / 2 + u, cx - u, cy + h / 2 + u};
                    GFX::Engine.HudPolyFillPx(t, 4, 0, 0, 0, 220);
                    float tr[8] = {cx, cy - h / 2, cx + w, cy - h / 2, cx + w, cy + h / 2, cx, cy + h / 2};
                    GFX::Engine.HudPolyFillPx(tr, 4, 6, 14, 24, 230);
                    if ( frac >= 1.0f )
                        col = SDL_Color{ (uint8_t)(acc.r + (255 - acc.r) * 0.3), (uint8_t)(acc.g + (255 - acc.g) * 0.3), (uint8_t)(acc.b + (255 - acc.b) * 0.3), 255 };
                    if ( frac > 0 )
                    {
                        float f[8] = {cx, cy - h / 2, cx + w * frac, cy - h / 2, cx + w * frac, cy + h / 2, cx, cy + h / 2};
                        GFX::Engine.HudPolyFillPx(f, 4, col.r, col.g, col.b, 255);
                    }
                }
                else
                {
                    int n = 10;
                    float gap = 2.25f * u, h = 7 * u;
                    float sw = (w - gap * (n - 1)) / n;
                    for (int i = 0; i < n; i++)
                    {
                        float a = cx + i * (sw + gap);
                        float f = frac * n - i;
                        f = f < 0 ? 0 : (f > 1 ? 1 : f);
                        float o[8] = {a - u * 0.6f, cy - h / 2 - u * 0.6f, a + sw + u * 0.6f, cy - h / 2 - u * 0.6f, a + sw + u * 0.6f, cy + h / 2 + u * 0.6f, a - u * 0.6f, cy + h / 2 + u * 0.6f};
                        GFX::Engine.HudPolyFillPx(o, 4, 0, 0, 0, 255);
                        float tr[8] = {a, cy - h / 2, a + sw, cy - h / 2, a + sw, cy + h / 2, a, cy + h / 2};
                        if ( life )
                            GFX::Engine.HudPolyFillPx(tr, 4, 225, 45, 40, 255);
                        else
                            GFX::Engine.HudPolyFillPx(tr, 4, 6, 14, 24, 200);
                        if ( f > 0 )
                        {
                            float fl[8] = {a, cy - h / 2, a + sw * f, cy - h / 2, a + sw * f, cy + h / 2, a, cy + h / 2};
                            GFX::Engine.HudPolyFillPx(fl, 4, col.r, col.g, col.b, 255);
                            float hi[8] = {a, cy - h / 2, a + sw * f, cy - h / 2, a + sw * f, cy - h / 2 + u, a, cy - h / 2 + u};
                            GFX::Engine.HudPolyFillPx(hi, 4, (col.r + 255) / 2, (col.g + 255) / 2, (col.b + 255) / 2, 255);
                        }
                    }
                }
            }
        }
    }
    else
    {
    FontUA::select_tileset(cur, 51);

    FontUA::set_center_xpos(cur, v51);
    FontUA::set_center_ypos(cur, v50 - (yw->_guiTiles[51]->h / 2));

    int v29 = v51 + (yw->_guiTiles[51]->map[1].w / 2);
    int v30 = v50 + (yw->_guiTiles[51]->h >> 1);

    for (int i = 1; i <= wis->field_9E; i++)
    {
        int v35 = i * (maxval / wis->field_9E) - (maxval / wis->field_9E) / 2;

        if ( !wnd_vis || v29 <= wnd_xpos || v29 >= wnd_xpos2 || v30 <= wnd_ypos || v30 >= wnd_ypos2 )
        {
            if ( v35 > value )
            {
                if ( (flag & 2) == 0 )
                    FontUA::store_u8(cur, valBG);
                else
                    FontUA::add_xpos(cur, yw->_guiTiles[51]->map[1].w);
            }
            else
            {
                if ( (flag & 1) == 0 )
                    FontUA::store_u8(cur, valCH);
                else
                    FontUA::add_xpos(cur, yw->_guiTiles[51]->map[1].w);
            }
        }

        v29 += yw->_guiTiles[51]->map[1].w;
    }
    }

    v51 += wis->field_9A + v49;

    if ( !txt2.empty() )
    {
        int v37 = v51 - (wis->field_9A / 2);
        int v38 = v50;

        if ( !wnd_vis || v37 <= wnd_xpos || v37 >= wnd_xpos2 || v38 <= wnd_ypos || v38 >= wnd_ypos2 )
        {
            FontUA::select_tileset(cur, 15);

            FontUA::set_center_xpos(cur, v51);
            FontUA::set_center_ypos(cur, v50 - (yw->_fontH / 2));

            FontUA::TextRelWidthItem(yw->_guiTiles[15], cur, txt2, 100, 8);
        }
    }
}

void yw_RenderInfoLifebar(NC_STACK_ypaworld *yw, sklt_wis *wis, CmdStream *cur, NC_STACK_ypabact *bact, World::TVhclProto *vhcl, float xpos, float ypos)
{
    int a6a;
    int v10;

    if ( bact )
    {
        a6a = bact->_energy;
        v10 = bact->_energy_max;
    }
    else
    {
        v10 = vhcl->energy;
        a6a = vhcl->energy;
    }

    sub_4E4F80(yw, wis, cur, xpos, ypos, a6a, v10, 2, 6, Locale::Text::HUD(Locale::HUDSTR_EGY), fmt::sprintf("%d", (a6a + 99) / 100));
}


void yw_RenderInfoShieldbar(NC_STACK_ypaworld *yw, sklt_wis *wis, CmdStream *cur, NC_STACK_ypabact *bact, World::TVhclProto *vhcl, float xpos, float ypos)
{
    int v10;

    if ( bact )
        v10 = bact->_shield;
    else
        v10 = vhcl->shield;

    sub_4E4F80(yw, wis, cur, xpos, ypos, v10, 100, 1, 5, Locale::Text::HUD(Locale::HUDSTR_AMR), fmt::sprintf("%d%%", v10), 2);
}



void yw_RenderInfoVehicleName(NC_STACK_ypaworld *yw, sklt_wis *wis, CmdStream *cur, const std::string &name, float xpos, float ypos)
{
    int v29 = (yw->_screenSize.x / 2) * xpos;
    int v33 = (yw->_screenSize.y / 2) * ypos;

    int v31 = yw->_screenSize.x * wis->field_8A;

    SDL_Color v21 = yw->GetColor(25);
    SDL_Color a11 = yw->GetColor(34);

    wis_color_func a13;

    if ( wis->field_72 )
        a13 = wis_color;
    else
        a13 = NULL;

    int wnd_xpos = 0;
    int wnd_xpos2 = 0;
    int wnd_ypos = 0;
    int wnd_ypos2 = 0;

    int wnd_vis = 0;

    if ( robo_map.IsOpen() )
    {
        wnd_xpos = robo_map.x - (yw->_screenSize.x / 2);
        wnd_xpos2 = robo_map.w + wnd_xpos;
        wnd_ypos = robo_map.y - (yw->_screenSize.y / 2);
        wnd_ypos2 = robo_map.h + wnd_ypos;

        wnd_vis = 1;
    }

    int v30 = v29 - (v31 / 2);
    int v34 = v33 - (yw->_fontH / 2);

    if ( !wnd_vis || v29 <= wnd_xpos || v29 >= wnd_xpos2 || v33 <= wnd_ypos || v33 >= wnd_ypos2 )
    {
        FontUA::select_tileset(cur, 15);

        FontUA::set_center_xpos(cur, v30);
        FontUA::set_center_ypos(cur, v34);

        FontUA::set_txtColor(cur,  yw->_iniColors[65].r,  yw->_iniColors[65].g,  yw->_iniColors[65].b);

        sub_451714(yw->_guiTiles[15], cur, name, v31, 32);
    }

    if ( wis->sklts_intern[2] )
    {
        yw->_hud.cl1_r = a11.r;
        yw->_hud.cl1_g = a11.g;
        yw->_hud.cl1_b = a11.b;
        yw->_hud.cl2_r = v21.r;
        yw->_hud.cl2_b = v21.b;
        yw->_hud.cl2_g = v21.g;

        float a4 = (1.0 / (float)yw->_screenSize.y) * 2.0 + ypos;

        float a10 = wis->field_92 * 1.2;

        if ( GFX::Engine.Remaster() ) // COOP: [ name ] instead of the frame (mock-up 9 v25)
        {
            if ( !wnd_vis || v29 <= wnd_xpos || v29 >= wnd_xpos2 || v33 <= wnd_ypos || v33 >= wnd_ypos2 )
            {
                SDL_Color acc = yw_HudAccent(yw);
                float u = GFX::Engine.HudUnitPx();
                float cx = v29 + yw->_screenSize.x / 2.0f, cy = v33 + yw->_screenSize.y / 2.0f;
                float CWn, CHn;
                GFX::Engine.getAspectCorrection(CWn, CHn, false);
                float hw = v31 * CWn / 2.0f, hh = yw->_fontH * 0.65f, k = 5 * u;
                float br[2][6] = { {cx - hw + k, cy - hh, cx - hw, cy - hh, cx - hw, cy + hh}, {cx + hw - k, cy - hh, cx + hw, cy - hh, cx + hw, cy + hh} };
                for (int pass = 0; pass < 2; pass++)
                    for (int b = 0; b < 2; b++)
                    {
                        GFX::Engine.HudLinePx(br[b][0], br[b][1], br[b][2], br[b][3], pass, acc.r, acc.g, acc.b, 255, 2.0, 150);
                        GFX::Engine.HudLinePx(br[b][2], br[b][3], br[b][4], br[b][5], pass, acc.r, acc.g, acc.b, 255, 2.0, 150);
                        GFX::Engine.HudLinePx(br[b][4], br[b][5], br[b][4] + (b ? -k : k), br[b][5], pass, acc.r, acc.g, acc.b, 255, 2.0, 150);
                    }
            }
        }
        else
            yw_RenderVector2D(yw, wis->sklts_intern[2], xpos, a4, 1.0, 0.0, 0.0, 1.0, wis->field_8A, a10, a11, NULL, a13, true);
    }
}


void yw_RenderInfoWeaponWire(NC_STACK_ypaworld *yw, sklt_wis *wis, World::TWeapProto *wpn, float xpos, float ypos, const std::string &dmgTxt)
{
    UAskeleton::Data *wairufureimu = NULL;

    wis_color_func func;

    if ( wis->field_72 )
        func = wis_color;
    else
        func = NULL;

    if ( wpn )
    {
        if ( wpn->wireframe )
            wairufureimu = wpn->wireframe->GetSkelet();

        if ( wairufureimu )
        {
            SDL_Color v9 = yw->GetColor(20);
            SDL_Color v10 = yw->GetColor(29);

            yw->_hud.cl1_r = v10.r;
            yw->_hud.cl1_g = v10.g;
            yw->_hud.cl1_b = v10.b;
            yw->_hud.cl2_r = v9.r;
            yw->_hud.cl2_b = v9.b;
            yw->_hud.cl2_g = v9.g;

            if ( GFX::Engine.Remaster() )
            {
            SDL_Color acc = yw_HudAccent(yw);
            SDL_Color lc{ (uint8_t)(acc.r + (255 - acc.r) * 0.45), (uint8_t)(acc.g + (255 - acc.g) * 0.45), (uint8_t)(acc.b + (255 - acc.b) * 0.45), 235 };
                // COOP (24-11): the projectile goes where the original puts it, on the DMG row; one that falls on
                // the label, the number or the RLD bar (Hetzel, flak bars, Rhino) is made just small enough for the
                // gap between them and centred in it. The ones that fit stay exactly as in the original
                float mnx = 1e9, mxx = -1e9, mny = 1e9, mxy = -1e9;
                for (const auto &p : wairufureimu->POO)
                {
                    float x = p.x * 0.001f, y = -p.z * 0.001f;
                    mnx = std::min(mnx, x); mxx = std::max(mxx, x);
                    mny = std::min(mny, y); mxy = std::max(mxy, y);
                }
                float CW, CH;
                GFX::Engine.getAspectCorrection(CW, CH, false);
                const float hw = yw->_screenSize.x / 2.0f, hh = yw->_screenSize.y / 2.0f;
                const float kx = 0.0415f * CW * hw, ky = 0.05f * CH * hh; // model unit -> pixels
                float ox = xpos * hw, oy = ypos * hh, s = 1.0f;          // origin in pixels (from the centre)
                if ( mnx <= mxx && !SDL_getenv("UA_TESTHUDOLD") ) // tests: as before, to compare
                {
                    // the DMG row as sub_4E4F80 lays it out: label | bar space | number (right aligned)
                    const int v49 = yw->_guiTiles[51]->map[7].w * wis->field_9E;
                    const float left = ox - (wis->field_9A + wis->field_96 + v49) / 2;
                    const float right = left + wis->field_96 + v49 + wis->field_9A;
                    const float u = GFX::Engine.HudUnitPx();
                    auto textW = [yw](const std::string &t) { return std::max(GFX::Engine.MenuTextWidth(t), (float)yw->_guiTiles[15]->GetWidth(t)); }; // HD or old font: the wider
                    const float gl = left + textW(Locale::Text::HUD(Locale::HUDSTR_DMG)) + 6 * u;
                    const float gr = right - textW(dmgTxt) - 6 * u;
                    const float rowPx = wis->field_92 * hh;
                    const float top = oy - 4.0f * rowPx;                 // nothing above the row
                    const float bot = oy + 2.0f * rowPx - 2.5f * u - 2 * u; // the top of the RLD bar
                    float x0 = ox + mnx * kx, x1 = ox + mxx * kx, y0 = oy + mny * ky, y1 = oy + mxy * ky;
                    if ( SDL_getenv("UA_TESTHUDALL") && yw->_timeStamp % 1500 < 40 )
                        ypa_log_out("HUDWIRE %s: screen %dx%d left %.0f right %.0f labelW %.0f(%d) numW %.0f(%d) gl %.0f gr %.0f x0 %.0f x1 %.0f y0 %.0f y1 %.0f oy %.0f row %.1f\n", dmgTxt.c_str(), yw->_screenSize.x, yw->_screenSize.y, left, right, textW(Locale::Text::HUD(Locale::HUDSTR_DMG)), yw->_guiTiles[15]->GetWidth(Locale::Text::HUD(Locale::HUDSTR_DMG)), textW(dmgTxt), yw->_guiTiles[15]->GetWidth(dmgTxt), gl, gr, x0, x1, y0, y1, oy, rowPx);
                    if ( x0 < gl || x1 > gr || y0 < top || y1 > bot )
                    {
                        if ( gr > gl && x1 - x0 > gr - gl )
                            s = std::min(s, (gr - gl) / (x1 - x0));
                        if ( y1 - y0 > bot - top )
                            s = std::min(s, (bot - top) / (y1 - y0));
                        x0 = ox + mnx * kx * s; x1 = ox + mxx * kx * s;
                        y0 = oy + mny * ky * s; y1 = oy + mxy * ky * s;
                        if ( x0 < gl || x1 > gr ) // into the gap, centred
                            ox += (gl + gr) / 2 - (x0 + x1) / 2;
                        if ( y1 > bot )
                            oy -= y1 - bot;
                        else if ( y0 < top )
                            oy += top - y0;
                    }
                }
                yw_RenderVector2DHud(yw, wairufureimu, ox / hw, oy / hh, 1.0, 0.0, 0.0, 1.0, 0.0415 * s, 0.05 * s, HUDV_FLAT, lc);
            }
            else
                yw_RenderVector2D(yw, wairufureimu, xpos, ypos, 1.0, 0.0, 0.0, 1.0, 0.0415, 0.05, v10, NULL, func, true);
        }
    }
}

void yw_RenderInfoReloadbar(NC_STACK_ypaworld *yw, sklt_wis *wis, CmdStream *cur, NC_STACK_ypabact *bact, World::TWeapProto *wpn, float xpos, float ypos)
{
    if ( wpn )
    {
        int v12;

        if ( bact )
        {

            int v10 = wpn->shot_time_user;

            if ( wpn->salve_shots )
            {
                if ( bact->_salve_counter >= wpn->salve_shots )
                    v10 = wpn->salve_delay;
            }

            v12 = 100 * (bact->_clock - bact->_weapon_time) / v10;

            if ( v12 >= 100 )
                v12 = 100;
        }
        else
            v12 = 100;

        std::string txt2;

        if ( v12 == 100 )
            txt2 = Locale::Text::HUD(Locale::HUDSTR_OK);
        else
            txt2 = fmt::sprintf("%d%%", v12);

        sub_4E4F80(yw, wis, cur, xpos, ypos, v12, 100, 1, 3, Locale::Text::HUD(Locale::HUDSTR_RLD), txt2);
    }
}

void yw_RenderInfoWeaponInf(NC_STACK_ypaworld *yw, sklt_wis *wis, CmdStream *cur, NC_STACK_ypabact *bact, World::TVhclProto *vhcl, World::TWeapProto *weap, float xpos, float ypos)
{
    if ( weap )
    {
        std::string txt2;

        if ( vhcl->num_weapons <= 1 )
            txt2 = fmt::sprintf("%d", weap->energy / 100);
        else
            txt2 = fmt::sprintf("%d x%d", weap->energy / 100, vhcl->num_weapons);

        sub_4E4F80(yw, wis, cur, xpos, ypos, weap->energy, 100, 7, 7, Locale::Text::HUD(Locale::HUDSTR_DMG), txt2, 1 | 2);
    }
}


void yw_RenderHUDInfo(NC_STACK_ypaworld *yw, sklt_wis *wis, CmdStream *cur, float xpos, float ypos, NC_STACK_ypabact *bact, int vhclid, int flag)
{
//  yw->GetColor(25);
//  yw->GetColor(34);
    int v23 = 1;
    int v11 = 1;
    int v22 = 1;
    int v25 = 1;

    if ( flag & 1 )
        v23 = ((yw->_timeStamp / 200) & 1) != 0;

    if ( flag & 2 )
        v11 = ((yw->_timeStamp / 200) & 1) != 0;

    if ( flag & 4 )
        v22 = ((yw->_timeStamp / 200) & 1) != 0;

    if ( flag & 8 )
        v25 = ((yw->_timeStamp / 200) & 1) != 0;

    float a6a;

    if ( flag & 0x10 )
    {
        a6a = (yw->_timeStamp - wis->field_76 - 200) / 180.0;

        if ( a6a <= 0.0 )
            return;
    }
    else
    {
        a6a = 1.0;
    }

    if ( vhclid == -1 )
        vhclid = bact->_vehicleID;

    World::TVhclProto *vhcl = &yw->_vhclProtos[vhclid];


    World::TWeapProto *weap;

    if ( vhcl->weapon == -1 )
        weap = NULL;
    else
        weap = &yw->_weaponProtos.at(vhcl->weapon);

    if ( v25 )
        yw_RenderInfoVehicleWire(yw, wis, vhcl, xpos, ypos, a6a, (bact && bact->_energy_max > 0) ? (float)bact->_energy / bact->_energy_max : 1.0f);

    if ( v11 )
        yw_RenderInfoLifebar(yw, wis, cur, bact, vhcl, xpos,   wis->field_92 * 7.0 + ypos  );

    if ( v22 )
        yw_RenderInfoShieldbar(yw, wis, cur, bact, vhcl, xpos,   wis->field_92 * 9.0 + ypos  );

    if ( v25 )
    {
        if ( vhcl->model_id != BACT_TYPES_GUN )
        {
            float v15 = wis->field_92 * 12.0 + ypos;

            yw_RenderInfoVehicleName(yw, wis, cur, yw->GetVehicleName(*vhcl), xpos, v15);
        }
    }

    if ( weap )
    {
        if ( v23 )
        {
            yw_RenderInfoWeaponWire(yw, wis, weap, xpos,   ypos - wis->field_92 * 9.0,
                                    vhcl->num_weapons <= 1 ? fmt::sprintf("%d", weap->energy / 100) : fmt::sprintf("%d x%d", weap->energy / 100, vhcl->num_weapons));

            yw_RenderInfoReloadbar(yw, wis, cur, bact, weap, xpos,  ypos - wis->field_92 * 7.0);

            yw_RenderInfoWeaponInf(yw, wis, cur, bact, vhcl, weap, xpos,  ypos - wis->field_92 * 9.0);
        }
    }
}

void sb_0x4d7c08__sub0__sub0__sub0__sub0(NC_STACK_ypaworld *yw, sklt_wis *wis, CmdStream *cur, float a4, float a5, int bldId, int a7)
{
    //yw->GetColor(25);
    //yw->GetColor(34);

    if ( !(a7 & 0x10) || (yw->_timeStamp - wis->field_76 - 200) / 180.0 > 0.0 )
    {
        if ( yw->_timeStamp / 200 & 1 )
        {
            std::string bldName;
            if ( yw->NetRules() )
                bldName = yw->GetBuildingName(bldId, true);
            else
                bldName = yw->GetBuildingName(bldId, false);

            yw_RenderInfoVehicleName(yw, wis, cur, bldName, a4, a5);
        }
    }
}

int sb_0x4d7c08__sub0__sub0__sub0(NC_STACK_ypaworld *yw)
{
    //Tech update draw
    GFX::Engine.raster_func210( Common::FRect(-1.0, -1.0, 1.0, 1.0) );

    sklt_wis *wis = &yw->_hud;

    CmdStream buf;
    buf.reserve(1024);

    if ( yw->_upgradeId == -1 || yw->_timeStamp - yw->_upgradeTimeStamp >= 10000 || (!yw->_upgradeVehicleId && !yw->_upgradeWeaponId && !yw->_upgradeBuildId) )
        return 0;

    int a8 = 0;
    int v6 = yw->_upgradeVehicleId;
    int v14 = yw->_upgradeBuildId;

    if ( !v6 && yw->_upgradeWeaponId)
    {
        bool notOk = true;
        int i = 0;
        for (const World::TVhclProto &proto : yw->_vhclProtos)
        {
            if ( proto.weapon == yw->_upgradeWeaponId)
            {
                v6 = i;
                notOk = false;
                break;
            }
            i++;
        }
        
        if (notOk)
            return 0;
    }

    wis->field_86 = 1.0;

    int v10 = yw->_techUpgrades[ yw->_upgradeId ].Type;

    if ( v10 == World::UPGRADE_WEAPON )
        a8 |= 1;
    else if ( v10 == World::UPGRADE_ARMOR )
        a8 |= 4;
    else if ( v10 == World::UPGRADE_VEHICLE )
        a8 |= 8;

    if ( v6 )
        yw_RenderHUDInfo(yw, wis, &buf, 0.0, -0.5, 0, v6, a8);
    else if ( v14 )
        sb_0x4d7c08__sub0__sub0__sub0__sub0(yw, wis, &buf, 0.0, -0.5, v14, a8);

    FontUA::set_end(&buf);

    GFX::Engine.ProcessDrawSeq(buf);

    return 1;
}




void wis_color2(NC_STACK_ypaworld *yw, float x1, float y1, float x2, float y2, SDL_Color *out1, SDL_Color *out2)
{
    float v7 = yw->_hud.field_86 * 6.28;

    float v24 = cos(v7);
    float v22 = sin(v7);

    float v23 = sqrt(POW2(x1) + POW2(y1));
    if ( v23 > 0.0 )
    {
        x1 /= v23;
        y1 /= v23;
    }

    float v21 = sqrt(POW2(x2) + POW2(y2));
    if ( v21 > 0.0 )
    {
        x2 /= v21;
        y2 /= v21;
    }

    float v12 = (v24 * x1 + v22 * y1 + 1.0) * 0.5;
    int v13 = (yw->_hud.cl2_r - yw->_hud.cl1_r) * v12 + yw->_hud.cl1_r;
    int v16 = (yw->_hud.cl2_b - yw->_hud.cl1_b) * v12 + yw->_hud.cl1_b;
    int v15 = (yw->_hud.cl2_g - yw->_hud.cl1_g) * v12 + yw->_hud.cl1_g;
    *out1 = GFX::Engine.Color(v13, v15, v16);

    float v17 = (v24 * x2 + v22 * y2 + 1.0) * 0.5;
    int v18 = (yw->_hud.cl2_g - yw->_hud.cl1_g) * v17 + yw->_hud.cl1_g;
    int v20 = (yw->_hud.cl2_r - yw->_hud.cl1_r) * v17 + yw->_hud.cl1_r;
    int v19 = (yw->_hud.cl2_b - yw->_hud.cl1_b) * v17 + yw->_hud.cl1_b;
    *out2 = GFX::Engine.Color(v20, v18, v19);
}




void yw_RenderHUDCompass(NC_STACK_ypaworld *yw, sklt_wis *wis)
{
    if ( !yw->_userUnit->_parent ) // COOP: nothing to point at (it crashed with a unit without parent)
        return;

    const bool remaster = GFX::Engine.Remaster(); // COOP: radar F1 (mock-up 10), same marks smooth
    float v90 = (yw->_timeStamp - wis->field_76) / 180.0;

    wis_color_func func = NULL;

    if ( wis->field_72 )
        func = wis_color2;

    float xx = yw->_viewerRotation.m02;
    float yy = yw->_viewerRotation.m22;

    float v70 = sqrt( POW2(xx) + POW2(yy) );

    if ( v70 > 0.0 )
    {
        xx /= v70;
        yy /= v70;
    }

    SDL_Color v9 = yw->GetColor(21);
    SDL_Color v73 = yw->GetColor(30);

    float tx = yw->_userUnit->_parent->_position.x - yw->_userUnit->_position.x;
    float ty = yw->_userUnit->_parent->_position.z - yw->_userUnit->_position.z;

    float v13 = tx * yy + ty * xx;
    float v15 = tx * -xx + ty * yy;

    float v17 = sqrt( POW2(v13) + POW2(v15) );

    if ( v17 > 30.0 )
    {
        float v20 = v13 * (1.0 / v17);
        float v23 = v15 * (1.0 / v17);

        yw->_hud.cl1_r = v9.r;
        yw->_hud.cl1_g = v9.g;
        yw->_hud.cl1_b = v9.b;
        yw->_hud.cl2_r = v73.r;
        yw->_hud.cl2_b = v73.b;
        yw->_hud.cl2_g = v73.g;

        if ( remaster )
            yw_RenderVector2DHud(yw, wis->sklts_intern[3], 0.7, 0.3, v23, -v20, v20, v23, 0.25, 0.3, HUDV_FLAT, SDL_Color{0, 167, 210, 255});
        else
            yw_RenderVector2D(yw, wis->sklts_intern[3], 0.7, 0.3, v23, -v20, v20, v23, 0.25, 0.3, v9, func, 0, true);
    }

    if ( yw->_userUnit->IsParentMyRobo() )
    {
        int v27 = 0;

        if ( yw->_userUnit->_primTtype == BACT_TGT_TYPE_CELL )
        {
            v27 = 1;
            ty = yw->_userUnit->_primTpos.z - yw->_userUnit->_position.z;
            tx = yw->_userUnit->_primTpos.x - yw->_userUnit->_position.x;
        }
        else if ( yw->_userUnit->_primTtype == BACT_TGT_TYPE_UNIT )
        {
            v27 = 1;
            tx = yw->_userUnit->_primT.pbact->_position.x - yw->_userUnit->_position.x;
            ty = yw->_userUnit->_primT.pbact->_position.z - yw->_userUnit->_position.z;
        }

        if ( v27 )
        {
            SDL_Color v31 = yw->GetColor(22);
            SDL_Color v74 = yw->GetColor(31);

            float v88 = tx * yy + ty * xx;
            float a8 = tx * -xx + ty * yy;

            float v36 = sqrt( POW2(v88) + POW2(a8) );

            if ( v36 > 30.0 )
            {
                float v40 = v88 * (1.0 / v36);
                float v42 = a8 * (1.0 / v36);

                yw->_hud.cl1_r = v31.r;
                yw->_hud.cl1_g = v31.g;
                yw->_hud.cl1_b = v31.b;
                yw->_hud.cl2_r = v74.r;
                yw->_hud.cl2_b = v74.b;
                yw->_hud.cl2_g = v74.g;

                if ( remaster )
                    yw_RenderVector2DHud(yw, wis->sklts_intern[3], 0.7, 0.3, v42, -v40, v40, v42, 0.25, 0.3, HUDV_FLAT, SDL_Color{255, 171, 0, 255});
                else
                    yw_RenderVector2D(yw, wis->sklts_intern[3], 0.7, 0.3, v42, -v40, v40, v42, 0.25, 0.3, v31, func, 0, true);
            }
        }
    }

    if ( yw->_guiVisor.field_18 )
    {
        SDL_Color a11 = yw->GetColor(23);
        SDL_Color v50 = yw->GetColor(32);

        float v45 = yw->_guiVisor.field_18->_position.x - yw->_userUnit->_position.x;
        float v46 = yw->_guiVisor.field_18->_position.z - yw->_userUnit->_position.z;

        float v81 = v45 * yy + v46 * xx;
        float v79 = v45 * -xx + v46 * yy;


        float v52 = sqrt( POW2(v81) + POW2(v79) );

        if ( v52 > 30.0 )
        {
            float v55 = v81 * (1.0 / v52);
            float v58 = v79 * (1.0 / v52);

            yw->_hud.cl1_r = a11.r;
            yw->_hud.cl1_g = a11.g;
            yw->_hud.cl1_b = a11.b;
            yw->_hud.cl2_r = v50.r;
            yw->_hud.cl2_b = v50.b;
            yw->_hud.cl2_g = v50.g;

            if ( remaster )
                yw_RenderVector2DHud(yw, wis->sklts_intern[3], 0.7, 0.3, v58, -v55, v55, v58, 0.25, 0.3, HUDV_FLAT, SDL_Color{255, 40, 30, 255});
            else
                yw_RenderVector2D(yw, wis->sklts_intern[3], 0.7, 0.3, v58, -v55, v55, v58, 0.25, 0.3, a11, func, 0, true);
        }
    }

    SDL_Color v60 = yw->GetColor(24);
    SDL_Color v75 = yw->GetColor(33);

    float v72 = 0.25;
    float v71 = 0.3;

    if ( v90 < 1.4 )
    {
        v71 = v90 * 0.3;
        v72 = v90 * 0.25;
    }

    yw->_hud.cl1_r = v60.r;
    yw->_hud.cl1_g = v60.g;
    yw->_hud.cl1_b = v60.b;
    yw->_hud.cl2_r = v75.r;
    yw->_hud.cl2_b = v75.b;
    yw->_hud.cl2_g = v75.g;

    if ( remaster )
    {
        SDL_Color acc = yw_HudAccent(yw);
        SDL_Color lc{ (uint8_t)(acc.r + (255 - acc.r) * 0.45), (uint8_t)(acc.g + (255 - acc.g) * 0.45), (uint8_t)(acc.b + (255 - acc.b) * 0.45), 210 };
        yw_RenderVector2DHud(yw, wis->sklts_intern[1], 0.7, 0.3, yy, -xx, xx, yy, v72, v71, HUDV_FLAT, lc);
    }
    else
        yw_RenderVector2D(yw, wis->sklts_intern[1], 0.7, 0.3, yy, -xx, xx, yy, v72, v71, v60, func, 0, true);

    int v64;

    switch ( yw->_userUnit->_pSector->owner )
    {
    case 0:
        v64 = 0;
        break;

    case 1:
        v64 = 1;
        break;

    case 2:
        v64 = 2;
        break;

    case 3:
        v64 = 3;
        break;

    case 4:
        v64 = 4;
        break;

    case 5:
        v64 = 5;
        break;

    case 6:
        v64 = 6;
        break;

    case 7:
        v64 = 7;
        break;

    default:
        v64 = 0;
        break;
    }

    SDL_Color v65 = yw->GetColor(v64);

    yw->_hud.cl1_r = v65.r;
    yw->_hud.cl1_g = v65.g;
    yw->_hud.cl1_b = v65.b;
    yw->_hud.cl2_r = v65.r;
    yw->_hud.cl2_b = v65.b;
    yw->_hud.cl2_g = v65.g;

    if ( remaster )
    {
        SDL_Color c = v65;
        if ( v64 == 1 )
            c = SDL_Color{40, 140, 255, 255};
        else if ( v64 == 6 )
            c = SDL_Color{240, 60, 50, 255};
        else if ( v64 == 0 )
            c = SDL_Color{150, 160, 170, 255};
        c.a = 255;
        yw_RenderVector2DHud(yw, wis->sklts_intern[2], 0.7, 0.3, yy, -xx, xx, yy, 0.07, 0.08, HUDV_FLAT, c);
    }
    else
        yw_RenderVector2D(yw, wis->sklts_intern[2], 0.7, 0.3, yy, -xx, xx, yy, 0.07, 0.08, v65, func, 0, true);
}


void yw_RenderHUDVectorGFX(NC_STACK_ypaworld *yw, CmdStream *cur)
{
    GFX::Engine.raster_func210( Common::FRect(-1.0, -1.0, 1.0, 1.0) );

    Common::Rect v7;

    if ( !robo_map.IsClosed() )
    {
        v7.left = robo_map.x - (yw->_screenSize.x / 2);
        v7.top = robo_map.y - (yw->_screenSize.y / 2);
        v7.right = robo_map.w + v7.left;
        v7.bottom = robo_map.h + v7.top;
    }

    GFX::Engine.raster_func221(v7);

    sklt_wis *wis = &yw->_hud;

    if ( !SDL_getenv("UA_TESTHUDALL") ) // tests: only the panels
        yw_RenderHUDCompass(yw, wis);

    GFX::Engine.raster_func221(Common::Rect());

    if ( !SDL_getenv("UA_TESTHUDALL") )
        yw_RenderHUDTarget(yw, wis);

    GFX::Engine.raster_func221(v7);

    if ( !SDL_getenv("UA_TESTHUDALL") )
        yw_RenderHUDInfo(yw, wis, cur, -0.7, 0.3, yw->_userUnit, -1, 0x10);

    // Tests: UA_TESTHUDALL=1 -> from 12 s, the info panel of every vehicle with a weapon, 5 per page, a page
    // every 1.5 s, env:snaps/hudall_<page>.ppm of each, and it exits after the last (projectile over DMG/RLD)
    if ( SDL_getenv("UA_TESTHUDALL") )
    {
        static int t0 = -1, shotPage = -1;
        if ( t0 < 0 ) t0 = yw->_timeStamp;
        std::vector<int> ids;
        for (size_t i = 1; i < yw->_vhclProtos.size(); i++)
            if ( yw->_vhclProtos[i].weapon != -1 && yw->_vhclProtos[i].weapon < (int)yw->_weaponProtos.size() && !yw->GetVehicleName(yw->_vhclProtos[i]).empty() )
                ids.push_back(i);
        int page = (yw->_timeStamp - t0 - 12000) / 1500;
        int pages = ((int)ids.size() + 4) / 5;
        if ( page >= 0 && page < pages )
        {
            for (int k = 0; k < 5 && page * 5 + k < (int)ids.size(); k++)
                yw_RenderHUDInfo(yw, wis, cur, -0.8 + k * 0.4, 0.1, NULL, ids[page * 5 + k], 0);
            if ( (yw->_timeStamp - t0 - 12000) % 1500 > 1000 && shotPage != page )
            {
                shotPage = page;
                std::string list;
                for (int k = 0; k < 5 && page * 5 + k < (int)ids.size(); k++)
                    list += fmt::sprintf(" %d %s,", ids[page * 5 + k], yw->GetVehicleName(yw->_vhclProtos[ids[page * 5 + k]]).c_str());
                ypa_log_out("TESTHUDALL page %d:%s\n", page, list.c_str());
                GFX::Engine.SaveScreenshot( fmt::sprintf("env:snaps/hudall_%02d", page) );
            }
        }
        else if ( page >= pages )
            exit(0);
    }

    if ( robo_map.IsOpen() )
        GFX::Engine.raster_func221(Common::Rect());
}

void yw_RenderNameOverUnit(NC_STACK_ypaworld *yw, CmdStream *cur, NC_STACK_ypabact *bact, const std::string &name);

void sb_0x4d7c08__sub0__sub4__sub0__sub0(NC_STACK_ypaworld *yw, CmdStream *cur, NC_STACK_ypabact *bact)
{
    if ( yw->_GameShell && yw->_isNetGame )
        yw_RenderNameOverUnit(yw, cur, bact, yw->_GameShell->netPlayers[bact->_owner].Name);
}

void yw_RenderNameOverUnit(NC_STACK_ypaworld *yw, CmdStream *cur, NC_STACK_ypabact *bact, const std::string &name)
{
    {
        {
            if ( !name.empty() )
            {
                float v5 = bact->_position.x - yw->_viewerPosition.x;
                float v6 = bact->_position.y - yw->_viewerPosition.y;
                float v10 = bact->_position.z - yw->_viewerPosition.z;

                mat3x3 corrected = yw->_viewerRotation;
                GFX::Engine.matrixAspectCorrection(corrected, false);

                float v32 = corrected.m00 * v5 + corrected.m01 * v6 + corrected.m02 * v10;
                float v31 = corrected.m10 * v5 + corrected.m11 * v6 + corrected.m12 * v10;
                float v26 = corrected.m20 * v5 + corrected.m21 * v6 + corrected.m22 * v10;

                if ( v26 > 30.0 && v32 < v26 )
                {
                    if ( v32 > -v26 && v31 < v26 && v31 > -v26 )
                    {
                        int v30 = yw->_guiTiles[15]->h;

                        int v27_4 = ((yw->_screenSize.x / 2) * (v32 / v26 + 1.0));
                        int v15 = (yw->_screenSize.y / 2) * (v31 / v26 + 1.0);

                        int v28 = 96;

                        if ( v27_4 + 96 >= yw->_screenSize.x )
                            v28 = yw->_screenSize.x - v27_4 - 1;

                        if ( v28 > 0 && v27_4 >= 0 )
                        {
                            if ( v28 + v27_4 <  yw->_screenSize.x && v15 >= 0 )
                            {
                                if ( v30 + v15 < yw->_screenSize.y )
                                {
                                    FontUA::select_tileset(cur, 15);
                                    FontUA::set_center_xpos(cur, v27_4 - (yw->_screenSize.x / 2) );
                                    FontUA::set_center_ypos(cur, v15 - (yw->_screenSize.y / 2) );

                                    FontUA::set_txtColor(cur, yw->_iniColors[ bact->_owner ].r, yw->_iniColors[ bact->_owner ].g, yw->_iniColors[ bact->_owner ].b);

                                    FontUA::FormateClippedText(yw->_guiTiles[15], cur, name, v28, 32);
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}

void yw_RenderUnitLifeBar(NC_STACK_ypaworld *yw, CmdStream *cur, NC_STACK_ypabact *bact)
{
    // Render fraction triangles above units

    float v6 = bact->_position.x - yw->_viewerPosition.x;
    float v5 = bact->_position.y - yw->_viewerPosition.y;
    float v9 = bact->_position.z - yw->_viewerPosition.z;

    mat3x3 corrected = yw->_viewerRotation;
    GFX::Engine.matrixAspectCorrection(corrected, false);

    float v44 = corrected.m00 * v6 + corrected.m01 * v5 + corrected.m02 * v9;
    float v46 = corrected.m10 * v6 + corrected.m11 * v5 + corrected.m12 * v9;
    float v37 = corrected.m20 * v6 + corrected.m21 * v5 + corrected.m22 * v9;

    if ( v37 > 30.0 && v44 < v37 )
    {
        if ( v44 > -v37 && v46 < v37 && v46 > -v37 )
        {
            int v11 = 0;
            int v33 = 0;
            int v34 = 0;
            int v36 = 0;
            int v30 = 0;

            if ( robo_map.IsOpen() )
            {
                v30 = 1;
                v11 = robo_map.x;
                v33 = v11 + robo_map.w;
                v36 = robo_map.y;
                v34 = v36 + robo_map.h;
            }

            float v45 = v44 * (1.0 / v37);
            float v47 = v46 * (1.0 / v37);

            int v13;

            if ( yw->_screenSize.x >= 512 )
                v13 = 8;
            else
                v13 = 4;

            int v43 = v13 * yw->_guiTiles[50]->map[0].w;

            int v42 = (yw->_screenSize.x / 2) * (v45 + 1.0);
            int v41 = (yw->_screenSize.y / 2) * (v47 + 1.0);

            if ( !v30 || v42 <= v11 || v42 >= v33 || v41 <= v36 || v41 >= v34 )
            {
                v42 -= v43 / 2;
                v41 -= (yw->_guiTiles[50]->h / 2) + (yw->_screenSize.y / 16);

                if ( v42 >= 0 )
                {
                    if ( v42 + v43 < yw->_screenSize.x && v41 >= 0 )
                    {
                        if ( yw->_guiTiles[50]->h + v41 < yw->_screenSize.y && GFX::Engine.Remaster() )
                        {
                            // COOP (Remastered, mock-up 12): 8 squares, green the life left and red what is lost
                            // (as the original, tile 2 / 6; 03-11: the colour by % confused him)
                            float u = GFX::Engine.HudUnitPx();
                            float sw = 6 * u, gap = 2 * u, tw = 8 * sw + 7 * gap;
                            float x0 = v42 + v43 / 2.0f - tw / 2.0f, y0 = v41 + yw->_guiTiles[50]->h / 2.0f - sw / 2.0f;
                            float frac = bact->_energy_max > 0 ? (float)bact->_energy / bact->_energy_max : 0.0f;
                            if ( frac < 0 ) frac = 0;
                            if ( frac > 1 ) frac = 1;
                            const SDL_Color c = {40, 220, 90, 255}, lost = {225, 45, 40, 255};

                            float m = 1 * u; // black outline (03-11: 3 was too thick)
                            float bg[8] = {x0 - m, y0 - m, x0 + tw + m, y0 - m, x0 + tw + m, y0 + sw + m, x0 - m, y0 + sw + m};
                            GFX::Engine.HudPolyFillPx(bg, 4, 0, 0, 0, 170);
                            for (int i = 0; i < 8; i++)
                            {
                                float a = x0 + i * (sw + gap);
                                float f = frac * 8 - i;
                                f = f < 0 ? 0 : (f > 1 ? 1 : f);
                                float edge[8] = {a, y0, a + sw, y0, a + sw, y0 + sw, a, y0 + sw};
                                GFX::Engine.HudPolyFillPx(edge, 4, 70, 78, 90, 255);
                                float in[8] = {a + u * 0.5f, y0 + u * 0.5f, a + sw - u * 0.5f, y0 + u * 0.5f, a + sw - u * 0.5f, y0 + sw - u * 0.5f, a + u * 0.5f, y0 + sw - u * 0.5f};
                                GFX::Engine.HudPolyFillPx(in, 4, lost.r, lost.g, lost.b, 255);
                                if ( f > 0 )
                                {
                                    float fill[8] = {a, y0, a + sw * f, y0, a + sw * f, y0 + sw, a, y0 + sw};
                                    GFX::Engine.HudPolyFillPx(fill, 4, c.r, c.g, c.b, 255);
                                    float hi[8] = {a, y0, a + sw * f, y0, a + sw * f, y0 + u, a, y0 + u};
                                    GFX::Engine.HudPolyFillPx(hi, 4, (c.r + 255) / 2, (c.g + 255) / 2, (c.b + 255) / 2, 255);
                                }
                            }
                        }
                        else if ( yw->_guiTiles[50]->h + v41 < yw->_screenSize.y )
                        {
                            FontUA::select_tileset(cur, 50);

                            FontUA::set_center_xpos(cur, v42 - (yw->_screenSize.x / 2) );
                            FontUA::set_center_ypos(cur, v41 - (yw->_screenSize.y / 2) );

                            int v38 = bact->_energy_max / v13;

                            int v27 = v38 / 2; //v38 - (v38 / 2);

                            for (int i = 1; i <= v13; i++)
                            {
                                if ( v27 > bact->_energy )
                                    FontUA::store_u8(cur, 6);
                                else
                                    FontUA::store_u8(cur, 2);

                                v27 += v38;
                            }
                        }
                    }
                }
            }
        }
    }
}


// COOP (Remastered): where the cursor over each unit was drawn this frame (interface px, under the triangle):
// the other player's name goes there instead of a second arrow (04-11)
struct TCursorDrawn { NC_STACK_ypabact *bact; float x, y; };
static std::vector<TCursorDrawn> s_cursorsDrawn;

// COOP: over the unit the other player is in, at any distance and without the
// enemy indicator option: a big arrow in our side's colour and the player's name
void yw_RenderCoopPlayerMarks(NC_STACK_ypaworld *yw, CmdStream *cur)
{
    UAskeleton::Data *arrow = yw->_hud.sklts_intern[13];
    if ( !arrow )
        return;

    yw_coopForOtherPlayerUnits(yw, [&](NC_STACK_ypabact *bact)
    {
        // COOP4: with more than 2, the player's colour (already light) and a darker edge; several players in one
        // unit (the station): the arrow of the first one and every name, one under the other
        const bool perPlayer = yw->CoopPlayerColors();
        const std::vector<TCoopMapWho> who = yw_coopMapWho(yw, bact, false);
        const SDL_Color pc = who[0].color;
        // our side's colour, lighter so it shows on dark ground
        const SDL_Color light = perPlayer ? pc : GFX::Engine.Color((pc.r + 255 * 2) / 3, (pc.g + 255 * 2) / 3, (pc.b + 255) / 2);

        auto names = [&](int cx, int py)
        {
            TileMap *font = yw->_guiTiles[15];
            const int boxW = 240;
            const int px = cx - boxW / 2;
            for (const TCoopMapWho &pl : who)
            {
                if ( pl.name.empty() )
                    continue;
                if ( px >= 0 && px + boxW < yw->_screenSize.x && py >= 0 && py + font->h < yw->_screenSize.y )
                {
                    const SDL_Color clr = perPlayer ? pl.color : light;
                    FontUA::select_tileset(cur, 15);
                    FontUA::set_center_xpos(cur, px - (yw->_screenSize.x / 2));
                    FontUA::set_center_ypos(cur, py - (yw->_screenSize.y / 2));
                    FontUA::set_txtColor(cur, clr.r, clr.g, clr.b);
                    FontUA::FormateCenteredSkipableItem(font, cur, pl.name, boxW);
                }
                py += font->h;
            }
        };

        // COOP (Remastered): its normal cursor is on screen (near): only the name under it, no second arrow
        for (const TCursorDrawn &cd : s_cursorsDrawn)
        {
            if ( cd.bact != bact )
                continue;
            names((int)cd.x, (int)cd.y);
            return;
        }

        // a point above the unit (y grows downwards), so the arrow is not inside it
        vec3d top = bact->_position;
        top.y -= std::max(bact->_radius, 40.0f) * 1.6;

        vec3d d = top - yw->_viewerPosition;

        mat3x3 corrected = yw->_viewerRotation;
        GFX::Engine.matrixAspectCorrection(corrected, false);

        float sx = corrected.m00 * d.x + corrected.m01 * d.y + corrected.m02 * d.z;
        float sy = corrected.m10 * d.x + corrected.m11 * d.y + corrected.m12 * d.z;
        float sz = corrected.m20 * d.x + corrected.m21 * d.y + corrected.m22 * d.z;

        if ( sz > 30.0 && sx < sz && sx > -sz && sy < sz && sy > -sz )
        {
            SDL_Color base = perPlayer ? GFX::Engine.Color(pc.r * 3 / 5, pc.g * 3 / 5, pc.b * 3 / 5) : pc;
            float x = sx / sz;
            float y = sy / sz - 0.07;

            if ( GFX::Engine.Remaster() )
            {
                // Remastered: a filled triangle as the cursors over the units (the arrow of lines looked hollow
                // among them), in the player's colour
                const float u = GFX::Engine.HudUnitPx();
                const float cx = GFX::Engine.HudToPx(x, false), cy = GFX::Engine.HudToPx(y, true);
                const float r = 15.0f * u;
                float t[6] = {cx - r, cy - r * 0.75f, cx + r, cy - r * 0.75f, cx, cy + r * 0.9f};
                for (int i = 0; i < 3; i++)
                    GFX::Engine.HudLinePx(t[i * 2], t[i * 2 + 1], t[(i * 2 + 2) % 6], t[(i * 2 + 3) % 6], 0, 0, 0, 0, 0, 1.0, 190);
                GFX::Engine.HudPolyFillPx(t, 3, light.r, light.g, light.b, 235);
                GFX::Engine.HudLinePx(t[0], t[1], t[2], t[3], 1, (light.r + 255) / 2, (light.g + 255) / 2, (light.b + 255) / 2, 255, 1.0, 0);
                names((int)cx, (int)(cy + r * 0.9f + 3 * u));
                return;
            }

            // nested arrows, close together, so it looks filled (2/3 of the first try)
            const float big = 0.0175;
            for (float s = 0.003; s <= big; s += 0.0012)
                yw_RenderVector2D(yw, arrow, x, y, 1.0, 0.0, 0.0, 1.0, s, s * 1.333, light, NULL, NULL, true);
            yw_RenderVector2D(yw, arrow, x, y, 1.0, 0.0, 0.0, 1.0, big + 0.0015, (big + 0.0015) * 1.333, base, NULL, NULL, true);

            // the names right under the arrow, centred (football game style)
            names((yw->_screenSize.x / 2) * (x + 1.0), (yw->_screenSize.y / 2) * (y + 2.6 * big * 1.333 + 1.0) + 2);
        }
    });
}

void yw_RenderOverlayCursors(NC_STACK_ypaworld *yw, CmdStream *cur)
{
    if ( yw->_preferences & World::PREF_ENEMYINDICATOR )
    {
        int v5 = yw->_userUnit->_cellId.x - 1;
        int v16 = yw->_userUnit->_cellId.x + 1;
        int v17 = yw->_userUnit->_cellId.y - 1;
        int v14 = yw->_userUnit->_cellId.y + 1;

        if ( v5 < 1 )
            v5 = 1;

        if ( v17 < 1 )
            v17 = 1;

        if ( v16 >= yw->_mapSize.x )
            v16 = yw->_mapSize.x - 1;

        if ( v14 >= yw->_mapSize.y )
            v14 = yw->_mapSize.y - 1;

        for (int i = v17; i <= v14; i++ )
        {
            for (int  j = v5; j <= v16; j++ )
            {
                cellArea &v8 = yw->_cells(j, i);

                if ( robo_map.MapViewMask & v8.view_mask )
                {
                    for ( NC_STACK_ypabact* &bct : v8.unitsList )
                    {

                        if ( bct->_bact_type != BACT_TYPES_MISSLE && bct->_bact_type != BACT_TYPES_ROBO )
                        {

                            if ( bct->_status != BACT_STATUS_CREATE && bct->_status != BACT_STATUS_BEAM && bct->_status != BACT_STATUS_DEAD )
                            {
                                if ( bct->_bact_type != BACT_TYPES_GUN )
                                    yw_RenderCursorOverUnit(yw, bct);
                                else
                                {
                                    NC_STACK_ypagun *gun = (NC_STACK_ypagun *)bct;

                                    if ( !gun->IsRoboGun() )
                                        yw_RenderCursorOverUnit(yw, bct);
                                }

                                if ( yw->_isNetGame && !yw->_isCoop ) // COOP: see yw_RenderCoopPlayerMarks
                                {
                                    if ( bct->_status_flg & BACT_STFLAG_ISVIEW )
                                    {
                                        if ( yw->_GameShell )
                                            sb_0x4d7c08__sub0__sub4__sub0__sub0(yw, cur, bct);
                                    }
                                }
                            }

                        }
                    }



                }
            }
        }
    }
}

static void yw_TestPick(NC_STACK_ypaworld *yw);

void sb_0x4d7c08__sub0__sub4(NC_STACK_ypaworld *yw)
{
    CmdStream buf;
    buf.reserve(1024);

    if ( yw->_userUnit->_status == BACT_STATUS_DEAD )
    {
        std::string msg;

        if ( !(yw->_userRobo->_status_flg & BACT_STFLAG_CLEAN) )
        {
            if ( yw->_userRobo->_status == BACT_STATUS_DEAD )
                msg = Locale::Text::Common(Locale::CMN_HSDESTR);
            else
                msg = Locale::Text::Common(Locale::CMN_UNITDESTR);
        }

        if ( !msg.empty() && yw->_timeStamp / 500 & 1 )
        {
            FontUA::select_tileset(&buf, 15);
            FontUA::set_xpos(&buf, 0);
            FontUA::set_center_ypos(&buf, -(yw->_fontH / 2));

            FontUA::set_txtColor(&buf, 255, 255, 255);

            FontUA::FormateCenteredSkipableItem(yw->_guiTiles[15], &buf, msg, yw->_screenSize.x);
        }
    }
    else if ( yw->_userUnit != yw->_userRobo && yw->_hud.field_0 )
    {
        if ( !SDL_getenv("UA_TESTHUDALL") )
            yw_RenderHUDRadare(yw);

        if ( yw->_userUnit->_energy >= yw->_userUnit->_energy_max )
        {
            yw->_hud.field_82 = 3000;
        }
        else
        {
            yw->_hud.field_82 = 3000 * yw->_userUnit->_energy / yw->_userUnit->_energy_max;

            if ( yw->_hud.field_82 < 200 )
                yw->_hud.field_82 = 200;
        }

        yw->_hud.field_86 += (float)yw->_frameTime / (float)yw->_hud.field_82;

        if ( yw->_hud.field_86 >= 1.0 )
            yw->_hud.field_86 = 0;

        extern bool g_perfCamActive;
        if ( !g_perfCamActive ) // test camera (UA_PERF_CAMPATH) away from the unit: no cockpit lines
            yw_RenderHUDVectorGFX(yw, &buf);
    }
    HudParts::Mark(HudParts::S4HUD);

    if ( yw->_guiActFlags & 0x20 )
    {
        yw_RenderCursorOverUnit(yw, yw->_bactOnMouse);
        yw_RenderUnitLifeBar(yw, &buf, yw->_bactOnMouse);
    }

    if ( yw->_guiVisor.field_18 )
        yw_RenderUnitLifeBar(yw, &buf, yw->_guiVisor.field_18);

    HudParts::Mark(HudParts::S4LIFE);
    s_cursorsDrawn.clear();
    // (09-12) test camera (UA_PERF_CAMPATH): the cursors over the units and the players' marks from where it is
    extern bool g_perfCamActive;
    extern vec3d g_perfCamEye;
    extern mat3x3 g_perfCamRot;
    const vec3d savedViewerPos = yw->_viewerPosition;
    const mat3x3 savedViewerRot = yw->_viewerRotation;
    if ( g_perfCamActive )
    {
        yw->_viewerPosition = g_perfCamEye;
        yw->_viewerRotation = g_perfCamRot;
    }
    yw_RenderOverlayCursors(yw, &buf);
    HudParts::Mark(HudParts::S4CURS);
    yw_TestPick(yw);
    HudParts::Mark(HudParts::S4PICK);

    yw_RenderCoopPlayerMarks(yw, &buf);
    HudParts::Mark(HudParts::S4MARKS);
    yw->_viewerPosition = savedViewerPos;
    yw->_viewerRotation = savedViewerRot;

    FontUA::set_end(&buf);

    GFX::Engine.ProcessDrawSeq(buf);

    yw->_guiVisor.field_18 = NULL;
}



void sub_4E3B80(NC_STACK_ypaworld *yw, float x1, float y1, float x2, float y2, SDL_Color *out1, SDL_Color *out2)
{
    float v15 = yw->_hud.field_86 * 2.0 - 1.0;

    float v17 = fabs( v15 - sqrt(POW2(x1) + POW2(y1)) );
    float v16 = fabs( v15 - sqrt(POW2(x2) + POW2(y2)) );

    if ( v17 > 1.0)
        v17 = 1.0;
    else if ( v17 < 0.0)
        v17 = 0.0;

    if ( v16 > 1.0)
        v16 = 1.0;
    else if ( v16 < 0.0)
        v16 = 0.0;

    int v9 = (yw->_hud.cl2_g - yw->_hud.cl1_g) * v17 + yw->_hud.cl1_g;
    int v10 = (yw->_hud.cl2_r - yw->_hud.cl1_r) * v17 + yw->_hud.cl1_r;
    int v11 =  (yw->_hud.cl2_b - yw->_hud.cl1_b) * v17 + yw->_hud.cl1_b;
    *out1 = GFX::Engine.Color(v10, v9, v11);

    int v12 = (yw->_hud.cl2_g - yw->_hud.cl1_g) * v16 + yw->_hud.cl1_g;
    int v13 = (yw->_hud.cl2_r - yw->_hud.cl1_r) * v16 + yw->_hud.cl1_r;
    int v14 = (yw->_hud.cl2_b - yw->_hud.cl1_b) * v16 + yw->_hud.cl1_b;
    *out2 = GFX::Engine.Color(v13, v12, v14);
}

void sub_4E3D98(NC_STACK_ypaworld *yw, float x1, float y1, float x2, float y2, SDL_Color *out1, SDL_Color *out2)
{
    int v7 = yw->_timeStamp % 300;
    float v9 = v7 / 30000.0;

    sklt_wis *v8 = &yw->_hud;

    int v10 = (v8->cl2_g - v8->cl1_g) * v9 + v8->cl1_g;
    int v11 = (v8->cl2_r - v8->cl1_r) * v9 + v8->cl1_r;
    int v12 = (v8->cl2_b - v8->cl1_b) * v9 + v8->cl1_b;
    *out1 = GFX::Engine.Color(v11, v10, v12);

    int v13 = (v8->cl2_r - v8->cl1_r) * v9 + v8->cl1_r;
    int v16 = (v8->cl2_b - v8->cl1_b) * v9 + v8->cl1_b;
    int v15 = (v8->cl2_g - v8->cl1_g) * v9 + v8->cl1_g;
    *out2 = GFX::Engine.Color(v13, v15, v16);
}

// ---------------------------------------------------------------------------------------------
// COOP (Remastered): HUD in the colours of the side you play (mock-ups: skin 11)
SDL_Color yw_HudAccent(NC_STACK_ypaworld *yw)
{
    int owner = (yw->_userRobo) ? yw->_userRobo->_owner : 1;
    switch ( owner )
    {
    case 4:  return SDL_Color{255, 205, 69, 255};  // Taerkasten
    case 6:  return SDL_Color{255, 75, 69, 255};   // Ghorkov
    case 3:  return SDL_Color{233, 244, 255, 255}; // Mykonier
    default: return SDL_Color{69, 153, 255, 255};  // Resistance
    }
}

static SDL_Color HudMix(SDL_Color a, SDL_Color b, float t)
{
    return SDL_Color{ (uint8_t)(a.r + (b.r - a.r) * t), (uint8_t)(a.g + (b.g - a.g) * t), (uint8_t)(a.b + (b.b - a.b) * t), 255 };
}



// Same figure and place as yw_RenderVector2D, drawn smooth with a dark outline (mock-up 12, style A)
void yw_RenderVector2DHud(NC_STACK_ypaworld *yw, UAskeleton::Data *wire, float posX, float posY, float m00, float m01, float m10, float m11, float scaleX, float scaleY, int role, SDL_Color flat = SDL_Color{255, 255, 255, 255})
{
    if ( !wire )
        return;

    float CW, CH;
    GFX::Engine.getAspectCorrection(CW, CH, false);

    for (size_t i = 0; i < wire->POO.size(); i++)
    {
        float tmpx = wire->POO[i].x * 0.001;
        float tmpz = -wire->POO[i].z * 0.001;
        wire->tformedVertex[i].x = (tmpx * m00 + tmpz * m01) * scaleX * CW + posX;
        wire->tformedVertex[i].y = (tmpx * m10 + tmpz * m11) * scaleY * CH + posY;
    }

    const SDL_Color white{255, 255, 255, 255};
    SDL_Color acc = yw_HudAccent(yw);
    float ring = yw->_hud.field_86 * 2.0 - 1.0; // the heartbeat that runs through the sight

    for (int pass = 0; pass < 2; pass++)
    {
        for (size_t i = 0; i < wire->polygons.size(); i++)
        {
            UAskeleton::Polygon *poly = &wire->polygons[i];
            if ( poly->num_vertices < 2 )
                continue;

            Common::FLine l;
            l.x1 = wire->tformedVertex[ poly->v[0] ].x;
            l.y1 = wire->tformedVertex[ poly->v[0] ].y;
            l.x2 = wire->tformedVertex[ poly->v[1] ].x;
            l.y2 = wire->tformedVertex[ poly->v[1] ].y;

            SDL_Color c;
            uint8_t a = 255, out = 150;
            float t = fabs( ring - sqrt(POW2(l.x1 - posX) + POW2(l.y1 - posY)) );
            if ( t > 1.0 )
                t = 1.0;

            switch ( role )
            {
            case HUDV_CABIN:
                c = HudMix(acc, white, 0.45); a = 170; out = 75;
                break;
            case HUDV_MG:
                c = HudMix(HudMix(acc, white, 0.25), white, t);
                break;
            case HUDV_WEAPON:
                c = HudMix(white, HudMix(acc, white, 0.35), t);
                break;
            case HUDV_FLAT:
                c = flat; a = flat.a;
                break;
            default:
                c = SDL_Color{255, 66, 30, 255};
                break;
            }

            GFX::Engine.HudLineAA(l, pass, c.r, c.g, c.b, a, 2.0, out);
        }
    }
}

void yw_RenderHUDTarget(NC_STACK_ypaworld *yw, sklt_wis *wis)
{
    UAskeleton::Data *mg_wure = NULL;
    UAskeleton::Data *hud_wure = NULL;
    UAskeleton::Data *wpn_wure = NULL;
    UAskeleton::Data *wpn_wure2 = NULL;

    float v86 = (yw->_timeStamp - wis->field_76 - 350) / 200.0;

    // Tests: UA_TESTVISOR=1 free crosshair (machine gun + missile), =2 with a locked target (the first
    // enemy unit), for the UA_TESTSHOT shots without having to aim
    if ( const char *tv = SDL_getenv("UA_TESTVISOR") )
    {
        yw->_guiVisor.field_0 = 1;
        yw->_guiVisor.field_4 = 4;
        yw->_guiVisor.field_8 = 0.0;
        yw->_guiVisor.field_C = 0.05;
        yw->_guiVisor.field_10 = 0.0;
        yw->_guiVisor.field_14 = 0.05;
        yw->_guiVisor.field_18 = NULL;
        if ( tv[0] == '2' )
        {
            for ( NC_STACK_ypabact *b : yw->_unitsList )
                if ( b != yw->_userRobo && b->_owner != yw->_userRobo->_owner && b->_status != BACT_STATUS_DEAD )
                {
                    yw->_guiVisor.field_18 = b;
                    yw->_guiVisor.field_10 = 0.25;
                    yw->_guiVisor.field_14 = -0.1;
                    break;
                }
        }
        if ( v86 > 3.0 )
            v86 = 3.0;
    }
    if ( v86 > 0.0 )
    {
        World::TVhclProto *vhcl;

        if ( yw->_userUnit )
            vhcl = &yw->_vhclProtos[ yw->_userUnit->_vehicleID ];
        else
            vhcl = NULL;

        if ( vhcl->hud_wireframe )
            hud_wure = vhcl->hud_wireframe->GetSkelet();
        else
            hud_wure = NULL;

        if ( vhcl->mg_wireframe )
            mg_wure = vhcl->mg_wireframe->GetSkelet();
        else
            mg_wure = wis->sklts_intern[4];

        if ( vhcl->wpn_wireframe_1 )
            wpn_wure = vhcl->wpn_wireframe_1->GetSkelet();
        else if ( yw->_guiVisor.field_4 == 2)
            wpn_wure = wis->sklts_intern[5];
        else if ( yw->_guiVisor.field_4 == 3 )
            wpn_wure = wis->sklts_intern[6];
        else if ( yw->_guiVisor.field_4 == 4 )
            wpn_wure = wis->sklts_intern[7];

        if ( vhcl->wpn_wireframe_2 )
            wpn_wure2 = vhcl->wpn_wireframe_2->GetSkelet();
        else if ( yw->_guiVisor.field_4 == 2)
            wpn_wure2 = wis->sklts_intern[9];
        else if ( yw->_guiVisor.field_4 == 3 )
            wpn_wure2 = wis->sklts_intern[10];
        else if ( yw->_guiVisor.field_4 == 4 )
            wpn_wure2 = wis->sklts_intern[11];

        if ( yw->_guiVisor.field_18 )
        {
            if ( yw->_guiVisor.field_18 != wis->field_7E )
            {
                wis->field_7E = yw->_guiVisor.field_18;
                wis->field_7A = yw->_timeStamp;
            }
        }
        else
        {
            wis->field_7E = NULL;
        }

        if ( hud_wure )
        {
            SDL_Color v14 = yw->GetColor(34);
            if ( GFX::Engine.Remaster() )
                yw_RenderVector2DHud(yw, hud_wure, 0.0, 0.0, 1.0, 0.0, 0.0, 1.0, 0.99, 0.99, HUDV_CABIN);
            else
                yw_RenderVector2D(yw, hud_wure, 0.0, 0.0, 1.0, 0.0, 0.0, 1.0, 0.99, 0.99, v14, NULL, NULL, true);
        }

        if ( yw->_guiVisor.field_0 )
        {
            if ( mg_wure )
            {
                SDL_Color v15 = yw->GetColor(26);
                SDL_Color v16 = yw->GetColor(35);

                float a9 = 0.3;

                if ( v86 < 1.4 )
                    a9 = v86 * 0.3;

                wis_color_func func;

                if ( wis->field_72 )
                    func = sub_4E3B80;
                else
                    func = NULL;

                sklt_wis *v19 = &yw->_hud;

                v19->cl1_r = v16.r;
                v19->cl1_g = v16.g;
                v19->cl1_b = v16.b;
                v19->cl2_r = v15.r;
                v19->cl2_g = v15.g;
                v19->cl2_b = v15.b;

                if ( GFX::Engine.Remaster() )
                {
                    // COOP: the machine gun's circle answers while firing: orange pulse = it is hitting an enemy,
                    // green = one of ours is in the line of fire, grey = the bullets reach nothing (out of range). A new level restarts the clock: sinceX < 0 is ignored
                    const int HIT_MS = 200, MISS_MS = 260;
                    int sinceHit = yw->_timeStamp - yw->_coopGunHitAt;
                    int sinceMiss = yw->_timeStamp - yw->_coopGunMissAt;
                    int sinceAlly = yw->_timeStamp - yw->_coopGunAllyAt;
                    if ( sinceHit >= 0 && sinceHit < HIT_MS )
                    {
                        float grow = 1.0f + 0.35f * (1.0f - (float)sinceHit / HIT_MS);
                        yw_RenderVector2DHud(yw, mg_wure, yw->_guiVisor.field_8, yw->_guiVisor.field_C, 1.0, 0.0, 0.0, 1.0, a9 * grow, 0.4 * grow, HUDV_FLAT, SDL_Color{255, 150, 40, 255});
                    }
                    else if ( sinceAlly >= 0 && sinceAlly < MISS_MS )
                        yw_RenderVector2DHud(yw, mg_wure, yw->_guiVisor.field_8, yw->_guiVisor.field_C, 1.0, 0.0, 0.0, 1.0, a9, 0.4, HUDV_FLAT, SDL_Color{90, 220, 110, 255});
                    else if ( sinceMiss >= 0 && sinceMiss < MISS_MS )
                        yw_RenderVector2DHud(yw, mg_wure, yw->_guiVisor.field_8, yw->_guiVisor.field_C, 1.0, 0.0, 0.0, 1.0, a9, 0.4, HUDV_FLAT, SDL_Color{120, 120, 125, 255});
                    else
                        yw_RenderVector2DHud(yw, mg_wure, yw->_guiVisor.field_8, yw->_guiVisor.field_C, 1.0, 0.0, 0.0, 1.0, a9, 0.4, HUDV_MG);
                }
                else
                    yw_RenderVector2D(yw, mg_wure, yw->_guiVisor.field_8, yw->_guiVisor.field_C, 1.0, 0.0, 0.0, 1.0, a9, 0.4, v16, func, NULL, true);
            }
        }

        if ( yw->_guiVisor.field_4 )
        {
            float v51[2];
            wis_color_func func;

            SDL_Color a11;
            SDL_Color v27;

            if ( yw->_guiVisor.field_18 )
            {
                for (int i = 0; i < 2; i++)
                {
                    v51[i] = (yw->_timeStamp - wis->field_7A) / 200.0;

                    if ( v51[i] > 1.0 )
                        v51[i] = 1.0;
                }

                a11 = yw->GetColor(27);
                v27 = yw->GetColor(36);

                if ( wis->field_72 )
                    func = sub_4E3D98;
                else
                    func = NULL;
            }
            else
            {
                v51[0] = 0;
                v51[1] = 0;

                v27 = yw->GetColor(28);
                a11 = yw->GetColor(37);

                if ( wis->field_72 )
                    func = sub_4E3B80;
                else
                    func = NULL;
            }

            int v63 = a11.r;
            int v67 = a11.g;
            int v66 = a11.b;
            int v68 = v27.r;
            int v64 = v27.b;
            int v65 = v27.g;

            for (int i = 0; i < 2; i++)
            {
                float v77, v78;

                if ( yw->_guiVisor.field_18 )
                {
                    v77 = (yw->_guiVisor.field_10 - yw->_guiVisor.field_8) * v51[i] + yw->_guiVisor.field_8;
                    v78 = (yw->_guiVisor.field_14 - yw->_guiVisor.field_C) * v51[i] + yw->_guiVisor.field_C;
                }
                else
                {
                    v77 = yw->_guiVisor.field_10;
                    v78 = yw->_guiVisor.field_14;
                }

                float v80 = v51[i] * -0.23 + 0.4;
                float v74 = v51[i] * -0.17 + 0.3;

                if ( v86 < 1.4 )
                    v80 = v80 * v86;

                float v85;

                if ( i & 1 )
                {
                    v85 = v51[i] * 1.571;
                }
                else if ( v51[i] >= 1.0 )
                {
                    v85 = (yw->_timeStamp - wis->field_7A) * 0.001 * 6.282;
                }
                else
                {
                    v85 = v51[i] * -3.141;
                }

                float v35 = sin(v85);
                float v83 = cos(v85);

                UAskeleton::Data *v36;

                if ( i & 1 )
                    v36 = wpn_wure;
                else
                    v36 = wpn_wure2;

                if ( v36 )
                {
                    yw->_hud.cl1_r = v63;
                    yw->_hud.cl1_g = v67;
                    yw->_hud.cl1_b = v66;
                    yw->_hud.cl2_r = v68;
                    yw->_hud.cl2_g = v65;
                    yw->_hud.cl2_b = v64;

                    if ( GFX::Engine.Remaster() )
                        yw_RenderVector2DHud(yw, v36, v77, v78, v83, -v35, v35, v83, v74, v80, yw->_guiVisor.field_18 ? HUDV_LOCKED : HUDV_WEAPON);
                    else
                        yw_RenderVector2D(yw, v36, v77, v78, v83, -v35, v35, v83, v74, v80, a11, func, 0, true);
                }
            }
        }
    }
}

void yw_RenderCursorOverUnit(NC_STACK_ypaworld *yw, NC_STACK_ypabact *bact)
{
    float v6 = bact->_position.x - yw->_viewerPosition.x;
    float v4 = bact->_position.y - yw->_viewerPosition.y;
    float v8 = bact->_position.z - yw->_viewerPosition.z;

    mat3x3 corrected = yw->_viewerRotation;
    GFX::Engine.matrixAspectCorrection(corrected, false);

    float a3  = corrected.m00 * v6 + corrected.m01 * v4 + corrected.m02 * v8;
    float v33 = corrected.m10 * v6 + corrected.m11 * v4 + corrected.m12 * v8;
    float v30 = corrected.m20 * v6 + corrected.m21 * v4 + corrected.m22 * v8;

    if ( v30 > 30.0 && a3 < v30 )
    {
        if ( a3 > -v30 && v33 < v30 && v33 > -v30 )
        {
            SDL_Color v11 = yw->GetColor(bact->_owner);
            UAskeleton::Data *v12 = yw->_hud.sklts_intern[13];

            float a3a = a3 / v30;
            float v34 = v33 / v30;

            if ( GFX::Engine.Remaster() )
            {
                // COOP (Remastered, mock-up 12): filled triangle like the Squadron Manager's, in the
                // side's colour with a dark outline and a light top edge; ours with a white one inside
                bool mine = bact->IsParentMyRobo() && bact->_owner == yw->_userRobo->_owner;
                SDL_Color c = v11;
                if ( bact->_owner == 1 )
                    c = SDL_Color{40, 140, 255, 255};
                else if ( bact->_owner == 6 )
                    c = SDL_Color{240, 60, 50, 255};
                // COOP4: with more than 2 players, the unit another one is in, in that player's colour
                // (18-11: on the host the copilot's unit has no ISVIEW, it is driven REMOTE: CoopTakenByOther)
                if ( yw->CoopPlayerColors() && bact != yw->_userUnit
                     && ((bact->_status_flg & BACT_STFLAG_ISVIEW) || yw->CoopTakenByOther(bact))
                     && bact->_owner == yw->_userRobo->_owner )
                {
                    const int ps = yw->CoopPlayerIn(bact);
                    if ( ps >= 0 )
                        c = NC_STACK_ypaworld::CoopPlayerColor(ps);
                }

                float u = GFX::Engine.HudUnitPx();
                float cx = GFX::Engine.HudToPx(a3a, false), cy = GFX::Engine.HudToPx(v34 - 0.08, true);
                float r = (mine ? 15.0f : 9.5f) * u;
                float t[6] = {cx - r, cy - r * 0.75f, cx + r, cy - r * 0.75f, cx, cy + r * 0.9f};
                for (int i = 0; i < 3; i++)
                    GFX::Engine.HudLinePx(t[i * 2], t[i * 2 + 1], t[(i * 2 + 2) % 6], t[(i * 2 + 3) % 6], 0, 0, 0, 0, 0, 1.0, 190);
                GFX::Engine.HudPolyFillPx(t, 3, c.r, c.g, c.b, 235);
                GFX::Engine.HudLinePx(t[0], t[1], t[2], t[3], 1, (c.r + 255) / 2, (c.g + 255) / 2, (c.b + 255) / 2, 255, 1.0, 0);
                s_cursorsDrawn.push_back({bact, cx, cy + r * 0.9f + 3 * u});
                if ( mine )
                {
                    float r2 = r * 0.42f;
                    float t2[6] = {cx - r2, cy - r2 * 0.5f, cx + r2, cy - r2 * 0.5f, cx, cy + r2};
                    GFX::Engine.HudPolyFillPx(t2, 3, 255, 255, 255, 235);
                }
            }
            else if ( v12 )
            {
                float a4 = v34 - 0.08;

                if ( bact->IsParentMyRobo() && bact->_owner == yw->_userRobo->_owner )
                {
                    yw_RenderVector2D(yw, v12, a3a, a4, 1.0, 0.0, 0.0, 1.0, 0.015, 0.02, v11, NULL, NULL, true);
                    yw_RenderVector2D(yw, v12, a3a, a4, 1.0, 0.0, 0.0, 1.0, 0.005, 0.00666, v11, NULL, NULL, true);
                }
                else
                {
                    yw_RenderVector2D(yw, v12, a3a, a4, 1.0, 0.0, 0.0, 1.0, 0.0075, 0.01, v11, NULL, NULL, true);
                }
            }
        }
    }
}









void sb_0x4d7c08__sub0__sub4__sub2__sub0(NC_STACK_ypaworld *yw)
{
    // Render units on radare

    CmdStream buf;
    buf.reserve(8192);
    
    FontUA::select_tileset(&buf, 61);

    float v6 = yw->_screenSize.x / 2;
    float v7 = yw->_screenSize.y / 2;

    robo_map.field_1F8 = dround((robo_map.field_25C - robo_map.field_254) * v6);
    robo_map.field_1FC = dround((robo_map.field_260 - robo_map.field_258) * v7);

    robo_map.field_1F0 = dround(robo_map.field_1D8 / robo_map.field_1E0) - (robo_map.field_1F8 / 2);
    robo_map.field_1F4 = -dround(robo_map.field_1DC / robo_map.field_1E4) - (robo_map.field_1FC / 2);

    robo_map.field_200 = dround(v6 * robo_map.field_254);
    robo_map.field_204 = dround(v7 * robo_map.field_258);

    Common::Rect drect;
    drect.left = robo_map.field_200;
    drect.top = robo_map.field_204;
    drect.right = robo_map.field_1F8 + robo_map.field_200 - 1;
    drect.bottom = robo_map.field_1FC + robo_map.field_204 - 1;

    GFX::Engine.raster_func211(drect);

    int v14 = dround(robo_map.field_1F0 * robo_map.field_1E0) / World::CVSectorLength;
    int v29 = dround(robo_map.field_1F4 * robo_map.field_1E4) / World::CVSectorLength;
    int v28 = dround( (robo_map.field_1F8 + robo_map.field_1F0) * robo_map.field_1E0 ) / World::CVSectorLength;
    int v30 = dround( (robo_map.field_1FC + robo_map.field_1F4) * robo_map.field_1E4 ) / World::CVSectorLength;

    if ( v14 < 1 )
        v14 = 1;

    if ( v29 < 1 )
        v29 = 1;

    if ( v28 >= yw->_mapSize.x )
        v28 = yw->_mapSize.x - 1;

    if ( v30 >= yw->_mapSize.y )
        v30 = yw->_mapSize.y - 1;

    int v38 = 0;

    for (int i = v29; i <= v30; i++ )
    {
        for (int j = v14; j <= v28; j++ )
        {
            if ( v38 < 512 ) // Units maximum?
            {
                cellArea &v17 = yw->_cells(j, i);

                if ( robo_map.MapViewMask & v17.view_mask )
                {
                    for( NC_STACK_ypabact* &bact : v17.unitsList )
                    {
                        int v19 = 0;
                        if ( robo_map.IsOpen() )
                        {
                            Common::PointRect r { robo_map.x - (yw->_screenSize.x / 2)
                                                , robo_map.y - (yw->_screenSize.y / 2)
                                                , robo_map.w
                                                , robo_map.h };

                            if ( r.IsIn( sub_4F681C( bact->_position.XZ() ) ) )
                                v19 = 1;
                        }

                        if ( bact->_bact_type == BACT_TYPES_ROBO )
                        {
                            if ( !v19 )
                            {
                                FontUA::select_tileset(&buf, 1);

                                sub_4F6DFC(yw, &buf, yw->_guiTiles[1]->h, yw->_guiTiles[1]->map[24].w, bact, 0);

                                FontUA::select_tileset(&buf, 61);

                                v38++;
                            }
                        }
                        else if ( bact->_bact_type == BACT_TYPES_GUN )
                        {
                            NC_STACK_ypagun *gun = (NC_STACK_ypagun *)bact;

                            if ( (!gun->IsRoboGun() || bact == yw->_userUnit) && !v19 )
                            {
                                sub_4F6DFC(yw, &buf, 7, 7, bact, 0);

                                v38++;
                            }
                        }
                        else if ( !v19 )
                        {
                            sub_4F6DFC(yw, &buf, 7, 7, bact, 0);

                            v38++;
                        }
                    }
                }
            }
        }
    }

    FontUA::set_end(&buf);

    GFX::Engine.ProcessDrawSeq(buf);
}

void yw_RenderHUDRadare(NC_STACK_ypaworld *yw)
{
    float v12 = robo_map.field_1D8;
    float v15 = robo_map.field_1DC;
    float v14 = robo_map.field_1E0;
    float v13 = robo_map.field_1E4;
    int v7 = robo_map.field_1EC;
    int32_t v8 = robo_map.MapViewMask;
    int v9 = robo_map.field_1EE;

    robo_map.field_1EC = 1;
    robo_map.MapViewMask = -1;
    robo_map.field_1E8 |= 0x100;
    robo_map.field_1EE = 3;
    robo_map.field_1D8 = yw->_viewerBact->_position.x;
    robo_map.field_1DC = yw->_viewerBact->_position.z;
    robo_map.field_1E0 = 4800.0 / ((float)(yw->_screenSize.x / 2) * (robo_map.field_25C - robo_map.field_254));
    robo_map.field_1E4 = 4800.0 / ((float)(yw->_screenSize.y / 2) * (robo_map.field_260 - robo_map.field_258));

    float v19 = yw->_viewerRotation.m20;
    float v17 = yw->_viewerRotation.m22;

    float v18, v20;

    float v16 = sqrt( POW2(v17) + POW2(v19));
    if ( v16 <= 0.0 )
    {
        v18 = 1.0;
        v20 = 0.0;
    }
    else
    {
        v20 = v19 / v16;
        v18 = v17 / v16;
    }
    robo_map.field_264 = v18;

    flt_5164F4 = -v20;
    flt_516504 = v20;
    flt_51650C = v18;

    sb_0x4d7c08__sub0__sub4__sub2__sub0(yw);

    robo_map.field_1EC = v7;
    robo_map.field_1EE = v9;
    robo_map.field_1D8 = v12;
    robo_map.MapViewMask = v8;
    robo_map.field_1DC = v15;
    robo_map.field_1E0 = v14;
    robo_map.field_1E8 &= 0xFFFFFEFF;
    robo_map.field_1E4 = v13;
}


struct aab
{
    int a;
    int b;
};

int sub_47F360(const void *a1, const void *a2)
{
    return (((const aab *)a2)->b) - (((const aab *)a1)->b);
}

void sb_0x4d7c08__sub0__sub2__sub1(NC_STACK_ypaworld *yw, CmdStream *cur, const std::array<World::TPlayerStatus, World::CVFractionsCount> &statuses, int a3)
{
    // COOP: one shared Resistance, a score per faction says nothing
    if ( yw->_isNetGame && !yw->_isCoop )
    {
        aab v25[8];

        int nums = 0;

        for (int i = 0; i < 8; i++)
        {
            if ( (1 << i) & yw->_levelInfo.OwnerMask )
            {
                v25[nums].a = i;
                v25[nums].b = statuses[i].Score;
                nums++;
            }
        }

        qsort(v25, nums, sizeof(aab), sub_47F360);

        for (int i = 0; i < nums; i++)
        {
            int clrid;
            
            FontUA::ColumnItem a4a[2];

            switch ( v25[i].a )
            {
            case 1:
                a4a[0].txt = Locale::Text::Advanced(Locale::ADV_RESIST);
                clrid = 1;
                break;

            case 2:
                a4a[0].txt = Locale::Text::Advanced(Locale::ADV_SULG);
                clrid = 2;
                break;

            case 3:
                a4a[0].txt = Locale::Text::Advanced(Locale::ADV_MYKO);
                clrid = 3;
                break;

            case 4:
                a4a[0].txt = Locale::Text::Advanced(Locale::ADV_TAER);
                clrid = 4;
                break;

            case 5:
                a4a[0].txt = Locale::Text::Advanced(Locale::ADV_BLKSCT);
                clrid = 5;
                break;

            case 6:
                a4a[0].txt = Locale::Text::Advanced(Locale::ADV_GHOR);
                clrid = 6;
                break;

            default:
                a4a[0].txt = Locale::Text::Advanced(Locale::ADV_NEUTRAL);
                clrid = 7;
                break;
            }

            FontUA::set_txtColor(cur, yw->_iniColors[clrid].r, yw->_iniColors[clrid].g, yw->_iniColors[clrid].b);

            a4a[0].spaceChar = 32;
            a4a[0].prefixChar = 0;
            a4a[0].postfixChar = 0;
            a4a[0].fontID = 15;
            a4a[0].flags = 36;
            a4a[0].width = a3 * 0.5;

            a4a[1].txt = fmt::sprintf("%d", statuses[ v25[i].a ].Score);
            a4a[1].width = a3 * 0.5;
            a4a[1].fontID = 15;
            a4a[1].spaceChar = 32;
            a4a[1].flags = 36;
            a4a[1].prefixChar = 0;
            a4a[1].postfixChar = 0;

            FormateColumnItem(yw, cur, 2, a4a);

            FontUA::next_line(cur);
        }

        FontUA::next_line(cur);
    }
}


void sb_0x4d7c08__sub0__sub2__sub0(NC_STACK_ypaworld *yw, CmdStream *cur, int a3)
{
    if ( yw->NetRules() ) // COOP campaign: no unit limit to show
    {
        if ( yw->_countUnitsPerOwner[ yw->_userRobo->_owner ] <= yw->_levelUnitLimit )
            FontUA::set_txtColor(cur, yw->_iniColors[63].r, yw->_iniColors[63].g, yw->_iniColors[63].b);
        else
            FontUA::set_txtColor(cur, yw->_iniColors[6].r, yw->_iniColors[6].g, yw->_iniColors[6].b);

        FontUA::ColumnItem a4[2];

        a4[0].txt = Locale::Text::Advanced(Locale::ADV_UNITS);
        a4[0].width = a3 * 0.5;
        a4[0].spaceChar = 32;
        a4[0].fontID = 15;
        a4[0].prefixChar = 0;
        a4[0].postfixChar = 0;
        a4[0].flags = 36;

        a4[1].txt = fmt::sprintf("%d / %d", yw->_countUnitsPerOwner[ yw->_userRobo->_owner ], yw->_levelUnitLimit);
        a4[1].width = a3 * 0.5;
        a4[1].fontID = 15;
        a4[1].postfixChar = 0;
        a4[1].spaceChar = 32;
        a4[1].flags = 36;
        a4[1].prefixChar = 0;

        FormateColumnItem(yw, cur, 2, a4);

        FontUA::next_line(cur);
    }
}

void sb_0x4d7c08__sub0__sub2(NC_STACK_ypaworld *yw)
{
    CmdStream buf;
    buf.reserve(1024);

    int v25 = 2 * yw->_screenSize.x / 3;
    int v2 = yw->_screenSize.x - v25;

    FontUA::select_tileset(&buf, 15);
    FontUA::set_xpos(&buf, v25);
    FontUA::set_ypos(&buf, up_panel.h + (yw->_fontH / 2));

    sb_0x4d7c08__sub0__sub2__sub0(yw, &buf, v2);
    sb_0x4d7c08__sub0__sub2__sub1(yw, &buf, yw->_gameplayStats, v2);

    for (const TMapSuperItem &sitem : yw->_levelInfo.SuperItems)
    {
        if ( sitem.Type != 0 )
        {
            std::string timeStr;
            std::string typeStr = "SUPER ITEM";

            if (sitem.Type == TMapSuperItem::TYPE_BOMB)
                typeStr = Locale::Text::Common(Locale::CMN_BOMBNAME);
            else if ( sitem.Type == TMapSuperItem::TYPE_WAVE )
                typeStr = Locale::Text::Common(Locale::CMN_WAVENAME);

            int v23 = 0;

            if ( sitem.State == TMapSuperItem::STATE_ACTIVE || sitem.State == TMapSuperItem::STATE_STOPPED )
            {
                int v10 = (sitem.CountDown + 1023) / 1024;

                if ( v10 < 0 )
                    v10 = 0;

                timeStr = fmt::sprintf("%s: %02d:%02d", typeStr, v10 / 60 % 60, v10 % 60);

                v23 = 1;
            }
            else if ( sitem.State == TMapSuperItem::STATE_TRIGGED )
            {
                timeStr = fmt::sprintf("%s: %s", typeStr,  Locale::Text::Advanced(Locale::ADV_TRIGGERED) );

                v23 = 1;
            }

            if ( v23 )
            {
                FontUA::set_xpos(&buf, v25);

                FontUA::set_txtColor(&buf, yw->_iniColors[sitem.ActivateOwner].r, yw->_iniColors[sitem.ActivateOwner].g, yw->_iniColors[sitem.ActivateOwner].b);

                FontUA::FormateClippedText(yw->_guiTiles[15], &buf, timeStr.c_str(), yw->_screenSize.x - v25, 32);

                FontUA::next_line(&buf);
            }
        }
    }

    FontUA::set_end(&buf);

    GFX::Engine.ProcessDrawSeq(buf);
}




void ypaworld_func2__sub0__sub1(NC_STACK_ypaworld *yw, NC_STACK_ypabact *bact1, NC_STACK_ypabact *bact2)
{
    if ( bact2->_bact_type == BACT_TYPES_ROBO )
    {
        if ( yw->_roboMapStatus.Valid )
        {
            if ( yw->_roboMapStatus.IsOpen )
            {
                yw->GuiWinOpen( &robo_map );
                yw->GuiWinToFront( &robo_map );
            }
            else
                yw->GuiWinClose( &robo_map );

            robo_map.x = yw->_roboMapStatus.Rect.x;
            robo_map.y = yw->_roboMapStatus.Rect.y;
            robo_map.w = yw->_roboMapStatus.Rect.w;
            robo_map.h = yw->_roboMapStatus.Rect.h;
            robo_map.field_1EC = yw->_roboMapStatus.Data[0];
            robo_map.field_1ED = yw->_roboMapStatus.Data[1];
            robo_map.field_1EE = yw->_roboMapStatus.Data[2];
            robo_map.field_208 = yw->_roboMapStatus.Data[3];
            robo_map.field_20A = yw->_roboMapStatus.Data[4];
            robo_map.field_20C = yw->_roboMapStatus.Data[5];
            robo_map.field_20E = yw->_roboMapStatus.Data[6];

            sub_4C1970(yw, 0);
        }

        if ( yw->_roboFinderStatus.Valid )
        {
            if ( yw->_roboFinderStatus.IsOpen )
            {
                yw->GuiWinOpen( &squadron_manager );
                yw->GuiWinToFront( &squadron_manager );
            }
            else
                yw->GuiWinClose( &squadron_manager );

            squadron_manager.x = yw->_roboFinderStatus.Rect.x;
            squadron_manager.y = yw->_roboFinderStatus.Rect.y;
            squadron_manager.w = yw->_roboFinderStatus.Rect.w;
            squadron_manager.h = yw->_roboFinderStatus.Rect.h;

            squadron_manager.SetRect(yw, -2, -2);
        }
    }
    else if ( bact1->_bact_type == BACT_TYPES_ROBO )
    {
        if ( yw->_vhclMapStatus.Valid )
        {
            if ( yw->_vhclMapStatus.IsOpen )
            {
                yw->GuiWinOpen( &robo_map );
                yw->GuiWinToFront( &robo_map );
            }
            else
                yw->GuiWinClose( &robo_map );

            robo_map.x = yw->_vhclMapStatus.Rect.x;
            robo_map.y = yw->_vhclMapStatus.Rect.y;
            robo_map.w = yw->_vhclMapStatus.Rect.w;
            robo_map.h = yw->_vhclMapStatus.Rect.h;
            robo_map.field_1EC = yw->_vhclMapStatus.Data[0];
            robo_map.field_1ED = yw->_vhclMapStatus.Data[1];
            robo_map.field_1EE = yw->_vhclMapStatus.Data[2];
            robo_map.field_208 = yw->_vhclMapStatus.Data[3];
            robo_map.field_20A = yw->_vhclMapStatus.Data[4];
            robo_map.field_20C = yw->_vhclMapStatus.Data[5];
            robo_map.field_20E = yw->_vhclMapStatus.Data[6];

            sub_4C1970(yw, 0);
        }

        if ( yw->_vhclFinderStatus.Valid )
        {
            if ( yw->_vhclFinderStatus.IsOpen )
            {
                yw->GuiWinOpen( &squadron_manager );
                yw->GuiWinToFront( &squadron_manager );
            }
            else
                yw->GuiWinClose( &squadron_manager );

            squadron_manager.x = yw->_vhclFinderStatus.Rect.x;
            squadron_manager.y = yw->_vhclFinderStatus.Rect.y;
            squadron_manager.w = yw->_vhclFinderStatus.Rect.w;
            squadron_manager.h = yw->_vhclFinderStatus.Rect.h;

            squadron_manager.SetRect(yw, -2, -2);
        }
    }
    else if ( bact1->_status == BACT_STATUS_DEAD )
    {
        if ( yw->_vhclMapStatus.Valid )
        {
            if ( yw->_vhclMapStatus.IsOpen )
            {
                yw->GuiWinOpen( &robo_map );
                yw->GuiWinToFront( &robo_map );
            }
        }

        if ( yw->_vhclFinderStatus.Valid )
        {
            if ( yw->_vhclFinderStatus.IsOpen )
            {
                yw->GuiWinOpen( &squadron_manager );
                yw->GuiWinToFront( &squadron_manager );
            }
        }

        if ( bact2->_bact_type != BACT_TYPES_ROBO )
            yw->_invulnerable = 1;
    }

    if ( bact2->_bact_type != BACT_TYPES_ROBO )
        robo_map.field_1ED = 1;
}










int NC_STACK_ypaworld::yw_MouseFindCreationPoint(TClickBoxInf *winp)
{
    const World::TVhclProto &vhcl = _vhclProtos[bzda.field_2DC[bzda.field_8EC]];

    vec3d v47( (float)(winp->move.ScreenPos.x - (_screenSize.x / 2)) / (float)(_screenSize.x / 2),
               (float)(winp->move.ScreenPos.y - (_screenSize.y / 2)) / (float)(_screenSize.y / 2),
               1.0 );

    v47.normalise();

    float v63 = vhcl.radius * 4.0 + 200.0;

    float v62 = 0.0;

    if ( v63 > 0.0 )
    {
        vec3d v51 = v47 * v63;

        while ( v62 < v63 )
        {
            float v60 = 0.0;

            while ( v60 < C_2PI )
            {

                vec3d v55 = v51 + vec3d(v62 * cos(v60),  v62 * sin(v60),  0.0);

                mat3x3 corrected = _viewerRotation;
                GFX::Engine.matrixAspectCorrection(corrected, true);

                vec3d v37 = corrected.Transpose().Transform(v55);

                ypaworld_arg136 arg149;
                arg149.stPos = _viewerPosition;
                arg149.vect = v37;
                arg149.flags = 0;

                ypaworld_func149(&arg149);

                if ( !arg149.isect )
                {
                    float v48 = v37.length();

                    if ( v48 > 0.0 )
                        v37 /= v48;

                    _mouseVector = v37;
                    _mouseSelDistance = v48;

                    return 1;
                }

                v60 += 0.349;
            }

            v62 += v63 * 0.1;
        }
    }

    return 0;
}

int NC_STACK_ypaworld::sb_0x4d3d44(TClickBoxInf *winp)
{
    if ( _guiActFlags & 8 || bzda.field_8EC == -1 )
        return 4;

    NC_STACK_yparobo *robo = dynamic_cast<NC_STACK_yparobo *>(_userRobo);

    int a4 = robo->getROBO_battVehicle();

    if ( _updateMessage.energy > a4 )
        return 2;


    if ( !yw_MouseFindCreationPoint(winp) )
        return 1;

    if ( NetRules() && !_levelUnitLimitType && _levelUnitLimit <= _countUnitsPerOwner[_userRobo->_owner] )
        return 3;

    return 0;
}

int NC_STACK_ypaworld::UserActBuildCheck()
{
    if ( !(_guiActFlags & 0x10) || bzda.field_8F4 == -1 )
        return 1; // NO with no tip

    NC_STACK_yparobo *robo = dynamic_cast<NC_STACK_yparobo *>(_userRobo);

    int a4 = robo->getROBO_battVehicle();

    if ( _updateMessage.energy > a4 )
        return 6; // TIP_NOENERGY

    if ( _cellOnMouse->owner && _cellOnMouse->owner != _userRobo->_owner )
        return 2; // TIP_NOTOWN

    Common::Point cellDist = _cellOnMouse->CellId.AbsDistance( _userRobo->_cellId );

    if ( cellDist.IsNull() )
        return 3; // TIP_BUILD_TOOCLOSE

    if ( cellDist.x > 1 || cellDist.y > 1 )
        return 4; // TIP_BUILD_TOOFAR

    if ( _cellOnMouse->PurposeType == cellArea::PT_CONSTRUCTING ||
         (!_allowMultiBuildLevel && IsAnyBuildingProcess(_playerOwner)) )
        return 5; // TIP_BUILD_INPROC

    if ( _cellOnMouse->PurposeType == cellArea::PT_TECHUPGRADE || 
         _cellOnMouse->PurposeType == cellArea::PT_GATECLOSED || 
         _cellOnMouse->PurposeType == cellArea::PT_GATEOPENED || 
         _cellOnMouse->PurposeType == cellArea::PT_STOUDSON || 
         (_cellOnMouse->PurposeType == cellArea::PT_TECHDEACTIVE && NetRules()) )
        return 1; // NO with no tip

    return 0; // Can build
}


int NC_STACK_ypaworld::ypaworld_func64__sub21__sub3()
{
    if ( !(_guiActFlags & 0x10) )
        return 6;

    if ( CoopFlyOn() )
    {
        // it flies: free and anywhere, as a move order of the units (25-11). Not seen: nothing of what there is
        // there (an enemy station...) can be known from here. CoopFlyTop keeps it over whatever there is and
        // CoopFlyTo inside the map
        _updateMessage.energy = 0;

        if ( (_cellMouseIsectPos.XZ() - _userRobo->_position.XZ()).length() < 100.0 )
            return 4;

        if ( _cellOnMouse->IsCanSee(_userRobo->_owner) )
        {
            if ( _cellOnMouse->PurposeType == cellArea::PT_CONSTRUCTING )
                return 6;

            for ( NC_STACK_ypabact* &unit : _cellOnMouse->unitsList )
            {
                if ( unit->_bact_type == BACT_TYPES_ROBO && unit->_status != BACT_STATUS_DEAD && unit->_owner != _userRobo->_owner )
                    return 5;
            }
        }

        return 0;
    }

    if ( !_cellOnMouse->IsCanSee(_userRobo->_owner) )
        return 3;

    if ( _cellOnMouse->PurposeType == cellArea::PT_CONSTRUCTING )
        return 6;

    float v5 = _cellMouseIsectPos.x - _userRobo->_position.x;
    float v6 = _cellMouseIsectPos.y - _userRobo->_position.y;
    float v8 = _cellMouseIsectPos.z - _userRobo->_position.z;

    float v15 = sqrt(POW2(v5) + POW2(v6) + POW2(v8));

    if ( v15 < 100.0 )
        return 4;

    int v18 = 0;

    if ( _cellOnMouse->PurposeType != cellArea::PT_GATEOPENED && (_cellOnMouse->PurposeType != cellArea::PT_POWERSTATION || _cellOnMouse->owner != _userRobo->_owner) )
    {
        v18 = (POW2(v15) / 230.4);
    }

    NC_STACK_yparobo *robo = dynamic_cast<NC_STACK_yparobo *>(_userRobo);

    int a4 = robo->getROBO_battBeam();

    _updateMessage.energy = v18;

    if ( v18 > a4 )
        return 1;

    for ( NC_STACK_ypabact* &v11 : _cellOnMouse->unitsList )
    {
        if ( v11->_bact_type == BACT_TYPES_ROBO && v11->_status != BACT_STATUS_DEAD && v11->_owner != _userRobo->_owner )
            return 5;
    }

    float v20 = 100000.0;
    float v19 = -100000.0;

    ypaworld_arg136 arg136;
    arg136.vect.x = 0;
    arg136.vect.y = 50000.0;
    arg136.vect.z = 0;
    arg136.flags = 0;

    for (int j = -3; j <= 3; j++)
    {
        for (int i = -3; i <= 3; i++)
        {
            arg136.stPos.y = -25000.0;
            arg136.stPos.x = _cellMouseIsectPos.x - j * 57.14285714285715;
            arg136.stPos.z = _cellMouseIsectPos.z - i * 57.14285714285715;

            ypaworld_func136(&arg136);

            if ( arg136.isect )
            {
                if ( arg136.isectPos.y < v20 )
                    v20 = arg136.isectPos.y;

                if ( arg136.isectPos.y > v19 )
                    v19 = arg136.isectPos.y;
            }
        }
    }

    if ( abs(v19 - v20) > 800 )
        return 2;

    if ( _cellMouseIsectPos.x < 1500.0 || _cellMouseIsectPos.z > -1500.0 || _cellMouseIsectPos.x > _mapLength.x - 1500.0 || _cellMouseIsectPos.z < 1500.0 - _mapLength.y )
        return 2;

    _cellMouseIsectPos.y = v20 - _userRobo->_height;
    return 0;
}

int NC_STACK_ypaworld::ypaworld_func64__sub21__sub4(TInputState *arg, int a3)
{
    if ( !_makingWaypointsMode && arg->Buttons.Is(4) )
    {
        _makingWaypointsMode = true;
        _waypointCount = 0;
        return a3;
    }

    if ( _makingWaypointsMode && !(arg->Buttons.Is(4)) )
    {
        _makingWaypointsMode = false;
        return a3;
    }

    if ( _makingWaypointsMode   &&   a3 == World::DOACTION_2 &&   arg->ClickInf.flag & TClickBoxInf::FLAG_LM_DOWN )
    {
        if ( _waypointCount )
        {
            if ( (_firstWaypointPosition.XZ() - _cellMouseIsectPos.XZ()).length() < 100.0 )
            {
                _waypointCount++;
                return World::DOACTION_WP_CYCLE;
            }

            _waypointCount++;

            return World::DOACTION_WP_ADD;
        }
        else
        {
            _firstWaypointPosition = _cellMouseIsectPos;

            _waypointCount++;

            return World::DOACTION_WP_BEGIN;
        }
    }

    return a3;
}

bool NC_STACK_ypaworld::ypaworld_func64__sub21__sub6(TClickBoxInf *winp)
{
    if ( winp->flag & TClickBoxInf::FLAG_DBL_CLICK
            && _bactPrevClicked
            && Common::ABS(winp->move.ScreenPos.x - _prevMousePos.x) < 4
            && Common::ABS(winp->move.ScreenPos.y - _prevMousePos.y) < 4 )
    {
        _prevMousePos = Common::Point();

        _bactOnMouse = _bactPrevClicked;
        _bactPrevClicked = NULL;

        _guiActFlags |= 0x20;

        return true;
    }
    else
    {
        if ( (winp->flag & TClickBoxInf::FLAG_LM_DOWN)   &&   _guiActFlags & 0x20   &&   _userRobo->_owner == _bactOnMouse->_owner )
        {
            _bactPrevClicked = _bactOnMouse;
            _prevMousePos = winp->move.ScreenPos;
        }
        else if ( winp->flag & TClickBoxInf::FLAG_LM_DOWN )
        {
            if ( !(_guiActFlags & 0x20) )
            {
                _bactPrevClicked = NULL;
                _prevMousePos = Common::Point();
            }
        }
    }
    return false;
}


void NC_STACK_ypaworld::ypaworld_func64__sub21__sub1__sub0(TInputState *arg)
{
    _guiActFlags = 0;

    TClickBoxInf *winp = &arg->ClickInf;

    if ( arg->ClickInf.flag & TClickBoxInf::FLAG_OK )
    {
        if ( winp->selected_btn )
        {
            _guiActFlags |= 4;

            if ( winp->selected_btn == &robo_map )
            {
                if ( winp->selected_btnID == 17 )
                    _guiActFlags |= 8;
            }
            else if ( winp->selected_btn == &squadron_manager )
            {
                if ( winp->selected_btnID >= 8 && (int32_t)(squadron_manager.firstShownEntries + winp->selected_btnID - 8) < squadron_manager.numEntries )
                    _guiActFlags |= 0x40;
            }
        }

        if ( bzda.field_1D0 == 8 )
            _guiActFlags |= 2;
        else if ( bzda.field_1D0 == 1 || bzda.field_1D0 == 2 || bzda.field_1D0 == 4 || bzda.field_1D0 == 16 || bzda.field_1D0 == 32 )
            _guiActFlags |= 0x83;
    }
}

void NC_STACK_ypaworld::yw_MAP_MouseSelect(TClickBoxInf *winp)
{
    int v23 = winp->move.BtnPos.x + robo_map.field_1D8 / robo_map.field_1E0 - (robo_map.field_1F8 / 2);
    int v24 = winp->move.BtnPos.y - (robo_map.field_1DC / robo_map.field_1E4) - (robo_map.field_1FC / 2);

    // COOP 07-12 (GitHub issue #2): middle click on the map = ping for the other players
    if ( (winp->flag & TClickBoxInf::FLAG_MM_DOWN) && _isCoop && _isNetGame )
        CoopPing((float)v23 * robo_map.field_1E0, -((float)v24 * robo_map.field_1E4));

    int v9 = robo_map.field_1EE + 2;

    Common::Point pt( v23 >> v9, v24 >> v9);

    if ( IsGamePlaySector( pt ) )
    {
        cellArea &cell = _cells( pt );

        if ( _guiActFlags & 1 )
        {
            _cellOnMouse = &cell;
            _guiActFlags |= 0x10;
            _cellMouseIsectPos.x = (float)v23 * robo_map.field_1E0 + 0.5;
            _cellMouseIsectPos.y = cell.height;
            _cellMouseIsectPos.z = -((float)v24 * robo_map.field_1E4 + 0.75);
        }

        if ( _guiActFlags & 2 && !(bzda.field_1D0 & 0x30) && cell.IsCanSee(_userRobo->_owner) )
        {

            int v16 = 0;

            while ( v16 < 2 )
            {
                for( NC_STACK_ypabact* &v17 : cell.unitsList )
                {
                    if ( (v16 != 1 || v17->_owner != _userRobo->_owner) && (v16 || v17->_owner == _userRobo->_owner) )
                    {
                        if ( v17->_status != BACT_STATUS_CREATE && v17->_status != BACT_STATUS_DEAD && v17->_status != BACT_STATUS_BEAM && v17->_bact_type != BACT_TYPES_MISSLE )
                        {
                            int v19 = v17->_position.x / robo_map.field_1E0;
                            int v20 = v17->_position.z / robo_map.field_1E4;

                            if ( abs(v19 - v23) <= 8 && abs(-v20 - v24) <= 8 )
                            {
                                _guiActFlags |= 0x20;

                                _bactOnMouse = v17;
                                _guiActFlags &= ~0x10;

                                v16 = 2;
                                break;
                            }
                        }
                    }
                }

                v16++;
            }
        }
    }
}

void NC_STACK_ypaworld::yw_SMAN_MouseSelect(TClickBoxInf *winp)
{
    if ( _guiActFlags & 2 )
    {
        int v3 = winp->selected_btnID - 8;

        NC_STACK_ypabact *v4 = sub_4C7B0C(v3, winp->move.BtnPos.x);

        if ( v4 )
        {
            if ( v4->_status != BACT_STATUS_CREATE && v4->_status != BACT_STATUS_DEAD && v4->_status != BACT_STATUS_BEAM )
            {
                _bactOnMouse = v4;
                _guiActFlags |= 0x20;
            }
        }
        else
        {
            v4 = squadron_manager.squads[v3];

            if ( v4 )
            {
                if ( v4->_status == BACT_STATUS_CREATE || v4->_status == BACT_STATUS_BEAM || v4->_status == BACT_STATUS_DEAD )
                    v4 = NULL;

                if ( v4 )
                {
                    _bactOnMouse = v4;
                    _guiActFlags |= 0x20;
                }
            }
        }
    }
}

void NC_STACK_ypaworld::ypaworld_func64__sub21__sub1__sub3__sub0(TClickBoxInf *winp)
{
    float v3 = (float)(winp->move.ScreenPos.x - (_screenSize.x / 2)) / (float)(_screenSize.x / 2);
    float v4 = (float)(winp->move.ScreenPos.y - (_screenSize.y / 2)) / (float)(_screenSize.y / 2);

    mat3x3 corrected = _viewerRotation;
    GFX::Engine.matrixAspectCorrection(corrected, true);

    float v16 = corrected.m00 * v3 + corrected.m10 * v4 + corrected.m20;
    float v17 = corrected.m01 * v3 + corrected.m11 * v4 + corrected.m21;
    float v18 = corrected.m02 * v3 + corrected.m12 * v4 + corrected.m22;

    float v14 = sqrt(POW2(v16) + POW2(v17) + POW2(v18));

    _mouseVector.x = v16 / v14;
    _mouseVector.y = v17 / v14;
    _mouseVector.z = v18 / v14;
}

// COOP tests: UA_TESTPICK=1: every 5 s, the mouse ray towards each unit from 500 on, as yw_3D_MouseSelect does it, with
// the limit of the original and with the present one: how many are hit
static void yw_TestPick(NC_STACK_ypaworld *yw)
{
    static const bool on = SDL_getenv("UA_TESTPICK") != NULL;
    static uint32_t last = 0;
    if ( !on || SDL_GetTicks() - last < 5000 )
        return;
    last = SDL_GetTicks();
    int hits[2] = {0, 0}, farHits = 0;
    float farthest = 0.0;
    for ( const cellArea &cell : yw->_cells )
    {
        for ( NC_STACK_ypabact *u : cell.unitsList )
        {
            const vec3d d = u->_position - yw->_viewerPosition;
            const float len = d.length();
            if ( u == yw->_viewerBact || len < 500.0 || u->_bact_type == BACT_TYPES_MISSLE )
                continue;
            for (int k = 0; k < 2; k++)
            {
                yw_arg150 a;
                a.field_24 = NULL;
                a.pos = yw->_viewerPosition;
                a.field_18 = d / len * (k ? yw->ViewPickLimit() : (float)yw->_normalVizLimit);
                a.unit = yw->_viewerBact;
                ypaworld_arg136 g;
                g.stPos = a.pos;
                g.vect = a.field_18;
                g.flags = 0;
                yw->ypaworld_func149(&g);
                yw->ypaworld_func150(&a);
                const bool hit = a.field_24 == u && (!g.isect || (g.isectPos - yw->_viewerPosition).length() > a.field_28);
                hits[k] += hit;
                if ( k && hit )
                {
                    farHits += len > yw->_normalVizLimit;
                    farthest = std::max(farthest, len);
                }
            }
        }
    }
    ypa_log_out("PICK limit %.0f (original %d): units hit %d, with the original limit %d; beyond it %d, farthest %.0f\n",
                yw->ViewPickLimit(), (int)yw->_normalVizLimit, hits[1], hits[0], farHits, farthest);
}

void NC_STACK_ypaworld::yw_3D_MouseSelect(TClickBoxInf *winp)
{
    ypaworld_func64__sub21__sub1__sub3__sub0(winp);

    yw_arg150 arg150;
    arg150.field_24 = NULL;
    arg150.pos = _viewerPosition;
    arg150.field_18 = _mouseVector * ViewPickLimit(); // COOP: as far as it is seen (was _normalVizLimit)
    arg150.unit = _viewerBact;

    ypaworld_arg136 arg149;
    arg149.stPos = arg150.pos;
    arg149.vect = arg150.field_18;
    arg149.flags = 0;

    ypaworld_func149(&arg149);

    ypaworld_func150(&arg150);

    float v27 = 0, v28 = 0;  // COOP: initialized (read uninitialized on some paths: garbage at -O0 too)

    if ( arg149.isect )
    {
        _guiActFlags |= 0x10;

        _mouseSelDistance = (arg149.isectPos - _viewerPosition).length();

        v27 = _mouseSelDistance;
    }

    if ( arg150.field_24 )
    {
        _guiActFlags |= 0x20;

        _mouseSelDistance = arg150.field_28;

        v28 = _mouseSelDistance;
    }

    if ( (_guiActFlags & 0x30) == 0x30 )
    {
        if ( v27 >= v28 )
        {
            _mouseSelDistance = v28;
            _guiActFlags &= ~0x10;
        }
        else
        {
            _mouseSelDistance = v27;
            _guiActFlags &= ~0x20;
        }
    }

    if ( _guiActFlags & 0x10 )
    {
        Common::Point tmp = World::PositionToSectorID(arg149.isectPos);

        _cellOnMouse = &_cells(tmp);
        _cellMouseIsectPos = arg149.isectPos;
    }

    if ( _guiActFlags & 0x20 )
    {
        int v20 = 0;

        if ( arg150.field_24->_status == BACT_STATUS_CREATE || arg150.field_24->_status == BACT_STATUS_DEAD || arg150.field_24->_status == BACT_STATUS_BEAM || arg150.field_24->_bact_type == BACT_TYPES_MISSLE )
            v20 = 1;

        if ( v20 )
            _guiActFlags &= ~0x20;
        else
            _bactOnMouse = arg150.field_24;
    }
}


void NC_STACK_ypaworld::yw_MouseSelect(TInputState *arg)
{
    ypaworld_func64__sub21__sub1__sub0(arg);

    if ( _guiActFlags & 4 )
    {
        if ( _guiActFlags & 8 )
        {
            yw_MAP_MouseSelect(&arg->ClickInf);
        }
        else if ( _guiActFlags & 0x40 )
        {
            yw_SMAN_MouseSelect(&arg->ClickInf);
        }
    }
    else
    {
        yw_3D_MouseSelect(&arg->ClickInf);
    }
}

void NC_STACK_ypaworld::ypaworld_func64__sub21__sub7()
{
    _updateMessage.energy = 0;

    if ( bzda.field_1D0 == 2 || bzda.field_1D0 == 4 )
    {
        if ( bzda.field_8EC != -1 )
        {
            _updateMessage.energy = dround(sub_4498F4() * (2 * _vhclProtos[bzda.field_2DC[bzda.field_8EC]].energy));
        }
    }
    else if ( bzda.field_1D0 == 16 && bzda.field_8F4 != -1 )
    {
        _updateMessage.energy = dround(sub_4498F4() * _buildProtos[bzda.field_3DC[bzda.field_8F4]].Energy);
    }
}

int sub_4D3C80(NC_STACK_ypaworld *yw)
{
    if ( !yw->_bactOnMouse )
        return 0;

    if ( yw->_bactOnMouse == yw->_userRobo )
        return 0;

    NC_STACK_ypabact *a4 = yw->_bactOnMouse;

    if ( !yw->_bactOnMouse || !yw->_bactOnMouse->_parent )
        return 0;

    if ( yw->_bactOnMouse->_parent != yw->_bactOnMouse->_host_station )
        a4 = yw->_bactOnMouse->_parent;

    if ( !a4 )
        return 0;
    
    yw->_bactOnMouse = a4;
    return 1;
}

void NC_STACK_ypaworld::ypaworld_func64__sub21__sub5(int arg)
{
    switch ( arg )
    {
    case World::DOACTION_8:
        if ( _bactOnMouse->_bact_type != BACT_TYPES_GUN && _bactOnMouse != _userRobo )
        {
            if ( sub_4D3C80(this) )
            {
                _activeCmdrID = _bactOnMouse->_commandID;
                sub_4C40AC();
            }
        }

        if ( _userRobo != _bactOnMouse )
            bzda.field_1D0 = bzda.field_1CC & 1;
        else
            bzda.field_1D0 = bzda.field_1CC & 0x20;
        break;

    case World::DOACTION_2:
        if (_activeCmdrRemapIndex >= 0)
        {
            _updateMessage.user_action = World::DOACTION_2;
            _updateMessage.selectBact = _cmdrsRemap[_activeCmdrRemapIndex];

            if ( _guiActFlags & 0x10 )
            {
                _updateMessage.target_Sect = _cellOnMouse;
                _updateMessage.target_point = _cellMouseIsectPos;
                _updateMessage.target_Bact = NULL;
            }
            else
            {
                _updateMessage.target_Sect = 0;
                _updateMessage.target_Bact = _bactOnMouse;
            }

            bzda.field_1D0 = bzda.field_1CC & 1;
        }
        break;

    case World::DOACTION_WP_BEGIN:
    case World::DOACTION_WP_ADD:
    case World::DOACTION_WP_CYCLE:
        if (_activeCmdrRemapIndex >= 0)
        {
            _updateMessage.user_action = arg;
            _updateMessage.selectBact = _cmdrsRemap[_activeCmdrRemapIndex];

            if ( _guiActFlags & 0x30 )
            {
                _updateMessage.target_Sect = _cellOnMouse;
                _updateMessage.target_point = _cellMouseIsectPos;
                _updateMessage.target_Bact = NULL;
            }
        }
        break;

    case World::DOACTION_ADD_UNIT1:
        _updateMessage.user_action = World::DOACTION_ADD_UNIT1;
        _updateMessage.protoID = bzda.field_2DC[bzda.field_8EC];
        _updateMessage.target_point = _mouseVector * _mouseSelDistance + _viewerPosition;

        bzda.field_1D0 = 4;

        _activeCmdrRemapIndex = -1;
        _activeCmdrID = 0;

        if ( _coopCopilot )
        {
            _coopSquadsPending++;
            _coopSquadsUntil = SDL_GetTicks() + 5000; // (2 s were too few with a lost packet: the list closed before it came)
        }
        break;

    case World::DOACTION_ADD_UNIT2:
        if (_activeCmdrRemapIndex >= 0)
        {
            _updateMessage.user_action = World::DOACTION_ADD_UNIT2;
            _updateMessage.selectBact = _cmdrsRemap[_activeCmdrRemapIndex];

            _updateMessage.protoID = bzda.field_2DC[bzda.field_8EC];
            _updateMessage.target_point = _mouseVector * _mouseSelDistance + _viewerPosition;
        }
        break;

    case World::DOACTION_5:
        sb_0x4c66f8(this, _bactOnMouse, _viewerBact);

        if ( _bactOnMouse->_bact_type != BACT_TYPES_GUN && _bactOnMouse != _userRobo )
        {
            if ( sub_4D3C80(this) )
            {
                _activeCmdrID = _bactOnMouse->_commandID;
                sub_4C40AC();
            }
        }
        break;

    case World::DOACTION_6:
        _updateMessage.user_action = World::DOACTION_6;
        _updateMessage.protoID = bzda.field_3DC[bzda.field_8F4];
        _updateMessage.target_Sect = _cellOnMouse;
        _updateMessage.target_point = _cellMouseIsectPos;
        _updateMessage.target_Bact = NULL;
        bzda.field_1D0 = bzda.field_1CC & 1;
        break;

    case World::DOACTION_10:
        _updateMessage.user_action = World::DOACTION_10;
        _updateMessage.target_Sect = _cellOnMouse;
        _updateMessage.target_point = _cellMouseIsectPos;
        _updateMessage.target_Bact = NULL;
        bzda.field_1D0 = 1;
        break;

    case World::DOACTION_19:
        if ( _coopCopilot ) // COOP: the copilot cannot drive units yet
        {
            if ( _GameShell )
                SFXEngine::SFXe.startSound(&_GameShell->samples1_info, World::SOUND_ID_ERROR);
            break;
        }

        _viewerBact->setBACT_viewer(false);
        _viewerBact->setBACT_inputting(false);
        _bactOnMouse->setBACT_viewer(true);
        break;

    default:
        return;
    }
}


void yw_testTakeGems(NC_STACK_ypaworld *yw); // tests (yw_game.cpp)

void NC_STACK_ypaworld::ypaworld_func64__sub21(TInputState *arg)
{
    if ( _userRobo && (arg->ClickInf.flag & TClickBoxInf::FLAG_OK) && _viewerBact )
    {
        yw_MouseSelect(arg);
        ypaworld_func64__sub21__sub7();

        // UA_TESTCOPCREATE=1 (copilot, 2 = without the waiting): clicks of the create list without the
        // mouse: a new squad, 3 more units as soon as one is selected, and again every 3 s
        if ( _coopCopilot && SDL_getenv("UA_TESTCOPCREATE") && _userRobo && bzda.field_8E8 > 0 )
        {
            static uint32_t next = SDL_GetTicks() + 20000;
            static int added = 3;
            uint32_t now = SDL_GetTicks();
            int act = World::DOACTION_0;
            if ( added >= 3 )
            {
                if ( (int32_t)(now - next) >= 0 )
                {
                    act = World::DOACTION_ADD_UNIT1;
                    added = 0;
                    next = now + 3000;
                }
            }
            else if ( bzda.field_1D0 == 4 && _activeCmdrRemapIndex >= 0 )
            {
                act = World::DOACTION_ADD_UNIT2;
                added++;
            }
            if ( act != World::DOACTION_0 )
            {
                if ( bzda.field_8EC == -1 )
                    bzda.field_8EC = 0;
                ypaworld_func64__sub21__sub5(act);
                _updateMessage.target_point = _userRobo->_position + vec3d(200.0, 0.0, 200.0);
            }
        }

        // UA_TESTFLY=<x>,<y>;<x>,<y>... : this machine orders the Host Station (as a click does) to those sectors, the
        // next one 4 s after it stops at the last one. Either machine logs where its station is, twice a second.
        // UA_TESTFLY=sweep: the four corners and the centre, the station never dies, a STAT line for each flight
        // (how close to the ground, how long almost stopped, energy lost) and the game closes at the end
        if ( const char *fly = SDL_getenv("UA_TESTFLY") )
        {
            static const bool sweep = !strcmp(fly, "sweep");
            static std::string list = sweep ? std::string() : fly; // (the buffer of SDL_getenv is used again)
            static size_t pos = 0;
            static uint32_t next = _timeStamp + 8000, nextLog = 0;
            static int flights = 0, startMs = 0, slowMs = 0, lastMs = 0, lost = 0, lastEnergy = 0;
            static float minClear = 0.0, startDist = 0.0, maxStep = 0.0;
            static vec3d lastPos;
            static bool was = false;
            const uint32_t now = _timeStamp;
            NC_STACK_yparobo *r = dynamic_cast<NC_STACK_yparobo *>(_userRobo);
            if ( sweep && list.empty() )
            {
                const int X = _mapSize.x - 2, Y = _mapSize.y - 2;
                list = fmt::sprintf("1,1;%d,%d;1,%d;%d,1;%d,%d", X, Y, Y, X, _mapSize.x / 2, _mapSize.y / 2);
            }
            // which sectors the order would be allowed on, as if the mouse were on their centre
            static bool checked = false;
            if ( r && !checked && SDL_getenv("UA_TESTFLYCHECK") )
            {
                checked = true;
                const int flags = _guiActFlags, en = _updateMessage.energy;
                cellArea *onMouse = _cellOnMouse;
                const vec3d isect = _cellMouseIsectPos;
                int res[2][8] = {};
                for ( cellArea &c : _cells )
                {
                    if ( !IsGamePlaySector(c.CellId) )
                        continue;
                    _guiActFlags |= 0x10;
                    _cellOnMouse = &c;
                    _cellMouseIsectPos = vec3d(c.CenterPos.x, c.height, c.CenterPos.z);
                    res[c.IsCanSee(r->_owner) ? 1 : 0][ypaworld_func64__sub21__sub3() & 7]++;
                }
                for ( int s = 0; s < 2; s++ )
                    ypa_log_out("TESTFLYCHECK: flies %d, %s: ok %d, 1 energy %d, 2 jagged %d, 3 unknown %d, 4 near %d, 5 station %d, 6 no %d\n", (int)CoopFlyOn(), s ? "seen" : "not seen",
                                res[s][0], res[s][1], res[s][2], res[s][3], res[s][4], res[s][5], res[s][6]);
                _guiActFlags = flags;
                _updateMessage.energy = en;
                _cellOnMouse = onMouse;
                _cellMouseIsectPos = isect;
            }
            if ( r && now >= nextLog )
            {
                nextLog = now + 500;
                ypa_log_out("TESTFLY: %d %.0f %.0f %.0f flying %d spd %.0f cell %d,%d owner %d energy %d %d %d cam %.0f %.0f %.0f\n", _timeStamp, r->_position.x, r->_position.y, r->_position.z,
                            r->_coopFlying, r->_fly_dir_length * 6.0, r->_cellId.x, r->_cellId.y, r->_pSector ? r->_pSector->owner : -1, r->_energy, r->getROBO_battVehicle(), r->getROBO_battBeam(),
                            _viewerBact->_position.x, _viewerBact->_position.y, _viewerBact->_position.z);
                std::string dirs;
                for ( World::TRoboGun &rg : r->GetGuns() )
                    if ( NC_STACK_ypagun *g = dynamic_cast<NC_STACK_ypagun *>(rg.gun_obj) )
                        dirs += fmt::sprintf(" %d/%d%s", (int)(atan2(g->_gunBasis.x, g->_gunBasis.z) * 57.29578), (int)(atan2(g->_rotation.m20, g->_rotation.m22) * 57.29578), g == _userUnit ? "*" : "");
                ypa_log_out("TESTYAW: %d yaw %.1f view %.1f userview %.1f len %.4f guns%s\n", _timeStamp, atan2(r->_rotation.m20, r->_rotation.m22) * 57.29578,
                            atan2(r->_viewer_rotation.m20, r->_viewer_rotation.m22) * 57.29578, atan2(_viewerBact->_viewer_rotation.m20, _viewerBact->_viewer_rotation.m22) * 57.29578, r->_rotation.AxisZ().length(), dirs.c_str());
            }
            // UA_TESTFILLMODE=<n>: the station's fill mode (1 life, 4 build, 8 reserve; 8 = life and build locked)
            if ( r && SDL_getenv("UA_TESTFILLMODE") && r->getROBO_fillMode() != atoi(SDL_getenv("UA_TESTFILLMODE")) )
                r->setROBO_fillMode(atoi(SDL_getenv("UA_TESTFILLMODE")));
            if ( r && sweep )
            {
                if ( lastEnergy > r->_energy )
                    lost += lastEnergy - r->_energy;
                r->_energy = r->_energy_max;
                lastEnergy = r->_energy;
            }
            if ( r && r->_coopFlying )
            {
                ypaworld_arg136 ray;
                ray.stPos = vec3d(r->_position.x, -25000.0, r->_position.z);
                ray.vect = vec3d(0.0, 50000.0, 0.0);
                ray.flags = 0;
                ypaworld_func136(&ray);
                const float clear = ray.isect ? ray.isectPos.y - r->_position.y : 9999.0;
                if ( !was )
                {
                    startMs = lastMs = now;
                    startDist = (r->_coopFlyTarget.XZ() - r->_position.XZ()).length();
                    slowMs = lost = 0;
                    minClear = 9999.0;
                    maxStep = 0.0;
                }
                else
                {
                    if ( (int)now - startMs > 6000 && r->_fly_dir_length * 6.0 < 40.0 && (r->_coopFlyTarget.XZ() - r->_position.XZ()).length() > 60.0 )
                        slowMs += now - lastMs;
                    maxStep = std::max(maxStep, (float)(r->_position - lastPos).length());
                    if ( (int)now - startMs > 10000 ) // (the level may start it inside a hill)
                        minClear = std::min(minClear, clear);
                }
                static uint32_t lowNext = 0;
                if ( clear < 120.0 && (int)now - startMs > 10000 && now >= lowNext )
                {
                    lowNext = now + 200;
                    ypa_log_out("TESTFLY: LOW %.0f at %.0f %.0f %.0f ground %.0f, base %.0f want %.0f vy %.0f, spd %.0f limit %.0f, cell %d,%d purpose %d sector height %.0f\n", clear, r->_position.x, r->_position.y, r->_position.z,
                                ray.isectPos.y, r->_roboYPos, r->_coopFlyWantY, r->_coopFlyVelY, r->_fly_dir_length * 6.0, r->_coopFlyMaxSpd, r->_cellId.x, r->_cellId.y, (int)r->_pSector->PurposeType, r->_pSector->height);
                }
                lastMs = now;
                lastPos = r->_position;
            }
            else if ( r && was )
            {
                flights++;
                ypa_log_out("TESTFLY: STAT level %d flight %d dist %.0f ms %d minclear %.0f slow %d lost %d%% maxstep %.0f height %.0f off %.0f\n", _levelInfo.LevelID, flights, startDist, (int)now - startMs, minClear, slowMs,
                            r->_energy_max ? (int)(100LL * lost / r->_energy_max) : 0, maxStep, r->_height, (r->_coopFlyTarget.XZ() - r->_position.XZ()).length());
            }
            was = r && r->_coopFlying;
            if ( sweep && pos >= list.size() && !was && now >= next )
            {
                ypa_log_out("TESTFLY: END level %d\n", _levelInfo.LevelID);
                std::_Exit(0);
            }
            // an order <x>,<y>@<ms> goes <ms> after the one before it, even in flight (26-11: going back while it flies)
            static uint32_t lastOrder = 0;
            int atMs = -1;
            {
                const size_t end = std::min(list.find(';', pos), list.size());
                const size_t at = list.find('@', pos);
                if ( pos < list.size() && at < end )
                    atMs = atoi(list.c_str() + at + 1);
            }
            if ( r && r->_coopFlying && atMs < 0 )
                next = std::max(next, now + 4000);
            else if ( r && pos < list.size() && (atMs >= 0 ? now >= lastOrder + atMs : now >= next) )
            {
                int sx = 0, sy = 0;
                lastOrder = now;
                if ( sscanf(list.c_str() + pos, "%d,%d", &sx, &sy) == 2 && IsSector({sx, sy}) )
                {
                    cellArea *cell = &_cells(sx, sy);
                    _updateMessage.user_action = World::DOACTION_10;
                    _updateMessage.target_Sect = cell;
                    _updateMessage.target_point = vec3d(cell->CenterPos.x, cell->height, cell->CenterPos.z);
                    _updateMessage.target_Bact = NULL;
                    _updateMessage.energy = 0;
                    ypa_log_out("TESTFLY: order to %d,%d\n", sx, sy);
                }
                pos = list.find(';', pos);
                pos = (pos == std::string::npos) ? list.size() : pos + 1;
                next = now + 4000;
            }
        }

        // UA_TESTSTGUN=<n>: from 20 s this machine is in the n-th gun of its station (0..) and fires it every 700 ms;
        // the log says how far the gun is from its place in the station
        if ( const char *sg = SDL_getenv("UA_TESTSTGUN") )
        {
            static const int which = atoi(sg);
            static NC_STACK_ypabact *mine = NULL;
            static uint32_t sgNext = 0;
            static const uint32_t sgT0 = _timeStamp;
            static int shots = 0;
            static float offMax = 0.0;
            NC_STACK_yparobo *r = dynamic_cast<NC_STACK_yparobo *>(_userRobo);
            if ( r && !mine && _timeStamp - sgT0 > 20000 )
            {
                int k = 0;
                for ( NC_STACK_ypabact *g : _userRobo->GetKidList() )
                {
                    NC_STACK_ypagun *gun = dynamic_cast<NC_STACK_ypagun *>(g);
                    if ( gun && gun->IsRoboGun() && g->CoopAlive() && k++ == which && !CoopTakenByOther(g) && _userUnit )
                    {
                        _userUnit->setBACT_viewer(false);
                        _userUnit->setBACT_inputting(false);
                        g->setBACT_viewer(true);
                        g->setBACT_inputting(true);
                        mine = g;
                        ypa_log_out("TESTSTGUN: into %x, weapon %d\n", g->_gid, g->_weapon);
                        break;
                    }
                }
            }
            if ( r && mine && _userUnit == mine && mine->CoopAlive() )
            {
                float best = 100000.0;
                for ( World::TRoboGun &rg : r->GetGuns() )
                {
                    const vec3d at = r->_position + r->_rotation.Transpose().Transform(rg.pos);
                    best = std::min(best, (float)(at - mine->_position).length());
                }
                offMax = std::max(offMax, best);
                if ( _timeStamp >= sgNext )
                {
                    sgNext = _timeStamp + 700;
                    bact_arg79 a79;
                    a79.direction = mine->_rotation.AxisZ();
                    a79.tgType = BACT_TGT_TYPE_DRCT;
                    a79.tgt_pos = a79.direction;
                    a79.weapon = mine->_weapon;
                    a79.g_time = mine->_clock;
                    a79.start_point = mine->_fire_pos;
                    a79.flags = 1 | 2;
                    const size_t ok = mine->LaunchMissile(&a79);
                    shots += ok ? 1 : 0;
                    ypa_log_out("TESTSTGUN: shot %d, off its place %.0f (max %.0f), flying %d, coopDrive %d, cam off %.0f\n", shots, best, offMax, r->_coopFlying, (int)mine->_coopDrive,
                                (_viewerBact->_position - mine->_position).length());
                }
            }
            else if ( mine && _userUnit != mine && _timeStamp >= sgNext )
            {
                sgNext = _timeStamp + 5000;
                ypa_log_out("TESTSTGUN: not in the gun any more (in %x, gun alive %d)\n", _userUnit ? _userUnit->_gid : 0, mine->CoopAlive());
            }
        }

        // UA_TESTWINREAL=<ms> (host, instead of UA_TESTWIN): the level is won by the real way. At <ms> every enemy
        // station dies; 4 s later the gate that opens a closed level (as UA_TESTCAMPAIGN wants) gets its sector and
        // its key sectors (CellSetNewOwner, every second until it opens), up to 3 of our squads are put on the gate
        // sector with a move order there, and once it is open the station teleports onto it as a click does: it
        // beams out with the units that are on the gate (buddies). 90 s without the end: logged as FAILED and won
        // as UA_TESTWIN does
        static const int winRealMs = SDL_getenv("UA_TESTWINREAL") ? atoi(SDL_getenv("UA_TESTWINREAL")) : 0;
        if ( winRealMs && !_coopCopilot && _levelInfo.State == TLevelInfo::STATE_PLAYING && !_levelInfo.Gates.empty() )
        {
            static uint32_t frames = 0, t0 = 0, tPhase = 0, tOwn = 0;
            static int phase = 0, gate = 0;
            static std::vector<NC_STACK_ypabact *> moved;
            if ( _framesElapsed < frames || !t0 )
            {
                phase = 0;
                gate = 0;
                t0 = _timeStamp ? _timeStamp : 1;
                moved.clear();
            }
            frames = _framesElapsed;
            const int t = _timeStamp - t0;
            const TMapGate *g = (gate < (int)_levelInfo.Gates.size()) ? &_levelInfo.Gates[gate] : NULL;
            auto gatePos = [&](const TMapGate &gg, float dx, float dz)
            {
                return vec3d((gg.CellId.x + 0.5f) * World::CVSectorLength + dx, gg.PCell->height, -(gg.CellId.y + 0.5f) * World::CVSectorLength + dz);
            };
            auto putOn = [&](NC_STACK_ypabact *u, vec3d p)
            {
                const bool air = u->_bact_type == BACT_TYPES_FLYER || u->_bact_type == BACT_TYPES_UFO;
                bact_arg80 a;
                a.pos = p;
                a.pos.y = p.y - (air ? 400.0f : 100.0f);
                a.field_C = 0;
                u->SetPosition(&a);
            };

            if ( phase == 0 && t > winRealMs )
            {
                int killed = 0;
                for ( NC_STACK_ypabact *bct : _unitsList )
                {
                    if ( bct->_bact_type == BACT_TYPES_ROBO && bct->_owner != _userRobo->_owner && bct->_status != BACT_STATUS_DEAD
                         && !(bct->_status_flg & (BACT_STFLAG_DEATH1 | BACT_STFLAG_DEATH2)) )
                    {
                        bact_arg84 kill;
                        kill.energy = -100000000;
                        kill.unit = _userRobo;
                        bct->ModifyEnergy(&kill);
                        killed++;
                    }
                }
                bool found = false;
                std::string gl;
                for ( size_t gi = 0; gi < _levelInfo.Gates.size(); gi++ )
                {
                    gl += fmt::sprintf(" [%d:", (int)gi);
                    for ( int lvl : _levelInfo.Gates[gi].PassToLevels )
                    {
                        gl += fmt::sprintf(" %d", lvl);
                        if ( !found && lvl > 0 && lvl < (int)_globalMapRegions.MapRegions.size() && _globalMapRegions.MapRegions[lvl].Status == TMapRegionInfo::STATUS_DISABLED )
                        {
                            found = true;
                            gate = gi;
                        }
                    }
                    gl += fmt::sprintf(", %d keys]", (int)_levelInfo.Gates[gi].KeySectors.size());
                }
                yw_testTakeGems(this); // UA_TESTGEMS: by the real activation (yw_ActivateWunderstein)
                ypa_log_out("TESTWINREAL: level %d, %d enemy stations killed at %d ms; gates:%s -> gate %d\n", _levelInfo.LevelID, killed, t, gl.c_str(), gate);
                phase = 1;
                tPhase = t;
                tOwn = 0;
            }
            else if ( phase == 1 && g && t > (int)tPhase + 4000 )
            {
                std::vector<NC_STACK_ypabact *> squads;
                for ( NC_STACK_ypabact *c : _userRobo->GetKidList() )
                    if ( c->_bact_type != BACT_TYPES_GUN && c->_status != BACT_STATUS_DEAD && !(c->_status_flg & BACT_STFLAG_DEATH1) )
                        squads.push_back(c);
                if ( moved.size() < 3 && moved.size() < squads.size() ) // one squad per frame (one order per frame)
                {
                    NC_STACK_ypabact *c = squads[moved.size()];
                    const float off = ((int)moved.size() - 1) * 350.0f;
                    putOn(c, gatePos(*g, off, 300.0f));
                    int n = 1;
                    for ( NC_STACK_ypabact *u : c->GetKidList() )
                    {
                        putOn(u, gatePos(*g, off + (n % 3 - 1) * 110.0f, 300.0f - (n / 3) * 110.0f));
                        n++;
                    }
                    ypa_log_out("TESTWINREAL: squad %x (%d units, type %d) put on the gate %d,%d\n", c->_gid, n, c->_vehicleID, g->CellId.x, g->CellId.y);
                    moved.push_back(c);
                    _updateMessage.user_action = World::DOACTION_2;
                    _updateMessage.selectBact = c;
                    _updateMessage.target_Sect = g->PCell;
                    _updateMessage.target_point = gatePos(*g, off, 300.0f);
                    _updateMessage.target_Bact = NULL;
                }
                else if ( g->PCell->PurposeType == cellArea::PT_GATEOPENED )
                {
                    int units = 0, energ = 0;
                    for ( NC_STACK_ypabact *u : g->PCell->unitsList )
                        if ( u->_owner == _userRobo->_owner && u->_status != BACT_STATUS_DEAD && u->_bact_type != BACT_TYPES_ROBO
                             && u->_bact_type != BACT_TYPES_MISSLE && u->_bact_type != BACT_TYPES_GUN )
                        {
                            units++;
                            energ += (u->_energy_max + 99) / 100;
                        }
                    ypa_log_out("TESTWINREAL: gate %d open at %d ms; on it %d units (beam energy %d of %d: %s); the station teleports\n",
                                gate, t, units, energ, _beamEnergyCapacity, energ <= _beamEnergyCapacity ? "all should travel" : "not all fit");
                    if ( !SDL_getenv("UA_TESTFLY") ) // (with UA_TESTFLY the gate only opens)
                        _updateMessage.user_action = World::DOACTION_10;
                    _updateMessage.target_Sect = g->PCell;
                    _updateMessage.target_point = gatePos(*g, 0, 0);
                    _updateMessage.target_Bact = NULL;
                    phase = 2;
                    tPhase = t;
                }
                if ( phase == 1 && (!tOwn || t > (int)tOwn + 1000) )
                {
                    tOwn = t;
                    if ( g->PCell->owner != _userRobo->_owner )
                        CellSetNewOwner(g->PCell, NULL, _userRobo->_owner);
                    for ( const TMapKeySector &ks : g->KeySectors )
                        if ( ks.PCell && ks.PCell->owner != _userRobo->_owner )
                            CellSetNewOwner(ks.PCell, NULL, _userRobo->_owner);
                }
            }
            else if ( phase == 2 && g && t > (int)tPhase + 12000 && _userRobo->_pSector != g->PCell )
            {
                ypa_log_out("TESTWINREAL: the station is still not on the gate, teleport again\n");
                if ( !SDL_getenv("UA_TESTFLY") ) // (with UA_TESTFLY the gate only opens)
                    _updateMessage.user_action = World::DOACTION_10;
                _updateMessage.target_Sect = g->PCell;
                _updateMessage.target_point = gatePos(*g, 0, 0);
                _updateMessage.target_Bact = NULL;
                tPhase = t;
            }
            if ( phase >= 1 && phase < 9 && t > winRealMs + 90000 )
            {
                ypa_log_out("TESTWINREAL: FAILED, level %d not over 90 s later (phase %d, gate %d %s); won as UA_TESTWIN\n", _levelInfo.LevelID, phase, gate,
                            g && g->PCell->PurposeType == cellArea::PT_GATEOPENED ? "open" : "closed");
                phase = 9;
                if ( !CoopRequestEnd(TLevelInfo::STATE_COMPLETED, gate) )
                {
                    _levelInfo.GateCompleteID = gate;
                    _levelInfo.State = TLevelInfo::STATE_COMPLETED;
                }
            }
        }

        // UA_TESTCHAOS=<ms> (both players at once): every <ms> an order by the same way as the clicks: new squad with
        // two more units, add to any squad, move a squad, move the station, waypoints, a unit to another squad or to
        // a squad of its own. The station never runs out of energy
        static const int chaosMs = SDL_getenv("UA_TESTCHAOS") ? atoi(SDL_getenv("UA_TESTCHAOS")) : 0;
        if ( chaosMs && _userRobo && bzda.field_8E8 > 0 )
        {
            static uint32_t chaosNext = SDL_GetTicks() + 12000;
            static uint32_t chaosRnd = SDL_GetTicks() * 2654435761u + (_coopCopilot ? 77 : 13);
            static int chaosAdds = 0;
            static uint32_t chaosAddsUntil = 0;
            auto rnd = [&](uint32_t n) { chaosRnd = chaosRnd * 1664525u + 1013904223u; return (chaosRnd >> 8) % n; };
            const uint32_t now = SDL_GetTicks();

            if ( !_coopCopilot )
            {
                _userRobo->_energy = _userRobo->_energy_max;
                if ( NC_STACK_yparobo *r = dynamic_cast<NC_STACK_yparobo *>(_userRobo) )
                    r->setROBO_battVehicle(_userRobo->_energy_max); // the battery new units come from (08-11)
            }

            std::vector<NC_STACK_ypabact *> squads;
            for ( NC_STACK_ypabact *c : _userRobo->GetKidList() )
                if ( c->_bact_type != BACT_TYPES_GUN && c->_status != BACT_STATUS_DEAD )
                    squads.push_back(c);

            cellArea *cell = NULL;
            vec3d cellPos;
            {
                const int cx = 1 + rnd(std::max(1, _mapSize.x - 2)), cy = 1 + rnd(std::max(1, _mapSize.y - 2));
                cell = &_cells(cx, cy);
                cellPos = vec3d((cx + 0.5f) * World::CVSectorLength, cell->height, -(cy + 0.5f) * World::CVSectorLength);
            }

            if ( chaosAdds > 0 )
            {
                // the units that follow a new squad go into that squad, as soon as it is chosen
                if ( bzda.field_1D0 == 4 && _activeCmdrRemapIndex >= 0 )
                {
                    NC_STACK_ypabact *into = _cmdrsRemap[_activeCmdrRemapIndex];
                    ypa_log_out("TESTCHAOS: add after new into %x\n", into->_gid);
                    if ( bzda.field_8EC == -1 )
                        bzda.field_8EC = 0;
                    ypaworld_func64__sub21__sub5(World::DOACTION_ADD_UNIT2);
                    _updateMessage.target_point = _userRobo->_position + vec3d(200.0, 0.0, 200.0);
                    chaosAdds--;
                }
                else if ( (int32_t)(now - chaosAddsUntil) >= 0 )
                {
                    ypa_log_out("TESTCHAOS: squad not chosen in time (1D0 %x 1CC %x cmdr %x idx %d list %d user %x view %x)\n", bzda.field_1D0, bzda.field_1CC, _activeCmdrID, _activeCmdrRemapIndex, (int)_cmdrsRemap.size(), _userUnit ? _userUnit->_gid : 0, _viewerBact ? _viewerBact->_gid : 0);
                    chaosAdds = 0;
                }
            }
            else if ( (int32_t)(now - chaosNext) >= 0 )
            {
                chaosNext = now + chaosMs / 2 + rnd(chaosMs);
                NC_STACK_ypabact *a = squads.empty() ? NULL : squads[rnd(squads.size())];
                NC_STACK_ypabact *b = squads.empty() ? NULL : squads[rnd(squads.size())];
                int what = rnd(10);
                if ( (what == 0 && !(bzda.field_1CC & 2)) || (what == 1 && !(bzda.field_1CC & 4)) ) // as the buttons: closed in a unit, or with nothing to add to
                    what = 2;
                ypa_log_out("TESTCHAOS: action %d, %d squads\n", what, (int)squads.size());
                if ( bzda.field_8EC == -1 )
                    bzda.field_8EC = 0;

                switch ( what )
                {
                case 0: // new squad
                    ypaworld_func64__sub21__sub5(World::DOACTION_ADD_UNIT1);
                    _updateMessage.target_point = _userRobo->_position + vec3d(200.0, 0.0, 200.0);
                    chaosAdds = 2;
                    chaosAddsUntil = now + 8000;
                    break;

                case 1: // more units in any squad
                    if ( a )
                    {
                        _activeCmdrID = a->_commandID;
                        sub_4C40AC();
                        if ( _activeCmdrRemapIndex >= 0 )
                        {
                            ypaworld_func64__sub21__sub5(World::DOACTION_ADD_UNIT2);
                            _updateMessage.target_point = _userRobo->_position + vec3d(200.0, 0.0, 200.0);
                        }
                    }
                    break;

                case 2: // move a squad
                case 3:
                    if ( a )
                    {
                        _updateMessage.user_action = World::DOACTION_2;
                        _updateMessage.selectBact = a;
                        _updateMessage.target_Sect = cell;
                        _updateMessage.target_point = cellPos;
                        _updateMessage.target_Bact = NULL;
                    }
                    break;

                case 7: // in and out of the units, as the two players do: also the one the other is in
                case 8:
                    if ( _userUnit && _userUnit != _userRobo )
                    {
                        ypa_log_out("TESTCHAOS: back to the station from %x\n", _userUnit->_gid);
                        _userUnit->setBACT_viewer(false);
                        _userUnit->setBACT_inputting(false);
                        _userRobo->setBACT_viewer(true);
                        _userRobo->setBACT_inputting(true);
                    }
                    else if ( _userUnit && SDL_getenv("UA_TESTSTEAL") && rnd(3) && [&]() -> bool {
                        // UA_TESTSTEAL=1: tries to get into the unit ANOTHER player is in. By the click (must be
                        // refused here) or, a copilot one time in two, forced past that check (the host must deny)
                        NC_STACK_ypabact *taken = NULL;
                        for ( NC_STACK_ypabact *c : squads )
                        {
                            if ( CoopTakenByOther(c) )
                                taken = c;
                            for ( NC_STACK_ypabact *k : c->GetKidList() )
                                if ( k->_status != BACT_STATUS_DEAD && CoopTakenByOther(k) )
                                    taken = k;
                        }
                        if ( !taken )
                            return false;
                        if ( _coopCopilot && rnd(2) )
                        {
                            ypa_log_out("TESTSTEAL: forced into taken %x\n", taken->_gid);
                            _userUnit->setBACT_viewer(false);
                            _userUnit->setBACT_inputting(false);
                            taken->setBACT_viewer(true);
                            taken->setBACT_inputting(true);
                        }
                        else
                        {
                            sb_0x4c66f8(this, taken, _userUnit);
                            ypa_log_out("TESTSTEAL: click on taken %x: %s\n", taken->_gid, _userUnit == taken ? "ENTERED (BAD)" : "refused");
                        }
                        return true;
                    }() )
                    {
                    }
                    else if ( a && !CoopTakenByOther(a) && _userUnit ) // (as a click does: sb_0x4c66f8)
                    {
                        ypa_log_out("TESTCHAOS: into %x\n", a->_gid);
                        _userUnit->setBACT_viewer(false);
                        _userUnit->setBACT_inputting(false);
                        a->setBACT_viewer(true);
                        a->setBACT_inputting(true);
                    }
                    break;

                case 4: // move the station
                    _updateMessage.user_action = World::DOACTION_10;
                    _updateMessage.target_Sect = cell;
                    _updateMessage.target_point = cellPos;
                    _updateMessage.target_Bact = NULL;
                    break;

                case 5: // waypoints of a squad
                    if ( a )
                    {
                        _updateMessage.user_action = World::DOACTION_WP_BEGIN;
                        _updateMessage.selectBact = a;
                        _updateMessage.target_Sect = cell;
                        _updateMessage.target_point = cellPos;
                        _updateMessage.target_Bact = NULL;
                    }
                    break;

                case 9: // build next to the station, as a click with the build list open (08-11)
                {
                    ypaworld_func64__sub17(this);
                    if ( bzda.field_8E4 <= 0 )
                    {
                        ypa_log_out("TESTCHAOS: build: nothing to build\n");
                        break;
                    }
                    cellArea *oldMouse = _cellOnMouse;
                    const int oldSel = bzda.field_8F4, old1D0 = bzda.field_1D0;
                    const Common::Point rc = _userRobo->_cellId;
                    int why = -1;
                    for ( int tries = 0; tries < 8 && why != 0; tries++ )
                    {
                        const int bx = rc.x + (int)rnd(3) - 1, by = rc.y + (int)rnd(3) - 1;
                        if ( bx < 1 || by < 1 || bx >= _mapSize.x - 1 || by >= _mapSize.y - 1 )
                            continue;
                        _cellOnMouse = &_cells(bx, by);
                        bzda.field_8F4 = rnd(bzda.field_8E4);
                        bzda.field_1D0 = 16;
                        ypaworld_func64__sub21__sub7();
                        const int oldAct = _guiActFlags;
                        _guiActFlags |= 0x10; // the build list open
                        why = UserActBuildCheck();
                        _guiActFlags = oldAct;
                        if ( why == 6 && _coopCopilot ) // the copilot's copy of the energy is not refilled by the test: the host checks it
                            why = 0;
                    }
                    if ( why == 0 )
                    {
                        ypa_log_out("TESTCHAOS: build %d at %d,%d energy %d\n", (int)bzda.field_3DC[bzda.field_8F4], _cellOnMouse->CellId.x, _cellOnMouse->CellId.y, _updateMessage.energy);
                        _updateMessage.user_action = World::DOACTION_6;
                        _updateMessage.protoID = bzda.field_3DC[bzda.field_8F4];
                        _updateMessage.target_Sect = _cellOnMouse;
                        _updateMessage.target_point = _cellOnMouse->CenterPos;
                        _updateMessage.target_point.y = _cellOnMouse->height;
                        _updateMessage.target_Bact = NULL;
                    }
                    else
                        ypa_log_out("TESTCHAOS: build: no place (%d)\n", why);
                    _cellOnMouse = oldMouse;
                    bzda.field_8F4 = oldSel;
                    bzda.field_1D0 = old1D0;
                    break;
                }

                default: // a unit changes squad, or a squad of its own
                    if ( a && b && a != b && !b->GetKidList().empty() )
                    {
                        NC_STACK_ypabact *moved = b->GetKidList().front();
                        bact_arg109 reorg;
                        if ( rnd(2) )
                        {
                            reorg.field_0 = 4;
                            reorg.field_4 = moved;
                            CoopReorganize(a, &reorg);
                        }
                        else
                        {
                            reorg.field_0 = 3;
                            reorg.field_4 = NULL;
                            CoopReorganize(moved, &reorg);
                        }
                    }
                    break;
                }
            }
        }

        int tooltip = 0;
        int mousePointer = 0;
        int doAction = World::DOACTION_0;

        if ( _mouseGrabbed )
        {
            mousePointer = -1;
        }
        else if ( _guiDragDefaultMouse || ((_guiActFlags & 4) && !(_guiActFlags & 0x48)) )
        {
            mousePointer = 0;
        }
        else if ( robo_map.field_1E8 & 0x200 )
        {
            mousePointer = 2;
        }
        else
        {

            mousePointer = 1;
            doAction = World::DOACTION_0;

            if ( bzda.field_1D0 == 1 )
            {
                if ( !(_guiActFlags & 0x10) )
                {
                    if ( (_guiActFlags & 0x20) )
                    {
                        if ( _userRobo->_owner == _bactOnMouse->_owner )
                        {
                            doAction = World::DOACTION_8;
                            mousePointer = 2;
                            tooltip = Locale::TIP_DO_SELECT;
                        }
                        else if ( _activeCmdrRemapIndex != -1 )
                        {
                            doAction = World::DOACTION_2;
                            mousePointer = 3;
                            tooltip = Locale::TIP_DO_ATKVHCL;
                        }
                    }
                }
                else if ( _activeCmdrRemapIndex != -1 )
                {
                    if ( _userRobo->_owner == _cellOnMouse->owner && _cellOnMouse->IsCanSee(_userRobo->_owner) )
                    {
                        doAction = World::DOACTION_2;
                        mousePointer = 4;
                        tooltip = Locale::TIP_DO_MOVE;
                    }
                    else
                    {
                        doAction = World::DOACTION_2;
                        tooltip = Locale::TIP_DO_ATKSECTOR;
                        mousePointer = 3;
                    }
                }
            }
            else if ( bzda.field_1D0 == 2 )
            {
                if ( !(_guiActFlags & 8) )
                {
                    if ( (_guiActFlags & 0x20) && _userRobo->_owner == _bactOnMouse->_owner )
                    {
                        doAction = World::DOACTION_8;
                        mousePointer = 2;
                        tooltip = Locale::TIP_DO_SELECT;
                    }
                    else
                    {
                        switch ( sb_0x4d3d44(&arg->ClickInf) )
                        {
                        case 0:
                            doAction = World::DOACTION_ADD_UNIT1;
                            mousePointer = 6;
                            tooltip = Locale::TIP_DO_NEWSQUAD;
                            break;

                        case 1:
                            tooltip = Locale::TIP_ERR_NOROOM;
                            break;

                        case 2:
                            tooltip = Locale::TIP_ERR_NOENERGY;
                            break;

                        case 3:
                            tooltip = Locale::TIP_UNITLIMIT;
                            break;

                        default:
                            break;
                        }
                    }
                }
                else if ( _activeCmdrRemapIndex != -1 )
                {
                    if ( !(_guiActFlags & 0x10) )
                    {
                        if ( _guiActFlags & 0x20 )
                        {
                            if ( _userRobo->_owner == _bactOnMouse->_owner )
                            {
                                doAction = World::DOACTION_8;
                                mousePointer = 2;
                                tooltip = Locale::TIP_DO_SELECT;
                            }
                            else
                            {
                                doAction = World::DOACTION_2;
                                mousePointer = 3;
                                tooltip = Locale::TIP_DO_ATKVHCL;
                            }
                        }
                    }
                    else if ( _userRobo->_owner == _cellOnMouse->owner && _cellOnMouse->IsCanSee(_userRobo->_owner) )
                    {
                        doAction = World::DOACTION_2;
                        mousePointer = 4;
                        tooltip = Locale::TIP_DO_MOVE;
                    }
                    else
                    {
                        doAction = World::DOACTION_2;
                        mousePointer = 3;
                        tooltip = Locale::TIP_DO_ATKSECTOR;
                    }
                }
            }
            else if ( bzda.field_1D0 == 4 )
            {
                if ( !(_guiActFlags & 8) )
                {
                    if ( (_guiActFlags & 0x20) && _userRobo->_owner == _bactOnMouse->_owner )
                    {
                        doAction = World::DOACTION_8;
                        mousePointer = 2;
                        tooltip = Locale::TIP_DO_SELECT;
                    }
                    else if ( _activeCmdrRemapIndex != -1 )
                    {
                        switch ( sb_0x4d3d44(&arg->ClickInf) )
                        {
                        case 0:
                            doAction = World::DOACTION_ADD_UNIT2;
                            mousePointer = 7;
                            tooltip = Locale::TIP_DO_ADDSQUAD;
                            break;

                        case 1:
                            tooltip = Locale::TIP_ERR_NOROOM;
                            break;

                        case 2:
                            tooltip = Locale::TIP_ERR_NOENERGY;
                            break;

                        case 3:
                            tooltip = Locale::TIP_UNITLIMIT;
                            break;

                        default:
                            break;
                        }
                    }
                }
                else if ( _activeCmdrRemapIndex != -1 )
                {

                    if ( !(_guiActFlags & 0x10) )
                    {
                        if ( _guiActFlags & 0x20 )
                        {
                            if ( _userRobo->_owner == _bactOnMouse->_owner )
                            {
                                doAction = World::DOACTION_8;
                                mousePointer = 2;
                                tooltip = Locale::TIP_DO_SELECT;
                            }
                            else
                            {
                                doAction = World::DOACTION_2;
                                mousePointer = 3;
                                tooltip = Locale::TIP_DO_ATKVHCL;
                            }
                        }
                    }
                    else if ( _userRobo->_owner == _cellOnMouse->owner && _cellOnMouse->IsCanSee(_userRobo->_owner) )
                    {
                        doAction = World::DOACTION_2;
                        mousePointer = 4;
                        tooltip = Locale::TIP_DO_MOVE;
                    }
                    else
                    {
                        doAction = World::DOACTION_2;
                        mousePointer = 3;
                        tooltip = Locale::TIP_DO_ATKSECTOR;
                    }
                }
            }
            else if (bzda.field_1D0 == 8 )
            {
                if ( _guiActFlags & 0x20 )
                {
                    if ( arg->KbdLastDown == Input::KC_F7 && (arg->ClickInf.flag & TClickBoxInf::FLAG_RM_HOLD) )
                    {
                        doAction = World::DOACTION_19;
                        mousePointer = 8;
                    }
                    else if ( _userRobo->_owner == _bactOnMouse->_owner )
                    {
                        doAction = World::DOACTION_5;
                        mousePointer = 8;
                        tooltip = Locale::TIP_DO_CONTROL;
                    }
                }
            }
            else if ( bzda.field_1D0 == 16 )
            {
                if ( _guiActFlags & 0x20 )
                {
                    if ( _userRobo->_owner == _bactOnMouse->_owner )
                    {
                        doAction = World::DOACTION_8;
                        mousePointer = 2;
                        tooltip = Locale::TIP_DO_SELECT;
                    }
                    else
                    {
                        doAction = World::DOACTION_2;
                        mousePointer = 3;
                        tooltip = Locale::TIP_DO_ATKVHCL;
                    }
                }
                else
                {
                    const int why = UserActBuildCheck();
                    // COOP: why a sector cannot be built on, once per sector and answer (19-11: no icon nor text on
                    // a sector with no owner, built on it after taking it)
                    static int s_buildWhy = -1;
                    static const cellArea *s_buildCell = NULL;
                    if ( why != s_buildWhy || _cellOnMouse != s_buildCell )
                    {
                        s_buildWhy = why;
                        s_buildCell = _cellOnMouse;
                        if ( why != 0 && _cellOnMouse )
                            log_netlog("BUILD: no (%d) at %d,%d: owner %d (mine %d), purpose %d, station at %d,%d, energy %d of %d, building %d\n", why,
                                       _cellOnMouse->CellId.x, _cellOnMouse->CellId.y, (int)_cellOnMouse->owner, (int)_userRobo->_owner,
                                       (int)_cellOnMouse->PurposeType, _userRobo->_cellId.x, _userRobo->_cellId.y, _updateMessage.energy,
                                       dynamic_cast<NC_STACK_yparobo *>(_userRobo) ? dynamic_cast<NC_STACK_yparobo *>(_userRobo)->getROBO_battVehicle() : -1,
                                       (int)IsAnyBuildingProcess(_playerOwner));
                    }
                    switch ( why )
                    {
                    case 0:
                        doAction = World::DOACTION_6;
                        mousePointer = 10;
                        tooltip = Locale::TIP_DO_BUILD;
                        break;

                    case 6:
                        tooltip = Locale::TIP_ERR_NOENERGY;
                        break;

                    case 2:
                        tooltip = Locale::TIP_ERR_NOTOWNED;
                        break;

                    case 3:
                        tooltip = Locale::TIP_ERR_BUILD_TOOCLOSE;
                        break;

                    case 4:
                        tooltip = Locale::TIP_ERR_BUILD_TOOFAR;
                        break;

                    case 5:
                        tooltip = Locale::TIP_ERR_BUILD_INPROC;
                        break;

                    default:
                        break;
                    }
                }
            }
            else if ( bzda.field_1D0 == 32 )
            {
                if ( _guiActFlags & 0x20 )
                {
                    if ( _userRobo->_owner == _bactOnMouse->_owner )
                    {
                        doAction = World::DOACTION_8;
                        mousePointer = 2;
                        tooltip = Locale::TIP_DO_SELECT;
                    }
                    else
                    {
                        doAction = World::DOACTION_2;
                        mousePointer = 3;
                        tooltip = Locale::TIP_DO_ATKVHCL;
                    }
                }
                else
                {
                    switch ( ypaworld_func64__sub21__sub3() )
                    {
                    case 0:
                        doAction = World::DOACTION_10;
                        mousePointer = 9; // COOP: the station cursor also when it flies (goto is the plain arrow in Remastered)
                        tooltip = CoopFlyOn() ? (int)TIP_COOP_FLYTO : (int)Locale::TIP_DO_TELEPORT;
                        break;

                    case 5:
                        tooltip = Locale::TIP_ERR_UNITSINSECTOR;
                        break;

                    case 1:
                        tooltip = Locale::TIP_ERR_NOENERGY;
                        break;

                    case 2:
                        tooltip = Locale::TIP_ERR_SECTORJAGGY;
                        break;

                    case 3:
                        tooltip = Locale::TIP_ERR_LOCUNKNOWN;
                        break;

                    default:
                        break;
                    }
                }
            }

            _doAction = ypaworld_func64__sub21__sub4(arg, doAction);
            int v18 = _doAction;

            if ( ypaworld_func64__sub21__sub6(&arg->ClickInf) )
            {
                v18 = World::DOACTION_5;
                mousePointer = 8;
                arg->ClickInf.flag |= TClickBoxInf::FLAG_LM_DOWN;
            }

            if ( arg->ClickInf.flag & TClickBoxInf::FLAG_LM_DOWN )
                ypaworld_func64__sub21__sub5(v18);

            if ( (arg->ClickInf.flag & TClickBoxInf::FLAG_LM_HOLD) && v18 != World::DOACTION_0 )
                mousePointer = 0;
        }

        if ( _mouseCursorHidden )
            mousePointer = -1;

        GFX::displ_arg263 v19;

        if ( mousePointer == -1 )
            v19.bitm = NULL;
        else if (_mousePointers[mousePointer])
            v19.bitm = _mousePointers[mousePointer]->GetBitmap();

        switch ( mousePointer )
        {
        case 0:
            v19.pointer_id = 1;
            break;

        case 1:
            v19.pointer_id = 2;
            break;

        case 2:
            v19.pointer_id = 3;
            break;

        case 3:
            v19.pointer_id = 4;
            break;

        case 4:
            v19.pointer_id = 5;
            break;

        case 5:
            v19.pointer_id = 6;
            break;

        case 6:
            v19.pointer_id = 7;
            break;

        case 7:
            v19.pointer_id = 8;
            break;

        case 8:
            v19.pointer_id = 9;
            break;

        case 9:
            v19.pointer_id = 10;
            break;

        case 10:
            v19.pointer_id = 11;
            break;

        default:
            v19.pointer_id = 0;
            break;
        }

        if ( squadron_manager.field_2A8 & 1 )
            v19.pointer_id = 1;

        GFX::Engine.SetCursor(v19.pointer_id, 0);

        if ( tooltip )
            SetShowingTooltip(tooltip);
    }
}



void NC_STACK_ypaworld::ypaworld_func64__sub1(TInputState *inpt)
{
    //Precompute input
    TClickBoxInf *winp = &inpt->ClickInf;

    inpt->Buttons.UnSet(31);

    int v38 = 0;

    if ( _timeStamp - _vehicleTakenControlTimestamp < 500 )
        inpt->Buttons.UnSet(0);

    if ( _timeStamp - _vehicleTakenControlTimestamp > 5000 )
        _invulnerable = 0;

    if ( _shellConfIsParsed )
    {
        if ( _preferences & World::PREF_JOYDISABLE )
            v38 = 1;
    }

    _fireBtnDownHappen = false;

    if ( inpt->Buttons.Is(0) )
    {
        if ( !_fireBtnIsDown )
            _fireBtnDownHappen = true;

        _fireBtnIsDown = true;
    }
    else
    {
        _fireBtnIsDown = false;
    }

    if ( _userUnit->_status == BACT_STATUS_DEAD )
    {
        _mouseGrabbed = false;
    }
    else if ( winp->flag & TClickBoxInf::FLAG_RM_DOWN )
    {
        if ( _mouseGrabbed
                || winp->selected_btn == &robo_map
                || winp->selected_btn == &bzda
                || winp->selected_btn == &squadron_manager
                || (!(bzda.field_1D0 & 1) && _activeCmdrRemapIndex != -1) )
        {
            if ( _mouseGrabbed )
            {
                _mouseGrabbed = false;
            }
            else
            {
                if ( winp->selected_btn != &robo_map && winp->selected_btn != &bzda && !(bzda.field_1D0 & 1) )
                    bzda.field_1D0 = bzda.field_1CC & 1;
            }
        }
        else
        {
            _mouseGrabbed = true;

            Input::Engine.ResetSlider(10);
            Input::Engine.ResetSlider(11);
        }
    }

    if ( gui_lstvw.IsOpen() )
        inpt->Sliders[1] = 0;

    // COOP: invert the vertical axis (keyboard 1, mouse 11, joystick 13) in everything that does not
    // go on the ground: planes, turrets and the station itself. Here 1 still only has
    // the keyboard (mouse and joystick are added later, already inverted)
    if ( _userUnit->_bact_type != BACT_TYPES_TANK && _userUnit->_bact_type != BACT_TYPES_CAR )
    {
        if ( _preferences & World::PREF_INVERTY )
        {
            inpt->Sliders[1] = -inpt->Sliders[1];
            inpt->Sliders[11] = -inpt->Sliders[11];
            inpt->Sliders[13] = -inpt->Sliders[13];
        }
    }

    if ( _mouseGrabbed ) // If grabbed mouse
    {
        // Piu-piu mazafaka
        winp->selected_btnID = -1;
        winp->flag &= ~(TClickBoxInf::FLAG_BTN_DOWN | TClickBoxInf::FLAG_BTN_HOLD | TClickBoxInf::FLAG_BTN_UP);

        inpt->Sliders[0] += inpt->Sliders[10];
        inpt->Sliders[1] += inpt->Sliders[11];
        inpt->Sliders[3] += inpt->Sliders[10];
        inpt->Sliders[5] -= inpt->Sliders[11] * 1.5;

        if ( winp->flag & TClickBoxInf::FLAG_LM_HOLD )
            inpt->Buttons.Set(0);

        if ( winp->flag & TClickBoxInf::FLAG_MM_HOLD )
            inpt->Buttons.Set(3);

        SetShowingTooltip(Locale::TIP_MOUSECAPTURED);
    }

    if ( !v38 )
    {
        int v13 = _userUnit->_bact_type == BACT_TYPES_TANK || _userUnit->_bact_type == BACT_TYPES_CAR;
        int v34 = _userUnit->_bact_type == BACT_TYPES_ROBO;

        if ( !_framesElapsed )
        {
            _oldJoyX = inpt->Sliders[12];
            _oldJoyY = inpt->Sliders[13];
            _oldJoyZ = inpt->Sliders[14];
            _oldJoyHatX = inpt->Sliders[15];
            _oldJoyHatY = inpt->Sliders[16];
        }

        int v45 = fabs(_oldJoyX - inpt->Sliders[12]) >= 0.05;
        int v44 = fabs(_oldJoyY - inpt->Sliders[13]) >= 0.05;
        int v46 = fabs(_oldJoyZ - inpt->Sliders[14]) >= 0.05;
        int v43 = fabs(_oldJoyHatX - inpt->Sliders[15]) >= 0.05;
        int v47 = fabs(_oldJoyHatY - inpt->Sliders[16]) >= 0.05;

        if ( v45 || v44 || v46 || v43 || v47)
        {
            _oldJoyX = inpt->Sliders[12];
            _oldJoyY = inpt->Sliders[13];
            _oldJoyZ = inpt->Sliders[14];
            _oldJoyHatX = inpt->Sliders[15];
            _oldJoyHatY = inpt->Sliders[16];
        }

        if ( _joyIgnoreX )
        {
            if ( v45 )
                _joyIgnoreX = 0;
        }
        else
        {
            if ( ( v13 && inpt->Sliders[3] != 0.0 ) || inpt->Sliders[0] != 0.0 )
                _joyIgnoreX = 1;
        }

        if ( _joyIgnoreY )
        {
            if ( v44 || v43 || v47 )
                _joyIgnoreY = 0;
        }
        else
        {
            if ( v13 )
            {
                if ( (_preferences & World::PREF_ALTJOYSTICK ) && inpt->Sliders[5] != 0.0 )
                    _joyIgnoreY = 1;
                else if ( inpt->Sliders[4] != 0.0 )
                    _joyIgnoreY = 1;
            }
            else if ( inpt->Sliders[1] != 0.0 )
                _joyIgnoreY = 1;
        }

        if ( _joyIgnoreZ )
        {
            if ( v46 || v43 || v47 )
                _joyIgnoreZ = 0;
        }
        else
        {
            if ( v13 )
            {
                if ( (_preferences & World::PREF_ALTJOYSTICK) && inpt->Sliders[4] != 0.0 )
                    _joyIgnoreZ = 1;
            }
            else if ( !v34 && inpt->Sliders[2] != 0.0 )
                _joyIgnoreZ = 1;
        }

        if ( inpt->ClickInf.flag & TClickBoxInf::FLAG_BTN_DOWN )
        {
            if ( !(v43 || v44 || v45 || v46 || v47) )
            {
                _joyIgnoreY = 1;
                _joyIgnoreX = 1;
            }
        }

        if ( _joyIgnoreX )
            inpt->Sliders[12] = 0;

        if ( _joyIgnoreY )
            inpt->Sliders[13] = 0;

        if ( _joyIgnoreZ )
            inpt->Sliders[14] = 0;

        if ( !_joyIgnoreX )
        {
            if ( v13 )
                inpt->Sliders[3] += inpt->Sliders[12];
            else
                inpt->Sliders[0] += inpt->Sliders[12];
        }

        if ( !_joyIgnoreY )
        {
            if ( v13 )
            {
                if ( _preferences & World::PREF_ALTJOYSTICK )
                {
                    if ( inpt->Sliders[16] != 0.0 )
                        inpt->Sliders[5] += inpt->Sliders[16];
                    else
                        inpt->Sliders[5] += inpt->Sliders[13] * 2.0;
                }
                else
                {

                    if ( fabs(inpt->Sliders[13]) < 0.3 )
                        inpt->Buttons.Set(3);
                    else
                        inpt->Sliders[4] += -inpt->Sliders[13];

                    inpt->Buttons.Set(31);
                }
            }
            else
            {
                inpt->Sliders[1] += inpt->Sliders[13];
            }
        }

        if ( !_joyIgnoreZ )
        {
            if ( v13 )
            {
                if ( _preferences & World::PREF_ALTJOYSTICK )
                {
                    if ( inpt->Sliders[4] != 0.0 )
                    {
                    }
                    else if ( fabs(inpt->Sliders[14]) < 0.3 )
                    {
                        inpt->Buttons.Set(3);
                    }
                    else
                        inpt->Sliders[4] += inpt->Sliders[14];

                    inpt->Buttons.Set(31);
                }
                else
                {
                    if ( inpt->Sliders[5] == 0.0 )
                        inpt->Sliders[5] += inpt->Sliders[16];
                }
            }
            else
            {
                if ( inpt->Sliders[2] == 0.0 )
                    inpt->Sliders[2] += inpt->Sliders[14];
            }
        }
        if ( inpt->Buttons.Is(16) )
            inpt->Buttons.Set(0);

        if ( inpt->Buttons.Is(17) )
            inpt->Buttons.Set(2);

        if ( inpt->Buttons.Is(18) )
            inpt->Buttons.Set(1);

        if ( inpt->Buttons.Is(19) )
            inpt->Buttons.Set(3);
    }
}


void NC_STACK_ypaworld::GUI_Close()
{
    if ( _guiLoaded )
    {
        ypaworld_func140(&lstvw2);
        ypaworld_func140(&exit_menu);
        ypaworld_func140(&info_log);
        ypaworld_func140(&squadron_manager);
        ypaworld_func140(&robo_map);
        ypaworld_func140(&netgame_wnd);

        sub_4DA874(this);
        sub_46E16C(this);
        sub_4C706C(this);
        sub_4C39A4(this);
        sub_4E1D24();
        sub_4E2B24(this);
        sub_4C8524(this);

        FFeedback_StopAll();

        _mouseCursorHidden = false;
        _guiLoaded = false;
    }
}

void NC_STACK_ypaworld::GuiWinToFront(GuiBase *win)
{
    if ( !(win->flags & GuiBase::FLAG_CLOSED) )
    {
        win->Detach();
        win->Attach(_guiActive);
        Input::Engine.RemClickBox(win);
        Input::Engine.AddClickBoxFront(win);
    }
}

void NC_STACK_ypaworld::GuiWinOpen(GuiBase *win)
{
    if ( win->flags & GuiBase::FLAG_CLOSED )
    {
        win->flags &= ~GuiBase::FLAG_CLOSED;
        Input::Engine.AddClickBoxFront(win);
        _guiDragDefaultMouse = false;
    }
}

void NC_STACK_ypaworld::GuiWinClose(GuiBase *win)
{
    if ( !(win->flags & GuiBase::FLAG_CLOSED) )
    {
        win->flags |= GuiBase::FLAG_CLOSED;
        Input::Engine.RemClickBox(win);
        _guiDragDefaultMouse = false;
    }
}

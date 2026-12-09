#include <atomic>
#include <thread>
#include "../fmtlib/printf.h"
#include <SDL2/SDL_opengl.h>
#include <SDL2/SDL_image.h> // COOP: HD tiles (Remastered)

#if defined(__APPLE__) && defined(__MACH__)
#include <OpenGL/glext.h>
#else
#include <GL/glext.h>
#include <queue>
#include <stack>
#include <map>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include "../log.h"
#include "../env.h"
namespace
{
// COOP (tests): UA_LOADLOG=1 logs what is loaded during play and takes over 0.3 ms (a hitch)
struct LoadTimer
{
    const char *what;
    std::string name;
    uint64_t t0;
    LoadTimer(const char *w, const std::string &n) : what(w), name(n), t0(SDL_GetPerformanceCounter()) {}
    ~LoadTimer()
    {
        static const bool on = SDL_getenv("UA_LOADLOG") != NULL;
        if ( !on )
            return;
        double ms = (SDL_GetPerformanceCounter() - t0) * 1000.0 / SDL_GetPerformanceFrequency();
        if ( ms > 0.3 )
            ypa_log_out("LOADLOG %.2f ms %s %s\n", ms, what, name.c_str());
    }
};
}

#endif

#include "gfx.h"
#include "../utils.h"
#include "common/common.h"
#include "../ini.h"
#include "../gui/root.h"
#include <unordered_set>

// Remaster HD: textures over 256 px get mipmaps down to 256 (GL_TEXTURE_MAX_LEVEL), so neighbouring
// pieces of the atlases do not bleed more than in the original, and anisotropic filtering if available.
static std::unordered_set<GLuint> s_mipTex;
#ifndef GL_TEXTURE_MAX_ANISOTROPY_EXT
#define GL_TEXTURE_MAX_ANISOTROPY_EXT 0x84FE
#define GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT 0x84FF
#endif
#include "../bitmap.h"
#include "../ilbm.h"
#include "../log.h"
#include "../font.h"
#include "inivals.h"
#include "glfuncs.h"
#include "../perfparts.h"

namespace GFX
{   
GFXEngine GFXEngine::Instance;

int GFXEngine::can_srcblend;
int GFXEngine::can_destblend;
int GFXEngine::can_stippling;
uint32_t GFXEngine::FpsMaxTicks = 1000/60;
uint64_t GFXEngine::FpsPeriodUs = 1000000 / 60;
uint64_t GFXEngine::PresentGapUs = 0;

SDL_PixelFormat *GFXEngine::_pixfmt = NULL;
GLint GFXEngine::_glPixfmt, GFXEngine::_glPixtype;
bool GFXEngine::_staticInited = false;

const std::array<vec3d, 8> GFXEngine::_clrEff 
{   vec3d(1.0,  1.0,  1.0)
,   vec3d(1.21, 0.0,  0.29)
,   vec3d(0.13, 0.43, 2.17)
,   vec3d(0.0,  1.60, 1.60)
,   vec3d(1.0,  1.0,  1.0)
,   vec3d(0.57, 0.59, 0.59)
,   vec3d(1.4,  1.08,  1.12)
,   vec3d(0.3,  0.60, 0.7)};

std::vector<TGFXDeviceInfo> GFXEngine::_devices
{
    TGFXDeviceInfo("Opengl", "<primary>")         
};


bool TRenderNode::CompareSolid(TRenderNode *a, TRenderNode *b)
{
    if ( !a->Mesh )
        return true;
    
    if ( !b->Mesh )
        return false;
    
    return a->Tex < b->Tex;
}

bool TRenderNode::CompareTransparent(TRenderNode* a, TRenderNode* b)
{
    return a->Distance > b->Distance;
}

bool TRenderNode::CompareDistance(TRenderNode* a, TRenderNode* b)
{
    return a->Distance < b->Distance;
}

bool TRenderParams::operator==(const TRenderParams &b)
{
    if (Flags != b.Flags)
        return false;

    if (Pbr != b.Pbr)
        return false;

    if (Flags & RFLAGS_DYNAMIC_TEXTURE)
        return TexSource->IsSameRes( b.TexSource );

    return Tex == b.Tex;
}

void GFXEngine::StaticInit()
{
    if (_staticInited)
        return;

    _staticInited = true;
    
    SDL_DisplayMode curr;
    SDL_GetCurrentDisplayMode(0, &curr);
    
    switch(curr.format)
    {
        case SDL_PIXELFORMAT_RGB888:
        case SDL_PIXELFORMAT_ARGB8888:
            _pixfmt = SDL_AllocFormat( SDL_PIXELFORMAT_ARGB8888 );
            _glPixfmt = GL_BGRA;
            _glPixtype = GL_UNSIGNED_BYTE;
            break;
        
        case SDL_PIXELFORMAT_BGR888:
        case SDL_PIXELFORMAT_ABGR8888:
        default:
            _pixfmt = SDL_AllocFormat( SDL_PIXELFORMAT_ABGR8888 );
            _glPixfmt = GL_RGBA;
            _glPixtype = GL_UNSIGNED_BYTE;
            break;
    }
}

GFXEngine::GFXEngine()
{
    for(TileMap *&t : _tiles)
        t = NULL;
    
    for(SDL_Color &c : _palette)
        c = {0, 0, 0, 0};
    
    _forcesoftcursor = 0;
    _field_38 = 0;
    _txt16bit = 0;
    _use_simple_d3d = 0;
    _disable_lowres = 0;
    _export_window_mode = 0;
    _flags = 0;

    _dither = 0;
    _filter = 0;
    _antialias = 0;
    _alpha = 255;
    _zbuf_when_tracy = 0;
    _colorkey = 0;

    _sceneBeginned = 0;

    _corrIW = _corrW = 1.0;
    _corrIH = _corrH = 1.0;

    _solidFont = true;
    
    _setFrustumClip(1.0, 12288.0);
    
    _normClr = vec3d(1.0, 1.0, 1.0);
    _invClr = vec3d(0.0, 0.0, 0.0);
}

std::string read_guid(const std::string &filename)
{
    FSMgr::FileHandle *fil = uaOpenFileAlloc(filename, "r");
    if ( !fil )
        return "";
    
    std::string guid;
    fil->ReadLine(&guid);
    delete fil;
    return guid;
}

bool out_guid_to_file(const std::string &filename, const std::string &name)
{
    FSMgr::FileHandle *fil = uaOpenFileAlloc(filename, "w");
    if ( !fil )
        return false;
    
    fil->puts(name);
    delete fil;
    return true;
}

void out_yes_no_status(const char *filename, int val)
{
    FSMgr::FileHandle *fil = uaOpenFileAlloc(filename, "w");
    if ( fil )
    {
        if ( val )
            fil->puts("yes");
        else
            fil->puts("no");
        delete fil;
    }
}

void GFXEngine::DrawTextEntry(const ScreenText *txt)
{
    if ( _font.ttfFont )
    {
        if ( txt->flag & 0x20 )
        {
            _font.r = txt->p1;
            _font.g = txt->p2;
            _font.b = txt->p3;
        }
        else
        {
            if ( !txt->string.empty() && txt->string[0] == '\x01' )
            {
                // COOP: justified line: its words spread over the width of the box
                std::vector<std::string> words;
                std::string word;
                for (size_t i = 1; i <= txt->string.size(); i++)
                {
                    if ( i == txt->string.size() || txt->string[i] == ' ' )
                    {
                        if ( !word.empty() )
                            words.push_back(word);
                        word.clear();
                    }
                    else
                        word += txt->string[i];
                }

                std::vector<float> widths;
                float sum = 0.0f;
                for (const std::string &w : words)
                {
                    widths.push_back(MenuTextWidth(w));
                    sum += widths.back();
                }

                const float gap = words.size() > 1 ? (txt->p3 - sum) / (words.size() - 1) : 0.0f;
                float x = txt->p1;
                for (size_t i = 0; i < words.size(); i++)
                {
                    ScreenText one;
                    one.string = words[i];
                    one.p1 = (int)floor(x);
                    one.xFine = x - one.p1;
                    one.p2 = txt->p2;
                    one.p3 = (int)ceil(widths[i]) + 4;
                    one.p4 = txt->p4;
                    one.flag = txt->flag & 0x10;
                    DrawTextEntry(&one);
                    x += widths[i] + gap;
                }
            }
            else if (!txt->string.empty())
            {

                int cx = 0, cy = 0;

                if ( txt->flag & 0xE )
                {
                    TTF_SizeUTF8(_font.ttfFont, txt->string.c_str(), &cx, &cy);
                }

                int p1 = txt->p1;
                int p2 = txt->p2;
                int p3 = txt->p3;
                int p4 = txt->p4;

                if ( txt->flag & 8 )
                    p3 = cx * p3 / 100;

                SDL_Rect clipRect;

                clipRect.x = p1;
                clipRect.w = p3 + 4;
                clipRect.h = p4 + 1;
                clipRect.y = p2;

                if ( txt->flag & 2 )
                {
                    if ( txt->flag & 8 )
                    {
                        p1 -= cx;
                        clipRect.x = p1;
                        clipRect.w = p3 + 4;
                    }
                    else
                    {
                        p1 += (p3 - cx);
                    }
                }
                else if ( txt->flag & 4 )
                {
                    if ( txt->flag & 8 )
                    {
                        p1 -= cx / 2;
                        clipRect.x = p1;
                        clipRect.w = p3 + 4;
                    }
                    else
                    {
                        p1 += (p3 - cx) / 2;
                    }
                }

                int v10 = ((p4 - _font.height) / 2) - 2 + p2;
                if ( txt->flag & 0x10 )
                {
                    v10++;
                    p1++;
                }

                // COOP (Remastered): with the HD window skin the text goes on the native layer, on top of
                // the HD backgrounds (the 2D surface is below them). Rendered once and cached.
                if ( (HdSkin || HdText) && LineSurface )
                {
                    float k = 1.0f, ky = 1.0f; // image px per interface px (rendered at native size: sharp)
                    SDL_Surface *img = HudTextImage(txt->string, _font.r, _font.g, _font.b, &k, &ky);
                    if ( img )
                    {
                        float x0 = p1 + 1 + txt->xFine, y0 = v10;
                        if ( !HdSkin && !HdTextTitle )
                        {
                            // COOP (Remastered, menus): the smaller text keeps the alignment of the box of the
                            // small font and its capitals are centred in the row (the -2 above pushes it up)
                            const float tw = img->w / k;
                            if ( txt->flag & 2 )
                                x0 += cx - tw;
                            else if ( txt->flag & 4 )
                                x0 += (cx - tw) / 2.0f;
                            y0 = p2 + p4 / 2.0f - HudTextCapMid() / ky + ((txt->flag & 0x10) ? 1 : 0);
                        }
                        float x1 = x0 + img->w / k, y1 = y0 + img->h / ky;
                        float cx0 = std::max(x0, (float)clipRect.x), cy0 = std::max(y0, (float)clipRect.y);
                        float cx1 = std::min(x1, (float)(clipRect.x + clipRect.w)), cy1 = std::min(y1, (float)(clipRect.y + clipRect.h));
                        if ( cx1 > cx0 && cy1 > cy0 )
                            HudImagePxSub(img, (cx0 - x0) / (x1 - x0), (cy0 - y0) / (y1 - y0), (cx1 - x0) / (x1 - x0), (cy1 - y0) / (y1 - y0),
                                          cx0, cy0, cx1 - cx0, cy1 - cy0);
                    }
                    return;
                }

                SDL_SetClipRect(Screen(), &clipRect);

                SDL_Color clr;
                clr.a = 255;
                clr.r = 0;
                clr.g = 0;
                clr.b = 0;

                SDL_Surface *tmp;

                if (_solidFont)
                {
                    tmp = TTF_RenderUTF8_Solid(_font.ttfFont, txt->string.c_str(), clr);
                    SDL_SetSurfaceBlendMode(tmp, SDL_BLENDMODE_NONE);
                }
                else
                {
                    tmp = TTF_RenderUTF8_Blended(_font.ttfFont, txt->string.c_str(), clr);
                    SDL_SetSurfaceBlendMode(tmp, SDL_BLENDMODE_BLEND);
                }
                
                if (tmp)
                {
                    SDL_Rect want;
                    want.w = tmp->w;
                    want.h = tmp->h;
                    want.x = p1 + 2;
                    want.y = v10 + 1;

                    MarkScreenRect(want);
                    SDL_BlitSurface(tmp, NULL, Screen(), &want);

                    clr.a = 255;
                    clr.r = _font.r;
                    clr.g = _font.g;
                    clr.b = _font.b;

                    if (_solidFont)
                    {
                        SDL_SetPaletteColors(tmp->format->palette, &clr, 1, 1);
                    }
                    else
                    {
                        SDL_FreeSurface(tmp);
                        tmp = TTF_RenderUTF8_Blended(_font.ttfFont, txt->string.c_str(), clr);
                        SDL_SetSurfaceBlendMode(tmp, SDL_BLENDMODE_BLEND);
                    }

                    want.w = tmp->w;
                    want.h = tmp->h;
                    want.x = p1 + 1;
                    want.y = v10;

                    MarkScreenRect(want);
                    SDL_BlitSurface(tmp, NULL, Screen(), &want);
                    SDL_FreeSurface(tmp);


                    SDL_SetClipRect(Screen(), NULL);
                }
            }
        }
    }
}

float GFXEngine::MenuTextWidth(const std::string &str)
{
    if ( !Remaster() || !HasHudLayer() )
        return TextWidthPx(str);

    const bool hdText = HdText, hdSkin = HdSkin;
    HdText = true;
    HdSkin = false;
    float k = 1.0f, ky = 1.0f;
    SDL_Surface *img = HudTextImage(str, 255, 255, 255, &k, &ky);
    HdText = hdText;
    HdSkin = hdSkin;
    if ( !img )
        return TextWidthPx(str);
    return (img->w - std::max(1, (int)(k * 0.5f + 0.5f))) / k;
}

float GFXEngine::HudTextCapMid()
{
    TTF_Font *font = (HudNativeScale() > 1.05f && _font.hiFont) ? _font.hiFont : _font.ttfFont;
    int maxy = 0;
    if ( !font || TTF_GlyphMetrics(font, 'H', NULL, NULL, NULL, &maxy, NULL) != 0 )
        return _font.height / 2.0f;
    return TTF_FontAscent(font) - maxy / 2.0f;
}

int GFXEngine::TextWidthPx(const std::string &str)
{
    int cx = 0, cy = 0;
    if ( !_font.ttfFont || TTF_SizeUTF8(_font.ttfFont, str.c_str(), &cx, &cy) != 0 )
        return -1;
    return cx;
}


// COOP: the big fonts of the HD text, one per face and size, open for the whole run (HudTextImage)
static TTF_Font *HiFontCached(const std::string &face, int h)
{
    static std::map<std::pair<std::string, int>, TTF_Font *> fonts;
    auto key = std::make_pair(face, h);
    auto it = fonts.find(key);
    if ( it != fonts.end() )
        return it->second;
    TTF_Font *f = System::LoadFont(face, h);
    if ( f )
        TTF_SetFontHinting(f, TTF_HINTING_LIGHT);
    fonts[key] = f;
    return f;
}

SDL_Surface *GFXEngine::HudTextImage(const std::string &str, uint8_t r, uint8_t g, uint8_t b, float *pxPerUnit, float *pxPerUnitY)
{
    // COOP: rendered with the font at native size (the interface is stretched over the window:
    // text rendered at interface size and stretched looked blurry)
    TTF_Font *font = _font.ttfFont;
    float k = 1.0f, ky = 1.0f;
    float sc = HudNativeScale();
    // COOP (Remastered, menus): smaller than the size of the original, with its true proportions
    const bool shellText = HdText && !HdSkin && !HdTextTitle;
    int sizedHeight = 0;
    if ( sc > 1.05f && _font.height > 0 && !_font.face.empty() )
    {
        int hh = (int)(_font.height * sc * (shellText ? ShellTextBase : 1.0f) + 0.5f);
        if ( !_font.hiFont || _font.hiHeight != hh )
        {
            // COOP (08-12): every size stays open (the HUD and MenuTextWidth ask for two sizes in the same
            // frame: with one kept, the font file was opened and read again several times a frame, ~40 % of
            // the CPU of a frame in a unit)
            _font.hiFont = HiFontCached(_font.face, hh);
            _font.hiHeight = hh;
        }
        // the big font is not exactly sc times the small one (hinting, bitmap fonts):
        // its text is fitted into the box the small one takes, so nothing moves or gets cut
        int lw = 0, lh = 0, hw = 0, hh2 = 0;
        // other sizes (debriefing) keep their own open font: the same frame uses several
        static std::map<int, TTF_Font *> sized;
        if ( shellText && ShellTextScale != 1.0f )
        {
            int hs = (int)(hh * ShellTextScale + 0.5f);
            auto fi = sized.find(hs);
            TTF_Font *fs = NULL;
            if ( fi != sized.end() )
                fs = fi->second;
            else
            {
                fs = System::LoadFont(_font.face, hs);
                if ( fs )
                    TTF_SetFontHinting(fs, TTF_HINTING_LIGHT);
                sized[hs] = fs;
            }
            if ( fs )
            {
                font = fs;
                k = ky = sc;
                sizedHeight = hs;
            }
        }
        if ( sizedHeight )
            ;
        else if ( shellText && _font.hiFont )
        {
            font = _font.hiFont;
            k = ky = sc;
        }
        else if ( _font.hiFont && TTF_SizeUTF8(_font.ttfFont, str.c_str(), &lw, &lh) == 0 && TTF_SizeUTF8(_font.hiFont, str.c_str(), &hw, &hh2) == 0 &&
             lw > 0 && lh > 0 && hw > lw && hh2 > lh )
        {
            font = _font.hiFont;
            k = (float)hw / lw;
            ky = (float)hh2 / lh;
        }
    }
    if ( pxPerUnit )
        *pxPerUnit = k;
    if ( pxPerUnitY )
        *pxPerUnitY = ky;

    // COOP: texts with the time they were last used. Numbers that change fill it up: then the ones not
    // used for 3 s go (before, everything was freed at once, also the texts already queued for this
    // frame: the HUD blinked, e.g. with the countdown of a Stoudson bomb)
    struct TCached { SDL_Surface *img; uint32_t used; };
    static std::map<std::string, TCached> cache;
    const uint32_t now = SDL_GetTicks();
    std::string key = fmt::sprintf("%d|%d|%d,%d,%d|", _font.height, font == _font.ttfFont ? 0 : (sizedHeight ? sizedHeight : _font.hiHeight), r, g, b) + str;
    auto it = cache.find(key);
    if ( it != cache.end() )
    {
        it->second.used = now;
        return it->second.img;
    }

    static uint32_t lastTrim = 0;
    if ( cache.size() > 2048 && now - lastTrim > 1000 )
    {
        lastTrim = now;
        size_t before = cache.size();
        for (auto e = cache.begin(); e != cache.end(); )
        {
            if ( now - e->second.used > 3000 )
            {
                HudForget(e->second.img);
                SDL_FreeSurface(e->second.img);
                e = cache.erase(e);
            }
            else
                e++;
        }
        ypa_log_out("COOP HUD text cache: %d -> %d\n", (int)before, (int)cache.size());
    }

    LoadTimer lt("HudTextImage", str);
    SDL_Color fg = {r, g, b, 255}, bk = {0, 0, 0, 255};
    SDL_Surface *f = TTF_RenderUTF8_Blended(font, str.c_str(), fg);
    SDL_Surface *s = TTF_RenderUTF8_Blended(font, str.c_str(), bk);
    SDL_Surface *img = NULL;
    int sh = std::max(1, (int)(k * (shellText ? 0.5f : 1.0f) + 0.5f)); // shadow 1 interface px (half in the menus)
    if ( f && s )
    {
        img = SDL_CreateRGBSurfaceWithFormat(0, f->w + sh, f->h + sh, 32, SDL_PIXELFORMAT_RGBA32);
        SDL_FillRect(img, NULL, 0);
        SDL_SetSurfaceBlendMode(s, SDL_BLENDMODE_BLEND);
        SDL_SetSurfaceBlendMode(f, SDL_BLENDMODE_BLEND);
        SDL_Rect d = {sh, sh, s->w, s->h};
        SDL_BlitSurface(s, NULL, img, &d); // shadow, as the 2D text
        d = {0, 0, f->w, f->h};
        SDL_BlitSurface(f, NULL, img, &d);
    }
    if ( f ) SDL_FreeSurface(f);
    if ( s ) SDL_FreeSurface(s);
    cache[key] = {img, now};
    if ( img )
        HudName(img, "'" + str + "'");
    return img;
}

void GFXEngine::AddScreenText(const std::string &string, int p1, int p2, int p3, int p4, int flag)
{
    ScreenText *v8 = new ScreenText;
    v8->string = string;
    v8->p1 = p1;
    v8->p2 = p2;
    v8->p3 = p3;
    v8->p4 = p4;
    v8->flag = flag;

    _font.entries.push_back(v8);
}

void GFXEngine::DrawScreenText()
{
    _font.r = 255;
    _font.g = 255;
    _font.b = 0;

    for ( std::list<ScreenText *>::iterator it = _font.entries.begin(); it != _font.entries.end(); it++ )
    {
        DrawTextEntry(*it);
        delete (*it);
    }

    _font.entries.clear();
}

void GFXEngine::initPolyEngine()
{
    _states = GfxStates();
    _states.LinearFilter = (_filter != 0);

    SetRenderStates(1);

    glEnable(GL_CULL_FACE);

    if (_dither)
        glEnable(GL_DITHER);
    else
        glDisable(GL_DITHER);
}

int GFXEngine::LoadFontByDescr(const std::string &fontname)
{
    std::vector<std::string> splt = Stok::Split(fontname, ",");

    std::string facename;
    std::string s_height;
    
    if (splt.size() > 0)
        facename = splt[0];
    
    if (splt.size() > 1)
        s_height = splt[1];
    //const char *s_weight = strtok(0, ",");
    //const char *s_charset = strtok(0, ",");

    int height;//, weight, charset;
    if ( !facename.empty() && !s_height.empty() )//&& s_weight && s_charset )
    {
        height = std::stoi(s_height);
        //weight = atoi(s_weight);
        //charset = atoi(s_charset);
    }
    else
    {
        height = 12;
        //charset = 0;
        facename = "MS Sans Serif";
        //weight = 400;
    }

    if ( _font.ttfFont )
    {
        TTF_CloseFont(_font.ttfFont);
        _font.ttfFont = NULL;
    }

    _font.hiFont = NULL; // kept open in HiFontCached
    _font.hiHeight = 0;
    _font.face = facename;

    _font.height = height;
    _font.ttfFont = System::LoadFont(facename, height);

    if ( _font.ttfFont )
    {
        if (!_solidFont)
            TTF_SetFontHinting(_font.ttfFont, TTF_HINTING_LIGHT);
        else
            TTF_SetFontHinting(_font.ttfFont, TTF_HINTING_MONO);

        return 1;
    }

    printf("Can't load font\n");

    return 0;
}


size_t GFXEngine::windd_func0(IDVList &stak)
{
    int txt16bit_def = read_yes_no_status("env/txt16bit.def", 1);
    int drawprim_def = read_yes_no_status("env/drawprim.def", 0);
    _export_window_mode = System::IniConf::GfxExportWindowMode.Get<bool>();     // gfx.export_window_mode

    switch(System::IniConf::GfxBlending.Get<int>())
    {
        case 0:
        {
            can_srcblend = 1;
            can_destblend = 0;
            can_stippling = 0;
        }
        break;
        
        default:
        case 1:
        {
            can_srcblend = 1;
            can_destblend = 1;
            can_stippling = 0;
        }
        break;
    
        case 2:
        {
            can_srcblend = 0;
            can_destblend = 0;
            can_stippling = 1;
        }
        break;
    }

    SetResVariables( Common::Point(stak.Get<int32_t>(ATT_WIDTH, DEFAULT_WIDTH), stak.Get<int32_t>(ATT_HEIGHT, DEFAULT_HEIGHT)) );

    _forcesoftcursor = 0;
    _disable_lowres = System::IniConf::GfxDisableLowres.Get<bool>();
    _txt16bit = txt16bit_def;
    _use_simple_d3d = drawprim_def;

    _solidFont = System::IniConf::GfxSolidFont.Get<bool>();

    switch( System::IniConf::GfxVsync.Get<int>() )
    {
        case 0:
            SDL_GL_SetSwapInterval(0);
            break;
        
        default:
        case 1:
            SDL_GL_SetSwapInterval(1);
            break;
        
        case 2:
            {
                if ( SDL_GL_SetSwapInterval(-1) == -1)
                    SDL_GL_SetSwapInterval(1);
            }
            break;
    }

    fpsLimitter(System::IniConf::GfxMaxFps.Get<int>());

    LoadFontByDescr("MS Sans Serif,12,400,0");

    //win3d->field_54______rsrc_field4 = (bitmap_intern *)getRsrc_pData();
    return 1;
}


bool GFXEngine::SetResVariables(Common::Point res)
{
    _resolution = res;   //stak.Get<int32_t>(ATT_WIDTH, 0);
    
    _clip = _resolution - Common::Point(1, 1);

    _field_54c = _resolution.x / 2;
    _field_550 = _resolution.y / 2;

    _field_554 = _resolution.x / 2;
    _field_558 = _resolution.y / 2;
    
    return true;
}

size_t GFXEngine::func0(IDVList &stak)
{
    System::IniConf::ReadFromNucleusIni();

    if ( !windd_func0(stak) )
        return 0;

    _dither = System::IniConf::GfxDither.Get<bool>();
    _filter = System::IniConf::GfxFilter.Get<bool>();
    _antialias = System::IniConf::GfxAntialias.Get<bool>();
    _zbuf_when_tracy = System::IniConf::GfxZbufWhenTracy.Get<bool>();
    _colorkey = System::IniConf::GfxColorkey.Get<bool>();

    if ( can_srcblend )
        _alpha = 192;
    else
        _alpha = 128;

    ApplyResolution();

    return 1;
}

void GFXEngine::ApplyResolution()
{        
    if ( (float)_resolution.x / (float)_resolution.y >= 1.4 )
    {
        int half = (_resolution.x + _resolution.y) / 2;
        _corrW = (float)half * 1.1429 / (float)_resolution.x;
        _corrH = (float)half * 0.85715 / (float)_resolution.y;

        // COOP: wider than 16:9 (ultrawide) - the original formula trades
        // vertical view for very little horizontal. Keep the 16:9 vertical
        // view and let the horizontal one grow with the screen width.
        float aspect = (float)_resolution.x / (float)_resolution.y;
        if ( aspect > 16.0 / 9.0 + 0.01 && System::IniConf::GfxWideFov.Get<bool>() )
        {
            _corrH = (16.0 / 9.0 + 1.0) * 0.5 * 0.85715; // same as 16:9
            _corrW = _corrH / (0.75 * aspect);           // same pixel shape as 16:9
        }
        _corrIW = 1.0 / _corrW;
        _corrIH = 1.0 / _corrH;
    }
    else //No correction
    {
        _corrIW = _corrW = 1.0;
        _corrIH = _corrH = 1.0;
    }
    
    initPolyEngine();
}


size_t GFXEngine::raster_func198(const Common::FLine &arg)
{
    float tX = _field_554 - 1.0;
    float tY = _field_558 - 1.0;

    int y1 = (arg.y1 + 1.0) * tY;
    int y2 = (arg.y2 + 1.0) * tY;
    int x1 = (arg.x1 + 1.0) * tX;
    int x2 = (arg.x2 + 1.0) * tX;

    UiLine(
                      Common::Line(x1, y1, x2, y2),
                      _field_4.r,
                      _field_4.g,
                      _field_4.b);
    return 1;
}


size_t GFXEngine::raster_func199(const Common::Line &arg)
{
    UiLine(
                      Common::Line(_field_54c + arg.x1, _field_550 + arg.y1,
                                   _field_54c + arg.x2, _field_550 + arg.y2),
                      _field_4.r,
                      _field_4.g,
                      _field_4.b );

    return 1;
}

void GFXEngine::sub_420EDC(Common::Line line, uint8_t r, uint8_t g, uint8_t b)
{
    if ( line.ClipBy(_clip) )
    {
        Common::Line tmp2 = line;

        if ( _inverseClip.IsEmpty() || !tmp2.ClipBy(_inverseClip) )
        {
            UiLine( line, r, g, b);
        }
        else
        {
            if ( tmp2.P2() != line.P2() )
            {
                if ( tmp2.P1() != line.P1() )
                {
                    UiLine( Common::Line(line.P1(), tmp2.P1()), r, g, b);
                    UiLine( Common::Line(tmp2.P2(), line.P2()), r, g, b);
                }
                else
                {
                    UiLine( Common::Line(tmp2.P2(), line.P2()), r, g, b);
                }
            }
            else
            {
                UiLine( Common::Line(line.P1(), tmp2.P1()), r, g, b);
            }
        }
    }
}

size_t GFXEngine::raster_func200(const Common::FLine &arg)
{
    float tX = _field_554 - 1.0;
    float tY = _field_558 - 1.0;

    sub_420EDC (Common::Line( (arg.x1 + 1.0) * tX
                            , (arg.y1 + 1.0) * tY
                            , (arg.x2 + 1.0) * tX
                            , (arg.y2 + 1.0) * tY),
                        _field_4.r,
                        _field_4.g,
                        _field_4.b);

    return 1;
}

size_t GFXEngine::raster_func201(const Common::Line &l)
{
    sub_420EDC( Common::Line( _field_54c + l.x1
                            , _field_550 + l.y1
                            , _field_54c + l.x2
                            , _field_550 + l.y2),
                        _field_4.r,
                        _field_4.g,
                        _field_4.b );

    return 1;
}

size_t GFXEngine::raster_func202(rstr_arg204 *arg)
{
    Common::Rect r1;
    r1.left   = (arg->float4.left   + 1.0) * (arg->pbitm->width / 2);
    r1.top    = (arg->float4.top    + 1.0) * (arg->pbitm->height / 2);
    r1.right  = (arg->float4.right  + 1.0) * (arg->pbitm->width / 2);
    r1.bottom = (arg->float4.bottom + 1.0) * (arg->pbitm->height / 2);

    Common::Rect r2;
    r2.left   = _field_554 * (arg->float14.left   + 1.0);
    r2.top    = _field_558 * (arg->float14.top    + 1.0);
    r2.right  = _field_554 * (arg->float14.right  + 1.0);
    r2.bottom = _field_558 * (arg->float14.bottom + 1.0);
    
    SDL_Rect src = r1;
    SDL_Rect dst = r2;
    
    MarkScreenRect(dst);
    SDL_BlitScaled(arg->pbitm->swTex, &src, Screen(), &dst);
    
    return 1;
}

size_t GFXEngine::raster_func204(rstr_arg204 *arg)
{   
    Common::Rect r1;
    r1.left   = (arg->float4.left   + 1.0) * (arg->pbitm->width / 2);
    r1.top    = (arg->float4.top    + 1.0) * (arg->pbitm->height / 2);
    r1.right  = (arg->float4.right  + 1.0) * (arg->pbitm->width / 2);
    r1.bottom = (arg->float4.bottom + 1.0) * (arg->pbitm->height / 2);

    Common::Rect r2;
    r2.left   = _field_554 * (arg->float14.left   + 1.0);
    r2.top    = _field_558 * (arg->float14.top    + 1.0);
    r2.right  = _field_554 * (arg->float14.right  + 1.0);
    r2.bottom = _field_558 * (arg->float14.bottom + 1.0);
    
    if ( _clip.IsIntersects(r2) )
    {
        if ( r2.left < _clip.left )
        {
            r1.left += (_clip.left - r2.left) * r1.Width() / r2.Width();
            r2.left = _clip.left;
        }

        if ( r2.right > _clip.right )
        {
            r1.right += (_clip.right - r2.right) * r1.Width() / r2.Width();
            r2.right = _clip.right;
        }

        if ( r2.top < _clip.top )
        {
            r1.top += (_clip.top - r2.top) * r1.Height() / r2.Height();
            r2.top = _clip.top;
        }

        if ( r2.bottom > _clip.bottom )
        {
            r1.bottom += (_clip.bottom - r2.bottom) * r1.Height() / r2.Height();
            r2.bottom = _clip.bottom;
        }
    
        // COOP (Remastered): in the shell (briefing maps) the picture goes on the GPU at native resolution
        // under the 2D surface (what is drawn on top later stays on top)
        if ( HdText && HasHudLayer() && arg->pbitm->swTex )
        {
            SDL_Surface *sw = arg->pbitm->swTex;
            if ( r1.left <= 0 && r1.top <= 0 && r1.right >= sw->w && r1.bottom >= sw->h &&
                 r2.left <= 0 && r2.top <= 0 && r2.right >= _resolution.x && r2.bottom >= _resolution.y )
            {
                SetShellBkg(sw); // whole screen: like the menu background (bands filled)
                return 1;
            }
            if ( ShellUnder(sw, r1, r2) )
                return 1;
        }

        SDL_Rect src = r1;
        SDL_Rect dst = r2;
        MarkScreenRect(dst);
        SDL_BlitScaled(arg->pbitm->swTex, &src, Screen(), &dst);
    }

    return 1;
}

void GFXEngine::SetRenderStates(int setAll)
{
//    static const std::array<int, 4> blends = {GL_ZERO, GL_ONE, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA};
    GfxStates *newStates;
    
    if (setAll < 2)
        newStates = &_states;
    else
        newStates = &_lastStates;
    
    bool forceSetShader = false;
    if (setAll)
        forceSetShader = true;
    
    if (_glext)
    {
        if (setAll || (newStates->Prog.ID != _lastStates.Prog.ID))
        {
            if (_vbo && _lastStates.Prog.ID)
            {
                if (_lastStates.Prog.PosLoc != -1)
                    Glext::GLDisableVertexAttribArray(_lastStates.Prog.PosLoc);
                
                if (_lastStates.Prog.ColorLoc != -1)
                    Glext::GLDisableVertexAttribArray(_lastStates.Prog.ColorLoc);
                
                if (_lastStates.Prog.UVLoc != -1)
                    Glext::GLDisableVertexAttribArray(_lastStates.Prog.UVLoc);

                if (_lastStates.Prog.NormalLoc != -1)
                    Glext::GLDisableVertexAttribArray(_lastStates.Prog.NormalLoc);

                if (_lastStates.Prog.TangentLoc != -1)
                    Glext::GLDisableVertexAttribArray(_lastStates.Prog.TangentLoc);
            }
            
            Glext::GLUseProgram(newStates->Prog.ID);
            
            forceSetShader = true;
            
            if (_vbo && newStates->Prog.ID)
            {
                if (newStates->Prog.PosLoc != -1)
                    Glext::GLEnableVertexAttribArray(newStates->Prog.PosLoc);
                
                if (newStates->Prog.ColorLoc != -1)
                    Glext::GLEnableVertexAttribArray(newStates->Prog.ColorLoc);

                if (newStates->Prog.NormalLoc != -1)
                    Glext::GLEnableVertexAttribArray(newStates->Prog.NormalLoc);

                if (newStates->Prog.TangentLoc != -1)
                    Glext::GLEnableVertexAttribArray(newStates->Prog.TangentLoc);
            }
        }
    }
    
    if (_vbo)
    {        
        if (setAll || (newStates->DataBuf != _lastStates.DataBuf))
        {
            Glext::GLBindBuffer(GL_ARRAY_BUFFER, newStates->DataBuf);
        }
        
        if (setAll || (newStates->IndexBuf != _lastStates.IndexBuf))
        {
            Glext::GLBindBuffer(GL_ELEMENT_ARRAY_BUFFER, newStates->IndexBuf);
        }
        
        if (forceSetShader || (newStates->Tex != _lastStates.Tex))
        {
            if (newStates->Tex)
            {
                if (newStates->Prog.UVLoc != -1)
                    Glext::GLEnableVertexAttribArray(newStates->Prog.UVLoc);
                
                glBindTexture(GL_TEXTURE_2D, newStates->Tex);

                _vboStatesBlock.Textured = 1;
            }
            else
            {
                if (newStates->Prog.UVLoc != -1)
                    Glext::GLDisableVertexAttribArray(newStates->Prog.UVLoc);
                
                glBindTexture(GL_TEXTURE_2D, 0);

                _vboStatesBlock.Textured = 0;
            }
            _vboStatesChanged = true;
        }
        
        if ((forceSetShader || (newStates->Fog != _lastStates.Fog) ||
            (newStates->FogClip != _lastStates.FogClip) ||
            (newStates->FogLength != _lastStates.FogLength) ||
            (newStates->FogStart != _lastStates.FogStart)) )
        {
            if (newStates->Fog)
            {
                _vboStatesBlock.Fog = newStates->FogClip > 0.0 ? newStates->FogClip : 1.0;
                _vboStatesBlock.FogStart = newStates->FogStart;
                _vboStatesBlock.FogLength = newStates->FogLength;
            }
            else
            {
                _vboStatesBlock.Fog = -newStates->FogClip;
            }
            _vboStatesChanged = true;
        }
        
        if ((forceSetShader || (newStates->AFog != _lastStates.AFog) ||
            (newStates->FogClip != _lastStates.FogClip) ||
            (newStates->AFogLength != _lastStates.AFogLength) ||
            (newStates->AFogStart != _lastStates.AFogStart)) )
        {
            if (newStates->AFog)
            {
                _vboStatesBlock.AFog = newStates->FogClip > 0.0 ? 2.0 : 1.0;
                _vboStatesBlock.AFogStart = newStates->AFogStart;
                _vboStatesBlock.AFogLength = newStates->AFogLength;
            }
            else
            {
                _vboStatesBlock.AFog = 0.0;
            }
            _vboStatesChanged = true;
        }
        
        if (forceSetShader || (newStates->Shaded != _lastStates.Shaded))
        {
            if (newStates->Shaded)
            {
                _vboStatesBlock.Flat = 0;
            }
            else
            {
                _vboStatesBlock.Flat = 1;
            }
            _vboStatesChanged = true;
        }
        
        if (setAll || (newStates->AlphaTest != _lastStates.AlphaTest))
        {
            if (newStates->AlphaTest == false)
            {
                _vboStatesBlock.ATest = 0;
            }
            else
            {
                _vboStatesBlock.ATest = 1;
            }
            _vboStatesChanged = true;
        }
    }
    else
    {
        if (setAll || (newStates->Stipple != _lastStates.Stipple))
        {
        }

        if (setAll || (newStates->Fog != _lastStates.Fog) ||
            (newStates->FogLength != _lastStates.FogLength) ||
            (newStates->FogStart != _lastStates.FogStart) )
        {
            if (newStates->Fog)
            {
                glEnable(GL_FOG);
                glFogf(GL_FOG_DENSITY, 1.0);
                glFogi(GL_FOG_MODE, GL_LINEAR);
                glHint(GL_FOG_HINT, GL_DONT_CARE);

                float fcolors[4] = {0.0, 0.0, 0.0, 1.0};

                glFogfv(GL_FOG_COLOR, fcolors);
                
                glFogf(GL_FOG_START, newStates->FogStart);
                glFogf(GL_FOG_END, newStates->FogStart + newStates->FogLength);
            }
            else
            {
                glDisable(GL_FOG);
            }
        }
        
        if (setAll || (newStates->Shaded != _lastStates.Shaded))
        {
            if (newStates->Shaded)
                glShadeModel(GL_SMOOTH);
            else
                glShadeModel(GL_FLAT);
        }
        
        if (setAll || (newStates->Tex != _lastStates.Tex))
        {
            if (newStates->Tex)
            {
                glEnable(GL_TEXTURE_2D);
                glBindTexture(GL_TEXTURE_2D, newStates->Tex);
                glEnableClientState(GL_TEXTURE_COORD_ARRAY);
            }
            else
            {
                glDisable(GL_TEXTURE_2D);
                glBindTexture(GL_TEXTURE_2D, 0);
                glDisableClientState(GL_TEXTURE_COORD_ARRAY);
            }
        }
        
        if (setAll || (newStates->AlphaTest != _lastStates.AlphaTest))
        {
            if (newStates->AlphaTest == false)
            {
                glDisable(GL_ALPHA_TEST);
            }
            else
            {
                glEnable(GL_ALPHA_TEST);
                glAlphaFunc(GL_GREATER, 0.0);
            }
        }
    }
    
    if (setAll || (newStates->DepthTest != _lastStates.DepthTest))
    {
        if (newStates->DepthTest)
        {
            glEnable(GL_DEPTH_TEST);
            glDepthFunc(GL_LEQUAL);
        }
        else
        {
            glDisable(GL_DEPTH_TEST);
        }
    }

    if (setAll || (newStates->Tex != _lastStates.Tex)
               || (newStates->LinearFilter != _lastStates.LinearFilter) )
    {
        if (newStates->Tex)
        {
            bool mip = s_mipTex.count(newStates->Tex) != 0;
            if (newStates->LinearFilter)
            {
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, mip ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
            }
            else
            {
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, mip ? GL_NEAREST_MIPMAP_NEAREST : GL_NEAREST);
            }
        }
    }
    
    if (setAll || (newStates->SrcBlend != _lastStates.SrcBlend)
                   || (newStates->DstBlend != _lastStates.DstBlend))
    {
        glBlendFunc(newStates->SrcBlend, newStates->DstBlend);
    }

    if (setAll || (newStates->TexBlend != _lastStates.TexBlend))
    {
        if (newStates->TexBlend == 0)
            glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
        else if (newStates->TexBlend == 1)
        {
            glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_COMBINE);
            glTexEnvi(GL_TEXTURE_ENV, GL_COMBINE_RGB, GL_MODULATE);
            glTexEnvi(GL_TEXTURE_ENV, GL_COMBINE_ALPHA, GL_REPLACE);
        }
        else if (newStates->TexBlend == 2)
            glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    }

    if (setAll || (newStates->AlphaBlend != _lastStates.AlphaBlend))
    {
        if (newStates->AlphaBlend)
            glEnable(GL_BLEND);
        else
            glDisable(GL_BLEND);
    }

    if (setAll || (newStates->Zwrite != _lastStates.Zwrite))
    {
        if (newStates->Zwrite)
            glDepthMask(GL_TRUE);
        else
            glDepthMask(GL_FALSE);
    }

    if (setAll < 2)
        _lastStates = _states;
}

void GFXEngine::RenderingMeshOld(TRenderNode *nod)
{
    if ( !_sceneBeginned )
        return;
    
    if (!nod)
        return;
    
    TMesh *mesh = nod->Mesh;
    
    if (!mesh)
        return;
    
    uint32_t flags = nod->Flags;

    _states.Shaded = false;
    _states.Stipple = false;
    _states.SrcBlend = GL_ONE;
    _states.DstBlend = GL_ZERO;
    _states.TexBlend = 0; //REPLACE
    _states.AlphaBlend = false;
    _states.Zwrite = true;
    _states.Tex = 0;
    _states.LinearFilter = (_filter != 0);
    _states.Fog = false;
    _states.AlphaTest = false;
    _states.AFog = false;
    _states.Prog = TShaderProg();
    
    bool useComputedColor = false;

    if ( flags & RFLAGS_TEXTURED )
    {
        if (nod->Tex)
            _states.Tex = nod->Tex->hwTex;
    }

    if ( flags & RFLAGS_SHADED )
    {
        _states.TexBlend = 2; //MODULATE
        _states.Shaded = true;
    }
    
    if ( flags & RFLAGS_FOG )
    {
        _states.Fog = true;
        _states.FogStart = nod->FogStart;
        _states.FogLength = nod->FogLength;
    }
    
    if ( flags & RFLAGS_LUMTRACY )
    {
        if ( !_zbuf_when_tracy )
            _states.Zwrite = false;

        if ( can_destblend )
        {
            _states.AlphaBlend = true;
            _states.TexBlend = 1; //MODULATEALPHA;
            _states.SrcBlend = GL_ONE;
            _states.DstBlend = GL_ONE;
            _states.Shaded = false;
        }
        else if ( can_srcblend )
        {
            _states.AlphaBlend = true;
            _states.TexBlend = 1; //MODULATEALPHA;
            _states.SrcBlend = GL_SRC_ALPHA;
            _states.DstBlend = GL_ONE_MINUS_SRC_ALPHA;
            _states.Shaded = false;
        }
        else if ( can_stippling )
        {
            _states.AlphaBlend = true;
            _states.TexBlend = 1; //MODULATEALPHA;
            _states.SrcBlend = GL_SRC_ALPHA;//D3DBLEND_SRCALPHA;, 
            _states.DstBlend = GL_ONE_MINUS_SRC_ALPHA;//D3DBLEND_INVSRCALPHA;
            _states.Stipple = true;
            _states.Shaded = false;
        }
    }
    else if ( flags & RFLAGS_ZEROTRACY )
    {
        _states.AlphaTest = true;        

        if ( _pixfmt->BytesPerPixel != 1 )
        {
            _states.SrcBlend = GL_SRC_ALPHA;//D3DBLEND_SRCALPHA;, 
            _states.DstBlend = GL_ONE_MINUS_SRC_ALPHA;//D3DBLEND_INVSRCALPHA;
        }

        _states.AlphaBlend = true;
        _states.LinearFilter = false;
        _states.TexBlend = 2; //MODULATE
    }

    if (flags & RFLAGS_SKY)
    {
        _states.Fog = false;
        _states.Shaded = true;
    }
    else if (flags & RFLAGS_FALLOFF)
    {
        float transDist = System::IniConf::GfxSkyDistance.Get<int>();
        float transLen = System::IniConf::GfxSkyLength.Get<int>();

        for(TVertex &v : mesh->Vertexes)
        {
            v.ComputedColor = v.Color;

            float distance = nod->TForm.Transform( v.Pos ).XZ().length();

            if (distance > transDist)
            {
                float prc = (distance - transDist) / transLen;
                if (prc > 1.0)
                    prc = 1.0;
                if (prc < 0.0)
                    prc = 0.0;

                prc = (1.0 - prc);

                v.ComputedColor.a *= prc;

                useComputedColor = true;
            }
        }

        if (useComputedColor)
        {
            _states.Zwrite = true;
            _states.AlphaBlend = true;
            _states.TexBlend = 2; // MODULATE
            _states.SrcBlend = GL_SRC_ALPHA;

            if (flags & RFLAGS_LUMTRACY)
                _states.DstBlend = GL_ONE;
            else
                _states.DstBlend = GL_ONE_MINUS_SRC_ALPHA;

            _states.Shaded = true;
            _states.Stipple = false;
        }
    }
    
    if (flags & RFLAGS_COMPUTED_COLOR)
        useComputedColor = true;
    
    if (flags & RFLAGS_DISABLE_ZWRITE)
        _states.Zwrite = false;

    SetRenderStates(0);

    SetModelViewMatrix( nod->TForm );
  
    glVertexPointer(3, GL_FLOAT, sizeof(TVertex), &mesh->Vertexes[0].Pos);
    
    if (useComputedColor)
        glColorPointer(4, GL_FLOAT, sizeof(TVertex), &mesh->Vertexes[0].ComputedColor);
    else
        glColorPointer(4, GL_FLOAT, sizeof(TVertex), &mesh->Vertexes[0].Color);
    
    if (flags & RFLAGS_TEXTURED)
    {
        if ( (flags & RFLAGS_DYNAMIC_TEXTURE) && nod->coordsID >= 0 )
            glTexCoordPointer(2, GL_FLOAT, sizeof(tUtV), nod->Mesh->CoordsCache.at( nod->coordsID ).Coords.data());
        else
            glTexCoordPointer(2, GL_FLOAT, sizeof(TVertex), &mesh->Vertexes[0].TexCoord);
    }
    
    glDrawElements(GL_TRIANGLES, mesh->Indixes.size(), GLINDEXTYPE, mesh->Indixes.data());
}

void GFXEngine::RenderingMesh(TRenderNode *nod)
{
    if ( !_sceneBeginned )
        return;
    
    if (!nod)
        return;
    
    TMesh *mesh = nod->Mesh;
    
    if (!mesh)
        return;
    
    uint32_t flags = nod->Flags;

    _states.Shaded = false;
    _states.Stipple = false;
    _states.SrcBlend = GL_ONE;
    _states.DstBlend = GL_ZERO;
    _states.TexBlend = 0; //REPLACE
    _states.AlphaBlend = false;
    _states.Zwrite = true;
    _states.Tex = 0;
    _states.LinearFilter = (_filter != 0);
    _states.Fog = false;
    _states.AlphaTest = false;
    _states.AFog = false;
    _states.Prog = _stdShaderProg;
    
    if ( flags & RFLAGS_TEXTURED )
    {
        if (nod->Tex)
            _states.Tex = nod->Tex->hwTex;
    }

    if ( flags & RFLAGS_SHADED )
    {
        _states.TexBlend = 2; //MODULATE
        _states.Shaded = true;
    }
    
    if ( flags & RFLAGS_FOG )
    {
        _states.Fog = true;
        _states.FogStart = nod->FogStart;
        _states.FogLength = nod->FogLength;
    }
    
    if ( flags & RFLAGS_LUMTRACY )
    {
        if ( !_zbuf_when_tracy )
            _states.Zwrite = false;

        if ( can_destblend )
        {
            _states.AlphaBlend = true;
            _states.TexBlend = 1; //MODULATEALPHA;
            _states.SrcBlend = GL_ONE;
            _states.DstBlend = GL_ONE;
            _states.Shaded = false;
        }
        else if ( can_srcblend )
        {
            _states.AlphaBlend = true;
            _states.TexBlend = 1; //MODULATEALPHA;
            _states.SrcBlend = GL_SRC_ALPHA;
            _states.DstBlend = GL_ONE_MINUS_SRC_ALPHA;
            _states.Shaded = false;
        }
        else if ( can_stippling )
        {
            _states.AlphaBlend = true;
            _states.TexBlend = 1; //MODULATEALPHA;
            _states.SrcBlend = GL_SRC_ALPHA;//D3DBLEND_SRCALPHA;, 
            _states.DstBlend = GL_ONE_MINUS_SRC_ALPHA;//D3DBLEND_INVSRCALPHA;
            _states.Stipple = true;
            _states.Shaded = false;
        }
    }
    else if ( flags & RFLAGS_ZEROTRACY )
    {
        _states.AlphaTest = true;        

        if ( _pixfmt->BytesPerPixel != 1 )
        {
            _states.SrcBlend = GL_SRC_ALPHA;//D3DBLEND_SRCALPHA;, 
            _states.DstBlend = GL_ONE_MINUS_SRC_ALPHA;//D3DBLEND_INVSRCALPHA;
        }

        _states.AlphaBlend = true;
        _states.LinearFilter = false;
        _states.TexBlend = 2; //MODULATE
    }

    if (flags & RFLAGS_SKY)
    {
        _states.Fog = false;
        _states.Shaded = true;
    }
    else if (flags & RFLAGS_FALLOFF)
    {
        _states.Zwrite = true;
        _states.AlphaBlend = true;
        _states.TexBlend = 2; // MODULATE
        _states.SrcBlend = GL_SRC_ALPHA;

        if (flags & RFLAGS_LUMTRACY)
            _states.DstBlend = GL_ONE;
        else
            _states.DstBlend = GL_ONE_MINUS_SRC_ALPHA;

        _states.Shaded = true;
        _states.Stipple = false;
        
        _states.AFog = true; 
        _states.AFogStart = System::IniConf::GfxSkyDistance.Get<int>();
        _states.AFogLength = System::IniConf::GfxSkyLength.Get<int>();
    }
    
    // COOP: with more view than the original the see-through things (the wall at the edge of the map, over the
    // sky) fade too: they have no fog and ended in a straight cut where the sectors drawn end
    _states.FogClip = (FogEnd > 0.0 && !(flags & RFLAGS_SKY)) ? FogClip : 0.0;
    if (FogEnd > 0.0 && (flags & RFLAGS_LUMTRACY) && !(flags & (RFLAGS_SKY | RFLAGS_FALLOFF)))
    {
        // added light fades to black, blended one fades its alpha (black would darken the sky)
        _states.Fog = _states.DstBlend == GL_ONE;
        _states.FogStart = FogClip / 3.0;
        _states.FogLength = FogClip - _states.FogStart; // gone at the edge, not where the rest is black
        _states.AFog = !_states.Fog;
        _states.AFogStart = _states.FogStart;
        _states.AFogLength = _states.FogLength;
        _states.Shaded = true;
    }

    if (flags & RFLAGS_DISABLE_ZWRITE)
        _states.Zwrite = false;

    if ( (flags & RFLAGS_FX_ALPHA) && _states.AlphaBlend ) // COOP: smoke / debris sprites, blended whatever gfx.blending
    {
        _states.SrcBlend = GL_SRC_ALPHA;
        _states.DstBlend = GL_ONE_MINUS_SRC_ALPHA;
        _states.Stipple = false;
        if ( _states.Fog && FogEnd > 0.0 ) // fade them out, not to black
        {
            _states.Fog = false;
            _states.AFog = true;
            _states.AFogStart = _states.FogStart;
            _states.AFogLength = _states.FogLength;
        }
    }

    // style Reforged: the 1998 meshes take the atmosphere program (gfx_atmos.cpp; only in a level with it)
    // style Reforged: the floor atlases take UA Reforged's floor program (gfx_ground.cpp)
    // style Reforged: HD models with PBR materials take the V2 program (gfx_pbr.cpp)
    const bool v2 = V2Use(nod, flags);
    const bool gnd = !v2 && GroundUse(nod, flags);
    const bool atm = !v2 && !gnd && AtmosUse(flags);
    if ( v2 )
        _states.Prog = _v2Prog;
    else if ( gnd )
        _states.Prog = _gndProg;
    else if ( atm )
        _states.Prog = _atmStdProg;

    _states.DataBuf = nod->Mesh->glDataBuf;
    _states.IndexBuf = nod->Mesh->glIndexBuf;

    if ( _glowReplay ) // COOP (Remastered) GLOW: drawn again into the glow mask
        GlowReplayStates(nod);
    
    SetRenderStates(0);

    if ( _glowReplay )
        GlowSetUniforms();
    else if ( v2 )
        V2Setup(nod);
    else if ( gnd )
        GroundSetup(nod);
    else if ( atm )
        AtmosSetup(nod);

    SetModelViewMatrix(nod->TForm);

    Glext::GLVertexAttribPointer(_lastStates.Prog.PosLoc, 3, GL_FLOAT, GL_FALSE,  sizeof(TVertex), (void *)offsetof(TVertex, Pos));
    
    if (flags & RFLAGS_COMPUTED_COLOR)
        Glext::GLVertexAttribPointer(_lastStates.Prog.ColorLoc, 4, GL_FLOAT, GL_FALSE,  sizeof(TVertex), (void *)offsetof(TVertex, ComputedColor));
    else
        Glext::GLVertexAttribPointer(_lastStates.Prog.ColorLoc, 4, GL_FLOAT, GL_FALSE,  sizeof(TVertex), (void *)offsetof(TVertex, Color));
    
    if (flags & RFLAGS_TEXTURED)
    {
        if ( (flags & RFLAGS_DYNAMIC_TEXTURE) && nod->coordsID >= 0 )
            Glext::GLVertexAttribPointer(_lastStates.Prog.UVLoc, 2, GL_FLOAT, GL_FALSE,  sizeof(tUtV), (void *)(size_t)nod->Mesh->CoordsCache.at( nod->coordsID ).BufferPos);
        else
            Glext::GLVertexAttribPointer(_lastStates.Prog.UVLoc, 2, GL_FLOAT, GL_FALSE,  sizeof(TVertex), (void *)offsetof(TVertex, TexCoord));
    }
    
    CommitUBOParameters();    
    glDrawElements(GL_TRIANGLES, mesh->Indixes.size(), GLINDEXTYPE, NULL);
}

void GFXEngine::RenderNode(TRenderNode *node)
{
    if (!node)
        return;
    
    switch(node->Type)
    {
        case TRenderNode::TYPE_MESH:
            if (_vbo)
                RenderingMesh(node);
            else
                RenderingMeshOld(node);
            break;
            
        case TRenderNode::TYPE_PARTICLE:
        {
            if (_vbo)
                RenderingMesh(node);
            else
                RenderingMeshOld(node);
        }
            break;
            
        default:
            break;
    }
}

void GFXEngine::QueueRenderMesh(TRenderNode *nod)
{
    if (!nod)
        return;
    
    TMesh *mesh = nod->Mesh;    
    if (!mesh)
        return;
    
    uint32_t flags = nod->Flags;
    
    if (FogEnd > 0.0 && !(flags & RFLAGS_SKY))
    {
        nod->FogStart = FogEnd - FogLen;
        nod->FogLength = FogLen;
    }

    if (flags & RFLAGS_SKY)
        _renderSkyBoxList.push_back(nod);
    else if (flags & RFLAGS_ZEROTRACY)
        _renderZeroTracyList.push_back(nod);
    else if (flags & RFLAGS_LUMTRACY)
        _renderLumaTracyList.push_back(nod);
    else
        _renderSolidList.push_back(nod);
}

void GFXEngine::Rasterize(uint32_t RasterEtapes)
{
    PerfParts::Begin(PerfParts::SOLID);
    if (RasterEtapes & RASTER_SKY)
    {
        _renderSkyBoxList.sort(TRenderNode::CompareSolid);
        
        while(!_renderSkyBoxList.empty())
        {
            RenderNode( _renderSkyBoxList.front() );
            _renderSkyBoxList.pop_front();
        }
    }
    
    if (RasterEtapes & RASTER_SOLID)
    {
        _renderSolidList.sort(TRenderNode::CompareSolid);
        
        while(!_renderSolidList.empty())
        {
            RenderNode( _renderSolidList.front() );
            _renderSolidList.pop_front();
        }
    }
    
    if (RasterEtapes & RASTER_ZEROTR)
    {
        _renderZeroTracyList.sort(TRenderNode::CompareSolid);
        
        while(!_renderZeroTracyList.empty())
        {
            RenderNode( _renderZeroTracyList.front() );
            _renderZeroTracyList.pop_front();
        }
    }
    
    PerfParts::End(PerfParts::SOLID);
    if (RasterEtapes & RASTER_LUMATR)
    {
        PerfParts::Begin(PerfParts::TRANSP);
        _renderLumaTracyList.sort(TRenderNode::CompareTransparent);

        const bool glow = GlowLevel() > 0;
        while(!_renderLumaTracyList.empty())
        {
            if ( glow )
                GlowCollect( _renderLumaTracyList.front() );
            RenderNode( _renderLumaTracyList.front() );
            _renderLumaTracyList.pop_front();
        }

        DrawHdFx(); // COOP (Remastered): animated explosions (hdfx.cpp), over the game's transparent meshes
        PerfParts::End(PerfParts::TRANSP);
        PerfParts::Begin(PerfParts::GLOW);
        if ( glow )
            GlowApply(); // COOP (Remastered): bloom on the lights just drawn (gfx_glow.cpp)
        PerfParts::End(PerfParts::GLOW);
        _hdFx.clear();
        _hdTrails.clear();
    }
}

void GFXEngine::DrawHdFx(bool glowMask)
{
    if ( _hdFx.empty() && _hdTrails.empty() )
        return;
    static SDL_Surface *img[4] = {NULL, NULL, NULL, NULL};
    static bool tried = false;
    if ( !tried )
    {
        tried = true;
        img[0] = HdImage("data:hdui/FX_anim_fire.png");
        img[1] = HdImage("data:hdui/FX_anim_smoke.png");
        img[2] = HdImage("data:hdui/FX_tr_hot.png");   // trails: UA Reforged pack (CC BY-NC 4.0)
        img[3] = HdImage("data:hdui/FX_tr_smoke.png");
    }
    if ( !img[2] || !img[3] )
        _hdTrails.clear();
    if ( !img[0] || !img[1] )
        _hdFx.clear();
    if ( _hdFx.empty() && _hdTrails.empty() )
        return;
    GLuint tex[2] = {img[0] ? HudTexture(img[0]) : 0, img[1] ? HudTexture(img[1]) : 0};
    GLuint trTex[2] = {img[2] ? HudTexture(img[2]) : 0, img[3] ? HudTexture(img[3]) : 0};

    // smoke first, far to near (alpha blending), then the fire light (added: order does not matter)
    std::sort(_hdFx.begin(), _hdFx.end(), [](const HdFxQuad &a, const HdFxQuad &b)
    {
        if ( a.atlas != b.atlas )
            return a.atlas > b.atlas;
        return a.c.z > b.c.z;
    });

    GfxStates save = _states;
    SetModelViewMatrix( mat4x4f() ); // the corners are already in camera space
    _states.DepthTest = true;
    _states.Zwrite = false;
    _states.AlphaBlend = true;
    _states.AlphaTest = false;
    _states.TexBlend = 2;      // MODULATE: the vertex colour tints and fades
    _states.Shaded = true;
    _states.Fog = false;
    _states.Stipple = false;
    _states.LinearFilter = true;
    _states.Prog = _stdShaderProg;
    glDisable(GL_CULL_FACE); // these quads wind backwards: with culling on, the effects were not drawn at all

    // trails: smoke far to near (alpha), before the explosions; the hot parts (added) after them
    std::sort(_hdTrails.begin(), _hdTrails.end(), [](const HdTrailQuad &a, const HdTrailQuad &b)
    {
        if ( a.tex != b.tex )
            return a.tex > b.tex;
        return a.z > b.z;
    });
    auto drawTrails = [&](int which)
    {
        static std::vector<TVertex> batch;
        batch.clear();
        for (const HdTrailQuad &q : _hdTrails)
        {
            if ( q.tex != which )
                continue;
            TGLColor cl(q.r, q.g, q.b, q.a);
            for (int k = 0; k < 4; k++)
                batch.push_back(TVertex( q.p[k], tUtV(q.u[k], q.v[k]), cl ));
        }
        if ( batch.empty() )
            return;
        _states.Tex = trTex[which];
        _states.SrcBlend = GL_SRC_ALPHA;
        _states.DstBlend = which == 0 ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA;
        if ( glowMask && which == 1 ) // smoke hides the glow behind it, adds none
            _states.SrcBlend = GL_ZERO;
        DrawVtxBatch(batch); // one draw for all (sorted far to near)
    };
    drawTrails(1);

    int cur = -1;
    for (const HdFxQuad &q : _hdFx)
    {
        if ( q.atlas != cur )
        {
            cur = q.atlas;
            _states.Tex = tex[cur];
            _states.SrcBlend = GL_SRC_ALPHA;
            _states.DstBlend = cur == 0 ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA;
            if ( glowMask && cur == 1 ) // smoke hides the glow behind it, adds none
                _states.SrcBlend = GL_ZERO;
            SetRenderStates(0);
        }
        float u0 = (q.frame % 4) / 4.0f, v0 = (q.frame / 4) / 4.0f, du = 0.25f;
        float cs = cosf(q.rot) * q.s, sn = sinf(q.rot) * q.s;
        // corners: (-1,-1) (1,-1) (1,1) (-1,1) turned by rot; camera y grows downwards (v grows downwards)
        vec3f ax(cs, sn, 0), ay(-sn, cs, 0);
        TGLColor cl(q.r, q.g, q.b, q.a);
        std::array<TVertex, 4> vtx = {
            TVertex( q.c - ax - ay, tUtV(u0, v0), cl ),
            TVertex( q.c + ax - ay, tUtV(u0 + du, v0), cl ),
            TVertex( q.c + ax + ay, tUtV(u0 + du, v0 + du), cl ),
            TVertex( q.c - ax + ay, tUtV(u0, v0 + du), cl )
        };
        DrawVtxQuad(vtx);
    }
    drawTrails(0);
    glEnable(GL_CULL_FACE);
    _states = save;
    SetRenderStates(0);
}


void GFXEngine::raster_func207(int id, TileMap *t)
{
    _tiles[id] = t;
}

TileMap *GFXEngine::raster_func208(int id)
{
    return _tiles[id];
}

int GFXEngine::raster_func208(TileMap *t)
{
    if ( t )
    {
        for (int i = 0; i < 256; i++)
        {
            if (_tiles[i] == t)
                return i;
        }
    }
    return -1;
}

// COOP4: a player's mark in its colour. Warm saturated pixels (the orange of tile 136) take the colour,
// keeping their light; white, grey, black and blue stay
static inline void CoopRecolorPx(uint8_t &r, uint8_t &g, uint8_t &b, const SDL_Color &c)
{
    const int mx = std::max(r, std::max(g, b)), mn = std::min(r, std::min(g, b));
    if ( c.a == 254 && mx - mn < 60 && mx > 150 ) // the whites too (op 23 with bit 8): white -> the colour itself
    {
        r = c.r * mx / 255;
        g = c.g * mx / 255;
        b = c.b * mx / 255;
        return;
    }
    if ( mx - mn < 60 || r < g || g < b )
        return;
    r = mn + c.r * (mx - mn) / 255;
    g = mn + c.g * (mx - mn) / 255;
    b = mn + c.b * (mx - mn) / 255;
}

// COOP4 (Remastered): a recoloured copy of a part of an HD picture, kept for the next frames
static SDL_Surface *CoopRecolorCopy(SDL_Surface *img, float u0, float v0, float u1, float v1, const SDL_Color &c)
{
    static std::map<std::tuple<SDL_Surface *, int, int, uint32_t>, SDL_Surface *> cache;
    SDL_Rect r = {(int)(u0 * img->w + 0.5f), (int)(v0 * img->h + 0.5f), 0, 0};
    r.w = (int)(u1 * img->w + 0.5f) - r.x;
    r.h = (int)(v1 * img->h + 0.5f) - r.y;
    if ( r.w <= 0 || r.h <= 0 )
        return NULL;
    const auto key = std::make_tuple(img, r.x, r.y, (uint32_t)((c.r << 16) | (c.g << 8) | c.b));
    auto it = cache.find(key);
    if ( it != cache.end() )
        return it->second;

    SDL_Surface *out = SDL_CreateRGBSurfaceWithFormat(0, r.w, r.h, 32, SDL_PIXELFORMAT_RGBA32);
    if ( out )
    {
        SDL_BlendMode bm;
        SDL_GetSurfaceBlendMode(img, &bm);
        SDL_SetSurfaceBlendMode(img, SDL_BLENDMODE_NONE);
        SDL_BlitSurface(img, &r, out, NULL);
        SDL_SetSurfaceBlendMode(img, bm);
        SDL_LockSurface(out);
        for (int y = 0; y < out->h; y++)
        {
            uint8_t *p = (uint8_t *)out->pixels + y * out->pitch;
            for (int x = 0; x < out->w; x++, p += 4)
                CoopRecolorPx(p[0], p[1], p[2], c); // RGBA32: bytes R G B A
        }
        SDL_UnlockSurface(out);
    }
    cache[key] = out;
    return out;
}

// COOP4 (Classic): the same on the pixels just drawn
static void CoopRecolorRect(SDL_Surface *s, const Common::Rect &rc, const SDL_Color &c)
{
    const int x0 = std::max(0, rc.left), x1 = std::min(s->w, rc.right);
    const int y0 = std::max(0, rc.top), y1 = std::min(s->h, rc.bottom);
    const int bpp = s->format->BytesPerPixel;
    if ( bpp != 2 && bpp != 4 )
        return;
    for (int y = y0; y < y1; y++)
    {
        uint8_t *row = (uint8_t *)s->pixels + y * s->pitch;
        for (int x = x0; x < x1; x++)
        {
            uint32_t px = bpp == 4 ? ((uint32_t *)row)[x] : ((uint16_t *)row)[x];
            uint8_t r, g, b;
            SDL_GetRGB(px, s->format, &r, &g, &b);
            CoopRecolorPx(r, g, b, c);
            px = SDL_MapRGB(s->format, r, g, b);
            if ( bpp == 4 )
                ((uint32_t *)row)[x] = (((uint32_t *)row)[x] & s->format->Amask) | (px & ~s->format->Amask);
            else
                ((uint16_t *)row)[x] = px;
        }
    }
}

void GFXEngine::ProcessDrawSeq(const CmdStream &drawSeq, const CmdIncludes *includes)
{
    struct CmdStkEntr
    {
        const CmdStream &seq;
        const int32_t pos;
    };
    
    int v11;

    int bytesPerColor = Screen()->format->BytesPerPixel;

    int32_t curPos = 0;
    const CmdStream *curStream = &drawSeq;
    
    int w_pixels = Screen()->pitch / bytesPerColor;
    TileMap *tile = NULL;

    int x_out = 0;
    int y_out = 0;

    int x_out_txt = 0;
    int y_out_txt = 0;
    int txt_flag = 0;

    int y_pos_line = 0;
    int x_pos_line = 0;

    int halfWidth = _resolution.x / 2;
    int halfHeight = _resolution.y / 2;

    int line_width = 0;
    int line_height = 0;

    //if v11 = 0 - clone first column of tile  (count = line_width)
    //if v11 = 1 - normal copy of tile
    v11 = 1;


    int x_off = 0;
    int y_off = 0;

    int tileId = -1; // COOP: for the HD tiles (Remastered)
    bool recol = false; // COOP4: op 23, the next tile in a player's colour
    SDL_Color recolC = {255, 255, 255, 255};
    const bool hdTiles = Remaster() && LineSurface && ScreenSurface != BarSurface; // the top bar has its own surface

    std::stack<CmdStkEntr, std::vector<CmdStkEntr>> Stack; // COOP: vector (no heap until used; a deque allocated on every call)

    while ( 1 )
    {
        int v13 = FontUA::get_u8(*curStream, &curPos);

        if ( v13 )
        {
            Common::PointRect &chrr = tile->map[v13];

            int cpy_width;

            if ( line_width )
                cpy_width = line_width - x_off;
            else
                cpy_width = chrr.w - x_off;

            int cpy_height = line_height - y_off;

            //SDL_Rect srcR, dstR;
            Common::Rect dstR(x_out, y_out, x_out + cpy_width, y_out + cpy_height);            
            /*dstR.x = x_out;
            dstR.y = y_out;
            dstR.w = cpy_width;
            dstR.h = cpy_height;*/
            
            Common::Rect srcR;
            srcR.left = chrr.x + x_off;
            srcR.top = chrr.y + y_off;
            srcR.bottom = chrr.y + y_off + cpy_height;
            
            if (v11)
                srcR.right = chrr.x + x_off + cpy_width;
            else
                srcR.right = chrr.x + x_off + 1;
            
            // COOP (Remastered): a whole tile with an HD picture (DATA/HDUI/T<tileset>_<code>.png)
            // is drawn sharp at native resolution on the line layer instead
            // (also a part of it: clipped at a window edge)
            if ( TileDump && tileId >= 0 )
            {
                uint32_t key = (tileId << 16) | (v13 << 8) | (v11 ? 0 : 1);
                if ( !TileDump->count(key) )
                    (*TileDump)[key] = fmt::sprintf("ts %d code %d (%c) %s w %d h %d at %d,%d width %d", tileId, v13, v13 >= 32 && v13 < 127 ? v13 : '.',
                                                    v11 ? "tile" : "STRETCH", chrr.w, tile->h, x_out, y_out, cpy_width);
            }
            HdTileRef hd;
            const bool skinTs = tileId == 0 || tileId == 3 || tileId == 4 || tileId == 6 || tileId == 8 || tileId == 9 || (tileId >= 11 && tileId <= 13) || tileId == 24 || tileId == 25;
            // shell (HdText without HdSkin): its own HD pictures (S<tileset>_<code>.png), every tileset
            const bool shellHd = HdText && !HdSkin;
            const int hdSet = shellHd ? tileId + 256 : tileId;
            const bool hdOk = hdTiles && (!skinTs || HdSkin || shellHd);
            if ( hdOk && v11 && cpy_width > 0 && cpy_height > 0 && srcR.left >= chrr.x && srcR.right <= chrr.x + chrr.w &&
                 srcR.top >= chrr.y && srcR.bottom <= chrr.y + chrr.h )
                hd = HdTileAt(hdSet, v13);
            HdTileRef hdStretch; // a stretched tile (its first column repeated): the HD picture's middle column
            if ( hdOk && !v11 && (skinTs || tileId == 28 || shellHd) && cpy_width > 0 && cpy_height > 0 && srcR.top >= chrr.y && srcR.bottom <= chrr.y + chrr.h )
                hdStretch = HdTileAt(hdSet, v13);
            if ( hdStretch.img )
            {
                float uc = (hdStretch.u0 + hdStretch.u1) * 0.5f, dv = hdStretch.v1 - hdStretch.v0;
                HudImagePxSub(hdStretch.img, uc - 1e-5f, hdStretch.v0 + dv * (srcR.top - chrr.y) / chrr.h,
                              uc + 1e-5f, hdStretch.v0 + dv * (srcR.bottom - chrr.y) / chrr.h, x_out, y_out, cpy_width, cpy_height);
            }
            else if ( hd.img )
            {
                float du = hd.u1 - hd.u0, dv = hd.v1 - hd.v0;
                SDL_Surface *rc = recol ? CoopRecolorCopy(hd.img, hd.u0, hd.v0, hd.u1, hd.v1, recolC) : NULL;
                if ( rc )
                    HudImagePxSub(rc, (float)(srcR.left - chrr.x) / chrr.w, (float)(srcR.top - chrr.y) / chrr.h,
                                  (float)(srcR.right - chrr.x) / chrr.w, (float)(srcR.bottom - chrr.y) / chrr.h, x_out, y_out, cpy_width, cpy_height);
                else
                    HudImagePxSub(hd.img, hd.u0 + du * (srcR.left - chrr.x) / chrr.w, hd.v0 + dv * (srcR.top - chrr.y) / chrr.h,
                                  hd.u0 + du * (srcR.right - chrr.x) / chrr.w, hd.v0 + dv * (srcR.bottom - chrr.y) / chrr.h, x_out, y_out, cpy_width, cpy_height);
            }
            else if ( hdOk && v11 && !recol && !SwTileOld && cpy_width > 0 && cpy_height > 0 && srcR.Width() == cpy_width && srcR.Height() == cpy_height &&
                      SwTileGpu(tile->img->GetSwTex(), srcR, x_out, y_out) )
            {
                // COOP (Remastered, 08-12): a tile without HD picture, the 1998 one as a GPU piece (the big map can be cached)
                SwTileCount++;
                SwTileSeen.insert(std::make_pair((int)tileId, (int)v13));
            }
            else
            {
                MarkScreenRect(dstR);
                DrawFill(tile->img->GetSwTex(), srcR, Screen(), dstR);
                if ( recol )
                    CoopRecolorRect(Screen(), dstR, recolC);
            }
            recol = false;
                    
            /*srcR.h = cpy_height;
            
            if (v11)
                srcR.w = cpy_width;
            else
                srcR.w = 1;
            
            for(int i = 0; i < cpy_width; i += srcR.w)
            {
                SDL_BlitSurface(tile->img->GetSwTex(), &srcR, Screen(), &dstR);
                dstR.x += srcR.w;
            }*/     

            line_width = 0;
            x_off = 0;
            x_out += cpy_width;
            v11 = 1;
        }
        else // 0
        {
            int opcode = FontUA::get_u8(*curStream, &curPos);

            switch ( opcode )
            {
            case 0: // End
                
                if (Stack.empty())
                {
                    DrawScreenText();
                    return;
                }
                
                curPos = Stack.top().pos;
                curStream = &Stack.top().seq;
                
                Stack.pop();
                break;

            case 1: // x pos from center
                x_out = halfWidth + FontUA::get_s16(*curStream, &curPos);
                x_pos_line = x_out;

                y_pos_line = y_out;
                y_off = 0;

                line_height = tile->h;
                break;

            case 2: // y pos from center
                y_out = halfHeight + FontUA::get_s16(*curStream, &curPos);
                x_pos_line = x_out;

                y_pos_line = y_out;
                y_off = 0;

                line_height = tile->h;
                break;

            case 3: //xpos
                x_out = FontUA::get_s16(*curStream, &curPos);
                if ( x_out < 0 )
                    x_out += w_pixels;

                x_pos_line = x_out;
                y_pos_line = y_out;

                line_height = tile->h;
                y_off = 0;
                break;

            case 4: //ypos
                y_out = FontUA::get_s16(*curStream, &curPos);
                if ( y_out < 0 )
                    y_out += _resolution.y;

                x_pos_line = x_out;
                y_pos_line = y_out;

                line_height = tile->h;
                y_off = 0;
                break;

            case 5: //add to x pos
                x_out += FontUA::get_s16(*curStream, &curPos);
                break;

            case 6: //add to y pos
                y_out += FontUA::get_s16(*curStream, &curPos);
                break;

            case 7: //next line
                y_out = (line_height - y_off) + y_pos_line;
                y_pos_line = y_out;
                x_out = x_pos_line;

                y_off = 0;
                line_height = tile->h;
                break;

            case 8: // Select tileset
                tileId = FontUA::get_u8(*curStream, &curPos);
                tile = _tiles[tileId];
                break;

            case 9: // Include another cmdlist source
            {
                int azaza = FontUA::get_u8(*curStream, &curPos);
                Stack.push( {*curStream, curPos} );
                curPos = 0;
                curStream = includes->at(azaza);
            }
            break;

            case 10:
                line_width = FontUA::get_u8(*curStream, &curPos);

                v11 = 0;
                x_off = 0;

                break;

            case 11:

                line_width = FontUA::get_u8(*curStream, &curPos);

                v11 = 0;
                x_off = 0;

                line_width -= (x_out - x_pos_line);
                break;

            case 12: // Set x offset
                x_off = FontUA::get_u8(*curStream, &curPos);
                break;

            case 13: // Set x width
                line_width = FontUA::get_u8(*curStream, &curPos);
                break;

            case 14: // Set y offset
                y_off = FontUA::get_u8(*curStream, &curPos);
                break;

            case 15: // Set y height
                line_height = FontUA::get_u8(*curStream, &curPos);
                break;

            case 16: // Full reset tileset
                tileId = FontUA::get_u8(*curStream, &curPos);
                tile = _tiles[tileId];
                line_height = tile->h;
                y_off = 0;
                break;

            case 17:
                line_width = FontUA::get_s16(*curStream, &curPos);
                v11 = 0;
                x_off = 0;
                line_width -= (x_out - x_pos_line);
                break;

            case 18: // Add text
            {
                int block_width = FontUA::get_s16(*curStream, &curPos);
                int flag = txt_flag | FontUA::get_u16(*curStream, &curPos);
                
                int32_t sz = FontUA::get_u16(*curStream, &curPos);

                std::string txt;
                txt.assign((const char *)(curStream->data()) + curPos, sz);
                

                curPos += sz + 1;
                AddScreenText(txt, x_out_txt, y_out_txt, block_width, tile->h, flag);
            }
            break;

            case 19: // Copy current x/y pos for text output
                x_out_txt = x_out;
                y_out_txt = y_out;
                break;

            case 20: // Add txtout flag
                txt_flag |= FontUA::get_u16(*curStream, &curPos);
                break;

            case 21: // Delete txtout flag
                txt_flag &= ~(FontUA::get_u16(*curStream, &curPos));
                break;

            case 22: // set color for font
            {
                int r = FontUA::get_u16(*curStream, &curPos);

                int g = FontUA::get_u16(*curStream, &curPos);

                int b = FontUA::get_u16(*curStream, &curPos);

                AddScreenText("", r, g, b, 0, 0x20);
            }
            break;

            case 23: // COOP4: the next tile in a player's colour
            {
                const uint16_t r16 = FontUA::get_u16(*curStream, &curPos);
                recolC.r = r16 & 0xFF;
                recolC.a = (r16 & 0x100) ? 254 : 255; // 254: the whites too (CoopRecolorPx)
                recolC.g = FontUA::get_u16(*curStream, &curPos);
                recolC.b = FontUA::get_u16(*curStream, &curPos);
                recol = true;
            }
            break;
            }
        }
    }
}


void GFXEngine::raster_func210(const Common::FRect &arg)
{
    _clip = Common::Rect(   (arg.left + 1.0) * (_field_554 + -1.0),
                            (arg.top + 1.0) * (_field_558 + -1.0),
                            (arg.right + 1.0) * (_field_554 + -1.0),
                            (arg.bottom + 1.0) * (_field_558 + -1.0) );
    }

void GFXEngine::raster_func211(const Common::Rect &arg)
{
    _clip = Common::Rect(   _field_54c + arg.left,
                            _field_550 + arg.top,
                            _field_54c + arg.right,
                            _field_550 + arg.bottom );
}


void GFXEngine::BeginScene()
{
    SetRenderStates(2);
    
    SetProjectionMatrix( _frustum );
    SetModelViewMatrix( mat4x4f() );
    
    _sceneBeginned = 1;
}

// Draw transparent
void GFXEngine::EndScene()
{
    _sceneBeginned = 0;
    
    _states.FogClip = 0.0;
    _renderSkyBoxList.clear();
    _renderSolidList.clear();
    _renderZeroTracyList.clear();
    _renderLumaTracyList.clear();
    
    _renderNodesCache.Rewind();
}

size_t GFXEngine::raster_func217(SDL_Color color)
{
    //if ( !ColorCmp(color, Color(255, 255, 255, 255) ) )
    _field_4 = color;

    return 0;
}

void GFXEngine::raster_func218(rstr_218_arg *arg)
{
    Common::Rect sRect( (arg->rect1.left + 1.0) * (arg->bitm_intern->width / 2),
                        (arg->rect1.top + 1.0) * (arg->bitm_intern->height / 2),
                        (arg->rect1.right + 1.0) * (arg->bitm_intern->width / 2),
                        (arg->rect1.bottom + 1.0) * (arg->bitm_intern->height / 2) );

    Common::Rect dRect( (arg->rect2.left + 1.0) * _field_554,
                        (arg->rect2.top + 1.0) * _field_558,
                        (arg->rect2.right + 1.0) * _field_554,
                        (arg->rect2.bottom + 1.0) * _field_558 );

    MarkScreenRows(dRect.top, dRect.bottom);
    BlitScaleMasked(arg->bitm_intern->swTex, sRect, arg->bitm_intern2->swTex, arg->flg, Screen(), dRect);
}

void GFXEngine::raster_func221(const Common::Rect &arg)
{
    _inverseClip.left = _field_54c + arg.left;
    _inverseClip.top = _field_550 + arg.top;
    _inverseClip.right = _field_54c + arg.right;
    _inverseClip.bottom = _field_550 + arg.bottom;
}

void GFXEngine::BeginFrame()
{
    ClearScreenSurface();

    UpdateLineSurface();
    ClearLineSurface();
    HudReset();

    SetOutputViewport();

    bool saved = _states.Zwrite;
    
    _states.Zwrite = true;
    SetRenderStates(0);
    
    if (_colorEffects)
    {
        Glext::GLBindFramebuffer(GL_FRAMEBUFFER, 0);
    
        glClearColor(0, 0, 0, 0);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    
        Glext::GLBindFramebuffer(GL_FRAMEBUFFER, _fbo);
    }

    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    
    _states.Zwrite = saved;
    SetRenderStates(0);
    
    if (!_vbo)
    {
        glEnableClientState(GL_VERTEX_ARRAY);
        glEnableClientState(GL_COLOR_ARRAY);
    }
    
    _states.Prog = _stdShaderProg;
}

// COOP tests: UA_TESTPIX=<shots>: reads every frame as it is about to be shown and logs the 16 px cells that change in
// one frame and are back as they were in the next one or two (a blink that the list of what was drawn does not show).
// The first <shots> blinks of 12 cells or more are saved whole: env:snaps/pix<k>_a/b/c.ppm (before, during, after)
static void TestPixWatch(int W, int H)
{
    static const int shots = SDL_getenv("UA_TESTPIX") ? atoi(SDL_getenv("UA_TESTPIX")) : -1;
    if ( shots < 0 )
        return;
    const int CELL = 16, N = 4;
    const int cw = W / CELL, ch = H / CELL;
    static std::vector<uint8_t> full[N];
    static std::vector<uint8_t> sm[N];
    static int frame = 0, saved = 0, lw = 0, lh = 0;
    static uint32_t lastLog = 0;
    static int skipped = 0;
    if ( lw != W || lh != H ) { lw = W; lh = H; frame = 0; }
    const int cur = frame % N;
    full[cur].resize((size_t)W * H * 4);
    sm[cur].assign(cw * ch * 3, 0);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, full[cur].data());
    for (int cy = 0; cy < ch; cy++)
        for (int cx = 0; cx < cw; cx++)
        {
            int c[3] = {0, 0, 0};
            for (int y = 1; y < CELL; y += 3)
                for (int x = 1; x < CELL; x += 3)
                {
                    const uint8_t *px = &full[cur][((size_t)(cy * CELL + y) * W + cx * CELL + x) * 4];
                    c[0] += px[0]; c[1] += px[1]; c[2] += px[2];
                }
            for (int k = 0; k < 3; k++) sm[cur][(cy * cw + cx) * 3 + k] = c[k] / 25;
        }
    frame++;
    if ( frame < N )
        return;
    auto diff = [&](int a, int b, int i)
    {
        int d = 0;
        for (int k = 0; k < 3; k++) d = std::max(d, abs((int)sm[a][i * 3 + k] - (int)sm[b][i * 3 + k]));
        return d;
    };
    // frames: A = 3 ago, B = 2 ago, C = 1 ago, D = now
    const int A = (frame) % N, B = (frame + 1) % N, C = (frame + 2) % N, D = (frame + 3) % N;
    int n = 0, maxd = 0, x0 = W, y0 = H, x1 = 0, y1 = 0;
    for (int cy = 0; cy < ch; cy++)
        for (int cx = 0; cx < cw; cx++)
        {
            const int i = cy * cw + cx;
            const int d = diff(A, B, i);
            if ( d < 8 ) continue;
            if ( !((diff(A, C, i) <= 2) || (diff(A, D, i) <= 2 && diff(A, C, i) >= 8)) ) continue;
            n++;
            maxd = std::max(maxd, d);
            x0 = std::min(x0, cx * CELL); x1 = std::max(x1, (cx + 1) * CELL);
            y0 = std::min(y0, H - (cy + 1) * CELL); y1 = std::max(y1, H - cy * CELL);
        }
    if ( n < 3 )
        return;
    const uint32_t now = SDL_GetTicks();
    if ( n >= 12 && saved < shots && !GFXEngine::FlickerContext.empty() )
    {
        const int idx[3] = {A, B, C};
        for (int k = 0; k < 3; k++)
        {
            FSMgr::FileHandle *f = uaOpenFileAlloc(fmt::sprintf("env:snaps/pix%d_%c.ppm", saved, 'a' + k), "wb");
            if ( !f ) continue;
            std::string hd = fmt::sprintf("P6\n%d %d\n255\n", W, H);
            f->write(hd.data(), hd.size());
            std::vector<uint8_t> row(W * 3);
            for (int y = H - 1; y >= 0; y--)
            {
                for (int x = 0; x < W; x++)
                    for (int c = 0; c < 3; c++)
                        row[x * 3 + c] = full[idx[k]][((size_t)y * W + x) * 4 + c];
                f->write(row.data(), row.size());
            }
            delete f;
        }
        saved++;
        ypa_log_out("TESTPIX saved %d\n", saved - 1);
        frame = 0;
    }
    if ( now - lastLog < 200 )
    {
        skipped++;
        return;
    }
    lastLog = now;
    ypa_log_out("TESTPIX: %d cells blinked (max %d) at %d,%d-%d,%d, %d more since the last line | %s\n", n, maxd, x0, y0, x1, y1, skipped, GFXEngine::FlickerContext.c_str());
    skipped = 0;
}

void GFXEngine::EndFrame()
{       
    PerfParts::Begin(PerfParts::ENDFBO);
    if (_colorEffects > 1)
    {
        Glext::GLBindFramebuffer(GL_FRAMEBUFFER, 0);
        DrawFBO();
    }
    PerfParts::End(PerfParts::ENDFBO);

    PerfParts::Begin(PerfParts::GUIROOT);
    Gui::Root::Instance.Draw(Screen());
    PerfParts::End(PerfParts::GUIROOT);
    PerfParts::Begin(PerfParts::SCREEN);
    DrawScreenSurface();
    PerfParts::End(PerfParts::SCREEN);
    Gui::Root::Instance.HwCompose();

    if (_colorEffects == 1)
    {
        Glext::GLBindFramebuffer(GL_FRAMEBUFFER, 0);
        DrawFBO();
    }

    {
        const Common::Point real = System::GetResolution();
        TestPixWatch(real.x, real.y);
    }
    PerfParts::Begin(PerfParts::SWAP);
    PacePresent();
    System::Flip();
    PerfParts::End(PerfParts::SWAP);
    static uint64_t lastFlip = 0;
    uint64_t nowFlip = SDL_GetPerformanceCounter();
    PresentGapUs = lastFlip ? (nowFlip - lastFlip) * 1000000 / SDL_GetPerformanceFrequency() : 0;
    lastFlip = nowFlip;
}

namespace
{
struct FramePacer
{
    uint64_t next = 0;      // when the next image goes out (performance counter)
    uint64_t start = 0;     // when this frame started (after the first wait)
    uint64_t work[32] = {0}; // what the last frames took from start to present
    int wi = 0;
    bool presented = true;  // an image went out in this loop (only the first EndFrame of a loop waits)
};
FramePacer s_pace;

uint64_t PaceFreq()
{
    static const uint64_t f = SDL_GetPerformanceFrequency();
    return f;
}

void PaceWaitUntil(uint64_t t)
{
    uint64_t now;
    while ( (now = SDL_GetPerformanceCounter()) < t )
    {
        // sleep while far (Sleep(1) can take ~2 ms even with timeBeginPeriod(1)), then just yield
        uint64_t leftUs = (t - now) * 1000000 / PaceFreq();
        SDL_Delay(leftUs > 3000 ? 1 : 0);
    }
}
}

void GFXEngine::PaceFrameStart()
{
    const uint64_t period = FpsPeriodUs * PaceFreq() / 1000000;
    if ( !period )
    {
        s_pace.next = 0;
        s_pace.presented = false;
        s_pace.start = SDL_GetPerformanceCounter();
        return;
    }

    uint64_t now = SDL_GetPerformanceCounter();
    if ( !s_pace.presented )
    {
        // no image in the last loop (loading...): limit it as the old limiter did
        if ( s_pace.next == 0 || now > s_pace.next + period )
            s_pace.next = now;
        PaceWaitUntil(s_pace.next);
        s_pace.next += period;
        now = SDL_GetPerformanceCounter();
    }

    if ( s_pace.next == 0 || now > s_pace.next + period ) // late (loading, a slow frame): out as soon as ready
        s_pace.next = now;
    else
    {
        // start so as to be ready just in time: the slowest of the last 32 frames + 0.5 ms
        uint64_t est = 0;
        for (uint64_t w : s_pace.work)
            est = std::max(est, w);
        est += PaceFreq() / 2000;
        if ( s_pace.next > est )
            PaceWaitUntil(s_pace.next - est);
    }

    s_pace.presented = false;
    s_pace.start = SDL_GetPerformanceCounter();
}

void GFXEngine::PacePresent()
{
    if ( s_pace.presented ) // a second image in the same loop (splash screens): no wait
        return;
    s_pace.presented = true;

    const uint64_t period = FpsPeriodUs * PaceFreq() / 1000000;
    if ( !period || !s_pace.next )
        return;

    s_pace.work[s_pace.wi] = SDL_GetPerformanceCounter() - s_pace.start;
    s_pace.wi = (s_pace.wi + 1) % 32;
    PaceWaitUntil(s_pace.next);
    s_pace.next += period;
}

void GFXEngine::SetColorEffectsPowers(const std::vector<ColorFx> &arg)
{    
    if (arg.empty())
    {
        _normClr = vec3d(1.0, 1.0, 1.0);
        _invClr = vec3d(0.0, 0.0, 0.0);
    }
    else
    {
        _normClr = vec3d(0.0, 0.0, 0.0);
        _invClr = vec3d(0.0, 0.0, 0.0);

        for (ColorFx fx : arg)
        {
            switch(fx.Id)
            {
                case 4:
                case 5:
                case 7:
                    _invClr += _clrEff.at( fx.Id ) * fx.Pwr;
                    break;
                default:
                    _normClr += _clrEff.at( fx.Id ) * fx.Pwr;
                    break;
            }
        }
    }
}

bool GFXEngine::AllocTexture(ResBitmap *bitm)
{
    if (bitm->swTex && !bitm->hwTex)
    {
        LoadTimer lt("AllocTexture", std::to_string(bitm->width) + "x" + std::to_string(bitm->height));
        glGenTextures(1, &bitm->hwTex);
        BindTexNow(bitm->hwTex); // COOP: see ForgetBoundTex

        if (!bitm->hwTex)
        {
            return false;
        }

        _states.Tex = bitm->hwTex;
        SetRenderStates(0);

        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

        if (bitm->swTex->format->format == _pixfmt->format)
        {
            SDL_LockSurface(bitm->swTex);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, bitm->width, bitm->height, 0, _glPixfmt, _glPixtype, bitm->swTex->pixels);
            SDL_UnlockSurface(bitm->swTex);
        }
        else
        {
            SDL_Surface *conv = ConvertSDLSurface(bitm->swTex, _pixfmt);
            
            SDL_LockSurface(conv);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, bitm->width, bitm->height, 0, _glPixfmt, _glPixtype, conv->pixels);
            SDL_UnlockSurface(conv);
            
            SDL_FreeSurface(conv);
        }

        if (bitm->width > 256 && bitm->height > 256 && Glext::GLGenerateMipmap)
        {
            int levels = 0;
            for (int w = bitm->width; w > 256; w /= 2)
                levels++;
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, levels);
            Glext::GLGenerateMipmap(GL_TEXTURE_2D);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);

            static float maxAniso = -1.0;
            if (maxAniso < 0.0)
            {
                maxAniso = 0.0;
                if (SDL_GL_ExtensionSupported("GL_EXT_texture_filter_anisotropic"))
                    glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &maxAniso);
                if (maxAniso > 8.0)
                    maxAniso = 8.0;
            }
            if (maxAniso > 1.0)
                glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, maxAniso);

            s_mipTex.insert(bitm->hwTex);
        }
    }

    return true;
}

// COOP: before deleting a texture. GL unbinds a deleted texture and gives its name to the next new one,
// but the state cache still had it as bound: the next texture created with that name was not bound and
// its pictures (or a layer upload) went elsewhere (blinking HUD, black patches on the ground, 04-11)
void GFXEngine::ForgetBoundTex(GLuint t)
{
    if ( !t )
        return;
    if ( _lastStates.Tex == t )
    {
        glBindTexture(GL_TEXTURE_2D, 0);
        _lastStates.Tex = 0;
    }
    if ( _states.Tex == t )
        _states.Tex = 0;
}

// COOP: bind for an upload without trusting the state cache
void GFXEngine::BindTexNow(GLuint t)
{
    glBindTexture(GL_TEXTURE_2D, t);
    _lastStates.Tex = t;
}

void GFXEngine::FreeTexture(ResBitmap *bitm)
{
    if ( bitm->hwTex )
    {
        s_mipTex.erase(bitm->hwTex);
        ForgetBoundTex(bitm->hwTex);
        glDeleteTextures(1, &bitm->hwTex);
    }

    bitm->hwTex = 0;
}

void GFXEngine::display_func271(IDVPair *stak)
{

}

void GFXEngine::win3d_func274__sub0(FSMgr::FileHandle *fil)
{
    int bf_w = 0, bf_h = 0;

    uint8_t *buf = MakeScreenCopy(&bf_w, &bf_h);

    if (buf && bf_w && bf_h)
    {
        fil->printf("P6\n#YPA screenshot\n%d %d\n255\n", bf_w, bf_h);

        int lwidth = 3 * bf_w;

        for (int j = 0; j < bf_h; j++)
        {
            uint8_t *ln = buf + lwidth * (bf_h - 1 - j);

            for (int i = 0; i < bf_w; i++)
            {
                uint8_t *px = ln + i * 3;

                uint8_t r = px[0];
                uint8_t g = px[1];
                uint8_t b = px[2];

                fil->writeU8(r);
                fil->writeU8(g);
                fil->writeU8(b);
            }
        }

        free(buf);
    }
}

void GFXEngine::SaveScreenshot(const std::string & screenName)
{
    FSMgr::FileHandle *fil = uaOpenFileAlloc(fmt::sprintf("%s.ppm", screenName), "wb");
    if ( fil )
    {
        win3d_func274__sub0(fil);
        delete fil;
    }
}


void GFXEngine::windd_func320(IDVPair *)
{
}

void GFXEngine::windd_func321(IDVPair *)
{
}





char * GFXEngine::windd_func322__sub0(const char *box_title, const char *box_ok, const char *box_cancel, const char *box_startText, uint32_t timer_time, void (*timer_func)(int, int, int), void *timer_context, int replace, int maxLen)
{
    dprintf("MAKE ME %s\n","windd_func322__sub0");
    return NULL;
}

//Show DLGBox with edit field and get entered value
void GFXEngine::windd_func322(windd_dlgBox *dlgBox)
{
    windd_func320(NULL);

    dlgBox->result = windd_func322__sub0(
                         dlgBox->title,
                         dlgBox->ok,
                         dlgBox->cancel,
                         dlgBox->startText,
                         dlgBox->time,
                         dlgBox->timer_func,
                         dlgBox->timer_context,
                         dlgBox->replace,
                         dlgBox->maxLen);

    windd_func321(NULL);
}



const std::vector<TGFXDeviceInfo>& GFXEngine::GetDevices()
{
    return _devices;
}

void GFXEngine::SetDeviceByGUID(const std::string &guid, bool writefile)
{
    std::string guidWrite = guid;
    
    bool found = false;
    for( TGFXDeviceInfo &dev: _devices )
    {
        if (dev.guid == guid)
        {
            dev.isCurrent = true;
            found = true;
        }
        else
            dev.isCurrent = false;
    }
    
    if ( !found )
    {
        for( TGFXDeviceInfo &dev: _devices )
        {
            if (dev.guid == "<primary>")
            {
                dev.isCurrent = true;
                found = true;
                guidWrite = "<primary>";
            }
        }
        
        for( TGFXDeviceInfo &dev: _devices )
        {
            if (dev.guid == "<software>")
            {
                dev.isCurrent = true;
                found = true;
                guidWrite = "<software>";
            }
        }
        
        if (!_devices.empty())
        {
            TGFXDeviceInfo &dev = _devices[0];
            found = true;
            dev.isCurrent = true;
            guidWrite = dev.guid;
        }
    }
    
    if (writefile)
    {
        if (guidWrite == "<primary>" || guidWrite == "<software>")
            out_guid_to_file("env/guid3d.def", guidWrite);
        else
            out_guid_to_file("env/guid3d.def", "<error>");
    }
}



void GFXEngine::setWDD_cursor(int mode)
{
}

void GFXEngine::setWDD_disLowRes(int arg)
{
}

void GFXEngine::setWDD_16bitTex(int arg)
{
    out_yes_no_status("env/txt16bit.def", arg);
}

void GFXEngine::setWDD_drawPrim(int arg)
{
    out_yes_no_status("env/drawprim.def", arg);
}



int GFXEngine::getWDD_16bitTex()
{
    return _txt16bit;
}

int GFXEngine::getWDD_drawPrim()
{
    return _use_simple_d3d;
}

void GFXEngine::setW3D_texFilt(int arg)
{
    _filter = arg;
}

void GFXEngine::SetPalette(UA_PALETTE &newPal)
{
    _palette = newPal;
    
    _normClr = vec3d(1.0, 1.0, 1.0);
    _invClr = vec3d(0.0, 0.0, 0.0);
}

void GFXEngine::SetPen(SDL_Color pen)
{
    _field_4 = pen;
}

UA_PALETTE *GFXEngine::GetPalette()
{
    return &_palette;
}




void GFXEngine::draw2DandFlush()
{
    if (_colorEffects)
        Glext::GLBindFramebuffer(GL_FRAMEBUFFER, 0);
    
    Gui::Root::Instance.Draw(Screen());
    DrawScreenSurface();
    Gui::Root::Instance.HwCompose();

    ClearScreenSurface();
    ClearLineSurface();
    HudReset();

    if (_colorEffects)
        Glext::GLBindFramebuffer(GL_FRAMEBUFFER, _fbo);
}

void GFXEngine::matrixAspectCorrection(mat3x3 &inout, bool invert)
{
    if (invert)
    {
        inout.m00 *= _corrIW;
        inout.m01 *= _corrIW;
        inout.m02 *= _corrIW;
        inout.m10 *= _corrIH;
        inout.m11 *= _corrIH;
        inout.m12 *= _corrIH;
    }
    else
    {
        inout.m00 *= _corrW;
        inout.m01 *= _corrW;
        inout.m02 *= _corrW;
        inout.m10 *= _corrH;
        inout.m11 *= _corrH;
        inout.m12 *= _corrH;
    }
}

void GFXEngine::getAspectCorrection(float &cW, float &cH, bool invert)
{
    if (invert)
    {
        cW = _corrIW;
        cH = _corrIH;
    }
    else
    {
        cW = _corrW;
        cH = _corrH;
    }
}

void GFXEngine::setFrustumClip(float _near, float _far)
{
    if (_near != _frustumNear || _far != _frustumFar)
        _setFrustumClip(_near, _far);
}

void GFXEngine::_setFrustumClip(float _near, float _far)
{
    //-z * frustum
    _frustumNear = _near;
    _frustumFar = _far;
    
    _frustum = mat4x4f::UAFrustum(_near, _far);
}

void GFXEngine::ConvAlphaPalette(UA_PALETTE *dst, const UA_PALETTE &src, bool transp)
{
    for (uint16_t i = 0; i < dst->size(); i++)
    {
        SDL_Color &c = (*dst)[i];
        c = src[i];
        c.a = 255;

        if (c.r == 255 && c.g == 255 && c.b == 0)
        {
            c.a = 0;
            c.r = 0;
            c.g = 0;
            c.b = 0;
        }
        else
        {
            if (!can_destblend && can_srcblend && transp)
            {
                int mx = (c.r >= c.g) ? (c.r > c.b ? c.r: c.b) : (c.g > c.b ? c.g : c.b);

                if (mx <= 8)
                {
                    c.r = 0;
                    c.g = 0;
                    c.b = 0;
                    c.a = 0;
                }
                else
                {
                    float prm = mx;
                    c.r = 255.0 * (c.r / prm);
                    c.g = 255.0 * (c.g / prm);
                    c.b = 255.0 * (c.b / prm);
                    c.a = mx;
                }
            }
            else
            {
                c.a = 255;
            }
        }
    }
}

SDL_Surface *GFXEngine::CreateSurfaceScreenFormat(int width, int height)
{
#if SDL_VERSION_ATLEAST(2,0,5)
    return SDL_CreateRGBSurfaceWithFormat(0, width, height, _pixfmt->BitsPerPixel, _pixfmt->format);
#else
    return SDL_CreateRGBSurface(0, width, height, _pixfmt->BitsPerPixel, _pixfmt->Rmask, _pixfmt->Gmask, _pixfmt->Bmask, _pixfmt->Amask );
#endif
}

SDL_Surface *GFXEngine::ConvertToScreenFormat(SDL_Surface *src)
{
    return ConvertSDLSurface(src, _pixfmt);
}

SDL_Surface * GFXEngine::ConvertSDLSurface(SDL_Surface *src, const SDL_PixelFormat * fmt)
{
#if (SDL_COMPILEDVERSION == SDL_VERSIONNUM(2, 0, 12))
    /***
     * Workaround for bug with convertation of surface with palette introduced
     * in SDL2 2.0.12 and fixed soon but after release.
     ***/
    if (src->format->BytesPerPixel == 1)
    {
#if SDL_VERSION_ATLEAST(2,0,5)
        SDL_Surface *tmp = SDL_CreateRGBSurfaceWithFormat(0, src->w, src->h, fmt->BitsPerPixel, fmt->format);
#else
        SDL_Surface *tmp = SDL_CreateRGBSurface(0, src->w, src->h, fmt->BitsPerPixel, fmt->Rmask, fmt->Gmask, fmt->Bmask, fmt->Amask );
#endif
        SDL_BlendMode blend = SDL_BLENDMODE_NONE;
        SDL_GetSurfaceBlendMode(src, &blend);
        SDL_SetSurfaceBlendMode(src, SDL_BLENDMODE_NONE);
        SDL_BlitSurface(src, NULL, tmp, NULL);
        SDL_SetSurfaceBlendMode(src, blend);
        return tmp;
    }
    else
        return SDL_ConvertSurface(src, fmt, 0);
#else
    return SDL_ConvertSurface(src, fmt, 0);
#endif
}

void GFXEngine::fpsLimitter(int value)
{
    if (value > 1000)
        FpsMaxTicks = 0;
    else if (value <= 0)
        FpsMaxTicks = 0;
    else
        FpsMaxTicks = 1000/value;
    FpsPeriodUs = FpsMaxTicks ? 1000000 / value : 0;
}

const std::vector<int> &GFXEngine::MaxFpsSteps()
{
    static const std::vector<int> steps = {0, 30, 60, 75, 90, 120, 144, 165, 240, 1000};
    return steps;
}

bool GFXEngine::VsyncSetting() const
{
    if ( _vsyncSet < 0 )
        LoadScalePcts();
    return _vsyncSet != 0;
}

int GFXEngine::MaxFpsSetting() const
{
    if ( _maxFpsSet < 0 )
        LoadScalePcts();
    return _maxFpsSet;
}

int GFXEngine::MonitorHz() const
{
    SDL_Window *win = SDL_GL_GetCurrentWindow();
    SDL_DisplayMode m;
    int idx = win ? SDL_GetWindowDisplayIndex(win) : 0;
    if ( SDL_GetCurrentDisplayMode(idx < 0 ? 0 : idx, &m) == 0 && m.refresh_rate > 0 )
        return m.refresh_rate;
    return 60;
}

void GFXEngine::ApplyFrameRate()
{
    bool vs = VsyncSetting();
    int fps = MaxFpsSetting();
    SDL_GL_SetSwapInterval(vs ? 1 : 0);
    if ( fps == 0 )
        fps = vs ? 0 : MonitorHz(); // Auto
    else if ( fps >= 1000 )
        fps = 0;
    FpsMaxTicks = fps ? std::max(1, 1000 / fps) : 0;
    FpsPeriodUs = fps ? 1000000 / fps : 0;
    ypa_log_out("COOP: vsync %d, max fps %d (setting %d, monitor %d Hz)\n", vs ? 1 : 0, fps, MaxFpsSetting(), MonitorHz());
    static bool glLogged = false; // COOP: which card and driver (04-11: the HUD blinks with VSync on the copilot's PC)
    if ( !glLogged )
    {
        glLogged = true;
        const char *vnd = (const char *)glGetString(GL_VENDOR), *rnd = (const char *)glGetString(GL_RENDERER), *ver = (const char *)glGetString(GL_VERSION);
        ypa_log_out("COOP GL: %s | %s | %s\n", vnd ? vnd : "?", rnd ? rnd : "?", ver ? ver : "?");
    }
}

void GFXEngine::SetFrameRate(bool vsync, int maxFps)
{
    if ( _uiScalePct < 0 )
        LoadScalePcts();
    _vsyncSet = vsync ? 1 : 0;
    _maxFpsSet = maxFps < 0 ? 0 : maxFps;
    SaveScalePcts();
    ApplyFrameRate();
}


}


TileMap::TileMap()
{
    img = NULL;
    h = 0;
}
    
TileMap::~TileMap()
{
    if (img)
        img->Delete();
}

void TileMap::Draw(SDL_Surface *surface, const Common::Point &pos, uint8_t c)
{
    SDL_Rect src = map[c];
    SDL_Rect dst = pos;
    SDL_BlitSurface(img->GetSwTex(), &src, surface, &dst);
}

void TileMap::Draw(SDL_Surface *surface, const Common::PointRect &pos, uint8_t c)
{
    SDL_Rect src = map[c];
    if (src.w > pos.w)
        src.w = pos.w;
    if (src.h > pos.h)
        src.h = pos.h;    
    SDL_Rect dst = pos;
    SDL_BlitSurface(img->GetSwTex(), &src, surface, &dst);
}

void TileMap::Draw(SDL_Surface *surface, const Common::Rect &pos, uint8_t c)
{
    SDL_Rect src = map[c];
    if (src.w > pos.Width())
        src.w = pos.Width();
    if (src.h > pos.Height())
        src.h = pos.Height();    
    SDL_Rect dst = pos;
    SDL_BlitSurface(img->GetSwTex(), &src, surface, &dst);
}

void TileMap::Fill(SDL_Surface *surface, const Common::Rect &rect, uint8_t c)
{
    GFX::Engine.DrawFill(img->GetSwTex(), map[c], surface, rect);
}

void TileMap::Fill(SDL_Surface *surface, const Common::PointRect &rect, uint8_t c)
{
    GFX::Engine.DrawFill(img->GetSwTex(), map[c], surface, rect);
}

void TileMap::FillColumn(SDL_Surface *surface, const Common::Rect &rect, uint8_t c)
{
    Common::PointRect sPRect = map[c];
    sPRect.w = 1;
    GFX::Engine.DrawFill(img->GetSwTex(), sPRect, surface, rect);
}

void TileMap::FillColumn(SDL_Surface *surface, const Common::PointRect &rect, uint8_t c)
{
    Common::PointRect sPRect = map[c];
    sPRect.w = 1;
    GFX::Engine.DrawFill(img->GetSwTex(), sPRect, surface, rect);
}

int TileMap::GetWidth(uint8_t c) const
{
    return map[c].w;
}

int TileMap::GetWidth(const std::string &str) const
{
    int wdth = 0;
    for (uint8_t c : str)
        wdth += map[c].w;
    return wdth;
}

Common::Point TileMap::GetSize(uint8_t c) const
{
    return Common::Point(map[c].w, h);
}












namespace GFX
{

GfxMode::GfxMode(GfxMode &&g)
{
    w = std::move(g.w);
    h = std::move(g.h);
    bpp = std::move(g.bpp);
    mode = std::move(g.mode);
    name = std::move(g.name);
    windowed = std::move(g.windowed);
}

GfxMode::GfxMode(const GfxMode &g)
{
    w = g.w;
    h = g.h;
    bpp = g.bpp;
    mode = g.mode;
    name = g.name;
    windowed = g.windowed;
}

GfxMode::GfxMode(const Common::Point &sz)
: w(sz.x), h(sz.y)
{
    name = GenName(w, h);
}

GfxMode& GfxMode::operator=(const GfxMode &g)
{
    w = g.w;
    h = g.h;
    bpp = g.bpp;
    mode = g.mode;
    name = g.name;
    windowed = g.windowed;
    return *this;
}

GfxMode::operator bool() const
{
    if (w == 0 || h == 0)
        return false;
    return true;
}

bool GfxMode::operator==(const GfxMode &g) const
{
    return (w == g.w && h == g.h);
}

bool GfxMode::operator==(const Common::Point &g) const
{
    return (w == g.x && h == g.y);
}

bool GfxMode::operator!=(const GfxMode &g) const
{
    return w != g.w || h != g.h;
}

bool GfxMode::operator!=(const Common::Point &g) const
{
    return w != g.x || h != g.y;
}

bool GfxMode::SortCompare(const GfxMode &a, const GfxMode &b)
{
    if (a.w > b.w)
        return true;
    else if (a.w == b.w && a.h > b.h)
        return true;
    return false;
}

std::string GfxMode::GenName(int w, int h)
{
    return fmt::sprintf("%d x %d", w, h);
}




void GFXEngine::AddGfxMode(const GfxMode &md)
{
    for (const GfxMode &m : graphicsModes)
    {
        if ( m.w == md.w && m.h == md.h )
            return;
    }

    graphicsModes.push_back(md);
}


uint32_t GFXEngine::CursPix(uint8_t *data, int ofs, int bpp)
{
    switch (bpp)
    {
    case 1:
        return (data[ofs / 8] >> (7 - ofs % 8)) & 1;
    case 2:
        return (data[ofs / 4] >> ((3 - ofs % 4) << 1)) & 3;
    case 4:
        return (data[ofs / 2] >> ((1 - ofs % 2) << 2)) & 15;
    case 8:
        return data[ofs];
    case 16:
        return data[2 * ofs] | data[2 * ofs + 1] << 8;
    case 24:
        return data[3 * ofs] | data[3 * ofs + 1] << 8 | data[ 3 * ofs + 2] << 16;
    case 32:
        return data[4 * ofs] | data[4 * ofs + 1] << 8 | data[4 * ofs + 2] << 16 | data[4 * ofs + 3] << 24;
    }

    return 0;
}

SDL_Cursor *GFXEngine::LoadCursor(const std::string &name)
{
    FSMgr::FileHandle *fil = uaOpenFileAlloc( fmt::sprintf("res/%s.cur", name) , "rb");

    UA_PALETTE pal;

    if (!fil)
        return NULL;

    fil->readU16L();
    if (fil->readU16L() != 2)
    {
        delete fil;
        return NULL;
    }

    fil->readU16L(); //count

    //Only first entry
    fil->readU8(); //w
    fil->readU8(); //h
    fil->readU8(); //color count
    fil->readU8(); //reserved
    int hotX = fil->readU16L();
    int hotY = fil->readU16L();
    fil->readU32L(); //size
    int off = fil->readU32L();

    //seek to cursor
    fil->seek(off, SEEK_SET);

    //read InfoHeader
    fil->readU32L(); //header size
    int bmpw = fil->readS32L();
    int bmph = fil->readS32L();
    fil->readU16L(); //planes
    int bitcount = fil->readU16L();
    fil->readU32L(); //compression
    fil->readU32L(); //imagesize
    fil->readU32L(); //XpixelsPerM
    fil->readU32L(); //YpixelsPerM
    int clrused = fil->readU32L(); //ColorsUsed
    fil->readU32L(); //ColorsImportant

    // read pallete
    int palcnt = 0;
    if (clrused == 0 || bitcount < 16)
    {
        palcnt = clrused != 0 ? clrused : 1 << bitcount;

        for (int i = 0; i < palcnt; i++)
        {
            pal[i].r = fil->readU8();
            pal[i].g = fil->readU8();
            pal[i].b = fil->readU8();
            fil->readU8(); //reserved
        }
    }

    int width = bmpw;
    int height = abs(bmph)/2;

    int imgsz = height * width * bitcount / 8;
    int mask_size = height * width / 8;

    uint8_t *data = (uint8_t *)malloc(imgsz);
    uint8_t *mask = (uint8_t *)malloc(mask_size);

    fil->read(data, imgsz);
    fil->read(mask, mask_size);

    delete fil;


    SDL_Surface *cursr = SDL_CreateRGBSurface(0, width, height, 32, 0xFF, 0xFF00, 0xFF0000, 0xFF000000);

    for (int y = 0; y < height; y++)
    {
        int invY = height - 1 - y;
        uint8_t *row = (uint8_t *)cursr->pixels + y * cursr->pitch;

        for (int x = 0; x < width; x++)
        {
            if (palcnt > 0)
            {
                int idx = CursPix(data, invY * width + x, bitcount);
                int alph = CursPix(mask, invY * width + x, 1);
                row[x * 4 + 0] = pal[ idx ].r;
                row[x * 4 + 1] = pal[ idx ].g;
                row[x * 4 + 2] = pal[ idx ].b;
                row[x * 4 + 3] = (1 - alph) * 255;
            }
            else
            {
                uint32_t clr = CursPix(data, invY * width + x, bitcount);
                int alph = CursPix(mask, invY * width + x, 1);
                row[x * 4 + 0] = clr & 0xFF;
                row[x * 4 + 1] = (clr >> 8) & 0xFF;
                row[x * 4 + 2] = (clr >> 16) & 0xFF;
                row[x * 4 + 3] = (1 - alph) * 255;
            }
        }
    }

    free(data);
    free(mask);

    SDL_Cursor* cursor = SDL_CreateColorCursor(cursr, hotX, hotY);

    SDL_FreeSurface(cursr);

    return cursor;
}

void GFXEngine::Init()
{
    StaticInit();
    
    _glext = Glext::init();
    
    SetDeviceByGUID( read_guid("env/guid3d.def") );
    
    System::EventsAddHandler(EventsWatcher);
    
    System::IniConf::ReadFromNucleusIni();
    
    _vbo = System::IniConf::GfxVBO.Get<bool>();
    _colorEffects = System::IniConf::GfxColorEffects.Get<int32_t>();
    
    if (!_glext)
    {
        _colorEffects = 0;
        _vbo = false;
    }
    
    if (_vbo)
    {
        Glext::GLGenVertexArrays(1, &_globalVao);
        Glext::GLBindVertexArray(_globalVao);
        
        Glext::GLGenBuffers(1, &_vboParams);
        Glext::GLBindBuffer(GL_UNIFORM_BUFFER, _vboParams);
        Glext::GLBufferData(GL_UNIFORM_BUFFER, _vboParamsSize, NULL, GL_STREAM_DRAW); 
        
        Glext::GLBindBufferBase(GL_UNIFORM_BUFFER, _vboParamsBlockBinding, _vboParams);
    }
    
    std::array<Common::Point, 17> checkModes
    {{
        {640, 480},     {800, 600},     {1024, 768},    {1280, 1024}, 
        {1440, 1050},   {1600, 1200},   {720, 480},     {852, 480}, 
        {1280, 720},    {1366, 768},    {1600, 900},    {1920, 1080}, 
        {1920, 1200},   {2560, 1080},   {2560, 1440},   {3440, 1440},
        {3840, 2160}
     }};
    
    graphicsModes.reserve(checkModes.size());

    for(Common::Point m : checkModes)
    {
        SDL_DisplayMode target, closest;

        target.w = m.x;
        target.h = m.y;
        target.format = _pixfmt->format;
        target.refresh_rate = 0;
        target.driverdata   = 0;

        if (SDL_GetClosestDisplayMode(0, &target, &closest) )
        {
            GfxMode mode;
            mode.w = closest.w;
            mode.h = closest.h;
            mode.mode = closest;
            mode.bpp = _pixfmt->BytesPerPixel;
            mode.name = GfxMode::GenName(mode.w, mode.h);

            AddGfxMode(mode);
        }
    }
    
    // Force to add custom resolutions
    std::vector<std::string> customModes = Stok::Split(System::IniConf::GfxAdditionalModes.Get<std::string>(), ",");
    for (std::string mod : customModes)
    {
        std::vector<std::string> vals = Stok::Split(mod, ":-x \t");
        if (vals.size() >= 2)
        {
            SDL_DisplayMode target, closest;
            
            target.w = std::stoi(vals[0]);
            target.h = std::stoi(vals[1]);
            target.format = _pixfmt->format;
            target.refresh_rate = 0;
            target.driverdata   = 0;

            GfxMode mode;
            mode.w = target.w;
            mode.h = target.h;
            mode.mode = target;
            mode.bpp = _pixfmt->BytesPerPixel;
            mode.name = GfxMode::GenName(mode.w, mode.h);
                
            if (SDL_GetClosestDisplayMode(0, &target, &closest) )
            {
                mode.mode = closest;
                mode.bpp = SDL_BYTESPERPIXEL(closest.format) * 8;
                mode.name = GfxMode::GenName(mode.w, mode.h);
            }
            
            AddGfxMode(mode);
        }
    }
    
    

    std::sort(graphicsModes.begin(), graphicsModes.end(), GfxMode::SortCompare);
    
    cursors[0] = LoadCursor("Pointer");
    cursors[1] = LoadCursor("Cancel");
    cursors[2] = LoadCursor("Select");
    cursors[3] = LoadCursor("Attack");
    cursors[4] = LoadCursor("Goto");
    cursors[5] = LoadCursor("Disk");
    cursors[6] = LoadCursor("New");
    cursors[7] = LoadCursor("Add");
    cursors[8] = LoadCursor("Control");
    cursors[9] = LoadCursor("Beam");
    cursors[10] = LoadCursor("Build");

    IDVList stak { {ATT_WIDTH,  (int32_t)640},
            {ATT_HEIGHT, (int32_t)480} };
    func0( stak );

    RecreateScreenSurface();
    Gui::Instance.SetScreenSize(GetScreenSize());
    
    LoadPalette(System::IniConf::GfxPalette.Get<std::string>());

    if (_vbo)
    {
        _stdPsShader = CompileShader(GL_FRAGMENT_SHADER, _stdPShaderText);
        _stdVsShader = CompileShader(GL_VERTEX_SHADER,   _stdVShaderText);
        uint32_t progID = Glext::GLCreateProgram();
        
        Glext::GLAttachShader(progID, _stdPsShader);
        Glext::GLAttachShader(progID, _stdVsShader);
        Glext::GLLinkProgram(progID);
        
        _stdShaderProg = TShaderProg( progID );
        
        BindVBOParameters(_stdShaderProg);
    }

    if (_colorEffects > 0)
    {
        Glext::GLGenFramebuffers(1, &_fbo);
        Glext::GLBindFramebuffer(GL_FRAMEBUFFER, _fbo);

        glGenTextures(1, &_fboTex);
        glBindTexture(GL_TEXTURE_2D, _fboTex);

        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

        glTexImage2D(GL_TEXTURE_2D, 0, FBOTEXTYPE, 640, 480, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);


        Glext::GLGenRenderbuffers(1, &_fbod);
        Glext::GLBindRenderbuffer(GL_RENDERBUFFER, _fbod);
        Glext::GLRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, 640, 480);

        
        Glext::GLFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, _fbod);

        Glext::GLFrameBufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, _fboTex, 0);

        Glext::GLBindRenderbuffer(GL_RENDERBUFFER, 0);
        glBindTexture(GL_TEXTURE_2D, 0);
        _lastStates.Tex = 0; // COOP: bound outside the state cache
        Glext::GLBindFramebuffer(GL_FRAMEBUFFER, 0);

        if (_vbo)
        {
            _psShader = LoadShader(GL_FRAGMENT_SHADER, "res/clreff_vbo.ps");
            _vsShader = LoadShader(GL_VERTEX_SHADER, "res/clreff_vbo.vs");
        }
        else
        {
            _psShader = LoadShader(GL_FRAGMENT_SHADER, "res/clreff.ps");
            _vsShader = LoadShader(GL_VERTEX_SHADER, "res/clreff.vs");
        }

        uint32_t progID = Glext::GLCreateProgram();
        
        Glext::GLAttachShader(progID, _psShader);
        Glext::GLAttachShader(progID, _vsShader);
        Glext::GLLinkProgram(progID);
        
        _colorEffectsShaderProg = TColorEffectsProg(progID);
        
        if (_vbo)
            BindVBOParameters(_colorEffectsShaderProg);
    }
    
}

void GFXEngine::Deinit()
{
    if ( _font.ttfFont )
    {
        TTF_CloseFont(_font.ttfFont);
        _font.ttfFont = NULL;
    }
    
    if (ScreenSurface)
        SDL_FreeSurface(ScreenSurface);
    
    ScreenSurface = NULL;
    _screenMain = NULL;
    
    if (_stdQuadDataBuf)
        Glext::GLDeleteBuffers(1, &_stdQuadDataBuf);
    
    _stdQuadDataBuf = 0;
    
    if (_stdQuadIndexBuf)
        Glext::GLDeleteBuffers(1, &_stdQuadIndexBuf);
    
    _stdQuadIndexBuf = 0;
    
    if (_stdShaderProg.ID)
        Glext::GLDeleteProgram(_stdShaderProg.ID);
    
    if (_stdVsShader)
        Glext::GLDeleteShader(_stdVsShader);
    
    if (_stdPsShader)
        Glext::GLDeleteShader(_stdPsShader);
    
    _stdShaderProg.ID = 0;
    _stdVsShader = 0;
    _stdPsShader = 0;   
    
    if (_colorEffectsShaderProg.ID)
        Glext::GLDeleteProgram(_colorEffectsShaderProg.ID); 
    
    if (_psShader)
        Glext::GLDeleteShader(_psShader);
    
    if (_vsShader)
        Glext::GLDeleteShader(_vsShader);
    
    _colorEffectsShaderProg.ID = 0;
    _vsShader = 0;
    _psShader = 0;
}

GFXEngine::~GFXEngine()
{
    Deinit();
}

static std::atomic<int> s_fullRefresh(0); // frames left that clear and upload the 2D and line layers whole
// COOP: both layers cleared and uploaded whole every frame, as upstream (~0.5 ms). Uploading only the
// bands drawn blinked with VSync on (HUD and black patches, mostly after changing windows or opening
// and closing the map; 04-11, checked with a build doing this): the driver with frames queued
// 05-11: ring of 3 textures instead (UploadRing; whole every frame = ~25 MB at 3440x1440, 74-120 fps on
// an RTX 2070 Super); UA_FULLUPLOAD=1 goes back to whole layers every frame, to compare
static const bool s_fullUpload = SDL_getenv("UA_FULLUPLOAD") && SDL_getenv("UA_FULLUPLOAD")[0] == '1';

int GFXEngine::EventsWatcher(void *, SDL_Event *event)
{
    switch(event->type)
    {
    case SDL_WINDOWEVENT:
    {
        switch(event->window.event)
        {
        case SDL_WINDOWEVENT_RESIZED:
        case SDL_WINDOWEVENT_SIZE_CHANGED:
            Instance.UpdateFBOSizes();
            s_fullRefresh = 4;
            break;
        // COOP: coming back to the window the driver may have lost what the textures of the 2D and line
        // layers had; only the bands drawn are uploaded each frame, so the rest stayed wrong (blinking
        // after changing windows, 04-11): clear and upload everything for a few frames
        case SDL_WINDOWEVENT_FOCUS_GAINED:
        case SDL_WINDOWEVENT_SHOWN:
        case SDL_WINDOWEVENT_EXPOSED:
        case SDL_WINDOWEVENT_RESTORED:
        case SDL_WINDOWEVENT_MAXIMIZED:
            s_fullRefresh = 4;
            break;
        default:
            break;
        }

    }
    break;
    }
    
    return 1; // This event can be passed to another event watcher
}

// Size of the Remastered cursors for this screen (48 px at 1440 lines), 0 in Classic
int GFXEngine::HdCursorPx() const
{
    if ( !Remaster() || !LineSurface )
        return 0;
    static const int sizes[] = {32, 40, 48, 56, 64, 80, 96};
    const float want = LineSurface->h * 48.0f / 1440.0f;
    int best = sizes[0];
    for (int s : sizes)
        if ( fabs(s - want) < fabs(best - want) )
            best = s;
    return best;
}

SDL_Cursor *GFXEngine::HdCursor(int id, int px)
{
    static const struct { const char *name; int hotX, hotY; } info[11] = {
        {"Pointer", 0, 0}, {"Cancel", 8, 8}, {"Select", 3, 3}, {"Attack", 0, 0}, {"Goto", 0, 0}, {"Disk", 8, 8},
        {"New", 0, 0}, {"Add", 0, 0}, {"Control", 0, 0}, {"Beam", 0, 0}, {"Build", 0, 0} };

    if ( px != _hdCursorPx )
    {
        for (SDL_Cursor *&c : _hdCursors)
        {
            if ( c && SDL_GetCursor() != c )
                SDL_FreeCursor(c);
            c = NULL;
        }
        _hdCursorPx = px;
    }

    if ( !_hdCursors[id] )
    {
        SDL_Surface *img = HdImage( fmt::sprintf("data:hdui/CUR_%s_%d.png", info[id].name, px) );
        if ( img )
            _hdCursors[id] = SDL_CreateColorCursor(img, info[id].hotX * px / 32, info[id].hotY * px / 32);
        ypa_log_out("COOP cursor %s %d px: %s\n", info[id].name, px, _hdCursors[id] ? "ok" : "missing");
    }
    return _hdCursors[id];
}

void GFXEngine::SetCursor(int curID, int force)
{
    int sett = 0;

    if ( force )
        sett = 1;
    else if ( curID != CurrentCursorID )
        sett = 1;
    else if ( curID && HdCursorPx() != _shownCursorKey ) // COOP: the style or the screen changed
        sett = 1;

    if ( sett )
    {
        if ( curID == 0 )
            SDL_ShowCursor(SDL_DISABLE);
        else if ( curID <= 11 )
        {
            // COOP (Remastered): the new ones; if one is missing, the original
            const int hdPx = HdCursorPx();
            SDL_Cursor *cur = hdPx ? HdCursor(curID - 1, hdPx) : NULL;
            if ( !cur )
                cur = cursors[curID - 1];
            _shownCursorKey = hdPx;

            if ( cur )
                SDL_SetCursor( cur );

            if (!CurrentCursorID)
                SDL_ShowCursor(SDL_ENABLE);
        }

    }

    CurrentCursorID = curID;
}

GfxMode GFXEngine::sub_41F68C()
{
    for (const GfxMode &m : graphicsModes)
    {
        if (m.w == 640 && m.h == 480)
            return m;
    }

    return graphicsModes.front();
}


GfxMode GFXEngine::windd_func0__sub0(const std::string &file)
{
    FSMgr::FileHandle *fil = uaOpenFileAlloc(file, "r");

    if ( fil )
    {
        std::string line;
        if ( fil->ReadLine(&line) )
        {
            size_t pos = line.find_first_of("\n\r");
            
            if (pos != std::string::npos)
                line.erase(pos);
            
            bool windowed = false;
            pos = line.find("Windowed");
            
            if (pos != std::string::npos && pos >= 1)
            {
                windowed = true;
                line.erase(pos - 1);
            }           

            for (const GfxMode &m : graphicsModes)
            {
                if ( StriCmp(m.name, line) == 0 )
                {
                    GfxMode tmp = m;
                    tmp.windowed = windowed;
                    return tmp;
                }
            }
        }
        delete fil;
    }

    return sub_41F68C();
}

int GFXEngine::GetGfxModeIndex(const Common::Point &res)
{
    int i = 0;
    for (const GfxMode &m : graphicsModes)
    {
        if (m == res)
            return i;
        ++i;
    }
    return -1;
}

void GFXEngine::SetResolution(const Common::Point &res, bool windowed)
{
    const bool shell = _shellModeNext;
    _shellModeNext = false;

    if (GfxSelectedMode == res && GfxSelectedMode.windowed == windowed && !_scaleDirty && shell == _shellModeCur)
        return;
    
    UA_PALETTE *screen_palette = GetPalette();

    UA_PALETTE palette_copy;

    if ( screen_palette )
        palette_copy = *screen_palette; // Copy palette
    else
    {
        for(auto &x : palette_copy)
        {
            x.r = 0;
            x.g = 0;
            x.b = 0;
            x.a = 0;
        }
    }

    EndFrame();

    //cls3D->Delete();
    
    GfxMode picked;
    if ( res )
    {
        for (const GfxMode &m : graphicsModes)
        {
            if ( m.w == res.x && m.h == res.y )
            {
                picked = m;
                picked.windowed = windowed;
                break;
            }
        }

        if ( !picked )
            picked = sub_41F68C();
    }
    else
    {
        picked = windd_func0__sub0("env/vid.def");
    }
    
    if ( SDL_getenv("UA_TESTWINDOW") ) // tests: small and in a window, for running several games at once
    {
        picked.w = 640;
        picked.h = 480;
        int tw = 0, th = 0; // UA_TESTWINDOW=<w>x<h>: another size (comparing pictures)
        if ( sscanf(SDL_getenv("UA_TESTWINDOW"), "%dx%d", &tw, &th) == 2 && tw >= 320 && th >= 240 )
        {
            picked.w = tw;
            picked.h = th;
        }
        picked.windowed = true;
    }

    if (!picked.windowed)
        System::SetVideoMode(Common::Point(picked.w, picked.h), SDL_getenv("UA_TESTFSEXCL") ? SDL_WINDOW_FULLSCREEN : SDL_WINDOW_FULLSCREEN_DESKTOP, &picked.mode); // UA_TESTFSEXCL: exclusive (measuring)
    else
        System::SetVideoMode(Common::Point(picked.w, picked.h), 0, NULL);
    
    // COOP: the 3D is drawn at the window/screen size, but the interface (a
    // software surface of _resolution, stretched over the window) is made
    // smaller so it does not look tiny at high resolutions. gfx.uiscale: % of
    // enlargement, 0 = automatic (the interface about 900 lines high).
    {
        int pct = UiScalePct();
        float sc = (pct > 0) ? pct / 100.0f : picked.h / 900.0f;
        // COOP: Remastered, automatic: never smaller (in pixels) than at 1080 lines (1.2), so it stays
        // readable on small screens (15-11, laptop 1366x768); the interface not below 640x480
        if ( pct <= 0 && Remaster() )
            sc = std::min( std::max(sc, 1.2f), std::min(picked.w / 640.0f, picked.h / 480.0f) );
        _scaleDirty = false;

        // COOP: the shell is laid out for its own size (640x480): exactly that, even when the
        // screen has no such mode (then the window is the desktop and the menu goes centred, sharp
        // text and pictures on the native layer)
        if ( shell && res )
            SetResVariables( res );
        else if ( sc > 1.01f )
            SetResVariables( Common::Point( (int)(picked.w / sc) & ~1, (int)(picked.h / sc) & ~1 ) );
        else
            SetResVariables(picked);
    }
    ApplyResolution();
    
    RecreateScreenSurface();
    
    BeginFrame();
    SetPalette(palette_copy);
    
    GfxSelectedMode = picked;
    _shellModeCur = shell;
    ypa_log_out("COOP RES: asked %dx%d%s, window %dx%d %s, interface %dx%d\n", res.x, res.y, shell ? " (shell)" : "", picked.w, picked.h, picked.windowed ? "windowed" : "fullscreen", _resolution.x, _resolution.y);
    
    FSMgr::FileHandle *fil = uaOpenFileAlloc("env/vid.def", "w");
    if ( fil )
    {
        if (picked.windowed)
            fil->printf("%s Windowed\n", picked.name.c_str());
        else
            fil->printf("%s\n", picked.name.c_str());
            
        delete fil;
    }
    
    Gui::Instance.SetScreenSize(GetScreenSize());
    
    UpdateFBOSizes();
}

const std::vector<GfxMode> &GFXEngine::GetAvailableModes()
{
    return graphicsModes;
}




void GFXEngine::SetTracyRmp(ResBitmap *rmp)
{
    setRSTR_trcRmp(rmp);
}

void GFXEngine::SetShadeRmp(ResBitmap *rmp)
{
    setRSTR_shdRmp(rmp);
}

GfxMode GFXEngine::GetGfxMode()
{
    return GfxSelectedMode;
}

TileMap * GFXEngine::GetTileset(int id)
{
    return raster_func208(id);
}

void GFXEngine::SetTileset(TileMap *tileset, int id)
{
    raster_func207(id, tileset);
}


bool GFXEngine::LoadPalette(const std::string &palette_ilbm)
{
    NC_STACK_bitmap *ilbm = Nucleus::CInit<NC_STACK_ilbm>( {
        {NC_STACK_rsrc::RSRC_ATT_NAME, std::string(palette_ilbm)},
        {NC_STACK_bitmap::BMD_ATT_HAS_COLORMAP, (int32_t)1}} );

    if (!ilbm)
        return false;

    SetPalette( *ilbm->getBMD_palette() );

    ilbm->Delete();

    return true;
}
    
uint8_t *GFXEngine::MakeScreenCopy(int *ow, int *oh)
{
    Common::Point res = System::GetResolution();

    // power of 2
    res.x &= ~1;
    res.y &= ~1;

    uint8_t *buf = (uint8_t *)malloc(res.x * res.y * 3);

    glPixelStorei(GL_PACK_ALIGNMENT, 1); // reading: PACK (UNPACK left rows padded to 4: overflow when 3 * width is not a multiple of 4, e.g. 1366)
    glReadBuffer(GL_FRONT);
    glReadPixels(0, 0, res.x, res.y, GL_RGB, GL_UNSIGNED_BYTE, buf);

    *ow = res.x;
    *oh = res.y;
    return buf;
}

uint8_t *GFXEngine::MakeDepthScreenCopy(int *ow, int *oh)
{
    Common::Point res = System::GetResolution();

    // power of 2
    res.x &= ~1;
    res.y &= ~1;

    uint8_t *buf = (uint8_t *)malloc(res.x * res.y);

    glPixelStorei(GL_PACK_ALIGNMENT, 1); // reading: PACK (UNPACK left rows padded to 4: overflow when 3 * width is not a multiple of 4, e.g. 1366)
    glReadBuffer(GL_FRONT);
    glReadPixels(0, 0, res.x, res.y, GL_DEPTH_COMPONENT, GL_UNSIGNED_BYTE, buf);

    *ow = res.x;
    *oh = res.y;
    return buf;
}



SDL_Surface *GFXEngine::Screen()
{
    return ScreenSurface;
}



// Draw line Bresenham's algorithm
void GFXEngine::DrawLine(SDL_Surface *surface, const Common::Line &line, uint8_t cr, uint8_t cg, uint8_t cb )
{
    if ((line.Width() == 0 && line.Height() == 0) || 
         !Common::Rect(surface->w, surface->h).IsIn(line.P1()) ||
         !Common::Rect(surface->w, surface->h).IsIn(line.P2()) )
        return;
    
    int rilWidth = surface->pitch / surface->format->BytesPerPixel;

    int xCount = line.Width();
    int yCount = line.Height();

    uint32_t color = SDL_MapRGBA(surface->format, cr, cg, cb, 255);

    int stepAdd, stepOdd;
    int steps, subSteps;

    if ( xCount <= yCount )
    {
        if ( line.y2 <= line.y1 )
            stepAdd = -rilWidth;
        else
            stepAdd = rilWidth;

        if ( line.x2 <= line.x1 )
            stepOdd = -1;
        else
            stepOdd = 1;

        steps = yCount;
        subSteps = xCount;
    }
    else
    {
        if ( line.x2 <= line.x1 )
            stepAdd = -1;
        else
            stepAdd = 1;

        if ( line.y2 <= line.y1 )
            stepOdd = -rilWidth;
        else
            stepOdd = rilWidth;
        
        steps = xCount;
        subSteps = yCount;
    }

    int incr1 = 2 * subSteps;
    int t = 2 * subSteps - steps;
    int incr2 = 2 * (subSteps - steps);
    
    SDL_LockSurface(surface);
    
    void *surfPos = (void *) ((uint8_t *) surface->pixels 
                    + line.y1 * surface->pitch 
                    + line.x1 * surface->format->BytesPerPixel );

    switch(surface->format->BytesPerPixel)
    {
        case 1:
        {
            uint8_t *surf = (uint8_t *)surfPos;

            for (int i = 0; i <= steps; i++) // Verify i bound
            {
                *surf = color;
                if ( t > 0 )
                {
                    t += incr2;
                    surf += stepOdd;
                }
                else
                    t += incr1;

                surf += stepAdd;
            }
        }
        break;
        
        case 2:
        {
            uint16_t *surf = (uint16_t *)surfPos;

            for (int i = 0; i <= steps; i++) // Verify i bound
            {
                *surf = color;
                if ( t > 0 )
                {
                    t += incr2;
                    surf += stepOdd;
                }
                else
                    t += incr1;

                surf += stepAdd;
            }
        }
        break;
        
        case 4:
        {
            uint32_t *surf = (uint32_t *)surfPos;

            for (int i = 0; i <= steps; i++) // Verify i bound
            {
                *surf = color;
                if ( t > 0 )
                {
                    t += incr2;
                    surf += stepOdd;
                }
                else
                    t += incr1;

                surf += stepAdd;
            }
        }
        break;
        
        default:
        break;
    }
    
    SDL_UnlockSurface(surface);
}

void GFXEngine::BlitScaleMasked(SDL_Surface *src, Common::Rect sRect, SDL_Surface *mask, uint8_t index, SDL_Surface *dst, Common::Rect dRect)
{
    if (mask->format->BitsPerPixel != 8)
        return;
        
    if (src->w != mask->w || src->h != mask->h)
        return;
    
    if (sRect.IsEmpty() || !sRect.IsValid())
        sRect = Common::Rect(src->w, src->h);
    else if (!Common::Rect(src->w, src->h).IsIn(sRect))
        return;
    
    if (dRect.IsEmpty() || !dRect.IsValid())
        dRect = Common::Rect(dst->w, dst->h);
    else if (!Common::Rect(dst->w, dst->h).IsIn(dRect))
        return;
    
    // Try fast
    if (src->format->format == dst->format->format)
    {
        switch(src->format->BytesPerPixel)
        {
            case 2:
            {
                SDL_LockSurface(src);
                SDL_LockSurface(mask);
                SDL_LockSurface(dst);
                
                int32_t dY = (sRect.Height() << 16) / dRect.Height();
                int32_t dX = (sRect.Width()  << 16) / dRect.Width();
                
                int32_t srcY  = sRect.top << 16;
                for (int y = dRect.top; y < dRect.bottom; y++)
                {
                    uint16_t *dBuf = (uint16_t *)((uint8_t *)dst->pixels + y * dst->pitch) + dRect.left;
                    uint16_t *sBuf = (uint16_t *)((uint8_t *)src->pixels + (srcY >> 16) * src->pitch) + sRect.left;
                    uint8_t  *mBuf = (uint8_t *)mask->pixels + (srcY >> 16) * mask->pitch + sRect.left;
                    
                    int32_t xx = 0;
                    for (int x = dRect.left; x < dRect.right; x++)
                    {
                        if (mBuf[xx >> 16] == index)
                            *dBuf = sBuf[xx >> 16];
                        dBuf++;
                        xx += dX;
                    }
                    srcY += dY;
                }
                
                SDL_UnlockSurface(dst);
                SDL_UnlockSurface(mask);
                SDL_UnlockSurface(src);
            }
            break;
            
            case 4:
            {
                SDL_LockSurface(src);
                SDL_LockSurface(mask);
                SDL_LockSurface(dst);
                
                int32_t dY = (sRect.Height() << 16) / dRect.Height();
                int32_t dX = (sRect.Width()  << 16) / dRect.Width();
                
                int32_t srcY  = sRect.top << 16;
                for (int y = dRect.top; y < dRect.bottom; y++)
                {
                    uint32_t *dBuf = (uint32_t *)((uint8_t *)dst->pixels + y * dst->pitch) + dRect.left;
                    uint32_t *sBuf = (uint32_t *)((uint8_t *)src->pixels + (srcY >> 16) * src->pitch) + sRect.left;
                    uint8_t  *mBuf = (uint8_t *)mask->pixels + (srcY >> 16) * mask->pitch + sRect.left;
                    
                    int32_t xx = 0;
                    for (int x = dRect.left; x < dRect.right; x++)
                    {
                        if (mBuf[xx >> 16] == index)
                            *dBuf = sBuf[xx >> 16];
                        dBuf++;
                        xx += dX;
                    }
                    srcY += dY;
                }
                
                SDL_UnlockSurface(dst);
                SDL_UnlockSurface(mask);
                SDL_UnlockSurface(src);
            }
            break;
            
            default:
            break;
        }
    }
    else // Slow
    {
        SDL_LockSurface(src);
        SDL_LockSurface(mask);
        SDL_LockSurface(dst);

        uint8_t sbpp = src->format->BytesPerPixel;
        uint8_t dbpp = dst->format->BytesPerPixel;
        
        int32_t dY = (sRect.Height() << 16) / dRect.Height();
        int32_t dX = (sRect.Width()  << 16) / dRect.Width();

        int32_t srcY  = sRect.top << 16;
        for (int y = dRect.top; y < dRect.bottom; y++)
        {
            uint8_t *dBuf = (uint8_t *)dst->pixels + y * dst->pitch + dRect.left * dbpp;
            uint8_t *sBuf = (uint8_t *)src->pixels + (srcY >> 16) * src->pitch + sRect.left * sbpp;
            uint8_t  *mBuf = (uint8_t *)mask->pixels + (srcY >> 16) * mask->pitch + sRect.left;

            int32_t xx = 0;
            for (int x = dRect.left; x < dRect.right; x++)
            {
                if (mBuf[xx >> 16] == index)
                {
                    uint8_t r,g,b;
                    uint32_t clr = 0;
                    
                    uint8_t *spix = sBuf + (xx >> 16) * sbpp;
                    for(int i = 0; i < sbpp; i++)
                        clr |= spix[i] << (i * 8);
                    
                    SDL_GetRGB(clr, src->format, &r, &g, &b);
                    clr = SDL_MapRGB(dst->format, r, g, b);
                    
                    for(int i = 0; i < dbpp; i++)
                        dBuf[i] = (clr >> (i * 8)) & 0xFF;
                }
                dBuf += dbpp;
                xx += dX;
            }
            srcY += dY;
        }

        SDL_UnlockSurface(dst);
        SDL_UnlockSurface(mask);
        SDL_UnlockSurface(src);
    }
}

void GFXEngine::DrawFillIntCpy(SDL_Surface *src, const Common::Rect &sRect, SDL_Surface *dst, const Common::Rect &dRect)
{
    const int32_t sh = sRect.Height();
    const int32_t sw = sRect.Width();
    const int32_t dh = dRect.Height();
    const int32_t dw = dRect.Width();
        
    SDL_LockSurface(src);
    SDL_LockSurface(dst);
                    
    if (dw > sw)
    {
        uint8_t *psrc = (uint8_t *)src->pixels + sRect.top * src->pitch + sRect.left * src->format->BytesPerPixel;
        uint8_t *pdst = (uint8_t *)dst->pixels + dRect.top * dst->pitch + dRect.left * dst->format->BytesPerPixel;
        
        const int32_t nit = dw / sw;
        const int32_t nit2 = (dw % sw) * dst->format->BytesPerPixel;
        const int32_t cpsz = sw * dst->format->BytesPerPixel;
        const int32_t skipdst = dst->pitch - dw * dst->format->BytesPerPixel + nit2;
                
        int sptch = src->pitch;
        
        int ln = 0;
        uint8_t *psrcl = psrc;
        for(int ih = dh; ih > 0; --ih)
        {
            for(int n = nit; n > 0; --n)
            {
                memcpy(pdst, psrcl, cpsz);
                pdst += cpsz;
            }
            
            memcpy(pdst, psrcl, nit2);
            pdst += skipdst;
            
            ++ln;
            if (ln >= sh)
            {
                ln = 0;
                psrcl = psrc;
            }
            else
                psrcl += sptch;
        }        
    }
    else
    {
        uint8_t *psrc = (uint8_t *)src->pixels + sRect.top * src->pitch + sRect.left * src->format->BytesPerPixel;
        uint8_t *pdst = (uint8_t *)dst->pixels + dRect.top * dst->pitch + dRect.left * dst->format->BytesPerPixel;
        
        const int32_t cpsz = dw * dst->format->BytesPerPixel;
        const int32_t skipdst = dst->pitch;
                
        int sptch = src->pitch;
        
        int ln = 0;
        uint8_t *psrcl = psrc;
        for(int ih = dh; ih > 0; --ih)
        {            
            memcpy(pdst, psrcl, cpsz);
            pdst += skipdst;
            
            ++ln;
            if (ln >= sh)
            {
                ln = 0;
                psrcl = psrc;
            }
            else
                psrcl += sptch;
        }        
    }
                
    SDL_UnlockSurface(dst);
    SDL_UnlockSurface(src);
}
    
template <typename T>
void GFXEngine::DrawFillIntCKey(SDL_Surface *src, const Common::Rect &sRect, SDL_Surface *dst, const Common::Rect &dRect)
{
    const int32_t sh = sRect.Height();
    const int32_t sw = sRect.Width();
    const int32_t dh = dRect.Height();
    const int32_t dw = dRect.Width();
        
    SDL_LockSurface(src);
    SDL_LockSurface(dst);
    
    uint32_t clrKey = 0;
    SDL_GetColorKey(src, &clrKey);
                
    if (dw > sw)
    {
        const int32_t skipdst = dst->pitch - dw * dst->format->BytesPerPixel;
        uint8_t *psrc = (uint8_t *)src->pixels + sRect.top * src->pitch + sRect.left * src->format->BytesPerPixel;
        uint8_t *pdst = (uint8_t *)dst->pixels + dRect.top * dst->pitch + dRect.left * dst->format->BytesPerPixel;
        
        const int32_t nit = dw / sw;
        const int32_t nit2 = dw % sw;
        
        const int sz = dst->format->BytesPerPixel;
        
        int sptch = src->pitch;
        
        int ln = 0;
        uint8_t *psrcl = psrc;
        for(int ih = dh; ih > 0; --ih)
        {
            
            for(int n = nit; n > 0; --n)
            {
                const uint8_t *lsrc = psrcl;
                for (int iw = sw; iw > 0; --iw)
                {
                    if (*(T *)lsrc != clrKey)
                        *(T *)pdst = *(T *)lsrc;
                    
                    lsrc += sz;
                    pdst += sz;
                }
            }
            
            uint8_t *rsrc = psrcl;            
            for(int iw = nit2; iw > 0; --iw)
            {
                if (*(T *)rsrc != clrKey)
                    *(T *)pdst = *(T *)rsrc;

                rsrc += sz;
                pdst += sz;
            }
            
            ++ln;
            if (ln >= sh)
            {
                ln = 0;
                psrcl = psrc;
            }
            else
                psrcl += sptch;
            
            pdst += skipdst;
        }        
    }
    else
    {
        const int32_t skipdst = dst->pitch - dw * dst->format->BytesPerPixel;
        uint8_t *psrc = (uint8_t *)src->pixels + sRect.top * src->pitch + sRect.left * src->format->BytesPerPixel;
        uint8_t *pdst = (uint8_t *)dst->pixels + dRect.top * dst->pitch + dRect.left * dst->format->BytesPerPixel;
        
        const int sz = dst->format->BytesPerPixel;
        
        int sptch = src->pitch;
        
        int ln = 0;
        uint8_t *psrcl = psrc;
        for(int ih = dh; ih > 0; --ih)
        {            
            uint8_t *rsrc = psrcl;            
            for(int iw = dw; iw > 0; --iw)
            {
                if (*(T *)rsrc != clrKey)
                    *(T *)pdst = *(T *)rsrc;

                rsrc += sz;
                pdst += sz;
            }
            
            ++ln;
            if (ln >= sh)
            {
                ln = 0;
                psrcl = psrc;
            }
            else
                psrcl += sptch;
            
            pdst += skipdst;
        }        
    }
                
    SDL_UnlockSurface(dst);
    SDL_UnlockSurface(src);
}

template <typename T>
void GFXEngine::DrawFillIntACpy(SDL_Surface* src, const Common::Rect& sRect, SDL_Surface* dst, const Common::Rect& dRect)
{
    const int32_t sh = sRect.Height();
    const int32_t sw = sRect.Width();
    const int32_t dh = dRect.Height();
    const int32_t dw = dRect.Width();
        
    SDL_LockSurface(src);
    SDL_LockSurface(dst);
    
    if (dw > sw)
    {
        const int32_t skipdst = dst->pitch - dw * dst->format->BytesPerPixel;
        uint8_t *psrc = (uint8_t *)src->pixels + sRect.top * src->pitch + sRect.left * src->format->BytesPerPixel;
        uint8_t *pdst = (uint8_t *)dst->pixels + dRect.top * dst->pitch + dRect.left * dst->format->BytesPerPixel;
        
        const int32_t nit = dw / sw;
        const int32_t nit2 = dw % sw;
        uint32_t amask = src->format->Amask;
        
        const int sz = dst->format->BytesPerPixel;
        
        int sptch = src->pitch;
        
        int ln = 0;
        uint8_t *psrcl = psrc;
        for(int ih = dh; ih > 0; --ih)
        {
            
            for(int n = nit; n > 0; --n)
            {
                const uint8_t *lsrc = psrcl;
                for (int iw = sw; iw > 0; --iw)
                {
                    if (*(T *)lsrc & amask)
                        *(T *)pdst = *(T *)lsrc;
                    
                    lsrc += sz;
                    pdst += sz;
                }
            }
            
            uint8_t *rsrc = psrcl;            
            for(int iw = nit2; iw > 0; --iw)
            {
                if (*(T *)rsrc & amask)
                    *(T *)pdst = *(T *)rsrc;

                rsrc += sz;
                pdst += sz;
            }
            
            ++ln;
            if (ln >= sh)
            {
                ln = 0;
                psrcl = psrc;
            }
            else
                psrcl += sptch;
            
            pdst += skipdst;
        }        
    }
    else
    {
        const int32_t skipdst = dst->pitch - dw * dst->format->BytesPerPixel;
        uint8_t *psrc = (uint8_t *)src->pixels + sRect.top * src->pitch + sRect.left * src->format->BytesPerPixel;
        uint8_t *pdst = (uint8_t *)dst->pixels + dRect.top * dst->pitch + dRect.left * dst->format->BytesPerPixel;
        
        const int sz = dst->format->BytesPerPixel;
        
        int sptch = src->pitch;
        uint32_t amask = src->format->Amask;
        
        int ln = 0;
        uint8_t *psrcl = psrc;
        for(int ih = dh; ih > 0; --ih)
        {            
            uint8_t *rsrc = psrcl;            
            for(int iw = dw; iw > 0; --iw)
            {
                if (*(T *)rsrc & amask)
                    *(T *)pdst = *(T *)rsrc;

                rsrc += sz;
                pdst += sz;
            }
            
            ++ln;
            if (ln >= sh)
            {
                ln = 0;
                psrcl = psrc;
            }
            else
                psrcl += sptch;
            
            pdst += skipdst;
        }        
    }
                
    SDL_UnlockSurface(dst);
    SDL_UnlockSurface(src);
}

void GFXEngine::DrawFill(SDL_Surface *src, const Common::Rect &sRect, SDL_Surface *dst, const Common::Rect &dRect)
{
    if (sRect.IsEmpty() || dRect.IsEmpty())
        return;
    
    if (src->format->format == dst->format->format)
    {     
#if SDL_VERSION_ATLEAST(2, 0, 9)
        if (SDL_HasColorKey(src))
#else
        uint32_t tmp;
        if (SDL_GetColorKey(src, &tmp) == 0)
#endif
        {
            switch(src->format->BytesPerPixel)
            {

                case 2:
                    DrawFillIntCKey<uint16_t>(src, sRect, dst, dRect);
                    break;

                case 4:
                    DrawFillIntCKey<uint32_t>(src, sRect, dst, dRect);
                    break;

                default:
                break;
            }
        }
        else
        {
            if (src->format->Amask)
            {
                switch(src->format->BytesPerPixel)
                {

                    case 2:
                        DrawFillIntACpy<uint16_t>(src, sRect, dst, dRect);
                        break;

                    case 4:
                        DrawFillIntACpy<uint32_t>(src, sRect, dst, dRect);
                        break;

                    default:
                    break;
                }
            }
            else
                DrawFillIntCpy(src, sRect, dst, dRect);
        }  
    }
    else
    {
        SDL_Rect lsrc = sRect;
        SDL_Rect ldst;
        for(ldst.y = dRect.top; ldst.y < dRect.bottom; ldst.y += lsrc.h)
        {
            if (dRect.bottom - ldst.y < lsrc.h)
                lsrc.h = dRect.bottom - ldst.y;

            lsrc.w = sRect.Width();

            for(ldst.x = dRect.left; ldst.x < dRect.right; ldst.x += lsrc.w)
            {
                if (dRect.right - ldst.x < lsrc.w)
                    lsrc.w = dRect.right - ldst.x;

                SDL_BlitSurface(src, &lsrc, dst, &ldst);
            }
        }
    }
}

void GFXEngine::Draw(SDL_Surface *src, const Common::Rect &sRect, SDL_Surface *dst, Common::Point dPoint)
{
    SDL_Rect Ssrc = sRect;
    SDL_Rect Sdst = dPoint;
    SDL_BlitSurface(src, &Ssrc, dst, &Sdst);
}

void GFXEngine::Draw(SDL_Surface *src, const Common::Rect &sRect, SDL_Surface *dst, Common::PointRect dRect)
{
    SDL_Rect Ssrc = sRect;
    if (Ssrc.w > dRect.w)
        Ssrc.w = dRect.w;
    if (Ssrc.h > dRect.h)
        Ssrc.h = dRect.h;
    SDL_Rect Sdst = dRect;
    SDL_BlitSurface(src, &Ssrc, dst, &Sdst);
}

void GFXEngine::GetGlPixTypeFmt(GLint *format, GLint *type)
{
    *format = _glPixfmt;
    *type = _glPixtype;
}

void GFXEngine::RecreateScreenSurface()
{
    if ( ScreenSurface )
        SDL_FreeSurface(ScreenSurface);

    ScreenSurface = SDL_CreateRGBSurface(0, _resolution.x, _resolution.y, _pixfmt->BitsPerPixel, _pixfmt->Rmask, _pixfmt->Gmask, _pixfmt->Bmask, _pixfmt->Amask);
    _screenMain = ScreenSurface;
    _scrDirty.assign((ScreenSurface->h + LINE_BAND - 1) / LINE_BAND, 0);
    _scrDirtyPrev.assign(_scrDirty.size(), 1); // the new texture is undefined: uploaded whole once
    _scrX.Reset(_scrDirty.size(), ScreenSurface->w);

    if ( !screenTex )
        glGenTextures(1, &screenTex);
        BindTexNow(screenTex); // COOP: see ForgetBoundTex

    _states.Tex = screenTex;
    SetRenderStates(0);

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, ScreenSurface->w, ScreenSurface->h, 0, _glPixfmt, _glPixtype, NULL);
}

void GFXEngine::DrawVtxQuad(const std::array<GFX::TVertex, 4> &vtx)
{
    static const uint16_t indexes[6] = {0, 1, 2, 0, 2, 3};
    
    if (_vbo)
    {
        if (!_stdQuadDataBuf)
        {
            Glext::GLGenBuffers(1, &_stdQuadDataBuf);
            Glext::GLBindBuffer(GL_ARRAY_BUFFER, _stdQuadDataBuf);
            Glext::GLBufferData(GL_ARRAY_BUFFER, sizeof(TVertex) * vtx.size(), NULL, GL_STREAM_DRAW);
        }
        
        if (!_stdQuadIndexBuf)
        {
            Glext::GLGenBuffers(1, &_stdQuadIndexBuf);
            Glext::GLBindBuffer(GL_ELEMENT_ARRAY_BUFFER, _stdQuadIndexBuf);
            Glext::GLBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(indexes), &indexes, GL_STATIC_DRAW);
        }
        
        _states.DataBuf = _stdQuadDataBuf;
        _states.IndexBuf = _stdQuadIndexBuf;
        
        SetRenderStates(0);
        
        Glext::GLBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(TVertex) * vtx.size(), vtx.data()); 
        
        if (_lastStates.Prog.PosLoc != -1)
            Glext::GLVertexAttribPointer(_lastStates.Prog.PosLoc, 3, GL_FLOAT, GL_FALSE,  sizeof(TVertex), (void *)offsetof(TVertex, Pos));  
        if (_lastStates.Prog.ColorLoc != -1)
            Glext::GLVertexAttribPointer(_lastStates.Prog.ColorLoc, 4, GL_FLOAT, GL_FALSE,  sizeof(TVertex), (void *)offsetof(TVertex, Color));
        if (_lastStates.Prog.UVLoc != -1)
            Glext::GLVertexAttribPointer(_lastStates.Prog.UVLoc, 2, GL_FLOAT, GL_FALSE,  sizeof(TVertex), (void *)offsetof(TVertex, TexCoord));
        
        CommitUBOParameters();    
        glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, NULL);
    }
    else
    {
        glVertexPointer(3, GL_FLOAT, sizeof(TVertex), &vtx[0].Pos);
        glColorPointer(4, GL_FLOAT, sizeof(TVertex), &vtx[0].Color);
        glTexCoordPointer(2, GL_FLOAT, sizeof(TVertex), &vtx[0].TexCoord);

        glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, &indexes);
    }
}

void GFXEngine::UpdateLineSurface()
{
    int ox, oy, ow, oh;
    GetOutputRect(ox, oy, ow, oh); // COOP: lines only cover the image area
    Common::Point real(ow, oh);
    bool want = (real.x > _resolution.x + 2 && real.y > _resolution.y + 2) || Remaster(); // COOP: smooth HUD lines

    if ( !want )
    {
        if ( LineSurface )
        {
            SDL_FreeSurface(LineSurface);
            LineSurface = NULL;
        }
        return;
    }

    if ( LineSurface && LineSurface->w == real.x && LineSurface->h == real.y )
        return;

    if ( LineSurface )
        SDL_FreeSurface(LineSurface);

    LineSurface = SDL_CreateRGBSurface(0, real.x, real.y, _pixfmt->BitsPerPixel, _pixfmt->Rmask, _pixfmt->Gmask, _pixfmt->Bmask, _pixfmt->Amask);

    if ( !lineTex )
        glGenTextures(1, &lineTex);
        BindTexNow(lineTex); // COOP: see ForgetBoundTex

    GfxStates save = _states;
    _states.Tex = lineTex;
    SetRenderStates(0);

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, LineSurface->w, LineSurface->h, 0, _glPixfmt, _glPixtype, NULL);

    // the new texture is undefined: every band is uploaded once (the surface starts cleared)
    _lineDirty.assign((LineSurface->h + LINE_BAND - 1) / LINE_BAND, 0);
    _lineDirtyPrev.assign(_lineDirty.size(), 1);
    _lineX.Reset(_lineDirty.size(), LineSurface->w);

    _states = save;
    SetRenderStates(0);
}

void GFXEngine::ClearBands(SDL_Surface *surf, std::vector<uint8_t> &dirty, std::vector<uint8_t> &prev, BandX &bx)
{
    // clear what was drawn since the last clear (only its columns); those are uploaded once more (now empty)
    const uint32_t zero = SDL_MapRGBA(surf->format, 0, 0, 0, 0);
    const bool haveX = bx.x0.size() == dirty.size();
    if ( haveX ) // what was drawn last frame, for the ring textures (UploadRing)
    {
        for (size_t b = 0; b < dirty.size(); b++)
        {
            bx.hx0[bx.hpos][b] = dirty[b] ? std::max(0, bx.x0[b]) : INT_MAX;
            bx.hx1[bx.hpos][b] = dirty[b] ? std::min(surf->w - 1, bx.x1[b]) : -1;
        }
        bx.hpos = (bx.hpos + 1) % RING;
    }
    for (size_t b = 0; b < dirty.size(); b++)
    {
        if ( dirty[b] )
        {
            int x0 = 0, x1 = surf->w - 1;
            if ( haveX )
            {
                x0 = std::max(0, bx.x0[b]); x1 = std::min(surf->w - 1, bx.x1[b]);
                if ( !prev[b] ) { bx.px0[b] = x0; bx.px1[b] = x1; }
                else { bx.px0[b] = std::min(bx.px0[b], x0); bx.px1[b] = std::max(bx.px1[b], x1); }
                bx.x0[b] = INT_MAX; bx.x1[b] = -1;
            }
            if ( x1 >= x0 )
            {
                SDL_Rect r = {x0, (int)b * LINE_BAND, x1 - x0 + 1, std::min((int)LINE_BAND, surf->h - (int)b * LINE_BAND)};
                SDL_FillRect(surf, &r, zero);
            }
            prev[b] = 1; // kept until uploaded
        }
        dirty[b] = 0;
    }
}

GLuint GFXEngine::UploadRing(SDL_Surface *surf, std::vector<uint8_t> &dirty, BandX &bx, bool linear)
{
    const int n = dirty.size();
    const int bpp = surf->format->BytesPerPixel;
    if ( bx.x0.size() != dirty.size() || surf->pitch % bpp != 0 )
        return 0;
    // COOP: BindTexNow below leaves the state cache believing the ring texture is in use, so the
    // SetRenderStates of the caller would skip turning texturing back on when the last draw had no
    // texture (HudFillRectPx; the ratings of the create list drawn last = the layer as a white quad over
    // the screen, copilot 05-11): put back what was bound
    struct RestoreTex
    {
        GFXEngine &e; GLuint t;
        ~RestoreTex() { e.BindTexNow(t); }
    } restoreTex{*this, _lastStates.Tex};
    if ( bx.ringW != surf->w || bx.ringH != surf->h )
    {
        for (int i = 0; i < RING; i++)
        {
            if ( !bx.ring[i] )
                glGenTextures(1, &bx.ring[i]);
            BindTexNow(bx.ring[i]);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, linear ? GL_LINEAR : GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, linear ? GL_LINEAR : GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, surf->w, surf->h, 0, _glPixfmt, _glPixtype, NULL);
            bx.ringFull[i] = true;
        }
        bx.ringW = surf->w;
        bx.ringH = surf->h;
    }
    bx.slot = (bx.slot + 1) % RING;
    const GLuint t = bx.ring[bx.slot];
    BindTexNow(t);
    // this texture was last filled RING frames ago: since then the clears of the last RING frames and
    // what is drawn now changed
    auto range = [&](int b, int &x0, int &x1)
    {
        x0 = INT_MAX; x1 = -1;
        if ( dirty[b] ) { x0 = std::max(0, bx.x0[b]); x1 = std::min(surf->w - 1, bx.x1[b]); }
        for (int i = 0; i < RING; i++)
        {
            x0 = std::min(x0, bx.hx0[i][b]);
            x1 = std::max(x1, bx.hx1[i][b]);
        }
    };
    long long area = 0;
    if ( !bx.ringFull[bx.slot] )
    {
        for (int b = 0; b < n; b++)
        {
            int x0, x1; range(b, x0, x1);
            if ( x1 >= x0 ) area += (long long)(x1 - x0 + 1) * LINE_BAND;
        }
    }
    // UA_BANDLOG (tests): every 600 uploads, which columns of each band go up (layer: screen or lines)
    static const bool bandLog = SDL_getenv("UA_BANDLOG") != NULL;
    if ( bandLog && ++bx.logFrame % 600 == 0 )
    {
        std::string l;
        long long all = 0;
        for (int b = 0; b < n; b++)
        {
            int x0, x1; range(b, x0, x1);
            if ( x1 < x0 ) continue;
            all += (long long)(x1 - x0 + 1) * LINE_BAND;
            l += fmt::sprintf(" %d:%d-%d", b, x0, x1);
        }
        ypa_log_out("COOP BANDS ring %s %dx%d full %d area %lld%%:%s\n", surf == LineSurface ? "lines" : "screen", surf->w, surf->h,
                    (int)bx.ringFull[bx.slot], all * 100 / ((long long)surf->w * surf->h), l.c_str());
    }
    if ( bx.ringFull[bx.slot] || area * 2 > (long long)surf->w * surf->h )
    {
        if ( surf->pitch == surf->w * bpp )
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, surf->w, surf->h, 0, _glPixfmt, _glPixtype, surf->pixels);
        else
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, surf->w, surf->h, _glPixfmt, _glPixtype, surf->pixels);
        bx.ringFull[bx.slot] = false;
        return t;
    }
    glPixelStorei(GL_UNPACK_ROW_LENGTH, surf->pitch / bpp);
    for (int b = 0; b < n; b++)
    {
        int x0, x1; range(b, x0, x1);
        if ( x1 < x0 ) continue;
        int y0 = b * LINE_BAND, y1 = std::min(surf->h, y0 + (int)LINE_BAND);
        glTexSubImage2D(GL_TEXTURE_2D, 0, x0, y0, x1 - x0 + 1, y1 - y0, _glPixfmt, _glPixtype,
                        (uint8_t *)surf->pixels + y0 * surf->pitch + x0 * bpp);
    }
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    return t;
}

void GFXEngine::UploadBands(SDL_Surface *surf, std::vector<uint8_t> &dirty, std::vector<uint8_t> &prev, BandX &bx)
{
    // bound texture = the surface's (SetRenderStates): per band, the columns drawn now or cleared since the
    // last upload
    const int n = dirty.size();
    const int bpp = surf->format->BytesPerPixel;
    const bool haveX = bx.x0.size() == dirty.size() && surf->pitch % bpp == 0;
    auto range = [&](int b, int &x0, int &x1)
    {
        x0 = surf->w; x1 = -1;
        if ( !haveX ) { x0 = 0; x1 = surf->w - 1; return; }
        if ( dirty[b] ) { x0 = std::min(x0, std::max(0, bx.x0[b])); x1 = std::max(x1, std::min(surf->w - 1, bx.x1[b])); }
        if ( prev[b] ) { x0 = std::min(x0, std::max(0, bx.px0[b])); x1 = std::max(x1, std::min(surf->w - 1, bx.px1[b])); }
    };
    // more than half the picture to go: all of it as new storage (glTexSubImage2D into the texture the GPU
    // is still drawing from makes the driver wait)
    long long area = 0;
    for (int b = 0; b < n; b++)
    {
        if ( !(dirty[b] | prev[b]) ) continue;
        int x0, x1; range(b, x0, x1);
        if ( x1 >= x0 ) area += (long long)(x1 - x0 + 1) * LINE_BAND;
    }
    static const bool bandLog = SDL_getenv("UA_BANDLOG") != NULL;
    static int bandFrame = 0;
    if ( bandLog && surf == LineSurface && ++bandFrame == 600 )
    {
        std::string l;
        for (int b = 0; b < n; b++)
        {
            int x0, x1; range(b, x0, x1);
            l += fmt::sprintf(" %d:%d-%d", b, x0, x1);
        }
        ypa_log_out("COOP BANDS %dx%d area %lld%%:%s\n", surf->w, surf->h, area * 100 / ((long long)surf->w * surf->h), l.c_str());
    }
    if ( !haveX || area * 2 > (long long)surf->w * surf->h )
    {
        if ( surf->pitch == surf->w * bpp )
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, surf->w, surf->h, 0, _glPixfmt, _glPixtype, surf->pixels);
        else
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, surf->w, surf->h, _glPixfmt, _glPixtype, surf->pixels);
        std::fill(prev.begin(), prev.end(), 0);
        return;
    }
    glPixelStorei(GL_UNPACK_ROW_LENGTH, surf->pitch / bpp);
    for (int b = 0; b < n; b++)
    {
        if ( !(dirty[b] | prev[b]) ) continue;
        int x0, x1; range(b, x0, x1);
        if ( x1 < x0 ) continue;
        int y0 = b * LINE_BAND, y1 = std::min(surf->h, y0 + (int)LINE_BAND);
        glTexSubImage2D(GL_TEXTURE_2D, 0, x0, y0, x1 - x0 + 1, y1 - y0, _glPixfmt, _glPixtype,
                        (uint8_t *)surf->pixels + y0 * surf->pitch + x0 * bpp);
    }
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    std::fill(prev.begin(), prev.end(), 0);
}

void GFXEngine::ClearLineSurface()
{
    _segOps.clear();
    // COOP: in the menus the layers go whole into one texture as up to 152 (with the ring of textures
    // the middle of the briefing went white for ~0.4 s when starting a mission, 05-11); the ring only
    // in the game, where the fps count
    if ( (s_fullUpload || _shellModeCur) && LineSurface )
    {
        std::fill(_lineDirty.begin(), _lineDirty.end(), 1);
        _lineX.MarkAll(LineSurface->w);
        _lineX.RingAllFull(); // stale when the game comes back
    }
    if ( s_fullRefresh > 0 && LineSurface ) // see EventsWatcher (the screen surface was done just before)
    {
        std::fill(_lineDirty.begin(), _lineDirty.end(), 1);
        _lineX.MarkAll(LineSurface->w);
        _lineX.RingAllFull();
        s_fullRefresh--;
    }
    if ( LineSurface )
        ClearBands(LineSurface, _lineDirty, _lineDirtyPrev, _lineX);
}

void GFXEngine::UploadLineSurface()
{
    UploadBands(LineSurface, _lineDirty, _lineDirtyPrev, _lineX);
}

void GFXEngine::ClearScreenSurface()
{
    SDL_Surface *s = _screenMain;
    if ( !s )
        return;
    if ( s_fullRefresh > 0 || s_fullUpload || _shellModeCur ) // see ClearLineSurface
    {
        std::fill(_scrDirty.begin(), _scrDirty.end(), 1);
        _scrX.MarkAll(s->w);
        if ( s_fullRefresh > 0 || _shellModeCur )
            _scrX.RingAllFull();
    }
    if ( _scrDirty.empty() )
    {
        SDL_FillRect(s, NULL, SDL_MapRGBA(s->format, 0, 0, 0, 0));
        return;
    }

    static const bool check = SDL_getenv("UA_SCRCHECK") != NULL;
    if ( check && s->format->BytesPerPixel == 4 )
    {
        // test mode: something drew without MarkScreenRows -> it would not be seen
        static int reported = 0;
        for (size_t b = 0; b < _scrDirty.size() && reported < 50; b++)
        {
            if ( _scrDirty[b] )
                continue;
            int y1 = std::min(s->h, (int)(b + 1) * LINE_BAND);
            for (int y = b * LINE_BAND; y < y1; y++)
            {
                const uint32_t *row = (const uint32_t *)((const uint8_t *)s->pixels + y * s->pitch);
                int x = 0;
                while ( x < s->w && !row[x] ) x++;
                if ( x < s->w )
                {
                    ypa_log_out("SCRCHECK unmarked pixel at %d,%d (band %d)\n", x, y, (int)b);
                    reported++;
                    _scrDirty[b] = 1; // cleared anyway
                    _scrX.Mark(b, 0, s->w - 1);
                    break;
                }
            }
        }
    }

    ClearBands(s, _scrDirty, _scrDirtyPrev, _scrX);
}

void GFXEngine::UiLine(const Common::Line &line, uint8_t r, uint8_t g, uint8_t b)
{
    if ( !LineSurface )
    {
        MarkScreenRows(std::min(line.y1, line.y2), std::max(line.y1, line.y2));
        DrawLine(Screen(), line, r, g, b);
        return;
    }

    // interface coordinates -> native ones (pixel centres)
    float sx = (float)LineSurface->w / _resolution.x;
    float sy = (float)LineSurface->h / _resolution.y;

    Common::Line n( (int)((line.x1 + 0.5) * sx), (int)((line.y1 + 0.5) * sy),
                    (int)((line.x2 + 0.5) * sx), (int)((line.y2 + 0.5) * sy) );

    if ( n.ClipBy( Common::Rect(0, 0, LineSurface->w - 1, LineSurface->h - 1) ) )
    {
        MarkLineRows(std::min(n.y1, n.y2), std::max(n.y1, n.y2), std::min(n.x1, n.x2), std::max(n.x1, n.x2));
        DrawLine(LineSurface, n, r, g, b);
    }
}

namespace
{
// COOP: the window skin with the colour of the faction: the same picture with another hue and saturation,
// as mock-up 5 does it (11a-d). Only the blue of the skin changes.
SDL_Surface *HdFactionCopy(SDL_Surface *src, int faction)
{
    static const float hue[4] = {213.0f, 44.0f, 2.0f, 210.0f};
    static const float sat[4] = {1.0f, 1.0f, 1.0f, 0.12f};
    SDL_Surface *d = src ? SDL_ConvertSurfaceFormat(src, SDL_PIXELFORMAT_RGBA32, 0) : NULL;
    if ( !d )
        return src;
    SDL_LockSurface(d);
    for (int y = 0; y < d->h; y++)
    {
        uint8_t *p = (uint8_t *)d->pixels + y * d->pitch;
        for (int x = 0; x < d->w; x++, p += 4)
        {
            const int r = p[0], g = p[1], b = p[2];
            const int mn = std::min(r, g);
            if ( b <= mn || b < std::max(r, g) )
                continue;
            const float h = 240.0f + 60.0f * (r - g) / (b - mn);
            if ( h < 190.0f || h > 235.0f )
                continue;
            const float v = b / 255.0f;
            const float s = (float)(b - mn) / b * sat[faction];
            const float hh = hue[faction] / 60.0f;
            const int i = (int)hh;
            const float f = hh - i;
            const float P = v * (1.0f - s), Q = v * (1.0f - s * f), T = v * (1.0f - s * (1.0f - f));
            float R = v, G = T, B = P;
            if ( i == 3 ) { R = P; G = Q; B = v; }
            p[0] = (uint8_t)(R * 255.0f + 0.5f);
            p[1] = (uint8_t)(G * 255.0f + 0.5f);
            p[2] = (uint8_t)(B * 255.0f + 0.5f);
        }
    }
    SDL_UnlockSurface(d);
    return d;
}

// The game interface that takes the colour of the faction (T28: only the frame of the Squadron Manager)
bool HdFactionTile(int tileset, int code)
{
    switch ( tileset )
    {
    case 0: case 3: case 4: case 6: case 8: case 9: case 10: case 11: case 12: case 13:
    case 21: case 22: case 23: case 24: case 25:
        return true;
    case 28:
        return code == '&' || code == '/' || code == '=';
    default:
        return false;
    }
}
}

SDL_Surface *GFXEngine::HdTile(int tileset, int code, int faction)
{
    if ( tileset < 0 || tileset > 511 || code < 0 || code > 255 || faction < 0 || faction > 3 )
        return NULL;
    // called for every tile drawn: cache by number (no string per tile)
    static std::vector<int8_t> known(4 * 512 * 256, -1);
    static std::vector<SDL_Surface *> img(4 * 512 * 256, NULL);
    int k = (faction * 512 + tileset) * 256 + code;
    if ( known[k] < 0 )
    {
        if ( faction )
            img[k] = HdFactionCopy(HdTile(tileset, code), faction);
        else
            img[k] = tileset < 256 ? HdImage( fmt::sprintf("data:hdui/T%d_%d.png", tileset, code) )
                                   : HdImage( fmt::sprintf("data:hdui/S%d_%d.png", tileset - 256, code) );
        known[k] = 1;
    }
    return img[k];
}

GFXEngine::HdTileRef GFXEngine::HdTileAt(int tileset, int code)
{
    HdTileRef ref;
    if ( tileset < 0 || tileset > 511 || code < 0 || code > 255 )
        return ref;

    struct Atlas { bool built = false; SDL_Surface *img = NULL; float uv[256][4]; bool has[256]; };
    // one atlas per faction for the tilesets that change colour (see HdFactionTile)
    const int faction = (HdSkin && tileset < 256 && HudFaction >= 1 && HudFaction <= 3 && (HdFactionTile(tileset, 0) || tileset == 28)) ? HudFaction : 0;
    static std::vector<Atlas> atlases(4 * 512);
    Atlas &a = atlases[faction * 512 + tileset];
    if ( !a.built )
    {
        LoadTimer lt("HdTileAt atlas", std::to_string(tileset));
        a.built = true;
        SDL_Surface *one[256];
        int cw = 0, ch = 0, n = 0;
        for (int i = 0; i < 256; i++)
        {
            one[i] = HdTile(tileset, i, HdFactionTile(tileset, i) ? faction : 0);
            a.has[i] = one[i] != NULL;
            if ( one[i] )
            {
                cw = std::max(cw, one[i]->w);
                ch = std::max(ch, one[i]->h);
                n++;
            }
        }
        if ( n )
        {
            const int P = 4; // padding, edges repeated (no bleeding with filtering)
            int cols = std::min(n, std::max(1, 4096 / (cw + 2 * P)));
            int rows = (n + cols - 1) / cols;
            int W = cols * (cw + 2 * P), H = rows * (ch + 2 * P);
            a.img = SDL_CreateRGBSurfaceWithFormat(0, W, H, 32, SDL_PIXELFORMAT_RGBA32);
            SDL_FillRect(a.img, NULL, 0);
            SDL_LockSurface(a.img);
            int k = 0;
            for (int i = 0; i < 256; i++)
            {
                SDL_Surface *s = one[i];
                if ( !s )
                    continue;
                int ox = (k % cols) * (cw + 2 * P) + P, oy = (k / cols) * (ch + 2 * P) + P;
                k++;
                SDL_LockSurface(s);
                for (int y = -P; y < s->h + P; y++)
                {
                    int sy = std::min(std::max(y, 0), s->h - 1);
                    uint32_t *dst = (uint32_t *)((uint8_t *)a.img->pixels + (oy + y) * a.img->pitch);
                    const uint32_t *src = (const uint32_t *)((const uint8_t *)s->pixels + sy * s->pitch);
                    for (int x = -P; x < s->w + P; x++)
                        dst[ox + x] = src[std::min(std::max(x, 0), s->w - 1)];
                }
                SDL_UnlockSurface(s);
                a.uv[i][0] = (float)ox / W;
                a.uv[i][1] = (float)oy / H;
                a.uv[i][2] = (float)(ox + s->w) / W;
                a.uv[i][3] = (float)(oy + s->h) / H;
            }
            SDL_UnlockSurface(a.img);
        }
    }
    if ( a.img && a.has[code] )
    {
        ref.img = a.img;
        ref.u0 = a.uv[code][0];
        ref.v0 = a.uv[code][1];
        ref.u1 = a.uv[code][2];
        ref.v1 = a.uv[code][3];
    }
    return ref;
}

namespace
{
std::string HdLower(std::string s)
{
    for (char &c : s)
        if ( c >= 'A' && c <= 'Z' )
            c += 'a' - 'A';
    return s;
}

// COOP: data:hdui has ~2900 files and the virtual file system finds a name by walking the whole
// folder (~65 us each): its names are read once, so asking for a picture that is not there (most of
// the 256 tiles of each font) costs nothing. Empty if the folder could not be read (then: ask the FS)
std::vector<std::string> s_hdDiskNames; // as on disk (HdNames fills it)

// COOP (08-11): the ~3200 pictures come in one file, data:hdui.pak (made by our packing script):
// "UAPK", u32 version 1, u32 count; per file u16 name length, name, u32 offset, u32 size; the data.
// Without it, the folder data:hdui as before.
// 08-12: UA Reforged's textures (CC BY-NC 4.0, effects now; skies, ground, buildings later) in their own
// pack, data:reforged.pak, same format and the same names (data:hdui/<name>): without it, no style Reforged
const char *HD_PAKS[2] = {"data:hdui.pak", "data:reforged.pak"};
struct HdPakEntry { uint8_t pak; uint32_t off, size; };
std::unordered_map<std::string, HdPakEntry> s_hdPak; // lower-case name -> where
int s_reforgedFiles = 0; // in data:reforged.pak

bool HdPakRead(int pak, std::unordered_set<std::string> &names)
{
    FSMgr::FileHandle *f = uaOpenFileAlloc(HD_PAKS[pak], "rb");
    if ( !f )
        return false;
    auto rd = [f](void *p, size_t n) { return f->read(p, n) == n; };
    char magic[4];
    uint32_t ver = 0, count = 0;
    bool ok = rd(magic, 4) && !memcmp(magic, "UAPK", 4) && rd(&ver, 4) && ver == 1 && rd(&count, 4) && count < 100000;
    std::vector<std::pair<std::string, HdPakEntry>> got;
    for ( uint32_t i = 0; ok && i < count; i++ )
    {
        uint16_t len = 0;
        HdPakEntry e;
        e.pak = pak;
        std::string n;
        ok = rd(&len, 2);
        if ( ok )
        {
            n.resize(len);
            ok = (len == 0 || rd(&n[0], len)) && rd(&e.off, 4) && rd(&e.size, 4);
        }
        if ( ok )
            got.push_back({n, e});
    }
    delete f;
    if ( !ok )
    {
        ypa_log_out("HD: %s is damaged, not used\n", HD_PAKS[pak]);
        return false;
    }
    for (const auto &g : got)
    {
        std::string l = HdLower(g.first);
        if ( names.insert(l).second )
            s_hdDiskNames.push_back(g.first);
        s_hdPak[l] = g.second;
    }
    if ( pak == 1 )
        s_reforgedFiles = got.size();
    ypa_log_out("HD: %s, %d pictures\n", HD_PAKS[pak], (int)got.size());
    return true;
}

// the bytes of data:hdui/<name> from a pack (false: not in one, or no pack)
bool HdPakLoad(const std::string &name, std::vector<uint8_t> *out)
{
    static const std::string pre = "data:hdui/";
    if ( s_hdPak.empty() || name.compare(0, pre.size(), pre) != 0 )
        return false;
    auto it = s_hdPak.find( HdLower(name.substr(pre.size())) );
    if ( it == s_hdPak.end() )
        return false;
    FSMgr::FileHandle *f = uaOpenFileAlloc(HD_PAKS[it->second.pak], "rb");
    if ( !f )
        return false;
    out->resize(it->second.size);
    bool ok = f->seek(it->second.off, SEEK_SET) == 0 && (out->empty() || f->read(out->data(), out->size()) == out->size());
    delete f;
    return ok;
}

const std::unordered_set<std::string> &HdNames()
{
    static std::unordered_set<std::string> names;
    static bool listed = false;
    if ( !listed )
    {
        listed = true;
        if ( !HdPakRead(0, names) )
        {
            FSMgr::DirIter it = FSMgr::iDir::readDir( correctSeparatorAndExt(Common::Env.ApplyPrefix("data:hdui")) );
            FSMgr::iNode *n = NULL;
            while ( it.getNext(&n) )
                if ( n && n->getType() == FSMgr::iNode::NTYPE_FILE )
                {
                    names.insert( HdLower(n->getName()) );
                    s_hdDiskNames.push_back( n->getName() );
                }
        }
        HdPakRead(1, names);
    }
    return names;
}
}

bool GFXEngine::HdInPak(const std::string &name)
{
    HdNames();
    return s_hdPak.count(HdLower(name)) != 0;
}

bool GFXEngine::ReforgedPack()
{
    HdNames();
    return s_reforgedFiles > 0;
}

bool GFXEngine::HdMayExist(const std::string &name)
{
    static const std::string pre = "data:hdui/";
    if ( name.compare(0, pre.size(), pre) != 0 || name.find('/', pre.size()) != std::string::npos )
        return true; // somewhere else: ask the file system
    const std::unordered_set<std::string> &names = HdNames();
    if ( names.empty() )
        return true;
    return names.count( HdLower(correctSeparatorAndExt(name.substr(pre.size()))) ) != 0;
}

static std::unordered_map<std::string, SDL_Surface *> s_hdImageCache; // HdImage's (COOP: asked for many times per frame)

void GFXEngine::PreloadHdTiles()
{
    // COOP: the HD atlas of each font was built the first time it was drawn (16-117 ms each, 30 of
    // them: hitches when a window or the map opened for the first time). Now during the level load
    if ( !Remaster() )
        return;
    LoadTimer lt("PreloadHdTiles", "");
    bool has[256] = {false};
    std::vector<std::string> want;
    for (const std::string &n : HdNames())
    {
        int ts = -1, code = -1;
        if ( sscanf(n.c_str(), "t%d_%d.png", &ts, &code) == 2 && ts >= 0 && ts < 256 && code >= 0 && code < 256 )
        {
            has[ts] = true;
            std::string key = fmt::sprintf("data:hdui/T%d_%d.png", ts, code); // HdTile's name
            if ( !s_hdImageCache.count(key) )
                want.push_back(key);
        }
    }
    // COOP (09-12): the ~1000 tile pictures (~0,3 ms each to read and decode, one after another: ~0,3-0,5 s of the
    // first level of a session) decoded on several threads. This thread waits for them, so nothing changes the
    // game's file tree or the pack index while they read. UA_HDPREFETCH=0: one after another as before.
    static const bool noPre = SDL_getenv("UA_HDPREFETCH") && SDL_getenv("UA_HDPREFETCH")[0] == '0';
    if ( !noPre && want.size() > 16 )
    {
        std::vector<SDL_Surface *> got(want.size(), NULL);
        std::atomic<size_t> next(0);
        unsigned hw = std::thread::hardware_concurrency();
        int nt = (int)std::max(1u, std::min(8u, hw > 1 ? hw - 1 : 1u));
        std::vector<std::thread> th;
        for (int i = 0; i < nt; i++)
            th.emplace_back([&]() {
                for (size_t k; (k = next++) < want.size(); )
                    got[k] = HdImageUncached(want[k]);
            });
        for (std::thread &t : th)
            t.join();
        for (size_t k = 0; k < want.size(); k++)
        {
            s_hdImageCache[want[k]] = got[k];
            if ( got[k] )
                HudName(got[k], want[k].substr(want[k].rfind('/') + 1));
        }
    }
    for (int ts = 0; ts < 256; ts++)
    {
        if ( !has[ts] )
            continue;
        for (int code = 0; code < 256; code++)
        {
            HdTileRef ref = HdTileAt(ts, code);
            if ( ref.img )
            {
                HudTexture(ref.img);
                break;
            }
        }
    }

    // and the top bar's pictures (panels, icons, fills: ~90, ~1 ms each the first time); not its
    // glyphs (~1000, at every size: only one size is used and each one costs little)
    for (const std::string &n : s_hdDiskNames)
    {
        std::string l = HdLower(n);
        if ( l.compare(0, 4, "top_") == 0 && l.compare(0, 6, "top_ch") != 0 )
            if ( SDL_Surface *img = HdImage("data:hdui/" + n) )
                HudTexture(img);
    }
}

SDL_Surface *GFXEngine::HdTopChar(int N, uint8_t c)
{
    // COOP: the top bar's glyphs are asked for every frame: cached by number (no string per glyph).
    // N = 0 -> TOP_ch_<c>.png, 8..64 -> TOP_ch<N>_<c>.png
    if ( N < 0 || N > 64 )
        return NULL;
    static std::vector<int8_t> known(65 * 256, 0);
    static std::vector<SDL_Surface *> img(65 * 256, NULL);
    int k = N * 256 + c;
    if ( !known[k] )
    {
        img[k] = HdImage( N ? fmt::sprintf("data:hdui/TOP_ch%d_%d.png", N, (int)c) : fmt::sprintf("data:hdui/TOP_ch_%d.png", (int)c) );
        known[k] = 1;
    }
    return img[k];
}

// the bytes of data:hdui/<name>, from a pack or a loose file (false: not there)
bool GFXEngine::HdBytes(const std::string &name, std::vector<uint8_t> *out)
{
    out->clear();
    if ( !HdMayExist(name) )
        return false;
    if ( HdPakLoad(name, out) )
        return true;
    if ( !uaFileExist(name) )
        return false;
    FSMgr::FileHandle *fil = uaOpenFileAlloc(name, "rb");
    if ( !fil )
        return false;
    uint8_t tmp[65536];
    size_t n;
    while ( (n = fil->read(tmp, sizeof(tmp))) > 0 )
        out->insert(out->end(), tmp, tmp + n);
    delete fil;
    return true;
}

// HdImage without its cache: a new RGBA32 surface the caller frees (big pictures used once, the sky panoramas)
SDL_Surface *GFXEngine::HdImageUncached(const std::string &name)
{
    std::vector<uint8_t> buf;
    if ( !HdBytes(name, &buf) || buf.empty() )
        return NULL;
    SDL_Surface *img = IMG_Load_RW(SDL_RWFromConstMem(buf.data(), buf.size()), 1);
    if ( !img )
        return NULL;
    SDL_Surface *res = SDL_ConvertSurfaceFormat(img, SDL_PIXELFORMAT_RGBA32, 0);
    SDL_FreeSurface(img);
    return res;
}

// a GL texture (mipmaps) from a picture that repeats left-right: a 360 deg panorama (rfsky.cpp)
bool GFXEngine::PanoramaTexture(SDL_Surface *img, ResBitmap *out)
{
    out->swTex = img;
    out->width = img->w;
    out->height = img->h;
    bool ok = AllocTexture(out);
    out->swTex = NULL;
    if ( !ok || !out->hwTex )
        return false;
    BindTexNow(out->hwTex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    return true;
}

SDL_Surface *GFXEngine::HdImage(const std::string &name)
{
    std::unordered_map<std::string, SDL_Surface *> &cache = s_hdImageCache;
    auto it = cache.find(name);
    if ( it != cache.end() )
        return it->second;

    LoadTimer lt("HdImage", name);
    SDL_Surface *res = HdImageUncached(name);
    cache[name] = res;
    if ( res )
        HudName(res, name.substr(name.rfind('/') + 1));
    return res;
}

void GFXEngine::HudBounds(int &bx0, int &by0, int &bx1, int &by1) const
{
    if ( !_hudClipOn )
        return;
    bx0 = std::max(bx0, (int)ceilf(_hudClip[0]));
    by0 = std::max(by0, (int)ceilf(_hudClip[1]));
    bx1 = std::min(bx1, (int)floorf(_hudClip[2]) - 1);
    by1 = std::min(by1, (int)floorf(_hudClip[3]) - 1);
}

void GFXEngine::SetHudClip(float x0, float y0, float x1, float y1)
{
    if ( !LineSurface )
        return;
    float sx = (float)LineSurface->w / _resolution.x, sy = (float)LineSurface->h / _resolution.y;
    _hudClip[0] = x0 * sx;
    _hudClip[1] = y0 * sy;
    _hudClip[2] = x1 * sx;
    _hudClip[3] = y1 * sy;
    _hudClipOn = true;
}

void GFXEngine::SetHudClipFromRaster()
{
    SetHudClip(_clip.left, _clip.top, _clip.right + 1, _clip.bottom + 1);
}

void GFXEngine::HudClearRect(float x, float y, float w, float h)
{
    SDL_Surface *s = LineSurface;
    if ( !s || w <= 0 || h <= 0 )
        return;
    float sx = (float)s->w / _resolution.x, sy = (float)s->h / _resolution.y;
    SDL_Rect r;
    r.x = (int)floorf(x * sx);
    r.y = (int)floorf(y * sy);
    r.w = (int)ceilf((x + w) * sx) - r.x;
    r.h = (int)ceilf((y + h) * sy) - r.y;
    if ( !_segOps.empty() ) // the GPU lines drawn before go too
    {
        SegOp c = {};
        c.clear = true;
        c.x1 = r.x; c.y1 = r.y; c.x2 = r.x + r.w; c.y2 = r.y + r.h;
        _segOps.push_back(c);
    }
    // the layer starts every frame empty: only what was drawn this frame under the window is cleared
    // (it marked and cleared whole windows, the bottom bar = the whole width, every frame)
    const uint32_t zero = SDL_MapRGBA(s->format, 0, 0, 0, 0);
    if ( _lineX.x0.size() == _lineDirty.size() )
    {
        int b0 = std::max(0, r.y / (int)LINE_BAND), b1 = std::min((int)_lineDirty.size() - 1, (r.y + r.h - 1) / (int)LINE_BAND);
        for (int b = b0; b <= b1; b++)
        {
            if ( !_lineDirty[b] )
                continue;
            int x0 = std::max(r.x, _lineX.x0[b]), x1 = std::min(r.x + r.w - 1, _lineX.x1[b]);
            int y0 = std::max(r.y, b * (int)LINE_BAND), y1 = std::min(r.y + r.h, (b + 1) * (int)LINE_BAND);
            if ( x1 < x0 || y1 <= y0 )
                continue;
            SDL_Rect c = {x0, y0, x1 - x0 + 1, y1 - y0};
            SDL_FillRect(s, &c, zero);
        }
    }
    else
    {
        MarkLineRows(r.y, r.y + r.h - 1, r.x, r.x + r.w - 1);
        SDL_FillRect(s, &r, zero);
    }
    _hudLevel++;
    _hudCuts.push_back({_hudLevel, (float)r.x, (float)r.y, (float)(r.x + r.w), (float)(r.y + r.h)});
}

void GFXEngine::HudFillRectPx(float x, float y, float w, float h, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    if ( !LineSurface || w <= 0 || h <= 0 || !a )
        return;
    float sx = (float)LineSurface->w / _resolution.x, sy = (float)LineSurface->h / _resolution.y;
    HudQueue(0, 0, 0, 1, 1, x * sx, y * sy, (x + w) * sx, (y + h) * sy, r, g, b, a);
}

static std::map<SDL_Surface *, GLuint> s_hudTexs;

// COOP: HUD blink detector (24-11: the Remastered HUD blinks at times, not known when). In the game, whatever
// the HUD drew for a while, is missing for a moment and comes back on its own goes to the log (COOP FLICKER), with
// what it was, where, and what was going on. What blinks on purpose is missing 200 ms or more: not logged.
// It sees what is sent to draw (pictures and texts queued; not lines nor the 2D layers), not what the driver
// does with it (UA_TESTPIX sees that). Only logs; UA_TESTFLICKER=<n> drops something on purpose every n frames, to test it.
std::string GFXEngine::FlickerContext;

namespace
{
std::unordered_map<SDL_Surface *, std::string> s_hudNames; // pictures and texts, to name them in the log
std::unordered_map<GLuint, std::string> s_hudTexNames;

struct HudWatch
{
    static const int GAP_MS = 120;    // missing longer than this = on purpose (or a slow frame)
    static const int STABLE_MS = 250; // must have been there this long before
    // fixed table (~3000 pieces per frame): a piece not seen for GAP_MS leaves its place to another
    static const uint32_t SIZE = 1 << 15, PROBE = 8;
    struct Rec { uint64_t key = 0; uint32_t first = 0, last = 0; int lastFrame = 0; };
    std::vector<Rec> recs;
    int frame = 0;
    uint32_t now = 0, lastLog = 0;
    int logged = 0, skipped = 0;
    bool on = false;
    // COOP 25-11: not a blink: what only moved (an icon of the map one pixel away, the map scrolled one sector) or
    // changed in its place (a figure, a bar): something new of about its size appeared right there while it was
    // missing. Where each new piece appeared, by cells and three sizes. And the tooltips while a mouse button is down.
    static const int CELL = 16, GRIDW = 256, GRIDH = 128;
    struct New { int frame = 0; uint16_t cx = 0, cy = 0, w = 0, h = 0; };
    std::vector<New> grid;
    std::vector<std::pair<int, New>> fresh; // of this frame, into the grid at its end
    int mouseFrame = 0, moved = 0;
    // what came back in this frame
    int n = 0, gapMs = 0, gapFrames = 0;
    float bx0 = 0, by0 = 0, bx1 = 0, by1 = 0;
    std::string names;

    void Reset()
    {
        recs.assign(SIZE, Rec());
        grid.assign(3 * GRIDW * GRIDH, New());
        fresh.clear();
        moved = 0;
        logged = skipped = 0; // COOP 27-11: the 200 lines are per level (it resets on leaving the menus), not per run
    }

    static int CellOf(int x, int y, float w, float h)
    {
        const float big = std::max(w, h);
        const int layer = big < 24 ? 0 : (big < 96 ? 1 : 2);
        return (layer * GRIDH + (y & (GRIDH - 1))) * GRIDW + (x & (GRIDW - 1));
    }

    static New NewOf(float x0, float y0, float x1, float y1, int frame)
    {
        New k;
        k.frame = frame;
        k.cx = (uint16_t)std::max(0.0f, (x0 + x1) / 2);
        k.cy = (uint16_t)std::max(0.0f, (y0 + y1) / 2);
        k.w = (uint16_t)std::max(1.0f, x1 - x0 + 0.5f);
        k.h = (uint16_t)std::max(1.0f, y1 - y0 + 0.5f);
        return k;
    }

    void Fresh(const New &k)
    {
        fresh.emplace_back(CellOf(k.cx / CELL, k.cy / CELL, k.w, k.h), k);
    }

    // Something new took the place of this one after that frame?
    bool Replaced(const New &k, int lastFrame) const
    {
        // the size may put it in the next layer (a figure 23 px high for one of 25)
        for (int layer = 0; layer < 3; layer++)
        {
            const float lw = layer == 0 ? 1 : (layer == 1 ? 24 : 96);
            for (int dy = -1; dy <= 1; dy++)
                for (int dx = -1; dx <= 1; dx++)
                {
                    const New &o = grid[CellOf(k.cx / CELL + dx, k.cy / CELL + dy, lw, lw)];
                    if ( o.frame <= lastFrame )
                        continue;
                    if ( o.w > 2 * k.w || k.w > 2 * o.w || o.h > 2 * k.h || k.h > 2 * o.h )
                        continue;
                    const int lim = std::max(CELL, (int)std::min(k.w, k.h) / 2);
                    if ( std::abs((int)o.cx - k.cx) <= std::max(lim, k.w / 4) && std::abs((int)o.cy - k.cy) <= lim )
                        return true;
                }
        }
        return false;
    }

    void Begin()
    {
        frame++;
        now = SDL_GetTicks();
        n = gapMs = gapFrames = 0;
        names.clear();
        if ( SDL_GetMouseState(NULL, NULL) )
            mouseFrame = frame;
    }

    void Back(int ms, int frames, float x0, float y0, float x1, float y1)
    {
        if ( !n )
        {
            bx0 = x0; by0 = y0; bx1 = x1; by1 = y1;
        }
        else
        {
            bx0 = std::min(bx0, x0); by0 = std::min(by0, y0);
            bx1 = std::max(bx1, x1); by1 = std::max(by1, y1);
        }
        n++;
        gapMs = std::max(gapMs, ms);
        gapFrames = std::max(gapFrames, frames);
    }

    void Op(GLuint tex, float u0, float v0, float u1, float v1, float x0, float y0, float x1, float y1)
    {
        uint64_t k = 1469598103934665603ull;
        auto mix = [&](uint32_t v) { k = (k ^ v) * 1099511628211ull; };
        mix(tex);
        mix((int)floorf(x0 + 0.5f));
        mix((int)floorf(y0 + 0.5f));
        mix((int)floorf(x1 + 0.5f));
        mix((int)floorf(y1 + 0.5f));
        if ( tex ) // which picture of the sheet
        {
            mix((int)floorf(u0 * 8192 + 0.5f));
            mix((int)floorf(v0 * 8192 + 0.5f));
            mix((int)floorf(u1 * 8192 + 0.5f));
            mix((int)floorf(v1 * 8192 + 0.5f));
        }
        k ^= k >> 29;
        if ( !k ) k = 1;
        Rec *found = NULL, *room = NULL;
        for (uint32_t i = 0; i < PROBE; i++)
        {
            Rec &e = recs[(uint32_t)(k + i) & (SIZE - 1)];
            if ( e.key == k ) { found = &e; break; }
            if ( !room && (!e.key || now - e.last > (uint32_t)GAP_MS) ) room = &e;
        }
        const New here = NewOf(x0, y0, x1, y1, frame);
        if ( !found )
        {
            Fresh(here);
            if ( room )
            {
                room->key = k;
                room->first = room->last = now;
                room->lastFrame = frame;
            }
            return;
        }
        Rec &rec = *found;
        const int miss = frame - rec.lastFrame - 1;
        if ( miss > 0 )
        {
            const int ms = now - rec.last;
            if ( ms <= GAP_MS && rec.last - rec.first >= (uint32_t)STABLE_MS )
            {
                auto it = s_hudTexNames.find(tex);
                const std::string name = !tex ? "fill" : (it != s_hudTexNames.end() ? it->second : "?");
                if ( Replaced(here, rec.lastFrame) || (name[0] == '\'' && mouseFrame > rec.lastFrame) )
                    moved++;
                else
                {
                    Back(ms, miss, x0, y0, x1, y1);
                    if ( n <= 4 )
                        names += (names.empty() ? "" : ", ") + name;
                }
            }
            Fresh(here);
            rec.first = now;
        }
        rec.last = now;
        rec.lastFrame = frame;
    }

    void End()
    {
        for (const std::pair<int, New> &f : fresh)
            grid[f.first] = f.second;
        fresh.clear();
        if ( !n )
            return;
        if ( logged >= 200 || (logged && now - lastLog < 1000) )
        {
            skipped++;
            return;
        }
        ypa_log_out("COOP FLICKER: %d pieces missing %d frames (%d ms) at %d,%d-%d,%d [%s], %d more since the last line, %d moved or changed | %s\n",
                    n, gapFrames, gapMs, (int)bx0, (int)by0, (int)bx1, (int)by1, names.c_str(), skipped, moved,
                    GFXEngine::FlickerContext.c_str());
        logged++;
        lastLog = now;
        skipped = moved = 0;
    }
};
HudWatch s_watch;
}

void GFXEngine::HudName(SDL_Surface *img, const std::string &name)
{
    s_hudNames[img] = name;
}

void GFXEngine::HudForget(SDL_Surface *img)
{
    s_hudNames.erase(img);
    auto it = s_hudTexs.find(img);
    if ( it != s_hudTexs.end() )
    {
        ForgetBoundTex(it->second);
        glDeleteTextures(1, &it->second);
        s_mipTex.erase(it->second);
        s_hudTexNames.erase(it->second);
        s_hudTexs.erase(it);
    }
}

GLuint GFXEngine::HudTexture(SDL_Surface *img)
{
    std::map<SDL_Surface *, GLuint> &texs = s_hudTexs;
    auto it = texs.find(img);
    if ( it != texs.end() )
        return it->second;

    LoadTimer lt("HudTexture", std::to_string(img->w) + "x" + std::to_string(img->h));
    GLuint t = 0;
    glGenTextures(1, &t);
    BindTexNow(t); // COOP: see ForgetBoundTex
    GfxStates save = _states;
    _states.Tex = t;
    SetRenderStates(0);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    SDL_LockSurface(img);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, img->pitch / 4);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, img->w, img->h, 0, GL_RGBA, GL_UNSIGNED_BYTE, img->pixels);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    SDL_UnlockSurface(img);
    if ( Glext::GLGenerateMipmap )
    {
        Glext::GLGenerateMipmap(GL_TEXTURE_2D);
        s_mipTex.insert(t);
    }
    _states = save;
    SetRenderStates(0);
    texs[img] = t;
    auto nm = s_hudNames.find(img);
    s_hudTexNames[t] = nm != s_hudNames.end() ? nm->second : fmt::sprintf("picture %dx%d", img->w, img->h);
    return t;
}

void GFXEngine::HudQueue(GLuint tex, float u0, float v0, float u1, float v1, float X0, float Y0, float X1, float Y1, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    if ( _hudClipOn ) // cut by the clip, moving the picture coordinates the same
    {
        float du = (u1 - u0) / (X1 - X0), dv = (v1 - v0) / (Y1 - Y0);
        if ( X0 < _hudClip[0] ) { u0 += (_hudClip[0] - X0) * du; X0 = _hudClip[0]; }
        if ( X1 > _hudClip[2] ) { u1 -= (X1 - _hudClip[2]) * du; X1 = _hudClip[2]; }
        if ( Y0 < _hudClip[1] ) { v0 += (_hudClip[1] - Y0) * dv; Y0 = _hudClip[1]; }
        if ( Y1 > _hudClip[3] ) { v1 -= (Y1 - _hudClip[3]) * dv; Y1 = _hudClip[3]; }
    }
    if ( X1 <= X0 || Y1 <= Y0 )
        return;
    _hudOps.push_back({tex, u0, v0, u1, v1, X0, Y0, X1, Y1, r, g, b, a, _hudLevel});
}

void GFXEngine::HudFlush()
{
    // COOP: blink detector (HudWatch), only in the game. Off since 08-12 (with the big map open it checked ~26000
    // pieces a frame, ~1.2 ms); UA_FLICKERWATCH=1 turns it on for tests
    static const bool wantWatch = SDL_getenv("UA_FLICKERWATCH") != NULL;
    const bool watch = wantWatch && LineSurface && !_shellModeCur && Remaster() && !FlickerContext.empty();
    if ( watch )
    {
        if ( !s_watch.on )
            s_watch.Reset();
        s_watch.Begin();
        static const int testEvery = SDL_getenv("UA_TESTFLICKER") ? std::max(1, atoi(SDL_getenv("UA_TESTFLICKER"))) : 0;
        if ( testEvery && s_watch.frame % testEvery == 0 )
        {
            const bool all = (s_watch.frame / testEvery) % 2;
            ypa_log_out("TESTFLICKER: frame without %s, %d pieces\n", all ? "any piece" : "a third of the pieces", (int)_hudOps.size());
            _hudOps.resize(all ? 0 : _hudOps.size() * 2 / 3);
        }
    }
    s_watch.on = watch;

    if ( _hudOps.empty() || !LineSurface )
    {
        if ( watch )
            s_watch.End();
        HudReset();
        return;
    }

    PerfParts::Add(PerfParts::C_HUDOPS, _hudOps.size());
    PerfParts::Add(PerfParts::C_HUDCUTS, _hudCuts.size());
    // cut out the windows drawn later: a rectangle minus a rectangle = up to 4 rectangles
    std::vector<HudOp> ops, next;
    std::vector<TVertex> batch;
    batch.reserve(_hudOps.size() * 4);
    GLuint batchTex = 0;
    ops.reserve(_hudOps.size());
    for (const HudOp &o0 : _hudOps)
    {
        ops.clear();
        ops.push_back(o0);
        for (const HudCut &k : _hudCuts)
        {
            if ( k.level <= o0.level )
                continue;
            next.clear();
            for (const HudOp &o : ops)
            {
                if ( o.x1 <= k.x0 || o.x0 >= k.x1 || o.y1 <= k.y0 || o.y0 >= k.y1 )
                {
                    next.push_back(o);
                    continue;
                }
                float du = (o.u1 - o.u0) / (o.x1 - o.x0), dv = (o.v1 - o.v0) / (o.y1 - o.y0);
                auto part = [&](float x0, float y0, float x1, float y1)
                {
                    if ( x1 <= x0 || y1 <= y0 )
                        return;
                    HudOp p = o;
                    p.x0 = x0; p.y0 = y0; p.x1 = x1; p.y1 = y1;
                    p.u0 = o.u0 + (x0 - o.x0) * du; p.u1 = o.u0 + (x1 - o.x0) * du;
                    p.v0 = o.v0 + (y0 - o.y0) * dv; p.v1 = o.v0 + (y1 - o.y0) * dv;
                    next.push_back(p);
                };
                part(o.x0, o.y0, o.x1, k.y0);                                           // above
                part(o.x0, k.y1, o.x1, o.y1);                                           // below
                part(o.x0, std::max(o.y0, k.y0), k.x0, std::min(o.y1, k.y1));           // left
                part(k.x1, std::max(o.y0, k.y0), o.x1, std::min(o.y1, k.y1));           // right
            }
            ops.swap(next);
            if ( ops.empty() )
                break;
        }

        float W = LineSurface->w, H = LineSurface->h;
        for (const HudOp &o : ops)
        {
            if ( watch )
                s_watch.Op(o.tex, o.u0, o.v0, o.u1, o.v1, o.x0, o.y0, o.x1, o.y1);
            if ( o.tex != batchTex && !batch.empty() )
            {
                HudDrawBatch(batchTex, batch);
                batch.clear();
            }
            batchTex = o.tex;
            float nx0 = o.x0 / W * 2 - 1, nx1 = o.x1 / W * 2 - 1;
            float ny0 = 1 - o.y0 / H * 2, ny1 = 1 - o.y1 / H * 2;
            TGLColor cl(o.r / 255.0f, o.g / 255.0f, o.b / 255.0f, o.a / 255.0f);
            batch.push_back( GFX::TVertex( vec3f(nx0, ny0, 0.0), tUtV(o.u0, o.v0), cl ) );
            batch.push_back( GFX::TVertex( vec3f(nx0, ny1, 0.0), tUtV(o.u0, o.v1), cl ) );
            batch.push_back( GFX::TVertex( vec3f(nx1, ny1, 0.0), tUtV(o.u1, o.v1), cl ) );
            batch.push_back( GFX::TVertex( vec3f(nx1, ny0, 0.0), tUtV(o.u1, o.v0), cl ) );
        }
    }
    if ( !batch.empty() )
        HudDrawBatch(batchTex, batch);
    if ( watch )
        s_watch.End();
    HudReset();
}

void GFXEngine::HudDrawBatch(GLuint tex, const std::vector<TVertex> &vtx, bool bake)
{
    size_t quads = vtx.size() / 4;
    if ( !quads )
        return;
    PerfParts::Add(PerfParts::C_HUDDRAWS, 1);

    GfxStates save = _states;
    if ( !bake ) // baking: the viewport of the cache texture, set by HudCaptureEnd
        SetOutputViewport();
    SetProjectionMatrix( mat4x4f() );
    SetModelViewMatrix( mat4x4f() );
    _states.DepthTest = false;
    _states.Zwrite = false;
    _states.AlphaBlend = true;
    // the cache texture holds premultiplied colour (baked with the alpha added, see HudCaptureEnd)
    _states.SrcBlend = (tex && tex == _hudCacheTex) ? GL_ONE : GL_SRC_ALPHA;
    _states.DstBlend = GL_ONE_MINUS_SRC_ALPHA;
    _states.Tex = tex;
    _states.TexBlend = 2;
    _states.Prog = _stdShaderProg;
    _states.AlphaTest = false;
    _states.Shaded = true;
    _states.LinearFilter = true;

    if ( !_vbo )
    {
        SetRenderStates(0);
        for (size_t q = 0; q < quads; q++)
        {
            std::array<TVertex, 4> one = {vtx[q * 4], vtx[q * 4 + 1], vtx[q * 4 + 2], vtx[q * 4 + 3]};
            DrawVtxQuad(one);
        }
        _states = save;
        return;
    }

    if ( !_hudVbo )
        Glext::GLGenBuffers(1, &_hudVbo);
    if ( !_hudIbo )
        Glext::GLGenBuffers(1, &_hudIbo);

    _states.DataBuf = _hudVbo;
    _states.IndexBuf = _hudIbo;
    SetRenderStates(0);

    // baking into the cache: colour as always, but the alpha adds up (over) -> premultiplied colour, drawn later
    // with ONE / ONE_MINUS_SRC_ALPHA it looks the same as the pieces drawn one by one
    typedef void (APIENTRY *BlendSepFn)(GLenum, GLenum, GLenum, GLenum);
    static BlendSepFn blendSep = (BlendSepFn)SDL_GL_GetProcAddress("glBlendFuncSeparate");
    if ( bake && blendSep )
        blendSep(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);

    if ( quads > _hudIboQuads )
    {
        _hudIboQuads = std::max(quads, (size_t)1024);
        std::vector<uint32_t> idx(_hudIboQuads * 6);
        for (size_t q = 0; q < _hudIboQuads; q++)
        {
            uint32_t b = q * 4;
            uint32_t *p = &idx[q * 6];
            p[0] = b; p[1] = b + 1; p[2] = b + 2; p[3] = b; p[4] = b + 2; p[5] = b + 3;
        }
        Glext::GLBufferData(GL_ELEMENT_ARRAY_BUFFER, idx.size() * sizeof(uint32_t), idx.data(), GL_STATIC_DRAW);
    }
    Glext::GLBufferData(GL_ARRAY_BUFFER, sizeof(TVertex) * vtx.size(), vtx.data(), GL_STREAM_DRAW);

    if (_lastStates.Prog.PosLoc != -1)
        Glext::GLVertexAttribPointer(_lastStates.Prog.PosLoc, 3, GL_FLOAT, GL_FALSE,  sizeof(TVertex), (void *)offsetof(TVertex, Pos));
    if (_lastStates.Prog.ColorLoc != -1)
        Glext::GLVertexAttribPointer(_lastStates.Prog.ColorLoc, 4, GL_FLOAT, GL_FALSE,  sizeof(TVertex), (void *)offsetof(TVertex, Color));
    if (_lastStates.Prog.UVLoc != -1)
        Glext::GLVertexAttribPointer(_lastStates.Prog.UVLoc, 2, GL_FLOAT, GL_FALSE,  sizeof(TVertex), (void *)offsetof(TVertex, TexCoord));

    CommitUBOParameters();
    glDrawElements(GL_TRIANGLES, quads * 6, GL_UNSIGNED_INT, NULL);
    if ( bake && blendSep )
        glBlendFunc(_lastStates.SrcBlend, _lastStates.DstBlend); // what the state cache believes is set
    _states = save;
}


// COOP (Remastered, 08-12): a tile that has no HD picture is queued as a GPU piece from an RGBA copy of its
// tileset (the colour key transparent), instead of being drawn on the 2D layer: everything a window draws is then
// GPU pieces (the big map is cached in a texture, HudCaptureEnd) and the 2D layer has less to upload
void GFXEngine::TestFill2D(uint8_t r, uint8_t g, uint8_t b)
{
    SDL_Surface *s = Screen();
    if ( !s )
        return;
    SDL_FillRect(s, NULL, SDL_MapRGBA(s->format, r, g, b, 255));
    MarkScreenRect(SDL_Rect{0, 0, s->w, s->h});
}

bool GFXEngine::SwTileGpu(SDL_Surface *src, const Common::Rect &sRect, int x, int y)
{
    if ( !src || !LineSurface || !src->format || src->format->BytesPerPixel != 4 )
        return false;
    static std::map<SDL_Surface *, SDL_Surface *> copies;
    SDL_Surface *&rgba = copies[src];
    if ( !rgba )
    {
        rgba = SDL_CreateRGBSurfaceWithFormat(0, src->w, src->h, 32, SDL_PIXELFORMAT_ABGR8888); // R, G, B, A bytes
        if ( !rgba )
            return false;
        uint32_t key = 0;
        const bool hasKey = SDL_GetColorKey(src, &key) == 0;
        SDL_LockSurface(src);
        SDL_LockSurface(rgba);
        for (int j = 0; j < src->h; j++)
        {
            const uint32_t *ps = (const uint32_t *)((const uint8_t *)src->pixels + j * src->pitch);
            uint8_t *pd = (uint8_t *)rgba->pixels + j * rgba->pitch;
            for (int i = 0; i < src->w; i++, pd += 4)
            {
                if ( hasKey && ps[i] == key )
                {
                    pd[0] = pd[1] = pd[2] = pd[3] = 0;
                    continue;
                }
                SDL_GetRGBA(ps[i], src->format, &pd[0], &pd[1], &pd[2], &pd[3]); // its own alpha, as the 2D layer gets it
            }
        }
        SDL_UnlockSurface(rgba);
        SDL_UnlockSurface(src);
    }
    // each tile in its own picture (sampling the whole tileset pulled in a column of the next tile), and its
    // transparent pixels with the colour of the nearest opaque one (they were black: a dark rim when filtered)
    static std::map<std::tuple<SDL_Surface *, int, int, int, int>, SDL_Surface *> tiles;
    SDL_Surface *&one = tiles[std::make_tuple(src, (int)sRect.left, (int)sRect.top, (int)sRect.right, (int)sRect.bottom)];
    if ( !one )
    {
        const int w = sRect.Width(), h = sRect.Height();
        if ( w <= 0 || h <= 0 || sRect.left < 0 || sRect.top < 0 || sRect.right > rgba->w || sRect.bottom > rgba->h )
            return false;
        one = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_ABGR8888);
        if ( !one )
            return false;
        for (int j = 0; j < h; j++)
            memcpy((uint8_t *)one->pixels + j * one->pitch, (uint8_t *)rgba->pixels + (sRect.top + j) * rgba->pitch + sRect.left * 4, w * 4);
        // grow the colour of the opaque pixels into the transparent ones, a ring at a time (alpha stays 0)
        std::vector<uint8_t> done(w * h);
        for (int j = 0; j < h; j++)
            for (int i = 0; i < w; i++)
                done[j * w + i] = ((uint8_t *)one->pixels)[j * one->pitch + i * 4 + 3] != 0;
        for (int pass = 0; pass < 4; pass++)
        {
            std::vector<uint8_t> next = done;
            bool grew = false;
            for (int j = 0; j < h; j++)
                for (int i = 0; i < w; i++)
                {
                    if ( done[j * w + i] ) continue;
                    int r = 0, g = 0, b = 0, n = 0;
                    for (int dj = -1; dj <= 1; dj++)
                        for (int di = -1; di <= 1; di++)
                        {
                            const int ii = i + di, jj = j + dj;
                            if ( ii < 0 || jj < 0 || ii >= w || jj >= h || !done[jj * w + ii] ) continue;
                            const uint8_t *q = (uint8_t *)one->pixels + jj * one->pitch + ii * 4;
                            r += q[0]; g += q[1]; b += q[2]; n++;
                        }
                    if ( !n ) continue;
                    uint8_t *d = (uint8_t *)one->pixels + j * one->pitch + i * 4;
                    d[0] = r / n; d[1] = g / n; d[2] = b / n;
                    next[j * w + i] = 1;
                    grew = true;
                }
            done.swap(next);
            if ( !grew ) break;
        }
    }
    HudImagePxSub(one, 0.0f, 0.0f, 1.0f, 1.0f, x, y, sRect.Width(), sRect.Height());
    return true;
}

void GFXEngine::HudCaptureBegin()
{
    _capOps0 = _hudOps.size();
    _capSegs0 = _segOps.size();
    _capCuts0 = _hudCuts.size();
    _capScr0 = _markScrCount;
    _capLine0 = _markLineCount;
}

bool GFXEngine::HudCaptureEnd(float x, float y, float w, float h)
{
    _hudCacheOk = false;
    SDL_Surface *s = LineSurface;
    if ( !s || !_vbo || !Glext::GLGenFramebuffers || !Glext::GLFrameBufferTexture2D || w <= 0 || h <= 0 )
        return false;
    // only what the GPU pieces hold can be kept: nothing on the 2D or line layers, no window inside it
    size_t segClears = 0;
    for (size_t i = _capSegs0; i < _segOps.size(); i++)
        segClears += _segOps[i].clear;
    if ( _markScrCount != _capScr0 || _markLineCount != _capLine0 || _hudCuts.size() != _capCuts0 || _hudOps.size() < _capOps0 || segClears )
    {
        static int told = 0;
        if ( told++ < 5 )
            ypa_log_out("COOP HUD CACHE: not cached: 2D layer marks %d, line layer marks %d, windows inside %d, line clears %d\n",
                        (int)(_markScrCount - _capScr0), (int)(_markLineCount - _capLine0), (int)(_hudCuts.size() - _capCuts0), (int)segClears);
        return false;
    }

    const int W = s->w, H = s->h;
    if ( !_hudCacheFbo || _hudCacheW != W || _hudCacheH != H )
    {
        if ( !_hudCacheTex )
            glGenTextures(1, &_hudCacheTex);
        BindTexNow(_hudCacheTex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, W, H, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
        GLint prev = 0;
        glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prev);
        if ( !_hudCacheFbo )
            Glext::GLGenFramebuffers(1, &_hudCacheFbo);
        Glext::GLBindFramebuffer(GL_FRAMEBUFFER, _hudCacheFbo);
        Glext::GLFrameBufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, _hudCacheTex, 0);
        const bool complete = Glext::GLCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        Glext::GLBindFramebuffer(GL_FRAMEBUFFER, prev);
        if ( !complete )
        {
            ypa_log_out("COOP HUD CACHE: no framebuffer, map drawn as always\n");
            return false;
        }
        _hudCacheW = W;
        _hudCacheH = H;
    }

    const float sx = (float)W / _resolution.x, sy = (float)H / _resolution.y;
    const int rx0 = std::max(0, (int)floorf(x * sx)), ry0 = std::max(0, (int)floorf(y * sy));
    const int rx1 = std::min(W, (int)ceilf((x + w) * sx)), ry1 = std::min(H, (int)ceilf((y + h) * sy));
    if ( rx1 <= rx0 || ry1 <= ry0 )
        return false;

    GLint prevFb = 0, prevVp[4];
    GLfloat prevClear[4];
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prevFb);
    glGetIntegerv(GL_VIEWPORT, prevVp);
    glGetFloatv(GL_COLOR_CLEAR_VALUE, prevClear);
    const bool prevScissor = glIsEnabled(GL_SCISSOR_TEST);
    Glext::GLBindFramebuffer(GL_FRAMEBUFFER, _hudCacheFbo);
    glViewport(0, 0, W, H);
    glEnable(GL_SCISSOR_TEST);
    glScissor(rx0, H - ry1, rx1 - rx0, ry1 - ry0);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);

    // the pieces, in order, batched by texture (as HudFlush; nothing inside to cut out)
    std::vector<TVertex> batch;
    batch.reserve((_hudOps.size() - _capOps0) * 4);
    GLuint batchTex = 0;
    for (size_t i = _capOps0; i < _hudOps.size(); i++)
    {
        const HudOp &o = _hudOps[i];
        if ( o.tex != batchTex && !batch.empty() )
        {
            HudDrawBatch(batchTex, batch, true);
            batch.clear();
        }
        batchTex = o.tex;
        float nx0 = o.x0 / W * 2 - 1, nx1 = o.x1 / W * 2 - 1;
        float ny0 = 1 - o.y0 / H * 2, ny1 = 1 - o.y1 / H * 2;
        TGLColor cl(o.r / 255.0f, o.g / 255.0f, o.b / 255.0f, o.a / 255.0f);
        batch.push_back( GFX::TVertex( vec3f(nx0, ny0, 0.0), tUtV(o.u0, o.v0), cl ) );
        batch.push_back( GFX::TVertex( vec3f(nx0, ny1, 0.0), tUtV(o.u0, o.v1), cl ) );
        batch.push_back( GFX::TVertex( vec3f(nx1, ny1, 0.0), tUtV(o.u1, o.v1), cl ) );
        batch.push_back( GFX::TVertex( vec3f(nx1, ny0, 0.0), tUtV(o.u1, o.v0), cl ) );
    }
    if ( !batch.empty() )
        HudDrawBatch(batchTex, batch, true);

    Glext::GLBindFramebuffer(GL_FRAMEBUFFER, prevFb);
    glViewport(prevVp[0], prevVp[1], prevVp[2], prevVp[3]);
    glClearColor(prevClear[0], prevClear[1], prevClear[2], prevClear[3]);
    if ( !prevScissor )
        glDisable(GL_SCISSOR_TEST);

    _hudOps.resize(_capOps0);
    _hudCacheRect[0] = rx0; _hudCacheRect[1] = ry0; _hudCacheRect[2] = rx1; _hudCacheRect[3] = ry1;
    _hudCacheSegs.assign(_segOps.begin() + _capSegs0, _segOps.end());
    _hudCacheOk = true;
    HudCachePushOp(); // this frame too, the same way as the next ones (its lines are already queued)
    return true;
}

void GFXEngine::HudCachePushOp()
{
    // the texture holds the screen upside down (GL rows from the bottom)
    const float W = _hudCacheW, H = _hudCacheH;
    const float *r = _hudCacheRect;
    _hudOps.push_back({_hudCacheTex, r[0] / W, 1.0f - r[1] / H, r[2] / W, 1.0f - r[3] / H, r[0], r[1], r[2], r[3], 255, 255, 255, 255, _hudLevel});
}

void GFXEngine::HudCacheReplay()
{
    if ( !_hudCacheOk )
        return;
    HudCachePushOp();
    _segOps.insert(_segOps.end(), _hudCacheSegs.begin(), _hudCacheSegs.end());
}

// COOP (Remastered): many quads in one draw (the trails: up to ~2000 a frame, one draw each cost 2/3 of the frame rate)
void GFXEngine::DrawVtxBatch(const std::vector<TVertex> &vtx)
{
    size_t quads = vtx.size() / 4;
    if ( !quads )
        return;
    if ( !_vbo )
    {
        for (size_t q = 0; q < quads; q++)
        {
            std::array<TVertex, 4> one = {vtx[q * 4], vtx[q * 4 + 1], vtx[q * 4 + 2], vtx[q * 4 + 3]};
            DrawVtxQuad(one);
        }
        return;
    }
    if ( !_fxVbo )
        Glext::GLGenBuffers(1, &_fxVbo);
    if ( !_hudIbo )
        Glext::GLGenBuffers(1, &_hudIbo);
    _states.DataBuf = _fxVbo;
    _states.IndexBuf = _hudIbo;
    SetRenderStates(0);
    if ( quads > _hudIboQuads )
    {
        _hudIboQuads = std::max(quads, (size_t)1024);
        std::vector<uint32_t> idx(_hudIboQuads * 6);
        for (size_t q = 0; q < _hudIboQuads; q++)
        {
            uint32_t b = q * 4;
            uint32_t *p = &idx[q * 6];
            p[0] = b; p[1] = b + 1; p[2] = b + 2; p[3] = b; p[4] = b + 2; p[5] = b + 3;
        }
        Glext::GLBufferData(GL_ELEMENT_ARRAY_BUFFER, idx.size() * sizeof(uint32_t), idx.data(), GL_STATIC_DRAW);
    }
    Glext::GLBufferData(GL_ARRAY_BUFFER, sizeof(TVertex) * vtx.size(), vtx.data(), GL_STREAM_DRAW);
    if (_lastStates.Prog.PosLoc != -1)
        Glext::GLVertexAttribPointer(_lastStates.Prog.PosLoc, 3, GL_FLOAT, GL_FALSE,  sizeof(TVertex), (void *)offsetof(TVertex, Pos));
    if (_lastStates.Prog.ColorLoc != -1)
        Glext::GLVertexAttribPointer(_lastStates.Prog.ColorLoc, 4, GL_FLOAT, GL_FALSE,  sizeof(TVertex), (void *)offsetof(TVertex, Color));
    if (_lastStates.Prog.UVLoc != -1)
        Glext::GLVertexAttribPointer(_lastStates.Prog.UVLoc, 2, GL_FLOAT, GL_FALSE,  sizeof(TVertex), (void *)offsetof(TVertex, TexCoord));
    CommitUBOParameters();
    glDrawElements(GL_TRIANGLES, quads * 6, GL_UNSIGNED_INT, NULL);
}

void GFXEngine::HudImagePx(SDL_Surface *img, float x, float y, float w, float h)
{
    HudImagePxSub(img, 0.0f, 0.0f, 1.0f, 1.0f, x, y, w, h);
}

void GFXEngine::HudImagePxTint(SDL_Surface *img, float x, float y, float w, float h, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    SDL_Surface *s = LineSurface;
    if ( !s || !img || w <= 0 || h <= 0 || !a )
        return;
    float sx = (float)s->w / _resolution.x, sy = (float)s->h / _resolution.y;
    HudQueue(HudTexture(img), 0, 0, 1, 1, x * sx, y * sy, (x + w) * sx, (y + h) * sy, r, g, b, a);
}

void GFXEngine::HudImagePxSub(SDL_Surface *img, float u0, float v0, float u1, float v1, float x, float y, float w, float h)
{
    SDL_Surface *s = LineSurface;
    if ( !s || !img || w <= 0 || h <= 0 || u1 <= u0 || v1 <= v0 )
        return;
    float sx = (float)s->w / _resolution.x, sy = (float)s->h / _resolution.y;
    HudQueue(HudTexture(img), u0, v0, u1, v1, x * sx, y * sy, (x + w) * sx, (y + h) * sy, 255, 255, 255, 255);
}

float GFXEngine::HudPxScale() const
{
    int h = LineSurface ? LineSurface->h : _resolution.y;
    float k = h / 900.0f;
    return k < 0.75f ? 0.75f : k;
}

// COOP: 8-bit-per-channel pixels (the native line layer) without SDL_GetRGBA/SDL_MapRGBA per pixel:
// the same values those return when no channel loses bits; any other format goes through SDL
struct Px8888
{
    const SDL_PixelFormat *f;
    bool fast;
    explicit Px8888(const SDL_PixelFormat *fmt)
    : f(fmt), fast(fmt->BytesPerPixel == 4 && fmt->Amask && !fmt->Rloss && !fmt->Gloss && !fmt->Bloss && !fmt->Aloss) {}
    inline void Get(uint32_t p, uint8_t &r, uint8_t &g, uint8_t &b, uint8_t &a) const
    {
        if ( !fast ) { SDL_GetRGBA(p, f, &r, &g, &b, &a); return; }
        r = (p & f->Rmask) >> f->Rshift;
        g = (p & f->Gmask) >> f->Gshift;
        b = (p & f->Bmask) >> f->Bshift;
        a = (p & f->Amask) >> f->Ashift;
    }
    inline uint32_t Map(uint8_t r, uint8_t g, uint8_t b, uint8_t a) const
    {
        if ( !fast ) return SDL_MapRGBA(f, r, g, b, a);
        return ((uint32_t)r << f->Rshift) | ((uint32_t)g << f->Gshift) | ((uint32_t)b << f->Bshift) | (((uint32_t)a << f->Ashift) & f->Amask);
    }
};

void GFXEngine::HudSeg(float x1, float y1, float x2, float y2, float halfW, float feather, uint8_t r, uint8_t g, uint8_t b, float a)
{
    SDL_Surface *s = LineSurface;
    if ( !s || s->format->BytesPerPixel != 4 || a <= 0.0f )
        return;

    // COOP: on the GPU (DrawSegLayer); UA_SEGCPU=1 draws them on the CPU as before, to compare
    static const bool segCpu = SDL_getenv("UA_SEGCPU") != NULL;
    if ( !segCpu && _vbo && Glext::GLGenFramebuffers && Glext::GLFrameBufferTexture2D )
    {
        if ( halfW + feather * 0.5f <= 0.0f || feather <= 0.0f )
            return;
        SegOp o;
        o.clear = false;
        o.x1 = x1; o.y1 = y1; o.x2 = x2; o.y2 = y2;
        o.halfW = halfW; o.feather = feather;
        o.r = r / 255.0f; o.g = g / 255.0f; o.b = b / 255.0f; o.a = a > 1.0f ? 1.0f : a;
        o.clip = _hudClipOn;
        o.c0 = _hudClip[0]; o.c1 = _hudClip[1]; o.c2 = _hudClip[2]; o.c3 = _hudClip[3];
        _segOps.push_back(o);
        return;
    }

    float ext = halfW + feather;
    int bx0 = std::max(0, (int)floorf(std::min(x1, x2) - ext));
    int by0 = std::max(0, (int)floorf(std::min(y1, y2) - ext));
    int bx1 = std::min(s->w - 1, (int)ceilf(std::max(x1, x2) + ext));
    int by1 = std::min(s->h - 1, (int)ceilf(std::max(y1, y2) + ext));
    HudBounds(bx0, by0, bx1, by1);
    if ( bx0 > bx1 || by0 > by1 )
        return;
    MarkLineRows(by0, by1, bx0, bx1);

    float dx = x2 - x1, dy = y2 - y1;
    float len2 = dx * dx + dy * dy;

    // COOP: the same pixels as before, cheaper: no square root where the distance alone decides
    // (with a margin so float rounding cannot change the result), and no SDL call per pixel
    const float lim = halfW + feather * 0.5f;
    if ( lim <= 0.0f || feather <= 0.0f )
        return;
    const float outD2 = lim * lim * 1.0001f + 1e-4f;                  // beyond: coverage <= 0
    const float in = lim - feather;
    const float inD2 = in > 0.0f ? in * in * 0.9999f - 1e-4f : -1.0f; // inside: coverage >= 1
    const Px8888 pf(s->format);

    for (int y = by0; y <= by1; y++)
    {
        uint32_t *row = (uint32_t *)((uint8_t *)s->pixels + y * s->pitch);
        float py = y + 0.5f;
        for (int x = bx0; x <= bx1; x++)
        {
            float px = x + 0.5f;
            float t = len2 > 0.0f ? ((px - x1) * dx + (py - y1) * dy) / len2 : 0.0f;
            t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
            float ex = px - (x1 + t * dx), ey = py - (y1 + t * dy);
            float d2 = ex * ex + ey * ey;
            if ( d2 > outD2 )
                continue;
            float cov;
            if ( d2 < inD2 )
                cov = 1.0f;
            else
            {
                float d = sqrtf(d2);
                cov = (lim - d) / feather;
                if ( cov <= 0.0f )
                    continue;
                if ( cov > 1.0f )
                    cov = 1.0f;
            }

            float sa = a * cov;
            uint8_t dr, dg, db, da;
            pf.Get(row[x], dr, dg, db, da);
            float fa = da / 255.0f;
            float oa = sa + fa * (1.0f - sa);
            if ( oa <= 0.0f )
                continue;
            float k1 = sa / oa, k2 = fa * (1.0f - sa) / oa;
            row[x] = pf.Map((uint8_t)(r * k1 + dr * k2 + 0.5f), (uint8_t)(g * k1 + dg * k2 + 0.5f),
                            (uint8_t)(b * k1 + db * k2 + 0.5f), (uint8_t)(oa * 255.0f + 0.5f));
        }
    }
}

void GFXEngine::HudLineAA(const Common::FLine &l, int pass, uint8_t r, uint8_t g, uint8_t b, uint8_t a, float width, uint8_t outlineA)
{
    // the same place as raster_func200
    HudLinePx(HudToPx(l.x1, false), HudToPx(l.y1, true), HudToPx(l.x2, false), HudToPx(l.y2, true), pass, r, g, b, a, width, outlineA);
}

void GFXEngine::HudPolyFillPx(const float *xy, int n, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    SDL_Surface *s = LineSurface;
    if ( !s || n < 3 || s->format->BytesPerPixel != 4 )
        return;

    float sx = (float)s->w / _resolution.x, sy = (float)s->h / _resolution.y;
    std::vector<float> p(n * 2);
    float minx = 1e9, miny = 1e9, maxx = -1e9, maxy = -1e9, area = 0;
    for (int i = 0; i < n; i++)
    {
        p[i * 2] = (xy[i * 2] + 0.5f) * sx;
        p[i * 2 + 1] = (xy[i * 2 + 1] + 0.5f) * sy;
        minx = std::min(minx, p[i * 2]); maxx = std::max(maxx, p[i * 2]);
        miny = std::min(miny, p[i * 2 + 1]); maxy = std::max(maxy, p[i * 2 + 1]);
    }
    for (int i = 0; i < n; i++)
    {
        int j = (i + 1) % n;
        area += p[i * 2] * p[j * 2 + 1] - p[j * 2] * p[i * 2 + 1];
    }
    float sgn = area >= 0 ? 1.0f : -1.0f;

    int bx0 = std::max(0, (int)floorf(minx - 1)), by0 = std::max(0, (int)floorf(miny - 1));
    int bx1 = std::min(s->w - 1, (int)ceilf(maxx + 1)), by1 = std::min(s->h - 1, (int)ceilf(maxy + 1));
    HudBounds(bx0, by0, bx1, by1);
    MarkLineRows(by0, by1, bx0, bx1);
    float fa = a / 255.0f;

    // COOP: the edges once per polygon, not per pixel (the same numbers: same expressions)
    std::vector<float> edge(n * 3);
    for (int i = 0; i < n; i++)
    {
        int j = (i + 1) % n;
        float ex = p[j * 2] - p[i * 2], ey = p[j * 2 + 1] - p[i * 2 + 1];
        edge[i * 3] = ex;
        edge[i * 3 + 1] = ey;
        edge[i * 3 + 2] = sqrtf(ex * ex + ey * ey);
    }
    const Px8888 pf(s->format);

    for (int y = by0; y <= by1; y++)
    {
        uint32_t *row = (uint32_t *)((uint8_t *)s->pixels + y * s->pitch);
        for (int x = bx0; x <= bx1; x++)
        {
            float px = x + 0.5f, py = y + 0.5f, dmin = 1e9;
            for (int i = 0; i < n; i++) // distance inside each edge (convex polygon)
            {
                float ex = edge[i * 3], ey = edge[i * 3 + 1], len = edge[i * 3 + 2];
                if ( len <= 0.0f )
                    continue;
                float d = sgn * (ex * (py - p[i * 2 + 1]) - ey * (px - p[i * 2])) / len;
                dmin = std::min(dmin, d);
            }
            float cov = dmin + 0.5f;
            if ( cov <= 0.0f )
                continue;
            if ( cov > 1.0f )
                cov = 1.0f;

            float sa = fa * cov;
            uint8_t dr, dg, db, da;
            pf.Get(row[x], dr, dg, db, da);
            float fd = da / 255.0f;
            float oa = sa + fd * (1.0f - sa);
            if ( oa <= 0.0f ) // transparent over transparent: 0/0 below
                continue;
            float k1 = sa / oa, k2 = fd * (1.0f - sa) / oa;
            row[x] = pf.Map((uint8_t)(r * k1 + dr * k2 + 0.5f), (uint8_t)(g * k1 + dg * k2 + 0.5f),
                            (uint8_t)(b * k1 + db * k2 + 0.5f), (uint8_t)(oa * 255.0f + 0.5f));
        }
    }
}

void GFXEngine::HudLinePx(float px1, float py1, float px2, float py2, int pass, uint8_t r, uint8_t g, uint8_t b, uint8_t a, float width, uint8_t outlineA)
{
    SDL_Surface *s = LineSurface;
    if ( !s )
        return;

    float sx = (float)s->w / _resolution.x, sy = (float)s->h / _resolution.y;
    float x1 = (px1 + 0.5f) * sx, y1 = (py1 + 0.5f) * sy;
    float x2 = (px2 + 0.5f) * sx, y2 = (py2 + 0.5f) * sy;

    float k = HudPxScale();
    float hw = width * k * 0.5f;
    if ( pass == 0 )
        HudSeg(x1, y1, x2, y2, hw + 1.1f * k, 1.6f * k, 0, 0, 0, outlineA / 255.0f);
    else
        HudSeg(x1, y1, x2, y2, hw, 1.0f, r, g, b, a / 255.0f);
}

void GFXEngine::DrawScreenSurface()
{
    if ( _shellBkg )
        DrawShellBkg();
    if ( !_underOps.empty() )
        DrawUnderOps();

    PerfParts::Begin(PerfParts::S_MAIN);
    DrawSurfaceQuad(ScreenSurface, screenTex);
    PerfParts::End(PerfParts::S_MAIN);

    if ( BarSurface && barDrawn )
    {
        // the bar is BarScale() times bigger than the interface pixels
        float h = 2.0 * BarSurface->h * BarScale() / _resolution.y;
        DrawSurfaceQuad(BarSurface, barTex, 1.0 - h);
        barDrawn = false;
    }

    PerfParts::Begin(PerfParts::S_HUD);
    HudFlush();
    PerfParts::End(PerfParts::S_HUD);

    PerfParts::Begin(PerfParts::S_LINE);
    if ( LineSurface )
        DrawSurfaceQuad(LineSurface, lineTex);
    PerfParts::End(PerfParts::S_LINE);

    PerfParts::Begin(PerfParts::S_SEG);
    DrawSegLayer();
    PerfParts::End(PerfParts::S_SEG);
}

void GFXEngine::SegDrawBatch(const std::vector<TVertex> &vtx)
{
    // into the bound seg layer (viewport = the layer), premultiplied
    size_t quads = vtx.size() / 4;
    if ( !quads )
        return;
    GfxStates save = _states;
    SetProjectionMatrix( mat4x4f() );
    SetModelViewMatrix( mat4x4f() );
    _states.DepthTest = false;
    _states.Zwrite = false;
    _states.AlphaBlend = true;
    _states.SrcBlend = GL_ONE;
    _states.DstBlend = GL_ONE_MINUS_SRC_ALPHA;
    _states.Tex = _segWhite;
    _states.TexBlend = 2;
    _states.Prog = _stdShaderProg;
    _states.AlphaTest = false;
    _states.Shaded = true;
    _states.LinearFilter = false;
    if ( !_hudVbo )
        Glext::GLGenBuffers(1, &_hudVbo);
    if ( !_hudIbo )
        Glext::GLGenBuffers(1, &_hudIbo);
    _states.DataBuf = _hudVbo;
    _states.IndexBuf = _hudIbo;
    SetRenderStates(0);
    if ( quads > _hudIboQuads )
    {
        _hudIboQuads = std::max(quads, (size_t)1024);
        std::vector<uint32_t> idx(_hudIboQuads * 6);
        for (size_t q = 0; q < _hudIboQuads; q++)
        {
            uint32_t b = q * 4;
            uint32_t *p = &idx[q * 6];
            p[0] = b; p[1] = b + 1; p[2] = b + 2; p[3] = b; p[4] = b + 2; p[5] = b + 3;
        }
        Glext::GLBufferData(GL_ELEMENT_ARRAY_BUFFER, idx.size() * sizeof(uint32_t), idx.data(), GL_STATIC_DRAW);
    }
    Glext::GLBufferData(GL_ARRAY_BUFFER, sizeof(TVertex) * vtx.size(), vtx.data(), GL_STREAM_DRAW);
    if (_lastStates.Prog.PosLoc != -1)
        Glext::GLVertexAttribPointer(_lastStates.Prog.PosLoc, 3, GL_FLOAT, GL_FALSE,  sizeof(TVertex), (void *)offsetof(TVertex, Pos));
    if (_lastStates.Prog.ColorLoc != -1)
        Glext::GLVertexAttribPointer(_lastStates.Prog.ColorLoc, 4, GL_FLOAT, GL_FALSE,  sizeof(TVertex), (void *)offsetof(TVertex, Color));
    if (_lastStates.Prog.UVLoc != -1)
        Glext::GLVertexAttribPointer(_lastStates.Prog.UVLoc, 2, GL_FLOAT, GL_FALSE,  sizeof(TVertex), (void *)offsetof(TVertex, TexCoord));
    CommitUBOParameters();
    glDrawElements(GL_TRIANGLES, quads * 6, GL_UNSIGNED_INT, NULL);
    _states = save;
}

void GFXEngine::DrawSegLayer()
{
    if ( _segOps.empty() || !LineSurface )
    {
        _segOps.clear();
        return;
    }
    const int W = LineSurface->w, H = LineSurface->h;
    static const bool segLog = SDL_getenv("UA_SEGLOG") != NULL;
    static int segFrame = 0;
    if ( segLog && ++segFrame % 300 == 0 )
    {
        int nc = 0;
        for (const SegOp &o : _segOps) nc += o.clear;
        ypa_log_out("COOP SEG frame %d: %d ops (%d clears), fbo %u status %x\n", segFrame, (int)_segOps.size(), nc, _segFbo,
                    _segFbo ? (unsigned)Glext::GLCheckFramebufferStatus(GL_FRAMEBUFFER) : 0u);
    }

    if ( !_segWhite )
    {
        glGenTextures(1, &_segWhite);
        BindTexNow(_segWhite);
        const uint32_t white = 0xFFFFFFFF;
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, &white);
    }
    if ( !_segFbo || _segW != W || _segH != H )
    {
        if ( !_segTex )
            glGenTextures(1, &_segTex);
        BindTexNow(_segTex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, W, H, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
        GLint prevFb = 0;
        glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prevFb);
        if ( !_segFbo )
            Glext::GLGenFramebuffers(1, &_segFbo);
        Glext::GLBindFramebuffer(GL_FRAMEBUFFER, _segFbo);
        Glext::GLFrameBufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, _segTex, 0);
        Glext::GLBindFramebuffer(GL_FRAMEBUFFER, prevFb);
        _segW = W;
        _segH = H;
    }

    GLint prevFb = 0, prevVp[4];
    GLfloat prevClear[4];
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prevFb);
    glGetIntegerv(GL_VIEWPORT, prevVp);
    glGetFloatv(GL_COLOR_CLEAR_VALUE, prevClear);
    const bool prevScissor = glIsEnabled(GL_SCISSOR_TEST);
    Glext::GLBindFramebuffer(GL_FRAMEBUFFER, _segFbo);
    glViewport(0, 0, W, H);
    glDisable(GL_SCISSOR_TEST);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);

    std::vector<TVertex> batch;
    batch.reserve(_segOps.size() * 36);
    bool curClip = false;
    float cc[4] = {0, 0, 0, 0};
    auto scissor = [&](float x0, float y0, float x1, float y1)
    {
        int ix0 = std::max(0, (int)ceilf(x0)), iy0 = std::max(0, (int)ceilf(y0));
        int ix1 = std::min(W, (int)floorf(x1)), iy1 = std::min(H, (int)floorf(y1));
        glScissor(ix0, H - std::max(iy0, iy1), std::max(0, ix1 - ix0), std::max(0, iy1 - iy0));
    };
    auto flush = [&]()
    {
        if ( batch.empty() )
            return;
        if ( curClip )
        {
            glEnable(GL_SCISSOR_TEST);
            scissor(cc[0], cc[1], cc[2], cc[3]);
        }
        SegDrawBatch(batch);
        if ( curClip )
            glDisable(GL_SCISSOR_TEST);
        batch.clear();
    };
    auto vert = [&](float x, float y, const SegOp &o, float cov)
    {
        float A = o.a * cov;
        batch.push_back( GFX::TVertex( vec3f(x / W * 2 - 1, 1 - y / H * 2, 0.0), tUtV(0.5, 0.5),
                                       TGLColor(o.r * A, o.g * A, o.b * A, A) ) );
    };

    for (const SegOp &o : _segOps)
    {
        if ( o.clear )
        {
            flush();
            glEnable(GL_SCISSOR_TEST);
            scissor(o.x1, o.y1, o.x2, o.y2);
            glClear(GL_COLOR_BUFFER_BIT);
            glDisable(GL_SCISSOR_TEST);
            continue;
        }
        if ( o.clip != curClip || (o.clip && (o.c0 != cc[0] || o.c1 != cc[1] || o.c2 != cc[2] || o.c3 != cc[3])) )
        {
            flush();
            curClip = o.clip;
            cc[0] = o.c0; cc[1] = o.c1; cc[2] = o.c2; cc[3] = o.c3;
        }
        // as the CPU version: coverage = (lim - d) / feather, 1 inside, 0 at lim (d = distance to the line)
        float lim = o.halfW + o.feather * 0.5f;
        float in = lim - o.feather;
        float core = 1.0f;
        if ( in < 0.0f )
        {
            core = lim / o.feather; // even the middle is not fully covered
            in = 0.0f;
        }
        float dx = o.x2 - o.x1, dy = o.y2 - o.y1, len = sqrtf(dx * dx + dy * dy);
        float ux = 1.0f, uy = 0.0f;
        if ( len > 1e-4f ) { ux = dx / len; uy = dy / len; }
        float nx = -uy, ny = ux;
        // 4x4 grid: along (-lim, -in, len+in, len+lim) x across (-lim, -in, in, lim)
        const float al[4] = {-lim, -in, len + in, len + lim};
        const float ac[4] = {-lim, -in, in, lim};
        const float ca[4] = {0.0f, core, core, 0.0f};
        float gx[4][4], gy[4][4], gc[4][4];
        for (int i = 0; i < 4; i++)
            for (int j = 0; j < 4; j++)
            {
                gx[i][j] = o.x1 + ux * al[i] + nx * ac[j];
                gy[i][j] = o.y1 + uy * al[i] + ny * ac[j];
                gc[i][j] = std::min(ca[i], ca[j]);
            }
        for (int i = 0; i < 3; i++)
            for (int j = 0; j < 3; j++)
            {
                // counter-clockwise on screen (back faces are culled)
                vert(gx[i][j], gy[i][j], o, gc[i][j]);
                vert(gx[i][j + 1], gy[i][j + 1], o, gc[i][j + 1]);
                vert(gx[i + 1][j + 1], gy[i + 1][j + 1], o, gc[i + 1][j + 1]);
                vert(gx[i + 1][j], gy[i + 1][j], o, gc[i + 1][j]);
            }
    }
    flush();
    _segOps.clear();

    Glext::GLBindFramebuffer(GL_FRAMEBUFFER, prevFb);
    glViewport(prevVp[0], prevVp[1], prevVp[2], prevVp[3]);
    glClearColor(prevClear[0], prevClear[1], prevClear[2], prevClear[3]);
    if ( prevScissor )
        glEnable(GL_SCISSOR_TEST);

    // the layer over the picture (premultiplied); the FBO has its first row at the bottom
    GfxStates save = _states;
    SetOutputViewport();
    SetProjectionMatrix( mat4x4f() );
    SetModelViewMatrix( mat4x4f() );
    _states.DepthTest = false;
    _states.Zwrite = false;
    _states.AlphaBlend = true;
    _states.SrcBlend = GL_ONE;
    _states.DstBlend = GL_ONE_MINUS_SRC_ALPHA;
    _states.Tex = _segTex;
    _states.TexBlend = 2;
    _states.Prog = _stdShaderProg;
    _states.AlphaTest = false;
    _states.Shaded = true;
    _states.LinearFilter = false;
    SetRenderStates(0);
    std::array<TVertex, 4> vtx = {
        GFX::TVertex( vec3f(-1.0,  1.0, 0.0), tUtV(0.0, 1.0) ),
        GFX::TVertex( vec3f(-1.0, -1.0, 0.0), tUtV(0.0, 0.0) ),
        GFX::TVertex( vec3f( 1.0, -1.0, 0.0), tUtV(1.0, 0.0) ),
        GFX::TVertex( vec3f( 1.0,  1.0, 0.0), tUtV(1.0, 1.0) )
    };
    DrawVtxQuad(vtx);
    _states = save;
}

// COOP (Remastered): shell background on the GPU, under the 2D surface. Converted once to RGBA
// (the shell pictures live until the shell closes: ShellBkgForget).
static std::map<SDL_Surface *, SDL_Surface *> s_shellBkgConv;
// masked parts of HD pictures (ShellUnderMasked), by picture and mask index
static std::map<std::pair<SDL_Surface *, int>, SDL_Surface *> s_shellCuts;

void GFXEngine::ShellBkgForget()
{
    for (auto &it : s_shellBkgConv)
    {
        HudForget(it.second);
        SDL_FreeSurface(it.second);
    }
    s_shellBkgConv.clear();
    for (auto &it : s_shellCuts)
    {
        HudForget(it.second);
        SDL_FreeSurface(it.second);
    }
    s_shellCuts.clear();
    _shellBkg = NULL;
    _shellBand = NULL;
    _underOps.clear();
}

void GFXEngine::ShellBkgForget(SDL_Surface *src)
{
    auto it = s_shellBkgConv.find(src);
    if ( it != s_shellBkgConv.end() )
    {
        HudForget(it->second);
        SDL_FreeSurface(it->second);
        s_shellBkgConv.erase(it);
    }
    for (auto c = s_shellCuts.begin(); c != s_shellCuts.end(); )
    {
        if ( c->first.first == src )
        {
            HudForget(c->second);
            SDL_FreeSurface(c->second);
            c = s_shellCuts.erase(c);
        }
        else
            c++;
    }
    if ( _shellBkg == src )
        _shellBkg = NULL;
    if ( _shellBand == src )
        _shellBand = NULL;
    for (size_t i = 0; i < _underOps.size(); )
    {
        if ( _underOps[i].img == src )
            _underOps.erase(_underOps.begin() + i);
        else
            i++;
    }
}

SDL_Surface *GFXEngine::ShellConv(SDL_Surface *src)
{
    auto it = s_shellBkgConv.find(src);
    if ( it != s_shellBkgConv.end() )
        return it->second;
    SDL_Surface *img = SDL_ConvertSurfaceFormat(src, SDL_PIXELFORMAT_ABGR8888, 0);
    if ( !img )
        return NULL;
    SDL_LockSurface(img);
    for (int y = 0; y < img->h; y++)
    {
        uint32_t *row = (uint32_t *)((uint8_t *)img->pixels + y * img->pitch);
        for (int x = 0; x < img->w; x++)
            row[x] |= 0xFF000000; // opaque
    }
    SDL_UnlockSurface(img);
    s_shellBkgConv[src] = img;
    return img;
}

bool GFXEngine::ShellUnder(SDL_Surface *img, const Common::Rect &src, const Common::Rect &dst)
{
    if ( !img || img->w <= 0 || img->h <= 0 || src.Width() <= 0 || src.Height() <= 0 || dst.Width() <= 0 || dst.Height() <= 0 )
        return false;
    _underOps.push_back( {img, src, dst} );
    return true;
}

bool GFXEngine::ShellUnderMasked(SDL_Surface *hd, SDL_Surface *mask, uint8_t index, const Common::Rect &sRect, const Common::Rect &dst, SDL_Surface *under)
{
    if ( under && (under->w != hd->w || under->h != hd->h || under->format->format != SDL_PIXELFORMAT_ABGR8888) )
        under = NULL;
    if ( !hd || !mask || mask->format->BitsPerPixel != 8 || hd->format->BytesPerPixel != 4 || mask->w <= 0 || mask->h <= 0 )
        return false;
    if ( sRect.IsEmpty() || !sRect.IsValid() || !Common::Rect(mask->w, mask->h).IsIn(sRect) || dst.Width() <= 0 || dst.Height() <= 0 )
        return false;

    // the cut covers the whole bounding box of the index in the mask (sRect is that box for a region)
    auto key = std::make_pair(hd, (int)index);
    SDL_Surface *cut;
    Common::Rect hr( sRect.left * hd->w / mask->w, sRect.top * hd->h / mask->h,
                     sRect.right * hd->w / mask->w, sRect.bottom * hd->h / mask->h );
    auto it = s_shellCuts.find(key);
    if ( it != s_shellCuts.end() )
        cut = it->second;
    else
    {
        if ( hr.Width() <= 0 || hr.Height() <= 0 )
            return false;
        cut = SDL_CreateRGBSurfaceWithFormat(0, hr.Width(), hr.Height(), 32, SDL_PIXELFORMAT_ABGR8888);
        if ( !cut )
            return false;
        SDL_Surface *h = hd;
        bool conv = hd->format->format != SDL_PIXELFORMAT_ABGR8888;
        if ( conv )
            h = SDL_ConvertSurfaceFormat(hd, SDL_PIXELFORMAT_ABGR8888, 0);
        if ( !h )
        {
            SDL_FreeSurface(cut);
            return false;
        }
        SDL_LockSurface(h);
        SDL_LockSurface(mask);
        SDL_LockSurface(cut);
        if ( under )
            SDL_LockSurface(under);
        for (int y = 0; y < cut->h; y++)
        {
            int hy = hr.top + y;
            int my = std::min(mask->h - 1, hy * mask->h / hd->h);
            const uint8_t *m = (const uint8_t *)mask->pixels + my * mask->pitch;
            const uint32_t *s = (const uint32_t *)((const uint8_t *)h->pixels + hy * h->pitch) + hr.left;
            uint32_t *d = (uint32_t *)((uint8_t *)cut->pixels + y * cut->pitch);
            const uint32_t *u = under ? (const uint32_t *)((const uint8_t *)under->pixels + hy * under->pitch) + hr.left : s;
            for (int x = 0; x < cut->w; x++)
            {
                int mx = std::min(mask->w - 1, (hr.left + x) * mask->w / hd->w);
                // outside: transparent but with the colour of the picture (filtering would darken the edge)
                d[x] = m[mx] == index ? (s[x] | 0xFF000000) : (u[x] & 0x00FFFFFF);
            }
        }
        if ( under )
            SDL_UnlockSurface(under);
        SDL_UnlockSurface(cut);
        SDL_UnlockSurface(mask);
        SDL_UnlockSurface(h);
        if ( conv )
            SDL_FreeSurface(h);
        s_shellCuts[key] = cut;
    }
    UnderOp op;
    op.img = cut;
    op.src = Common::Rect(cut->w, cut->h);
    op.dst = dst;
    op.cut = true;
    _underOps.push_back(op);
    return true;
}

SDL_Surface *GFXEngine::LoadHdPicture(const std::string &name)
{
    if ( !uaFileExist(name) )
        return NULL;
    FSMgr::FileHandle *fil = uaOpenFileAlloc(name, "rb");
    if ( !fil )
        return NULL;
    std::vector<uint8_t> buf;
    uint8_t tmp[65536];
    size_t n;
    while ( (n = fil->read(tmp, sizeof(tmp))) > 0 )
        buf.insert(buf.end(), tmp, tmp + n);
    delete fil;
    SDL_Surface *img = buf.empty() ? NULL : IMG_Load_RW(SDL_RWFromConstMem(buf.data(), buf.size()), 1);
    if ( !img )
        return NULL;
    SDL_Surface *res = SDL_ConvertSurfaceFormat(img, SDL_PIXELFORMAT_ABGR8888, 0);
    SDL_FreeSurface(img);
    return res;
}

void GFXEngine::DrawUnderOps()
{
    GfxStates save = _states;
    SetProjectionMatrix( mat4x4f() );
    SetModelViewMatrix( mat4x4f() );
    _states.DepthTest = false;
    _states.Zwrite = false;
    _states.AlphaBlend = false;
    _states.TexBlend = 2;
    _states.Prog = _stdShaderProg;
    _states.AlphaTest = false;
    _states.Shaded = true;
    _states.LinearFilter = true;
    _states.SrcBlend = GL_SRC_ALPHA;
    _states.DstBlend = GL_ONE_MINUS_SRC_ALPHA;
    SetOutputViewport();

    for (const UnderOp &op : _underOps)
    {
        SDL_Surface *img = op.cut ? op.img : ShellConv(op.img);
        if ( !img )
            continue;
        _states.Tex = HudTexture(img);
        _states.AlphaBlend = op.cut;
        SetRenderStates(0);

        float u0 = (float)op.src.left / img->w, u1 = (float)op.src.right / img->w;
        float v0 = (float)op.src.top / img->h, v1 = (float)op.src.bottom / img->h;
        float x0 = op.dst.left * 2.0f / _resolution.x - 1.0f, x1 = op.dst.right * 2.0f / _resolution.x - 1.0f;
        float yT = 1.0f - op.dst.top * 2.0f / _resolution.y, yB = 1.0f - op.dst.bottom * 2.0f / _resolution.y;
        TGLColor cl(1.0f, 1.0f, 1.0f, 1.0f);
        std::array<TVertex, 4> vtx = {
            GFX::TVertex( vec3f(x0, yT, 0.0), tUtV(u0, v0), cl ),
            GFX::TVertex( vec3f(x0, yB, 0.0), tUtV(u0, v1), cl ),
            GFX::TVertex( vec3f(x1, yB, 0.0), tUtV(u1, v1), cl ),
            GFX::TVertex( vec3f(x1, yT, 0.0), tUtV(u1, v0), cl )
        };
        DrawVtxQuad(vtx);
    }
    _underOps.clear();

    _states = save;
    SetRenderStates(0);
}

void GFXEngine::DrawShellBkg()
{
    SDL_Surface *src = _shellBkg;
    SDL_Surface *band = _shellBand;
    const bool black = _shellBlack;
    _shellBkg = NULL;
    _shellBand = NULL;
    _shellBlack = false;
    if ( !src || src->w <= 0 || src->h <= 0 )
        return;

    SDL_Surface *img = ShellConv(src);
    if ( !img )
        return;
    GLuint tex = HudTexture(img);

    GfxStates save = _states;
    SetProjectionMatrix( mat4x4f() );
    SetModelViewMatrix( mat4x4f() );
    _states.DepthTest = false;
    _states.Zwrite = false;
    _states.AlphaBlend = false;
    _states.Tex = tex;
    _states.TexBlend = 2;
    _states.Prog = _stdShaderProg;
    _states.AlphaTest = false;
    _states.Shaded = true;
    _states.LinearFilter = true;
    SetRenderStates(0);

    auto quad = [&](float x0, float y0, float x1, float y1, float c)
    {
        TGLColor cl(c, c, c, 1.0f);
        std::array<TVertex, 4> vtx = {
            GFX::TVertex( vec3f(x0, y1, 0.0), tUtV(0.0, 0.0), cl ),
            GFX::TVertex( vec3f(x0, y0, 0.0), tUtV(0.0, 1.0), cl ),
            GFX::TVertex( vec3f(x1, y0, 0.0), tUtV(1.0, 1.0), cl ),
            GFX::TVertex( vec3f(x1, y1, 0.0), tUtV(1.0, 0.0), cl )
        };
        DrawVtxQuad(vtx);
    };

    int ox, oy, ow, oh;
    GetOutputRect(ox, oy, ow, oh);
    Common::Point real = System::GetResolution();
    if ( (ow < real.x || oh < real.y) && !black )
    {
        // bands: the same picture covering the whole window, dimmed
        glViewport(0, 0, real.x, real.y);
        SDL_Surface *bimg = band ? ShellConv(band) : NULL;
        if ( bimg )
        {
            // its own band picture, next to the main one at the same scale, repeated around it
            _states.Tex = HudTexture(bimg);
            SetRenderStates(0);
            float mx0 = 2.0f * ox / real.x - 1.0f, mw = 2.0f * ow / real.x;
            float my0 = 2.0f * oy / real.y - 1.0f, mh = 2.0f * oh / real.y;
            for (int j = -2; j <= 2; j++)
                for (int i = -2; i <= 2; i++)
                {
                    float x0 = mx0 + i * mw, y0 = my0 + j * mh;
                    if ( (i || j) && x0 < 1.0f && x0 + mw > -1.0f && y0 < 1.0f && y0 + mh > -1.0f )
                        quad(x0, y0, x0 + mw, y0 + mh, 1.0f);
                }
            _states.Tex = tex;
            SetRenderStates(0);
        }
        else
        {
        // zoomed so the top 35 % of the picture stays above the window (the logos of the main menu
        // live there: cut at the band edge they stand out), bottom aligned
        float sc = std::max({(float)real.x / img->w, (float)real.y / img->h, real.y / (0.65f * img->h)});
        float hw = img->w * sc / real.x, hh = img->h * sc / real.y;
        quad(-hw, -1.0f, hw, -1.0f + 2.0f * hh, 0.3f);
        }
    }

    SetOutputViewport();
    if ( black && ow > 0 && oh > 0 )
    {
        // black sides: the picture keeps its shape (the loading screen, 4:3, at a wide game resolution
        // came out stretched; the briefing's are 4:3 in a 4:3 shell, the same as before)
        float ar = ((float)img->w / img->h) / ((float)ow / oh);
        float hw = std::min(1.0f, ar), hh = std::min(1.0f, 1.0f / ar);
        quad(-hw, -hh, hw, hh, 1.0f);
    }
    else
        quad(-1.0f, -1.0f, 1.0f, 1.0f, 1.0f);

    _states = save;
    SetRenderStates(0);
}

float GFXEngine::BarScale() const
{
    int pct = BarScalePct();
    float sc = (pct > 0) ? pct / 100.0f : _resolution.y / 900.0f;
    return (sc > 1.01f) ? sc : 1.0f;
}

void GFXEngine::LoadScalePcts() const
{
    _uiScalePct = System::IniConf::GfxUiScale.Get<int32_t>();
    _barScalePct = System::IniConf::GfxBarScale.Get<int32_t>();
    _remaster = 1;
    _reforged = 1; // a new player who has the pack: Reforged
    _vsyncSet = System::IniConf::GfxVsync.Get<int>() != 0 ? 1 : 0;
    _maxFpsSet = 0; // Auto
    _showFps = 0;
    _viewStep = VIEW_STEP_DEFAULT;

    FSMgr::FileHandle *fil = uaOpenMachineFile("coop_display.txt", "r");
    if ( !fil )
        return;

    std::string line;
    while ( fil->ReadLine(&line) )
    {
        if ( (line.compare(0, 8, "ui_scale") == 0 || line.compare(0, 8, "interfaz") == 0) && line.find('=') != std::string::npos )
            _uiScalePct = std::atoi( line.c_str() + line.find('=') + 1 );
        else if ( (line.compare(0, 9, "bar_scale") == 0 || line.compare(0, 5, "barra") == 0) && line.find('=') != std::string::npos )
            _barScalePct = std::atoi( line.c_str() + line.find('=') + 1 );
        else if ( (line.compare(0, 5, "style") == 0 || line.compare(0, 6, "estilo") == 0) && line.find('=') != std::string::npos )
        {
            _remaster = line.find("clas", line.find('=')) == std::string::npos ? 1 : 0;
            _reforged = line.find("reforg", line.find('=')) != std::string::npos ? 1 : 0;
        }
        else if ( line.compare(0, 5, "vsync") == 0 && line.find('=') != std::string::npos )
            _vsyncSet = std::atoi( line.c_str() + line.find('=') + 1 ) ? 1 : 0;
        else if ( line.compare(0, 6, "maxfps") == 0 && line.find('=') != std::string::npos )
            _maxFpsSet = std::max(0, std::atoi( line.c_str() + line.find('=') + 1 ));
        else if ( (line.compare(0, 4, "view") == 0 || line.compare(0, 5, "vista") == 0) && line.find('=') != std::string::npos )
            _viewStep = std::min(VIEW_STEPS - 1, std::max(0, (std::atoi( line.c_str() + line.find('=') + 1 ) - 10) / 5));
        else if ( line.compare(0, 11, "fps_counter") == 0 || line.compare(0, 11, "contadorfps") == 0 ) // Spanish keys: before 27-11
            _showFps = line.find('=') != std::string::npos && std::atoi( line.c_str() + line.find('=') + 1 ) ? 1 : 0;
    }
    delete fil;
}

int GFXEngine::UiScalePct() const
{
    if ( _uiScalePct < 0 )
        LoadScalePcts();
    return _uiScalePct;
}

int GFXEngine::BarScalePct() const
{
    if ( _barScalePct < 0 )
        LoadScalePcts();
    return _barScalePct;
}

void GFXEngine::SetScalePcts(int ui, int bar)
{
    if ( ui != UiScalePct() )
        _scaleDirty = true;

    _uiScalePct = ui;
    _barScalePct = bar;
    SaveScalePcts();
}

void GFXEngine::SaveScalePcts() const
{
    FSMgr::FileHandle *fil = uaOpenMachineFile("coop_display.txt", "w");
    if ( fil )
    {
        fil->printf("ui_scale = %d\n", _uiScalePct);
        fil->printf("bar_scale = %d\n", _barScalePct);
        fil->printf("style = %s\n", !_remaster ? "classic" : (_reforged > 0 ? "reforged" : "remaster"));
        fil->printf("vsync = %d\n", _vsyncSet < 0 ? 1 : _vsyncSet);
        fil->printf("maxfps = %d\n", _maxFpsSet < 0 ? 0 : _maxFpsSet);
        fil->printf("fps_counter = %d\n", _showFps > 0 ? 1 : 0);
        fil->printf("view = %d\n", 10 + 5 * (_viewStep < 0 ? VIEW_STEP_DEFAULT : _viewStep));
        delete fil;
    }
}

bool GFXEngine::ShowFps() const
{
    if ( _showFps < 0 )
        LoadScalePcts();
    return _showFps > 0;
}

void GFXEngine::SetShowFps(bool on)
{
    ShowFps(); // load the other values before saving
    _showFps = on ? 1 : 0;
    SaveScalePcts();
}

int GFXEngine::ViewStep() const
{
    if ( _viewStep < 0 )
        LoadScalePcts();
    return _viewStep;
}

void GFXEngine::SetViewStep(int step)
{
    ViewStep(); // load the other values before saving
    _viewStep = std::min(VIEW_STEPS - 1, std::max(0, step));
    SaveScalePcts();
    ypa_log_out("COOP VIEW: x%.1f\n", 1.0 + 0.5 * _viewStep);
}

bool GFXEngine::Remaster() const
{
    if ( _remaster < 0 )
        LoadScalePcts();

    const int f = RemasterForced();
    if ( f >= 0 )
        return f == 1;
    return _remaster;
}

// COOP tests: UA_HD=0 -> Classic, UA_HD=1 -> Remastered, whatever the setting; -1 = not forced
int GFXEngine::RemasterForced()
{
    static int forced = -2;
    if ( forced == -2 )
    {
        const char *e = SDL_getenv("UA_HD");
        forced = (e && e[0] == '0') ? 0 : ((e && e[0] == '1') ? 1 : -1);
    }
    return forced;
}

void GFXEngine::SetRemaster(bool on)
{
    if ( _remaster < 0 )
        LoadScalePcts();
    if ( RemasterForced() >= 0 ) // a test forces the style: it must not end up saved as the player's choice
        return;
    if ( _remaster != (on ? 1 : 0) )
        _scaleDirty = true; // COOP: the shell is opened again (pictures, fonts, lit bars)
    _remaster = on ? 1 : 0;
    SaveScalePcts();
}

bool GFXEngine::Reforged() const
{
    if ( !Remaster() || !ReforgedPack() )
        return false;
    static int forced = -2;
    if ( forced == -2 )
    {
        const char *e = SDL_getenv("UA_REFORGED");
        forced = (e && e[0] == '0') ? 0 : ((e && e[0] == '1') ? 1 : -1);
    }
    if ( forced >= 0 )
        return forced == 1;
    return _reforged > 0;
}

void GFXEngine::SetStyle(int st)
{
    if ( _remaster < 0 )
        LoadScalePcts();
    if ( RemasterForced() < 0 && st >= 1 )
        _reforged = (st == 2) ? 1 : 0; // kept while Classic: back to the same Remastered later
    SetRemaster(st >= 1);
    SaveScalePcts();
    ypa_log_out("COOP STYLE: %s\n", StyleName(Style()));
}

void GFXEngine::ProcessDrawSeqBar(const CmdStream &drawSeq, int w, int h)
{
    if ( !BarSurface || BarSurface->w != w || BarSurface->h != h )
    {
        if ( BarSurface )
            SDL_FreeSurface(BarSurface);

        BarSurface = SDL_CreateRGBSurface(0, w, h, _pixfmt->BitsPerPixel, _pixfmt->Rmask, _pixfmt->Gmask, _pixfmt->Bmask, _pixfmt->Amask);

        if ( !barTex )
            glGenTextures(1, &barTex);
            BindTexNow(barTex); // COOP: see ForgetBoundTex

        GfxStates save = _states;
        _states.Tex = barTex;
        SetRenderStates(0);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, _glPixfmt, _glPixtype, NULL);
        _states = save;
        SetRenderStates(0);
    }

    SDL_FillRect(BarSurface, NULL, SDL_MapRGBA(BarSurface->format, 0, 0, 0, 0) );

    // draw as if the screen were the bar surface
    SDL_Surface *scr = ScreenSurface;
    Common::Point res = _resolution;
    Common::Rect clip = _clip;
    Common::Rect iclip = _inverseClip;

    ScreenSurface = BarSurface;
    SetResVariables( Common::Point(w, h) );
    _inverseClip = Common::Rect();

    ProcessDrawSeq(drawSeq);

    ScreenSurface = scr;
    SetResVariables(res);
    _clip = clip;
    _inverseClip = iclip;

    barDrawn = true;
}

void GFXEngine::DrawSurfaceQuad(SDL_Surface *surf, GLuint tex, float bottom)
{
    SDL_Surface *ScreenSurface = surf; // the original code below uploads it
    GfxStates save = _states;

    SetOutputViewport();

    SetProjectionMatrix( mat4x4f() );
    SetModelViewMatrix( mat4x4f() );

    _states.DepthTest = false;
    _states.Zwrite = false;
    _states.AlphaBlend = true;
    _states.SrcBlend = GL_SRC_ALPHA;
    _states.DstBlend = GL_ONE_MINUS_SRC_ALPHA;
    // COOP: the 2D and line layers go through a ring of textures (UploadRing), only what changed
    GLuint use = 0;
    if ( !s_fullUpload && !_shellModeCur )
    {
        if ( surf == LineSurface && !_lineDirty.empty() )
            use = UploadRing(LineSurface, _lineDirty, _lineX, false);
        else if ( surf == _screenMain && !_scrDirty.empty() )
            use = UploadRing(surf, _scrDirty, _scrX, true);
    }

    _states.Tex = use ? use : tex;
    _states.TexBlend = 2;
    _states.Prog = _stdShaderProg;
    _states.AlphaTest = false;
    _states.Shaded = true;
    _states.LinearFilter = !(use && surf == LineSurface); // as UploadRing made it

    SetRenderStates(0);
    
    BindTexNow(use ? use : tex); // COOP: the upload must go to this texture whatever the cache thinks

    static const bool bandLog = SDL_getenv("UA_BANDLOG") != NULL;
    static int quadLog = 0;
    if ( bandLog && surf == LineSurface && ++quadLog % 600 == 0 )
        ypa_log_out("COOP BANDS quad lines: ring %d, dirty %d, x %d, shell %d, full %d\n", (int)use, (int)_lineDirty.size(),
                    (int)_lineX.x0.size(), (int)_shellModeCur, (int)s_fullUpload);

    // Will be binded with SetRenderStates
    if ( use )
        ;
    else if ( surf == LineSurface && !_lineDirty.empty() )
        UploadLineSurface();
    else if ( surf == _screenMain && !_scrDirty.empty() )
        UploadBands(surf, _scrDirty, _scrDirtyPrev, _scrX);
    else
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, ScreenSurface->w, ScreenSurface->h, _glPixfmt, _glPixtype, ScreenSurface->pixels);

    std::array<TVertex, 4> vtx = {
        GFX::TVertex( vec3f(-1.0,  1.0, 0.0), tUtV(0.0, 0.0) ),
        GFX::TVertex( vec3f(-1.0, bottom, 0.0), tUtV(0.0, 1.0) ),
        GFX::TVertex( vec3f( 1.0, bottom, 0.0), tUtV(1.0, 1.0) ),
        GFX::TVertex( vec3f( 1.0,  1.0, 0.0), tUtV(1.0, 0.0) )
    };
    
    DrawVtxQuad(vtx);
    
    _states = save;
}

uint32_t GFXEngine::CompileShader(int32_t type, const std::string &string)
{
    GLuint sh = Glext::GLCreateShader(type);
    if (!sh)
        return 0;
    
    const GLchar *source = (const GLchar *)string.c_str();
    
    Glext::GLShaderSource(sh, 1, &source, 0);
    Glext::GLCompileShader(sh);
    
    GLint tmpvar;
    Glext::GLGetShaderiv(sh, GL_COMPILE_STATUS, &tmpvar);
    
    if (tmpvar == GL_FALSE)
    {
        Glext::GLGetShaderiv(sh, GL_INFO_LOG_LENGTH, &tmpvar);
        if (tmpvar > 0)
        {
            char *logbuff = new char[tmpvar + 2];
            Glext::GLGetShaderInfoLog(sh, tmpvar, NULL, logbuff);
            printf("Shader error: %s\n", logbuff);
            log_d3dlog("Shader error: %s\n", logbuff);
            delete[] logbuff;
        }
        Glext::GLDeleteShader(sh);
        return 0;
    }
    
    return sh;
}


uint32_t GFXEngine::LoadShader(int32_t type, const std::string &fl)
{
    FSMgr::FileHandle *f = FSMgr::iDir::openFileAlloc(fl, "rb");
    if (!f)
        return 0;

    f->seek(0, SEEK_END);
    size_t sz = f->tell();
    f->seek(0, SEEK_SET);

    char *tmp = new char[sz];
    f->read(tmp, sz);

    std::string b;
    b.assign(tmp, sz);

    delete[] tmp;

    delete f;
    
    return CompileShader(type, b);
}

void GFXEngine::DrawFBO()
{
    GfxStates save = _states;
    
    Common::Point scrSz = System::GetResolution();
    glViewport(0, 0, scrSz.x, scrSz.y);
        
    SetProjectionMatrix( mat4x4f() );
    SetModelViewMatrix( mat4x4f() );
    
    _states.DepthTest = false;
    _states.Zwrite = false;
    _states.AlphaBlend = true;
    
    if (_fboBlend == 0)
    {
        _states.SrcBlend = GL_ONE;
        _states.DstBlend = GL_ONE_MINUS_SRC_ALPHA;
    }
    else if (_fboBlend == 1)
    {
        _states.SrcBlend = GL_SRC_ALPHA;
        _states.DstBlend = GL_ONE_MINUS_SRC_ALPHA;
    }
    
    _states.Tex = _fboTex;
    _states.TexBlend = 2;
    _states.Prog = _colorEffectsShaderProg;
    
    _states.AlphaTest = false;
    _states.Shaded = true;
    _states.LinearFilter = true;

    // Apply texture and program
    SetRenderStates(0);
    
    if (_colorEffectsShaderProg.NormLoc >= 0)
        Glext::GLUniform3f(_colorEffectsShaderProg.NormLoc, _normClr.x, _normClr.y, _normClr.z);
    
    if (_colorEffectsShaderProg.InvLoc >= 0)
        Glext::GLUniform3f(_colorEffectsShaderProg.InvLoc, _invClr.x, _invClr.y, _invClr.z);
    
    if (_colorEffectsShaderProg.RandLoc >= 0)
        Glext::GLUniform1i(_colorEffectsShaderProg.RandLoc, rand());
    
    if (_colorEffectsShaderProg.ScrSizeLoc >= 0)
        Glext::GLUniform2i(_colorEffectsShaderProg.ScrSizeLoc, scrSz.x, scrSz.y);
    
    if (_colorEffectsShaderProg.MillisecsLoc >= 0)
        Glext::GLUniform1i(_colorEffectsShaderProg.MillisecsLoc, SDL_GetTicks());
    
    static std::array<TVertex, 4> vtx = {
        GFX::TVertex( vec3f(-1.0,  1.0, 0.0), tUtV(0.0, 1.0) ),
        GFX::TVertex( vec3f(-1.0, -1.0, 0.0), tUtV(0.0, 0.0) ),
        GFX::TVertex( vec3f( 1.0, -1.0, 0.0), tUtV(1.0, 0.0) ),
        GFX::TVertex( vec3f( 1.0,  1.0, 0.0), tUtV(1.0, 1.0) )
    };
    
    DrawVtxQuad(vtx);
    
    _states = save;
    SetOutputViewport(); // COOP: back to the image area for what is drawn next
}
 
void GFXEngine::SetFBOBlending(int mode)
{
    _fboBlend = mode;
}

void GFXEngine::UpdateFBOSizes()
{
    if (_colorEffects)
    {
        Common::Point scrSz = System::GetResolution();

        // COOP: keep the current texture; leaving _fboTex as the current one
        // (a resize during the intro video) made the menu draw into the FBO
        // with its own texture bound: black screen until the next resize.
        GfxStates save = _states;
        _states.Tex = _fboTex;
        SetRenderStates(0);
        
        glTexImage2D(GL_TEXTURE_2D, 0, FBOTEXTYPE, scrSz.x, scrSz.y, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);

        Glext::GLBindRenderbuffer(GL_RENDERBUFFER, _fbod);
        Glext::GLRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, scrSz.x, scrSz.y);
        Glext::GLBindRenderbuffer(GL_RENDERBUFFER, 0);

        _states = save;
        SetRenderStates(0);
    }
}

SDL_Color GFXEngine::Color(uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    SDL_Color tmp;
    tmp.a = a;
    tmp.r = r;
    tmp.g = g;
    tmp.b = b;
    return tmp;
}

bool GFXEngine::ColorCmp(const SDL_Color &a, const SDL_Color &b)
{
    if (a.a != b.a || a.r != b.r || a.g != b.g || a.b != b.b)
        return false;
    return true;
}

float GFXEngine::GetColorEffectPower(int id)
{
    int32_t pwr = 0;
    switch(id)
    {
        default:
        case 0:
            return 1.0;
        
        case 1:
            pwr = System::IniConf::GfxColorEffPower1.Get<int32_t>();
            break;
        
        case 2:
            pwr = System::IniConf::GfxColorEffPower2.Get<int32_t>();
            break;
        
        case 3:
            pwr = System::IniConf::GfxColorEffPower3.Get<int32_t>();
            break;
        
        case 4:
            pwr = System::IniConf::GfxColorEffPower4.Get<int32_t>();
            break;
            
        case 5:
            pwr = System::IniConf::GfxColorEffPower5.Get<int32_t>();
            break;
            
        case 6:
            pwr = System::IniConf::GfxColorEffPower6.Get<int32_t>();
            break;
            
        case 7:
            pwr = System::IniConf::GfxColorEffPower7.Get<int32_t>();
            break;
    }
    
    if (pwr < 0)
        pwr = 0;
    
    if (pwr > 100)
        pwr = 100;
    
    return (float)pwr / 100.0;
}

void GFXEngine::GetOutputRect(int &x, int &y, int &w, int &h) const
{
    Common::Point real = System::GetResolution();
    x = 0;
    y = 0;
    w = real.x;
    h = real.y;

    if ( real.x <= 0 || real.y <= 0 || _resolution.x <= 0 || _resolution.y <= 0 )
        return;

    // COOP: the menu is 640x480 (4:3); stretching it over a 21:9 screen
    // deforms it. Keep the image aspect and leave black bands instead.
    float ra = (float)real.x / (float)real.y;
    float va = (float)_resolution.x / (float)_resolution.y;

    if ( ra > va * 1.02 )
    {
        w = (int)(real.y * va + 0.5);
        x = (real.x - w) / 2;
    }
    else if ( va > ra * 1.02 )
    {
        h = (int)(real.x / va + 0.5);
        y = (real.y - h) / 2;
    }
}

void GFXEngine::PipBegin(float fx, float fy, float fw, float fh)
{
    int x, y, w, h;
    GetOutputRect(x, y, w, h);
    Common::Point real = System::GetResolution();
    const int px = x + (int)(fx * w), py = y + (int)(fy * h), pw = (int)(fw * w), ph = (int)(fh * h);
    glViewport(px, real.y - py - ph, pw, ph);
    glEnable(GL_SCISSOR_TEST);
    glScissor(px, real.y - py - ph, pw, ph);

    bool saved = _states.Zwrite;
    _states.Zwrite = true;
    SetRenderStates(0);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    _states.Zwrite = saved;
    SetRenderStates(0);
}

void GFXEngine::PipEnd()
{
    glDisable(GL_SCISSOR_TEST);
    SetOutputViewport();
}

void GFXEngine::SetOutputViewport() const
{
    int x, y, w, h;
    GetOutputRect(x, y, w, h);
    Common::Point real = System::GetResolution();
    glViewport(x, real.y - y - h, w, h);
}

Common::Point GFXEngine::ConvertPosTo2DStuff(const Common::Point &pos)
{
    int ox, oy, ow, oh;
    GetOutputRect(ox, oy, ow, oh);

    if (ox == 0 && oy == 0 && ow == _resolution.x && oh == _resolution.y)
        return pos;

    Common::Point t( (pos.x - ox) * _resolution.x / ow,
                     (pos.y - oy) * _resolution.y / oh );

    if (t.x < 0)
        t.x = 0;
    if (t.x >= _resolution.x)
        t.x = _resolution.x - 1;

    if (t.y < 0)
        t.y = 0;
    if (t.y >= _resolution.y)
        t.y = _resolution.y - 1;

    return t;
}

TMesh::TMesh(const TMesh &b)
{
    Mat = b.Mat;
    Vertexes = b.Vertexes;
    Indixes = b.Indixes;
    CoordsCache = b.CoordsCache;
    BoundBox = b.BoundBox;
    
    glDataBuf = 0;
    glIndexBuf = 0;
}

TMesh &TMesh::operator=(const TMesh& b)
{
    Mat = b.Mat;
    Vertexes = b.Vertexes;
    Indixes = b.Indixes;
    CoordsCache = b.CoordsCache;
    BoundBox = b.BoundBox;
    
    glDataBuf = 0;
    glIndexBuf = 0;
    
    return *this;
}

TMesh::~TMesh()
{
    GFX::Engine.MeshFreeVBO(this);
    
    // Just notify about still existing buffers
    if (glDataBuf || glIndexBuf)
        printf("TMesh still has buffers!\n");
}

void GFXEngine::MeshMakeVBO(TMesh *mesh)
{
    if (_vbo)
    {        
        if (!mesh->glDataBuf)
            Glext::GLGenBuffers(1, &mesh->glDataBuf);
        
        if (!mesh->glIndexBuf)
            Glext::GLGenBuffers(1, &mesh->glIndexBuf);
                
        Glext::GLBindBuffer(GL_ELEMENT_ARRAY_BUFFER, mesh->glIndexBuf);
        Glext::GLBufferData(GL_ELEMENT_ARRAY_BUFFER, mesh->Indixes.size() * sizeof(IndexType), mesh->Indixes.data(), GL_STATIC_DRAW);
        
        Glext::GLBindBuffer(GL_ARRAY_BUFFER, mesh->glDataBuf);
        int32_t vtxDataSz = mesh->Vertexes.size() * sizeof(TVertex);
        int32_t coordDataSz = mesh->Vertexes.size() * sizeof(tUtV);
        Glext::GLBufferData(GL_ARRAY_BUFFER, vtxDataSz + mesh->CoordsCache.size() * coordDataSz, NULL, GL_STATIC_DRAW);
        
        int32_t off = 0;
        Glext::GLBufferSubData(GL_ARRAY_BUFFER, off, vtxDataSz, mesh->Vertexes.data());
        
        off += vtxDataSz;
        for (TCoordsCache &cch : mesh->CoordsCache)
        {
            Glext::GLBufferSubData(GL_ARRAY_BUFFER, off, coordDataSz, cch.Coords.data());
            cch.BufferPos = off;
            
            off += coordDataSz;
        }
        
        Glext::GLBindBuffer(GL_ELEMENT_ARRAY_BUFFER, _lastStates.IndexBuf);
        Glext::GLBindBuffer(GL_ARRAY_BUFFER, _lastStates.DataBuf);  
    }
}

void GFXEngine::MeshFreeVBO(TMesh *mesh)
{
    if (_vbo)
    {
        if (mesh->glDataBuf)
        {
            Glext::GLDeleteBuffers(1, &mesh->glDataBuf);
            mesh->glDataBuf = 0;
        }
        
        if (mesh->glIndexBuf)
        {
            Glext::GLDeleteBuffers(1, &mesh->glIndexBuf);
            mesh->glIndexBuf = 0;
        }
        
//        if (mesh->glVao)
//        {
//            Glext::GLDeleteVertexArrays(1, &mesh->glVao);
//            mesh->glVao = 0;
//        }
    }
}

void GFXEngine::BindVBOParameters(TShaderProg &shader)
{
    if (_vbo)
    {
        uint32_t blockIndex = Glext::GLGetUniformBlockIndex(shader.ID, "Parameters");   
        if (blockIndex != GL_INVALID_INDEX)
            Glext::GLUniformBlockBinding(shader.ID, blockIndex, _vboParamsBlockBinding);
    }
}

void GFXEngine::CommitUBOParameters()
{
    if (_vbo && _vboStatesChanged)
    {
        _vboStatesChanged = false;
        
        Glext::GLBindBuffer(GL_UNIFORM_BUFFER, _vboParams);
        
        // Orphan ubo
        Glext::GLBufferData(GL_UNIFORM_BUFFER, _vboParamsSize, NULL, GL_STREAM_DRAW);
        
        Glext::GLBufferData(GL_UNIFORM_BUFFER, _vboParamsSize, &_vboStatesBlock, GL_STREAM_DRAW);
    }
}

void GFXEngine::SetProjectionMatrix(const mat4x4f &mat)
{
    mat4x4f tmp = mat.Transpose();
    if (_vbo)
    {
        _vboStatesBlock.Proj = tmp;
        _vboStatesChanged = true;
    }
    else
    {
        glMatrixMode(GL_PROJECTION);
        glLoadMatrixf(&tmp.m00);
    }
}

void GFXEngine::SetModelViewMatrix(const mat4x4f &mat)
{
    mat4x4f tmp = mat.Transpose();
    if (_vbo)
    {
        _vboStatesBlock.View = tmp;
        _vboStatesChanged = true;
    }
    else
    {
        glMatrixMode(GL_MODELVIEW);
        glLoadMatrixf(&tmp.m00);
    }
}

TShaderProg::TShaderProg(uint32_t id)
: ID(id)
{
    PosLoc = Glext::GLGetAttribLocation(ID, "vPos");
    UVLoc  = Glext::GLGetAttribLocation(ID, "vUV");
    ColorLoc = Glext::GLGetAttribLocation(ID, "vColor");
    NormalLoc = Glext::GLGetAttribLocation(ID, "vNormal");
    TangentLoc = Glext::GLGetAttribLocation(ID, "vTangent");
}

TColorEffectsProg::TColorEffectsProg(uint32_t id)
: TShaderProg(id)
{
    NormLoc = Glext::GLGetUniformLocation(ID, "normclr");
    InvLoc = Glext::GLGetUniformLocation(ID, "invclr");
    RandLoc = Glext::GLGetUniformLocation(ID, "randval");
    ScrSizeLoc = Glext::GLGetUniformLocation(ID, "screenSize");
    MillisecsLoc = Glext::GLGetUniformLocation(ID, "millisecs");
}

}
#include "uacommon.h"
#include "../utils.h"
#include "../yw.h"
#include "../system/inivals.h"

namespace Gui
{
    
std::array<TileMap *, UA::TILESET_MAX> UA::_UATiles;
SDL_Color UA::_UATextColor;
SDL_Color UA::_UAButtonTextColor;
TTF_Font *UA::_UATTF = NULL;
int UA::_UAFontH = 0;
NC_STACK_ypaworld *UA::yw = NULL;


void UA::Init()
{
    for (auto &x: _UATiles)
        x = NULL;
}

void UA::Deinit()
{
    for (auto x: _UATiles)
    {
        if (x)
            delete x;
    }
}

void UA::LoadFont(const std::string &fontstr)
{
    auto res = Stok::Split(fontstr, ","); // Fontname, height

    std::string fontname;
    
    if ( res.size() >= 2 && !res[0].empty() && !res[1].empty() )
    {
        _UAFontH = stoi(res[1]);
        fontname = res[0];
    }
    else
    {
        _UAFontH = 12;
        fontname = "MS Sans Serif";
    }

    if ( _UATTF )
    {
        TTF_CloseFont(_UATTF);
        _UATTF = NULL;
    }

    //stack__win3d.font.height = height;
    _UATTF = System::LoadFont(fontname, _UAFontH);

    if (!_UATTF)
        return;
   
    if (!System::IniConf::GfxSolidFont.Get<bool>())
        TTF_SetFontHinting(_UATTF, TTF_HINTING_LIGHT);
    else
        TTF_SetFontHinting(_UATTF, TTF_HINTING_MONO);
}

void UA::HdBlit(SDL_Surface *src, SDL_Surface *dst, float x, float y, float w, float h)
{
    if ( !src || !dst || w <= 0.0f || h <= 0.0f )
        return;

    const int x0 = std::max(0, (int)floor(x)), x1 = std::min(dst->w, (int)ceil(x + w));
    const int y0 = std::max(0, (int)floor(y)), y1 = std::min(dst->h, (int)ceil(y + h));
    const float kx = src->w / w, ky = src->h / h;

    SDL_LockSurface(src);
    SDL_LockSurface(dst);
    for (int dy = y0; dy < y1; dy++)
    {
        // the part of the source under this row and the part of the row covered
        const float t0 = std::max(y, (float)dy), t1 = std::min(y + h, (float)dy + 1.0f);
        if ( t1 <= t0 )
            continue;
        const float sy0 = (t0 - y) * ky, sy1 = (t1 - y) * ky;
        for (int dx = x0; dx < x1; dx++)
        {
            const float l0 = std::max(x, (float)dx), l1 = std::min(x + w, (float)dx + 1.0f);
            if ( l1 <= l0 )
                continue;
            const float sx0 = (l0 - x) * kx, sx1 = (l1 - x) * kx;

            float sumA = 0.0f, sumR = 0.0f, sumG = 0.0f, sumB = 0.0f, sumW = 0.0f;
            for (int sy = (int)sy0; sy < src->h && sy < sy1; sy++)
            {
                const float wy = std::min(sy1, sy + 1.0f) - std::max(sy0, (float)sy);
                const uint8_t *row = (const uint8_t *)src->pixels + sy * src->pitch;
                for (int sx = (int)sx0; sx < src->w && sx < sx1; sx++)
                {
                    const float wt = wy * (std::min(sx1, sx + 1.0f) - std::max(sx0, (float)sx));
                    uint32_t px = 0;
                    memcpy(&px, row + sx * src->format->BytesPerPixel, src->format->BytesPerPixel);
                    uint8_t r, g, b, a;
                    SDL_GetRGBA(px, src->format, &r, &g, &b, &a);
                    const float wa = wt * a;
                    sumW += wt;
                    sumA += wa;
                    sumR += wa * r;
                    sumG += wa * g;
                    sumB += wa * b;
                }
            }
            if ( sumA <= 0.0f || sumW <= 0.0f )
                continue;

            // the coverage of the rectangle's edge counts as alpha too
            const float alpha = (sumA / sumW / 255.0f) * (t1 - t0) * (l1 - l0);
            uint8_t *dp = (uint8_t *)dst->pixels + dy * dst->pitch + dx * dst->format->BytesPerPixel;
            uint32_t old = 0;
            memcpy(&old, dp, dst->format->BytesPerPixel);
            uint8_t r, g, b, a;
            SDL_GetRGBA(old, dst->format, &r, &g, &b, &a);
            r = (uint8_t)(sumR / sumA * alpha + r * (1.0f - alpha) + 0.5f);
            g = (uint8_t)(sumG / sumA * alpha + g * (1.0f - alpha) + 0.5f);
            b = (uint8_t)(sumB / sumA * alpha + b * (1.0f - alpha) + 0.5f);
            a = (uint8_t)(255.0f * alpha + a * (1.0f - alpha) + 0.5f);
            const uint32_t out = SDL_MapRGBA(dst->format, r, g, b, a);
            memcpy(dp, &out, dst->format->BytesPerPixel);
        }
    }
    SDL_UnlockSurface(dst);
    SDL_UnlockSurface(src);
}

void UA::HdText(SDL_Surface *dst, const std::string &text, const SDL_Color &color, const Common::PointRect &area, float sc, int ofs)
{
    if ( text.empty() )
        return;
    float k = 1.0f, ky = 1.0f;
    SDL_Surface *img = GFX::Engine.HudTextImage(text, color.r, color.g, color.b, &k, &ky);
    if ( !img )
        return;
    const float x = (area.x + ofs + area.w / 2.0f) * sc - img->w / 2.0f;
    const float y = (area.y + ofs + area.h / 2.0f) * sc - GFX::Engine.HudTextCapMid();
    HdBlit(img, dst, floor(x + 0.5f), floor(y + 0.5f), img->w, img->h);
}

void UA::DrawText(SDL_Surface *srf, const std::string &text, int flag, const SDL_Color &color, const Common::PointRect& area)
{
    if (text.empty())
        return;

    int cx = 0, cy = 0;

    if ( flag & (TXTFLAG_RIGHTALIGN | TXTFLAG_CENTER | TXTFLAG_RELWIDTH) )
        TTF_SizeUTF8(_UATTF, text.c_str(), &cx, &cy);

    Common::PointRect pp = area;
    if ( flag & TXTFLAG_RELWIDTH )
        pp.w = cx * pp.w / 100;

    SDL_Rect clipRect = pp;
    clipRect.w += 4;
    clipRect.h += 1;

    if ( flag & TXTFLAG_RIGHTALIGN )
    {
        if ( flag & TXTFLAG_RELWIDTH )
        {
            pp.x -= cx;
            clipRect.x = pp.x;
            clipRect.w = pp.w + 4;
        }
        else
        {
            pp.x += (pp.w - cx);
        }
    }
    else if ( flag & TXTFLAG_CENTER )
    {
        if ( flag & TXTFLAG_RELWIDTH )
        {
            pp.x -= cx / 2;
            clipRect.x = pp.x;
            clipRect.w = pp.w + 4;
        }
        else
        {
            pp.x += (pp.w - cx) / 2;
        }
    }

    SDL_SetClipRect(srf, &clipRect);

    int dy = pp.y + ((pp.h - _UAFontH) / 2) - 2;
    if ( flag & TXTFLAG_PRESSED )
    {
        dy++;
        pp.x++;
    }

    SDL_Color clr;
    clr.a = 255;
    clr.r = 0;
    clr.g = 0;
    clr.b = 0;

    SDL_Surface *tmp;

    if (System::IniConf::GfxSolidFont.Get<bool>())
    {
        tmp = TTF_RenderUTF8_Solid(_UATTF, text.c_str(), clr);
        SDL_SetSurfaceBlendMode(tmp, SDL_BLENDMODE_NONE);
    }
    else
    {
        tmp = TTF_RenderUTF8_Blended(_UATTF, text.c_str(), clr);
        SDL_SetSurfaceBlendMode(tmp, SDL_BLENDMODE_BLEND);
    }

    SDL_Rect want;
    want.w = tmp->w;
    want.h = tmp->h;
    want.x = pp.x + 2;
    want.y = dy + 1;

    SDL_BlitSurface(tmp, NULL, srf, &want);

    clr = color;
    
    if (System::IniConf::GfxSolidFont.Get<bool>())
    {
        SDL_SetPaletteColors(tmp->format->palette, &clr, 1, 1);
    }
    else
    {
        SDL_FreeSurface(tmp);
        tmp = TTF_RenderUTF8_Blended(_UATTF, text.c_str(), clr);
        SDL_SetSurfaceBlendMode(tmp, SDL_BLENDMODE_BLEND);
    }

    want.w = tmp->w;
    want.h = tmp->h;
    want.x = pp.x + 1;
    want.y = dy;

    SDL_BlitSurface(tmp, NULL, srf, &want);
    SDL_FreeSurface(tmp);


    SDL_SetClipRect(srf, NULL);
}

}
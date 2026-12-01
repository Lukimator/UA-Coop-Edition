#ifndef GUI_UACOMMON_H_INCLUDED
#define GUI_UACOMMON_H_INCLUDED

#include <array>
#include <inttypes.h>
#include <SDL2/SDL.h>

#include "common/common.h"
#include "../system/gfx.h"

#include "widget.h"

class NC_STACK_ypaworld;

namespace Gui
{

class UABaseButton;
class UAOneTileButton;
class UATextButton;
class UATileButton;
class UAEmpty;
class UAScroll;
class UAWindow;    
class UAMessageBox;
class UABlockMsgBox;
    
class UA
{
public:
    enum TILESETS
    {
        TILESET_46DEFAULT,//0
        TILESET_46MAPC16, //18
        TILESET_46MAPC32, //19
        TILESET_46ENERGY, //30
        
        TILESET_DEFAULT,  // 0
        TILESET_MENUGRAY, // 6
        TILESET_ICONNS,   // 24
        TILESET_ICONPS,   // 25
        
        TILESET_MAPHORZ,  // 11
        TILESET_MAPVERT,  // 12
        TILESET_MAPVERT1, // 13
        
        TILESET_MAX
    };
    static std::array<TileMap *, TILESET_MAX> _UATiles;
    static SDL_Color _UATextColor;
    static SDL_Color _UAButtonTextColor;
    static TTF_Font *_UATTF;
    
    static NC_STACK_ypaworld *yw;
    
    static void LoadFont(const std::string &fontstr);
    // COOP: src into the rectangle (px of dst) averaging the source pixels and blending with its alpha
    static void HdBlit(SDL_Surface *src, SDL_Surface *dst, float x, float y, float w, float h);
    // COOP: text at native size in dst, in an area in interface px scaled by sc
    static void HdText(SDL_Surface *dst, const std::string &text, const SDL_Color &color, const Common::PointRect &area, float sc, int ofs = 0);
    
    
    enum TXTFLAG
    {
        TXTFLAG_RIGHTALIGN  =   (1 << 0),
        TXTFLAG_CENTER      =   (1 << 1),
        TXTFLAG_RELWIDTH    =   (1 << 2),
        TXTFLAG_PRESSED     =   (1 << 3),
    };
    static void DrawText(SDL_Surface *srf, const std::string &text, int flag, const SDL_Color &color, const Common::PointRect& area);
    static void Init();
    static void Deinit();
    
protected:
    static int _UAFontH;
};

}

#endif
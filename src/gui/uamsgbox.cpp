#include "uamsgbox.h"
#include "../system/sound.h"
#include "../yw.h"
#include "../fmtlib/printf.h"


namespace Gui
{   
UAMessageBox::UAMessageBox(uint8_t type): UAWindow("", Common::PointRect(), 0) 
{
    Init(type);
}

UAMessageBox::UAMessageBox(Widget *parent, uint8_t type): UAWindow(parent, "", Common::PointRect(), 0) 
{
    Init(type);    
} 

void UAMessageBox::Init(uint8_t type)
{
    _flags |= FLAG_ENABLED;
    
    std::string tmp = Locale::Text::Common(Locale::CMN_OK);
    
    _okBtn = new UATextButton(this, tmp, Common::PointRect());
    _okBtn->SetBtnFlags(UABaseButton::FLAG_CENTER);
    _okBtn->SetColor(_UAButtonTextColor);
    _okBtn->Tag = 1;
    
    tmp = Locale::Text::Common(Locale::CMN_CANCEL);
    
    _cancelBtn = new UATextButton(this, tmp, Common::PointRect());
    _cancelBtn->SetBtnFlags(UABaseButton::FLAG_CENTER);
    _cancelBtn->SetColor(_UAButtonTextColor);
    _cancelBtn->Tag = 2;
    
    _okBtn->_fOnPress = OnBtnPressSound;
    _cancelBtn->_fOnPress = OnBtnPressSound;
    
    _okBtn->_fOnClick = OnBtnClick;
    _okBtn->_fOnClickData = this;
    _cancelBtn->_fOnClick = OnBtnClick;
    _cancelBtn->_fOnClickData = this;
    
    switch (type)
    {
        case TYPE_INGAME:
        default:
            type = TYPE_INGAME;
            break;
            
        case TYPE_INMENU:
            _TSET_U = TILESET_46DEFAULT;
            _TSET_M = TILESET_46DEFAULT;
            _TSET_D = TILESET_46DEFAULT;
            _GLYPH_MM = '{';
            break;
    }
    
    _type = type;
    
    Update();
}

void UAMessageBox::SetInform(bool onlyInform)
{
    _inform = onlyInform;
    Update(); // COOP: the buttons were only placed when the box was attached: a notice showed Cancel as well
}

void UAMessageBox::Update()
{
    switch (_type)
    {
        default:
        case TYPE_INGAME:
        {
            Common::Point spc = GetSpace();
            MoveTo(Common::Point(spc.x * 0.234375, spc.y * 0.385417));
            Resize(Common::Point(spc.x * 0.53125, spc.y * 0.21875));
            
        }
        break;
        
        case TYPE_INMENU:
        {
            Common::Point spc = GetSpace();
            _rect.MoveTo(spc.x * 0.234375, spc.y * 0.385417);
            
            int hSize = spc.y * 0.21875;
            hSize -= (hSize % _UATiles[_TSET_D]->h) - 1;
            
            _rect.SetSize(spc.x * 0.53125 + _UATiles[_TSET_M]->GetWidth('}'), hSize);
            
            if (_inform)
            {
                _okBtn->ResizeWH(spc.x * 0.125, 0);
                _okBtn->MoveTo(ScreenCoordToClient(Common::Point(spc.x * 0.4375, spc.y * 0.53125)));
                
                _cancelBtn->SetEnable(false);
            }
            else
            {
                _okBtn->ResizeWH(spc.x * 0.125, 0);
                _okBtn->MoveTo(ScreenCoordToClient(Common::Point(spc.x * 0.25, spc.y * 0.53125)));
                
                _cancelBtn->SetEnable(true);
                _cancelBtn->ResizeWH(spc.x * 0.125, 0);
                _cancelBtn->MoveTo(ScreenCoordToClient(Common::Point(spc.x * 0.625, spc.y * 0.53125)));
            }
            
            if (_noButtons)
            {
                _okBtn->SetEnable(false);
                _cancelBtn->SetEnable(false);
            }
            else
                _okBtn->SetEnable(true);

            const float up = _txt3.empty() ? 0.0f : 0.013f; // three lines: a bit higher, off the button
            _txtRect1 = Common::PointRect(ScreenCoordToWidget(Common::Point(spc.x * 0.25, spc.y * (0.4375 - up))), spc.x * 0.5, _UATiles[_TSET_U]->h);
            _txtRect2 = Common::PointRect(ScreenCoordToWidget(Common::Point(spc.x * 0.25, spc.y * (0.46875 - up))), spc.x * 0.5, _UATiles[_TSET_U]->h);
            _txtRect3 = Common::PointRect(ScreenCoordToWidget(Common::Point(spc.x * 0.25, spc.y * (0.5 - up))), spc.x * 0.5, _UATiles[_TSET_U]->h);
        }
        break;
    }

    UAWindow::Update();
}

void UAMessageBox::OnAttachDetach(bool attach)
{
    Update();
    
    UAWindow::OnAttachDetach(attach);
}

void UAMessageBox::DrawMenuBox(SDL_Surface *surface)
{
    TileMap *tiles;
    
    // Draw window box
    // Top
    tiles   = _UATiles[_TSET_U];    

    tiles->Draw(surface, Common::Point(0, 0), _GLYPH_LU );

    Common::Rect out(tiles->GetWidth(_GLYPH_LU), 0, GetWidth() - tiles->GetWidth(_GLYPH_RU), tiles->h);
    tiles->FillColumn(surface, out, _GLYPH_MU);

    tiles->Draw(surface, Common::Point(out.right, 0), _GLYPH_RU );


    // Mid
    tiles   = _UATiles[_TSET_M];

    out = Common::Rect(0, tiles->h, tiles->GetWidth(_GLYPH_LM), GetHeight() - 1);
    tiles->Fill(surface, out, _GLYPH_LM);
    out.left = out.right;
    out.right = GetWidth() - tiles->GetWidth(_GLYPH_RM);
    tiles->FillColumn(surface, out, _GLYPH_MM);
    out.left = out.right;
    out.right = GetWidth();
    tiles->Fill(surface, out, _GLYPH_RM);

    // Bot
    tiles   = _UATiles[_TSET_D];

    Common::PointRect src = tiles->map[_GLYPH_LD];
    src.y += src.h - 1;
    src.h = 1;

    out.top = out.bottom;
    out.bottom += 1;
    out.left = 0;

    GFX::Engine.Draw(tiles->img->GetSwTex(), src, surface, out.Pos());

    src = tiles->map[_GLYPH_MD];
    src.y += src.h - 1;
    src.h = 1;
    src.w = 1;

    out = Common::Rect(tiles->GetWidth(_GLYPH_LD), out.top, GetWidth() - tiles->GetWidth(_GLYPH_RD), out.bottom);

    GFX::Engine.DrawFill(tiles->img->GetSwTex(), src, surface, out);

    src = tiles->map[_GLYPH_RD];
    src.y += src.h - 1;
    src.h = 1;

    GFX::Engine.Draw(tiles->img->GetSwTex(), src, surface, Common::Point(out.right, out.top));
}

void UAMessageBox::DrawProgress(SDL_Surface *surface, float sc)
{
    if (Progress < 0.0)
        return;

    // COOP updater: frame + fill under the second line
    float p = Progress > 1.0 ? 1.0 : Progress;
    const int b = sc < 1.5f ? 1 : (int)(sc + 0.5f);
    SDL_Rect fr = {(int)(_txtRect2.x * sc), (int)((_txtRect2.y + _txtRect2.h + _txtRect2.h / 2) * sc), (int)(_txtRect2.w * sc), (int)(_txtRect2.h * sc)};
    Uint32 col = SDL_MapRGB(surface->format, _UATextColor.r, _UATextColor.g, _UATextColor.b);
    SDL_Rect side;
    side = {fr.x, fr.y, fr.w, b};                 SDL_FillRect(surface, &side, col);
    side = {fr.x, fr.y + fr.h - b, fr.w, b};      SDL_FillRect(surface, &side, col);
    side = {fr.x, fr.y, b, fr.h};                 SDL_FillRect(surface, &side, col);
    side = {fr.x + fr.w - b, fr.y, b, fr.h};      SDL_FillRect(surface, &side, col);
    SDL_Rect fill = {fr.x + 2 * b, fr.y + 2 * b, (int)((fr.w - 4 * b) * p), fr.h - 4 * b};
    if (fill.w > 0)
        SDL_FillRect(surface, &fill, col);
}

SDL_Surface *UAMessageBox::HdSurface(Common::Rect *rect)
{
    const float sc = GFX::Engine.HudNativeScale();
    if ( _type != TYPE_INMENU || !GFX::Engine.HdText || GFX::Engine.HdSkin || sc <= 1.05f || GetWidth() <= 0 || GetHeight() <= 0 )
        return NULL;

    const int w = (int)(GetWidth() * sc + 0.5f), h = (int)(GetHeight() * sc + 0.5f);
    const Common::Point scr = GetScreenPos();
    *rect = Common::Rect(scr.x, scr.y, scr.x + GetWidth(), scr.y + GetHeight());

    // redrawn only when something changes
    const std::string key = fmt::sprintf("%d,%d|%f|%d,%d|%s|%s|%s", w, h, Progress, (int)_okBtn->IsEnabled() + 2 * _okBtn->HdState(),
                                         (int)_cancelBtn->IsEnabled() + 2 * _cancelBtn->HdState(), _txt1.c_str(), _txt2.c_str(), _txt3.c_str());
    if ( _hdSurface && key == _hdKey )
        return _hdSurface;

    SDL_Surface *lo = Root::Instance.CreateScreenFmtSurface(GetWidth(), GetHeight());
    if ( !lo )
        return NULL;
    if ( !_hdSurface || _hdSurface->w != w || _hdSurface->h != h )
    {
        if ( _hdSurface )
            SDL_FreeSurface(_hdSurface);
        _hdSurface = Root::Instance.CreateScreenFmtSurface(w, h);
        if ( !_hdSurface )
        {
            SDL_FreeSurface(lo);
            return NULL;
        }
    }
    _hdKey = key;

    // the box is flat colours: scaled without smoothing its edges stay sharp
    SDL_FillRect(lo, NULL, SDL_MapRGBA(lo->format, 0, 0, 0, 255));
    DrawMenuBox(lo);
    SDL_SetSurfaceBlendMode(lo, SDL_BLENDMODE_NONE);
    SDL_Rect dstR = {0, 0, w, h};
    SDL_BlitScaled(lo, NULL, _hdSurface, &dstR);
    SDL_FreeSurface(lo);

    HdText(_hdSurface, _txt1, _UATextColor, _txtRect1, sc);
    HdText(_hdSurface, _txt2, _UATextColor, _txtRect2, sc);
    HdText(_hdSurface, _txt3, _UATextColor, _txtRect3, sc);
    DrawProgress(_hdSurface, sc);

    if ( _okBtn->IsEnabled() )
        _okBtn->DrawHd(_hdSurface, _okBtn->GetOnParentPos(), sc);
    if ( _cancelBtn->IsEnabled() )
        _cancelBtn->DrawHd(_hdSurface, _cancelBtn->GetOnParentPos(), sc);

    return _hdSurface;
}

void UAMessageBox::Draw(SDL_Surface *surface, const Common::Rect &dirt)
{   
    switch (_type)
    {
        default:
        case TYPE_INGAME:
            UAWindow::Draw(surface, dirt);
            break;
        
        case TYPE_INMENU:
        {
            DrawMenuBox(surface);

            DrawText(surface, _txt1, TXTFLAG_CENTER, _UATextColor, _txtRect1);
            DrawText(surface, _txt2, TXTFLAG_CENTER, _UATextColor, _txtRect2);
            DrawText(surface, _txt3, TXTFLAG_CENTER, _UATextColor, _txtRect3);

            DrawProgress(surface, 1.0f);
        }
        break;
        
        
    }
}

void UAMessageBox::OnParentResize(Common::Point newSz)
{
    Update();
    UAWindow::OnParentResize(newSz);
}

void UAMessageBox::OnBtnPressSound(Widget *w, void *d)
{
    SFXEngine::SFXe.startSound(&yw->_GameShell->samples1_info, 3);
}

void UAMessageBox::OnBtnClick(Widget* w, void *d)
{
    UAMessageBox *mbox = (UAMessageBox *)d;
    UABaseButton *btn = (UABaseButton *)w;
    if (mbox && btn)
    {
        mbox->Result = btn->Tag;
        mbox->SetEnable(false);
    }
}

void UAMessageBox::SetTexts(const std::string &str1, const std::string &str2, const std::string &str3)
{
    _txt1 = str1;
    _txt2 = str2;
    const bool moved = _txt3.empty() != str3.empty();
    _txt3 = str3;
    if ( moved )
        Update();
}

void UAMessageBox::SetNoButtons(bool noButtons)
{
    _noButtons = noButtons;
    Update();
}



UABlockMsgBox::UABlockMsgBox(uint8_t type)
: UAEmpty()
{
    Init(type);
}

UABlockMsgBox::UABlockMsgBox(Widget *parent, uint8_t type)
: UAEmpty(parent)
{
    Init(type);
}

UABlockMsgBox::UABlockMsgBox(Common::PointRect xyw, uint8_t type)
: UAEmpty(xyw)
{
    Init(type);
}

UABlockMsgBox::UABlockMsgBox(Widget *parent, const Common::PointRect &xyw, uint8_t type)
: UAEmpty(parent, xyw)
{
    Init(type);
}

void UABlockMsgBox::Init(uint8_t type)
{
    _flags = Widget::FLAG_NODRAW;
    
    _msgBox = new UAMessageBox(this, type);
    _msgBox->_flagsWindow |= UAWindow::FLAG_WND_UNMOVE;
    _msgBox->SetEnable(true);
    
    _msgBox->_okBtn->_fOnClick = OnBtnClick;
    _msgBox->_okBtn->_fOnClickData = this;
    
    _msgBox->_cancelBtn->_fOnClick = OnBtnClick;
    _msgBox->_cancelBtn->_fOnClickData = this;
}

UAMessageBox *UABlockMsgBox::GetMsgBox()
{
    return _msgBox;
}

void UABlockMsgBox::OnBtnClick(Widget* w, void *d)
{
    UABlockMsgBox *mbox = (UABlockMsgBox *)d;
    UABaseButton *btn = (UABaseButton *)w;
    if (mbox && btn)
    {
        mbox->_msgBox->Result = btn->Tag;
        mbox->SetEnable(false);
    }
}

}
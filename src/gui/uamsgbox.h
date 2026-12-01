#ifndef GUI_UAMSGBOX_H_INCLUDED
#define GUI_UAMSGBOX_H_INCLUDED

#include "uacommon.h"
#include "uabutton.h"
#include "uawindow.h"
#include "uaempty.h"

namespace Gui
{
    
class UABlockMsgBox;
    
class UAMessageBox : public UAWindow
{
friend class UABlockMsgBox;

public:
    enum 
    {
        TYPE_INGAME = 0,
        TYPE_INMENU = 1,
    };

public:
    UAMessageBox(uint8_t type = TYPE_INGAME);
    UAMessageBox(Widget *parent, uint8_t type = TYPE_INGAME);
    
    virtual void SetInform(bool onlyInform);
    
    virtual void OnAttachDetach(bool attach);
    virtual void OnParentResize(Common::Point newSz);
    
    virtual void Draw(SDL_Surface *surface, const Common::Rect &dirt);
    SDL_Surface *HdSurface(Common::Rect *rect); // COOP (Remastered, menus): the box at native resolution

    virtual void SetTexts(const std::string &str1, const std::string &str2, const std::string &str3 = std::string());
    void SetNoButtons(bool noButtons); // COOP updater: no OK/Cancel while downloading

protected:
    SDL_Surface *_hdSurface = NULL;
    std::string _hdKey;

    Common::Point FixSizes(Common::Point sz);
    
    static void OnBtnPressSound(Widget *w, void *);
    static void OnBtnClick(Widget *w, void *);
    
    void Init(uint8_t type);
    void DrawMenuBox(SDL_Surface *surface);
    void DrawProgress(SDL_Surface *surface, float sc);

    virtual void Update();
    
public:
    
    uint8_t Result = 0;
    float Progress = -1.0; // COOP updater: >= 0 draws a progress bar (0..1)
    
protected:
    
    uint8_t _type = 0;
    bool    _inform = false;
    bool    _noButtons = false;
    
    std::string   _txt1;
    std::string   _txt2;
    std::string   _txt3; // COOP: only in the menu box
    
    Common::PointRect _txtRect1;
    Common::PointRect _txtRect2;
    Common::PointRect _txtRect3;
    
    UATextButton *_okBtn   = NULL;
    UATextButton *_cancelBtn  = NULL;
};


class UABlockMsgBox : public UAEmpty
{
public:
    UABlockMsgBox(uint8_t type = UAMessageBox::TYPE_INGAME);
    UABlockMsgBox(Widget *parent, uint8_t type = UAMessageBox::TYPE_INGAME);
    UABlockMsgBox(Common::PointRect xyw, uint8_t type = UAMessageBox::TYPE_INGAME);
    UABlockMsgBox(Widget *parent, const Common::PointRect &xyw, uint8_t type = UAMessageBox::TYPE_INGAME);
    
    UAMessageBox *GetMsgBox();
    virtual SDL_Surface *HwHdSurface(Common::Rect *rect) { return _msgBox ? _msgBox->HdSurface(rect) : NULL; };

protected:
    
    void Init(uint8_t type);
    
    static void OnBtnClick(Widget *w, void *);
    
protected:
    UAMessageBox *_msgBox;
};

}


#endif
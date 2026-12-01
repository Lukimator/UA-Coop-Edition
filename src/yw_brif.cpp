#include <inttypes.h>
#include <string.h>

#include "includes.h"
#include "yw.h"
#include "yw_internal.h"
#include "lstvw.h"
#include "font.h"
#include "env.h"

extern GuiList stru_5C91D0;

void ypaworld_func158__sub4__sub1__sub4__sub3(NC_STACK_ypaworld *yw, TInputState *inpt, TBriefengScreen *brf)
{
    SFXEngine::SFXe.StopMusicTrack();
    if ( yw->_GameShell->missiontrack )
    {
        SFXEngine::SFXe.SetMusicTrack(yw->_GameShell->missiontrack, yw->_GameShell->missiontrack__adv.min_delay, yw->_GameShell->missiontrack__adv.max_delay);
        SFXEngine::SFXe.PlayMusicTrack();
    }

    brf->StartTime = brf->CurrTime;
    brf->Stage = TBriefengScreen::STAGE_SCALING;

    brf->MapBlitParams.pbitm = brf->MbmapImg->GetBitmap();

    brf->MapBlitStart.left = -0.4515625;
    brf->MapBlitStart.top = -0.324999988079;
    brf->MapBlitStart.right = brf->MapBlitStart.left;
    brf->MapBlitStart.bottom = brf->MapBlitStart.top;

    float v17, v16;

    if ( yw->_mapSize.x == yw->_mapSize.y )
    {
        v17 = 1.0;
        v16 = 1.0;
    }
    else if (yw->_mapSize.x < yw->_mapSize.y)
    {
        v16 = 1.0;
        v17 = (float)yw->_mapSize.x / (float)yw->_mapSize.y;
    }
    else if (yw->_mapSize.x > yw->_mapSize.y)
    {
        v17 = 1.0;
        v16 = (float)yw->_mapSize.y / (float)yw->_mapSize.x;
    }

    brf->MapBlitParams.float4 = Common::FRect(-1.0, -1.0, 1.0, 1.0);

    brf->MapBlitEnd.left = -0.4515625 - v17 * 0.4828125;
    brf->MapBlitEnd.top = -0.325 - v16 * 0.6083333333333334;
    brf->MapBlitEnd.right = brf->MapBlitEnd.left + v17 * 0.965625;
    brf->MapBlitEnd.bottom = brf->MapBlitEnd.top + v16 * 1.216666666666667;
    brf->MapBlitParams.float14 = brf->MapBlitStart;
    brf->TextTime = 0;
    brf->PreTextTime = brf->CurrTime;
}

void ypaworld_func158__sub4__sub1__sub4__sub4(NC_STACK_ypaworld *yw, TInputState *inpt, TBriefengScreen *brf)
{
    int v5 = brf->CurrTime - brf->StartTime;

    if ( v5 >= 600 )
    {
        brf->MapBlitParams.float14 = brf->MapBlitEnd;
        brf->Stage = TBriefengScreen::STAGE_SCALEEND;

        GFX::displ_arg263 v4;
        if (yw->_mousePointers[5])
            v4.bitm = yw->_mousePointers[5]->GetBitmap();
        v4.pointer_id = 6;

        GFX::Engine.SetCursor(v4.pointer_id, 0);
    }
    else
    {
        float v3 = v5 * 0.0016666667;
        brf->MapBlitParams.float14.left = (brf->MapBlitEnd.left - brf->MapBlitStart.left) * v3 + brf->MapBlitStart.left;
        brf->MapBlitParams.float14.top = (brf->MapBlitEnd.top - brf->MapBlitStart.top) * v3 + brf->MapBlitStart.top;
        brf->MapBlitParams.float14.right = (brf->MapBlitEnd.right - brf->MapBlitStart.right) * v3 + brf->MapBlitStart.right;
        brf->MapBlitParams.float14.bottom = (brf->MapBlitEnd.bottom - brf->MapBlitStart.bottom) * v3 + brf->MapBlitStart.bottom;
    }
}

int yw_MBLoadSet(NC_STACK_ypaworld *yw, int setID)
{
    std::string oldRsrc = Common::Env.SetPrefix("rsrc", fmt::sprintf("data:set%d:", setID));

    if ( setID != yw->_setId && setID != 46 )
    {
        if ( yw->_setData )
        {
            ypa_log_out("yw_MBLoadSet(): killing set object %d\n", yw->_setId);
            yw->_setData->Delete();
            yw->_setData = NULL;
            yw->_setId = 0;
        }

        yw->_setData = load_set_base();
        if ( !yw->_setData )
        {
            ypa_log_out("yw_MBLoadSet(): loading set object %d failed\n", setID);
            Common::Env.SetPrefix("rsrc", oldRsrc);
            return 0;
        }
        
        yw->_setData->MakeVBO();

        yw->_setId = setID;
        ypa_log_out("yw_MBLoadSet(): loaded set object %d ok\n", setID);
    }

    if ( setID != 46 )
    {
        FSMgr::FileHandle *fil = uaOpenFileAlloc("rsrc:scripts/set.sdf", "r");
        if ( !fil )
        {
            ypa_log_out("Briefing: no set description file.\n");
            return 0;
        }

        int kid_id = 0;

        for( NC_STACK_base *& bs : yw->_setData->GetKidList() )
        {
            if ( kid_id == 0 )
            {
                if ( !sub_44A12C(yw, bs) )
                {
                    delete fil;
                    return 0;
                }
            }
            else if ( kid_id == 1 )
            {
                if ( !yw_parse_lego(yw, fil, bs) )
                {
                    delete fil;
                    return 0;
                }

                if ( !yw_parse_subSect(yw, fil) )
                {
                    delete fil;
                    return 0;
                }

                if ( !yw_parse_sektor(yw, fil) )
                {
                    delete fil;
                    return 0;
                }
            }
            else if ( kid_id == 2 )
            {
                if ( !sub_44A97C(yw, bs) )
                {
                    delete fil;
                    return 0;
                }
            }

            kid_id++;
        }

        delete fil;
        
        yw->LoadOverrideModels();
    }

    Common::Env.SetPrefix("rsrc", oldRsrc);

    return 1;
}

void ypaworld_func158__sub4__sub1__sub4__sub5(NC_STACK_ypaworld *yw, TInputState *inpt, TBriefengScreen *brf)
{
    brf->AddObjectsFlag = true;
    brf->TextTime = brf->CurrTime;
    brf->Objects.clear();

    if ( yw_MBLoadSet(yw, brf->Desc.SetID) )
    {
        brf->Stage = TBriefengScreen::STAGE_PLAYER_ST;

        GFX::displ_arg263 v6;
        if (yw->_mousePointers[0])
            v6.bitm = yw->_mousePointers[0]->GetBitmap();
        v6.pointer_id = 1;

        GFX::Engine.SetCursor(v6.pointer_id, 0);
    }
    else
    {
        brf->Stage = TBriefengScreen::STAGE_PLAYLEVEL;
    }
}

void ypaworld_func158__sub4__sub1__sub4__sub6(NC_STACK_ypaworld *yw, TInputState *inpt, TBriefengScreen *brf)
{
    brf->ViewingObject = TBriefObject();

    brf->ActiveElementID = -1;
    brf->ElementsCount = 1;

    brf->Stage = TBriefengScreen::STAGE_PLAYER_RN;
    brf->StartTime = brf->CurrTime;

    brf->SelectedObjID = -1;
    brf->ObjDescription = Locale::Text::Brief(Locale::BRIEF_YOU);
}

void NC_STACK_ypaworld::BriefingSetObject(const TBriefObject &obj, bool doAdd)
{
    _briefScreen.ViewingObjectStartTime = _briefScreen.CurrTime;
    
    _briefScreen.ViewingObject = obj;

    if ( doAdd )
        _briefScreen.Objects.push_back( obj );

    if ( _GameShell )
        SFXEngine::SFXe.startSound(&_GameShell->samples1_info, 11);
}

void ypaworld_func158__sub4__sub1__sub4__sub7(NC_STACK_ypaworld *yw, TInputState *inpt, TBriefengScreen *brf)
{
    if ( brf->CurrTime - brf->StartTime >= 2500 )
    {
        brf->Stage = TBriefengScreen::STAGE_PLAYER_END;
    }
    else if ( brf->ActiveElementID )
    {
        MapRobo &robo = brf->Desc.Robos[0];

        brf->ActiveElementID = 0;
        yw->BriefingSetObject( TBriefObject(TBriefObject::TYPE_VEHICLE, robo.VhclID, robo.Pos.x, robo.Pos.z,
                                           26, 128 + robo.Owner, 25,
                                           yw->GetVehicleName(robo.VhclID)), 
                               brf->AddObjectsFlag);
    }
}

void yw_BriefSetupKeySectors(NC_STACK_ypaworld *yw, TInputState *inpt, TBriefengScreen *brf)
{
    brf->ViewingObject = TBriefObject();

    brf->ActiveElementID = -1;
    brf->ElementsCount = 0;
    brf->StartTime = brf->CurrTime;

    brf->ObjDescription = Locale::Text::Brief(Locale::BRIEF_PRIM);

    for (const TMapGate &gate : yw->_levelInfo.Gates )
    {
        if ( gate.MbStatus != 1 )
            brf->ElementsCount += gate.KeySectors.size();
    }

    if ( brf->ElementsCount == 0 )
        brf->Stage = TBriefengScreen::STAGE_KEYS_END;
    else
        brf->Stage = TBriefengScreen::STAGE_KEYS_RN;
}

void yw_BriefUpdateKeySectors(NC_STACK_ypaworld *yw, TInputState *inpt, TBriefengScreen *brf)
{
    int elmID = (brf->CurrTime - brf->StartTime) / 2500;

    if ( elmID >= brf->ElementsCount )
    {
        brf->Stage = TBriefengScreen::STAGE_KEYS_END;
    }
    else if ( elmID != brf->ActiveElementID )
    {
        brf->ActiveElementID = elmID;
        int ksID = 0; /* Current key sector */

        for ( const TMapGate &gate : yw->_levelInfo.Gates )
        {
            if ( gate.MbStatus != 1 )
            {
                for (const TMapKeySector &ks : gate.KeySectors)
                {
                    if ( elmID == ksID)
                    {
                        vec2d ps = World::SectorIDToCenterPos2( ks.CellId );

                        uint8_t v12 = yw->_lvlTypeMap(ks.CellId);

                        yw->BriefingSetObject( TBriefObject( TBriefObject::TYPE_SECTOR, v12, ps.x, ps.y, 26, 146, 25, 
                                                            Locale::Text::Brief(Locale::BRIEF_KEYSECT)),
                                               brf->AddObjectsFlag);
                    }

                    ksID++;
                }
            }
        }
    }
}

void ypaworld_func158__sub4__sub1__sub4__sub10(NC_STACK_ypaworld *yw, TInputState *inpt, TBriefengScreen *brf)
{
    brf->ViewingObject = TBriefObject();

    brf->ActiveElementID = -1;
    brf->ElementsCount = 0;
    brf->StartTime = brf->CurrTime;
    brf->ObjDescription = Locale::Text::Brief(Locale::BRIEF_TECH);

    for ( const TMapGem &gem : yw->_techUpgrades)
    {
        if ( gem.MbStatus != 1 )
            brf->ElementsCount++;
    }

    brf->Stage = (brf->ElementsCount == 0) + TBriefengScreen::STAGE_TECH_RN;
}

void ypaworld_func158__sub4__sub1__sub4__sub11(NC_STACK_ypaworld *yw, TInputState *inpt, TBriefengScreen *brf)
{
    int elmID = (brf->CurrTime - brf->StartTime) / 2500;
    if ( elmID >= brf->ElementsCount )
    {
        brf->Stage = TBriefengScreen::STAGE_TECH_END;
    }
    else if ( elmID != brf->ActiveElementID )
    {
        brf->ActiveElementID = elmID;

        const TMapGem * pGem = &yw->_techUpgrades[0];

        for (const TMapGem &gem : yw->_techUpgrades)
        {
            pGem = &gem;

            if (gem.MbStatus != 1)
            {
                if (elmID == 0)
                    break;

                elmID--;
            }
        }

        vec2d ps = World::SectorIDToCenterPos2( pGem->CellId );
        
        int v13 = yw->_buildProtos[pGem->BuildingID].SecType;

        yw->BriefingSetObject( TBriefObject( TBriefObject::TYPE_SECTOR, v13, ps.x, ps.y, 26, 144, 25, 
                                            Locale::Text::Brief(Locale::BRIEF_TECH2) ),  
                               brf->AddObjectsFlag);
    }
}

void ypaworld_func158__sub4__sub1__sub4__sub12(NC_STACK_ypaworld *yw, TInputState *inpt, TBriefengScreen *brf)
{
    brf->ViewingObject = TBriefObject();

    brf->ActiveElementID = -1;
    brf->StartTime = brf->CurrTime;

    brf->ObjDescription = Locale::Text::Brief(Locale::BRIEF_ENMYHS);
    brf->ElementsCount = 0;

    for (size_t i = 1; i < brf->Desc.Robos.size(); i++)
    {
        if (brf->Desc.Robos[i].MbStatus != 1)
            brf->ElementsCount++;
    }

    brf->Stage = TBriefengScreen::STAGE_ENMHS_RN + (brf->ElementsCount == 0);
}

void ypaworld_func158__sub4__sub1__sub4__sub13(NC_STACK_ypaworld *yw, TInputState *inpt, TBriefengScreen *brf)
{
    int v5 = (brf->CurrTime - brf->StartTime) / 2500;

    if ( v5 >= brf->ElementsCount )
    {
        brf->Stage = TBriefengScreen::STAGE_ENMHS_END;
    }
    else if ( v5 != brf->ActiveElementID )
    {
        int v6 = v5;
        brf->ActiveElementID = v5;

        MapRobo *robo = &brf->Desc.Robos[1];

        for (size_t i = 1; i < brf->Desc.Robos.size(); i++)
        {
            robo = &brf->Desc.Robos[i];

            if (robo->MbStatus != 1)
            {
                if (v6 == 0)
                    break;

                v6--;
            }
        }

        yw->BriefingSetObject( TBriefObject( TBriefObject::TYPE_VEHICLE, robo->VhclID, robo->Pos.x, robo->Pos.z, 26, 128 + robo->Owner, 25, 
                                            yw->GetVehicleName(robo->VhclID) ),  
                               brf->AddObjectsFlag);
    }
}

void ypaworld_func158__sub4__sub1__sub4__sub14(NC_STACK_ypaworld *yw, TInputState *inpt, TBriefengScreen *brf)
{
    brf->ViewingObject = TBriefObject();

    brf->ActiveElementID = -1;
    brf->ElementsCount = 0;
    brf->StartTime = brf->CurrTime;

    brf->ObjDescription = Locale::Text::Brief(Locale::BRIEF_ENMYFORCE);

    for ( const MapSquad &squad : brf->Desc.Squads )
    {
        if ( squad.Owner != brf->Desc.PlayerOwner && squad.MbStatus != 1)
            brf->ElementsCount++;
    }

    brf->Stage = (brf->ElementsCount == 0) + TBriefengScreen::STAGE_ENMFRC_RN;
}

void ypaworld_func158__sub4__sub1__sub4__sub15(NC_STACK_ypaworld *yw, TInputState *inpt, TBriefengScreen *brf)
{
    int v5 = (brf->CurrTime - brf->StartTime) / 2500;
    if ( v5 >= brf->ElementsCount )
    {
        brf->Stage = TBriefengScreen::STAGE_ENMFRC_END;
    }
    else if ( v5 != brf->ActiveElementID )
    {
        brf->ActiveElementID = v5;
        int v6 = v5;

        const MapSquad *squad = NULL;

        for ( const MapSquad &it : brf->Desc.Squads )
        {
            squad = &it;

            if ( it.Owner != brf->Desc.PlayerOwner && it.MbStatus != 1)
            {
                if ( v6 == 0 )
                    break;
                v6--;
            }
        }

        if ( squad )
        {
            std::string nm = fmt::sprintf("%d %s", squad->Count, yw->GetVehicleName(squad->VhclID));

            yw->BriefingSetObject( TBriefObject( TBriefObject::TYPE_VEHICLE, squad->VhclID, squad->X, squad->Z, 26, 136 + squad->Owner, 36, 
                                                nm ),  
                                   brf->AddObjectsFlag);
        }
    }
}

void ypaworld_func158__sub4__sub1__sub4__sub16(NC_STACK_ypaworld *yw, TInputState *inpt, TBriefengScreen *brf)
{
    brf->ViewingObject = TBriefObject();
    
    brf->ActiveElementID = -1;
    brf->ElementsCount = 0;
    brf->Stage = TBriefengScreen::STAGE_BUDDY_RN;
    brf->ObjDescription = "FRIENDLY SUPPORT FORCES";

    brf->StartTime = brf->CurrTime;

    for ( const MapSquad &it : brf->Desc.Squads )
    {
        if ( it.Owner == brf->Desc.PlayerOwner && it.MbStatus != 1)
            brf->ElementsCount++;
    }

    brf->Stage = (brf->ElementsCount == 0) + TBriefengScreen::STAGE_BUDDY_RN;
}

void ypaworld_func158__sub4__sub1__sub4__sub17(NC_STACK_ypaworld *yw, TInputState *inpt, TBriefengScreen *brf)
{
    int v5 = (brf->CurrTime - brf->StartTime) / 2500;
    if ( v5 >= brf->ElementsCount )
    {
        brf->Stage = TBriefengScreen::STAGE_BUDDY_END;
    }
    else if ( v5 != brf->ActiveElementID )
    {
        int v6 = v5;
        brf->ActiveElementID = v5;

        const MapSquad *squad = NULL;

        for ( const MapSquad &it : brf->Desc.Squads )
        {
            squad = &it;

            if ( it.Owner == brf->Desc.PlayerOwner && it.MbStatus != 1)
            {
                if ( v6 == 0 )
                    break;

                v6--;
            }
        }

        if ( squad )
        {
            std::string nm = fmt::sprintf("%d %s", squad->Count, yw->GetVehicleName(squad->VhclID));

            yw->BriefingSetObject( TBriefObject( TBriefObject::TYPE_VEHICLE, squad->VhclID, squad->X, squad->Z, 26, 136 + squad->Owner, 25, 
                                                nm ),  
                                   brf->AddObjectsFlag);
        }
    }
}

void ypaworld_func158__sub4__sub1__sub4__sub18(NC_STACK_ypaworld *yw, TInputState *inpt, TBriefengScreen *brf)
{
    brf->ViewingObject = TBriefObject();

    brf->ActiveElementID = -1;
    brf->ElementsCount = 0;

    brf->Stage = TBriefengScreen::STAGE_GATE_RN;
    brf->StartTime = brf->CurrTime;

    brf->ObjDescription = Locale::Text::Brief(Locale::BRIEF_GATE);

    for ( const TMapGate &gate : yw->_levelInfo.Gates )
    {
        if (gate.MbStatus != 1)
            brf->ElementsCount++;
    }

    brf->Stage = (brf->ElementsCount == 0) + TBriefengScreen::STAGE_GATE_RN;
}

void ypaworld_func158__sub4__sub1__sub4__sub19(NC_STACK_ypaworld *yw, TInputState *inpt, TBriefengScreen *brf)
{
    int elmID = (brf->CurrTime - brf->StartTime) / 2500;

    if ( elmID >= brf->ElementsCount )
    {
        brf->Stage = TBriefengScreen::STAGE_GATE_END;
    }
    else if ( elmID != brf->ActiveElementID )
    {
        brf->ActiveElementID = elmID;

        const TMapGate *pGate = &yw->_levelInfo.Gates[0];

        for ( const TMapGate &gate : yw->_levelInfo.Gates )
        {
            pGate = &gate;

            if (gate.MbStatus != 1)
            {
                if ( elmID == 0 )
                    break;

                elmID--;
            }
        }
        
        vec2d ps = World::SectorIDToCenterPos2( pGate->CellId );

        int v13 = yw->_buildProtos[ pGate->ClosedBldID ].SecType;

        yw->BriefingSetObject( TBriefObject( TBriefObject::TYPE_SECTOR, v13, ps.x, ps.y, 26, 145, 25, 
                                            Locale::Text::Brief(Locale::BRIEF_GATE2) ),  
                               brf->AddObjectsFlag);
    }
}

void ypaworld_func158__sub4__sub1__sub4__sub21(NC_STACK_ypaworld *yw, TInputState *inpt, TBriefengScreen *brf)
{
    int v20 = -1;

    if ( !inpt->ClickInf.selected_btn )
    {
        float mx = (float)inpt->ClickInf.move.ScreenPos.x / (float)yw->_screenSize.x;
        float my = (float)inpt->ClickInf.move.ScreenPos.y / (float)yw->_screenSize.y;

        for (size_t i = 0; i < brf->Objects.size(); i++)
        {
            TBriefObject &obj = brf->Objects[i];

            float v13 = obj.Pos.x / yw->_mapLength.x * brf->MapBlitEnd.Width() + brf->MapBlitEnd.left;
            float v15 = (v13 + 1.0) * 0.5;

            float v14 = -obj.Pos.y / yw->_mapLength.y * brf->MapBlitEnd.Height() + brf->MapBlitEnd.top;
            float v23 = 0.5 * (v14 + 1.0);

            if ( v15 + -0.025 < mx && v15 + 0.025 > mx && v23 + -0.025 < my && v23 + 0.025 > my )
                v20 = i;
        }

        if ( v20 == -1 || v20 == brf->SelectedObjID )
        {
            if ( v20 != brf->SelectedObjID && brf->SelectedObjID != -1 )
            {
                brf->ViewingObject = TBriefObject();
                brf->SelectedObjID = -1;
            }
        }
        else
        {
            brf->SelectedObjID = v20;
            yw->BriefingSetObject( brf->Objects[v20], false);
        }
    }
}

// COOP (Remastered): briefing and debriefing drawn at native resolution
static bool DbHd() { return GFX::Engine.HdText && GFX::Engine.HasHudLayer(); }

static float DbText(const std::string &str, float x, float y, SDL_Color c, float scale, int align, float A);

// white piece tinted, centred: 0 ring, 1 glow, 2 dot, 3 cross (res/ui/hdui_brief.py)
static void DbSprite(int id, float cx, float cy, float size, uint8_t r, uint8_t g, uint8_t b, float a)
{
    static const char *names[4] = {"data:hdui/DBX_ring.png", "data:hdui/DBX_glow.png", "data:hdui/DBX_dot.png", "data:hdui/DBX_cross.png"};
    a = std::min(255.0f, std::max(0.0f, a));
    if ( SDL_Surface *img = GFX::Engine.HdImage(names[id]) )
        GFX::Engine.HudImagePxTint(img, cx - size / 2, cy - size / 2, size, size, r, g, b, (uint8_t)a);
}

// COOP: the mission texts come already broken into lines for the original bitmap font; the TTF font
// is wider, so lines that do not fit the list are broken again at spaces (otherwise they run into
// the scroll bar)
static const std::string &BriefWrapped(const std::string &text)
{
    static std::string src, out;
    static int lastAvail = 0;
    const int prefix = GFX::Engine.TextWidthPx("   ");
    const int avail = stru_5C91D0.entryWidth - std::max(0, prefix) - 6;
    if ( text == src && avail == lastAvail )
        return out;
    src = text;
    lastAvail = avail;
    out.clear();
    if ( prefix < 0 || avail <= 40 )
    {
        out = text;
        return out;
    }
    std::vector<std::string> lines;
    for (size_t pos = 0; ; )
    {
        size_t e = text.find_first_of("\n\r", pos);
        lines.push_back(text.substr(pos, e == std::string::npos ? std::string::npos : e - pos));
        if ( e == std::string::npos )
            break;
        pos = e + 1;
    }

    // Remastered: the menu text is drawn smaller than the TTF size TextWidthPx measures, and every paragraph is
    // joined and broken again to use the whole width
    const bool hd = DbHd();
    const std::string sample = "The quick brown fox jumps over the lazy dog";
    const float wk = hd && GFX::Engine.TextWidthPx(sample) > 0 ? GFX::Engine.MenuTextWidth(sample) / GFX::Engine.TextWidthPx(sample) : 1.0f;
    auto widthOf = [&](const std::string &str) { return GFX::Engine.TextWidthPx(str) * wk; };

    auto trimRight = [](std::string s) { while ( !s.empty() && s.back() == ' ' ) s.pop_back(); return s; };
    auto emit = [&](const std::string &l) { out += l; out += '\n'; };

    // paragraphs: runs of non-empty lines; a line starting with a space (signature, indent) starts its own.
    // A paragraph with a line too wide is joined and broken again (cutting only the long lines left
    // single words alone on a line); the others keep their original breaks
    for (size_t i = 0; i < lines.size(); )
    {
        size_t j = i + 1;
        if ( !trimRight(lines[i]).empty() )
        {
            while ( j < lines.size() && !trimRight(lines[j]).empty() && lines[j][0] != ' ' )
            {
                // a break that was not for lack of room (the next word fitted, as in the poem of level 32) stays
                if ( hd )
                {
                    const std::string prev = trimRight(lines[j - 1]);
                    size_t sp = lines[j].find(' ');
                    if ( prev.size() + 1 + (sp == std::string::npos ? lines[j].size() : sp) <= 31 )
                        break;
                }
                j++;
            }
        }
        bool wide = hd && j > i + 1;
        for (size_t k = i; k < j; k++)
            if ( widthOf(trimRight(lines[k])) > avail )
                wide = true;
        if ( !wide )
        {
            for (size_t k = i; k < j; k++)
                emit(lines[k]);
        }
        else
        {
            std::string para = trimRight(lines[i]);
            for (size_t k = i + 1; k < j; k++)
                para += " " + trimRight(lines[k]);
            while ( widthOf(para) > avail )
            {
                size_t cut = std::string::npos; // longest start that fits, cut at a space
                for (size_t sp = para.find(' ', 1); sp != std::string::npos; sp = para.find(' ', sp + 1))
                {
                    if ( widthOf(para.substr(0, sp)) > avail )
                        break;
                    cut = sp;
                }
                if ( cut == std::string::npos || para.find_first_not_of(' ') >= cut )
                    break; // one word longer than the list: left as it is
                emit(trimRight(para.substr(0, cut)));
                size_t nx = para.find_first_not_of(' ', cut);
                para = nx == std::string::npos ? std::string() : para.substr(nx);
            }
            emit(para);
        }
        i = j;
    }
    if ( !out.empty() )
        out.pop_back(); // the last '\n'
    return out;
}

void sub_4ED434(NC_STACK_ypaworld *yw, TBriefengScreen *brf)
{
    const std::string &briefText = BriefWrapped(brf->BriefingText);
    stru_5C91D0.itemBlock.clear();

    if ( brf->TextTime > 0 )
    {
        int numLines = 1;
		size_t pos = briefText.find_first_of("\n\r");
        while( pos != std::string::npos )
        {
        	pos = briefText.find_first_of("\n\r", pos + 1);
            numLines++;
        }

        int v34 = brf->CurrTime - brf->TextTime;
        int v33 = 100 * v34;

        stru_5C91D0.numEntries = numLines;

        stru_5C91D0.ItemsPreLayout(yw, &stru_5C91D0.itemBlock, 16, "   ");

        int v37 = 0;

        pos = 0;

        while ( 1 )
        {
            bool endline = false;

            size_t stpos = pos;
            pos = briefText.find_first_of("\n\r", stpos);

            std::string line;

            if (pos == std::string::npos)
            {
                endline = true;
                line = briefText.substr(stpos);
            }
            else
            {
                line = briefText.substr(stpos, pos - stpos);
                pos++;
            }

            int v12 = 0;

            if ( v34 >= 500 )
            {
                v12 = 100;
            }
            else
            {
                v12 = v33 / 500;

                if ( v12 < 0 )
                {
                    v12 = 0;
                }
                else if ( v12 > 100 )
                {
                    v12 = 100;
                }
            }

            v33 -= 50000;
            v34 -= 500;

            if ( stru_5C91D0.firstShownEntries <= v37 && stru_5C91D0.firstShownEntries + stru_5C91D0.shownEntries > v37	&& v12 > 0 )
            {
                FontUA::set_txtColor(&stru_5C91D0.itemBlock, yw->_iniColors[63].r, yw->_iniColors[63].g, yw->_iniColors[63].b);

                FontUA::TextRelWidthItem(yw->_guiTiles[16], &stru_5C91D0.itemBlock, line.c_str(), v12, 4);

                FontUA::next_line(&stru_5C91D0.itemBlock);
            }

            v37++;

            if ( endline )
            {
                stru_5C91D0.ItemsPostLayout(yw, &stru_5C91D0.itemBlock, 16, "   ");
                break;
            }
        }
    }
    else
    {
        int v20 = brf->CurrTime - brf->PreTextTime;

        const std::string v21 = Locale::Text::Advanced(Locale::ADV_LOADINGOBJ);

        int v24;

        if ( v20 >= 600 )
            v24 = 100;
        else
        {
            v24 = 100 * v20 / 600;

            if ( v24 < 0 )
                v24 = 0;
            else if ( v24 > 100 )
                v24 = 100;
        }

        if ( v24 > 0 )
        {
            stru_5C91D0.ItemsPreLayout(yw, &stru_5C91D0.itemBlock, 16, "   ");

            FontUA::set_txtColor(&stru_5C91D0.itemBlock, yw->_iniColors[63].r, yw->_iniColors[63].g, yw->_iniColors[63].b);

            FontUA::TextRelWidthItem(yw->_guiTiles[16], &stru_5C91D0.itemBlock, v21, v24, 4);

            stru_5C91D0.ItemsPostLayout(yw, &stru_5C91D0.itemBlock, 16, "   ");
        }
    }

    FontUA::set_end(&stru_5C91D0.itemBlock);
}

void ypaworld_func158__sub4__sub1__sub4__sub1(NC_STACK_ypaworld *yw, TBriefengScreen *brf)
{
    // COOP (Remastered): the icons in HD at native resolution; the one being shown pulses instead of blinking
    if ( DbHd() )
    {
        const float pulse = (brf->CurrTime % 1000) / 1000.0f;
        for ( TBriefObject &obj : brf->Objects )
        {
            SDL_Surface *img = GFX::Engine.HdTile(obj.TileSet + 256, obj.TileID);
            if ( !img )
                continue;
            // the size of the original tile, like Classic (24-11: at 0.8 they looked smaller than in Classic),
            // and its place worked out as Classic does (whole interface px; HudToPx put them 1-1.5 px up-left)
            const int tileH = yw->_guiTiles[(int)obj.TileSet]->h;
            const float size = tileH;
            const int hw = yw->_screenSize.x / 2, hh = yw->_screenSize.y / 2;
            const float vx = brf->MapBlitEnd.Width() * (obj.Pos.x / yw->_mapLength.x) + brf->MapBlitEnd.left;
            const float vy = brf->MapBlitEnd.Height() * (-obj.Pos.y / yw->_mapLength.y) + brf->MapBlitEnd.top;
            float cx = (int)(vx * hw) - tileH / 2 + hw + size / 2;
            float cy = (int)(vy * hh) - tileH / 2 + hh + size / 2;
            if ( brf->ViewingObject && brf->ViewingObject == obj )
            {
                DbSprite(1, cx, cy, size * 1.7f, 120, 225, 245, 120 + 60 * sinf(pulse * 6.2832f));
                DbSprite(0, cx, cy, size * (1.0f + 0.9f * pulse), 170, 240, 250, 230 * (1.0f - pulse));
            }
            GFX::Engine.HudImagePx(img, cx - size / 2, cy - size / 2, size, size);
        }
        return;
    }

    CmdStream cmdStream;
    cmdStream.reserve(1024);

    int v39 = -1;

    for ( TBriefObject &obj : brf->Objects)
    {
        int v29 = 1;

        if ( brf->ViewingObject && brf->ViewingObject == obj )
        {
            if ( (brf->CurrTime / 200) & 1 )
            {
                v29 = 0;
            }
        }

        if ( v29 )
        {
            if ( v39 != obj.TileSet)
            {
                v39 = obj.TileSet;
                FontUA::select_tileset(&cmdStream, obj.TileSet);
            }

            int v38 = yw->_guiTiles[(int)obj.TileSet]->h / 2;

            float v15 = brf->MapBlitEnd.Width() * (obj.Pos.x / yw->_mapLength.x) + brf->MapBlitEnd.left;
            float v14 = brf->MapBlitEnd.Height() * (-obj.Pos.y / yw->_mapLength.y) + brf->MapBlitEnd.top;

            FontUA::set_center_xpos(&cmdStream, (v15 * (yw->_screenSize.x / 2)) - v38);
            FontUA::set_center_ypos(&cmdStream, (v14 * (yw->_screenSize.y / 2)) - v38);

            FontUA::store_u8(&cmdStream, obj.TileID);
        }
    }

    FontUA::set_end(&cmdStream);

    GFX::Engine.ProcessDrawSeq(cmdStream);
}

void ypaworld_func158__sub4__sub1__sub4__sub0(NC_STACK_ypaworld *yw)
{
    if ( DbHd() )
    {
        const std::string name = yw->GetLevelName(yw->_levelInfo);
        // where Classic puts it (its left and right ends and top, in whole interface px)
        const int hw = yw->_screenSize.x / 2, hh = yw->_screenSize.y / 2;
        const int xl = (int)(hw * -0.934375), xr = (int)(hw * 0.03125);
        const float mid = hw + (xl + xr) / 2.0f + 1, top = hh + 4 + (int)(hh * -0.9333333333333333);
        const float base = GFX::Engine.ShellTextBase;
        float tw = GFX::Engine.TextWidthPx(name) * base;
        GFX::Engine.HudFillRectPx(mid - tw / 2 - 8, top, tw + 16, 14 * base / 0.8f, 3, 9, 14, 170);
        // the colour of Classic (24-11: it was white)
        const SDL_Color c = {yw->_iniColors[66].r, yw->_iniColors[66].g, yw->_iniColors[66].b, 255};
        DbText(name, mid, top, c, 1.0f, 1, 1.0f);
        return;
    }

    int w = yw->_screenSize.x / 2;
    int h = yw->_screenSize.y / 2;

    int v34 = w * 0.03125;
    int v35 = w * -0.934375;
    int v37 = h * -0.9333333333333333;

    CmdStream buf;
    buf.reserve(260);

    FontUA::select_tileset(&buf, 16);
    FontUA::set_center_xpos(&buf, v35);
    FontUA::set_center_ypos(&buf, 4 + v37);
    FontUA::set_txtColor(&buf, yw->_iniColors[66].r, yw->_iniColors[66].g, yw->_iniColors[66].b);

    const std::string v7 = yw->GetLevelName(yw->_levelInfo);

    FontUA::FormateCenteredSkipableItem(yw->_guiTiles[16], &buf, v7, v34 - v35);
    FontUA::set_end(&buf);

    GFX::Engine.ProcessDrawSeq(buf);
}

void ypaworld_func158__sub4__sub1__sub4__sub2(NC_STACK_ypaworld *yw, TBriefengScreen *brf, TInputState *inpt, int obj_id, char a4)
{
    if ( brf->ViewingObject.ObjType )
    {
        int v8 = brf->CurrTime - brf->ViewingObjectStartTime;
        float v26 = -brf->ViewingObject.Pos.y / yw->_mapLength.y;
        float v27 = brf->ViewingObject.Pos.x / yw->_mapLength.x;

        if ( v8 > 50 )
        {
            if ( a4 & 1 )
            {
                Common::FLine v20;
                Common::FLine v21;

                v21.x1 = brf->MapBlitEnd.Width() * v27 + brf->MapBlitEnd.left;
                v21.x2 = v21.x1;
                v21.y1 = brf->MapBlitEnd.Height() * v26 + brf->MapBlitEnd.top;
                v21.y2 = brf->ViewingObjectRect.bottom;

                v20.y1 = v21.y2;
                v20.y2 = v21.y2;

                if ( obj_id >= 3 )
                {
                    v20.x1 = v21.x1;
                    v20.x2 = brf->ViewingObjectRect.right;
                }
                else
                {
                    v20.x1 = brf->ViewingObjectRect.left;
                    v20.x2 = v21.x1;
                }

                GFX::Engine.raster_func217(GFX::Engine.Color(0, 160, 160));
                GFX::Engine.raster_func198(v20);

                GFX::Engine.raster_func217(GFX::Engine.Color(0, 64, 64));
                GFX::Engine.raster_func198(v21);
            }
        }

        if ( v8 > 50 && !brf->ViewingObject.Title.empty() )
        {
            if ( a4 & 2 )
            {
                int v11 = v8 - 50;
                int v13;

                if ( v11 >= 500 )
                    v13 = 100;
                else
                    v13 = 100 * v11 / 500;

                int xpos = ((brf->ViewingObjectRect.left + brf->ViewingObjectRect.right) / 2.0) * (yw->_screenSize.x / 2);
                int ypos = ((yw->_screenSize.y / 2) * brf->ViewingObjectRect.bottom - yw->_guiTiles[16]->h + -1.0);

                CmdStream cmdbuf;
                cmdbuf.reserve(128);

                FontUA::select_tileset(&cmdbuf, 16);
                FontUA::set_center_xpos(&cmdbuf, xpos);
                FontUA::set_center_ypos(&cmdbuf, ypos);
                FontUA::set_txtColor(&cmdbuf, yw->_iniColors[66].r, yw->_iniColors[66].g, yw->_iniColors[66].b);

                FontUA::TextRelWidthItem(yw->_guiTiles[16], &cmdbuf, brf->ViewingObject.Title.c_str(), v13, 16);

                FontUA::set_end(&cmdbuf);

                GFX::Engine.ProcessDrawSeq(cmdbuf);
            }
        }
    }
}

void ypaworld_func158__sub4__sub1__sub4(NC_STACK_ypaworld *yw, UserData *usr, TInputState *inpt)
{
    TBriefengScreen *brf = &yw->_briefScreen;

    if ( yw->_briefScreen.Stage == TBriefengScreen::STAGE_MOVIE )
    {
        if ( usr->CoopMapActive() )
            yw->CoopPlayBriefMovie(); // COOP map: the host's video, on both
        else
            yw->sub_4491A0(yw->_briefScreen.MovieStr);
        brf->Stage = TBriefengScreen::STAGE_LOADED;
    }
    else
    {

        switch ( yw->_briefScreen.TimerStatus )
        {
        case TBriefengScreen::TIMER_NORMAL:
            yw->_briefScreen.CurrTime += inpt->Period;
            break;

        case TBriefengScreen::TIMER_STOP:
            inpt->Period = 1;
            yw->_briefScreen.CurrTime += inpt->Period;
            break;

        case TBriefengScreen::TIMER_FAST:
            yw->_briefScreen.CurrTime += inpt->Period;

            if ( yw->_briefScreen.Stage == 30 )
            {
                yw->_briefScreen.Stage = 31;
                yw->_briefScreen.TimerStatus = TBriefengScreen::TIMER_NORMAL;
            }
            else if ( yw->_briefScreen.ActiveElementID == -1 )
            {
                yw->_briefScreen.TimerStatus = TBriefengScreen::TIMER_NORMAL;
            }
            else
            {
                switch (yw->_briefScreen.Stage)
                {
                case TBriefengScreen::STAGE_PLAYER_RN:
                case TBriefengScreen::STAGE_KEYS_RN:
                case TBriefengScreen::STAGE_TECH_RN:
                case TBriefengScreen::STAGE_ENMHS_RN:
                case TBriefengScreen::STAGE_ENMFRC_RN:
                case TBriefengScreen::STAGE_BUDDY_RN:
                case TBriefengScreen::STAGE_GATE_RN:
                    yw->_briefScreen.CurrTime = 2500 * (yw->_briefScreen.ActiveElementID + 1) + yw->_briefScreen.StartTime;
                    break;
                default:
                    break;
                }

                yw->_briefScreen.TimerStatus = TBriefengScreen::TIMER_NORMAL;
            }
            break;

        case TBriefengScreen::TIMER_RESTART:
            yw->_briefScreen.TimerStatus = TBriefengScreen::TIMER_NORMAL;
            yw->_briefScreen.Stage = 29;
            break;

        default:
            break;
        }

        switch ( yw->_briefScreen.Stage )
        {
        case TBriefengScreen::STAGE_LOADED:
            ypaworld_func158__sub4__sub1__sub4__sub3(yw, inpt, brf);
            break;
        case TBriefengScreen::STAGE_SCALING:
            ypaworld_func158__sub4__sub1__sub4__sub4(yw, inpt, brf);
            break;
        case TBriefengScreen::STAGE_SCALEEND:
            ypaworld_func158__sub4__sub1__sub4__sub5(yw, inpt, brf);
            break;
        case TBriefengScreen::STAGE_PLAYER_ST:
            ypaworld_func158__sub4__sub1__sub4__sub6(yw, inpt, brf);
            break;
        case TBriefengScreen::STAGE_PLAYER_RN:
            if ( yw->_briefScreen.SelectedObjID == -1 )
                ypaworld_func158__sub4__sub1__sub4__sub7(yw, inpt, brf);
            break;
        case TBriefengScreen::STAGE_PLAYER_END:
            yw->_briefScreen.Stage = TBriefengScreen::STAGE_GATE_ST;
            break;
        case TBriefengScreen::STAGE_KEYS_ST:
            yw_BriefSetupKeySectors(yw, inpt, brf);
            break;
        case TBriefengScreen::STAGE_KEYS_RN:
            if ( yw->_briefScreen.SelectedObjID == -1 )
                yw_BriefUpdateKeySectors(yw, inpt, brf);
            break;
        case TBriefengScreen::STAGE_KEYS_END:
            yw->_briefScreen.Stage = TBriefengScreen::STAGE_TECH_ST;
            break;
        case TBriefengScreen::STAGE_TECH_ST:
            ypaworld_func158__sub4__sub1__sub4__sub10(yw, inpt, brf);
            break;
        case TBriefengScreen::STAGE_TECH_RN:
            if ( yw->_briefScreen.SelectedObjID == -1 )
                ypaworld_func158__sub4__sub1__sub4__sub11(yw, inpt, brf);
            break;
        case TBriefengScreen::STAGE_TECH_END:
            yw->_briefScreen.Stage = TBriefengScreen::STAGE_ENMHS_ST;
            break;
        case TBriefengScreen::STAGE_ENMHS_ST:
            ypaworld_func158__sub4__sub1__sub4__sub12(yw, inpt, brf);
            break;
        case TBriefengScreen::STAGE_ENMHS_RN:
            if ( yw->_briefScreen.SelectedObjID == -1 )
                ypaworld_func158__sub4__sub1__sub4__sub13(yw, inpt, brf);
            break;
        case TBriefengScreen::STAGE_ENMHS_END:
            yw->_briefScreen.Stage = TBriefengScreen::STAGE_ENMFRC_ST;
            break;
        case TBriefengScreen::STAGE_ENMFRC_ST:
            ypaworld_func158__sub4__sub1__sub4__sub14(yw, inpt, brf);
            break;
        case TBriefengScreen::STAGE_ENMFRC_RN:
            if ( yw->_briefScreen.SelectedObjID == -1 )
                ypaworld_func158__sub4__sub1__sub4__sub15(yw, inpt, brf);
            break;
        case TBriefengScreen::STAGE_ENMFRC_END:
            yw->_briefScreen.Stage = TBriefengScreen::STAGE_BUDDY_ST;
            break;
        case TBriefengScreen::STAGE_BUDDY_ST:
            ypaworld_func158__sub4__sub1__sub4__sub16(yw, inpt, brf);
            break;
        case TBriefengScreen::STAGE_BUDDY_RN:
            if ( yw->_briefScreen.SelectedObjID == -1 )
                ypaworld_func158__sub4__sub1__sub4__sub17(yw, inpt, brf);
            break;
        case TBriefengScreen::STAGE_BUDDY_END:
            yw->_briefScreen.AddObjectsFlag = false;
            yw->_briefScreen.Stage = TBriefengScreen::STAGE_PLAYER_ST;
            break;
        case TBriefengScreen::STAGE_GATE_ST:
            ypaworld_func158__sub4__sub1__sub4__sub18(yw, inpt, brf);
            break;
        case TBriefengScreen::STAGE_GATE_RN:
            if ( yw->_briefScreen.SelectedObjID == -1 )
                ypaworld_func158__sub4__sub1__sub4__sub19(yw, inpt, brf);
            break;
        case TBriefengScreen::STAGE_GATE_END:
            yw->_briefScreen.Stage = TBriefengScreen::STAGE_KEYS_ST;
            break;
        default:
            break;
        }

        stru_5C91D0.InputHandle(yw, inpt);
        stru_5C91D0.Formate(yw);

        sub_4ED434(yw, brf);

        ypaworld_func158__sub4__sub1__sub4__sub21(yw, inpt, brf);

        if ( brf->BriefingHd )
            GFX::Engine.SetShellBkg(brf->BriefingHd, NULL, true); // sides black (24-11: not the grid band)
        else if ( brf->BriefingMapImg )
        {
            GFX::rstr_arg204 a4;

            a4.pbitm = brf->BriefingMapImg->GetBitmap();

            a4.float4 = Common::FRect(-1.0, -1.0, 1.0, 1.0);
            a4.float14 = Common::FRect(-1.0, -1.0, 1.0, 1.0);

            GFX::Engine.raster_func204(&a4);
        }

        GFX::Engine.raster_func204(&brf->MapBlitParams);

        GFX::Engine.draw2DandFlush();

        ypaworld_func158__DrawVehicle(yw, brf, inpt);

        ypaworld_func158__sub4__sub1__sub4__sub1(yw, brf);
        ypaworld_func158__sub4__sub1__sub4__sub0(yw);

        GFX::Engine.ProcessDrawSeq(stru_5C91D0.cmdCommands, &stru_5C91D0.cmdInclude);

        ypaworld_func158__sub4__sub1__sub4__sub2(yw, brf, inpt, 0, 2);
    }
}




// Debrif


void sub_449310(Common::FRect *rect)
{
    if ( rect->left > 1.0 )
        rect->left = 1.0;
    else if ( rect->left < -1.0 )
        rect->left = -1.0;

    if ( rect->top > 1.0 )
        rect->top = 1.0;
    else if ( rect->top < -1.0 )
        rect->top = -1.0;

    if ( rect->right > 1.0 )
        rect->right = 1.0;
    else if ( rect->right < -1.0 )
        rect->right = -1.0;

    if ( rect->bottom > 1.0 )
        rect->bottom = 1.0;
    else if ( rect->bottom < -1.0 )
        rect->bottom = -1.0;
}

void ypaworld_func158__sub4__sub1__sub6__sub0(NC_STACK_ypaworld *yw, TInputState *struc, TBriefengScreen *brf)
{
    brf->StartTime = brf->CurrTime;
    brf->Stage = TBriefengScreen::STAGE_SCALING;

    brf->MapBlitParams.pbitm = brf->MbmapImg->GetBitmap();

    float v21, v22;

    if ( yw->_mapSize.x > yw->_mapSize.y )
    {
        v21 = 1.0;
        v22 = (float)yw->_mapSize.y / (float)yw->_mapSize.x;
    }
    else if ( yw->_mapSize.y > yw->_mapSize.x )
    {
        v22 = 1.0;
        v21 = (float)yw->_mapSize.x / (float)yw->_mapSize.y;
    }
    else
    {
        v21 = 1.0;
        v22 = 1.0;
    }

    float v19 = 1.0 / (float)yw->_mapSize.y;
    float v20 = 1.0 / (float)yw->_mapSize.x;

    Common::Point tmp;
    if ( brf->ZoomFromGate )
    {
        tmp = yw->_levelInfo.Gates[ yw->_levelInfo.GateCompleteID ].CellId;
    }
    else
    {
        tmp = {yw->_mapSize.x / 2, yw->_mapSize.y / 2};
    }

    float v11 = 2.0 * ((float)tmp.y / (float)yw->_mapSize.y) - 1.0;
    float v12 = 2.0 * ((float)tmp.x / (float)yw->_mapSize.x) - 1.0;

    brf->MapBlitStart.left = v12 - v20;
    brf->MapBlitStart.top = v11 - v19;
    brf->MapBlitStart.right = v20 + v12;
    brf->MapBlitStart.bottom = v11 + v19;
    sub_449310(&brf->MapBlitStart);

    brf->MapBlitEnd.left = -0.4515625 - v21 * 0.4828125;
    brf->MapBlitEnd.top = -0.325 - v22 * 0.6083333333333334;
    brf->MapBlitEnd.right = brf->MapBlitEnd.left + v21 * 0.965625;
    brf->MapBlitEnd.bottom = brf->MapBlitEnd.top + v22 * 1.216666666666667;
    sub_449310(&brf->MapBlitEnd);

    brf->MapBlitParams.float4 = brf->MapBlitStart;
    brf->MapBlitParams.float14 = brf->MapBlitEnd;

    if ( yw->_GameShell )
        SFXEngine::SFXe.startSound(&yw->_GameShell->samples1_info, 11);
}

void ypaworld_func158__sub4__sub1__sub6__sub1(NC_STACK_ypaworld *yw, TInputState *struc, TBriefengScreen *brf)
{
    int v4 = brf->CurrTime - brf->StartTime;

    if ( v4 >= 600 )
    {
        brf->MapBlitParams.float4 = Common::FRect(-1.0, -1.0, 1.0, 1.0);
        brf->MapBlitParams.float14 = brf->MapBlitEnd;
        brf->Stage = TBriefengScreen::STAGE_SCALEEND;
    }
    else
    {
        float v3 = v4 / 600.0;
        brf->MapBlitParams.float4.left = brf->MapBlitStart.left + (-1.0 - brf->MapBlitStart.left) * v3;
        brf->MapBlitParams.float4.top = brf->MapBlitStart.top + (-1.0 - brf->MapBlitStart.top) * v3;
        brf->MapBlitParams.float4.right = brf->MapBlitStart.right + (1.0 - brf->MapBlitStart.right) * v3;
        brf->MapBlitParams.float4.bottom = brf->MapBlitStart.bottom + (1.0 - brf->MapBlitStart.bottom) * v3;
        brf->MapBlitParams.float14 = brf->MapBlitEnd;
    }
}

static void DbChartReset();

void ypaworld_func158__sub4__sub1__sub6__sub2(NC_STACK_ypaworld *yw, TInputState *struc, TBriefengScreen *brf)
{
    brf->StartTime = brf->CurrTime;
    brf->Stage = TBriefengScreen::STAGE_PLAYER_RN;
    brf->LastFrameTimeStamp = 0;

    brf->OwnMap = yw->_lvlPrimevalOwnMap;
    brf->TypMap = yw->_lvlPrimevalTypeMap;

    for (int i = 0; i < 8; i++)
        brf->StatsGlobal[i] = yw->_playersStats[i];

    brf->StatsIngame.fill(World::TPlayerStatus());
    
    brf->Upgrades.clear();
    DbChartReset();
}

void yw_DebriefConqSector(NC_STACK_ypaworld *yw, TBriefengScreen *brf, World::History::Conq *arg, uint32_t time, uint32_t stime)
{
    uint32_t dtime = time - stime;

    brf->OwnMap(arg->secX, arg->secY) = arg->owner;

    if ( stime == brf->LastFrameTimeStamp )
    {
        arg->AddScore(&brf->StatsIngame);

        if ( yw->_GameShell )
            SFXEngine::SFXe.startSound(&yw->_GameShell->samples1_info, 12);
    }

    if ( DbHd() )
    {
        if ( dtime < 30000 && arg->owner )
        {
            const float x0 = GFX::Engine.HudToPx(brf->MapBlitEnd.left, false), y0 = GFX::Engine.HudToPx(brf->MapBlitEnd.top, true);
            const float cw = (GFX::Engine.HudToPx(brf->MapBlitEnd.right, false) - x0) / yw->_mapSize.x;
            const float ch = (GFX::Engine.HudToPx(brf->MapBlitEnd.bottom, true) - y0) / yw->_mapSize.y;
            float t = dtime / 30000.0f;
            SDL_Color c = yw->GetColor(arg->owner);
            GFX::Engine.HudFillRectPx(x0 + arg->secX * cw, y0 + arg->secY * ch, cw, ch,
                                      c.r + (255 - c.r) * (1 - t) * 0.6f, c.g + (255 - c.g) * (1 - t) * 0.6f, c.b + (255 - c.b) * (1 - t) * 0.6f, 190 * (1 - t));
        }
        return;
    }

    if ( dtime < 30000 )
    {
        if ( arg->owner )
        {
            if ( brf->VectorGfx[3] )
            {
                float v20 = brf->MapBlitEnd.Width() / (float)yw->_mapSize.x;
                float v21 = brf->MapBlitEnd.Height() / (float)yw->_mapSize.y;

                float a3a = (float)arg->secX * v20 + brf->MapBlitEnd.left + v20 * 0.5;
                float a4a = (float)arg->secY * v21 + brf->MapBlitEnd.top + v21 * 0.5;

                float v19 = 1.0 - (float )dtime / 30000.0;

                if ( v19 > 1.0 )
                    v19 = 1.0;
                else if ( v19 < 0.0)
                    v19 = 0.0;

                float a9 = v20 * v19;
                float a10 = v21 * v19;

                yw_RenderVector2D(yw, brf->VectorGfx[3]->GetSkelet(), a3a, a4a, 1.0, 0.0, 0.0, 1.0, a9, a10,  yw->GetColor(arg->owner), NULL, NULL);
            }
        }
    }
}

void yw_DebriefVhclKill(NC_STACK_ypaworld *yw, TBriefengScreen *brf, World::History::VhclKill *arg, uint32_t time, uint32_t stime)
{
    int own = arg->owners & 7;
    uint32_t dtime = time - stime;

    if ( stime == brf->LastFrameTimeStamp )
    {
        arg->AddScore(&brf->StatsIngame);

        if ( yw->_GameShell )
            SFXEngine::SFXe.startSound(&yw->_GameShell->samples1_info, 13);
    }

    if ( DbHd() )
    {
        if ( dtime < 120000 )
        {
            float cx = GFX::Engine.HudToPx(brf->MapBlitEnd.Width() * (arg->posX / 256.0f) + brf->MapBlitEnd.left, false);
            float cy = GFX::Engine.HudToPx(brf->MapBlitEnd.Height() * (arg->posY / 256.0f) + brf->MapBlitEnd.top, true);
            float cw = (GFX::Engine.HudToPx(brf->MapBlitEnd.right, false) - GFX::Engine.HudToPx(brf->MapBlitEnd.left, false)) / yw->_mapSize.x;
            SDL_Color c = yw->GetColor(own);
            if ( dtime < 30000 ) // the blast
            {
                float t = dtime / 30000.0f;
                DbSprite(1, cx, cy, std::max(10.0f, cw * 1.1f) * (1 - 0.4f * t), 255, 255 - (255 - c.g) / 2, 255 - (255 - c.b) / 2, 255 * (1 - t));
                DbSprite(0, cx, cy, std::max(10.0f, cw) * (0.3f + t), c.r, c.g, c.b, 255 * (1 - t));
            }
            // the mark that stays a little
            DbSprite(3, cx, cy, std::max(5.0f, cw * 0.24f), c.r, c.g, c.b, 230 * (1 - dtime / 120000.0f));
        }
        return;
    }

    if ( dtime < 120000 )
    {
        if ( brf->VectorGfx[1] )
        {
            float v12 = brf->MapBlitEnd.Width();
            float v13 = brf->MapBlitEnd.Height();

            float a3a = v12 * (arg->posX / 256.0) + brf->MapBlitEnd.left;
            float a4a = v13 * (arg->posY / 256.0) + brf->MapBlitEnd.top;

            float v25;

            if ( dtime >= 30000 )
            {
                v25 = 0.1;
            }
            else
            {
                v25 = 1.0 - dtime / 30000.0;

                if ( v25 < 0.1 )
                    v25 = 0.1;
                else if ( v25 > 1.0 )
                    v25 = 1.0;
            }

            float a9 = ((v12 / (float)yw->_mapSize.x) / 2.0) * v25;
            float a10 = ((v13 / (float)yw->_mapSize.y) / 2.0) * v25;

            yw_RenderVector2D(yw, brf->VectorGfx[1]->GetSkelet(), a3a, a4a, 1.0, 0.0, 0.0, 1.0, a9, a10, yw->GetColor(own), NULL, NULL);
        }
    }
}

void yw_DebriefVhclCreate(NC_STACK_ypaworld *yw, TBriefengScreen *brf, World::History::VhclCreate *arg, int time, int stime)
{
    int dtime = time - stime;
    if ( DbHd() )
    {
        if ( dtime >= 0 && dtime < 45000 )
        {
            float cx = GFX::Engine.HudToPx(brf->MapBlitEnd.Width() * (arg->posX / 256.0f) + brf->MapBlitEnd.left, false);
            float cy = GFX::Engine.HudToPx(brf->MapBlitEnd.Height() * (arg->posY / 256.0f) + brf->MapBlitEnd.top, true);
            SDL_Color c = yw->GetColor(arg->owner);
            float t = dtime / 45000.0f;
            DbSprite(2, cx, cy, 2.0f + 2.0f * t, c.r, c.g, c.b, 200 * (1 - t));
        }
        return;
    }
    if ( dtime < 45000 )
    {
        if ( brf->VectorGfx[1] )
        {
            float v13 = brf->MapBlitEnd.Width();
            float v14 = brf->MapBlitEnd.Height();

            float a3a = v13 * (arg->posX / 256.0) + brf->MapBlitEnd.left;
            float a4a = v14 * (arg->posY / 256.0) + brf->MapBlitEnd.top;

            float v22 = dtime / 45000.0;

            if ( v22 > 1.0 )
                v22 = 1.0;
            else if ( v22 < 0.0 )
                v22 = 0.0;

            float a9 = ((v13 / (float)yw->_mapSize.x) / 8.0) * v22;
            float a10 = ((v14 / (float)yw->_mapSize.y) / 8.0) * v22;

            yw_RenderVector2D(yw, brf->VectorGfx[1]->GetSkelet(), a3a, a4a, 1.0, 0.0, 0.0, 1.0, a9, a10, yw->GetColor(arg->owner), NULL, NULL);
        }
    }
}

void yw_DebriefAddTechUpgrade(NC_STACK_ypaworld *yw, TBriefengScreen *brf, World::History::Upgrade *arg)
{
    if ( !yw->NetDebrief() || arg->owner == yw->_userOwnerIdWasInNetGame )
    {
        for (auto &u : brf->Upgrades)
        {
            if ( u.upgradeType == arg->upgradeType && u.lastVhcl == arg->lastVhcl && u.lastWeapon == arg->lastWeapon && u.lastBuild == arg->lastBuild)
                return;
        }

        {
            int w = arg->lastWeapon;
            if ( !w && arg->lastVhcl && arg->lastVhcl < (int)yw->_vhclProtos.size() )
                w = yw->_vhclProtos[arg->lastVhcl].weapon;
            ypa_log_out("DEBRIEF: upgrade type %d vhcl %d weapon %d bld %d owner %d (weapon energy %d, shield %d at the end)\n",
                        arg->upgradeType, arg->lastVhcl, arg->lastWeapon, arg->lastBuild, arg->owner,
                        (w > 0 && w < (int)yw->_debriefWeaponEnergy.size()) ? yw->_debriefWeaponEnergy[w] : -1,
                        (arg->lastVhcl && arg->lastVhcl < (int)yw->_debriefVhclShield.size()) ? yw->_debriefVhclShield[arg->lastVhcl] : -1);
        }

        //CHECKME if it needed to limit
        /*if ( brf->tp1_count >= 7 ) 
            brf->tp1_count = 6;*/
        
        brf->Upgrades.push_back(*arg);
    }
}

void yw_DebriefRenderSectorsOwners(NC_STACK_ypaworld *yw, TBriefengScreen *brf)
{
    if ( DbHd() )
    {
        // territory: tinted sectors in runs, with a brighter line where two owners meet
        const float x0 = GFX::Engine.HudToPx(brf->MapBlitEnd.left, false), y0 = GFX::Engine.HudToPx(brf->MapBlitEnd.top, true);
        const float cw = (GFX::Engine.HudToPx(brf->MapBlitEnd.right, false) - x0) / yw->_mapSize.x;
        const float ch = (GFX::Engine.HudToPx(brf->MapBlitEnd.bottom, true) - y0) / yw->_mapSize.y;
        const float th = std::max(0.5f, GFX::Engine.HudUnitPx());
        auto ownerAt = [&](int x, int y) -> int
        {
            if ( x < 0 || y < 0 || x >= yw->_mapSize.x || y >= yw->_mapSize.y || !yw->IsGamePlaySector({x, y}) )
                return 0;
            int ow = brf->OwnMap(x, y);
            return ow == 7 ? 0 : ow; // neutral, as 0 (black in the colour table: its cross did not show)
        };
        for (int y = 0; y < yw->_mapSize.y; y++)
        {
            for (int x = 0; x < yw->_mapSize.x; )
            {
                int o = ownerAt(x, y), e = x + 1;
                while ( e < yw->_mapSize.x && ownerAt(e, y) == o )
                    e++;
                if ( o )
                {
                    SDL_Color c = yw->GetColor(o);
                    GFX::Engine.HudFillRectPx(x0 + x * cw, y0 + y * ch, (e - x) * cw, ch, c.r, c.g, c.b, 46);
                }
                x = e;
            }
        }
        for (int y = 0; y < yw->_mapSize.y; y++)
        {
            for (int x = 0; x < yw->_mapSize.x; x++)
            {
                int o = ownerAt(x, y);
                if ( !o )
                    continue;
                SDL_Color c = yw->GetColor(o);
                if ( ownerAt(x - 1, y) != o ) GFX::Engine.HudFillRectPx(x0 + x * cw, y0 + y * ch, th, ch, c.r, c.g, c.b, 200);
                if ( ownerAt(x + 1, y) != o ) GFX::Engine.HudFillRectPx(x0 + (x + 1) * cw - th, y0 + y * ch, th, ch, c.r, c.g, c.b, 200);
                if ( ownerAt(x, y - 1) != o ) GFX::Engine.HudFillRectPx(x0 + x * cw, y0 + y * ch, cw, th, c.r, c.g, c.b, 200);
                if ( ownerAt(x, y + 1) != o ) GFX::Engine.HudFillRectPx(x0 + x * cw, y0 + (y + 1) * ch - th, cw, th, c.r, c.g, c.b, 200);
            }
        }
        return;
    }

    float v3 = brf->MapBlitEnd.Width() / (float)yw->_mapSize.x;
    float v4 = brf->MapBlitEnd.Height() / (float)yw->_mapSize.y;

    float v19 = v3 / 10.0;
    float v16 = v4 / 10.0;

    float v21 = brf->MapBlitEnd.top + v4 * 0.5;

    for (int yy = 0; yy < yw->_mapSize.y; yy++)
    {
        float v23 = brf->MapBlitEnd.left + v3 * 0.5;
        
        uint8_t *ownmap = brf->OwnMap.Line(yy);

        for (int xx = 0; xx < yw->_mapSize.x; xx++)
        {
            int owner = *ownmap;

            if ( owner != 0 )
            {
                if ( yw->IsGamePlaySector( {xx, yy} ) )
                {
                    Common::FLine arg198;
                    Common::FLine arg198_1;

                    arg198.x1 = v23 - v19;
                    arg198.y1 = v21;
                    arg198.x2 = v19 + v23;
                    arg198.y2 = v21;

                    arg198_1.x1 = v23;
                    arg198_1.y1 = v21 - v16;
                    arg198_1.x2 = v23;
                    arg198_1.y2 = v21 + v16;

                    GFX::Engine.raster_func217( yw->GetColor(owner) );
                    GFX::Engine.raster_func198(arg198);
                    GFX::Engine.raster_func198(arg198_1);
                }
            }

            v23 += v3;
            ownmap++;
        }

        v21 += v4;
    }
}


void ypaworld_func158__sub4__sub1__sub6__sub3__sub6(NC_STACK_ypaworld *yw, TBriefengScreen *brf)
{
    if ( DbHd() )
        return; // in the report panel

    int v14 = (yw->_screenSize.x / 2) * -0.934375;
    int v13 = (yw->_screenSize.x / 2) * 0.03125;
    int v16 = (yw->_screenSize.y / 2) * -0.9333333333333333;

    const std::string v7 = yw->GetLevelName(yw->_levelInfo);

    CmdStream cmdBuff;
    cmdBuff.reserve(264);

    FontUA::select_tileset(&cmdBuff, 16);
    FontUA::set_center_xpos(&cmdBuff, v14);
    FontUA::set_center_ypos(&cmdBuff, v16);

    FontUA::set_txtColor(&cmdBuff, yw->_iniColors[66].r, yw->_iniColors[66].g, yw->_iniColors[66].b);

    FontUA::FormateCenteredSkipableItem(yw->_guiTiles[16], &cmdBuff, v7, v13 - v14);

    FontUA::set_end(&cmdBuff);

    GFX::Engine.ProcessDrawSeq(cmdBuff);
}

void yw_DebriefKillsTitleLine(NC_STACK_ypaworld *yw, TBriefengScreen *brf, CmdStream *in, int a4)
{
    FontUA::set_txtColor(in, yw->_iniColors[67].r, yw->_iniColors[67].g, yw->_iniColors[67].b);
    FontUA::ColumnItem elms[3];

    elms[0].txt = Locale::Text::Advanced(Locale::ADV_KILLSFACTION);
    elms[0].spaceChar = 32;
    elms[0].prefixChar = 0;
    elms[0].postfixChar = 0;
    elms[0].width = a4 * 0.4;
    elms[0].flags = 36;
    elms[0].fontID = 15;

    elms[1].txt = Locale::Text::Advanced(Locale::ADV_KILLSBYPLAYER);
    elms[1].fontID = 15;
    elms[1].width = a4 * 0.3;
    elms[1].spaceChar = 32;
    elms[1].flags = 36;
    elms[1].prefixChar = 0;
    elms[1].postfixChar = 0;

    elms[2].txt = Locale::Text::Advanced(Locale::ADV_KILLSALL);
    elms[2].width = a4 * 0.3;
    elms[2].fontID = 15;
    elms[2].spaceChar = 32;
    elms[2].flags = 36;
    elms[2].prefixChar = 0;
    elms[2].postfixChar = 0;

    FormateColumnItem(yw, in, 3, elms);
}

int sub_4EF2A8(const void *a1, const void *a2)
{
    return ((debrif_t1 *)a2)->status - ((debrif_t1 *)a1)->status;
}


// debriefing: name of a coop player without one
static std::string CoopDefaultName(int p, const char *station)
{
    if ( !p )
        return station;
    return p == 1 ? std::string("Copilot") : fmt::sprintf("Copilot %d", p);
}

void yw_DebriefKillsScore(NC_STACK_ypaworld *yw, TBriefengScreen *brf, CmdStream *in, int a4)
{
    int a2 = 0;

    debrif_t1 v28[8];

    for (int i = 0; i < 8; i++)
    {
        if ( (1 << i) & yw->_levelInfo.OwnerMask )
        {
            v28[a2].owner = i;
            v28[a2].status = brf->StatsIngame[i].DestroyedUnits;
            a2++;
        }
    }

    qsort(v28, a2, sizeof(debrif_t1), sub_4EF2A8);


    for (int i = 0; i < a2; i++)
    {
        int clr_id;
        std::string who;

        switch ( v28[i].owner )
        {
        case 1:
            who = Locale::Text::Advanced(Locale::ADV_RESIST);
            clr_id = 1;
            break;

        case 2:
            who = Locale::Text::Advanced(Locale::ADV_SULG);
            clr_id = 2;
            break;

        case 3:
            who = Locale::Text::Advanced(Locale::ADV_MYKO);
            clr_id = 3;
            break;

        case 4:
            who = Locale::Text::Advanced(Locale::ADV_TAER);
            clr_id = 4;
            break;

        case 5:
            who = Locale::Text::Advanced(Locale::ADV_BLKSCT);
            clr_id = 5;
            break;

        case 6:
            who = Locale::Text::Advanced(Locale::ADV_GHOR);
            clr_id = 6;
            break;

        default:
            who = Locale::Text::Advanced(Locale::ADV_NEUTRAL);
            clr_id = 7;
            break;
        }

        FontUA::ColumnItem elms[3];

        FontUA::set_txtColor(in, yw->_iniColors[clr_id].r, yw->_iniColors[clr_id].g, yw->_iniColors[clr_id].b);

        elms[0].txt = who;
        elms[0].spaceChar = 32;
        elms[0].fontID = 15;
        elms[0].width = a4 * 0.4;
        elms[0].prefixChar = 0;
        elms[0].postfixChar = 0;
        elms[0].flags = 36;

        if ( yw->NetDebrief() || v28[i].owner == yw->_playerOwner )
            elms[1].txt = fmt::sprintf("%d", brf->StatsIngame[ v28[i].owner ].DestroyedByUser);
        else
            elms[1].txt = "-";
        elms[1].spaceChar = 32;
        elms[1].fontID = 15;
        elms[1].prefixChar = 0;
        elms[1].postfixChar = 0;
        elms[1].flags = 36;
        elms[1].width = a4 * 0.3;

        elms[2].txt = fmt::sprintf("%d", brf->StatsIngame[ v28[i].owner ].DestroyedUnits);
        elms[2].width = a4 * 0.3;
        elms[2].fontID = 15;
        elms[2].spaceChar = 32;
        elms[2].flags = 36;
        elms[2].prefixChar = 0;
        elms[2].postfixChar = 0;

        FormateColumnItem(yw, in, 3, elms);

        FontUA::next_line(in);

        // COOP campaign: the Resistance kills split by player
        if ( yw->_gameWasCoopCampaign && v28[i].owner == yw->_coopStationOwner )
        {
            for (int p = 0; p < yw->CoopShownPlayers(); p++)
            {
                elms[0].txt = "  " + (yw->_coopNames[p].empty() ? CoopDefaultName(p, "Station") : yw->_coopNames[p]);
                // as far as the replay has got: the first N player kills of the history
                int shown = yw->_coopKills[p];
                if ( !yw->_coopKillSeq.empty() )
                {
                    int replayed = brf->StatsIngame[yw->_coopStationOwner].DestroyedByUser;
                    shown = 0;
                    for (int k = 0; k < replayed && k < (int)yw->_coopKillSeq.size(); k++)
                        if ( yw->_coopKillSeq[k] == p )
                            shown++;
                }
                else if ( brf->StatsIngame[yw->_coopStationOwner].DestroyedByUser < yw->CoopKillsTotal() )
                    shown = 0; // no sequence (older station): show the total only at the end
                elms[1].txt = fmt::sprintf("%d", shown);
                elms[2].txt = "";
                FormateColumnItem(yw, in, 3, elms);
                FontUA::next_line(in);
            }
        }
    }
}

void yw_DebriefMPlayScoreTitle(NC_STACK_ypaworld *yw, CmdStream *in, int a4)
{
    FontUA::set_txtColor(in, yw->_iniColors[67].r, yw->_iniColors[67].g, yw->_iniColors[67].b);

    FontUA::ColumnItem elm;

    elm.txt = Locale::Text::Advanced(Locale::ADV_SCORE);
    elm.width = a4;
    elm.spaceChar = 32;
    elm.fontID = 15;
    elm.prefixChar = 0;
    elm.postfixChar = 0;
    elm.flags = 36;

    FormateColumnItem(yw, in, 1, &elm);
}

void yw_DebriefMPlayScore(NC_STACK_ypaworld *yw, TBriefengScreen *brf, CmdStream *in, int a4)
{
    if ( yw->NetDebrief() )
    {
        yw_DebriefMPlayScoreTitle(yw, in, a4);

        FontUA::next_line(in);

        debrif_t1 v32[8];
        int a2 = 0;

        for (int i = 0; i < 8; i++)
        {
            if ( (1 << i) & yw->_levelInfo.OwnerMask )
            {
                v32[a2].owner = i;
                v32[a2].status = brf->StatsIngame[i].Score;
                a2++;
            }
        }

        qsort(v32, a2, sizeof(debrif_t1), sub_4EF2A8);

        for (int i = 0; i < a2; i++)
        {
            int clr_id;
            std::string who;

            switch ( v32[i].owner )
            {
            case 1:
                who = Locale::Text::Advanced(Locale::ADV_RESIST);
                clr_id = 1;
                break;

            case 2:
                who = Locale::Text::Advanced(Locale::ADV_SULG);
                clr_id = 2;
                break;

            case 3:
                who = Locale::Text::Advanced(Locale::ADV_MYKO);
                clr_id = 3;
                break;

            case 4:
                who = Locale::Text::Advanced(Locale::ADV_TAER);
                clr_id = 4;
                break;

            case 5:
                who = Locale::Text::Advanced(Locale::ADV_BLKSCT);
                clr_id = 5;
                break;

            case 6:
                who = Locale::Text::Advanced(Locale::ADV_GHOR);
                clr_id = 6;
                break;

            default:
                who = Locale::Text::Advanced(Locale::ADV_NEUTRAL);
                clr_id = 7;
                break;
            }

            FontUA::set_txtColor(in, yw->_iniColors[clr_id].r, yw->_iniColors[clr_id].g, yw->_iniColors[clr_id].b);

            FontUA::ColumnItem a4a[2];

            a4a[0].txt = who;
            a4a[0].spaceChar = 32;
            a4a[0].fontID = 15;
            a4a[0].prefixChar = 0;
            a4a[0].postfixChar = 0;
            a4a[0].flags = 36;
            a4a[0].width = a4 * 0.5;

            a4a[1].txt = fmt::sprintf("%d", brf->StatsIngame[ v32[i].owner ].Score);
            a4a[1].width = a4 * 0.5;
            a4a[1].fontID = 15;
            a4a[1].spaceChar = 32;
            a4a[1].flags = 36;
            a4a[1].prefixChar = 0;
            a4a[1].postfixChar = 0;

            FormateColumnItem(yw, in, 2, a4a);

            FontUA::next_line(in);
        }
    }
    else
    {
        FontUA::set_txtColor(in, yw->_iniColors[67].r, yw->_iniColors[67].g, yw->_iniColors[67].b);

        FontUA::ColumnItem v35[2];

        v35[0].txt = Locale::Text::Advanced(Locale::ADV_SCOREMISSION);
        v35[0].spaceChar = 32;
        v35[0].prefixChar = 0;
        v35[0].postfixChar = 0;
        v35[0].width = a4 * 0.7;
        v35[0].fontID = 15;
        v35[0].flags = 36;

        v35[1].txt = fmt::sprintf("%d", brf->StatsIngame[yw->_playerOwner].Score);
        v35[1].fontID = 15;
        v35[1].spaceChar = 32;
        v35[1].prefixChar = 0;
        v35[1].width = a4 * 0.3;
        v35[1].postfixChar = 0;
        v35[1].flags = 36;

        FormateColumnItem(yw, in, 2, v35);

        FontUA::next_line(in);

        v35[0].txt = Locale::Text::Advanced(Locale::ADV_SCOREOVERALL);
        v35[0].flags = 36;
        v35[0].spaceChar = 32;
        v35[0].width = a4 * 0.7;
        v35[0].prefixChar = 0;
        v35[0].postfixChar = 0;
        v35[0].fontID = 15;

        

        v35[1].txt = fmt::sprintf("%d", brf->StatsIngame[yw->_playerOwner].Score + brf->StatsGlobal[yw->_playerOwner].Score);
        v35[1].fontID = 15;
        v35[1].spaceChar = 32;
        v35[1].postfixChar = 0;
        v35[1].width = a4 * 0.3;
        v35[1].prefixChar = 0;
        v35[1].flags = 36;

        FormateColumnItem(yw, in, 2, v35);

        FontUA::next_line(in);
    }
}

void yw_DebriefRenderTime(NC_STACK_ypaworld *yw, TBriefengScreen *brf, CmdStream *in, int a4)
{
    FontUA::set_txtColor(in, yw->_iniColors[67].r, yw->_iniColors[67].g, yw->_iniColors[67].b);

    if ( yw->NetDebrief() )
    {
        FontUA::ColumnItem v30[2];
        v30[0].txt = Locale::Text::Advanced(Locale::ADV_PLAYTIME);
        v30[0].spaceChar = 32;
        v30[0].prefixChar = 0;
        v30[0].postfixChar = 0;
        v30[0].width = a4 * 0.7;
        v30[0].flags = 36;
        v30[0].fontID = 15;

        int v12 = brf->LastFrameTimeStamp / 1024;

        v30[1].txt = fmt::sprintf("%02d:%02d:%02d", v12 / 60 / 60, v12 / 60 % 60, v12 % 60);
        v30[1].fontID = 15;
        v30[1].spaceChar = 32;
        v30[1].prefixChar = 0;
        v30[1].postfixChar = 0;
        v30[1].flags = 36;
        v30[1].width = a4 * 0.3;

        FormateColumnItem(yw, in, 2, v30);
    }
    else
    {

        FontUA::ColumnItem a4a[2];
        a4a[0].txt = Locale::Text::Advanced(Locale::ADV_MISSIONTIME);
        a4a[0].spaceChar = 32;
        a4a[0].prefixChar = 0;
        a4a[0].postfixChar = 0;
        a4a[0].width = a4 * 0.7;
        a4a[0].flags = 36;
        a4a[0].fontID = 15;

        int v19 = brf->LastFrameTimeStamp / 1024;

        a4a[1].txt = fmt::sprintf("%02d:%02d:%02d", v19 / 60 / 60, v19 / 60 % 60, v19 % 60);
        a4a[1].width = a4 * 0.3;
        a4a[1].fontID = 15;
        a4a[1].spaceChar = 32;
        a4a[1].prefixChar = 0;
        a4a[1].postfixChar = 0;
        a4a[1].flags = 36;

        FormateColumnItem(yw, in, 2, a4a);

        FontUA::next_line(in);

        a4a[0].txt = Locale::Text::Advanced(Locale::ADV_OVERALLTIME);
        a4a[0].flags = 36;
        a4a[0].spaceChar = 32;
        a4a[0].width = a4 * 0.7;
        a4a[0].prefixChar = 0;
        a4a[0].postfixChar = 0;
        a4a[0].fontID = 15;

        v19 = (brf->LastFrameTimeStamp + brf->StatsGlobal[yw->_playerOwner].ElapsedTime) / 1024;

        a4a[1].txt = fmt::sprintf("%02d:%02d:%02d", v19 / 60 / 60, v19 / 60 % 60, v19 % 60);
        a4a[1].fontID = 15;
        a4a[1].spaceChar = 32;
        a4a[1].width = a4 * 0.3;
        a4a[1].prefixChar = 0;
        a4a[1].postfixChar = 0;
        a4a[1].flags = 36;

        FormateColumnItem(yw, in, 2, a4a);
    }

    FontUA::next_line(in);
}

void yw_DebriefScoreTable(NC_STACK_ypaworld *yw, TBriefengScreen *brf, CmdStream *in)
{
    FontUA::select_tileset(in, 15);
    FontUA::set_center_xpos(in, ((yw->_screenSize.x / 2) * 0.15) );
    FontUA::set_center_ypos(in, ((yw->_screenSize.y / 2) * -0.821) );

    int v14 = (yw->_screenSize.x / 2) * 0.796875;

    yw_DebriefKillsTitleLine(yw, brf, in, v14);

    FontUA::next_line(in);

    yw_DebriefKillsScore(yw, brf, in, v14);

    FontUA::next_line(in);

    yw_DebriefMPlayScore(yw, brf, in, v14);

    FontUA::next_line(in);

    yw_DebriefRenderTime(yw, brf, in, v14);
}

// texts of an upgrade: what, of which unit or building, new value; icon = type icon (TYPE_NS) or -1. False: nothing to show
static bool yw_DebriefTechUpgradeTexts(NC_STACK_ypaworld *yw, const World::History::Upgrade &upg, std::string *what, std::string *name, std::string *value, int *icon, int *vhclOut = NULL)
{
    int lastWeapon = upg.lastWeapon;
    int lastVhcl   = upg.lastVhcl;
    int lastBuild  = upg.lastBuild;

    if ( lastVhcl == 0 && lastWeapon != 0 )
    {
        int i = 0;
        for (const World::TVhclProto &vhcl : yw->_vhclProtos)
        {
            if (vhcl.weapon == lastWeapon)
            {
                lastVhcl = i;
                break;
            }
            
            i++;
        }

        if ( !lastVhcl )
            return false;
    }

    if ( lastWeapon == 0 && lastVhcl != 0 )
    {
        lastWeapon = yw->_vhclProtos[ lastVhcl ].weapon;

        if ( lastWeapon == -1 )
            lastWeapon = 0;
    }

    World::TVhclProto *vhcl = NULL;
    World::TWeapProto *wpn  = NULL;
    World::TBuildingProto *bld = NULL;

    if ( lastVhcl && lastVhcl < (int32_t)yw->_vhclProtos.size() )
        vhcl = &yw->_vhclProtos.at(lastVhcl);

    if ( lastBuild && lastBuild < (int32_t)yw->_buildProtos.size() )
        bld = &yw->_buildProtos.at(lastBuild);

    if ( lastWeapon && lastWeapon < (int32_t)yw->_weaponProtos.size() )
        wpn = &yw->_weaponProtos.at(lastWeapon);

    std::string v13 = " ";
    std::string v14 = " ";
    std::string v33 = " ";

    if ( vhcl )
    {
        v33 = yw->GetVehicleName(*vhcl);
    }
    else if ( bld )
    {
        if ( yw->NetDebrief() )
            v33 = yw->GetBuildingName(*bld, true);
        else
            v33 = yw->GetBuildingName(*bld, false);
    }

    switch ( upg.upgradeType )
    {
    case World::UPGRADE_WEAPON:
        if ( wpn )
        {
            if ( vhcl )
            {
                v13 = Locale::Text::Advanced(Locale::ADV_WEAPONUPG);

                // (as it was when the level ended, see DeleteLevel)
                const int en = lastWeapon < (int)yw->_debriefWeaponEnergy.size() ? yw->_debriefWeaponEnergy[lastWeapon] : wpn->energy;
                if ( vhcl->num_weapons > 1 )
                    v14 = fmt::sprintf("(%d x%d)", en / 100, vhcl->num_weapons);
                else
                    v14 = fmt::sprintf("(%d)", en / 100);
            }
        }
        break;

    case World::UPGRADE_ARMOR:
        if ( vhcl )
        {
            v13 = Locale::Text::Advanced(Locale::ADV_ARMORUPG);

            v14 = fmt::sprintf("(%d%%)", lastVhcl < (int)yw->_debriefVhclShield.size() ? yw->_debriefVhclShield[lastVhcl] : vhcl->shield);
        }
        break;

    case World::UPGRADE_VEHICLE:
        if ( vhcl )
        {
            v13 = Locale::Text::Advanced(Locale::ADV_NEWVEHICLE);
        }
        break;

    case World::UPGRADE_BUILDING:
        if ( bld )
        {
            v13 = Locale::Text::Advanced(Locale::ADV_NEWBUILDING);
        }
        break;

    case World::UPGRADE_RADARE:
        if ( vhcl )
        {
            v13 = Locale::Text::Advanced(Locale::ADV_RADARUPG);
        }
        break;

    case World::UPGRADE_BLDVHCL:
        if ( vhcl )
        {
            if ( bld )
            {
                if ( yw->NetDebrief() )
                    v14 = yw->GetBuildingName(*bld, true);
                else
                    v14 = yw->GetBuildingName(*bld, false);

                v13 = Locale::Text::Advanced(Locale::ADV_COMBINEDUPG);
            }
        }
        break;

    case World::UPGRADE_GENERIC:
        v13 = Locale::Text::Advanced(Locale::ADV_GENERICUPG);
        break;

    default:
        break;
    }

    *what = v13;
    *name = v33;
    *value = v14;
    *icon = vhcl ? vhcl->type_icon : (bld ? bld->TypeIcon : -1);
    if ( vhclOut )
        *vhclOut = vhcl ? lastVhcl : 0;
    return true;
}

// COOP 27-11 (Remastered): a weapon upgrade of a host station's turrets (Dreilandereck: weapon 87 of gun 149,
// whose script name is «Zermalmer» and icon a debug «?») = «Gun Turret» with the turret icon, as the Resistance's
static bool yw_DebriefStationGun(NC_STACK_ypaworld *yw, int gunVhcl, std::string *name, int *icon)
{
    if ( gunVhcl <= 0 )
        return false;
    for (World::TVhclProto &robo : yw->_vhclProtos)
    {
        if ( !robo.RoboProto )
            continue;
        for (const World::TRoboGun &g : robo.RoboProto->guns)
            if ( g.robo_gun_type == gunVhcl )
            {
                // as the Resistance's guns in the original (vehicles 90-93: «Gun Turret», icon R; 27-11)
                *name = Locale::Text::VehicleName(90, "Gun Turret");
                *icon = 'R';
                return true;
            }
    }
    return false;
}

void yw_DebriefTechUpgradeLine(NC_STACK_ypaworld *yw, TBriefengScreen *brf, const World::History::Upgrade &upg, CmdStream *in, int a5)
{
    std::string v13, v33, v14;
    int icon;
    if ( !yw_DebriefTechUpgradeTexts(yw, upg, &v13, &v33, &v14, &icon) )
        return;

    FontUA::ColumnItem elm[3];

    elm[0].txt = v13;
    elm[0].spaceChar = 32;
    elm[0].flags = 36;
    elm[0].prefixChar = 0;
    elm[0].postfixChar = 0;
    elm[0].width = a5 * 0.48;
    elm[0].fontID = 15;

    elm[1].flags = 36;
    elm[1].fontID = 15;
    elm[1].spaceChar = 32;
    elm[1].prefixChar = 0;
    elm[1].postfixChar = 0;
    elm[1].txt = v33;
    elm[1].width = a5 * 0.3;

    elm[2].flags = 36;
    elm[2].fontID = 15;
    elm[2].spaceChar = 32;
    elm[2].prefixChar = 0;
    elm[2].postfixChar = 0;
    elm[2].width = a5 * 0.22;
    elm[2].txt = v14;

    FontUA::FormateColumnItem(yw, in, 3, elm);

    FontUA::next_line(in);
}

void yw_DebriefTechUpgradesTable(NC_STACK_ypaworld *yw, TBriefengScreen *brf, CmdStream *in)
{
    FontUA::select_tileset(in, 15);
    FontUA::set_center_xpos(in, ((yw->_screenSize.x / 2) * -0.9875) );
    FontUA::set_center_ypos(in, ((yw->_screenSize.y / 2) * 0.35) );

    FontUA::set_txtColor(in, yw->_iniColors[67].r, yw->_iniColors[67].g, yw->_iniColors[67].b);

    for ( const auto &upg : brf->Upgrades )
        yw_DebriefTechUpgradeLine(yw, brf, upg, in,  (yw->_screenSize.x / 2) * 0.984375 );
}

// COOP (Remastered): territory of each side along the mission, for the graph of the report panel
struct TDbChart
{
    uint32_t total = 0;
    int sectors = 0;
    std::vector<std::array<uint16_t, 8>> cols;
    struct TKill { uint32_t t; int victim, killer; bool gives = false; }; // gives: its death handed the sectors over
    std::vector<TKill> kills; // host stations destroyed (who killed whom)
};
static TDbChart s_dbChart;
static const int DB_CHART_COLS = 128;

static void DbChartReset()
{
    s_dbChart = TDbChart();
}

static void DbChartBuild(NC_STACK_ypaworld *yw, TBriefengScreen *brf)
{
    struct TEv { uint32_t t; int x, y, owner; };
    std::vector<TEv> evs;
    uint32_t stamp = 0;
    {
        auto reader = yw->_history.GetReader();
        World::History::Instance decoders;
        bool run = true;
        while ( run && !reader.Eof() )
        {
            World::History::Record *d = decoders[ reader.ReadU8() ];
            if ( !d )
                break;
            World::History::FillDecoderBStrm(d, &reader);
            switch ( d->type )
            {
            case World::History::TYPE_FRAME:
                stamp = std::max(stamp, static_cast<World::History::Frame *>(d)->TimeStamp);
                break;
            case World::History::TYPE_CONQ:
            {
                World::History::Conq *c = static_cast<World::History::Conq *>(d);
                evs.push_back({stamp, c->secX, c->secY, c->owner});
                break;
            }
            case World::History::TYPE_VHCLKILL:
            {
                World::History::VhclKill *k = static_cast<World::History::VhclKill *>(d);
                int victim = k->owners & 7, killer = (k->owners >> 3) & 7;
                if ( (k->vp & 0x8000) && victim != killer )
                    s_dbChart.kills.push_back({stamp, victim, killer});
                break;
            }
            case World::History::TYPE_VHCLCREATE:
            case World::History::TYPE_POWERST:
            case World::History::TYPE_UPGRADE:
                break;
            default:
                run = false;
                break;
            }
        }
    }

    s_dbChart.total = std::max((uint32_t)1, stamp);
    Common::PlaneBytes own = yw->_lvlPrimevalOwnMap;
    std::array<uint16_t, 8> counts;
    counts.fill(0);
    for (int y = 0; y < yw->_mapSize.y; y++)
        for (int x = 0; x < yw->_mapSize.x; x++)
            if ( yw->IsGamePlaySector({x, y}) )
            {
                counts[own(x, y) & 7]++;
                s_dbChart.sectors++;
            }

    s_dbChart.cols.resize(DB_CHART_COLS);
    size_t ev = 0;
    for (int i = 0; i < DB_CHART_COLS; i++)
    {
        uint32_t until = (uint64_t)s_dbChart.total * (i + 1) / DB_CHART_COLS;
        for ( ; ev < evs.size() && evs[ev].t <= until; ev++)
        {
            const TEv &e = evs[ev];
            if ( !yw->IsGamePlaySector({e.x, e.y}) )
                continue;
            counts[own(e.x, e.y) & 7]--;
            own(e.x, e.y) = e.owner;
            counts[e.owner & 7]++;
        }
        s_dbChart.cols[i] = counts;
    }

    // COOP 27-11 (Rocket Hill: two Resistance stations killed one after the other, both marks on top of
    // each other): the sectors only go over when the side's last station dies (ypaworld_func177). The kill that
    // did it is the one after which the victim's band falls to a quarter or less within ~3 columns; of two such
    // kills of the same side that close together, the later one.
    auto colOf = [](uint32_t t) { return std::min(DB_CHART_COLS - 1, (int)((uint64_t)t * DB_CHART_COLS / s_dbChart.total)); };
    for (auto &k : s_dbChart.kills)
    {
        const int ki = colOf(k.t);
        const int before = s_dbChart.cols[std::max(0, ki - 1)][k.victim];
        const int after = s_dbChart.cols[std::min(DB_CHART_COLS - 1, ki + 3)][k.victim];
        k.gives = before > 0 && after * 4 <= before;
    }
    for (size_t a = 0; a < s_dbChart.kills.size(); a++)
        for (size_t b = a + 1; b < s_dbChart.kills.size(); b++)
        {
            auto &ka = s_dbChart.kills[a];
            const auto &kb = s_dbChart.kills[b];
            if ( ka.gives && kb.gives && ka.victim == kb.victim && kb.t >= ka.t && colOf(kb.t) - colOf(ka.t) <= 4 )
                ka.gives = false;
        }
}

// the sector of a power station or an upgrade: a ring that opens
static void DbPing(NC_STACK_ypaworld *yw, TBriefengScreen *brf, int sx, int sy, int dtime, uint8_t r, uint8_t g, uint8_t b)
{
    if ( dtime < 0 || dtime >= 60000 )
        return;
    const float x0 = GFX::Engine.HudToPx(brf->MapBlitEnd.left, false), y0 = GFX::Engine.HudToPx(brf->MapBlitEnd.top, true);
    const float cw = (GFX::Engine.HudToPx(brf->MapBlitEnd.right, false) - x0) / yw->_mapSize.x;
    const float ch = (GFX::Engine.HudToPx(brf->MapBlitEnd.bottom, true) - y0) / yw->_mapSize.y;
    float t = dtime / 60000.0f;
    float cx = x0 + (sx + 0.5f) * cw, cy = y0 + (sy + 0.5f) * ch;
    DbSprite(0, cx, cy, std::max(16.0f, cw * 1.6f) * (0.4f + t), r, g, b, 255 * (1 - t));
    DbSprite(1, cx, cy, std::max(14.0f, cw * 1.2f), r, g, b, 170 * (1 - t));
}

// text at x (align 0 left, 1 centre, 2 right), top at y; returns its width
static float DbText(const std::string &str, float x, float y, SDL_Color c, float scale, int align, float A)
{
    if ( str.empty() )
        return 0;
    GFX::Engine.ShellTextScale = scale;
    float kx = 1, ky = 1;
    SDL_Surface *img = GFX::Engine.HudTextImage(str, c.r, c.g, c.b, &kx, &ky);
    GFX::Engine.ShellTextScale = 1.0f;
    if ( !img )
        return 0;
    float w = img->w / kx, h = img->h / ky;
    if ( align == 1 )
        x -= w / 2;
    else if ( align == 2 )
        x -= w;
    GFX::Engine.HudImagePxTint(img, x, y, w, h, 255, 255, 255, (uint8_t)(255 * A));
    return w;
}

static std::string DbTime(uint32_t ms)
{
    int v = ms / 1024;
    return fmt::sprintf("%02d:%02d:%02d", v / 60 / 60, v / 60 % 60, v % 60);
}

static std::string DbNoColon(std::string s)
{
    while ( !s.empty() && (s.back() == ':' || s.back() == ' ') )
        s.pop_back();
    return s;
}

static const SDL_Color DB_TITLE = {214, 238, 242, 255}, DB_LABEL = {128, 176, 186, 255}, DB_VALUE = {238, 248, 248, 255}, DB_ACCENT = {96, 214, 232, 255};

static void DbSectionTitle(const std::string &txt, float x, float y, float w, float A)
{
    DbText(txt, x, y, DB_ACCENT, 0.72f, 0, A);
    GFX::Engine.HudFillRectPx(x, y + 11.5f, w, std::max(0.5f, GFX::Engine.HudUnitPx()), DB_ACCENT.r, DB_ACCENT.g, DB_ACCENT.b, 60 * A);
}

static std::string DbOwnerName(int owner)
{
    switch ( owner )
    {
    case 1: return Locale::Text::Advanced(Locale::ADV_RESIST);
    case 2: return Locale::Text::Advanced(Locale::ADV_SULG);
    case 3: return Locale::Text::Advanced(Locale::ADV_MYKO);
    case 4: return Locale::Text::Advanced(Locale::ADV_TAER);
    case 5: return Locale::Text::Advanced(Locale::ADV_BLKSCT);
    case 6: return Locale::Text::Advanced(Locale::ADV_GHOR);
    default: return Locale::Text::Advanced(Locale::ADV_NEUTRAL);
    }
}

// the two cards, forces, graph of the territory and technology, on top of the 2D layer
static void DbDrawPanels(NC_STACK_ypaworld *yw, TBriefengScreen *brf, uint32_t dtime)
{
    const bool running = brf->Stage == TBriefengScreen::STAGE_PLAYER_RN;
    const float A = running ? std::min(1.0f, dtime / 60.0f / 350.0f) : 1.0f; // the replay runs 60 times as fast
    const float px = std::max(0.5f, GFX::Engine.HudUnitPx());
    const int me = yw->NetDebrief() ? yw->_userOwnerIdWasInNetGame : yw->_playerOwner;

    // ---- right panel
    const float PX = 366, PY = 42, PW = 258, PH = 397;
    // its dark glass is in the background picture (made by our asset scripts)
    const float x = PX + 6, W = PW - 12;
    float y = PY + 4;

    DbText(yw->NetDebrief() ? "MISSION REPORT" : "MISSION COMPLETE", x, y, DB_ACCENT, 0.72f, 0, A);
    y += 11;
    DbText(yw->GetLevelName(yw->_levelInfo), x, y, DB_TITLE, 1.15f, 0, A);
    y += 21;

    // cards
    const float cardW = (W - 6) / 2, cardH = 42;
    const uint32_t shown = running ? std::min(brf->LastFrameTimeStamp, s_dbChart.total ? s_dbChart.total : brf->LastFrameTimeStamp) : brf->LastFrameTimeStamp;
    for (int i = 0; i < 2; i++)
    {
        float cx = x + i * (cardW + 6);
        GFX::Engine.HudFillRectPx(cx, y, cardW, cardH, DB_ACCENT.r, DB_ACCENT.g, DB_ACCENT.b, 22 * A);
        GFX::Engine.HudFillRectPx(cx, y, std::max(1.0f, 1.5f * px), cardH, DB_ACCENT.r, DB_ACCENT.g, DB_ACCENT.b, 180 * A);
        if ( i == 0 )
        {
            int score = brf->StatsIngame[me].Score;
            DbText("SCORE", cx + 6, y + 3, DB_LABEL, 0.68f, 0, A);
            DbText(fmt::sprintf("%d", score), cx + 6, y + 12, DB_VALUE, 1.35f, 0, A);
            if ( !yw->NetDebrief() )
                DbText(fmt::sprintf("Overall %d", score + brf->StatsGlobal[me].Score), cx + cardW - 4, y + 3, DB_LABEL, 0.62f, 2, A);
        }
        else
        {
            DbText("TIME", cx + 6, y + 3, DB_LABEL, 0.68f, 0, A);
            DbText(DbTime(shown), cx + 6, y + 12, DB_VALUE, 1.35f, 0, A);
            if ( !yw->NetDebrief() )
                DbText("Overall " + DbTime(shown + brf->StatsGlobal[me].ElapsedTime), cx + cardW - 4, y + 3, DB_LABEL, 0.62f, 2, A);
        }
    }
    y += cardH + 4;

    // what was taken
    {
        const World::TPlayerStatus &st = brf->StatsIngame[me];
        const std::string lab[3] = {"Sectors taken", "Power stations", "Upgrades"};
        const int val[3] = {st.SectorsTaked, st.Power, st.Upgrades};
        for (int i = 0; i < 3; i++)
        {
            float sx = x + W * i / 3;
            float lw = DbText(lab[i], sx + (i ? 4 : 0), y + 1, DB_LABEL, 0.62f, 0, A);
            DbText(fmt::sprintf("%d", val[i]), sx + (i ? 4 : 0) + lw + 4, y + 1, DB_VALUE, 0.62f, 0, A);
        }
    }
    y += 16;

    // forces
    DbSectionTitle("KILLS", x, y, W, A);
    DbText("Total", x + W, y, DB_LABEL, 0.62f, 2, A);
    y += 15;
    struct TRow { int owner, kills; };
    std::vector<TRow> rows;
    int maxKills = 1;
    for (int i = 0; i < 8; i++)
        if ( (1 << i) & yw->_levelInfo.OwnerMask )
        {
            rows.push_back({i, brf->StatsIngame[i].DestroyedUnits});
            maxKills = std::max(maxKills, brf->StatsIngame[i].DestroyedUnits);
        }
    std::stable_sort(rows.begin(), rows.end(), [](const TRow &a, const TRow &b) { return a.kills > b.kills; });

    const float rowH = 15, barX = x + 112, barW = W - 112 - 30;
    auto bar = [&](float ry, float h, float frac, SDL_Color c, float alpha)
    {
        GFX::Engine.HudFillRectPx(barX, ry, barW, h, 255, 255, 255, 12 * A);
        GFX::Engine.HudFillRectPx(barX, ry, barW * std::min(1.0f, frac), h, c.r, c.g, c.b, alpha * A);
    };
    for (const TRow &r : rows)
    {
        SDL_Color c = yw->GetColor(r.owner);
        // the colours of the sides are for lines: lighter for the text
        SDL_Color tc = {(uint8_t)(c.r + (255 - c.r) * 0.35f), (uint8_t)(c.g + (255 - c.g) * 0.35f), (uint8_t)(c.b + (255 - c.b) * 0.35f), 255};
        if ( SDL_Surface *ico = GFX::Engine.HdTile(26 + 256, 128 + r.owner) )
            GFX::Engine.HudImagePxTint(ico, x, y - 0.5f, 14, 14, 255, 255, 255, 255 * A);
        DbText(DbOwnerName(r.owner), x + 17, y + 1, tc, 0.82f, 0, A);
        bar(y + 3, 7, (float)r.kills / maxKills, c, 225);
        DbText(fmt::sprintf("%d", r.kills), x + W, y + 1, DB_VALUE, 0.82f, 2, A);
        y += rowH;

        if ( r.owner == me && !yw->NetDebrief() )
        {
            if ( yw->_gameWasCoopCampaign )
            {
                // each player, counting up as the replay goes (the first N player kills of the history)
                const int replayed = brf->StatsIngame[yw->_coopStationOwner].DestroyedByUser;
                for (int p = 0; p < yw->CoopShownPlayers(); p++)
                {
                    int n = yw->_coopKills[p];
                    if ( !yw->_coopKillSeq.empty() )
                    {
                        n = 0;
                        for (int k = 0; k < replayed && k < (int)yw->_coopKillSeq.size(); k++)
                            if ( yw->_coopKillSeq[k] == p )
                                n++;
                    }
                    else if ( replayed < yw->CoopKillsTotal() )
                        n = 0;
                    const SDL_Color pc = NC_STACK_ypaworld::CoopPlayerColor(p);
                    DbText(yw->_coopNames[p].empty() ? CoopDefaultName(p, "Host") : yw->_coopNames[p], x + 25, y + 0.5f, DB_LABEL, 0.74f, 0, A);
                    bar(y + 3.5f, 5, (float)n / maxKills, pc, 235);
                    DbText(fmt::sprintf("%d", n), x + W, y + 0.5f, pc, 0.74f, 2, A);
                    y += 13;
                }
            }
            else
            {
                int n = brf->StatsIngame[me].DestroyedByUser;
                DbText("You", x + 25, y + 0.5f, DB_LABEL, 0.74f, 0, A);
                bar(y + 3.5f, 5, (float)n / maxKills, SDL_Color{110, 214, 255, 255}, 235);
                DbText(fmt::sprintf("%d", n), x + W, y + 0.5f, SDL_Color{110, 214, 255, 255}, 0.74f, 2, A);
                y += 13;
            }
        }
    }

    // territory along the mission, at the bottom of the panel
    y += 6;
    const float chBottom = PY + PH - 16;
    const float chH = std::max(80.0f, std::min(170.0f, chBottom - (y + 18))), chY = chBottom - chH;
    float tiY = chY - 18;
    DbSectionTitle("TERRITORY", x, tiY, W, A);
    if ( !s_dbChart.cols.empty() && s_dbChart.sectors > 0 )
    {
        const int total = s_dbChart.sectors;
        const float colW = W / DB_CHART_COLS;
        // up to where the replay has got
        int upto = DB_CHART_COLS;
        if ( running )
            upto = std::min(DB_CHART_COLS, (int)((uint64_t)dtime * DB_CHART_COLS / s_dbChart.total) + 1);

        GFX::Engine.HudFillRectPx(x, chY, W, chH, 255, 255, 255, 10 * A);
        static const int order[6] = {1, 2, 3, 4, 5, 6}; // the Resistance from below, the neutral on top
        // y of the bottom of side o in column i (the sides stacked in that order)
        auto bandY = [&](int i, int o, float *h) -> float
        {
            const auto &col = s_dbChart.cols[std::max(0, std::min(DB_CHART_COLS - 1, i))];
            float yy = chY + chH;
            for (int q : order)
            {
                float hq = col[q] > 0 ? chH * col[q] / total : 0;
                if ( q == o )
                {
                    *h = hq;
                    return yy;
                }
                yy -= hq;
            }
            *h = 0;
            return yy;
        };
        for (int i = 0; i < upto; i++)
        {
            const auto &col = s_dbChart.cols[i];
            // whole pixels, opaque (the overlap of 200-alpha columns made vertical stripes)
            const float c0 = floorf(x + i * colW + 0.5f), c1 = floorf(x + (i + 1) * colW + 0.5f);
            float yy = chY + chH;
            for (int o : order)
            {
                int n = col[o];
                if ( n <= 0 )
                    continue;
                float h = chH * n / total;
                SDL_Color c = yw->GetColor(o);
                GFX::Engine.HudFillRectPx(c0, yy - h, std::max(1.0f, c1 - c0), h, c.r * 0.85f, c.g * 0.85f, c.b * 0.85f, 255 * A);
                yy -= h;
            }
        }
        // who killed whom, where the victim's band ends (26-11): a line across its last height and,
        // on it, the killer's emblem and the victim's one with a cross
        // COOP 27-11: the big mark only for the kill that handed the sectors over; a station of a side that
        // still had another one: a short tick on top of its band and its emblem with the cross, small and dim,
        // not over a big mark (they were stepping on each other)
        const float isz = 11;
        struct TBig { const TDbChart::TKill *k; float kx, top, vh, ix, iy; };
        std::vector<TBig> bigs;
        auto shown = [&](const TDbChart::TKill &k) { return !running || (uint64_t)k.t * DB_CHART_COLS <= (uint64_t)upto * s_dbChart.total; };
        auto colOfKill = [&](const TDbChart::TKill &k) { return std::min(DB_CHART_COLS - 1, (int)((uint64_t)k.t * DB_CHART_COLS / s_dbChart.total)); };
        auto hits = [](float ax, float ay, float aw, float ah, float bx, float by, float bw, float bh)
        {
            return ax < bx + bw && ax + aw > bx && ay < by + bh && ay + ah > by;
        };
        const float bw = 2 * isz + 3, bh = isz + 2; // the black box of a big mark
        for (const auto &k : s_dbChart.kills)
        {
            if ( !k.gives || !shown(k) )
                continue;
            float vh;
            const float vy = bandY(colOfKill(k) - 1, k.victim, &vh); // the column before the death
            if ( vh < 1 )
                continue;
            TBig g{&k, x + colOfKill(k) * colW, vy - vh, vh, 0, 0};
            g.ix = std::max(x, std::min(x + W - 2 * isz - 1, g.kx - isz - 0.5f));
            g.iy = std::max(chY, std::min(chY + chH - isz, vy - vh / 2 - isz / 2));
            // two sides finished off close together: the later box steps aside, down or up, off the earlier ones
            for (int tries = 0; tries < 6; tries++)
            {
                bool clash = false;
                for (const TBig &o : bigs)
                    clash |= hits(g.ix - 1, g.iy - 1, bw, bh, o.ix - 1, o.iy - 1, bw, bh);
                if ( !clash )
                    break;
                const float step = (tries / 2 + 1) * (bh + 1) * ((tries & 1) ? -1 : 1);
                g.iy = std::max(chY, std::min(chY + chH - isz, vy - vh / 2 - isz / 2 + step));
            }
            bigs.push_back(g);
        }
        // the others: a short tick on top of the band and the victim's emblem with the cross, small and dim
        for (const auto &k : s_dbChart.kills)
        {
            if ( k.gives || !shown(k) )
                continue;
            const int ki = colOfKill(k);
            float vh;
            const float vy = bandY(ki - 1, k.victim, &vh);
            if ( vh < 1 )
                continue;
            const float kx = x + ki * colW, top = vy - vh;
            GFX::Engine.HudFillRectPx(kx - 0.5f * px, top, std::max(1.0f, px), std::min(vh, 5.0f), 255, 255, 255, 170 * A);
            const float ssz = 8;
            const float sx = std::max(x, std::min(x + W - ssz, kx - ssz / 2));
            const float sy = std::max(chY, std::min(chY + chH - ssz, top + 6));
            bool clash = false;
            for (const TBig &o : bigs) // close to a big mark: only the tick (squeezed in between it looked a mess)
                clash |= hits(sx, sy, ssz, ssz, o.ix - 1 - 2 * ssz, o.iy - 1 - 2 * ssz, bw + 4 * ssz, bh + 4 * ssz);
            if ( clash )
                continue;
            if ( SDL_Surface *ico = GFX::Engine.HdTile(26 + 256, 128 + k.victim) )
                GFX::Engine.HudImagePxTint(ico, sx, sy, ssz, ssz, 255, 255, 255, 150 * A);
            DbText("x", sx + ssz / 2, sy - 2.5f, SDL_Color{255, 70, 60, 255}, 0.75f, 1, 0.6f * A);
        }
        for (const TBig &g : bigs)
        {
            const auto &k = *g.k;
            GFX::Engine.HudFillRectPx(g.kx - 0.5f * px, g.top, std::max(1.0f, px), g.vh, 255, 255, 255, 200 * A);
            GFX::Engine.HudFillRectPx(g.ix - 1, g.iy - 1, bw, bh, 0, 0, 0, 170 * A);
            if ( SDL_Surface *ico = GFX::Engine.HdTile(26 + 256, 128 + k.killer) )
                GFX::Engine.HudImagePxTint(ico, g.ix, g.iy, isz, isz, 255, 255, 255, 255 * A);
            if ( SDL_Surface *ico = GFX::Engine.HdTile(26 + 256, 128 + k.victim) )
                GFX::Engine.HudImagePxTint(ico, g.ix + isz + 1, g.iy, isz, isz, 255, 255, 255, 255 * A);
            DbText("x", g.ix + isz + 1 + isz / 2, g.iy - 2.5f, SDL_Color{255, 70, 60, 255}, 1.0f, 1, A);
        }
        // grid at 25, 50, 75 % and the replay's head
        for (int g = 1; g < 4; g++)
            GFX::Engine.HudFillRectPx(x, chY + chH * g / 4, W, px, 0, 0, 0, 90 * A);
        if ( running )
            GFX::Engine.HudFillRectPx(x + std::min(upto, DB_CHART_COLS) * colW - px, chY, std::max(1.0f, 1.2f * px), chH, 255, 255, 255, 230 * A);

        const auto &last = s_dbChart.cols[std::max(0, upto - 1)];
        DbText(fmt::sprintf("%d%%", (int)(100.0f * last[me & 7] / total + 0.5f)), x + W, tiY, DB_VALUE, 0.72f, 2, A);
        DbText("00:00", x, chY + chH + 2, DB_LABEL, 0.6f, 0, A);
        DbText(DbTime(s_dbChart.total), x + W, chY + chH + 2, DB_LABEL, 0.6f, 2, A);
    }

    // ---- technology, panel under the map
    const float TX = 22, TY = 325;
    // its dark glass is in the background picture, it follows the pipe (made by our asset scripts)
    const float tx = TX + 6, tw = 287 - TX - 13;
    DbSectionTitle("TECHNOLOGY", tx, TY + 3, tw, A);
    float ty = TY + 18;
    std::vector<std::array<std::string, 3>> lines;
    std::vector<int> icons;
    for (const auto &upg : brf->Upgrades)
    {
        std::string a, b, c;
        int icon, gunVhcl = 0;
        if ( yw_DebriefTechUpgradeTexts(yw, upg, &a, &b, &c, &icon, &gunVhcl) )
        {
            if ( upg.upgradeType == World::UPGRADE_WEAPON )
                yw_DebriefStationGun(yw, gunVhcl, &b, &icon);
            lines.push_back({DbNoColon(a), b, c});
            icons.push_back(icon);
        }
    }
    if ( lines.empty() )
        DbText(running ? "..." : "No new technology", tx, ty, DB_LABEL, 0.8f, 0, A);
    const float tRow = 15;
    const int perCol = 7;
    const bool twoCols = lines.size() > (size_t)perCol;
    for (size_t i = 0; i < lines.size() && i < (size_t)(twoCols ? 2 * perCol : perCol); i++)
    {
        float cx = tx + (twoCols && (int)i >= perCol ? tw / 2 + 2 : 0);
        float cw = twoCols ? tw / 2 - 2 : tw;
        float ry = ty + ((int)i % perCol) * tRow;
        if ( i % 2 == 0 && !twoCols )
            GFX::Engine.HudFillRectPx(cx - 2, ry - 1, cw + 4, tRow, 255, 255, 255, 7 * A);
        if ( icons[i] >= 0 )
            if ( SDL_Surface *ico = GFX::Engine.HdTile(28, icons[i]) )
                GFX::Engine.HudImagePxTint(ico, cx, ry, 15, 12, 255, 255, 255, 255 * A);
        if ( twoCols )
        {
            DbText(lines[i][1], cx + 18, ry + 0.5f, DB_VALUE, 0.74f, 0, A);
            DbText(lines[i][2], cx + cw, ry + 0.5f, DB_ACCENT, 0.74f, 2, A);
        }
        else
        {
            DbText(lines[i][0], cx + 18, ry + 0.5f, DB_LABEL, 0.78f, 0, A);
            DbText(lines[i][1], cx + 148, ry + 0.5f, DB_VALUE, 0.78f, 0, A);
            DbText(lines[i][2], cx + cw, ry + 0.5f, DB_ACCENT, 0.78f, 2, A);
        }
    }
}

void yw_DebriefRunDebrief(NC_STACK_ypaworld *yw, TInputState *struc, TBriefengScreen *brf)
{
    if ( DbHd() && s_dbChart.cols.empty() )
        DbChartBuild(yw, brf);

    CmdStream cmdbuf;
    cmdbuf.reserve(2048);
    
    uint32_t dtime = brf->CurrTime - brf->StartTime;

    yw_DebriefRenderSectorsOwners(yw, brf);

    if ( !DbHd() )
    {
        yw_DebriefScoreTable(yw, brf, &cmdbuf);
        yw_DebriefTechUpgradesTable(yw, brf, &cmdbuf);
    }

    FontUA::set_end(&cmdbuf);

    uint32_t lastFrameTimeStamp = 0;

    GFX::Engine.ProcessDrawSeq(cmdbuf);

    int v26 = 0;
    
    

    if ( brf->Stage == TBriefengScreen::STAGE_PLAYER_RN )
    {
        bool readLoop = true;
        auto reader = yw->_history.GetReader();
        
        World::History::Instance HistDecoders;

        while (readLoop && !reader.Eof())
        {
            World::History::Record *decoder = HistDecoders[ reader.ReadU8() ];
            if (decoder)
            {
                World::History::FillDecoderBStrm(decoder, &reader);
                
                switch(decoder->type)
                {
                case World::History::TYPE_FRAME:
                {
                    World::History::Frame *frm = static_cast<World::History::Frame *>(decoder);
                    
                    lastFrameTimeStamp = frm->TimeStamp;

                    if ( lastFrameTimeStamp >= brf->LastFrameTimeStamp )
                        brf->LastFrameTimeStamp = lastFrameTimeStamp;

                    if ( lastFrameTimeStamp >= dtime )
                    {
                        v26 = 1;
                        readLoop = false;
                    }
                }
                break;

                case World::History::TYPE_CONQ:
                    yw_DebriefConqSector(yw, brf, static_cast<World::History::Conq *>(decoder), dtime, lastFrameTimeStamp);
                    break;

                case World::History::TYPE_VHCLKILL:
                    yw_DebriefVhclKill(yw, brf, static_cast<World::History::VhclKill *>(decoder), dtime, lastFrameTimeStamp);
                    break;

                case World::History::TYPE_VHCLCREATE:
                    yw_DebriefVhclCreate(yw, brf, static_cast<World::History::VhclCreate *>(decoder), dtime, lastFrameTimeStamp);
                    break;

                case World::History::TYPE_POWERST:
                    if ( lastFrameTimeStamp == brf->LastFrameTimeStamp )
                    {
                        decoder->AddScore(&brf->StatsIngame);

                        if ( yw->_GameShell )
                            SFXEngine::SFXe.startSound(&yw->_GameShell->samples1_info, 14);
                    }
                    if ( DbHd() )
                    {
                        World::History::PowerST *pw = static_cast<World::History::PowerST *>(decoder);
                        DbPing(yw, brf, pw->secX, pw->secY, dtime - lastFrameTimeStamp, 255, 214, 96);
                    }
                    break;

                case World::History::TYPE_UPGRADE:
                    if ( lastFrameTimeStamp == brf->LastFrameTimeStamp )
                    {
                        decoder->AddScore(&brf->StatsIngame);
                        yw_DebriefAddTechUpgrade(yw, brf, static_cast<World::History::Upgrade *>(decoder));

                        if ( yw->_GameShell )
                            SFXEngine::SFXe.startSound(&yw->_GameShell->samples1_info, 14);

                    }
                    if ( DbHd() )
                    {
                        World::History::Upgrade *up = static_cast<World::History::Upgrade *>(decoder);
                        DbPing(yw, brf, up->secX, up->secY, dtime - lastFrameTimeStamp, 110, 255, 190);
                    }
                    break;

                default:
                    readLoop = false;
                    break;
                }
            }
            else
            {
                readLoop = false;
            }
        }

        if ( !v26 )
        {
            brf->Stage = TBriefengScreen::STAGE_PLAYER_END;
            if ( yw->NetDebrief() )
            {
                brf->StatsIngame = yw->_gameplayStats;
            }
        }
    }

    ypaworld_func158__sub4__sub1__sub6__sub3__sub6(yw, brf);

    if ( DbHd() )
        DbDrawPanels(yw, brf, dtime);
}

void yw_debriefUpdate(NC_STACK_ypaworld *yw, TInputState *inpt)
{
    TBriefengScreen *brf = &yw->_briefScreen;

    if ( yw->_briefScreen.TimerStatus == TBriefengScreen::TIMER_NORMAL )
    {
        if ( brf->Stage == TBriefengScreen::STAGE_PLAYER_RN )
        {
            brf->CurrTime += 60 * inpt->Period;
        }
        else if ( brf->Stage != TBriefengScreen::STAGE_PLAYER_END )
        {
            brf->CurrTime += inpt->Period;
        }
    }
    else if ( yw->_briefScreen.TimerStatus == TBriefengScreen::TIMER_STOP )
    {
        inpt->Period = 1;
    }
    else if ( yw->_briefScreen.TimerStatus == TBriefengScreen::TIMER_RESTART )
    {
        brf->TimerStatus = TBriefengScreen::TIMER_NORMAL;
        brf->Stage = TBriefengScreen::STAGE_PLAYER_ST;
    }

    if ( brf->Stage != TBriefengScreen::STAGE_LOADED )
    {
        if ( brf->BriefingHd )
            GFX::Engine.SetShellBkg(brf->BriefingHd, NULL, true); // sides black (24-11: not the grid band)
        else if ( brf->BriefingMapImg )
        {
            GFX::rstr_arg204 arg204;
            arg204.pbitm = brf->BriefingMapImg->GetBitmap();

            arg204.float4 = Common::FRect(-1.0, -1.0, 1.0, 1.0);
            arg204.float14 = Common::FRect(-1.0, -1.0, 1.0, 1.0);

            GFX::Engine.raster_func204(&arg204);
        }

        GFX::Engine.raster_func204(&brf->MapBlitParams);
    }

    switch ( brf->Stage )
    {
    case TBriefengScreen::STAGE_LOADED:
        ypaworld_func158__sub4__sub1__sub6__sub0(yw, inpt, brf);
        break;

    case TBriefengScreen::STAGE_SCALING:
        ypaworld_func158__sub4__sub1__sub6__sub1(yw, inpt, brf);
        break;

    case TBriefengScreen::STAGE_SCALEEND:
        brf->Stage = TBriefengScreen::STAGE_PLAYER_ST;
        break;

    case TBriefengScreen::STAGE_PLAYER_ST:
        ypaworld_func158__sub4__sub1__sub6__sub2(yw, inpt, brf);
        break;

    case TBriefengScreen::STAGE_PLAYER_RN:
    case TBriefengScreen::STAGE_PLAYER_END:
        yw_DebriefRunDebrief(yw, inpt, brf);
        break;

    default:
        break;
    }

    //{
    //    yw->_briefScreen.Stage = TBriefengScreen::STAGE_CANCEL;
    //}
}

// COOP: "new campaign unlocked", after the debriefing of the final level of a campaign, on top of the map of
// the new campaign: the map is drawn in by a line in the colour of its faction, then its open regions light up.
void NC_STACK_ypaworld::CampaignUnlockStart()
{
    CampaignUnlockStop();
    const bool coop = _GameShell && _GameShell->CoopMapActive();
    const std::array<const std::string *, 2> names = {&_globalMapRegions.background_map[0].PicName, &_globalMapRegions.enabled_map[0].PicName};
    for (size_t i = 0; i < names.size(); i++)
    {
        if ( names[i]->empty() )
            continue;
        const std::string base = "levels:" + names[i]->substr(0, names[i]->rfind('.'));
        if ( coop )
            _campaignUnlockPic[i] = GFX::Engine.LoadHdPicture(base + "_coop_hd.jpg");
        if ( !_campaignUnlockPic[i] )
            _campaignUnlockPic[i] = GFX::Engine.LoadHdPicture(base + "_hd.jpg");
    }
    _campaignUnlockOn = true;
    _campaignUnlockT0 = SDL_GetTicks();
    ypa_log_out("CAMPAIGN: new campaign unlocked: %s (pictures %d %d)\n", _campaignEnv.c_str(), _campaignUnlockPic[0] != NULL, _campaignUnlockPic[1] != NULL);
}

void NC_STACK_ypaworld::CampaignUnlockStop()
{
    _campaignUnlockOn = false;
    for (SDL_Surface *&img : _campaignUnlockPic)
    {
        if ( img )
        {
            GFX::Engine.HudForget(img);
            GFX::Engine.ShellBkgForget(img);
            SDL_FreeSurface(img);
            img = NULL;
        }
    }
}

void NC_STACK_ypaworld::CampaignUnlockInput(TInputState *inpt)
{
    const bool pressed = (inpt->ClickInf.flag & (TClickBoxInf::FLAG_LM_DOWN | TClickBoxInf::FLAG_RM_DOWN)) || inpt->KbdLastHit != Input::KC_NONE;
    // Not closed by a click meant for the debriefing (1.5 s), and never over a briefing the coop host opens
    if ( (pressed && SDL_GetTicks() - _campaignUnlockT0 > 1500)
         || _briefScreen.Stage != TBriefengScreen::STAGE_NONE || _levelInfo.State != TLevelInfo::STATE_MENU )
        CampaignUnlockStop();

    inpt->ClickInf.flag = 0;
    inpt->KbdLastHit = Input::KC_NONE;
    inpt->KbdLastDown = Input::KC_NONE;
    inpt->HotKeyID = -1;
}

void NC_STACK_ypaworld::CampaignUnlockDraw()
{
    if ( !GFX::Engine.HasHudLayer() )
    {
        CampaignUnlockStop();
        return;
    }
    const bool oldHdText = GFX::Engine.HdText;
    GFX::Engine.HdText = true; // also in Classic: this screen is only on the native layer

    const float t = (SDL_GetTicks() - _campaignUnlockT0) / 1000.0f;
    const float W = _screenSize.x, H = _screenSize.y;
    auto ramp = [t](float t0, float len) { return std::min(1.0f, std::max(0.0f, (t - t0) / len)); };

    const int idx = CampaignIndex(_campaignEnv);
    const SDL_Color col = idx == 2 ? SDL_Color{240, 196, 60, 255} : (idx == 1 ? SDL_Color{240, 70, 56, 255} : SDL_Color{69, 153, 255, 255});

    GFX::Engine.HudFillRectPx(0, 0, W, H, 0, 0, 0, 255);

    // the map, 4:3, as large as it fits
    float pw = H * 4.0f / 3.0f, ph = H;
    if ( pw > W )
    {
        pw = W;
        ph = W * 3.0f / 4.0f;
    }
    const float px = (W - pw) / 2, py = (H - ph) / 2;

    float r = ramp(0.2f, 1.8f);
    r = r * r * (3 - 2 * r);
    if ( _campaignUnlockPic[0] && r > 0 )
        GFX::Engine.HudImagePxSub(_campaignUnlockPic[0], 0, 0, 1, r, px, py, pw, ph * r);

    if ( _campaignUnlockPic[1] && t > 2.0f )
    {
        const float a = ramp(2.0f, 0.8f) * (0.65f + 0.35f * sinf((t - 2.0f) * 2.4f));
        GFX::Engine.HudImagePxTint(_campaignUnlockPic[1], px, py, pw, ph, 255, 255, 255, (uint8_t)(255 * a));
    }

    // the line that draws it
    if ( r > 0 && r < 1 )
    {
        const float y = py + ph * r, u = std::max(1.0f, H / 480.0f);
        GFX::Engine.HudFillRectPx(px, y - 6 * u, pw, 12 * u, col.r, col.g, col.b, 50);
        GFX::Engine.HudFillRectPx(px, y - 2.5f * u, pw, 5 * u, col.r, col.g, col.b, 110);
        GFX::Engine.HudFillRectPx(px, y - 0.75f * u, pw, 1.5f * u, 255, 255, 255, 230);
    }

    // the text, in a band across the screen
    const float A = ramp(1.0f, 0.5f);
    if ( A > 0 )
    {
        const float k = std::min(W / 640.0f, H / 480.0f);
        const float bandH = 92 * k, bandY = py + ph * 0.06f;
        const float th = std::max(1.0f, k);
        GFX::Engine.HudFillRectPx(0, bandY, W, bandH, 0, 0, 0, (uint8_t)(190 * A));
        GFX::Engine.HudFillRectPx(0, bandY, W, th, col.r, col.g, col.b, (uint8_t)(230 * A));
        GFX::Engine.HudFillRectPx(0, bandY + bandH - th, W, th, col.r, col.g, col.b, (uint8_t)(230 * A));

        std::string title = CampaignTitle(idx);
        for (char &c : title)
            c = toupper((unsigned char)c);
        DbText("NEW CAMPAIGN UNLOCKED", W / 2, bandY + 10 * k, SDL_Color{235, 240, 245, 255}, 1.7f * k, 1, A);
        const float A2 = ramp(1.5f, 0.5f);
        if ( A2 > 0 )
            DbText(title, W / 2, bandY + 36 * k, col, 3.6f * k, 1, A2);

        const float A3 = ramp(3.0f, 0.5f) * (0.75f + 0.25f * sinf(t * 3.0f));
        if ( A3 > 0 )
            {
            GFX::Engine.HudFillRectPx(W / 2 - 90 * k, py + ph - 34 * k, 180 * k, 22 * k, 0, 0, 0, (uint8_t)(170 * A3));
            DbText("Click to continue", W / 2, py + ph - 31 * k, SDL_Color{235, 240, 245, 255}, 1.3f * k, 1, A3);
        }
    }

    GFX::Engine.HdText = oldHdText;
}

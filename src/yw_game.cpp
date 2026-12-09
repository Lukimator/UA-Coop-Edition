#include <inttypes.h>
#include <string.h>
#include <math.h>
#include "rfmodels.h"
#include "env.h"
#include "includes.h"
#include "yw_internal.h"
#include "yw.h"
#include "rfsky.h"
#include "yw_net.h"
#include "windp.h"
#include "loaders.h"

#include "yparobo.h"
#include "font.h"
#include "gui/uacommon.h"
#include "system/inivals.h"
#include "hdfx.h"
#include "hdtrails.h"
#include "hdsprites.h"
#include "ypamissile.h"
#include "perfparts.h"
static void yw_testDebriefHistory(NC_STACK_ypaworld *yw);
void yw_testTakeGems(NC_STACK_ypaworld *yw);

extern uint32_t bact_id;


// COOP (Remastered): the loading screen enlarged x4 (MC2RES/disk640_hd.jpg)
static SDL_Surface *s_diskHd = NULL;

void freeDisk_screen(NC_STACK_bitmap *disk)
{
    if ( s_diskHd )
    {
        GFX::Engine.ShellBkgForget(s_diskHd);
        SDL_FreeSurface(s_diskHd);
        s_diskHd = NULL;
    }
    if ( disk )
        disk->Delete();
}

NC_STACK_bitmap * loadDisk_screen(NC_STACK_ypaworld *yw)
{
    SFXEngine::SFXe.StopMusicTrack();

    const char *v3;

    if ( yw->_screenSize.x <= 360 )
        v3 = "disk320.ilbm";
    else if ( yw->_screenSize.x > 600 )
        v3 = "disk640.ilbm";
    else
        v3 = "disk512.ilbm";

    std::string oldRsrc = Common::Env.SetPrefix("rsrc", "data:mc2res");

    NC_STACK_bitmap *disk = Utils::ProxyLoadImage({
        {NC_STACK_rsrc::RSRC_ATT_NAME, std::string(v3)},
        {NC_STACK_bitmap::BMD_ATT_CONVCOLOR, (int32_t)1}});

    if ( disk && GFX::Engine.Remaster() )
    {
        freeDisk_screen(NULL);
        s_diskHd = GFX::Engine.LoadHdPicture("rsrc:disk640_hd.jpg");
    }

    Common::Env.SetPrefix("rsrc", oldRsrc);

    return disk;
}

void draw_splashScreen(NC_STACK_ypaworld *yw, NC_STACK_bitmap *splashScreen)
{
    if ( splashScreen )
    {
        GFX::rstr_arg204 a4;

        a4.pbitm = splashScreen->GetBitmap();

        a4.float4  = Common::FRect(-1.0, -1.0, 1.0, 1.0);
        a4.float14 = Common::FRect(-1.0, -1.0, 1.0, 1.0);

        GFX::displ_arg263 v4;
        if (yw->_mousePointers[5])
            v4.bitm = yw->_mousePointers[5]->GetBitmap();
        v4.pointer_id = 6;

        GFX::Engine.SetCursor(v4.pointer_id, 0);

        GFX::Engine.BeginFrame();
        if ( s_diskHd )
            GFX::Engine.SetShellBkg(s_diskHd, NULL, true); // black sides, its own shape
        else
            GFX::Engine.raster_func202(&a4);
        GFX::Engine.EndFrame();

        GFX::Engine.BeginFrame();
        if ( s_diskHd )
            GFX::Engine.SetShellBkg(s_diskHd, NULL, true); // black sides, its own shape
        else
            GFX::Engine.raster_func202(&a4);
        GFX::Engine.EndFrame();
    }
}

// COOP (Remastered): the tip inside the 4:3 picture when the screen is wider (its sides are black)
static int SplashTextX(NC_STACK_ypaworld *yw)
{
    const int w = yw->_screenSize.x, w43 = yw->_screenSize.y * 4 / 3;
    if ( s_diskHd && w > w43 )
        return (w - w43) / 2 + w43 / 7;
    return w / 7;
}

void drawSplashScreenWithTOD(NC_STACK_ypaworld *yw, NC_STACK_bitmap *splashScreen, const std::string &text)
{
    if ( splashScreen )
    {
        GFX::rstr_arg204 a4;

        a4.pbitm = splashScreen->GetBitmap();

        a4.float4  = Common::FRect(-1.0, -1.0, 1.0, 1.0);
        a4.float14 = Common::FRect(-1.0, -1.0, 1.0, 1.0);

        GFX::displ_arg263 v4;
        if (yw->_mousePointers[5])
            v4.bitm = yw->_mousePointers[5]->GetBitmap();
        v4.pointer_id = 6;

        GFX::Engine.SetCursor(v4.pointer_id, 0);

        GFX::Engine.BeginFrame();
        if ( s_diskHd )
            GFX::Engine.SetShellBkg(s_diskHd, NULL, true); // black sides, its own shape
        else
            GFX::Engine.raster_func202(&a4);
        splashScreen_OutText(yw, text, SplashTextX(yw), yw->_screenSize.y / 5);
        GFX::Engine.EndFrame();

        GFX::Engine.BeginFrame();
        if ( s_diskHd )
            GFX::Engine.SetShellBkg(s_diskHd, NULL, true); // black sides, its own shape
        else
            GFX::Engine.raster_func202(&a4);
        splashScreen_OutText(yw, text, SplashTextX(yw), yw->_screenSize.y / 5);
        GFX::Engine.EndFrame();
    }
}

void NC_STACK_ypaworld::PowerStationErase(cellArea *cell)
{
    if (!cell) return;
    
    auto it = _powerStations.find(cell->Id);
    if (it == _powerStations.end())
    {
        /* Oh no, power station info for this sector does not exist.
           So just clear sector purpose field if it was PowerStation*/
        if (cell->PurposeType == cellArea::PT_POWERSTATION)
        {
            cell->PurposeIndex = 0;
            cell->PurposeType = cellArea::PT_NONE;
        }
        
        return;
    }
    
    _powerStations.erase(it);
    
    cell->PurposeIndex = 0;
    cell->PurposeType = cellArea::PT_NONE;
    
    _lvlBuildingsMap(cell->CellId) = 0;
}

void sb_0x44ca90__sub2(NC_STACK_ypaworld *yw, TLevelDescription *mapp)
{
    if (!mapp->Palettes.empty())
    {
        if (!mapp->Palettes[0].empty())
        {
            NC_STACK_bitmap *ilbm = Utils::ProxyLoadImage({
                {NC_STACK_rsrc::RSRC_ATT_NAME, mapp->Palettes[0]},
                {NC_STACK_bitmap::BMD_ATT_HAS_COLORMAP, (int32_t)1}});

            if (ilbm)
            {
                GFX::Engine.SetPalette(*ilbm->getBMD_palette());
                ilbm->Delete();
            }
            else
            {
                ypa_log_out("WARNING: slot #%d [%s] init failed!\n", 0, mapp->Palettes[0].c_str());
            }
        }
    }
}

int NC_STACK_ypaworld::LevelCommonLoader(TLevelDescription *mapp, int levelID, int a5)
{
    int ok = 0;

    *mapp = TLevelDescription();

    _gameplayStats.fill( World::TPlayerStatus() );

    _timeStamp = 0;
    _msgTimestampHSReturn = 0;
    _msgTimestampEnemySector = 0;
    _msgTimestampGates = 0;
    _msgTimestampPSUnderAtk = 0;
    _framesElapsed = 0;

    _levelInfo.LevelID = levelID;
    _levelInfo.Mode = a5;
    _levelInfo.State = TLevelInfo::STATE_PLAYING;
    _levelInfo.OwnerMask = 0;
    _levelInfo.UserMask = 0;

    _cellOnMouse = 0;
    _bactOnMouse = NULL;
    _bactPrevClicked = 0;
    _viewerBact = NULL;
    _userRobo = NULL;
    _userUnit = NULL;
    _makingWaypointsMode = false;
    _gamePaused = false;
    _gamePausedTimeStamp = 0;
    _joyIgnoreX = 1;
    _joyIgnoreY = 1;
    _joyIgnoreZ = 0;
    _helpURL.clear();
    _prevUnitId = 0;
    _fireBtnIsDown = false;
    _fireBtnDownHappen = false;
    _playerHSDestroyed = false;
    _vehicleSectorRatio = 0;
    _beamEnergyCurrent = 0;
    _invulnerable = 0;

    _levelInfo.Gates.clear();
    _levelInfo.SuperItems.clear();

    _techUpgrades.clear();
    
    _netEvent = TNetGameEvent();
    _countUnitsPerOwner.fill(0);

    _dbgTotalSquadCountMax = 0;
    _dbgTotalVehicleCountMax = 0;
    _dbgTotalFlakCountMax = 0;
    _dbgTotalWeaponCountMax = 0;
    _dbgTotalRoboCountMax = 0;
    
    _playerOwner = 0;

    // COOP: the end of the last coop level must not stay; with _coopEndSent
    // left on, the station of a later solo game never leaves through the gate
    _coopEndSent = false;
    _coopEndAcked = false;
    _coopEndState = 0;
    _coopNvOrphans.clear();

    if ( !_isNetGame )
    {
        _isCoop = false; // (25-11: it stayed on in the solo levels after a coop one)
        _coopCopilot = false;
        _coopCampaign = false;
        _coopBackToLobby = false;
    }
    
    /* Set hidden fractions to default world's*/
    _hiddenFractions = _worldHiddenFractions;

    if ( _gfxMode != GFX::Engine.GetGfxMode() || _GameShell->IsWindowedFlag() != GFX::Engine.GetGfxMode().windowed )
    {
        GFX::Engine.SetResolution(_gfxMode, _GameShell->IsWindowedFlag());

        _screenSize = GFX::Engine.GetScreenSize();

        GFX::Engine.setWDD_cursor( (_preferences & World::PREF_SOFTMOUSE) != 0 );

        if ( _screenSize.x >= 512 )
        {
            GFX::Engine.LoadFontByDescr( Locale::Text::Font() );
            Gui::UA::LoadFont( Locale::Text::Font() );
        }
        else
        {
            GFX::Engine.LoadFontByDescr( Locale::Text::SmallFont() );
            Gui::UA::LoadFont( Locale::Text::SmallFont() );
        }
    }

    NC_STACK_bitmap *diskScreenImage = loadDisk_screen(this);

    if ( diskScreenImage )
        draw_splashScreen(this, diskScreenImage);


    std::string oldRsrc = Common::Env.SetPrefix("rsrc", "data:fonts");

    int v19 = load_fonts_and_icons();

    Common::Env.SetPrefix("rsrc", oldRsrc);

    if ( !v19 )
        return 0;

    int tod = loadTOD(this, "tod.def");

    int next_tod = tod + 1;
    
    if ( next_tod + 2490 > 2512 )
        next_tod = 0;

    writeTOD(this, "tod.def", next_tod);

    if ( diskScreenImage )
    {
        drawSplashScreenWithTOD(this, diskScreenImage, Locale::Text::ToD(tod, " "));
        freeDisk_screen(diskScreenImage);
    }

    _profileFramesCount = 0;
    for (int i = 0; i < PFID_MAX; i++)
    {
        _profileVals[i] = 0;
        _profileMax[i] = 0;
        _profileMin[i] = 100000;
        _profileTotal[i] = 0;
    }

    _history.Clear();
    _historyLastIsTimeStamp = false;

    audio_volume = SFXEngine::SFXe.getMasterVolume();

    _voiceMessage.Reset();

    Common::Env.SetPrefix("rsrc", "data:");

    if ( sub_4DA41C(mapp, _globalMapRegions.MapRegions[_levelInfo.LevelID].MapDirectory) && mapp->IsOk() )
    {       
        Common::DeleteAndNull(&_script);
        
        if (mapp->EventLoopID >= 1 && mapp->EventLoopID <= 3)
        {
            _script = new World::LuaEvents(this);
            _script->LoadFile(fmt::sprintf("lesson%d.lua", mapp->EventLoopID));
            _script->CallInit(_timeStamp);
        }
        else if (!_luaScriptName.empty())
        {
            _script = new World::LuaEvents(this);
            _script->LoadFile(_luaScriptName);
            _script->CallInit(_timeStamp);
        }

        _energyAccumMap.Clear();
        _nextPSForUpdate = 0;

        _inBuildProcess.clear();

        Common::Env.SetPrefix("rsrc", fmt::sprintf("data:set%d", mapp->SetID));

        sb_0x44ca90__sub2(this, mapp);

        if ( yw_LoadSet(mapp->SetID) )
        {
            RfModels::PreloadLevel(this, mapp); // style Reforged: the HD models this level can show
            if ( yw_loadSky(this, mapp->SkyStr) )
                ok = 1;
        }
    }

    if ( ok )
        GFX::Engine.PreloadHdTiles(); // COOP: no hitch the first time a window or the map opens

    FFeedback_Init();

    return ok;
}

bool NC_STACK_ypaworld::LoadTypeMap(const std::string &mapName)
{
    if ( _lvlTypeMap.IsNull() )
        _lvlTypeMap = World::LoadMapDataFromImage(mapName);
    
    if ( _lvlTypeMap.IsNull() )
        return false;

    SetMapSize(_lvlTypeMap.Size());

    int32_t id = 0;
    for(int y = 0; y < _mapSize.y; y++)
    {
        for (int x = 0; x < _mapSize.x; x++)
        {
            cellArea &cell = _cells(x, y);
            
            TSectorDesc *sectp = &_secTypeArray[ _lvlTypeMap( cell.CellId ) ];

            cell.type_id = _lvlTypeMap( cell.CellId );
            cell.SectorType = sectp->SectorType;
            cell.energy_power = 0;

            if ( sectp->SectorType == 1)
            {
                cell.buildings_health.At(0, 0) = sectp->SubSectors.At(0, 0)->StartHealth;
            }
            else
            {
                for (int bldY = 0; bldY < 3; bldY++)
                    for (int bldX = 0; bldX < 3; bldX++)
                        cell.buildings_health.At(bldX, bldY) = sectp->SubSectors.At(bldX, bldY)->StartHealth;
            }
            
            id++;
        }
    }
    return true;
}

bool NC_STACK_ypaworld::LoadOwnerMap(const std::string &mapName)
{
    _countSectorsPerOwner.fill(0);

    if ( _lvlOwnMap.IsNull() )
        _lvlOwnMap = World::LoadMapDataFromImage(mapName);
    
    if ( _lvlOwnMap.IsNull() )
        return false;

    if ( _lvlOwnMap.Size() != _mapSize )
    {
        ypa_log_out("Mapsize mismatch %s: is [%d,%d], should be [%d,%d].\n", mapName.c_str(), _lvlOwnMap.Width(), _lvlOwnMap.Height(), _mapSize.x, _mapSize.y);
        _lvlOwnMap.Clear();
        return false;
    }


    for (uint32_t yy = 0; yy < _lvlOwnMap.Height(); yy++)
    {
        for (uint32_t xx = 0; xx < _lvlOwnMap.Width(); xx++)
        {
            Common::Point cellId(xx, yy);
            if ( IsGamePlaySector( cellId ) )
            {
                _cells(cellId).owner = _lvlOwnMap(cellId);
                _countSectorsPerOwner[ _lvlOwnMap(cellId) ]++;
            }
            else
            {
                _cells(cellId).owner = 0;
                _countSectorsPerOwner[ 0 ]++;
            }
        }
    }

    return true;
}

bool NC_STACK_ypaworld::LoadHightMap(const std::string &mapName)
{
    if ( _lvlHeightMap.IsNull() )
        _lvlHeightMap = World::LoadMapDataFromImage(mapName);
    
    if ( _lvlHeightMap.IsNull() )
        return false;

    if ( _lvlHeightMap.Size() != _mapSize )
    {
        ypa_log_out("Mapsize mismatch %s: is [%d,%d], should be [%d,%d].\n", mapName.c_str(), _lvlHeightMap.Width(), _lvlHeightMap.Height(), _mapSize.x, _mapSize.y);
        _lvlHeightMap.Clear();
        return false;
    }

    for (int y = 0; y < _mapSize.y; y++)
    {
        for (int x = 0; x < _mapSize.x; x++)
        {
            cellArea &cell = _cells(x, y);
            cell.height = (-100.0) * _lvlHeightMap( cell.CellId );
            cell.CenterPos = World::SectorIDToCenterPos3( cell.CellId );
            cell.CenterPos.y = cell.height;
        }
    }

    for (int y = 1; y < _mapSize.y; y++)
    {
        for (int x = 1; x < _mapSize.x; x++)
        {
            _cells(x, y).averg_height = (_cells(x    ,     y).height +
                                         _cells(x - 1,     y).height +
                                         _cells(x - 1, y - 1).height +
                                         _cells(x    , y - 1).height ) / 4.0;
        }
    }

    return true;
}

bool NC_STACK_ypaworld::yw_createRobos(const std::vector<MapRobo> &Robos)
{
    if ( _levelInfo.Mode != 1 )
    {
        _levelInfo.OwnerMask = 0;
        _levelInfo.UserMask = 2;
        
        bool first = true;

        for ( const MapRobo &roboInf : Robos)
        {
            ypaworld_arg136 v14;
            v14.stPos = vec3d::X0Z(roboInf.Pos) - vec3d::OY(30000.0);
            v14.vect = vec3d::OY(50000.0);
            v14.flags = 0;

            ypaworld_arg146 v15;
            v15.vehicle_id = roboInf.VhclID;
            v15.pos = roboInf.Pos;

            ypaworld_func136(&v14);

            if ( v14.isect )
                v15.pos.y += v14.isectPos.y;

            NC_STACK_yparobo *robo = dynamic_cast<NC_STACK_yparobo *>( ypaworld_func146(&v15) );

            if ( robo )
            {
                int v20 = 0;

                ypaworld_func134(robo);

                int v12;

                if ( !first )
                {
                    v12 = roboInf.Energy;
                }
                else
                {
                    v12 = roboInf.Energy / 4;

                    if ( v12 < _maxRoboEnergy )
                    {
                        v12 = _maxRoboEnergy;
                        v20 = _maxReloadConst;
                    }

                }

                robo->_owner = roboInf.Owner;
                robo->_energy = v12;
                robo->_energy_max = v12;

                if ( !v20 )
                {
                    if ( roboInf.ReloadConst )
                        v20 = roboInf.ReloadConst;
                    else
                        v20 = robo->_energy_max;
                }

                robo->_reload_const = v20;

                robo->setBACT_bactCollisions(1);
                robo->setROBO_fillMode(15);
                robo->setROBO_battVehicle(v12);
                robo->setROBO_battBeam(v12);

                _levelInfo.OwnerMask |= 1 << roboInf.Owner;

                robo->setROBO_epConquer(roboInf.ConBudget);
                robo->setROBO_epDefense(roboInf.DefBudget);
                robo->setROBO_epRadar(roboInf.RadBudget);
                robo->setROBO_epPower(roboInf.PowBudget);
                robo->setROBO_epSafety(roboInf.SafBudget);
                robo->setROBO_epChangeplace(roboInf.CplBudget);
                robo->setROBO_epRobo(roboInf.RobBudget);
                robo->setROBO_epReconnoitre(roboInf.RecBudget);
                robo->setROBO_viewAngle(roboInf.ViewAngle);
                robo->setROBO_safDelay(roboInf.SafDelay);
                robo->setROBO_powDelay(roboInf.PowDelay);
                robo->setROBO_cplDelay(roboInf.CplDelay);
                robo->setROBO_radDelay(roboInf.RadDelay);
                robo->setROBO_defDelay(roboInf.DefDelay);
                robo->setROBO_conDelay(roboInf.ConDelay);
                robo->setROBO_recDelay(roboInf.RecDelay);
                robo->setROBO_robDelay(roboInf.RobDelay);

                if ( first )
                {
                    robo->setBACT_viewer(true);
                    robo->setBACT_inputting(true);
                }
            }
            
            first = false;
        }
    }
    return true;
}

bool NC_STACK_ypaworld::LoadBlgMap(const std::string &mapName)
{
    if ( _lvlBuildingsMap.IsNull() )
        _lvlBuildingsMap = World::LoadMapDataFromImage(mapName);
    
    if ( _lvlBuildingsMap.IsNull() )
        return false;

    if ( _lvlBuildingsMap.Size() != _mapSize )
    {
        ypa_log_out("Mapsize mismatch %s: is [%d,%d], should be [%d,%d].\n", mapName.c_str(), _lvlBuildingsMap.Width(), _lvlBuildingsMap.Height(), _mapSize.x, _mapSize.y);
        _lvlBuildingsMap.Clear();
        return false;
    }

    for ( int y = 0; y < _mapSize.y; y++)
    {
        for ( int x = 0; x < _mapSize.x; x++)
        {
            int blg = _lvlBuildingsMap(x, y);
            cellArea &cell = _cells(x, y);
            
            if (blg && cell.owner)
            {
                ypaworld_arg148 arg148;

                arg148.owner = cell.owner;
                arg148.blg_ID = blg;
                arg148.field_C = 1;
                arg148.field_18 = 0;
                arg148.CellId = cell.CellId;

                ypaworld_func148(&arg148);
            }
        }
    }

    return true;
}

void NC_STACK_ypaworld::yw_InitSquads(const std::vector<MapSquad> &squads)
{
    if ( _levelInfo.Mode != 1 )
    {
        size_t i = 0;
        for ( const MapSquad &squad : squads )
        {
            NC_STACK_yparobo *robo = NULL;

            for( NC_STACK_ypabact *unit : _unitsList )
            {
                if ( unit->_bact_type == BACT_TYPES_ROBO && unit->_owner == squad.Owner)
                {
                    robo = dynamic_cast<NC_STACK_yparobo *>(unit);
                    break;
                }
            }

            if ( !robo )
            {
                ypa_log_out("WARNING: yw_InitSquads(): no host robo for squad[%d], owner %d!\n", i, squad.Owner);
            }
            else
            {
                vec3d squadPos;

                ypaworld_arg136 arg136;
                arg136.stPos.x = squad.X;
                arg136.stPos.y = -50000.0;
                arg136.stPos.z = squad.Z;
                arg136.vect = vec3d::OY(100000.0);
                arg136.flags = 0;
                ypaworld_func136(&arg136);

                if ( arg136.isect )
                    squadPos = arg136.isectPos - vec3d::OY(50.0);
                else
                {
                    yw_130arg sect_info;
                    sect_info.pos_x = squad.X;
                    sect_info.pos_z = squad.Z;

                    if ( !GetSectorInfo(&sect_info) )
                    {
                        ypa_log_out("yw_InitSquads(): no valid position for squad[%d]!\n", i);
                        return;
                    }

                    squadPos.x = squad.X;
                    squadPos.y = sect_info.pcell->height;
                    squadPos.z = squad.Z;
                }
                // Create squad by robo method
                robo->MakeSquad( std::vector<int>(squad.Count, squad.VhclID), squadPos, squad.Useable); // yparobo_func133
            }
            
            i++;
        }
    }
}

void NC_STACK_ypaworld::InitBuddies()
{
    if ( !_levelInfo.Buddies.empty() )
    {
        int squad_sn = 0;
        
        std::vector<TMapBuddy> buds = _levelInfo.Buddies;
        while ( 1 )
        {
            std::vector<int> VhclIDS;
            int wrkID = -1;
            for (std::vector<TMapBuddy>::iterator it = buds.begin(); it != buds.end(); )
            {
                if (wrkID == -1 || wrkID == it->CommandID )
                {
                    wrkID = it->CommandID;
                    VhclIDS.push_back(it->Type);
                    it = buds.erase(it);
                }
                else
                    it++;
            }

            if ( wrkID == -1 )
                break;

            vec3d squadPos =    _userRobo->_position +  
                                vec3d(  sin(squad_sn * 1.745) * 500.0,
                                        0.0,
                                        cos(squad_sn * 1.745) * 500.0 );

            ypaworld_arg136 arg136;
            arg136.stPos = squadPos.X0Z() + vec3d(0.5, -50000.0, 0.75);
            arg136.vect = vec3d::OY(100000.0);
            arg136.flags = 0;

            ypaworld_func136(&arg136);

            if ( arg136.isect )
                squadPos.y = arg136.isectPos.y + -100.0;

            NC_STACK_yparobo *robo = dynamic_cast<NC_STACK_yparobo *>(_userRobo);

            robo->MakeSquad(VhclIDS, squadPos, true); //robo 133 method
            ypa_log_out("BUDDIES: squad %d of %d units (type %d) arrives with the station\n", squad_sn + 1, (int)VhclIDS.size(), VhclIDS.empty() ? -1 : VhclIDS[0]);

            squad_sn++;
        }
    }
}

void NC_STACK_ypaworld::yw_InitTechUpgradeBuildings()
{
    _upgradeTimeStamp = 0;
    _upgradeBuildId = 0;
    _upgradeVehicleId = 0;
    _upgradeWeaponId = 0;
    _upgradeId = -1;

    for (size_t i = 0; i < _techUpgrades.size(); i++)
    {
        TMapGem &gem = _techUpgrades[i];
        cellArea &cell = _cells(gem.CellId);

        if (gem.BuildingID)
        {
            if ( cell.PurposeType != cellArea::PT_BUILDINGS || gem.BuildingID != cell.PurposeIndex )
            {
                ypaworld_arg148 arg148;
                arg148.owner = cell.owner;
                arg148.blg_ID = gem.BuildingID;
                arg148.CellId = gem.CellId;
                arg148.field_C = 1;
                arg148.field_18 = 0;

                ypaworld_func148(&arg148);
            }
        }

        cell.PurposeType = cellArea::PT_TECHUPGRADE;
        cell.PurposeIndex = i;
    }
}

void NC_STACK_ypaworld::InitGates()
{
    for (size_t i = 0; i < _levelInfo.Gates.size(); i++)
    {
        TMapGate &gate = _levelInfo.Gates[i];

        gate.PCell = &_cells(gate.CellId);

        ypaworld_arg148 arg148;
        arg148.owner = gate.PCell->owner;
        arg148.blg_ID = gate.ClosedBldID;
        arg148.field_C = 1;
        arg148.CellId = gate.CellId;
        arg148.field_18 = 0;

        ypaworld_func148(&arg148);

        gate.PCell->PurposeType = cellArea::PT_GATECLOSED;
        gate.PCell->PurposeIndex = i;

        for (TMapKeySector &ks : gate.KeySectors)
        {
            if ( IsGamePlaySector( ks.CellId ) )
            {
                ks.PCell = &_cells(ks.CellId);
            }
        }
    }
}

void NC_STACK_ypaworld::InitSuperItems()
{
    for ( size_t i = 0; i < _levelInfo.SuperItems.size(); i++ )
    {
        TMapSuperItem &sitem = _levelInfo.SuperItems[i];
        
        sitem.PCell = &_cells(sitem.CellId);

        ypaworld_arg148 arg148;
        arg148.owner = sitem.PCell->owner;
        arg148.blg_ID = sitem.InactiveBldID;
        arg148.field_C = 1;
        arg148.CellId = sitem.CellId;
        arg148.field_18 = 0;

        ypaworld_func148(&arg148);

        sitem.PCell->PurposeType = cellArea::PT_STOUDSON;
        sitem.PCell->PurposeIndex = i;

        for ( TMapKeySector &ks : sitem.KeySectors )
        {
            if ( IsGamePlaySector( ks.CellId ) )
                ks.PCell = &_cells(ks.CellId);
        }

        sitem.ActiveTime = 0;
        sitem.TriggerTime = 0;
        sitem.ActivateOwner = 0;
        sitem.State = TMapSuperItem::STATE_INACTIVE;
    }
}

void NC_STACK_ypaworld::UpdatePowerEnergy()
{
    // Apply power to sectors and clean power matrix for next compute iteration.

    for (int y = 0; y < _mapSize.y; y++)
    {
        for (int x = 0; x < _mapSize.x; x++)
        {
            cellArea &cell = _cells(x, y);
            EnergyAccum &accum = _energyAccumMap(x, y);

            accum.Owner = cell.owner;
            cell.energy_power = accum.Energy; // Apply power to cell
            accum.Energy = 0; // Clean matrix's power
        }
    }

    _nextPSForUpdate = 0; // Next power station for recompute power is first
}


void NC_STACK_ypaworld::CellSetOwner(cellArea *cell, uint8_t owner)
{
    if ( cell->owner != owner )
    {
        HistoryEventAdd( World::History::Conq(cell->CellId.x, cell->CellId.y, owner) );

        if ( cell->PurposeType == cellArea::PT_POWERSTATION )
            HistoryEventAdd( World::History::PowerST(cell->CellId.x, cell->CellId.y, owner) );

        _countSectorsPerOwner[cell->owner]--;
        _countSectorsPerOwner[owner]++;

        cell->owner = owner;
    }
}

void NC_STACK_ypaworld::CellSetNewOwner(cellArea *cell, NC_STACK_ypabact *a5, int newOwner)
{
    int energon[World::FRACTION_MAXCOUNT];

    if ( newOwner < World::OWNER_UNKNOW )
    {
        newOwner = cell->owner;

        for( int &e : energon )
            e = 0;

        for ( NC_STACK_ypabact* &nod : cell->unitsList )
            energon[nod->_owner] += nod->_energy;

        energon[0] = 0;

        for (int i = 0; i < World::FRACTION_MAXCOUNT; i++)
        {
            if ( energon[i] > energon[newOwner] )
                newOwner = i;
        }
    }

    if ( cell->owner != newOwner )
    {
        if ( cell->PurposeType == cellArea::PT_POWERSTATION )
        {
            if ( _userRobo->_owner == newOwner )
            {
                if ( a5 )
                {
                    yw_arg159 v21;
                    v21.unit = a5;
                    v21.Priority = 78;
                    v21.MsgID = 45;

                    ypaworld_func159(&v21);
                }
            }
            else if ( cell->owner == _userRobo->_owner )
            {
                yw_arg159 v24;
                v24.unit = NULL;
                v24.Priority = 78;
                v24.MsgID = 67;

                ypaworld_func159(&v24);
            }
        }
        else
        {
            for ( const TMapGate &gate : _levelInfo.Gates )
            {
                for ( const TMapKeySector &ks : gate.KeySectors )
                {
                    if ( cell == ks.PCell )
                    {
                        if ( _userRobo->_owner == newOwner )
                        {
                            yw_arg159 v23;
                            v23.unit = NULL;
                            v23.Priority = 80;
                            v23.MsgID = 82;

                            ypaworld_func159(&v23);
                        }
                        else if ( _userRobo->_owner == cell->owner )
                        {
                            yw_arg159 v22;
                            v22.unit = NULL;
                            v22.Priority = 80;
                            v22.MsgID = 81;

                            ypaworld_func159(&v22);
                        }
                    }
                }
            }
        }
    }

    CellSetOwner(cell, newOwner);
}

void NC_STACK_ypaworld::CellCheckHealth(cellArea *cell, int newOwner, NC_STACK_ypabact *a6)
{
    if ( cell->IsGamePlaySector() )
    {
        int helth = 0;

        for (auto h : cell->buildings_health)
            helth += h;

        if ( cell->PurposeType == cellArea::PT_POWERSTATION )
        {
            if ( helth )
            {
                auto psIt = _powerStations.find(cell->Id);
                if (psIt != _powerStations.end())
                {
                    TPowerStationInfo &psInf = psIt->second;
                    int effPower = (helth * psInf.Power) / 255 ;

                    if ( effPower < 0 )
                        effPower = 0;
                    else if ( effPower > 255 )
                        effPower = 255;

                    psInf.EffectivePower = effPower;
                }
            }
            else
            {
                PowerStationErase(cell);
            }
        }

        /* Fix for vanilla game bug that recalc sector owner after loading
         * saved game. */
        if (newOwner != World::OWNER_NOCHANGE)
        {
            if ( cell->SectorType == 1 )
            {
                if ( helth < 224 )
                    CellSetNewOwner(cell, a6, newOwner);
            }
            else if ( helth < 1728 )
            {
                CellSetNewOwner(cell, a6, newOwner);
            }
        }
    }
    else
    {
        CellSetOwner(cell, 0);
    }
}



TSectorCollision NC_STACK_ypaworld::sub_44DBF8(int _dx, int _dz, int _dxx, int _dzz, int flags)
{
    int v8 = flags;
    
    TSectorCollision tmp;
    tmp.sklt = NULL;
    tmp.Flags = 0;
    tmp.CollisionType = 0;
    
    

    if ( _dxx > 0 && _dxx < 4 * _mapSize.x - 1 && _dzz > 0  &&  _dzz < 4 * _mapSize.y - 1)
    {
        tmp.Cell = Common::Point(_dxx / 4, _dzz / 4);
        
        cellArea &cell = _cells(tmp.Cell);

        if ( _dxx % 4 && _dzz % 4 )
        {
            tmp.CollisionType = 1;

            int v14, v16;

            if ( cell.SectorType == 1 )
            {
                v14 = 0;
                v16 = 0;

                if ( (_dxx / 4) == (_dx / 4)  &&  (_dz / 4) == (_dzz / 4) )
                    v8 = flags & ~1;

                tmp.pos = World::SectorIDToCenterPos3(tmp.Cell);
                tmp.pos.y = cell.height;
            }
            else
            {
                v16 = (_dxx % 4) - 1;
                v14 = 2 - ((_dzz % 4) - 1);

                if ( _dxx == _dx && _dzz == _dz )
                    v8 = flags & ~1;

                tmp.pos.z = -(_dzz * 300.0);
                tmp.pos.x = _dxx * 300.0;
                tmp.pos.y = cell.height;
            }

            tmp.Flags = v8;

            int model_id = GetLegoBld(&cell, v16, v14);

            if ( v8 & 1 )
                tmp.sklt = _legoArray[model_id].UseCollisionSkelet;
            else
                tmp.sklt = _legoArray[model_id].CollisionSkelet;
        }
        else
        {
            tmp.pos.y = 0;
            tmp.pos.x = _dxx * 300.0;
            tmp.pos.z = -(_dzz * 300.0);

            if ( _dxx == _dx && _dzz == _dz )
                v8 = flags & ~1;

            tmp.Flags = v8;

            if ( _dxx % 4 == 0 && _dzz % 4 == 0)
            {
                tmp.sklt = _fillerCross;
                tmp.CollisionType = 4;
            }
            else if ( _dxx % 4 == 0 && _dzz % 4 != 0 )
            {
                tmp.sklt = _fillerSide;
                tmp.CollisionType = 2;
            }
            else if ( _dxx % 4 != 0 && _dzz % 4 == 0 )
            {
                tmp.sklt = _fillerSide;
                tmp.CollisionType = 3;
            }
        }

        if ( tmp.CollisionType && !tmp.sklt )
        {
            ypa_log_out("yw_GetSklt: WARNING, not CZT_INVALID, but Sklt NULL!\n");

            const char *v17 = "UNKNOWN";

            switch ( tmp.CollisionType )
            {
            case 4:
                v17 = "czt_cross_slurp";
                break;
            case 2:
                v17 = "czt_vside_slurp";
                break;
            case 3:
                v17 = "czt_hside_slurp";
                break;
            case 1:
                v17 = "czt_lego";
                break;
            default:
                break;
            }
            ypa_log_out("    Type=%s, sec_x=%d, sec_y=%d.\n", v17, tmp.Cell.x, tmp.Cell.y);

            tmp.CollisionType = 0;
        }
    }
    
    return tmp;
}

void sub_44DF60(UAskeleton::Data *arg, int id)
{
    UAskeleton::Polygon &tr = arg->polygons[id];

    int vtx1 = arg->polygons[id].v[0];
    int vtx2 = arg->polygons[id].v[1];
    int vtx3 = arg->polygons[id].v[2];

    vec3d tmp  = arg->POO[vtx2] - arg->POO[vtx1];
    vec3d tmp2 = arg->POO[vtx3] - arg->POO[vtx2];

    vec3d tmp3 = tmp * tmp2;
    tmp3.normalise();

    tr.A = tmp3.x;
    tr.B = tmp3.y;
    tr.C = tmp3.z;

    tr.D = -tmp3.dot( arg->POO[vtx1] );
}

void NC_STACK_ypaworld::sub_44E07C(TSectorCollision &arg)
{
    if ( arg.CollisionType == 2 )
    {
        cellArea &cur = _cells(arg.Cell);
        cellArea &left = _cells(arg.Cell + Common::Point(-1, 0));

        if ( !(arg.Flags & 1) || fabs( (int)(cur.height - left.height)) < 500.0 )
        {
            UAskeleton::Data *skel = arg.sklt->GetSkelet();
            skel->POO[0].y = left.height;
            skel->POO[1].y = cur.height;
            skel->POO[2].y = cur.height;
            skel->POO[3].y = left.height;

            sub_44DF60(skel, 0);
        }
        else
        {
            arg.sklt = _colsubSkeleton;

            if ( cur.height > left.height )
                arg.pos.y = cur.height;
            else
                arg.pos.y = left.height;
        }
    }
    else if ( arg.CollisionType == 3 )
    {
        cellArea &cur = _cells(arg.Cell);
        cellArea &up = _cells(arg.Cell + Common::Point(0, -1));

        if ( !(arg.Flags & 1) || fabs( (int)(cur.height - up.height)) < 500.0 )
        {
            UAskeleton::Data *skel = arg.sklt->GetSkelet();
            skel->POO[0].y = up.height;
            skel->POO[1].y = up.height;
            skel->POO[2].y = cur.height;
            skel->POO[3].y = cur.height;

            sub_44DF60(skel, 0);
        }
        else
        {
            arg.sklt = _colsubSkeleton;

            if ( cur.height > up.height )
                arg.pos.y = cur.height;
            else
                arg.pos.y = up.height;
        }
    }
    else if ( arg.CollisionType == 4 )
    {

        int kk = 0;

        cellArea &cur = _cells(arg.Cell);
        cellArea &left = _cells(arg.Cell + Common::Point(-1, 0));
        cellArea &up = _cells(arg.Cell + Common::Point(0, -1));
        cellArea &leftup = _cells(arg.Cell + Common::Point(-1, -1));

        if ( arg.Flags & 1 )
        {
            float cs = cur.height;
            float ls = left.height;
            float us = up.height;
            float lus = leftup.height;

            float v15, v16, v17, v18;

            if ( cs >= ls )
                v15 = ls;
            else
                v15 = cs;

            if ( us >= lus )
                v16 = lus;
            else
                v16 = us;

            if ( v15 < v16 )
                v16 = v15;

            if ( cs <= ls )
                v17 = ls;
            else
                v17 = cs;

            if ( us <= lus )
                v18 = lus;
            else
                v18 = us;

            if ( v17 > v18 )
                v18 = v17;

            if ( fabs( (int)(v18 - v16) ) > 300.0 )
            {
                arg.sklt = _colsubSkeleton;
                arg.pos.y = v18;
                kk = 1;
            }
        }
        if ( !kk )
        {
            UAskeleton::Data *skel = arg.sklt->GetSkelet();
            skel->POO[0].y = leftup.height;
            skel->POO[1].y = up.height;
            skel->POO[2].y = cur.height;
            skel->POO[3].y = left.height;
            skel->POO[4].y = cur.averg_height;

            sub_44DF60(skel, 0);
            sub_44DF60(skel, 1);
            sub_44DF60(skel, 2);
            sub_44DF60(skel, 3);
        }
    }
}

int sub_44D36C(const vec3d &v, int id, NC_STACK_skeleton *skeleton)
{
    UAskeleton::Data *sklt = skeleton->GetSkelet();
    
    int v7 = 0;

    const UAskeleton::Polygon &tr = sklt->polygons[id];
    float nX = fabs(tr.A);
    float nY = fabs(tr.B);
    float nZ = fabs(tr.C);

    float maxAx = (nX <= nY ? nY : nX );
    maxAx = (maxAx <= nZ ? nZ : maxAx);

    if ( maxAx == nX )
    {
        int prev = sklt->polygons[id].num_vertices - 1;

        for (int i = 0; i < sklt->polygons[id].num_vertices; i++)
        {
            const UAskeleton::Vertex &cur = sklt->POO[ sklt->polygons[id].v[i] ];
            const UAskeleton::Vertex &prv = sklt->POO[ sklt->polygons[id].v[prev] ];

            if ( ( (prv.z <= v.z && v.z < cur.z) ||
                    (cur.z <= v.z && v.z < prv.z) ) &&
                    prv.y + (cur.y - prv.y) * (v.z - prv.z) / (cur.z - prv.z) > v.y )
            {
                v7 = v7 == 0;
            }

            prev = i;
        }
    }
    else if ( maxAx == nY )
    {
        int prev = sklt->polygons[id].num_vertices - 1;

        for (int i = 0; i < sklt->polygons[id].num_vertices; i++)
        {
            const UAskeleton::Vertex &cur = sklt->POO[ sklt->polygons[id].v[i] ];
            const UAskeleton::Vertex &prv = sklt->POO[ sklt->polygons[id].v[prev] ];

            if ( ( (prv.z <= v.z && v.z < cur.z) ||
                    (cur.z <= v.z && v.z < prv.z) ) &&
                    prv.x + (cur.x - prv.x) * (v.z - prv.z) / (cur.z - prv.z) > v.x )
            {
                v7 = v7 == 0;
            }

            prev = i;
        }
    }
    else if ( maxAx == nZ )
    {
        int prev = sklt->polygons[id].num_vertices - 1;

        for (int i = 0; i < sklt->polygons[id].num_vertices; i++)
        {
            const UAskeleton::Vertex &cur = sklt->POO[ sklt->polygons[id].v[i] ];
            const UAskeleton::Vertex &prv = sklt->POO[ sklt->polygons[id].v[prev] ];

            if ( ( (prv.y <= v.y && v.y < cur.y) ||
                    (cur.y <= v.y && v.y < prv.y) ) &&
                    prv.x + (cur.x - prv.x) * (v.y - prv.y) / (cur.y - prv.y) > v.x )
            {
                v7 = v7 == 0;
            }

            prev = i;
        }
    }
    return v7;
}

void NC_STACK_ypaworld::sub_44D8B8(ypaworld_arg136 *arg, const TSectorCollision &loc)
{
    UAskeleton::Data *skel = loc.sklt->GetSkelet();
    for ( size_t i = 0; i < skel->polygons.size(); i++)
    {
        UAskeleton::Polygon &tr = skel->polygons[i];
        vec3d norm = tr.Normal();

        float v11 = norm.dot(arg->vect);
        if ( v11 > 0.0 )
        {
            float v19 = -(norm.dot( arg->stPos ) + tr.D) / v11;
            if ( v19 > 0.0 && v19 <= 1.0 && v19 < arg->tVal )
            {
                vec3d px = arg->vect * v19 + arg->stPos;

                if ( sub_44D36C(px, i, loc.sklt) )
                {
                    arg->isect = 1;
                    arg->tVal = v19;
                    arg->isectPos = loc.pos + px;
                    arg->polyID = i;
                    arg->skel = loc.sklt->GetSkelet();
                }
            }
        }
    }
}


void NC_STACK_ypaworld::FFeedback_VehicleChanged()
{
    if ( _shellConfIsParsed )
    {
        if ( _preferences & (World::PREF_JOYDISABLE | World::PREF_FFDISABLE) )
            return;
    }

    if ( _userUnit )
    {
        _ffTimeStamp = _timeStamp;

        Input::Engine.ForceFeedback(Input::FF_STATE_STOP, Input::FF_TYPE_ALL);

        int effectType;
        float v13;
        float v14;
        float v15;
        float v16;
        float v17;
        float v18;
        float v19;
        float v22;
        float v24;
        float v25;


        switch ( _userUnit->_bact_type )
        {
        case BACT_TYPES_BACT:
            effectType = Input::FF_TYPE_HELIENGINE;
            v16 = 300.0;
            v13 = 800.0;
            v15 = 1.0;
            v14 = 2.0;
            v25 = 1.0;
            v18 = 0.0;
            v17 = 0.7;
            v24 = 0.3;
            v22 = 1.0;
            v19 = 0.5;
            break;

        case BACT_TYPES_TANK:
        case BACT_TYPES_CAR:
            effectType = Input::FF_TYPE_TANKENGINE;
            v16 = 200.0;
            v13 = 500.0;
            v15 = 0.6;
            v14 = 1.0;
            v25 = 1.0;
            v22 = 1.0;
            v17 = 0.1;
            v24 = 0.3;
            v19 = 0.4;
            v18 = 0.0;
            break;

        case BACT_TYPES_FLYER:
            effectType = Input::FF_TYPE_JETENGINE;
            v16 = 200.0;
            v13 = 500.0;
            v15 = 1.0;
            v14 = 2.0;
            v25 = 1.0;
            v18 = 0.0;
            v17 = 0.1;
            v24 = 0.3;
            v22 = 1.0;
            v19 = 0.75;
            break;

        default:
            effectType = -1;
            break;
        }

        if ( effectType != -1 )
        {
            float v4 = (_userUnit->_mass - v16) / (v13 - v16);
            float v5 = (_userUnit->_maxrot - v15) / (v14 - v15);

            float v21 = (v19 - v24) * v4 + v24;
            float v23 = (v18 - v22) * v4 + v22;

            float v20 = (v17 - v25) * v5 + v25;

            if ( v21 < v24)
                v21 = v24;
            else if (v21 > v19)
                v21 = v19;

            if ( v23 < v18 )
                v23 = v18;
            else if ( v23 > v22)
                v23 = v22;

            if ( v20 < v17)
                v20 = v17;
            else if ( v20 > v25)
                v20 = v25;

            _ffEffectType = effectType;
            _ffPeriod = v23;
            _ffMagnitude = v21;

            Input::Engine.ForceFeedback(Input::FF_STATE_START, effectType, v21, v23);
            Input::Engine.ForceFeedback(Input::FF_STATE_START, Input::FF_TYPE_ROTDAMPER, v20);
        }
    }
}




NC_STACK_ypabact *NC_STACK_ypaworld::yw_createUnit( int model_id)
{
    std::array<const std::string, 11> unit_classes_names
    {
        "dummy.class",      // 0
        "ypabact.class",    // 1
        "ypatank.class",    // 2
        "yparobo.class",    // 3
        "ypamissile.class", // 4
        "ypazepp.class",    // 5
        "ypaflyer.class",   // 6
        "ypaufo.class",     // 7
        "ypacar.class",     // 8
        "ypagun.class",     // 9
        "ypahovercraft.class" //10
    };

    NC_STACK_ypabact *bacto = NULL;

    // Find dead units
    for ( NC_STACK_ypabact * &unit : _deadCacheList )
    {
        if (unit->_bact_type == model_id)
        {
            bacto = unit;
            bacto->_hdFxHide = false; // COOP: reused for anything: only StartDestFX sets it again
            break;
        }
    }

    if ( !bacto )
    {
        bacto = Nucleus::CTFInit<NC_STACK_ypabact>(unit_classes_names[model_id], 
            {{NC_STACK_ypabact::BACT_ATT_WORLD, this}} );

        if ( !bacto )
            return NULL;
    }

    bacto->Renew(); // Reset bact

    bacto->_gid = bact_id;
    bacto->_owner = 0;

    bacto->_rotation = mat3x3::Ident();

    bact_id++;

    return bacto;
}




void NC_STACK_ypaworld::RenderAdditionalBeeBox(Common::Point sect, TRenderingSector *sct, baseRender_msg *bs77)
{
    sct->dword8 = 0;
    sct->dword4 = 0;

    if ( IsSector( sect ) )
    {
        sct->dword4 = 1;
        sct->p_cell = &_cells( sect );

        vec3d pos = World::SectorIDToCenterPos3( sect );
        pos.y = sct->p_cell->height;

        _beeBox->SetPosition(pos);

        if ( _beeBox->Render(bs77, NULL) )
        {
            sct->dword8 = 1;
        }
    }
}

void NC_STACK_ypaworld::RenderSector(TRenderingSector *sct, baseRender_msg *bs77)
{
    if ( sct->dword8 )
    {
        cellArea *pcell = sct->p_cell;

        int v22 = 0;

        vec3d scel;
        if ( pcell->PurposeType == cellArea::PT_CONSTRUCTING )
        {
            auto it = _inBuildProcess.find(pcell->Id);
            if (it != _inBuildProcess.end())
            {
                TConstructInfo &bldProc = it->second;

                scel = vec3d::OY((float)bldProc.Time / (float)bldProc.EndTime);

                pcell->type_id = _buildProtos[ bldProc.BuildID ].SecType;
                pcell->SectorType = _secTypeArray[ pcell->type_id ].SectorType;

                v22 = 1;
            }
        }

        int v17, v20;

        if ( pcell->SectorType == 1 )
        {
            v17 = 0;
            v20 = 1;
        }
        else
        {
            v17 = -1;
            v20 = 3;
        }

        for (int zz = 0; zz < v20; zz++)
        {
            for (int xx = 0; xx < v20; xx++)
            {
                vec3d pos = sct->p_cell->CenterPos + vec3d((v17 + xx) * 300.0, 0.0, (v17 + zz) * 300.0);

                if ( v22 )
                {
                    NC_STACK_base *bld = _legoArray[ _secTypeArray[ pcell->type_id ].SubSectors.At(xx, zz)->HPModels[0] ].Base;

                    bld->SetStatic(false);

                    bld->SetScale(scel, NC_STACK_base::UF_Y); //Scale only Y
                    bld->SetPosition(pos);
                    
                    NC_STACK_base::CheckOpts( &pcell->BldVPOpts.At(xx, zz), bld );
                    
                    bld->Render(bs77, pcell->BldVPOpts.At(xx, zz));

                    bld->SetStatic(true);
                }
                else
                {
                    NC_STACK_base *bld = _legoArray[ GetLegoBld(pcell, xx, zz) ].Base;

                    bld->SetPosition(pos);
                    
                    NC_STACK_base::CheckOpts( &pcell->BldVPOpts.At(xx, zz), bld );
                    
                    bld->Render(bs77, pcell->BldVPOpts.At(xx, zz));
                }
            }
        }
    }

    for ( NC_STACK_ypabact* &bact : sct->p_cell->unitsList )
    {
        if ( sct->dword8 || bact->_bact_type == BACT_TYPES_ROBO)
            bact->Render(bs77);
    }
}

void NC_STACK_ypaworld::yw_renderSky(baseRender_msg *rndr_params)
{
    if ( _skyObject )
    {
        float v6 = rndr_params->maxZ;
        uint32_t flags = rndr_params->flags;

        extern bool g_perfCamActive; // UA_PERF_CAMPATH: the dome goes with the path's camera, not the unit
        TF::TForm3D *perfVp = g_perfCamActive ? TF::Engine.GetViewPoint() : NULL;
        _skyObject->SetPosition( (perfVp ? perfVp->Pos : _viewerBact->_position) + vec3d::OY(_skyHeight) );
        RfSky::Tick(_skyObject, _timeStamp); // style Reforged: the panorama's drift

        rndr_params->maxZ = 32000.0;
        rndr_params->flags = GFX::RFLAGS_SKY | GFX::RFLAGS_COMPUTED_COLOR;
        // COOP: the skies are domes of ~3600: with more view they would hide what is behind
        if ( System::IniConf::GfxNewSky.Get<bool>() || ViewScale() > 1.0 )
            rndr_params->flags |= GFX::RFLAGS_DISABLE_ZWRITE;

        _skyObject->Render(rndr_params, NULL);

        rndr_params->maxZ = v6;
        rndr_params->flags = flags;
    }
}


bool NC_STACK_ypaworld::IsVisibleMapPos(vec2d pos)
{
    Common::Point pt( ((pos.x + 150) / 300) / 4, ((-pos.y + 150) / 300) / 4 );

    if ( !IsGamePlaySector( pt ) || !_viewerBact )
        return false;

    Common::Point dist = _viewerBact->_cellId.AbsDistance( pt ); 
    if ( dist.x + dist.y <= (_renderSectors - 1) / 2 )
        return true;

    // COOP: only used to draw
    if ( ViewScale() > 1.0 && (pos - _viewerPosition.XZ()).length() < ViewScale() * VIEW_EDGE )
        return true;

    return false;
}

void NC_STACK_ypaworld::RenderSuperWave(vec2d pos, vec2d fromPos, baseRender_msg *arg)
{
    if ( !_stoudsonWaveVehicleId )
        return;
    
    if ( pos.x > 0.0 && pos.y < 0.0 && pos.x < _mapLength.x && -_mapLength.y < pos.y )
    {
        if ( IsVisibleMapPos(pos) )
        {
            int v10 = _vhclProtos[_stoudsonWaveVehicleId].vp_normal;

            NC_STACK_base *wall_base = _vhclModels.at(v10);

            if ( wall_base )
            {
                float v28 = 0.0;

                int v23 = (pos.x + 150) / 300;
                int v26 = (-pos.y + 150) / 300;

                if ( (v23 & 3) && (v26 & 3) )
                {
                    v28 = _cells((v23 / 4), (v26 / 4)).height;
                }
                else
                {
                    ypaworld_arg136 v22;
                    v22.vect = vec3d::OY(50000.0);
                    v22.stPos.x = pos.x;
                    v22.stPos.y = -25000.0;
                    v22.stPos.z = pos.y;
                    v22.flags = 0;

                    ypaworld_func136(&v22);

                    if ( v22.isect )
                    {
                        v28 = v22.isectPos.y;
                    }
                }


                wall_base->TForm().Pos = vec3d(pos.x, v28, pos.y);

                vec2d delt = pos - fromPos;
                delt.normalise();

                wall_base->TForm().SclRot =  mat3x3(delt.y,   0, -delt.x,
                                                      0, 1.0,    0,
                                                    delt.x, 0.0,  delt.y);

                wall_base->Render(arg, NULL);
            }
        }
    }
}

void NC_STACK_ypaworld::RenderSuperItems(baseRender_msg *arg)
{
    // Render super items
    for ( const TMapSuperItem &sitem : _levelInfo.SuperItems )
    {
        if ( sitem.State == TMapSuperItem::STATE_TRIGGED )
        {
            vec2d pos = World::SectorIDToCenterPos2( sitem.CellId );

            float v14 = sqrt( POW2(_mapLength.x) + POW2(_mapLength.y) );

            if ( sitem.CurrentRadius > 300 && sitem.CurrentRadius < v14 )
            {
                float v17 = (2 * sitem.CurrentRadius) * C_PI / 300.0;

                if ( v17 > 2.0 )
                {
                    float v9 = 6.283 / v17;

                    for (float j = 0.0; j < 6.283; j = j + v9 )
                    {
                        vec2d wallpos = vec2d(cos(j), sin(j)) * sitem.CurrentRadius + pos;
                        RenderSuperWave(wallpos, pos, arg);
                    }
                }
            }
        }
    }
}

void NC_STACK_ypaworld::PrepareFiller(cellArea *sct, cellArea *sct2, float v9h, float v8h, bool vertical, TCellFillerCh *out, bool force)
{
    int x = _secTypeArray[ sct->type_id ].SurfaceType;
    int y = _secTypeArray[ sct2->type_id ].SurfaceType;
    
    if (!force && (out->Id1 == x && out->Id2 == y && 
        out->Heights[0] == sct->height && out->Heights[1] == sct2->height && 
        out->Heights[2] == v8h && out->Heights[3] == v9h))
        return;

    NC_STACK_base *bs;
    if (vertical)
        bs = _fillersVertical(x, y);
    else
        bs = _fillersHorizontal(x, y);
    
    UAskeleton::Data *skel = bs->GetSkeleton()->GetSkelet();
    
    vec2d pos = World::SectorIDToCenterPos2( sct2->CellId );

    bs->SetPosition( vec3d::X0Z( pos ), NC_STACK_base::UF_XZ );

    for (int i = 0; i < 4; i++)
        skel->POO[i].y = sct->height;

    for (int i = 4; i < 8; i++)
        skel->POO[i].y = sct2->height;

    skel->POO[8].y = v8h;
    skel->POO[9].y = v9h;
    
    bs->RecalcInternal(true);
    bs->MakeCoordsCache();
    
    out->FreeVBO();
    
    bs->MakeCache(out);
    
    out->MakeVBO();
    
    out->Id1 = x;
    out->Id2 = y;
    out->Heights[0] = sct->height;
    out->Heights[1] = sct2->height;
    out->Heights[2] = v8h;
    out->Heights[3] = v9h;
}

void NC_STACK_ypaworld::PrepareAllFillers()
{
    for (int i = 0; i < _mapSize.x - 1; i++)
    {
        for (int j = 0; j < _mapSize.y - 2; j++)
        {
            cellArea *sct = &_cells(i, j);
            cellArea *sct2 = &_cells(i, j + 1);
            
            float h;
            if (i == _mapSize.x - 1)
                h = sct2->averg_height;
            else
                h = _cells(i + 1, j + 1).averg_height;
            
            PrepareFiller(sct, sct2, sct2->averg_height, h, false, &_cellsHFCache(i, j), true);
        }
    }
    
    for (int i = 0; i < _mapSize.x - 2; i++)
    {
        for (int j = 0; j < _mapSize.y - 1; j++)
        {
            cellArea *sct = &_cells(i, j);
            cellArea *sct2 = &_cells(i + 1, j);
            
            float h;
            if (i == _mapSize.x - 1)
                h = sct2->averg_height;
            else
                h = _cells(i + 1, j + 1).averg_height;
            
            PrepareFiller(sct, sct2, sct2->averg_height, h, true, &_cellsVFCache(i, j), true);
        }
    }
}




// (one more than the sectors drawn: the fillers look at the next one)
TRenderingSector rendering_sectors[2 * NC_STACK_ypaworld::VIEW_HALF_MAX + 2][2 * NC_STACK_ypaworld::VIEW_HALF_MAX + 2];
static int s_renderSide = 9; // sectors of rendering_sectors in use, each way

float NC_STACK_ypaworld::ViewScale() const
{
    if ( _renderSectors < 9 || !GFX::Engine.Remaster() || (_isNetGame && !_isCoop) )
        return 1.0;
    static float forced = -1.0; // tests (SDL_getenv gives a buffer it uses again: not kept)
    if ( forced < 0.0 )
    {
        const char *e = SDL_getenv("UA_VIEW");
        forced = e ? std::min(2.0, std::max(1.0, atof(e))) : 0.0;
    }
    if ( forced > 0.0 )
        return forced;
    return 1.0 + 0.5 * GFX::Engine.ViewStep();
}

float NC_STACK_ypaworld::ViewPickLimit() const
{
    const float scale = ViewScale();
    return scale > 1.0 ? scale * VIEW_DARK * VIEW_FOGEND : _normalVizLimit;
}

void NC_STACK_ypaworld::RenderFillers(baseRender_msg *arg)
{
    const int _renderSectors = s_renderSide; // only drawing
    //Render landscape linking parts
    for (int i = 0; i < _renderSectors; i++)
    {
        for (int j = 0; j < _renderSectors - 1; j++)
        {
            TRenderingSector &sct = rendering_sectors[j][i];
            TRenderingSector &sct2 = rendering_sectors[j + 1][i];
            
            if (sct.dword4 == 1 && sct2.dword4 == 1 && (sct.dword8 == 1 || sct2.dword8 == 1))
            {
                float h;
                if (rendering_sectors[j + 1][i + 1].dword4 == 1)
                    h = rendering_sectors[j + 1][i + 1].p_cell->averg_height;
                else
                    h = sct2.p_cell->averg_height;
                    
                TCellFillerCh &filler = _cellsVFCache( sct2.p_cell->CellId.x - 1, sct2.p_cell->CellId.y );
                PrepareFiller(sct.p_cell, sct2.p_cell, sct2.p_cell->averg_height, h, true, &filler);
                filler.Render(arg);
            }
        }
    }

    for (int i = 0; i < _renderSectors - 1; i++)
    {
        for (int j = 0; j < _renderSectors; j++)
        {
            TRenderingSector &sct = rendering_sectors[j][i];
            TRenderingSector &sct2 = rendering_sectors[j][i + 1];
            
            if (sct.dword4 == 1 && sct2.dword4 == 1 && (sct.dword8 == 1 || sct2.dword8 == 1))
            {
                float h;
                if (rendering_sectors[j + 1][i + 1].dword4 == 1)
                    h = rendering_sectors[j + 1][i + 1].p_cell->averg_height;
                else
                    h = sct2.p_cell->averg_height;
                    
                TCellFillerCh &filler = _cellsHFCache( sct2.p_cell->CellId.x, sct2.p_cell->CellId.y - 1 );
                PrepareFiller(sct.p_cell, sct2.p_cell, sct2.p_cell->averg_height, h, false, &filler);
                filler.Render(arg);
            }
        }
    }
}

NC_STACK_ypamissile *NC_STACK_ypaworld::PipMissile()
{
    if ( !_pipMissile )
        return NULL;
    // still one of the shots of the unit the player is in (pointers of shots that ended are not used)
    bool alive = false;
    if ( _viewerBact && _viewerBact->_bact_type != BACT_TYPES_MISSLE )
        for ( NC_STACK_ypamissile *m : _viewerBact->_missiles_list )
            if ( m == _pipMissile )
            {
                alive = m->_status != BACT_STATUS_DEAD;
                break;
            }
    if ( !alive )
        _pipMissile = NULL;
    return _pipMissile;
}

void NC_STACK_ypaworld::RenderMissilePip(base_64arg *bs64)
{
    NC_STACK_ypamissile *m = PipMissile();
    if ( !m || !GFX::Engine.Remaster() )
        return;

    // window: same shape as the screen (same projection), right side under the top bar
    const float FW = 0.30f, FX = 1.0f - FW - 0.012f, FY = 0.085f;

    static TF::TForm3D cam;
    if ( m->_oflags & BACT_OFLAG_EXTRAVIEW )
    {
        cam.Pos = m->_position + m->_rotation.Transpose().Transform(m->_viewer_position);
        cam.SclRot = m->_viewer_rotation;
    }
    else
    {
        cam.Pos = m->_position;
        cam.SclRot = m->_rotation;
    }
    GFX::Engine.matrixAspectCorrection(cam.SclRot, false);

    TF::TForm3D *prevView = TF::Engine.GetViewPoint();
    NC_STACK_ypabact *prevViewer = _viewerBact;
    const vec3d prevPos = _viewerPosition;
    const mat3x3 prevRot = _viewerRotation;
    const uint32_t unitFlags = prevViewer->_oflags, shotFlags = m->_oflags;
    const int prevPolys = _polysCount;

    // the unit is seen from the shot, the shot (camera) is not
    prevViewer->_oflags &= ~BACT_OFLAG_VIEWER;
    m->_oflags |= BACT_OFLAG_VIEWER;
    TF::Engine.SetViewPoint(&cam);
    _viewerBact = m;
    _viewerPosition = cam.Pos;
    _viewerRotation = m->_rotation;

    GFX::Engine.PipBegin(FX, FY, FW, FW);
    base_64arg b = *bs64;
    b.DTime = 0; // nothing moves twice
    _pipPass = true;
    RenderGame(&b, 0);
    _pipPass = false;
    GFX::Engine.PipEnd();

    _viewerBact = prevViewer;
    _viewerPosition = prevPos;
    _viewerRotation = prevRot;
    prevViewer->_oflags = unitFlags;
    m->_oflags = shotFlags;
    TF::Engine.SetViewPoint(prevView);
    if ( prevView )
        prevView->CalcGlobal();
    _polysCount = prevPolys;

    // frame on the 2D layer
    const float X = FX * _screenSize.x, Y = FY * _screenSize.y, W = FW * _screenSize.x, H = FW * _screenSize.y;
    const float t = std::max(1.0f, 1.5f * GFX::Engine.HudUnitPx());
    GFX::Engine.HudFillRectPx(X - t, Y - t, W + 2 * t, t, 120, 205, 235, 230);
    GFX::Engine.HudFillRectPx(X - t, Y + H, W + 2 * t, t, 120, 205, 235, 230);
    GFX::Engine.HudFillRectPx(X - t, Y, t, H, 120, 205, 235, 230);
    GFX::Engine.HudFillRectPx(X + W, Y, t, H, 120, 205, 235, 230);
}


// UA_PERF_SHOTS=t1,t2,... (seconds of the camera path): a screenshot route_NN of the finished frame at each;
// UA_PERF_END=s: quits at s. Comparison runs between builds (the same moments of the same path, whatever the fps)
bool g_perfCamActive = false; // this frame's camera is the path's (yw_renderSky)
// (09-12) and where it is: the HUD draws the players' marks and the unit cursors from it (yw_game_ui.cpp)
vec3d g_perfCamEye;
mat3x3 g_perfCamRot;
static std::string g_perfShot;
void PerfShotBeforeSwap()
{
    if ( !g_perfShot.empty() )
    {
        GFX::Engine.SaveScreenshot(g_perfShot);
        g_perfShot.clear();
    }
}

static void PerfShotsAt(double t)
{
    static std::vector<double> shots;
    static size_t next = 0;
    static double end = -1.0;
    if ( end < 0.0 )
    {
        const char *e = SDL_getenv("UA_PERF_END");
        end = e ? atof(e) : 0.0;
        if ( const char *v = SDL_getenv("UA_PERF_SHOTS") )
            for (const char *p = v; *p; )
            {
                shots.push_back(atof(p));
                const char *c = strchr(p, ',');
                if ( !c )
                    break;
                p = c + 1;
            }
    }
    if ( next < shots.size() && t >= shots[next] )
    {
        g_perfShot = fmt::sprintf("env:snaps/route_%02d", (int)next);
        next++;
    }
    if ( end > 0.0 && t >= end )
    {
        ypa_log_out("perf: path end at %.1f s\n", t);
        PerfParts::Report("end");
        exit(0);
    }
}

// Tests (comparisons with UA Reforged): UA_PERF_CAMPATH flies the RENDER camera along a scripted path, so runs
// of different builds are in motion and comparable. Ported from UA Reforged (Amelia Aura, GPLv2,
// src/yw_game.cpp PerfCamPose), same presets and numbers so both engines fly the same path. Only what is drawn
// moves (the view TForm and the sector window centre, restored after the 3D pass); the simulation, input and the
// HUD are untouched. Time base: wall clock from the first rendered frame of the level. Inert unless set.
//   tour  (default) every live host station in owner order, 10 s each: half an orbit at 1300, 500 above its cell
//   orbit one orbit of the map centre per 60 s, radius 30 % of the map, 700 up
//   cell:X,Y[,R,H,T]  orbit sector X,Y once per T s (24) at radius R (700), H above (420)
//   still:dx,dz,dist,height,yaw  a fixed camera near the first live host station
static bool PerfCamPose(NC_STACK_ypaworld *yw, vec3d *eye, mat3x3 *rot)
{
    static int preset = -1; // 0 off, 1 tour, 2 orbit, 3 cell, 4 still
    static double cellArg[5] = {0, 0, 700.0, 420.0, 24.0};
    static double still[5] = {0, 0, 300, 120, 0};
    {
        vec3d st; // UA_TRAILS_STAGE: the firing range frames itself (shots by stage time)
        if ( HdTrails::StageCamera(eye, &st) )
        {
            PerfShotsAt(HdTrails::StageTimeSec());
            vec3d f = st - *eye;
            f.normalise();
            vec3d r = vec3d(0.0, 1.0, 0.0) * f;
            r.normalise();
            vec3d d = f * r;
            *rot = mat3x3(r.x, r.y, r.z, d.x, d.y, d.z, f.x, f.y, f.z);
            return true;
        }
    }
    if ( preset < 0 )
    {
        const char *v = SDL_getenv("UA_PERF_CAMPATH");
        preset = (!v || !v[0] || !strcmp(v, "0")) ? 0 : (!strcmp(v, "orbit") ? 2 : 1);
        if ( v && !strncmp(v, "cell:", 5) )
        {
            preset = 3;
            sscanf(v + 5, "%lf,%lf,%lf,%lf,%lf", &cellArg[0], &cellArg[1], &cellArg[2], &cellArg[3], &cellArg[4]);
        }
        if ( v && !strncmp(v, "fight", 5) ) // the UA_TESTSPAWN battle: half way between the first two stations
        {
            preset = 5;
            sscanf(v + 5, ":%lf,%lf,%lf", &still[0], &still[2], &still[3]);
        }
        if ( v && !strncmp(v, "battle", 6) ) // battle[:back,up] (09-12, screenshots): behind one of my units, at its
        {                                    // nearest enemy unit (see preset 6)
            preset = 6;
            still[2] = 700.0;
            still[3] = 260.0;
            sscanf(v + 6, ":%lf,%lf", &still[2], &still[3]);
        }
        if ( v && !strncmp(v, "still:", 6) )
        {
            preset = 4;
            sscanf(v + 6, "%lf,%lf,%lf,%lf,%lf", &still[0], &still[1], &still[2], &still[3], &still[4]);
        }
    }
    if ( !preset || yw->_mapSize.x < 1 || yw->_mapSize.y < 1 )
        return false;

    static uint32_t t0 = 0;
    static int lvl = -1;
    if ( lvl != yw->GetLevelInfo().LevelID || !t0 )
    {
        lvl = yw->GetLevelInfo().LevelID;
        t0 = SDL_GetTicks();
    }
    const double t = (SDL_GetTicks() - t0) / 1000.0;
    PerfShotsAt(t);

    auto groundY = [yw](double x, double z) -> double
    {
        Common::Point c = World::PositionToSectorID((float)x, (float)z);
        c.x = std::max(0, std::min(yw->_mapSize.x - 1, c.x));
        c.y = std::max(0, std::min(yw->_mapSize.y - 1, c.y));
        return yw->_cells(c.x, c.y).averg_height; // UA world y is DOWN
    };

    vec3d target;
    if ( preset == 6 ) // battle: every 3 s the closest pair (a unit of mine, an enemy unit), alive, no stations or guns;
    {                  // the camera behind mine (back, up) looking at the point between both
        static uint32_t mineId = 0, foeId = 0;
        static double pickedAt = -100.0;
        auto alive = [](NC_STACK_ypabact *u)
        {
            return u && u->_status != BACT_STATUS_DEAD && u->_status != BACT_STATUS_CREATE && u->_bact_type != BACT_TYPES_ROBO
                   && u->_bact_type != BACT_TYPES_GUN && u->_bact_type != BACT_TYPES_MISSLE;
        };
        std::vector<NC_STACK_ypabact *> mine, foes;
        std::function<void(NC_STACK_ypabact *)> collect = [&](NC_STACK_ypabact *u)
        {
            if ( alive(u) && yw->_userRobo )
                (u->_owner == yw->_userRobo->_owner ? mine : foes).push_back(u);
            for ( NC_STACK_ypabact *k : u->GetKidList() )
                collect(k);
        };
        for ( NC_STACK_ypabact *u : yw->_unitsList )
            collect(u);
        NC_STACK_ypabact *a = NULL, *b = NULL;
        for ( NC_STACK_ypabact *u : mine )
            if ( u->_gid == mineId ) a = u;
        for ( NC_STACK_ypabact *u : foes )
            if ( u->_gid == foeId ) b = u;
        if ( !a || !b || t - pickedAt > 3.0 )
        {
            // the thick of it: the unit of mine with the most enemies within 900, then its nearest enemy
            double best = -1e30;
            for ( NC_STACK_ypabact *m : mine )
            {
                int nNear = 0;
                double dmin = 1e30;
                NC_STACK_ypabact *nf = NULL;
                for ( NC_STACK_ypabact *f : foes )
                {
                    const double d = (m->_position - f->_position).length();
                    if ( d < 900.0 ) nNear++;
                    if ( d < dmin ) { dmin = d; nf = f; }
                }
                double score = nNear * 1e6 - dmin;
                // (09-12) a unit another player drives, in the fight: that one (its mark and name in the shot)
                if ( yw->_isCoop && yw->CoopTakenByOther(m) && dmin < 1500.0 )
                    score += 1e9;
                if ( nf && score > best ) { best = score; a = m; b = nf; }
            }
            if ( !a || !b )
                return false;
            mineId = a->_gid;
            foeId = b->_gid;
            pickedAt = t;
        }
        vec3d dir = b->_position - a->_position;
        dir.y = 0.0;
        if ( dir.length() < 1.0 )
            dir = vec3d(0.0, 0.0, 1.0);
        dir.normalise();
        target = (a->_position + b->_position) * 0.5;
        *eye = a->_position - dir * still[2];
        eye->y = std::min(eye->y, groundY(eye->x, eye->z) - 80.0) - still[3]; // y is down: above the ground and the unit
    }
    else if ( preset == 5 ) // fight[:frac,dist,height]: frac of the way from the player's station to the first enemy one
    {
        NC_STACK_ypabact *a = yw->_userRobo, *b = NULL;
        for (NC_STACK_ypabact *u : yw->_unitsList)
            if ( u && a && u->_bact_type == BACT_TYPES_ROBO && u->_owner != a->_owner && u->_status != BACT_STATUS_DEAD )
            { b = u; break; }
        if ( !a || !b )
            return false;
        const double f = still[0] > 0 ? still[0] : 0.5, dist = still[2] > 0 ? still[2] : 900.0, h = still[3] > 0 ? still[3] : 350.0;
        static vec3d mid;
        static bool fixed = false;
        if ( !fixed ) // fixed once: the stations move
        {
            mid = a->_position + (b->_position - a->_position) * f;
            fixed = true;
        }
        const double gy = groundY(mid.x, mid.z);
        target = vec3d(mid.x, gy - 80.0, mid.z);
        const double ang = t * 2.0 * M_PI / 90.0;
        *eye = vec3d(target.x + dist * sin(ang), gy - h, target.z + dist * cos(ang));
    }
    else if ( preset == 4 )
    {
        NC_STACK_ypabact *r0 = NULL;
        for (NC_STACK_ypabact *b : yw->_unitsList)
            if ( b && b->_bact_type == BACT_TYPES_ROBO && b->_status != BACT_STATUS_DEAD && (!r0 || b->_owner < r0->_owner) )
                r0 = b;
        if ( !r0 )
            return false;
        static vec3d anchor;
        static bool anchored = false;
        if ( !anchored )
        {
            anchor = vec3d(r0->_position.x, 0.0, r0->_position.z);
            anchored = true;
        }
        const double tx = anchor.x + still[0], tz = anchor.z + still[1];
        const double gy = groundY(tx, tz);
        target = vec3d(tx, gy, tz);
        const double ang = still[4] * M_PI / 180.0;
        const double ex = tx + still[2] * sin(ang), ez = tz + still[2] * cos(ang);
        *eye = vec3d(ex, std::min(gy, groundY(ex, ez)) - still[3], ez);
    }
    else if ( preset == 1 )
    {
        std::vector<NC_STACK_ypabact *> robos;
        for (NC_STACK_ypabact *b : yw->_unitsList)
            if ( b && b->_bact_type == BACT_TYPES_ROBO && b->_status != BACT_STATUS_DEAD )
                robos.push_back(b);
        if ( robos.empty() )
            return false;
        std::stable_sort(robos.begin(), robos.end(),
                         [](NC_STACK_ypabact *a, NC_STACK_ypabact *b) { return a->_owner < b->_owner; });
        const int stop = (int)(t / 10.0);
        const double ph = (t - stop * 10.0) / 10.0;
        NC_STACK_ypabact *r = robos[stop % robos.size()];
        const double gy = groundY(r->_position.x, r->_position.z);
        target = vec3d(r->_position.x, gy - 100.0, r->_position.z);
        const double ang = stop * 1.3 + ph * M_PI;
        *eye = vec3d(target.x + 1300.0 * sin(ang), gy - 500.0, target.z + 1300.0 * cos(ang));
    }
    else if ( preset == 3 )
    {
        const double cx = (cellArg[0] + 0.5) * World::CVSectorLength;
        const double cz = -(cellArg[1] + 0.5) * World::CVSectorLength;
        const double gy = groundY(cx, cz);
        const double ang = t / std::max(1.0, cellArg[4]) * 2.0 * M_PI;
        target = vec3d(cx, gy - 60.0, cz);
        *eye = vec3d(cx + cellArg[2] * sin(ang), gy - cellArg[3], cz + cellArg[2] * cos(ang));
    }
    else
    {
        const double cx = yw->_mapSize.x * World::CVSectorLength * 0.5;
        const double cz = -yw->_mapSize.y * World::CVSectorLength * 0.5;
        const double R = 0.30 * std::min(yw->_mapSize.x, yw->_mapSize.y) * World::CVSectorLength;
        const double ang = t / 60.0 * 2.0 * M_PI;
        const double gy = groundY(cx, cz);
        target = vec3d(cx, gy, cz);
        *eye = vec3d(cx + R * sin(ang), gy - 700.0, cz + R * cos(ang));
    }

    // Rows = camera right, down, forward (the bact _rotation convention: identity looks along +z with y down)
    vec3d f = target - *eye;
    f.normalise();
    vec3d r = vec3d(0.0, 1.0, 0.0) * f;
    r.normalise();
    vec3d d = f * r;
    *rot = mat3x3(r.x, r.y, r.z, d.x, d.y, d.z, f.x, f.y, f.z);
    return true;
}

void NC_STACK_ypaworld::RenderGame(base_64arg *bs64, int a2)
{
    if ( !_viewerBact )
        return;

    TF::TForm3D *v5 = TF::Engine.GetViewPoint();

    HdTrails::StageFrame(this, bs64->TimeStamp); // UA_TRAILS_STAGE (tests), inert unless set

    const Common::Point perfSavedCell = _viewerBact->_cellId;
    const vec3d perfSavedViewerPos = _viewerPosition; // the wider view (Remastered) culls and fogs from it
    {
        vec3d perfEye;
        mat3x3 perfRot;
        g_perfCamActive = false;
        if ( v5 && PerfCamPose(this, &perfEye, &perfRot) )
        {
            g_perfCamActive = true;
            g_perfCamEye = perfEye;
            g_perfCamRot = perfRot;
            v5->Pos = perfEye;
            v5->SclRot = perfRot;
            GFX::Engine.matrixAspectCorrection(v5->SclRot, false);
            Common::Point c = World::PositionToSectorID(perfEye);
            c.x = std::max(0, std::min(_mapSize.x - 1, c.x));
            c.y = std::max(0, std::min(_mapSize.y - 1, c.y));
            _viewerBact->_cellId = c;
            _viewerPosition = perfEye;
        }
    }

    if ( v5 )
        v5->CalcGlobal();

    baseRender_msg rndrs;

    rndrs.flags = 0;
    rndrs.frameTime = bs64->DTime;
    rndrs.globTime = bs64->TimeStamp;
    rndrs.adeCount = 0;

    rndrs.minZ = 1.0;

    const float viewScale = ViewScale();
    const float viewEdge = viewScale * VIEW_EDGE;
    GFX::Engine.FogEnd = 0.0;
    if ( viewScale > 1.0 )
    {
        GFX::Engine.FogEnd = viewScale * VIEW_DARK * VIEW_FOGEND;
        GFX::Engine.FogLen = viewScale * VIEW_DARK * VIEW_FOGLEN;
        GFX::Engine.FogClip = viewEdge;
        rndrs.maxZ = viewEdge + 100.0;
    }
    else if ( _renderSectors == 5 )
        rndrs.maxZ = 1500.0;
    else
        rndrs.maxZ = 3500.0;

    PerfParts::Begin(PerfParts::COLLECT);
    for (auto &col : rendering_sectors)
    {
        for (TRenderingSector &sct : col)
        {
            sct.dword4 = 0;
            sct.dword8 = 0;
        }
    }

    if ( viewScale > 1.0 )
    {
        // COOP: every sector that reaches into the circle (the original: 9 sectors in a rhombus)
        const int half = std::min((int)VIEW_HALF_MAX, (int)ceilf((viewEdge + 600.0) / 1200.0));
        s_renderSide = 2 * half + 1;
        const vec2d vp = _viewerPosition.XZ();

        for (int j = -half; j <= half; j++)
        {
            for (int i = -half; i <= half; i++)
            {
                TRenderingSector *sct = &rendering_sectors[half + j][half + i];
                const Common::Point id = _viewerBact->_cellId + Common::Point(j, i);
                if ( !IsSector(id) )
                    continue;

                const vec2d c = World::SectorIDToCenterPos3(id).XZ();
                const double dx = std::max(0.0, fabs(c.x - vp.x) - 600.0), dy = std::max(0.0, fabs(c.y - vp.y) - 600.0);
                if ( dx * dx + dy * dy < viewEdge * viewEdge )
                {
                    RenderAdditionalBeeBox(id, sct, &rndrs);
                    if ( sct->dword4 )
                        RenderSector(sct, &rndrs);
                }
                else // only its height, for the fillers of the next one
                {
                    sct->dword4 = 1;
                    sct->p_cell = &_cells(id);
                }
            }
        }
    }
    else
    {
        s_renderSide = _renderSectors;
        const int v29 = (_renderSectors - 1) / 2;
        for (int i = 0; i <= v29; i++)
        {
            int v28 = v29 - i;

            for (int j = -i; j <= i; j++)
            {
                TRenderingSector *sct = &rendering_sectors[v29 + j][v29 - v28];

                RenderAdditionalBeeBox( _viewerBact->_cellId + Common::Point(j, -v28),
                                        sct, &rndrs);

                if ( sct->dword4 )
                    RenderSector(sct, &rndrs);

            }

            if ( -v28 != v28 )
            {
                for (int j = -i; j <= i; j++)
                {
                    TRenderingSector *sct = &rendering_sectors[v29 + j][v29 + v28];

                    RenderAdditionalBeeBox( _viewerBact->_cellId + Common::Point(j, v28),
                                            sct, &rndrs);

                    if ( sct->dword4 )
                        RenderSector(sct, &rndrs);
                }
            }
        }
    }


    RenderSuperItems(&rndrs);

    RenderFillers(&rndrs);
    PerfParts::End(PerfParts::COLLECT);

    bs64->field_C = rndrs.adeCount;

    _polysCount = rndrs.adeCount;
    _polysDraw = 7777;


    area_arg_65 rrg;
    rrg.timeStamp = bs64->TimeStamp;
    rrg.frameTime = bs64->DTime;
    rrg.minZ = 1.0;
    rrg.maxZ = rndrs.maxZ;
    rrg.ViewTForm = TF::Engine.GetViewPoint();
    rrg.OwnerTForm = NULL;
    rrg.flags = 0;


    PerfParts::Begin(PerfParts::FXCOLLECT);
    HdSprites::SetWorld(this); // COOP (Remastered): ground light of the flashes
    ParticleSystem().UpdateRender(&rrg, bs64->DTime);

    HdFx::Collect(_timeStamp, TF::Engine.GetViewPoint()); // COOP (Remastered): animated explosions
    HdTrails::Collect(_timeStamp, TF::Engine.GetViewPoint()); // COOP (Remastered): trails (UA Reforged port)
    PerfParts::End(PerfParts::FXCOLLECT);

    PerfParts::Begin(PerfParts::SCENE);
    GFX::Engine.BeginScene();

    if ( _skyRender )
        yw_renderSky(&rndrs);

    GFX::Engine.Rasterize();

    GFX::Engine.EndScene();
    PerfParts::End(PerfParts::SCENE);
    GFX::Engine.FogEnd = 0.0;
    _viewerBact->_cellId = perfSavedCell; // UA_PERF_CAMPATH
    _viewerPosition = perfSavedViewerPos;

    if ( a2 && !_pipPass )
    {
        PerfParts::Begin(PerfParts::PIP);
        RenderMissilePip(bs64);
        PerfParts::End(PerfParts::PIP);
    }

    if ( a2 )
    {
        PerfParts::Begin(PerfParts::HUD);
        uint32_t tpm = profiler_begin();
        sb_0x4d7c08__sub0(this);
        _profileVals[PFID_NEWGUITIME] = profiler_end(tpm);
        PerfParts::End(PerfParts::HUD);
    }
}


void NC_STACK_ypaworld::ResetAccumMap()
{
    for( int y = 0; y < _mapSize.y; y++ )
    {
        for( int x = 0; x < _mapSize.x; x++ )
        {
            EnergyAccum &accum = _energyAccumMap(x, y);
            accum.Energy = 0;
            accum.Owner = _cells(x, y).owner;
        }
    }

    _nextPSForUpdate = 0;
}

void NC_STACK_ypaworld::SetupPowerStationInfo(cellArea *cell, int power)
{
    if (!cell) return;
    
    TPowerStationInfo &ps = _powerStations[cell->Id];

    ps.CellId = cell->CellId;
    ps.Power = power;
    ps.EffectivePower = power;
    ps.pCell = cell;
    
    cell->PurposeType = cellArea::PT_POWERSTATION;
    cell->PurposeIndex = 0;
    
    ResetAccumMap();
}


void NC_STACK_ypaworld::sb_0x456384(const Common::Point &cellId, int ownerid2, int blg_id, int a7)
{
    uamessage_bldVhcl bvMsg;

    cellArea &cell = _cells(cellId);
    World::TBuildingProto *bld = &_buildProtos[ blg_id ];
    TSectorDesc *sectp = &_secTypeArray[ bld->SecType ];

    int v43 = 1;

    NC_STACK_yparobo *robo = NULL;

    if ( cell.IsGamePlaySector() )
    {
        _lvlBuildingsMap(cellId) = blg_id;
        _lvlTypeMap(cellId) = bld->SecType;

        cell.type_id = bld->SecType;
        cell.energy_power = 0;
        cell.PurposeType = cellArea::PT_BUILDINGS;
        cell.SectorType = sectp->SectorType;
        cell.PurposeIndex = blg_id;

        int v49;

        if ( sectp->SectorType == 1 )
        {
            cell.buildings_health.fill(0);
            
            v49 = 1;
        }
        else
        {
            v49 = 3;
        }

        for (int yy = 0; yy < v49; yy++)
        {
            for (int xx = 0; xx < v49; xx++)
                cell.buildings_health.At(xx, yy) = sectp->SubSectors.At(xx, yy)->StartHealth;
        }

        if ( bld->ModelID == 1 )
            SetupPowerStationInfo(&cell, bld->Power);

        CellSetOwner(&cell, ownerid2);

        for( NC_STACK_ypabact * &unit: _unitsList )
        {
            if (unit->_bact_type == BACT_TYPES_ROBO && unit->_owner == ownerid2)
            {
                robo = dynamic_cast<NC_STACK_yparobo *>(unit);
                break;
            }
        }

        if ( _isNetGame )
        {
            if ( !IsLocalAuthority(robo) )
            {
                v43 = 0;

                // COOP campaign: the station machine creates these guns (and sends them
                // with BUILDINGVHCL); skip their ids here too, or every unit created
                // after them (level squads, buddies) gets a different id on each machine
                if ( _coopCampaign && !a7 && robo && robo->_status != BACT_STATUS_DEAD )
                {
                    for ( size_t i = 0; i < bld->Guns.size() && bld->Guns[i].VhclID; i++ )
                        bact_id++;
                }
            }
        }

        if ( !a7 )
        {
            if ( robo && robo->_status != BACT_STATUS_DEAD && v43 )
            {
                NC_STACK_ypagun *commander = NULL;

                int v39 = robo->getROBO_commCount();

                v39++;

                robo->setROBO_commCount(v39);

                for ( size_t i = 0; i < bld->Guns.size(); i++)
                {
                    World::TBuildingProto::TGun &GunProto = bld->Guns[i];
                    
                    if ( !GunProto.VhclID )
                        break;

                    ypaworld_arg146 v33;
                    v33.vehicle_id = GunProto.VhclID;
                    v33.pos = GunProto.Pos + World::SectorIDToCenterPos3( cellId );

                    NC_STACK_ypabact *gun_obj = ypaworld_func146(&v33);
                    NC_STACK_ypagun *gunn = dynamic_cast<NC_STACK_ypagun *>(gun_obj);

                    if ( gun_obj )
                    {
                        gun_obj->_owner = ownerid2;

                        if (gunn)
                            gunn->ypagun_func128(GunProto.Dir, false);

                        setState_msg v34;
                        v34.newStatus = BACT_STATUS_CREATE;
                        v34.unsetFlags = 0;
                        v34.setFlags = 0;

                        gunn->SetStateInternal(&v34);

                        gun_obj->_scale_time = 500;
                        gun_obj->_scale = vec3d(1.0, 1.0, 1.0);

                        gun_obj->_host_station = robo;
                        gun_obj->_commandID = v39;

                        if ( _isNetGame && i < 8 )
                        {
                            gun_obj->_gid |= ownerid2 << 24;

                            bvMsg.vhcl[i].id = gun_obj->_gid;
                            bvMsg.vhcl[i].base = GunProto.Dir;
                            bvMsg.vhcl[i].pos = gun_obj->_position;
                            bvMsg.vhcl[i].protoID = GunProto.VhclID;
                        }

                        if ( commander )
                        {
                            commander->AddSubject(gunn);
                        }
                        else
                        {
                            commander = gunn;

                            robo->AddSubject(gunn);
                        }
                    }
                }

                if ( _isNetGame )
                {
                    bvMsg.msgID = UAMSG_BUILDINGVHCL;
                    bvMsg.tstamp = _timeStamp;
                    bvMsg.owner = ownerid2;
                    bvMsg.hostID = robo->_gid;

                    NetBroadcastMessage(&bvMsg, sizeof(bvMsg), true);
                }
            }
        }
    }
}


void NC_STACK_ypaworld::DestroyAllGunsInSector(cellArea *cell)
{
    /*
     * Destroy all GUN units in sector     
     */
    
    // Safe iterator, because it will call ModifyEnergy->Die for units
    for ( NC_STACK_ypabact* itUnit : cell->unitsList.safe_iter() )
    {
        int v5 = 0;

        if ( _isNetGame )
        {
            // In netgame only destroy own units
            if ( NetSimulatesOwner(itUnit->_owner) )
            {
                if ( itUnit->_status != BACT_STATUS_DEAD && itUnit->_status != BACT_STATUS_BEAM && itUnit->_status != BACT_STATUS_CREATE )
                {
                    if ( itUnit->_bact_type == BACT_TYPES_GUN )
                    {
                        NC_STACK_ypagun *gun = dynamic_cast<NC_STACK_ypagun *>( itUnit );

                        if (!gun->IsRoboGun())
                            v5 = 1;
                    }
                }
            }
        }
        else
        {
            if ( itUnit->_status != BACT_STATUS_DEAD && itUnit->_status != BACT_STATUS_BEAM && itUnit->_status != BACT_STATUS_CREATE )
            {
                if ( itUnit->_bact_type == BACT_TYPES_GUN )
                {
                    NC_STACK_ypagun *gun = dynamic_cast<NC_STACK_ypagun *>( itUnit );

                    if (!gun->IsRoboGun())
                        v5 = 1;
                }
            }
        }

        if ( _isNetGame && itUnit->_bact_type == BACT_TYPES_GUN && !v5 && itUnit->_status != BACT_STATUS_DEAD )
            log_netlog("COOP GUNS: sector %d,%d keeps gun %x owner %d status %d (new building)\n", cell->CellId.x, cell->CellId.y, itUnit->_gid, itUnit->_owner, itUnit->_status);
        if ( v5 && _isNetGame )
            log_netlog("COOP GUNS: sector %d,%d destroys gun %x owner %d (new building)\n", cell->CellId.x, cell->CellId.y, itUnit->_gid, itUnit->_owner);
        if ( v5 )
        {
            bact_arg84 v8;
            v8.energy = -22000000;
            v8.unit = NULL;

            itUnit->ModifyEnergy(&v8);
        }
    }
}

bool NC_STACK_ypaworld::BuildingConstructBegin(cellArea *cell, uint8_t buildID, int owner, int cTime)
{
    if (!cell)
        return false;
    
    if (cell->IsBorder())
        return false;
    
    auto it = _inBuildProcess.find(cell->Id);
    if (it != _inBuildProcess.end())
        return false;
    
    TConstructInfo &bldProc = _inBuildProcess[cell->Id];
    bldProc.CellID = cell->CellId;
    bldProc.Time = 0;
    bldProc.EndTime = cTime;
    bldProc.BuildID = buildID;
    bldProc.Owner = owner;
    
    cell->PurposeType = cellArea::PT_CONSTRUCTING;
    
    for (NC_STACK_ypabact * &unit : _unitsList)
    {
        if ( unit->_bact_type == BACT_TYPES_ROBO && owner == unit->_owner )
        {
            SFXEngine::SFXe.startSound(&unit->_soundcarrier, 11);
            break;
        }
    }
    
    return true;
}

int ypaworld_func137__sub0__sub0(UAskeleton::Data *skl, int id, const vec3d &v, float r, vec3d &out)
{
    UAskeleton::Polygon &pg = skl->polygons[id];
    vec3d tmp(0.0, 0.0, 0.0);

    for (int i = 0; i < pg.num_vertices; i++)
    {
        int16_t idd = pg.v[i];
        tmp += static_cast<vec3d> (skl->POO[ idd ]);
    }

    vec3d tmp2 = tmp / pg.num_vertices - v;

    float v26 = tmp2.length();

    if ( v26 <= r )
        return 0;

    out = tmp2 * (r / v26) + v;

    return 1;
}

void NC_STACK_ypaworld::ypaworld_func137__sub0(ypaworld_arg137 *arg, const TSectorCollision &a2)
{
    for (size_t i = 0; i < a2.sklt->GetSkelet()->polygons.size(); i++)
    {
        const UAskeleton::Polygon &tria = a2.sklt->GetSkelet()->polygons[i];

        vec3d t0 = tria.Normal();

        float v9 = t0.dot( arg->pos2 );

        if ( v9 > 0.0 )
        {
            float v26 = -( t0.dot( arg->pos ) + tria.D) / ( t0.dot( t0 ) * arg->radius);

            if ( v26 > 0.0 && v26 <= 1.0 )
            {
                vec3d tx = arg->pos + t0 * (arg->radius * v26);

                int v27 = 0;

                vec3d v18;

                if ( ypaworld_func137__sub0__sub0(a2.sklt->GetSkelet(), i, tx, arg->radius, v18) )
                {
                    if ( sub_44D36C(v18, i, a2.sklt) )
                        v27 = 1;
                }
                else
                    v27 = 1;

                if ( v27 )
                {
                    if ( arg->coll_count < arg->coll_max )
                    {
                        int pos = arg->coll_count;

                        arg->collisions[pos].pos1 = a2.pos + tx;
                        arg->collisions[pos].pos2 = tria.Normal();

                        arg->coll_count++;
                    }
                }
            }
        }
    }
}

NC_STACK_ypabact * NC_STACK_ypaworld::FindBactByCmdOwn(uint32_t commandID, char owner)
{
    for ( NC_STACK_ypabact * &robo : _unitsList )
    {
        if ( robo->_bact_type == BACT_TYPES_ROBO && robo->_owner == owner)
        {
            if ( robo->_commandID == commandID )
            {
                if ( robo->_status == BACT_STATUS_DEAD )
                    return NULL;
                else
                    return robo;
            }
            else
            {
                for ( NC_STACK_ypabact * &unit : robo->_kidList )
                {
                    if ( unit->_commandID == commandID )
                    {
                        if ( unit->_status == BACT_STATUS_DEAD )
                            return NULL;
                        else
                            return unit;
                    }
                }
            }
        }
    }

    return NULL;
}


void NC_STACK_ypaworld::BuildingConstructUpdate(int dtime)
{
    for(auto it  = _inBuildProcess.begin(); it != _inBuildProcess.end(); )
    {
        TConstructInfo &bldProc = it->second;
        bldProc.Time += dtime;

        if ( bldProc.Time >= bldProc.EndTime )
        {
            cellArea &rCell = _cells( bldProc.CellID );
            rCell.PurposeType = cellArea::PT_NONE;
            rCell.PurposeIndex = 0;

            // COOP 08-11: the builder's station died while it was building. Its sectors already went to the
            // killer (ypaworld_func177) on one machine and not yet on the other, depending on when the news
            // came: a power station ended up the dead owner's on the host and ours on the copilot (level 40).
            // With no station of the builder left, the sector keeps the owner it has now (both see the same)
            if ( _isNetGame && rCell.owner != bldProc.Owner )
            {
                bool builderAlive = false;
                for ( NC_STACK_ypabact *u : _unitsList )
                    if ( u->_bact_type == BACT_TYPES_ROBO && u->_owner == bldProc.Owner && u->_status != BACT_STATUS_DEAD )
                        builderAlive = true;
                if ( !builderAlive )
                {
                    log_netlog("COOP: building of owner %d at %d,%d ends with its station dead: stays owner %d\n", bldProc.Owner, bldProc.CellID.x, bldProc.CellID.y, rCell.owner);
                    bldProc.Owner = rCell.owner;
                }
            }
            sb_0x456384(bldProc.CellID, bldProc.Owner, bldProc.BuildID, 0);

            if ( bldProc.Owner == _userRobo->_owner )
            {
                if ( _buildProtos[ bldProc.BuildID ].ModelID )
                {
                    yw_arg159 arg159;

                    arg159.unit = _userRobo;
                    arg159.Priority = 65;

                    switch( _buildProtos[ bldProc.BuildID ].ModelID )
                    { 
                        case 1:
                        arg159.MsgID = 36;
                        break;
                        
                        case 2:
                        arg159.MsgID = 38;
                        break;
                    
                        case 3:
                        arg159.MsgID = 37;
                        break;
                        
                        default:
                        arg159.MsgID = 0;
                        break;
                    }

                    ypaworld_func159(&arg159);
                }
            }
            it = _inBuildProcess.erase(it);
        }
        else
            ++it;
    }
}

bool NC_STACK_ypaworld::IsAnyBuildingProcess(int owner) const
{
    for(const auto &it : _inBuildProcess)
    {
        if (it.second.Owner == owner)
            return true;
    }
    return false;
}

void NC_STACK_ypaworld::ypaworld_func64__sub6__sub0()
{
    for(int i = 0; i < 8; i++)
        _countUnitsPerOwner[i] = 0;

    for ( NC_STACK_ypabact * &robo : _unitsList )
    {
        if ( robo->_bact_type == BACT_TYPES_ROBO && robo->_status != BACT_STATUS_DEAD && robo->_status != BACT_STATUS_BEAM )
        {
            for( NC_STACK_ypabact * &comnd : robo->_kidList )
            {
                if ( comnd->_status != BACT_STATUS_DEAD && comnd->_status != BACT_STATUS_BEAM )
                {
                    bool a4 = false;

                    if ( comnd->_bact_type == BACT_TYPES_GUN )
                    {
                        NC_STACK_ypagun *gun = dynamic_cast<NC_STACK_ypagun *>( comnd );
                        a4 = gun->IsRoboGun();
                    }

                    if ( !a4 )
                    {
                        _countUnitsPerOwner[ comnd->_owner ]++;

                        for( NC_STACK_ypabact * &unit : comnd->_kidList )
                        {
                            if ( unit->_status != BACT_STATUS_DEAD && unit->_status != BACT_STATUS_BEAM )
                                _countUnitsPerOwner[ unit->_owner ]++;
                        }
                    }
                }
            }
        }
    }
}


void ypaworld_func64__sub6(NC_STACK_ypaworld *yw)
{
    int v13[8];

    for (int i = 0; i < 8; i++)
        v13[i] = 0;

    for (const auto &ps : yw->_powerStations)
    {
        if (ps.second.pCell)
            v13[ ps.second.pCell->owner ] += ps.second.EffectivePower;
    }

    yw->ypaworld_func64__sub6__sub0();

    for (int i = 0; i < 8; i++)
    {
        v13[i] /= 2;

        if ( v13[i] <= 0 )
        {
            yw->_reloadRatioPositive[i] = 0;
            yw->_reloadRatioClamped[i] = 0;
        }
        else
        {
            int v15 = yw->_countSectorsPerOwner[i];

            if ( v15 < 0 )
                v15 = 0;

            yw->_reloadRatioClamped[i] = (float)v15 / (float)v13[i];
            yw->_reloadRatioPositive[i] = (float)v15 / (float)v13[i];

            if ( yw->NetRules() ) // COOP campaign: no unit limit, as in the campaign
            {
                if ( yw->_levelUnitLimitType == 1 )
                {
                    int v16 = yw->_countUnitsPerOwner[yw->_userRobo->_owner] - yw->_levelUnitLimit;

                    if ( v16 > 0 )
                    {
                        int v10 = (float)yw->_levelUnitLimitArg * 0.01 * (float)v16;

                        yw->_reloadRatioClamped[i] -= v10;
                        yw->_reloadRatioPositive[i] -= v10;
                    }
                }
            }

            if ( yw->_reloadRatioClamped[i] > 1.0 )
                yw->_reloadRatioClamped[i] = 1.0;
            else if ( yw->_reloadRatioClamped[i] < 0.0 )
                yw->_reloadRatioClamped[i] = 0;

            if ( yw->_reloadRatioPositive[i] < 0.0 )
                yw->_reloadRatioPositive[i] = 0;
        }
    }
}


void NC_STACK_ypaworld::RecalcSectorsPowerForPS(const TPowerStationInfo &ps)
{
    int pwrTmp = ps.EffectivePower;
    int powsCount = 0;

    while (pwrTmp > 0)
    {
        pwrTmp >>= 1;
        powsCount++;
    }

    int sdx = -powsCount;
    int edx = powsCount + 1;

    int sdy = -powsCount;
    int edy = powsCount + 1;

    if ( ps.CellId.x + sdx < 1 )
        sdx = 1 - ps.CellId.x;

    if ( ps.CellId.y + sdy < 1 )
        sdy = 1 - ps.CellId.y;

    if ( ps.CellId.x + edx >= _mapSize.x )
        edx = _mapSize.x - ps.CellId.x - 1;

    if ( ps.CellId.y + edy >= _mapSize.y )
        edy = _mapSize.y - ps.CellId.y - 1;

    for (int dy = sdy; dy < edy; dy++)
    {
        for (int dx = sdx; dx < edx; dx++)
        {
            int v17 = ps.EffectivePower  >>  _sqrtTable(abs(dx), abs(dy));

            EnergyAccum &accum = _energyAccumMap(dx + ps.CellId.x, dy + ps.CellId.y);

            if ( accum.Owner == ps.pCell->owner )
            {
                accum.Energy += v17; // Add power to this cell

                if ( accum.Energy > 255 )
                    accum.Energy = 255;
            }

        }
    }
}

void NC_STACK_ypaworld::DoSectorsEnergyRecalc()
{
    // Recompute power on sectors
    if ( !_powerStations.empty() ) // If we have powerstations
    {
        auto itPs = _powerStations.lower_bound(_nextPSForUpdate);
        
        if (itPs == _powerStations.end()) // If we reach end of power stations list, apply power to sectors
        {
            UpdatePowerEnergy(); // Apply power to sectors and clean power matrix for next compute iteration.
        }
        else
        {
            if ( itPs->second.EffectivePower ) // if this power station has power
                RecalcSectorsPowerForPS(itPs->second); // Add power to power matrix

            _nextPSForUpdate = itPs->first + 1; // go to next station in next update loop
        }
    }
}


void NC_STACK_ypaworld::sub_4D12D8(int id, int a3)
{
    TMapSuperItem &sitem = _levelInfo.SuperItems[id];

    sitem.State = TMapSuperItem::STATE_ACTIVE;
    sitem.TriggerTime = 0;
    sitem.ActivateOwner = sitem.PCell->owner;

    if ( !a3 )
    {
        sitem.ActiveTime = _timeStamp;
        sitem.LastTenSec = 0;
        sitem.LastSec = 0;
        sitem.CountDown = sitem.TimerValue;
    }

    ypaworld_arg148 arg148;
    arg148.owner = sitem.PCell->owner;
    arg148.blg_ID = sitem.ActiveBldID;
    arg148.field_C = 1;
    arg148.CellId = sitem.CellId;
    arg148.field_18 = 0;

    ypaworld_func148(&arg148);

    sitem.PCell->PurposeType = cellArea::PT_STOUDSON;
    sitem.PCell->PurposeIndex = id;

    yw_arg159 arg159;
    arg159.unit = 0;
    arg159.Priority = 94;

    if ( sitem.Type == TMapSuperItem::TYPE_BOMB )
    {
        arg159.txt = Locale::Text::Feedback(Locale::FEEDBACK_BOMBACT);
        arg159.MsgID = 70;
    }
    else if ( sitem.Type == TMapSuperItem::TYPE_WAVE )
    {
        arg159.txt = Locale::Text::Feedback(Locale::FEEDBACK_WAVEACT);
        arg159.MsgID = 74;
    }
    else
    {
        arg159.MsgID = 0;
        arg159.txt = "Cant happen.";
    }

    ypaworld_func159(&arg159);
}

void NC_STACK_ypaworld::sub_4D1594(int id)
{
    TMapSuperItem &sitem = _levelInfo.SuperItems[id];

    sitem.State = TMapSuperItem::STATE_STOPPED;

    ypaworld_arg148 arg148;
    arg148.owner = sitem.PCell->owner;
    arg148.blg_ID = sitem.InactiveBldID;
    arg148.field_C = 1;
    arg148.CellId = sitem.CellId;
    arg148.field_18 = 0;

    ypaworld_func148(&arg148);

    sitem.PCell->PurposeType = cellArea::PT_STOUDSON;
    sitem.PCell->PurposeIndex = id;

    yw_arg159 arg159;
    arg159.unit = 0;
    arg159.Priority = 93;

    if ( sitem.Type == TMapSuperItem::TYPE_BOMB )
    {
        arg159.txt = Locale::Text::Feedback(Locale::FEEDBACK_BOMBFROZ);
        arg159.MsgID = 72;
    }
    else if ( sitem.Type == TMapSuperItem::TYPE_WAVE )
    {
        arg159.txt = Locale::Text::Feedback(Locale::FEEDBACK_WAVEFROZ);
        arg159.MsgID = 76;
    }
    else
    {
        arg159.MsgID = 0;
        arg159.txt = "Cant happen.";
    }

    ypaworld_func159(&arg159);
}

void NC_STACK_ypaworld::sub_4D1444(int id)
{
    TMapSuperItem &sitem = _levelInfo.SuperItems[id];
    sitem.State = TMapSuperItem::STATE_TRIGGED;
    sitem.TriggerTime = _timeStamp;

    ypaworld_arg148 arg148;
    arg148.owner = sitem.PCell->owner;
    arg148.blg_ID = sitem.TriggerBldID;
    arg148.field_C = 1;
    arg148.CellId = sitem.CellId;
    arg148.field_18 = 0;

    ypaworld_func148(&arg148);

    sitem.PCell->PurposeType = cellArea::PT_STOUDSON;
    sitem.PCell->PurposeIndex = id;

    sitem.LastRadius = 0;

    yw_arg159 arg159;
    arg159.Priority = 95;
    arg159.unit = 0;

    if ( sitem.Type == TMapSuperItem::TYPE_BOMB )
    {
        arg159.txt = Locale::Text::Feedback(Locale::FEEDBACK_BOMBTRIG);
        arg159.MsgID = 71;
    }
    else if ( sitem.Type == TMapSuperItem::TYPE_WAVE )
    {
        arg159.txt = Locale::Text::Feedback(Locale::FEEDBACK_WAVETRIG);
        arg159.MsgID = 75;
    }
    else
    {
        arg159.MsgID = 0;
        arg159.txt = "Cant happen.";
    }

    ypaworld_func159(&arg159);
}


NC_STACK_ypabact * NC_STACK_ypaworld::sb_0x47b028__sub0(uint32_t bactid)
{
    for ( NC_STACK_ypabact * &station : _unitsList )
    {
        if ( bactid == station->_gid )
            return station;

        for ( NC_STACK_ypabact * &commander : station->_kidList )
        {
            if ( bactid == commander->_gid )
                return station; // CHECK IT

            for ( NC_STACK_ypabact * &slave : commander->_kidList )
            {
                if ( bactid == slave->_gid )
                    return station;  // CHECK IT
            }
        }
    }

    return NULL;
}

void NC_STACK_ypaworld::RefreshUnitPRT(NC_STACK_ypabact *unit, NC_STACK_ypabact *robo, bool isRobo)
{
    bact_arg80 arg80;
    arg80.pos = unit->_position;

    if ( unit->_bact_type == BACT_TYPES_GUN )
        arg80.field_C = 4;
    else
        arg80.field_C = 0;

    unit->SetPosition(&arg80);

    if ( unit->_bact_type == BACT_TYPES_GUN )
    {
        NC_STACK_ypagun *guno = (NC_STACK_ypagun *)unit;

        guno->ypagun_func128(guno->_gunBasis, false);
    }

    setState_msg arg78;
    arg78.newStatus = unit->_status;
    arg78.setFlags = 0;
    arg78.unsetFlags = 0;
    unit->SetState(&arg78);

    if ( unit->_status_flg & BACT_STFLAG_DEATH2 )
    {
        arg78.newStatus = BACT_STATUS_NOPE;
        arg78.unsetFlags = 0;
        arg78.setFlags = BACT_STFLAG_DEATH2;
        unit->SetState(&arg78);
    }

    if ( unit->_status_flg & BACT_STFLAG_FIRE )
    {
        arg78.newStatus = BACT_STATUS_NOPE;
        arg78.unsetFlags = 0;
        arg78.setFlags = BACT_STFLAG_FIRE;
        unit->SetState(&arg78);
    }

    if ( !isRobo )
    {
        unit->_host_station = dynamic_cast<NC_STACK_yparobo *>(robo);
        unit->_owner = robo->_owner;
    }

    if ( unit->_primTtype == BACT_TGT_TYPE_UNIT )
    {
        unit->_primTtype = BACT_TGT_TYPE_NONE;

        setTarget_msg arg67;
        arg67.tgt.pbact = sb_0x47b028__sub0((int)(size_t)unit->_primT.pbact);
        arg67.tgt_type = BACT_TGT_TYPE_UNIT_IND;
        arg67.priority = 0;
        unit->SetTarget(&arg67);
    }

    if ( unit->_primTtype == BACT_TGT_TYPE_CELL )
    {
        unit->_primTtype = BACT_TGT_TYPE_NONE;

        setTarget_msg arg67_1;
        arg67_1.tgt_type = BACT_TGT_TYPE_CELL_IND;
        arg67_1.tgt_pos = unit->_primTpos;
        arg67_1.priority = 0;

        unit->SetTarget(&arg67_1);
    }
}


int ypaworld_func64__sub4(NC_STACK_ypaworld *yw, base_64arg *arg)
{
    if ( yw->_isNetGame && !yw->_isCoop )
        return 0;

    // COOP: shared pause. Whoever pauses or resumes tells the other one; the
    // network keeps running while paused so the other side's resume arrives.
    if ( yw->_isNetGame )
    {
        // COOP join in progress: the game waits while a copilot gets the level
        yw->CoopJipFrame();
        bool jipHold = yw->_coopJipState != NC_STACK_ypaworld::COOPJIP_NONE;

        if ( jipHold && !yw->_gamePaused )
        {
            yw->_gamePaused = true;
            yw->_gamePausedTimeStamp = arg->TimeStamp;
        }
        else if ( !jipHold && yw->_coopJipRelease )
        {
            yw->_coopJipRelease = false;
            if ( yw->_gamePaused && !yw->_coopJipWasPaused )
            {
                yw->_gamePaused = false;
                arg->TimeStamp = yw->_gamePausedTimeStamp;
                return 0;
            }
        }

        if ( yw->_gamePaused )
        {
            yw->CoopPausedKeepAlive(); // the copilot must not take the pause for a lost host
            yw_NetMsgHndlLoop(yw);
        }

        jipHold = yw->_coopJipState != NC_STACK_ypaworld::COOPJIP_NONE;

        if ( yw->_coopPauseRequest > 0 && !yw->_gamePaused )
        {
            yw->_gamePaused = true;
            yw->_gamePausedTimeStamp = arg->TimeStamp;
        }
        else if ( yw->_coopPauseRequest < 0 && yw->_gamePaused && !jipHold )
        {
            yw->_gamePaused = false;
            arg->TimeStamp = yw->_gamePausedTimeStamp;
        }
        else if ( yw->_coopPauseRequest < 0 && jipHold && !yw->_coopCopilot )
            yw->CoopSendPause(true); // COOP4: a copilot resumed while another one joins: not yet

        bool had = yw->_coopPauseRequest != 0;
        yw->_coopPauseRequest = 0;

        if ( had && !yw->_gamePaused )
            return 0;
    }

    if ( !yw->_gamePaused )
    {
        if ( arg->field_8->HotKeyID == 32 || arg->field_8->KbdLastHit == Input::KC_PAUSE )
        {
            yw->_gamePaused = true;
            yw->_gamePausedTimeStamp = arg->TimeStamp;

            if ( yw->_isNetGame )
                yw->CoopSendPause(true);
        }
        return 0;
    }

    bool jipHold = yw->_coopJipState != NC_STACK_ypaworld::COOPJIP_NONE;

    if ( arg->field_8->KbdLastHit != Input::KC_NONE && !jipHold )
    {
        yw->_gamePaused = false;
        arg->TimeStamp = yw->_gamePausedTimeStamp;

        if ( yw->_isNetGame )
            yw->CoopSendPause(false);
    }
    else
    {
        GFX::Engine.BeginFrame();

        /*yw->_win3d->setRSTR_BGpen(0);

        yw->_win3d->raster_func192(NULL);*/

        vec3d a2a = yw->_viewerPosition + vec3d::OY(50000.0);

        SFXEngine::SFXe.sub_423EFC(1, a2a, vec3d(0.0), mat3x3::Ident());

        if ( arg->TimeStamp / 500 & 1 )
        {
            const std::string v6 = jipHold ? std::string("COPILOT JOINING - PLEASE WAIT") : Locale::Text::Common(Locale::CMN_PAUSED);

            CmdStream v10;
            v10.reserve(256);

            FontUA::select_tileset(&v10, 15);

            FontUA::set_xpos(&v10, 0);
            FontUA::set_center_ypos(&v10, -yw->_fontH / 2);

            FontUA::FormateCenteredSkipableItem(yw->_guiTiles[15], &v10, v6, yw->_screenSize.x);

            FontUA::set_end(&v10);

            GFX::Engine.ProcessDrawSeq(v10);
        }

        SFXEngine::SFXe.sb_0x424c74();

        GFX::Engine.EndFrame();
    }
    return 1;
}


void ypaworld_func64__sub2(NC_STACK_ypaworld *yw)
{
    yw->_playerInHSGun = false;

    if ( yw->_userRobo != yw->_userUnit )
    {
        NC_STACK_yparobo *robo = dynamic_cast<NC_STACK_yparobo *>(yw->_userRobo);

        for (World::TRoboGun &gun : robo->GetGuns())
        {
            if ( yw->_userUnit == gun.gun_obj )
                yw->_playerInHSGun = true;
        }
    }
}


void ypaworld_func64__sub9(NC_STACK_ypaworld *yw)
{
    for ( size_t i = 0; i < yw->_levelInfo.Gates.size(); i++ )
    {
        const TMapGate &gate = yw->_levelInfo.Gates[i];
        int gateState = cellArea::PT_GATEOPENED;

        if ( gate.PCell->owner == yw->_userRobo->_owner )
        {
            for( const TMapKeySector &ks : gate.KeySectors )
            {
                if (ks.PCell)
                {
                    if (ks.PCell->owner != yw->_userRobo->_owner)
                    {
                        gateState = cellArea::PT_GATECLOSED;
                        break;
                    }
                }
            }
        }
        else
        {
            gateState = cellArea::PT_GATECLOSED;
        }

        if ( gate.PCell->PurposeType != gateState )
        {
            ypaworld_arg148 arg148;
            arg148.owner = gate.PCell->owner;
            arg148.field_C = 1;
            arg148.CellId = gate.CellId;
            arg148.field_18 = 0;

            if ( gateState == cellArea::PT_GATEOPENED )
            {
                arg148.blg_ID = gate.OpenBldID;
            }
            else
            {
                arg148.blg_ID = gate.ClosedBldID;

                yw_arg159 arg159;
                arg159.unit = 0;
                arg159.Priority = 65;
                arg159.txt = Locale::Text::Feedback(Locale::FEEDBACK_GATECLOSE);
                arg159.MsgID = 24;

                yw->ypaworld_func159(&arg159);
            }

            yw->ypaworld_func148(&arg148);

            gate.PCell->PurposeType = gateState;
            gate.PCell->PurposeIndex = i;
        }

        if ( gateState == cellArea::PT_GATEOPENED )
        {
            int energ = 0;

            for ( NC_STACK_ypabact* &v8 : gate.PCell->unitsList )
            {
                if ( v8->_status != BACT_STATUS_DEAD && v8->_status != BACT_STATUS_BEAM )
                {
                    if ( v8->_bact_type != BACT_TYPES_ROBO && v8->_bact_type != BACT_TYPES_MISSLE && v8->_bact_type != BACT_TYPES_GUN )
                        energ += (v8->_energy_max + 99) / 100;
                }
            }

            if ( energ <= yw->_beamEnergyCapacity )
            {
                if ( yw->_timeStamp - yw->_msgTimestampGates > 60000 )
                {
                    yw_arg159 arg159_1;
                    arg159_1.unit = 0;
                    arg159_1.Priority = 49;
                    arg159_1.txt = Locale::Text::Feedback(Locale::FEEDBACK_GATEOPEN);
                    arg159_1.MsgID = 23;

                    yw->ypaworld_func159(&arg159_1);
                    yw->_msgTimestampGates = yw->_timeStamp;
                }
            }
            else
            {
                if ( yw->_timeStamp - yw->_msgTimestampGates > 40000 )
                {
                    yw_arg159 arg159_2;
                    arg159_2.unit = 0;
                    arg159_2.Priority = 10;
                    arg159_2.txt = Locale::Text::Feedback(Locale::FEEDBACK_GATEFULL);
                    arg159_2.MsgID = 46;

                    yw->ypaworld_func159(&arg159_2);
                    yw->_msgTimestampGates = yw->_timeStamp;
                }
            }
        }
    }
}


bool NC_STACK_ypaworld::sub_4D11C0(int id, int owner)
{
    const TMapSuperItem &sitem = _levelInfo.SuperItems[id];

    if ( sitem.PCell->owner != owner )
        return false;

    if ( sitem.KeySectors.empty() )
        return true;

    for ( const TMapKeySector &ks : sitem.KeySectors )
    {
        if ( ks.PCell->owner != owner )
            return false;
    }
    return true;
}

bool NC_STACK_ypaworld::sub_4D12A0(int owner)
{
    for ( NC_STACK_ypabact * &unit : _unitsList )
    {
        if ( unit->_bact_type == BACT_TYPES_ROBO && owner == unit->_owner )
            return true;
    }

    return false;
}

void NC_STACK_ypaworld::sub_4D16C4(int id)
{
    TMapSuperItem &sitem = _levelInfo.SuperItems[id];

    sitem.State = TMapSuperItem::STATE_INACTIVE;
    sitem.ActiveTime = 0;
    sitem.TriggerTime = 0;
    sitem.ActivateOwner = 0;
    sitem.CountDown = 0;

    ypaworld_arg148 arg148;
    arg148.owner = sitem.PCell->owner;
    arg148.blg_ID = sitem.InactiveBldID;
    arg148.field_C = 1;
    arg148.CellId = sitem.CellId;
    arg148.field_18 = 0;

    ypaworld_func148(&arg148);

    sitem.PCell->PurposeType = cellArea::PT_STOUDSON;
    sitem.PCell->PurposeIndex = id;

    yw_arg159 arg159;
    arg159.unit = NULL;
    arg159.Priority = 92;

    if ( sitem.Type == TMapSuperItem::TYPE_BOMB )
    {
        arg159.txt = Locale::Text::Feedback(Locale::FEEDBACK_BOMBDEACT);
        arg159.MsgID = 73;
    }
    else if ( sitem.Type == TMapSuperItem::TYPE_WAVE )
    {
        arg159.txt = Locale::Text::Feedback(Locale::FEEDBACK_WAVEDEACT);
        arg159.MsgID = 77;
    }
    else
    {
        arg159.MsgID = 0;
        arg159.txt = "Cant happen.";
    }

    ypaworld_func159(&arg159);
}

void NC_STACK_ypaworld::ypaworld_func64__sub19__sub0(int id)
{
    TMapSuperItem &sitem = _levelInfo.SuperItems[id];

    for( NC_STACK_ypabact * &unit : _unitsList )
    {
        if ( unit->_bact_type == BACT_TYPES_ROBO && sitem.ActivateOwner == unit->_owner )
        {
            if ( sub_4D11C0(id, sitem.ActivateOwner) )
            {
                if ( sitem.CountDown > 0 )
                    sitem.CountDown = sitem.CountDown - _frameTime;
                else
                    sub_4D1444(id);
            }
            else if ( !sitem.KeySectors.empty() )
            {
                sub_4D1594(id);
            }
            else
            {
                sub_4D12D8(id, 0);
            }
            return;
        }
    }

    sub_4D16C4(id);
}


void ypaworld_func64__sub19__sub3(NC_STACK_ypaworld *yw, int id)
{
    if ( yw->_GameShell )
    {
        TMapSuperItem &sitem = yw->_levelInfo.SuperItems[id];

        int v4 = sitem.CountDown / 1024;

        if ( v4 < 10 && v4 != sitem.LastSec )
        {
            SFXEngine::SFXe.startSound(&yw->_GameShell->samples1_info, 3);
            sitem.LastSec = v4;
        }

        int v5 = v4 / 10;
        if ( v5 != sitem.LastTenSec )
        {
            SFXEngine::SFXe.startSound(&yw->_GameShell->samples1_info, 3);
            sitem.LastTenSec = v5;
        }
    }
}

bool NC_STACK_ypaworld::sub_4D1230(int id, int a3)
{
    const TMapSuperItem &sitem = _levelInfo.SuperItems[id];

    if ( sitem.PCell->owner == a3 )
        return false;

    if ( sitem.KeySectors.empty() )
        return true;

    for ( const TMapKeySector &ks : sitem.KeySectors )
    {
        if (ks.PCell->owner == a3)
            return false;
    }

    return true;
}

void NC_STACK_ypaworld::ypaworld_func64__sub19__sub1(int id)
{
    const TMapSuperItem &sitem = _levelInfo.SuperItems[id];

    for ( NC_STACK_ypabact * &unit : _unitsList )
    {
        if ( unit->_bact_type == BACT_TYPES_ROBO && sitem.ActivateOwner == unit->_owner )
        {
            if ( sub_4D11C0(id, sitem.ActivateOwner) )
                sub_4D12D8(id, 1);
            else if ( sub_4D1230(id, sitem.ActivateOwner) )
                sub_4D16C4(id);
            return;
        }
    }

    sub_4D16C4(id);
}

void NC_STACK_ypaworld::ypaworld_func64__sub19__sub2__sub0__sub0(uint8_t activate, float a5, float a6, float a7)
{
    for(cellArea &cell : _cells)
    {
        for( NC_STACK_ypabact* &bct : cell.unitsList )
        {
            int v9 = 1;

            if ( _isNetGame )
            {
                if ( !NetSimulatesOwner(bct->_owner) || bct->_owner == activate || bct->_status == BACT_STATUS_DEAD )
                    v9 = 0;
            }
            else if ( bct->_owner == activate || bct->_status == BACT_STATUS_DEAD )
            {
                v9 = 0;
            }

            if ( v9 )
            {
                float v10 = a5 - bct->_position.x;
                float v11 = a6 - bct->_position.z;

                if ( sqrt(POW2(v10) + POW2(v11)) < a7 )
                {
                    bact_arg84 arg84;
                    arg84.energy = -22000000;
                    arg84.unit = NULL;

                    bct->ModifyEnergy(&arg84);
                }
            }
        }

    }
}

void NC_STACK_ypaworld::ypaworld_func64__sub19__sub2__sub0(int id)
{
    TMapSuperItem &sitem = _levelInfo.SuperItems[id];

    sitem.CurrentRadius = (_timeStamp - sitem.TriggerTime) * World::CVSectorLength / 2400.0;

    vec2d tmp = World::SectorIDToCenterPos2( sitem.CellId );

    float v19 = sqrt(POW2(_mapLength.x) + POW2(_mapLength.y));

    if ( sitem.CurrentRadius > 300 && sitem.CurrentRadius - sitem.LastRadius > 200 && sitem.CurrentRadius < v19 )
    {
        float v9 = (2 * sitem.CurrentRadius) * C_PI / 150.0;

        sitem.LastRadius = sitem.CurrentRadius;

        if ( v9 > 2.0 )
        {
            for (float v25 = 0.0; v25 < 6.283 ; v25 += 6.283 / v9 )
            {
                float v10 = sitem.CurrentRadius;
                float v26 = cos(v25) * v10 + tmp.x;
                float v21 = sin(v25) * v10 + tmp.y;

                if ( v26 > 600.0 && v21 < -600.0 && v26 < _mapLength.x - 600.0 && v21 > -(_mapLength.y - 600.0) )
                {
                    int v12 = _fxLimit;

                    _fxLimit = 2;

                    yw_arg129 arg129;
                    arg129.pos.x = v26;
                    arg129.pos.y = sitem.PCell->height;
                    arg129.pos.z = v21;
                    arg129.field_10 = 200000;
                    arg129.OwnerID = sitem.ActivateOwner;
                    arg129.unit = 0;

                    ypaworld_func129(&arg129);

                    _fxLimit = v12;
                }
            }
        }
    }

    ypaworld_func64__sub19__sub2__sub0__sub0(sitem.ActivateOwner, tmp.x, tmp.y, sitem.CurrentRadius);
}

void NC_STACK_ypaworld::ypaworld_func64__sub19__sub2(int id)
{
    const TMapSuperItem &sitem = _levelInfo.SuperItems[id];

    if ( !sub_4D1230(id, sitem.ActivateOwner) && sub_4D12A0(sitem.ActivateOwner) )
    {
        if ( sitem.Type == TMapSuperItem::TYPE_BOMB )
            ypaworld_func64__sub19__sub2__sub0(id);
    }
    else
    {
        sub_4D16C4(id);
    }
}

void NC_STACK_ypaworld::ypaworld_func64__sub19()
{
    for (size_t i = 0; i < _levelInfo.SuperItems.size(); i++)
    {
        const TMapSuperItem &sitem = _levelInfo.SuperItems[i];

        if ( sitem.Type != 0 )
        {
            switch ( sitem.State )
            {
            case TMapSuperItem::STATE_INACTIVE:
                if ( sub_4D11C0(i, sitem.PCell->owner) )
                {
                    if ( sub_4D12A0(sitem.PCell->owner) )
                        sub_4D12D8(i, 0);
                }
                break;

            case TMapSuperItem::STATE_ACTIVE:
                ypaworld_func64__sub19__sub0(i);
                ypaworld_func64__sub19__sub3(this, i);
                break;

            case TMapSuperItem::STATE_STOPPED:
                ypaworld_func64__sub19__sub1(i);
                break;

            case TMapSuperItem::STATE_TRIGGED:
                ypaworld_func64__sub19__sub2(i);
                break;

            default:
                break;
            }
        }
    }
}

void NC_STACK_ypaworld::VoiceMessageCalcPositionToUnit()
{
    if ( _voiceMessage.Unit == _userRobo )
    {
        _voiceMessage.Carrier.Position = _userUnit->_position;
    }
    else
    {
        vec3d tmp = _voiceMessage.Unit->_position - _userUnit->_position;

        float v11 = tmp.length();

        if ( v11 > 0.0 )
            tmp *= (100.0 / v11);

        _voiceMessage.Carrier.Position = _userUnit->_position + tmp;
    }
}

void NC_STACK_ypaworld::VoiceMessageUpdate()
{
    if ( _voiceMessage.Priority >= 0 )
    {
        if ( _voiceMessage.Unit->_status != BACT_STATUS_DEAD )
        {
            VoiceMessageCalcPositionToUnit();

            _voiceMessage.Carrier.Vector = _userUnit->_fly_dir * _userUnit->_fly_dir_length;
        }

        if ( _voiceMessage.Carrier.Sounds[0].IsEnabled() )
        {
            SFXEngine::SFXe.UpdateSoundCarrier(&_voiceMessage.Carrier);

        }
        else
            _voiceMessage.Reset();
    }
}

void ypaworld_func64__sub3(NC_STACK_ypaworld *yw)
{
    if ( yw->_userUnit->_pSector->owner != yw->_userRobo->_owner )
    {
        if ( yw->_userUnit->_pSector->owner )
        {
            if ( yw->_ownerOldCellUserUnit == yw->_userRobo->_owner || !yw->_ownerOldCellUserUnit )
            {
                if ( yw->_timeStamp - yw->_msgTimestampEnemySector > 10000 )
                {
                    yw_arg159 arg159;
                    arg159.unit = yw->_userUnit;
                    arg159.Priority = 24;
                    arg159.txt = Locale::Text::Feedback(Locale::FEEDBACK_ESECTENTER);
                    arg159.MsgID = 22;

                    yw->ypaworld_func159(&arg159);
                }

                yw->_msgTimestampEnemySector = yw->_timeStamp;
            }
        }
    }
}

void NC_STACK_ypaworld::ProfileCalcValues()
{
    _profileFramesCount++;

    if ( _profileFramesCount >= 5 )
    {
        if ( _profileVals[PFID_FPS] > 200 )
            _profileVals[PFID_FPS] = 0;

        for (size_t i = 0; i < PFID_MAX; i++)
        {
            if ( _profileVals[i] != 0 )
            {
                if ( _profileVals[i] < _profileMin[i] )
                    _profileMin[i] = _profileVals[i];

                if ( _profileVals[i] > _profileMax[i] )
                    _profileMax[i] = _profileVals[i];

                _profileTotal[i] += _profileVals[i];
            }
        }
    }
}

int NC_STACK_ypaworld::yw_RestoreVehicleData()
{
    std::string buf = fmt::sprintf("save:%s/%d.rst", _GameShell->UserName, _levelInfo.LevelID);

    ScriptParser::HandlersList parsers {
        new World::Parsers::VhclProtoParser(this),
        new World::Parsers::WeaponProtoParser(this),
        new World::Parsers::BuildProtoParser(this)
    };

    return ScriptParser::ParseFile(buf, parsers, 0);
}

void NC_STACK_ypaworld::EnableLevelPasses()
{
    // COOP 08-11: a gate that does not exist (a level won with no gates, UA_TESTWIN on level 25) read garbage
    if ( _levelInfo.State == TLevelInfo::STATE_COMPLETED && (_levelInfo.GateCompleteID < 0 || _levelInfo.GateCompleteID >= (int)_levelInfo.Gates.size()) )
    {
        ypa_log_out("EnableLevelPasses: gate %d of %d does not exist\n", _levelInfo.GateCompleteID, (int)_levelInfo.Gates.size());
        _globalMapRegions.MapRegions[ _levelInfo.LevelID ].Status = TMapRegionInfo::STATUS_COMPLETED;
    }
    else if ( _levelInfo.State == TLevelInfo::STATE_COMPLETED )
    {
        TMapGate &gate = _levelInfo.Gates[ _levelInfo.GateCompleteID ];

        _globalMapRegions.MapRegions[ _levelInfo.LevelID ].Status = TMapRegionInfo::STATUS_COMPLETED;

        for (int lvl : gate.PassToLevels)
        {
            if ( _globalMapRegions.MapRegions[ lvl ].Status == TMapRegionInfo::STATUS_DISABLED )
                _globalMapRegions.MapRegions[ lvl ].Status = TMapRegionInfo::STATUS_ENABLED;
        }
    }
    else if ( _levelInfo.State == TLevelInfo::STATE_ABORTED && !yw_RestoreVehicleData() )
    {
        ypa_log_out("yw_RestoreVehicleData() failed.\n");
    }
}

void NC_STACK_ypaworld::NetReleaseMissiles(NC_STACK_ypabact *bact)
{
    while(!bact->_missiles_list.empty())
    {
        NC_STACK_ypamissile *misl = bact->_missiles_list.front();
        bact->_missiles_list.pop_front();
        
        if ( misl->_primTtype == BACT_TGT_TYPE_UNIT )
            misl->_primT.pbact->DeleteAttacker(misl, 0);
        misl->_primTtype = BACT_TGT_TYPE_NONE; // (any kind of target: it goes to the cache of dead units)

        misl->CleanAttackersTarget();

        misl->_parent = NULL;

        ypaworld_func144(misl);

        misl->_status_flg |= BACT_STFLAG_DEATH1;
    }
}

void NC_STACK_ypaworld::sub_4F1BE8(NC_STACK_ypabact *bct)
{
    if ( bct->_bact_type == BACT_TYPES_GUN )
    {
        NC_STACK_ypagun *gun = dynamic_cast<NC_STACK_ypagun *>( bct );

        // COOP (15-11): a station gun left without its station (the copilot closed at the end of the
        // level, DeleteLevel -> NetRemove, after a game with units out of step with the host)
        if ( gun && gun->IsRoboGun() && bct->_host_station )
        {
            for (World::TRoboGun &pgun : bct->_host_station->GetGuns())
            {
                if ( bct == pgun.gun_obj )
                    pgun.gun_obj = NULL;
            }
        }
    }
}

void NC_STACK_ypaworld::NetRemove(NC_STACK_ypabact *bct)
{
    while(!bct->_kidList.empty())
    {
        NC_STACK_ypabact *cmnder = bct->_kidList.front();

        while ( !cmnder->_kidList.empty() )
        {
            NC_STACK_ypabact *slave = cmnder->_kidList.front();

            NetReleaseMissiles(slave);
            slave->CleanAttackersTarget();
            sub_4F1BE8(slave);

            slave->_status_flg |= BACT_STFLAG_DEATH1;
            slave->_status = BACT_STATUS_DEAD;

            ypaworld_func144(slave);
        }

        NetReleaseMissiles(cmnder);
        cmnder->CleanAttackersTarget();
        sub_4F1BE8(cmnder);

        cmnder->_status_flg |= BACT_STFLAG_DEATH1;
        cmnder->_status = BACT_STATUS_DEAD;

        ypaworld_func144(cmnder);
    }

    if ( bct->_bact_type == BACT_TYPES_ROBO )
    {
        NC_STACK_yparobo *robo = dynamic_cast<NC_STACK_yparobo *>(bct);

        for (World::TRoboGun &gun : robo->GetGuns())
            gun.gun_obj = NULL;
    }

    bct->CleanAttackersTarget();
    NetReleaseMissiles(bct);

    bct->_status = BACT_STATUS_DEAD;

    ypaworld_func144(bct);

    bct->_status_flg |= BACT_STFLAG_DEATH1;
}

void NC_STACK_ypaworld::ProtosFreeSounds()
{
    SFXEngine::SFXe.StopPlayingSounds();

    for (World::TVhclProto &vhcl : _vhclProtos)
    {
        for (World::TVhclSound &sfx : vhcl.sndFX)
            sfx.ClearSounds();
    }

    for (World::TWeapProto &wep : _weaponProtos)
    {
        for (World::TVhclSound &fx : wep.sndFXes)
            fx.ClearSounds();
    }

    for (World::TBuildingProto &proto : _buildProtos)
        proto.SndFX.ClearSounds();
}


void NC_STACK_ypaworld::FFeedback_Update()
{
    if ( _shellConfIsParsed )
    {
        if ( _preferences & (World::PREF_JOYDISABLE | World::PREF_FFDISABLE) )
            return;
    }

    if ( _userUnit )
    {
        if ( _timeStamp - _ffTimeStamp > 250 )
        {
            _ffTimeStamp = _timeStamp;

            if ( _userUnit->_status == BACT_STATUS_DEAD )
            {
                Input::Engine.ForceFeedback(Input::FF_STATE_UPDATE, _ffEffectType);
            }
            else
            {
                if ( _ffEffectType != -1 )
                {
                    float a1 = POW2(_userUnit->_force) - POW2(_userUnit->_mass) * 100.0;

                    if (a1 < 0.0)
                        a1 = 0.0;

                    float v17 = fabs(_userUnit->_fly_dir_length) / ( sqrt(a1) / _userUnit->_airconst_static );
                    if ( v17 >= 1.0 )
                        v17 = 1.0;
                    else if (v17 < 0.0)
                        v17 = 0.0;

                    Input::Engine.ForceFeedback(Input::FF_STATE_UPDATE, _ffEffectType,
                                                        _ffMagnitude, _ffPeriod * v17);
                }
            }
        }

        TSoundSource *top = SFXEngine::SFXe.SndGetTopShake();
        if ( top )
        {
            if ( top->StartTime == SFXEngine::SFXe.currentTime )
            {
                float p1 = top->ShkMag;
                if ( p1 > 1.0 )
                    p1 = 1.0;

                vec3d tmp = top->PCarrier->Position - _userUnit->_position;

                float p2 = top->PShkFx->time;
                float p3 = _userUnit->_rotation.AxisX().dot( tmp );
                float p4 = -_userUnit->_rotation.AxisZ().dot( tmp );

                if ( p2 > 0.0 )
                {
                    Input::Engine.ForceFeedback(Input::FF_STATE_START, Input::FF_TYPE_SHAKE,
                                                        p1, p2, p3, p4);
                }
            }
        }
    }
}

int recorder_startrec(NC_STACK_ypaworld *yw)
{
    TGameRecorder *rcrd = yw->_replayRecorder;

    rcrd->do_record = 0;
    rcrd->field_40 = 0;
    rcrd->seqn++;
    rcrd->level_id = yw->_levelInfo.LevelID;
    rcrd->frame_id = 0;
    rcrd->time = 0;
    rcrd->bacts_count = 0;
    //rcrd->field_34 = 0;
    rcrd->ainf_size = 0;

    rcrd->mfile = IFFile::UAOpenIFFile(fmt::sprintf("env:snaps/m%02d%04d.raw", yw->_levelInfo.LevelID, rcrd->seqn), "wb");

    if ( !rcrd->mfile.OK() )
    {
        return 0;
    }

    rcrd->mfile.pushChunk(TAG_SEQN, TAG_FORM, -1);
    rcrd->mfile.pushChunk(0, TAG_SINF, 4);

    rcrd->mfile.writeU16L(rcrd->seqn);
    rcrd->mfile.writeU16L(rcrd->level_id);

    rcrd->mfile.popChunk();

    rcrd->do_record = 1;
    return 1;
}

void recorder_stoprec(NC_STACK_ypaworld *yw)
{
    TGameRecorder *rcrd = yw->_replayRecorder;
    rcrd->do_record = 0;

    rcrd->mfile.popChunk();

    rcrd->mfile.close();
}

// UA_TESTSPAWN (out of UA_TESTBENCH since 17-11, so that it works in a network test too)
static void TestSpawn(NC_STACK_ypaworld *yw, int sinceMs)
{
        // UA_TESTSPAWN=<n>: at 2 s, n units for the player and n for the first enemy station, in squads of 10,
        // between the two stations so that they fight
        static bool spawned = false;
        // (SDL_getenv on Windows hands out one shared buffer: the next call overwrites it, so the number is read now)
        const char *spv = SDL_getenv("UA_TESTSPAWN");
        const bool sp = spv != NULL;
        const int spawnN = spv ? atoi(spv) : 0;
        // UA_TESTSPAWNAT=<ms> (09-12, screenshots with copilots): later than 2 s, once the others are in
        const int spawnAt = SDL_getenv("UA_TESTSPAWNAT") ? atoi(SDL_getenv("UA_TESTSPAWNAT")) : 2000;
        if ( sp && !spawned && sinceMs > spawnAt && yw->_userRobo )
        {
            NC_STACK_yparobo *mine = dynamic_cast<NC_STACK_yparobo *>(yw->_userRobo), *foe = NULL;
            for ( NC_STACK_ypabact *u : yw->_unitsList )
                if ( u->_bact_type == BACT_TYPES_ROBO && u->_owner != yw->_userRobo->_owner && u->_status != BACT_STATUS_DEAD )
                { foe = dynamic_cast<NC_STACK_yparobo *>(u); break; }
            if ( !foe && sinceMs < spawnAt + 18000 ) // (09-12) enemy stations can come in later: wait up to 20 s for one
                return;
            spawned = true;
            if ( !foe )
                ypa_log_out("TESTSPAWN: no enemy station after %d ms (%d in the units list)\n", sinceMs, (int)yw->_unitsList.size());
            int n = spawnN;
            for ( NC_STACK_yparobo *r : {mine, foe} )
            {
                if ( !r ) continue;
                int vid = -1;
                for ( NC_STACK_ypabact *k : r->GetKidList() )
                    if ( k->_bact_type != BACT_TYPES_GUN && k->_status != BACT_STATUS_DEAD ) { vid = k->_vehicleID; break; }
                if ( SDL_getenv("UA_TESTSPAWNVHCL") ) // (28-11: 7 = Warhammer, for COOP STUCK)
                    vid = atoi(SDL_getenv("UA_TESTSPAWNVHCL"));
                if ( r == mine && (vid < 0 || SDL_getenv("UA_TESTSPAWNMINE")) ) // (09-12) mine with no unit yet: UA_TESTSPAWNMINE or 2
                    vid = SDL_getenv("UA_TESTSPAWNMINE") ? atoi(SDL_getenv("UA_TESTSPAWNMINE")) : 2;
                if ( vid < 0 ) { ypa_log_out("TESTSPAWN: owner %d has no unit to copy\n", r->_owner); continue; }
                vec3d a = mine->_position, b = foe ? foe->_position : mine->_position;
                // UA_TESTSPAWNGAP=<0..1> (09-12, screenshots): the gap between both armies as a fraction of the way (0.3)
                const double gap = SDL_getenv("UA_TESTSPAWNGAP") ? atof(SDL_getenv("UA_TESTSPAWNGAP")) : 0.3;
                vec3d pos = (r == mine) ? a + (b - a) * (0.5 - gap / 2) : a + (b - a) * (0.5 + gap / 2);
                for ( int made = 0; made < n; made += 10 )
                {
                    vec3d p2 = pos; p2.x += ((made / 10) % 5 - 2) * 600.0; p2.z += ((made / 50) - 2) * 600.0;
                    yw_130arg si; si.pos_x = p2.x; si.pos_z = p2.z;
                    if ( !yw->GetSectorInfo(&si) ) continue;
                    p2.y = si.pcell->height;
                    std::vector<NC_STACK_ypabact *> before;
                    for ( NC_STACK_ypabact *k : r->GetKidList() )
                        before.push_back(k);
                    r->MakeSquad(std::vector<int>(std::min(10, n - made), vid), p2, true);
                    // MakeSquad is for loading a level, which both machines do: in a network game the others must
                    // be told, as when a station builds a unit (yparobo.cpp)
                    if ( yw->_isNetGame )
                    {
                        auto announce = [&](NC_STACK_ypabact *u, uint8_t kind, uint32_t parent, uint32_t cmd)
                        {
                            uamessage_newVhcl nv;
                            nv.msgID = UAMSG_NEWVHCL;
                            nv.owner = u->_owner;
                            nv.pos = u->_position;
                            nv.type = u->_vehicleID;
                            nv.parent = parent;
                            nv.id = u->_gid;
                            nv.kind = kind;
                            nv.commandID = cmd;
                            yw->NetBroadcastMessage(&nv, sizeof(nv), true);
                        };
                        for ( NC_STACK_ypabact *c : r->GetKidList() )
                        {
                            if ( std::find(before.begin(), before.end(), c) != before.end() )
                                continue;
                            c->_gid |= c->_owner << 24;
                            c->_commandID |= c->_owner << 24;
                            announce(c, 1, r->_gid, c->_commandID);
                            for ( NC_STACK_ypabact *s : c->GetKidList() )
                            {
                                s->_gid |= s->_owner << 24;
                                s->_commandID = c->_commandID;
                                announce(s, 2, c->_gid, c->_commandID);
                            }
                        }
                    }
                }
                ypa_log_out("TESTSPAWN: %d units of type %d for owner %d\n", n, vid, r->_owner);
            }
        }
}

// Tests: opens the map (big, 2/3 of the screen) and the Squadron Manager, as UA_TESTUI / UA_PERF_UI
static void TestOpenUi(NC_STACK_ypaworld *yw)
{
    extern tehMap robo_map;
    extern squadMan squadron_manager;
    extern void sub_4C1970(NC_STACK_ypaworld *yw, int a2);
    extern void MapRoboUpdateMapInt(NC_STACK_ypaworld *yw);
    yw->GuiWinOpen(&robo_map);
    yw->GuiWinToFront(&robo_map);
    yw->GuiWinOpen(&squadron_manager);
    yw->GuiWinToFront(&squadron_manager);
    // UA_TESTZOOM=1..4: map zoom (4 = the closest); the window, big
    if ( const char *z = SDL_getenv("UA_TESTZOOM") )
    {
        robo_map.field_1EE = atoi(z) - 1;
        sub_4C1970(yw, 1);
    }
    if ( SDL_getenv("UA_TESTMAPNOOWN") ) // the owners layer off (second button of the map)
        robo_map.field_1EC &= ~2;
    // UA_TESTMSG=<n>: n station messages on screen, as in a game (where they fall over the windows)
    if ( const char *m = SDL_getenv("UA_TESTMSG") )
    {
        for ( int i = 0; i < atoi(m); i++ )
        {
            yw_arg159 msg;
            msg.unit = yw->_userRobo;
            msg.Priority = 10;
            msg.MsgID = 0;
            msg.txt = fmt::sprintf("Test message %d: enemy units sighted in sector 12,7", i + 1);
            yw->ypaworld_func159(&msg);
        }
    }
    robo_map.w = yw->_screenSize.x * 2 / 3;
    robo_map.h = yw->_screenSize.y - yw->_upScreenBorder - yw->_downScreenBorder - 40;
    if ( yw->_userRobo )
    {
        robo_map.field_1D8 = yw->_userRobo->_position.x;
        robo_map.field_1DC = yw->_userRobo->_position.z;
    }
    MapRoboUpdateMapInt(yw);
    sub_4C1970(yw, 0); // rebuild the window for the new size
    // UA_TESTSMBIG=1: Squadron Manager enlarged (03-11: red tones when enlarged)
    if ( SDL_getenv("UA_TESTSMBIG") )
    {
        squadron_manager.x = yw->_screenSize.x * 2 / 3 + 20;
        squadron_manager.y = yw->_upScreenBorder + 20;
        squadron_manager.entryWidth = yw->_screenSize.x / 3 - 80;
        squadron_manager.shownEntries = 30;
        squadron_manager.SetRect(yw, -2, -2);
    }
    // UA_TESTESC=1: also the Esc menu (exit_menu), on top
    if ( SDL_getenv("UA_TESTESC") )
    {
        extern void ypaworld_func64__sub7__sub2__sub8(NC_STACK_ypaworld *yw);
        ypaworld_func64__sub7__sub2__sub8(yw);
        extern GuiList exit_menu;
        yw->GuiWinToFront(&exit_menu);
    }
}

void sb_0x447720(NC_STACK_ypaworld *yw, TInputState *inpt)
{
    // Tests (measuring the frame with the interface open): UA_PERF_UI=<s> opens the map and the Squadron Manager at s
    // seconds of the level (UA_TESTZOOM, UA_TESTSMBIG, UA_TESTMSG as with UA_TESTUI)
    {
        static const double perfUiAt = SDL_getenv("UA_PERF_UI") ? atof(SDL_getenv("UA_PERF_UI")) : -1.0;
        static int perfUiT0 = -1;
        if ( perfUiAt >= 0.0 && yw->_userRobo )
        {
            if ( perfUiT0 < 0 )
                perfUiT0 = yw->_timeStamp;
            if ( yw->_timeStamp - perfUiT0 >= perfUiAt * 1000.0 )
            {
                TestOpenUi(yw);
                ypa_log_out("perf: map and Squadron Manager opened\n");
                perfUiT0 = 0x7fffffff / 2; // once
            }
        }
    }
    // UA_TESTSPAWN without the bench: 2 s after the level starts
    if ( !SDL_getenv("UA_TESTBENCH") && SDL_getenv("UA_TESTSPAWN") )
    {
        static int spT0 = -1;
        if ( spT0 < 0 && yw->_userRobo )
            spT0 = yw->_timeStamp;
        if ( spT0 >= 0 )
            TestSpawn(yw, yw->_timeStamp - spT0);
    }
    // UA_TESTMG=<vehicle> (09-12, screenshots; a one-player game: in a network game FireMinigun draws nothing here):
    // 4 s after the start I get in the first unit of that vehicle (0 = any with a machine gun) and it fires its
    // machine gun straight ahead every frame
    if ( const char *mg = SDL_getenv("UA_TESTMG") )
    {
        static int mgT0 = -1;
        if ( mgT0 < 0 && yw->_userRobo )
            mgT0 = yw->_timeStamp;
        NC_STACK_ypabact *me = yw->_userUnit;
        if ( mgT0 >= 0 && yw->_timeStamp - mgT0 > 4000 && yw->_userRobo && me == yw->_userRobo )
        {
            const int want = atoi(mg);
            for ( NC_STACK_ypabact *c : yw->_userRobo->GetKidList() )
                if ( c->_mgun != -1 && c->_status != BACT_STATUS_DEAD && (!want || c->_vehicleID == want) )
                {
                    ypa_log_out("TESTMG: into %x vehicle %d\n", c->_gid, c->_vehicleID);
                    me->setBACT_viewer(false);
                    me->setBACT_inputting(false);
                    c->setBACT_viewer(true);
                    c->setBACT_inputting(true);
                    break;
                }
        }
        else if ( me && me != yw->_userRobo && me->_mgun != -1 && me->_status != BACT_STATUS_DEAD )
        {
            bact_arg105 a105;
            a105.field_0 = me->_rotation.AxisZ();
            a105.field_C = yw->_frameTime * 0.001f;
            a105.field_10 = me->_clock;
            me->FireMinigun(&a105);
        }
    }
    // Tests: UA_TESTBENCH=<s> -> no fps limit nor vsync; from 5 s to 5+<s> s of game it logs
    // the average per frame of each part (in ms) and the real fps, and exits
    if ( const char *be = SDL_getenv("UA_TESTBENCH") )
    {
        static int t0 = -1, frames = 0;
        static uint64_t sum[NC_STACK_ypaworld::PFID_MAX] = {0}, wallSum = 0, wallMax = 0, last = 0, units = 0;
        if ( t0 < 0 )
        {
            t0 = yw->_timeStamp;
            // UA_TESTBENCHFPS=<n>: with this frame limit instead of none
            const char *bf = SDL_getenv("UA_TESTBENCHFPS");
            GFX::Engine.FpsMaxTicks = bf ? 1000 / std::max(1, atoi(bf)) : 0;
            GFX::Engine.FpsPeriodUs = bf ? 1000000 / std::max(1, atoi(bf)) : 0;
            SDL_GL_SetSwapInterval(SDL_getenv("UA_TESTBENCHVSYNC") ? 1 : 0); // UA_TESTBENCHVSYNC=1: keep VSync
        }
        const int secs = std::max(1, atoi(be));
        TestSpawn(yw, yw->_timeStamp - t0);
        const int tNow = yw->_timeStamp - t0;
        uint64_t now = SDL_GetPerformanceCounter();
        // The station's view as when playing (03-11: it looked at the ground, fewer things drawn):
        // a little below the horizon, turning round once every ~16 s (the battle, the city, the sky)
        if ( yw->_userRobo && yw->_userUnit == yw->_userRobo && !SDL_getenv("UA_TESTBENCHGROUND") )
        {
            yw->_userRobo->_viewer_vert_angle = -0.12f;
            yw->_userRobo->_viewer_horiz_angle = fmodf(tNow / 1000.0f * 0.4f, 6.2831853f);
        }
        // Tests: with UA_TESTFIXEDDT the run is the same every time: a hash of every unit (position,
        // energy, status, owner, in list order) every 100 frames compares two builds frame by frame
        if ( SDL_getenv("UA_TESTFIXEDDT") )
        {
            static int hashFrame = 0;
            static const int hashEvery = SDL_getenv("UA_TESTHASHEVERY") ? 1 : 100;
            if ( ++hashFrame % hashEvery == 0 )
            {
                uint64_t h = 1469598103934665603ULL;
                int cnt = 0;
                auto mix = [&](const void *p, size_t n){ for (size_t i = 0; i < n; i++) { h ^= ((const uint8_t *)p)[i]; h *= 1099511628211ULL; } };
                static const int dumpAt = SDL_getenv("UA_TESTHASHDUMP") ? atoi(SDL_getenv("UA_TESTHASHDUMP")) : -1;
                std::function<void(NC_STACK_ypabact *)> add = [&](NC_STACK_ypabact *u)
                {
                    cnt++;
                    if ( hashFrame == dumpAt )
                        ypa_log_out("TESTDUMP %d id %u type %d own %d st %d en %d pos %.9g %.9g %.9g\n", cnt, u->_gid, u->_bact_type, u->_owner,
                                    u->_status, u->_energy, u->_position.x, u->_position.y, u->_position.z);
                    if ( hashFrame == dumpAt )
                        ypa_log_out("TESTDUMP2 %d fly %.9g %.9g %.9g len %.9g stflg %x ai %x\n", cnt, u->_fly_dir.x, u->_fly_dir.y, u->_fly_dir.z, u->_fly_dir_length, u->_status_flg, u->_AI_time1);
                    mix(&u->_position, sizeof(u->_position));
                    mix(&u->_energy, sizeof(u->_energy));
                    mix(&u->_status, sizeof(u->_status));
                    mix(&u->_owner, sizeof(u->_owner));
                    mix(&u->_rotation, sizeof(u->_rotation));
                    mix(&u->_fly_dir, sizeof(u->_fly_dir));
                    mix(&u->_fly_dir_length, sizeof(u->_fly_dir_length));
                    mix(&u->_status_flg, sizeof(u->_status_flg));
                    for ( NC_STACK_ypabact *k : u->GetKidList() )
                        add(k);
                };
                for ( NC_STACK_ypabact *u : yw->_unitsList )
                    add(u);
                ypa_log_out("TESTHASH frame %d t %d units %d hash %016llx\n", hashFrame, tNow, cnt, (unsigned long long)h);
            }
        }
        // COOP: every frame (also before 5 s: first sights, loads) for the slow ones
        struct Slow { uint64_t us; int t; uint32_t part[NC_STACK_ypaworld::PFID_MAX]; };
        static std::vector<uint64_t> times, gaps;
        static std::vector<Slow> slow;
        if ( last )
        {
            uint64_t d = (now - last) * 1000000 / SDL_GetPerformanceFrequency();
            Slow sl; sl.us = d; sl.t = tNow;
            for (int i = 0; i < NC_STACK_ypaworld::PFID_MAX; i++) sl.part[i] = yw->_profileVals[i];
            slow.push_back(sl);
            std::sort(slow.begin(), slow.end(), [](const Slow &a, const Slow &b){ return a.us > b.us; });
            if ( slow.size() > 12 ) slow.pop_back();
            if ( tNow > 5000 ) { times.push_back(d); gaps.push_back(GFX::Engine.PresentGapUs); }
        }
        if ( tNow > 5000 && last )
        {
            uint64_t d = (now - last) * 1000000 / SDL_GetPerformanceFrequency();
            wallSum += d; wallMax = std::max(wallMax, d); frames++;
            for (int i = 0; i < NC_STACK_ypaworld::PFID_MAX; i++) sum[i] += yw->_profileVals[i];
            units += yw->_unitsList.size();
        }
        last = now;
        if ( tNow > 5000 + secs * 1000 && frames )
        {
            ypa_log_out("TESTBENCH frames %d  fps %.1f  frame %.2f ms (max %.2f)  units %d  polys %d\n", frames,
                        frames * 1e6 / wallSum, wallSum / 1000.0 / frames, wallMax / 1000.0, (int)(units / frames), (int)(sum[NC_STACK_ypaworld::PFID_POLYGONS] / frames));
            ypa_log_out("TESTBENCH game/real time %.4f\n", (tNow - 5000) / 1024.0 / (wallSum / 1e6));
            if ( !times.empty() )
            {
                std::vector<uint64_t> st = times;
                std::sort(st.begin(), st.end());
                auto pc = [&](double q){ return st[std::min(st.size() - 1, (size_t)(q * st.size()))] / 1000.0; };
                ypa_log_out("TESTBENCH frame ms: median %.2f  p99 %.2f  p99.9 %.2f  max %.2f\n", pc(0.5), pc(0.99), pc(0.999), st.back() / 1000.0);
                std::vector<uint64_t> sg = gaps;
                std::sort(sg.begin(), sg.end());
                auto pg = [&](double q){ return sg[std::min(sg.size() - 1, (size_t)(q * sg.size()))] / 1000.0; };
                ypa_log_out("TESTBENCH image gap ms: p1 %.2f  median %.2f  p99 %.2f  p99.9 %.2f  max %.2f\n", pg(0.01), pg(0.5), pg(0.99), pg(0.999), sg.back() / 1000.0);
            }
            for (const Slow &sl : slow) // whole run: when (ms of game) and the parts (ms)
                ypa_log_out("TESTBENCH slow %.2f ms at %d ms: all %.1f ai %.1f render %.1f gui %.1f newgui %.1f net %.1f\n", sl.us / 1000.0, sl.t,
                            sl.part[NC_STACK_ypaworld::PFID_FRAMETIME] / 10.0, sl.part[NC_STACK_ypaworld::PFID_UPDATETIME] / 10.0,
                            sl.part[NC_STACK_ypaworld::PFID_RENDERTIME] / 10.0, sl.part[NC_STACK_ypaworld::PFID_GUITIME] / 10.0,
                            sl.part[NC_STACK_ypaworld::PFID_NEWGUITIME] / 10.0, sl.part[NC_STACK_ypaworld::PFID_NETTIME] / 10.0);
            static const char *nm[] = {"fps", "all", "mark", "gui", "ai", "render", "net", "polys", "newgui"};
            for (int i = 1; i < NC_STACK_ypaworld::PFID_MAX; i++)
                if ( i != NC_STACK_ypaworld::PFID_POLYGONS )
                    ypa_log_out("TESTBENCH %-7s %.2f ms\n", nm[i], sum[i] / 10.0 / frames);
            exit(0);
        }
    }

    // Tests: UA_TESTDEBRIEF=1 with UA_TESTLEVEL=N: won after 3 s with an invented history
    // UA_TESTDEBRIEFREAL=<ms>: the real history instead: the level plays by itself until then (UA_TESTFIXEDDT to go faster)
    static uint32_t dbT0 = yw->_timeStamp; // the clock may not start at 0
    // (read once: SDL_getenv uses one static buffer on Windows, the next call overwrites the value)
    static const int dbRealMs = SDL_getenv("UA_TESTDEBRIEFREAL") ? atoi(SDL_getenv("UA_TESTDEBRIEFREAL")) : 0;
    if ( SDL_getenv("UA_TESTDEBRIEF") && yw->_userRobo && (int)(yw->_timeStamp - dbT0) > (dbRealMs ? dbRealMs : 3000) && yw->_levelInfo.State == TLevelInfo::STATE_PLAYING && !yw->_levelInfo.Gates.empty() )
    {
        ypa_log_out("TESTDEBRIEF: won at %d, clock from %d\n", (int)yw->_timeStamp, (int)dbT0);
        yw_testTakeGems(yw);
        if ( !dbRealMs )
            yw_testDebriefHistory(yw);
        yw->_levelInfo.GateCompleteID = 0;
        yw->_levelInfo.State = TLevelInfo::STATE_COMPLETED;
    }

    // Tests: UA_TESTWIN=<ms>: the level is won that long after it starts, by the normal path (videos, debriefing,
    // next campaign); only the player who holds the end of the level (not the coop copilot)
    static const int testWinMs = SDL_getenv("UA_TESTWIN") ? atoi(SDL_getenv("UA_TESTWIN")) : 0;
    static bool testWon = false; // only the first level (the next one is what comes after)
    // UA_TESTCAMPAIGN: every level is won (a new level = its frame count starts again)
    static const bool testWinAll = SDL_getenv("UA_TESTCAMPAIGN") != NULL;
    static uint32_t testWinFrames = 0;
    if ( testWinAll && yw->_framesElapsed < testWinFrames )
    {
        testWon = false;
        dbT0 = yw->_timeStamp;
    }
    testWinFrames = yw->_framesElapsed;
    // a level with no gate (the training ones: their script ends them) is won too under UA_TESTCAMPAIGN, also
    // with UA_TESTWINREAL (which needs a gate)
    static const int testWinRealMs = SDL_getenv("UA_TESTWINREAL") ? atoi(SDL_getenv("UA_TESTWINREAL")) : 0;
    const int winMsNow = yw->_levelInfo.Gates.empty() ? (testWinAll ? (testWinMs ? testWinMs : testWinRealMs) : 0) : testWinMs;
    if ( winMsNow && !testWon && yw->_userRobo && !yw->_coopCopilot && (int)(yw->_timeStamp - dbT0) > winMsNow && yw->_levelInfo.State == TLevelInfo::STATE_PLAYING )
    {
        testWon = true;
        // UA_TESTCAMPAIGN: the gate that opens a level still closed, so that every branch is played
        int gate = 0;
        if ( testWinAll )
        {
            std::string gl;
            bool found = false;
            for (size_t g = 0; g < yw->_levelInfo.Gates.size(); g++)
            {
                gl += fmt::sprintf(" [%d:", (int)g);
                for (int lvl : yw->_levelInfo.Gates[g].PassToLevels)
                {
                    gl += fmt::sprintf(" %d", lvl);
                    if ( !found && lvl > 0 && lvl < (int)yw->_globalMapRegions.MapRegions.size() && yw->_globalMapRegions.MapRegions[lvl].Status == TMapRegionInfo::STATUS_DISABLED )
                    {
                        found = true;
                        gate = g;
                    }
                }
                gl += "]";
            }
            ypa_log_out("TESTWIN: gates of level %d:%s -> gate %d\n", yw->_levelInfo.LevelID, gl.c_str(), gate);
        }
        ypa_log_out("TESTWIN: level %d won\n", yw->_levelInfo.LevelID);
        yw_testTakeGems(yw);
        if ( !yw->CoopRequestEnd(TLevelInfo::STATE_COMPLETED, gate) ) // coop: as a gate does (history to the copilot first)
        {
            yw->_levelInfo.GateCompleteID = gate;
            yw->_levelInfo.State = TLevelInfo::STATE_COMPLETED;
        }
    }

    // Tests: UA_TESTKILLROBO=<ms>: the first enemy station with units dies that long after the start, by the
    // normal path (plasma, release 25 s later and its message to the copilot)
    static const int testKillMs = SDL_getenv("UA_TESTKILLROBO") ? atoi(SDL_getenv("UA_TESTKILLROBO")) : 0;
    static bool testKilled = false;
    if ( testKillMs && !testKilled && yw->_userRobo && !yw->_coopCopilot && (int)(yw->_timeStamp - dbT0) > testKillMs )
    {
        testKilled = true;
        // UA_TESTKILLROBOBY=<owner>: that side's station is the killer (and the victim another enemy one)
        const int byOwner = SDL_getenv("UA_TESTKILLROBOBY") ? atoi(SDL_getenv("UA_TESTKILLROBOBY")) : 0;
        NC_STACK_ypabact *killer = yw->_userRobo;
        for ( NC_STACK_ypabact* &bct : yw->_unitsList )
            if ( byOwner && bct->_bact_type == BACT_TYPES_ROBO && bct->_owner == byOwner )
                killer = bct;
        for ( NC_STACK_ypabact* &bct : yw->_unitsList )
        {
            if ( bct->_bact_type == BACT_TYPES_ROBO && bct->_owner != yw->_userRobo->_owner && bct != killer && !bct->_kidList.empty() )
            {
                ypa_log_out("TESTKILLROBO: station %x owner %d, %d squads\n", bct->_gid, bct->_owner, (int)bct->_kidList.size());
                bact_arg84 kill;
                kill.energy = -100000000;
                kill.unit = killer;
                bct->ModifyEnergy(&kill);
                break;
            }
        }
    }

    // Tests: UA_TESTKILLMYSTATION=<ms> (host): our own station dies that long after the start (an enemy station is
    // the killer). UA_TESTCOPEXIT=<ms> (copilot): that long after the station is gone, Exit in the Esc menu (24-11)
    static const int testKillMineMs = SDL_getenv("UA_TESTKILLMYSTATION") ? atoi(SDL_getenv("UA_TESTKILLMYSTATION")) : 0;
    static bool testKilledMine = false;
    if ( testKillMineMs && !testKilledMine && yw->_userRobo && !yw->_coopCopilot && (int)(yw->_timeStamp - dbT0) > testKillMineMs )
    {
        testKilledMine = true;
        NC_STACK_ypabact *killer = NULL;
        for ( NC_STACK_ypabact* &bct : yw->_unitsList )
            if ( bct->_bact_type == BACT_TYPES_ROBO && bct->_owner != yw->_userRobo->_owner )
                killer = bct;
        ypa_log_out("TESTKILLMYSTATION: station %x owner %d\n", yw->_userRobo->_gid, yw->_userRobo->_owner);
        bact_arg84 kill;
        kill.energy = -100000000;
        kill.unit = killer;
        yw->_userRobo->ModifyEnergy(&kill);
    }
    static const int testCopExitMs = SDL_getenv("UA_TESTCOPEXIT") ? atoi(SDL_getenv("UA_TESTCOPEXIT")) : 0;
    static int testCopDeadAt = -1;
    if ( testCopExitMs && yw->_coopCopilot && yw->_isNetGame && testCopDeadAt != -2 && yw->CoopStationDead() )
    {
        if ( testCopDeadAt < 0 )
            testCopDeadAt = yw->_timeStamp;
        else if ( (int)(yw->_timeStamp - testCopDeadAt) > testCopExitMs )
        {
            testCopDeadAt = -2;
            ypa_log_out("TESTCOPEXIT: Exit with the station dead\n");
            if ( !yw->CoopCopilotAskEnd() ) // as case 8 of the exit menu (yw_game_ui.cpp)
            {
                yw->_levelInfo.State = TLevelInfo::STATE_ABORTED;
                yw->NetSendExitMsg(1);
            }
        }
    }

    // Tests: UA_TESTCOPQUIT=<ms> (copilot): Exit in the Esc menu that long after the level starts, station alive or
    // not, as case 8 of the exit menu (24-11: it leaves alone -> title; the others see "has left the game (quit)")
    static const int testCopQuitMs = SDL_getenv("UA_TESTCOPQUIT") ? atoi(SDL_getenv("UA_TESTCOPQUIT")) : 0;
    static bool testCopQuitDone = false;
    if ( testCopQuitMs && !testCopQuitDone && yw->_coopCopilot && yw->_isNetGame && (int)yw->_timeStamp > testCopQuitMs )
    {
        testCopQuitDone = true;
        ypa_log_out("TESTCOPQUIT: Exit\n");
        if ( !yw->CoopCopilotAskEnd() )
        {
            yw->_levelInfo.State = TLevelInfo::STATE_ABORTED;
            yw->NetSendExitMsg(1);
        }
    }

    // Tests: UA_TESTHOSTRESTART=<ms> (host): Restart in the Esc menu that long after the start of the first level,
    // dead station or not, as case 11 of the exit menu (yw_game_ui.cpp) (24-11)
    static const int testHostRestartMs = SDL_getenv("UA_TESTHOSTRESTART") ? atoi(SDL_getenv("UA_TESTHOSTRESTART")) : 0;
    static bool testHostRestarted = false;
    // (-1: just after the end of the level went out, before the copilots confirm it)
    if ( testHostRestartMs && !testHostRestarted && !yw->_coopCopilot && yw->_isNetGame && yw->_coopCampaign
         && (testHostRestartMs < 0 ? yw->_coopEndSent : (int)(yw->_timeStamp - dbT0) > testHostRestartMs) )
    {
        testHostRestarted = true;
        ypa_log_out("TESTHOSTRESTART: Restart (state %d, station dead %d, end sent %d)\n", yw->_levelInfo.State, yw->CoopStationDead() ? 1 : 0, yw->_coopEndSent ? 1 : 0);
        yw->CoopHostRestart();
    }

    // Tests: UA_TESTKILLSTATIONGUNS=<ms> (host): the guns of our own station die that long after the start (then an
    // Update to a copilot must not bring them back, 18-11)
    static const int testKillSgMs = SDL_getenv("UA_TESTKILLSTATIONGUNS") ? atoi(SDL_getenv("UA_TESTKILLSTATIONGUNS")) : 0;
    static bool testKilledSg = false;
    if ( testKillSgMs && !testKilledSg && yw->_userRobo && !yw->_coopCopilot && (int)(yw->_timeStamp - dbT0) > testKillSgMs )
    {
        testKilledSg = true;
        NC_STACK_yparobo *r = dynamic_cast<NC_STACK_yparobo *>(yw->_userRobo);
        int n = 0;
        if ( r )
            for ( World::TRoboGun &g : r->GetGuns() )
                if ( g.gun_obj && g.gun_obj->_status != BACT_STATUS_DEAD )
                {
                    bact_arg84 kill;
                    kill.energy = -100000000;
                    kill.unit = NULL;
                    g.gun_obj->ModifyEnergy(&kill);
                    n++;
                }
        ypa_log_out("TESTKILLSTATIONGUNS: %d guns of our station killed\n", n);
    }

    // Tests: UA_TESTKILLROBOS=<ms>,<every ms>: from <ms> on, every <every> ms a living enemy station dies (the next one
    // of the same owner first: two of an owner in a row is the case that left their sectors to nobody). Logs the
    // sectors of the dead owner and of the players before and after
    {
        static int krMs = 0, krEvery = 0, krNext = 0;
        static bool krInit = false;
        if ( !krInit )
        {
            krInit = true;
            if ( const char *e = SDL_getenv("UA_TESTKILLROBOS") )
            {
                const std::string s = e;
                krMs = atoi(s.c_str());
                const size_t c = s.find(',');
                krEvery = c == std::string::npos ? 8000 : atoi(s.c_str() + c + 1);
                krNext = krMs;
            }
        }
        const int krT = (int)(yw->_timeStamp - dbT0);
        if ( krMs && yw->_userRobo && !yw->_coopCopilot && krT > krNext && yw->_levelInfo.State == TLevelInfo::STATE_PLAYING )
        {
            krNext = krT + krEvery;
            static int lastOwner = -1;
            NC_STACK_ypabact *victim = NULL;
            int alive = 0;
            for ( NC_STACK_ypabact *bct : yw->_unitsList )
            {
                if ( bct->_bact_type != BACT_TYPES_ROBO || bct->_owner == yw->_userRobo->_owner || bct->_status == BACT_STATUS_DEAD
                     || (bct->_status_flg & (BACT_STFLAG_DEATH1 | BACT_STFLAG_DEATH2)) )
                    continue;
                alive++;
                if ( !victim || (bct->_owner == lastOwner && victim->_owner != lastOwner) )
                    victim = bct;
            }
            if ( victim )
            {
                auto count = [&](int owner)
                {
                    int n = 0;
                    for ( int sy = 0; sy < yw->_mapSize.y; sy++ )
                        for ( int sx = 0; sx < yw->_mapSize.x; sx++ )
                            if ( yw->_cells(sx, sy).owner == owner )
                                n++;
                    return n;
                };
                const int vo = victim->_owner, mo = yw->_userRobo->_owner;
                const uint32_t vg = victim->_gid;
                const int vb = count(vo), mb = count(mo);
                lastOwner = vo;
                bact_arg84 kill;
                kill.energy = -100000000;
                kill.unit = yw->_userRobo;
                victim->ModifyEnergy(&kill);
                int left = 0;
                for ( NC_STACK_ypabact *bct : yw->_unitsList )
                    if ( bct->_bact_type == BACT_TYPES_ROBO && bct->_owner == vo && bct->_status != BACT_STATUS_DEAD
                         && !(bct->_status_flg & (BACT_STFLAG_DEATH1 | BACT_STFLAG_DEATH2)) )
                        left++;
                const int va = count(vo), ma = count(mo);
                ypa_log_out("TESTKILLROBOS: station %x owner %d killed at %d ms (%d enemy stations were alive, %d of that owner left): its sectors %d -> %d, ours %d -> %d%s\n",
                            vg, vo, krT, alive, left, vb, va, mb, ma, (left == 0 && va != 0) ? "  SECTORS NOT HANDED OVER (BAD)" : "");
            }
        }
    }

    // Tests: UA_TESTKILLDRIVEN=<ms> (host): every <ms> the unit a copilot drives dies (as shot down), to see what its
    // player does next: jump to the next one, back to the station
    {
        static const int kdMs = SDL_getenv("UA_TESTKILLDRIVEN") ? atoi(SDL_getenv("UA_TESTKILLDRIVEN")) : 0;
        static int kdNext = kdMs;
        const int kdT = (int)(yw->_timeStamp - dbT0);
        if ( kdMs && yw->_userRobo && !yw->_coopCopilot && yw->_isCoop && kdT > kdNext )
        {
            kdNext = kdT + kdMs;
            std::vector<NC_STACK_ypabact *> driven;
            for ( NC_STACK_ypabact *c : yw->_userRobo->GetKidList() )
            {
                if ( yw->CoopIsRemoteSim(c) )
                    driven.push_back(c);
                for ( NC_STACK_ypabact *k : c->GetKidList() )
                    if ( yw->CoopIsRemoteSim(k) )
                        driven.push_back(k);
            }
            for ( NC_STACK_ypabact *u : driven )
            {
                ypa_log_out("TESTKILLDRIVEN: unit %x (type %d) driven by a copilot dies at %d ms\n", u->_gid, u->_bact_type, kdT);
                bact_arg84 kill;
                kill.energy = -100000000;
                kill.unit = NULL;
                u->ModifyEnergy(&kill);
            }
        }
    }

    // Tests: UA_TESTSYNC=<ms>: what this machine believes, for comparing the logs of host and copilot: sectors per
    // owner, and every live unit (gid, owner, position, energy), on several lines
    static const int testSyncMs = SDL_getenv("UA_TESTSYNC") ? atoi(SDL_getenv("UA_TESTSYNC")) : 0;
    if ( testSyncMs && yw->_userRobo && yw->_levelInfo.State == TLevelInfo::STATE_PLAYING )
    {
        static uint32_t nextSync = 0;
        const uint32_t nowSync = SDL_GetTicks();
        if ( nowSync >= nextSync )
        {
            nextSync = nowSync + testSyncMs;
            int sectors[8] = {0};
            for ( int sy = 0; sy < yw->_mapSize.y; sy++ )
                for ( int sx = 0; sx < yw->_mapSize.x; sx++ )
                    sectors[ yw->_cells(sx, sy).owner & 7 ]++;
            std::string line;
            int total = 0;
            std::function<void(NC_STACK_ypabact *)> addUnit = [&](NC_STACK_ypabact *u)
            {
                if ( u->_status != BACT_STATUS_DEAD )
                {
                    total++;
                    line += fmt::sprintf(" %x:%d:%d:%.0f:%.0f:%d:%x", u->_gid, u->_owner, u->_bact_type, u->_position.x, u->_position.z, u->_energy, u->_parent ? u->_parent->_gid : 0);
                    if ( line.size() > 400 )
                    {
                        ypa_log_out("TESTSYNCU%s\n", line.c_str());
                        line.clear();
                    }
                }
                for ( NC_STACK_ypabact *k : u->GetKidList() )
                    addUnit(k);
            };
            ypa_log_out("TESTSYNC begin level %d game %d sectors %d %d %d %d %d %d %d %d\n", yw->_levelInfo.LevelID, (int)yw->_timeStamp, sectors[0], sectors[1],
                        sectors[2], sectors[3], sectors[4], sectors[5], sectors[6], sectors[7]);
            // buildings: every sector that is not plain ground, x,y:purpose:type:owner (08-11, to compare building)
            {
                std::string bl;
                for ( int sy = 0; sy < yw->_mapSize.y; sy++ )
                    for ( int sx = 0; sx < yw->_mapSize.x; sx++ )
                    {
                        const cellArea &c = yw->_cells(sx, sy);
                        if ( c.PurposeType != cellArea::PT_NONE )
                            bl += fmt::sprintf(" %d,%d:%d:%d:%d", sx, sy, (int)c.PurposeType, c.type_id, (int)c.owner);
                        if ( bl.size() > 400 )
                        {
                            ypa_log_out("TESTSYNCB%s\n", bl.c_str());
                            bl.clear();
                        }
                    }
                if ( !bl.empty() )
                    ypa_log_out("TESTSYNCB%s\n", bl.c_str());
            }
            for ( NC_STACK_ypabact *u : yw->_unitsList )
                addUnit(u);
            if ( !line.empty() )
                ypa_log_out("TESTSYNCU%s\n", line.c_str());
            ypa_log_out("TESTSYNC end units %d\n", total);
        }
    }

    // Tests of the copilot's unit (coop):
    // UA_TESTDRIVE=<ms>: the copilot gets in a unit that long after the start, and every 12 s in one of another
    // type; for 4 s it logs its height over the ground. UA_TESTFORCEUPD=<ms>: every <ms> it asks for an Update.
    // UA_TESTSSBOGUS=<ms> (host): every <ms> a state message of a unit nobody has.
    // UA_TESTREORG3=<ms> (host): a squad is ordered under a slave, as the late copy of the copilot does.
    if ( yw->_isCoop && yw->_userRobo )
    {
        const int tMs = (int)(yw->_timeStamp - dbT0);

        static const int drvMs = SDL_getenv("UA_TESTDRIVE") ? atoi(SDL_getenv("UA_TESTDRIVE")) : 0;
        // UA_TESTDRIVEBATTLE=1 (09-12, screenshots): instead, the unit of ours nearest to an enemy unit (within 2500),
        // looked for every second until there is one; it stays in it, and takes another one if it dies
        static const bool drvBattle = SDL_getenv("UA_TESTDRIVEBATTLE") != NULL;
        if ( drvMs && drvBattle && (yw->_coopCopilot || SDL_getenv("UA_TESTDRIVEHOST")) && tMs > drvMs && yw->_userUnit )
        {
            static int nextTry = 0;
            NC_STACK_ypabact *me = yw->_userUnit;
            const bool inOne = me != yw->_userRobo && me->_status != BACT_STATUS_DEAD && me->CoopAlive();
            if ( !inOne && tMs >= nextTry )
            {
                nextTry = tMs + 1000;
                auto fighter = [](NC_STACK_ypabact *u)
                {
                    return u->_status != BACT_STATUS_DEAD && u->_status != BACT_STATUS_CREATE && u->_bact_type != BACT_TYPES_ROBO
                           && u->_bact_type != BACT_TYPES_GUN && u->_bact_type != BACT_TYPES_MISSLE;
                };
                std::vector<NC_STACK_ypabact *> foes;
                for ( NC_STACK_ypabact *st : yw->_unitsList )
                    if ( st->_owner != yw->_userRobo->_owner )
                        for ( NC_STACK_ypabact *c : st->GetKidList() )
                        {
                            if ( fighter(c) ) foes.push_back(c);
                            for ( NC_STACK_ypabact *s : c->GetKidList() )
                                if ( fighter(s) ) foes.push_back(s);
                        }
                NC_STACK_ypabact *best = NULL;
                double bestD = 2500.0;
                auto consider = [&](NC_STACK_ypabact *u)
                {
                    if ( !fighter(u) || (u->_status != BACT_STATUS_NORMAL && u->_status != BACT_STATUS_IDLE) || yw->CoopTakenByOther(u) )
                        return;
                    for ( NC_STACK_ypabact *f : foes )
                    {
                        const double d = (u->_position - f->_position).length();
                        if ( d < bestD ) { bestD = d; best = u; }
                    }
                };
                for ( NC_STACK_ypabact *c : yw->_userRobo->GetKidList() )
                {
                    consider(c);
                    for ( NC_STACK_ypabact *s : c->GetKidList() )
                        consider(s);
                }
                if ( best )
                {
                    ypa_log_out("TESTDRIVE: battle, into %x vehicle %d, enemy at %.0f\n", best->_gid, best->_vehicleID, bestD);
                    me->setBACT_viewer(false);
                    me->setBACT_inputting(false);
                    best->setBACT_viewer(true);
                    best->setBACT_inputting(true);
                }
            }
        }
        else if ( drvMs && (yw->_coopCopilot || SDL_getenv("UA_TESTDRIVEHOST")) && tMs > drvMs && yw->_userUnit )
        {
            static int nextAt = 0, logUntil = 0, lastLog = 0;
            static std::vector<int> used;
            if ( tMs >= nextAt )
            {
                nextAt = tMs + 12000;
                for ( NC_STACK_ypabact *comm : yw->_userRobo->GetKidList() )
                {
                    if ( comm->_status != BACT_STATUS_NORMAL && comm->_status != BACT_STATUS_IDLE )
                        continue;
                    if ( comm->_bact_type == BACT_TYPES_GUN || std::find(used.begin(), used.end(), (int)comm->_vehicleID) != used.end() )
                        continue;
                    if ( yw->CoopTakenByOther(comm) ) // as a click: not the unit another player has
                        continue;
                    used.push_back(comm->_vehicleID);
                    ypa_log_out("TESTDRIVE: into %x, vehicle %d, type %d\n", comm->_gid, comm->_vehicleID, comm->_bact_type);
                    yw->_userUnit->setBACT_viewer(false);
                    yw->_userUnit->setBACT_inputting(false);
                    comm->setBACT_viewer(true);
                    comm->setBACT_inputting(true);
                    logUntil = tMs + 4000;
                    break;
                }
            }
            if ( tMs < logUntil && tMs - lastLog >= 500 && yw->_userUnit != yw->_userRobo )
            {
                lastLog = tMs;
                NC_STACK_ypabact *u = yw->_userUnit;
                yw_130arg sec;
                sec.pos_x = u->_position.x;
                sec.pos_z = u->_position.z;
                float ground = yw->GetSectorInfo(&sec) ? sec.pcell->height : 0.0f;
                ypa_log_out("TESTDRIVE: %x at y %.0f sector height %.0f, status %d, land %d, thraction %.0f, coopDrive %d\n", u->_gid, u->_position.y, ground,
                            u->_status, (u->_status_flg & BACT_STFLAG_LAND) ? 1 : 0, u->_thraction, (int)u->_coopDrive);
            }
        }

        // UA_TESTPUSH=<weapon> (host): every 5 s a missile of that weapon hits the aircraft a copilot drives (Impact())
        static const int pushWpn = SDL_getenv("UA_TESTPUSH") ? atoi(SDL_getenv("UA_TESTPUSH")) : 0;
        static int nextPush = 0;
        if ( pushWpn && !yw->_coopCopilot && yw->_isNetGame && tMs >= nextPush )
        {
            for ( cellArea &cell : yw->_cells )
                for ( NC_STACK_ypabact* &u : cell.unitsList )
                    if ( tMs >= nextPush && yw->CoopIsRemoteSim(u) && u->_bact_type != BACT_TYPES_TANK && u->_bact_type != BACT_TYPES_CAR
                         && u->_bact_type != BACT_TYPES_GUN && u->_bact_type != BACT_TYPES_HOVER && u->_bact_type != BACT_TYPES_ROBO )
                    {
                        nextPush = tMs + 5000;
                        ypaworld_arg146 a147;
                        a147.vehicle_id = pushWpn;
                        a147.pos = u->_position;
                        if ( NC_STACK_ypamissile *m = yw->ypaworld_func147(&a147) )
                        {
                            m->_owner = u->_owner == 2 ? 3 : 2;
                            m->_fly_dir = u->_rotation.AxisZ() * -1.0;
                            m->_fly_dir_length = yw->_weaponProtos.at(pushWpn).start_speed;
                            ypa_log_out("TESTPUSH: weapon %d on %x vehicle %d type %d mass %.0f: mass %.0f speed %.0f\n", pushWpn, u->_gid, u->_vehicleID,
                                        u->_bact_type, u->_mass, m->_mass, m->_fly_dir_length);
                            m->Impact();
                            m->_kidRef.Detach();
                            m->_parent = NULL;
                            yw->ypaworld_func144(m);
                        }
                        break;
                    }
        }

        // UA_TESTFF=<1 missiles, 2 machine gun>: the unit I drive goes next to one of ours another player drives and
        // fires at it (friendly fire); the log says its energy
        static const int ffMode = SDL_getenv("UA_TESTFF") ? atoi(SDL_getenv("UA_TESTFF")) : 0;
        if ( ffMode && yw->_isNetGame && yw->_userUnit && yw->_userUnit != yw->_userRobo && yw->_userUnit->CoopAlive() )
        {
            static int ffNext = 0, ffLog = 0, ffShots = 0;
            NC_STACK_ypabact *me = yw->_userUnit, *tgt = NULL;
            for ( NC_STACK_ypabact *comm : yw->_userRobo->GetKidList() )
                if ( comm != me && comm->_bact_type != BACT_TYPES_GUN && comm->CoopAlive() && yw->CoopTakenByOther(comm) )
                    tgt = comm;
            if ( tgt )
            {
                const bool fire = ffMode == 2 || tMs >= ffNext;
                vec3d dir = tgt->_rotation.AxisZ();
                if ( fire )
                {
                    const vec3d at = tgt->_position - dir * 200.0;
                    yw_130arg sec;
                    sec.pos_x = at.x;
                    sec.pos_z = at.z;
                    if ( yw->GetSectorInfo(&sec) )
                    {
                        me->_position = at;
                        me->_old_pos = at;
                        if ( me->_pSector != sec.pcell )
                        {
                            me->_cellRef.Detach();
                            me->_pSector = sec.pcell;
                            me->_cellRef = sec.pcell->unitsList.push_back(me);
                        }
                        me->_rotation.SetZ(dir);
                        me->_rotation.SetX(tgt->_rotation.AxisX());
                        me->_rotation.SetY(tgt->_rotation.AxisY());
                    }
                    if ( yw->_coopCopilot )
                        yw->_coopDriveScope++;
                    if ( ffMode == 2 )
                    {
                        bact_arg105 a105;
                        a105.field_0 = dir;
                        a105.field_C = 0.016;
                        a105.field_10 = me->_clock;
                        me->FireMinigun(&a105);
                        ffShots++;
                    }
                    else
                    {
                        ffNext = tMs + 1000;
                        bact_arg79 a79;
                        a79.direction = dir;
                        a79.tgType = BACT_TGT_TYPE_DRCT;
                        a79.tgt_pos = dir;
                        a79.weapon = me->_weapon;
                        a79.g_time = me->_clock;
                        a79.start_point = vec3d(0.0, 0.0, 0.0);
                        a79.flags = 0;
                        me->_energy = me->_energy_max;
                        ffShots += me->LaunchMissile(&a79) ? 1 : 0;
                    }
                    if ( yw->_coopCopilot )
                        yw->_coopDriveScope--;
                }
                if ( tMs >= ffLog )
                {
                    ffLog = tMs + 1000;
                    ypa_log_out("TESTFF: mode %d shots %d from %x vehicle %d on %x vehicle %d type %d, energy %d of %d\n", ffMode, ffShots,
                                me->_gid, me->_vehicleID, tgt->_gid, tgt->_vehicleID, tgt->_bact_type, tgt->_energy, tgt->_energy_max);
                }
            }
        }

        // UA_TESTPLASMA=1: the unit I drive stays on the plasma of a dead enemy station
        if ( SDL_getenv("UA_TESTPLASMA") && yw->_userUnit && yw->_userUnit != yw->_userRobo )
        {
            for ( NC_STACK_ypabact *r : yw->_unitsList )
            {
                if ( r->_bact_type == BACT_TYPES_ROBO && r->_owner != yw->_userRobo->_owner && r->_status == BACT_STATUS_DEAD && (r->_vp_extra[0].flags & EVPROTO_FLAG_ACTIVE) )
                {
                    yw->_userUnit->_position = r->_position;
                    break;
                }
            }
        }

        // UA_TESTROAM=<ms> (28-11, station machine): every <ms> from 5 s, each squad of mine (no guns) goes to a random
        // sector, across buildings and mountains (for COOP STUCK)
        if ( const char *roam = SDL_getenv("UA_TESTROAM") )
        {
            static int nextRoam = 5000;
            const int every = std::max(1000, atoi(roam));
            if ( !yw->_coopCopilot && yw->_userRobo && tMs > nextRoam && yw->_mapSize.x > 3 && yw->_mapSize.y > 3 )
            {
                nextRoam = tMs + every;
                int n = 0;
                for ( NC_STACK_ypabact *c : yw->_userRobo->_kidList )
                {
                    if ( c->_bact_type == BACT_TYPES_GUN || c->_status == BACT_STATUS_DEAD || c->_coopDrive != NC_STACK_ypabact::COOPDRIVE_NONE ||
                         (c->_oflags & BACT_OFLAG_USERINPT) )
                        continue;
                    int sx = 1 + rand() % (yw->_mapSize.x - 2), sy = 1 + rand() % (yw->_mapSize.y - 2);
                    setTarget_msg t;
                    t.tgt_type = BACT_TGT_TYPE_CELL;
                    t.priority = 0;
                    t.tgt_pos = vec3d((sx + 0.5) * World::CVSectorLength, 0.0, -(sy + 0.5) * World::CVSectorLength);
                    ypa_log_out("TESTROAM: %x vehicle %d type %d status %d at %d,%d -> sector %d,%d\n", c->_gid, c->_vehicleID, c->_bact_type,
                                c->_status, (int)c->_position.x, (int)c->_position.z, sx, sy);
                    c->SetTarget(&t);
                    for ( NC_STACK_ypabact *k : c->_kidList )
                        k->CopyTargetOf(c);
                    n++;
                }
                ypa_log_out("TESTROAM: %d squads sent at %d\n", n, tMs);
            }
        }

        // UA_TESTPLASMAPICK=1 (27-11, both machines, with UA_TESTDRIVE): from 20 s, every 6 s, the host halves the unit the
        // copilot drives and kills an enemy unit next to it; the copilot goes onto the plasma and logs its energy when it changes
        if ( SDL_getenv("UA_TESTPLASMAPICK") && yw->_isCoop && yw->_userRobo && tMs > 20000 )
        {
            if ( !yw->_coopCopilot )
            {
                static int nextKill = 20000;
                NC_STACK_ypabact *drv = NULL;
                for ( NC_STACK_ypabact *c : yw->_userRobo->_kidList )
                {
                    if ( c->_coopDrive == NC_STACK_ypabact::COOPDRIVE_REMOTE ) drv = c;
                    for ( NC_STACK_ypabact *k : c->_kidList )
                        if ( k->_coopDrive == NC_STACK_ypabact::COOPDRIVE_REMOTE ) drv = k;
                }
                if ( drv && tMs > nextKill )
                {
                    nextKill = tMs + 6000;
                    NC_STACK_ypabact *vic = NULL;
                    for ( NC_STACK_ypabact *r : yw->_unitsList )
                    {
                        if ( r->_bact_type != BACT_TYPES_ROBO || r->_owner == yw->_userRobo->_owner || r->_owner == 0 )
                            continue;
                        for ( NC_STACK_ypabact *c : r->_kidList )
                            if ( !vic && c->_status != BACT_STATUS_DEAD && c->_bact_type != BACT_TYPES_GUN && c->_energy_max > 10000 )
                                vic = c;
                    }
                    if ( vic )
                    {
                        drv->_energy = drv->_energy_max / 2;
                        vic->_position = drv->_position + vec3d(250.0, 0.0, 0.0);
                        vic->_old_pos = vic->_position;
                        bact_arg84 kill;
                        kill.energy = -vic->_energy - 1;
                        kill.unit = yw->_userRobo;
                        vic->ModifyEnergy(&kill);
                        ypa_log_out("TESTPLASMAPICK host: %x halved to %d, killed %x (max %d) at %d\n", drv->_gid, drv->_energy, vic->_gid, vic->_energy_max, tMs);
                    }
                }
            }
            else if ( yw->_userUnit && yw->_userUnit != yw->_userRobo && yw->_userUnit->_coopDrive == NC_STACK_ypabact::COOPDRIVE_LOCAL )
            {
                NC_STACK_ypabact *u = yw->_userUnit;
                for ( NC_STACK_ypabact *r : yw->_unitsList )
                    for ( NC_STACK_ypabact *c : r->_kidList )
                        if ( c->_status == BACT_STATUS_DEAD && (c->_vp_extra[0].flags & EVPROTO_FLAG_ACTIVE) && c->_scale_time > 0 &&
                             r->_owner != yw->_userRobo->_owner && (c->_position - u->_position).length() < 1500.0 )
                        {
                            u->_position = c->_position;
                            u->_old_pos = c->_position;
                        }
                static int lastE = -1;
                if ( u->_energy != lastE )
                {
                    ypa_log_out("TESTPLASMAPICK join: %x energy %d -> %d at %d\n", u->_gid, lastE, u->_energy, tMs);
                    lastE = u->_energy;
                }
            }
        }

        static const int updMs = SDL_getenv("UA_TESTFORCEUPD") ? atoi(SDL_getenv("UA_TESTFORCEUPD")) : 0;
        if ( updMs && yw->_coopCopilot && yw->_GameShell )
        {
            static int nextUpd = updMs;
            if ( tMs > nextUpd )
            {
                nextUpd = tMs + updMs;
                uamessage_requpdate rq;
                rq.msgID = UAMSG_REQUPDATE;
                rq.owner = yw->_GameShell->netPlayerOwner;
                yw->NetSendMessage(&rq, sizeof(rq), yw->_GameShell->netPlayers[yw->_coopStationOwner].Name, true);
                ypa_log_out("TESTFORCEUPD: asked\n");
            }
        }

        static const int bogusMs = SDL_getenv("UA_TESTSSBOGUS") ? atoi(SDL_getenv("UA_TESTSSBOGUS")) : 0;
        if ( bogusMs && !yw->_coopCopilot )
        {
            static int nextBogus = bogusMs;
            if ( tMs > nextBogus )
            {
                nextBogus = tMs + bogusMs;
                uamessage_setState ss;
                ss.msgID = UAMSG_SETSTATE;
                ss.owner = yw->_userRobo->_owner;
                ss.id = 0x01FFFFF0;
                ss.newStatus = BACT_STATUS_NOPE;
                ss.setFlags = 0;
                ss.unsetFlags = 0;
                ss.classID = BACT_TYPES_TANK;
                yw->NetBroadcastMessage(&ss, sizeof(ss), true);
            }
        }

        static const int reorgMs = SDL_getenv("UA_TESTREORG3") ? atoi(SDL_getenv("UA_TESTREORG3")) : 0;
        static bool reorgDone = false;
        if ( reorgMs && !reorgDone && !yw->_coopCopilot && tMs > reorgMs )
        {
            NC_STACK_ypabact *slave = NULL, *other = NULL;
            for ( NC_STACK_ypabact *comm : yw->_userRobo->GetKidList() )
            {
                if ( comm->_bact_type == BACT_TYPES_GUN || comm->_status == BACT_STATUS_DEAD )
                    continue;
                if ( !slave && !comm->GetKidList().empty() )
                    slave = comm->GetKidList().front();
                else if ( !other )
                    other = comm;
            }
            if ( slave && other )
            {
                reorgDone = true;
                ypa_log_out("TESTREORG3: squad %x under the slave %x\n", other->_gid, slave->_gid);
                bact_arg109 arg;
                arg.field_0 = 4;
                arg.field_4 = other;
                yw->CoopReorganize(slave, &arg);
                int deep = 0;
                for ( NC_STACK_ypabact *comm : yw->_userRobo->GetKidList() )
                    for ( NC_STACK_ypabact *s : comm->GetKidList() )
                        deep += (int)s->GetKidList().size();
                ypa_log_out("TESTREORG3: %d units on a third level\n", deep);
            }
        }
    }

    // Remaster (tests): UA_TESTSHOT=<name> -> at 17 s of game saves env:snaps/<name>.ppm
    // and exits (without touching the camera: same view with and without HD to compare).
    if ( const char *shotEnv = SDL_getenv("UA_TESTSHOT") )
    {
        const std::string shot = shotEnv; // SDL_getenv uses a static buffer on Windows
        // UA_TESTUI=1: opens the map and the Squadron Manager before the shot (HUD mock-ups)
        static bool uiOpened = false;
        static int t0 = -1; // the level may come from a save with the clock already running
        if ( t0 < 0 ) t0 = yw->_timeStamp;
        const int tNow = yw->_timeStamp - t0;
        // fps from 13 to 17 s (with the UI open), in the log
        static int fpsN = 0, fpsSum = 0;
        if ( tNow > 13000 && tNow < 17000 ) { fpsN++; fpsSum += yw->_FPS; }
        else if ( tNow >= 17000 && fpsN ) { ypa_log_out("TESTFPS %d (%d frames)\n", fpsSum / fpsN, fpsN); fpsN = 0; }
        if ( !uiOpened && SDL_getenv("UA_TESTUI") && yw->_userRobo && tNow > 12000 )
        {
            uiOpened = true;
            TestOpenUi(yw);
        }
        // UA_TESTSWAP=1: at 10 s it gets into the first own unit and at 12 s back into the station
        // (04-11: with VSync the HUD blinks when going back from a vehicle to the station); with UA_TESTBURST
        // and UA_TESTBURSTAT=11800 the frames of the change can be seen
        if ( SDL_getenv("UA_TESTSWAP") && yw->_userRobo )
        {
            static int swapStage = 0;
            if ( swapStage == 0 && tNow > 10000 && yw->_userUnit == yw->_userRobo )
            {
                for ( NC_STACK_ypabact *k : yw->_userRobo->GetKidList() )
                {
                    if ( k->_bact_type == BACT_TYPES_GUN || k->_status == BACT_STATUS_DEAD )
                        continue;
                    yw->_userUnit->setBACT_viewer(false);
                    yw->_userUnit->setBACT_inputting(false);
                    k->setBACT_viewer(true);
                    k->setBACT_inputting(true);
                    swapStage = 1;
                    ypa_log_out("TESTSWAP: to unit at %d\n", tNow);
                    break;
                }
            }
            else if ( swapStage == 1 && tNow > 12000 && yw->_userUnit != yw->_userRobo && !SDL_getenv("UA_TESTHUDALL") )
            {
                yw->_userUnit->setBACT_viewer(false);
                yw->_userUnit->setBACT_inputting(false);
                yw->_userRobo->setBACT_viewer(true);
                yw->_userRobo->setBACT_inputting(true);
                swapStage = 2;
                ypa_log_out("TESTSWAP: back to the station at %d\n", tNow);
            }
        }
        // UA_TESTUNIT=1: at 10 s it gets into the first own unit with a weapon (crosshair tests)
        static bool unitTaken = false;
        if ( !unitTaken && SDL_getenv("UA_TESTUNIT") && yw->_userRobo && yw->_userUnit && (yw->_userUnit == yw->_userRobo || yw->_userUnit->_bact_type == BACT_TYPES_GUN) && tNow > 10000 )
        {
            for ( NC_STACK_ypabact *k : yw->_userRobo->GetKidList() )
            {
                if ( k->_bact_type == BACT_TYPES_GUN || k->_status == BACT_STATUS_DEAD || k->_weapon == -1 )
                    continue;
                unitTaken = true;
                yw->_userUnit->setBACT_viewer(false);
                yw->_userUnit->setBACT_inputting(false);
                k->setBACT_viewer(true);
                k->setBACT_inputting(true);
                break;
            }
        }
        // UA_TESTGUN: the unit I drive fires its machine gun from 11 s. 1 = at an enemy put 400 ahead of it (it dies
        // at UA_TESTGUNKILL ms, if given: its plasma), 2 = at the ground, 3 = at the sky (out of range)
        // UA_TESTPIP=1 (with UA_TESTUNIT): from 12 s, every 2.5 s, the unit's weapon fired with the camera key
        // (the small window of the shot in Remastered)
        if ( SDL_getenv("UA_TESTPIP") && yw->_userUnit && yw->_userUnit != yw->_userRobo && yw->_userUnit->_weapon != -1 && tNow > 12000 )
        {
            static int pipNext = 0;
            if ( tNow >= pipNext )
            {
                pipNext = tNow + 2500;
                NC_STACK_ypabact *u = yw->_userUnit;
                bact_arg79 a79;
                a79.direction = u->_rotation.AxisZ() + vec3d(0, 0.08, 0);
                a79.direction.normalise();
                a79.tgType = BACT_TGT_TYPE_DRCT;
                a79.tgt_pos = a79.direction;
                a79.weapon = u->_weapon;
                a79.g_time = u->_clock;
                a79.start_point = u->_fire_pos;
                a79.flags = 1 | 2;
                u->LaunchMissile(&a79);
                ypa_log_out("TESTPIP fired at %d, pip %p\n", tNow, (void *)yw->_pipMissile);
            }
        }
        if ( const char *gunEnv = SDL_getenv("UA_TESTGUN") )
        {
            const int gunMode = atoi(gunEnv);
            static int gunKill = SDL_getenv("UA_TESTGUNKILL") ? atoi(SDL_getenv("UA_TESTGUNKILL")) : 0;
            static NC_STACK_ypabact *gunTgt = NULL;
            static vec3d gunTgtAt;
            static vec3d gunHold;
            static bool gunHeld = false;
            NC_STACK_ypabact *u = yw->_userUnit;
            if ( u && u != yw->_userRobo && tNow > 11000 && u->_mgun != -1 )
            {
                // held still, high in the air: nobody of ours in the line, and the plasma stays in view
                if ( !gunHeld )
                {
                    gunHeld = true;
                    gunHold = u->_position;
                    gunHold.y -= 350.0;
                }
                u->_position = gunHold;
                u->_old_pos = gunHold;
                u->_fly_dir_length = 0.0;
                static int gunLogAt = 0;
                if ( tNow > gunLogAt )
                {
                    gunLogAt = tNow + 1000;
                    ypa_log_out("TESTGUN at %d: since enemy hit %d, ally %d, miss %d\n", tNow, yw->_timeStamp - yw->_coopGunHitAt, yw->_timeStamp - yw->_coopGunAllyAt, yw->_timeStamp - yw->_coopGunMissAt);
                    if ( gunTgt )
                        ypa_log_out("TESTGUN target: type %d status %d land %d extra %d left %d, %.0f %.0f %.0f (me %.0f %.0f %.0f)\n", gunTgt->_bact_type, gunTgt->_status, (gunTgt->_status_flg & BACT_STFLAG_LAND) ? 1 : 0, gunTgt->_vp_extra[0].flags, gunTgt->_scale_time, gunTgt->_position.x, gunTgt->_position.y, gunTgt->_position.z, u->_position.x, u->_position.y, u->_position.z);
                }
                vec3d dir = u->_rotation.AxisZ();
                if ( gunMode == 1 )
                {
                    if ( !gunTgt )
                    {
                        for ( NC_STACK_ypabact *e : yw->_unitsList )
                            if ( e->_owner != u->_owner && e->_bact_type == BACT_TYPES_ROBO )
                                for ( NC_STACK_ypabact *k : e->GetKidList() )
                                    if ( !gunTgt && k->_status != BACT_STATUS_DEAD && k->_bact_type != BACT_TYPES_GUN )
                                        gunTgt = k;
                        gunTgtAt = u->_position + dir * 400.0;
                    }
                    if ( gunTgt && gunTgt->_status != BACT_STATUS_DEAD )
                    {
                        gunTgt->_position = gunTgtAt;
                        gunTgt->_old_pos = gunTgtAt;
                        yw_130arg sec;
                        sec.pos_x = gunTgtAt.x;
                        sec.pos_z = gunTgtAt.z;
                        if ( yw->GetSectorInfo(&sec) && gunTgt->_pSector != sec.pcell )
                        {
                            gunTgt->_cellRef.Detach();
                            gunTgt->_pSector = sec.pcell;
                            gunTgt->_cellRef = sec.pcell->unitsList.push_back(gunTgt);
                        }
                        dir = gunTgtAt - u->_position;
                        dir.normalise();
                        if ( gunKill && tNow > gunKill )
                        {
                            bact_arg84 killIt;
                            killIt.unit = u;
                            killIt.energy = -gunTgt->_energy - 1;
                            gunTgt->ModifyEnergy(&killIt);
                        }
                    }
                }
                else
                {
                    dir.y += gunMode == 2 ? 0.9 : -0.6;
                    dir.normalise();
                }
                if ( !gunKill || tNow <= gunKill )
                {
                    bact_arg105 a105;
                    a105.field_0 = dir;
                    a105.field_C = 0.016;
                    a105.field_10 = u->_clock;
                    u->FireMinigun(&a105);
                }
            }
        }
        // UA_TESTFX=<n>: explosions to look at (04-11). At 6 s, n own units and n of the first enemy
        // station in front of the camera of the station, facing each other; the camera stays on them.
        // UA_TESTFXSHOTS=<k>: from UA_TESTFXAT ms after they appear (3000), k shots, one every
        // UA_TESTFXEVERY frames (3): env:snaps/<shot>_fx<i>.ppm
        if ( const char *fxn = SDL_getenv("UA_TESTFX") )
        {
            static bool fxDone = false;
            static vec3d fxAt;
            static int fxT0 = -1, fxShot = 0, fxFrame = 0;
            NC_STACK_yparobo *mine = dynamic_cast<NC_STACK_yparobo *>(yw->_userRobo);
            if ( mine && yw->_userUnit == mine )
            {
                mine->_viewer_horiz_angle = 0.0f;
                mine->_viewer_vert_angle = -0.18f;
            }
            NC_STACK_yparobo *foe = NULL;
            if ( mine && !fxDone && tNow > 6000 )
                for ( NC_STACK_ypabact *u : yw->_unitsList )
                    if ( u->_bact_type == BACT_TYPES_ROBO && u->_owner != mine->_owner && u->_status != BACT_STATUS_DEAD )
                    { foe = dynamic_cast<NC_STACK_yparobo *>(u); break; }
            // the enemy station may come later than the start (08-11): wait for it up to 60 s
            if ( mine && !fxDone && tNow > 6000 && (foe || tNow > 60000) )
            {
                fxDone = true;
                vec3d fwd = mine->_rotation.AxisZ(); fwd.y = 0.0;
                if ( fwd.length() < 0.01 ) fwd = vec3d(0.0, 0.0, 1.0);
                fwd.normalise();
                fxT0 = tNow;
                fxAt = mine->_position + fwd * 700.0;
                int n = std::max(1, atoi(fxn));
                for ( NC_STACK_yparobo *r : {mine, foe} )
                {
                    if ( !r ) { ypa_log_out("TESTFX: no enemy station\n"); continue; }
                    int vid = -1;
                    for ( NC_STACK_ypabact *k : r->GetKidList() )
                        if ( k->_bact_type != BACT_TYPES_GUN && k->_status != BACT_STATUS_DEAD ) { vid = k->_vehicleID; break; }
                    if ( vid < 0 ) { ypa_log_out("TESTFX: owner %d has no unit to copy\n", r->_owner); continue; }
                    vec3d p2 = fxAt + fwd * (r == mine ? -250.0 : 250.0);
                    yw_130arg si; si.pos_x = p2.x; si.pos_z = p2.z;
                    if ( !yw->GetSectorInfo(&si) ) continue;
                    p2.y = si.pcell->height;
                    r->MakeSquad(std::vector<int>(n, vid), p2, true);
                    ypa_log_out("TESTFX: %d units of type %d for owner %d\n", n, vid, r->_owner);
                }
            }
            auto envInt = [](const char *n, int def) { const char *v = SDL_getenv(n); return v ? atoi(v) : def; }; // SDL_getenv: one static buffer on Windows
            // UA_TESTFXFAKE=1: no battle needed: every 700 ms, from left to right, a shot hit (kind 2, radius 40),
            // a unit dying (kind 0, radius 50), a big death (kind 1) and a bullet on the ground (kind 4)
            static int fakeNext = 0;
            if ( fxT0 >= 0 && envInt("UA_TESTFXFAKE", 0) && tNow >= fakeNext )
            {
                fakeNext = tNow + 700;
                vec3d side = mine ? mine->_rotation.AxisX() : vec3d(1.0, 0.0, 0.0);
                side.y = 0.0;
                const int kinds[4] = {2, 0, 1, 4};
                const float radii[4] = {40.0f, 50.0f, 50.0f, 0.0f};
                for ( int k = 0; k < 4; k++ )
                {
                    vec3d p = fxAt + side * (-450.0 + 300.0 * k);
                    yw_130arg si; si.pos_x = p.x; si.pos_z = p.z;
                    if ( yw->GetSectorInfo(&si) ) p.y = si.pcell->height - 20.0;
                    HdFx::Spawn(p, radii[k], kinds[k], yw->_timeStamp);
                }
            }
            // UA_TESTFXKILL=<ms>: that long after they appear, every unit near the spot dies (to look at the plasma)
            static bool fxKilled = false;
            if ( fxT0 >= 0 && !fxKilled && envInt("UA_TESTFXKILL", 0) && tNow - fxT0 > envInt("UA_TESTFXKILL", 0) )
            {
                fxKilled = true;
                std::vector<NC_STACK_ypabact *> nearUnits;
                std::function<void(NC_STACK_ypabact *)> findNear = [&](NC_STACK_ypabact *u)
                {
                    for ( NC_STACK_ypabact *k : u->GetKidList() )
                        findNear(k);
                    if ( u->_bact_type != BACT_TYPES_ROBO && u->_bact_type != BACT_TYPES_GUN && u->_status != BACT_STATUS_DEAD &&
                         (u->_position.XZ() - fxAt.XZ()).length() < 900.0 )
                        nearUnits.push_back(u);
                };
                for ( NC_STACK_ypabact *u : yw->_unitsList )
                    findNear(u);
                for ( NC_STACK_ypabact *u : nearUnits )
                {
                    bact_arg84 kill;
                    kill.energy = -u->_energy - 1;
                    kill.unit = yw->_userRobo;
                    u->ModifyEnergy(&kill);
                }
                ypa_log_out("TESTFX: killed the units at %d\n", tNow);
            }
            const int fxShots = envInt("UA_TESTFXSHOTS", 0), fxAtMs = envInt("UA_TESTFXAT", 3000), fxEvery = std::max(1, envInt("UA_TESTFXEVERY", 3));
            if ( fxShots && fxT0 >= 0 && tNow - fxT0 > fxAtMs && fxShot < fxShots && (fxFrame++ % fxEvery) == 0 )
                GFX::Engine.SaveScreenshot( fmt::sprintf("env:snaps/%s_fx%d", shot.c_str(), fxShot++) );
        }
        // UA_TESTBURST=N: from 13 s (UA_TESTBURSTAT=ms), one shot every UA_TESTBURSTEVERY frames (1)
        // (N of them): env:snaps/<shot>_b<i>.ppm (looking for frames where a window is missing, 04-11)
        if ( const char *bn = SDL_getenv("UA_TESTBURST") )
        {
            static int burst = 0, burstFrame = 0;
            const int burstN = atoi(bn); // SDL_getenv: one static buffer on Windows
            const char *ba = SDL_getenv("UA_TESTBURSTAT");
            const int burstAt = ba ? atoi(ba) : 13000;
            const char *be2 = SDL_getenv("UA_TESTBURSTEVERY");
            const int every = be2 ? std::max(1, atoi(be2)) : 1;
            if ( yw->_userRobo && tNow > burstAt && burst < burstN && (burstFrame++ % every) == 0 )
            {
                GFX::Engine.SaveScreenshot( fmt::sprintf("env:snaps/%s_b%d", shot.c_str(), burst) );
                burst++;
                // UA_TESTMAPTOGGLE=1: the map opens and closes between shots (blinks doing that fast)
                if ( SDL_getenv("UA_TESTMAPTOGGLE") )
                {
                    extern tehMap robo_map;
                    if ( robo_map.IsOpen() )
                        yw->GuiWinClose(&robo_map);
                    else
                    {
                        yw->GuiWinOpen(&robo_map);
                        yw->GuiWinToFront(&robo_map);
                    }
                }
            }
        }
        // UA_TESTCREATE=1: opens the create-unit list (bottom bar) and saves 8 shots in a row
        // env:snaps/<shot>_c0..7.ppm (04-11: the list blinked)
        if ( SDL_getenv("UA_TESTCREATE") && yw->_userRobo && tNow > 11000 )
        {
            extern GuiList gui_lstvw;
            extern bzd bzda;
            static int createStage = 0;
            if ( createStage == 0 && (bzda.field_1CC & 2) )
            {
                createStage = 1;
                if ( SDL_getenv("UA_TESTCREATEMANY") ) // more vehicles than the test profile has
                {
                    extern void ypaworld_func64__sub16(NC_STACK_ypaworld *yw);
                    const size_t many = std::max(9, atoi(SDL_getenv("UA_TESTCREATEMANY"))); // how many vehicles
                    for (size_t v = 1; v < many && v < yw->_vhclProtos.size(); v++)
                        yw->_vhclProtos[v].disable_enable_bitmask |= 1 << yw->_userRobo->_owner;
                    ypaworld_func64__sub16(yw);
                }
                yw->GuiWinOpen( &gui_lstvw );
                gui_lstvw.listFlags |= (GuiList::GLIST_FLAG_IN_SELECT | GuiList::GLIST_FLAG_NO_SCROLL);
                bzda.field_1D0 = atoi(SDL_getenv("UA_TESTCREATE")) == 4 ? 4 : 2; // 4: buildings
                if ( SDL_getenv("UA_TESTCREATEFIRST") ) // scrolled that far
                    gui_lstvw.firstShownEntries = atoi(SDL_getenv("UA_TESTCREATEFIRST"));
            }
            else if ( SDL_getenv("UA_TESTCREATESPIN") && createStage >= 1 && createStage <= 40 && tNow > 15000 )
            {
                // turning towards the horizon, one shot per frame (04-11: the list blinks like that)
                yw->_userRobo->_viewer_horiz_angle += 0.05f;
                yw->_userRobo->_viewer_vert_angle = 0.0f;
                GFX::Engine.SaveScreenshot( fmt::sprintf("env:snaps/%s_c%d", shot.c_str(), createStage - 1) );
                createStage++;
            }
            else if ( !SDL_getenv("UA_TESTCREATESPIN") && createStage >= 1 && createStage <= 8 && tNow > 15000 + 130 * createStage )
            {
                GFX::Engine.SaveScreenshot( fmt::sprintf("env:snaps/%s_c%d", shot.c_str(), createStage - 1) );
                createStage++;
            }
        }
        if ( uiOpened && yw->_userRobo && tNow > 16500 )
        {
            extern void yw_testDumpMap(NC_STACK_ypaworld *yw, const std::string &name);
            static bool dumped = false;
            if ( !dumped ) { dumped = true; yw_testDumpMap(yw, shot); GFX::Engine.TileDump = new std::map<uint32_t, std::string>; }
        }
        const int shotAtMs = SDL_getenv("UA_TESTSHOTAT") ? atoi(SDL_getenv("UA_TESTSHOTAT")) : 17000; // ms of game; later for long bursts
        // UA_TESTSHOTEVERY=<ms>,<n> (09-12, screenshots): n shots <ms> apart from UA_TESTSHOTAT on (<name>_0..n-1),
        // then the exit
        static int everyMs = -1, everyN = 0, everyDone = 0, everyNext = 0;
        if ( everyMs < 0 )
        {
            everyMs = 0;
            if ( const char *ev = SDL_getenv("UA_TESTSHOTEVERY") )
                sscanf(ev, "%d,%d", &everyMs, &everyN);
        }
        if ( everyMs > 0 && everyN > 0 && yw->_userRobo && tNow > shotAtMs )
        {
            if ( tNow >= everyNext )
            {
                everyNext = tNow + everyMs;
                GFX::Engine.SaveScreenshot( fmt::sprintf("env:snaps/%s_%d", shot.c_str(), everyDone) );
                if ( ++everyDone >= everyN )
                    exit(0);
            }
        }
        else if ( yw->_userRobo && tNow > shotAtMs )
        {
            GFX::Engine.SaveScreenshot( fmt::sprintf("env:snaps/%s", shot.c_str()) );
            if ( GFX::Engine.TileDump )
            {
                if ( FSMgr::FileHandle *f = uaOpenFileAlloc(fmt::sprintf("env:snaps/%s_tiles.txt", shot.c_str()), "w") )
                {
                    for (const auto &t : *GFX::Engine.TileDump)
                        f->printf("%s\n", t.second.c_str());
                    delete f;
                }
            }
            exit(0);
        }
    }

    if ( inpt->KbdLastHit == Input::KC_NUMMUL && (inpt->ClickInf.flag & TClickBoxInf::FLAG_RM_HOLD || yw->_easyCheatKeys) )
    {
        sub_4476AC(yw);

        yw_arg159 info_msg;
        info_msg.txt = "Screenshot saved.";
        info_msg.unit = NULL;
        info_msg.Priority = 100;
        info_msg.MsgID = 0;

        yw->ypaworld_func159(&info_msg);
    }


    if ( yw->_screenShotSeq )
    {
        if ( inpt->KbdLastHit == Input::KC_NUMDIV && (inpt->ClickInf.flag & TClickBoxInf::FLAG_RM_HOLD || yw->_easyCheatKeys) )
        {
            yw->_screenShotSeq = false;

            yw_arg159 info_msg;
            info_msg.txt = "Screenshotting: stopped.";
            info_msg.unit = NULL;
            info_msg.Priority = 100;
            info_msg.MsgID = 0;

            yw->ypaworld_func159(&info_msg);
        }

        GFX::Engine.SaveScreenshot( fmt::sprintf("env:snaps/s%d_%04d", yw->_screenShotSeqId, yw->_screenShotSeqFrame) );
        
        yw->_screenShotSeqFrame++;
    }
    else if ( inpt->KbdLastHit == Input::KC_NUMDIV && (inpt->ClickInf.flag & 0x100 || yw->_easyCheatKeys) )
    {
        yw->_screenShotSeqFrame = 0;
        yw->_screenShotSeq = true;
        yw->_screenShotSeqId++;

        yw_arg159 info_msg;
        info_msg.txt = "Screenshotting: started.";
        info_msg.unit = NULL;
        info_msg.Priority = 100;
        info_msg.MsgID = 0;

        yw->ypaworld_func159(&info_msg);
    }

    if ( yw->_replayRecorder->do_record )
    {
        if ( inpt->KbdLastHit == Input::KC_NUMMINUS && (inpt->ClickInf.flag & TClickBoxInf::FLAG_RM_HOLD || yw->_easyCheatKeys) )
        {
            recorder_stoprec(yw);

            yw_arg159 info_msg;
            info_msg.txt = "Replay recordering: stopped.";
            info_msg.unit = NULL;
            info_msg.Priority = 100;
            info_msg.MsgID = 0;

            yw->ypaworld_func159(&info_msg);
        }

    }
    else
    {
        if ( inpt->KbdLastHit == Input::KC_NUMMINUS && (inpt->ClickInf.flag & TClickBoxInf::FLAG_RM_HOLD || yw->_easyCheatKeys) )
        {
            recorder_startrec(yw);

            yw_arg159 info_msg;
            info_msg.txt = "Replay recordering: started.";
            info_msg.unit = NULL;
            info_msg.Priority = 100;
            info_msg.MsgID = 0;

            yw->ypaworld_func159(&info_msg);
        }
    }
}

void recorder_update_time(NC_STACK_ypaworld *yw, int dtime)
{
    yw->_replayRecorder->time += dtime;
    yw->_replayRecorder->field_40 -= dtime;
}


void NC_STACK_ypaworld::recorder_store_bact( TGameRecorder *rcrd, World::MissileList &bct_lst)
{
    for( NC_STACK_ypamissile * &bact : bct_lst )
    {
        if ( bact->_gid >= 0xFFFF || bact == _userRobo )
        {
            if ( rcrd->bacts_count < rcrd->bacts.size() )
            {
                rcrd->bacts[ rcrd->bacts_count ] = bact;
                rcrd->bacts_count++;
            }

            recorder_store_bact(rcrd, bact->_missiles_list);
            recorder_store_bact(rcrd, bact->_kidList);
        }
    }
}

void NC_STACK_ypaworld::recorder_store_bact( TGameRecorder *rcrd, World::RefBactList &bct_lst)
{
    for( NC_STACK_ypabact * &bact : bct_lst )
    {
        if ( bact->_gid >= 0xFFFF || bact == _userRobo )
        {
            if ( rcrd->bacts_count < rcrd->bacts.size() )
            {
                rcrd->bacts[ rcrd->bacts_count ] = bact;
                rcrd->bacts_count++;
            }

            recorder_store_bact(rcrd, bact->_missiles_list);
            recorder_store_bact(rcrd, bact->_kidList);
        }
    }
}


void NC_STACK_ypaworld::recorder_world_to_frame(TGameRecorder *rcrd)
{
    rcrd->bacts_count = 0;
    recorder_store_bact(rcrd, _unitsList);

    std::sort(rcrd->bacts.begin(), rcrd->bacts.begin() + rcrd->bacts_count, TGameRecorder::BactSortCompare);

    for (uint32_t i = 0; i < rcrd->bacts_count; i++)
    {
        NC_STACK_ypabact *bact = rcrd->bacts[i];

        trec_bct *oinf = &rcrd->oinf[i];

        oinf->bact_id = bact->_gid;
        oinf->pos = bact->_position;

        vec3d euler = bact->_rotation.GetEuler();

        oinf->rot_x = dround(euler.x * 127.0 / C_2PI);
        oinf->rot_y = dround(euler.y * 127.0 / C_2PI);
        oinf->rot_z = dround(euler.z * 127.0 / C_2PI);

        NC_STACK_base *a4 = bact->GetVP();

        if ( a4 == bact->_vp_normal )
        {
            oinf->vp_id = 1;
        }
        else if ( a4 == bact->_vp_fire )
        {
            oinf->vp_id = 2;
        }
        else if ( a4 == bact->_vp_wait )
        {
            oinf->vp_id = 3;
        }
        else if ( a4 == bact->_vp_dead )
        {
            oinf->vp_id = 4;
        }
        else if ( a4 == bact->_vp_megadeth )
        {
            oinf->vp_id = 5;
        }
        else if ( a4 == bact->_vp_genesis )
        {
            oinf->vp_id = 6;
        }
        else
        {
            oinf->vp_id = 0;
        }

        if (bact->_bact_type == BACT_TYPES_MISSLE)
            oinf->objType = TGameRecorder::OBJ_TYPE_MISSILE;
        else
            oinf->objType = TGameRecorder::OBJ_TYPE_VEHICLE;

        oinf->vhcl_id = bact->_vehicleID;

        TGameRecorder::TSndState &ssnd = rcrd->sound_status[i];
        ssnd.active = 0;

        for (int j = 0; j < 16; j++)
        {
            if (bact->_soundcarrier.Sounds[j].IsEnabled() || 
                bact->_soundcarrier.Sounds[j].IsPFxEnabled() || 
                bact->_soundcarrier.Sounds[j].IsShkEnabled())
                ssnd.active |= 1 << j;
        }

        ssnd.pitch = bact->_soundcarrier.Sounds[0].Pitch;
    }
}

void recorder_pack_soundstates(TGameRecorder *rcrd)
{
    uint8_t *in = (uint8_t *)rcrd->sound_status.data();
    int in_pos = 0;

    uint8_t *output = (uint8_t *)rcrd->ainf.data();
    int out_pos = 0;

    int max_bytes_count = 4 * rcrd->bacts_count;

    while ( in_pos < max_bytes_count )
    {
        if ( in_pos >= max_bytes_count - 1 || in[in_pos] != in[in_pos + 1] )
        {
            int ctrl_byte_pos = out_pos;
            int cnt_bytes = 0;

            while (cnt_bytes < 0x80)
            {
                if ( in_pos >= max_bytes_count )
                    break;
                else if ( in_pos < max_bytes_count - 2 && in[in_pos] == in[in_pos + 1] && in[in_pos] == in[in_pos + 2] )
                    break;

                output[out_pos] = in[in_pos];
                in_pos++;
                out_pos++;

                cnt_bytes++;
            }

            output[ctrl_byte_pos] = cnt_bytes - 1;
        }
        else
        {
            int cnt_bytes = 0;

            uint8_t smplbyte = in[in_pos];
            while ( in_pos < max_bytes_count )
            {
                if ( in[in_pos] != smplbyte )
                    break;

                if ( cnt_bytes >= 0x80 )
                    break;

                in_pos++;
                cnt_bytes++;
            }
            output[out_pos] = 0x101 - cnt_bytes;
            output[out_pos + 1] = smplbyte;
            out_pos += 2;
        }
    }

    rcrd->ainf_size = out_pos;
}

void recorder_unpack_soundstates(TGameRecorder *rcrd)
{
    uint8_t *out = (uint8_t *)rcrd->sound_status.data();
    uint8_t *in = (uint8_t *)rcrd->ainf.data();
    uint8_t *in_end = ((uint8_t *)rcrd->ainf.data()) + rcrd->ainf_size;

    while ( in < in_end )
    {
        uint8_t bt = *in;
        in++;

        if ( bt > 0x80 )
        {
            for (int i = 0; i < 0x101 - bt; i++)
            {
                *out = *in;
                out++;
            }

            in++;
        }
        else if ( bt < 0x80 )
        {
            bt += 1;

            memcpy(out, in, bt);

            out += bt;
            in += bt;
        }
    }
}

void NC_STACK_ypaworld::recorder_write_frame()
{
    TGameRecorder *rcrd = _replayRecorder;

    if ( rcrd->field_40 < 0 )
    {
        recorder_world_to_frame(rcrd);
        rcrd->ctrl_bact_id = _userUnit->_gid;
        recorder_pack_soundstates(rcrd);


        int frame_size = 24;
        int oinf_size = 22 * rcrd->bacts_count;
        int v5 = 0;//16 * rcrd->field_34;

        if ( oinf_size )
        {
            frame_size = oinf_size + 32;

            if ( frame_size & 1 )
                frame_size++;
        }

        if ( rcrd->ainf_size )
        {
            frame_size += rcrd->ainf_size + 8;

            if ( frame_size & 1 )
                frame_size++;
        }

        if ( v5 )
        {
            frame_size += v5 + 8;

            if ( frame_size & 1 )
                frame_size++;
        }
        rcrd->mfile.pushChunk(TAG_FRAM, TAG_FORM, frame_size);
        rcrd->mfile.pushChunk(0, TAG_FINF, 12);

        rcrd->mfile.writeS32L(rcrd->frame_id);
        rcrd->mfile.writeS32L(rcrd->time);
        rcrd->mfile.writeU32L(rcrd->ctrl_bact_id);

        rcrd->mfile.popChunk();

        if ( oinf_size )
        {
            rcrd->mfile.pushChunk(0, TAG_OINF, oinf_size);

            for (uint32_t i = 0; i < rcrd->bacts_count; i++)
            {
                trec_bct *oinf = &rcrd->oinf[i];

                rcrd->mfile.writeU32L(oinf->bact_id);
                TF::Engine.Vec3dWriteIFF(oinf->pos, &rcrd->mfile, false);
                rcrd->mfile.writeS8(oinf->rot_x);
                rcrd->mfile.writeS8(oinf->rot_y);
                rcrd->mfile.writeS8(oinf->rot_z);
                rcrd->mfile.writeU8(oinf->vp_id);
                rcrd->mfile.writeU8(oinf->objType);
                rcrd->mfile.writeU8(oinf->vhcl_id);
            }

            rcrd->mfile.popChunk();
        }

        if ( rcrd->ainf_size )
        {
            rcrd->mfile.pushChunk(0, TAG_AINF, rcrd->ainf_size);
            rcrd->mfile.write(rcrd->ainf.data(), rcrd->ainf_size);
            rcrd->mfile.popChunk();
        }

        if ( v5 )
        {
            //rcrd->mfile.pushChunk(0, TAG_MODE, v5);
            //rcrd->mfile.write(rcrd->field_20, v5);
            //rcrd->mfile.popChunk();
        }

        rcrd->mfile.popChunk();

        //rcrd->field_34 = 0;
        rcrd->field_40 += 250;
        rcrd->frame_id += 1;
    }
}


int recorder_open_replay(TGameRecorder *rcrd)
{
    rcrd->mfile = IFFile( uaOpenFile(rcrd->filename, "rb") );

    if ( !rcrd->mfile.OK() )
    {
        return 0;
    }

    if ( rcrd->mfile.parse() != IFFile::IFF_ERR_OK )
    {
        rcrd->mfile.close();
        return 0;
    }

    if ( rcrd->mfile.GetCurrentChunk().Is(TAG_FORM, TAG_SEQN) )
        return 1;

    return 0;
}


bool NC_STACK_ypaworld::recorder_create_camera()
{
    NC_STACK_ypabact *bacto = Nucleus::CInit<NC_STACK_ypabact>( {{NC_STACK_ypabact::BACT_ATT_WORLD, this}} );

    if ( !bacto )
        return false;

    bacto->Renew();

    bacto->_gid = 0;
    bacto->_owner = 1;

    bacto->_rotation = mat3x3::Ident();

    bacto->_soundcarrier.Clear();

    ypaworld_func134(bacto);

    bacto->setBACT_viewer(true);
    bacto->setBACT_inputting(true);

    _userRobo = bacto;

    TF::Engine.SetViewPoint(&bacto->_tForm);

    return true;
}



void recorder_read_framedata(TGameRecorder *rcrd)
{
    while ( rcrd->mfile.parse() != IFFile::IFF_ERR_EOC )
    {
        const IFFile::Context &v3 = rcrd->mfile.GetCurrentChunk();

        switch ( v3.TAG )
        {
        case TAG_FLSH:
            rcrd->field_78 |= 1;
            rcrd->mfile.parse();
            break;

        case TAG_FINF:
            rcrd->frame_id = rcrd->mfile.readS32L();
            rcrd->time = rcrd->mfile.readS32L();
            rcrd->ctrl_bact_id = rcrd->mfile.readU32L();
            rcrd->mfile.parse();
            break;

        case TAG_OINF:
        {
            rcrd->bacts_count = v3.TAG_SIZE / 22;

            for (uint32_t i = 0; i < rcrd->bacts_count; i++)
            {
                trec_bct *oinf = &rcrd->oinf[i];

                oinf->bact_id = rcrd->mfile.readU32L();
                TF::Engine.Vec3dReadIFF(&oinf->pos, &rcrd->mfile, false);
                oinf->rot_x = rcrd->mfile.readS8();
                oinf->rot_y = rcrd->mfile.readS8();
                oinf->rot_z = rcrd->mfile.readS8();

                oinf->vp_id = rcrd->mfile.readU8();
                oinf->objType = rcrd->mfile.readU8();
                oinf->vhcl_id = rcrd->mfile.readU8();
            }

            rcrd->mfile.parse();
        }
        break;

        case TAG_AINF:
            rcrd->mfile.read(rcrd->ainf.data(), v3.TAG_SIZE);
            rcrd->ainf_size = v3.TAG_SIZE;

            recorder_unpack_soundstates(rcrd);

            rcrd->mfile.parse();
            break;

        case TAG_MODE:
            //rcrd->mfile.read(rcrd->field_20, v3.TAG_SIZE);
            //rcrd->field_34 = v3.TAG_SIZE / 16;

            //rcrd->mfile.parse();
            rcrd->mfile.skipChunk();
            break;

        default:
            rcrd->mfile.skipChunk();
            break;
        }
    }
}

NC_STACK_ypabact *NC_STACK_ypaworld::recorder_newObject(trec_bct *oinf)
{
    NC_STACK_ypabact *bacto = NULL;

    if ( oinf->objType == TGameRecorder::OBJ_TYPE_VEHICLE )
    {
        if ( oinf->vhcl_id )
        {
            ypaworld_arg146 arg146;
            arg146.vehicle_id = oinf->vhcl_id;
            arg146.pos = vec3d(0.0, 0.0, 0.0);

            World::TVhclProto *prot = &_vhclProtos[ oinf->vhcl_id ];

            int v6 = prot->model_id;

            prot->model_id = BACT_TYPES_BACT;

            bacto = ypaworld_func146(&arg146);

            _vhclProtos[oinf->vhcl_id].model_id = v6;
        }
        else
        {

            bacto = Nucleus::CInit<NC_STACK_ypabact>( {{NC_STACK_ypabact::BACT_ATT_WORLD, this}} );
            if ( bacto )
            {
                bacto->Renew();

                bacto->_gid = 0;
                bacto->_owner = 1;

                bacto->_rotation = mat3x3::Ident();
            }
        }
    }
    else
    {
        ypaworld_arg146 arg147;
        arg147.vehicle_id = oinf->vhcl_id;
        arg147.pos = vec3d(0.0, 0.0, 0.0);

        bacto = ypaworld_func147(&arg147);
    }

    if ( bacto )
    {
        bacto->_kidRef.Detach();

        bacto->_gid = oinf->bact_id;
        bacto->_host_station = (NC_STACK_yparobo *)_userUnit;
        bacto->_parent = _userUnit;
    }

    return bacto;
}

void NC_STACK_ypaworld::recorder_set_bact_pos(NC_STACK_ypabact *bact, const vec3d &pos)
{
    yw_130arg arg130;
    arg130.pos_x = pos.x;
    arg130.pos_z = pos.z;

    if ( GetSectorInfo(&arg130) )
    {
        if ( bact->_pSector )
            bact->_cellRef.Detach();

        bact->_cellRef = arg130.pcell->unitsList.push_back(bact);

        bact->_pSector = arg130.pcell;
        bact->_old_pos = bact->_position;
        bact->_position = pos;
        bact->_cellId = arg130.CellId;
    }
}

void NC_STACK_ypaworld::recorder_updateObject(NC_STACK_ypabact *bact, trec_bct *oinf, TGameRecorder::TSndState *ssnd, float a5, float a6)
{
    vec3d bct_pos;
    bct_pos = (oinf->pos - bact->_position) * a5 + bact->_position;

    recorder_set_bact_pos(bact, bct_pos);

    bact->_fly_dir = bact->_position - bact->_old_pos;

    float ln = bact->_fly_dir.length();
    if ( ln > 0.0 )
    {
        bact->_fly_dir /= ln;

        if ( a6 <= 0.0 )
            bact->_fly_dir_length = 0;
        else
            bact->_fly_dir_length = (ln / a6) / 6.0;
    }
    else
    {
        bact->_fly_dir = vec3d::OX(1.0);

        bact->_fly_dir_length = 0;
    }

    mat3x3 tmp = mat3x3::Euler( vec3d(oinf->rot_x, oinf->rot_y, oinf->rot_z) / 127.0 * C_2PI );

    vec3d axisX = (tmp.AxisX() - bact->_rotation.AxisX()) * a5 + bact->_rotation.AxisX();

    if ( axisX.normalise() == 0.0 )
        axisX = vec3d::OX(1.0);

    vec3d axisY = (tmp.AxisY() - bact->_rotation.AxisY()) * a5 + bact->_rotation.AxisY();

    if ( axisY.normalise() == 0.0 )
        axisY = vec3d::OY(1.0);

    vec3d axisZ = (tmp.AxisZ() - bact->_rotation.AxisZ()) * a5 + bact->_rotation.AxisZ();

    if ( axisZ.normalise() == 0.0 )
        axisZ = vec3d::OZ(1.0);

    bact->_rotation = mat3x3::Basis(axisX, axisY, axisZ);

    switch ( oinf->vp_id )
    {
    case 1:
        bact->SetVP(bact->_vp_normal);
        break;

    case 2:
        bact->SetVP(bact->_vp_fire);
        break;

    case 3:
        bact->SetVP(bact->_vp_wait);
        break;

    case 4:
        bact->SetVP(bact->_vp_dead);
        break;

    case 5:
        bact->SetVP(bact->_vp_megadeth);
        break;

    case 6:
        bact->SetVP(bact->_vp_genesis);
        break;

    default:
        break;
    }

    bact->_soundcarrier.Sounds[0].Pitch = ssnd->pitch;

    for(int i = 0; i < 16; i++)
    {
        int v48 = 1 << i;
        if ( v48 & ssnd->active )
        {
            if ( !(bact->_soundFlags & v48) )
            {
                bact->_soundFlags |= v48;
                SFXEngine::SFXe.startSound(&bact->_soundcarrier, i);
            }
        }
        else
        {
            if ( bact->_soundFlags & v48 )
            {
                bact->_soundFlags &= ~v48;

                if ( bact->_soundcarrier.Sounds[i].IsLoop() )
                    SFXEngine::SFXe.sub_424000(&bact->_soundcarrier, i);
            }
        }
    }
}


void NC_STACK_ypaworld::recorder_updateObjectList(TGameRecorder *rcrd, float a5, int period)
{
    float fperiod = period / 1000.0;
    World::RefBactList::iterator it = _userUnit->_kidList.begin();

    uint32_t i = 0;

    while ( i < rcrd->bacts_count )
    {
        trec_bct *oinf = &rcrd->oinf[i];
        TGameRecorder::TSndState &ssnd = rcrd->sound_status[i];

        if ( it != _userUnit->_kidList.end() )
        {
            NC_STACK_ypabact *bact = *it;
            
            if ( oinf->bact_id > bact->_gid )
            {
                it++;

                ypaworld_func144(bact);
            }
            else if ( oinf->bact_id < bact->_gid )
            {
                NC_STACK_ypabact *v10 = recorder_newObject(oinf);

                if ( v10 )
                {
                    recorder_updateObject(v10, oinf, &ssnd, 1.0, fperiod);
                    
                    v10->_kidRef = _userUnit->_kidList.insert(it, v10);

                    i++;
                }
            }
            else // ==
            {
                recorder_updateObject(bact, oinf, &ssnd, a5, fperiod);
                it++;

                i++;
            }
        }
        else
        {
            NC_STACK_ypabact *v13 = recorder_newObject(oinf);

            if ( v13 )
            {
                recorder_updateObject(v13, oinf, &ssnd, 1.0, fperiod);

                v13->_kidRef = _userUnit->_kidList.push_back(v13);
                it = v13->_kidRef;
                it++;

                i++;
            }
        }
    }

    while ( it != _userUnit->_kidList.end() )
    {
        NC_STACK_ypabact *bact = *it;
        it++;

        ypaworld_func144(bact);
    }
}

int NC_STACK_ypaworld::recorder_go_to_frame(TGameRecorder *rcrd, int wanted_frame_id)
{
    int frame_id = wanted_frame_id;
    int cur_frame_id = 0;

    if ( frame_id >= 0 )
    {
        if ( frame_id >= rcrd->field_74 )
            frame_id = rcrd->field_74 - 1;
    }
    else
    {
        frame_id = 0;
    }

    rcrd->mfile.close();

    if ( recorder_open_replay(rcrd) )
    {
        while ( rcrd->mfile.parse() != IFFile::IFF_ERR_EOC )
        {
            if ( rcrd->mfile.GetCurrentChunk().Is(TAG_FORM, TAG_FRAM) )
            {
                if ( cur_frame_id == frame_id )
                {
                    recorder_read_framedata(rcrd);

                    _timeStamp = rcrd->time;

                    recorder_updateObjectList(rcrd, 1.0, 0);
                    return 1;
                }

                cur_frame_id++;
                rcrd->mfile.skipChunk();
            }
            else
            {
                rcrd->mfile.skipChunk();
            }            
        }
    }
    return 0;
}


void NC_STACK_ypaworld::ypaworld_func163__sub1(TGameRecorder *rcrd, int dTime)
{
    if ( dTime )
    {
        rcrd->field_78 &= 0xFFFFFFFE;

        while ( rcrd->field_74 - 1 != rcrd->frame_id  &&  (int32_t)(dTime + _timeStamp) > rcrd->time )
        {
            if ( rcrd->mfile.parse() != IFFile::IFF_ERR_EOF )
            {
                if ( rcrd->mfile.GetCurrentChunk().Is(TAG_FORM, TAG_FRAM) )
                    recorder_read_framedata(rcrd);
            }
        }


        if ( rcrd->field_74 - 1 == rcrd->frame_id )
        {
            recorder_go_to_frame(rcrd, 0);
        }
        else
        {
            if ( rcrd->field_78 & 1 )
            {
                _timeStamp = rcrd->time;
                recorder_updateObjectList(rcrd, 1.0, dTime);
            }
            else
            {
                float v9 = (float)dTime / (float)(rcrd->time - _timeStamp);

                _timeStamp += dTime;

                recorder_updateObjectList(rcrd, v9, dTime);
            }
        }
    }
}

void ypaworld_func163__sub2__sub1(NC_STACK_ypaworld *yw, float fperiod, TInputState *inpt)
{
    TGameRecorder *rcrd = yw->_replayPlayer;

    float v20 = rcrd->rotation_matrix.m20;
    float v18 = rcrd->rotation_matrix.m22;

    float v13 = inpt->Sliders[0] * 250.0 * fperiod;
    float v14 = -inpt->Sliders[2] * 250.0 * fperiod;
    float v15 = -inpt->Sliders[1] * 150.0 * fperiod;

    float v17 = sqrt( POW2(v20) + POW2(v18) );
    if ( v17 > 0.0 )
    {
        v20 /= v17;
        v18 /= v17;
    }

    rcrd->field_44.z += v15 * v18;
    rcrd->field_44.x += v15 * v20;

    float v21 = rcrd->rotation_matrix.m00;
    float v19 = rcrd->rotation_matrix.m02;

    float v16 = sqrt( POW2(v21) + POW2(v19) );
    if ( v16 > 0.0 )
    {
        v21 /= v16;
        v19 /= v16;
    }

    rcrd->field_44.y += v14;
    rcrd->field_44.z += v19 * v13;
    rcrd->field_44.x += v21 * v13;
}

void ypaworld_func163__sub2__sub0(NC_STACK_ypaworld *yw, float fperiod, TInputState *inpt)
{
    float v3 = inpt->Sliders[10] * 2.5 * fperiod;

    if ( fabs(v3) > 0.001 )
        yw->_replayPlayer->rotation_matrix = mat3x3::RotateY(-v3) * yw->_replayPlayer->rotation_matrix;

    float v5 = inpt->Sliders[11] * 2.5 * fperiod;

    if ( fabs(v5) > 0.001 )
    {
        yw->_replayPlayer->rotation_matrix = mat3x3::RotateX(v5) * yw->_replayPlayer->rotation_matrix;
    }
}

void NC_STACK_ypaworld::CameraPrepareRender(TGameRecorder *rcrd, NC_STACK_ypabact *bact, TInputState *inpt)
{
    extern tehMap robo_map;
    extern squadMan squadron_manager;

    float fperiod = inpt->Period / 1000.0;

    if ( inpt->ClickInf.flag & TClickBoxInf::FLAG_RM_DOWN )
    {
        
        if ( _mouseGrabbed )
            _mouseGrabbed = false;
        else if ( inpt->ClickInf.selected_btn != &robo_map  &&  inpt->ClickInf.selected_btn != &squadron_manager )
            _mouseGrabbed = true;
    }

    if ( inpt->Buttons.Is(0) )
        rcrd->rotation_matrix = mat3x3::Ident();

    ypaworld_func163__sub2__sub1(this, fperiod, inpt);

    if ( _mouseGrabbed )
        ypaworld_func163__sub2__sub0(this, fperiod, inpt);

    if ( rcrd->field_80 == 16 )
    {
        recorder_set_bact_pos(bact, rcrd->field_44);
        bact->_rotation = rcrd->rotation_matrix;
    }
    else if ( rcrd->field_80 == 18 )
    {
        for ( NC_STACK_ypabact * &unit : _userRobo->GetKidList() )
        {
            if ( rcrd->field_84 == unit->_gid )
            {
                vec3d v35 = unit->_position + unit->_rotation.Transpose().Transform(rcrd->field_44);
                recorder_set_bact_pos(bact, v35);

                bact->_rotation = rcrd->rotation_matrix * unit->_rotation;
                break;
            }
        } 
    }
    else if ( rcrd->field_80 == 20 )
    {
        for ( NC_STACK_ypabact * &unit : _userRobo->GetKidList() )
        {
            if ( rcrd->ctrl_bact_id == unit->_gid )
            {
                vec3d a3a = unit->_position + unit->_rotation.Transpose().Transform(rcrd->field_44);
                recorder_set_bact_pos(bact, a3a);

                bact->_rotation = rcrd->rotation_matrix * unit->_rotation;
                break;
            }
        }
    }

    bact->_fly_dir = bact->_old_pos - bact->_position;

    float v39 = bact->_fly_dir.length();
    if ( v39 <= 0.0 )
    {
        bact->_fly_dir = vec3d::OX(1.0);
        bact->_fly_dir_length = 0;
    }
    else
    {
        bact->_fly_dir /= v39;

        if ( fperiod <= 0.0 )
            bact->_fly_dir_length = 0;
        else
            bact->_fly_dir_length = (v39 / fperiod) / 6.0;
    }

    bact->_tForm.Pos = bact->_position;
    bact->_tForm.SclRot = bact->_rotation;
}

void sub_445654(NC_STACK_ypaworld *yw, CmdStream *in, char *buf, const char *fmt, ...)
{
    FontUA::copy_position(in);

    va_list va;
    va_start(va, fmt);

    vsprintf(buf, fmt, va);

    va_end(va);

    FontUA::add_txt(in, yw->_screenSize.x, 1, buf);
}

void NC_STACK_ypaworld::debug_count_units()
{
    for (int i = 0; i < 8; i++)
    {
        _dbgSquadCounter[i] = 0;
        _dbgVehicleCounter[i] = 0;
        _dbgFlakCounter[i] = 0;
        _dbgRoboCounter[i] = 0;
        _dbgWeaponCounter[i] = 0;
    }

    _dbgTotalSquadCount = 0;
    _dbgTotalVehicleCount = 0;
    _dbgTotalFlakCount = 0;
    _dbgTotalWeaponCount = 0;
    _dbgTotalRoboCount = 0;

    for ( NC_STACK_ypabact * &robo : _unitsList )
    {
        _dbgRoboCounter[ robo->_owner ]++;

        if ( robo->_owner )
        {
            for ( NC_STACK_ypabact * &commander : robo->_kidList )
            {
                bool v5 = false;

                if ( commander->_bact_type == BACT_TYPES_GUN )
                {
                    v5 = true;
                    _dbgFlakCounter[ commander->_owner ]++;
                }
                else
                {
                    _dbgSquadCounter[ commander->_owner ]++;
                    _dbgVehicleCounter[ commander->_owner ]++;
                }

                _dbgWeaponCounter[ commander->_owner ] += commander->_missiles_list.size();

                for ( NC_STACK_ypabact * &unit : commander->_kidList )
                {
                    if ( v5 )
                        _dbgFlakCounter[ unit->_owner ]++;
                    else
                        _dbgVehicleCounter[ commander->_owner ]++;


                    _dbgWeaponCounter[ commander->_owner ] += unit->_missiles_list.size();
                }
            }
        }
    }

    for (int i = 0; i < 8; i++)
    {
        _dbgTotalSquadCount  += _dbgSquadCounter[i];
        _dbgTotalVehicleCount += _dbgVehicleCounter[i];
        _dbgTotalFlakCount  += _dbgFlakCounter[i];
        _dbgTotalWeaponCount  += _dbgWeaponCounter[i];
        _dbgTotalRoboCount += _dbgRoboCounter[i];
    }

    if ( _dbgTotalSquadCount > _dbgTotalSquadCountMax )
        _dbgTotalSquadCountMax = _dbgTotalSquadCount;

    if ( _dbgTotalVehicleCount > _dbgTotalVehicleCountMax )
        _dbgTotalVehicleCountMax = _dbgTotalVehicleCount;

    if ( _dbgTotalFlakCount > _dbgTotalFlakCountMax )
        _dbgTotalFlakCountMax = _dbgTotalFlakCount;

    if ( _dbgTotalWeaponCount > _dbgTotalWeaponCountMax )
        _dbgTotalWeaponCountMax = _dbgTotalWeaponCount;

    if ( _dbgTotalRoboCount > _dbgTotalRoboCountMax )
        _dbgTotalRoboCountMax = _dbgTotalRoboCount;
}

// COOP: fps counter (F11 in a game turns it on/off; saved), top right (Remastered) / top left (Classic).
// Frames counted over half a second of real time, plus the slowest frame of that half second.
static void yw_DrawFpsCounter(NC_STACK_ypaworld *yw, TInputState *inpt)
{
    // F11 alone (sub_449678 is the cheats one: it also wants the right mouse button)
    if ( inpt && inpt->KbdLastHit == Input::KC_F11 )
        GFX::Engine.SetShowFps( !GFX::Engine.ShowFps() );

    static uint64_t t0 = 0;
    static int frames = 0, shownFps = 0;
    const uint64_t now = SDL_GetPerformanceCounter(), freq = SDL_GetPerformanceFrequency();
    if ( !t0 )
        t0 = now;
    frames++;
    if ( now - t0 >= freq / 2 )
    {
        shownFps = (int)(frames * (double)freq / (now - t0) + 0.5);
        frames = 0;
        t0 = now;
    }

    if ( !GFX::Engine.ShowFps() || !shownFps )
        return;

    const std::string txt = fmt::sprintf("%d fps", shownFps);
    const float y = yw->_upScreenBorder + 4;
    if ( GFX::Engine.Remaster() )
    {
        float kx = 1, ky = 1;
        if ( SDL_Surface *img = GFX::Engine.HudTextImage(txt, 255, 255, 255, &kx, &ky) )
        {
            // stuck to the top right corner (the top bar is centred; the map opens on
            // the left)
            const float w = img->w / kx, h = img->h / ky;
            const float bw = w + 8, bh = h + 2, bx = yw->_screenSize.x - bw;
            GFX::Engine.HudFillRectPx(bx, 0, bw, bh, 0, 0, 0, 140);
            GFX::Engine.HudImagePx(img, bx + 4, 1, w, h);
            return;
        }
    }

    CmdStream cmd;
    cmd.reserve(256);
    FontUA::select_tileset(&cmd, 15);
    FontUA::set_xpos(&cmd, 8);
    FontUA::set_ypos(&cmd, (int16_t)y);
    FontUA::copy_position(&cmd);
    FontUA::add_txt(&cmd, yw->_screenSize.x, 1, txt);
    FontUA::set_end(&cmd);
    GFX::Engine.ProcessDrawSeq(cmd);
}

void NC_STACK_ypaworld::debug_info_draw(TInputState *inpt)
{
    yw_DrawFpsCounter(this, inpt);

    if ( _showDebugMode == 0)
    {
        if ( sub_449678(inpt, Input::KC_F9) )
            _showDebugMode++;
    }
    else
    {

        CmdStream dbg_txt;
        dbg_txt.reserve(4096);
        char buf_sprintf[2048];

        FontUA::select_tileset(&dbg_txt, 15);
        FontUA::set_xpos(&dbg_txt, 8);
        FontUA::set_ypos(&dbg_txt, 16);

        int v104 = 0;

        if ( _showDebugMode == 1 )
        {
            debug_count_units();

            if ( !_buildDate.empty() )
            {
                sub_445654(this, &dbg_txt, buf_sprintf, "build id: %s", _buildDate.c_str());

                FontUA::next_line(&dbg_txt);
            }

            int this_time = _timeStamp / 1024;
            int all_time;

            if ( _isNetGame )
                all_time = 0;
            else
                all_time = (_timeStamp + _playersStats[1].ElapsedTime) / 1024;

            sub_445654(
                      this,
                      &dbg_txt,
                      buf_sprintf,
                      "time: (this: %02d:%02d:%02d) (all: %02d:%02d:%02d)",
                      this_time / 60 / 60,
                      this_time / 60 % 60,
                      this_time % 60,
                      all_time / 60 / 60,
                      all_time / 60 % 60,
                      all_time % 60 );

            FontUA::next_line(&dbg_txt);

            sub_445654(this, &dbg_txt, buf_sprintf, "prof all: %d", _profileVals[PFID_FRAMETIME]);
            FontUA::next_line(&dbg_txt);

            sub_445654(this, &dbg_txt, buf_sprintf, "prof fprint: %d", _profileVals[PFID_MARKTIME]);
            FontUA::next_line(&dbg_txt);

            sub_445654(this, &dbg_txt, buf_sprintf, "prof gui: %d", _profileVals[PFID_GUITIME]);
            FontUA::next_line(&dbg_txt);

            sub_445654(this, &dbg_txt, buf_sprintf, "prof ai: %d", _profileVals[PFID_UPDATETIME]);
            FontUA::next_line(&dbg_txt);

            sub_445654(this, &dbg_txt, buf_sprintf, "prof rend: %d", _profileVals[PFID_RENDERTIME]);
            FontUA::next_line(&dbg_txt);
            
            sub_445654(this, &dbg_txt, buf_sprintf, "prof 2d rend: %d", _profileVals[PFID_NEWGUITIME]);
            FontUA::next_line(&dbg_txt);

            sub_445654(this, &dbg_txt, buf_sprintf, "prof net: %d", _profileVals[PFID_NETTIME]);
            FontUA::next_line(&dbg_txt);

            sub_445654(this, &dbg_txt, buf_sprintf, "sec type/wtype: %d/%d", _userUnit->_pSector->type_id, _userUnit->_pSector->PurposeType);
            FontUA::next_line(&dbg_txt);

            sub_445654(this, &dbg_txt, buf_sprintf, "beam energy: %d", _beamEnergyCapacity);
            FontUA::next_line(&dbg_txt);

            sub_445654(this, &dbg_txt, buf_sprintf, "num sqd: %d,%d", _dbgTotalSquadCount, _dbgTotalSquadCountMax);
            FontUA::next_line(&dbg_txt);

            sub_445654(this, &dbg_txt, buf_sprintf, "num vhcl: %d,%d", _dbgTotalVehicleCount, _dbgTotalVehicleCountMax);
            FontUA::next_line(&dbg_txt);

            sub_445654(this, &dbg_txt, buf_sprintf, "num flk: %d,%d", _dbgTotalFlakCount, _dbgTotalFlakCountMax);
            FontUA::next_line(&dbg_txt);

            sub_445654(this, &dbg_txt, buf_sprintf, "num robo: %d,%d", _dbgTotalRoboCount, _dbgTotalRoboCountMax);
            FontUA::next_line(&dbg_txt);

            sub_445654(this, &dbg_txt, buf_sprintf, "num wpn: %d,%d", _dbgTotalWeaponCount, _dbgTotalWeaponCountMax);
            FontUA::next_line(&dbg_txt);

            sub_445654(this, &dbg_txt, buf_sprintf, "reload const: %d", _userRobo->_reload_const);
            FontUA::next_line(&dbg_txt);

            sub_445654(
                      this,
                      &dbg_txt,
                      buf_sprintf,
                      "num all vhcl: %d,%d,%d,%d,%d,%d,%d,%d",
                      _countUnitsPerOwner[0],
                      _countUnitsPerOwner[1],
                      _countUnitsPerOwner[2],
                      _countUnitsPerOwner[3],
                      _countUnitsPerOwner[4],
                      _countUnitsPerOwner[5],
                      _countUnitsPerOwner[6],
                      _countUnitsPerOwner[7]);
            FontUA::next_line(&dbg_txt);

            sub_445654(
                      this,
                      &dbg_txt,
                      buf_sprintf,
                      "rld ratio: %8.2f,%8.2f,%8.2f,%8.2f,%8.2f,%8.2f,%8.2f,%8.2f",
                      _reloadRatioPositive[0],
                      _reloadRatioPositive[1],
                      _reloadRatioPositive[2],
                      _reloadRatioPositive[3],
                      _reloadRatioPositive[4],
                      _reloadRatioPositive[5],
                      _reloadRatioPositive[6],
                      _reloadRatioPositive[7]);
            FontUA::next_line(&dbg_txt);

            if ( _invulnerable )
                sub_445654(this, &dbg_txt, buf_sprintf, "invulnerable: %s", "YES");
            else
                sub_445654(this, &dbg_txt, buf_sprintf, "invulnerable: %s", "NO");
            FontUA::next_line(&dbg_txt);
        }
        else if ( _showDebugMode == 2 )
        {
            if ( _GameShell && _isNetGame )
            {
                FontUA::next_line(&dbg_txt);
                FontUA::next_line(&dbg_txt);

                for (UserData::TNetPlayerData &pl : _GameShell->netPlayers)
                {
                    if ( pl.Status )
                    {
                        const char *v35;
                        const char *v36;

                        switch ( pl.Owner )
                        {
                        case 1:
                            v35 = "Resistance";
                            break;

                        case 3:
                            v35 = "Mykonier  ";
                            break;

                        case 4:
                            v35 = "Taerkasten";
                            break;

                        case 6:
                            v35 = "Ghorkov   ";
                            break;

                        default:
                            v35 = "Hae?!     ";
                            break;
                        }

                        switch ( pl.Status )
                        {
                        case 1:
                            v36 = "OK";
                            break;

                        case 2:
                            v36 = "makes trouble";
                            break;

                        case 3:
                            v36 = "left the game";
                            break;

                        case 4:
                            v36 = "Removed";
                            break;

                        default:
                            v36 = "Hae?!     ";
                            break;
                        }

                        sub_445654(this, &dbg_txt, buf_sprintf, "%s status: %s latency: %d", v35, v36, pl.Latency);

                        FontUA::next_line(&dbg_txt);
                    }
                }

                FontUA::next_line(&dbg_txt);

                sub_445654(this, &dbg_txt, buf_sprintf, "net send: %d bytes/sec", _GameShell->netsend_speed);
                FontUA::next_line(&dbg_txt);

                sub_445654(this, &dbg_txt, buf_sprintf, "net rcv: %d bytes/sec", _GameShell->netrecv_speed);
                FontUA::next_line(&dbg_txt);

                sub_445654(this, &dbg_txt, buf_sprintf, "packet: %d bytes", _GameShell->net_packet_size);
                FontUA::next_line(&dbg_txt);

                if ( _netInfoOverkill )
                    sub_445654(this, &dbg_txt, buf_sprintf, "WARNING: INFO OVERKILL");

                FontUA::next_line(&dbg_txt);

                if ( _netDriver )
                {
                    int v100[7];
                    _netDriver->GetStats(v100);

                    FontUA::next_line(&dbg_txt);

                    sub_445654(this, &dbg_txt, buf_sprintf, "thread send list now: %d", v100[0]);
                    FontUA::next_line(&dbg_txt);

                    sub_445654(this, &dbg_txt, buf_sprintf, "thread recv list now: %d", v100[1]);
                    FontUA::next_line(&dbg_txt);

                    sub_445654(this, &dbg_txt, buf_sprintf, "thread send list max: %d", v100[3]);
                    FontUA::next_line(&dbg_txt);

                    sub_445654(this, &dbg_txt, buf_sprintf, "thread recv list max: %d", v100[2]);
                    FontUA::next_line(&dbg_txt);

                    sub_445654(this, &dbg_txt, buf_sprintf, "send call now: %d", v100[4]);
                    FontUA::next_line(&dbg_txt);

                    sub_445654(this, &dbg_txt, buf_sprintf, "send call max: %d", v100[5]);
                    FontUA::next_line(&dbg_txt);

                    sub_445654(this, &dbg_txt, buf_sprintf, "send bugs: %d", v100[6]);
                    FontUA::next_line(&dbg_txt);
                }
            }
            else
            {
                sub_445654(this, &dbg_txt, buf_sprintf, "not a network game");
                FontUA::next_line(&dbg_txt);
            }
        }
        else if ( _showDebugMode == 3 )
        {
            for (int i = 0; i < 17; i++)
            {
                sub_445654(this, &dbg_txt, buf_sprintf, "slider[%d] = %f", i, inpt->Sliders[i]);
                FontUA::next_line(&dbg_txt);
            }

            std::string buf;

            for (int i = 0; i < 32; i++)
            {
                if ( inpt->Buttons.Is(i) )
                    buf += 'O';
                else
                    buf += '_';
            }

            sub_445654(this, &dbg_txt, buf_sprintf, buf.c_str());
            FontUA::next_line(&dbg_txt);

            sub_445654(this, &dbg_txt, buf_sprintf, "keycode = %d", inpt->KbdLastDown);
            FontUA::next_line(&dbg_txt);
        }
        else
        {
            int v109 = 0;
            int v110 = 0;

            for ( NC_STACK_ypabact * &bact : _unitsList )
            {
                if (v109)
                    break;

                if ( bact->_bact_type == BACT_TYPES_ROBO && bact->_owner != 1 ) // FIXME owner
                {
                    v110++;

                    if ( _showDebugMode - 3 <= v110 )
                    {
                        NC_STACK_yparobo *robo = dynamic_cast<NC_STACK_yparobo *>(bact);

                        v109 = 1;

                        sub_445654(this, &dbg_txt, buf_sprintf, "robo owner %d with energy %d / %d / %d / %d", robo->_owner, robo->_energy, robo->_roboBuildSpare, robo->_roboVehicleSpare, robo->_energy_max);
                        FontUA::next_line(&dbg_txt);

                        const char *v71;
                        const char *v73;

                        switch (robo->_roboBuildingDuty)
                        {
                        case 0x10:
                            v71 = "radar";
                            break;

                        case 0x20:
                            v71 = "powerstation";
                            break;

                        case 0x100:
                            v71 = "flak";
                            break;

                        case 0x20000:
                            v71 = "location";
                            break;

                        default:
                            v71 = "nothing";
                            break;
                        }

                        switch (robo->_roboVehicleDuty)
                        {
                        case 0:
                            v73 = "nothing";
                            break;

                        case 0x40:
                            v73 = "conquer";
                            break;

                        case 0x80:
                            v73 = "defense";
                            break;

                        case 0x80000:
                            v73 = "recon";
                            break;

                        case 0x200000:
                            v73 = "robo";
                            break;

                        default:
                            v73 = "powerstation";
                            break;
                        }

                        sub_445654(this, &dbg_txt, buf_sprintf, "    do build job   >%s<   and vhcl job   >%s<", v71, v73);
                        FontUA::next_line(&dbg_txt);

                        sub_445654(this, &dbg_txt, buf_sprintf, "    wait power %d, radar %d, flak %d, location %d",
                                         robo->_roboPowerDelay / 1000,
                                         robo->_roboRadarDelay / 1000,
                                         robo->_roboSafetyDelay / 1000,
                                         robo->_roboPositionDelay / 1000);

                        FontUA::next_line(&dbg_txt);

                        sub_445654(this, &dbg_txt, buf_sprintf, "    wait conquer %d, defense %d, recon %d, robo %d",
                                         robo->_roboConqDelay / 1000,
                                         robo->_roboEnemyDelay / 1000,
                                         robo->_roboExploreDelay / 1000,
                                         robo->_roboDangerDelay / 1000);
                        FontUA::next_line(&dbg_txt);

                        sub_445654(this, &dbg_txt, buf_sprintf, "    values  ");
                        FontUA::next_line(&dbg_txt);

                        if ( robo->_roboPowerDelay > 0 )
                            sub_445654(this, &dbg_txt, buf_sprintf, "power -1, ");
                        else
                            sub_445654(this, &dbg_txt, buf_sprintf, "power %d, ", robo->_roboPowerValue);

                        FontUA::next_line(&dbg_txt);

                        if ( robo->_roboRadarDelay > 0 )
                            sub_445654(this, &dbg_txt, buf_sprintf, "radar -1, ");
                        else
                            sub_445654(this, &dbg_txt, buf_sprintf, "radar %d, ", robo->_roboRadarValue);

                        FontUA::next_line(&dbg_txt);

                        if ( robo->_roboSafetyDelay > 0 )
                            sub_445654(this, &dbg_txt, buf_sprintf, "flak -1, ");
                        else
                            sub_445654(this, &dbg_txt, buf_sprintf, "flak %d, ", robo->_roboSafetyValue);

                        FontUA::next_line(&dbg_txt);

                        if ( robo->_roboPositionDelay > 0 )
                            sub_445654(this, &dbg_txt, buf_sprintf, "power -1, ");
                        else
                            sub_445654(this, &dbg_txt, buf_sprintf, "power %d, ", robo->_roboPositionValue);

                        FontUA::next_line(&dbg_txt);

                        if ( robo->_roboEnemyDelay > 0 )
                            sub_445654(this, &dbg_txt, buf_sprintf, "defense -1, ");
                        else
                            sub_445654(this, &dbg_txt, buf_sprintf, "defense %d, ", robo->_roboEnemyValue);

                        FontUA::next_line(&dbg_txt);

                        if ( robo->_roboConqDelay > 0 )
                            sub_445654(this, &dbg_txt, buf_sprintf, "conquer -1, ");
                        else
                            sub_445654(this, &dbg_txt, buf_sprintf, "conquer %d, ", robo->_roboConqValue);

                        FontUA::next_line(&dbg_txt);

                        if ( robo->_roboExploreDelay > 0 )
                            sub_445654(this, &dbg_txt, buf_sprintf, "recon -1, ");
                        else
                            sub_445654(this, &dbg_txt, buf_sprintf, "recon %d, ", robo->_roboExploreValue);

                        FontUA::next_line(&dbg_txt);

                        if ( robo->_roboDangerDelay > 0 )
                            sub_445654(this, &dbg_txt, buf_sprintf, "robo -1, ");
                        else
                            sub_445654(this, &dbg_txt, buf_sprintf, "robo %d, ", robo->_roboDangerValue);

                        FontUA::next_line(&dbg_txt);

                        if ( robo->_roboState & NC_STACK_yparobo::ROBOSTATE_DOCKINUSE )
                            sub_445654(this, &dbg_txt, buf_sprintf, "dock energy %d time %d", robo->_roboDockEnerg, robo->_roboDockTime);
                    }
                }
            }

            if ( !v109 )
                v104 = 1;
        }


        FontUA::next_line(&dbg_txt);

        sub_445654(this, &dbg_txt, buf_sprintf, "fps: %d", _FPS);
        FontUA::next_line(&dbg_txt);

        sub_445654(this, &dbg_txt, buf_sprintf, "polys: %d,%d", _polysCount, _polysDraw);
        FontUA::next_line(&dbg_txt);

        FontUA::set_end(&dbg_txt);

        GFX::Engine.ProcessDrawSeq(dbg_txt);


        if ( v104 )
        {
            _showDebugMode = 0;
        }
        else
        {
            if ( sub_449678(inpt, Input::KC_F9) )
                _showDebugMode++;
        }
    }
}





// Tests: UA_TESTGEMS=1 (with UA_TESTDEBRIEF or UA_TESTWIN): every tech upgrade of the level taken when it is won
void yw_testTakeGems(NC_STACK_ypaworld *yw) // (also the coop copilot when the end arrives, yw.cpp: its own protos)
{
    if ( !SDL_getenv("UA_TESTGEMS") )
        return;
    for (size_t g = 0; g < yw->_techUpgrades.size(); g++)
    {
        cellArea &c = yw->_cells(yw->_techUpgrades[g].CellId.x, yw->_techUpgrades[g].CellId.y);
        ypa_log_out("TESTGEMS: gem %d purpose %d owner %d\n", (int)g, (int)c.PurposeType, (int)c.owner);
        yw->yw_ActivateWunderstein(&c, (int)g);
        if ( !yw->_coopCopilot ) // (the copilot shows the station's history)
            yw->HistoryEventAdd( World::History::Upgrade(c.CellId.x, c.CellId.y, yw->_userRobo->_owner, yw->_techUpgrades[g].Type, yw->_upgradeVehicleId, yw->_upgradeWeaponId, yw->_upgradeBuildId) );
        ypa_log_out("TESTGEMS: gem %d type %d vhcl %d weapon %d bld %d\n", (int)g, yw->_techUpgrades[g].Type, yw->_upgradeVehicleId, yw->_upgradeWeaponId, yw->_upgradeBuildId);
    }
    if ( yw->_weaponProtos.size() > 7 )
        ypa_log_out("TESTGEMS: weapon 7 energy %d\n", yw->_weaponProtos[7].energy);
}

// Tests: UA_TESTDEBRIEF=1 with UA_TESTLEVEL=N: at 3 s the level is won with a made-up history
// (deterministic: 12 min of a moving front, kills, power stations and upgrades) to see the
// debriefing without playing. See UA_TESTDEBRIEFAT in main.cpp
static void yw_testDebriefHistory(NC_STACK_ypaworld *yw)
{
    using namespace World::History;
    const int W = yw->_mapSize.x, H = yw->_mapSize.y;
    std::vector<int> own(W * H, 0);
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
            own[y * W + x] = yw->_lvlPrimevalOwnMap(x, y);

    int enemies[8], nEn = 0;
    for (int i = 2; i < 7; i++)
        if ( (1 << i) & yw->_levelInfo.OwnerMask )
            enemies[nEn++] = i;
    if ( !nEn )
        enemies[nEn++] = 6;

    uint32_t rs = 12345;
    auto rnd = [&rs](int n) { rs = rs * 1103515245u + 12345u; return (int)((rs >> 16) % (uint32_t)std::max(1, n)); };

    yw->_history.Clear();
    yw->CoopClearKills();
    const int nPl = SDL_getenv("UA_TESTDEBRIEF4") ? 4 : 2; // UA_TESTDEBRIEF4=1: four players

    const int dirs[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    auto front = [&](int who, int &fx, int &fy) // a sector of someone else next to one of who
    {
        for (int tries = 0; tries < 400; tries++)
        {
            int x = 1 + rnd(W - 2), y = 1 + rnd(H - 2);
            if ( own[y * W + x] == who )
                continue;
            for (auto &d : dirs)
                if ( own[(y + d[1]) * W + x + d[0]] == who ) { fx = x; fy = y; return true; }
        }
        return false;
    };
    const uint32_t durMs = 12 * 60 * 1024;
    uint32_t endMs = durMs;
    int upg = 0;
    const int upgAt[6] = {90, 170, 230, 300, 370, 430};
    const int upgType[6] = {World::UPGRADE_WEAPON, World::UPGRADE_ARMOR, World::UPGRADE_VEHICLE, World::UPGRADE_BUILDING, World::UPGRADE_RADARE, World::UPGRADE_VEHICLE};
    int step = 0;
    for (uint32_t t = 1500; t < durMs; t += 1500, step++)
    {
        int fx = W / 2, fy = H / 2;
        int mine = 0, all = 0;
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++)
                if ( yw->IsGamePlaySector({x, y}) )
                {
                    all++;
                    mine += own[y * W + x] == 1;
                }
        if ( mine * 4 >= all * 3 || !front(1, fx, fy) )
        {
            endMs = t;
            break; // three quarters taken: the mission is over, nobody fights on
        }
        yw->_history.Write( Frame(t).MakeByteArray() );
        if ( rnd(100) < 22 )
        {
            own[fy * W + fx] = 1;
            yw->_history.Write( Conq(fx, fy, 1).MakeByteArray() );
            if ( rnd(100) < 6 )
                yw->_history.Write( PowerST(fx, fy, 1).MakeByteArray() );
        }
        if ( rnd(100) < 5 )
        {
            int en = enemies[rnd(nEn)], ex, ey;
            if ( front(en, ex, ey) && own[ey * W + ex] == 1 )
            {
                own[ey * W + ex] = en;
                yw->_history.Write( Conq(ex, ey, en).MakeByteArray() );
            }
        }
        for (int k = rnd(100) < 45 ? 1 + rnd(2) : 0; k > 0; k--)
        {
            int en = enemies[rnd(nEn)];
            bool ours = rnd(100) < 70;
            uint8_t owners = ours ? (1 << 3) | en : (en << 3) | 1;
            if ( ours && rnd(100) < 40 )
            {
                owners |= 0x80;
                int drv = nPl == 2 ? (rnd(100) < 58 ? 0 : 1) : (rnd(100) < 40 ? 0 : 1 + rnd(3));
                yw->_coopKills[drv]++;
                yw->_coopKillSeq.push_back(drv);
            }
            int px = (fx * 256 + rnd(256)) / W, py = (fy * 256 + rnd(256)) / H;
            yw->_history.Write( VhclKill(owners, 1, px, py).MakeByteArray() );
        }
        if ( rnd(100) < 25 )
            yw->_history.Write( VhclCreate(1, 1, (fx * 256 + rnd(256)) / W, (fy * 256 + rnd(256)) / H).MakeByteArray() );
        if ( upg < 6 && step == upgAt[upg] )
        {
            int v = 1 + upg, b = 1;
            yw->_history.Write( Upgrade(fx, fy, 1, upgType[upg], upgType[upg] == World::UPGRADE_BUILDING ? 0 : v, 0,
                                        upgType[upg] == World::UPGRADE_BUILDING ? b : 0).MakeByteArray() );
            upg++;
        }
    }
    yw->_history.Write( Frame(endMs).MakeByteArray() );
    yw->_coopNames[0] = "Lukimator";
    yw->_coopNames[1] = "Copilot";
    if ( nPl == 4 )
    {
        yw->_coopNames[2] = "Third";
        yw->_coopNames[3] = "Fourth";
    }
}

void NC_STACK_ypaworld::HistoryAktCreate(NC_STACK_ypabact *bact)
{
    HistoryEventAdd( World::History::VhclCreate(bact->_owner, bact->_vehicleID, bact->_position.x * 256.0 / bact->_wrldSize.x, bact->_position.z * 256.0 / bact->_wrldSize.y) );
}

void NC_STACK_ypaworld::HistoryAktKill(NC_STACK_ypabact *bact)
{
    if ( bact->_killer )
    {
        uint8_t owners = (bact->_killer->_owner << 3) | bact->_owner;

        if ( !_coopCampaign && (bact->_killer->getBACT_viewer() || (bact->_killer->_status_flg & BACT_STFLAG_ISVIEW)) )
        {
            owners |= 0x80;
        }

        // COOP campaign: who of the two drove the killer (the station machine counts).
        // Copilot = the unit it simulates; station player = his unit, also while he
        // looks through one of its missiles (the launcher keeps USERINPT, not VIEWER).
        // A missile still in flight after the player left the unit counts for the
        // last driver for 10 s. The units that die because their station was destroyed
        // are no one's kill. The "player kill" flag of the history follows the same
        // rule, so the debriefing can count each player's kills up as it replays.
        if ( _coopCampaign && bact->_killer->_owner == _coopStationOwner && bact->_owner != _coopStationOwner && !bact->_coopDiedWithHost )
        {
            NC_STACK_ypabact *k = bact->_killer;
            int drv = -1;

            // Only a direct kill counts (20-11): the unit is driven by that player, or its missile was fired
            // by them less than 10 s ago. Someone only looking through it (a copilot sitting in the station while a
            // gun or the station kills by itself) does not: the bot got 3 kills like that (19-11), given to "player
            // 1" (with two players, the other one), which at 3 was whoever reached the host first
            if ( k->_coopDrive == NC_STACK_ypabact::COOPDRIVE_REMOTE )
            {
                for (int s = 1; s < COOP_MAXPLAYERS; s++)
                    if ( _coopPlayers[s].DriveID == k->_gid )
                        drv = s;
                if ( drv < 0 && k->_coopLastDriver > 0 ) // its drive just timed out
                    drv = k->_coopLastDriver;
            }
            else if ( k->getBACT_viewer() || (k->_oflags & BACT_OFLAG_USERINPT) )
                drv = 0;
            else if ( k->_coopLastDriver >= 0 && _timeStamp - k->_coopDriverStamp < 10000 )
                drv = k->_coopLastDriver;

            if ( drv >= 0 )
            {
                owners |= 0x80;
                if ( !_coopCopilot )
                {
                    _coopKills[drv]++;
                    _coopKillSeq.push_back(drv);
                }
            }
            if ( !_coopCopilot ) // who gets each kill and why (the bot got 3 sitting in the station, 19-11)
                log_netlog("COOP KILL: unit %x (owner %d) by %x type %d -> player %d (drive %d, viewer %d, input %d, looked at %d, last driver %d %d ms ago)\n",
                           bact->_gid, bact->_owner, k->_gid, k->_bact_type, drv, (int)k->_coopDrive, (int)k->getBACT_viewer(),
                           (k->_oflags & BACT_OFLAG_USERINPT) ? 1 : 0, (k->_status_flg & BACT_STFLAG_ISVIEW) ? 1 : 0,
                           k->_coopLastDriver, k->_coopLastDriver >= 0 ? (int)(_timeStamp - k->_coopDriverStamp) : -1);
        }

        if ( bact->getBACT_viewer() || (bact->_status_flg & BACT_STFLAG_ISVIEW) )
            owners |= 0x40;

        uint16_t vp = bact->_vehicleID;

        if ( bact->_bact_type == BACT_TYPES_ROBO )
            vp |= 0x8000;

        HistoryEventAdd( World::History::VhclKill(owners, vp, bact->_position.x * 256.0 / bact->_wrldSize.x, bact->_position.z * 256.0 / bact->_wrldSize.y) );
    }
}

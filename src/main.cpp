#define GLOBAL
#ifdef _WIN32
#include <windows.h>
#include <mmsystem.h>
#else
#include <unistd.h> // chdir
#include <dirent.h>
#include <sys/stat.h>
#include <strings.h>
#include <cerrno>
#include <cstdio>
#endif
#include "system/fsmgr.h"
#include "system/system.h"
#include "env.h"

#include "includes.h"
#include "system/gfx.h"
#include "system/inpt.h"
#include "winp.h"
#include "wintimer.h"

#include "ade.h"
#include "area.h"
#include "amesh.h"
#include "bitmap.h"
#include "bmpAnm.h"
#include "base.h"
#include "ilbm.h"
#include "particle.h"
#include "embed.h"
#include "network.h"
#include "windp.h"
#include "ypabact.h"
#include "ypatank.h"
#include "ypacar.h"
#include "ypaflyer.h"
#include "yparobo.h"
#include "ypaufo.h"
#include "3ds.h"
#include "image.h"


#include "font.h"
#include "yw.h"

#include "button.h"



#include "gui/widget.h"
#include "gui/uawidgets.h"
#include "gui/uamsgbox.h"
#include "gui/uaempty.h"
#include "system/movie.h"
#include "system/inivals.h"
#include "obj3d.h"
#include "coop_version.h"
#include "coopupdate.h"

// Tests: list of the tiles drawn (GFX::Engine.TileDump) in env:snaps/<name>_tiles.txt
static void TestWriteTileDump(const std::string &name)
{
    if ( !GFX::Engine.TileDump )
        return;
    if ( FSMgr::FileHandle *f = uaOpenFileAlloc(fmt::sprintf("env:snaps/%s_tiles.txt", name.c_str()), "w") )
    {
        for (const auto &t : *GFX::Engine.TileDump)
            f->printf("%s\n", t.second.c_str());
        delete f;
    }
}

#ifdef UA_TESTZERONEW
// Test builds only (-DUA_TESTZERONEW): every new'd object starts zeroed, to tell uninitialized memory
// from other differences between two runs of the deterministic bench (UA_TESTFIXEDDT)
#include <new>
void *operator new(size_t n) { void *p = calloc(1, n ? n : 1); if ( !p ) throw std::bad_alloc(); return p; }
void *operator new[](size_t n) { void *p = calloc(1, n ? n : 1); if ( !p ) throw std::bad_alloc(); return p; }
void operator delete(void *p) noexcept { free(p); }
void operator delete[](void *p) noexcept { free(p); }
void operator delete(void *p, size_t) noexcept { free(p); }
void operator delete[](void *p, size_t) noexcept { free(p); }
#endif


int dword_513638 = 0;
int dword_51362C = 0;
int dword_513630 = 0;
std::string buildDate;

int tform_inited = 0;
std::string campaignEnvAtStart; // Metropolis Dawn: env given with -env or remembered
int audio_inited = 0;
int input_inited = 0;

enum GAME_SCREEN_MODE {
    GAME_SCREEN_MODE_UNKNOWN = 0,
    GAME_SCREEN_MODE_MENU = 1,
    GAME_SCREEN_MODE_GAME = 2,
    GAME_SCREEN_MODE_REPLAY = 3
};

GAME_SCREEN_MODE GameScreenMode;
UserData userdata;

int ProcessGameplayFrame()
{
    ypaworld->Process(&world_update_arg);

    const TLevelInfo &levelInfo = ypaworld->GetLevelInfo();

    switch( levelInfo.State )
    {
    case TLevelInfo::STATE_COMPLETED:
    case TLevelInfo::STATE_ABORTED:
    {
        // Metropolis Dawn: the final level of this campaign was won -> the next one after the
        // victory video and the debriefing (ProcessMenuFrame)
        if ( levelInfo.State == TLevelInfo::STATE_COMPLETED && !SDL_getenv("UA_TESTDEBRIEF") ) // (the test stays in this campaign)
        {
            std::string next = NC_STACK_ypaworld::CampaignNextEnv(ypaworld->_campaignEnv, levelInfo.LevelID);
            if ( !next.empty() )
            {
                ypaworld->_campaignNext = next;
                ypaworld->_campaignUnlockNew = NC_STACK_ypaworld::CampaignIndex(next) > NC_STACK_ypaworld::CampaignMaxReached(ypaworld->_GameShell->UserName);
                ypa_log_out("CAMPAIGN: final level %d won, next campaign %s%s\n", levelInfo.LevelID, next.c_str(), ypaworld->_campaignUnlockNew ? " (new)" : "");
            }
        }

        ypaworld->DeleteLevel();

        // Tests: UA_TESTWINMAP=1: this coop level was played from the shared campaign map (the normal way)
        if ( SDL_getenv("UA_TESTWINMAP") && ypaworld->_coopBackToLobby )
        {
            userdata.coopMap = true;
            userdata.coopMapHost = userdata.isHost;
        }

        // COOP campaign: the station player keeps the progress of a won level, as in the campaign
        // (also when nobody else was left in the session: the level was still won and
        // the unlocked units must stay)
        bool coopLobby = ypaworld->_coopBackToLobby;

        if ( SDL_getenv("UA_TESTDEBRIEF") || SDL_getenv("UA_TESTWIN") ) // back from the level: the debriefing runs in the campaign screen
        {
            userdata.EnvMode = ENVMODE_SINGLEPLAY;
        }
        if ( ypaworld->_gameWasCoopCampaign && !ypaworld->_coopCopilot && levelInfo.State == TLevelInfo::STATE_COMPLETED )
            dword_513638 = 0;

        if ( dword_513638 || levelInfo.State == TLevelInfo::STATE_ABORTED )
        {
            // (it would take the name from callsign.def: the coop copilot came back as "Unnamed")
            const std::string callsign = userdata.netPlayerName;
            if ( !ypaworld->LoadSettings(userdata.BuildProtoStateFile(), 
                                         userdata.UserName,
                                         (World::SDF_BUDDY | World::SDF_PROTO | World::SDF_USER),
                                         false))
                return 0;
            userdata.netPlayerName = callsign;

            dword_513638 = 0;
        }

        int v0 = 1;

        if ( userdata.remoteMode )
            v0 = 0;

        if ( coopLobby )
            log_netlog("COOP: after the level, back to the %s (%s)\n", userdata.coopMap ? "shared map" : "lobby", userdata.isHost ? "host" : "copilot");
        if ( coopLobby && userdata.coopMap )
        {
            // COOP campaign: back to the shared campaign map, session kept
            userdata.returnToLobby = false;
            userdata.returnToTitle = false;
            userdata.EnvMode = ENVMODE_SINGLEPLAY;
        }
        else if ( coopLobby )
        {
            // COOP campaign: after the debriefing (if any) back to the lobby, session kept
            // Like after any net game the shell starts in the campaign screen; the
            // lobby opens after the debriefing, or at once if there is none
            userdata.returnToLobby = true;
            userdata.returnToTitle = true;
            userdata.EnvMode = ENVMODE_SINGLEPLAY;
        }
        else if ( ypaworld->_gameWasCoopCampaign && ypaworld->_coopCopilot ) // (isHost is already cleared with the session)
        {
            // COOP campaign: the copilot left the level alone (Exit, host lost): out of the session, to the
            // title (GameShellUiHandleInput, once its campaign is its own again). It ended on its campaign map
            userdata.returnToTitle = false;
            userdata.coopLeftToTitle = true;
            userdata.EnvMode = ENVMODE_SINGLEPLAY;
            log_netlog("COOP: left the level out of the session, to the title\n");
        }
        else if ( userdata.EnvMode == ENVMODE_NETPLAY )
        {
            userdata.returnToTitle = true;
            userdata.EnvMode = ENVMODE_SINGLEPLAY;
        }
        else
        {
            userdata.returnToTitle = false;
        }

        GameScreenMode = GAME_SCREEN_MODE_UNKNOWN;
        world_update_arg.TimeStamp = 0;

        userdata.lastInputEvent = 0;
        userdata.GameIsOver = true;

        if ( ypaworld->OpenGameShell() )
        {
            GameScreenMode = GAME_SCREEN_MODE_MENU;
            Input::Engine.QueryInput(&input_states);

            if (!v0)
                return 0;
        }
        else
        {
            ypa_log_out("GameShell-Error!!!\n");
            ypaworld->DeinitGameShell();
            return 0;
        }
    }
    break;

    case TLevelInfo::STATE_RESTART:
    {
        ypaworld->DeleteLevel();

        if ( !ypaworld->LoadGame( fmt::sprintf("save:%s/%d.rst", userdata.UserName, levelInfo.LevelID) ) )
            ypa_log_out("Warning, load error\n");

        Input::Engine.QueryInput(&input_states);
    }
    break;

    case TLevelInfo::STATE_SAVE:
    {
        if ( !ypaworld->SaveGame( fmt::sprintf("save:%s/%d.sgm", userdata.UserName, 0) ) )
            ypa_log_out("Warning, Save error\n");

        Input::Engine.QueryInput(&input_states);
    }
    break;

    case TLevelInfo::STATE_LOAD:
    {
        ypaworld->DeleteLevel();

        if ( !ypaworld->LoadGame( fmt::sprintf("save:%s/%d.sgm", userdata.UserName, 0) ) )
            ypa_log_out("Warning, load error\n");

        Input::Engine.QueryInput(&input_states);
    }
    break;

    default:
        break;
    }

    return 1;
}

std::string sub_4107A0(uint32_t a1)
{
    if ( userdata.snaps.empty() )
        return std::string();

    int v2 = a1 % userdata.snaps.size();

    if ( dword_51362C == v2 )
    {
        if ( v2 )
        {
            v2 = v2 - 1;
        }
        else if ( (userdata.snaps.size() - 1) > 0 )
        {
            v2 = 1;
        }
    }

    dword_51362C = v2;
    return userdata.snaps[v2];
}

int sb_0x411324__sub2__sub0(base_64arg *arg)
{
    if ( (userdata.p_YW->_replayPlayer->field_74 - 3) <= userdata.p_YW->_replayPlayer->frame_id  &&  dword_513630 )
    {
        ypaworld->ypaworld_func164();

        if ( !ypaworld->ypaworld_func162( sub_4107A0(arg->TimeStamp) ) )
        {
            GameScreenMode = GAME_SCREEN_MODE_MENU;

            Input::Engine.QueryInput(&input_states);

            return 0;
        }

        dword_513630 = 1;
        GameScreenMode = GAME_SCREEN_MODE_REPLAY;
    }

    ypaworld->ypaworld_func163(arg);

    yw_arg165 arg165;
    arg165.field_0 = 0;
    arg165.frame = 0;

    int cont_play = 1;

    if ( arg->field_8->KbdLastHit == Input::KC_N )
    {
        arg165.field_0 = 4;
    }
    else if ( arg->field_8->KbdLastHit == Input::KC_P )
    {
        arg165.field_0 = 2;
    }
    else if ( arg->field_8->KbdLastHit == Input::KC_R )
    {
        arg165.field_0 = 3;
    }
    else if ( arg->field_8->KbdLastHit == Input::KC_S )
    {
        arg165.field_0 = 1;
    }
    else if ( arg->field_8->KbdLastHit == Input::KC_V )
    {
        arg165.frame = -10;
        arg165.field_0 = 7;
    }
    else if ( arg->field_8->KbdLastHit == Input::KC_B )
    {
        arg165.field_0 = 5;
    }
    else if ( arg->field_8->KbdLastHit == Input::KC_M )
    {
        arg165.frame = 10;
        arg165.field_0 = 7;
    }
    else if ( arg->field_8->KbdLastHit == Input::KC_SPACE || arg->field_8->KbdLastHit == Input::KC_ESCAPE )
    {
        cont_play = 0;
    }

    if ( arg165.field_0 )
        ypaworld->ypaworld_func165(&arg165);

    return cont_play;
}

int ProcessReplayFrame()
{
    if ( !sb_0x411324__sub2__sub0(&world_update_arg) )
    {
        ypaworld->ypaworld_func164();

        if ( dword_513638 )
        {
            if ( !ypaworld->LoadSettings(userdata.BuildProtoStateFile(),
                                         userdata.UserName,
                                         (World::SDF_BUDDY | World::SDF_PROTO | World::SDF_USER),
                                         false) )
                return 0;

            dword_513638 = 0;
        }

        GameScreenMode = GAME_SCREEN_MODE_UNKNOWN;
        world_update_arg.TimeStamp = 0;
        userdata.lastInputEvent = 0;

        if ( !ypaworld->OpenGameShell() )
        {
            ypa_log_out("GameShell-Error!!!\n");
            ypaworld->DeinitGameShell();

            return 0;
        }

        userdata.p_YW->_levelInfo.State = TLevelInfo::STATE_MENU;

        GameScreenMode = GAME_SCREEN_MODE_MENU;

        input_states = TInputState();

        Input::Engine.QueryInput(&input_states);
    }
    return 1;
}

int ProcessMenuFrame()
{
    userdata.GlobalTime = world_update_arg.TimeStamp;
    userdata.DTime = world_update_arg.DTime;
    userdata.Input = &input_states;

    // Metropolis Dawn: back on the map after the final level (video and debriefing done):
    // on to the next campaign. Before the shell runs, so that a briefing the coop host
    // opens meanwhile is shown with the new campaign.
    // Tests: UA_TESTNEWPROFILE=<name>: 3 s after the menu opens, «new game» with that name, as from the profiles screen
    if ( const char *np = SDL_getenv("UA_TESTNEWPROFILE") )
    {
        static uint32_t t0 = 0;
        static bool done = false;
        if ( !t0 && userdata.HasInited )
            t0 = SDL_GetTicks();
        if ( t0 && !done && SDL_GetTicks() - t0 > 3000 && ypaworld->GetLevelInfo().State == TLevelInfo::STATE_MENU )
        {
            done = true;
            userdata.userNameDir = np;
            userdata.diskListActiveElement = 0;
            int idx = 1; // an existing profile: «start again» (the overwrite question answered yes)
            for (const ProfilesNode &p : userdata.profiles)
            {
                if ( !StriCmp(p.name, np) )
                    userdata.diskListActiveElement = idx;
                idx++;
            }
            userdata.sb_0x46cdf8();
        }
    }
    // Tests: UA_TESTLOADPROFILE=<name>: 3 s after the menu opens, «load» that profile; UA_TESTPROFILES=1 lists them in the log
    if ( const char *lp = SDL_getenv("UA_TESTLOADPROFILE") )
    {
        static uint32_t t0 = 0;
        static bool done = false;
        if ( !t0 && userdata.HasInited )
            t0 = SDL_GetTicks();
        if ( t0 && !done && SDL_GetTicks() - t0 > 3000 && ypaworld->GetLevelInfo().State == TLevelInfo::STATE_MENU )
        {
            done = true;
            int idx = 1;
            for (const ProfilesNode &p : userdata.profiles)
            {
                if ( !StriCmp(p.name, lp) )
                {
                    userdata.diskListActiveElement = idx;
                    userdata.sub_46C914();
                    break;
                }
                idx++;
            }
        }
    }
    // Tests: UA_TESTDELPROFILE=<name>: 3 s after the menu opens, «delete» that profile, as from the profiles screen
    if ( const char *dp = SDL_getenv("UA_TESTDELPROFILE") )
    {
        static uint32_t t0 = 0;
        static bool done = false;
        if ( !t0 && userdata.HasInited )
            t0 = SDL_GetTicks();
        if ( t0 && !done && SDL_GetTicks() - t0 > 3000 && ypaworld->GetLevelInfo().State == TLevelInfo::STATE_MENU )
        {
            done = true;
            int idx = 1;
            for (const ProfilesNode &p : userdata.profiles)
            {
                if ( !StriCmp(p.name, dp) )
                {
                    userdata.diskListActiveElement = idx;
                    userdata.userNameDir = p.name;
                    userdata.sub_46C748();
                    break;
                }
                idx++;
            }
        }
    }
    if ( SDL_getenv("UA_TESTPROFILES") && userdata.HasInited )
    {
        static std::string last;
        std::string now = ypaworld->_campaignEnv + ":";
        for (const ProfilesNode &p : userdata.profiles)
            now += fmt::sprintf(" %s(%ds)", p.name, p.totalElapsedTime / 1024);
        now += " | current " + userdata.UserName;
        if ( now != last )
        {
            last = now;
            ypa_log_out("TESTPROFILES %s\n", now.c_str());
        }
    }
    // Tests: UA_TESTCAMPCYCLE=<n>: n campaign changes from the menu, one every 4 s (Resistance -> Ghorkov -> Taerkasten -> ...), then exits
    if ( const char *cyc = SDL_getenv("UA_TESTCAMPCYCLE") )
    {
        static int done = 0;
        static uint32_t last = SDL_GetTicks();
        if ( userdata.EnvMode == ENVMODE_TITLE )
        {
            userdata.sub_bar_button->ShowScreen();
            userdata.titel_button->HideScreen();
            userdata.EnvMode = ENVMODE_SINGLEPLAY;
            ypaworld->GameShellInitBkgMode(userdata.EnvMode);
        }
        if ( SDL_GetTicks() - last > 4000 && ypaworld->_campaignNext.empty() )
        {
            if ( done++ >= atoi(cyc) )
                exit(0);
            last = SDL_GetTicks();
            ypaworld->_campaignNext = NC_STACK_ypaworld::CampaignEnvOf((NC_STACK_ypaworld::CampaignIndex(ypaworld->_campaignEnv) + 1) % 3);
        }
    }
    if ( !ypaworld->_campaignNext.empty()
         && (userdata.EnvMode == ENVMODE_SINGLEPLAY || userdata.EnvMode == ENVMODE_NETPLAY)
         && ypaworld->GetLevelInfo().State == TLevelInfo::STATE_MENU
         && ypaworld->_briefScreen.Stage == TBriefengScreen::STAGE_NONE )
    {
        std::string next = ypaworld->_campaignNext;
        ypaworld->_campaignNext.clear();
        if ( !ypaworld->SwitchCampaign(next) )
            return 0;
        if ( ypaworld->_campaignUnlockNew )
        {
            ypaworld->_campaignUnlockNew = false;
            ypaworld->CampaignUnlockStart();
        }
    }

    // Tests: UA_TESTWINEND=<ms>: closes the debriefing that long after it opens, as a click on it would.
    // UA_TESTUNLOCKAT=<ms,ms,...> since the "new campaign unlocked" screen opens: saves env:snaps/<UA_TESTSHOT>_<i>.ppm
    // at each; with UA_TESTUNLOCKEND=1 it is then closed, otherwise the game exits
    if ( const char *te = SDL_getenv("UA_TESTWINEND") )
    {
        static uint32_t t0 = 0;
        if ( ypaworld->GetLevelInfo().State == TLevelInfo::STATE_DEBRIEFING )
        {
            if ( !t0 )
                t0 = SDL_GetTicks();
            if ( (int)(SDL_GetTicks() - t0) > atoi(te) )
            {
                ypaworld->_briefScreen.Stage = TBriefengScreen::STAGE_CANCEL;
                // as a click or Esc on it does (yw_func2.cpp, HotKeyID 24): with returnToTitle, on at once (the coop
                // copilot to the lobby). Without this the test left it on its campaign screen, which a player never sees
                if ( userdata.returnToTitle )
                    userdata.yw_returnToTitle();
            }
        }
        else
            t0 = 0; // the next debriefing counts again (UA_TESTCAMPAIGN)
    }
    if ( const char *tu = SDL_getenv("UA_TESTUNLOCKAT") )
    {
        static size_t idx = 0;
        if ( ypaworld->_campaignUnlockOn )
        {
            std::vector<int> ats;
            for (const char *p = tu; *p; )
            {
                ats.push_back(atoi(p));
                const char *c = strchr(p, ',');
                if ( !c )
                    break;
                p = c + 1;
            }
            if ( idx < ats.size() && (int)(SDL_GetTicks() - ypaworld->_campaignUnlockT0) > ats[idx] )
            {
                const char *shot = SDL_getenv("UA_TESTSHOT");
                GFX::Engine.SaveScreenshot( fmt::sprintf("env:snaps/%s_%d", shot ? shot : "unlock", (int)idx) );
                idx++;
                if ( idx == ats.size() )
                {
                    if ( SDL_getenv("UA_TESTUNLOCKEND") )
                        ypaworld->CampaignUnlockStop();
                    else
                        exit(0);
                }
            }
        }
        else if ( idx && SDL_getenv("UA_TESTUNLOCKEND") )
        {
            // the map behind it, 2 s later (UA_TESTUNLOCKSTAY=1: the game goes on, the coop test ends by its time limit)
            static uint32_t tEnd = SDL_GetTicks();
            static bool shotDone = false;
            if ( !shotDone && SDL_GetTicks() - tEnd > 2000 )
            {
                shotDone = true;
                const char *shot = SDL_getenv("UA_TESTSHOT");
                GFX::Engine.SaveScreenshot( fmt::sprintf("env:snaps/%s_after", shot ? shot : "unlock") );
                if ( !SDL_getenv("UA_TESTUNLOCKSTAY") )
                    exit(0);
            }
        }
    }

    ypaworld->ProcessGameShell();

    // Tests: UA_TESTNEXTLEVEL=<n>: the coop host starts that level from the map, 5 s after the "new campaign unlocked" screen closes
    if ( const char *tn = SDL_getenv("UA_TESTNEXTLEVEL") )
    {
        static uint32_t tOff = 0;
        static bool sawOn = false, started = false;
        // after the "new campaign unlocked" screen, or after the debriefing of any level (08-11)
        if ( ypaworld->_campaignUnlockOn || ypaworld->GetLevelInfo().State == TLevelInfo::STATE_DEBRIEFING )
            sawOn = true;
        else if ( sawOn && !started && userdata.isHost && userdata.coopMap && ypaworld->GetLevelInfo().State == TLevelInfo::STATE_MENU )
        {
            if ( !tOff )
                tOff = SDL_GetTicks();
            if ( SDL_GetTicks() - tOff > 5000 && !ypaworld->_campaignUnlockOn )
            {
                started = true;
                ypa_log_out("TESTNEXTLEVEL: host starts level %d\n", atoi(tn));
                userdata.envAction.action = EnvAction::ACTION_PLAY;
                userdata.envAction.params[0] = atoi(tn);
                userdata.envAction.params[1] = atoi(tn);
            }
        }
    }

    // Tests: UA_TESTCAMPAIGN=<max levels> (coop host, with UA_TESTWIN and UA_TESTWINMAP): follows the campaign by
    // itself: after each debriefing, back on the shared map, logs the map and starts the lowest open level not won
    // yet (the "new campaign unlocked" screen is closed after 4 s); exits when nothing is open or after the maximum
    if ( const char *tc = SDL_getenv("UA_TESTCAMPAIGN") )
    {
        static uint32_t tOff = 0, tUnlock = 0;
        static bool sawOn = false;
        static int played = 1; // the first one came from -cooptest
        const int maxLevels = atoi(tc) > 0 ? atoi(tc) : 200;
        if ( ypaworld->_campaignUnlockOn )
        {
            sawOn = true;
            tOff = 0;
            if ( !tUnlock )
                tUnlock = SDL_GetTicks();
            if ( SDL_GetTicks() - tUnlock > 4000 )
            {
                ypa_log_out("TESTCAMPAIGN: unlock screen closed (campaign '%s')\n", ypaworld->_campaignEnv.c_str());
                ypaworld->CampaignUnlockStop();
                tUnlock = 0;
            }
        }
        else if ( ypaworld->GetLevelInfo().State == TLevelInfo::STATE_DEBRIEFING )
        {
            sawOn = true;
            tOff = 0;
        }
        else if ( sawOn && userdata.isHost && userdata.coopMap && ypaworld->GetLevelInfo().State == TLevelInfo::STATE_MENU
                  && userdata.envAction.action == EnvAction::ACTION_NONE )
        {
            if ( !tOff )
                tOff = SDL_GetTicks();
            if ( SDL_GetTicks() - tOff > 5000 )
            {
                sawOn = false;
                tOff = 0;
                std::string done, open, closed;
                // the order of a player: the trainings first (25, 26 of the Resistance), then what the last win has
                // just opened (the story goes on), then whatever else is open, and the final level of the campaign
                // the last one (it moves to the next campaign: the rest would stay unplayed)
                static std::string prevEnv = "-";
                static std::array<int, 256> prev;
                if ( prevEnv != ypaworld->_campaignEnv )
                {
                    prev.fill(-1);
                    prevEnv = ypaworld->_campaignEnv;
                }
                const std::string &env = ypaworld->_campaignEnv;
                auto isFinal = [&](int l) { return !NC_STACK_ypaworld::CampaignNextEnv(env, l).empty() || (!StriCmp(env, "Taer_env") && l == 78); };
                auto isTraining = [&](int l) { return env.empty() && (l == 25 || l == 26 || l == 27); };
                int nTrain = 0, nNew = 0, nOpen = 0, nFinal = 0;
                for (size_t i = 1; i < ypaworld->_globalMapRegions.MapRegions.size() && i < 256; i++)
                {
                    const TMapRegionInfo &r = ypaworld->_globalMapRegions.MapRegions[i];
                    if ( r.Status == TMapRegionInfo::STATUS_COMPLETED )
                        done += fmt::sprintf(" %d", (int)i);
                    else if ( r.Status == TMapRegionInfo::STATUS_ENABLED )
                    {
                        open += fmt::sprintf(" %d", (int)i);
                        int &slot = isTraining(i) ? nTrain : (isFinal(i) ? nFinal : (prev[i] == TMapRegionInfo::STATUS_DISABLED ? nNew : nOpen));
                        if ( !slot )
                            slot = i;
                    }
                    else if ( r.Status == TMapRegionInfo::STATUS_DISABLED )
                        closed += fmt::sprintf(" %d", (int)i);
                    prev[i] = r.Status;
                }
                int next = nTrain ? nTrain : (nNew ? nNew : (nOpen ? nOpen : nFinal));
                ypa_log_out("TESTCAMPAIGN: campaign '%s', won:%s\n", ypaworld->_campaignEnv.c_str(), done.c_str());
                ypa_log_out("TESTCAMPAIGN: open:%s | closed:%s\n", open.c_str(), closed.c_str());
                // UA_TESTCAMPLOBBY=<n>: after n levels the host takes everyone from the map back to the lobby (with the
                // copilots maybe still in their debriefing) and stays there
                if ( SDL_getenv("UA_TESTCAMPLOBBY") && played >= atoi(SDL_getenv("UA_TESTCAMPLOBBY")) )
                {
                    ypa_log_out("TESTCAMPAIGN: host back to the lobby after %d levels\n", played);
                    userdata.CoopCloseMap(true);
                }
                else if ( !next || played >= maxLevels )
                {
                    ypa_log_out("TESTCAMPAIGN: end (%d levels played, %s)\n", played, next ? "maximum reached" : "nothing open");
                    exit(0);
                }
                else
                {
                    if ( ypaworld->_globalMapRegions.MapRegions[next].MapDirectory.empty() )
                        ypa_log_out("TESTCAMPAIGN: level %d is open but has no level file!\n", next);
                    played++;
                    ypa_log_out("TESTCAMPAIGN: host starts level %d (%s), #%d\n", next, ypaworld->_globalMapRegions.MapRegions[next].MapName.c_str(), played);
                    userdata.envAction.action = EnvAction::ACTION_PLAY;
                    userdata.envAction.params[0] = next;
                    userdata.envAction.params[1] = next;
                }
            }
        }
    }

    // Remaster (tests): UA_TESTLEVEL=N starts level N straight from the menu (once)
    {
        static bool testLevelDone = false;
        const char *tl = SDL_getenv("UA_TESTLEVEL");
        if ( !testLevelDone && tl && atoi(tl) > 0 && userdata.envAction.action == EnvAction::ACTION_NONE )
        {
            testLevelDone = true;
            userdata.envAction.action = EnvAction::ACTION_PLAY;
            userdata.envAction.params[0] = atoi(tl);
        }
    }

    // Tests: UA_TESTOPTS=<name> opens the options menu at 2 s, saves env:snaps/<name>.ppm at 4 s and exits
    if ( const char *to = SDL_getenv("UA_TESTOPTS") )
    {
        static int stage = 0;
        static uint32_t t0 = 0;
        const std::string name = to;
        if ( stage == 0 && userdata.EnvMode == ENVMODE_TITLE ) { stage = 1; t0 = SDL_GetTicks(); }
        else if ( stage == 1 && SDL_GetTicks() - t0 > 2000 ) {
            // UA_TESTMENU=save|input|msg: another screen instead of the options
            const char *m = SDL_getenv("UA_TESTMENU");
            const std::string menu = m ? m : "";
            if ( menu == "save" ) userdata.ShowSaveLoadMenu();
            else if ( menu == "input" ) userdata.ShowInputSettings();
            else if ( menu == "msg" ) userdata.ShowMenuMsgBox(0, "Test message box", "Second line of the test", false);
            else if ( menu == "title" ) {} // the main menu itself (its version corner)
            else userdata.ShowOptionsMenu();
            if ( SDL_getenv("UA_TESTSTYLELIST") ) // and the Style list open (Classic / Remastered / Reforged)
                userdata.p_YW->GuiWinOpen( &userdata.d3d_listvw );
            stage = 2; t0 = SDL_GetTicks(); GFX::Engine.TileDump = new std::map<uint32_t, std::string>; }
        else if ( stage == 2 && SDL_GetTicks() - t0 > 2000 )
        {
            GFX::Engine.SaveScreenshot( fmt::sprintf("env:snaps/%s", name.c_str()) );
            if ( const char *vs = SDL_getenv("UA_TESTVIEWSTEP") ) // the slider of Horizon Depth was moved there: OK (>= 10: Cancel)
            {
                if ( atoi(vs) >= 10 )
                    userdata.sub_46A3C0();
                else
                    userdata.sb_0x46aa8c();
                ypa_log_out("TESTVIEWSTEP: slider %d of %d, setting %d, far view %d\n", userdata.video_button->GetSliderData(1174)->value, userdata.video_button->GetSliderData(1174)->max, GFX::Engine.ViewStep(), userdata.GFXFlags & World::GFX_FLAG_FARVIEW ? 1 : 0);
            }
            TestWriteTileDump(name);
            exit(0);
        }
        if ( stage == 2 && SDL_getenv("UA_TESTVIEWSTEP") )
        {
            // once: where the mouse would leave it (0 Min ... 3 = x2); with UA_TESTVIEWSTEP2, there a second later
            static bool moved = false, moved2 = false;
            const char *v2 = NULL;
            if ( !moved )
                userdata.video_button->GetSliderData(1174)->value = atoi(SDL_getenv("UA_TESTVIEWSTEP")) % 10;
            else if ( !moved2 && SDL_GetTicks() - t0 > 1000 )
            {
                moved2 = true;
                if ( (v2 = SDL_getenv("UA_TESTVIEWSTEP2")) )
                    userdata.video_button->GetSliderData(1174)->value = atoi(v2);
                if ( SDL_getenv("UA_TESTVIEWCLASSIC") ) // and the style chosen in the list
                    userdata.confRemaster = 0;
            }
            userdata.video_button->Refresh(1174); // the mouse does it
            moved = true;
        }
        // UA_TESTTIP=1: with the two-line tooltip of the Style option
        if ( stage == 2 && SDL_getenv("UA_TESTTIP") )
        {
            userdata.p_YW->SetShowingTooltip(NC_STACK_ypaworld::TIP_COOP_STYLE);
            // and once the width in interface px of each line of the two-line tooltips
            static bool tipLogged = false;
            if ( !tipLogged )
            {
                tipLogged = true;
                for (int32_t id : {NC_STACK_ypaworld::TIP_COOP_STYLE, NC_STACK_ypaworld::TIP_COOP_UISCALE, NC_STACK_ypaworld::TIP_COOP_BARSCALE, NC_STACK_ypaworld::TIP_COOP_FPS, NC_STACK_ypaworld::TIP_COOP_VIEW})
                {
                    userdata.p_YW->SetShowingTooltip(id);
                    std::string tip = userdata.p_YW->GetTooltipString();
                    size_t nl = tip.find('\n');
                    ypa_log_out("TESTTIP %d %d\n", GFX::Engine.TextWidthPx(tip.substr(0, nl)), GFX::Engine.TextWidthPx(tip.substr(nl + 1)));
                }
                userdata.p_YW->SetShowingTooltip(NC_STACK_ypaworld::TIP_COOP_STYLE);
            }
        }
    }

    // Tests: UA_TESTTITLE=<name> saves the main menu at 3 s (env:snaps/<name>.ppm) and exits
    if ( const char *tt = SDL_getenv("UA_TESTTITLE") )
    {
        // UA_TESTPRESS=<button id>: that button held down
        if ( const char *press = SDL_getenv("UA_TESTPRESS") )
            if ( userdata.titel_button )
                userdata.titel_button->TestPressed = atoi(press);
        if ( SDL_getenv("UA_TESTTIP") ) // with the tooltip of a button
            userdata.p_YW->SetShowingTooltip(NC_STACK_ypaworld::TIP_COOP_CAMPAIGN);
        tt = SDL_getenv("UA_TESTTITLE"); // SDL_getenv shares its buffer
        static uint32_t t0 = 0;
        if ( !GFX::Engine.TileDump )
            GFX::Engine.TileDump = new std::map<uint32_t, std::string>;
        if ( userdata.EnvMode == ENVMODE_TITLE )
        {
            if ( !t0 )
                t0 = SDL_GetTicks();
            else if ( SDL_GetTicks() - t0 > 3000 )
            {
                GFX::Engine.SaveScreenshot( fmt::sprintf("env:snaps/%s", tt) );
                TestWriteTileDump(tt);
                exit(0);
            }
        }
    }

    // Tests: UA_TESTMAP=<name> opens the campaign map (UA_TESTMAPCOOP=1: with the coop look),
    // saves env:snaps/<name>.ppm at 3 s and exits
    if ( const char *tm = SDL_getenv("UA_TESTMAP") )
    {
        static int stage = 0;
        static uint32_t t0 = 0;
        if ( stage == 0 && userdata.EnvMode == ENVMODE_TITLE )
        {
            if ( SDL_getenv("UA_TESTMAPCOOP") )
                userdata.coopMap = true;
            userdata.sub_bar_button->ShowScreen();
            userdata.titel_button->HideScreen();
            userdata.EnvMode = SDL_getenv("UA_TESTMAPTUT") ? ENVMODE_TUTORIAL : ENVMODE_SINGLEPLAY; // UA_TESTMAPTUT=1: the tutorial's
            ypaworld->GameShellInitBkgMode(userdata.EnvMode);
            stage = 1;
            t0 = SDL_GetTicks();
        }
        else if ( stage == 1 && SDL_GetTicks() - t0 > 3000 )
        {
            GFX::Engine.SaveScreenshot( fmt::sprintf("env:snaps/%s", tm) );
            exit(0);
        }

        // UA_TESTMAPUNLOCK=<1 | 2>: Ctrl+Shift+U on the map at 1 s; 2: and answered yes at 2 s
        if ( const char *tu = SDL_getenv("UA_TESTMAPUNLOCK") )
        {
            static int us = 0;
            if ( stage == 1 && us == 0 && SDL_GetTicks() - t0 > 1000 )
            {
                userdata.AskUnlockCampaigns();
                us = 1;
            }
            else if ( stage == 1 && us == 1 && tu[0] == '2' && SDL_GetTicks() - t0 > 2000 && userdata._menuMsgBox->IsEnabled() )
            {
                userdata._menuMsgBox->GetMsgBox()->Result = 1;
                userdata._menuMsgBox->SetEnable(false);
                us = 2;
            }
        }
    }

    // Tests: UA_TESTDEBRIEF=1 + UA_TESTDEBRIEFAT=<ms,ms,...> since the debriefing opens: saves
    // env:snaps/<UA_TESTSHOT or debrief>_<i>.ppm at each and exits after the last. UA_TESTDEBRIEFCOOP=1: coop campaign
    if ( const char *ta = SDL_getenv("UA_TESTDEBRIEFAT") )
    {
        static uint32_t t0 = 0;
        static int idx = 0;
        if ( ypaworld->GetLevelInfo().State == TLevelInfo::STATE_DEBRIEFING )
        {
            if ( !t0 )
            {
                t0 = SDL_GetTicks();
                if ( SDL_getenv("UA_TESTDEBRIEFCOOP") )
                    ypaworld->_gameWasCoopCampaign = true;
            }
            std::vector<int> ats;
            for (const char *p = ta; *p; )
            {
                ats.push_back(atoi(p));
                const char *c = strchr(p, ',');
                if ( !c )
                    break;
                p = c + 1;
            }
            if ( idx < (int)ats.size() && (int)(SDL_GetTicks() - t0) > ats[idx] )
            {
                const char *shot = SDL_getenv("UA_TESTSHOT");
                GFX::Engine.SaveScreenshot( fmt::sprintf("env:snaps/%s_%d", shot ? shot : "debrief", idx) );
                idx++;
                if ( idx == (int)ats.size() )
                    exit(0);
            }
        }
    }

    // Tests: UA_TESTBRIEF=N opens the briefing of level N (no video), saves at 8 s
    // env:snaps/<UA_TESTSHOT or brief_N>.ppm and exits (for the briefing mock-ups)
    if ( const char *tb = SDL_getenv("UA_TESTBRIEF") )
    {
        static int stage = 0;
        static uint32_t t0 = 0;
        int lvl = atoi(tb);
        if ( stage == 0 && lvl > 0 && userdata.EnvMode == ENVMODE_TITLE )
        {
            userdata.sub_bar_button->ShowScreen();
            userdata.titel_button->HideScreen();
            userdata.EnvMode = ENVMODE_SINGLEPLAY;
            stage = 1;
            t0 = SDL_GetTicks();
        }
        else if ( stage == 1 && SDL_GetTicks() - t0 > 1500 )
        {
            if ( ypaworld->InitBriefing(lvl) )
            {
                if ( ypaworld->_briefScreen.Stage == TBriefengScreen::STAGE_MOVIE )
                    ypaworld->_briefScreen.Stage = TBriefengScreen::STAGE_LOADED;
            }
            stage = 2;
            t0 = SDL_GetTicks();
        }
        else if ( stage == 2 && SDL_getenv("UA_TESTBRIEFPLAY") && SDL_GetTicks() - t0 > 3000 )
        {
            // UA_TESTBRIEFPLAY=1: Start Mission (as the briefing button); UA_TESTDUMPFRAMES=N saves the
            // next N frames shown (env:snaps/f_NNN.ppm, quarter size)
            if ( const char *df = SDL_getenv("UA_TESTDUMPFRAMES") )
                System::TestDumpFrames = atoi(df);
            userdata.envAction.action = EnvAction::ACTION_PLAY;
            userdata.envAction.params[0] = lvl;
            userdata.envAction.params[1] = lvl;
            stage = 3;
        }
        else if ( stage == 2 && (int)(SDL_GetTicks() - t0) > (SDL_getenv("UA_TESTBRIEFAT") ? atoi(SDL_getenv("UA_TESTBRIEFAT")) : 8000) )
        {
            const char *shot = SDL_getenv("UA_TESTSHOT");
            GFX::Engine.SaveScreenshot( fmt::sprintf("env:snaps/%s", shot ? shot : fmt::sprintf("brief_%d", lvl).c_str()) );
            exit(0);
        }
    }

    // COOP map: the host's pick (after its briefing) starts the level for both
    if ( userdata.envAction.action == EnvAction::ACTION_PLAY && userdata.CoopMapActive() && userdata.isHost )
    {
        userdata.netLevelID = userdata.envAction.params[0];
        userdata.netLevelName = ypaworld->GetLevelName(userdata.netLevelID);
        log_netlog("COOP: the host starts level %d from the map\n", userdata.netLevelID);
        userdata.sub_46DC1C(); // UAMSG_LOAD to the copilot, ACTION_NETPLAY here
    }

    if ( userdata.envAction.action == EnvAction::ACTION_QUIT )
        return 0;
    else if ( userdata.envAction.action == EnvAction::ACTION_PLAY )
    {
        userdata.SaveSettings();
        ypaworld->CloseGameShell();

        GameScreenMode = GAME_SCREEN_MODE_UNKNOWN;

        if ( !userdata.SaveBuildProtoState() )
            return 0;

        yw_arg161 v22;
        v22.lvlID = userdata.envAction.params[0];
        v22.field_4 = 0;

        if ( !ypaworld->ypaworld_func183(&v22) )
        {
            ypa_log_out("Sorry, unable to init this level!\n");

            ypaworld->DeinitGameShell();
            return 0;
        }
        GameScreenMode = GAME_SCREEN_MODE_GAME;
        Input::Engine.QueryInput(&input_states);
    }
    else if ( userdata.envAction.action == EnvAction::ACTION_LOAD )
    {
        GameScreenMode = GAME_SCREEN_MODE_UNKNOWN;

        const TLevelInfo &a4 = ypaworld->GetLevelInfo();

        userdata.SaveSettings();
        ypaworld->CloseGameShell();

        if ( !userdata.SaveBuildProtoState() )
            return 0;

        if ( !ypaworld->LoadGame( fmt::sprintf("save:%s/%d.sgm", userdata.UserName, 0) ) )
        {
            ypa_log_out("Error while loading level (level %d, User %s\n", a4.LevelID, userdata.UserName.c_str());

            ypaworld->DeinitGameShell();
            return 0;
        }
        GameScreenMode = GAME_SCREEN_MODE_GAME;
        Input::Engine.QueryInput(&input_states);
    }
    else if ( userdata.envAction.action == EnvAction::ACTION_NETPLAY )
    {
        userdata.SaveSettings();

        if ( !userdata.SaveBuildProtoState() )
            return 0;

        dword_513638 = 1;

        // COOP: a briefing the host opened while I was still in my debriefing was never shown; the level
        // starts anyway, so forget it (it opened by itself after the next debriefing, 11-11)
        if ( ypaworld->_coopBriefPending )
        {
            log_netlog("COOP: briefing of level %d not shown, forgotten (the level starts)\n", ypaworld->_coopBriefPending);
            ypaworld->_coopBriefPending = 0;
        }

        ypaworld->CloseGameShell();

        // Tests: UA_TESTSLOWLOAD=<ms>,<n>: the n-th net level starts loading that much later here (a slower machine:
        // the copilots reach the host in another order than in the level before)
        if ( const char *sl = SDL_getenv("UA_TESTSLOWLOAD") )
        {
            static int netLevels = 0;
            netLevels++;
            const char *at = strchr(sl, ',');
            if ( netLevels == (at ? atoi(at + 1) : 1) )
            {
                ypa_log_out("TESTSLOWLOAD: net level #%d loads %d ms later\n", netLevels, atoi(sl));
                SDL_Delay(atoi(sl));
            }
        }

        yw_arg161 v22;
        v22.lvlID = userdata.envAction.params[0];
        v22.field_4 = 0;

        GameScreenMode = GAME_SCREEN_MODE_UNKNOWN;

        if ( !ypaworld->ypaworld_func179(&v22) )
        {
            ypa_log_out("Sorry, unable to init this level for network!\n");
            ypaworld->DeinitGameShell();

            return 0;
        }

        GameScreenMode = GAME_SCREEN_MODE_GAME;
        Input::Engine.QueryInput(&input_states);
    }
    else if ( userdata.envAction.action == EnvAction::ACTION_REPLAY )
    {
        std::string repname = sub_4107A0(world_update_arg.TimeStamp);
        if ( repname.empty() )
        {
            userdata.lastInputEvent = world_update_arg.TimeStamp;
            return 1;
        }

        if ( !userdata.SaveBuildProtoState() )
            return 0;

        dword_513638 = 1;

        ypaworld->CloseGameShell();

        GameScreenMode = GAME_SCREEN_MODE_UNKNOWN;

        if ( ypaworld->ypaworld_func162(repname) )
        {
            dword_513630 = 1;
            GameScreenMode = GAME_SCREEN_MODE_REPLAY;
        }
        else
        {
            ypa_log_out("Sorry, unable to init player!\n");
            world_update_arg.TimeStamp = 0;
            userdata.lastInputEvent = 0;

            if ( !ypaworld->OpenGameShell() )
            {
                ypa_log_out("GameShell-Error!!!\n");
                ypaworld->DeinitGameShell();
                return 0;
            }

            GameScreenMode = GAME_SCREEN_MODE_MENU;
        }

        Input::Engine.QueryInput(&input_states);
    }

    return 1;
}


int ProcessNextFrame()
{
    input_states = TInputState();
    Input::Engine.QueryInput(&input_states);

    if ( userdata.ResetInputPeriod )
    {
        input_states.Period = 1;
        userdata.ResetInputPeriod = false;
    }

    // COOP: the original added 1 tick (1/1024 s) every frame here: the game ran faster than real time,
    // the more the higher the fps (+7 % at 60, +15 % at 144) and the two coop machines drifted apart.
    // The timer now never gives 0 (wintimer.cpp), so this is only a guard
    if ( input_states.Period < 1 )
        input_states.Period = 1;

    // Tests: UA_TESTFIXEDDT=<ticks> -> every frame advances the game by exactly that (1024 ticks = 1 s):
    // the same run every time, so two builds can be compared state by state (UA_TESTBENCH hash)
    static const int fixedDt = SDL_getenv("UA_TESTFIXEDDT") ? atoi(SDL_getenv("UA_TESTFIXEDDT")) : 0;
    if ( fixedDt > 0 )
        input_states.Period = fixedDt;

    world_update_arg.DTime = input_states.Period;
    world_update_arg.field_8 = &input_states;

    world_update_arg.TimeStamp += input_states.Period;
    

    // If mouse captured, enable releative mouse control
    if (ypaworld->_mouseGrabbed)
        System::SetReleativeMouse(true);
    else
        System::SetReleativeMouse(false);
    
    Gui::Root::Instance.TimersUpdate( input_states.Period );

    if ( GameScreenMode == GAME_SCREEN_MODE_MENU )
    {
        return ProcessMenuFrame();
    }
    else if ( GameScreenMode == GAME_SCREEN_MODE_GAME )
    {
        return ProcessGameplayFrame();
    }
    else if ( GameScreenMode == GAME_SCREEN_MODE_REPLAY )
    {
        return ProcessReplayFrame();
    }
    return 1;
}

int init_classesLists_and_variables()
{
    ypa_log__ypa_general_log();
    log_install_crash_handler();

    // Test of the crash log: "-crashtest" crashes on purpose
    if ( System::FindCmdLineArg("-crashtest") >= 0 )
    {
        volatile int *p = NULL;
        *p = 1;
    }
    if ( System::FindCmdLineArg("-crashtest2") >= 0 )
    {
        std::vector<int> v;
        v.at(3) = 1; // uncaught std::out_of_range -> terminate
    }

    init_d3dlog();
    init_dinputlog();

    Nucleus::ClassList.push_back( Nucleus::MakeClassDescr<NC_STACK_nucleus>() );
    Nucleus::ClassList.push_back( Nucleus::MakeClassDescr<NC_STACK_rsrc>() );
    Nucleus::ClassList.push_back( Nucleus::MakeClassDescr<NC_STACK_bitmap>() );
    Nucleus::ClassList.push_back( Nucleus::MakeClassDescr<NC_STACK_skeleton>() );
    Nucleus::ClassList.push_back( Nucleus::MakeClassDescr<NC_STACK_ilbm>() );
    Nucleus::ClassList.push_back( Nucleus::MakeClassDescr<NC_STACK_sklt>() );
    Nucleus::ClassList.push_back( Nucleus::MakeClassDescr<NC_STACK_ade>() );
    Nucleus::ClassList.push_back( Nucleus::MakeClassDescr<NC_STACK_area>() );
    Nucleus::ClassList.push_back( Nucleus::MakeClassDescr<NC_STACK_base>() );
    Nucleus::ClassList.push_back( Nucleus::MakeClassDescr<NC_STACK_bmpanim>() );
    Nucleus::ClassList.push_back( Nucleus::MakeClassDescr<NC_STACK_amesh>() );
    Nucleus::ClassList.push_back( Nucleus::MakeClassDescr<NC_STACK_particle>() );
    Nucleus::ClassList.push_back( Nucleus::MakeClassDescr<NC_STACK_embed>() );
    Nucleus::ClassList.push_back( Nucleus::MakeClassDescr<NC_STACK_idev>() );
    //Nucleus::ClassList.push_back( Nucleus::MakeClassDescr<NC_STACK_input>() );
    Nucleus::ClassList.push_back( Nucleus::MakeClassDescr<NC_STACK_itimer>() );
    //Nucleus::ClassList.push_back( Nucleus::MakeClassDescr<NC_STACK_iwimp>() );
    Nucleus::ClassList.push_back( Nucleus::MakeClassDescr<NC_STACK_sample>() );
    Nucleus::ClassList.push_back( Nucleus::MakeClassDescr<NC_STACK_wav>() );
    Nucleus::ClassList.push_back( Nucleus::MakeClassDescr<NC_STACK_button>() );
    Nucleus::ClassList.push_back( Nucleus::MakeClassDescr<NC_STACK_network>() );
    Nucleus::ClassList.push_back( Nucleus::MakeClassDescr<NC_STACK_winp>() );
    Nucleus::ClassList.push_back( Nucleus::MakeClassDescr<NC_STACK_wintimer>() );
    Nucleus::ClassList.push_back( Nucleus::MakeClassDescr<NC_STACK_windp>() );
    Nucleus::ClassList.push_back( Nucleus::MakeClassDescr<NC_STACK_ypaworld>() );
    Nucleus::ClassList.push_back( Nucleus::MakeClassDescr<NC_STACK_ypabact>() );
    Nucleus::ClassList.push_back( Nucleus::MakeClassDescr<NC_STACK_ypatank>() );
    Nucleus::ClassList.push_back( Nucleus::MakeClassDescr<NC_STACK_yparobo>() );
    Nucleus::ClassList.push_back( Nucleus::MakeClassDescr<NC_STACK_ypamissile>() );
    Nucleus::ClassList.push_back( Nucleus::MakeClassDescr<NC_STACK_ypaflyer>() );
    Nucleus::ClassList.push_back( Nucleus::MakeClassDescr<NC_STACK_ypacar>() );
    Nucleus::ClassList.push_back( Nucleus::MakeClassDescr<NC_STACK_ypaufo>() );
    Nucleus::ClassList.push_back( Nucleus::MakeClassDescr<NC_STACK_ypagun>() );
    Nucleus::ClassList.push_back( Nucleus::MakeClassDescr<NC_STACK_3ds>() );
    Nucleus::ClassList.push_back( Nucleus::MakeClassDescr<NC_STACK_image>() );
    Nucleus::ClassList.push_back( Nucleus::MakeClassDescr<NC_STACK_Obj3D>() );

    return 1;
}

void deinit_globl_engines()
{
    if ( tform_inited )
        TF::Engine.Deinit();
    if ( input_inited )
        Input::Engine.Deinit();
    if ( audio_inited )
        SFXEngine::SFXe.deinit();

    ypa_log_out("Nucleus shutdown:\n");
}

int WinMain__sub0__sub0()
{
    ypaworld = 0;
    GameScreenMode = GAME_SCREEN_MODE_UNKNOWN;
    userdata.clear();
    input_states = TInputState();
    world_update_arg = base_64arg();

    if ( !init_classesLists_and_variables() )
    {
        sub_412038("Couldn't open Nucleus!");
        deinit_globl_engines();
        return 0;
    }

    Common::Env.AddGlobalIniKey("gfx.display  = win3d.class");
    Common::Env.AddGlobalIniKey("gfx.display2 = windd.class");
    Common::Env.AddGlobalIniKey("gfx.engine     = gfx.engine");
    Common::Env.AddGlobalIniKey("tform.engine   = tform_ng.engine");
    Common::Env.AddGlobalIniKey("input.engine   = input.engine");
    Common::Env.AddGlobalIniKey("input.wimp     = winp");
    Common::Env.AddGlobalIniKey("input.keyboard = winp");
    Common::Env.AddGlobalIniKey("input.slider[10] = winp:mousex");
    Common::Env.AddGlobalIniKey("input.slider[11] = winp:mousey");
    Common::Env.AddGlobalIniKey("input.slider[12] = winp:joyx winp:joyrudder");
    Common::Env.AddGlobalIniKey("input.slider[13] = winp:joyy");
    Common::Env.AddGlobalIniKey("input.slider[14] = winp:joythrottle");
    Common::Env.AddGlobalIniKey("input.slider[15] = winp:joyhatx");
    Common::Env.AddGlobalIniKey("input.slider[16] = winp:joyhaty");
    Common::Env.AddGlobalIniKey("input.button[16] = winp:joyb0");
    Common::Env.AddGlobalIniKey("input.button[17] = winp:joyb1");
    Common::Env.AddGlobalIniKey("input.button[18] = winp:joyb2");
    Common::Env.AddGlobalIniKey("input.button[19] = winp:joyb3");
    Common::Env.AddGlobalIniKey("input.button[20] = winp:joyb4");
    Common::Env.AddGlobalIniKey("input.button[21] = winp:joyb5");
    Common::Env.AddGlobalIniKey("input.button[22] = winp:joyb6");
    Common::Env.AddGlobalIniKey("input.button[23] = winp:joyb7");

    audio_inited = SFXEngine::SFXe.init();
    input_inited = Input::Engine.Init();
    tform_inited = TF::Engine.Init();

    if ( !audio_inited )
    {
        sub_412038("Couldn't open audio engine!");
        deinit_globl_engines();
        return 0;
    }

    if ( !tform_inited )
    {
        sub_412038("Couldn't open tform engine!");
        deinit_globl_engines();
        return 0;
    }
    if ( !input_inited )
    {
        sub_412038("Couldn't open input engine!");
        deinit_globl_engines();
        return 0;
    }

    return 1;
}

// COOP: first line of a file of one word (user.def), without the end of line
static std::string FirstLineOf(FSMgr::FileHandle *f)
{
    std::string line;
    if ( f )
    {
        f->ReadLine(&line);
        while ( !line.empty() && (line.back() == '\r' || line.back() == '\n' || line.back() == ' ') )
            line.pop_back();
        delete f;
    }
    return line;
}

static bool SavedProfileExists(const std::string &name)
{
    if ( name.empty() )
        return false;
    FSMgr::FileHandle *f = uaOpenFileAlloc(fmt::sprintf("save:%s/user.txt", name), "r");
    const bool ok = f != NULL;
    delete f;
    return ok;
}

void sub_44A1FC(NC_STACK_ypaworld *yw); // yw_func2.cpp

// COOP 25-11: no profile at all to start with: a new one, as in "new game" (the game closed itself without a word)
static void MakeFirstProfile(const std::string &name)
{
    ypa_log_out("Warning: no profile to start with, making a new one (%s)\n", name.c_str());
    uaCreateDir("save:");
    uaCreateDir(fmt::sprintf("save:%s", name));

    for (TMapRegionInfo &mp : ypaworld->_globalMapRegions.MapRegions)
    {
        if ( mp.Status != TMapRegionInfo::STATUS_NONE && mp.Status != TMapRegionInfo::STATUS_NETWORK )
            mp.Status = TMapRegionInfo::STATUS_DISABLED;
    }
    sub_44A1FC(ypaworld); // first level(s): env:levels.def

    ypaworld->_maxRoboEnergy = 0;
    ypaworld->_maxReloadConst = 0;
    ypaworld->_playersStats.fill(World::TPlayerStatus());
    ypaworld->_beamEnergyCapacity = ypaworld->_beamEnergyStart;
    ypaworld->_levelInfo.JodieFoster.fill(0);

    // sound and video as the game brings them (SDU7); the rest of userdata is still empty here
    userdata.soundVolume = userdata.musicVolume = 127;
    userdata.soundFlags |= World::SF_CDSOUND;
    userdata.GFXFlags |= World::GFX_FLAG_FARVIEW | World::GFX_FLAG_SKYRENDER | World::GFX_FLAG_SOFTMOUSE | World::GFX_FLAG_16BITTEXTURE;
    userdata.enemyIndicator = true;
    userdata.fxnumber = 16;

    userdata.UserName = name;
    if ( !ypaworld->SaveSettings(&userdata, fmt::sprintf("%s/user.txt", name), World::SDF_ALL) )
        ypa_log_out("Warning! Error while saving user data for %s\n", name.c_str());

    for (const ProfilesNode &p : userdata.profiles)
        if ( !StriCmp(p.name, name) )
            return;
    userdata.profiles.emplace_back();
    userdata.profiles.back().name = name;
}

int yw_initGameWithSettings()
{
    // COOP 25-11: the profile of this campaign's user.def; if it is not there, SDU7 (only the Resistance has it),
    // the commander of the Resistance's user.def, or any other of this campaign
    const std::string wanted = FirstLineOf( uaOpenFileAlloc("env:user.def", "r") );
    if ( wanted.empty() )
        ypa_log_out("Warning: No default user set\n");

    std::string user = wanted;
    if ( !SavedProfileExists(user) )
    {
        if ( !wanted.empty() )
            ypa_log_out("Warning: default user file doesn't exist (save:%s/user.txt)\n", wanted.c_str());

        user = "SDU7";
        if ( !SavedProfileExists(user) )
            user = FirstLineOf( FSMgr::iDir::openFileAlloc("env/user.def", "r") );
        if ( !SavedProfileExists(user) )
        {
            user.clear();
            for (const ProfilesNode &p : userdata.profiles)
            {
                if ( SavedProfileExists(p.name) )
                {
                    user = p.name;
                    break;
                }
            }
        }
        if ( user.empty() )
        {
            user = wanted.empty() ? std::string("NEWUSER") : wanted;
            MakeFirstProfile(user);
        }
        ypa_log_out("Starting with the profile %s\n", user.c_str());
    }

    userdata.UserName = user;
    const std::string settingsFileName = fmt::sprintf("%s/user.txt", user);

    userdata.diskListActiveElement = -1;

    int v8 = 1;
    for ( ProfileList::iterator it = userdata.profiles.begin(); it != userdata.profiles.end(); it++ )
    {
        if ( !StriCmp(it->name, userdata.UserName) )
        {
            userdata.diskListActiveElement = v8;
            break;
        }

        v8++;
    }

    return ypaworld->LoadSettings(settingsFileName,
                                  userdata.UserName,
                                  World::SDF_ALL,
                                  true, true) != 0;
}

void ReadSnapsDir()
{
    FSMgr::DirIter dir = uaOpenDir("env:snaps/");

    if ( dir )
    {
        FSMgr::iNode *entr;
        while ( dir.getNext(&entr) )
        {
            if ( entr->getType() == FSMgr::iNode::NTYPE_FILE && !StriCmp(entr->getName().substr(0, 4), "demo") )
                userdata.snaps.push_back( fmt::sprintf("env:snaps/%s", entr->getName()) );
        }
    }
}

void sub_4113E8()
{
    if ( ypaworld )
    {
        if ( GameScreenMode == GAME_SCREEN_MODE_GAME )
        {
            ypaworld->DeleteLevel();
            ypaworld->DeinitGameShell();
        }
        else if ( GameScreenMode == GAME_SCREEN_MODE_MENU )
        {
            userdata.SaveSettings();
            ypaworld->CloseGameShell();
            ypaworld->DeinitGameShell();
        }

        ypaworld->Delete();
    }

    deinit_globl_engines();
}

int WinMain__sub0__sub1()
{
    buildDate = "COOP " UA_COOP_VERSION; // COOP: the host and the copilot need the same exe (checked on join)
//    strcpy(buildDate, __DATE__);
//    strcat(buildDate, " ");
//    strcat(buildDate, __TIME__);

    ypaworld = Nucleus::CInit<NC_STACK_ypaworld>( { {NC_STACK_ypaworld::YW_ATT_BUILD_DATE, std::string(buildDate)} } );
    
    Gui::UA::yw = ypaworld;
    if ( ypaworld )
    {
        ypaworld->_campaignEnv = campaignEnvAtStart;
        // Test: "-campaign Ghor_env" switches to that campaign on entering the campaign map
        // (as if the final level had been won). "-campaign base" goes back to the Resistance.
        int32_t ci = System::FindCmdLineArg("-campaign");
        if ( ci < 0 )
            ci = System::FindCmdLineArg("-campana"); // before 27-11
        std::vector<std::string> &cl = System::GetCmdLineArray();
        if ( ci >= 0 && ci + 1 < (int32_t)cl.size() )
            ypaworld->_campaignNext = cl[ci + 1];
    }
    
    if ( !ypaworld )
    {
        ypa_log_out("Unable to init ypaworld.class\n");
        return 0;
    }

    if ( !ypaworld->InitGameShell(&userdata) )
    {
        ypa_log_out("Unable to init shell structure\n");
        return 0;
    }

    if ( !yw_initGameWithSettings() )
    {
        ypa_log_out("Unable to init game with default settings\n");
        return 0;
    }

    if ( !userdata.HasInited && !ypaworld->OpenGameShell())
    {
        ypa_log_out("Error: Unable to open Gameshell\n");
        return 0;
    }

    GameScreenMode = GAME_SCREEN_MODE_MENU;
    ReadSnapsDir();

    return 1;
}

void HandleMods()
{
    std::string modname;
    
    std::vector<std::string> &cmdl = System::GetCmdLineArray();
    int32_t i = System::FindCmdLineArg("-mod");
    if (i >= 0 && i + 1 < (int32_t)cmdl.size())
        modname = cmdl[i + 1];
    
    if (modname.empty())
        return;
    
    FSMgr::iNode *node = FSMgr::iDir::findNode("mods");
    
    if (!node || node->getType() != FSMgr::iNode::NTYPE_DIR)
        return;
    
    node->Detach();
    
    FSMgr::iNode *imod = ((FSMgr::iDir *)node)->getNode(modname);
    
    if (!imod || imod->getType() != FSMgr::iNode::NTYPE_DIR)
    {
        delete node;
        return;
    }
    
    imod->Detach();
    delete node;
    
    FSMgr::iDir *mod = dynamic_cast<FSMgr::iDir *>(imod);
    if (!mod)
    {
        delete imod;
        return;
    }

    // Detach original basepath "save" and "env" dirs
    FSMgr::iDir::GetRoot()->Detach("save");
    FSMgr::iDir::GetRoot()->Detach("env");
    
    // Make sure save and env created in mod dir and complete replace it
    FSMgr::iDir::GetRoot()->addNode( mod->MakeDir("save") );
    FSMgr::iDir::GetRoot()->addNode( mod->MakeDir("env") );

    // COOP: the same for Metropolis Dawn's campaigns (Ghor_env/Taer_env assign save = Ghorsave/Taersave):
    // their profiles, settings and logs stay in the mod and never mix with the game's own folders.
    // The env dirs only when the mod brings its own copy (they hold assign.txt, levels.def...)
    for (const char *d : {"Ghorsave", "Taersave", "Ghor_env", "Taer_env"})
    {
        bool isSave = !StriCmp(d, "Ghorsave") || !StriCmp(d, "Taersave");
        FSMgr::iNode *mine = mod->getNode(d);
        if ( !mine && isSave && FSMgr::iDir::GetRoot()->getNode(d) )
            mine = mod->MakeDir(d);
        if ( !mine || mine->getType() != FSMgr::iNode::NTYPE_DIR )
            continue;
        FSMgr::iDir::GetRoot()->Detach(d);
        FSMgr::iDir::GetRoot()->addNode( mine );
    }

    FSMgr::iDir::GetRoot()->Override( mod );
    
    delete mod;
    
    World::AllowMods(true);
}

int WinMain__sub0()
{
    if ( WinMain__sub0__sub0() )
    {
        std::vector<std::string> &cmdl = System::GetCmdLineArray();
        int32_t i = System::FindCmdLineArg("-env");
        std::string envDir;
        if (i >= 0 && i + 1 < (int32_t)cmdl.size())
            envDir = cmdl[i + 1];
        else
        {
            // Metropolis Dawn: start in the campaign we were playing (yw_func2.cpp SwitchCampaign)
            FSMgr::FileHandle *cf = FSMgr::iDir::openFileAlloc("env/coop_campaign.txt", "r");
            if ( cf )
            {
                cf->ReadLine(&envDir);
                while ( !envDir.empty() && (envDir.back() == '\r' || envDir.back() == '\n' || envDir.back() == ' ') )
                    envDir.pop_back();
                delete cf;
                // Only if that campaign is there
                FSMgr::FileHandle *as = envDir.empty() ? NULL : FSMgr::iDir::openFileAlloc(envDir + "/assign.txt", "r");
                if ( !as )
                    envDir.clear();
                delete as;
                // COOP 25-11: and with a profile to play it; otherwise the Resistance
                if ( !envDir.empty() && !NC_STACK_ypaworld::CampaignCanStart(envDir) )
                {
                    ypa_log_out("CAMPAIGN: no profile of %s to start with, starting in the Resistance\n", envDir.c_str());
                    envDir.clear();
                }
            }
        }
        if ( !envDir.empty() )
            Common::Env.SetPrefix("env", envDir);
        campaignEnvAtStart = envDir;

        if ( WinMain__sub0__sub1() )
            return 1;
        deinit_globl_engines();
    }

    return 0;
}

uint32_t maxTicks = 1000/60; // init on 60FPS

// COOP 27-11: our own copies (the players) are the Standalone Package + mods\coop, with OUR exe in the
// game folder as well (the old layout's, that the earlier updater relaunches): started from there it only
// launches mods\coop\UA_coop.exe with the same arguments. A public install has OpenUA's own exe there, so this
// never runs for anyone else. UA_NOREDIRECT=1: no (tests that run the exe of a folder made from another one)
static void RedirectToInstalledMod()
{
#ifdef _WIN32
    if ( System::FindCmdLineArg("-mod") >= 0 || SDL_getenv("UA_NOREDIRECT") )
        return;
    wchar_t self[MAX_PATH];
    DWORD n = GetModuleFileNameW(NULL, self, MAX_PATH);
    if ( n == 0 || n >= MAX_PATH )
        return;
    std::wstring dir(self, n);
    size_t sl = dir.find_last_of(L"\\/");
    if ( sl == std::wstring::npos )
        return;
    dir.resize(sl);
    // already the mod's exe (…\mods\<name>\): StartAsInstalledMod
    size_t up = dir.find_last_of(L"\\/");
    if ( up != std::wstring::npos )
    {
        std::wstring parent = dir.substr(0, up);
        size_t pp = parent.find_last_of(L"\\/");
        if ( _wcsicmp(parent.substr(pp == std::wstring::npos ? 0 : pp + 1).c_str(), L"mods") == 0 )
            return;
    }
    std::wstring target = dir + L"\\mods\\coop\\UA_coop.exe";
    if ( GetFileAttributesW(target.c_str()) == INVALID_FILE_ATTRIBUTES )
        return;

    // the same arguments: what follows the program in the command line
    std::wstring args;
    const wchar_t *cl = GetCommandLineW();
    bool quoted = false;
    for ( ; *cl && (quoted || (*cl != L' ' && *cl != L'\t')); cl++ )
        if ( *cl == L'"' )
            quoted = !quoted;
    args = cl;
    std::wstring cmd = L"\"" + target + L"\"" + args;
    std::vector<wchar_t> buf(cmd.begin(), cmd.end());
    buf.push_back(0);
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof(si));
    si.cb = sizeof(si);
    if ( CreateProcessW(target.c_str(), buf.data(), NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi) )
    {
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
        exit(0);
    }
#endif
}

// COOP: installed as an OpenUA mod (<game>/mods/<name>/UA_coop.exe with its own DLLs) the exe can be
// started with a double click: without -mod, if it sits in a "mods" folder it moves to the game folder
// and loads itself as the mod <name> (HandleMods). Anywhere else nothing changes.
static void StartAsInstalledMod()
{
    if ( System::FindCmdLineArg("-mod") >= 0 )
        return;

    char *bp = SDL_GetBasePath();
    if ( !bp )
        return;
    std::string base = bp;
    SDL_free(bp);

    while ( !base.empty() && (base.back() == '\\' || base.back() == '/') )
        base.pop_back();
    size_t p = base.find_last_of("\\/");
    if ( p == std::string::npos )
        return;
    std::string name = base.substr(p + 1);
    std::string parent = base.substr(0, p);
    size_t q = parent.find_last_of("\\/");
    if ( name.empty() || q == std::string::npos || StriCmp(parent.substr(q + 1), "mods") )
        return;
    std::string game = parent.substr(0, q);

#ifdef _WIN32
    // SDL gives UTF-8: wide call, the folder may have accents
    std::wstring wgame(game.size() + 1, L'\0');
    int n = MultiByteToWideChar(CP_UTF8, 0, game.c_str(), -1, &wgame[0], (int)wgame.size());
    if ( n <= 0 || !SetCurrentDirectoryW(wgame.c_str()) )
        return;
#else
    if ( chdir(game.c_str()) != 0 )
        return;
#endif
    System::AddCmdLine("-mod");
    System::AddCmdLine(name);
}

// COOP: a mod keeps its own profiles, settings and logs (HandleMods detaches the game's). The first time,
// the mod gets a copy of the game's ENV, SAVE and Metropolis Dawn folders (assign.txt, startup.def,
// settings.tmp, the default profiles...): the mod's zip carries none of the game's files and the game's
// own folders are only read, never written
#ifdef _WIN32
static bool CopyDirTree(const std::wstring &from, const std::wstring &to)
{
    if ( !CreateDirectoryW(to.c_str(), NULL) && GetLastError() != ERROR_ALREADY_EXISTS )
        return false;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((from + L"\\*").c_str(), &fd);
    if ( h == INVALID_HANDLE_VALUE )
        return true;
    do
    {
        std::wstring n = fd.cFileName;
        if ( n == L"." || n == L".." )
            continue;
        if ( fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY )
            CopyDirTree(from + L"\\" + n, to + L"\\" + n);
        else
            CopyFileW((from + L"\\" + n).c_str(), (to + L"\\" + n).c_str(), TRUE);
    } while ( FindNextFileW(h, &fd) );
    FindClose(h);
    return true;
}
#else
// Linux and the rest: same copy with POSIX calls. Names are found ignoring case (a Linux copy of the CD may
// have env/ or ENV/), and the mod's folders take the names the Windows version uses
static bool CopyDirTree(const std::string &from, const std::string &to)
{
    if ( mkdir(to.c_str(), 0755) != 0 && errno != EEXIST )
        return false;
    DIR *dir = opendir(from.c_str());
    if ( !dir )
        return true;
    while ( struct dirent *e = readdir(dir) )
    {
        std::string n = e->d_name;
        if ( n == "." || n == ".." )
            continue;
        const std::string src = from + "/" + n, dst = to + "/" + n;
        struct stat st;
        if ( stat(src.c_str(), &st) != 0 )
            continue;
        if ( S_ISDIR(st.st_mode) )
            CopyDirTree(src, dst);
        else if ( access(dst.c_str(), F_OK) != 0 ) // never over an existing file
        {
            FILE *in = fopen(src.c_str(), "rb");
            if ( !in )
                continue;
            if ( FILE *out = fopen(dst.c_str(), "wb") )
            {
                char buf[65536];
                size_t k;
                while ( (k = fread(buf, 1, sizeof(buf), in)) > 0 )
                    fwrite(buf, 1, k, out);
                fclose(out);
            }
            fclose(in);
        }
    }
    closedir(dir);
    return true;
}

// The entry of folder `in` named `name` ignoring case, or "" if there is none
static std::string FindNoCase(const std::string &in, const std::string &name)
{
    std::string found;
    if ( DIR *dir = opendir(in.c_str()) )
    {
        while ( struct dirent *e = readdir(dir) )
            if ( !strcasecmp(e->d_name, name.c_str()) )
            {
                found = e->d_name;
                break;
            }
        closedir(dir);
    }
    return found;
}

static bool IsDir(const std::string &path)
{
    struct stat st;
    return !path.empty() && stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}
#endif

static void SeedModFolders()
{
#ifdef _WIN32
    std::vector<std::string> &cmdl = System::GetCmdLineArray();
    int32_t i = System::FindCmdLineArg("-mod");
    if ( i < 0 || i + 1 >= (int32_t)cmdl.size() || cmdl[i + 1].empty() )
        return;

    std::wstring name(cmdl[i + 1].size() + 1, L'\0');
    if ( MultiByteToWideChar(CP_UTF8, 0, cmdl[i + 1].c_str(), -1, &name[0], (int)name.size()) <= 0 )
        return;
    name.resize(wcslen(name.c_str()));
    std::wstring mod = L"mods\\" + name;
    DWORD m = GetFileAttributesW(mod.c_str());
    if ( m == INVALID_FILE_ATTRIBUTES || !(m & FILE_ATTRIBUTE_DIRECTORY) )
        return;

    for (const wchar_t *d : {L"ENV", L"SAVE", L"Ghor_env", L"Taer_env", L"Ghorsave", L"Taersave"})
    {
        DWORD src = GetFileAttributesW(d), dst = GetFileAttributesW((mod + L"\\" + d).c_str());
        if ( src == INVALID_FILE_ATTRIBUTES || !(src & FILE_ATTRIBUTE_DIRECTORY) || dst != INVALID_FILE_ATTRIBUTES )
            continue;
        CopyDirTree(d, mod + L"\\" + d);
        // The game's logs are not ours
        for (const wchar_t *log : {L"ypa_log.txt", L"d3dlog.txt", L"dinplog.txt", L"sdlInputLog.txt"})
            DeleteFileW((mod + L"\\" + d + L"\\" + log).c_str());
    }
#else
    std::vector<std::string> &cmdl = System::GetCmdLineArray();
    int32_t i = System::FindCmdLineArg("-mod");
    if ( i < 0 || i + 1 >= (int32_t)cmdl.size() || cmdl[i + 1].empty() )
        return;
    const std::string mods = FindNoCase(".", "mods");
    const std::string modName = mods.empty() ? "" : FindNoCase(mods, cmdl[i + 1]);
    if ( modName.empty() || !IsDir(mods + "/" + modName) )
        return;
    const std::string mod = mods + "/" + modName;

    for (const char *d : {"ENV", "SAVE", "Ghor_env", "Taer_env", "Ghorsave", "Taersave"})
    {
        const std::string src = FindNoCase(".", d);
        if ( !IsDir(src) || !FindNoCase(mod, d).empty() )
            continue;
        const std::string dst = mod + "/" + d;
        CopyDirTree(src, dst);
        // The game's logs are not ours
        for (const char *log : {"ypa_log.txt", "d3dlog.txt", "dinplog.txt", "sdlInputLog.txt"})
        {
            const std::string l = FindNoCase(dst, log);
            if ( !l.empty() )
                remove((dst + "/" + l).c_str());
        }
    }
#endif
}

// COOP 27-11: our files had Spanish names until 27-11; the old ones are renamed once, on start (before the
// folders are scanned), so the rest of the code only knows the English names. Never over an existing file.
static void RenameOldFiles()
{
#ifdef _WIN32
    std::string base;
    {
        std::vector<std::string> &cmdl = System::GetCmdLineArray();
        int32_t i = System::FindCmdLineArg("-mod");
        if ( i >= 0 && i + 1 < (int32_t)cmdl.size() )
            base = "mods\\" + cmdl[i + 1] + "\\";
    }
    auto ren = [](const std::string &from, const std::string &to)
    {
        if ( GetFileAttributesA(from.c_str()) != INVALID_FILE_ATTRIBUTES && GetFileAttributesA(to.c_str()) == INVALID_FILE_ATTRIBUTES )
            MoveFileA(from.c_str(), to.c_str());
    };
    // settings of this machine: in ENV (or, older still, in the campaigns' env: uaOpenMachineFile)
    for ( const char *env : {"ENV\\", "Ghor_env\\", "Taer_env\\"} )
    {
        const std::string d = base + env;
        ren(d + "coop_campana.txt", d + "coop_campaign.txt");
        ren(d + "coop_campana_max.txt", d + "coop_campaign_max.txt");
        ren(d + "coop_escala.txt", d + "coop_display.txt");
        ren(d + "coop_dificultad.txt", d + "coop_difficulty.txt");
        ren(d + "coop_estacion.txt", d + "coop_station.txt");
        ren(d + "coop_red.txt", d + "coop_network.txt");
        ren(d + "ypa_crash_pendiente.txt", d + "ypa_crash_pending.txt");
        ren(d + "ypa_log_anterior.txt", d + "ypa_log_previous.txt");
        for ( int n = 0; n < 30; n++ )
            ren(d + "ypa_log_anterior_" + std::to_string(n) + ".txt", d + "ypa_log_previous_" + std::to_string(n) + ".txt");
        ren(d + "logs\\pendiente_envio.bin", d + "logs\\pending_send.bin");
    }
    // per commander (save/<name>/, the Resistance's save folder)
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA((base + "SAVE\\*").c_str(), &fd);
    if ( h != INVALID_HANDLE_VALUE )
    {
        do
        {
            std::string n = fd.cFileName;
            if ( n == "." || n == ".." || !(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) )
                continue;
            const std::string d = base + "SAVE\\" + n + "\\";
            ren(d + "coop_campana.txt", d + "coop_campaign.txt");
            ren(d + "coop_campana_max.txt", d + "coop_campaign_max.txt");
        } while ( FindNextFileA(h, &fd) );
        FindClose(h);
    }
#endif
}

int main(int argc, char *argv[])
{
    for(int i = 0; i < argc; ++i)
        System::AddCmdLine( std::string(argv[i]) );

    RedirectToInstalledMod();
    StartAsInstalledMod();
    SeedModFolders();
    RenameOldFiles();

    System::IniConf::Init();
    FSMgr::iDir::setBaseDir("");
    
    HandleMods();
    UserData::CoopFlyFileEnsure();
    
    System::IniConf::ReadFromNucleusIni();
    bool gfxVbo = System::IniConf::GfxVBO.Get<bool>();
    
    if (System::IniConf::DevMode.Get<bool>() || System::FindCmdLineArg("-devmode") >= 0)
        World::AllowMods(true);        
    
    System::Init(!gfxVbo);
    
    GFX::Engine.Init();
    System::Movie.Init();
    
    Gui::UA::Init();

    CoopUpdate::Init(); // copies for the other players: look for a new version

    if ( !WinMain__sub0() )
        return 0;

    System::IniConf::ReadFromNucleusIni();

    uint32_t ticks = 0;
    
    Gui::Root::Instance.SetHwCompose(true);
    ypaworld->LoadGuiFonts();
    ypaworld->CreateNewGuiElements();
    
    
    //Gui::Root::Instance.AddPortal( Common::Point(640, 480), Common::Rect(0, 0, 300, 300));
    
    // New gui test windows
    /*Gui::UAWindow *smpl = new Gui::UAWindow("Test1", Common::PointRect(100, 100, 200, 300), 
        Gui::UAWindow::FLAG_WND_RESIZEABLE | 
        Gui::UAWindow::FLAG_WND_VSCROLL | 
        Gui::UAWindow::FLAG_WND_CLOSE );
    smpl->SetEnable(true);
    smpl->SetAlpha(190);

    Gui::Root::Instance.AddWidget(smpl);   
    
    Gui::UAWindow *smpl2 = new Gui::UAWindow("Test2", Common::PointRect(0, 0, 50, 60), 
        Gui::UAWindow::FLAG_WND_RESIZEABLE | 
        Gui::UAWindow::FLAG_WND_VSCROLL | 
        Gui::UAWindow::FLAG_WND_CLOSE |
        Gui::UAWindow::FLAG_WND_HELP | 
        Gui::UAWindow::FLAG_WND_MAXM |
        Gui::UAWindow::FLAG_WND_HSCROLL);
    smpl2->SetEnable(true);*/
    //smpl2->SetAlpha(190);
    
    //scl->MoveTo(100, 100);
    //scl->ResizeWH(300, 360);
    
    //Gui::Root::Instance.AddWidgetPortal(0, smpl2);  
    //Gui::Root::Instance.AddWidget(smpl2);  
    //smpl->AddChild(smpl2);
    
   
    

//    int fps = 0;
//    uint32_t fpstick = SDL_GetTicks() + 1000;

    GFX::Engine.ApplyFrameRate(); // COOP: VSync / Max FPS of the Options screen

    // COOP: frame limiter on the performance counter (it counted whole ms: 144 gave ~166 fps)
    const uint64_t pfreq = SDL_GetPerformanceFrequency();
#ifdef _WIN32
    timeBeginPeriod(1); // 1 ms sleeps (else SDL_Delay(1) can take up to 15 ms and the limiter falls short)
#endif
    (void)ticks;
    (void)pfreq;

    while ( true )
    {
        // UA_TEST_FPS_LOG=1: frames really run every two seconds, in the log (same line as UA Reforged's, for
        // comparisons: "[FPS] n frames in t ms = x fps")
        {
            static const bool fpsLog = SDL_getenv("UA_TEST_FPS_LOG") != NULL;
            static uint32_t fpsT0 = 0, fpsN = 0;
            if ( fpsLog )
            {
                const uint32_t t = SDL_GetTicks();
                if ( !fpsT0 )
                    fpsT0 = t;
                else if ( ++fpsN, t - fpsT0 >= 2000 )
                {
                    ypa_log_out("[FPS] %u frames in %u ms = %.1f fps\n", fpsN, t - fpsT0, fpsN * 1000.0 / (t - fpsT0));
                    fpsT0 = t;
                    fpsN = 0;
                }
            }
        }
        // UA_TESTCRASHAFTER=s: a crash after s seconds; UA_TESTHANGAFTER=s: 25 s without events (the crash log
        // and the hang watcher, log.cpp)
        static const uint32_t testCrash = SDL_getenv("UA_TESTCRASHAFTER") ? atoi(SDL_getenv("UA_TESTCRASHAFTER")) * 1000 : 0;
        static uint32_t testHang = SDL_getenv("UA_TESTHANGAFTER") ? atoi(SDL_getenv("UA_TESTHANGAFTER")) * 1000 : 0;
        if ( testCrash && SDL_GetTicks() > testCrash )
        {
            volatile int *volatile nothing = NULL; // the compiler must not see it coming
            *nothing = 1;
        }
        if ( testHang && SDL_GetTicks() > testHang )
        {
            testHang = 0;
            SDL_Delay(25000);
        }

        if ( !ProcessNextFrame() )
            break;

        // COOP: frame pacing (GFXEngine::PaceFrameStart / PacePresent): wait here only until the next frame
        // has to start, then read the input; the rest of the wait goes right before the swap (even images)
        GFX::Engine.PaceFrameStart();

        if ( System::ProcessEvents() )
            break;


//        fps++;
//        if (SDL_GetTicks() > fpstick)
//        {
//            printf("fps %d\n", fps);
//            fpstick = SDL_GetTicks() + 1000;
//            fps = 0;
//        }

    }
    
    ypaworld->DeleteNewGuiElements();
    
    sub_4113E8();
    Gui::UA::Deinit();
    
    System::Deinit();

    CoopUpdate::RelaunchIfPending(); // after an in-game update: start the new exe

    return 0;
}

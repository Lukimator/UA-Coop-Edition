#include <algorithm>
#include <unordered_set>
#include <stdlib.h>
#include <string.h>
#include <ctime>
#include <stdint.h>
#include <zlib.h>
#include "system/sound.h"
#include "yw.h"
#include "yw_internal.h"
#include "yw_net.h"
#include "log.h"
#include "ypabact.h"
#include "yparobo.h"
#include "ypagun.h"
#include "ypamissile.h"
#include "font.h"
#include "windp.h"
#include "netdiag.h"
#include "fmtlib/printf.h"
#include "system/inivals.h"

// COOP: logs kept by level and date in env/logs (both players, every level). Never overwrites one:
// a name already taken gets _2, _3...
static std::string yw_coopLogArchiveName(int level, const char *who)
{
    FSMgr::iDir::createDir("env/logs");
    std::time_t t = std::time(NULL);
    std::tm tmv;
#ifdef _WIN32
    localtime_s(&tmv, &t);
#else
    localtime_r(&t, &tmv);
#endif
    std::string base = fmt::sprintf("env/logs/%04d%02d%02d_%02d%02d%02d_level%02d_%s", tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday,
                                    tmv.tm_hour, tmv.tm_min, tmv.tm_sec, level, who);
    std::string name = base + ".txt";
    for (int n = 2; FSMgr::iDir::fileExist(name) && n < 1000; n++)
        name = fmt::sprintf("%s_%d.txt", base, n);
    return name;
}

static void yw_coopWriteFile(const std::string &name, const std::vector<uint8_t> &data)
{
    FSMgr::FileHandle *f = FSMgr::iDir::openFileAlloc(name, "wb");
    if ( f )
    {
        f->write(data.data(), data.size());
        delete f;
    }
}

static std::vector<uint8_t> yw_coopReadLog(size_t maxSize, const char *path = "env/ypa_log.txt")
{
    std::vector<uint8_t> data;
    FSMgr::FileHandle *fil = FSMgr::iDir::openFileAlloc(path, "rb");
    if ( fil )
    {
        uint8_t buf[4096];
        size_t rd;
        while ( (rd = fil->read(buf, sizeof(buf))) > 0 )
            data.insert(data.end(), buf, buf + rd);
        delete fil;
    }
    if ( data.size() > maxSize )
        data.erase(data.begin(), data.end() - maxSize);
    return data;
}

// COOP 08-11: this level's part of ypa_log.txt (from where it was when the level loaded), at most
// 8 MB (the end, if more). Before, the last 200 KB of the whole run: long levels lost their start.
static const size_t COOPLOG_MAX = 8 * 1024 * 1024;
static std::vector<uint8_t> yw_coopReadLevelLog(size_t from)
{
    std::vector<uint8_t> data = yw_coopReadLog(SIZE_MAX);
    if ( from > data.size() ) // a new ypa_log.txt since then
        from = 0;
    data.erase(data.begin(), data.begin() + from);
    if ( data.size() > COOPLOG_MAX )
        data.erase(data.begin(), data.end() - COOPLOG_MAX);
    return data;
}

size_t yw_coopLogSize()
{
    size_t sz = 0;
    if ( FSMgr::FileHandle *fil = FSMgr::iDir::openFileAlloc("env/ypa_log.txt", "rb") )
    {
        uint8_t buf[8192];
        size_t rd;
        while ( (rd = fil->read(buf, sizeof(buf))) > 0 )
            sz += rd;
        delete fil;
    }
    return sz;
}

// The copilot's log on the wire (UAMSG_COOPLOGFILE pieces): this header + zlib (text: ~10 times smaller)
struct TCoopLogHead
{
    uint32_t magic;   // COOPLOG_MAGIC
    uint32_t level;   // 0 = not known (log of a crash)
    uint32_t rawSize;
    uint32_t flags;   // COOPLOG_*
};
static const uint32_t COOPLOG_MAGIC = 0x31474C55; // "ULG1"
enum { COOPLOG_LATE = 1, COOPLOG_CRASH = 2, COOPLOG_CUT = 4 };

static std::vector<uint8_t> yw_coopPackLog(const std::vector<uint8_t> &raw, int level, uint32_t flags)
{
    uLongf zlen = compressBound(raw.size());
    std::vector<uint8_t> out(sizeof(TCoopLogHead) + zlen);
    if ( compress2(out.data() + sizeof(TCoopLogHead), &zlen, raw.data(), raw.size(), 6) != Z_OK )
        return std::vector<uint8_t>();
    TCoopLogHead h = {COOPLOG_MAGIC, (uint32_t)level, (uint32_t)raw.size(), flags};
    memcpy(out.data(), &h, sizeof(h));
    out.resize(sizeof(TCoopLogHead) + zlen);
    return out;
}

static bool yw_coopUnpackLog(const std::vector<uint8_t> &in, TCoopLogHead *h, std::vector<uint8_t> *raw)
{
    if ( in.size() < sizeof(TCoopLogHead) )
        return false;
    memcpy(h, in.data(), sizeof(*h));
    if ( h->magic != COOPLOG_MAGIC || h->rawSize > 64 * 1024 * 1024 )
        return false;
    raw->resize(h->rawSize);
    uLongf len = h->rawSize;
    if ( uncompress(raw->data(), &len, in.data() + sizeof(TCoopLogHead), in.size() - sizeof(TCoopLogHead)) != Z_OK || len != h->rawSize )
        return false;
    return true;
}

// Copilot: logs that could not be sent (the connection was gone) wait in this file, packed, one after the
// other ([u32 size][packed]); they go to the host at the start of the next level together
static const char *COOPLOG_PENDING = "env/logs/pending_send.bin";
#include <SDL2/SDL.h>

#define C_2PI_127       0.04947390005653217698   // (2PI / 127)
#define C_127_2PI       20.21267777267070764265  // (127 / 2PI)

extern uint32_t bact_id;
extern uint32_t dword_5A7A80;
extern char **ypaworld__string_pointers;


bool SPEED_DOWN_NET = false;
static uamessage_vhclDataI vhcldata_interpolate;
static uamessage_vhclDataE vhcldata_exact;
uint32_t HNDL_MSG[108];

float maxSpeed = 0.0;

const int netDebug_NUM = 4000;
int netDebug_CREATE_CNT = 0;
uint32_t netDebug_CREATED[7][netDebug_NUM];
int netDebug_DESTROY_CNT = 0;
uint32_t netDebug_DESTROYED[7][netDebug_NUM];

void netDebug_AddCreated(uint8_t owner, uint32_t id)
{
    if ( netDebug_CREATE_CNT >= netDebug_NUM )
        netDebug_CREATE_CNT = 0;

    netDebug_CREATED[owner][ netDebug_CREATE_CNT ] = id;
    netDebug_CREATE_CNT++;
}

void netDebug_addDestroyed(uint8_t owner, uint32_t id)
{
    if ( netDebug_DESTROY_CNT >= netDebug_NUM )
        netDebug_DESTROY_CNT = 0;

    netDebug_DESTROYED[ owner ][ netDebug_DESTROY_CNT ] = id;
    netDebug_DESTROY_CNT++;
}

void yw_netReportError(NC_STACK_ypabact *host, uint32_t id)
{
    NC_STACK_ypaworld *ywo = host->getBACT_pWorld();

    if ( ywo->_userRobo != host )
    {
        // COOP: once per id (the data of a unit I do not have comes ten times a second: hundreds of lines)
        static std::unordered_set<uint32_t> seen;
        if ( seen.size() > 4096 )
            seen.clear();
        if ( !seen.insert(id).second )
            return;

        bool created = false;
        for (int i = 0; i < netDebug_CREATE_CNT; i++)
        {
            if ( netDebug_CREATED[host->_owner][i] == id )
            {
                created = true;
                break;
            }
        }

        if ( created )
            log_netlog("\n--- shadow vehicle %d was created\n", id);
        else
            log_netlog("\n--- shadow vehicle %d was NOT created\n", id);

        bool destroyed = false;
        for (int i = 0; i < netDebug_DESTROY_CNT; i++)
        {
            if ( netDebug_DESTROYED[host->_owner][i] == id )
            {
                destroyed = true;
                break;
            }
        }

        if ( destroyed )
            log_netlog("\n--- shadow vehicle %d was just destroyed\n", id);
        else
            log_netlog("\n--- shadow vehicle %d was NOT destroyed\n", id);
    }
}


void NC_STACK_ypaworld::SendCRC(int lvlid)
{
    // COOP: each file's own CRC goes to the log too, to know which one differs (22-11: the copilot had
    // another total and nothing said which file)
    static const char *files[] = {"data:scripts/feinde.scr", "data:scripts/feinde.scr", "data:scripts/user.scr",
        "data:scripts/weap_f.scr", "data:scripts/weap_u.scr", "data:scripts/net_robo.scr", "data:scripts/net_bldg.scr",
        "data:scripts/flaks.scr", "data:scripts/net_ypa.scr", "data:scripts/inetrobo.scr"};
    uint32_t crc = 0;
    std::string each;
    for ( size_t i = 0; i < sizeof(files) / sizeof(files[0]); i++ )
    {
        crc = i ? fileCrc32(files[i], crc) : fileCrc32(files[i]);
        if ( i )
            each += fmt::sprintf(" %s=%08x", files[i] + 13, fileCrc32(files[i]));
    }

    // COOP: campaign levels live in levels:single
    const std::string &lvlDir = _globalMapRegions.MapRegions[lvlid].MapDirectory;
    const std::string lvlFile = !lvlDir.empty() ? lvlDir : fmt::sprintf("levels:multi/L%02d%02d.ldf", lvlid, lvlid);
    crc = fileCrc32( lvlFile, crc );
    log_netlog("CRC files:%s %s=%08x\n", each.c_str(), lvlFile.c_str(), fileCrc32(lvlFile));

    _GameShell->netCRC = crc;
    log_netlog("CRC: mine %08x (level %d, campaign '%s')\n", crc, lvlid, _campaignEnv.c_str());

    uamessage_crc crcmsg;
    crcmsg.msgID = UAMSG_CRC;
    crcmsg.owner = _GameShell->netPlayerOwner;
    crcmsg.checksum = crc;

    NetBroadcastMessage(&crcmsg, sizeof(crcmsg), true);
}

void yw_CheckCRCs(NC_STACK_ypaworld *yw)
{
    UserData *usr = yw->_GameShell;

    // COOP: the copilot is about to follow the host's campaign: different data until then
    if ( !yw->_campaignNext.empty() )
        return;

    std::string strs[4];

    if ( usr->takTime > 0 )
    {
        usr->takTime -= usr->DTime;
    }
    else
    {
        usr->takTime = 15000;

        int plCnt = yw->_netDriver->GetPlayerCount();

        bool err = false;
        int errmsg = 0;

        for (int i = 0; i < plCnt; i++)
        {
            UserData::TNetPlayerLobbyData &pl = yw->_GameShell->lobbyPlayers[i];
            // COOP4: a copilot only compares with the host (the first of the session, as the lobby rows). The others'
            // checksums may be of another level or campaign of their own (19-11: "COOPJOIN2 has game files
            // different" on the copilot; the level only starts with the host's data, which the host checks)
            if ( usr->netCoopMode == UserData::NETMODE_COOPCAMPAIGN && !usr->isHost && i != 0 )
                continue;
            if ( StriCmp(yw->_GameShell->netPlayerName, pl.Name) &&
                    usr->netCRC != pl.DataChecksum &&
                    pl.DataChecksum != 0 &&
                    usr->netCRC != 0 )
            {
                err = true;
                strs[errmsg] = fmt::sprintf("%s %s", pl.Name, Locale::Text::Advanced(Locale::ADV_HASHMISS) );
                log_netlog("CRC: warning, %s has %08x and I have %08x (level %d, campaign '%s')\n", pl.Name.c_str(), pl.DataChecksum, usr->netCRC, usr->netLevelID, yw->_campaignEnv.c_str());
                errmsg++;
            }
        }

        if ( err )
        {
            const std::string lngstr = Locale::Text::Advanced(Locale::ADV_COMPUTER);

            for (int i = 0; i < errmsg; i++)
            {
                sub_4D0C24(yw, lngstr, strs[i]);
            }
        }
    }
}


NC_STACK_ypabact * NC_STACK_ypaworld::yw_getHostByOwner(uint8_t owner)
{
    for( NC_STACK_ypabact* &bct : _unitsList )
    {
        if ( bct->_owner == owner && bct->_bact_type == BACT_TYPES_ROBO )
            return bct;
    }

    return NULL;
}

NC_STACK_ypabact * NC_STACK_ypaworld::NetFindHost(uint8_t owner, uint32_t gid)
{
    if ( gid )
    {
        for( NC_STACK_ypabact* &bct : _unitsList )
        {
            if ( bct->_gid == gid && bct->_owner == owner && bct->_bact_type == BACT_TYPES_ROBO )
                return bct;
        }
    }

    return yw_getHostByOwner(owner);
}

static NC_STACK_ypabact *yw_coopFindByID(NC_STACK_ypaworld *yw, uint32_t id);

static NC_STACK_ypabact * NetGetBactInTree(NC_STACK_ypabact *host, uint32_t id)
{
    if ( id == host->_gid )
        return host;

    for( NC_STACK_ypabact* &comm : host->_kidList )
    {
        if ( id == comm->_gid )
            return comm;

        for( NC_STACK_ypabact* &unit : comm->_kidList )
        {
            if ( unit->_gid == id)
                return unit;
        }
    }

    return NULL;
}

NC_STACK_ypabact * NetGetBactByID(NC_STACK_ypabact *host, uint32_t id)
{
    // COOP campaign: there may be several stations of the same owner
    NC_STACK_ypaworld *hw = host->getBACT_pWorld();
    if ( hw && hw->_coopCampaign )
    {
        NC_STACK_ypabact *fnd = NetGetBactInTree(host, id);
        if ( fnd )
            return fnd;

        for( NC_STACK_ypabact* &robo : hw->_unitsList )
        {
            if ( robo != host && robo->_owner == host->_owner && robo->_bact_type == BACT_TYPES_ROBO )
            {
                fnd = NetGetBactInTree(robo, id);
                if ( fnd )
                    return fnd;
            }
        }
    }

    if ( id == host->_gid )
        return host;

    for( NC_STACK_ypabact* &comm : host->_kidList )
    {
        if ( id == comm->_gid )
            return comm;

        for( NC_STACK_ypabact* &unit : comm->_kidList )
        {
            if ( unit->_gid == id)
                return unit;
        }
    }

    yw_netReportError(host, id);

    return NULL;
}

// COOP campaign: a unit is released here and its slaves live on in the station machine: they
// go to its master. A station has no master, and the first station of an owner is what the
// messages call host_node: giving them to it would be giving them to itself, for ever.
// They go to another station of the owner, or they are released if there is none.
static void CoopHandUpSlaves(NC_STACK_ypaworld *yw, NC_STACK_ypabact *bact, NC_STACK_ypabact *host_node)
{
    if ( bact->_kidList.empty() )
        return;

    NC_STACK_ypabact *up = bact->_parent ? bact->_parent : host_node;

    if ( up == bact )
    {
        up = NULL;
        for ( NC_STACK_ypabact* &robo : yw->_unitsList )
        {
            if ( robo != bact && robo->_owner == bact->_owner && robo->_bact_type == BACT_TYPES_ROBO && robo->_status != BACT_STATUS_DEAD )
            {
                up = robo;
                break;
            }
        }
    }

    log_netlog("COOP: released %x of owner %d had %d slaves, %s %x (%ds)\n", bact->_gid, bact->_owner, (int)bact->_kidList.size(),
               up ? "handed up to" : "released, no station left, was", up ? up->_gid : bact->_gid, yw->_timeStamp / 1000);

    while ( !bact->_kidList.empty() )
    {
        if ( up )
            up->AddSubject(bact->_kidList.front());
        else
            yw->ypaworld_func144(bact->_kidList.front());
    }
}

void yw_netBakeVhcl(NC_STACK_ypabact *bact, uamessage_vhclData *dat, int id, int interpolate)
{
    vhcldata *common = NULL;
    vhcldataE *extended = NULL;

    if ( id >= 1024 )
    {
        log_netlog("Vehicle Buffer overflow!!! more than 500 vehicles\n");
        return;
    }

    if ( interpolate )
    {
        uamessage_vhclDataI *datI = static_cast<uamessage_vhclDataI *>(dat);
        if (datI)
        {
            common = &datI->data[id];
        }
    }
    else
    {
        uamessage_vhclDataE *datE = static_cast<uamessage_vhclDataE *>(dat);
        if (datE)
        {
            common = &datE->data[id];
            extended = &datE->data[id];
        }
    }

    if (!common)
    {
        log_netlog("yw_netBakeVhcl ERROR #1\n");
        return;
    }

    common->pos_x = (int32_t)bact->_position.x / 2;
    common->pos_y = (int32_t)bact->_position.y / 2;
    common->pos_z = (int32_t)bact->_position.z / 2;

    if ( !interpolate && extended)
    {
        extended->speed = bact->_fly_dir * bact->_fly_dir_length;
    }

    if ( bact->getBACT_viewer() && (bact->_status_flg & BACT_STFLAG_LAND) )
    {
        float len = bact->_viewer_overeof - bact->_overeof;
        common->pos_y += (int32_t)len / 2;
    }

    if ( bact->_bact_type == BACT_TYPES_GUN )
    {
        common->pos_x = (int32_t)bact->_old_pos.x / 2;
        common->pos_y = (int32_t)bact->_old_pos.y / 2;
        common->pos_z = (int32_t)bact->_old_pos.z / 2;

        common->specialinfo |= vhcldata::SI_YPAGUN;
    }
    else
    {
        common->specialinfo &= ~vhcldata::SI_YPAGUN;
    }

    vec3d out = bact->_rotation.GetEuler();

    common->roll = out.x * C_127_2PI;
    common->pitch = out.y * C_127_2PI;
    common->yaw = out.z * C_127_2PI;

    common->specialinfo &= ~vhcldata::SI_UNK;
    common->ident = bact->_gid;

    if ( bact->_status_flg & BACT_STFLAG_NORENDER )
        common->specialinfo |= vhcldata::SI_NORENDER;
    else
        common->specialinfo &= ~vhcldata::SI_NORENDER;

    if ( bact->_status_flg & BACT_STFLAG_LAND )
        common->specialinfo |= vhcldata::SI_LAND;
    else
        common->specialinfo &= ~vhcldata::SI_LAND;

    if ( bact->_bact_type == BACT_TYPES_ROBO )
        common->specialinfo |= vhcldata::SI_ROBO;
    else
        common->specialinfo &= ~vhcldata::SI_ROBO;

    if ( bact->_status_flg & BACT_STFLAG_DSETTED )
        common->specialinfo |= vhcldata::SI_DSETTED;
    else
        common->specialinfo &= ~vhcldata::SI_DSETTED;

    bact->_status_flg &= ~BACT_STFLAG_DSETTED;

    common->energy = bact->_energy;
    common->vp = 0;
}

bool yw_prepareVHCLData(NC_STACK_ypaworld *yw, uamessage_vhclData *dat, NC_STACK_ypabact *fndRobo)
{
    if ( yw->_coopCopilot ) // copilot simulates nothing
        return false;

    if ( !fndRobo )
    {
        log_netlog("CollectVehicleData: My Robo doesn't exist!\n");
        return false;
    }

    yw_netBakeVhcl(fndRobo, dat, 0, yw->_netInterpolate);
    dat->owner = fndRobo->_owner;

    int num = 1;

    for( NC_STACK_ypabact* &comm : fndRobo->_kidList )
    {
        if (num >= 1023)
            break;

        yw_netBakeVhcl(comm, dat, num, yw->_netInterpolate);
        num++;

        for( NC_STACK_ypabact* &unit : comm->_kidList )
        {
            if ( num >= 1023 )
                break;
            yw_netBakeVhcl(unit, dat, num, yw->_netInterpolate);

            num++;
        }
    }

    dat->hdr.number = num;

    if (yw->_netInterpolate )
    {
        uamessage_vhclDataI *datI = static_cast<uamessage_vhclDataI *>(dat);
        for(int i = 0; i < datI->hdr.number; i++)
        {
            if ( datI->data[i].ident < 0xFFFF )
                log_netlog("\n+++ CVD: i send nonsens! (ident %d)\n", datI->data[i].ident);
        }
    }
    else
        log_netlog("\n+++ CVD: Extrapolating ????\n");

    return true;
}

void yw_cleanPlayer(NC_STACK_ypaworld *yw, const std::string &name, uint8_t owner, uint8_t mode)
{
    uint8_t own;
    if ( mode )
    {
        own = owner;
    }
    else
    {
        own = 0;

        while (true)
        {
            if (own >= 8)
            {
                log_netlog("destroy player: robo of player %s not found!\n", name.c_str());
                log_netlog("In cases of trouble with other players this is no problem\n");
                return;
            }

            if ( !StriCmp(yw->_GameShell->netPlayers[own].Name, name) && yw->_GameShell->netPlayers[own].DestroyFlags == 0 )
                break;

            own++;
        }
    }

    NC_STACK_ypabact *bhost = yw->yw_getHostByOwner(own);
    if ( bhost )
    {
        yw->NetRemove(bhost);
        yw->_GameShell->netPlayers[own].DestroyFlags = 3;
    }
}

void NC_STACK_ypaworld::yw_netApplyVhclDataI(NC_STACK_ypabact *bact, uamessage_vhclDataI *dat, int id, uint32_t timestamp)
{
    if ( id < dat->hdr.number )
    {
        vec3d v49;
        v49.x = 2 * dat->data[id].pos_x;
        v49.y = 2 * dat->data[id].pos_y;
        v49.z = 2 * dat->data[id].pos_z;

        if ( v49.x < 0.0 || v49.x > bact->_wrldSize.x || v49.z > 0.0 || v49.z < bact->_wrldSize.y )
            log_netlog(
                "\n+++ EVD: impossible position x %7.2f(%d) z %7.2f(%d) of object %d\n",
                v49.x,
                dat->data[id].pos_x,
                v49.z,
                dat->data[id].pos_z,
                bact->_gid);

        float dtime = dat->hdr.diffTime * 0.001;

        if ( dtime < 0.02 )
            dtime = 0.02;

        // COOP: the original put the unit back on the previous packet's position and
        // moved it towards the new one; over the internet the packets do not arrive
        // every 100 ms exactly, so units jumped back and forth 10 times a second.
        // Here the unit goes on from where it is and only its speed is corrected,
        // unless it is far away (teleport, beam, first packet).
        // The speed is the real one between the last two packets; the error between
        // where the unit is drawn and where it should be (the previous packet, as in
        // the original) is taken off bit by bit (COOP_NET_CORRECT seconds), so a late
        // or early packet does not change the speed in one go.
        const float COOP_NET_CORRECT = 0.3;
        const float netErr = (bact->_old_pos - bact->_position).length();
        bool smooth = _isCoop && netErr < 600.0;
        if ( _isCoop && bact->_lastFrmStamp ) // (not the first data of the unit)
        {
            NetDiag::Correction(netErr, bact->_gid);
            // COOP (09-11): units of ours jumped 3000-13000 on the copilot, once each, with no other trace: what they are
            static int jumpLogs = 0;
            if ( netErr > 2000.0 && jumpLogs < 40 )
            {
                jumpLogs++;
                log_netlog("COOP JUMP: unit %x owner %d vhcl %d type %d status %d flg %x err %.0f drawn %.0f,%.0f,%.0f last %.0f,%.0f,%.0f new %.0f,%.0f,%.0f gap %d ms at %ds\n",
                           bact->_gid, bact->_owner, bact->_vehicleID, bact->_bact_type, bact->_status, bact->_status_flg, netErr,
                           bact->_position.x, bact->_position.y, bact->_position.z, bact->_old_pos.x, bact->_old_pos.y, bact->_old_pos.z,
                           v49.x, v49.y, v49.z, (int)(timestamp - bact->_lastFrmStamp), _timeStamp / 1000);
            }
        }

        vec3d tmp;
        if ( smooth )
            tmp = ((v49 - bact->_old_pos) / dtime + (bact->_old_pos - bact->_position) / COOP_NET_CORRECT) / 6.0;
        else
            tmp = (v49 - bact->_old_pos) / (dtime * 6.0);

        bact->_fly_dir_length = tmp.normalise();

        if ( bact->_fly_dir_length > 0.0001 )
            bact->_fly_dir = tmp;

        if ( !smooth )
            bact->_position = bact->_old_pos;
        bact->_old_pos = v49;

        if ( dat->data[id].specialinfo & vhcldata::SI_DSETTED )
        {
            bact->_position = bact->_old_pos;
            bact->_fly_dir_length = 0;
        }

        vec3d v47 = vec3d(dat->data[id].roll, dat->data[id].pitch, dat->data[id].yaw)  *  C_2PI_127;

        mat3x3 out = mat3x3::Euler(v47);

        if ( smooth ) // same for the turn
        {
            bact->_netDRot = (out - bact->_netRotation) / dtime + (bact->_netRotation - bact->_rotation) / COOP_NET_CORRECT;
        }
        else
        {
            bact->_netDRot = (out - bact->_netRotation) / dtime;
            bact->_rotation = bact->_netRotation;
        }
        bact->_netRotation = out;

        if ( dat->data[id].specialinfo & vhcldata::SI_NORENDER )
            bact->_status_flg |= BACT_STFLAG_NORENDER;

        if ( dat->data[id].specialinfo & vhcldata::SI_LAND )
            bact->_status_flg |= BACT_STFLAG_LAND;
        else
            bact->_status_flg &= ~BACT_STFLAG_LAND;

        bact->_lastFrmStamp = timestamp;
        bact->_energy = dat->data[id].energy;
    }
}

void NC_STACK_ypaworld::yw_netApplyVhclDataE(NC_STACK_ypabact *bact, uamessage_vhclDataE *dat, int id, uint32_t timestamp)
{
    if ( dat->hdr.number > id )
    {
        int32_t tmstmp = timestamp - bact->_lastFrmStamp;
        if ( tmstmp > 2 )
        {
            bact->_old_pos = bact->_position;

            bact->_position.x = 2 * dat->data[id].pos_x;
            bact->_position.y = 2 * dat->data[id].pos_y;
            bact->_position.z = 2 * dat->data[id].pos_z;

            vec3d v73 = dat->data[id].speed;

            float dtime = tmstmp * 0.001;

            bact->_netDSpeed = (v73 - bact->_fly_dir * bact->_fly_dir_length) / dtime;

            float spd = bact->_netDSpeed.length();

            if ( spd > maxSpeed )
            {
                if ( bact->_bact_type != BACT_TYPES_MISSLE )
                {
                    log_netlog("d_speed max: %10.5f / class %d dof.v old %10.5f with net_time %4.3f\n", spd, bact->_bact_type, bact->_fly_dir_length, dtime);
                    maxSpeed = spd;
                }
            }

            if ( spd > 400.0 )
            {
                bact->_netDSpeed *= 4.0 / spd;
            }

            if ( bact->_bact_type != BACT_TYPES_GUN && bact->_bact_type != BACT_TYPES_ROBO )
            {
                bact->_fly_dir_length = v73.length();

                if ( bact->_fly_dir_length > 0.001 )
                {
                    bact->_fly_dir = v73 / bact->_fly_dir_length;
                }
            }
            else
            {
                bact->_fly_dir = (bact->_position - bact->_old_pos) / (dtime * 6.0);

                bact->_fly_dir_length = bact->_fly_dir.length();
                if ( bact->_fly_dir_length > 0.001 )
                {
                    bact->_fly_dir = bact->_fly_dir / bact->_fly_dir_length;
                }

                if ( bact->_bact_type == BACT_TYPES_ROBO )
                {
                    bact->_fly_dir.z = 0;
                    bact->_fly_dir.x = 0;
                }

                bact->_netDSpeed = vec3d(0.0, 0.0, 0.0);
            }

            if ( dat->data[id].specialinfo & vhcldata::SI_DSETTED )
            {
                bact->_old_pos = bact->_position;
                bact->_fly_dir_length = 0;
            }

            vec3d rot;
            rot.x = dat->data[id].roll * C_2PI_127;
            rot.y = dat->data[id].pitch * C_2PI_127;
            rot.z = dat->data[id].yaw * C_2PI_127;

            mat3x3 out = mat3x3::Euler(rot);

            bact->_netDRot = (out - bact->_netRotation) / dtime;

            bact->_rotation = out;
            bact->_netRotation = out;

            if ( dat->data[id].specialinfo & vhcldata::SI_NORENDER )
                bact->_status_flg |= BACT_STFLAG_NORENDER;

            if ( dat->data[id].specialinfo & vhcldata::SI_LAND )
                bact->_status_flg |= BACT_STFLAG_LAND;
            else
                bact->_status_flg &= ~BACT_STFLAG_LAND;

            bact->_lastFrmStamp = timestamp;

            if ( bact->_status_flg & BACT_STFLAG_LAND )
            {
                ypaworld_arg136 v69;
                v69.stPos = bact->_position;
                v69.vect = bact->_rotation.AxisY() * 200.0;
                v69.flags = 0;

                ypaworld_func136(&v69);

                if ( v69.isect )
                    bact->_position = v69.isectPos - bact->_rotation.AxisY() * bact->_overeof;
            }

            bact->_energy = dat->data[id].energy;
        }
    }
}

void NC_STACK_ypaworld::yw_processVhclDataMsgs(uamessage_vhclData *msg, NC_STACK_ypabact *host_node)
{
    uamessage_vhclDataI *datI = NULL;
    uamessage_vhclDataE *datE = NULL;

    if (_netInterpolate)
        datI = static_cast<uamessage_vhclDataI *>(msg);
    else
        datE = static_cast<uamessage_vhclDataE *>(msg);

    if (!datI && !datE)
    {
        log_netlog("yw_processVhclDataMsgs ERROR #1\n");
        return;
    }


    for(int i = msg->hdr.number - 1; i >= 0; i--)
    {
        NC_STACK_ypabact *bact = NULL;

        uint32_t ident = 0;

        if (datI)
            ident = datI->data[i].ident;
        else
            ident = datE->data[i].ident;

        bact = NetGetBactByID(host_node, ident);

        // COOP 08-11: harmless (data of a unit already dead here, or ahead of its NEWVHCL, which is resent):
        // once per unit, it filled the log with hundreds of lines
        static std::unordered_set<uint32_t> evdSeen;
        if ( !bact && evdSeen.size() > 4096 )
            evdSeen.clear();
        if ( !bact )
        {
            if ( evdSeen.insert(ident).second )
                log_netlog("+++ EVD: Haven't found vehicle ident %d  from owner %d (%dsec)\n", ident, host_node->_owner, _timeStamp / 1000);
        }
        else if ( CoopIsLocalSim(bact) )
        {
            // COOP: the copilot moves the unit it drives; only the energy comes from the owner
            // (from its ACT_ECHO while they come: this one does not count what is still on the way)
            if ( !_coopDriveEchoStamp || _timeStamp - _coopDriveEchoStamp > 3000 )
                bact->_energy = datI ? datI->data[i].energy : datE->data[i].energy;
            // still heard of: without this, after 180 s in the same unit yw_corruptionCheck
            // took it for lost -> Request Update -> the copilot was thrown back to the station
            bact->_lastFrmStamp = _timeStamp;
        }
        else
        {
            if ( _netInterpolate )
                yw_netApplyVhclDataI(bact, datI, i, _timeStamp);
            else
                yw_netApplyVhclDataE(bact, datE, i, _timeStamp);
        }
    }
}

int yw_netGetUnitsCount(NC_STACK_ypabact *host)
{
    int count = 1 + host->_kidList.size();
    
    for ( NC_STACK_ypabact* &comm : host->_kidList )
        count += comm->_kidList.size();
    
    return count;
}



NC_STACK_ypabact * yw_netGetMissileByID(NC_STACK_ypabact *host, uint32_t id)
{
    for (NC_STACK_ypamissile* &miss : host->_missiles_list)
    {
        if ( miss->_gid == id )
            return miss;
    }

    for ( NC_STACK_ypabact* &comm : host->_kidList )
    {
        for (NC_STACK_ypamissile* &miss : comm->_missiles_list)
        {
            if ( miss->_gid == id )
                return miss;
        }

        for ( NC_STACK_ypabact* &unit : comm->_kidList )
        {
            for (NC_STACK_ypamissile* &miss : unit->_missiles_list)
            {
                if ( miss->_gid == id )
                    return miss;
            }
        }
    }

    yw_netReportError(host, id);

    return NULL;
}

NC_STACK_ypabact * yw_netGetMissileOfBact(NC_STACK_ypabact *host, uint32_t mslId, uint32_t bactId)
{
    if ( bactId == host->_gid )
    {
        for (NC_STACK_ypamissile* &miss : host->_missiles_list)
        {
            if ( mslId == miss->_gid )
                return miss;
        }
    }
    else
    {
        for (NC_STACK_ypabact* &comm : host->_kidList)
        {
            if ( bactId == comm->_gid )
            {
                for (NC_STACK_ypamissile* &miss : comm->_missiles_list)
                {
                    if ( mslId == miss->_gid )
                        return miss;
                }

                goto yw_netGetMissileOfBact_NOTFOUND;
            }

            for (NC_STACK_ypabact* &unit : comm->_kidList )
            {
                if ( unit->_gid == bactId)
                {
                    for (NC_STACK_ypamissile* &miss : unit->_missiles_list)
                    {
                        if ( mslId == miss->_gid )
                            return miss;
                    }

                    goto yw_netGetMissileOfBact_NOTFOUND;
                }
            }
        }
    }

yw_netGetMissileOfBact_NOTFOUND:

    yw_netReportError(host, mslId);

    return NULL;
}

void yw_netAddVhclUpdData(vhclUpdData *dat, uint8_t type, NC_STACK_ypabact *bact)
{
    dat->type = type;
    dat->pos = bact->_position;
    dat->status = bact->_status;
    dat->status_flg = bact->_status_flg;
    dat->gid = bact->_gid;
    dat->vhclID = bact->_vehicleID;
    dat->engy = bact->_energy;

    vec3d out = bact->_rotation.GetEuler();

    dat->rot_x = out.x * C_127_2PI;
    dat->rot_y = out.y * C_127_2PI;
    dat->rot_z = out.z * C_127_2PI;
}

void yw_netUpdDataVhcl(vhclUpdData *dat, NC_STACK_ypabact *bact, char owner, NC_STACK_yparobo *host_station)
{
    bact->_owner = owner;

    bact->_rotation = mat3x3::Euler( vec3d(dat->rot_x, dat->rot_y, dat->rot_z) * C_2PI_127 );

    bact->_host_station = host_station;
    bact->_gid = dat->gid;
    bact->_energy = dat->engy;
    bact->_status_flg = dat->status_flg;
    bact->_status = dat->status;

    setState_msg sstt;

    if ( bact->_status_flg & BACT_STFLAG_DEATH2 )
    {
        sstt.newStatus = BACT_STATUS_NOPE;
        sstt.unsetFlags = 0;
        sstt.setFlags = BACT_STFLAG_DEATH2;
    }
    else if ( bact->_status_flg & BACT_STFLAG_FIRE )
    {
        sstt.newStatus = BACT_STATUS_NOPE;
        sstt.unsetFlags = 0;
        sstt.setFlags = BACT_STFLAG_FIRE;
    }
    else
    {
        sstt.unsetFlags = 0;
        sstt.setFlags = 0;
        sstt.newStatus = dat->status;
    }

    bact->SetStateInternal(&sstt);
}


void yw_netSendUpdate(NC_STACK_ypaworld *yw, uint8_t owner, const char *recvID)
{
    if ( !owner )
    {
        log_netlog("\n+++ UPD: Owner 0 requested update???\n");
        return;
    }

    if ( !recvID )
    {
        log_netlog("\n+++ UPD: No receiver given for Update\n");
        return;
    }

    NC_STACK_ypabact *bhost = yw->yw_getHostByOwner(owner);

    if ( !bhost )
    {
        log_netlog("\n+++ UPD:No Robo found for owner %d/receiver %s\n", owner, recvID);
        return;
    }

    // COOP (18-11): the list was a fixed array of 1024 and, when full, only the inner loop stopped: the outer
    // one went on writing past its end (a long game at 4 with ~1300 units: copilots without 300 units and then
    // a crash). Now as long as it needs
    std::vector<vhclUpdData> v;
    v.reserve(256);
    auto add = [&](uint8_t type, NC_STACK_ypabact *b) { vhclUpdData d; yw_netAddVhclUpdData(&d, type, b); v.push_back(d); };

    add(1, bhost);

    for(NC_STACK_ypamissile* &miss : bhost->_missiles_list )
        add(4, miss);

    for(NC_STACK_ypabact* &comnd : bhost->_kidList)
    {
        bool isrobogun = false;

        if ( comnd->_bact_type == BACT_TYPES_GUN )
        {
            NC_STACK_ypagun *gn = dynamic_cast<NC_STACK_ypagun *>(comnd);
            if ( gn )
                isrobogun = gn->IsRoboGun();
        }

        add(isrobogun ? 5 : 2, comnd);

        for(NC_STACK_ypamissile* &miss : comnd->_missiles_list)
            add(4, miss);

        for(NC_STACK_ypabact* &slv : comnd->_kidList)
        {
            add(3, slv);

            for(NC_STACK_ypamissile* &miss : slv->_missiles_list)
                add(4, miss);
        }
    }

    v.push_back(vhclUpdData()); // type 0: the end

    static uamessage_update head; // only its header goes out
    const size_t hdr = offsetof(uamessage_update, data);
    head.owner = owner;
    head.msgID = UAMSG_UPDATE;
    head.num = v.size();
    head.sz = hdr + v.size() * sizeof(vhclUpdData);

    std::vector<uint8_t> buf(head.sz);
    memcpy(buf.data(), &head, hdr);
    memcpy(buf.data() + hdr, v.data(), v.size() * sizeof(vhclUpdData));

    if ( yw->NetSendMessage((uamessage_base *)buf.data(), buf.size(), recvID, true) )
        log_netlog("\n+++ UPD: Ok, sent Update from owner %d to reciever %s (%d objects, %d bytes)\n", owner, recvID, (int)v.size() - 1, (int)buf.size());
    else
        log_netlog("\n+++ UPD: Send-Error. Hmmmm...\n");
}

// COOP: next host station gun from 'it' (included)
static World::RefBactList::iterator yw_netNextRoboGun(World::RefBactList *lst, World::RefBactList::iterator it)
{
    for (; it != lst->end(); it++)
    {
        NC_STACK_ypabact *bct = *it;
        if ( bct->_bact_type == BACT_TYPES_GUN )
        {
            NC_STACK_ypagun *gn = dynamic_cast<NC_STACK_ypagun *>(bct);

            if (gn && gn->IsRoboGun())
                break;
        }
    }
    return it;
}

bool yw_netRecvUpdate(NC_STACK_ypaworld *yw, uamessage_update *msg, int owner)
{
    NC_STACK_ypabact *bhost = yw->yw_getHostByOwner(owner);

    if ( bhost )
    {
        // COOP: the Update packet does not carry the max energy nor the reload; func146 would set the
        // prototype's (e.g. 5,000,000) instead of the level's (Energy/4) and life would show 0.
        int oldEnergyMax = bhost->_energy_max;
        int oldReloadConst = bhost->_reload_const;
        bool wasCoopShared = yw->_coopCopilot && bhost == yw->_userRobo;

        // COOP: all the objects are made anew, also the unit the copilot drives
        uint32_t drivenID = 0;
        if ( wasCoopShared && yw->_coopDriveID )
        {
            NC_STACK_ypabact *driven = yw->CoopFindUnit(yw->_coopDriveID);
            if ( driven && driven->_coopDrive == NC_STACK_ypabact::COOPDRIVE_LOCAL )
                drivenID = yw->_coopDriveID;
        }

        yw->NetRemove(bhost);

        int id = 0;

        NC_STACK_yparobo *currHost = NULL;
        NC_STACK_ypabact *currComm = NULL;
        World::RefBactList *hostList = NULL;
        World::RefBactList::iterator hostLstIt;
        NC_STACK_ypabact *lastBct = NULL;

        while ( id < (int)msg->num && msg->data[id].type != 0 ) // (num: since 18-11 the list has no fixed size)
        {
            ypaworld_arg146 newVhcl;
            ypaworld_arg146 newMiss;

            vhclUpdData *dat = &msg->data[id];

            switch ( dat->type )
            {
            case 1:
            {
                newVhcl.pos = dat->pos;
                newVhcl.vehicle_id = dat->vhclID;

                NC_STACK_ypabact *tmp = yw->ypaworld_func146(&newVhcl);

                currHost = dynamic_cast<NC_STACK_yparobo *>(tmp);

                if ( !currHost )
                {
                    log_netlog("RESTORE: Unable to create robo\n");
                    return false;
                }

                lastBct = currHost;

                hostList = &currHost->_kidList;

                // COOP: go to the first gun of the host station
                hostLstIt = yw_netNextRoboGun(hostList, hostList->begin());

                if ( hostLstIt == hostList->end() )
                    hostList = NULL;

                yw_netUpdDataVhcl(dat, currHost, owner, NULL);

                currHost->_energy_max = oldEnergyMax;
                currHost->_reload_const = oldReloadConst;
                currHost->setBACT_bactCollisions(1);

                yw->ypaworld_func134(currHost);
            }
            break;

            case 5:
            {
                if ( !hostList || hostLstIt == hostList->end())
                    break;

                yw_netUpdDataVhcl(dat, *hostLstIt, owner, currHost);

                // COOP: go to the NEXT gun. The original started looking at the current one, which is already a
                // gun, so it never moved on: the data of all the guns landed on the first one and the others
                // were left with unknown gids (no position: "only one turret" and EVD Haven't found).
                hostLstIt = yw_netNextRoboGun(hostList, std::next(hostLstIt));

                if ( hostLstIt == hostList->end() )
                    hostList = NULL;
            }
            break;

            case 2:
            {
                newVhcl.pos = dat->pos;
                newVhcl.vehicle_id = dat->vhclID;
                currComm = yw->ypaworld_func146(&newVhcl);

                if ( !currComm )
                {
                    log_netlog("RESTORE: Unable to create cmdr\n");
                    return false;
                }

                lastBct = currComm;

                yw_netUpdDataVhcl(dat, currComm, owner, currHost);
                if ( yw->_isCoop ) // COOP: collisions (and plasma) as the station's own units
                    currComm->setBACT_bactCollisions( currHost->getBACT_bactCollisions() );

                currHost->AddSubject(currComm);
            }
            break;

            case 3:
            {
                newVhcl.pos = dat->pos;
                newVhcl.vehicle_id = dat->vhclID;

                NC_STACK_ypabact *tmp = yw->ypaworld_func146(&newVhcl);
                if ( !tmp )
                {
                    log_netlog("RESTORE: Unable to create slave\n");
                    return false;
                }

                lastBct = tmp;

                yw_netUpdDataVhcl(dat, tmp, owner, currHost);
                if ( yw->_isCoop )
                    tmp->setBACT_bactCollisions( currHost->getBACT_bactCollisions() );

                currComm->AddSubject(tmp);
            }
            break;

            case 4:
            {
                newMiss.pos = dat->pos;
                newMiss.vehicle_id = dat->vhclID;
                NC_STACK_ypamissile *tmp = yw->ypaworld_func147(&newMiss);

                if ( !tmp )
                {
                    log_netlog("RESTORE: Unable to create weapon\n");
                    return false;
                }

                yw_netUpdDataVhcl(dat, tmp, owner, currHost);

                tmp->_kidRef.Detach();
                tmp->_parent = NULL;

                lastBct->_missiles_list.push_back(tmp);

                tmp->SetLauncherBact(lastBct);
            }
            break;

            default:
                break;
            }

            id++;
        }

        // COOP (18-11): the new station comes with its guns of always (func146); every type 5 of the host takes one.
        // The ones the host did not send were dead there: here they stayed alive, with local ids and owner 0
        // (DESYNC "extra :0:9" and a Drastic every 100 s once the station had lost its guns, long game at 4)
        if ( hostList && currHost )
        {
            std::vector<NC_STACK_ypabact *> left;
            for ( World::RefBactList::iterator it = hostLstIt; it != hostList->end(); it = yw_netNextRoboGun(hostList, std::next(it)) )
                left.push_back(*it);
            for ( NC_STACK_ypabact *g : left )
            {
                for ( World::TRoboGun &rg : currHost->GetGuns() )
                    if ( rg.gun_obj == g )
                        rg.gun_obj = NULL;
                g->_status = BACT_STATUS_DEAD;
                g->_status_flg |= BACT_STFLAG_DEATH1 | BACT_STFLAG_NOMSG;
                yw->ypaworld_func144(g);
            }
            if ( !left.empty() )
                log_netlog("COOP: Update without %d guns of the station (dead at the host), removed here\n", (int)left.size());
        }

        // COOP: the copilot commands this station; point the UI and camera to the new object
        if ( wasCoopShared && currHost )
        {
            NC_STACK_ypabact *driven = drivenID ? yw->CoopFindUnit(drivenID) : NULL;
            if ( driven && driven->CoopAlive() && driven->_status != BACT_STATUS_DEAD )
            {
                driven->_coopDrive = NC_STACK_ypabact::COOPDRIVE_LOCAL;
                driven->setBACT_viewer(true);
                driven->setBACT_inputting(true);
                log_netlog("COOP: shared station restored after Update, still in unit %x\n", drivenID);
            }
            else
            {
                currHost->setBACT_viewer(true);
                currHost->setBACT_inputting(true);
                log_netlog("COOP: shared station restored after Update\n");
            }
        }
    }
    return true;
}

NC_STACK_ypabact * yw_netFindReorderUnit(NC_STACK_ypabact *bact_host, uint32_t ID)
{
    if ( ID == bact_host->_gid )
        return bact_host;

    for ( NC_STACK_ypabact* &comm : bact_host->_kidList )
    {
        if ( ID == comm->_gid )
            return comm;

        for ( NC_STACK_ypabact* &unit : comm->_kidList )
        {
            if ( ID == unit->_gid )
                return unit;

            for ( NC_STACK_ypabact* &uniunit : unit->_kidList )
            {
                if ( ID == uniunit->_gid )
                    return uniunit;
            }
        }
    }

    yw_netReportError(bact_host, ID);
    return NULL;
}

// COOP: size of a VHCLDATA message inside the block received
// COOP: unit data of a station this machine does not have. Normal for a copilot that came in while that
// station was blowing up (the host keeps sending its data the 25 s the wreck lasts): one line per owner
// every 30 s instead of one per packet.
static void NetVdNoRoboLog(NC_STACK_ypaworld *yw, int owner)
{
    static uint32_t last[8] = {0};
    static int skipped[8] = {0};
    uint32_t now = SDL_GetTicks() | 1;
    if ( last[owner & 7] && now - last[owner & 7] < 30000 )
    {
        skipped[owner & 7]++;
        return;
    }
    log_netlog("\n+++ VD: Havent found robo with owner %d (%ds), %d more since the last line\n", owner, yw->_timeStamp / 1000, skipped[owner & 7]);
    last[owner & 7] = now;
    skipped[owner & 7] = 0;
}

static size_t yw_netVhclDataSize(uamessage_vhclData *vdMsg, windp_recvMsg *msg)
{
    size_t left = msg->_data.size() - ((char *)vdMsg - (char *)msg->_data.data());
    size_t sz = vdMsg->hdr.size;
    if ( sz < sizeof(uamessage_vhclData) || sz > left )
    {
        log_netlog("VHCLDATA with an odd size %d (%d left)\n", (int)sz, (int)left);
        return left;
    }
    return sz;
}

// COOP campaign: the first record of a VHCLDATA is the station itself
static uint32_t yw_netVhclDataFirstID(NC_STACK_ypaworld *yw, uamessage_vhclData *vdMsg)
{
    if ( vdMsg->hdr.number <= 0 )
        return 0;

    if ( yw->_netInterpolate )
        return static_cast<uamessage_vhclDataI *>(vdMsg)->data[0].ident;

    return static_cast<uamessage_vhclDataE *>(vdMsg)->data[0].ident;
}

void yw_coopExecOrder(NC_STACK_ypaworld *yw, uamessage_coopOrder *coMsg, const std::string &sender);
void yw_coopRecvTargets(NC_STACK_ypaworld *yw, uamessage_coopTargets *msg);
static bool yw_netIsLevelMsg(uint32_t msgID);

// A piece of a byte stream, in whatever order they come: the network delivers each message when it is
// complete, so one that was lost and sent again comes after later ones. True when the stream is complete.
static bool yw_coopPiece(std::vector<uint8_t> &buf, NC_STACK_ypaworld::TCoopPieces &got, const uamessage_coopHistory *m)
{
    if ( m->total == 0 || m->len > sizeof(m->data) || m->offset > m->total || m->len > m->total - m->offset )
    {
        log_netlog("COOP: bad piece (%d+%d of %d)\n", (int)m->offset, (int)m->len, (int)m->total);
        return false;
    }

    if ( buf.size() != m->total || got.bytes >= buf.size() ) // a new stream
    {
        buf.assign(m->total, 0);
        got.got.clear();
        got.bytes = 0;
    }

    if ( !got.got.emplace(m->offset, m->len).second )
        return false;

    memcpy(buf.data() + m->offset, m->data, m->len);
    got.bytes += m->len;
    return got.bytes >= buf.size();
}

// UAMSG_LOAD: start the level (join in progress: with the host's state, if it came)
static void yw_coopStartLoad(NC_STACK_ypaworld *yw, int level)
{
    yw->_GameShell->coopMapLeft = false; // playing again: after the level, to the map with the host

    if ( !yw->_GameShell->isHost && yw->_coopJipLevel && level == yw->_coopJipLevel )
    {
        yw->_coopJipUse = true;

        // after the level, back to the shared campaign map with the host
        if ( yw->_coopJipHostMap && !yw->_GameShell->coopMap )
        {
            yw->_GameShell->coopMap = true;
            yw->_GameShell->coopMapHost = false;
        }
        log_netlog("COOP JIP: LOAD of level %d, joining it in progress\n", level);
    }

    yw->_netDriver->HoldGameMessages(true);
    yw->_GameShell->envAction.action = EnvAction::ACTION_NETPLAY;
    yw->_GameShell->envAction.params[0] = level;
    yw->_GameShell->envAction.params[1] = level;
    yw->_GameShell->netLevelID = level; // the level really played (the log said the placeholder one)
    if ( !yw->_GameShell->isHost )
        yw->SendCRC(level); // the host compares with this one (it computes its own in sub_46DC1C)

    yw->_isNetGame = true;
    yw->_GameShell->yw_NetPrintStartInfo();
}

// Copilot: UAMSG_LOAD overtook something it needs (see yw_coopPiece)
static bool yw_coopLoadMustWait(NC_STACK_ypaworld *yw, int level)
{
    if ( yw->_GameShell->isHost )
        return false;

    if ( yw->_coopJipReqSent && !yw->_coopJipLevel && level == yw->_coopJipExpect )
        return true;

    return yw->_coopSettingsGot.bytes > 0 && yw->_coopSettingsGot.bytes < yw->_coopSettingsIn.size();
}

static void yw_coopLoadIfReady(NC_STACK_ypaworld *yw)
{
    if ( !yw->_coopJipLoadWait || yw_coopLoadMustWait(yw, yw->_coopJipLoadWait) )
        return;

    int level = yw->_coopJipLoadWait;
    yw->_coopJipLoadWait = 0;
    yw_coopStartLoad(yw, level);
}

size_t yw_handleNormMsg(NC_STACK_ypaworld *yw, windp_recvMsg *msg, std::string *err)
{
    uamessage_base *bMsg = (uamessage_base *)msg->data;
    uint32_t msgID = bMsg->msgID;
    uint8_t owner = bMsg->owner;
    uint32_t tstamp = bMsg->tstamp;
    uint32_t msgcnt = bMsg->msgCnt;

    int tv481 = 0;

    if (owner > 0 && owner < 8)
    {
        UserData::TNetPlayerData &pl = yw->_GameShell->netPlayers[owner];
        pl.LastMessageTime = yw->_updateMessage.gTime;

        if ( owner == yw->_coopStationOwner && yw->_coopCopilot ) // COOP: the host is alive (real time, see CoopCopilotHostCheck)
            yw->_coopHostHeardTicks = SDL_GetTicks();

        if ( msgID != UAMSG_VHCLENERGY && msgID != UAMSG_ENDPLASMA && msg->cast == 2 )
        {
            if ( tstamp >= pl.TimeStamp )
            {
                if ( tstamp - pl.TimeStamp > 6000 )
                    log_netlog(" Message %d from owner %d at %d sec is too fast...\n", msgID, owner, tstamp / 1000);

                pl.TimeStamp = tstamp;
                tv481 = 0;
            }
            else
            {
                tv481 = 1;
                log_netlog("Warning, Msg %d from owner %d is too old!\n", msgID, owner);
                log_netlog("         old: at %d sec  new: at %d sec\n", pl.TimeStamp, tstamp);
            }

            if ( msgcnt == pl.MessageCount )
            {
                pl.MessageCount++;
            }
            else
            {
                if ( msgcnt <= pl.MessageCount )
                {
                    log_netlog("HMM !!!  Late message received with count %d\n", msgcnt);
                    log_netlog("         from owner %d, id %d at time %d\n", owner, msgID, tstamp / 1000);
                }
                else
                {
                    log_netlog("PANIC!!! Msg lost! Last msg has count %d\n", pl.MessageCount - 1);
                    log_netlog("         Msg now (%d) has count %d\n", msgID, msgcnt);
                    log_netlog("         From Owner %d at time %d\n\n", owner, tstamp / 1000);
                }
                pl.MessageCount = msgcnt + 1;
            }
        }
    }
    else if ( owner == 0 && yw->_coopCampaign )
    {
        // COOP campaign: the copilot's network owner is 0
        yw->_GameShell->netPlayers[0].LastMessageTime = yw->_updateMessage.gTime;
        tv481 = 0;
    }
    else
    {
        if ( msgID != UAMSG_FRACTION && msgID != UAMSG_MESSAGE && msgID != UAMSG_WELCOME && msgID != UAMSG_READY && msgID != UAMSG_LOAD && msgID != UAMSG_COOPMAP && msgID != UAMSG_COOPBRIEF && msgID != UAMSG_COOPMAPSTATE && msgID != UAMSG_COOPMODE && msgID != UAMSG_COOPLOGFILE && msgID != UAMSG_COOPSETTINGS && msgID != UAMSG_CRC )
            log_netlog("Warning, no or false owner (%d) specified for msg %d\n", owner, msgID);
        tv481 = 0;
    }
    
    UserData::TNetPlayerLobbyData *plr = NULL;

    for(UserData::TNetPlayerLobbyData &pl : yw->_GameShell->lobbyPlayers)
    {
        if (StriCmp(pl.Name, msg->senderName) == 0)
        {
            plr = &pl;
            
            if (pl.UpdateCountDown)
            {
                pl.UpdateCountDown -= yw->_updateMessage.frameTime;

                if (pl.UpdateCountDown)
                    pl.UpdateCountDown = 0;
            }

            break;
        }
    }

    // A game message with no level here (e.g. a copilot still in the shell while it
    // joins a running coop level, or what is left of a level that ended): there is
    // nothing to apply it to, and some handlers would touch an empty world. The
    // rest of the packet goes with it (the game messages come together).
    if ( yw->_unitsList.empty() && yw_netIsLevelMsg(msgID) )
    {
        // COOP 08-11: the copilot has the LOAD but waits for a lost piece of the host's settings: the packet is
        // for the level that comes (the host's READY among it, without which it waited until kicked)
        if ( yw->_coopJipLoadWait && !yw->_GameShell->isHost && msg->data == (void *)msg->_data.data()
             && yw->_netDriver->KeepForLevel(*msg) )
        {
            static bool keptLogged = false;
            if ( !keptLogged )
            {
                keptLogged = true;
                log_netlog("COOP: game messages before the level kept for it (first %d from %s)\n", msgID, msg->senderName.c_str());
            }
            return msg->_data.size() > sizeof(uamessage_base) ? msg->_data.size() : sizeof(uamessage_base);
        }

        static uint32_t loggedMask = 0;
        uint32_t bit = 1u << ((msgID - UAMSG_BASE) & 31);
        if ( !(loggedMask & bit) )
        {
            loggedMask |= bit;
            log_netlog("Net: game message %d from %s with no level loaded, packet dropped (logged once)\n", msgID, msg->senderName.c_str());
        }
        return msg->_data.size() > sizeof(uamessage_base) ? msg->_data.size() : sizeof(uamessage_base);
    }

    size_t szmsg = 0;

    switch (msgID)
    {
    case UAMSG_LOAD:
    {
        szmsg = sizeof(uamessage_load);

        if (yw->_GameShell->netPlayers[owner].DestroyFlags)
            break;

        uamessage_load *ldMsg = (uamessage_load *)msg->data;

        // COOP join in progress: a lost piece of the state comes after the LOAD (each message is delivered
        // when complete, not in the order sent). Starting now would load the level from its file: dead
        // stations alive, my own vehicle list, ids unknown to the host (copilot 06-11)
        if ( yw_coopLoadMustWait(yw, ldMsg->level) )
        {
            yw->_coopJipLoadWait = ldMsg->level;
            yw->_coopJipLoadTicks = SDL_GetTicks();
            log_netlog("COOP JIP: LOAD of level %d before the whole state (%d of %d bytes; settings %d of %d), waiting\n", ldMsg->level, (int)yw->_coopJipBytes, (int)yw->_coopJipIn.size(), (int)yw->_coopSettingsGot.bytes, (int)yw->_coopSettingsIn.size());
            break;
        }

        yw_coopStartLoad(yw, ldMsg->level);
    }
    break;

    case UAMSG_NEWVHCL:
    {
        szmsg = sizeof(uamessage_newVhcl);
        uamessage_newVhcl *nvMsg = (uamessage_newVhcl *)msg->data;

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
            break;

        if ( plr && plr->UpdateCountDown )
            break;

        ypaworld_arg146 newVhcl;
        newVhcl.pos = nvMsg->pos;
        newVhcl.vehicle_id = nvMsg->type;

        NC_STACK_ypabact *bacto = yw->ypaworld_func146(&newVhcl);

        if ( !bacto )
            break;

        setState_msg sstate;
        sstate.newStatus = BACT_STATUS_CREATE;
        sstate.setFlags = 0;
        sstate.unsetFlags = 0;

        bacto->SetStateInternal(&sstate);

        NC_STACK_ypabact *host_node = yw->yw_getHostByOwner(nvMsg->owner);

        // COOP campaign: several stations may share the owner, take the parent's one
        if ( yw->_coopCampaign && nvMsg->kind != 0 )
        {
            for( NC_STACK_ypabact* &robo : yw->_unitsList )
            {
                if ( robo->_owner != nvMsg->owner || robo->_bact_type != BACT_TYPES_ROBO )
                    continue;

                bool has = (robo->_gid == nvMsg->parent);
                for( NC_STACK_ypabact* &ob : robo->_kidList )
                {
                    if ( has )
                        break;
                    has = (ob->_gid == nvMsg->parent);
                }

                if ( has )
                {
                    host_node = robo;
                    break;
                }
            }
        }

        if ( !host_node )
        {
            log_netlog("\n+++ NV: Robo Owner %d not found (%ds)\n", nvMsg->owner, yw->_timeStamp / 1000);
            break;
        }

        // COOP: as the station does when it builds a unit (yparobo.cpp): collisions with
        // other units. Without it a unit the copilot drives never touches anything, not
        // even the energy (plasma) of dead units
        if ( yw->_isCoop )
            bacto->setBACT_bactCollisions( host_node->getBACT_bactCollisions() );

        if ( nvMsg->kind == 0 )
        {
            yw->ypaworld_func134(bacto);
        }
        else if ( nvMsg->kind == 1 )
        {
            host_node->AddSubject(bacto);
        }
        else if ( nvMsg->kind == 2 )
        {
            NC_STACK_ypabact *lstobj = NULL;

            for( NC_STACK_ypabact* &ob : host_node->_kidList )
            {
                if ( nvMsg->parent == ob->_gid )
                {
                    lstobj = ob;
                    break;
                }
            }

            // COOP: my tree may differ for a moment: the copilot applies a reorganization of its own before the host
            // says so, or the leader is now a slave here. Dropping the unit made the level be asked for again, and
            // the next message about this unit found nothing
            if ( !lstobj && yw->_isCoop )
            {
                for( NC_STACK_ypabact* &ob : host_node->_kidList )
                {
                    for( NC_STACK_ypabact* &sl : ob->_kidList )
                    {
                        if ( nvMsg->parent == sl->_gid )
                        {
                            lstobj = sl;
                            break;
                        }
                    }
                    if ( lstobj )
                        break;
                }

                if ( !lstobj )
                {
                    log_netlog("NV: leader %x of the new unit %x not here yet, a squad of its own for now\n", nvMsg->parent, nvMsg->id);
                    lstobj = host_node;
                    yw->_coopNvOrphans[nvMsg->parent].push_back(nvMsg->id); // goes under it when it arrives
                }
            }

            if ( !lstobj )
            {
                log_netlog("NV: No master for created shadow object!\n");
                yw->ypaworld_func144(bacto);
                *err = msg->senderName;

                break;
            }

            lstobj->AddSubject(bacto);
        }

        bacto->_owner = nvMsg->owner;
        bacto->_gid = nvMsg->id;
        bacto->_commandID = nvMsg->commandID;
        bacto->_lastFrmStamp = yw->_timeStamp;
        bacto->_host_station = dynamic_cast<NC_STACK_yparobo *>(host_node);

        // COOP: units of this leader that came before it (the network gave up waiting for the order after a cut)
        // were left as squads of their own: they go under it now. Otherwise they stayed apart for good (DESYNC
        // "differ ... host 1:2<leader me 1:2<station", bat4lag 17-11)
        if ( yw->_isCoop && !yw->_coopNvOrphans.empty() )
        {
            auto it = yw->_coopNvOrphans.find(nvMsg->id);
            if ( it != yw->_coopNvOrphans.end() )
            {
                const std::vector<uint32_t> ids = it->second;
                yw->_coopNvOrphans.erase(it);
                int moved = 0;
                for ( uint32_t oid : ids )
                {
                    NC_STACK_ypabact *orphan = NULL;
                    for( NC_STACK_ypabact* &ob : host_node->_kidList )
                    {
                        if ( ob->_gid == oid )
                        {
                            orphan = ob;
                            break;
                        }
                    }
                    // only while still a squad of its own and empty (a reorganization since then decides)
                    if ( orphan && orphan != bacto && bacto->_parent == host_node && orphan->_kidList.empty() && orphan->_status != BACT_STATUS_DEAD )
                    {
                        bacto->AddSubject(orphan);
                        orphan->_commandID = bacto->_commandID;
                        moved++;
                    }
                }
                log_netlog("NV: leader %x arrived, %d of its %d early units moved under it\n", nvMsg->id, moved, (int)ids.size());
            }
        }

        // COOP: the squad this copilot asked for: select it for the next units, as the station owner does
        // when it creates one (yparobo.cpp, DOACTION_ADD_UNIT1)
        if ( yw->_coopCopilot && nvMsg->kind == 1 && nvMsg->np[0] && yw->_coopSquadsPending > 0 )
        {
            yw->_coopSquadsPending--;
            yw->SetCmdrIdToSelect(nvMsg->commandID);
            log_netlog("COOP: new squad %x arrived, selected\n", nvMsg->id);
        }

        yw->HistoryAktCreate( bacto );
        netDebug_AddCreated(host_node->_owner, nvMsg->id);
        break;
    }
    break;

    case UAMSG_DESTROYVHCL:
    {
        szmsg = sizeof(uamessage_destroyVhcl);
        uamessage_destroyVhcl *dvMsg = (uamessage_destroyVhcl *)msg->data;

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags || (plr && plr->UpdateCountDown) )
            break;

        NC_STACK_ypabact *host_node = yw->yw_getHostByOwner(dvMsg->owner);

        if ( !host_node )
        {
            // COOP campaign: the units of a station already released here (it died); nothing to do, nothing to say
            if ( !yw->_coopCampaign )
                log_netlog("\n+++ DV:Havent found robo with owner %d (%ds)\n", dvMsg->owner, yw->_timeStamp / 1000);
            break;
        }

        NC_STACK_ypabact *bctt = NetGetBactByID(host_node, dvMsg->id);

        if ( !bctt )
        {
            log_netlog("\n+++ DV: Havent found vehicle %d (%ds)\n", dvMsg->id, yw->_timeStamp / 1000);
            // COOP campaign: a unit I do not have is released: nothing to do. It was a full Update ("Drastic
            // Error", which throws the copilot out of its unit) for one who joined after an enemy station died:
            // the host keeps the dead station some 25 s and the level state of the join does not carry it
            if ( !yw->_coopCampaign )
                *err = msg->senderName;
            break;
        }

        if ( !(bctt->_status_flg & BACT_STFLAG_DEATH1) )
        {
            log_netlog("+++ DV: Release a non-logic-dead vehicle %d! (%ds)\n", dvMsg->id, yw->_timeStamp / 1000);

            // COOP campaign: the station machine is the authority; release it as it did
            // (an Update would throw the copilot out of the unit it drives)
            if ( !yw->_coopCampaign )
            {
                *err = msg->senderName;
                break;
            }
            bctt->_status_flg |= BACT_STFLAG_DEATH1;
        }

        int vnumb = yw_netGetUnitsCount(host_node);

        if ( yw->_coopCampaign )
            CoopHandUpSlaves(yw, bctt, host_node);

        while( !bctt->_kidList.empty() )
        {
            yw->ypaworld_func144(bctt->_kidList.front());
            log_netlog("+++ DV: Released vehicle with slave! (%ds)\n", yw->_timeStamp / 1000);
            *err = msg->senderName;
        }

        if ( !bctt->_missiles_list.empty() )
        {
            // COOP: all of them, also the first (the original took it out of the list and left it alone,
            // without a parent and still flying)
            const int n = (int)bctt->_missiles_list.size();
            yw->NetReleaseMissiles(bctt);

            log_netlog("+++ DV: Released vehicle with weapons! %d (%ds)\n", n, yw->_timeStamp / 1000);
            // COOP campaign: normal with lag (its "missile gone" messages come after it); the missiles are
            // released here as the host did. An Update ("Drastic Error") throws the copilot out of its unit
            if ( !yw->_coopCampaign )
                *err = msg->senderName;
        }

        yw->ypaworld_func144(bctt);

        netDebug_addDestroyed(host_node->_owner, dvMsg->id);

        if ( dvMsg->type != BACT_TYPES_MISSLE && yw_netGetUnitsCount(host_node) != (vnumb - 1) )
        {
            if ( !yw->_coopCampaign ) // COOP campaign: only a sanity check; the release is done (slaves handed up)
            {
                log_netlog("\n+++ DV: Vehiclecount changed more than 1! (%ds)\n", yw->_timeStamp / 1000);
                *err = msg->senderName;
            }
            break;
        }
    }
    break;

    case UAMSG_NEWLEADER:
    {
        szmsg = sizeof(uamessage_newLeader);
        uamessage_newLeader *nlMsg = (uamessage_newLeader *)msg->data;

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags || (plr && plr->UpdateCountDown) )
            break;

        NC_STACK_ypabact *host_node = yw->yw_getHostByOwner(nlMsg->owner);

        if ( !host_node )
        {
            log_netlog("\n+++ NC:Havent found robo with owner %d (%ds)\n", nlMsg->owner, yw->_timeStamp / 1000);
            break;
        }

        int unitscnt = yw_netGetUnitsCount(host_node);

        NC_STACK_ypabact *oldLeader = NetGetBactByID(host_node, nlMsg->id);

        if ( !oldLeader )
        {
            log_netlog("\n+++ NC: Havent found vehicle %d (%ds)\n", nlMsg->id, yw->_timeStamp / 1000);
            *err = msg->senderName;
            break;
        }

        if ( nlMsg->newLeader )
        {
            NC_STACK_ypabact *newLeader = NetGetBactByID(host_node, nlMsg->newLeader);

            if ( newLeader && newLeader != oldLeader )
            {
                // COOP 08-11: to the station of the old leader. An owner may have more than one in the campaign
                // (level 52): host_node is the first one, and when the other died here it took this squad along
                NC_STACK_ypabact *up = host_node;
                if ( oldLeader->_parent && oldLeader->_parent != oldLeader && oldLeader->_parent->_bact_type == BACT_TYPES_ROBO )
                    up = oldLeader->_parent;
                up->AddSubject(newLeader);

                while (!oldLeader->_kidList.empty())
                    newLeader->AddSubject( oldLeader->_kidList.front() );

                newLeader->AddSubject( oldLeader );
            }
        }

        if ( yw_netGetUnitsCount(host_node) != unitscnt )
        {
            log_netlog("\n+++ NC: Vehiclecount changed! (%ds)\n", yw->_timeStamp / 1000);
            *err = msg->senderName;
            break;
        }
    }
    break;

    case UAMSG_NEWWEAPON:
    {
        szmsg = sizeof(uamessage_newWeapon);
        uamessage_newWeapon *nwMsg = (uamessage_newWeapon *)msg->data;

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags || (plr && plr->UpdateCountDown) )
            break;

        NC_STACK_ypabact *host_node = yw->yw_getHostByOwner(nwMsg->owner);

        if ( !host_node )
        {
            log_netlog("\n+++ NW: Havent found robo with owner %d (%ds)\n", nwMsg->owner, yw->_timeStamp / 1000);
            break;
        }

        ypaworld_arg146 newWpn;
        newWpn.pos = nwMsg->pos;
        newWpn.vehicle_id = nwMsg->type;

        NC_STACK_ypamissile *weapo = yw->ypaworld_func147(&newWpn);

        if ( !weapo )
        {
            log_netlog("\n+++ NW: Was not able to create weapon %d for owner %d\n", nwMsg->type, nwMsg->owner);
            break;
        }

        NC_STACK_ypabact *weapLauncher = NetGetBactByID(host_node, nwMsg->launcher);
        if ( !weapLauncher )
        {
            log_netlog("\n+++ NW: Havent found vehicle %d (%ds)\n", nwMsg->id, yw->_timeStamp / 1000);
            yw->ypaworld_func144(weapo);
            if ( !yw->_coopCampaign ) // see SS
                *err = msg->senderName;
            break;
        }

        weapo->_kidRef.Detach();
        weapo->_parent = NULL;

        weapLauncher->_missiles_list.push_back(weapo);

        weapo->SetLauncherBact(weapLauncher);

        weapo->_owner = nwMsg->owner;
        weapo->_gid = nwMsg->id;
        weapo->_netMirror = true; // the sender computes its damage
        weapo->_lastFrmStamp = yw->_timeStamp;

        netDebug_AddCreated(host_node->_owner, nwMsg->id);

        weapo->_fly_dir_length = nwMsg->dir.length();
        weapo->_fly_dir = nwMsg->dir;

        if ( weapo->_fly_dir_length > 0.001 )
        {
            weapo->_fly_dir /= weapo->_fly_dir_length;
        }

        weapo->AlignMissile();

        int wpnType = weapo->GetMissileType();

        if ( wpnType == 3 )
        {
            setTarget_msg stargt;
            stargt.tgt_pos = nwMsg->targetPos;
            stargt.priority = 0;
            stargt.tgt_type = nwMsg->targetType;

            if ( stargt.tgt_type == BACT_TGT_TYPE_UNIT )
            {
                NC_STACK_ypabact *ownerhost = yw->yw_getHostByOwner(nwMsg->targetOwner);

                if ( !ownerhost )
                {
                    log_netlog("\n+++ NW: false targetowner %d for weapon\n", nwMsg->targetOwner);
                    *err = msg->senderName;
                    break;
                }

                stargt.tgt.pbact = NetGetBactByID(ownerhost, nwMsg->target);

                if ( !stargt.tgt.pbact )
                    stargt.tgt_type = BACT_TGT_TYPE_NONE;
            }

            weapo->SetTarget(&stargt);

            if ( nwMsg->targetType == BACT_TGT_TYPE_CELL )
                weapo->_primTpos.y = nwMsg->targetPos.y;
        }

        if ( wpnType == 2 )
        {
            weapo->_primTtype = BACT_TGT_TYPE_DRCT;
            weapo->_target_dir = weapo->_fly_dir;
        }

        weapo->_host_station = dynamic_cast<NC_STACK_yparobo*>(host_node);

        if ( nwMsg->targetType == BACT_TGT_TYPE_UNIT )
            break;

        int weapLifeTime = yw->GetWeaponsProtos().at(nwMsg->type).life_time_nt;

        if ( weapLifeTime )
            weapo->SetLifeTime(weapLifeTime);

    }
    break;

    case UAMSG_SETSTATE:
    {
        szmsg = sizeof(uamessage_setState);
        uamessage_setState *ssMsg = (uamessage_setState *)msg->data;

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags || (plr && plr->UpdateCountDown) )
            break;

        NC_STACK_ypabact *host_node = yw->yw_getHostByOwner(ssMsg->owner);
        if ( !host_node )
        {
            log_netlog("\n+++ SS: Havent found robo with owner %d (%ds)\n", ssMsg->owner, yw->_timeStamp / 1000);
            break;
        }

        NC_STACK_ypabact *bct = NetGetBactByID(host_node, ssMsg->id);
        if ( !bct )
        {
            log_netlog("\n+++ SS: Havent found vehicle %d (%ds)\n", ssMsg->id, yw->_timeStamp / 1000);
            if ( !yw->_coopCampaign ) // COOP campaign: an Update takes the copilot out of its unit, and it may not bring this one
                *err = msg->senderName;
            break;
        }

        setState_msg ststate;
        ststate.newStatus = ssMsg->newStatus;
        ststate.setFlags = ssMsg->setFlags;
        ststate.unsetFlags = ssMsg->unsetFlags;
        bct->SetStateInternal(&ststate);
    }
    break;

    case UAMSG_VHCLDATA_I:
    {
        uamessage_vhclData *vdMsg = (uamessage_vhclData *)msg->data;
        // COOP: it used to be msg->_data.size() (the whole block): everything that came after it
        // in the same send was thrown away (shots, damage...). The sender puts the real size in hdr.size.
        szmsg = yw_netVhclDataSize(vdMsg, msg);

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags || (plr && plr->UpdateCountDown) || tv481 )
            break;

        if ( yw->_netInterpolate )
        {
            NetDiag::VhclGap();
            NC_STACK_ypabact *host_node = yw->_coopCampaign ? yw->NetFindHost(vdMsg->owner, yw_netVhclDataFirstID(yw, vdMsg)) : yw->yw_getHostByOwner(vdMsg->owner);

            if ( host_node )
                yw->yw_processVhclDataMsgs(vdMsg, host_node);
            else
                NetVdNoRoboLog(yw, vdMsg->owner);
        }
        else
        {
            log_netlog("\n+++ VD: An extrapolate-Program gets interpolate data!!!\n");
        }
    }
    break;

    case UAMSG_VHCLDATA_E:
    {
        uamessage_vhclData *vdMsg = (uamessage_vhclData *)msg->data;
        // COOP: it used to be msg->_data.size() (the whole block): everything that came after it
        // in the same send was thrown away (shots, damage...). The sender puts the real size in hdr.size.
        szmsg = yw_netVhclDataSize(vdMsg, msg);

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags || (plr && plr->UpdateCountDown) || tv481 )
            break;

        if ( yw->_netInterpolate )
        {
            log_netlog("\n+++ VD: An interpolate-Program gets extrapolate data!!!\n");
        }
        else
        {
            NC_STACK_ypabact *host_node = yw->_coopCampaign ? yw->NetFindHost(vdMsg->owner, yw_netVhclDataFirstID(yw, vdMsg)) : yw->yw_getHostByOwner(vdMsg->owner);

            if ( host_node )
                yw->yw_processVhclDataMsgs(vdMsg, host_node);
            else
                NetVdNoRoboLog(yw, vdMsg->owner);
        }
    }
    break;

    case UAMSG_DEAD:
    {
        szmsg = sizeof(uamessage_dead);
        uamessage_dead *ddMsg = (uamessage_dead *)msg->data;

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags || (plr && plr->UpdateCountDown) )
        {
            if ( ddMsg->classID == BACT_TYPES_GUN )
                log_netlog("COOP GUNS: dead gun %x dropped (destroy %d, waiting update %d)\n", ddMsg->id, (int)yw->_GameShell->netPlayers[owner].DestroyFlags, plr ? (int)plr->UpdateCountDown : -1);
            break;
        }

        NC_STACK_ypabact *host_node = yw->yw_getHostByOwner(ddMsg->owner);

        if ( !host_node )
        {
            log_netlog("\n+++ D: Havent found robo with owner %d (%ds)\n", ddMsg->owner, yw->_timeStamp / 1000);
            break;
        }

        NC_STACK_ypabact *fndBact = NULL;

        if ( ddMsg->classID == BACT_TYPES_MISSLE )
        {
            fndBact = yw_netGetMissileByID(host_node, ddMsg->id);

            if ( !fndBact )
            {
                log_netlog("\n+++ D: Havent found weapon %d (%ds)\n", ddMsg->id, yw->_timeStamp / 1000);
                *err = msg->senderName;
                break;
            }

        }
        else
        {
            fndBact = NetGetBactByID(host_node, ddMsg->id);

            if ( !fndBact )
            {
                log_netlog("\n+++ D: Havent found vehicle %d (%ds)\n", ddMsg->id, yw->_timeStamp / 1000);
                *err = msg->senderName;
                break;
            }
        }

        if ( fndBact->_bact_type == BACT_TYPES_GUN && yw->_coopCopilot )
            log_netlog("COOP GUNS: dead gun %x owner %d status %d new parent %x\n", fndBact->_gid, fndBact->_owner, fndBact->_status, ddMsg->newParent);
        for ( World::RefBactList::iterator it = fndBact->_kidList.begin(); it != fndBact->_kidList.end(); )
        {
            NC_STACK_ypabact *nd = *it;
            it++;
            
            if ( nd->_status == BACT_STATUS_DEAD )
            {
                if ( fndBact->_parent )
                    fndBact->_parent->AddSubject(nd);
                else
                    yw->ypaworld_func134(nd);
                    

                nd->_status_flg |= BACT_STFLAG_NOMSG;
            }
        }

        if ( ddMsg->newParent == 0 && fndBact->_kidList.empty() )
        {
            NC_STACK_ypabact *hst = yw->getYW_userHostStation();

            int sft = 0;
            if ( fndBact->_bact_type == BACT_TYPES_GUN )
                sft = fndBact->_host_station->getROBO_epSafety();

            if ( hst->_owner == ddMsg->killerOwner && fndBact->IsParentMyRobo() && !sft && !(fndBact->_status_flg & BACT_STFLAG_NOMSG) )
            {
                robo_arg134 rarg134;
                rarg134.unit = fndBact->_killer;
                rarg134.field_4 = 5;
                rarg134.field_8 = sft;
                rarg134.field_C = sft;
                rarg134.field_10 = sft;
                rarg134.field_14 = 36;

                NC_STACK_yparobo *hstt = dynamic_cast<NC_STACK_yparobo *>(host_node);
                if (hstt)
                    hstt->placeMessage(&rarg134);
            }
        }
        else
        {
            NC_STACK_ypabact *np = NULL;

            if ( ddMsg->newParent )
                np = NetGetBactByID(host_node, ddMsg->newParent);

            if ( np != NULL && np != fndBact )
            {
                // COOP 08-11: the new leader goes to the station of the dead one. In the campaign an owner may
                // have several (level 52); host_node is only the first, and when the other died here it
                // took this squad along while the host still had it
                NC_STACK_ypabact *up = host_node;
                if ( fndBact->_parent && fndBact->_parent != fndBact && fndBact->_parent->_bact_type == BACT_TYPES_ROBO )
                    up = fndBact->_parent;
                up->AddSubject(np);

                while (!fndBact->_kidList.empty())
                {
                    np->AddSubject(fndBact->_kidList.front());
                }
            }
            else if ( yw->_coopCampaign && !ddMsg->newParent )
            {
                // COOP campaign: the station machine found no living deputy (e.g. the
                // other guns of a building, still appearing here): do as it does,
                // hand them up instead of asking for a whole update
                log_netlog("COOP: dead %d left %d slaves without master, handed up (%ds)\n", ddMsg->id, (int)fndBact->_kidList.size(), yw->_timeStamp / 1000);

                CoopHandUpSlaves(yw, fndBact, host_node);
            }
            else
            {
                if ( ddMsg->newParent )
                    log_netlog("\n+++ D: No master (%d) found for my slaves (%ds)\n", ddMsg->newParent, yw->_timeStamp / 1000);
                else
                    log_netlog("\n+++ D: No master given for my slaves (%ds)\n", yw->_timeStamp / 1000);

                *err = msg->senderName;
            }
        }

        if ( fndBact->_parent )
        {
            while ( !fndBact->_missiles_list.empty() )
            {
                NC_STACK_ypamissile* miss = fndBact->_missiles_list.front();
                fndBact->_missiles_list.pop_front();
                
                fndBact->_parent->_missiles_list.push_back(miss);
                miss->SetLauncherBact(fndBact->_parent);
            }
        }
        else
        {
            yw->NetReleaseMissiles(fndBact);
        }
        

        fndBact->_status = BACT_STATUS_DEAD;

        if ( ddMsg->landed )
        {
            setState_msg sst;
            sst.unsetFlags = 0;
            sst.newStatus = BACT_STATUS_NOPE;
            sst.setFlags = BACT_STFLAG_DEATH2;
            fndBact->SetStateInternal(&sst);
        }

        fndBact->CleanAttackersTarget();

        for ( NC_STACK_ypabact* &k : fndBact->_kidList )
            log_netlog("+++ D: I am dead, but I have slave ident %d class %d with state %d (%ds)\n", k->_gid, k->_bact_type, k->_status, yw->_timeStamp / 1000);

        fndBact->_status_flg |= BACT_STFLAG_DEATH1;

        if ( ddMsg->killerOwner )
        {
            NC_STACK_ypabact *v134 = yw->yw_getHostByOwner(ddMsg->killerOwner);

            if ( v134 )
                fndBact->_killer = NetGetBactByID(v134, ddMsg->killer);
            else
                fndBact->_killer = NULL;
        }

        yw->HistoryAktKill(fndBact);

        fndBact->_status_flg |= BACT_STFLAG_DEATH1;
    }
    break;

    case UAMSG_VHCLENERGY:
    {
        szmsg = sizeof(uamessage_vhclEnergy);
        uamessage_vhclEnergy *veMsg = (uamessage_vhclEnergy *)msg->data;

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
            break;

        NC_STACK_ypabact *host_node = yw->yw_getHostByOwner(veMsg->owner);
        if ( !host_node )
        {
            log_netlog("\n+++ VE: Havent found robo with owner %d (%ds)\n", veMsg->owner, yw->_timeStamp / 1000);
            break;
        }

        if ( !yw->IsLocalAuthority(host_node) )
            break;

        NC_STACK_ypabact *fbact = NetGetBactByID(host_node, veMsg->id);

        if ( !fbact )
            break;

        if ( SDL_getenv("UA_TESTDMG") && fbact->_bact_type != BACT_TYPES_ROBO && fbact->IsPlayerUnitForDamage() ) // (see ModifyEnergy)
            ypa_log_out("TESTDMG: %x vehicle %d energy %d, message %d by %x owner %d\n", fbact->_gid, fbact->_vehicleID, fbact->_energy, veMsg->energy, veMsg->killer, veMsg->killerOwner);

        fbact->_energy += veMsg->energy;
        fbact->_killer_owner = veMsg->killerOwner;

        if ( veMsg->energy < 0 && fbact == yw->_userRobo && veMsg->killerOwner != fbact->_owner ) // COOP (HUD): flash
        {
            yw->_coopRoboHitTime = yw->_timeStamp;
            yw->_coopRoboHits++;
        }

        // COOP: the damaged unit answers the attacker (only in coop games)
        if ( fbact->_energy > 0 && veMsg->energy < 0 && veMsg->killer && fbact->CoopBetterAI() )
        {
            NC_STACK_ypabact *ah = yw->yw_getHostByOwner(veMsg->killerOwner);
            NC_STACK_ypabact *att = ah ? NetGetBactByID(ah, veMsg->killer) : NULL;
            if ( att )
                fbact->CoopRetaliate(att, -veMsg->energy);
        }

        if ( fbact->_energy >= 0 )
            break;

        if ( veMsg->killer )
        {
            NC_STACK_ypabact *khost = yw->yw_getHostByOwner(veMsg->killerOwner);

            if ( !khost )
            {
                log_netlog("\n+++ VE: No robo with owner %d found\n", veMsg->killerOwner);
                break;
            }

            NC_STACK_ypabact *kbact = NetGetBactByID(khost, veMsg->killer);

            fbact->_killer = kbact;

            if ( !kbact )
                log_netlog("\n+++ VE: False killer %d (owner %d) given\n", veMsg->killer, veMsg->killerOwner);
        }
        else
        {
            fbact->_killer = NULL;
        }

        setState_msg v410;
        v410.newStatus = BACT_STATUS_DEAD;
        v410.setFlags = 0;
        v410.unsetFlags = 0;

        fbact->SetState(&v410);
    }
    break;

    case UAMSG_SECTORENERGY:
    {
        szmsg = sizeof(uamessage_sectorEnergy);
        uamessage_sectorEnergy *seMsg = (uamessage_sectorEnergy *)msg->data;

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
            break;

        NC_STACK_ypabact *host_node = yw->yw_getHostByOwner(seMsg->owner);

        yw_arg129 arg129;
        if ( host_node )
        {
            // whoHit 0 = no unit (a station scraping a building, every frame): nothing to look for
            arg129.unit = seMsg->whoHit ? NetGetBactByID(host_node, seMsg->whoHit) : NULL;
        }
        else
        {
            log_netlog("\n+++ VE: Havent found robo with owner %d (%ds)\n", seMsg->owner, yw->_timeStamp / 1000);
            arg129.unit = 0;
        }

        arg129.pos = seMsg->pos;
        arg129.field_10 = seMsg->energy;
        arg129.OwnerID = seMsg->sectOwner;

        yw->ypaworld_func129(&arg129);
    }
    break;

    case UAMSG_STARTBUILD:
    {
        szmsg = sizeof(uamessage_startBuild);
        uamessage_startBuild *sbMsg = (uamessage_startBuild *)msg->data;

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
            break;

        if ( yw->yw_getHostByOwner(sbMsg->owner) )
        {
            ypaworld_arg148 arg148;
            arg148.owner = sbMsg->owner;
            arg148.blg_ID = sbMsg->bproto;
            arg148.field_C = 0;
            arg148.CellId = {sbMsg->sec_x, sbMsg->sec_y};
            arg148.field_18 = 0;
            arg148.fromNet = true;

            if ( !yw->IsSector(arg148.CellId) )
                log_netlog("\n+++ SB: sector %d,%d outside the map\n", sbMsg->sec_x, sbMsg->sec_y);
            else if ( !yw->ypaworld_func148(&arg148) )
                log_netlog("+++ SB: building %d of owner %d at %d,%d not started here (%ds)\n", sbMsg->bproto, sbMsg->owner, sbMsg->sec_x, sbMsg->sec_y, yw->_timeStamp / 1000);
        }
        else
        {
            log_netlog("\n+++ SB: Havent found robo with owner %d (%ds)\n", sbMsg->owner, yw->_timeStamp / 1000);
        }
    }
    break;

    case UAMSG_BUILDINGVHCL:
    {
        uamessage_bldVhcl *bvMsg = (uamessage_bldVhcl *)msg->data;
        szmsg = sizeof(uamessage_bldVhcl);

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags || (plr && plr->UpdateCountDown) || !bvMsg->vhcl[0].protoID )
            break;

        NC_STACK_ypabact *bhost = yw->NetFindHost(bvMsg->owner, bvMsg->hostID);

        if ( bhost )
        {
            ypaworld_arg146 newVhcl;
            newVhcl.vehicle_id = bvMsg->vhcl[0].protoID;
            newVhcl.pos = bvMsg->vhcl[0].pos;

            NC_STACK_ypabact *kmnd = yw->ypaworld_func146(&newVhcl);
            if ( kmnd )
            {
                NC_STACK_ypagun *kmnd_gn = dynamic_cast<NC_STACK_ypagun *>(kmnd);

                if (kmnd_gn)
                    kmnd_gn->ypagun_func128(bvMsg->vhcl[0].base, false);

                setState_msg ssms;
                ssms.newStatus = BACT_STATUS_CREATE;
                ssms.setFlags = 0;
                ssms.unsetFlags = 0;
                kmnd->SetStateInternal(&ssms);

                kmnd->_gid = bvMsg->vhcl[0].id;
                kmnd->_owner = bvMsg->owner;
                kmnd->_host_station = dynamic_cast<NC_STACK_yparobo *>(bhost);

                bhost->AddSubject(kmnd);

                netDebug_AddCreated(bhost->_owner, kmnd->_gid);

                // vhcl[0] is the commander created above: the slaves start at 1 (the
                // original started at 0 and made a second copy of the commander with the
                // same id, never updated -> "non-logic-dead" / "found old vehicle")
                int idid = 1;
                while (idid < 8 && bvMsg->vhcl[idid].protoID != 0)
                {
                    newVhcl.vehicle_id = bvMsg->vhcl[idid].protoID;
                    newVhcl.pos = bvMsg->vhcl[idid].pos;

                    NC_STACK_ypabact *slv = yw->ypaworld_func146(&newVhcl);

                    if ( slv )
                    {
                        NC_STACK_ypagun *slv_gn = dynamic_cast<NC_STACK_ypagun *>(slv);

                        if (slv_gn)
                            slv_gn->ypagun_func128(bvMsg->vhcl[idid].base, false);

                        ssms.newStatus = BACT_STATUS_CREATE;
                        ssms.setFlags = 0;
                        ssms.unsetFlags = 0;
                        slv->SetStateInternal(&ssms);

                        slv->_gid = bvMsg->vhcl[idid].id;
                        slv->_owner = bvMsg->owner;
                        slv->_host_station = dynamic_cast<NC_STACK_yparobo *>(bhost);

                        kmnd->AddSubject(slv);

                        netDebug_AddCreated(bhost->_owner, slv->_gid);
                    }
                    idid++;
                }
            }
        }
        else
            log_netlog("\n+++ BV: Havent found robo with owner %d (%ds)\n", bvMsg->owner, yw->_timeStamp / 1000);
    }
    break;

    case UAMSG_VIEWER:
    {
        szmsg = sizeof(uamessage_viewer);
        uamessage_viewer *vwMsg = (uamessage_viewer *)msg->data;

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags || (plr && plr->UpdateCountDown) )
            break;

        NC_STACK_ypabact *bhost = yw->yw_getHostByOwner(vwMsg->owner);
        if ( !bhost )
        {
            log_netlog("\n+++ V: Havent found robo with owner %d (%ds)\n", vwMsg->owner, yw->_timeStamp / 1000);
            break;
        }

        NC_STACK_ypabact *fndbct = NULL;

        if ( vwMsg->classID == BACT_TYPES_MISSLE )
        {
            fndbct = yw_netGetMissileOfBact(bhost, vwMsg->id, vwMsg->launcher);
            if ( !fndbct )
            {
                log_netlog("\n+++ V: Havent found weapon %d of rifleman %d (%ds)\n", vwMsg->id, vwMsg->launcher, yw->_timeStamp / 1000);
                if ( !yw->_coopCampaign ) // COOP: only a mark is missing; no full Update for that
                    *err = msg->senderName;
                break;
            }
        }
        else
        {
            fndbct = NetGetBactByID(bhost, vwMsg->id);
            if ( !fndbct )
            {
                log_netlog("\n+++ V: Havent found vehicle %d (%ds)\n", vwMsg->id, yw->_timeStamp / 1000);
                if ( !yw->_coopCampaign ) // COOP: only a mark is missing; no full Update for that
                    *err = msg->senderName;
                break;
            }
        }

        if ( yw->_isCoop ) // COOP4: and who (the flag stays while another one is left in it)
        {
            if ( yw->_GameShell->isHost && !yw->_coopCopilot )
                yw->CoopSlotOf(msg->senderName, true); // the first thing a copilot sends in a level

            yw->CoopViewSet(fndbct, msg->senderName, vwMsg->view != 0);
            log_netlog("COOP VIEW: %s %s unit %x (player %d)\n", msg->senderName.c_str(), vwMsg->view ? "in" : "out of",
                       fndbct->_gid, vwMsg->view ? yw->CoopPlayerIn(fndbct) : -1);
        }
        else if ( vwMsg->view )
            fndbct->_status_flg |= BACT_STFLAG_ISVIEW;
        else
            fndbct->_status_flg &= ~BACT_STFLAG_ISVIEW;
    }
    break;

    case UAMSG_SYNCGM:
    {
        szmsg = sizeof(uamessage_syncgame);
        uamessage_syncgame *sgMsg = (uamessage_syncgame *)msg->data;

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
        {
            log_netlog("\n+++SG: received sync of a dead player %s\n", msg->senderName.c_str());
            break;
        }

        NC_STACK_ypabact *bhost = yw->yw_getHostByOwner(sgMsg->owner);
        if ( !bhost && yw->_isCoop && sgMsg->hostID == 0 )
        {
            yw->_GameShell->netPlayers[sgMsg->owner].Ready = true;
            yw->CoopReadySet(msg->senderName); // COOP4: the copilots share that entry
            log_netlog("COOP: received READY TO PLAY from copilot owner %d (%s)\n", sgMsg->owner, msg->senderName.c_str());

            // COOP join in progress: the copilot has loaded the level
            if ( yw->_coopJipState == NC_STACK_ypaworld::COOPJIP_WAITSYNC && !StriCmp(msg->senderName, yw->_coopJipName) )
                yw->CoopJipFinish();
            break;
        }

        if ( !bhost )
        {
            log_netlog("\n+++ SG: Havent found robo with owner %d (%ds)\n", sgMsg->owner, yw->_timeStamp / 1000);
            break;
        }

        bhost->_gid = sgMsg->hostID;
        int nmb = 0;

        for(NC_STACK_ypabact* &comm : bhost->_kidList)
        {
            bool rbgun = false;
            if ( comm->_bact_type == BACT_TYPES_GUN )
            {
                NC_STACK_ypagun *gno = dynamic_cast<NC_STACK_ypagun *>(comm);
                if (gno)
                    rbgun = gno->IsRoboGun();
            }

            if ( rbgun )
            {
                comm->_gid = sgMsg->gun[nmb];;
                nmb++;
            }
        }

        yw->_GameShell->netPlayers[sgMsg->owner].Ready = true;

        log_netlog("received READY TO PLAY from owner %d\n", sgMsg->owner);
    }
    break;

    case UAMSG_HOSTDIE:
    {
        uamessage_hostDie *hdMsg = (uamessage_hostDie *)msg->data;
        szmsg = sizeof(uamessage_hostDie);

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags || (plr && plr->UpdateCountDown) )
            break;

        NC_STACK_ypabact *bhost = yw->NetFindHost(hdMsg->owner, hdMsg->hostID);

        if ( !bhost )
        {
            log_netlog("\n+++ RD: Havent found robo with owner %d (%ds)\n", hdMsg->owner, yw->_timeStamp / 1000);
            break;
        }

        int last = bhost->getBACT_yourLastSeconds();
        setState_msg stm;

        for ( NC_STACK_ypabact* &cm : bhost->_kidList )
        {
            for ( NC_STACK_ypabact* &un : cm->_kidList )
            {
                un->CleanAttackersTarget();
                yw->NetReleaseMissiles(un);

                stm.newStatus = BACT_STATUS_CREATE;
                stm.unsetFlags = 0;
                stm.setFlags = 0;

                un->SetStateInternal(&stm);
                un->_status = BACT_STATUS_DEAD;

                SFXEngine::SFXe.sub_424000(&un->_soundcarrier, 3);
                SFXEngine::SFXe.startSound(&un->_soundcarrier, 7);

                un->_soundFlags &= 0xFFFFFFF7;
                un->_soundFlags |= 0x80;

                un->setBACT_yourLastSeconds(last);
                un->_status_flg |= BACT_STFLAG_DEATH1;
            }

            cm->CleanAttackersTarget();
            yw->NetReleaseMissiles(cm);

            stm.newStatus = BACT_STATUS_CREATE;
            stm.unsetFlags = 0;
            stm.setFlags = 0;

            cm->SetStateInternal(&stm);
            cm->_status = BACT_STATUS_DEAD;

            SFXEngine::SFXe.sub_424000(&cm->_soundcarrier, 3);
            SFXEngine::SFXe.startSound(&cm->_soundcarrier, 7);

            cm->_soundFlags &= 0xFFFFFFF7;
            cm->_soundFlags |= 0x80;

            cm->setBACT_yourLastSeconds(last);
            cm->_status_flg |= BACT_STFLAG_DEATH1;
        }

        bhost->CleanAttackersTarget();
        yw->NetReleaseMissiles(bhost);

        bhost->_status_flg |= BACT_STFLAG_DEATH1;

        // COOP campaign: no multiplayer victory/defeat events, the campaign rules end the level
        if ( yw->_coopCampaign )
            log_netlog("COOP: station %x of owner %d destroyed\n", bhost->_gid, bhost->_owner);
        else if ( yw->_GameShell->netPlayerOwner != bhost->_owner )
        {
            int nwee = 0;
            int wee = 0;
            for ( NC_STACK_ypabact* &bnd : yw->_unitsList )
            {
                if ( bnd->_bact_type == BACT_TYPES_ROBO &&
                        yw->_GameShell->netPlayerOwner == bnd->_owner &&
                        bnd->_status != BACT_STATUS_DEAD )
                    wee = 1;

                if ( bnd->_bact_type == BACT_TYPES_ROBO &&
                        yw->_GameShell->netPlayerOwner != bnd->_owner &&
                        bnd->_status != BACT_STATUS_DEAD )
                    nwee = 1;
            }

            if ( wee == 1 && nwee == 0 )
            {
                yw_arg159 arg159;
                arg159.Priority = 10;
                arg159.MsgID = 91;
                arg159.unit = 0;
                yw->ypaworld_func159(&arg159);

                yw->_netEvent.EventType = 1;
                yw->_netEvent.TimeStamp = yw->_timeStamp;
            }
            else
            {
                if ( !hdMsg->killerOwner )
                {
                    yw->_netEvent.EventType = 4;
                    yw->_netEvent.TimeStamp = yw->_timeStamp;

                    yw->_netEvent.PlayerName = msg->senderName;
                }
                else if ( hdMsg->killerOwner == yw->_GameShell->netPlayerOwner )
                {
                    yw->_netEvent.EventType = 2;
                    yw->_netEvent.TimeStamp = yw->_timeStamp;
                    yw->_netEvent.PlayerName = msg->senderName;
                }
                else
                {
                    yw->_netEvent.EventType = 3;
                    yw->_netEvent.TimeStamp = yw->_timeStamp;
                    yw->_netEvent.PlayerName = msg->senderName;

                    yw->_netEvent.Player2Name = yw->_GameShell->netPlayers[hdMsg->killerOwner].Name;
                }

                yw_arg159 arg159;
                arg159.unit = 0;
                arg159.Priority = 50;
                switch ( hdMsg->owner)
                {
                case 3:
                    arg159.MsgID = 90;
                    break;
                case 4:
                    arg159.MsgID = 89;
                    break;
                case 6:
                    arg159.MsgID = 88;
                    break;
                case 1:
                    arg159.MsgID = 87;
                    break;
                case 2:
                case 5:
                    break;
                }
                yw->ypaworld_func159(&arg159);
            }
        }

        if ( hdMsg->killerOwner )
        {
            NC_STACK_ypabact *tmp = yw->yw_getHostByOwner(hdMsg->killerOwner);
            if ( tmp )
                bhost->_killer = NetGetBactByID(tmp, hdMsg->killer);
            else
                bhost->_killer = NULL;
        }
        
        yw->HistoryAktKill(bhost);

        if ( hdMsg->killer && hdMsg->killerOwner == yw->_userRobo->_owner )
        {
            NC_STACK_ypabact *nde = yw->yw_getHostByOwner(hdMsg->killerOwner);

            if ( nde )
            {
                //rarg134.unit = yw_netGetBactByID(nde->bact, hdMsg->killer);
                if ( !NetGetBactByID(nde, hdMsg->killer) )
                    log_netlog("\n+++ RD: unknown ID %d for owner %d\n", hdMsg->killer, hdMsg->killerOwner);
            }
            else
            {
                log_netlog("\n+++ RD: false owner %d for killer %d\n", hdMsg->killerOwner, hdMsg->killer);
                //rarg134.unit = NULL;
            }
        }
        else
        {
            //rarg134.unit = NULL;
        }

        yw_arg177 arg177;
        arg177.field_4 = hdMsg->killerOwner;
        arg177.bact = bhost;
        yw->ypaworld_func177(&arg177);
    }
    break;

    case UAMSG_MESSAGE:
    {
        uamessage_message *msgMsg = (uamessage_message *)msg->data;
        szmsg = sizeof(uamessage_message);

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
            break;


        if ( yw->_netDriver->IsPlayer( msg->senderName ) )
        {
            msgMsg->message[sizeof(msgMsg->message) - 1] = 0;
            int nmb = strtol(msgMsg->message, 0, 0);

            if (nmb > 0)
            {
                sub_4D9550(yw, nmb);
            }
            else
            {
                if ( yw->_isNetGameStarted )
                {
                    std::string bff = fmt::sprintf("%s: %s", msg->senderName, msgMsg->message);

                    yw_arg159 arg159;
                    arg159.txt = bff;
                    arg159.MsgID = 93;
                    arg159.Priority = 10;
                    arg159.unit = NULL;

                    yw->ypaworld_func159(&arg159);
                }
                else
                {
                    sub_4D0C24(yw, msg->senderName, msgMsg->message);
                }
            }

            break;
        }
    }
    break;

    case UAMSG_KICK:
    {
        uamessage_kick *kcMsg = (uamessage_kick *)msg->data;
        szmsg = sizeof(uamessage_kick);

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
            break;

        yw->_GameShell->netProblemOwner = kcMsg->owner;

        yw->_GameShell->netProblemName = kcMsg->text;

        if ( !StriCmp(kcMsg->text, yw->_GameShell->netPlayerName) )
        {
            yw->_GameShell->netPlayers[owner].DestroyFlags = 1;
            yw->_GameShell->noSent = true;
            yw->_GameShell->netProblem = 3;
            yw->_GameShell->netProblemCountDown = 10000;
        }
        else
        {
            yw_cleanPlayer(yw, "", kcMsg->owner, 1);
            yw_DestroyPlayer(yw, kcMsg->text);

            if ( yw->_GameShell->netProblem != 3 )
            {
                yw->_GameShell->netProblem = 4;
                yw->_GameShell->netProblemCountDown = 15000;
            }
        }

        if ( !StriCmp(kcMsg->text, yw->_GameShell->netPlayerName) )
        {
            log_netlog(">>> I was kicked off by the host! (time %d)\n", yw->_timeStamp / 1000);
        }
        else
        {
            log_netlog(">>> Host told me he has kicked off %s (time %d)\n", kcMsg->text, yw->_timeStamp / 1000);
        }
    }
    break;

    case UAMSG_UPGRADE:
    {
        uamessage_upgrade *upMsg = (uamessage_upgrade *)msg->data;
        szmsg = sizeof(uamessage_upgrade);

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
            break;

        TMapGem &gemProt = yw->_techUpgrades[upMsg->upgradeID];
        cellArea &cl = yw->SectorAt(gemProt.CellId);

        int vhcl, bld;
        sub_47C1EC(yw, &gemProt, &vhcl, &bld);

        if ( vhcl )
            yw->_vhclProtos[vhcl].disable_enable_bitmask = 0;

        if ( bld )
            yw->_buildProtos[bld].EnableMask = 0;
      
        uint16_t lastVhcl = 0;
        uint16_t lastBuild = 0;

        switch ( yw->_GameShell->netPlayerOwner )
        {
        case 1:
            lastVhcl = gemProt.NwVprotoNum1;
            lastBuild = gemProt.NwBprotoNum1;
            break;
        case 6:
            lastVhcl = gemProt.NwVprotoNum2;
            lastBuild = gemProt.NwBprotoNum2;
            break;
        case 3:
            lastVhcl = gemProt.NwVprotoNum3;
            lastBuild = gemProt.NwBprotoNum3;
            break;
        case 4:
            lastVhcl = gemProt.NwVprotoNum4;
            lastBuild = gemProt.NwBprotoNum4;
            break;
        case 2:
        case 5:
            lastBuild = 0;
            lastVhcl = 0;
            break;
        }

        yw->HistoryEventAdd( World::History::Upgrade(gemProt.CellId.x, gemProt.CellId.y, owner, gemProt.Type, lastVhcl, 0, lastBuild) );

        if ( cl.PurposeType != cellArea::PT_TECHUPGRADE )
        {
            std::string bff = Locale::Text::Feedback(Locale::FEEDBACK_TECHDOWN);
            bff += gemProt.MsgDefault;

            yw_arg159 arg159;
            arg159.Priority = 80;
            arg159.txt = bff;
            arg159.MsgID = 29;
            arg159.unit = NULL;

            yw->ypaworld_func159(&arg159);

        }

        if ( upMsg->enable )
        {
            cl.PurposeType = cellArea::PT_TECHUPGRADE;
            cl.PurposeIndex = upMsg->upgradeID;
        }
        else
        {
            cl.PurposeIndex = 0;
            cl.PurposeType = cellArea::PT_NONE;
        }
    }
    break;

    case UAMSG_FRACTION:
    {
        szmsg = sizeof(uamessage_fraction);
        uamessage_fraction *frMsg = (uamessage_fraction *)msg->data;

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
            break;

        yw->_GameShell->FreeFraction &= ~frMsg->newfrac;
        yw->_GameShell->FreeFraction |= frMsg->freefrac;

        int32_t indx = yw->_netDriver->GetPlayerIndex( msg->senderName );
        if ( indx != -1 )
        {
            yw->_GameShell->lobbyPlayers[indx].NetFraction = frMsg->newfrac;
            break;
        }
    }
    break;

    case UAMSG_WELCOME:
    {
        szmsg = sizeof(uamessage_welcome);
        uamessage_welcome *wmMsg = (uamessage_welcome *)msg->data;

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
            break;

        int32_t indx = yw->_netDriver->GetPlayerIndex( msg->senderName );
        if ( indx != -1 )
        {
            if ( yw->_GameShell->remoteMode )
                yw->_GameShell->FreeFraction |= yw->_GameShell->lobbyPlayers[indx].NetFraction;

            yw->_GameShell->lobbyPlayers[indx].NetFraction = wmMsg->fraction;
            yw->_GameShell->lobbyPlayers[indx].Ready = wmMsg->rdy;
            yw->_GameShell->lobbyPlayers[indx].Welcomed = true;
        }

        yw->_GameShell->FreeFraction &= ~wmMsg->fraction;

        if ( yw->_GameShell->SelectedFraction == wmMsg->fraction )
        {
            if ( yw->_GameShell->FreeFraction & World::OWNER_RESIST_BIT )
            {
                yw->_GameShell->SelectedFraction = World::OWNER_RESIST_BIT;
            }
            else if ( yw->_GameShell->FreeFraction & World::OWNER_GHOR_BIT )
            {
                yw->_GameShell->SelectedFraction = World::OWNER_GHOR_BIT;
            }
            else if ( yw->_GameShell->FreeFraction & World::OWNER_MYKO_BIT )
            {
                yw->_GameShell->SelectedFraction = World::OWNER_MYKO_BIT;
            }
            else if ( yw->_GameShell->FreeFraction & World::OWNER_TAER_BIT )
            {
                yw->_GameShell->SelectedFraction = World::OWNER_TAER_BIT;
            }
        }

        yw->_GameShell->FreeFraction &= ~yw->_GameShell->SelectedFraction;

        uamessage_fraction frMsg;
        frMsg.msgID = UAMSG_FRACTION;
        frMsg.freefrac = 0;
        frMsg.newfrac = yw->_GameShell->SelectedFraction;
        frMsg.owner = yw->_GameShell->netPlayerOwner;

        yw->NetBroadcastMessage(&frMsg, sizeof(frMsg), true);
    }
    break;

    case UAMSG_READY:
    {
        uamessage_ready *rdMsg = (uamessage_ready *)msg->data;
        szmsg = sizeof(uamessage_ready);

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
            break;

        int32_t index = yw->_netDriver->GetPlayerIndex( msg->senderName );
        if ( index != -1 )
        {
            yw->_GameShell->lobbyPlayers[index].Ready = rdMsg->rdy;
            break;
        }
    }
    break;

    case UAMSG_REQUPDATE:
    {
        szmsg = sizeof(uamessage_requpdate);

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
            break;

        if ( yw->_coopJipState != NC_STACK_ypaworld::COOPJIP_NONE )
        {
            log_netlog("COOP JIP: update request from %s ignored, a copilot is joining\n", msg->senderName.c_str());
            break;
        }

        yw_netSendUpdate(yw, yw->_GameShell->netPlayerOwner, msg->senderName.c_str());
    }
    break;

    case UAMSG_UPDATE:
    {
        uamessage_update *updMsg = (uamessage_update *)msg->data;
        szmsg = updMsg->sz;

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
        {
            log_netlog("\n+++UPD: got update from DEAD %s (%d)", msg->senderName.c_str(), yw->_timeStamp / 1000);
            if ( plr ) // not in the lobby list any more (it left)
                plr->UpdateCountDown = 0;
        }
        else
        {
            yw_netRecvUpdate(yw, updMsg, updMsg->owner);

            if ( yw )
            {
                log_netlog("Received Update, tried successfully to restore vehicle structure\n");
            }
            else
            {
                log_netlog("DRAMATIC RESTORE ERROR. Couldn't restore data from owner %d\n", updMsg->owner);
            }
        }
    }
    break;

    case UAMSG_IMPULSE:
    {
        szmsg = sizeof(uamessage_impulse);
        uamessage_impulse *impMsg = (uamessage_impulse *)msg->data;

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
            break;

        if ( plr && plr->UpdateCountDown )
            break;

        yw_130arg secInfo;
        secInfo.pos_x = impMsg->pos.x;
        secInfo.pos_z = impMsg->pos.z;

        if ( !yw->GetSectorInfo(&secInfo) )
            break;

        bact_arg83 impls;
        impls.pos = impMsg->pos;
        impls.energ = impMsg->impulse;
        impls.pos2 = impMsg->dir;
        impls.force = impMsg->dir_len;
        impls.mass = impMsg->mass;

        for( NC_STACK_ypabact* &curUnit : secInfo.pcell->unitsList )
        {
            if (curUnit->_bact_type != BACT_TYPES_MISSLE &&
                    curUnit->_bact_type != BACT_TYPES_ROBO &&
                    curUnit->_bact_type != BACT_TYPES_TANK &&
                    curUnit->_bact_type != BACT_TYPES_CAR &&
                    curUnit->_bact_type != BACT_TYPES_GUN &&
                    curUnit->_bact_type != BACT_TYPES_HOVER &&
                    !(curUnit->_status_flg & BACT_STFLAG_DEATH2) &&
                    yw->CoopIsMine(curUnit))
            {
                const vec3d before = curUnit->_fly_dir * curUnit->_fly_dir_length;
                curUnit->ApplyImpulse(&impls);

                // COOP: the pushes were in no log (25-11, the copilot thrown 6 sectors away by the flak)
                static int pushLogs = 0;
                const float push = (curUnit->_fly_dir * curUnit->_fly_dir_length - before).length();
                static const float pushMin = SDL_getenv("UA_TESTPUSH") ? 0.01 : 20.0;
                if ( yw->_isCoop && push > pushMin && pushLogs < 60 )
                {
                    pushLogs++;
                    log_netlog("COOP PUSH: unit %x vhcl %d type %d pushed %.1f by a missile of owner %d (mass %.1f speed %.1f), speed %.0f -> %.0f at %ds\n",
                               curUnit->_gid, curUnit->_vehicleID, curUnit->_bact_type, push, impMsg->owner, impMsg->mass, impMsg->dir_len,
                               before.length(), curUnit->_fly_dir_length, yw->_timeStamp / 1000);
                }
            }
        }
    }
    break;

    case UAMSG_LOGMSG:
    {
        szmsg = sizeof(uamessage_logmsg);
        uamessage_logmsg *lgMsg = (uamessage_logmsg *)msg->data;

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
            break;

        NC_STACK_ypabact *bhost = yw->yw_getHostByOwner(lgMsg->senderOwner);
        if ( !bhost )
        {
            log_netlog("\n+++ RD: Havent found robo with owner %d (%ds)\n", lgMsg->senderOwner, yw->_timeStamp / 1000);
            break;
        }

        if ( bhost != yw->_userRobo )
            break;

        robo_arg134 rarg134;
        if ( lgMsg->sender )
        {
            rarg134.unit = NetGetBactByID(bhost, lgMsg->sender);

            if ( !rarg134.unit )
                log_netlog("\n+++ LM: sender %d of owner %d not found (message %d)\n", lgMsg->sender, lgMsg->senderOwner, lgMsg->id);
        }
        else
        {
            rarg134.unit = NULL;
        }

        rarg134.field_14 = lgMsg->pri;
        rarg134.field_4 = lgMsg->id;
        rarg134.field_8 = lgMsg->pr1;
        rarg134.field_C = lgMsg->pr2;
        rarg134.field_10 = lgMsg->pr3;

        NC_STACK_yparobo *rbo = dynamic_cast<NC_STACK_yparobo *>(bhost);
        if (rbo)
            rbo->placeMessage(&rarg134);
    }
    break;

    case UAMSG_REORDER:
    {
        uamessage_reorder *ordMsg = (uamessage_reorder *)msg->data;
        szmsg = ordMsg->sz;

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags || (plr && plr->UpdateCountDown) )
            break;

        NC_STACK_ypabact *bhost = yw->yw_getHostByOwner(ordMsg->owner);

        if ( !bhost )
        {
            log_netlog("\n+++ NORG: Havent found robo with owner %d (%ds)\n", ordMsg->owner, yw->_timeStamp / 1000);
            break;
        }

        //yw_netGetUnitsCount(bhost->bact); // Not used

        NC_STACK_ypabact *fnd = yw_netFindReorderUnit(bhost, ordMsg->comm);
        if ( !fnd || fnd == bhost )
        {
            log_netlog("\n+++ NORG: Commander %d of owner %d not found (%ds)\n", ordMsg->comm, owner, yw->_timeStamp / 1000);
            break;
        }

        fnd->_commandID = ordMsg->commID;

        // COOP: keep the order of the sender. AddSubject() inserts at the front, so
        // re-adding an existing commander moved it to the top, and adding the units
        // first to last reversed them.
        if ( fnd->_parent != bhost )
            bhost->AddSubject(fnd);

        for (int32_t i = (int32_t)ordMsg->num - 1; i >= 0; i--)
        {
            NC_STACK_ypabact *fnds = yw_netFindReorderUnit(bhost, ordMsg->units[i]);
            if ( fnds == fnd || fnds == bhost )
            {
                // a unit can not be its own master (the trees here and there differ)
                log_netlog("\n+++ NORG: unit %d listed under itself, skipped (%ds)\n", ordMsg->units[i], yw->_timeStamp / 1000);
            }
            else if ( fnds )
            {
                fnd->AddSubject(fnds);
            }
            else
            {
                log_netlog("\n+++ NORG: Slave %d of Owner %d not found (%ds)\n", ordMsg->units[i], owner, yw->_timeStamp / 1000);
            }
        }
    }
    break;

    case UAMSG_LOBBYINIT:
    {
        uamessage_lobbyInit *lobbyMsg = (uamessage_lobbyInit *)msg->data;
        szmsg = sizeof(uamessage_lobbyInit);

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
            break;

        yw->_GameShell->netLevelID = lobbyMsg->lvlID;
        yw->_GameShell->netLevelName = yw->GetLevelName(lobbyMsg->lvlID);

        int32_t index = yw->_netDriver->GetPlayerIndex( lobbyMsg->hostName );
        if ( index != -1 )
        {
            yw->_GameShell->lobbyPlayers[index].Ready = true;
            break;
        }

        TMapRegionInfo &minf = yw->_globalMapRegions.MapRegions[lobbyMsg->lvlID];
        int plCount = yw->_netDriver->GetPlayerCount();

        index = 0;
        
        if ( minf.IsFraction(World::OWNER_RESIST) )
        {
            if ( plCount > 0 )
            {
                yw->_GameShell->FreeFraction &= ~World::OWNER_RESIST_BIT;
                yw->_GameShell->lobbyPlayers[index].NetFraction = World::OWNER_RESIST_BIT;

                if ( index == yw->_netDriver->GetMyIndex() )
                    yw->_GameShell->SelectedFraction = World::OWNER_RESIST_BIT;

                plCount--;
                index++;
            }
        }
        else
        {
            yw->_GameShell->FreeFraction &= ~World::OWNER_RESIST_BIT;
        }

        if ( minf.IsFraction(World::OWNER_GHOR) )
        {
            if ( plCount > 0 )
            {
                yw->_GameShell->FreeFraction &= ~World::OWNER_GHOR_BIT;
                yw->_GameShell->lobbyPlayers[index].NetFraction = World::OWNER_GHOR_BIT;

                if ( index == yw->_netDriver->GetMyIndex() )
                    yw->_GameShell->SelectedFraction = World::OWNER_GHOR_BIT;

                plCount--;
                index++;
            }
        }
        else
        {
            yw->_GameShell->FreeFraction &= ~World::OWNER_GHOR_BIT;
        }

        if ( minf.IsFraction(World::OWNER_MYKO) )
        {
            if ( plCount > 0 )
            {
                yw->_GameShell->FreeFraction &= ~World::OWNER_MYKO_BIT;
                yw->_GameShell->lobbyPlayers[index].NetFraction = World::OWNER_MYKO_BIT;

                if ( index == yw->_netDriver->GetMyIndex() )
                    yw->_GameShell->SelectedFraction = World::OWNER_MYKO_BIT;

                plCount--;
                index++;
            }
        }
        else
        {
            yw->_GameShell->FreeFraction &= ~World::OWNER_MYKO_BIT;
        }

        if ( minf.IsFraction(World::OWNER_TAER) )
        {
            if ( plCount > 0 )
            {
                yw->_GameShell->FreeFraction &= ~World::OWNER_TAER_BIT;
                yw->_GameShell->lobbyPlayers[index].NetFraction = World::OWNER_TAER_BIT;

                if ( index == yw->_netDriver->GetMyIndex() )
                    yw->_GameShell->SelectedFraction = World::OWNER_TAER_BIT;

                plCount--;
                index++;
            }
        }
        else
        {
            yw->_GameShell->FreeFraction &= ~World::OWNER_TAER_BIT;
        }

        yw->SendCRC(yw->_GameShell->netLevelID);
    }
    break;

    case UAMSG_SETLEVEL:
    {
        uamessage_setLevel *stlvlMsg = (uamessage_setLevel *)msg->data;
        szmsg = sizeof(uamessage_setLevel);

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
            break;

        yw->_GameShell->netLevelID = stlvlMsg->lvlID;
        yw->_GameShell->netLevelName = yw->GetLevelName(stlvlMsg->lvlID);

        for (UserData::TNetPlayerLobbyData &pl : yw->_GameShell->lobbyPlayers)
            pl.DataChecksum = 0;

        TMapRegionInfo &minf = yw->_globalMapRegions.MapRegions[stlvlMsg->lvlID];
        
        int plCount = yw->_netDriver->GetPlayerCount();
        int32_t index = 0;
        
        if ( minf.IsFraction(World::OWNER_RESIST) )
        {
            if ( plCount )
            {
                yw->_GameShell->FreeFraction &= ~World::OWNER_RESIST_BIT;
                yw->_GameShell->lobbyPlayers[index].NetFraction = World::OWNER_RESIST_BIT;

                if ( index == yw->_netDriver->GetMyIndex() )
                    yw->_GameShell->SelectedFraction = World::OWNER_RESIST_BIT;

                plCount--;
                index++;
            }
        }
        else
        {
            yw->_GameShell->FreeFraction &= ~World::OWNER_RESIST_BIT;
        }

        if ( minf.IsFraction(World::OWNER_GHOR) )
        {
            if ( plCount )
            {
                yw->_GameShell->FreeFraction &= ~World::OWNER_GHOR_BIT;
                yw->_GameShell->lobbyPlayers[index].NetFraction = World::OWNER_GHOR_BIT;

                if ( index == yw->_netDriver->GetMyIndex() )
                    yw->_GameShell->SelectedFraction = World::OWNER_GHOR_BIT;

                plCount--;
                index++;
            }
        }
        else
        {
            yw->_GameShell->FreeFraction &= ~World::OWNER_GHOR_BIT;
        }

        if ( minf.IsFraction(World::OWNER_MYKO) )
        {
            if ( plCount )
            {
                yw->_GameShell->FreeFraction &= ~World::OWNER_MYKO_BIT;
                yw->_GameShell->lobbyPlayers[index].NetFraction = World::OWNER_MYKO_BIT;

                if ( index == yw->_netDriver->GetMyIndex() )
                    yw->_GameShell->SelectedFraction = World::OWNER_MYKO_BIT;

                plCount--;
                index++;
            }
        }
        else
        {
            yw->_GameShell->FreeFraction &= ~World::OWNER_MYKO_BIT;
        }

        if ( minf.IsFraction(World::OWNER_TAER) )
        {
            if ( plCount )
            {
                yw->_GameShell->FreeFraction &= ~World::OWNER_TAER_BIT;
                yw->_GameShell->lobbyPlayers[index].NetFraction = World::OWNER_TAER_BIT;
                
                if ( index == yw->_netDriver->GetMyIndex() )
                    yw->_GameShell->SelectedFraction = World::OWNER_TAER_BIT;

                plCount--;
                index++;
            }
        }
        else
        {
            yw->_GameShell->FreeFraction &= ~World::OWNER_TAER_BIT;
        }

        yw->SendCRC(yw->_GameShell->netLevelID);
    }
    break;

    case UAMSG_STARTPLASMA:
    {
        szmsg = sizeof(uamessage_startPlasma);
        uamessage_startPlasma *plasmaMsg = (uamessage_startPlasma *)msg->data;

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags || (plr && plr->UpdateCountDown) )
            break;

        NC_STACK_ypabact *bhost = yw->yw_getHostByOwner(plasmaMsg->owner);
        if ( !bhost )
        {
            log_netlog("\n+++ SP: Havent found robo with owner %d (%ds)\n", plasmaMsg->owner, yw->_timeStamp / 1000);
            break;
        }

        NC_STACK_ypabact *bbact = NetGetBactByID(bhost, plasmaMsg->id);
        if ( !bbact )
        {
            log_netlog("\n+++ SP: vehicle %d doesn't exist\n", plasmaMsg->id);
            break;
        }

        bbact->_scale_time = plasmaMsg->time;
        bbact->_vp_extra[0].scale = plasmaMsg->scale;
        bbact->_vp_extra[0].pos = plasmaMsg->pos;
        bbact->_vp_extra[0].rotate = plasmaMsg->dir;
        bbact->_vp_extra[0].pos = plasmaMsg->pos;

        bbact->_vp_extra[0].SetVP(bbact->_vp_genesis);
        bbact->_vp_extra[0].flags |= EVPROTO_FLAG_ACTIVE | EVPROTO_FLAG_SCALE;

        bbact->_vp_extra_mode = 1;
    }
    break;

    case UAMSG_ENDPLASMA:
    {
        szmsg = sizeof(uamessage_endPlasma);
        uamessage_endPlasma *endpMsg = (uamessage_endPlasma *)msg->data;

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags || (plr && plr->UpdateCountDown) )
            break;

        NC_STACK_ypabact *bhost = yw->yw_getHostByOwner(endpMsg->owner);

        if ( !bhost )
        {
            log_netlog("\n+++ EP: Havent found robo with owner %d (%ds)\n", endpMsg->owner, yw->_timeStamp / 1000);
            break;
        }

        if ( !yw->IsLocalAuthority(bhost) )
            break;

        NC_STACK_ypabact *bbact = NetGetBactByID(bhost, endpMsg->id);
        if ( !bbact )
        {
            log_netlog("\n+++ EP: vehicle %d doesn't exist\n", endpMsg->id);
            break;
        }

        bbact->_vp_extra_mode = 0;
        bbact->_scale_time = -1;
    }
    break;

    case UAMSG_STARTBEAM:
    {
        szmsg = sizeof(uamessage_startBeam);
        uamessage_startBeam *stbmMsg = (uamessage_startBeam *)msg->data;

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
            break;

        NC_STACK_ypabact *bhost = yw->NetFindHost(stbmMsg->owner, stbmMsg->id);
        if ( !bhost )
        {
            log_netlog("\n+++ STB: Havent found robo with owner %d (%ds)\n", stbmMsg->owner, yw->_timeStamp / 1000);
            break;
        }

        NC_STACK_yparobo *orobo = dynamic_cast<NC_STACK_yparobo *>(bhost);
        if (orobo)
        {
            orobo->_roboBeamPos = stbmMsg->pos;
            orobo->_roboBeamTimePre = 1500;

            SFXEngine::SFXe.startSound(&orobo->_soundcarrier, 9);
            orobo->_vp_extra_mode = 2;
        }
    }
    break;

    case UAMSG_ENDBEAM:
    {
        uamessage_endBeam *enbmMsg = (uamessage_endBeam *)msg->data;
        szmsg = sizeof(uamessage_endBeam);

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
            break;

        NC_STACK_ypabact *bhost = yw->NetFindHost(enbmMsg->owner, enbmMsg->id);
        if ( !bhost )
        {
            log_netlog("\n+++ EP: Havent found robo with owner %d (%ds)\n", enbmMsg->owner, yw->_timeStamp / 1000);
            break;
        }

        bhost->_vp_extra[0].flags = 0;
        bhost->_vp_extra[1].flags = 0;
        bhost->_vp_extra_mode = 0;
    }
    break;

    case UAMSG_EXIT:
    {
        szmsg = sizeof(uamessage_exit);
        uamessage_exit *exitMsg = (uamessage_exit *)msg->data;

        if ( exitMsg->norm && (yw->_isCoop || yw->_coopCampaign) ) // COOP: its leave is a "quit" (CoopNoteLeave)
            yw->_coopQuitNames.push_back(msg->senderName);

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags && exitMsg->norm )
            break;

        if ( exitMsg->norm )
        {
            log_netlog(">>> received ANNOUNCEQUIT from %s at %d\n", msg->senderName.c_str(), yw->_timeStamp / 1000);
            yw->_GameShell->netPlayers[owner].Status = 3;
        }

        NC_STACK_ypabact *bhost = yw->yw_getHostByOwner(exitMsg->owner);

        if ( !bhost || bhost->_status == BACT_STATUS_DEAD )
        {
            if ( exitMsg->norm )
                break;
        }

        yw->_netEvent.EventType = 5;
        yw->_netEvent.TimeStamp = yw->_timeStamp;
        yw->_netEvent.PlayerName = msg->senderName;

        yw_arg159 arg159;
        arg159.Priority = 50;
        arg159.unit = NULL;

        switch ( exitMsg->owner )
        {
        case 3:
            arg159.MsgID = 86;
            break;

        case 4:
            arg159.MsgID = 85;
            break;

        case 6:
            arg159.MsgID = 84;
            break;

        case 1:
            arg159.MsgID = 83;
            break;

        default:
            break;
        }

        yw->ypaworld_func159(&arg159);
    }
    break;

    case UAMSG_CRC:
    {
        szmsg = sizeof(uamessage_crc);
        uamessage_crc *crcMsg = (uamessage_crc *)msg->data;

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
            break;

        int32_t index = yw->_netDriver->GetPlayerIndex(msg->senderName);
        if ( index != -1 )
            yw->_GameShell->lobbyPlayers[index].DataChecksum = crcMsg->checksum;
        log_netlog("CRC: %s has %08x (mine %08x)\n", msg->senderName.c_str(), crcMsg->checksum, yw->_GameShell->netCRC);

        yw->_GameShell->takTime = 0;
    }
    break;

    case UAMSG_REQPING:
    {
        uamessage_ping *pingMsg = (uamessage_ping *)msg->data;
        szmsg = sizeof(uamessage_ping);

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
            break;

        // COOP4: copilots (net owner 0) only measure against the host. Answering each other, a cut copilot's late
        // answers went into the ping of the others (5-10 s on a copilot with a perfect link, 17-11)
        if ( yw->_coopCampaign && yw->_coopCopilot && pingMsg->owner == 0 )
            break;

        uamessage_ping pongMsg;
        pongMsg.owner = yw->_GameShell->netPlayerOwner;
        pongMsg.msgID = UAMSG_PONG;
        pongMsg.timestamp = pingMsg->timestamp;

        yw->NetSendMessage(&pongMsg, sizeof(pongMsg), msg->senderName, true);

        if ( yw->_updateMessage.frameTime >= 3 )
            break;

        yw->_netDriver->FlushBroadcastBuffer();
    }
    break;

    case UAMSG_PONG:
    {
        uamessage_ping *pongMsg = (uamessage_ping *)msg->data;
        szmsg = sizeof(uamessage_ping);

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
            break;

        if ( yw->_coopCampaign && yw->_coopCopilot && pongMsg->owner == 0 ) // another copilot (an older exe answers)
            break;

        int latency = yw->_GameShell->netPlayers[owner].Latency;

        if ( !yw->_gamePaused )
            NetDiag::PingSample(yw->_timeStamp - pongMsg->timestamp);
        if ( yw->_timeStamp - pongMsg->timestamp > 2000 )
            log_netlog("PING: %d ms from %s\n", (int)(yw->_timeStamp - pongMsg->timestamp), msg->senderName.c_str());

        if (latency)
            yw->_GameShell->netPlayers[owner].Latency = (4 * latency + yw->_timeStamp - pongMsg->timestamp) / 5;
        else
            yw->_GameShell->netPlayers[owner].Latency = yw->_timeStamp - pongMsg->timestamp;

        if ( yw->_GameShell->isHost && yw->_GameShell->netProblem != 1 && yw->_GameShell->netPlayers[owner].Latency >= 7000 )
        {
            yw->_GameShell->netProblem = 1;
            yw->_GameShell->netProblemCountDown = 200;
            yw->_GameShell->latencyCheck = 5;

            uamessage_startproblem prblm;
            prblm.owner = yw->_GameShell->netPlayerOwner;
            prblm.msgID = UAMSG_STARTPROBLEM;
            prblm.problem = 1;

            yw->NetBroadcastMessage(&prblm, sizeof(prblm), true);
        }
    }
    break;

    case UAMSG_STARTPROBLEM:
    {
        uamessage_startproblem *prblmMsg = (uamessage_startproblem *)msg->data;
        szmsg = sizeof(uamessage_startproblem);

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
            break;

        yw->_GameShell->netProblem = prblmMsg->problem;

        if ( prblmMsg->problem != 1 )
            break;

        yw->_GameShell->netProblemCountDown = 500;
    }
    break;

    case UAMSG_ENDPROBLEM:
    {
        uamessage_endproblem *eprblmMsg = (uamessage_endproblem *)msg->data;
        szmsg = sizeof(uamessage_endproblem);

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
            break;

        yw->_GameShell->netAllOk = eprblmMsg->solved;
        yw->_GameShell->netAllOkCountDown = 3000;

        if ( eprblmMsg->solved == 3 )
            yw->_GameShell->netAllOkCountDown = 0;

        yw->_GameShell->netProblem = 0;
    }
    break;

    case UAMSG_SCORE:
    {
        uamessage_score *scoreMsg = (uamessage_score *)msg->data;
        szmsg = sizeof(uamessage_score);

        yw->_gameplayStats = scoreMsg->status;

    }
    break;

    case UAMSG_COOPORDER:
    {
        szmsg = sizeof(uamessage_coopOrder);
        uamessage_coopOrder *coMsg = (uamessage_coopOrder *)msg->data;

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
            break;

        yw_coopExecOrder(yw, coMsg, msg->senderName);
    }
    break;

    case UAMSG_COOPPAUSE:
    {
        szmsg = sizeof(uamessage_coopPause);
        uamessage_coopPause *cpMsg = (uamessage_coopPause *)msg->data;

        if ( yw->_isCoop && cpMsg->paused == 2 )
        {
            // the host's keep-alive while paused (CoopPausedKeepAlive): nothing to do
        }
        else if ( yw->_isCoop )
        {
            yw->_coopPauseRequest = cpMsg->paused ? 1 : -1;
            log_netlog("COOP: %s %s the game\n", msg->senderName.c_str(), cpMsg->paused ? "paused" : "resumed");
        }
    }
    break;

    case UAMSG_COOPHISTORY:
    {
        uamessage_coopHistory *chMsg = (uamessage_coopHistory *)msg->data;
        szmsg = offsetof(uamessage_coopHistory, data) + chMsg->len;

        if ( yw->_coopCampaign && yw->_coopCopilot )
        {
            yw->_coopHistoryDone = yw_coopPiece(yw->_coopHistoryIn, yw->_coopHistoryGot, chMsg);
            if ( yw->_coopHistoryDone )
                log_netlog("COOP: got the station's level history (%d bytes)\n", (int)chMsg->total);
        }
    }
    break;

    case UAMSG_COOPMAP:
    {
        szmsg = sizeof(uamessage_coopMap);

        // COOP campaign: the host took us from the lobby to the campaign map
        uamessage_coopMap *cmMsg = (uamessage_coopMap *)msg->data;
        UserData *usr = yw->_GameShell;

        if ( usr->isHost && cmMsg->open == 2 )
        {
            // COOP campaign restart: the copilot is back on the map
            if ( usr->coopRestartLevel && usr->coopMap )
                usr->coopRestartGo = true;
        }
        else if ( !usr->isHost && usr->netCoopMode == UserData::NETMODE_COOPCAMPAIGN && usr->netSelMode == UserData::NETSCREEN_INSESSION )
        {
            const bool inShell = yw->_levelInfo.State == TLevelInfo::STATE_MENU || yw->_levelInfo.State == TLevelInfo::STATE_DEBRIEFING;
            if ( cmMsg->open == 3 )
            {
                // the host is on the map (it says so every 2 s): a copilot left in the lobby goes there too. It
                // stayed in the lobby when it had come into the level from the lobby or the level was aborted,
                // and the host went back to the map (19-11). Not one that went back to the lobby itself
                if ( !usr->coopMap && !usr->coopMapLeft && inShell )
                {
                    log_netlog("COOP: the host is on the map, I go there too\n");
                    usr->CoopOpenMap(false);
                }
            }
            else if ( cmMsg->open == 2 )
            {
                // another copilot telling the host it is on the map (restart): not for me
            }
            else if ( cmMsg->open )
            {
                usr->coopMapLeft = false;
                usr->CoopOpenMap(false);
            }
            else if ( usr->coopMap && yw->_levelInfo.State == TLevelInfo::STATE_MENU )
                usr->CoopCloseMap(false);
            else
            {
                usr->coopMap = false;
                yw->CoopRestoreOwnMap();
                // still in my debriefing: after it, to the lobby with the host. It went to my own campaign screen with
                // the session open, and Esc from there to the title without leaving the session (19-11)
                if ( yw->_levelInfo.State == TLevelInfo::STATE_DEBRIEFING )
                {
                    usr->returnToLobby = true;
                    usr->returnToTitle = true;
                    log_netlog("COOP: the host went back to the lobby during my debriefing, I go there after it\n");
                }
            }
        }
    }
    break;

    case UAMSG_COOPLOG:
    {
        szmsg = sizeof(uamessage_coopLog);
        uamessage_coopLog *clMsg = (uamessage_coopLog *)msg->data;

        NC_STACK_yparobo *rbo = dynamic_cast<NC_STACK_yparobo *>(yw->_userRobo);
        if ( !yw->_coopCopilot || !rbo )
            break;

        robo_arg134 rarg134;
        rarg134.unit = yw_coopFindByID(yw, clMsg->unit);
        rarg134.field_4 = clMsg->id;
        rarg134.field_8 = clMsg->pr1;
        rarg134.field_C = clMsg->pr2;
        rarg134.field_10 = clMsg->pr3;
        rarg134.field_14 = clMsg->pri;

        rbo->placeMessage(&rarg134);
    }
    break;

    case UAMSG_COOPMODE:
    {
        szmsg = sizeof(uamessage_coopMode);
        uamessage_coopMode *cmMsg = (uamessage_coopMode *)msg->data;

        if ( !yw->_GameShell->isHost && yw->_GameShell->netCoopMode != cmMsg->mode )
        {
            yw->_GameShell->netCoopMode = cmMsg->mode;
            log_netlog("COOP: session mode %d (from the host)\n", cmMsg->mode);
        }

        if ( !yw->_GameShell->isHost && yw->_GameShell->coopDifficulty != cmMsg->difficulty )
        {
            yw->_GameShell->coopDifficulty = cmMsg->difficulty;
            log_netlog("COOP: difficulty %s (from the host)\n", UserData::CoopDifficultyName(cmMsg->difficulty));
        }

        if ( !yw->_GameShell->isHost && yw->_GameShell->coopFly != (cmMsg->fly != 0) )
        {
            yw->_GameShell->coopFly = cmMsg->fly != 0;
            log_netlog("COOP: Station: %s (from the host)\n", UserData::CoopFlyName(yw->_GameShell->coopFly));
        }

        if ( !yw->_GameShell->isHost && yw->_GameShell->coopFF != (cmMsg->ff != 0) )
        {
            yw->_GameShell->coopFF = cmMsg->ff != 0;
            log_netlog("COOP: Friendly fire: %s (from the host)\n", UserData::CoopFFName(yw->_GameShell->coopFF));
        }

        // COOP join in progress: the host is playing a level, it sends it on request
        if ( !yw->_GameShell->isHost )
        {
            int lvl = (cmMsg->mode == UserData::NETMODE_COOPCAMPAIGN) ? cmMsg->inGame : 0;
            if ( lvl != yw->_coopJipExpect )
            {
                yw->_coopJipExpect = lvl;
                yw->_coopJipHostMap = cmMsg->hostMap != 0;
                yw->_coopJipReqSent = false;
                yw->CoopJipInReset();
                if ( lvl )
                    log_netlog("COOP JIP: the host is playing level %d (%s)\n", lvl, cmMsg->hostMap ? "from the map" : "from the lobby");
            }
        }

        // Metropolis Dawn: same campaign as the host (switched in ProcessMenuFrame)
        if ( !yw->_GameShell->isHost && cmMsg->mode == UserData::NETMODE_COOPCAMPAIGN )
        {
            std::string hostEnv(cmMsg->campaign, strnlen(cmMsg->campaign, sizeof(cmMsg->campaign)));
            if ( StriCmp(hostEnv, yw->_campaignEnv) )
            {
                yw->_campaignNext = hostEnv.empty() ? std::string("base") : hostEnv;
                yw->_campaignSwitchCoop = NC_STACK_ypaworld::CAMPSWITCH_COOPTOHOST; // only for the session
                log_netlog("COOP: the host plays campaign '%s', switching\n", hostEnv.c_str());
            }
            else
                yw->_campaignNext.clear(); // already there
        }
    }
    break;

    case UAMSG_COOPMAPSTATE:
    {
        szmsg = sizeof(uamessage_coopMapState);
        uamessage_coopMapState *msMsg = (uamessage_coopMapState *)msg->data;

        if ( !yw->_GameShell->isHost && yw->_GameShell->coopMap )
            yw->CoopApplyMapState(msMsg->status, msMsg->selected);
    }
    break;

    case UAMSG_COOPBRIEF:
    {
        szmsg = sizeof(uamessage_coopBrief);
        uamessage_coopBrief *cbMsg = (uamessage_coopBrief *)msg->data;
        UserData *usr = yw->_GameShell;

        if ( usr->isHost || !usr->coopMap )
            break;

        switch ( cbMsg->cmd )
        {
        case NC_STACK_ypaworld::COOPBRIEF_OPEN:
            cbMsg->movie[sizeof(cbMsg->movie) - 1] = 0;
            yw->_coopBriefPending = cbMsg->level;
            yw->_coopBriefMovie = cbMsg->movie;
            yw->_coopMovieStop = false;
            log_netlog("COOP: the host opened the briefing of level %d (video '%s')\n", cbMsg->level, cbMsg->movie);
            break;

        case NC_STACK_ypaworld::COOPBRIEF_CANCEL:
            yw->_coopBriefPending = 0;
            if ( yw->_levelInfo.State == TLevelInfo::STATE_BRIEFING )
                yw->_briefScreen.Stage = TBriefengScreen::STAGE_CANCEL;
            log_netlog("COOP: the host closed the briefing\n");
            break;

        case NC_STACK_ypaworld::COOPBRIEF_MOVIEEND:
            yw->_coopMovieStop = true;
            break;

        default:
            break;
        }
    }
    break;

    case UAMSG_COOPJIP:
    {
        szmsg = sizeof(uamessage_coopJip);
        uamessage_coopJip *jMsg = (uamessage_coopJip *)msg->data;

        if ( yw->_GameShell->isHost && jMsg->cmd == 2 )
        {
            log_netlog("COOP: %s lost a piece of my units/upgrades/buddies, sending them again\n", msg->senderName.c_str());
            yw->CoopSendSettingsPieces();
            yw->_netDriver->FlushBroadcastBuffer();
        }
        else if ( yw->_GameShell->isHost && jMsg->cmd == 1 )
        {
            log_netlog("COOP JIP: %s asks for level %d\n", msg->senderName.c_str(), jMsg->level);
            yw->CoopJipSendLevel(msg->senderName);
        }
    }
    break;

    case UAMSG_COOPROSTER:
    {
        szmsg = sizeof(uamessage_coopRoster);
        uamessage_coopRoster *rMsg = (uamessage_coopRoster *)msg->data;

        if ( yw->_GameShell->isHost || !yw->_isCoop )
            break;

        bool newOne = false;
        for (int p = 0; p < NC_STACK_ypaworld::COOP_MAXPLAYERS; p++)
        {
            std::string n(rMsg->names[p], strnlen(rMsg->names[p], sizeof(rMsg->names[p])));
            if ( n != yw->_coopRoster[p] )
            {
                log_netlog("COOP: player %d is %s\n", p, n.empty() ? "(nobody)" : n.c_str());
                if ( !n.empty() )
                    newOne = true;
            }
            yw->_coopRoster[p] = n;
        }
        if ( newOne ) // COOP4: it does not know where I am (UAMSG_VIEWER only goes on changing unit)
            yw->CoopResendView();
    }
    break;

    case UAMSG_COOPSYNC:
    {
        uamessage_coopHistory *syMsg = (uamessage_coopHistory *)msg->data;
        szmsg = offsetof(uamessage_coopHistory, data) + syMsg->len;

        if ( yw->_GameShell->isHost || !yw->_isCoop )
            break;

        if ( yw_coopPiece(yw->_coopSyncIn, yw->_coopSyncGot, syMsg) )
            yw->CoopSyncCompare(yw->_coopSyncIn);
    }
    break;

    case UAMSG_COOPPING:
    {
        szmsg = sizeof(uamessage_coopPing);
        uamessage_coopPing *pMsg = (uamessage_coopPing *)msg->data;

        if ( !yw->_isCoop || pMsg->level != (uint32_t)yw->_levelInfo.LevelID || yw->_levelInfo.State != TLevelInfo::STATE_PLAYING )
            break;

        yw->CoopPingAdd(pMsg->x, pMsg->z, pMsg->slot, false);
        log_netlog("COOP PING: %s at %.0f,%.0f\n", msg->senderName.c_str(), pMsg->x, pMsg->z);
    }
    break;

    case UAMSG_COOPSECTORS:
    {
        uamessage_coopSectors *seMsg = (uamessage_coopSectors *)msg->data;
        if ( seMsg->w * seMsg->h > COOPSECTORS_MAX )
            break; // (szmsg stays 0: the rest of this packet is dropped)
        szmsg = offsetof(uamessage_coopSectors, owners) + seMsg->w * seMsg->h;

        if ( yw->_GameShell->isHost || !yw->_isCoop )
            break;

        yw->CoopApplySectors(seMsg);
    }
    break;

    case UAMSG_COOPJIPDATA:
    {
        uamessage_coopHistory *jdMsg = (uamessage_coopHistory *)msg->data;
        szmsg = offsetof(uamessage_coopHistory, data) + jdMsg->len;

        if ( yw->_GameShell->isHost || !yw->_coopJipExpect )
            break;

        // the pieces may come in any order (see UAMSG_LOAD)
        if ( jdMsg->total == 0 || jdMsg->len > sizeof(jdMsg->data) || jdMsg->offset > jdMsg->total || jdMsg->len > jdMsg->total - jdMsg->offset )
        {
            log_netlog("COOP JIP: bad level state piece (%d+%d of %d)\n", (int)jdMsg->offset, (int)jdMsg->len, (int)jdMsg->total);
            break;
        }

        if ( yw->_coopJipIn.size() != jdMsg->total )
        {
            int wait = yw->_coopJipLoadWait;
            yw->CoopJipInReset();
            yw->_coopJipLoadWait = wait;
            yw->_coopJipIn.resize(jdMsg->total);
        }

        if ( yw->_coopJipLevel || !yw->_coopJipGot.emplace(jdMsg->offset, jdMsg->len).second )
            break;

        memcpy(yw->_coopJipIn.data() + jdMsg->offset, jdMsg->data, jdMsg->len);
        yw->_coopJipBytes += jdMsg->len;

        if ( yw->_coopJipBytes >= yw->_coopJipIn.size() )
        {
            yw->_coopJipLevel = yw->_coopJipExpect;
            log_netlog("COOP JIP: got the state of level %d (%d bytes in %d pieces)\n", yw->_coopJipLevel, (int)yw->_coopJipIn.size(), (int)yw->_coopJipGot.size());

            yw_coopLoadIfReady(yw);
        }
    }
    break;

    case UAMSG_COOPLOGFILE:
    {
        uamessage_coopHistory *lfMsg = (uamessage_coopHistory *)msg->data;
        szmsg = offsetof(uamessage_coopHistory, data) + lfMsg->len;

        if ( !yw->_GameShell->isHost )
            break;

        NC_STACK_ypaworld::TCoopLogIn &in = yw->_coopLogFileIn[msg->senderName];
        if ( yw_coopPiece(in.Data, in.Got, lfMsg) )
        {
            // the latest one, and the archive by level and date
            TCoopLogHead h;
            std::vector<uint8_t> raw;
            std::string base = yw->CoopLogWho(msg->senderName);
            if ( yw_coopUnpackLog(in.Data, &h, &raw) )
            {
                std::string who = base;
                if ( h.flags & COOPLOG_CRASH )
                    who += "_closing";
                else if ( h.flags & COOPLOG_CUT )
                    who += "_cut";
                if ( h.flags & COOPLOG_LATE )
                    who += "_late";
                std::string arch = yw_coopLogArchiveName(h.level, who.c_str());
                yw_coopWriteFile("env/" + base + "_log.txt", raw);
                yw_coopWriteFile(arch, raw);
                log_netlog("COOP: got %s's log (%d bytes, %d packed) -> %s\n", msg->senderName.c_str(), (int)raw.size(), (int)in.Data.size(), arch.c_str());
            }
            else
                log_netlog("COOP: %s's log came unreadable (%d bytes)\n", msg->senderName.c_str(), (int)in.Data.size());
            yw->_coopLogFileIn.erase(msg->senderName);
        }
    }
    break;

    case UAMSG_COOPSETTINGS:
    {
        uamessage_coopHistory *csMsg = (uamessage_coopHistory *)msg->data;
        szmsg = offsetof(uamessage_coopHistory, data) + csMsg->len;

        yw->_coopSettingsDone = yw_coopPiece(yw->_coopSettingsIn, yw->_coopSettingsGot, csMsg);
        if ( yw->_coopSettingsDone )
        {
            log_netlog("COOP: got the host's units/upgrades/buddies (%d bytes)\n", (int)csMsg->total);
            yw_coopLoadIfReady(yw);
        }
    }
    break;

    case UAMSG_COOPEND:
    {
        szmsg = sizeof(uamessage_coopEnd);
        uamessage_coopEnd *ceMsg = (uamessage_coopEnd *)msg->data;

        // a copilot pressed Exit with the station dead: the host ends the level for everyone (if it is still dead
        // here: the copilot may have seen it a bit earlier)
        if ( ceMsg->state == -2 )
        {
            if ( yw->_coopCampaign && !yw->_coopCopilot && yw->_levelInfo.State != TLevelInfo::STATE_COMPLETED
                 && yw->_levelInfo.State != TLevelInfo::STATE_ABORTED && yw->CoopStationDead() )
            {
                log_netlog("COOP: %s pressed exit with the station dead, the level ends for everyone\n", msg->senderName.c_str());
                yw->CoopRequestEnd(TLevelInfo::STATE_ABORTED, 0);
            }
            else if ( yw->_coopCampaign && !yw->_coopCopilot )
                log_netlog("COOP: %s asks to end the level, ignored (state %d, station dead %d)\n", msg->senderName.c_str(),
                           yw->_levelInfo.State, yw->CoopStationDead() ? 1 : 0);
        }
        else if ( yw->_coopCampaign && !yw->_coopCopilot && ceMsg->state == -1 )
        {
            bool known = false;
            for (const std::string &n : yw->_coopEndAckBy)
                known |= !StriCmp(n, msg->senderName);
            if ( !known )
                yw->_coopEndAckBy.push_back(msg->senderName);
            yw->_coopEndAcked = yw->CoopEndAllAcked();
            log_netlog("COOP: %s confirmed the end of the level (%d so far%s)\n", msg->senderName.c_str(),
                       (int)yw->_coopEndAckBy.size(), yw->_coopEndAcked ? ", all" : "");
        }
        // state -1 is another copilot's confirmation (broadcast to everyone): not an end of level. Taken as one,
        // each copilot confirmed the other's confirmation, back and forth until the level closed (bat4lag 17-11)
        else if ( yw->_coopCampaign && yw->_coopCopilot && ceMsg->state >= 0 && yw->_levelInfo.State != TLevelInfo::STATE_COMPLETED && yw->_levelInfo.State != TLevelInfo::STATE_ABORTED )
        {
            // Confirm, so the station machine can close the session
            uamessage_coopEnd ack;
            ack.msgID = UAMSG_COOPEND;
            ack.owner = yw->_GameShell->netPlayerOwner;
            ack.state = -1;
            yw->NetBroadcastMessage(&ack, sizeof(ack), true);
            yw->_netDriver->FlushBroadcastBuffer();

            log_netlog("COOP: the station ended the level (state %d, gate %d)\n", ceMsg->state, ceMsg->gateID);
            // Applied after the units update: the UI puts the state back to
            // PLAYING every frame while the exit menu is closed.
            yw->_coopEndState = ceMsg->state;
            yw->_coopEndGate = ceMsg->gateID;
            yw->_coopEndFromStation = true;
            yw->CoopClearKills();
            for (int p = 0; p < NC_STACK_ypaworld::COOP_MAXPLAYERS; p++)
            {
                yw->_coopKills[p] = ceMsg->kills[p];
                ceMsg->names[p][31] = 0;
                if ( ceMsg->names[p][0] )
                    yw->_coopNames[p] = ceMsg->names[p];
            }
            for (int k = 0; k < ceMsg->seqLen && k < 2048; k++)
                yw->_coopKillSeq.push_back( (ceMsg->seq[k >> 2] >> ((k & 3) * 2)) & 3 );
            yw->_GameShell->coopRestartLevel = ceMsg->restart; // tell the host once on the map
        }
        else
        {
            log_netlog("COOP: end of level ignored (state %d, my state %d, copilot %d)\n", ceMsg->state, yw->_levelInfo.State, yw->_coopCopilot ? 1 : 0);
        }
    }
    break;

    case UAMSG_COOPTARGETS:
    {
        uamessage_coopTargets *ctMsg = (uamessage_coopTargets *)msg->data;
        szmsg = ctMsg->size;

        yw_coopRecvTargets(yw, ctMsg);
    }
    break;

    case UAMSG_COOPDRIVE:
    {
        szmsg = sizeof(uamessage_coopDrive);

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
            break;

        yw->CoopDriveRecv((uamessage_coopDrive *)msg->data, msg->senderName);
    }
    break;

    case UAMSG_COOPSTATE:
    {
        szmsg = sizeof(uamessage_coopState);
        uamessage_coopState *csMsg = (uamessage_coopState *)msg->data;

        if ( !yw->_coopCopilot || !yw->_userRobo || yw->_userRobo->_bact_type != BACT_TYPES_ROBO )
            break;

        if ( yw->_userRobo->_gid != csMsg->roboID )
            break;

        NC_STACK_yparobo *robo = static_cast<NC_STACK_yparobo *>(yw->_userRobo);
        robo->CoopSetState(csMsg->energyLife, csMsg->energyMove, csMsg->roboState, csMsg->fillMode, csMsg->loadFlags, csMsg->lossFlags);
        robo->setROBO_commCount(csMsg->commCount);
        robo->CoopSetReload(csMsg->reloadPS);
        robo->_coopFlying = csMsg->flying != 0; // (only for the mark on the map)
        robo->_coopFlyTarget = vec3d(csMsg->flyX, 0.0, csMsg->flyZ);
        if ( yw->_coopRoboHitsInit && csMsg->pad != yw->_coopRoboHitsSeen )
            yw->_coopRoboHitTime = yw->_timeStamp;
        yw->_coopRoboHitsSeen = csMsg->pad;
        yw->_coopRoboHitsInit = true;
        if ( csMsg->energyMax > 0 )
        {
            robo->_energy_max = csMsg->energyMax;
            robo->_reload_const = csMsg->reloadConst;
        }
    }
    break;

    default:
        printf("Make me yw_handleNormMsg :  UAMSG_BASE + %d\n", msgID - UAMSG_BASE);
        break;
    }

    return szmsg;
}

// ---------------------------------------------------------------------------
// COOP ("copilot"): two players command the same Resistance station.
// The station owner simulates it; the copilot only mirrors it and sends
// its orders here. Units are referenced by gid (owner in bits 24..31).
// ---------------------------------------------------------------------------

static NC_STACK_ypabact *yw_coopFindByID(NC_STACK_ypaworld *yw, uint32_t id)
{
    if ( !id )
        return NULL;

    // COOP campaign: units placed by the level file have no owner in the id
    if ( yw->_coopCampaign )
    {
        for( NC_STACK_ypabact* &robo : yw->_unitsList )
        {
            if ( robo->_bact_type == BACT_TYPES_ROBO )
            {
                NC_STACK_ypabact *fnd = NetGetBactInTree(robo, id);
                if ( fnd )
                    return fnd;
            }
        }
        return NULL;
    }

    NC_STACK_ypabact *host = yw->yw_getHostByOwner(id >> 24);
    if ( !host )
        return NULL;

    return NetGetBactByID(host, id);
}

static bool yw_coopUsable(NC_STACK_ypabact *bact)
{
    return bact && bact->_status != BACT_STATUS_DEAD && !(bact->_status_flg & (BACT_STFLAG_DEATH1 | BACT_STFLAG_DEATH2));
}

void yw_coopExecOrder(NC_STACK_ypaworld *yw, uamessage_coopOrder *coMsg, const std::string &sender)
{
    if ( !yw->_isCoop || yw->_coopCopilot || !yw->_userRobo || yw->_userRobo->_bact_type != BACT_TYPES_ROBO )
    {
        log_netlog("COOP: order %d from %s ignored, I am not the station owner\n", coMsg->action, sender.c_str());
        return;
    }

    NC_STACK_yparobo *robo = static_cast<NC_STACK_yparobo *>(yw->_userRobo);

    switch ( coMsg->action )
    {
    case uamessage_coopOrder::ACTION_FILLMODE:
        robo->setROBO_fillMode(coMsg->protoID);
        log_netlog("COOP: %s set fill mode %d\n", sender.c_str(), coMsg->protoID);
        return;

    case uamessage_coopOrder::ACTION_AGGRESSION:
    {
        NC_STACK_ypabact *cmdr = yw_coopFindByID(yw, coMsg->selectID);
        if ( yw_coopUsable(cmdr) && cmdr->_owner == robo->_owner )
            cmdr->setBACT_aggression(coMsg->protoID);
        return;
    }

    case uamessage_coopOrder::ACTION_REORG:
    {
        NC_STACK_ypabact *unit = yw_coopFindByID(yw, coMsg->selectID);
        NC_STACK_ypabact *other = yw_coopFindByID(yw, coMsg->targetID);

        if ( !yw_coopUsable(unit) || unit->_owner != robo->_owner || unit->_bact_type == BACT_TYPES_ROBO
             || (coMsg->targetID && (!yw_coopUsable(other) || other->_owner != robo->_owner)) )
        {
            log_netlog("COOP: reorg %d from %s dropped (unit %x, other %x)\n", coMsg->protoID, sender.c_str(), coMsg->selectID, coMsg->targetID);
            return;
        }

        bact_arg109 arg;
        arg.field_0 = coMsg->protoID;
        arg.field_4 = other;
        unit->ReorganizeGroup(&arg);
        log_netlog("COOP: reorg %d from %s (unit %x, other %x)\n", coMsg->protoID, sender.c_str(), coMsg->selectID, coMsg->targetID);
        robo->CoopFlattenSquads();
        return;
    }

    default:
        break;
    }

    update_msg upd;
    upd.gTime = yw->_updateMessage.gTime;
    upd.frameTime = yw->_updateMessage.frameTime;
    upd.user_action = coMsg->action;
    upd.protoID = coMsg->protoID;
    upd.energy = coMsg->energy;
    upd.target_point = coMsg->point;
    upd.selectBact = yw_coopFindByID(yw, coMsg->selectID);
    upd.target_Bact = yw_coopFindByID(yw, coMsg->targetID);

    if ( coMsg->sectX >= 0 && coMsg->sectY >= 0 && coMsg->sectX < yw->_mapSize.x && coMsg->sectY < yw->_mapSize.y )
        upd.target_Sect = &yw->_cells(coMsg->sectX, coMsg->sectY);

    bool ok = true;

    switch ( coMsg->action )
    {
    case World::DOACTION_2:
        ok = yw_coopUsable(upd.selectBact) && upd.selectBact->_owner == robo->_owner
             && (upd.target_Sect || yw_coopUsable(upd.target_Bact));
        break;

    case World::DOACTION_ADD_UNIT2:
    case World::DOACTION_WP_BEGIN:
    case World::DOACTION_WP_ADD:
    case World::DOACTION_WP_CYCLE:
        ok = yw_coopUsable(upd.selectBact) && upd.selectBact->_owner == robo->_owner;
        break;

    case World::DOACTION_6:
    case World::DOACTION_10:
        ok = upd.target_Sect != NULL;
        break;

    case World::DOACTION_ADD_UNIT1:
        break;

    default:
        ok = false;
        break;
    }

    if ( !ok )
    {
        log_netlog("COOP: order %d from %s dropped (select %x, target %x, sector %d,%d)\n", coMsg->action, sender.c_str(), coMsg->selectID, coMsg->targetID, coMsg->sectX, coMsg->sectY);
        return;
    }

    log_netlog("COOP: exec order %d from %s (select %x, target %x, sector %d,%d)\n", coMsg->action, sender.c_str(), coMsg->selectID, coMsg->targetID, coMsg->sectX, coMsg->sectY);

    yw->_coopRemoteOrder = true;
    robo->ExecRemoteUserCommands(&upd);
    yw->_coopRemoteOrder = false;
}

void NC_STACK_ypaworld::CoopSendOrder(const update_msg &upd)
{
    uamessage_coopOrder coMsg;
    coMsg.msgID = UAMSG_COOPORDER;
    coMsg.owner = _GameShell->netPlayerOwner;
    coMsg.action = upd.user_action;
    coMsg.protoID = upd.protoID;
    coMsg.energy = upd.energy;
    coMsg.point = upd.target_point;
    // COOP: the unit pointers are filled only by the orders that use them; in the others (6, 10: build,
    // teleport the station; add unit 1) they keep what an older order left, maybe a unit already dead
    // or of the level before: reading it crashed the copilot teleporting the station (08-11)
    const bool usesUnits = upd.user_action == World::DOACTION_2 || upd.user_action == World::DOACTION_ADD_UNIT2
                           || upd.user_action == World::DOACTION_WP_BEGIN || upd.user_action == World::DOACTION_WP_ADD
                           || upd.user_action == World::DOACTION_WP_CYCLE;
    coMsg.selectID = (usesUnits && upd.selectBact) ? upd.selectBact->_gid : 0;
    coMsg.targetID = (upd.user_action == World::DOACTION_2 && upd.target_Bact) ? upd.target_Bact->_gid : 0;

    if ( upd.target_Sect )
    {
        coMsg.sectX = upd.target_Sect->CellId.x;
        coMsg.sectY = upd.target_Sect->CellId.y;
    }

    NetBroadcastMessage(&coMsg, sizeof(coMsg), true);

    log_netlog("COOP: sent order %d (select %x, target %x, sector %d,%d)\n", coMsg.action, coMsg.selectID, coMsg.targetID, coMsg.sectX, coMsg.sectY);
}

void NC_STACK_ypaworld::CoopSendSimple(int32_t action, uint32_t selectID, int32_t value)
{
    uamessage_coopOrder coMsg;
    coMsg.msgID = UAMSG_COOPORDER;
    coMsg.owner = _GameShell->netPlayerOwner;
    coMsg.action = action;
    coMsg.selectID = selectID;
    coMsg.protoID = value;

    NetBroadcastMessage(&coMsg, sizeof(coMsg), true);
}

void NC_STACK_ypaworld::CoopReorganize(NC_STACK_ypabact *unit, bact_arg109 *arg)
{
    // Applied locally too: the UI code chains several calls and reads the result.
    // The station owner replays them in the same order and its UAMSG_REORDER
    // fixes the copilot tree afterwards.
    if ( _coopCopilot )
    {
        uamessage_coopOrder coMsg;
        coMsg.msgID = UAMSG_COOPORDER;
        coMsg.owner = _GameShell->netPlayerOwner;
        coMsg.action = uamessage_coopOrder::ACTION_REORG;
        coMsg.selectID = unit->_gid;
        coMsg.protoID = arg->field_0;
        coMsg.targetID = arg->field_4 ? arg->field_4->_gid : 0;

        NetBroadcastMessage(&coMsg, sizeof(coMsg), true);
    }

    unit->ReorganizeGroup(arg);

    if ( !_coopCopilot && _isCoop && _userRobo )
        _userRobo->CoopFlattenSquads();
}

// COOP campaign: the level ended but the session goes on; leave it as a lobby
// where the host picks the next level and the copilot says it is ready again.
void NC_STACK_ypaworld::CoopKeepSession()
{
    UserData *usr = _GameShell;

    _netDriver->FlushBroadcastBuffer();

    _isNetGameStarted = false;
    usr->netSelMode = UserData::NETSCREEN_INSESSION;
    usr->netProblem = 0;
    usr->netProblemCountDown = 0;
    usr->problemTimer = 0;
    usr->sentAQ = false;
    usr->noSent = false;
    SPEED_DOWN_NET = 0;

    for (UserData::TNetPlayerData &pl : usr->netPlayers)
    {
        pl.DestroyFlags = 0;
        pl.Ready = false;
    }

    for (UserData::TNetPlayerLobbyData &pl : usr->lobbyPlayers)
    {
        pl.Ready = false;
        pl.IsTrouble = false;
    }

    // The host is ready by itself (as after creating the session); the copilot
    // has to say it again, so the next level does not start behind its back.
    usr->rdyStart = usr->isHost;
    int myIndex = _netDriver->GetMyIndex();
    if ( myIndex >= 0 )
        usr->lobbyPlayers[myIndex].Ready = usr->isHost;

    log_netlog("COOP: level over, back to the lobby (session kept)\n");
}

// COOP 08-11: at the end of every net level, however it ended (won, lost, left, connection gone):
// both keep this level's log in env/logs; the copilot also sends it to the host, or keeps it to send
// at the start of the next level if the host is not there any more
void NC_STACK_ypaworld::CoopArchiveLevelLog()
{
    UserData *usr = _GameShell;
    int level = usr ? usr->netLevelID : 0;
    bool host = usr && usr->isHost;

    std::vector<uint8_t> raw = yw_coopReadLevelLog(_coopLogLevelStart);
    _coopLogLevelStart = yw_coopLogSize();
    if ( raw.empty() )
        return;

    std::string arch = yw_coopLogArchiveName(level, host ? "host" : "copilot");
    yw_coopWriteFile(arch, raw);
    log_netlog("COOP: my log of level %d archived (%d bytes) -> %s\n", level, (int)raw.size(), arch.c_str());

    if ( host )
        return;

    bool connected = _netDriver && _netDriver->GetPlayerCount() > 1 && !_netDriver->ConnectionLost();
    uint32_t flags = _coopBackToLobby ? 0 : COOPLOG_CUT;
    if ( connected )
        CoopSendLogData(yw_coopPackLog(raw, level, flags));
    else
    {
        std::vector<uint8_t> pk = yw_coopPackLog(raw, level, flags | COOPLOG_LATE);
        if ( pk.empty() )
            return;
        if ( FSMgr::FileHandle *f = FSMgr::iDir::openFileAlloc(COOPLOG_PENDING, "ab") )
        {
            uint32_t sz = pk.size();
            f->write(&sz, sizeof(sz));
            f->write(pk.data(), pk.size());
            delete f;
            log_netlog("COOP: host not there, my log waits for the next level (%d bytes packed)\n", (int)pk.size());
        }
    }
}

// Copilot, start of a level: what is waiting (logs of levels cut off, the log of a crash) goes to the host
void NC_STACK_ypaworld::CoopSendPendingLogs()
{
    std::vector<uint8_t> all = yw_coopReadLog(SIZE_MAX, COOPLOG_PENDING);
    size_t off = 0;
    int n = 0;
    while ( off + 4 <= all.size() )
    {
        uint32_t sz;
        memcpy(&sz, all.data() + off, 4);
        off += 4;
        if ( sz > all.size() - off )
            break;
        CoopSendLogData(std::vector<uint8_t>(all.begin() + off, all.begin() + off + sz));
        off += sz;
        n++;
    }
    if ( !all.empty() )
    {
        FSMgr::iDir::deleteFile(COOPLOG_PENDING);
        log_netlog("COOP: sent %d logs that were waiting\n", n);
    }

    // the log of a run that crashed (log.cpp)
    std::vector<uint8_t> crash = yw_coopReadLog(COOPLOG_MAX, "env/ypa_crash_pending.txt");
    if ( !crash.empty() )
    {
        CoopSendLogData(yw_coopPackLog(crash, 0, COOPLOG_CRASH | COOPLOG_LATE));
        if ( FSMgr::FileHandle *pend = FSMgr::iDir::openFileAlloc("env/ypa_crash_pending.txt", "wb") )
            delete pend;
    }
}

// COOP: the copilot sends a packed log (yw_coopPackLog) to the station owner, who keeps it as
// env/logs/<date>_levelNN_copilot*.txt and env/copilot_log.txt: no need to ask the other player for it
void NC_STACK_ypaworld::CoopSendLogData(const std::vector<uint8_t> &data)
{
    if ( data.empty() )
        return;

    static uamessage_coopHistory lfMsg;
    size_t off = 0;
    do
    {
        lfMsg.msgID = UAMSG_COOPLOGFILE;
        lfMsg.owner = _GameShell->netPlayerOwner;
        lfMsg.total = data.size();
        lfMsg.offset = off;
        lfMsg.len = std::min(data.size() - off, sizeof(lfMsg.data));
        memcpy(lfMsg.data, data.data() + off, lfMsg.len);

        NetBroadcastMessage(&lfMsg, offsetof(uamessage_coopHistory, data) + lfMsg.len, true);
        off += lfMsg.len;
    }
    while ( off < data.size() );

    _netDriver->FlushBroadcastBuffer();
    log_netlog("COOP: sent a log to the station (%d bytes packed)\n", (int)data.size());
}

// ---- COOP (08-11): network diagnosis --------------------------------------------------------------
// Every 30 s of a net level, one NETSTAT line (netdiag.cpp). Every 60 s the host sends the copilot what it
// has (live units with owner, type and parent; buildings; sectors per owner) and the copilot writes one
// DESYNC line if its own differs. Guaranteed and in order, so the copilot has applied everything the host
// sent before it: what still differs is a real difference (or something the host had not told yet: a
// difference marked * was there in the previous check too).
static const uint32_t COOPSYNC_MAGIC = 0x434E5953; // "SYNC"
static const uint32_t COOPSYNC_PERIOD = 60000;

namespace
{
struct SyncW
{
    std::vector<uint8_t> d;
    void u8(uint32_t v) { d.push_back(v & 0xFF); }
    void u16(uint32_t v) { u8(v); u8(v >> 8); }
    void u32(uint32_t v) { u16(v); u16(v >> 16); }
};

struct SyncR
{
    const std::vector<uint8_t> &d;
    size_t p = 0;
    bool bad = false;
    explicit SyncR(const std::vector<uint8_t> &dd) : d(dd) {}
    uint32_t u8() { if ( p >= d.size() ) { bad = true; return 0; } return d[p++]; }
    uint32_t u16() { uint32_t a = u8(); return a | (u8() << 8); }
    uint32_t u32() { uint32_t a = u16(); return a | (u16() << 16); }
};

struct SyncUnit { int owner, type; uint32_t parent; };
struct SyncBuild { int purpose, type, owner; };

struct SyncData
{
    int level = 0;
    uint32_t time = 0;
    int sectors[8] = {0};
    std::map<uint32_t, SyncBuild> builds; // key y << 16 | x
    std::map<uint32_t, SyncUnit> units;
};

bool SyncParse(const std::vector<uint8_t> &d, SyncData &out)
{
    SyncR r(d);
    if ( r.u32() != COOPSYNC_MAGIC )
        return false;
    out.level = (int32_t)r.u32();
    out.time = r.u32();
    for ( int i = 0; i < 8; i++ )
        out.sectors[i] = r.u32();
    uint32_t nb = r.u32();
    for ( uint32_t i = 0; i < nb && !r.bad; i++ )
    {
        uint32_t x = r.u16(), y = r.u16();
        SyncBuild b;
        b.purpose = r.u8();
        b.type = r.u16();
        b.owner = r.u8();
        out.builds[y << 16 | x] = b;
    }
    uint32_t nu = r.u32();
    for ( uint32_t i = 0; i < nu && !r.bad; i++ )
    {
        uint32_t gid = r.u32();
        SyncUnit u;
        u.owner = r.u8();
        u.type = r.u8();
        u.parent = r.u32();
        out.units[gid] = u;
    }
    return !r.bad;
}
}

std::vector<uint8_t> NC_STACK_ypaworld::CoopSyncSummary()
{
    SyncW w;
    w.u32(COOPSYNC_MAGIC);
    w.u32(_levelInfo.LevelID);
    w.u32(_timeStamp);

    int sectors[8] = {0};
    for ( int sy = 0; sy < _mapSize.y; sy++ )
        for ( int sx = 0; sx < _mapSize.x; sx++ )
            sectors[ _cells(sx, sy).owner & 7 ]++;
    for ( int i = 0; i < 8; i++ )
        w.u32(sectors[i]);

    SyncW b;
    int nb = 0;
    for ( int sy = 0; sy < _mapSize.y; sy++ )
        for ( int sx = 0; sx < _mapSize.x; sx++ )
        {
            const cellArea &c = _cells(sx, sy);
            // a tech upgrade already taken is an ordinary sector in coop (and a copilot that came in late
            // loads it as PT_NONE); while a building goes up, type_id is each machine's own animation step
            if ( c.PurposeType == cellArea::PT_NONE || c.PurposeType == cellArea::PT_TECHDEACTIVE )
                continue;
            b.u16(sx); b.u16(sy); b.u8(c.PurposeType);
            b.u16(c.PurposeType == cellArea::PT_CONSTRUCTING ? 0 : c.type_id); b.u8(c.owner);
            nb++;
        }
    w.u32(nb);
    w.d.insert(w.d.end(), b.d.begin(), b.d.end());

    SyncW u;
    int nu = 0;
    std::map<uint32_t, NC_STACK_ypabact *> seen; // (18-11) the same gid twice: a dead one and a living copy
    std::function<void(NC_STACK_ypabact *)> add = [&](NC_STACK_ypabact *bct)
    {
        {
            auto ins = seen.emplace(bct->_gid, bct);
            if ( !ins.second && ins.first->second != bct )
            {
                NC_STACK_ypabact *o = ins.first->second;
                log_netlog("COOP SYNC: gid %x twice: type %d/%d status %d/%d parent %x/%x\n", bct->_gid, o->_bact_type, bct->_bact_type,
                           o->_status, bct->_status, o->_parent ? o->_parent->_gid : 0, bct->_parent ? bct->_parent->_gid : 0);
            }
        }
        if ( bct->_status != BACT_STATUS_DEAD )
        {
            u.u32(bct->_gid); u.u8(bct->_owner); u.u8(bct->_bact_type); u.u32(bct->_parent ? bct->_parent->_gid : 0);
            nu++;
        }
        for ( NC_STACK_ypabact *k : bct->GetKidList() )
            add(k);
    };
    for ( NC_STACK_ypabact *bct : _unitsList )
        add(bct);
    // test: UA_TESTDESYNC=1 on the copilot, a unit that only it has (to see the DESYNC line)
    static const bool testDesync = SDL_getenv("UA_TESTDESYNC") != NULL;
    if ( testDesync && _coopCopilot )
    {
        u.u32(0x7FFFFFF0); u.u8(1); u.u8(1); u.u32(0);
        nu++;
    }
    w.u32(nu);
    w.d.insert(w.d.end(), u.d.begin(), u.d.end());
    return w.d;
}

void NC_STACK_ypaworld::CoopSyncCompare(const std::vector<uint8_t> &hostData)
{
    SyncData h, m;
    if ( !SyncParse(hostData, h) )
    {
        log_netlog("COOP SYNC: bad summary from the host (%d bytes)\n", (int)hostData.size());
        return;
    }

    if ( !_userRobo || _levelInfo.State != TLevelInfo::STATE_PLAYING || h.level != _levelInfo.LevelID )
        return; // (still loading or joining, or another level)

    // it came late (after a cut): what died or was born meanwhile would show as a difference
    if ( std::abs((int)_timeStamp - (int)h.time) > 3000 )
    {
        log_netlog("COOP SYNC: the host's summary came %d s late, not compared\n", ((int)_timeStamp - (int)h.time) / 1000);
        return;
    }

    SyncParse(CoopSyncSummary(), m);

    std::set<uint32_t> bad; // units by gid, buildings by 0x80000000 | key, sectors by 0xC0000000 | owner
    auto mark = [&](uint32_t key) -> const char * { bad.insert(key); return _coopSyncPrevBad.count(key) ? "*" : ""; };

    std::string missing, extra, changed, builds, sectors;
    int nMissing = 0, nExtra = 0, nChanged = 0, nBuilds = 0;
    const int SHOW = 6;

    for ( const auto &p : h.units )
    {
        auto it = m.units.find(p.first);
        if ( it == m.units.end() )
        {
            const char *star = mark(p.first);
            if ( nMissing++ < SHOW )
                missing += fmt::sprintf(" %x%s:%d:%d", p.first, star, p.second.owner, p.second.type);
        }
        else if ( it->second.owner != p.second.owner || it->second.type != p.second.type || it->second.parent != p.second.parent )
        {
            const char *star = mark(p.first);
            if ( nChanged++ < SHOW )
                changed += fmt::sprintf(" %x%s host %d:%d<%x me %d:%d<%x", p.first, star, p.second.owner, p.second.type, p.second.parent,
                                        it->second.owner, it->second.type, it->second.parent);
        }
    }
    for ( const auto &p : m.units )
        if ( !h.units.count(p.first) )
        {
            const char *star = mark(p.first);
            if ( nExtra++ < SHOW )
            {
                extra += fmt::sprintf(" %x%s:%d:%d", p.first, star, p.second.owner, p.second.type);
                // (18-11) guns the copilot got the death of still show here: their state now
                if ( NC_STACK_ypabact *x = CoopFindUnit(p.first) )
                    log_netlog("COOP SYNC: extra %x status %d flags %x energy %d parent %x\n", x->_gid, x->_status, x->_status_flg, x->_energy,
                               x->_parent ? x->_parent->_gid : 0);
            }
        }

    std::set<uint32_t> bkeys;
    for ( const auto &p : h.builds ) bkeys.insert(p.first);
    for ( const auto &p : m.builds ) bkeys.insert(p.first);
    for ( uint32_t k : bkeys )
    {
        auto a = h.builds.find(k), b = m.builds.find(k);
        bool same = a != h.builds.end() && b != m.builds.end() && a->second.purpose == b->second.purpose &&
                    a->second.type == b->second.type && a->second.owner == b->second.owner;
        if ( same )
            continue;
        const char *star = mark(0x80000000 | k);
        if ( nBuilds++ >= SHOW )
            continue;
        std::string hs = a != h.builds.end() ? fmt::sprintf("%d:%d:%d", a->second.purpose, a->second.type, a->second.owner) : std::string("-");
        std::string ms = b != m.builds.end() ? fmt::sprintf("%d:%d:%d", b->second.purpose, b->second.type, b->second.owner) : std::string("-");
        builds += fmt::sprintf(" %d,%d%s host %s me %s", k & 0xFFFF, k >> 16, star, hs.c_str(), ms.c_str());
    }

    for ( int i = 0; i < 8; i++ )
        if ( h.sectors[i] != m.sectors[i] )
            sectors += fmt::sprintf(" %d%s:%d/%d", i, mark(0xC0000000 | i), h.sectors[i], m.sectors[i]);

    _coopSyncPrevBad = bad;
    NetDiag::SyncChecked(bad.empty());
    if ( bad.empty() )
        return;

    // units gid:owner:type (parent after <); buildings x,y purpose:type:owner; sectors owner:host/me; * = also last time
    ypa_log_out("DESYNC level %d host %ds me %ds, units host %d me %d | missing %d%s | extra %d%s | differ %d%s | buildings %d%s | sectors%s\n",
                h.level, (int)(h.time / 1000), (int)(_timeStamp / 1000), (int)h.units.size(), (int)m.units.size(),
                nMissing, missing.c_str(), nExtra, extra.c_str(), nChanged, changed.c_str(), nBuilds, builds.c_str(),
                sectors.empty() ? " =" : sectors.c_str());
}

static const uint32_t COOPSECTORS_PERIOD = 4000;

void NC_STACK_ypaworld::CoopSendSectors()
{
    const uint32_t now = SDL_GetTicks();
    if ( !_coopSectorsNext )
        _coopSectorsNext = now + COOPSECTORS_PERIOD;
    if ( now < _coopSectorsNext )
        return;
    _coopSectorsNext = now + COOPSECTORS_PERIOD;

    if ( _mapSize.x <= 0 || _mapSize.y <= 0 || _mapSize.x * _mapSize.y > COOPSECTORS_MAX )
        return;

    static uamessage_coopSectors m;
    m.msgID = UAMSG_COOPSECTORS;
    m.owner = _GameShell->netPlayerOwner;
    m.level = _levelInfo.LevelID;
    m.w = _mapSize.x;
    m.h = _mapSize.y;
    for ( int sy = 0; sy < _mapSize.y; sy++ )
        for ( int sx = 0; sx < _mapSize.x; sx++ )
            m.owners[sy * m.w + sx] = _cells(sx, sy).owner;
    NetBroadcastMessage(&m, offsetof(uamessage_coopSectors, owners) + m.w * m.h, false);
}

// Copilot: a sector goes to the host's owner only when it differs in two maps in a row (4 s apart), so a
// change of mine still on its way to the host is not undone
void NC_STACK_ypaworld::CoopApplySectors(const uamessage_coopSectors *m)
{
    if ( !_userRobo || _levelInfo.State != TLevelInfo::STATE_PLAYING || (int)m->level != _levelInfo.LevelID ||
         m->w != _mapSize.x || m->h != _mapSize.y )
        return;

    std::map<int, uint8_t> bad;
    std::string fixed;
    int nFixed = 0;
    for ( int sy = 0; sy < _mapSize.y; sy++ )
        for ( int sx = 0; sx < _mapSize.x; sx++ )
        {
            const int i = sy * m->w + sx;
            cellArea &c = _cells(sx, sy);
            const uint8_t ho = m->owners[i];
            if ( c.owner == ho || ho >= World::FRACTION_MAXCOUNT )
                continue;
            auto prev = _coopSectorsPrevBad.find(i);
            if ( prev != _coopSectorsPrevBad.end() && prev->second == ho )
            {
                if ( nFixed < 8 )
                    fixed += fmt::sprintf(" %d,%d:%d->%d", sx, sy, (int)c.owner, (int)ho);
                nFixed++;
                CellSetNewOwner(&c, NULL, ho);
            }
            else
                bad[i] = ho;
        }
    _coopSectorsPrevBad.swap(bad);
    if ( nFixed )
        log_netlog("COOP SECTORS: %d sector(s) to the host's owner:%s at %ds\n", nFixed, fixed.c_str(), _timeStamp / 1000);
}

void NC_STACK_ypaworld::CoopPing(float x, float z)
{
    if ( !_isCoop || !_isNetGame || !_netDriver || _levelInfo.State != TLevelInfo::STATE_PLAYING )
        return;
    static uint32_t last = 0;
    const uint32_t now = SDL_GetTicks();
    if ( now - last < 700 ) // no flood
        return;
    last = now;

    const int slot = std::max(0, CoopMySlot());
    CoopPingAdd(x, z, slot, true);

    uamessage_coopPing m;
    m.msgID = UAMSG_COOPPING;
    m.owner = _userRobo ? _userRobo->_owner : 0;
    m.x = x;
    m.z = z;
    m.slot = slot;
    m.level = _levelInfo.LevelID;
    NetBroadcastMessage(&m, sizeof(m), true);
    log_netlog("COOP PING: mine at %.0f,%.0f (sector %d,%d)\n", x, z, (int)(x / World::CVSectorLength), (int)(-z / World::CVSectorLength));
}

void NC_STACK_ypaworld::CoopPingAdd(float x, float z, int slot, bool mine)
{
    if ( _coopPings.size() >= 8 )
        _coopPings.erase(_coopPings.begin());
    TCoopPing p;
    p.x = x;
    p.z = z;
    p.slot = slot & 3;
    p.at = SDL_GetTicks();
    _coopPings.push_back(p);
    SFXEngine::SFXe.startSound(&_GameShell->samples1_info, World::SOUND_ID_ATTEN);
    (void)mine;
}

void NC_STACK_ypaworld::CoopPingTick()
{
    const uint32_t now = SDL_GetTicks();
    if ( _levelInfo.State != TLevelInfo::STATE_PLAYING )
        _coopPings.clear();
    while ( !_coopPings.empty() && now - _coopPings.front().at > COOP_PING_MS )
        _coopPings.erase(_coopPings.begin());

    // UA_TESTPING=<ms>: a ping next to my station at that time of the level and every 4 s after (tests);
    // <ms>,once: only that one (screenshots: 09-12); <ms>,full: drawn at its full size (yw_game_ui.cpp)
    static const char *tp = SDL_getenv("UA_TESTPING");
    static const bool tpOnce = tp && strstr(tp, "once");
    if ( tp && _userRobo && _levelInfo.State == TLevelInfo::STATE_PLAYING )
    {
        // counted from the first frame it sees, as UA_TESTSHOTAT (09-12: the level clock could already be ~80 s on
        // and the ping was long gone at the screenshot)
        static uint32_t next = 0, base = 0;
        if ( !base )
            base = _timeStamp ? _timeStamp : 1;
        const uint32_t t = _timeStamp - base;
        if ( !next )
            next = atoi(tp);
        if ( t > next )
        {
            next = tpOnce ? UINT32_MAX : t + 4000;
            CoopPing(_userRobo->_position.x + 1200.0, _userRobo->_position.z - 1200.0);
        }
    }
}

void NC_STACK_ypaworld::CoopNetDiag()
{
    CoopPingTick();

    const bool playing = _netDriver && _userRobo && _levelInfo.State == TLevelInfo::STATE_PLAYING && !_gamePaused;
    if ( !playing )
        NetDiag::VhclGapReset();
    NetDiag::Tick(playing, _GameShell->isHost);

    if ( !playing || !_isCoop || _coopCopilot || !_GameShell->isHost )
    {
        _coopSyncNext = 0;
        _coopSectorsNext = 0;
        return;
    }

    CoopRosterTick();
    CoopSendSectors();

    const uint32_t now = SDL_GetTicks();
    if ( !_coopSyncNext )
        _coopSyncNext = now + COOPSYNC_PERIOD;
    if ( now < _coopSyncNext )
        return;
    _coopSyncNext = now + COOPSYNC_PERIOD;

    std::vector<uint8_t> data = CoopSyncSummary();
    static uamessage_coopHistory syMsg;
    size_t off = 0;
    do
    {
        syMsg.msgID = UAMSG_COOPSYNC;
        syMsg.owner = _GameShell->netPlayerOwner;
        syMsg.total = data.size();
        syMsg.offset = off;
        syMsg.len = std::min(data.size() - off, sizeof(syMsg.data));
        memcpy(syMsg.data, data.data() + off, syMsg.len);
        NetBroadcastMessage(&syMsg, offsetof(uamessage_coopHistory, data) + syMsg.len, true);
        off += syMsg.len;
    }
    while ( off < data.size() );
    NetDiag::SyncSent();
}

// COOP campaign: the copilot plays with the host's progress (enabled units,
// upgrades) and the host's buddies, so both create the same level. The host
// writes them like settings.tmp and sends the file before UAMSG_LOAD.
void NC_STACK_ypaworld::CoopSendSettings()
{
    if ( !SaveSettings(_GameShell, "coopsend.tmp", World::SDF_PROTO | World::SDF_BUDDY) )
    {
        log_netlog("COOP: could not write the settings for the copilot\n");
        return;
    }

    std::vector<uint8_t> data;
    FSMgr::FileHandle *fil = uaOpenFileAlloc("save:coopsend.tmp", "rb");
    if ( fil )
    {
        uint8_t buf[4096];
        size_t rd;
        while ( (rd = fil->read(buf, sizeof(buf))) > 0 )
            data.insert(data.end(), buf, buf + rd);
        delete fil;
    }
    // the beam gate capacity is in the profile block (with stats the copilot must keep): as a comment
    // line, the parser skips it; CoopApplySettings reads it
    const std::string beam = fmt::sprintf("; coop_beamenergy = %d\n", _beamEnergyCapacity);
    data.insert(data.end(), beam.begin(), beam.end());

    // COOP 24-11: a level already won starts from my .fin, as in one player (it was always from zero). It goes
    // last, after a marker line: the copilot cuts it off before parsing the settings (CoopTakeFinFromSettings)
    _coopFinText.clear();
    _coopFinLevel = 0;
    const int lvl = _GameShell->netLevelID;
    if ( lvl > 0 && lvl < (int)_globalMapRegions.MapRegions.size() && _globalMapRegions.MapRegions[lvl].Status == TMapRegionInfo::STATUS_COMPLETED )
    {
        const std::string finName = fmt::sprintf("save:%s/%d.fin", _GameShell->UserName, lvl);
        std::string fin;
        if ( FSMgr::FileHandle *ff = uaOpenFileAlloc(finName, "rb") )
        {
            char buf[4096];
            size_t rd;
            while ( (rd = ff->read(buf, sizeof(buf))) > 0 )
                fin.append(buf, rd);
            delete ff;
        }

        // as in one player, a .fin without the player's station is not used (the level starts anew)
        if ( fin.empty() )
            log_netlog("COOP FIN: level %d won but no %s, it starts anew\n", lvl, finName.c_str());
        else if ( fin.find("is_user_robo   = yes") == std::string::npos )
            log_netlog("COOP FIN: %s has no station of the player (%d bytes), the level starts anew\n", finName.c_str(), (int)fin.size());
        else
        {
            // nobody is "in" a unit at the start (each one takes the station after loading), as in a join
            auto replaceAll = [&fin](const std::string &a, const std::string &b)
            {
                for ( size_t pos = fin.find(a); pos != std::string::npos; pos = fin.find(a, pos + b.size()) )
                    fin.replace(pos, a.size(), b);
            };
            replaceAll("viewer         = yes", "viewer         = no");
            replaceAll("user           = yes", "user           = no");

            _coopFinText = fin;
            _coopFinLevel = lvl;
            const std::string mark = fmt::sprintf("\n; coop_fin = %d\n", lvl);
            data.insert(data.end(), mark.begin(), mark.end());
            data.insert(data.end(), fin.begin(), fin.end());
            log_netlog("COOP FIN: level %d won before, it starts from %s (%d bytes, sent with the settings)\n", lvl, finName.c_str(), (int)fin.size());
        }
    }

    _coopSettingsSent = data;
    CoopSendSettingsPieces();
}

void NC_STACK_ypaworld::CoopSendSettingsPieces()
{
    const std::vector<uint8_t> &data = _coopSettingsSent;
    if ( data.empty() )
        return;

    static uamessage_coopHistory csMsg; // same layout: pieces of a byte stream
    size_t off = 0;
    do
    {
        csMsg.msgID = UAMSG_COOPSETTINGS;
        csMsg.owner = _GameShell->netPlayerOwner;
        csMsg.total = data.size();
        csMsg.offset = off;
        csMsg.len = std::min(data.size() - off, sizeof(csMsg.data));
        if ( csMsg.len )
            memcpy(csMsg.data, data.data() + off, csMsg.len);

        NetBroadcastMessage(&csMsg, offsetof(uamessage_coopHistory, data) + csMsg.len, true);
        off += csMsg.len;
    }
    while ( off < data.size() );

    log_netlog("COOP: sent my units/upgrades/buddies to the copilot (%d bytes)\n", (int)data.size());
}

// Copilot: the host's .fin (a level already won) comes at the end of the settings, after "; coop_fin = <level>"
void NC_STACK_ypaworld::CoopTakeFinFromSettings()
{
    _coopFinText.clear();
    _coopFinLevel = 0;
    if ( !_coopSettingsDone )
        return;

    static const char mark[] = "\n; coop_fin = ";
    auto it = std::search(_coopSettingsIn.begin(), _coopSettingsIn.end(), mark, mark + sizeof(mark) - 1);
    if ( it == _coopSettingsIn.end() )
        return;

    const std::string tail(it + sizeof(mark) - 1, _coopSettingsIn.end());
    _coopFinLevel = atoi(tail.c_str());
    size_t nl = tail.find('\n');
    if ( nl != std::string::npos )
        _coopFinText = tail.substr(nl + 1);
    _coopSettingsIn.erase(it, _coopSettingsIn.end());

    if ( _coopFinText.empty() )
        _coopFinLevel = 0;
}

bool NC_STACK_ypaworld::CoopApplySettings()
{
    if ( !_coopSettingsDone )
    {
        log_netlog("COOP: no settings from the host, the copilot uses its own units\n");
        return false;
    }

    FSMgr::FileHandle *fil = uaOpenFileAlloc("save:cooprecv.tmp", "wb");
    if ( !fil )
        return false;
    fil->write(_coopSettingsIn.data(), _coopSettingsIn.size());
    delete fil;

    _levelInfo.Buddies.clear();
    bool ok = ParseSettingsFile("save:cooprecv.tmp", World::SDF_PROTO | World::SDF_BUDDY);

    // the host's beam gate capacity ("how many fit" over the gate); mine is given back in DeleteLevel
    const std::string in(_coopSettingsIn.begin(), _coopSettingsIn.end());
    size_t at = in.find("; coop_beamenergy = ");
    if ( at != std::string::npos )
    {
        int beam = atoi(in.c_str() + at + 20);
        if ( beam > 0 )
        {
            if ( _coopOwnBeamEnergy < 0 )
                _coopOwnBeamEnergy = _beamEnergyCapacity;
            log_netlog("COOP: beam gate capacity %d from the host (mine %d)\n", beam, _coopOwnBeamEnergy);
            _beamEnergyCapacity = beam;
        }
    }

    _coopSettingsDone = false;

    log_netlog("COOP: host's units/upgrades/buddies applied (%d buddies) %s\n", (int)_levelInfo.Buddies.size(), ok ? "ok" : "FAILED");
    return ok;
}

void NC_STACK_ypaworld::CoopSendHistory()
{
    if ( _historyLastIsTimeStamp ) // as SaveGame does: keep the last frame time
    {
        _history.Write( _historyLastFrame.MakeByteArray() );
        _historyLastIsTimeStamp = false;
    }

    auto reader = _history.GetReader();
    size_t total = reader.Size();

    static uamessage_coopHistory chMsg;
    size_t off = 0;
    do
    {
        chMsg.msgID = UAMSG_COOPHISTORY;
        chMsg.owner = _GameShell->netPlayerOwner;
        chMsg.total = total;
        chMsg.offset = off;
        chMsg.len = reader.Read(chMsg.data, std::min(total - off, sizeof(chMsg.data)));

        NetBroadcastMessage(&chMsg, offsetof(uamessage_coopHistory, data) + chMsg.len, true);
        off += chMsg.len;
    }
    while ( off < total && chMsg.len > 0 );

    log_netlog("COOP: sent the level history (%d bytes)\n", (int)total);
}

bool NC_STACK_ypaworld::CoopRequestEnd(int state, int gate)
{
    if ( !_isNetGame || !_coopCampaign || _coopCopilot || !_netDriver )
        return false;

    if ( !_coopEndSent )
    {
        _coopEndSent = true;
        _coopEndAcked = false;
        _coopEndAckBy.clear();
        _coopEndState = state;
        _coopEndGate = gate;
        _coopEndTime = _timeStamp;

        CoopSendHistory(); // before the end, same channel: it arrives first

        uamessage_coopEnd ceMsg;
        ceMsg.msgID = UAMSG_COOPEND;
        ceMsg.owner = _GameShell->netPlayerOwner;
        ceMsg.state = state;
        ceMsg.gateID = gate;
        CoopPackKillSeq(&ceMsg);
        ceMsg.restart = _GameShell->coopRestartLevel;

        NetBroadcastMessage(&ceMsg, sizeof(ceMsg), true);
        _netDriver->FlushBroadcastBuffer();

        log_netlog("COOP: level ends (state %d, restart %d), waiting for the copilot\n", state, ceMsg.restart);
    }

    return true; // applied in the main loop once the copilot confirmed
}

// Restart in the Esc menu. COOP campaign: both go back to the map and the level starts again from there
void NC_STACK_ypaworld::CoopHostRestart()
{
    // COOP 24-11: the end of the level already went to the copilots without the restart (a copilot pressed Exit
    // with the station dead just before): they would never say they are on the map for it and the host would
    // keep the restart pending. Everyone goes to the map anyway; the level can be chosen there again
    if ( _coopEndSent && !_GameShell->coopRestartLevel )
    {
        log_netlog("COOP: restart ignored, the level is already ending (state %d)\n", _coopEndState);
        return;
    }

    _GameShell->coopRestartLevel = _levelInfo.LevelID;
    if ( !CoopRequestEnd(TLevelInfo::STATE_ABORTED, 0) )
    {
        _GameShell->coopRestartLevel = 0;
        _levelInfo.State = TLevelInfo::STATE_RESTART;
    }
}

// COOP: the shared station is gone (destroyed, falling or its plasma): the mission is lost
bool NC_STACK_ypaworld::CoopStationDead()
{
    for ( NC_STACK_ypabact *unit : _unitsList )
    {
        if ( unit->_bact_type == BACT_TYPES_ROBO && unit->_owner == _coopStationOwner
             && unit->_status != BACT_STATUS_DEAD && !(unit->_status_flg & (BACT_STFLAG_DEATH1 | BACT_STFLAG_DEATH2)) )
            return false;
    }
    return true;
}

// COOP campaign, copilot, Exit with the station dead: the host ends the level for everyone (all to the shared
// map), as if it had pressed Exit. With the station alive the copilot still leaves the session alone.
bool NC_STACK_ypaworld::CoopCopilotAskEnd()
{
    if ( !_isNetGame || !_coopCampaign || !_coopCopilot || !_netDriver || !CoopStationDead() )
        return false;

    uamessage_coopEnd ceMsg;
    ceMsg.msgID = UAMSG_COOPEND;
    ceMsg.owner = _GameShell->netPlayerOwner;
    ceMsg.state = -2; // a copilot asks for the end
    ceMsg.gateID = 0;
    ceMsg.restart = 0;
    NetBroadcastMessage(&ceMsg, sizeof(ceMsg), true);
    _netDriver->FlushBroadcastBuffer();
    log_netlog("COOP: exit with the station dead, I ask the host to end the level for everyone\n");
    return true;
}

void NC_STACK_ypaworld::CoopSendEnd()
{
    if ( !_isNetGame || !_coopCampaign || _coopCopilot || !_netDriver || _coopEndSent )
        return;

    if ( _levelInfo.State != TLevelInfo::STATE_COMPLETED && _levelInfo.State != TLevelInfo::STATE_ABORTED )
        return;

    _coopEndSent = true;

    uamessage_coopEnd ceMsg;
    ceMsg.msgID = UAMSG_COOPEND;
    ceMsg.owner = _GameShell->netPlayerOwner;
    ceMsg.state = _levelInfo.State;
    ceMsg.gateID = _levelInfo.GateCompleteID;
    CoopPackKillSeq(&ceMsg);

    NetBroadcastMessage(&ceMsg, sizeof(ceMsg), true);
    _netDriver->FlushBroadcastBuffer();

    log_netlog("COOP: level ended (state %d), told the copilot\n", _levelInfo.State);
}

// Station machine: every other player of the session confirmed the end of the level
// (a copilot that left is no longer a player and is not waited for)
// COOP4: the copilots that said READY TO PLAY for this level, by name (they share netPlayers[0])
void NC_STACK_ypaworld::CoopReadySet(const std::string &name)
{
    for (const std::string &n : _coopReadyBy)
    {
        if ( !StriCmp(n, name) )
            return;
    }
    _coopReadyBy.push_back(name);
}

bool NC_STACK_ypaworld::CoopAllReady() const
{
    if ( !_netDriver )
        return true;

    for (uint32_t i = 0; i < _netDriver->GetPlayerCount(); i++)
    {
        TDPPlayerData pd;
        if ( !_netDriver->GetPlayerData(i, &pd) || (pd.flags & TDPPlayerData::NPD_ITSME) )
            continue;

        bool rdy = false;
        for (const std::string &n : _coopReadyBy)
            rdy |= !StriCmp(n, pd.name);
        if ( !rdy )
            return false;
    }
    return true;
}

bool NC_STACK_ypaworld::CoopEndAllAcked() const
{
    if ( !_netDriver )
        return true;

    for (uint32_t i = 0; i < _netDriver->GetPlayerCount(); i++)
    {
        TDPPlayerData pd;
        if ( !_netDriver->GetPlayerData(i, &pd) || (pd.flags & TDPPlayerData::NPD_ITSME) )
            continue;

        bool acked = false;
        for (const std::string &n : _coopEndAckBy)
            acked |= !StriCmp(n, pd.name);
        if ( !acked )
            return false;
    }
    return true;
}

// Names for the debriefing. Station machine: itself and the copilots by slot (a copilot
// that never asked for a unit has no slot: the first one falls back to the session name).
// Copilot: the names came with the end of the level; if not, the two of the session.
void NC_STACK_ypaworld::CoopFillNames()
{
    if ( !_isNetGame )
        return;

    if ( !_coopCopilot )
    {
        _coopNames[0] = _GameShell->netPlayers[_coopStationOwner].Name;
        for (int p = 1; p < COOP_MAXPLAYERS; p++)
            if ( !_coopPlayers[p].Name.empty() )
                _coopNames[p] = _coopPlayers[p].Name;
    }
    else if ( _coopNames[0].empty() )
        _coopNames[0] = _GameShell->netPlayers[_coopStationOwner].Name;

    if ( _coopNames[1].empty() )
        _coopNames[1] = _GameShell->netPlayers[0].Name;
}

void NC_STACK_ypaworld::CoopPackKillSeq(uamessage_coopEnd *m)
{
    // with the kills, the names of the players (the copilots do not know each other's)
    CoopFillNames();
    for (int p = 0; p < COOP_MAXPLAYERS; p++)
    {
        m->kills[p] = _coopKills[p];
        strncpy(m->names[p], _coopNames[p].c_str(), 31);
    }

    size_t n = std::min(_coopKillSeq.size(), (size_t)2048);
    m->seqLen = n;
    for (size_t k = 0; k < n; k++)
        m->seq[k >> 2] |= (_coopKillSeq[k] & 3) << ((k & 3) * 2);
}

void NC_STACK_ypaworld::CoopSendPause(bool paused)
{
    uamessage_coopPause cpMsg;
    cpMsg.msgID = UAMSG_COOPPAUSE;
    cpMsg.owner = _GameShell->netPlayerOwner;
    cpMsg.paused = paused ? 1 : 0;

    NetBroadcastMessage(&cpMsg, sizeof(cpMsg), true);
    _netDriver->FlushBroadcastBuffer(); // the normal flush does not run while paused

    log_netlog("COOP: I %s the game\n", paused ? "paused" : "resumed");
}

// Host, paused: nothing else goes out (game time stands still), so the copilot
// would take a long pause for a lost host. A COOPPAUSE with paused = 2 changes nothing.
void NC_STACK_ypaworld::CoopPausedKeepAlive()
{
    if ( !_isCoop || _coopCopilot || !_netDriver )
        return;

    uint32_t now = SDL_GetTicks();
    if ( now - _coopKeepAliveTicks < 2000 )
        return;

    _coopKeepAliveTicks = now;

    uamessage_coopPause cpMsg;
    cpMsg.msgID = UAMSG_COOPPAUSE;
    cpMsg.owner = _GameShell->netPlayerOwner;
    cpMsg.paused = 2;

    NetBroadcastMessage(&cpMsg, sizeof(cpMsg), true);
    _netDriver->FlushBroadcastBuffer();
}

// Copilot in a level: if the host is gone (left the session, or nothing from it for
// 20 s: crash, connection lost) there is no game to play; back to the main menu,
// saying why. The original waited for it forever ("Waiting for player").
void NC_STACK_ypaworld::CoopCopilotHostCheck()
{
    UserData *usr = _GameShell;

    if ( !_isCoop || !_coopCopilot || !_isNetGameStarted || _levelInfo.State != TLevelInfo::STATE_PLAYING || _coopEndState )
        return;

    const std::string &host = usr->netPlayers[_coopStationOwner].Name;
    uint32_t silent = SDL_GetTicks() - _coopHostHeardTicks;

    std::string why;
    if ( (!host.empty() && !_netDriver->IsPlayer(host)) || _netDriver->ConnectionLost() )
        {
        why = "It left or its connection dropped.";
        log_netlog("COOP: host check: player known %d, connection lost %d, players %d\n", (int)_netDriver->IsPlayer(host), (int)_netDriver->ConnectionLost(), (int)_netDriver->GetPlayerCount());
    }
    else if ( _coopHostHeardTicks && silent > 20000 )
        why = "No data from it for 20 seconds.";
    else
        return;

    log_netlog("COOP: leaving the level, host '%s' gone: %s (%u ms silent)\n", host.c_str(), why.c_str(), silent);

    usr->coopLeaveMsg1 = "Host " + (host.empty() ? std::string("") : host + " ") + "lost.";
    usr->coopLeaveMsg2 = why;
    _levelInfo.State = TLevelInfo::STATE_ABORTED;
}

void NC_STACK_ypaworld::CoopSendState()
{
    if ( !_isCoop || !_isNetGame || _coopCopilot || !_userRobo || _userRobo->_bact_type != BACT_TYPES_ROBO )
        return;

    NC_STACK_yparobo *robo = static_cast<NC_STACK_yparobo *>(_userRobo);

    uamessage_coopState csMsg;
    csMsg.msgID = UAMSG_COOPSTATE;
    csMsg.owner = _GameShell->netPlayerOwner;
    csMsg.roboID = robo->_gid;
    robo->CoopGetState(&csMsg.energyLife, &csMsg.energyMove, &csMsg.roboState, &csMsg.fillMode, &csMsg.loadFlags, &csMsg.lossFlags);
    csMsg.commCount = robo->getROBO_commCount();
    csMsg.reloadPS = robo->getROBO_absReload();
    csMsg.energyMax = robo->_energy_max;
    csMsg.reloadConst = robo->_reload_const;
    csMsg.flying = robo->_coopFlying ? 1 : 0;
    csMsg.flyX = robo->_coopFlyTarget.x;
    csMsg.flyZ = robo->_coopFlyTarget.z;
    csMsg.pad = _coopRoboHits; // COOP (HUD): the copilot flashes the station gauge when it changes

    NetBroadcastMessage(&csMsg, sizeof(csMsg), false);
}

static uamessage_coopTargets coopTargetsMsg;

static bool yw_coopPackTarget(uamessage_coopTargets *msg, size_t *pos, NC_STACK_ypabact *bact, bool withWp)
{
    coopTargetRec rec = {};
    rec.id = bact->_gid;
    rec.ptype = bact->_primTtype;
    rec.stype = bact->_secndTtype;

    if ( bact->_primTtype == BACT_TGT_TYPE_UNIT && bact->_primT.pbact )
    {
        rec.pID = bact->_primT.pbact->_gid;
        rec.px = bact->_primT.pbact->_position.x;
        rec.pz = bact->_primT.pbact->_position.z;
    }
    else
    {
        rec.px = bact->_primTpos.x;
        rec.pz = bact->_primTpos.z;
    }

    if ( bact->_secndTtype == BACT_TGT_TYPE_UNIT && bact->_secndT.pbact )
    {
        rec.sID = bact->_secndT.pbact->_gid;
        rec.sx = bact->_secndT.pbact->_position.x;
        rec.sz = bact->_secndT.pbact->_position.z;
    }
    else
    {
        rec.sx = bact->_sencdTpos.x;
        rec.sz = bact->_sencdTpos.z;
    }

    if ( withWp && (bact->_status_flg & BACT_STFLAG_WAYPOINT) )
    {
        rec.wpFlags = 1;
        if ( bact->_status_flg & BACT_STFLAG_WAYPOINTCCL )
            rec.wpFlags |= 2;
        rec.wpCount = std::min((int)bact->_waypoints_count, 32);
        rec.curWp = bact->_current_waypoint;
    }

    size_t need = sizeof(rec) + rec.wpCount * 2 * sizeof(float);
    if ( *pos + need > uamessage_coopTargets::MAXDATA )
        return false;

    memcpy(msg->data + *pos, &rec, sizeof(rec));
    *pos += sizeof(rec);

    for (int i = 0; i < rec.wpCount; i++)
    {
        float xz[2] = {(float)bact->_waypoints[i].x, (float)bact->_waypoints[i].z};
        memcpy(msg->data + *pos, xz, sizeof(xz));
        *pos += sizeof(xz);
    }

    msg->count++;
    return true;
}

void NC_STACK_ypaworld::CoopSendTargets()
{
    if ( !_isCoop || !_isNetGame || _coopCopilot || !_userRobo )
        return;

    uamessage_coopTargets *msg = &coopTargetsMsg;
    msg->msgID = UAMSG_COOPTARGETS;
    msg->owner = _GameShell->netPlayerOwner;
    msg->roboID = _userRobo->_gid;
    msg->count = 0;

    size_t pos = 0;
    bool full = false;

    for ( NC_STACK_ypabact *comm : _userRobo->_kidList )
    {
        if ( comm->_bact_type == BACT_TYPES_GUN )
            continue;

        if ( !yw_coopPackTarget(msg, &pos, comm, true) )
        {
            full = true;
            break;
        }

        for ( NC_STACK_ypabact *unit : comm->_kidList )
        {
            if ( !yw_coopPackTarget(msg, &pos, unit, false) )
            {
                full = true;
                break;
            }
        }

        if ( full )
            break;
    }

    msg->size = offsetof(uamessage_coopTargets, data) + pos;
    NetBroadcastMessage(msg, msg->size, false);
}

static void yw_coopApplyTarget(NC_STACK_ypaworld *yw, uint8_t type, uint32_t id, float x, float z,
                               uint8_t *dstType, BactTarget *dst, vec3d *dstPos)
{
    if ( type == BACT_TGT_TYPE_UNIT )
    {
        NC_STACK_ypabact *tgt = yw_coopFindByID(yw, id);
        if ( yw_coopUsable(tgt) )
        {
            *dstType = BACT_TGT_TYPE_UNIT;
            dst->pbact = tgt;
            *dstPos = tgt->_position;
            return;
        }
        type = BACT_TGT_TYPE_CELL; // unknown here: show the last position
    }

    if ( type == BACT_TGT_TYPE_CELL )
    {
        Common::Point sec = World::PositionToSectorID(x, z);
        if ( sec.x >= 0 && sec.y >= 0 && sec.x < yw->_mapSize.x && sec.y < yw->_mapSize.y )
        {
            *dstType = BACT_TGT_TYPE_CELL;
            dst->pcell = &yw->_cells(sec.x, sec.y);
            dstPos->x = x;
            dstPos->z = z;
            return;
        }
    }

    *dstType = BACT_TGT_TYPE_NONE;
    dst->pbact = NULL;
}

void yw_coopRecvTargets(NC_STACK_ypaworld *yw, uamessage_coopTargets *msg)
{
    if ( !yw->_coopCopilot || !yw->_userRobo || yw->_userRobo->_gid != msg->roboID )
        return;

    if ( msg->size < offsetof(uamessage_coopTargets, data) || msg->size > sizeof(uamessage_coopTargets) )
        return;

    size_t len = msg->size - offsetof(uamessage_coopTargets, data);
    size_t pos = 0;

    for (uint32_t n = 0; n < msg->count && pos + sizeof(coopTargetRec) <= len; n++)
    {
        coopTargetRec rec;
        memcpy(&rec, msg->data + pos, sizeof(rec));
        pos += sizeof(rec);

        const uint8_t *wp = msg->data + pos;
        pos += rec.wpCount * 2 * sizeof(float);
        if ( pos > len )
            break;

        NC_STACK_ypabact *bact = NetGetBactByID(yw->_userRobo, rec.id);
        if ( !bact )
            continue;

        yw_coopApplyTarget(yw, rec.ptype, rec.pID, rec.px, rec.pz, &bact->_primTtype, &bact->_primT, &bact->_primTpos);
        yw_coopApplyTarget(yw, rec.stype, rec.sID, rec.sx, rec.sz, &bact->_secndTtype, &bact->_secndT, &bact->_sencdTpos);

        if ( rec.wpFlags & 1 )
        {
            bact->_status_flg |= BACT_STFLAG_WAYPOINT;
            if ( rec.wpFlags & 2 )
                bact->_status_flg |= BACT_STFLAG_WAYPOINTCCL;
            else
                bact->_status_flg &= ~BACT_STFLAG_WAYPOINTCCL;

            bact->_waypoints_count = rec.wpCount;
            bact->_current_waypoint = rec.curWp;

            for (int i = 0; i < rec.wpCount; i++)
            {
                float xz[2];
                memcpy(xz, wp + i * sizeof(xz), sizeof(xz));
                bact->_waypoints[i].x = xz[0];
                bact->_waypoints[i].z = xz[1];
            }
        }
        else if ( bact->_parent == yw->_userRobo ) // commanders carry the waypoint state
        {
            bact->_status_flg &= ~(BACT_STFLAG_WAYPOINT | BACT_STFLAG_WAYPOINTCCL);
        }
    }
}

bool NC_STACK_ypaworld::CoopCopilotMayBroadcast(const uamessage_base *msg)
{
    uint32_t msgID = msg->msgID;

    // Only the unit it drives (and the missiles it fired) are simulated here:
    // their shots, damage and state may go out. Never deaths or tree changes.
    if ( _coopDriveScope > 0 )
    {
        switch ( msgID )
        {
        case UAMSG_NEWWEAPON:
        case UAMSG_VHCLENERGY:
        case UAMSG_SECTORENERGY:
        case UAMSG_ENDPLASMA:
            return true;

        case UAMSG_SETSTATE:
        {
            const uamessage_setState *ss = static_cast<const uamessage_setState *>(msg);
            if ( ss->newStatus != BACT_STATUS_DEAD && !(ss->setFlags & (BACT_STFLAG_DEATH1 | BACT_STFLAG_DEATH2)) )
                return true;
            break;
        }

        default:
            break;
        }
    }

    // Which unit the copilot looks through: harmless, and the owner shows it
    if ( msgID == UAMSG_VIEWER )
        return true;

    // Otherwise the copilot simulates nothing, so it must never send gameplay state.
    switch ( msgID )
    {
    case UAMSG_NEWVHCL:
    case UAMSG_DESTROYVHCL:
    case UAMSG_NEWLEADER:
    case UAMSG_NEWWEAPON:
    case UAMSG_SETSTATE:
    case UAMSG_VHCLDATA_I:
    case UAMSG_VHCLDATA_E:
    case UAMSG_DEAD:
    case UAMSG_VHCLENERGY:
    case UAMSG_SECTORENERGY:
    case UAMSG_STARTBUILD:
    case UAMSG_BUILDINGVHCL:
    case UAMSG_VIEWER:
    case UAMSG_HOSTDIE:
    case UAMSG_UPGRADE:
    case UAMSG_UPDATE:
    case UAMSG_IMPULSE:
    case UAMSG_LOGMSG:
    case UAMSG_REORDER:
    case UAMSG_STARTPLASMA:
    case UAMSG_ENDPLASMA:
    case UAMSG_STARTBEAM:
    case UAMSG_ENDBEAM:
    case UAMSG_COOPSTATE:
    case UAMSG_COOPTARGETS:
    {
        static uint32_t loggedMask = 0; // log each kind once
        uint32_t bit = 1u << ((msgID - UAMSG_BASE) & 31);
        if ( !(loggedMask & bit) )
        {
            loggedMask |= bit;
            log_netlog("COOP: copilot blocked outgoing msg %d (logged once)\n", msgID);
        }
        return false;
    }

    default:
        return true;
    }
}

// ---------------------------------------------------------------------------
// COOP: the copilot drives a unit of the shared station.
// The copilot asks (REQUEST); the station owner stops simulating that unit
// (REMOTE: it only follows the copilot's position, its subordinates stay with
// the AI) and answers GRANT, or DENY if its own player is in it. The copilot
// then runs Update() on it (LOCAL) and sends STATE at net rate. Damage, death
// and the squad tree stay with the station owner; energy the copilot's
// simulation gains or spends travels as running totals in STATE.
// ---------------------------------------------------------------------------

static uamessage_vhclDataI s_coopDriveI;
static uamessage_vhclDataE s_coopDriveE;

void sb_0x4c66f8(NC_STACK_ypaworld *yw, NC_STACK_ypabact *bact1, NC_STACK_ypabact *bact2);

NC_STACK_ypabact *NC_STACK_ypaworld::CoopFindUnit(uint32_t gid) const
{
    if ( !gid || !_userRobo )
        return NULL;

    for ( NC_STACK_ypabact *comm : _userRobo->_kidList )
    {
        if ( comm->_gid == gid )
            return comm;

        for ( NC_STACK_ypabact *unit : comm->_kidList )
        {
            if ( unit->_gid == gid )
                return unit;
        }
    }

    return NULL;
}

bool NC_STACK_ypaworld::CoopIsLocalSim(const NC_STACK_ypabact *bact) const
{
    return _coopCopilot && bact->_coopDrive == NC_STACK_ypabact::COOPDRIVE_LOCAL && bact->CoopAlive();
}

bool NC_STACK_ypaworld::CoopTakenByOther(const NC_STACK_ypabact *bact) const
{
    if ( !_isCoop || !_isNetGame || !bact || bact == _userUnit )
        return false;

    if ( _coopCopilot )
        return (bact->_status_flg & BACT_STFLAG_ISVIEW) != 0; // the station player looks through it

    return CoopIsRemoteSim(bact);
}

bool NC_STACK_ypaworld::CoopIsRemoteSim(const NC_STACK_ypabact *bact) const
{
    return _isCoop && !_coopCopilot && bact->_coopDrive == NC_STACK_ypabact::COOPDRIVE_REMOTE && bact->CoopAlive();
}

bool NC_STACK_ypaworld::CoopIsMine(const NC_STACK_ypabact *bact) const
{
    if ( _coopCopilot )
        return CoopIsLocalSim(bact);

    return _userRobo && bact->_owner == _userRobo->_owner && !CoopIsRemoteSim(bact);
}

static void yw_coopDriveSend(NC_STACK_ypaworld *yw, uint8_t action, uint32_t id, uint32_t session)
{
    uamessage_coopDrive m;
    m.msgID = UAMSG_COOPDRIVE;
    m.owner = yw->_GameShell->netPlayerOwner;
    m.action = action;
    m.unitID = id;
    m.session = session;

    yw->NetBroadcastMessage(&m, sizeof(m), true);
}

static bool yw_coopDrivable(NC_STACK_ypabact *u)
{
    // Guns too (station guns, flak): they run the same Update() as the other units
    return u->_bact_type != BACT_TYPES_ROBO && u->_bact_type != BACT_TYPES_MISSLE;
}

// Copilot: the unit it is in now (looking through one of its missiles counts)
static NC_STACK_ypabact *yw_coopWantedDrive(NC_STACK_ypaworld *yw)
{
    NC_STACK_ypabact *u = yw->_userUnit;

    if ( u && u->_bact_type == BACT_TYPES_MISSLE )
        u = static_cast<NC_STACK_ypamissile *>(u)->GetLauncherBact();

    if ( !u || u == yw->_userRobo || !yw_coopDrivable(u) )
        return NULL;

    if ( u->_host_station != yw->_userRobo || !(u->_oflags & BACT_OFLAG_USERINPT) )
        return NULL;

    return u;
}

void NC_STACK_ypaworld::CoopDriveFrame()
{
    if ( !_isCoop || !_isNetGame || !_userRobo )
        return;

    if ( !_coopCopilot )
    {
        // Diagnosis: the station's energy every 5 s and any big drop between frames
        {
            static int32_t lastLog = 0;
            static int32_t lastEnergy = 0;
            if ( _userRobo->_energy < lastEnergy - _userRobo->_energy_max / 10 )
                log_netlog("COOP: station energy dropped %d -> %d (max %d) in one frame at %ds\n",
                           lastEnergy, _userRobo->_energy, _userRobo->_energy_max, _timeStamp / 1000);
            if ( lastEnergy > 0 && _userRobo->_energy > lastEnergy + _userRobo->_energy_max / 20 )
                log_netlog("COOP: station energy rose %d -> %d (max %d) in one frame at %ds\n",
                           lastEnergy, _userRobo->_energy, _userRobo->_energy_max, _timeStamp / 1000);
            if ( _timeStamp - lastLog >= 5000 || _timeStamp < lastLog )
            {
                lastLog = _timeStamp;
            {
                // (09-12) and its other two batteries: fly_energy (coop_station.txt) spends the reserve
                NC_STACK_yparobo *sr = dynamic_cast<NC_STACK_yparobo *>(_userRobo);
                log_netlog("COOP: station energy %d/%d (build %d, reserve %d%s) sector owner %d at %ds\n", _userRobo->_energy,
                           _userRobo->_energy_max, sr ? sr->_roboEnergyLife : -1, sr ? sr->_roboEnergyMove : -1,
                           sr && sr->_coopFlying ? ", flying" : "", _userRobo->_pSector ? _userRobo->_pSector->owner : -1,
                           _timeStamp / 1000);
            }
            }
            // and any big rise in one second (not in one frame: the recharge of the sector, for example)
            {
                static int32_t secT = 0, secE = 0;
                if ( _timeStamp - secT >= 1000 || _timeStamp < secT )
                {
                    if ( secT && _userRobo->_energy > secE + _userRobo->_energy_max / 20 && _userRobo->_pSector )
                        log_netlog("COOP: station energy rose %d -> %d in 1 s at %ds: sector owner %d, power %d, reload %d, ratio %.2f, unit %x\n",
                                   secE, _userRobo->_energy, _timeStamp / 1000, (int)_userRobo->_pSector->owner, (int)_userRobo->_pSector->energy_power,
                                   _userRobo->_reload_const, _reloadRatioClamped[_userRobo->_pSector->owner], _userUnit ? _userUnit->_gid : 0);
                    secT = _timeStamp;
                    secE = _userRobo->_energy;
                }
            }
            lastEnergy = _userRobo->_energy;
        }

        // Station owner: remember who is in which unit (kills per player)
        NC_STACK_ypabact *mine = _userUnit;
        if ( mine && mine->_bact_type == BACT_TYPES_MISSLE )
            mine = static_cast<NC_STACK_ypamissile *>(mine)->GetLauncherBact();
        if ( mine )
        {
            mine->_coopLastDriver = 0;
            mine->_coopDriverStamp = _timeStamp;
        }

        // Station owner: give the unit back if its copilot went silent
        for (int s = 1; s < COOP_MAXPLAYERS; s++)
        {
            TCoopPlayer &p = _coopPlayers[s];
            if ( !p.DriveID )
                continue;

            NC_STACK_ypabact *u = CoopFindUnit(p.DriveID);

            if ( !u || u->_coopDrive != NC_STACK_ypabact::COOPDRIVE_REMOTE )
            {
                p.DriveID = 0;
            }
            // 12 s (it was 5): a Wi-Fi that drops for some seconds took the copilot out of its unit (17-11, cuts
            // of 10 s with the laptop). Under the netlib's 15 s, when the player is gone anyway
            else if ( _timeStamp - p.DriveLastMsg > 12000 )
            {
                log_netlog("COOP: drive %x timed out, back to the AI\n", u->_gid);
                p.DriveLostID = p.DriveID;
                p.DriveLostSession = p.DriveSession;
                CoopDriveRelease(u);
            }
            else
            {
                u->_coopLastDriver = s;
                u->_coopDriverStamp = _timeStamp;
            }
        }
        return;
    }

    NC_STACK_ypabact *cur = CoopFindUnit(_coopDriveID);
    if ( _coopDriveID && !cur )
    {
        log_netlog("COOP: driven unit %x is gone\n", _coopDriveID);
        _coopDriveID = 0;
    }

    NC_STACK_ypabact *want = yw_coopWantedDrive(this);

    if ( _coopDriveDenied )
    {
        if ( want && want->_gid == _coopDriveDenied )
            want = NULL;
        else
            _coopDriveDenied = 0;
    }

    // A new unit must be alive; the one we hold we keep while we look at it
    if ( want && want != cur && !(want->CoopAlive() && (want->_status == BACT_STATUS_NORMAL || want->_status == BACT_STATUS_IDLE)) )
        want = NULL;

    if ( want == cur )
        return;

    if ( cur )
    {
        cur->_coopDrive = NC_STACK_ypabact::COOPDRIVE_NONE;
        yw_coopDriveSend(this, uamessage_coopDrive::ACT_RELEASE, cur->_gid, _coopDriveSession);
        log_netlog("COOP: I release unit %x\n", cur->_gid);
    }

    _coopDriveID = 0;

    if ( want )
    {
        // low half: my request counter; high half: a tag of my name (see _coopDriveSession)
        uint32_t tag = 0;
        for (char c : _GameShell->netPlayerName)
            tag = tag * 31 + (uint8_t)toupper((uint8_t)c);
        _coopDriveSession = ((_coopDriveSession + 1) & 0xFFFF) | ((tag & 0xFFFF) << 16);
        want->_coopDrive = NC_STACK_ypabact::COOPDRIVE_PENDING;
        _coopDriveID = want->_gid;

        for (int i = 0; i < 4; i++)
            _coopDriveSum[i] = 0;

        yw_coopDriveSend(this, uamessage_coopDrive::ACT_REQUEST, want->_gid, _coopDriveSession);
        log_netlog("COOP: I ask to drive unit %x (session %x)\n", want->_gid, _coopDriveSession);
    }
}

void NC_STACK_ypaworld::CoopDriveSimBegin(NC_STACK_ypabact *bact)
{
    _coopDriveScope++;

    NC_STACK_yparobo *robo = dynamic_cast<NC_STACK_yparobo *>(_userRobo);

    // A station gun moves with the station (beaming): the station's Update does it on
    // the station machine; here the station is only a mirror
    if ( robo && bact->_bact_type == BACT_TYPES_GUN && bact->_host_station == robo )
        robo->CoopPlaceGun(bact);

    _coopDriveSimStart[0] = bact->_energy;
    _coopDriveSimStart[1] = robo ? robo->_energy : 0;
    _coopDriveSimStart[2] = robo ? robo->_roboEnergyLife : 0;
    _coopDriveSimStart[3] = robo ? robo->_roboEnergyMove : 0;
}

void NC_STACK_ypaworld::CoopDriveSimEnd(NC_STACK_ypabact *bact)
{
    NC_STACK_yparobo *robo = dynamic_cast<NC_STACK_yparobo *>(_userRobo);

    _coopDriveSum[0] += bact->_energy - _coopDriveSimStart[0];
    if ( robo )
    {
        _coopDriveSum[1] += robo->_energy - _coopDriveSimStart[1];
        _coopDriveSum[2] += robo->_roboEnergyLife - _coopDriveSimStart[2];
        _coopDriveSum[3] += robo->_roboEnergyMove - _coopDriveSimStart[3];
    }

    _coopDriveScope--;
}

void NC_STACK_ypaworld::CoopDriveSendState()
{
    if ( !_isCoop || !_coopCopilot || !_coopDriveID )
        return;

    NC_STACK_ypabact *u = CoopFindUnit(_coopDriveID);
    if ( !u || u->_coopDrive != NC_STACK_ypabact::COOPDRIVE_LOCAL )
        return;

    uamessage_coopDrive m;
    m.msgID = UAMSG_COOPDRIVE;
    m.owner = _GameShell->netPlayerOwner;
    m.action = uamessage_coopDrive::ACT_STATE;
    m.unitID = u->_gid;
    m.session = _coopDriveSession;
    m.alive = CoopIsLocalSim(u) ? 1 : 0;
    m.interp = _netInterpolate ? 1 : 0;
    m.diffTime = _timeStamp - _coopDriveSentStamp;
    _coopDriveSentStamp = _timeStamp;

    for (int i = 0; i < 4; i++)
        m.sum[i] = _coopDriveSum[i];

    if ( m.alive )
    {
        if ( _netInterpolate )
        {
            yw_netBakeVhcl(u, &s_coopDriveI, 0, 1);
            static_cast<vhcldata &>(m.rec) = s_coopDriveI.data[0];
        }
        else
        {
            yw_netBakeVhcl(u, &s_coopDriveE, 0, 0);
            m.rec = s_coopDriveE.data[0];
        }
    }

    NetBroadcastMessage(&m, sizeof(m), false);
}

// COOP (27-11): the copilot changes the energy of the unit it drives (plasma of dead units...) and
// sends it as running totals, but the energy it shows came back in VHCLDATA, baked before this
// machine had applied that change: full, then down again, then full when the next one came.
// With the totals applied so far next to the energies, the copilot adds back only what is pending.
void NC_STACK_ypaworld::CoopDriveSendEcho()
{
    if ( !_isCoop || _coopCopilot || !_userRobo )
        return;

    static const bool off = SDL_getenv("UA_TESTNOECHO") != NULL; // (tests: as before the 27-11)
    if ( off )
        return;

    NC_STACK_yparobo *robo = dynamic_cast<NC_STACK_yparobo *>(_userRobo);

    for (int s = 1; s < COOP_MAXPLAYERS; s++)
    {
        TCoopPlayer &pl = _coopPlayers[s];
        if ( !pl.DriveID )
            continue;

        NC_STACK_ypabact *u = CoopFindUnit(pl.DriveID);
        if ( !u || u->_coopDrive != NC_STACK_ypabact::COOPDRIVE_REMOTE || !u->CoopAlive() )
            continue;

        uamessage_coopDrive m;
        m.msgID = UAMSG_COOPDRIVE;
        m.owner = _GameShell->netPlayerOwner;
        m.action = uamessage_coopDrive::ACT_ECHO;
        m.unitID = pl.DriveID;
        m.session = pl.DriveSession;

        for (int i = 0; i < 4; i++)
            m.sum[i] = pl.DriveApplied[i];

        m.now[0] = u->_energy;
        if ( robo )
        {
            m.now[1] = robo->_energy;
            m.now[2] = robo->_roboEnergyLife;
            m.now[3] = robo->_roboEnergyMove;
        }

        NetBroadcastMessage(&m, sizeof(m), false);
    }
}

void NC_STACK_ypaworld::CoopDriveRelease(NC_STACK_ypabact *bact)
{
    bact->_coopDrive = NC_STACK_ypabact::COOPDRIVE_NONE;
    // COOP4: the mark of another player still in it stays (a unit I was denied: the one driving it lost its mark
    // here); the one that leaves takes its own away with its UAMSG_VIEWER (CoopViewSet)
    auto stillIn = _coopViewBy.find(bact->_gid);
    if ( stillIn == _coopViewBy.end() || stillIn->second.empty() )
        bact->_status_flg &= ~BACT_STFLAG_ISVIEW;

    if ( bact->CoopAlive() )
    {
        // As setBACT_viewer(false) does when the player leaves a unit: the
        // squad goes back to its orders
        if ( bact->_host_station == bact->_parent )
        {
            if ( !(bact->_status_flg & BACT_STFLAG_WAYPOINT) || !(bact->_status_flg & BACT_STFLAG_WAYPOINTCCL) )
            {
                for (NC_STACK_ypabact* &node : bact->_kidList)
                    node->CopyTargetOf(bact);
            }
        }
        else if ( bact->_parent )
        {
            if ( !(bact->_status_flg & BACT_STFLAG_WAYPOINT) || !(bact->_status_flg & BACT_STFLAG_WAYPOINTCCL) )
                bact->CopyTargetOf(bact->_parent);
        }

        bact->_old_pos = bact->_position;
    }

    log_netlog("COOP: unit %x back to the AI\n", bact->_gid);

    if ( _coopDriveID == bact->_gid )
        _coopDriveID = 0;

    for (TCoopPlayer &p : _coopPlayers)
    {
        if ( p.DriveID == bact->_gid )
            p.DriveID = 0;
    }
}

static_assert(NC_STACK_ypaworld::COOP_MAXPLAYERS == 4, "uamessage_coopRoster has 4 names");

// COOP4: the host tells everyone the player slots (colours and names on screen)
void NC_STACK_ypaworld::CoopRosterTick()
{
    std::string now[COOP_MAXPLAYERS];
    now[0] = _GameShell->netPlayers[_GameShell->netPlayerOwner].Name;
    for (int s = 1; s < COOP_MAXPLAYERS; s++)
    {
        if ( !_coopPlayers[s].Name.empty() && _netDriver->IsPlayer(_coopPlayers[s].Name) )
            now[s] = _coopPlayers[s].Name;
    }

    bool changed = false, newOne = false;
    for (int s = 0; s < COOP_MAXPLAYERS; s++)
    {
        if ( now[s] != _coopRoster[s] )
        {
            log_netlog("COOP: player %d is %s\n", s, now[s].empty() ? "(nobody)" : now[s].c_str());
            _coopRoster[s] = now[s];
            changed = true;
            if ( !now[s].empty() )
                newOne = true;
        }
    }
    if ( newOne )
        CoopResendView();

    const uint32_t t = SDL_GetTicks();
    if ( !changed && _coopRosterNext && t < _coopRosterNext )
        return;
    _coopRosterNext = t + 5000;

    uamessage_coopRoster m;
    m.msgID = UAMSG_COOPROSTER;
    m.owner = _GameShell->netPlayerOwner;
    for (int s = 0; s < COOP_MAXPLAYERS; s++)
        strncpy(m.names[s], _coopRoster[s].c_str(), sizeof(m.names[s]) - 1);
    NetBroadcastMessage(&m, sizeof(m), true);
}

void NC_STACK_ypaworld::CoopViewSet(NC_STACK_ypabact *bact, const std::string &name, bool view)
{
    std::vector<std::string> &v = _coopViewBy[bact->_gid];
    for (auto it = v.begin(); it != v.end(); )
        it = StriCmp(*it, name) ? it + 1 : v.erase(it);
    if ( view )
        v.push_back(name);

    if ( !v.empty() )
        bact->_status_flg |= BACT_STFLAG_ISVIEW;
    else
    {
        bact->_status_flg &= ~BACT_STFLAG_ISVIEW;
        _coopViewBy.erase(bact->_gid);
    }
}

void NC_STACK_ypaworld::CoopResendView()
{
    if ( !_isCoop || !_isNetGame || !_userUnit || _userUnit->_status == BACT_STATUS_DEAD )
        return;
    uamessage_viewer m;
    m.msgID = UAMSG_VIEWER;
    m.owner = _userUnit->_owner;
    m.classID = _userUnit->_bact_type;
    m.id = _userUnit->_gid;
    m.view = 1;
    NetBroadcastMessage(&m, sizeof(m), true);
}

void NC_STACK_ypaworld::CoopViewForget(const std::string &name)
{
    for (auto it = _coopViewBy.begin(); it != _coopViewBy.end(); )
    {
        std::vector<std::string> &v = it->second;
        for (auto n = v.begin(); n != v.end(); )
            n = StriCmp(*n, name) ? n + 1 : v.erase(n);
        if ( v.empty() )
        {
            if ( NC_STACK_ypabact *u = CoopFindUnit(it->first) )
                u->_status_flg &= ~BACT_STFLAG_ISVIEW;
            it = _coopViewBy.erase(it);
        }
        else
            ++it;
    }
}

// COOP4: my name in the session. Not netPlayers[netPlayerOwner].Name: the copilots share that entry and it holds
// the name of the last one (the second copilot of three took itself for the third: its own name was missing on
// its map and the marks of the others had its colour)
std::string NC_STACK_ypaworld::CoopMyName() const
{
    if ( _netDriver )
    {
        for (uint32_t i = 0; i < _netDriver->GetPlayerCount(); i++)
        {
            TDPPlayerData pd;
            if ( _netDriver->GetPlayerData(i, &pd) && (pd.flags & TDPPlayerData::NPD_ITSME) )
                return pd.name;
        }
    }
    return _GameShell->netPlayers[_GameShell->netPlayerOwner].Name;
}

int NC_STACK_ypaworld::CoopMySlot() const
{
    if ( !_coopCopilot )
        return 0;

    const std::string me = CoopMyName();
    for (int s = 1; s < COOP_MAXPLAYERS; s++)
    {
        if ( !me.empty() && !StriCmp(_coopRoster[s], me) )
            return s;
    }
    return 1;
}

int NC_STACK_ypaworld::CoopPlayerIn(const NC_STACK_ypabact *bact) const
{
    if ( !_isCoop || !_isNetGame || !bact )
        return -1;

    if ( bact == _userUnit )
        return CoopMySlot();

    if ( !_coopCopilot && CoopIsRemoteSim(bact) )
    {
        for (int s = 1; s < COOP_MAXPLAYERS; s++)
        {
            if ( _coopPlayers[s].DriveID == bact->_gid )
                return s;
        }
    }

    if ( !(bact->_status_flg & BACT_STFLAG_ISVIEW) )
        return -1;

    auto it = _coopViewBy.find(bact->_gid);
    if ( it != _coopViewBy.end() && !it->second.empty() )
    {
        for (int s = 0; s < COOP_MAXPLAYERS; s++)
        {
            if ( !_coopRoster[s].empty() && !StriCmp(_coopRoster[s], it->second.back()) )
                return s;
        }
    }

    return _coopCopilot ? 0 : 1; // with two players, the other one
}

// COOP4: every player in that unit (several in the station, as when the level starts), by slot
std::vector<int> NC_STACK_ypaworld::CoopPlayersIn(const NC_STACK_ypabact *bact) const
{
    std::vector<int> out;
    if ( !_isCoop || !_isNetGame || !bact )
        return out;

    bool in[COOP_MAXPLAYERS] = {};
    if ( bact == _userUnit )
        in[CoopMySlot()] = true;

    if ( !_coopCopilot )
    {
        for (int s = 1; s < COOP_MAXPLAYERS; s++)
        {
            if ( _coopPlayers[s].DriveID && _coopPlayers[s].DriveID == bact->_gid )
                in[s] = true;
        }
    }

    bool known = false;
    auto it = _coopViewBy.find(bact->_gid);
    if ( it != _coopViewBy.end() )
    {
        for (const std::string &n : it->second)
        {
            for (int s = 0; s < COOP_MAXPLAYERS; s++)
            {
                if ( !_coopRoster[s].empty() && !StriCmp(_coopRoster[s], n) )
                {
                    in[s] = true;
                    known = true;
                }
            }
        }
    }

    for (int s = 0; s < COOP_MAXPLAYERS; s++)
    {
        if ( in[s] )
            out.push_back(s);
    }

    // somebody looks through it and I do not know who (no roster yet): as CoopPlayerIn
    if ( !known && bact != _userUnit && out.empty() && (bact->_status_flg & BACT_STFLAG_ISVIEW) )
        out.push_back(_coopCopilot ? 0 : 1);
    return out;
}

// COOP4: the name of a copilot's log files. The first copilot keeps "copilot" (as with 2 players);
// the others by their player slot (CoopSlotOf: the same while they stay in the session)
std::string NC_STACK_ypaworld::CoopLogWho(const std::string &name)
{
    int slot = CoopSlotOf(name, true);
    if ( slot <= 1 )
        return "copilot";
    return "copilot" + std::to_string(slot);
}

int NC_STACK_ypaworld::CoopSlotOf(const std::string &name, bool create)
{
    if ( name.empty() )
        return -1;

    for (int s = 1; s < COOP_MAXPLAYERS; s++)
    {
        if ( !StriCmp(_coopPlayers[s].Name, name) )
            return s;
    }

    if ( !create )
        return -1;

    for (int s = 1; s < COOP_MAXPLAYERS; s++)
    {
        TCoopPlayer &p = _coopPlayers[s];

        if ( p.Name.empty() || !_netDriver->IsPlayer(p.Name) )
        {
            // what the player that had the slot was driving goes back to the AI
            if ( p.DriveID )
            {
                NC_STACK_ypabact *old = CoopFindUnit(p.DriveID);
                if ( old && old->_coopDrive == NC_STACK_ypabact::COOPDRIVE_REMOTE )
                    CoopDriveRelease(old);
            }

            p = TCoopPlayer();
            p.Name = name;
            log_netlog("COOP: %s is player %d\n", name.c_str(), s);
            return s;
        }
    }

    return -1;
}

void NC_STACK_ypaworld::CoopDriveRecv(uamessage_coopDrive *msg, const std::string &from)
{
    if ( !_isCoop || !_userRobo )
        return;

    if ( !_coopCopilot )
    {
        // ---- station owner ----
        int slot = CoopSlotOf(from, msg->action == uamessage_coopDrive::ACT_REQUEST);
        if ( slot < 1 )
        {
            if ( msg->action == uamessage_coopDrive::ACT_REQUEST )
            {
                yw_coopDriveSend(this, uamessage_coopDrive::ACT_DENY, msg->unitID, msg->session);
                log_netlog("COOP: no player slot for %s, it may not drive unit %x\n", from.c_str(), msg->unitID);
            }
            return;
        }

        TCoopPlayer &pl = _coopPlayers[slot];

        switch ( msg->action )
        {
        case uamessage_coopDrive::ACT_REQUEST:
        {
            NC_STACK_ypabact *u = CoopFindUnit(msg->unitID);

            // another copilot is in it
            bool taken = false;
            for (int s = 1; s < COOP_MAXPLAYERS; s++)
            {
                if ( s != slot && _coopPlayers[s].DriveID == msg->unitID && u && u->_coopDrive == NC_STACK_ypabact::COOPDRIVE_REMOTE )
                    taken = true;
            }

            bool ok = u && !taken && yw_coopDrivable(u) && u->CoopAlive()
                      && (u->_status == BACT_STATUS_NORMAL || u->_status == BACT_STATUS_IDLE)
                      && !(u->_oflags & BACT_OFLAG_USERINPT); // my own player is in it

            if ( !ok )
            {
                yw_coopDriveSend(this, uamessage_coopDrive::ACT_DENY, msg->unitID, msg->session);
                log_netlog("COOP: %s may not drive unit %x (found %d, status %d, alive %d, my player in it %d, another copilot %d) at %ds\n",
                           from.c_str(), msg->unitID, u ? 1 : 0, u ? u->_status : -1, u ? (int)u->CoopAlive() : -1,
                           u ? (int)((u->_oflags & BACT_OFLAG_USERINPT) != 0) : -1, (int)taken, _timeStamp / 1000);
                break;
            }

            if ( pl.DriveID && pl.DriveID != msg->unitID )
            {
                NC_STACK_ypabact *old = CoopFindUnit(pl.DriveID);
                if ( old && old->_coopDrive == NC_STACK_ypabact::COOPDRIVE_REMOTE )
                    CoopDriveRelease(old);
            }

            u->_coopDrive = NC_STACK_ypabact::COOPDRIVE_REMOTE;
            u->_status_flg |= BACT_STFLAG_ISVIEW;

            // start the network interpolation from where it is now
            u->_old_pos = u->_position;
            u->_netRotation = u->_rotation;
            u->_netDRot = mat3x3();
            u->_netDSpeed = vec3d(0.0, 0.0, 0.0);
            u->_lastFrmStamp = _timeStamp;

            pl.DriveID = msg->unitID;
            pl.DriveSession = msg->session;
            pl.DriveLastMsg = _timeStamp;

            for (int i = 0; i < 4; i++)
                pl.DriveApplied[i] = 0;

            yw_coopDriveSend(this, uamessage_coopDrive::ACT_GRANT, msg->unitID, msg->session);
            log_netlog("COOP: %s (player %d) drives unit %x (session %x)\n", from.c_str(), slot, msg->unitID, msg->session);
            break;
        }

        case uamessage_coopDrive::ACT_RELEASE:
        {
            if ( msg->unitID != pl.DriveID || msg->session != pl.DriveSession )
                break;

            NC_STACK_ypabact *u = CoopFindUnit(msg->unitID);
            if ( u && u->_coopDrive == NC_STACK_ypabact::COOPDRIVE_REMOTE )
                CoopDriveRelease(u);
            else
                pl.DriveID = 0;
            break;
        }

        case uamessage_coopDrive::ACT_STATE:
        {
            // back after a cut longer than the timeout: still free and alive -> it drives it again
            if ( !pl.DriveID && pl.DriveLostID && msg->unitID == pl.DriveLostID && msg->session == pl.DriveLostSession )
            {
                NC_STACK_ypabact *u = CoopFindUnit(msg->unitID);
                pl.DriveLostID = 0;
                // another player in it? (its own viewer mark is still there: it never left)
                bool other = false;
                auto vb = _coopViewBy.find(msg->unitID);
                if ( vb != _coopViewBy.end() )
                    for ( const std::string &n : vb->second )
                        if ( StriCmp(n, from) != 0 )
                            other = true;
                if ( u && u->CoopAlive() && u->_coopDrive == NC_STACK_ypabact::COOPDRIVE_NONE && u != _userUnit &&
                     !(u->_oflags & BACT_OFLAG_USERINPT) && !other )
                {
                    // as the GRANT
                    u->_coopDrive = NC_STACK_ypabact::COOPDRIVE_REMOTE;
                    u->_status_flg |= BACT_STFLAG_ISVIEW;
                    u->_old_pos = u->_position;
                    u->_netRotation = u->_rotation;
                    u->_netDRot = mat3x3();
                    u->_netDSpeed = vec3d(0.0, 0.0, 0.0);
                    u->_lastFrmStamp = _timeStamp;
                    pl.DriveID = msg->unitID;
                    pl.DriveSession = msg->session;
                    log_netlog("COOP: %s (player %d) is back, drives unit %x again\n", from.c_str(), slot, msg->unitID);
                }
                else
                {
                    // it still believes it drives it: out, back to the station
                    yw_coopDriveSend(this, uamessage_coopDrive::ACT_DENY, msg->unitID, msg->session);
                    log_netlog("COOP: %s (player %d) is back, unit %x no longer free: sent back to the station\n", from.c_str(), slot, msg->unitID);
                }
            }

            if ( msg->unitID != pl.DriveID || msg->session != pl.DriveSession )
                break;

            NC_STACK_ypabact *u = CoopFindUnit(msg->unitID);
            if ( !u || u->_coopDrive != NC_STACK_ypabact::COOPDRIVE_REMOTE )
                break;

            pl.DriveLastMsg = _timeStamp;

            int32_t d[4];
            for (int i = 0; i < 4; i++)
            {
                d[i] = msg->sum[i] - pl.DriveApplied[i];
                pl.DriveApplied[i] = msg->sum[i];
            }

            if ( d[0] && u->CoopAlive() )
            {
                if ( d[0] < 0 && SDL_getenv("UA_TESTDMG") ) // (see ModifyEnergy)
                    ypa_log_out("TESTDMG: %x vehicle %d energy %d, its driver (player %d) says %d\n", u->_gid, u->_vehicleID, u->_energy, slot, d[0]);

                u->_energy += d[0];
                if ( u->_energy > u->_energy_max )
                    u->_energy = u->_energy_max;
            }

            NC_STACK_yparobo *robo = dynamic_cast<NC_STACK_yparobo *>(_userRobo);
            if ( robo && (d[1] || d[2] || d[3]) )
            {
                if ( abs(d[1]) > robo->_energy_max / 20 || abs(d[2]) > robo->_energy_max / 20 )
                    log_netlog("COOP: big station energy change from the copilot: energy %d life %d move %d (now %d/%d) at %ds\n",
                               d[1], d[2], d[3], robo->_energy, robo->_energy_max, _timeStamp / 1000);
                robo->_energy = std::min(robo->_energy + d[1], robo->_energy_max);
                robo->_roboEnergyLife = std::max(0, std::min(robo->_roboEnergyLife + d[2], robo->_energy_max));
                robo->_roboEnergyMove = std::max(0, std::min(robo->_roboEnergyMove + d[3], robo->_energy_max));
            }

            if ( msg->alive && u->CoopAlive() && (msg->interp != 0) == _netInterpolate )
            {
                int energy = u->_energy; // the owner keeps the energy

                if ( _netInterpolate )
                {
                    s_coopDriveI.hdr.number = 1;
                    s_coopDriveI.hdr.diffTime = msg->diffTime ? msg->diffTime : 1;
                    s_coopDriveI.data[0] = msg->rec;
                    yw_netApplyVhclDataI(u, &s_coopDriveI, 0, _timeStamp);
                }
                else
                {
                    s_coopDriveE.hdr.number = 1;
                    s_coopDriveE.hdr.diffTime = msg->diffTime ? msg->diffTime : 1;
                    s_coopDriveE.data[0] = msg->rec;
                    yw_netApplyVhclDataE(u, &s_coopDriveE, 0, _timeStamp);
                }

                u->_energy = energy;
            }
            break;
        }

        default:
            break;
        }
        return;
    }

    // ---- copilot ----
    if ( msg->unitID != _coopDriveID || msg->session != _coopDriveSession )
        return;

    NC_STACK_ypabact *u = CoopFindUnit(msg->unitID);
    if ( !u )
        return;

    if ( msg->action == uamessage_coopDrive::ACT_ECHO )
    {
        // see CoopDriveSendEcho: what the owner has, plus what it has not applied yet
        if ( u->_coopDrive != NC_STACK_ypabact::COOPDRIVE_LOCAL || !CoopIsLocalSim(u) )
            return;

        _coopDriveEchoStamp = _timeStamp ? _timeStamp : 1;

        u->_energy = std::min(msg->now[0] + (_coopDriveSum[0] - msg->sum[0]), u->_energy_max);

        NC_STACK_yparobo *robo = dynamic_cast<NC_STACK_yparobo *>(_userRobo);
        if ( robo )
        {
            robo->_energy = std::min(msg->now[1] + (_coopDriveSum[1] - msg->sum[1]), robo->_energy_max);
            robo->_roboEnergyLife = std::max(0, std::min(msg->now[2] + (_coopDriveSum[2] - msg->sum[2]), robo->_energy_max));
            robo->_roboEnergyMove = std::max(0, std::min(msg->now[3] + (_coopDriveSum[3] - msg->sum[3]), robo->_energy_max));
        }
        return;
    }

    if ( msg->action == uamessage_coopDrive::ACT_GRANT && u->_coopDrive == NC_STACK_ypabact::COOPDRIVE_PENDING )
    {
        u->_coopDrive = NC_STACK_ypabact::COOPDRIVE_LOCAL;
        u->_old_pos = u->_position;
        _coopDriveSentStamp = _timeStamp;
        _coopDriveEchoStamp = 0;

        for (int i = 0; i < 4; i++)
            _coopDriveSum[i] = 0;

        log_netlog("COOP: I drive unit %x\n", u->_gid);
    }
    else if ( msg->action == uamessage_coopDrive::ACT_DENY )
    {
        u->_coopDrive = NC_STACK_ypabact::COOPDRIVE_NONE;
        _coopDriveID = 0;
        _coopDriveDenied = u->_gid;

        log_netlog("COOP: may not drive unit %x, back to the station\n", u->_gid);

        if ( _GameShell )
            SFXEngine::SFXe.startSound(&_GameShell->samples1_info, World::SOUND_ID_ERROR);

        if ( yw_coopWantedDrive(this) == u && _viewerBact )
        {
            extern const char *g_coopToStationWhy;
            g_coopToStationWhy = "DENY from the station";
            sb_0x4c66f8(this, _userRobo, _viewerBact);
        }
    }
}

std::string yw_corruptionCheck(UserData *usr)
{
    NC_STACK_ypaworld *ywo = usr->p_YW;
    NC_STACK_ypabact *found = NULL;

    // COOP campaign, station machine: every station is simulated here, none gets unit data from anybody
    // (it found one of its own AI units every 100 s and logged a request it never sent)
    if ( ywo->_coopCampaign && !ywo->_coopCopilot )
        return "";

    if ( ywo->_timeStamp - usr->deadCheckTime >= 100000 )
    {
        usr->deadCheckTime = ywo->_timeStamp;

        for ( NC_STACK_ypabact* &station : ywo->_unitsList )
        {
            if ( station->_owner != 0 && station->_owner != usr->netPlayerOwner )
            {
                for ( NC_STACK_ypabact* &comm : station->_kidList )
                {
                    for ( NC_STACK_ypabact* &unit : comm->_kidList )
                    {
                        if ( ywo->_timeStamp - unit->_lastFrmStamp > 180000 )
                        {
                            found = unit;
                            break;
                        }
                    }

                    if ( found )
                        break;

                    if ( ywo->_timeStamp - comm->_lastFrmStamp > 180000 )
                    {
                        found = comm;
                        break;
                    }
                }

                if ( found )
                    break;

                if ( ywo->_timeStamp - station->_lastFrmStamp > 180000 )
                {
                    found = station;
                    break;
                }
            }

        }

        if ( found )
        {
            log_netlog("\n+++ CC: found old vehicle id %d, class %d, owner %d at time %d. Request update\n", found->_gid, found->_bact_type, found->_owner, ywo->_timeStamp / 1000);

            // COOP campaign: every station comes from the station machine
            if ( ywo->_coopCampaign )
                return ywo->_coopCopilot ? usr->netPlayers[ywo->_coopStationOwner].Name : std::string();

            return usr->netPlayers[found->_owner].Name;
        }
    }
    return "";
}

// ---------------------------------------------------------------------------
// COOP campaign: join in progress (a copilot comes in while the host plays).
// Host: holds the game (nothing changes meanwhile), keeps its broadcasts away
// from the new player, sends it the level state when it asks and UAMSG_LOAD;
// when its READY TO PLAY (SYNCGM) comes, the game goes on.
// ---------------------------------------------------------------------------

bool NC_STACK_ypaworld::CoopJipBegin(const std::string &name)
{
    UserData *usr = _GameShell;

    if ( !usr->isHost || !_isNetGame || !_coopCampaign || _coopCopilot )
        return false;

    if ( !_isNetGameStarted || _unitsList.empty() || !_userRobo )
        return false; // in the lobby / on the map: the usual way

    if ( _levelInfo.State != TLevelInfo::STATE_PLAYING || _coopEndSent )
    {
        log_netlog("COOP JIP: %s connected while the level ends, it waits in the lobby\n", name.c_str());
        return false;
    }

    if ( _coopJipState != COOPJIP_NONE )
    {
        // COOP4: one at a time; it gets its WELCOME when its turn comes (CoopJipNext)
        if ( StriCmp(name, _coopJipName) && std::find_if(_coopJipQueue.begin(), _coopJipQueue.end(),
             [&name](const std::string &q) { return !StriCmp(q, name); }) == _coopJipQueue.end() )
            _coopJipQueue.push_back(name);
        log_netlog("COOP JIP: %s connected while %s is joining, it waits its turn (%d waiting)\n", name.c_str(), _coopJipName.c_str(), (int)_coopJipQueue.size());
        return true;
    }

    // from now on my broadcasts skip it: it has no level yet
    _netDriver->SetBroadcastExclude(name);

    // right after another one's join the game is still held by it: what the players had chosen is the other's
    if ( !_coopJipRelease )
        _coopJipWasPaused = _gamePaused;
    _coopJipState = COOPJIP_WAITREQ;
    _coopJipName = name;
    _coopJipTicks = SDL_GetTicks();
    _coopJipRelease = false;

    // a unit a copilot that left (or this one, before it dropped) was driving goes back to the AI
    for (int s = 1; s < COOP_MAXPLAYERS; s++)
    {
        TCoopPlayer &p = _coopPlayers[s];
        if ( !p.DriveID || (StriCmp(p.Name, name) && _netDriver->IsPlayer(p.Name)) )
            continue;

        NC_STACK_ypabact *u = CoopFindUnit(p.DriveID);
        if ( u && u->_coopDrive == NC_STACK_ypabact::COOPDRIVE_REMOTE )
            CoopDriveRelease(u);
        else
            p.DriveID = 0;
    }

    // its network identity: owner 0, as yw_NetSetHostStations gives it at the start
    UserData::TNetPlayerData &pl = usr->netPlayers[0];
    pl.Name = name;
    pl.Owner = 0;
    pl.Ready = false;
    pl.DestroyFlags = 0;
    pl.Status = 1;
    pl.ConnectionProblem = false;
    pl.LastMessageTime = _updateMessage.gTime;
    pl.TimeStamp = 0;
    pl.MessageCount = 0;
    pl.ProblemCountDown = 0;

    int32_t idx = _netDriver->GetPlayerIndex(name);
    if ( idx >= 0 )
        usr->lobbyPlayers[idx].Owner = 0;

    // what a player gets when it joins a session, to it alone
    uamessage_welcome wlcmMsg;
    wlcmMsg.owner = 0;
    wlcmMsg.msgID = UAMSG_WELCOME;
    wlcmMsg.fraction = usr->SelectedFraction;
    wlcmMsg.rdy = usr->rdyStart;
    NetSendMessage(&wlcmMsg, sizeof(wlcmMsg), name, true);

    uamessage_coopMode cmMsg;
    cmMsg.msgID = UAMSG_COOPMODE;
    cmMsg.owner = 0;
    cmMsg.mode = usr->netCoopMode;
    cmMsg.difficulty = usr->coopDifficulty;
    cmMsg.fly = usr->coopFly ? 1 : 0;
    cmMsg.ff = usr->coopFF ? 1 : 0;
    strncpy(cmMsg.campaign, _campaignEnv.c_str(), sizeof(cmMsg.campaign) - 1);
    cmMsg.inGame = _levelInfo.LevelID;
    cmMsg.hostMap = usr->coopMap ? 1 : 0;
    NetSendMessage(&cmMsg, sizeof(cmMsg), name, true);

    // COOP4: the copilots already playing wait too (the broadcast skips the new one)
    if ( _netDriver->GetPlayerCount() > 2 )
    {
        CoopSendPause(true);
        _coopJipPausedOthers = true;
    }

    log_netlog("COOP JIP: %s connected during level %d (%ds): game held until it is in\n", name.c_str(), _levelInfo.LevelID, _timeStamp / 1000);
    return true;
}

// Host: what RECVMSG_CREATEPLAYER gives a player in the lobby (one that waited for its turn to join
// and the level ended meanwhile)
void NC_STACK_ypaworld::CoopJipLobbyWelcome(const std::string &name)
{
    UserData *usr = _GameShell;

    uamessage_welcome wlcmMsg;
    wlcmMsg.owner = 0;
    wlcmMsg.msgID = UAMSG_WELCOME;
    wlcmMsg.fraction = usr->SelectedFraction;
    wlcmMsg.rdy = usr->rdyStart;
    NetSendMessage(&wlcmMsg, sizeof(wlcmMsg), name, true);

    if ( usr->netLevelID )
        SendCRC(usr->netLevelID);

    usr->CoopSendMode();
    log_netlog("COOP JIP: %s could not join the level, it is in the lobby\n", name.c_str());
}

// Host: one join ended (in or cancelled); the next one waiting, or the game goes on for everybody
void NC_STACK_ypaworld::CoopJipNext()
{
    while ( !_coopJipQueue.empty() && _coopJipState == COOPJIP_NONE )
    {
        std::string name = _coopJipQueue.front();
        _coopJipQueue.erase(_coopJipQueue.begin());

        if ( !_netDriver->IsPlayer(name) )
            continue;

        if ( !CoopJipBegin(name) )
            CoopJipLobbyWelcome(name);
    }

    if ( _coopJipState != COOPJIP_NONE || !_coopJipPausedOthers )
        return;

    _coopJipPausedOthers = false;
    if ( !_coopJipWasPaused && _levelInfo.State == TLevelInfo::STATE_PLAYING )
        CoopSendPause(false);
}

void NC_STACK_ypaworld::CoopJipSendLevel(const std::string &name)
{
    if ( _coopJipState != COOPJIP_WAITREQ || StriCmp(name, _coopJipName) )
    {
        log_netlog("COOP JIP: level request from %s ignored (state %d, joining '%s')\n", name.c_str(), _coopJipState, _coopJipName.c_str());
        return;
    }

    const std::string file = "save:coopjip_out.tmp";
    if ( !CoopJipWrite(file) )
    {
        CoopJipAbort("the level state could not be written");
        return;
    }

    std::string txt;
    FSMgr::FileHandle *fil = uaOpenFileAlloc(file, "rb");
    if ( fil )
    {
        char buf[4096];
        size_t rd;
        while ( (rd = fil->read(buf, sizeof(buf))) > 0 )
            txt.append(buf, rd);
        delete fil;
    }

    if ( txt.empty() )
    {
        CoopJipAbort("the level state is empty");
        return;
    }

    // Nobody but the copilot itself is "in" a unit on its machine (it takes the
    // station after loading); the savegame keeps my own player's unit and view.
    auto replaceAll = [&txt](const std::string &a, const std::string &b)
    {
        for ( size_t pos = txt.find(a); pos != std::string::npos; pos = txt.find(a, pos + b.size()) )
            txt.replace(pos, a.size(), b);
    };
    replaceAll("viewer         = yes", "viewer         = no");
    replaceAll("user           = yes", "user           = no");

    static uamessage_coopHistory jdMsg; // pieces of a byte stream
    size_t off = 0;
    int pieces = 0;
    // UA_TESTJIPDISORDER=1: one piece goes after the LOAD, as when it is lost and sent again (the network
    // delivers each message when it is complete, not in the order sent)
    const bool testDisorder = SDL_getenv("UA_TESTJIPDISORDER") != NULL;
    size_t heldOff = 0, heldLen = 0;
    do
    {
        jdMsg.msgID = UAMSG_COOPJIPDATA;
        jdMsg.owner = _GameShell->netPlayerOwner;
        jdMsg.total = txt.size();
        jdMsg.offset = off;
        jdMsg.len = std::min(txt.size() - off, sizeof(jdMsg.data));
        memcpy(jdMsg.data, txt.data() + off, jdMsg.len);

        if ( testDisorder && pieces == 5 )
        {
            heldOff = off;
            heldLen = jdMsg.len;
        }
        else
            NetSendMessage(&jdMsg, offsetof(uamessage_coopHistory, data) + jdMsg.len, name, true);
        off += jdMsg.len;
        pieces++;
    }
    while ( off < txt.size() );

    uamessage_load lvlMsg;
    lvlMsg.msgID = UAMSG_LOAD;
    lvlMsg.owner = 0;
    lvlMsg.level = _levelInfo.LevelID;
    NetSendMessage(&lvlMsg, sizeof(lvlMsg), name, true);

    if ( heldLen )
    {
        jdMsg.offset = heldOff;
        jdMsg.len = heldLen;
        memcpy(jdMsg.data, txt.data() + heldOff, heldLen);
        NetSendMessage(&jdMsg, offsetof(uamessage_coopHistory, data) + heldLen, name, true);
    }

    _coopJipState = COOPJIP_WAITSYNC;
    log_netlog("COOP JIP: sent level %d to %s (%d bytes in %d pieces) and LOAD\n", _levelInfo.LevelID, name.c_str(), (int)txt.size(), pieces);
}

void NC_STACK_ypaworld::CoopJipFinish()
{
    std::string name = _coopJipName;

    _netDriver->SetBroadcastExclude("");
    _coopJipState = COOPJIP_NONE;
    _coopJipName.clear();
    _coopJipRelease = true;

    // what it would have got at the start of the level: my READY TO PLAY
    uamessage_syncgame syncMsg;
    syncMsg.owner = _GameShell->netPlayerOwner;
    syncMsg.msgID = UAMSG_SYNCGM;
    syncMsg.hostID = _userRobo ? _userRobo->_gid : 0;

    if ( _userRobo )
    {
        int gn = 0;
        for ( NC_STACK_ypabact *bct : _userRobo->_kidList )
        {
            if ( gn >= 8 )
                break;

            if ( bct->_bact_type == BACT_TYPES_GUN && ((NC_STACK_ypagun *)bct)->IsRoboGun() )
            {
                syncMsg.gun[gn] = bct->_gid;
                gn++;
            }
        }
    }
    NetSendMessage(&syncMsg, sizeof(syncMsg), name, true);

    if ( _coopJipWasPaused )
        CoopSendPause(true); // we were paused: so is it

    log_netlog("COOP JIP: %s is in the level (%u ms), the game goes on\n", name.c_str(), (unsigned)(SDL_GetTicks() - _coopJipTicks));

    CoopJipNext();
}

void NC_STACK_ypaworld::CoopJipAbort(const char *why)
{
    if ( _coopJipState == COOPJIP_NONE )
        return;

    log_netlog("COOP JIP: %s's join cancelled: %s\n", _coopJipName.c_str(), why);

    _netDriver->SetBroadcastExclude("");
    _coopJipState = COOPJIP_NONE;
    _coopJipName.clear();
    _coopJipRelease = true;

    CoopJipNext();
}

void NC_STACK_ypaworld::CoopJipFrame()
{
    if ( _coopJipState == COOPJIP_NONE )
        return;

    // it says nothing while it loads: not a dead connection
    _GameShell->netPlayers[0].LastMessageTime = _updateMessage.gTime;

    if ( !_netDriver->IsPlayer(_coopJipName) )
        CoopJipAbort("it is not in the session any more");
    else if ( SDL_GetTicks() - _coopJipTicks > 120000 )
        CoopJipAbort("no answer in 2 minutes");
}

// Copilot, in the lobby: the host plays a level; ask for it once I am ready
// (same campaign, a faction that is not the host's)
void NC_STACK_ypaworld::CoopJipShellFrame()
{
    UserData *usr = _GameShell;

    // COOP 08-11: the settings the host sends before the level (units, upgrades, buddies) are sent once; with a
    // bad network a piece may run out of resends and never come. Ask for them again every 4 s while waiting
    if ( _coopJipLoadWait && !usr->isHost && _coopSettingsGot.bytes > 0 && _coopSettingsGot.bytes < _coopSettingsIn.size()
         && SDL_GetTicks() - _coopJipLoadTicks > 3000 && SDL_GetTicks() - _coopSettingsAskTicks > 4000 && _netDriver )
    {
        _coopSettingsAskTicks = SDL_GetTicks();
        uamessage_coopJip m;
        m.msgID = UAMSG_COOPJIP;
        m.owner = 0;
        m.cmd = 2;
        m.level = _coopJipLoadWait;
        NetBroadcastMessage(&m, sizeof(m), true);
        _netDriver->FlushBroadcastBuffer();
        log_netlog("COOP: units/upgrades/buddies incomplete (%d of %d bytes), asking the host again\n", (int)_coopSettingsGot.bytes, (int)_coopSettingsIn.size());
    }

    // the network gives a message up after two full resends (15 s each): do not stay here for ever and do
    // not load the level without the state
    if ( _coopJipLoadWait && SDL_GetTicks() - _coopJipLoadTicks > 45000 )
    {
        log_netlog("COOP JIP: the whole state never came (%d of %d bytes), leaving\n", (int)_coopJipBytes, (int)_coopJipIn.size());
        CoopJipInReset();
        usr->yw_netcleanup();
        usr->ShowMenuMsgBox(0, "The game state did not arrive from the host.", "Join the game again.", true);
        return;
    }

    // Copilot with no faction: it takes them from the host's level in its own campaign's list, and a Metropolis
    // Dawn level is not there before it changes campaign. Any but the host's: it only marks "not the station"
    if ( !usr->isHost && _isNetGame && _netDriver && !usr->SelectedFraction && usr->netSelMode == UserData::NETSCREEN_INSESSION
         && usr->netCoopMode == UserData::NETMODE_COOPCAMPAIGN && _campaignNext.empty() )
    {
        usr->SelectedFraction = World::OWNER_GHOR_BIT;
        usr->FreeFraction = World::OWNER_MYKO_BIT | World::OWNER_TAER_BIT;

        uamessage_fraction frMsg;
        frMsg.msgID = UAMSG_FRACTION;
        frMsg.freefrac = 0;
        frMsg.newfrac = usr->SelectedFraction;
        frMsg.owner = usr->netPlayerOwner;
        NetBroadcastMessage(&frMsg, sizeof(frMsg), true);
        log_netlog("COOP: copilot without faction after the campaign change, taking one\n");
    }

    if ( !_coopJipExpect || _coopJipReqSent || usr->isHost || !_isNetGame || !_netDriver )
        return;

    if ( usr->netSelMode != UserData::NETSCREEN_INSESSION || usr->netCoopMode != UserData::NETMODE_COOPCAMPAIGN )
        return;

    if ( !_campaignNext.empty() ) // switching to the host's campaign first
        return;

    if ( usr->SelectedFraction == World::OWNER_RESIST_BIT || usr->SelectedFraction == 0 )
        return; // the station's; the host's WELCOME changes it

    uamessage_coopJip m;
    m.msgID = UAMSG_COOPJIP;
    m.owner = 0;
    m.cmd = 1;
    m.level = _coopJipExpect;
    NetBroadcastMessage(&m, sizeof(m), true);
    _netDriver->FlushBroadcastBuffer();

    CoopJipInReset();
    _coopJipReqSent = true;
    log_netlog("COOP JIP: asked the host for level %d\n", _coopJipExpect);
}

// Messages that need a level loaded (units, sectors, the station)
static bool yw_netIsLevelMsg(uint32_t msgID)
{
    switch ( msgID )
    {
    case UAMSG_NEWVHCL:
    case UAMSG_DESTROYVHCL:
    case UAMSG_NEWLEADER:
    case UAMSG_NEWWEAPON:
    case UAMSG_SETSTATE:
    case UAMSG_VHCLDATA_I:
    case UAMSG_VHCLDATA_E:
    case UAMSG_DEAD:
    case UAMSG_VHCLENERGY:
    case UAMSG_SECTORENERGY:
    case UAMSG_STARTBUILD:
    case UAMSG_BUILDINGVHCL:
    case UAMSG_VIEWER:
    case UAMSG_HOSTDIE:
    case UAMSG_UPGRADE:
    case UAMSG_REQUPDATE:
    case UAMSG_UPDATE:
    case UAMSG_IMPULSE:
    case UAMSG_REORDER:
    case UAMSG_STARTPLASMA:
    case UAMSG_ENDPLASMA:
    case UAMSG_STARTBEAM:
    case UAMSG_ENDBEAM:
    case UAMSG_COOPORDER:
    case UAMSG_COOPSTATE:
    case UAMSG_COOPTARGETS:
    case UAMSG_COOPDRIVE:
    case UAMSG_COOPLOG:
        return true;

    default:
        return false;
    }
}

void yw_HandleNetMsg(NC_STACK_ypaworld *yw)
{
    UserData *usr = yw->_GameShell;

    uint32_t upd_time;

    if ( SPEED_DOWN_NET )
        upd_time = 1400;
    else
        upd_time = usr->update_time_norm;

    if ( yw->_timeStamp - yw->_netUpdateTimeStamp > upd_time && usr->netProblem != 1 )
    {
        uamessage_vhclData *vhcldata;
        if ( yw->_netInterpolate )
        {
            vhcldata = &vhcldata_interpolate;
            vhcldata_interpolate.msgID = UAMSG_VHCLDATA_I;
        }
        else
        {
            vhcldata = &vhcldata_exact;
            vhcldata_exact.msgID = UAMSG_VHCLDATA_E;
        }

        vhcldata->tstamp = yw->_timeStamp;

        // One message per station this machine simulates (COOP campaign: also the AI ones)
        std::vector<NC_STACK_ypabact *> sendRobos;
        if ( yw->_coopCampaign )
        {
            for( NC_STACK_ypabact* &robo : yw->_unitsList)
            {
                if ( robo->_bact_type == BACT_TYPES_ROBO && yw->IsLocalAuthority(robo) )
                    sendRobos.push_back(robo);
            }
        }
        else
        {
            for( NC_STACK_ypabact* &robo : yw->_unitsList)
            {
                if ( yw->_userRobo == robo )
                {
                    sendRobos.push_back(robo);
                    break;
                }
            }

            if ( sendRobos.empty() && !yw->_coopCopilot )
                log_netlog("CollectVehicleData: My Robo doesn't exist!\n");
        }

        for ( NC_STACK_ypabact *robo : sendRobos )
        {
            if ( !yw_prepareVHCLData(yw, vhcldata, robo) )
                continue;

            if ( yw->_netInterpolate )
                vhcldata->hdr.size = ((char *)&vhcldata_interpolate.data[ vhcldata->hdr.number ]) - ((char *)vhcldata);
            else
                vhcldata->hdr.size = ((char *)&vhcldata_exact.data[ vhcldata->hdr.number ]) - ((char *)vhcldata);

            vhcldata->hdr.diffTime = yw->_timeStamp - yw->_netUpdateTimeStamp;

            yw->NetBroadcastMessage(vhcldata, vhcldata->hdr.size, false);
        }

        yw->CoopSendState(); // COOP: batteries of the shared station for the copilot
        yw->CoopDriveSendState(); // COOP: the unit the copilot drives
        yw->CoopDriveSendEcho();  // COOP: and its energy, back to it (after VHCLDATA and COOPSTATE: it corrects them)

        static int coopTgtTick = 0;
        if ( (++coopTgtTick & 1) == 0 )
            yw->CoopSendTargets(); // COOP: lines on the copilot map

        yw->_netUpdateTimeStamp = yw->_timeStamp;
    }

    if ( usr->isHost )
    {
        if ( yw->_isNetGameStarted )
        {
            if ( usr->sendScoreCountDown < 0 )
            {
                uamessage_score scoreMsg;
                scoreMsg.owner = usr->netPlayerOwner;
                scoreMsg.msgID = UAMSG_SCORE;

                for(int i = 0; i < 8; i++)
                    scoreMsg.status[i] = yw->_gameplayStats[i];

                yw->NetBroadcastMessage(&scoreMsg, sizeof(scoreMsg), false);

                usr->sendScoreCountDown = 1500;
            }
            else
            {
                usr->sendScoreCountDown -= usr->DTime;
            }

        }
    }

    uint32_t msgcount = 0;
    std::string err_sender;

    windp_recvMsg recvMsg;

    while ( yw->_netDriver->Recv(&recvMsg) )
    {
        if (recvMsg.msgType != RECVMSG_NONE)
        {
            usr->netrecv_count += recvMsg._data.size();

            msgcount++;

            if ( yw->_levelInfo.State != TLevelInfo::STATE_ABORTED || !yw->_isNetGameStarted )
            {
                if ( yw->_netDriver->GetPlayerCount() * 10 >= msgcount )
                {
                    yw->_netInfoOverkill = false;
                }
                else
                {
                    yw->_netInfoOverkill = true;
                    log_netlog("Info overkill !!! (msg-count %d at %ds)\n", msgcount, yw->_timeStamp / 1000);
                    usr->problemTimer = 4000;
                }

                err_sender[0] = 0;

                switch ( recvMsg.msgType )
                {
                case RECVMSG_CREATEPLAYER:
                {
                    // COOP campaign: a copilot comes in while I play a level
                    if ( yw->CoopJipBegin(recvMsg.senderName) )
                    {
                        int plid = yw->_netDriver->GetPlayerCount();
                        if ( plid > 0 )
                        {
                            usr->lobbyPlayers[plid - 1].Name = recvMsg.senderName;
                            usr->lobbyPlayers[plid - 1].Welcomed = true;
                        }
                        break;
                    }

                    if ( usr->isHost && usr->remoteMode && usr->netSelMode == UserData::NETSCREEN_INSESSION )
                    {
                        if ( usr->netLevelID > 0 && usr->netLevelID < 256 )
                        {
                            uamessage_lobbyInit lbyMsg;
                            strncpy(lbyMsg.hostName, usr->netPlayerName.c_str(), 64);
                            lbyMsg.msgID = UAMSG_LOBBYINIT;
                            lbyMsg.lvlID = usr->netLevelID;
                            lbyMsg.owner = 0;

                            yw->NetBroadcastMessage(&lbyMsg, sizeof(lbyMsg), true);
                        }
                    }

                    uamessage_welcome wlcmMsg;
                    wlcmMsg.owner = 0;
                    wlcmMsg.msgID = UAMSG_WELCOME;
                    wlcmMsg.fraction = usr->SelectedFraction;
                    wlcmMsg.rdy = usr->rdyStart;

                    yw->NetSendMessage(&wlcmMsg, sizeof(wlcmMsg), recvMsg.senderName, true);

                    if ( usr->netLevelID )
                        yw->SendCRC(usr->netLevelID);

                    if ( usr->isHost )
                        usr->CoopSendMode();

                    int plid = yw->_netDriver->GetPlayerCount();

                    
                    usr->lobbyPlayers[plid - 1].Name = recvMsg.senderName;
                    usr->lobbyPlayers[plid - 1].Welcomed = true;
                }
                break;

                case RECVMSG_DESTROYPLAYER:
                {
                    bool itisI = false;
                    bool plFound = false;

                    if ( yw->_isCoop )
                    {
                        yw->CoopViewForget(recvMsg.senderName); // COOP4: its "in this unit" marks
                        // the same name may come back at once (netlib drops the old connection then): as a
                        // new one in the roster, so it gets the others' marks again (CoopRosterTick)
                        for (std::string &r : yw->_coopRoster)
                        {
                            if ( !StriCmp(r, recvMsg.senderName) )
                                r.clear();
                        }
                    }

                    for (auto it = yw->_coopJipQueue.begin(); it != yw->_coopJipQueue.end(); )
                    {
                        if ( !StriCmp(*it, recvMsg.senderName) )
                            it = yw->_coopJipQueue.erase(it);
                        else
                            ++it;
                    }

                    if ( yw->_coopJipState != NC_STACK_ypaworld::COOPJIP_NONE && !StriCmp(recvMsg.senderName, yw->_coopJipName) )
                        yw->CoopJipAbort("it left the session");

                    // COOP: my name in the session can be NAME.1234 (the old me was still there when I came
                    // back): the destroy of the old NAME is not mine
                    const std::string myNetName = yw->_netDriver->GetMyName();
                    if ( !StriCmp(myNetName.empty() ? usr->netPlayerName : myNetName, recvMsg.senderName) )
                    {
                        itisI = true;
                        yw->_levelInfo.State = TLevelInfo::STATE_ABORTED;
                    }

                    for(size_t i = 0; i < usr->lobbyPlayers.size(); i++)
                    {
                        if ( !StriCmp(usr->lobbyPlayers[i].Name, recvMsg.senderName) )
                        {
                            for (size_t j = i; j < usr->lobbyPlayers.size() - 1; j++)
                                usr->lobbyPlayers[j] = usr->lobbyPlayers[ j + 1 ];

                            plFound = true;
                            break;
                        }
                    }

                    log_netlog(">>> Received a destroy player for %s at %d (net type %d)\n", recvMsg.senderName.c_str(), yw->_timeStamp / 1000, recvMsg.leaveType);

                    // COOP 24-11: the ones who stay see who left and why (before, nothing on screen)
                    if ( !itisI && plFound && !usr->HasInited && yw->_isNetGameStarted && (yw->_isCoop || yw->_coopCampaign)
                         && yw->_levelInfo.State != TLevelInfo::STATE_COMPLETED && yw->_levelInfo.State != TLevelInfo::STATE_ABORTED )
                        yw->CoopNoteLeave(recvMsg.senderName, recvMsg.leaveType);

                    if ( !usr->HasInited && plFound)
                    {
                        for ( UserData::TNetPlayerData &pl : usr->netPlayers )
                        {
                            if ( !StriCmp(pl.Name, recvMsg.senderName) )
                            {
                                if ( pl.Status != 3 )
                                    pl.Status = 4;
                                break;
                            }
                        }

                        if ( !yw->_isNetGameStarted && !itisI )
                        {
                            if ( usr->netProblem != 3 )
                            {
                                usr->netProblem = 4;
                                usr->netProblemCountDown = 15000;
                            }
                        }

                        yw_cleanPlayer(yw, recvMsg.senderName, 0, 0);
                    }
                    else
                    {
                        if ( plFound )
                            log_netlog("    but netgame was not startet!\n");
                        else
                            log_netlog("    but the player doesn't exist anymore!\n");
                    }
                }
                break;

                case RECVMSG_HOST:
                    usr->isHost = true;
                    if ( !yw->_isNetGameStarted )
                    {
                        int v70 = 0;
                        yw->_netDriver->LockSession(&v70);

                        usr->rdyStart = true;
                        usr->blocked = false;

                        int32_t index = yw->_netDriver->GetMyIndex();
                        if ( index != -1 )
                            usr->lobbyPlayers[index].Ready = true;
                    }
                    break;

                case RECVMSG_NORMAL:
                {
                    size_t msgSizes = 0;
                    uint32_t msgcnt = 0;

                    while ( 1 )
                    {
                        msgcnt++;

                        if ( msgcnt > 100 )
                        {
                            log_netlog("Strange Number of Messages (>100)\n");
                            break;
                        }

                        uint32_t msgID = ((uamessage_base *)recvMsg.data)->msgID;
                        HNDL_MSG[ msgcnt ] = msgID;

                        size_t msg_size = yw_handleNormMsg(yw, &recvMsg, &err_sender);

                        if ( !msg_size )
                        {
                            log_netlog("    unknown message was number %d and message before was type %d\n", msgcnt, HNDL_MSG[ msgcnt - 1 ]);
                            log_netlog("    current offset is %d, size is %d\n", msgSizes, recvMsg._data.size());
                            break;
                        }

                        if ( msg_size < sizeof(uamessage_base) )
                        {
                            log_netlog("Error: Message %d has strange size %d!\n", msgID, msg_size);
                            break;
                        }


                        msgSizes += msg_size;

                        if ( msgSizes >= recvMsg._data.size() )
                            break;
                        else
                            recvMsg.data = (char *)recvMsg.data + msg_size;
                    }
                    if (msgcnt == 1)
                        printf("RECVMSG_NORMAL ID %d\n", HNDL_MSG[1]);
                    printf("RECVMSG_NORMAL msgcnt %d\n", msgcnt);

                    std::string crpt = yw_corruptionCheck(usr);
                    if ( !crpt.empty() )
                        err_sender = crpt;
                }
                break;

                default:
                    break;
                }

                // COOP join in progress: units that were dying on the host when it wrote
                // the level state may still be talked about; no full update for that
                if ( !err_sender.empty() && yw->_coopJipGraceUntil && yw->_timeStamp < yw->_coopJipGraceUntil )
                {
                    log_netlog("COOP JIP: update request to %s skipped (just joined, %ds)\n", err_sender.c_str(), yw->_timeStamp / 1000);
                    err_sender.clear();
                }

                if ( !err_sender.empty() )
                {
                    for (UserData::TNetPlayerLobbyData &pl : usr->lobbyPlayers)
                    {
                        if (StriCmp(pl.Name, err_sender) == 0)
                        {
                            if ( pl.UpdateCountDown == 0 )
                            {
                                log_netlog("Drastic Error: Request Update from %s\n", err_sender.c_str());

                                uamessage_requpdate updMsg;
                                updMsg.msgID = UAMSG_REQUPDATE;
                                updMsg.owner = usr->netPlayerOwner;

                                yw->NetSendMessage(&updMsg, sizeof(updMsg), err_sender, true);

                                pl.UpdateCountDown = 2000;
                            }
                            break;
                        }
                    }
                }
            }
        }
    }

    usr->netrecv_time += yw->_updateMessage.frameTime;

    if ( usr->netrecv_time > 3000 )
    {
        if ( usr->netrecv_time )
        {
            usr->netrecv_speed = 1000 * usr->netrecv_count / usr->netrecv_time;
            usr->netsend_speed = 1000 * usr->netsend_count / usr->netrecv_time;
        }

        if ( usr->netrecv_bpsMin )
        {
            if ( usr->netrecv_bpsMin > usr->netrecv_speed )
                usr->netrecv_bpsMin = usr->netrecv_speed;
        }
        else
        {
            usr->netrecv_bpsMin = usr->netrecv_speed;
        }

        if ( usr->netsend_bpsMin )
        {
            if ( usr->netsend_bpsMin > usr->netsend_speed )
                usr->netsend_bpsMin = usr->netsend_speed;
        }
        else
        {
            usr->netsend_bpsMin = usr->netsend_speed;
        }

        if ( usr->netrecv_bpsMax < usr->netrecv_speed )
            usr->netrecv_bpsMax = usr->netrecv_speed;

        if ( usr->netsend_bpsMax < usr->netsend_speed )
            usr->netsend_bpsMax = usr->netsend_speed;

        usr->netsend_bpsAvr = (usr->netsend_bpsAvr * usr->net_gcnt + usr->netsend_speed) / (usr->net_gcnt + 1);
        usr->netrecv_bpsAvr = (usr->netrecv_bpsAvr * usr->net_gcnt + usr->netrecv_speed) / (usr->net_gcnt + 1);

        if ( usr->net_packet_cnt )
            usr->net_packet_size = usr->netsend_count / usr->net_packet_cnt;

        usr->net_packet_avr = (usr->net_packet_avr * usr->net_gcnt + usr->net_packet_size) / (usr->net_gcnt + 1);

        usr->net_gcnt++;

        usr->netrecv_count = 0;
        usr->netsend_count = 0;
        usr->net_packet_cnt = 0;
        usr->netrecv_time = 0;
    }
}



bool NC_STACK_ypaworld::yw_NetSetHostStations(const std::vector<MapRobo> &Robos)
{
    _levelInfo.OwnerMask = 0;
    _levelInfo.UserMask = 0;

    _isCoop = _GameShell->netCoopMode != UserData::NETMODE_NORMAL;
    _coopCopilot = false;
    _coopLeaveNotes.clear();
    _coopQuitNames.clear();
    _coopRemoteOrder = false;
    _coopStateTimer = 0;
    _coopDriveID = 0;
    _coopDriveSession = 0;
    _coopDriveDenied = 0;
    _coopDriveScope = 0;
    // COOP4: each player keeps its slot (colour, log name) for the whole session. Cleared, the slots went by who
    // reached the host first in each level: the copilot and the bot swapped colours from one level to the next
    // (19-11). A name no longer in the session is reused by CoopSlotOf for whoever comes
    for (TCoopPlayer &p : _coopPlayers)
    {
        const std::string name = p.Name;
        p = TCoopPlayer();
        p.Name = name;
    }

    if ( _isCoop )
    {
        log_netlog("COOP: shared Resistance station mode\n");

        // Positions went out every 400 ms and the other side shows the previous
        // one while it moves towards the new: units looked up to ~1 s late.
        _GameShell->update_time_norm = 100;
        _GameShell->flush_time_norm = 100;
    }

    for (size_t i = 0; i < _GameShell->netPlayers.size(); i++)
    {
        UserData::TNetPlayerData &pl = _GameShell->netPlayers[i];
        pl.Ready = false;
        pl.Owner = i;
    }
    _coopReadyBy.clear();

    const MapRobo *selHost = NULL;

    int owner = 0;

    // COOP: all 44 levels of the Resistance have owner 1 first; Metropolis Dawn is played as Ghorkov or
    // Taerkasten and owner 1 is an enemy. Multiplayer maps keep 1
    _coopStationOwner = (_coopCampaign && !Robos.empty()) ? Robos.front().Owner : 1;

    if ( _coopCampaign )
    {
        // COOP campaign: the stations are the level ones (AI budgets, squads...),
        // created the same way on both machines so that the ids match.
        log_netlog("COOP: campaign level, %d stations\n", (int)Robos.size());

        for (UserData::TNetPlayerData &pl : _GameShell->netPlayers)
            pl.Name.clear();

        // Join in progress: the stations come with the host's level state (CoopJipLoadWorld)
        if ( !_coopJipLoading && !_coopFinLoading ) // (and a level already won: from the .fin)
            yw_createRobos(Robos);

        // The station guns are created before the station gets its owner
        for ( NC_STACK_ypabact *robo : _unitsList )
        {
            if ( robo->_bact_type != BACT_TYPES_ROBO )
                continue;

            for ( NC_STACK_ypabact *kid : robo->_kidList )
                kid->_owner = robo->_owner;
        }
    }

    for ( const TDPPlayerData &plData :  _netDriver->GetPlayersData() )
    {
        if ( !_coopCampaign && (size_t)plData.Index >= Robos.size() )
        {
            log_netlog("No Robo declared for player %d\n", Robos.size());
            return false;
        }

        int selFraction;

        if ( plData.IsItMe() )
        {
            selFraction = _GameShell->SelectedFraction;
        }
        else
        {
            selFraction = _GameShell->lobbyPlayers[plData.Index].NetFraction;
        }

        // COOP campaign: the host has the station, whatever the messages said. With a faction lost or late, both
        // believed they had it and waited for each other for ever
        if ( _coopCampaign )
        {
            // COOP4: for a copilot, the host is the first of the session (it made it: ZNDSingle::Start), not "any
            // other one": with 3, the second copilot took the first one as the station and never got in
            const bool theHost = _GameShell->isHost ? plData.IsItMe() : (plData.Index == 0 && !plData.IsItMe());
            const int shouldBe = theHost ? World::OWNER_RESIST_BIT : World::OWNER_GHOR_BIT;
            if ( (selFraction == World::OWNER_RESIST_BIT) != theHost || selFraction == 0 )
            {
                log_netlog("COOP: faction of %s was %d, taken as %s\n", plData.name.c_str(), selFraction, theHost ? "the station" : "copilot");
                selFraction = shouldBe;
                if ( plData.IsItMe() )
                    _GameShell->SelectedFraction = shouldBe;
            }
        }

        if ( selFraction == 0 )
        {
            log_netlog("Error no race for robo %s found\n", plData.name.c_str());
            return false;
        }

        switch ( selFraction )
        {
        case World::OWNER_RESIST_BIT:
            owner = 1;
            break;
        case World::OWNER_GHOR_BIT:
            owner = 6;
            break;
        case World::OWNER_MYKO_BIT:
            owner = 3;
            break;
        case World::OWNER_TAER_BIT:
            owner = 4;
            break;
        default:
            break;
        }

        selHost = NULL;
        _GameShell->lobbyPlayers[plData.Index].Owner = owner;

        if ( _coopCampaign )
        {
            // COOP campaign: the levels use all owners 1..7, so the copilot gets
            // owner 0 as network identity (no station has it).
            owner = (selFraction == World::OWNER_RESIST_BIT) ? _coopStationOwner : 0;

            _GameShell->lobbyPlayers[plData.Index].Owner = owner;
            _GameShell->netPlayers[owner].Name = plData.name;

            if ( plData.IsItMe() )
            {
                _GameShell->netPlayerOwner = owner;
                _coopCopilot = (owner == 0);
            }

            log_netlog("COOP: %s is %s (net owner %d)%s\n", plData.name.c_str(), owner ? "the station" : "copilot", owner, plData.IsItMe() ? " <- me" : "");
            continue;
        }

        if ( _isCoop && selFraction != World::OWNER_RESIST_BIT )
        {
            // Copilot: no station of its own. Its fraction owner is kept only
            // as network identity; it commands the Resistance station.
            _GameShell->netPlayers[owner].Name = plData.name;

            if ( plData.IsItMe() )
            {
                _coopCopilot = true;
                _GameShell->netPlayerOwner = owner;
            }

            log_netlog("COOP: %s is copilot (net owner %d)%s\n", plData.name.c_str(), owner, plData.IsItMe() ? " <- me" : "");
            continue;
        }

        for ( const MapRobo &host: Robos )
        {
            if ( owner == host.Owner )
            {
                selHost = &host;
                break;
            }
        }

        if ( !selHost )
        {
            log_netlog("Oh! No owner %d specified in LDF, but somebody wanted to play it!\n", owner);
            return false;
        }

        vec3d place(selHost->Pos);

        _GameShell->netPlayers[owner].Name = plData.name;

        ypaworld_arg136 arg136;
        arg136.stPos = place.X0Z() - vec3d::OY(30000.0);
        arg136.vect = vec3d::OY(50000.0);
        arg136.flags = 0;

        ypaworld_func136(&arg136);

        if ( arg136.isect )
            place.y += arg136.isectPos.y;
        else
            log_netlog("Warning: Robo placed without y-correction\n");

        ypaworld_arg146 arg146;
        switch ( selFraction )
        {
        case World::OWNER_RESIST_BIT:
            arg146.vehicle_id = 56;
            break;
        case World::OWNER_GHOR_BIT:
            arg146.vehicle_id = 57;
            break;
        case World::OWNER_MYKO_BIT:
            arg146.vehicle_id = 58;
            break;
        case World::OWNER_TAER_BIT:
            arg146.vehicle_id = 60;
            break;
        default:
            break;
        }
        arg146.pos = place;

        NC_STACK_ypabact *hostObj = ypaworld_func146(&arg146);

        if ( !hostObj )
        {
            log_netlog("NetPlaceRobos: Unable to create robo (owner %d, type %d)\n", plData.Index + 1, arg146.vehicle_id);
            return false;
        }

        hostObj->_owner = owner;
        hostObj->_gid |= owner << 24;

        _levelInfo.OwnerMask |= 1 << owner;

        for (NC_STACK_ypabact* &bct :  hostObj->_kidList)
        {
            bct->_gid |= owner << 24;
            bct->_owner = owner;
        }

        if ( plData.IsItMe() )
        {
            hostObj->setBACT_viewer(true);
            hostObj->setBACT_inputting(true);
            _GameShell->netPlayerOwner = owner;
            _levelInfo.UserMask |= 1 << owner;
        }

        ypaworld_func134(hostObj);

        hostObj->setBACT_bactCollisions(1);

        NC_STACK_yparobo *robo = static_cast<NC_STACK_yparobo *>(hostObj);
        robo->setROBO_fillMode(15);

        int enrg = selHost->Energy / 4;

        robo->setROBO_battVehicle(enrg);
        robo->setROBO_battBeam(enrg);
        robo->setROBO_viewAngle(selHost->ViewAngle);

        hostObj->_energy = enrg;
        hostObj->_energy_max = enrg;

        if ( selHost->ReloadConst )
            hostObj->_reload_const = selHost->ReloadConst;
        else
            hostObj->_reload_const = hostObj->_energy_max;
    }

    if ( _isCoop )
    {
        // Window title tells which window is which when testing on one PC
        SDL_Window *win = SDL_GL_GetCurrentWindow();
        if ( win )
            SDL_SetWindowTitle(win, _coopCopilot ? "OpenUA - COOP: COPILOT (guest)" : "OpenUA - COOP: HOST (Resistance)");
    }

    if ( _coopCopilot && !_coopJipLoading && !_coopFinLoading ) // join in progress: after CoopJipLoadWorld
    {
        if ( !yw_getHostByOwner(_coopStationOwner) )
        {
            log_netlog("COOP: nobody plays the Resistance, no station to share!\n");
            return false;
        }

        CoopCopilotTakeStation();
    }

    return true;
}



size_t NC_STACK_ypaworld::ypaworld_func179(yw_arg161 *arg)
{
    bact_id = 0x10000;

    // this level's log starts here (CoopArchiveLevelLog)
    _coopLogLevelStart = yw_coopLogSize();

    // nothing chosen or asked for from a level before
    _activeCmdrRemapIndex = -1;
    _activeCmdrID = 0;
    _cmdrIdToSelect = -1;
    _coopSquadsPending = 0;
    if ( SDL_getenv("UA_TESTSTALEIDX") ) // the index a level before could leave (see sub_4C40AC)
        _activeCmdrRemapIndex = 5000;
    
    _particles.Clear();

    TLevelDescription proto;
    bool loadOK = false;

    // COOP: a campaign level (not a multiplayer one) is played with the campaign
    // rules; the station machine runs every station, the copilot mirrors them.
    _coopEndSent = false;
    _coopEndAcked = false;
    _coopHistoryIn.clear();
    _coopHistoryDone = false;
    _coopEndFromStation = false;
    _coopBackToLobby = false;
    CoopClearKills();
    for (std::string &nm : _coopNames)
        nm.clear();
    _coopEndState = 0;
    _coopHostHeardTicks = SDL_GetTicks(); // COOP: the copilot counts the host's silence from here
    _coopCampaign = _GameShell->netCoopMode == UserData::NETMODE_COOPCAMPAIGN &&
                    _globalMapRegions.MapRegions[ arg->lvlID ].Status != TMapRegionInfo::STATUS_NETWORK;

    // Join in progress: the host sent the running level's state for this level
    _coopJipLoading = _coopJipUse && _coopCampaign && !_GameShell->isHost
                      && _coopJipLevel == arg->lvlID && !_coopJipIn.empty();
    if ( _coopJipUse && !_coopJipLoading )
        log_netlog("COOP JIP: level state not used (level %d, state for %d, %d bytes)\n", arg->lvlID, _coopJipLevel, (int)_coopJipIn.size());
    _coopJipUse = false;
    _coopJipGraceUntil = 0;
    if ( _coopJipLoading )
        log_netlog("COOP JIP: joining level %d in progress (%d bytes of state)\n", arg->lvlID, (int)_coopJipIn.size());

    // COOP 24-11: a level already won starts from the host's .fin, as in one player. The host decided it in
    // CoopSendSettings; the copilot got it with the settings. A join in progress uses the running level instead.
    if ( _coopCampaign && !_GameShell->isHost )
        CoopTakeFinFromSettings();
    _coopFinLoading = _coopCampaign && !_coopJipLoading && _coopFinLevel == arg->lvlID && !_coopFinText.empty();
    if ( _coopFinLoading )
    {
        _coopJipIn.assign(_coopFinText.begin(), _coopFinText.end()); // CoopJipLoadWorld reads it from there
        log_netlog("COOP FIN: level %d starts from the host's .fin (%d bytes)\n", arg->lvlID, (int)_coopFinText.size());
    }
    else if ( _coopCampaign && !_GameShell->isHost && !_coopJipLoading
              && _globalMapRegions.MapRegions[ arg->lvlID ].Status == TMapRegionInfo::STATUS_COMPLETED )
        log_netlog("COOP FIN: level %d is won here but no .fin came from the host, it starts anew\n", arg->lvlID);
    _coopFinText.clear();
    _coopFinLevel = 0;

    // COOP campaign: the copilot takes the host's units/upgrades/buddies (the
    // level file may change them further, as in the campaign)
    if ( _coopCampaign && _coopSettingsDone )
        CoopApplySettings();

    if ( LevelCommonLoader(&proto, arg->lvlID, arg->field_4) )
    {
        if ( LoadTypeMap(proto.TypStr) )
        {
            if ( LoadOwnerMap(proto.OwnStr) )
            {
                if ( LoadHightMap(proto.HgtStr) )
                {
                    if ( yw_NetSetHostStations(proto.Robos) )
                    {
                        if ( LoadBlgMap(proto.BlgStr) )
                        {
                            bool jipOK = true;
                            if ( _coopCampaign && _coopJipLoading )
                            {
                                // the host's stations, units, sectors... instead of the level file ones
                                if ( !_coopCopilot )
                                    log_netlog("COOP JIP: I am not the copilot here, cannot join\n");
                                jipOK = _coopCopilot && CoopJipLoadWorld(proto.Robos);

                                if ( jipOK && !yw_getHostByOwner(_coopStationOwner) )
                                {
                                    log_netlog("COOP JIP: no Resistance station in the level state!\n");
                                    jipOK = false;
                                }

                                if ( jipOK )
                                    CoopCopilotTakeStation();
                            }
                            else if ( _coopCampaign && _coopFinLoading )
                            {
                                // a level already won: the host's .fin on every machine, as LoadGame does in one player
                                jipOK = CoopJipLoadWorld(proto.Robos);
                                NC_STACK_ypabact *station = jipOK ? yw_getHostByOwner(_coopStationOwner) : NULL;

                                if ( jipOK && !station )
                                {
                                    log_netlog("COOP FIN: no Resistance station in the .fin!\n");
                                    jipOK = false;
                                }

                                if ( jipOK )
                                {
                                    // no begin_coopjip in a .fin: the next ids as LoadGame leaves them (the same everywhere)
                                    if ( !_coopJipBactId )
                                    {
                                        dword_5A7A80++;
                                        bact_id++;
                                    }
                                    if ( NC_STACK_yparobo *sr = dynamic_cast<NC_STACK_yparobo *>(station) )
                                        sr->setROBO_commCount(dword_5A7A80);

                                    for ( NC_STACK_ypabact *b : _unitsList )
                                        if ( b->_bact_type == BACT_TYPES_ROBO )
                                            _levelInfo.OwnerMask |= 1 << b->_owner;

                                    CoopCopilotTakeStation(); // the host too: its station, viewer and input
                                    station->_energy = station->_energy_max; // as in one player
                                    InitBuddies(); // units beamed from the level before (the copilot has the host's list)
                                }
                            }
                            else if ( _coopCampaign )
                            {
                                yw_InitSquads(proto.Squads);
                                // units beamed from the previous level: the copilot has the
                                // host's list (CoopApplySettings), so the ids match
                                InitBuddies();
                            }

                            if ( _coopCampaign )
                            {

                                // Diagnosis: both machines must have the same ids
                                for ( NC_STACK_ypabact *robo : _unitsList )
                                {
                                    std::string line = fmt::sprintf("COOP IDS: station owner %d gid %d vhcl %d:", robo->_owner, robo->_gid, robo->_vehicleID);
                                    for ( NC_STACK_ypabact *cmd : robo->_kidList )
                                    {
                                        line += fmt::sprintf(" [%d/%d", cmd->_gid, cmd->_vehicleID);
                                        for ( NC_STACK_ypabact *u : cmd->_kidList )
                                            line += fmt::sprintf(" %d/%d", u->_gid, u->_vehicleID);
                                        line += "]";
                                    }
                                    log_netlog("%s\n", line.c_str());
                                }
                            }

                            // join in progress: the sector owners are the host's, as when loading a game
                            for (int y = 0; y < _mapSize.y; y++)
                            {
                                for (int x = 0; x < _mapSize.x; x++)
                                {
                                    CellCheckHealth(&_cells(x, y), (_coopJipLoading || _coopFinLoading) ? World::OWNER_NOCHANGE : World::OWNER_RECALC, NULL);
                                }
                            }

                            if ( !_coopJipLoading && !_coopFinLoading ) // the state has them (wunderinfo, superbomb)
                            {
                                yw_InitTechUpgradeBuildings();
                                InitSuperItems();
                            }
                            InitGates();
                            UpdatePowerEnergy();

                            PrepareAllFillers();

                            if ( jipOK && sb_0x451034(this) )
                                loadOK = true;
                        }
                    }
                }
            }
        }
    }

    if ( !loadOK )
    {
        log_netlog("Unable to init network level (1)\n");
        _coopJipLoading = false;
        _coopFinLoading = false;
        CoopJipInReset();
        DeleteLevel();
        return 0;
    }

    if ( !_coopJipLoading && !_coopFinLoading ) // join in progress / .fin: kept from the level file (CoopJipLoadWorld)
    {
        _lvlPrimevalTypeMap = _lvlTypeMap;
        _lvlPrimevalOwnMap = _lvlOwnMap;
    }

    _GameShell->msgcount = 0;

    for (UserData::TNetPlayerLobbyData &pl : _GameShell->lobbyPlayers)
    {
        pl.Msg.clear();
        pl.IsTrouble = false;
        pl.UpdateCountDown = 0;
    }

    for (UserData::TNetPlayerData &pl : _GameShell->netPlayers)
    {
        pl.DestroyFlags = 0;
        pl.Ready = false;
        pl.LastMessageTime = _timeStamp + 1000;
        pl.TimeStamp = 0;
        pl.Status = 0;
        pl.ProblemCountDown = 0;
    }

    for ( NC_STACK_ypabact* &bct : _unitsList )
        _GameShell->netPlayers[ bct->_owner ].Status = 1;

    NC_STACK_ypabact *fndHost = NULL;
    for ( NC_STACK_ypabact* &host : _unitsList )
    {
        // COOP: a station of mine, not anything of my owner at the top of the list: a copilot joining late got
        // loose units of owner 0 there, took one as its station and its READY never ended the join (coop4 15-11)
        if ( host->_owner == _GameShell->netPlayerOwner && (!_isCoop || host->_bact_type == BACT_TYPES_ROBO) && !_coopCopilot )
        {
            fndHost = host;
            break;
        }
    }

    _netDriver->HoldGameMessages(false); // the level is here: what waited for it goes on
    _GameShell->netPlayers[ _GameShell->netPlayerOwner ].Ready = true;
    _isNetGameStarted = false;

    _netStartTimer = System::IniConf::NetWaitStart.Get<int>();
    _GameShell->kickTime = System::IniConf::NetKickoff.Get<int>();

    log_netlog("netstarttime was initialized with %d sec\n", _netStartTimer / 1000);
    log_netlog("kickoff was initialized with      %d sec\n", _GameShell->kickTime / 1000);

    if ( fndHost )
    {
        uamessage_syncgame syncMsg;
        syncMsg.owner = _GameShell->netPlayerOwner;
        syncMsg.msgID = UAMSG_SYNCGM;
        syncMsg.hostID = fndHost->_gid;

        int gn = 0;
        for(NC_STACK_ypabact* &bct : fndHost->_kidList)
        {
            if (gn >= 8)
                break;

            int rbgun = 0;
            if (bct->_bact_type == BACT_TYPES_GUN)
                rbgun = ((NC_STACK_ypagun *)bct)->IsRoboGun();

            if (rbgun)
            {
                syncMsg.gun[gn] = bct->_gid;
                gn++;
            }
        }

        NetBroadcastMessage(&syncMsg, sizeof(syncMsg), true);

        _netDriver->FlushBroadcastBuffer();

        log_netlog("Sent a READY TO PLAY to all for my Owner %d\n", _GameShell->netPlayerOwner);

        fndHost->setBACT_viewer(true);
    }
    else if ( _coopCopilot )
    {
        // Copilot has no station: just say we are ready
        uamessage_syncgame syncMsg;
        syncMsg.owner = _GameShell->netPlayerOwner;
        syncMsg.msgID = UAMSG_SYNCGM;
        syncMsg.hostID = 0;

        NetBroadcastMessage(&syncMsg, sizeof(syncMsg), true);
        _netDriver->FlushBroadcastBuffer();

        log_netlog("COOP: sent READY TO PLAY as copilot (owner %d)\n", _GameShell->netPlayerOwner);

        // logs of levels cut off and the log of a run that crashed go to the station owner too, once
        CoopSendPendingLogs();
    }

    _GameShell->netsend_count = 0;
    _GameShell->netrecv_count = 0;
    _GameShell->netrecv_time = 0;
    _GameShell->netsend_speed = 0;
    _GameShell->netrecv_speed = 0;
    _GameShell->netrecv_bpsMin = 0;
    _GameShell->netrecv_bpsMax = 0;
    _GameShell->netrecv_bpsAvr = 0;
    _GameShell->netsend_bpsMin = 0;
    _GameShell->netsend_bpsMax = 0;
    _GameShell->netsend_bpsAvr = 0;
    _GameShell->net_gcnt = 0;
    _GameShell->net_packet_size = 0;
    _GameShell->net_packet_min = 0;
    _GameShell->net_packet_max = 0;
    _GameShell->net_packet_cnt = 0;
    _GameShell->net_packet_avr = 0;
    _GameShell->deadCheckTime = _timeStamp + 300000;
    _GameShell->sendScoreCountDown = 3000;

    // COOP campaign: keep the profile totals, as the campaign does (the debrief «overall» was only
    // this mission and the saved profile lost the score and time of the missions before)
    if ( !_coopCampaign )
        _playersStats.fill(World::TPlayerStatus());

    if ( _coopJipLoading )
    {
        // ids of units dying on the host when it wrote the state may still come: no
        // "Request Update" (it would take the copilot out of the unit) for a while
        _coopJipGraceUntil = _timeStamp + 10000;
        log_netlog("COOP JIP: level loaded at %ds, waiting for the host\n", _timeStamp / 1000);
    }
    _coopJipLoading = false;
    _coopFinLoading = false;
    CoopJipInReset();
    _coopJipExpect = 0;
    _coopJipReqSent = false;

    return 1;
}


void yw_NetHandleProblems(NC_STACK_ypaworld *yw)
{
    UserData *usr = yw->_GameShell;
    switch ( usr->netProblem )
    {
    case 1:
        usr->ResetInputPeriod = true;
        usr->netProblemCountDown--;

        if ( usr->netProblemCountDown <= 0 )
        {
            usr->netProblem = 0;
            usr->netAllOk = 3;
            usr->netAllOkCountDown = 0;

            for (UserData::TNetPlayerData &pl : usr->netPlayers)
                pl.Latency = 0;

            if ( usr->isHost )
            {
                uamessage_endproblem eProblm;
                eProblm.owner = usr->netPlayerOwner;
                eProblm.msgID = UAMSG_ENDPROBLEM;
                eProblm.solved = 3;

                yw->NetBroadcastMessage(&eProblm, sizeof(eProblm), true);
            }
        }
        break;

    case 3:
        usr->netProblemCountDown -= yw->_updateMessage.frameTime;
        if ( usr->netProblemCountDown < 0 )
        {
            yw->_levelInfo.State = TLevelInfo::STATE_ABORTED;
            usr->netProblem = 0;
        }
        break;

    case 4:
        usr->netProblemCountDown -= yw->_updateMessage.frameTime;

        if ( usr->netProblemCountDown < 0 )
        {
            usr->netProblem = 0;
            for (int i = 0; i < 8; i++)
                usr->netPlayers[i].DestroyFlags &= ~2;
        }
        break;

    default:
        break;
    }
}

int yw_NetCheckPlayers(NC_STACK_ypaworld *yw)
{
    int v2 = 0;
    UserData *usr = yw->_GameShell;

    for ( const TDPPlayerData &plData : yw->_netDriver->GetPlayersData() )
    {
        if ( !plData.IsItMe() )
        {
            UserData::TNetPlayerData *plr = NULL;

            for ( UserData::TNetPlayerData &pl : usr->netPlayers )
            {
                if ( StriCmp(pl.Name, plData.name) == 0 )
                {
                    plr = &pl;
                    break;
                }
            }

            if ( plr )
            {
                if ( plr->ProblemCountDown > 0 )
                {
                    plr->ProblemCountDown -= yw->_updateMessage.frameTime;
                    if ( plr->ProblemCountDown <= 0 )
                        plr->Status = 1;
                }

                int tm = yw->_updateMessage.gTime - plr->LastMessageTime;

                if ( yw->_isNetGameStarted && tm > 7000 )
                {
                    SPEED_DOWN_NET = 1;

                    if ( tm / 1000 != (tm - yw->_updateMessage.frameTime) / 1000 )
                    {
                        log_netlog("Waiting for player %s. (time %ds at %ds)\n", plData.name.c_str(), tm / 1000, yw->_timeStamp / 1000);
                        log_netlog("    Reduce data transfer rate\n");
                    }

                    usr->problemTimer = 4000;

                    plr->Status = 2;
                    plr->ProblemCountDown = 5000;

                    if ( (yw->_updateMessage.gTime - (int)plr->LastMessageTime) > usr->kickTime )
                    {
                        if ( usr->isHost )
                        {
                            uamessage_kick msgKk;
                            msgKk.owner = plr->Owner;
                            msgKk.msgID = UAMSG_KICK;
                            strcpy(msgKk.text, plr->Name.c_str());

                            yw_cleanPlayer(yw, plr->Name, 0, 0);

                            if ( usr->netProblem != 3 )
                            {
                                usr->netProblemName = msgKk.text;
                                usr->netProblem = 4;
                                usr->netProblemCountDown = 15000;
                            }

                            v2 = 1;

                            yw->NetBroadcastMessage(&msgKk, sizeof(msgKk), true);

                            yw_DestroyPlayer(yw, msgKk.text);

                            static int lastKickLog = -100000;
                            if ( yw->_timeStamp - lastKickLog > 5000 || yw->_timeStamp < lastKickLog )
                            {
                                lastKickLog = yw->_timeStamp;
                                log_netlog(">>> I have kicked off %s because I haven't heard anything for %d sec (at time %d)\n", msgKk.text, usr->kickTime / 1000, yw->_timeStamp / 1000);
                            }
                        }
                    }

                    if ( (yw->_updateMessage.gTime - plr->LastMessageTime) > 20000 )
                    {
                        if ( !usr->isHost )
                        {
                            if ( usr->netProblem != 4 && usr->netProblem != 3 )
                            {
                                usr->netProblem = 5;
                                usr->netProblemCountDown = 10;
                                v2 = 1;
                            }
                        }
                    }

                    plr->ConnectionProblem = 1;
                }
                else
                {
                    plr->ConnectionProblem = 0;
                }
            }
            else if ( !yw->_isCoop ) // COOP4: the copilots share netPlayers[0]; only the last one in has it
            {
                log_netlog("Warning: No Playerdata for player %s in PlayersOK() (%ds)\n", plData.name.c_str(), yw->_timeStamp / 1000);
            }
        }
    }

    if ( usr->netProblem == 5 && !v2 )
        usr->netProblem = 0;

    return 1;
}

int yw_NetCheckPlayersInGame(NC_STACK_ypaworld *yw)
{
    UserData *usr = yw->_GameShell;

    int numpl = yw->_netDriver->GetPlayerCount();

    if ( yw->_isNetGameStarted )
        return 1;

    int rdypl = 0, named = 0;
    std::vector<UserData::TNetPlayerData*> wting;
    wting.reserve(World::CVMaxNetPlayers);

    for(UserData::TNetPlayerData &pl : usr->netPlayers)
    {
        if (!pl.Name.empty())
        {
            named++;
            if ( pl.Ready )
                rdypl++;
            else if (pl.Owner != 0)
                wting.push_back(&pl);
        }
    }

    // COOP4: the copilots share netPlayers[0], so with 3 or more there are fewer entries than players: everyone
    // with an entry ready is enough (with 2, the same as before). The second copilot waited here for ever
    // The host waits for every copilot by name (one ready copilot marked the shared entry and the level started
    // behind the back of the one still loading)
    if ( rdypl == numpl || (yw->_isCoop && numpl > 2 && named >= 2 && rdypl == named && (yw->_coopCopilot || yw->CoopAllReady())) )
    {
        yw->_isNetGameStarted = true;
        return 1;
    }

    SDL_Delay(50);
    // COOP 08-11: waiting here for a slow copilot is no hang (the hang watcher reported one with a bad network)
    log_main_alive();

    TInputState inpt;
    Input::Engine.QueryInput(&inpt);

    CmdStream buf;
    buf.reserve(1024);

    FontUA::select_tileset(&buf, 0);
    FontUA::set_xpos(&buf, 0);
    FontUA::set_ypos(&buf, 0);
    FontUA::copy_position(&buf);
    FontUA::add_txt(&buf, 2 * yw->_screenSize.x / 3 - 1, 1,  Locale::Text::Get(Locale::LBL_WAITINGFOR, Locale::DefaultStrings::WaitingForPlayers) );
    FontUA::next_line(&buf);

    yw->_netStartTimer -= inpt.Period;
    if ( yw->_netStartTimer > 0 )
    {
        std::string timeStr = fmt::sprintf("(%d)", yw->_netStartTimer / 1000);

        FontUA::copy_position(&buf);
        FontUA::add_txt(&buf, yw->_screenSize.x / 3 - 1, 1, timeStr);
        FontUA::next_line(&buf);
    }

    for(UserData::TNetPlayerData *pl : wting)
    {
        if ( yw->_netStartTimer <= 0 && usr->isHost )
        {
            uamessage_kick msgKk;
            strcpy(msgKk.text, pl->Name.c_str());
            msgKk.msgID = UAMSG_KICK;
            msgKk.owner = pl->Owner;

            yw_cleanPlayer(yw, pl->Name, 0, 0);

            yw->NetBroadcastMessage(&msgKk, sizeof(msgKk), true);

            yw_DestroyPlayer(yw, msgKk.text);

            if ( usr->netProblem != 3 )
            {
                usr->netProblemName = msgKk.text;

                yw->_GameShell->netProblem = 4;
                yw->_GameShell->netProblemCountDown = 15000;
            }
            log_netlog(">>> I have kicked off %s because I didn't heard anything after loading (time %d)\n", msgKk.text, yw->_timeStamp / 1000);
            log_netlog("    netstarttime was %d\n", yw->_netStartTimer);
        }
        else
        {
            std::string tmpstr = "   ";
            tmpstr += pl->Name;

            FontUA::copy_position(&buf);
            FontUA::add_txt(&buf, yw->_screenSize.x - 1, 1, tmpstr);
            FontUA::next_line(&buf);
        }
    }

    if ( yw->_netStartTimer <= 0 )
    {
        if ( yw->_GameShell->isHost )
            return 1;

        FontUA::copy_position(&buf);
        FontUA::add_txt(&buf, yw->_screenSize.x - 1, 1, "WAITING FOR HOST");
        FontUA::next_line(&buf);
    }

    FontUA::set_end(&buf);

    GFX::Engine.BeginFrame();

    GFX::Engine.ProcessDrawSeq(buf);

    GFX::Engine.EndFrame();

    return 0;
}


void yw_NetCheckPing(NC_STACK_ypaworld *yw)
{
    UserData *usr = yw->_GameShell;

    // COOP: the copilot measures it too (NETSTAT); the host answers whoever asks
    if ( usr->latencyCheck <= 0 && (usr->isHost || yw->_isCoop) && (usr->netProblem == 0 || usr->netProblem == 1) )
    {
        if ( usr->netProblem == 1 )
            usr->latencyCheck = 5;
        else
            usr->latencyCheck = 2000;

        uamessage_ping rPing;
        rPing.owner = usr->netPlayerOwner;
        rPing.msgID = UAMSG_REQPING;
        rPing.timestamp = yw->_timeStamp;

        yw->NetBroadcastMessage(&rPing, sizeof(rPing), true);

        if ( yw->_updateMessage.frameTime < 3 )
        {
            yw->_netDriver->FlushBroadcastBuffer();
        }
    }
    else
    {
        usr->latencyCheck -= yw->_updateMessage.frameTime;
    }
}


void NC_STACK_ypaworld::CoopSendMapState()
{
    uamessage_coopMapState m;
    m.msgID = UAMSG_COOPMAPSTATE;
    m.owner = 0;
    m.selected = _globalMapRegions.SelectedRegion;
    for (size_t i = 0; i < 256 && i < _globalMapRegions.MapRegions.size(); i++)
        m.status[i] = _globalMapRegions.MapRegions[i].Status;
    NetBroadcastMessage(&m, sizeof(m), true);
    _netDriver->FlushBroadcastBuffer();
}

void NC_STACK_ypaworld::CoopApplyMapState(const uint8_t *status, int selected)
{
    if ( !_coopOwnMapSaved )
    {
        for (size_t i = 0; i < 256; i++)
            _coopOwnMap[i] = _globalMapRegions.MapRegions[i].Status;
        _coopOwnMapSaved = true;
        log_netlog("COOP: showing the host's campaign map\n");
    }

    for (size_t i = 0; i < 256; i++)
        _globalMapRegions.MapRegions[i].Status = status[i];

    _coopHostSelected = selected;
}

void NC_STACK_ypaworld::CoopRestoreOwnMap()
{
    if ( !_coopOwnMapSaved )
        return;

    for (size_t i = 0; i < 256; i++)
        _globalMapRegions.MapRegions[i].Status = _coopOwnMap[i];

    _coopOwnMapSaved = false;
    _coopHostSelected = -1;
    log_netlog("COOP: own campaign map back\n");
}

void NC_STACK_ypaworld::CoopSwapOwnMap()
{
    if ( !_coopOwnMapSaved )
        return;

    for (size_t i = 0; i < 256; i++)
        std::swap(_globalMapRegions.MapRegions[i].Status, _coopOwnMap[i]);
}

std::string NC_STACK_ypaworld::CoopMapNamesText()
{
    // COOP4: the host and every copilot. The host is the roster's [0] if it is in the session; else (no level
    // played yet) the first other player, as with 2
    std::vector<std::string> others;
    bool hostIn = false;
    for (const TDPPlayerData &p : _netDriver->GetPlayersData())
    {
        if ( !_GameShell->isHost && !_coopRoster[0].empty() && !StriCmp(p.name, _coopRoster[0]) )
            hostIn = true;
        else if ( !p.IsItMe() )
            others.push_back(p.name);
    }

    std::string station, copilots;
    if ( _GameShell->isHost )
        station = _GameShell->netPlayerName;
    else if ( hostIn )
        station = _coopRoster[0];
    else if ( !others.empty() )
    {
        station = others.front();
        others.erase(others.begin());
    }

    if ( !_GameShell->isHost )
        others.insert(others.begin(), _GameShell->netPlayerName);

    for (const std::string &n : others)
        copilots += (copilots.empty() ? "" : ", ") + n;

    return fmt::sprintf("COOP CAMPAIGN   -   HOST: %s   -   %s: %s",
                        station.empty() ? "?" : station.c_str(),
                        others.size() > 1 ? "COPILOTS" : "COPILOT",
                        copilots.empty() ? "(waiting)" : copilots.c_str());
}

void NC_STACK_ypaworld::CoopSendBrief(int cmd, int level, const std::string &movie)
{
    uamessage_coopBrief m;
    m.msgID = UAMSG_COOPBRIEF;
    m.owner = 0;
    m.cmd = cmd;
    m.level = level;
    strncpy(m.movie, movie.c_str(), sizeof(m.movie) - 1);
    NetBroadcastMessage(&m, sizeof(m), true);
    _netDriver->FlushBroadcastBuffer();
}

void NC_STACK_ypaworld::CoopOpenBriefing(int level)
{
    if ( !InitBriefing(level) )
    {
        log_netlog("COOP: could not open the briefing of level %d\n", level);
        return;
    }

    // The video is the host's (its profile knows which factions were met)
    _firstContactFaction = 0;
    if ( !_coopBriefMovie.empty() )
    {
        _briefScreen.MovieStr = _coopBriefMovie;
        _briefScreen.Stage = TBriefengScreen::STAGE_MOVIE;
    }
    else if ( _briefScreen.Stage == TBriefengScreen::STAGE_MOVIE )
        _briefScreen.Stage = TBriefengScreen::STAGE_LOADED;
}

void NC_STACK_ypaworld::CoopPlayBriefMovie()
{
    if ( _GameShell->isHost )
    {
        sub_4491A0(_briefScreen.MovieStr);
        CoopSendBrief(COOPBRIEF_MOVIEEND, _levelInfo.LevelID, "");
        return;
    }

    // Copilot: no skipping; it stops when the host's ends (or the level starts)
    uint32_t lastPoll = 0;
    sub_4491A0(_briefScreen.MovieStr, false, [this, &lastPoll]() -> bool
    {
        uint32_t now = SDL_GetTicks();
        if ( now - lastPoll >= 100 )
        {
            lastPoll = now;
            yw_HandleNetMsg(this);
        }
        return _coopMovieStop || _GameShell->envAction.action == EnvAction::ACTION_NETPLAY || !_GameShell->CoopShell();
    });
}

void yw_NetMsgHndlLoop(NC_STACK_ypaworld *yw)
{
    while ( 1 )
    {
        if ( yw->_GameShell->netProblem != 0 )
            yw_NetHandleProblems(yw);

        yw->_GameShell->netAllOkCountDown -= yw->_updateMessage.frameTime;

        yw_HandleNetMsg(yw);

        yw->CoopCopilotHostCheck(); // COOP: the host is gone -> main menu
        yw->CoopNetDiag();          // COOP: NETSTAT every 30 s, sync check every 60 s

        if ( yw->_levelInfo.State == TLevelInfo::STATE_ABORTED )
            break;

        SPEED_DOWN_NET = 0;

        if ( yw_NetCheckPlayers(yw) && yw_NetCheckPlayersInGame(yw) )
        {
            yw_NetCheckPing(yw);

            if ( yw->_GameShell->problemTimer > 0 )
                yw->_GameShell->problemTimer -= yw->_updateMessage.frameTime;
            break;
        }
    }
}


// COOP 24-11: a player left the level: a note for the ones who stay, 10 s in the NET STATUS box
void NC_STACK_ypaworld::CoopNoteLeave(const std::string &name, int netType)
{
    if ( netType == 4 ) // the same player connected again (single.cpp): it has not left
    {
        log_netlog("COOP: %s connected again, no note\n", name.c_str());
        return;
    }

    std::string why;
    auto q = std::find_if(_coopQuitNames.begin(), _coopQuitNames.end(), [&](const std::string &n) { return !StriCmp(n, name); });
    if ( q != _coopQuitNames.end() )
    {
        why = "quit";
        _coopQuitNames.erase(q);
    }
    else if ( netType == 3 ) // it closed its connection itself (Exit, or the game closed)
        why = "quit";
    else if ( netType == 2 )
        why = "kicked";
    else if ( netType == 0 )
        why = "left the session";
    else
        why = "connection lost";

    // NAME.1234: the netlib's name for a second connection of the same player
    std::string shown = name;
    size_t dot = shown.rfind('.');
    if ( dot != std::string::npos && dot > 0 && dot + 1 < shown.size() && shown.find_first_not_of("0123456789", dot + 1) == std::string::npos )
        shown.resize(dot);

    CoopLeaveNote n;
    n.text = shown + " has left the game (" + why + ")";
    n.until = SDL_GetTicks() + 10000;
    _coopLeaveNotes.push_back(n);
    if ( _coopLeaveNotes.size() > 4 )
        _coopLeaveNotes.erase(_coopLeaveNotes.begin());
    log_netlog("COOP: note on screen: %s\n", n.text.c_str());
}

void yw_NetDrawStats(NC_STACK_ypaworld *yw)
{
    bool toDraw = false;

    std::string t[16];

    UserData *usr = yw->_GameShell;

    TileMap *font29 = yw->_guiTiles[29];
    CmdStream drawbuf;
    drawbuf.reserve(2000);

    FontUA::select_tileset(&drawbuf, 29);
    FontUA::set_center_xpos(&drawbuf, font29->h - (yw->_screenSize.x / 2) );
    FontUA::set_center_ypos(&drawbuf, font29->h - (yw->_screenSize.y / 2) );

    if ( usr->disconnected == false && usr->problemTimer > 0 )
    {
        if ( (yw->_updateMessage.gTime / 300) & 1 )
        {
            FontUA::store_u8(&drawbuf, 65);
        }
    }

    FontUA::set_end(&drawbuf);

    GFX::Engine.ProcessDrawSeq(drawbuf);

    int numelm = 0;

    if ( usr->netProblem )
    {
        toDraw = true;

        switch ( usr->netProblem )
        {
        case 1:
            if ( usr->isHost )
            {
                t[0] = Locale::Text::Advanced(Locale::ADV_HOSTLATENCY);
                t[1] = fmt::sprintf("%s %d", Locale::Text::Advanced(Locale::ADV_WAIT1), usr->netProblemCountDown);
                numelm = 2;
            }
            else
            {
                t[0] = Locale::Text::Advanced(Locale::ADV_CLILATENCY);
                t[1] = fmt::sprintf("%s %d", Locale::Text::Advanced(Locale::ADV_WAIT2), usr->netProblemCountDown);
                numelm = 2;
            }
            break;

        case 3:
            t[0] = Locale::Text::Advanced(Locale::ADV_KICKEDPROBLEM);
            t[1] = fmt::sprintf("%s %d", Locale::Text::Advanced(Locale::ADV_LVLAUTOFINISH), usr->netProblemCountDown / 1000);
            numelm = 2;
            break;

        case 4:
            t[0] = Locale::Text::Advanced(Locale::ADV_PLREMOVED);
            t[1] = fmt::sprintf(Locale::Text::Advanced(Locale::ADV_COZNETPROBLEM));
            numelm = 2;

            for(UserData::TNetPlayerData &pl : usr->netPlayers)
            {
                if (pl.DestroyFlags & 2)
                {
                    t[numelm] = pl.Name;
                    numelm++;
                }
            }
            break;

        case 5:
            t[0] = Locale::Text::Advanced(Locale::ADV_NOCONNTOPL);
            t[1] = fmt::sprintf(Locale::Text::Advanced(Locale::ADV_FINISHIFNOT));
            numelm = 2;

            for(UserData::TNetPlayerData &pl : usr->netPlayers)
            {
                if ( (yw->_updateMessage.gTime - pl.LastMessageTime) > 20000 )
                {
                    if ( pl.Ready )
                    {
                        if ( StriCmp(pl.Name, usr->netPlayerName) )
                        {
                            t[numelm] = pl.Name;
                            numelm++;
                        }
                    }
                }
            }
            break;

        default:
            break;
        }
    }
    else
    {
        if ( usr->netAllOkCountDown > 0 )
        {
            numelm = 1;
            toDraw = true;

            if ( usr->netAllOk == 1 )
            {
                t[0] = Locale::Text::Advanced(Locale::ADV_NETISOK);
            }
            else if ( usr->netAllOk == 2 )
            {
                t[0] = Locale::Text::Advanced(Locale::ADV_UNRESPROBLM);
            }
            else if ( usr->netAllOk == 3 )
            {
                t[0] = "   ";
                toDraw = false;
            }
            else
            {
                t[0] = "???";
            }
        }
    }

    // COOP 24-11: who left the level and why (CoopNoteLeave), in this same box
    if ( !yw->_coopLeaveNotes.empty() )
    {
        const uint32_t now = SDL_GetTicks();
        auto &notes = yw->_coopLeaveNotes;
        notes.erase(std::remove_if(notes.begin(), notes.end(), [now](const NC_STACK_ypaworld::CoopLeaveNote &n) { return (int32_t)(n.until - now) <= 0; }), notes.end());
        if ( !notes.empty() )
        {
            if ( !toDraw || usr->netAllOk == 3 )
                numelm = 0;
            for (const NC_STACK_ypaworld::CoopLeaveNote &n : notes)
                if ( numelm < 16 )
                    t[numelm++] = n.text;
            toDraw = true;
        }
    }

    if ( toDraw )
    {
        TileMap *font0 = yw->_guiTiles[0];
        drawbuf.clear();

        // COOP 24-11 (Remastered): below the HD energy bar, which covered its title; Classic as the original
        const int topY = GFX::Engine.Remaster() ? std::max(12, (int)yw->_upScreenBorder + 4) : 12;

        // COOP 24-11 (Remastered): as wide as its text, centred (half the screen was too long); Classic as the original
        int boxW = yw->_screenSize.x / 2;
        if ( GFX::Engine.Remaster() )
        {
            // the text is drawn with the TTF font (narrower than the tiles)
            auto width = [font0](const std::string &txt) {
                int w = GFX::Engine.TextWidthPx(txt);
                if ( w < 0 ) { w = 0; for (unsigned char c : txt) w += font0->map[c].w; }
                return w; };
            int textW = width(Locale::Text::Advanced(Locale::ADV_NETSTATUS));
            for (int i = 0; i < numelm; i++)
                textW = std::max(textW, width(t[i]));
            boxW = std::min(yw->_screenSize.x - 8, std::max(yw->_screenSize.x / 6, textW * 2 - textW / 8)); // the text with ~45 % on each side
        }
        const int boxX = (yw->_screenSize.x - boxW) / 2;

        FontUA::select_tileset(&drawbuf, 0);
        FontUA::set_center_xpos(&drawbuf, boxX - yw->_screenSize.x / 2);
        FontUA::set_center_ypos(&drawbuf, topY - yw->_screenSize.y / 2);

        GuiBase::FormateTitle(yw, boxX - yw->_screenSize.x / 2,
                                    topY - yw->_screenSize.y / 2,
                                    boxW,
                                    Locale::Text::Advanced(Locale::ADV_NETSTATUS),
                                    &drawbuf, 0, 0);

        FontUA::next_line(&drawbuf);

        FontUA::select_tileset(&drawbuf, 0);

        for(int i = 0; i < numelm; i++)
        {
            FontUA::store_u8(&drawbuf, '{');

            FontUA::copy_position(&drawbuf);
            FontUA::op17(&drawbuf, boxW - font0->map['}'].w);

            FontUA::store_u8(&drawbuf, ' ');
            FontUA::store_u8(&drawbuf, '}');

            FontUA::add_txt(&drawbuf, boxW - 2 * font0->map['W'].w, 4, t[i] );

            FontUA::next_line(&drawbuf);
        }

        FontUA::set_yoff(&drawbuf, font0->h - 1);

        FontUA::store_u8(&drawbuf, 'x');
        FontUA::op17(&drawbuf, (GFX::Engine.Remaster() ? boxW : yw->_screenSize.y / 2) - font0->map['z'].w);
        FontUA::store_u8(&drawbuf, 'y');
        FontUA::store_u8(&drawbuf, 'z');

        FontUA::set_end(&drawbuf);

        GFX::Engine.ProcessDrawSeq(drawbuf);
    }
}

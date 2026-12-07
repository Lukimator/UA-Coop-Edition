#ifndef  YWNET_H_INCLUDED
#define YWNET_H_INCLUDED

#include "yw.h"


enum RECVMSG
{
    RECVMSG_NONE   = 0,
    RECVMSG_NORMAL = 1,
    RECVMSG_CREATEPLAYER = 2,
    RECVMSG_DESTROYPLAYER = 3,
    RECVMSG_HOST = 4,
    RECVMSG_SYSUNK = 5,
    RECVMSG_SETSESSIONDESC = 6
};

enum UAMSG
{
    UAMSG_BASE = 1000,
    UAMSG_LOAD = UAMSG_BASE,
    UAMSG_NEWVHCL = UAMSG_BASE + 1,
    UAMSG_DESTROYVHCL = UAMSG_BASE + 2,
    UAMSG_NEWLEADER = UAMSG_BASE + 3,
    UAMSG_NEWWEAPON = UAMSG_BASE + 4,
    UAMSG_SETSTATE = UAMSG_BASE + 5,
    UAMSG_VHCLDATA_I = UAMSG_BASE + 6,
    UAMSG_VHCLDATA_E = UAMSG_BASE + 7,

    UAMSG_DEAD = UAMSG_BASE + 9,
    UAMSG_VHCLENERGY = UAMSG_BASE + 10,
    UAMSG_SECTORENERGY = UAMSG_BASE + 11,
    UAMSG_STARTBUILD = UAMSG_BASE + 12,
    UAMSG_BUILDINGVHCL = UAMSG_BASE + 13,
    UAMSG_VIEWER = UAMSG_BASE + 14,
    UAMSG_SYNCGM = UAMSG_BASE + 15,
    UAMSG_HOSTDIE = UAMSG_BASE + 16,
    // +17 DEBUG
    UAMSG_MESSAGE = UAMSG_BASE + 18,
    UAMSG_KICK = UAMSG_BASE + 19,
    UAMSG_UPGRADE = UAMSG_BASE + 20,
    UAMSG_FRACTION = UAMSG_BASE + 21,
    UAMSG_WELCOME = UAMSG_BASE + 22,
    UAMSG_READY = UAMSG_BASE + 23,
    UAMSG_REQUPDATE = UAMSG_BASE + 24,
    UAMSG_UPDATE = UAMSG_BASE + 25,
    UAMSG_IMPULSE = UAMSG_BASE + 26,
    UAMSG_LOGMSG = UAMSG_BASE + 27,
    UAMSG_REORDER = UAMSG_BASE + 28,
    UAMSG_LOBBYINIT = UAMSG_BASE + 29,
    UAMSG_STARTPLASMA = UAMSG_BASE + 30,
    UAMSG_ENDPLASMA = UAMSG_BASE + 31,
    // +32 SET VP
    UAMSG_STARTBEAM = UAMSG_BASE + 33,
    UAMSG_ENDBEAM = UAMSG_BASE + 34,
    UAMSG_EXIT = UAMSG_BASE + 35,
    UAMSG_SETLEVEL = UAMSG_BASE + 36,
    UAMSG_CRC = UAMSG_BASE + 37,
    UAMSG_REQPING = UAMSG_BASE + 38,
    UAMSG_PONG = UAMSG_BASE + 39,
    UAMSG_STARTPROBLEM = UAMSG_BASE + 40,
    UAMSG_ENDPROBLEM = UAMSG_BASE + 41,
    //UAMSG_CD = UAMSG_BASE + 42,
    UAMSG_SCORE = UAMSG_BASE + 43,
    UAMSG_COOPORDER = UAMSG_BASE + 44, // coop: copilot -> station owner, a user order
    UAMSG_COOPSTATE = UAMSG_BASE + 45, // coop: station owner -> copilots, station batteries
    UAMSG_COOPTARGETS = UAMSG_BASE + 46, // coop: station owner -> copilots, unit targets and waypoints
    UAMSG_COOPPAUSE = UAMSG_BASE + 47,   // coop: shared pause, any player
    UAMSG_COOPDRIVE = UAMSG_BASE + 48,   // coop: the copilot drives a unit of the shared station
    UAMSG_COOPEND = UAMSG_BASE + 49,     // coop campaign: the station machine ended the level
    UAMSG_COOPHISTORY = UAMSG_BASE + 50, // coop campaign: the station's level history (debriefing)
    UAMSG_COOPSETTINGS = UAMSG_BASE + 51, // coop campaign: the host's unit/weapon/building state and buddies
    UAMSG_COOPMAP = UAMSG_BASE + 52, // coop campaign: the host takes both players to the campaign map
    UAMSG_COOPBRIEF = UAMSG_BASE + 53, // coop campaign: the host opened/closed a briefing, its video ended
    UAMSG_COOPMAPSTATE = UAMSG_BASE + 54, // coop campaign: the host's campaign map (progress, pointed level)
    UAMSG_COOPMODE = UAMSG_BASE + 55, // lobby: the session mode the host chose (normal / coop / coop campaign)
    UAMSG_COOPLOG = UAMSG_BASE + 56, // coop: station owner -> copilots, a message of the shared station's log (text + voice)
    UAMSG_COOPLOGFILE = UAMSG_BASE + 57, // coop: copilot -> station owner, its env/ypa_log.txt after each level (diagnosis)
    UAMSG_COOPJIP = UAMSG_BASE + 58,     // coop campaign, join in progress: copilot -> host "send me the level"
    UAMSG_COOPJIPDATA = UAMSG_BASE + 59, // coop campaign, join in progress: host -> copilot, the level state (pieces)
    UAMSG_COOPSYNC = UAMSG_BASE + 60,    // coop: host -> copilot every 60 s, what it has (units, buildings, sectors) to log differences
    UAMSG_COOPROSTER = UAMSG_BASE + 61,  // coop4: host -> copilots, the players by slot (names; the slot gives each one's colour)
    UAMSG_COOPSECTORS = UAMSG_BASE + 62, // coop: host -> copilots every few seconds, the owner of every sector (the host decides)
    UAMSG_COOPPING = UAMSG_BASE + 63     // coop: a player marks a place on the map for the others (middle click, 07-12)
};

struct uamessage_base
{
    uint32_t msgID = 0;
    uint32_t tstamp = 0;
    uint32_t msgCnt = 0;
    uint8_t owner = 0;
    uint8_t p[3] = {0};
};

struct uamessage_load : uamessage_base
{
    uint32_t level = 0;
};

struct uamessage_newVhcl : uamessage_base
{
    vec3d pos;
    uint32_t parent = 0;
    uint32_t id = 0;
    uint32_t commandID = 0;
    uint8_t kind = 0;
    uint8_t type = 0;
    uint8_t np[2] = {0};
};

struct uamessage_destroyVhcl : uamessage_base
{
    uint32_t id = 0;
    uint8_t type = 0;
    uint8_t dp[3] = {0};
};

struct uamessage_newLeader : uamessage_base
{
    uint32_t id = 0;
    uint32_t newLeader = 0;
};

struct uamessage_newWeapon : uamessage_base
{
    vec3d pos;
    uint32_t id = 0;
    uint32_t launcher = 0;
    vec3d dir;
    uint32_t target = 0;
    uint8_t flags = 0;
    uint8_t type = 0;
    uint8_t targetType = 0;
    uint8_t targetOwner = 0;
    vec3d targetPos;
};

struct uamessage_setState: uamessage_base
{
    uint32_t id = 0;
    uint32_t setFlags = 0;
    uint32_t unsetFlags = 0;
    uint8_t newStatus = 0;
    uint8_t classID = 0;
    uint8_t sp[2] = {0};
};


struct vhcldata
{
    int16_t pos_x = 0;
    int16_t pos_y = 0;
    int16_t pos_z = 0;
    int16_t vp = 0;
    int8_t roll = 0;
    int8_t pitch = 0;
    int8_t yaw = 0;
    uint8_t specialinfo = 0;
    uint32_t ident = 0;
    int32_t energy = 0;

    enum SI_FLAGS
    {
        SI_NORENDER = 1,
        SI_LAND = 2,
        SI_YPAGUN = 4,
        SI_UNK = 8,
        SI_ROBO = 0x10,
        SI_DSETTED = 0x20
    };
};

struct vhcldataE : vhcldata
{
    vec3d speed;
};

struct vhcldatahdr
{
    uint16_t number = 0;
    uint16_t size = 0;
    uint32_t diffTime = 0;
};

struct uamessage_vhclData : uamessage_base
{
    vhcldatahdr hdr;
};

struct uamessage_vhclDataI : uamessage_vhclData
{
    vhcldata data[1024];
};

struct uamessage_vhclDataE : uamessage_vhclData
{
    vhcldataE data[1024];
};

struct uamessage_dead : uamessage_base
{
    uint32_t id = 0;
    uint32_t newParent = 0;
    uint32_t killer = 0;
    uint8_t landed = 0;
    uint8_t classID = 0;
    uint8_t killerOwner = 0;
    uint8_t dp = 0;
};


struct uamessage_vhclEnergy : uamessage_base
{
    uint32_t id = 0;
    int32_t energy = 0;
    uint32_t killer = 0;
    uint8_t killerOwner = 0;
    uint8_t ep[3] = {0};
};

struct uamessage_sectorEnergy : uamessage_base
{
    vec3d pos;
    int32_t energy = 0;
    uint32_t whoHit = 0;
    uint8_t sectOwner = 0;
    uint8_t ep[3] = {0};
};

struct uamessage_startBuild : uamessage_base
{
    uint32_t bproto = 0;
    int16_t sec_x = 0;
    int16_t sec_y = 0;
};

struct uamessage_bldVhcl : uamessage_base
{
    struct bldVhcl
    {
        uint32_t id = 0;
        vec3d base;
        vec3d pos;
        int16_t protoID = 0;
        uint8_t bldp[2] = {0};
    };

    bldVhcl vhcl[8];
    uint32_t hostID = 0; // COOP: a campaign level may have several stations of one owner
};

struct uamessage_viewer : uamessage_base
{
    uint32_t id = 0;
    uint32_t launcher = 0;
    uint8_t classID = 0;
    uint8_t view = 0;
    uint8_t vp[2] = {0};
};

struct uamessage_syncgame : uamessage_base
{
    uint32_t hostID = 0;
    uint32_t gun[ 8 ] = {0};
};

struct uamessage_hostDie : uamessage_base
{
    uint32_t killer = 0;
    uint8_t killerOwner = 0;
    uint8_t hdp[3] = {0};
    uint32_t hostID = 0; // COOP: a campaign level may have several stations of one owner
};

struct uamessage_message : uamessage_base
{
    char message[256] = {0}; // COOP: 64 -> 256 (lobby chat up to 200 characters)
};

struct uamessage_kick : uamessage_base
{
    char text[64] = {0};
};

struct uamessage_upgrade : uamessage_base
{
    int16_t upgradeID = 0;
    int16_t enable = 0;
};

struct uamessage_fraction : uamessage_base
{
    int16_t freefrac = 0;
    int16_t newfrac = 0;
};

struct uamessage_welcome : uamessage_base
{
    int16_t fraction = 0;
    uint8_t rdy = 0;
    //uint8_t cd;
};

struct uamessage_ready : uamessage_base
{
    uint8_t rdy = 0;
    uint8_t rp[3] = {0};
};

typedef uamessage_base uamessage_requpdate;

struct vhclUpdData
{
    uint8_t type = 0;
    uint8_t status = 0;
    uint8_t vhclID = 0;
    int8_t rot_x = 0;
    int8_t rot_y = 0;
    int8_t rot_z = 0;
    uint8_t pp[2] = {0};
    uint32_t status_flg = 0;
    uint32_t gid = 0;
    int32_t engy = 0;
    vec3d pos;
};

struct uamessage_update : uamessage_base
{
    uint32_t sz = 0;
    uint32_t num = 0;
    vhclUpdData data[1024];
};

struct uamessage_impulse : uamessage_base
{
    uint32_t id = 0;
    vec3d pos;
    int32_t impulse = 0;
    float mass = 0.0;
    vec3d dir;
    float dir_len = 0.0;
};

struct uamessage_logmsg : uamessage_base
{
    uint32_t sender = 0;
    uint8_t senderOwner = 0;
    uint8_t lgp[3] = {0};
    int32_t pri = 0;
    int32_t id = 0;
    int32_t pr1 = 0;
    int32_t pr2 = 0;
    int32_t pr3 = 0;
};

struct uamessage_reorder : uamessage_base
{
    uint32_t mode = 0;
    uint32_t comm = 0;
    uint32_t commID = 0;
    uint32_t num = 0;
    uint32_t sz = 0;
    uint32_t units[500] = {0};
};

struct uamessage_startPlasma : uamessage_base
{
    uint32_t time = 0;
    float scale = 0.0;
    uint32_t id = 0;
    vec3d pos;
    mat3x3 dir;
};

struct uamessage_endPlasma : uamessage_base
{
    uint32_t id = 0;
};

struct uamessage_startBeam : uamessage_base
{
    vec3d pos;
    uint32_t id = 0;
};

struct uamessage_endBeam : uamessage_base
{
    uint32_t id = 0;
};

struct uamessage_exit : uamessage_base
{
    uint8_t norm = 0;
    uint8_t qp[3] = {0};
};

struct uamessage_setLevel : uamessage_base
{
    char hostName[64] = {0};
    uint32_t lvlID = 0;
    uint8_t fractions[4] = {0};
};

typedef uamessage_setLevel uamessage_lobbyInit;

struct uamessage_crc : uamessage_base
{
    uint32_t checksum = 0;
};

struct uamessage_ping: uamessage_base
{
    uint32_t timestamp = 0;
};

struct uamessage_startproblem: uamessage_base
{
    uint32_t problem = 0;
};

struct uamessage_endproblem: uamessage_base
{
    uint32_t solved = 0;
};

struct uamessage_cd : uamessage_base
{
    uint8_t cd = 0;
    int8_t rdy = 0;
    uint8_t cd_p[2] = {0};
};

struct uamessage_score : uamessage_base
{
    std::array<World::TPlayerStatus, World::CVFractionsCount> status;
};

// Coop ("copilot"): two players command the same station. The station owner
// simulates it; the copilot mirrors it and sends its orders with this message.
struct uamessage_coopOrder : uamessage_base
{
    enum
    {
        ACTION_FILLMODE = 1000, // protoID = new fill mode
        ACTION_AGGRESSION,      // selectID = commander, protoID = aggression
        ACTION_REORG,           // selectID = unit, protoID = ReorganizeGroup mode, targetID = bact_arg109.field_4
    };

    int32_t action = 0;     // World::DOACTION_* or ACTION_*
    int32_t protoID = 0;
    int32_t energy = 0;
    uint32_t selectID = 0;  // gid, 0 = none
    uint32_t targetID = 0;  // gid, 0 = none
    int32_t sectX = -1;     // -1 = no target sector
    int32_t sectY = -1;
    vec3d point;
};

// Targets are not part of VHCLDATA: without this the copilot map shows stale lines.
// data = packed records (coopTargetRec, followed by wpCount waypoints of 2 floats x,z)
struct coopTargetRec
{
    uint32_t id;
    uint8_t ptype;      // BACT_TGT_TYPE_*
    uint8_t stype;
    uint8_t wpFlags;    // 1 = waypoints, 2 = cycle
    uint8_t wpCount;
    int16_t curWp;
    int16_t pad;
    uint32_t pID;       // gid when ptype is unit
    float px, pz;
    uint32_t sID;
    float sx, sz;
};

struct uamessage_coopTargets : uamessage_base
{
    static constexpr size_t MAXDATA = 16384;

    uint32_t roboID = 0;
    uint32_t size = 0;  // whole message size in bytes
    uint32_t count = 0;
    uint8_t data[MAXDATA];
};

struct uamessage_coopRoster : uamessage_base
{
    char names[4][32] = {{0}}; // [0] the host, [1..3] copilots (NC_STACK_ypaworld::_coopPlayers slots); empty = free
};

struct uamessage_coopPause : uamessage_base
{
    uint8_t paused = 0;
    uint8_t pp[3] = {0};
};

struct uamessage_coopLog : uamessage_base
{
    uint32_t unit = 0;   // gid of the unit the message is about (0 = none)
    int32_t id = 0;      // robo_arg134::field_4
    int32_t pr1 = 0;
    int32_t pr2 = 0;
    int32_t pr3 = 0;
    int32_t pri = 0;
};

struct uamessage_coopMode : uamessage_base
{
    int32_t mode = 0; // UserData::NETMODE_*
    char campaign[16] = {0}; // Metropolis Dawn: the host's campaign env ("" = Resistance)
    int32_t inGame = 0;  // join in progress: the host is playing this level now (0 = in the lobby/map)
    int32_t hostMap = 0; // join in progress: the host started it from the shared campaign map
    int32_t difficulty = 1; // coop campaign: UserData::COOPDIFF_*
    int32_t fly = 0;        // coop campaign: the station flies instead of teleporting
    int32_t ff = 0;         // coop: friendly fire between the units the players drive
};

// Join in progress (coop campaign): the copilot asks for the running level
struct uamessage_coopJip : uamessage_base
{
    int32_t cmd = 0;   // 1 = request; 2 = send the settings again (a piece was lost, 08-11)
    int32_t level = 0; // the level the copilot was told about (COOPMODE inGame)
};

struct uamessage_coopMapState : uamessage_base
{
    int32_t selected = 0;      // level the host points at
    uint8_t status[256] = {0}; // TMapRegionInfo::STATUS_* of every level
};

struct uamessage_coopBrief : uamessage_base
{
    int32_t cmd = 0;   // NC_STACK_ypaworld::COOPBRIEF_*
    int32_t level = 0;
    char movie[128] = {0};
};

struct uamessage_coopMap : uamessage_base
{
    int32_t open = 1; // 1 open, 0 close; 2 = copilot -> host: I am on the map (restart)
};

struct uamessage_coopEnd : uamessage_base
{
    int32_t state = 0;   // TLevelInfo::STATE_*
    int32_t gateID = 0;  // gate used to finish the level
    int32_t kills[4] = {0}; // kills by each player: [0] station player, [1..] copilots (debriefing)
    int32_t restart = 0; // level to start again at once (Restart in the exit menu), 0 = none
    char names[4][32] = {{0}}; // their names
    uint16_t seqLen = 0;  // player kills in history order: 2 bits per kill = who made it
    uint8_t seq[512] = {0};
};

// The debriefing replays the level history: the copilot gets the station's one.
// Sent in pieces; only the used part of data[] goes out.
// Each machine works out a sector's owner from what it sees and sends it (UAMSG_SECTORENERGY); the last one
// to arrive wins. After a cut they arrive in another order on each machine and the copilot keeps a different
// owner for ever. Sent unguaranteed: a lost one is replaced by the next.
static const int COOPSECTORS_MAX = 64 * 64;
struct uamessage_coopSectors : uamessage_base
{
    uint32_t level = 0;
    uint16_t w = 0;
    uint16_t h = 0;
    uint8_t owners[COOPSECTORS_MAX];
};

// COOP 07-12 (GitHub issue #2): a ping on the map, to everybody
struct uamessage_coopPing : uamessage_base
{
    float x = 0.0;
    float z = 0.0;
    int32_t slot = 0;   // the player's slot (its colour)
    uint32_t level = 0; // the level it belongs to
};

struct uamessage_coopHistory : uamessage_base
{
    uint32_t total = 0;
    uint32_t offset = 0;
    uint32_t len = 0;
    uint8_t data[8000];
};

// The copilot asks to drive a unit; the station owner grants it (or not) and
// stops simulating it. While driving, the copilot sends its position and the
// energy changes its simulation made (running totals, so a lost packet does not
// lose energy). Damage and death stay with the station owner.
struct uamessage_coopDrive : uamessage_base
{
    enum
    {
        ACT_REQUEST = 1, // copilot -> owner
        ACT_RELEASE,     // copilot -> owner
        ACT_GRANT,       // owner -> copilot
        ACT_DENY,        // owner -> copilot
        ACT_STATE,       // copilot -> owner, at net update rate
        ACT_ECHO         // owner -> copilot, at net update rate: what it has applied (sum) and the energies then (now)
    };

    uint8_t action = 0;
    uint8_t alive = 0;      // STATE: the copilot simulates it (else only holds the view)
    uint8_t interp = 0;     // STATE: rec was baked for interpolation
    uint8_t pad = 0;
    uint32_t unitID = 0;
    uint32_t session = 0;
    uint32_t diffTime = 0;
    int32_t sum[4] = {0};   // STATE: unit energy, station energy, battery life, battery move (ECHO: the part applied)
    int32_t now[4] = {0};   // ECHO: those four on the owner, with sum already in them
    vhcldataE rec;
};

struct uamessage_coopState : uamessage_base
{
    uint32_t roboID = 0;
    int32_t energyLife = 0;
    int32_t energyMove = 0;
    int32_t roboState = 0;
    uint8_t fillMode = 0;
    uint8_t loadFlags = 0;
    uint8_t lossFlags = 0;
    uint8_t pad = 0;
    int32_t commCount = 0; // next squad number: the copilot regroups locally with the same ids
    int32_t reloadPS = 0;  // energy reload per second (shown in the energy window)
    int32_t energyMax = 0;   // the copilot created the station with ITS profile's max energy:
    int32_t reloadConst = 0; // take the host's (campaign progress of the host)
    int32_t flying = 0;      // the station is flying to (flyX, flyZ)
    float flyX = 0.0;
    float flyZ = 0.0;
};



#endif

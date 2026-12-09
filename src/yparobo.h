#ifndef YROBO_H_INCLUDED
#define YROBO_H_INCLUDED

#include "nucleas.h"
#include "ypabact.h"
#include "world/protos.h"


class NC_STACK_yparobo;

struct robo_t1
{
    uint32_t field_0 = 0;
    uint32_t field_4 = 0;
};

struct robo_arg128
{
    int flags;
    BactTarget tgt;
    uint8_t tgType;
    vec3d tgt_pos;
    uint32_t prim_comm_id;
    uint32_t comm_id;
    float distance;
    NC_STACK_ypabact *comm_bact;
    NC_STACK_ypabact *comm_bacto;
};

struct robo_arg134
{
    NC_STACK_ypabact *unit;
    int field_4;
    int field_8;
    int field_C;
    int field_10;
    int field_14;
};

struct robo_t2
{
    int field_0;
    int field_4;
    int field_8;
    int field_C;
    int field_10;
    int field_14;
    int field_18;
};

struct robo_loct1
{
    int energ;
    float distance;
    int aggr;
    uint8_t tgType;
    vec3d tgt_pos;
    NC_STACK_ypabact *tgt_bact;
    int command_id;
    int forbidden;
    int want;
    int good;
    int bad;
    int job;
};

class NC_STACK_yparobo: public NC_STACK_ypabact
{
public:
    virtual size_t Init(IDVList &stak);
    virtual size_t Deinit();
    virtual size_t SetParameters(IDVList &stak) override;
    virtual void AI_layer1(update_msg *arg);
    virtual void AI_layer3(update_msg *arg);
    virtual void User_layer(update_msg *arg);
    virtual void Move(move_msg *arg);
    virtual void Die();
    virtual size_t SetPosition(bact_arg80 *arg);
    virtual void EnergyInteract(update_msg *arg);
    virtual void Renew();
    virtual void HandBrake(update_msg *);
    virtual void CorrectPositionOnLand();
    virtual void DeadTimeUpdate(update_msg *arg);
    virtual void yparobo_func128(robo_arg128 *arg);
    virtual void yparobo_func129(IDVPair *arg);
    virtual void yparobo_func130(IDVPair *arg);
    virtual void yparobo_func131(IDVPair *arg);
    virtual size_t yparobo_func132(setTarget_msg *arg);
    virtual bool MakeSquad(const std::vector<int> &VhclIDS, vec3d pos, bool usable);
    virtual int placeMessage(robo_arg134 *arg);

    NC_STACK_yparobo();
    virtual ~NC_STACK_yparobo() {};
    
    virtual const std::string ClassName() const {
        return __ClassName;
    };

    enum ROBOSTATE
    {
        ROBOSTATE_SAFEZONE = 1,
        ROBOSTATE_ROBOFOUND = 2,
        ROBOSTATE_DOCKINUSE = 4,
        ROBOSTATE_SETDOCKTARGET = 8,

        ROBOSTATE_BUILDRADAR = 0x10,
        ROBOSTATE_BUILDPOWER = 0x20,
        ROBOSTATE_BUILDCONQUER = 0x40,
        ROBOSTATE_BUILDDEFENSE = 0x80,
        ROBOSTATE_BUILDSAFE = 0x100,

        ROBOSTATE_READYDEFENSE = 0x200,
        ROBOSTATE_READYCONQUER = 0x400,
        ROBOSTATE_READYRADAR = 0x800,
        ROBOSTATE_READYPOWER = 0x1000,
        ROBOSTATE_READYSAFE = 0x2000,

        ROBOSTATE_PLAYERROBO = 0x4000,
        ROBOSTATE_DANGER = 0x8000,

        ROBOSTATE_FOUNDPLACE = 0x10000,
        ROBOSTATE_CHANGEPLACE = 0x20000,
        ROBOSTATE_READYRECON = 0x40000,
        ROBOSTATE_BUILDRECON = 0x80000,
        ROBOSTATE_READYROBO = 0x100000,
        ROBOSTATE_BUILDROBO = 0x200000,

        ROBOSTATE_MOVE = 0x400000,
        ROBOSTATE_USEVHCLPARTS = 0x800000
    };

    enum ROBO_ATT
    {
        ROBO_ATT_PROTO = 0x80002001,
        ROBO_ATT_EP_CONQUER = 0x80002002,
        ROBO_ATT_EP_DEFENSE = 0x80002003,
        ROBO_ATT_EP_RADAR = 0x80002004,
        ROBO_ATT_EP_POWER = 0x80002005,
        ROBO_ATT_EP_SAFETY = 0x80002006,
        ROBO_ATT_COMM_COUNT = 0x80002007,
        ROBO_ATT_BATT_VEHICLE = 0x80002008,
        ROBO_ATT_BATT_BUILDING = 0x80002009,
        ROBO_ATT_BATT_BEAM = 0x8000200A,
        ROBO_ATT_FILL_MODE = 0x8000200B,
        ROBO_ATT_WAIT_SWAY = 0x8000200C,
        ROBO_ATT_WAIT_ROTATE = 0x8000200D,
        ROBO_ATT_GUNS = 0x8000200E,
        ROBO_ATT_EP_CHANGEPLACE = 0x8000200F,
        ROBO_ATT_EP_RECONNOITRE = 0x80002010,
        ROBO_ATT_EP_ROBO = 0x80002011,
        ROBO_ATT_ROBOSTATE = 0x80002012,
        ROBO_ATT_VIEWANGLE = 0x80002013,
        ROBO_ATT_SAFDELAY = 0x80002014,
        ROBO_ATT_POWDELAY = 0x80002015,
        ROBO_ATT_RADDELAY = 0x80002016,
        ROBO_ATT_CPLDELAY = 0x80002017,
        ROBO_ATT_DEFDELAY = 0x80002018,
        ROBO_ATT_CONDELAY = 0x80002019,
        ROBO_ATT_ROBDELAY = 0x8000201A,
        ROBO_ATT_RECDELAY = 0x8000201B,
        ROBO_ATT_LOADFLAGS = 0x8000201C,
        ROBO_ATT_LOSSFLAGS = 0x8000201D,
        ROBO_ATT_ABSRELOAD = 0x8000201E
    };


    virtual void setBACT_inputting(bool) override;
    virtual void setROBO_proto(World::TRoboProto *);
    virtual void setROBO_epConquer(int);
    virtual void setROBO_epDefense(int);
    virtual void setROBO_epRadar(int);
    virtual void setROBO_epPower(int);
    virtual void setROBO_epSafety(int);
    virtual void setROBO_commCount(int);
    virtual void setROBO_battVehicle(int);
    virtual void setROBO_battBeam(int);
    virtual void setROBO_fillMode(int);
    virtual void setROBO_waitSway(int);
    virtual void setROBO_waitRotate(int);
    virtual void setROBO_epChangeplace(int);
    virtual void setROBO_epReconnoitre(int);
    virtual void setROBO_epRobo(int);
    virtual void setROBO_viewAngle(int);
    virtual void setROBO_safDelay(int);
    virtual void setROBO_powDelay(int);
    virtual void setROBO_radDelay(int);
    virtual void setROBO_cplDelay(int);
    virtual void setROBO_defDelay(int);
    virtual void setROBO_conDelay(int);
    virtual void setROBO_robDelay(int);
    virtual void setROBO_recDelay(int);

    virtual World::rbcolls *getBACT_collNodes()
    { return &_roboColls; }
    
    virtual int getROBO_epConquer();
    virtual int getROBO_epDefense();
    virtual int getROBO_epRadar();
    virtual int getROBO_epPower();
    virtual int getROBO_epSafety();
    virtual int getROBO_commCount();
    virtual int getROBO_battVehicle();
    virtual int getROBO_battBeam();
    virtual int getROBO_fillMode();
    virtual std::vector<World::TRoboGun> &GetGuns();
    virtual int getROBO_epChangeplace();
    virtual int getROBO_epReconnoitre();
    virtual int getROBO_epRobo();
    virtual int getROBO_roboState();
    virtual int getROBO_safDelay();
    virtual int getROBO_powDelay();
    virtual int getROBO_radDelay();
    virtual int getROBO_cplDelay();
    virtual int getROBO_defDelay();
    virtual int getROBO_conDelay();
    virtual int getROBO_robDelay();
    virtual int getROBO_recDelay();
    virtual int getROBO_loadFlags();
    virtual int getROBO_lossFlags();
    virtual int getROBO_absReload();
    
    void ypabact_func65__sub0();
    
    bool IsPlayerRobo() const;

    // COOP: the station flies to a place instead of teleporting (lobby option "Station: flies")
    void CoopFlyTo(const vec3d &pos);
    void CoopFlyUpdate(update_msg *arg);        // host, every frame: moves x, z and _roboYPos; wallow() does the rest
    void CoopFlyTurn(const vec2d &dir, float dt); // it turns to where it goes
    void CoopViewKeep(float angle);
    void CoopFollowYaw();                       // copilot, every frame: the station has turned at the host
    float CoopFlyTop(float x, float z, const vec2d *side = NULL) const;   // the highest y (up is -y) the station may have over that point
    bool _coopFlying = false;                   // (the copilots get it with UAMSG_COOPSTATE, for the mark on the map)
    vec3d _coopFlyTarget;
    vec3d _coopFlyFrom;                         // where it took off from
    bool _coopFlown = false;                    // it has flown in this level (_coopFlyFrom is valid)
    vec3d _coopFlyVel;                          // units/s, x and z
    float _coopFlyVelY = 0.0;
    float _coopFlyWantY = 0.0;                  // height it goes for (_roboYPos)
    float _coopFlyMaxSpd = 0.0;                 // limit for what it has ahead
    int _coopFlyProbe = 0;                      // ms to the next look at the ground
    int _coopFlyMs = 0;                         // ms in the air (log)
    int CoopFlyEnergyCost() const;               // fly_energy of this machine if it runs the station, else 0
    float _coopFlyEnergyAcc = 0.0f;             // fly_energy (coop_station.txt): energy owed, under 1
    bool _coopFlyNoEnergy = false;              // fly_energy: the reserve ran out on this flight (it brakes)
    bool _coopTurning = false;                  // turn_station: the station is being turned (log when it stops)
    int _coopTurnSide = 0;                      // which way it is turning (-1, 0, 1) and for how long (ms)
    int _coopTurnMs = 0;
    float _coopYaw = 0.0;                       // copilot: the heading of the station in the last frame
    bool _coopYawSet = false;

    // COOP: batteries and fill mode of the shared station (owner -> copilot)
    void CoopGetState(int32_t *life, int32_t *move, int32_t *state, uint8_t *fill, uint8_t *load, uint8_t *loss) const
    {
        *life = _roboEnergyLife; *move = _roboEnergyMove; *state = _roboState;
        *fill = _roboFillMode; *load = _roboEnergyLoadFlags; *loss = _roboEnergyLossFlags;
    }
    void CoopSetReload(int32_t reloadPS) { _roboEnergyReloadPS = reloadPS; }
    void CoopSetState(int32_t life, int32_t move, int32_t state, uint8_t fill, uint8_t load, uint8_t loss)
    {
        _roboEnergyLife = life; _roboEnergyMove = move;
        // keep the local flags (player robo, ...) and only take the move state
        _roboState = (_roboState & ~ROBOSTATE_MOVE) | (state & ROBOSTATE_MOVE);
        _roboFillMode = fill; _roboEnergyLoadFlags = load; _roboEnergyLossFlags = loss;
    }
    
public:
    void HandleUserCommands(update_msg *arg);
    void ExecRemoteUserCommands(update_msg *arg); // COOP: order from the copilot
    
protected:

    void checkCommander();
    void InitForce(NC_STACK_ypabact *unit);
    void sub_4A9F24(NC_STACK_ypabact *unit);

    NC_STACK_ypabact *AllocForce(robo_loct1 *arg);

    void buildConquer();
    void buildDefense();
    void buildRobo();
    void buildReconnoitre();

    void buildRadar(update_msg *arg);
    void buildPower(update_msg *arg);
    void buildSafe(update_msg *arg);
    void changePlace();


    void AI_doWish(update_msg *arg);
    void AI_doMove(update_msg *arg);
    void AI_service(update_msg *arg);
    void AI_clearAttackerSlots();
    void AI_solveTrouble(update_msg *arg);
    void AI_checkWorld(update_msg *arg);

    void doBeamUpdate(int a2);
    void doUserCommands(update_msg *arg);
    void wallow(update_msg *arg);
    void searchEnemyRobo();
    void usersRoboEnergyCheck();

    void checkDanger();
    size_t checkCollisions(float a2);
    
    bool yparobo_func70__sub2__sub1();
    void yparobo_func70__sub2__sub0();
    int yparobo_func70__sub6__sub0(const Common::Point &sc);
    int yparobo_func70__sub6__sub2(const Common::Point &sc);
    int yparobo_func70__sub6__sub1(const Common::Point &sc);
    int yparobo_func70__sub6__sub7();
    int yparobo_func70__sub6__sub6(int *a2, Common::Point *pCellId);
    int yparobo_func70__sub6__sub5(int *a2, Common::Point *pCellId);
    int yparobo_func70__sub6__sub13();
    int CoopThreatDefenseTarget(int *cmdID, Common::Point *pCellId);
    bool CoopCampaignAI() const;                 // COOP campaign, AI on the host: the difficulty applies
    float CoopForceScale() const;                // size of the forces by number of players (x1 at 2)
    int32_t _coopDefenseClock = -100000; // last defence sent without waiting for the delay
    int yparobo_func70__sub6__sub12();
    int yparobo_func70__sub6__sub3(const Common::Point &sc);
    int yparobo_func70__sub6__sub4(const Common::Point &sc);
    int yparobo_func70__sub6__sub8();
    int yparobo_func70__sub6__sub9();
    int yparobo_func70__sub6__sub10();
    int yparobo_func70__sub6__sub11();
    int sub_4F4E48(const Common::Point &cellId);
    float sub_4F4C6C(NC_STACK_ypabact *bctnd);
    
    int yparobo_func134__sub1(robo_arg134 *arg);
    
    void sub_4A4538(NC_STACK_ypabact *bact);
    void sub_4A448C(NC_STACK_ypabact *bact);
    
    int sb_0x4a45cc__sub0(NC_STACK_ypabact *bact);
    void sb_0x4a7010__sub1__sub0(NC_STACK_ypabact *unit1, NC_STACK_ypabact *unit2);
    void sb_0x4a7010__sub1(NC_STACK_ypabact *unit, robo_t1 *rbt);
    int sub_4A5A08(NC_STACK_ypabact *bact, float a2, float a3);
    int sub_4A58C0(NC_STACK_ypabact *bact, NC_STACK_ypabact *bact2);
    
    void sub_4A1270(const vec3d &vaxis, float angle);
    void sub_4A1014(float angle);
    void sub_4A10E8(float angle);
    
    cellArea * yparobo_func0__sub0();
    void sub_4F4FF4(int a2, setTarget_msg *parg67);
    
    void yparobo_func71__sub0(update_msg *arg);
    int FindBestBldPowerStation();
    int FindBestBldDefenceCenter();
    int FindBestBldRadar();


public:
    // COOP: the copilot only NetUpdates the shared station, so it turns its
    // own (local) view here
    void CoopCopilotViewUpdate(update_msg *arg);
    void CoopPlaceGun(NC_STACK_ypabact *gun); // copilot: keep the gun it drives on the (mirrored) station

    //Data
    static constexpr const char * __ClassName = "yparobo.class";

    
    float _roboFlotage;
    World::rbcolls _roboColls;
    float _roboYPos;

    uint8_t _roboWFlags;
    int32_t _roboState;
    int _roboNewAI;
    int _roboTimeScale;

    uint8_t _roboEpConquer;
    uint8_t _roboEpRadar;
    uint8_t _roboEpPower;
    uint8_t _roboEpDefense;
    uint8_t _roboEpSafety;
    uint8_t _roboEpRecon;
    uint8_t _roboEpChangePlace;
    uint8_t _roboEpRobo;

    int _roboDockEnerg;
    int _roboDockCnt;
    uint32_t _roboDockUser;
    int _roboDockTime;
    vec3d _roboDockTargetPos;
    NC_STACK_ypabact *_roboDockTargetBact;
    uint8_t _roboDockTargetType;
    uint8_t _roboDockAggr;
    uint32_t _roboDockTargetCommandID;
    vec3d _roboDockPos;

    int _roboRadarValue;
    cellArea *_roboRadarCell;  //For AI
    int _roboRadarCellID;  //For AI
    int _roboRadarCellIndex;
    int _roboRadarTime;
    int _roboRadarDelay; //??

    int _roboSafetyValue;
    cellArea *_roboSafetyCell;  //For AI
    int _roboSafetyCellID;  //For AI
    int _roboSafetyCellIndex;
    int _roboSafetyTime;
    int _roboSafetyDelay; //??

    //Power
    int _roboPowerValue;
    cellArea *_roboPowerCell;  //For AI
    int _roboPowerCellID;  //For AI
    int _roboPowerCellIndex;
    int _roboPowerTime;
    int _roboPowerDelay; //??

    //Enemy
    int _roboEnemyValue;
    cellArea *_roboEnemyCell;  //For AI
    int _roboEnemyCellID;  //For AI
    uint32_t _roboEnemyCommandID;  //For AI
    int _roboEnemyTime;
    uint32_t _roboEnemyDiv;
    int _roboEnemyDelay; //??

    int _roboConqValue;
    cellArea *_roboConqCell;  //For AI
    int _roboConqCellID;  //For AI
    int _roboConqCellIndex;
    int _roboConqTime;
    int _roboConqDelay; //??

    int _roboPositionValue;
    cellArea *_roboPositionCell;  //For AI
    int _roboPositionCellID;  //For AI
    int _roboPositionCellIndex;  //For AI
    int _roboPositionTime;
    int _roboPositionDelay; //??
    
    int _roboExploreValue;
    cellArea *_roboExploreCell;  //For AI
    int _roboExploreCellID;  //For AI
    int _roboExploreCellIndex;  //For AI
    int _roboExploreTime;
    int _roboExploreDelay; //??
    
    int _roboDangerValue;
    cellArea *_roboDangerCell;  //For AI
    int _roboDangerCellID;  //For AI
    uint32_t _roboDangerCommandID;  //For AI
    int _roboDangerTime;
    int _roboDangerDelay; //??
    
    int _roboVehicleCellID;  //For AI
    cellArea *_roboVehicleCell;  //For AI
    int _roboVehicleDuty;  //For AI
    uint32_t _roboVehicleCommandID;  //For AI
    
    
    int _roboBuildingCellID;  //For AI
    cellArea *_roboBuildingCell;  //For AI
    int _roboBuildingDuty;  //For AI
    
    int _roboTestEnemyTime;
    
    std::vector<World::TRoboGun> _roboGuns;

    int _roboEnergyLife; //??
    
    int _roboEnergyMove; //??

    uint8_t _roboFillMode;
    uint8_t _roboEnergyLoadFlags;
    uint8_t _roboEnergyLossFlags;

    int _roboEnergyReloadPS; // Reload per second
    
    int _roboBuildSpare;
    int _roboVehicleSpare;
    
    int _roboBeamTimePre;
    vec3d _roboBeamPos;
    int _roboBeamFXTime;
    
    std::array<robo_t1, 16> _roboAttackers;
    int _roboAttackersTime;
    int _roboAttackersClearTime; //FIX IT
};

#endif // YROBO_H_INCLUDED

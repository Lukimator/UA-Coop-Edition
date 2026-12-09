#ifndef HDTRAILS_H_INCLUDED
#define HDTRAILS_H_INCLUDED

#include <stdint.h>
#include "vectors.h"

namespace TF { class TForm3D; }
class NC_STACK_ypabact;
class NC_STACK_ypamissile;
class NC_STACK_particle;
class NC_STACK_ypaworld;

// COOP (Remastered): muzzle flashes, machine gun / cannon tracers, missile exhaust and smoke trails.
// Ported from UA Reforged (reforge_trails.cpp, Amelia Aura, GPLv2); textures FX_tr_hot.png / FX_tr_smoke.png
// from the UA Reforged pack (CC BY-NC 4.0). Only looks: no game state, its own random numbers (the network
// game does not see it). Classic: every hook returns at once.
// Level (env UA_TRAILS, default 3): 0 off, 1 flashes + tracers + exhaust, 2 + smoke trails (and the 1998
// FIRESTORM bead trail hidden), 3 longer and denser smoke.
namespace HdTrails
{
    int Level();
    void Launch(NC_STACK_ypamissile *m, NC_STACK_ypabact *launcher, const vec3d &pos); // LaunchMissile, each weapon object
    void MissileMoved(NC_STACK_ypamissile *m);                                         // end of the missile's Move
    void MgunShot(NC_STACK_ypabact *shooter, const vec3d &to, bool own); // own: the unit I see from (no muzzle flash at the camera)                         // FireMinigun, each shot
    bool HideParticle(NC_STACK_particle *gen);  // level >= 2: a 1998 trail sprite our smoke replaces
    // every frame, before GFX::Engine.Rasterize(): the parts alive, to the GFX queue
    void Collect(int now, TF::TForm3D *view);

    // tests only (UA_TRAILS_STAGE=1): a firing range next to the host station, with its own camera
    void StageFrame(NC_STACK_ypaworld *yw, int32_t timeStamp);
    bool StageCamera(vec3d *eye, vec3d *target);
    double StageTimeSec();
}

#endif

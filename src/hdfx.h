#ifndef HDFX_H_INCLUDED
#define HDFX_H_INCLUDED

#include <stdint.h>
#include "vectors.h"

namespace TF { class TForm3D; }

// COOP (Remastered): explosions animated with the frames of a fire/smoke simulation made in Blender
// (rendered with Blender -> DATA/HDUI/FX_anim_fire.png, FX_anim_smoke.png), on top of
// the original effects. Only looks: no game state, its own random numbers (does not touch the network game).
namespace HdFx
{
    // kind 0 = a unit dies, 1 = big death (megadeth), 2 = a shot hits,
    // 3 = a machine gun bullet hits a unit, 4 = a bullet hits the ground or a building (no damage there)
    void Spawn(const vec3d &pos, float radius, int kind, int now);
    // every frame, before GFX::Engine.Rasterize(): the sprites that are alive, to the GFX queue
    void Collect(int now, TF::TForm3D *view);
    void Clear();
}

#endif

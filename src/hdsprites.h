#ifndef HDSPRITES_H_INCLUDED
#define HDSPRITES_H_INCLUDED

#include <stdint.h>
#include "vectors.h"

class NC_STACK_particle;
class NC_STACK_ypaworld;
struct area_arg_65;

// COOP (Remastered): the 1998 particle sprites of fire, smoke, debris, flashes and energy drawn as UA Reforged's
// flipbooks (port of reforge_fx.cpp, Amelia Aura, GPLv2; textures FX_rf_*.png from the UA Reforged pack,
// CC BY-NC 4.0), plus a light pool on the ground under the flashes. Same particles, positions, sizes and ages:
// only the picture changes. Env UA_FXSPRITES=0 turns it off. Classic: never.
namespace HdSprites
{
    bool On();
    void SetWorld(NC_STACK_ypaworld *yw);
    // false = the stage is not mapped: the caller draws the original sprite
    bool RenderParticle(NC_STACK_particle *gen, size_t stage, int32_t age, uint32_t seed,
                        const vec3d &worldPos, float scale, area_arg_65 *rndr);
}

#endif

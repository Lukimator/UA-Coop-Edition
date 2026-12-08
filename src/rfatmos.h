#ifndef RFATMOS_H_INCLUDED
#define RFATMOS_H_INCLUDED

// Style Reforged: UA Reforged's atmosphere, per sky (port of system/atmos.cpp + the legacy part of
// system/atmos_gl.cpp from UA Reforged, Amelia Aura, GPLv2; the table atmos.txt from its pack, CC BY-NC 4.0, in
// DATA/REFORGED.pak as data:hdui/rfatmos.txt). On the 1998 meshes (GFXEngine: _atmStdProg, not the sky, added
// light or smoke): the baked shade x the sky's colour grade, and the depth fog fades to the sky's horizon colour
// at that azimuth (8 sectors of 45 deg) instead of black, plus a light aerial haze from near range.
// Night skies: lit windows on the 1998 facade atlases (GFXEngine::AtmosWindowMask).

#include <string>

namespace RfAtmos
{
struct State
{
    bool active = false;
    bool night = false;
    float grade[3] = {1, 1, 1};
    float haze[8][3] = {};     // display 0..1, sector i centred on azimuth -180 + 45 i (atan2(x, z))
    float nearStart = 600.0f, nearRange = 2400.0f, nearMax = 0.0f;
    float windows = 0.0f;      // night: lit windows strength (0 = off)
    float sunDir[3] = {-0.551f, -0.695f, -0.462f}; // world (y DOWN), towards the sun: the light of the floor (gfx_ground.cpp)
    float sunTint[3] = {1, 1, 1}; // HD models (gfx_pbr.cpp): linear multiplier on the sun colour (strength included)
    float ambTint[3] = {1, 1, 1}; // HD models: linear multiplier on the ambient
    float hostLight = 1.0f;       // HD models: multiplier on the emissive maps (1.8 at night)
    int gen = 0;               // +1 at every level load (uniforms sent again)
};

const State &Get();
inline bool Active() { return Get().active; }

// level load (yw_loadSky, after RfSky::Apply): only with style Reforged and a row for the sky in the table
void OnLevelLoad(const std::string &skyName, bool newSky);
void Clear();
}

#endif

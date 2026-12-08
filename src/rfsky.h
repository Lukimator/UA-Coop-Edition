#ifndef RFSKY_H_INCLUDED
#define RFSKY_H_INCLUDED

// Style Reforged: UA Reforged's sky panoramas on the 1998 sky dome. Port of reforge_sky.cpp from UA Reforged
// (Amelia Aura, https://github.com/ameliaaura/uareforged, GPLv2); the panoramas are from its pack (CC BY-NC 4.0),
// as WebP in DATA/REFORGED.pak: data:hdui/rfsky3d_<sky>.wbp (3D cloud towers) or rfsky_<sky>.wbp (WebP: the engine cuts extensions to 3 letters), and
// data:hdui/rfsky.txt ("<sky> <drift deg/min>" lines). <sky> = the .bas name, lower case (objects/x4.base -> x4).
//
// The dome keeps its geometry (same planes: the fog and the ground fade behave the same); each triangle is
// subdivided so the panorama's UVs follow the view direction: u = azimuth (0..1 over 360 deg), v = elevation
// seen from the viewer (0 = zenith, 1 = kElevMin below the horizon).

#include <stdint.h>
#include <string>

class NC_STACK_base;

namespace RfSky
{
const float kElevMin = -40.0f; // panorama bottom edge, degrees

// true = the sky now uses the panorama (only with style Reforged and the pack)
bool Apply(NC_STACK_base *sky, const std::string &skyName, int skyHeight);
// frees the panorama (when the sky object is deleted); no-op without one
void Release();
// every frame: the slow azimuth drift (a few VBO updates a second); no-op without a drifting panorama
void Tick(NC_STACK_base *sky, uint32_t timeMs);
}

#endif

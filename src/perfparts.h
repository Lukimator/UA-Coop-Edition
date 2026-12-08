#ifndef PERFPARTS_H_INCLUDED
#define PERFPARTS_H_INCLUDED

// Tests: UA_PERF_PARTS=1 -> where a frame goes, part by part: CPU time (performance counter) and GPU time
// (GL timestamps, read 4 frames later so nothing waits). Averages every 2 s and at the end in the log
// ("PERF PARTS"). Inert unless set.
namespace PerfParts
{
enum Part
{
    FRAME = 0,   // BeginFrame .. after the swap
    PREREND,     // world update before the 3D (units, gui logic, net)
    COLLECT,     // sectors, super items, fillers -> render lists
    FXCOLLECT,   // particles, HdFx, trails
    SCENE,       // sky + Rasterize (all the 3D, glow included)
    SOLID,       //   solid lists
    TRANSP,      //   transparent list + HdFx/trails
    GLOW,        //   glow
    PIP,         // missile window
    HUD,         // 2D game interface (map, squadron manager, bars...)
    ENDFBO,      // DrawFBO (colour effects)
    GUIROOT,     // Gui::Root Draw + HwCompose
    SCREEN,      // DrawScreenSurface (2D layer upload and draw, HUD flush, lines, seg layer)
    SWAP,        // PacePresent + Flip
    S_MAIN,      //   screen2d: the 2D layer quad (upload + draw)
    S_HUD,       //   screen2d: HudFlush (HD interface pieces)
    S_LINE,      //   screen2d: line layer quad
    S_SEG,       //   screen2d: seg layer
    COUNT
};

bool On();
void Begin(Part p);
void End(Part p);
void FrameEnd(); // after the swap: rotates the GPU ring, logs every 2 s
void Report(const char *why);
enum Counter { C_HUDOPS = 0, C_HUDDRAWS, C_HUDCUTS, C_COUNT };
void Add(Counter c, int n); // per-frame counts, averaged in the report

struct Scope
{
    Part p;
    explicit Scope(Part pp) : p(pp) { Begin(p); }
    ~Scope() { End(p); }
};
}

#endif

// Tests: UA_PERF_PARTS (see perfparts.h)
#include <SDL2/SDL.h>
#include <SDL2/SDL_opengl.h>
#include <GL/glext.h>
#include <algorithm>
#include <cstdio>
#include <string>
#include "perfparts.h"
#include "log.h"

namespace PerfParts
{
namespace
{
const int RING = 4;
const char *s_names[COUNT] = {"frame", "prerender", "collect", "fxcollect", "scene3d", " solid", " transp", " glow",
                              "pip", "hud2d", "fbo", "guiroot", "screen2d", "swap", " s_main", " s_hud", " s_line", " s_seg"};

bool s_init = false, s_on = false, s_gl = false, s_sync = false; // UA_PERF_SYNC: glFinish at every cut (each part pays its own GPU work)
uint64_t s_freq = 1;
uint64_t s_cpuStart[COUNT] = {0};
double s_cpuSum[COUNT] = {0}, s_gpuSum[COUNT] = {0}, s_cpuMax[COUNT] = {0};
int s_frames = 0, s_gpuFrames = 0;
double s_cnt[C_COUNT] = {0};
uint64_t s_lastLog = 0;
double s_allCpu[COUNT] = {0}, s_allGpu[COUNT] = {0};
int s_allFrames = 0, s_allGpuFrames = 0;

// GPU: two timestamps per part per frame slot
GLuint s_q[RING][COUNT][2];
bool s_qUsed[RING][COUNT];
int s_slot = 0, s_framesDone = 0;

PFNGLGENQUERIESPROC pGenQueries = NULL;
PFNGLQUERYCOUNTERPROC pQueryCounter = NULL;
PFNGLGETQUERYOBJECTUI64VPROC pGetQueryObjectui64v = NULL;
PFNGLGETQUERYOBJECTIVPROC pGetQueryObjectiv = NULL;

void Init()
{
    s_init = true;
    s_on = SDL_getenv("UA_PERF_PARTS") != NULL;
    s_sync = SDL_getenv("UA_PERF_SYNC") != NULL;
    if ( !s_on )
        return;
    s_freq = SDL_GetPerformanceFrequency();
    pGenQueries = (PFNGLGENQUERIESPROC)SDL_GL_GetProcAddress("glGenQueries");
    pQueryCounter = (PFNGLQUERYCOUNTERPROC)SDL_GL_GetProcAddress("glQueryCounter");
    pGetQueryObjectui64v = (PFNGLGETQUERYOBJECTUI64VPROC)SDL_GL_GetProcAddress("glGetQueryObjectui64v");
    pGetQueryObjectiv = (PFNGLGETQUERYOBJECTIVPROC)SDL_GL_GetProcAddress("glGetQueryObjectiv");
    s_gl = pGenQueries && pQueryCounter && pGetQueryObjectui64v && pGetQueryObjectiv && SDL_GL_GetCurrentContext();
    if ( s_gl )
        pGenQueries(RING * COUNT * 2, &s_q[0][0][0]);
    std::fill(&s_qUsed[0][0], &s_qUsed[0][0] + RING * COUNT, false);
    ypa_log_out("PERF PARTS on (GPU timestamps %s)\n", s_gl ? "yes" : "no");
}

void ReadSlot(int slot)
{
    bool any = false;
    for (int p = 0; p < COUNT; p++)
    {
        if ( !s_qUsed[slot][p] )
            continue;
        GLuint64 a = 0, b = 0;
        pGetQueryObjectui64v(s_q[slot][p][0], GL_QUERY_RESULT, &a);
        pGetQueryObjectui64v(s_q[slot][p][1], GL_QUERY_RESULT, &b);
        if ( b > a )
            s_gpuSum[p] += (b - a) / 1e6;
        s_qUsed[slot][p] = false;
        any = true;
    }
    if ( any )
        s_gpuFrames++;
}
}

bool On()
{
    if ( !s_init )
        Init();
    return s_on;
}

// the missile window draws the 3D again inside PIP: its parts go to PIP only
static bool s_mute = false;

void Begin(Part p)
{
    if ( !On() || s_mute )
        return;
    if ( p == PIP )
        s_mute = true;
    if ( s_sync )
        glFinish();
    s_cpuStart[p] = SDL_GetPerformanceCounter();
    if ( s_gl )
        pQueryCounter(s_q[s_slot][p][0], GL_TIMESTAMP);
}

void End(Part p)
{
    if ( !On() || !s_cpuStart[p] || (s_mute && p != PIP) )
        return;
    if ( p == PIP )
        s_mute = false;
    if ( s_sync )
        glFinish();
    const double ms = (SDL_GetPerformanceCounter() - s_cpuStart[p]) * 1000.0 / s_freq;
    s_cpuSum[p] += ms;
    s_cpuMax[p] = std::max(s_cpuMax[p], ms);
    s_cpuStart[p] = 0;
    if ( s_gl )
    {
        pQueryCounter(s_q[s_slot][p][1], GL_TIMESTAMP);
        s_qUsed[s_slot][p] = true;
    }
}

void Report(const char *why)
{
    if ( !On() || !s_frames )
        return;
    for (int p = 0; p < COUNT; p++)
    {
        s_allCpu[p] += s_cpuSum[p];
        s_allGpu[p] += s_gpuSum[p];
    }
    s_allFrames += s_frames;
    s_allGpuFrames += s_gpuFrames;
    std::string line;
    char buf[96];
    for (int p = 0; p < COUNT; p++)
    {
        snprintf(buf, sizeof(buf), " %s %.2f/%.2f", s_names[p], s_cpuSum[p] / s_frames, s_gpuFrames ? s_gpuSum[p] / s_gpuFrames : 0.0);
        line += buf;
    }
    ypa_log_out("PERF PARTS %s (%d frames, %.0f fps, ms cpu/gpu):%s  | hud ops %.0f draws %.0f cuts %.0f\n", why, s_frames,
                s_cpuSum[FRAME] > 0 ? s_frames * 1000.0 / s_cpuSum[FRAME] : 0.0, line.c_str(),
                s_cnt[C_HUDOPS] / s_frames, s_cnt[C_HUDDRAWS] / s_frames, s_cnt[C_HUDCUTS] / s_frames);
    std::fill(s_cnt, s_cnt + C_COUNT, 0.0);
    if ( why[0] == 'e' ) // end: the whole run
    {
        line.clear();
        for (int p = 0; p < COUNT; p++)
        {
            snprintf(buf, sizeof(buf), " %s %.2f/%.2f", s_names[p], s_allCpu[p] / s_allFrames, s_allGpuFrames ? s_allGpu[p] / s_allGpuFrames : 0.0);
            line += buf;
        }
        ypa_log_out("PERF PARTS all (%d frames, %.0f fps, ms cpu/gpu):%s\n", s_allFrames,
                    s_allCpu[FRAME] > 0 ? s_allFrames * 1000.0 / s_allCpu[FRAME] : 0.0, line.c_str());
    }
    std::fill(s_cpuSum, s_cpuSum + COUNT, 0.0);
    std::fill(s_gpuSum, s_gpuSum + COUNT, 0.0);
    std::fill(s_cpuMax, s_cpuMax + COUNT, 0.0);
    s_frames = 0;
    s_gpuFrames = 0;
}

void Add(Counter c, int n)
{
    if ( On() )
        s_cnt[c] += n;
}

void FrameEnd()
{
    if ( !On() )
        return;
    s_frames++;
    if ( s_gl )
    {
        s_slot = (s_slot + 1) % RING;
        s_framesDone++;
        if ( s_framesDone >= RING )
            ReadSlot(s_slot); // written RING frames ago
    }
    const uint64_t now = SDL_GetPerformanceCounter();
    if ( !s_lastLog )
        s_lastLog = now;
    if ( now - s_lastLog > 2 * s_freq )
    {
        s_lastLog = now;
        Report("2s");
    }
}
}

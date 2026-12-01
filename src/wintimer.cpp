#include <inttypes.h>
#include "includes.h"
#include "nucleas.h"
#include "wintimer.h"
#include "utils.h"

int NC_STACK_wintimer::itimer_func64()
{
    Uint64 freq = SDL_GetPerformanceFrequency();
    Uint64 cnt = SDL_GetPerformanceCounter();
    uint32_t tik = cnt / (freq / 1024);

    int period = tik - ticks;

    if ( period < -2000 || period > 2000 ) // first call, or a long stall: start again
    {
        ticks = tik;
        return 1;
    }

    if ( period < 1 ) // COOP: over 1024 fps: lend a tick, the next frames pay it back (game time stays real time)
    {
        ticks += 1;
        return 1;
    }

    ticks = tik;
    return period;
}


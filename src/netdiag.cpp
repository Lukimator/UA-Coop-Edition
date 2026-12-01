#include <SDL2/SDL.h>
#include <string>
#include "fmtlib/printf.h"
#include "netdiag.h"
#include "log.h"

namespace NetDiag
{
Counters C;

void Max(std::atomic<uint32_t> &a, uint32_t v)
{
    uint32_t cur = a.load();
    while ( v > cur && !a.compare_exchange_weak(cur, v) )
        ;
}

namespace
{
const uint32_t PERIOD = 30000;
const float JUMP = 600.0; // over this the unit is put there at once (yw_netApplyVhclDataI)

struct Main
{
    int pingN = 0, pingMin = 0, pingMax = 0;
    int64_t pingSum = 0;
    uint32_t holes = 0, holeMax = 0, giveUps = 0;
    uint32_t vdLast = 0, vdGapMax = 0;
    uint32_t jumps = 0, jumpGid = 0;
    float jumpMax = 0, corrMax = 0;
    uint32_t slow = 0, slowMax = 0;
    uint32_t syncSent = 0, syncOk = 0, syncBad = 0;
};

Main M;
uint32_t periodStart = 0;
}

void PingSample(int ms)
{
    if ( ms < 0 )
        return;
    if ( !M.pingN || ms < M.pingMin )
        M.pingMin = ms;
    if ( ms > M.pingMax )
        M.pingMax = ms;
    M.pingSum += ms;
    M.pingN++;
}

void OrderHole(uint32_t ms)
{
    M.holes++;
    if ( ms > M.holeMax )
        M.holeMax = ms;
}

void OrderGiveUp()
{
    M.giveUps++;
}

void VhclGap()
{
    uint32_t now = SDL_GetTicks();
    if ( M.vdLast && now - M.vdLast > M.vdGapMax )
        M.vdGapMax = now - M.vdLast;
    M.vdLast = now;
}

void VhclGapReset()
{
    M.vdLast = 0;
}

void Correction(float err, uint32_t gid)
{
    if ( err >= JUMP )
    {
        M.jumps++;
        if ( err > M.jumpMax )
        {
            M.jumpMax = err;
            M.jumpGid = gid;
        }
    }
    else if ( err > M.corrMax )
        M.corrMax = err;
}

void SlowFrame(uint32_t ms)
{
    M.slow++;
    if ( ms > M.slowMax )
        M.slowMax = ms;
}

void SyncSent()
{
    M.syncSent++;
}

void SyncChecked(bool ok)
{
    if ( ok )
        M.syncOk++;
    else
        M.syncBad++;
}

void Tick(bool playing, bool host)
{
    uint32_t now = SDL_GetTicks();

    if ( !playing )
    {
        periodStart = 0;
        return;
    }

    if ( !periodStart )
    {
        // a level starts: what came before (lobby, loading, other level) is not counted
        M = Main();
        C.bytesOut = 0; C.bytesIn = 0; C.pktsOut = 0; C.pktsIn = 0;
        C.fullResends = 0; C.askedParts = 0; C.servedParts = 0; C.lostPkts = 0;
        periodStart = now;
        return;
    }

    uint32_t span = now - periodStart;
    if ( span < PERIOD )
        return;

    float secs = span / 1000.0;
    std::string ping = M.pingN ? fmt::sprintf("%d/%d/%d ms (%d)", M.pingMin, (int)(M.pingSum / M.pingN), M.pingMax, M.pingN) : std::string("-");
    std::string sync = host ? fmt::sprintf("sent %d", M.syncSent) : fmt::sprintf("ok %d bad %d", M.syncOk, M.syncBad);

    ypa_log_out("NETSTAT %ds: ping %s | out %.1f KB/s %d pk, in %.1f KB/s %d pk | resend %d, ask %d, served %d, lost %d | "
                "order held %d (max %d ms), gave up %d | unit data gap max %d ms | jumps %d (max %.0f, unit %x), corr max %.0f | "
                "slow frames %d (max %d ms) | sync %s\n",
                (int)(secs + 0.5), ping.c_str(),
                C.bytesOut.exchange(0) / 1024.0 / secs, (int)C.pktsOut.exchange(0),
                C.bytesIn.exchange(0) / 1024.0 / secs, (int)C.pktsIn.exchange(0),
                (int)C.fullResends.exchange(0), (int)C.askedParts.exchange(0), (int)C.servedParts.exchange(0), (int)C.lostPkts.exchange(0),
                M.holes, M.holeMax, M.giveUps, M.vdGapMax, M.jumps, M.jumpMax, M.jumpGid, M.corrMax,
                M.slow, M.slowMax, sync.c_str());

    uint32_t vdLast = M.vdLast;
    M = Main();
    M.vdLast = vdLast;
    periodStart = now;
}
}

#ifndef NETDIAG_H_INCLUDED
#define NETDIAG_H_INCLUDED

#include <atomic>
#include <cstdint>

// COOP (08-11): network figures for the logs. Everything is added up here (some from the net
// threads, hence atomic) and written as one NETSTAT line every 30 s of a net level (NetDiag::Report).
namespace NetDiag
{
struct Counters
{
    std::atomic<uint32_t> bytesOut{0}, bytesIn{0}; // UDP, with resends and system packets
    std::atomic<uint32_t> pktsOut{0}, pktsIn{0};
    std::atomic<uint32_t> fullResends{0};   // a guaranteed packet not confirmed in time: sent again whole
    std::atomic<uint32_t> askedParts{0};    // I asked the other side for missing pieces
    std::atomic<uint32_t> servedParts{0};   // the other side asked me for missing pieces
    std::atomic<uint32_t> lostPkts{0};      // given up for good
};

extern Counters C;

void Max(std::atomic<uint32_t> &a, uint32_t v);

// main thread only
void PingSample(int ms);                  // REQPING -> PONG, through the ordered guaranteed channel
void OrderHole(uint32_t ms);              // a guaranteed message held back waiting for an earlier one
void OrderGiveUp();
void VhclGap();                           // a VHCLDATA came (gap since the previous one)
void VhclGapReset();                      // paused / not playing: no gap
void Correction(float err, uint32_t gid); // drawn position vs. the received one, before the correction
void SlowFrame(uint32_t ms);
void SyncSent();
void SyncChecked(bool ok);

// writes the line if 30 s went by (and resets); playing = in a running net level
void Tick(bool playing, bool host);
}

#endif

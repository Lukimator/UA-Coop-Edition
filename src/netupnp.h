#ifndef NETUPNP_H_INCLUDED
#define NETUPNP_H_INCLUDED

#include <cstdint>
#include <string>
#include <vector>

// Internet play without touching the router: when hosting, ask the router (UPnP)
// to forward our UDP port, and find out the public IP to give to the other players.
// Runs in a background thread; the result is picked up with Poll().
namespace NetUpnp
{
    void Start(uint16_t port);   // host: open the port and look up the IPs
    void Stop();                 // close the port again (end of the session)

    // Once the lookup is over: the lines to show to the host (true only once)
    bool Poll(std::vector<std::string> *lines);

    // COOP 24-11: when internet players will not get in (CGNAT, no UPnP, router refused), two short lines for a
    // warning box to the host; empty if all is well or it is not known (picked up with the lines of Poll)
    void Warning(std::string *line1, std::string *line2);
    // third line of that box: a virtual LAN goes round the router (the others join with its IP)
    constexpr const char *VPN_HINT = "Or a VPN: Radmin, Tailscale, ZeroTier";

    // COOP 24-11: the result as data, for the lobby panel of the host (Remastered)
    enum { ST_NONE = 0, ST_CHECKING, ST_OPEN, ST_CGNAT, ST_NOUPNP, ST_REFUSED };
    struct Info
    {
        int state = ST_NONE;
        std::string pubIP, lanIP; // empty if not known
        uint16_t port = 0;
    };
    Info GetInfo();
}

#endif

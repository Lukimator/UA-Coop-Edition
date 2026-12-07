#include "netupnp.h"

#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <thread>

#include <SDL2/SDL.h>
#include <SDL2/SDL_net.h>
#include <miniupnpc/miniupnpc.h>
#include <miniupnpc/upnpcommands.h>

#if MINIUPNPC_API_VERSION < 18 // older miniupnpc: the states had no names
#define UPNP_NO_IGD 0
#define UPNP_CONNECTED_IGD 1
#define UPNP_PRIVATEIP_IGD 1
#endif
#include <miniupnpc/upnperrors.h>

#include "log.h"

namespace NetUpnp
{

namespace
{
    std::thread       worker;
    std::mutex        lock;
    std::atomic<bool> done{false};
    bool              reported = false;
    bool              running = false;

    uint16_t          mappedPort = 0;   // != 0: we opened this port on the router
    bool              haveUrls = false;
    UPNPUrls          urls;
    IGDdatas          igd;

    std::vector<std::string> result;
    std::string warn1, warn2; // COOP 24-11: Warning()
    Info info;                // COOP 24-11: GetInfo()

    // 10/8, 172.16/12, 192.168/16, 100.64/10 (CGNAT), 169.254/16
    bool IsPrivate(const std::string &ip)
    {
        unsigned a, b, c, d;
        if ( sscanf(ip.c_str(), "%u.%u.%u.%u", &a, &b, &c, &d) != 4 )
            return true;
        return a == 10 || (a == 172 && b >= 16 && b < 32) || (a == 192 && b == 168)
            || (a == 100 && b >= 64 && b < 128) || (a == 169 && b == 254) || a == 127 || a == 0;
    }

    bool IsIPv4(const std::string &ip)
    {
        unsigned a, b, c, d;
        char tail;
        return sscanf(ip.c_str(), "%u.%u.%u.%u%c", &a, &b, &c, &d, &tail) == 4 && a < 256 && b < 256 && c < 256 && d < 256;
    }

    // The public IP as seen from outside (plain HTTP, small reply)
    std::string AskPublicIP()
    {
        IPaddress addr;
        if ( SDLNet_ResolveHost(&addr, "api.ipify.org", 80) != 0 )
            return "";

        TCPsocket sock = SDLNet_TCP_Open(&addr);
        if ( !sock )
            return "";

        const char *req = "GET / HTTP/1.0\r\nHost: api.ipify.org\r\nUser-Agent: UA_source\r\n\r\n";
        std::string reply;

        if ( SDLNet_TCP_Send(sock, req, strlen(req)) == (int)strlen(req) )
        {
            SDLNet_SocketSet set = SDLNet_AllocSocketSet(1);
            SDLNet_TCP_AddSocket(set, sock);
            uint32_t deadline = SDL_GetTicks() + 4000;

            while ( SDL_GetTicks() < deadline && reply.size() < 4096 )
            {
                if ( SDLNet_CheckSockets(set, 250) <= 0 )
                    continue;
                char buf[512];
                int n = SDLNet_TCP_Recv(sock, buf, sizeof(buf));
                if ( n <= 0 )
                    break; // HTTP/1.0: the server closes when done
                reply.append(buf, n);
            }
            SDLNet_FreeSocketSet(set);
        }
        SDLNet_TCP_Close(sock);

        size_t body = reply.find("\r\n\r\n");
        if ( body == std::string::npos || reply.compare(0, 12, "HTTP/1.1 200") != 0 && reply.compare(0, 12, "HTTP/1.0 200") != 0 )
            return "";

        std::string ip = reply.substr(body + 4);
        while ( !ip.empty() && (ip.back() == '\r' || ip.back() == '\n' || ip.back() == ' ') )
            ip.pop_back();

        return IsIPv4(ip) ? ip : "";
    }

    void Work(uint16_t port)
    {
        std::vector<std::string> lines;
        char portStr[8];
        snprintf(portStr, sizeof(portStr), "%u", port);

        // 1. Router (UPnP)
        std::string lanIP, wanIP;
        bool opened = false;
        int upnpErr = 0;
        bool foundIGD = false;

        int err = 0;
        // Tests: UA_TESTUPNPFAIL=1: as a router without UPnP (the warning box to the host)
        UPNPDev *devs = SDL_getenv("UA_TESTUPNPFAIL") ? NULL : upnpDiscover(2000, NULL, NULL, UPNP_LOCAL_PORT_ANY, 0, 2, &err);
        if ( devs )
        {
            UPNPUrls u;
            IGDdatas d;
            char lan[64] = "", wan[64] = "";
            memset(&u, 0, sizeof(u));
            memset(&d, 0, sizeof(d));

#if MINIUPNPC_API_VERSION >= 18
            int igdState = UPNP_GetValidIGD(devs, &u, &d, lan, sizeof(lan), wan, sizeof(wan));
#else // miniupnpc 2.2 and older (Debian, Ubuntu, Mint): no WAN address, 1 = connected IGD
            (void)wan;
            int igdState = UPNP_GetValidIGD(devs, &u, &d, lan, sizeof(lan));
#endif
            if ( igdState == UPNP_CONNECTED_IGD || igdState == UPNP_PRIVATEIP_IGD )
            {
                foundIGD = true;
                lanIP = lan;

                char ext[64] = "";
                if ( UPNP_GetExternalIPAddress(u.controlURL, d.first.servicetype, ext) == UPNPCOMMAND_SUCCESS )
                    wanIP = ext;

                upnpErr = UPNP_AddPortMapping(u.controlURL, d.first.servicetype, portStr, portStr, lan,
                                              "Urban Assault (UA_source)", "UDP", NULL, "0");
                if ( upnpErr != UPNPCOMMAND_SUCCESS ) // some routers only take leases with a time
                    upnpErr = UPNP_AddPortMapping(u.controlURL, d.first.servicetype, portStr, portStr, lan,
                                                  "Urban Assault (UA_source)", "UDP", NULL, "86400");
                opened = (upnpErr == UPNPCOMMAND_SUCCESS);

                log_netlog("UPNP: router found (lan %s, wan %s), map UDP %s: %s\n", lan, wanIP.c_str(), portStr,
                           opened ? "ok" : strupnperror(upnpErr));
            }
            else
                log_netlog("UPNP: no usable router (state %d)\n", igdState);

            std::lock_guard<std::mutex> g(lock);
            if ( opened )
            {
                urls = u;
                igd = d;
                haveUrls = true;
                mappedPort = port;
            }
            else if ( igdState != UPNP_NO_IGD )
                FreeUPNPUrls(&u);

            freeUPNPDevlist(devs);
        }
        else
            log_netlog("UPNP: no router answered (error %d)\n", err);

        // Tests: UA_TESTUPNPFAIL=<1 no UPnP, 2 CGNAT, 3 the router refuses, 4 all well>: nothing real is asked (made-up
        // addresses); with an n after it, no warning box (the panel under it is seen)
        const char *tf = SDL_getenv("UA_TESTUPNPFAIL");
        if ( tf && tf[0] != '1' )
            lanIP = "192.168.100.123";
        if ( tf && tf[0] == '2' )
            wanIP = "100.64.1.2";
        if ( tf && tf[0] == '3' )
            foundIGD = true;
        if ( tf && tf[0] == '4' )
            opened = true;

        // 2. Public IP seen from outside
        std::string pubIP = tf ? std::string("203.113.113.145") : AskPublicIP();
        log_netlog("UPNP: public ip %s\n", pubIP.empty() ? "(unknown)" : pubIP.c_str());

        // 3. What the host has to know
        std::string portSuffix = std::string(":") + portStr; // always (07-12): the port is what has to be opened

        if ( !pubIP.empty() )
        {
            lines.push_back("Give this IP to the others:");
            lines.push_back("  " + pubIP + portSuffix);
        }
        else
            lines.push_back("Could not get your internet IP.");

        bool behindCGNAT = !wanIP.empty() && (IsPrivate(wanIP) || (!pubIP.empty() && wanIP != pubIP));

        std::string w1, w2;
        if ( opened && !behindCGNAT )
            lines.push_back("Router: UDP " + std::string(portStr) + " opened (UPnP).");
        else if ( behindCGNAT )
        {
            w1 = "CGNAT: internet players can't join.";
            w2 = "LAN is fine. Let someone else host.";
            lines.push_back("Your router is behind another one or");
            lines.push_back("CGNAT: players outside can't join.");
            lines.push_back("Ask the ISP for a public IP or let");
            lines.push_back("someone else host.");
        }
        else
        {
            if ( foundIGD )
                lines.push_back("Router refused to open the port.");
            else
                lines.push_back("No UPnP on the router.");
            w1 = foundIGD ? "The router refused to open the port." : "No UPnP: router port not opened.";
            w2 = "Forward UDP " + std::string(portStr) + " for internet play.";
            lines.push_back("Forward UDP " + std::string(portStr) + " to this PC by hand.");
        }

        if ( !w1.empty() )
            lines.push_back(VPN_HINT);

        if ( !lanIP.empty() )
            lines.push_back("Same network: " + lanIP + portSuffix);

        if ( tf && tf[1] == 'n' )
            w1.clear();

        if ( !w1.empty() )
            log_netlog("UPNP: warning to the host: %s / %s\n", w1.c_str(), w2.c_str());

        std::lock_guard<std::mutex> g(lock);
        result = lines;
        warn1 = w1;
        warn2 = w2;
        info.pubIP = pubIP;
        info.lanIP = lanIP;
        info.port = port;
        if ( behindCGNAT )
            info.state = ST_CGNAT;
        else if ( opened )
            info.state = ST_OPEN;
        else
            info.state = foundIGD ? ST_REFUSED : ST_NOUPNP;
        done = true;
    }
}

void Start(uint16_t port)
{
    Stop();

    std::lock_guard<std::mutex> g(lock);
    done = false;
    reported = false;
    result.clear();
    info = Info();
    info.state = ST_CHECKING;
    info.port = port;
    running = true;
    worker = std::thread(Work, port);
}

void Stop()
{
    if ( worker.joinable() )
        worker.join(); // at most a few seconds, only if the lookup is still going

    std::lock_guard<std::mutex> g(lock);
    if ( haveUrls )
    {
        if ( mappedPort )
        {
            char portStr[8];
            snprintf(portStr, sizeof(portStr), "%u", mappedPort);
            int r = UPNP_DeletePortMapping(urls.controlURL, igd.first.servicetype, portStr, "UDP", NULL);
            log_netlog("UPNP: unmap UDP %s: %s\n", portStr, r == UPNPCOMMAND_SUCCESS ? "ok" : strupnperror(r));
        }
        FreeUPNPUrls(&urls);
        haveUrls = false;
    }
    mappedPort = 0;
    running = false;
    info = Info();
}

bool Poll(std::vector<std::string> *lines)
{
    if ( !running || !done || reported )
        return false;

    std::lock_guard<std::mutex> g(lock);
    reported = true;
    *lines = result;
    return true;
}

Info GetInfo()
{
    std::lock_guard<std::mutex> g(lock);
    return info;
}

void Warning(std::string *line1, std::string *line2)
{
    std::lock_guard<std::mutex> g(lock);
    *line1 = warn1;
    *line2 = warn2;
}

}

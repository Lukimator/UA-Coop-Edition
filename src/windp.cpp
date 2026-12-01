#include <inttypes.h>
#include <stdio.h>
#include <stddef.h>
#include <string.h>
#include "includes.h"
#include "system/inpt.h"
#include "windp.h"
#include "netdiag.h"
#include "button.h"
#include "yw_net.h"
#include "system/inivals.h"
#include "locale/locale.h"
#include "netupnp.h"
#include "coopupdate.h"

const char *SERV_STR = "UA:SOURCE TEST NETWORK";

size_t NC_STACK_windp::Init(IDVList &stak)
{
    if ( !NC_STACK_network::Init(stak))
        return 0;

    if (!init())
    {
        Delete();
        return 0;
    }

    System::IniConf::ReadFromNucleusIni();
    guaranteed_md = System::IniConf::NetGmode.Get<int>();
    version_check = System::IniConf::NetVersionCheck.Get<bool>();
    _port = System::IniConf::NetPort.Get<int>();
    if ( _port <= 0 || _port > 65535 )
        _port = 61234;
    debug = System::IniConf::GameDebug.Get<bool>();
    return 1;
}

void NC_STACK_windp::_clear()
{
    for(int i = 0; i < MAX_PROVIDERS; i++)
        providers[i].clear();

    connType = 0;
    
    _hasLobby = false;
    _myName = "";
    
    _nextUsersGet = 0;
    _nextSessionsGet = 0;
    
    _sesID = 0;
    _sesName = "";

    version_ident = "";
    version_check = 0;

    norm_block = NULL;

    norm_size = 0;

    guaranteed_md = 0;

    debug = 0;

    zcli = NULL;
    zhost = NULL;
    zcon = NULL;
}

bool NC_STACK_windp::init()
{
    _clear();

    norm_block = (char *)malloc(0x10000);
    if (!norm_block)
    {
        deinit();
        return false;
    }

    norm_size = 0x10000;

    broadcastBuff.resize(CONF_SEND_SIZE);

    if (broadcastBuff.empty())
    {
        deinit();
        return false;
    }

    return true;
}

void NC_STACK_windp::deinit()
{

}

size_t NC_STACK_windp::Deinit()
{
    return NC_STACK_nucleus::Deinit();
}


size_t NC_STACK_windp::SetMode(bool hosting)
{
    if (hosting)
    {
        connType = 1;
        zhost = new ZNDNet::ZNDSingle(SERV_STR);
        zcon = zhost;
    }
    else
    {
        connType = 2;
        zcli = new ZNDNet::ZNDClient(SERV_STR);
        zcon = zcli;
    }
    return 1;
}

size_t NC_STACK_windp::GetMode()
{
    return connType;
}

void NC_STACK_windp::SetWantedName(const std::string &name)
{
    _myName = name.substr(0, ZNDNET_USER_NAME_MAX); // as netlib does with the others' (the host's own was kept whole)
}

std::string NC_STACK_windp::GetMyName()
{
    return _myName;
}

bool NC_STACK_windp::Connect(const std::string &connString)
{
    if ( !ConnectStart(connString) )
        return false;

    while ( true )
    {
        SDL_Delay(5);
        int r = ConnectPoll();
        if ( r != 0 )
            return r > 0;
    }
}

// COOP 24-11: "a.b.c.d" with a part over 255 or missing went to the name lookup and failed after a long wait
static bool LooksLikeBadIPv4(const std::string &host)
{
    if ( host.empty() || host.find_first_not_of("0123456789.") != std::string::npos )
        return false; // a name: the lookup says
    int parts = 0;
    size_t p = 0;
    while ( true )
    {
        size_t d = host.find('.', p);
        std::string part = host.substr(p, d == std::string::npos ? std::string::npos : d - p);
        if ( part.empty() || part.size() > 3 || atoi(part.c_str()) > 255 )
            return true;
        parts++;
        if ( d == std::string::npos )
            break;
        p = d + 1;
    }
    return parts != 4;
}

bool NC_STACK_windp::ConnectStart(const std::string &connString)
{
    _connErr.clear();
    _connWaiting = false;

    if (connType != 2)
    {
        _connErr = "No network.";
        return false;
    }
    
    // "host" or "host:port" (the host's net.port, if not the default)
    std::string hostName = connString;
    int port = _port;
    size_t colon = connString.rfind(':');
    if ( colon != std::string::npos && connString.find(':') == colon )
    {
        int p = atoi(connString.c_str() + colon + 1);
        if ( p > 0 && p <= 65535 )
            port = p;
        else
        {
            _connErr = "Bad port number.";
            return false;
        }
        hostName = connString.substr(0, colon);
    }

    if ( LooksLikeBadIPv4(hostName) )
    {
        _connErr = "That is not a valid IP address.";
        return false;
    }

    IPaddress server;
    if ( SDLNet_ResolveHost(&server, hostName.c_str(), port) != 0)
    {
        _connErr = "Unknown address.";
        return false;
    }
    
    _connLost = false;
    zcli->Start(_myName, server);
    
    _connDeadTime = SDL_GetTicks() + CONF_CONN_WAIT;
    _connWaiting = true;
    // COOP: both are needed and may come in any order, or one of them lost and repeated by the host. Going on
    // with only "you are in the session", I did not know who I was and stayed in the IP screen, connected
    _connGotConnected = false;
    _connGotJoined = false;
    return true;
}

int NC_STACK_windp::ConnectMsLeft() const
{
    if ( !_connWaiting )
        return 0;
    int left = (int32_t)(_connDeadTime - SDL_GetTicks());
    return left > 0 ? left : 0;
}

void NC_STACK_windp::ConnectCancel()
{
    if ( !_connWaiting )
        return;
    _connWaiting = false;
    if ( zcli ) // COOP 27-11: Reset may have deleted it already (Esc while connecting: crash)
        zcli->Stop();
}

int NC_STACK_windp::ConnectPoll()
{
    if ( !_connWaiting || !zcli )
    {
        _connWaiting = false;
        return -1;
    }

    bool waitConn = true;

    for(ZNDNet::Event *evt = zcli->Events_PopSystem(); evt != NULL; evt = zcli->Events_PopSystem())
    {
        switch( evt->type )
        {
            case ZNDNet::EVENT_CONNECTED:
                {
                    ZNDNet::EventNameID *dat = (ZNDNet::EventNameID *)evt;
                    _myName = dat->name;
                    _hasLobby = dat->value == 1 ? true : false;
                    _myID = dat->id;
                    _connGotConnected = true;
                    if (_hasLobby || _connGotJoined)
                        waitConn = false;
                }
                break;
            
            case ZNDNet::EVENT_SESSION_JOIN:
            {
                ZNDNet::EventNameID *dat = (ZNDNet::EventNameID *)evt;
                _sesID = dat->id;
                _sesName = dat->name;
                _connGotJoined = true;
                if ( _connGotConnected )
                    waitConn = false;
            }
            break;

            case ZNDNet::EVENT_DISCONNECT:
            case ZNDNet::EVENT_CONNERR:
                {
                    delete evt;
                    _connWaiting = false;
                    zcli->Stop();
                    _connErr = "The connection was refused.";
                    return -1;
                }
                break;
                
            default:
                break;
        }
        delete evt;
    }

    if ( waitConn )
    {
        if ( (int32_t)(SDL_GetTicks() - _connDeadTime) > 0 )
        {
            _connWaiting = false;
            zcli->Stop();
            _connErr = fmt::sprintf("No answer in %d s: check the IP.", CONF_CONN_WAIT / 1000);
            return -1;
        }
        return 0;
    }

    _connWaiting = false;
    ReloadUsersList();
    ReloadSessionsList();
    
    return 1;
}

bool NC_STACK_windp::IsConnected()
{
    if (connType != 2)
        return false;
    
    return zcli->GetStatus() == ZNDNet::NetUser::STATUS_CONNECTED;
}

bool NC_STACK_windp::HasLobby()
{
    if (!IsConnected())
        return false;
    
    return _hasLobby;
}

bool NC_STACK_windp::IsJoined()
{
    if (connType != 2)
        return false;
    
    return zcon->GetMySesID() != 0;
}


bool NC_STACK_windp::Host(const std::string &gameName, int playerNum)
{
    if (connType != 1)
        return false;
    
    zhost->Start(_myName, _port, gameName, playerNum);
    _myID = zhost->GetMyID();

    if ( !SDL_getenv("UA_TESTNOUPNP") ) // (tests: the router is left alone)
        NetUpnp::Start(_port); // open the port on the router and find the public IP
    
    ReloadUsersList();
    return true;
}



size_t NC_STACK_windp::EnumSessions(IDVPair *stak)
{
    //ask sessions
    printf("%s\n", __PRETTY_FUNCTION__);
    return 0;
}

size_t NC_STACK_windp::GetSessionName(windp_getNameMsg *sessName)
{
    if (sessName->id < _rawSessions.size())
    {
        sessName->name = _rawSessions.at(sessName->id).name;
        return 1;
    }
    return 0;
}

std::string NC_STACK_windp::GetCurrentSessionName()
{
    return _sesName;
}

size_t NC_STACK_windp::JoinSession(const std::string &sessName)
{
    //join session
    printf("%s\n", __PRETTY_FUNCTION__);
    return 0;
}

size_t NC_STACK_windp::CreateSession(windp_openSessionMsg *osm)
{
    //open session
    printf("%s\n", __PRETTY_FUNCTION__);
    return 0;
}

size_t NC_STACK_windp::GetSessionData(IDVPair *stak)
{
    //get session
    printf("%s\n", __PRETTY_FUNCTION__);
    return 0;
}

size_t NC_STACK_windp::CloseSession(IDVPair *stak)
{
    //close session
    if (connType == 1)
    {
        if (zhost)
            zhost->CloseSession(0);
    }
    printf("%s\n", __PRETTY_FUNCTION__);
    return 0;
}

size_t NC_STACK_windp::GetSessionStatus()
{
    if (!zcon)
        return SESSION_STATUS_NONE;

    return SESSION_STATUS_NONE;
}

size_t NC_STACK_windp::SetSessionName(const char *sessName)
{
    //set session name
    printf("%s\n", __PRETTY_FUNCTION__);
    return 0;
}

size_t NC_STACK_windp::CreatePlayer(windp_createPlayerMsg *cp)
{
    //create player
    printf("%s\n", __PRETTY_FUNCTION__);
    return 0;
}

size_t NC_STACK_windp::DeletePlayer(const char *playerName)
{
    //destroy player
    printf("%s\n", __PRETTY_FUNCTION__);
    return 0;
}


bool NC_STACK_windp::GetPlayerData(uint32_t index, TDPPlayerData *out) const
{
    //get player data
    if (index >= _rawUsers.size())
        return 0;
    
    const ZNDNet::UserInfo &usr = _rawUsers.at(index);
    out->name = usr.name;
    out->flags = usr.ID == _myID ? TDPPlayerData::NPD_ITSME : 0;
    out->Index = index;
    return 1;
}

std::vector<TDPPlayerData> NC_STACK_windp::GetPlayersData() const
{
    std::vector<TDPPlayerData> tmp;
    tmp.resize( _rawUsers.size() );
    
    for(uint32_t i = 0; i < _rawUsers.size(); i++)
    {
        TDPPlayerData &p = tmp[i];
        const ZNDNet::UserInfo &usr = _rawUsers.at(i);
        p.Index = i;
        p.name = usr.name;
        p.flags = usr.ID == _myID ? TDPPlayerData::NPD_ITSME : 0;
    }
    return tmp;
}

int32_t NC_STACK_windp::GetMyIndex() const
{
    return _myIndex;
}

std::string NC_STACK_windp::GetPlayerName(uint32_t index) const
{
    if (index >= _rawUsers.size())
        return std::string();
    return _rawUsers.at(index).name;
}

int32_t NC_STACK_windp::GetPlayerIndex(const std::string &name) const
{
    for(uint32_t i = 0; i < _rawUsers.size(); i++)
    {
        if ( !StriCmp(_rawUsers[i].name, name) )
            return i;
    }
    return -1;
}

bool NC_STACK_windp::IsPlayer(const std::string &name) const
{
    for(const ZNDNet::UserInfo &p : _rawUsers)
    {
        if ( !StriCmp(p.name, name) )
            return true;
    }
    return false;
}


bool NC_STACK_windp::Broadcast(void *data, size_t dataSize, bool garantee)
{
    return QueueBroadcast(data, dataSize, garantee);
}

bool NC_STACK_windp::Send(void *data, size_t dataSize, const std::string &recvID, bool garantee)
{
    FlushBroadcastBuffer();
    
    return SendLowLevel(data, dataSize, recvID, garantee);
}

size_t NC_STACK_windp::QueueBroadcast(void *data, size_t dataSize, bool garantee)
{
    if (!zcon)
        return 0;
    
    if ( broadcastBuff_off + dataSize > broadcastBuff.size() )
        FlushBroadcastBuffer();

    if ( dataSize > broadcastBuff.size() )
        return BroadcastLowLevel(data, dataSize, garantee);

    std::memcpy( broadcastBuff.data() + broadcastBuff_off, data, dataSize );
    broadcastBuff_off += dataSize;

    return dataSize;
}

static const size_t ORDER_HEADER = sizeof(uint32_t);
static const uint32_t ORDER_HOLD_MS = 5000; // what is missing was given up by the other side, or it is taking too long

uint32_t NC_STACK_windp::OrderNext(uint64_t recipient)
{
    uint32_t &n = _orderOut[recipient];
    return ++n;
}

// Every game message goes with a number in front: 0 = no order
void NC_STACK_windp::OrderSendTo(uint64_t id, void *data, size_t dataSize, bool garantee)
{
    // The host numbers per recipient, so sending to one leaves no hole for the others: always in order (coop4,
    // 17-11: with three or four players there was no order at all and after a cut a unit's release came before its
    // death -> "Drastic Error"). A client with more than two players: the original way, with no order (its
    // broadcast and what it sends to one player share the counter and would leave holes)
    const bool ordered = garantee && (zhost || _rawUsers.size() <= 2);
    const uint32_t order = ordered ? OrderNext(zcli ? 0 : id) : 0;

    std::vector<uint8_t> out(ORDER_HEADER + dataSize);
    std::memcpy(out.data(), &order, ORDER_HEADER);
    std::memcpy(out.data() + ORDER_HEADER, data, dataSize);
    zcon->SendData(id, out.data(), out.size(), (garantee ? ZNDNet::PKT_FLAG_GARANT : 0));
}

size_t NC_STACK_windp::BroadcastLowLevel(void *data, size_t dataSize, bool garantee)
{
    if (!zcon)
        return 0;

    if ( !_bcExclude.empty() || zhost )
    {
        // one by one to everybody else (COOP join in progress: not to that one)
        for (size_t i = 0; i < _rawUsers.size(); i++)
        {
            if ( (int32_t)i == _myIndex || !StriCmp(_rawUsers[i].name, _bcExclude) )
                continue;

            OrderSendTo(_rawUsers[i].ID, data, dataSize, garantee);
        }
        return dataSize;
    }

    // (a client: the list of players may not have come yet; its only other one is the host)
    const uint32_t order = (garantee && zcli && _rawUsers.size() <= 2) ? OrderNext(0) : 0;
    std::vector<uint8_t> out(ORDER_HEADER + dataSize);
    std::memcpy(out.data(), &order, ORDER_HEADER);
    std::memcpy(out.data() + ORDER_HEADER, data, dataSize);
    zcon->BroadcastData(out.data(), out.size(), (garantee ? ZNDNet::PKT_FLAG_GARANT : 0));

    return dataSize;
}

void NC_STACK_windp::OrderReceive(uint64_t from, windp_recvMsg &&msg)
{
    uint32_t order = 0;
    std::memcpy(&order, msg._data.data(), ORDER_HEADER);
    msg._data.erase(msg._data.begin(), msg._data.begin() + ORDER_HEADER);
    msg.data = msg._data.data();
    msg.size = msg._data.size();

    OrderedIn &in = _orderIn[from];

    if ( order == 0 || order < in.next ) // no order, or late: given up waiting for it
    {
        if ( order != 0 )
            log_netlog("NETORDER: %u came late (waiting for %u)\n", order, in.next);
        _orderReady.push_back(std::move(msg));
        return;
    }

    const bool wasEmpty = in.held.empty();
    if ( wasEmpty )
        in.heldSince = SDL_GetTicks();
    in.held.emplace(order, std::move(msg));

    for ( auto it = in.held.find(in.next); it != in.held.end(); it = in.held.find(in.next) )
    {
        _orderReady.push_back(std::move(it->second));
        in.held.erase(it);
        in.next++;
        in.heldSince = SDL_GetTicks();
    }

    if ( wasEmpty && !in.held.empty() )
        in.holeSince = SDL_GetTicks();
    else if ( !wasEmpty && in.held.empty() )
        NetDiag::OrderHole(SDL_GetTicks() - in.holeSince);
}

void NC_STACK_windp::OrderExpire()
{
    const uint32_t now = SDL_GetTicks();
    for ( auto &p : _orderIn )
    {
        OrderedIn &in = p.second;
        if ( in.held.empty() || now - in.heldSince < ORDER_HOLD_MS )
            continue;

        log_netlog("NETORDER: gave up waiting for %u, going on with %u (%d held)\n", in.next, in.held.begin()->first, (int)in.held.size());
        in.next = in.held.begin()->first;
        for ( auto it = in.held.find(in.next); it != in.held.end(); it = in.held.find(in.next) )
        {
            _orderReady.push_back(std::move(it->second));
            in.held.erase(it);
            in.next++;
        }
        NetDiag::OrderGiveUp();
        if ( in.held.empty() )
            NetDiag::OrderHole(now - in.holeSince);
        else
            in.holeSince = now; // another hole behind
        in.heldSince = now;
    }
}

void NC_STACK_windp::SetBroadcastExclude(const std::string &name)
{
    // Starting: what is already queued is held back from that player too.
    // Ending: what was queued meanwhile still skips it.
    if ( name.empty() )
        FlushBroadcastBuffer();
    _bcExclude = name;
}

size_t NC_STACK_windp::SendLowLevel(void *data, size_t dataSize, const std::string &recvID, bool garantee)
{
    if (!zcon)
        return 0;

    uint64_t id = GetUserID(recvID);
    if (!id)
        return 0;

    OrderSendTo(id, data, dataSize, garantee);
 
    return dataSize;
}

bool NC_STACK_windp::Recv(windp_recvMsg *recv)
{
    OrderExpire();

    if ( !_orderReady.empty() && !_orderHoldLoad )
    {
        windp_recvMsg &first = _orderReady.front();
        if ( first.senderName.empty() )
            first.senderName = GetUserName(first.from);

        // without the name of the sender the game takes it as nobody's: the list of players is on its way
        if ( !first.senderName.empty() || SDL_GetTicks() - first.since > ORDER_HOLD_MS )
        {
            *recv = std::move(first);
            recv->data = recv->_data.data();
            recv->size = recv->_data.size();
            _orderReady.pop_front();
            return true;
        }
    }

    ZNDNet::Event *evt = zcon->Events_Pop(); 
    
    if (!evt)
        return false;
    
    recv->msgType = RECVMSG_NONE;
    
    bool continueRecv = true;
    
    switch( evt->type )
    {
        case ZNDNet::EVENT_SESSION_LIST:
        {
            if (zcli)
                zcli->GetSessions(_rawSessions);
        }
        break;
        
        case ZNDNet::EVENT_SESSION_JOIN:
        {
            ZNDNet::EventNameID *dat = (ZNDNet::EventNameID *)evt;
            _sesID = dat->id;
            _sesName = dat->name;
        }
        break;
        
        case ZNDNet::EVENT_USER_ADD:
        {
            ZNDNet::EventNameID *dat = (ZNDNet::EventNameID *)evt;
            zcon->GetUsers(_rawUsers);
            UpdateOwnPlayerIndex();
            
            recv->msgType = RECVMSG_CREATEPLAYER;
            recv->senderName = dat->name;
        }
        break;

        case ZNDNet::EVENT_USER_LEAVE:
        {
            ZNDNet::EventNameID *dat = (ZNDNet::EventNameID *)evt;
            zcon->GetUsers(_rawUsers); 
            UpdateOwnPlayerIndex();
            
            recv->msgType = RECVMSG_DESTROYPLAYER;
            recv->senderName = dat->name;
            recv->leaveType = (int)dat->value;
        }
        break;
        
        case ZNDNet::EVENT_DATA:
        {
            ZNDNet::EventData *dat = (ZNDNet::EventData *)evt;
            
            windp_recvMsg in;
            in.msgType = RECVMSG_NORMAL;
            in._data.assign(dat->data, dat->data + dat->size);
            in.senderName = GetUserName(dat->from);
            in.cast = dat->cast;
            in.from = dat->from;
            in.since = SDL_GetTicks();
            if ( in._data.size() > ORDER_HEADER )
                OrderReceive(dat->from, std::move(in));
        }
        break;
        
        case ZNDNet::EVENT_USER_LIST:
        {
            zcon->GetUsers(_rawUsers);   
            UpdateOwnPlayerIndex();
        }
        break;

        case ZNDNet::EVENT_SESSION_END: // COOP: the host closed it
            if ( zcli )
                _connLost = true;
            break;

        case ZNDNet::EVENT_DISCONNECT:
        case ZNDNet::EVENT_CONNERR:
        {
            zcon->Stop();
            _connLost = true;
            continueRecv = false;
        }
        break;

        default:
            break;
    }
    delete evt;
    
    return continueRecv;
}

size_t NC_STACK_windp::FlushBroadcastBuffer()
{
    // flush buffer
    if (broadcastBuff_off == 0)
        return 0;
    
    size_t ret = BroadcastLowLevel(broadcastBuff.data(), broadcastBuff_off, true);

    if ( ret )
        broadcastBuff_off = 0;

    return ret;
}

size_t NC_STACK_windp::GetCaps(IDVPair *stak)
{
    // get caps info
    printf("%s\n", __PRETTY_FUNCTION__);
    return 0;
}

size_t NC_STACK_windp::LockSession(int *arg)
{
    // lock session
    printf("%s\n", __PRETTY_FUNCTION__);
    return 0;
}

size_t NC_STACK_windp::Reset(IDVPair *stak)
{
    if (zcli)
    {
        zcli->SendDisconnect();
        zcli->Stop();
        delete zcli;
    }
    else if (zhost)
    {
        zhost->CloseSession(0);
        zhost->Stop();
        delete zhost;
        NetUpnp::Stop(); // close the port on the router
    }
    
    zcon = NULL;
    zcli = NULL;
    zhost = NULL;
    _connLost = false;
    _connWaiting = false; // COOP 27-11: a connection in progress dies with the client
    _rawUsers.clear(); // COOP: nobody left from the old session
    _orderOut.clear();
    _orderIn.clear();
    _orderReady.clear();
    _orderLater.clear();
    _orderHoldLoad = false;
    _bcExclude.clear();
    // reset
    printf("%s\n", __PRETTY_FUNCTION__);
    return 0;
}

uint32_t NC_STACK_windp::GetPlayerCount() const
{
    return _rawUsers.size();
}

bool NC_STACK_windp::GetRemoteStart(windp_arg87 *arg)
{
    //check remote start
    arg->isClient = false;
    arg->isHoster = false;

    if (!zcon)
        return true;

    if (zcon == zhost)
    {
        arg->isHoster = true;
        return true;
    }

    if (zcon == zcli)
    {
        arg->isClient = true;
        return true;
    }

    return 1;
}

size_t NC_STACK_windp::GetLocalName(IDVPair *stak)
{
    //ask local machine
    printf("%s\n", __PRETTY_FUNCTION__);
    return 0;
}

void NC_STACK_windp::SetVersion(const std::string &ver)
{
    //set session ident
    version_ident = ver;
}

size_t NC_STACK_windp::GetProvType()
{
    // get provider type
    printf("%s\n", __PRETTY_FUNCTION__);
    return connType;
}

size_t NC_STACK_windp::GetStats(int *stak)
{
    // diagnos
    printf("%s\n", __PRETTY_FUNCTION__);
    return 0;
}


void NC_STACK_windp::ReloadUsersList()
{
    if (connType > 0 && zcon && SDL_GetTicks() > _nextUsersGet)
    {
        _nextUsersGet = SDL_GetTicks() + CONF_USERS_GET_TIME;
        zcon->GetUsers(_rawUsers);
        UpdateOwnPlayerIndex();
    }
}

void NC_STACK_windp::UpdateOwnPlayerIndex()
{
    for(_myIndex = 0; _myIndex < (int32_t)_rawUsers.size(); _myIndex++)
    {
        if (_rawUsers[_myIndex].ID == _myID)
            return;
    }
    
    _myIndex = -1;
}

void NC_STACK_windp::ReloadSessionsList()
{
    if (connType > 0 && zcli && SDL_GetTicks() > _nextSessionsGet)
    {
        _nextSessionsGet = SDL_GetTicks() + CONF_SESS_GET_TIME;
        zcli->GetSessions(_rawSessions);
    }
}


uint64_t NC_STACK_windp::GetUserID(const std::string &name)
{
    for(const ZNDNet::UserInfo& inf : _rawUsers)
        if (name.compare(inf.name) == 0)
            return inf.ID;
    return 0;
}

std::string NC_STACK_windp::GetUserName(uint64_t id)
{
    for(const ZNDNet::UserInfo& inf : _rawUsers)
        if (inf.ID == id)
            return inf.name;
    return "";
}

















void UserData::yw_FractionInit()
{
    const TMapRegionInfo &lvl = p_YW->_globalMapRegions.MapRegions[ netLevelID ];

    FreeFraction = lvl.FractionsBits & ( World::OWNER_RESIST_BIT |   World::OWNER_GHOR_BIT
                                     |   World::OWNER_MYKO_BIT   |   World::OWNER_TAER_BIT );
    uint32_t frkt = 0;
    if ( FreeFraction & World::OWNER_RESIST_BIT )
    {
        frkt = World::OWNER_RESIST_BIT;
    }
    else if ( FreeFraction & World::OWNER_GHOR_BIT )
    {
        frkt =  World::OWNER_GHOR_BIT;
    }
    else if ( FreeFraction & World::OWNER_MYKO_BIT )
    {
        frkt = World::OWNER_MYKO_BIT;
    }
    else if ( FreeFraction & World::OWNER_TAER_BIT )
    {
        frkt = World::OWNER_TAER_BIT;
    }

    SelectedFraction = frkt;
    FreeFraction &= ~frkt;
}

void UserData::AfterMapChoose()
{
    if ( netSel < 0 )
        return;

    if ( !p_YW->_isNetGame )
    {
        if ( netLevelID == 0 )
        {
            // COOP campaign entry: a placeholder level for the session, the real one is picked on the map
            netCoopMode = NETMODE_COOPCAMPAIGN;
            CoopHostSession();
            return;
        }

        if ( netCoopMode != NETMODE_COOPCAMPAIGN )
            netCoopMode = NETMODE_NORMAL; // multiplayer maps: everyone with their own faction
    }
    else if ( netLevelID == 0 )
        return; // no switching to the coop campaign inside a session

    // COOP campaign: back in the lobby of a running session, the host picks the
    // next level; the old in-session code below (SETLEVEL) does it.
    bool coopInSession = p_YW->_coopBackToLobby && p_YW->_isNetGame;

    if ( !coopInSession )
    switch ( p_YW->_netDriver->GetMode() )
    {
        case 1:
        {
            std::string bff = fmt::sprintf("%d%s%s%s%s", netLevelID, "|", p_YW->_netDriver->GetMyName(), "|", p_YW->_buildDate);
            p_YW->_netDriver->Host(bff, netCoopMode == NETMODE_COOPCAMPAIGN ? NC_STACK_ypaworld::COOP_MAXPLAYERS : 4); // COOP4: station player + up to 3 copilots
            
            p_YW->_isNetGame = true;
            netSel = -1;
            netSelMode = NETSCREEN_INSESSION;
            netName = "";
            netNameCurPos = 0;
            network_listvw.firstShownEntries = 0;
            network_listvw.selectedEntry = 0;

            lobbyPlayers[ 0 ].Name = p_YW->_netDriver->GetMyName();

            yw_FractionInit();

            rdyStart = true;
            lobbyPlayers[0].Ready = true;
        }
        break;
            
        case 2:
            
            break;
        
        default:
            break;
    }

    if ( !coopInSession )
        return;

    if ( coopInSession || p_YW->_netDriver->GetSessionStatus() )
    {
        TMapRegionInfo &lvl = p_YW->_globalMapRegions.MapRegions[ netLevelID ];

        int numpl = p_YW->_netDriver->GetPlayerCount();

        netSelMode = NETSCREEN_INSESSION;
        netName = "";
        netNameCurPos = 0;
        network_listvw.firstShownEntries = 0;
        network_listvw.selectedEntry = 0;
        netSel = -1;

        bool selected = false;
        int plid = 0;

        if ( lvl.IsFraction(World::OWNER_RESIST) )
        {
            SelectedFraction = World::OWNER_RESIST_BIT;
            FreeFraction &= ~World::OWNER_RESIST_BIT;
            lobbyPlayers[ plid ].NetFraction = World::OWNER_RESIST_BIT;
            numpl--;
            plid++;
            selected = true;
        }
        else
        {
            FreeFraction &= ~World::OWNER_RESIST_BIT;
        }

        if ( lvl.IsFraction(World::OWNER_GHOR) )
        {
            if (numpl > 0)
            {
                numpl--;
                FreeFraction &= ~World::OWNER_GHOR_BIT;
                lobbyPlayers[ plid ].NetFraction = World::OWNER_GHOR_BIT;
                plid++;
                if (!selected)
                {
                    selected = true;
                    SelectedFraction = World::OWNER_GHOR_BIT;
                }
            }
        }
        else
        {
            FreeFraction &= ~World::OWNER_GHOR_BIT;
        }

        if ( lvl.IsFraction(World::OWNER_MYKO) )
        {
            if (numpl > 0)
            {
                numpl--;
                FreeFraction &= ~World::OWNER_MYKO_BIT;
                lobbyPlayers[ plid ].NetFraction = World::OWNER_MYKO_BIT;
                plid++;
                if (!selected)
                {
                    selected = true;
                    SelectedFraction = World::OWNER_MYKO_BIT;
                }
            }
        }
        else
        {
            FreeFraction &= ~World::OWNER_MYKO_BIT;
        }

        if ( lvl.IsFraction(World::OWNER_TAER) )
        {
            if (numpl > 0)
            {
                numpl--;
                FreeFraction &= ~World::OWNER_TAER_BIT;
                lobbyPlayers[ plid ].NetFraction = World::OWNER_TAER_BIT;
                plid++;
                if (!selected)
                {
                    selected = true;
                    SelectedFraction = World::OWNER_TAER_BIT;
                }
            }
        }
        else
        {
            FreeFraction &= ~World::OWNER_TAER_BIT;
        }

        for(TNetPlayerLobbyData &pl : lobbyPlayers)
            pl.DataChecksum = 0;

        uamessage_setLevel msg_slvl;
        msg_slvl.lvlID = netLevelID;
        msg_slvl.msgID = UAMSG_SETLEVEL;
        msg_slvl.owner = 0;

        p_YW->NetBroadcastMessage(&msg_slvl, sizeof(msg_slvl), true);

        p_YW->SendCRC(netLevelID);

        p_YW->_netDriver->FlushBroadcastBuffer();

        std::string bff = fmt::sprintf("%d%s%s%s%s", netLevelID, "|", netPlayerName, "|", p_YW->_buildDate);

        p_YW->_netDriver->SetSessionName(bff.c_str());
    }
    else if ( remoteMode )
    {
        TMapRegionInfo &lvl = p_YW->_globalMapRegions.MapRegions[ netLevelID ];

        int numpl = p_YW->_netDriver->GetPlayerCount();

        netSelMode = NETSCREEN_INSESSION;
        netName = "";
        netNameCurPos = 0;
        network_listvw.firstShownEntries = 0;
        network_listvw.selectedEntry = 0;
        netSel = -1;

        bool selected = false;
        int plid = 0;

        if ( lvl.IsFraction(World::OWNER_RESIST) )
        {
            SelectedFraction = World::OWNER_RESIST_BIT;
            FreeFraction &= ~World::OWNER_RESIST_BIT;
            lobbyPlayers[ plid ].NetFraction = World::OWNER_RESIST_BIT;
            numpl--;
            plid++;
            selected = true;
        }
        else
        {
            FreeFraction &= ~World::OWNER_RESIST_BIT;
        }

        if ( lvl.IsFraction(World::OWNER_GHOR) )
        {
            if (numpl > 0)
            {
                numpl--;
                FreeFraction &= ~World::OWNER_GHOR_BIT;
                lobbyPlayers[ plid ].NetFraction = World::OWNER_GHOR_BIT;
                plid++;
                if (!selected)
                {
                    selected = true;
                    SelectedFraction = World::OWNER_GHOR_BIT;
                }
            }
        }
        else
        {
            FreeFraction &= ~World::OWNER_GHOR_BIT;
        }

        if ( lvl.IsFraction(World::OWNER_MYKO) )
        {
            if (numpl > 0)
            {
                numpl--;
                FreeFraction &= ~World::OWNER_MYKO_BIT;
                lobbyPlayers[ plid ].NetFraction = World::OWNER_MYKO_BIT;
                plid++;
                if (!selected)
                {
                    selected = true;
                    SelectedFraction = World::OWNER_MYKO_BIT;
                }
            }
        }
        else
        {
            FreeFraction &= ~World::OWNER_MYKO_BIT;
        }

        if ( lvl.IsFraction(World::OWNER_TAER) )
        {
            if (numpl > 0)
            {
                numpl--;
                FreeFraction &= ~World::OWNER_TAER_BIT;
                lobbyPlayers[ plid ].NetFraction = World::OWNER_TAER_BIT;
                plid++;
                if (!selected)
                {
                    selected = true;
                    SelectedFraction = World::OWNER_TAER_BIT;
                }
            }
        }
        else
        {
            FreeFraction &= ~World::OWNER_TAER_BIT;
        }

        uamessage_lobbyInit limsg;
        limsg.lvlID = netLevelID;
        limsg.msgID = UAMSG_LOBBYINIT;
        limsg.owner = 0;

        p_YW->NetBroadcastMessage(&limsg, sizeof(limsg), true);

        p_YW->_netDriver->FlushBroadcastBuffer();
    }
    else
    {
        if (isHost)
        {
            std::string bff = fmt::sprintf("%d%s%s%s%s", netLevelID, "|", netPlayerName, "|", p_YW->_buildDate);

            if (p_YW->_netDriver->GetProvType() == 4) //MODEM!!!!
                GFX::Engine.windd_func320(NULL);

            windp_openSessionMsg os;
            os.name = bff.c_str();
            os.maxplayers = 4;

            size_t res = p_YW->_netDriver->CreateSession(&os);

            if (p_YW->_netDriver->GetProvType() == 4) //MODEM!!!!
                GFX::Engine.windd_func321(NULL);

            if ( !res )
                return;
        }

        windp_createPlayerMsg cp;
        cp.name = netPlayerName.c_str();
        cp.flags = 1;

        if (p_YW->_netDriver->CreatePlayer(&cp))
        {
            p_YW->_isNetGame = true;
            netSel = -1;
            netSelMode = NETSCREEN_INSESSION;
            netName = "";
            netNameCurPos = 0;
            network_listvw.firstShownEntries = 0;
            network_listvw.selectedEntry = 0;

            int plid = p_YW->_netDriver->GetPlayerCount();

            lobbyPlayers[ plid - 1 ].Name = cp.name;

            yw_FractionInit();

            rdyStart = true;
            lobbyPlayers[ plid - 1].Ready = true;
        }
    }
}

void UserData::yw_NetOKProvider()
{
    if ( netSel == 0 || netSel == 1 )
    {
        GFX::Engine.windd_func320(NULL);

        if ( p_YW->_netDriver->SetMode(netSel == 0) )
        {
            netSelMode = NETSCREEN_ENTER_NAME;
            netSel = -1;
            network_listvw.firstShownEntries = 0;
            network_listvw.selectedEntry = 0;

            p_YW->GuiWinClose( &network_listvw );

            CoopNetPrefsLoad();
            if ( netPlayerName.size() > ZNDNET_USER_NAME_MAX ) // (from callsign.def)
                netPlayerName.resize(ZNDNET_USER_NAME_MAX);
            netName = netPlayerName;

            netNameCurPos = netName.size();
        }

        GFX::Engine.windd_func321(NULL);

        update_time_norm = 200;
        flush_time_norm = 200;
    }
}

void UserData::yw_JoinNetGame()
{
    if ( p_YW->_netDriver->GetProvType() != 4 || modemAskSession )
    {
        windp_getNameMsg gName;
        gName.id = netSel;

        if ( p_YW->_netDriver->GetSessionName(&gName) )
        {
            if ( p_YW->_netDriver->GetProvType() == 4 )
                GFX::Engine.windd_func320(NULL);

            if ( p_YW->_netDriver->JoinSession(gName.name) )
            {
                if ( p_YW->_netDriver->GetProvType() == 4 )
                    GFX::Engine.windd_func321(NULL);

                netName = "";
                netNameCurPos = 0;
                netLevelID = 0;

                std::string buf = gName.name;

                for (size_t i = 0; i < buf.length(); i++)
                {
                    if (buf[i] == '"')
                    {
                        buf.resize(i);

                        netLevelID = atoi(buf.c_str());
                        break;
                    }
                }
                network_listvw.firstShownEntries = 0;
                netLevelName = p_YW->GetLevelName(netLevelID);

                for(TDPPlayerData &p : p_YW->_netDriver->GetPlayersData())
                {
                    lobbyPlayers[p.Index].Name = p.name;
                    
                    if (p.IsItMe())
                    {
                        lobbyPlayers[p.Index].Name += "X";
                    }
                }

                windp_createPlayerMsg crPlayerMsg;
                crPlayerMsg.name = netPlayerName.c_str();
                crPlayerMsg.flags = 1;

                if ( p_YW->_netDriver->CreatePlayer(&crPlayerMsg) )
                {
                    p_YW->_isNetGame = true;
                    netSel = -1;
                    netSelMode = NETSCREEN_INSESSION;
                    netName = "";
                    netNameCurPos = 0;
                    network_listvw.firstShownEntries = 0;
                    network_listvw.selectedEntry = 0;
                    isHost = false;

                    yw_FractionInit();
                }

                rdyStart = false;
                int32_t myIndex = p_YW->_netDriver->GetMyIndex();
                if (myIndex != -1)
                    lobbyPlayers[myIndex].Ready = false;

                p_YW->SendCRC(netLevelID);
            }
            else
            {
                if ( p_YW->_netDriver->GetProvType() == 4 )
                    GFX::Engine.windd_func320(NULL);

                //sb_0x46bb54__sub0(p_ypaworld, get_lang_string(p_ypaworld->string_pointers_p2, 2400, "YPA ERROR MESSAGE"), get_lang_string(p_ypaworld->string_pointers_p2, 2401, "SESSION NOT LONGER AVAILABLE"));
                fmt::printf("%s: %s\n", Locale::Text::Advanced(Locale::ADV_ERRHEAD), Locale::Text::Advanced(Locale::ADV_ERRNOSESS));

                if ( p_YW->_netDriver->GetProvType() == 4 )
                {
                    netSel = -1;
                    ExitFromNetworkToMain();
                }
                else
                {
                    p_YW->_netDriver->EnumSessions(NULL);
                }
            }
        }
    }
    else
    {
        if ( p_YW->_netDriver->GetProvType() == 4 )
            GFX::Engine.windd_func320(NULL);

        if ( p_YW->_netDriver->EnumSessions(NULL) )
        {
            modemAskSession = true;
        }

        if ( p_YW->_netDriver->GetProvType() == 4 )
            GFX::Engine.windd_func321(NULL);
    }
}

void UserData::JoinLobbyLessGame()
{
    if (p_YW->_netDriver->IsConnected())
    {
        uint32_t waitForSession = SDL_GetTicks() + 1000;
        while (SDL_GetTicks() < waitForSession && !p_YW->_netDriver->IsJoined())
            SDL_Delay(10);
        
        if (p_YW->_netDriver->IsJoined())
        {
            netName = "";
            netNameCurPos = 0;
            netLevelID = 0;

            std::string buf = p_YW->_netDriver->GetCurrentSessionName();
            printf("%s\n", buf.c_str());

            // Session name = "level|host name|version": a different exe desyncs or
            // crashes the game, so don't even enter the lobby.
            size_t verPos = buf.rfind('|');
            std::string hostVer = (verPos != std::string::npos) ? buf.substr(verPos + 1) : std::string();
            if ( hostVer != p_YW->_buildDate )
            {
                log_netlog("VERSION: host has '%s', I have '%s' -> not joining\n", hostVer.c_str(), p_YW->_buildDate.c_str());
                yw_netcleanup();
                // With the updater set up (update_url.txt) it offers the update right here
                const std::string vers = fmt::sprintf("Host: version %s - You: version %s", CoopUpdate::ShortVersion(hostVer), CoopUpdate::ShortVersion(p_YW->_buildDate));
                if ( !CoopUpdate::Offer(this, vers) )
                    ShowMenuMsgBox(0, "Different game version than the host: update the game.", vers, true);
                return;
            }

            for (size_t i = 0; i < buf.length(); i++)
            {
                if (buf[i] == '|')
                {
                    buf.resize(i);

                    netLevelID = std::stoi(buf);
                    break;
                }
            }
            network_listvw.firstShownEntries = 0;
            netLevelName = p_YW->GetLevelName(netLevelID);

            for(TDPPlayerData &p : p_YW->_netDriver->GetPlayersData())
            {
                lobbyPlayers[p.Index].Name = p.name;

                if (p.IsItMe())
                {
                    lobbyPlayers[p.Index].Name += "X";
                }
            }
                
            p_YW->_isNetGame = true;
            netSel = -1;
            netSelMode = NETSCREEN_INSESSION;
            netName = "";
            netNameCurPos = 0;
            network_listvw.firstShownEntries = 0;
            network_listvw.selectedEntry = 0;
            p_YW->GuiWinOpen( &network_listvw );
            isHost = false;

            yw_FractionInit();
        }
    }
    return;
    
    if ( p_YW->_netDriver->GetProvType() != 4 || modemAskSession )
    {
        windp_getNameMsg gName;
        gName.id = netSel;

        if ( p_YW->_netDriver->GetSessionName(&gName) )
        {
            if ( p_YW->_netDriver->GetProvType() == 4 )
                GFX::Engine.windd_func320(NULL);

            if ( p_YW->_netDriver->JoinSession(gName.name) )
            {
                if ( p_YW->_netDriver->GetProvType() == 4 )
                    GFX::Engine.windd_func321(NULL);

                netName = "";
                netNameCurPos = 0;
                netLevelID = 0;

                std::string buf = gName.name;

                for (size_t i = 0; i < buf.length(); i++)
                {
                    if (buf[i] == '"')
                    {
                        buf.resize(i);

                        netLevelID = atoi(buf.c_str());
                        break;
                    }
                }
                network_listvw.firstShownEntries = 0;
                netLevelName = p_YW->GetLevelName(netLevelID);

                for(TDPPlayerData &p : p_YW->_netDriver->GetPlayersData())
                {
                    lobbyPlayers[p.Index].Name = p.name;
                    
                    if (p.IsItMe())
                    {
                        lobbyPlayers[p.Index].Name += "X";
                    }
                }

                windp_createPlayerMsg crPlayerMsg;
                crPlayerMsg.name = netPlayerName.c_str();
                crPlayerMsg.flags = 1;

                if ( p_YW->_netDriver->CreatePlayer(&crPlayerMsg) )
                {
                    p_YW->_isNetGame = true;
                    netSel = -1;
                    netSelMode = NETSCREEN_INSESSION;
                    netName = "";
                    netNameCurPos = 0;
                    network_listvw.firstShownEntries = 0;
                    network_listvw.selectedEntry = 0;
                    isHost = false;

                    yw_FractionInit();
                }

                rdyStart = false;
                int32_t myIndex = p_YW->_netDriver->GetMyIndex();
                if (myIndex != -1)
                    lobbyPlayers[myIndex].Ready = false;

                p_YW->SendCRC(netLevelID);
            }
            else
            {
                if ( p_YW->_netDriver->GetProvType() == 4 )
                    GFX::Engine.windd_func320(NULL);

                //sb_0x46bb54__sub0(p_ypaworld, get_lang_string(p_ypaworld->string_pointers_p2, 2400, "YPA ERROR MESSAGE"), get_lang_string(p_ypaworld->string_pointers_p2, 2401, "SESSION NOT LONGER AVAILABLE"));
                fmt::printf("%s: %s\n", Locale::Text::Advanced(Locale::ADV_ERRHEAD), Locale::Text::Advanced(Locale::ADV_ERRNOSESS));

                if ( p_YW->_netDriver->GetProvType() == 4 )
                {
                    netSel = -1;
                    ExitFromNetworkToMain();
                }
                else
                {
                    p_YW->_netDriver->EnumSessions(NULL);
                }
            }
        }
    }
    else
    {
        if ( p_YW->_netDriver->GetProvType() == 4 )
            GFX::Engine.windd_func320(NULL);

        if ( p_YW->_netDriver->EnumSessions(NULL) )
        {
            modemAskSession = true;
        }

        if ( p_YW->_netDriver->GetProvType() == 4 )
            GFX::Engine.windd_func321(NULL);
    }
}

int yw_DestroyPlayer(NC_STACK_ypaworld *yw, const char *playerName)
{
    int32_t plID = yw->_netDriver->GetPlayerIndex(playerName);
    UserData *usr = yw->_GameShell;

    if ( plID != -1 )
    {
        for (size_t i = plID; i < usr->lobbyPlayers.size() - 1; i++ )
            usr->lobbyPlayers[ i ] = usr->lobbyPlayers[ i + 1 ];
    }

    return yw->_netDriver->DeletePlayer(playerName);
}

void UserData::yw_netcleanup()
{
    coopMap = false;
    netCoopMode = NETMODE_NORMAL;
    p_YW->CoopRestoreOwnMap();
    p_YW->CoopBackToOwnCampaign(); // copilot in the host's campaign: its own again

    // COOP join in progress: nothing of it outlives the session
    p_YW->_coopJipQueue.clear();
    p_YW->CoopJipAbort("the session is closed");
    p_YW->_coopJipExpect = 0;
    p_YW->_coopJipReqSent = false;
    p_YW->_coopJipIn.clear();
    p_YW->_coopJipLevel = 0;
    p_YW->_coopJipUse = false;

    p_YW->_netDriver->FlushBroadcastBuffer();

    if( netSelMode ==NETSCREEN_INSESSION || p_YW->_isNetGameStarted )
        yw_DestroyPlayer( p_YW, netPlayerName.c_str() );

    if( ( netSelMode == NETSCREEN_INSESSION && isHost) || p_YW->_isNetGameStarted )
        p_YW->_netDriver->CloseSession(NULL);

    p_YW->_netDriver->Reset(NULL);

    netSelMode = NETSCREEN_MODE_SELECT;

    p_YW->_isNetGame = false;

    network_listvw.firstShownEntries = 0;
    netSel = -1;
    nInputMode = 0;
    isHost = false;
    blocked = false;
    netPlayerOwner = 0;
    netLevelID = 0;
    modemAskSession = false;
    sentAQ = false;

    for (TNetPlayerLobbyData &pl : lobbyPlayers)
        pl = UserData::TNetPlayerLobbyData();

    for (TNetPlayerData &pl : netPlayers)
        pl.Name.clear();

    rdyStart = false;

    p_YW->_isNetGameStarted = false;

    msgBuffers.clear();
    lastSender.clear();
    disconnected = false;
    problemTimer = 0;
    netProblem = 0;
    netProblemCountDown = 0;
    takTime = 0;
    noSent = false;
    FreeFraction = (World::OWNER_GHOR_BIT | World::OWNER_MYKO_BIT | World::OWNER_TAER_BIT);
    SelectedFraction = World::OWNER_RESIST_BIT;
    remoteMode = false;

    log_netlog("netcleanup:      ende\n");
}

void UserData::ExitFromNetworkToMain()
{
    EnvMode = ENVMODE_TITLE;

    network_button->HideScreen();

    titel_button->ShowScreen();

    p_YW->GuiWinClose(&network_listvw);

    NC_STACK_button::button_66arg arg66;
    arg66.butID = UIWidgets::MAIN_MENU_WIDGET_IDS::BTN_MULTIPLAYER;
    arg66.field_4 = 2;

    sub_bar_button->SetState(&arg66);

    arg66.butID = 1219;
    arg66.field_4 = 2;
    sub_bar_button->SetState(&arg66);

    yw_netcleanup();
}

bool yw_initNetLogFile()
{
    dprintf("MAKE ME %s (multiplayer)\n", "yw_initNetLogFile");
    return true;
}

void UserData::yw_NetPrintStartInfo()
{
    if ( yw_initNetLogFile() )
    {
        log_netlog("-------------- Start YPA network session ------------------\n\n");

        size_t pT = p_YW->_netDriver->GetProvType();

        if ( pT == 1 )
            log_netlog("Provider: Hosting\n");
        else if ( pT == 2 )
            log_netlog("Provider: Connect\n");
        else
            log_netlog("!!! Unknown provider\n");

        log_netlog("for this povider I send a dplay-msg after %d ms\n", flush_time_norm);
        log_netlog("Following players startet with the game:\n");

        for(uint32_t i = 0; i < p_YW->_netDriver->GetPlayerCount(); i++)
        {
            int id;
            if ( (int32_t)i == p_YW->_netDriver->GetMyIndex() )
            {
                id = SelectedFraction;
            }
            else
            {
                id = lobbyPlayers[i].NetFraction;
            }
            
            std::string name = p_YW->_netDriver->GetPlayerName(i);

            switch ( id )
            {
            case World::OWNER_RESIST_BIT:
                log_netlog("    %s and plays Resistance\n", name.c_str());
                break;

            case World::OWNER_MYKO_BIT:
                log_netlog("    %s and plays Mykonier\n", name.c_str());
                break;

            case World::OWNER_TAER_BIT:
                log_netlog("    %s and plays Taerkasten\n", name.c_str());
                break;

            case World::OWNER_GHOR_BIT:
                log_netlog("    %s and plays Ghorkov\n", name.c_str());
                break;

            default:
                log_netlog("    %s and plays an unknown race\n", name.c_str());
                break;
            }
        }

        if ( isHost )
            log_netlog("\nThe local player is %s and is HOST\n", netPlayerName.c_str());
        else
            log_netlog("\nThe local player is %s and is CLIENT\n", netPlayerName.c_str());

        std::string tmp = p_YW->GetLevelName(netLevelID);
        log_netlog("They play level %d, this is %s\n", netLevelID, tmp.c_str());
        log_netlog("the session started at timeindex %d\n", p_YW->_timeStamp / 1000);
        log_netlog("\n\n--------------------------------------------------------\n");
    }
    else
    {
        ypa_log_out("Unable to open Network log script\n");
    }
}


void UserData::ypaworld_func151__sub7()
{
//  p_ypaworld->windp->windp_func91(v2);
    log_netlog("---------------- YPA Network Statistics -------------------\n\n");
    log_netlog("Sending:\n");
//  log_netlog("   bytes per second: %d\n", field_5487);
//  log_netlog("   bps minimum:      %d\n", field_547F);
//  log_netlog("   bps maximum:      %d\n", field_5483);
//  log_netlog("   packet size:      %d\n", field_549F);
//  log_netlog("   packet minimum:   %d\n", field_5493);
//  log_netlog("   packet maximum:   %d\n", field_5497);
    log_netlog("receiving:\n");
//  log_netlog("   bytes per second: %d\n", field_547B);
//  log_netlog("   bps minimum:      %d\n", field_5473);
//  log_netlog("   bps maximum:      %d\n", field_5477);
    log_netlog("statistical sr-thread info\n");
//  log_netlog("   max. in send list %d\n", v2[3]);
//  log_netlog("   max. in recv list %d\n", v2[2]);
    log_netlog("\nthe session ended at timeindex %d\n", p_YW->_timeStamp / 1000);
    log_netlog("-----------------------------------------------------------\n");

    dprintf("MAKE ME %s (multiplayer)\n", "ypaworld_func151__sub7");
}




//////////////multiplayer wnd///////////
netgamelst netgame_wnd;

void sb_0x451034__sub6(NC_STACK_ypaworld *yw)
{
    netgame_wnd.flags = 0x138;
    netgame_wnd.x = 0;
    netgame_wnd.y = 2 * yw->_screenSize.y / 3;
    netgame_wnd.w = yw->_screenSize.x - 1;
    netgame_wnd.h = 2 * yw->_fontH + 2;

    netgame_wnd.buttons.resize(2);
    netgame_wnd.buttons[0] = ButtonBox(yw->_guiTiles[0]->map[97].w, 0,
                                       yw->_guiTiles[0]->map[97].w, yw->_fontH);
    netgame_wnd.buttons[1] = ButtonBox(0, 0,
                                       yw->_guiTiles[0]->map[97].w, yw->_fontH);

    netgame_wnd.field_1CC = yw->_guiTiles[0]->map[97].w;
    netgame_wnd.field_1D0 = 2 * yw->_fontH;
    netgame_wnd.field_1D4 = yw->_screenSize.x;
    netgame_wnd.field_1D8 = netgame_wnd.field_1D0;
    netgame_wnd.field_1DC[0] = 0;
    netgame_wnd.field_21C = 0;

    netgame_wnd.cmdCommands.reserve(1024);

}

//netgui update
void ypaworld_func64__sub7__sub5(NC_STACK_ypaworld *yw, TInputState *inpt)
{
    dprintf("MAKE ME %s (multiplayer)\n", "ypaworld_func64__sub7__sub5");
}

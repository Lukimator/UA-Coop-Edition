#include <algorithm>
#include <cctype>
#include <cstring>
#include "env.h"
#include "utils.h"

namespace Common
{
    
TEnv TEnv::Instance;

void TEnv::AddGlobalIniKey(const std::string &str)
{
    _predefinedIniKeys.push_back(str);
}

std::string TEnv::GetPrefix(const std::string &var)
{
    for( auto &x : _kvPairs )
    {
        if ( !StriCmp(x.Name, var ) )
            return x.Value;
    }

    return std::string();
}

std::string TEnv::SetPrefix(const std::string &name, const std::string &value)
{
    for ( TKVPair &x : _kvPairs)
    {
        if ( !StriCmp(x.Name, name) )
        {
            std::string tmp = x.Value;
            x.Value = value;
            return tmp;
        }
    }

    _kvPairs.push_front( {name, value} );
    
    return std::string();
}

static bool IsBaseOnlyData(std::string path)
{
    for (char &c : path)
        c = (c == '\\' || c == ':') ? '/' : tolower((unsigned char)c); // rsrc can be data:set1:

    if ( path == "hdui" || path.compare(0, 5, "hdui/") == 0 || path == "hdui.pak" || path == "reforged.pak" )
        return true;

    // HD textures and skies: same pictures in both campaigns (compared, every SET.BAS and sky)
    if ( path.compare(0, 3, "hd/") == 0 )
        return true;
    if ( path.length() > 8 && path.compare(0, 3, "set") == 0 && path.compare(5, 3, "hd/") == 0 && path[4] == '/' )
        return true;

    // Loading screen: same picture too
    if ( path == "mc2res/disk640_hd.jpg" )
        return true;

    // Recoloured tiles and fonts (made by our asset scripts): the two folders are the same otherwise
    if ( path.compare(0, 6, "fonts/") != 0 && path.compare(0, 6, "set46/") != 0 )
        return false;
    const size_t slash = path.rfind('/');
    return path.find("_coop.", slash) != std::string::npos || path.compare(slash + 1, 4, "btn_") == 0;
}

std::string TEnv::ApplyPrefix(const std::string &src)
{
    std::string buf = src;

    int stpos = 0;
    if ( buf.length() > 2 && buf[1] == ':' ) //disk name, e.g. C:/D:/Y:/...
        stpos = 2;

    size_t fndPos = buf.find(':', stpos);

    if ( fndPos == std::string::npos )
        return buf;

    std::string kword = buf.substr(0, fndPos);

    // COOP: Metropolis Dawn has data = dataxp, with the same fonts and tiles (except 3 new unit icons) and
    // without our Remastered interface files: there is only one copy of them, in Data
    if ( !StriCmp(kword, "data") && IsBaseOnlyData(buf.substr(fndPos + 1)) )
    {
        std::string rest = buf.substr(fndPos + 1);
        std::replace(rest.begin(), rest.end(), ':', '/');
        return "Data/" + rest;
    }

    // Menus and briefing backgrounds: the same pictures in every campaign, only in Levels
    if ( !StriCmp(kword, "levels") )
    {
        const std::string rest = buf.substr(fndPos + 1);
        for (const char *n : {"bg/startup", "bg/settings", "bg/brief_hd", "bg/brief_band", "bg/debrief_hd", "bg/debrief_band"})
            if ( !StriCmp(rest.substr(0, strlen(n)), n) )
                return "Levels/" + rest;
    }

    for (const TKVPair &p : _kvPairs)
    {
        if ( !StriCmp(p.Name, kword) )
        {
            if (p.Value.back() == ':') // if value has colon - do not add slash
                return ApplyPrefix( p.Value + buf.substr(fndPos + 1) );
            else
                return ApplyPrefix( p.Value + '/' + buf.substr(fndPos + 1) );
        }
    }

    buf[fndPos] = '/';

    return buf;
}
    
}
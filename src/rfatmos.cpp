// Style Reforged: UA Reforged's atmosphere (see rfatmos.h). Port of the table reading of atmos.cpp (Amelia Aura, GPLv2).
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>

#include "rfatmos.h"
#include "log.h"
#include "system/gfx.h"

namespace RfAtmos
{
namespace
{
State gState;

bool ParseFloats(const char *s, float *out, int n)
{
    for ( int i = 0; i < n; ++i )
    {
        char *end = NULL;
        out[i] = strtof(s, &end);
        if ( end == s )
            return false;
        s = end;
        if ( i + 1 < n )
        {
            if ( *s != ',' )
                return false;
            ++s;
        }
    }
    return true;
}

// one table line -> st; false when the line is not for `sky`
bool ParseLine(const std::string &line, const std::string &sky, bool newSky, State *st)
{
    std::vector<char> buf(line.begin(), line.end());
    buf.push_back(0);
    float hazen[24], hazeo[24];
    bool haveN = false, haveO = false, match = false;
    for ( char *tok = strtok(buf.data(), " \t\r\n"); tok; tok = strtok(NULL, " \t\r\n") )
    {
        char *eq = strchr(tok, '=');
        if ( !eq )
            continue;
        *eq = 0;
        const char *k = tok, *v = eq + 1;
        if ( !strcmp(k, "sky") )
        {
            if ( strcasecmp(v, sky.c_str()) != 0 )
                return false;
            match = true;
        }
        else if ( !match )
            return false;
        else if ( !strcmp(k, "night") )
            st->night = atoi(v) != 0;
        else if ( !strcmp(k, "sun") )
        {
            float a[2];
            if ( ParseFloats(v, a, 2) ) // azimuth (= the panorama's u), elevation, degrees
            {
                const double az = a[0] * M_PI / 180.0, el = a[1] * M_PI / 180.0;
                st->sunDir[0] = (float)(sin(az) * cos(el));
                st->sunDir[1] = (float)(-sin(el));
                st->sunDir[2] = (float)(cos(az) * cos(el));
            }
        }
        else if ( !strcmp(k, "grade") )
            ParseFloats(v, st->grade, 3);
        else if ( !strcmp(k, "suntint") )
            ParseFloats(v, st->sunTint, 3);
        else if ( !strcmp(k, "ambtint") )
            ParseFloats(v, st->ambTint, 3);
        else if ( !strcmp(k, "hazen") )
            haveN = ParseFloats(v, hazen, 24);
        else if ( !strcmp(k, "hazeo") )
            haveO = ParseFloats(v, hazeo, 24);
        else if ( !strcmp(k, "near") )
        {
            float a[3];
            if ( ParseFloats(v, a, 3) )
            {
                st->nearStart = a[0];
                st->nearRange = a[1] > 1.0f ? a[1] : 1.0f;
                st->nearMax = a[2];
            }
        }
    }
    if ( !match )
        return false;
    // hazen: the horizon of the new panorama; hazeo: of the 1998 dome
    const float *h = (newSky && haveN) ? hazen : (haveO ? hazeo : (haveN ? hazen : NULL));
    if ( h )
        memcpy(st->haze, h, sizeof(st->haze));
    return true;
}

std::string SkyBase(const std::string &skyName)
{
    std::string b = skyName;
    size_t s = b.find_last_of("/\\:");
    if ( s != std::string::npos )
        b = b.substr(s + 1);
    size_t d = b.find('.');
    if ( d != std::string::npos )
        b = b.substr(0, d);
    for ( char &c : b )
        c = tolower((unsigned char)c);
    return b;
}
}

const State &Get()
{
    return gState;
}

void Clear()
{
    int gen = gState.gen;
    gState = State();
    gState.gen = gen + 1;
}

void OnLevelLoad(const std::string &skyName, bool newSky)
{
    Clear();
    const char *env = getenv("UA_RFATMOS");
    if ( GFX::Engine.Style() != 2 || (env && !strcmp(env, "0")) )
        return;
    std::vector<uint8_t> b;
    if ( !GFX::Engine.HdBytes("data:hdui/rfatmos.txt", &b) )
        return;
    const std::string sky = SkyBase(skyName);
    std::string s(b.begin(), b.end());
    State st = gState;
    bool found = false;
    size_t p = 0;
    while ( !found && p < s.size() )
    {
        size_t e = s.find('\n', p);
        std::string line = s.substr(p, e == std::string::npos ? std::string::npos : e - p);
        p = e == std::string::npos ? s.size() : e + 1;
        if ( line.empty() || line[0] == '#' )
            continue;
        State t = st;
        if ( ParseLine(line, sky, newSky, &t) )
        {
            st = t;
            found = true;
        }
    }
    if ( !found )
    {
        ypa_log_out("COOP RFATMOS: no row for the sky '%s': off in this level\n", sky.c_str());
        return;
    }
    if ( st.night && !(env && !strcmp(env, "1")) )
        st.windows = getenv("UA_RFWINDOWS") ? atof(getenv("UA_RFWINDOWS")) : 1.0f;
    if ( st.night )
        st.hostLight = 1.8f;
    st.active = true;
    gState = st;
    ypa_log_out("COOP RFATMOS: sky '%s' (%s sky%s) grade %.2f,%.2f,%.2f haze0 %.2f,%.2f,%.2f near %.0f+%.0f x%.2f windows %.1f\n",
                sky.c_str(), newSky ? "new" : "1998", st.night ? ", night" : "", st.grade[0], st.grade[1], st.grade[2],
                st.haze[0][0], st.haze[0][1], st.haze[0][2], st.nearStart, st.nearRange, st.nearMax, st.windows);
}
}

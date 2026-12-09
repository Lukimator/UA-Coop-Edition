// Style Reforged: UA Reforged's HD unit models (see rfmodels.h). Port of the lazy hd-models override of UA Reforged's
// reforge.cpp (ApplyHdModels, HdPreloadLevel, HdEnsure; Amelia Aura, GPLv2).
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <set>
#include <string>
#include <vector>
#include <SDL2/SDL.h>
#include "includes.h"
#include "rfmodels.h"
#include "base.h"
#include "obj3d.h"
#include "yw.h"
#include "yw_internal.h"
#include "log.h"
#include "utils.h"
#include "system/gfx.h"

namespace RfModels
{
namespace
{
struct Slots
{
    NC_STACK_base *root = NULL;
    std::vector<std::string> names;
    std::vector<std::string> disk;      // hd file per slot ("" = none)
    std::vector<uint8_t> loaded;
    std::vector<NC_STACK_base *> graveyard; // swapped-out originals (a live unit may still hold one)
    int late = 0;
} gHd;

bool IsDir(const std::string &p)
{
    struct stat st;
    return stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

bool IsFile(const std::string &p)
{
    struct stat st;
    return stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

std::string AbsDir(const std::string &d)
{
    std::string r = d;
#ifdef _WIN32
    char buf[1024];
    if ( _fullpath(buf, d.c_str(), sizeof(buf)) )
        r = buf;
#else
    if ( char *abs = realpath(d.c_str(), NULL) )
    {
        r = abs;
        free(abs);
    }
#endif
    for ( char &c : r )
        if ( c == '\\' )
            c = '/';
    while ( r.size() > 1 && r.back() == '/' )
        r.pop_back();
    return r;
}

std::string ModelsDir()
{
    const char *d = getenv("UA_HDMODELS_DIR");
    return AbsDir(d && d[0] ? d : "reforged_models");
}

bool On()
{
    const char *v = getenv("UA_RFMODELS");
    if ( v && v[0] == '0' )
        return false;
    return GFX::Engine.Style() == 2;
}

// pack name of a PAK_ROOT path ("" = not one)
std::string PakName(const std::string &path)
{
    const size_t n = strlen(PAK_ROOT);
    if ( path.size() <= n + 1 || path.compare(0, n, PAK_ROOT) != 0 || path[n] != '/' )
        return std::string();
    std::string name = path.substr(n + 1);
    if ( name.find('/') != std::string::npos )
        name = name.substr(name.rfind('/') + 1); // the pack is flat
    return name;
}

std::vector<std::string> ReadVisprotoNames()
{
    std::vector<std::string> names;
    FSMgr::FileHandle *fil = uaOpenFileAlloc("rsrc:scripts/visproto.lst", "r");
    if ( !fil )
        return names;
    std::string line;
    while ( fil->ReadLine(&line) && !line.empty() && line[0] != '>' )
    {
        size_t pos = line.find_first_of(" ;#\n\r\t");
        if ( pos != std::string::npos )
            line.erase(pos);
        if ( line.empty() )
            continue;
        size_t dot = line.rfind('.');
        if ( dot != std::string::npos )
            line.erase(dot);
        names.push_back(line);
    }
    delete fil;
    return names;
}

// UA_OBJHASH=1: a fingerprint of every HD model's meshes in the log (checks that a loader change gives the same)
static void LogMeshHash(const std::string &name, NC_STACK_base *b)
{
    static const bool on = getenv("UA_OBJHASH") != NULL;
    if ( !on )
        return;
    uint64_t h = 1469598103934665603ULL;
    auto mix = [&](const void *p, size_t n) { const uint8_t *c = (const uint8_t *)p; for (size_t i = 0; i < n; i++) { h ^= c[i]; h *= 1099511628211ULL; } };
    size_t nv = 0, ni = 0;
    for (GFX::TMesh &m : b->Meshes)
    {
        for (const GFX::TVertex &v : m.Vertexes)
        {
            mix(&v.Pos, sizeof(v.Pos)); mix(&v.Normal, sizeof(v.Normal)); mix(&v.Tangent, sizeof(v.Tangent));
            mix(&v.TexCoord, sizeof(v.TexCoord)); mix(&v.Color, sizeof(v.Color)); mix(&v.TexCoordId, sizeof(v.TexCoordId));
        }
        mix(m.Indixes.data(), m.Indixes.size() * sizeof(m.Indixes[0]));
        mix(&m.Mat.Flags, sizeof(m.Mat.Flags)); mix(&m.Mat.Color, sizeof(m.Mat.Color));
        nv += m.Vertexes.size();
        ni += m.Indixes.size();
    }
    ypa_log_out("OBJHASH %s meshes %d verts %d idx %d hash %016llx\n", name.c_str(), (int)b->Meshes.size(), (int)nv, (int)ni,
                (unsigned long long)h);
}

// load slot idx's hd file in place of the original; NULL = original kept
NC_STACK_base *SwapSlot(BaseList::iterator it, int idx)
{
    NC_STACK_base *old = *it;
    uint32_t t0 = SDL_GetTicks();
    NC_STACK_base *nb = NC_STACK_Obj3D::LoadObj3DDisk(gHd.disk[idx]);
    if ( !nb )
    {
        ypa_log_out("COOP RFMODELS: FAILED to load %s, keeping the original\n", gHd.disk[idx].c_str());
        return NULL;
    }
    LogMeshHash(gHd.names[idx], nb);
    // same slot, same parent, same root transform as the original
    TF::TForm3D *parentTf = old->TForm().Parent;
    nb->TForm() = old->TForm();
    nb->TForm().Parent = parentTf;
    nb->SetAmbientLight(old->GetAmbientLight());
    nb->_parent = gHd.root;
    *it = nb;
    old->_parent = NULL;
    gHd.graveyard.push_back(old);
    ypa_log_out("COOP RFMODELS: %s (#%d) <- HD model, %u ms\n", gHd.names[idx].c_str(), idx, SDL_GetTicks() - t0);
    return nb;
}

bool LoadSlot(NC_STACK_ypaworld *yw, int idx)
{
    if ( !gHd.root || idx < 0 || idx >= (int)gHd.disk.size() || gHd.disk[idx].empty() || gHd.loaded[idx] )
        return false;
    gHd.loaded[idx] = 1;
    BaseList &kids = gHd.root->GetKidList();
    auto it = kids.begin();
    for ( int i = 0; i < idx && it != kids.end(); ++i )
        ++it;
    if ( it == kids.end() )
        return false;
    NC_STACK_base *old = *it;
    NC_STACK_base *nb = SwapSlot(it, idx);
    if ( !nb )
        return false;
    // what sub_44A12C / the set's MakeVBO did for the original at set load
    nb->SetVizLimit(old->GetVisLimit());
    nb->SetFadeLength(old->GetFadeLength());
    uint64_t tv = SDL_GetPerformanceCounter();
    nb->MakeVBO();
    gProf.vbo += Ms(tv);
    if ( yw && idx < (int)yw->_vhclModels.size() && yw->_vhclModels[idx] == old )
        yw->_vhclModels[idx] = nb;
    return true;
}
}

const char *const PAK_ROOT = "/:reforged.pak";

bool IsPakPath(const std::string &path)
{
    return !PakName(path).empty();
}

bool FileExists(const std::string &path)
{
    std::string pn = PakName(path);
    if ( !pn.empty() )
        return GFX::Engine.HdInPak(pn);
    return IsFile(path);
}

Prof gProf;

double Ms(uint64_t since)
{
    return (double)(SDL_GetPerformanceCounter() - since) * 1000.0 / (double)SDL_GetPerformanceFrequency();
}

bool ReadFile(const std::string &path, std::vector<uint8_t> *out)
{
    struct Timer { uint64_t t = SDL_GetPerformanceCounter(); ~Timer() { gProf.read += Ms(t); } } timer;
    return ReadFileQuiet(path, out);
}

bool ReadFileQuiet(const std::string &path, std::vector<uint8_t> *out)
{
    out->clear();
    std::string pn = PakName(path);
    if ( !pn.empty() )
        return GFX::Engine.HdInPak(pn) && GFX::Engine.HdBytes("data:hdui/" + pn, out);
    FILE *f = fopen(path.c_str(), "rb");
    if ( !f )
        return false;
    uint8_t tmp[65536];
    size_t n;
    while ( (n = fread(tmp, 1, sizeof(tmp), f)) > 0 )
        out->insert(out->end(), tmp, tmp + n);
    fclose(f);
    return true;
}

void ApplySet(NC_STACK_base *root)
{
    // a new set object: the previous set's swapped-out originals go now (the set and every unit that could hold
    // them are gone)
    for ( NC_STACK_base *b : gHd.graveyard )
        b->Delete();
    gHd = Slots();

    if ( !root || !On() )
        return;
    // a folder (UA_HDMODELS_DIR or <game dir>/reforged_models) first, else data:reforged.pak
    std::string dir = ModelsDir();
    if ( !IsDir(dir) )
    {
        if ( !GFX::Engine.ReforgedPack() || !GFX::Engine.HdInPak("rfmodels.txt") )
        {
            static bool said = false;
            if ( !said )
                ypa_log_out("COOP RFMODELS: no HD models (%s, none in data:reforged.pak): the 1998 ones\n", dir.c_str());
            said = true;
            return;
        }
        dir = PAK_ROOT;
    }
    std::vector<std::string> names = ReadVisprotoNames();
    if ( names.empty() )
        return;
    gHd.root = root;
    gHd.names = names;
    gHd.disk.assign(names.size(), std::string());
    gHd.loaded.assign(names.size(), 0);
    int idx = 0, avail = 0;
    for ( auto it = root->GetKidList().begin(); it != root->GetKidList().end() && idx < (int)names.size(); ++it, ++idx )
    {
        std::string disk = dir + "/" + names[idx] + ".obj";
        if ( !FileExists(disk) )
            continue;
        avail++;
        gHd.disk[idx] = disk;
    }
    ypa_log_out("COOP RFMODELS: %d HD models for this set in %s (loaded per level)\n", avail, dir.c_str());
}

void PreloadLevel(NC_STACK_ypaworld *yw, const TLevelDescription *mapp)
{
    if ( !yw || !gHd.root )
        return;
    const int nv = (int)yw->_vhclProtos.size();
    const int nw = (int)yw->_weaponProtos.size();
    std::vector<uint8_t> vSeen(nv, 0), wSeen(nw, 0);
    std::vector<int> vq, wq;
    auto addV = [&](int id) { if ( id >= 0 && id < nv && !vSeen[id] ) { vSeen[id] = 1; vq.push_back(id); } };
    auto addW = [&](int id) { if ( id >= 0 && id < nw && !wSeen[id] ) { wSeen[id] = 1; wq.push_back(id); } };

    // owners in the level: hosts and squads (the enable lists of absent factions do not matter)
    uint32_t owners = 0;
    if ( mapp )
    {
        for ( const MapRobo &r : mapp->Robos )
        {
            owners |= 1u << (r.Owner & 7);
            addV(r.VhclID);
        }
        for ( const MapSquad &s : mapp->Squads )
        {
            owners |= 1u << (s.Owner & 7);
            addV(s.VhclID);
        }
    }
    if ( !owners )
        owners = 0xFF;
    for ( int i = 0; i < nv; ++i )
        if ( yw->_vhclProtos[i].disable_enable_bitmask & owners )
            addV(i);
    for ( const TMapBuddy &b : yw->_levelInfo.Buddies )
        addV(b.Type);
    if ( yw->_stoudsonWaveVehicleId )
        addV(yw->_stoudsonWaveVehicleId);
    // tech upgrades: a gem can enable a type mid-level
    for ( const TMapGem &g : yw->_techUpgrades )
        for ( const std::string &line : g.ActionsList )
        {
            char key[32] = {0};
            int id = -1;
            if ( sscanf(line.c_str(), " %31s %d", key, &id) == 2 )
            {
                if ( !StriCmp(key, "modify_vehicle") )
                    addV(id);
                else if ( !StriCmp(key, "modify_weapon") )
                    addW(id);
            }
        }
    for ( const World::TBuildingProto &b : yw->_buildProtos )
        for ( const World::TBuildingProto::TGun &g : b.Guns )
            addV(g.VhclID);

    std::set<int> vps;
    auto addFx = [&](const std::vector<World::DestFX> &fx) { for ( const World::DestFX &f : fx ) if ( f.ModelID ) vps.insert(f.ModelID); };
    while ( !vq.empty() || !wq.empty() )
    {
        while ( !vq.empty() )
        {
            const World::TVhclProto &v = yw->_vhclProtos[vq.back()];
            vq.pop_back();
            for ( int x : {v.vp_normal, v.vp_fire, v.vp_dead, v.vp_wait, v.vp_megadeth, v.vp_genesis} )
                vps.insert(x);
            for ( int i = 0; i < (int)v.scale_fx_pXX.size() && v.scale_fx_pXX[i]; ++i )
                vps.insert(v.scale_fx_pXX[i]);
            addFx(v.dest_fx);
            addFx(v.ExtDestroyFX);
            if ( v.weapon >= 0 )
                addW(v.weapon);
            if ( v.RoboProto )
                for ( const World::TRoboGun &g : v.RoboProto->guns )
                    addV(g.robo_gun_type);
        }
        while ( !wq.empty() )
        {
            const World::TWeapProto &w = yw->_weaponProtos[wq.back()];
            wq.pop_back();
            for ( int x : {w.vp_normal, w.vp_fire, w.vp_dead, w.vp_wait, w.vp_megadeth, w.vp_genesis} )
                vps.insert(x);
            addFx(w.dfx);
            addFx(w.ExtDestroyFX);
        }
    }

    uint32_t t0 = SDL_GetTicks();
    gProf = Prof();
    // COOP (09-12): their OBJ texts read and parsed on several threads first (this thread waits)
    {
        std::vector<std::string> paths;
        for ( int idx : vps )
            if ( idx >= 0 && idx < (int)gHd.disk.size() && !gHd.disk[idx].empty() && !gHd.loaded[idx] )
                paths.push_back(gHd.disk[idx]);
        uint64_t tt = SDL_GetPerformanceCounter();
        NC_STACK_Obj3D::PrefetchText(paths);
        gProf.text = Ms(tt);
    }
    int want = 0, now = 0;
    for ( int idx : vps )
    {
        if ( idx < 0 || idx >= (int)gHd.disk.size() || gHd.disk[idx].empty() )
            continue;
        want++;
        if ( LoadSlot(yw, idx) )
            now++;
    }
    NC_STACK_Obj3D::PrefetchClear();
    ypa_log_out("COOP RFMODELS: level %d: %d HD states wanted, %d loaded now, %u ms (texts on threads %.0f, read %.0f, decode %.0f, upload %.0f, "
                "vbo %.0f, parse %.0f of which materials %.0f and frames %.0f, after the parse %.0f)\n", yw->_levelInfo.LevelID,
                want, now, SDL_GetTicks() - t0, gProf.text, gProf.read, gProf.decode, gProf.upload, gProf.vbo, gProf.parse, gProf.mtl,
                gProf.frames, gProf.post);
}

void Ensure(NC_STACK_ypaworld *yw, int vpIndex)
{
    if ( !gHd.root || vpIndex < 0 || vpIndex >= (int)gHd.disk.size() || gHd.loaded[vpIndex] || gHd.disk[vpIndex].empty() )
        return;
    uint32_t t0 = SDL_GetTicks();
    if ( LoadSlot(yw, vpIndex) )
    {
        gHd.late++;
        ypa_log_out("COOP RFMODELS: LATE %s (#%d) loaded mid-level in %u ms (late loads this set: %d)\n",
                    gHd.names[vpIndex].c_str(), vpIndex, SDL_GetTicks() - t0, gHd.late);
    }
}
}

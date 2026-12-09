#ifndef RFMODELS_H_INCLUDED
#define RFMODELS_H_INCLUDED

#include <string>
#include <vector>
#include <stdint.h>

// Style Reforged: UA Reforged's HD unit models (port of the hd-models override of UA Reforged's reforge.cpp, Amelia
// Aura, GPLv2). <dir>/<visproto>.obj (+ .mtl and its .dds maps beside it) replaces the visproto of that name,
// visual only (collision, weapons and the rest stay the 1998 ones). dir = UA_HDMODELS_DIR, else
// <game dir>/reforged_models. Lazy: the set load only records which slots have a file; at level load the states the
// level can show are loaded; a state needed later is loaded then (log "LATE"). Drawn with the V2 program
// (system/gfx_pbr.cpp). Only with style Reforged; UA_RFMODELS=0 off.

class NC_STACK_base;
class NC_STACK_ypaworld;
struct TLevelDescription;

namespace RfModels
{
// load_set_base(), once the set object exists: visprotoRoot = its first kid
void ApplySet(NC_STACK_base *visprotoRoot);
// level load, after yw_LoadSet and the level description, before any unit exists
void PreloadLevel(NC_STACK_ypaworld *yw, const TLevelDescription *mapp);
// a model about to be used (unit / weapon creation, briefing)
void Ensure(NC_STACK_ypaworld *yw, int vpIndex);

// The model files (.obj, .mtl, .dds, .png) come from a folder on disk (UA_HDMODELS_DIR, or <game dir>/reforged_models
// if it exists) or else from data:reforged.pak, where they are stored flat by name. A pack file is named
// PAK_ROOT "/<name>" (an absolute-looking path, so that the loaders keep treating it as "beside the OBJ").
extern const char *const PAK_ROOT;
bool IsPakPath(const std::string &path);
bool FileExists(const std::string &path);              // disk or pack
bool ReadFile(const std::string &path, std::vector<uint8_t> *out); // disk or pack
bool ReadFileQuiet(const std::string &path, std::vector<uint8_t> *out); // the same, out of gProf (other threads)

// load times of the level's models, in ms (the PreloadLevel log line): reading files, decoding pictures,
// uploads to the GL, VBOs (the rest of the total is parsing the OBJs)
struct Prof { double read = 0, decode = 0, upload = 0, vbo = 0, parse = 0, frames = 0, post = 0, mtl = 0, text = 0; };
extern Prof gProf;
double Ms(uint64_t since); // ms since an SDL_GetPerformanceCounter()
}

#endif

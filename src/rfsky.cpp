// Style Reforged: UA Reforged's sky panoramas (see rfsky.h). Port of reforge_sky.cpp from UA Reforged
// (Amelia Aura, GPLv2): same mapping and subdivision; the panorama comes from our REFORGED.pak as WebP.
#include "includes.h"
#include "base.h"
#include "rfsky.h"
#include "log.h"
#include "system/gfx.h"

#include <cmath>
#include <vector>

namespace RfSky
{
namespace
{
ResBitmap *gTex = NULL;
float gDriftDegPerMin = 0.0f; // 0 = static
float gDriftApplied = 0.0f;   // u offset now in the VBOs (0..1)
uint32_t gDriftLastMs = 0;
uint32_t gDriftT0 = 0;
bool gDriftStarted = false;

// "objects/X4.base" -> "x4"
std::string SkyKey(const std::string &skyName)
{
    std::string n = skyName;
    size_t sl = n.find_last_of("/\\:");
    if ( sl != std::string::npos )
        n = n.substr(sl + 1);
    size_t dot = n.find('.');
    if ( dot != std::string::npos )
        n = n.substr(0, dot);
    for ( char &c : n )
        c = tolower((unsigned char)c);
    return n;
}

// drift of <key> from data:hdui/rfsky.txt (0 when not listed)
float ReadDrift(const std::string &key)
{
    std::vector<uint8_t> b;
    if ( !GFX::Engine.HdBytes("data:hdui/rfsky.txt", &b) )
        return 0.0f;
    std::string s(b.begin(), b.end());
    size_t p = 0;
    while ( p < s.size() )
    {
        size_t e = s.find('\n', p);
        std::string line = s.substr(p, e == std::string::npos ? std::string::npos : e - p);
        p = e == std::string::npos ? s.size() : e + 1;
        char name[64];
        float d;
        if ( sscanf(line.c_str(), "%63s %f", name, &d) == 2 && key == name )
            return d;
    }
    return 0.0f;
}

struct Dir
{
    float u, v;
};

Dir PanoUV(const vec3f &p, int skyHeight)
{
    const double dx = p.x, dy = p.y + skyHeight, dz = p.z;
    const double el = atan2(-dy, sqrt(dx * dx + dz * dz)) * 180.0 / M_PI;
    const double az = atan2(dx, dz) * 180.0 / M_PI; // -180..180
    Dir d;
    d.u = (float)((az + 180.0) / 360.0);
    d.v = (float)((90.0 - el) / (90.0 - kElevMin));
    d.v = std::min(1.0f, std::max(0.0f, d.v));
    return d;
}

GFX::TGLColor Mix3(const GFX::TGLColor &a, const GFX::TGLColor &b, const GFX::TGLColor &c, float wa, float wb, float wc)
{
    return GFX::TGLColor(a.r * wa + b.r * wb + c.r * wc, a.g * wa + b.g * wb + c.g * wc,
                         a.b * wa + b.b * wb + c.b * wc, a.a * wa + b.a * wb + c.a * wc);
}

// each triangle into n*n with the panorama's UVs (the u seam: a triangle across it takes u + 1, the
// texture repeats; at the zenith u is the mean of the other two corners)
bool Rebuild(GFX::TMesh &m, int n, int skyHeight)
{
    if ( m.Indixes.size() < 3 || (m.Indixes.size() % 3) != 0 )
        return false;
    const size_t triCount = m.Indixes.size() / 3;
    const size_t outVerts = triCount * (size_t)n * n * 3;
    if ( outVerts > 65000 )
        return false;

    std::vector<GFX::TVertex> nv;
    std::vector<GFX::IndexType> ni;
    nv.reserve(outVerts);
    ni.reserve(outVerts);

    for ( size_t t = 0; t < triCount; ++t )
    {
        const GFX::TVertex &A = m.Vertexes[m.Indixes[t * 3 + 0]];
        const GFX::TVertex &B = m.Vertexes[m.Indixes[t * 3 + 1]];
        const GFX::TVertex &C = m.Vertexes[m.Indixes[t * 3 + 2]];

        auto corner = [&](int i, int j) -> GFX::TVertex
        {
            const float wb = (float)i / n, wc = (float)j / n, wa = 1.0f - wb - wc;
            GFX::TVertex v;
            v.Pos = A.Pos * wa + B.Pos * wb + C.Pos * wc;
            v.Color = Mix3(A.Color, B.Color, C.Color, wa, wb, wc);
            v.ComputedColor = Mix3(A.ComputedColor, B.ComputedColor, C.ComputedColor, wa, wb, wc);
            return v;
        };

        auto emit = [&](GFX::TVertex a, GFX::TVertex b, GFX::TVertex c)
        {
            Dir da = PanoUV(a.Pos, skyHeight), db = PanoUV(b.Pos, skyHeight), dc = PanoUV(c.Pos, skyHeight);
            const float lo = std::min(da.u, std::min(db.u, dc.u));
            const float hi = std::max(da.u, std::max(db.u, dc.u));
            if ( hi - lo > 0.5f )
            {
                if ( da.u < 0.5f ) da.u += 1.0f;
                if ( db.u < 0.5f ) db.u += 1.0f;
                if ( dc.u < 0.5f ) dc.u += 1.0f;
            }
            const float pole = 0.5f / (90.0f - kElevMin); // within 0.5 deg of the zenith
            if ( da.v < pole ) da.u = 0.5f * (db.u + dc.u);
            else if ( db.v < pole ) db.u = 0.5f * (da.u + dc.u);
            else if ( dc.v < pole ) dc.u = 0.5f * (da.u + db.u);
            a.TexCoord.tu = da.u; a.TexCoord.tv = da.v;
            b.TexCoord.tu = db.u; b.TexCoord.tv = db.v;
            c.TexCoord.tu = dc.u; c.TexCoord.tv = dc.v;
            ni.push_back((GFX::IndexType)nv.size()); nv.push_back(a);
            ni.push_back((GFX::IndexType)nv.size()); nv.push_back(b);
            ni.push_back((GFX::IndexType)nv.size()); nv.push_back(c);
        };

        for ( int j = 0; j < n; ++j )
            for ( int i = 0; i + j < n; ++i )
            {
                emit(corner(i, j), corner(i + 1, j), corner(i, j + 1));
                if ( i + j + 1 < n )
                    emit(corner(i + 1, j), corner(i + 1, j + 1), corner(i, j + 1));
            }
    }

    m.Vertexes.swap(nv);
    m.Indixes.swap(ni);
    m.RecalcBoundBox();
    return true;
}
}

void Release()
{
    if ( !gTex )
        return;
    GFX::Engine.FreeTexture(gTex);
    delete gTex;
    gTex = NULL;
    gDriftDegPerMin = 0.0f;
    gDriftApplied = 0.0f;
    gDriftStarted = false;
}

bool Apply(NC_STACK_base *sky, const std::string &skyName, int skyHeight)
{
    if ( !sky || GFX::Engine.Style() != 2 || getenv("UA_RFSKY") && !strcmp(getenv("UA_RFSKY"), "0") )
        return false;
    Release();

    const std::string key = SkyKey(skyName);
    std::string file = "data:hdui/rfsky3d_" + key + ".wbp";
    SDL_Surface *img = GFX::Engine.HdImageUncached(file);
    if ( !img )
    {
        file = "data:hdui/rfsky_" + key + ".wbp";
        img = GFX::Engine.HdImageUncached(file);
    }
    if ( !img )
    {
        ypa_log_out("COOP RFSKY: no panorama for '%s', the sky of the level stays\n", key.c_str());
        return false;
    }

    uint32_t t0 = SDL_GetTicks();
    ResBitmap *tex = new ResBitmap();
    bool ok = GFX::Engine.PanoramaTexture(img, tex);
    SDL_FreeSurface(img);
    if ( !ok )
    {
        delete tex;
        ypa_log_out("COOP RFSKY: '%s' could not be made a texture\n", file.c_str());
        return false;
    }

    size_t tris = 0;
    for ( GFX::TMesh &m : sky->Meshes )
    {
        if ( !Rebuild(m, 8, skyHeight) )
        {
            ypa_log_out("COOP RFSKY: mesh not rebuilt (%d indices), the sky of the level stays\n", (int)m.Indixes.size());
            GFX::Engine.FreeTexture(tex);
            delete tex;
            return false;
        }
        tris += m.Indixes.size() / 3;
    }
    for ( GFX::TMesh &m : sky->Meshes )
    {
        m.Mat.TexSource = NULL;
        m.Mat.Tex = tex;
        m.CoordsCache.clear();
    }
    gTex = tex;
    gDriftDegPerMin = ReadDrift(key);
    ypa_log_out("COOP RFSKY: '%s' <- %s (%dx%d, %d tris, drift %.2f deg/min, %u ms)\n", key.c_str(), file.c_str(),
                tex->width, tex->height, (int)tris, gDriftDegPerMin, SDL_GetTicks() - t0);
    return true;
}

void Tick(NC_STACK_base *sky, uint32_t timeMs)
{
    if ( !gTex || gDriftDegPerMin == 0.0f || !sky )
        return;
    if ( !gDriftStarted )
    {
        gDriftStarted = true;
        gDriftT0 = timeMs;
        gDriftLastMs = timeMs;
        return;
    }
    if ( timeMs - gDriftLastMs < 250 ) // ~4 VBO updates a second; the shift is below a texel
        return;
    gDriftLastMs = timeMs;
    float want = fmodf((timeMs - gDriftT0) / 60000.0f * gDriftDegPerMin / 360.0f, 1.0f);
    float du = want - gDriftApplied;
    if ( du == 0.0f )
        return;
    for ( GFX::TMesh &m : sky->Meshes )
        for ( GFX::TVertex &v : m.Vertexes )
            v.TexCoord.tu += du;
    gDriftApplied = want;
    sky->MakeVBO();
}
}

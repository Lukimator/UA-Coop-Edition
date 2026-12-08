#ifndef ENGINE_GFX_H_INCLUDED
#define ENGINE_GFX_H_INCLUDED

#include <set>
#include <map>
#include <climits>
#include <array>
#include <deque>
#include <math.h>
#include <inttypes.h>

#include "system.h"
#include "../ini.h"
#include "../vectors.h"
#include "../matrix.h"
#include "../IFFile.h"
#include "../nucleas.h"
#include "common/common.h"
#include "common/cachestor.h"
#include "common/line.h"


#define GFX_MAX_VERTEX 12

class NC_STACK_bitmap;

typedef std::array<SDL_Color, 256> UA_PALETTE;

struct ResBitmap
{    
    int16_t width = 0;
    int16_t height = 0;
    UA_PALETTE *palette = NULL;
    SDL_Surface *swTex = NULL;
    GLuint hwTex = 0;
    int8_t groundAtlas = 0;   // style Reforged: bodenN.ilbm (1-5) of the set groundSet: the floor (gfx_ground.cpp)
    int8_t groundSet = 0;
    bool facadeAtlas = false; // style Reforged: a 1998 building facade atlas (lit windows at night, gfx_atmos.cpp)
    bool hwTexSrgb = false;   // style Reforged HD models (gfx_pbr.cpp): GL sRGB texture (V2 albedo)
    bool hwTexRG = false;     // style Reforged HD models: two-channel BC5 normal map (z rebuilt in the shader)
};

typedef std::vector<uint8_t> CmdStream;
typedef std::vector< CmdStream* > CmdIncludes;

struct TileMap
{
    NC_STACK_bitmap *img = NULL;
    std::array<Common::PointRect, 256> map;
    int h = 0;
    
    TileMap();  
    ~TileMap();
    
    void Draw(SDL_Surface *surface, const Common::Point &pos, uint8_t c);
    void Draw(SDL_Surface *surface, const Common::PointRect &posRect, uint8_t c);
    void Draw(SDL_Surface *surface, const Common::Rect &posRect, uint8_t c);
    
    void Fill(SDL_Surface *surface, const Common::Rect &rect, uint8_t c);
    void Fill(SDL_Surface *surface, const Common::PointRect &rect, uint8_t c);
    
    //Special fill use 1pix column
    void FillColumn(SDL_Surface *surface, const Common::Rect &rect, uint8_t c);
    void FillColumn(SDL_Surface *surface, const Common::PointRect &rect, uint8_t c);
    
    int GetWidth(uint8_t c) const;
    int GetWidth(const std::string &str) const;
    Common::Point GetSize(uint8_t c) const;
};

struct w3d_a209
{
    char *cmdbuf = NULL;
    char **includ = NULL;
};

struct tUtV
{
    float tu = -1.0;
    float tv = -1.0;
    
    tUtV() = default;
    tUtV(float u, float v): tu(u), tv(v) {};
};


struct windd_arg256
{
    int sort_id;
    int width;
    int height;
    char name[32];
};



namespace GFX
{

#ifndef GFXSHORTINDEX    
    
typedef uint32_t IndexType;
#define GLINDEXTYPE GL_UNSIGNED_INT

#else

typedef uint16_t IndexType;
#define GLINDEXTYPE GL_UNSIGNED_SHORT

#endif

#ifndef __EMSCRIPTEN__
#define FBOTEXTYPE GL_RGBA32F
#else
#define FBOTEXTYPE GL_RGBA
#endif

enum RFLAGS
{
    RFLAGS_TEXTURED  =      (1 << 0),
    RFLAGS_DYNAMIC_TEXTURE = (1 << 1),
    RFLAGS_SHADED    =      (1 << 2),
    RFLAGS_FOG       =      (1 << 3),
    RFLAGS_ZEROTRACY =      (1 << 4),
    RFLAGS_LUMTRACY  =      (1 << 5),
    RFLAGS_SKY       =      (1 << 6),
    RFLAGS_FALLOFF   =      (1 << 7),
    RFLAGS_IGNORE_FALLOFF = (1 << 8),
    RFLAGS_COMPUTED_COLOR = (1 << 9),
    RFLAGS_DISABLE_ZWRITE = (1 << 10),
    RFLAGS_FX_ALPHA  =      (1 << 11), // COOP (Remastered, hdsprites.cpp): a translucent sprite, always alpha-blended
    RFLAGS_NO_GLOW   =      (1 << 12), // style Reforged HD models: an additive card kept out of the glow (rotor blur)
};    

struct __attribute__((packed)) TGLColor
{
    float r = 1.0;
    float g = 1.0;
    float b = 1.0;
    float a = 1.0;
    
    TGLColor() = default;
    TGLColor(float _r, float _g, float _b, float _a = 1.0)
        : r(_r), g(_g), b(_b), a(_a) {};
};

struct TBoundBox
{
    vec3d Min;
    vec3d Max;
    
    bool Inited = false;
    
    void Add(const vec3d &pt) 
    {
        if (Inited)
        {
            if (pt.x < Min.x) Min.x = pt.x;
            if (pt.y < Min.y) Min.y = pt.y;
            if (pt.z < Min.z) Min.z = pt.z;
            if (pt.x > Max.x) Max.x = pt.x;
            if (pt.y > Max.y) Max.y = pt.y;
            if (pt.z > Max.z) Max.z = pt.z;
        }
        else
        {
            Inited = true;
            Min = pt;
            Max = pt;
        }
    }
    
    void Add(const TBoundBox &box) 
    {
        Add(box.Min);
        Add(box.Max);
    }
};

// Style Reforged HD models (gfx_pbr.cpp, port of UA Reforged's V2 renderer, Amelia Aura, GPLv2): material maps of
// the OBJ models. Owned by NC_STACK_Obj3D::Mtl; meshes and render nodes only borrow the pointer. NULL on every
// 1998 mesh, so the old programs never see it.
struct TPbrMaterial
{
    ResBitmap *Normal = NULL;   // tangent-space, OpenGL +Y (green up), linear
    ResBitmap *Orm = NULL;      // R=AO G=roughness B=metallic, linear
    ResBitmap *Emissive = NULL; // sRGB
    float Roughness = 1.0;      // multiplies ORM.g (or used alone)
    float Metallic = 0.0;       // multiplies ORM.b (or used alone)
    float Emission[3] = {0.0, 0.0, 0.0}; // Ke, multiplies map_Ke
    float NormalScale = 1.0;    // `norm -bm s`
};

struct TRenderParams
{
    NC_STACK_bitmap *TexSource = NULL;
    ResBitmap *Tex = NULL;
    const TPbrMaterial *Pbr = NULL;
    
    uint32_t Flags = 0;
    TGLColor Color;
    
    TRenderParams() = default;
    TRenderParams(const TRenderParams &) = default;
    TRenderParams(TRenderParams &&) = default;
    
    TRenderParams(uint32_t flags)
        : Flags(flags){};
    
    TRenderParams(NC_STACK_bitmap *tex, uint32_t flags)
        : TexSource(tex), Flags(flags){};
        
    TRenderParams(ResBitmap *tex, uint32_t flags)
        : Tex(tex), Flags(flags){};
    
    TRenderParams& operator=(const TRenderParams &) = default;
    TRenderParams& operator=(TRenderParams &&) = default;
    
    bool operator==(const TRenderParams &b);
};

struct TCoordsCache
{
    ResBitmap *Tex = NULL;
    std::vector<tUtV> Coords;
    
    // OpenGL
    int32_t BufferPos = 0;
};

struct TVertex
{
    vec3f Pos;
    //vec3f Normal;
    tUtV  TexCoord;
    TGLColor Color;
    TGLColor ComputedColor;
    uint32_t TexCoordId = 0;
    // style Reforged HD models: shading frame (obj3d.cpp); zero on the 1998 meshes
    vec3f Normal;
    float Tangent[4] = {0.0, 0.0, 0.0, 0.0}; // xyz + handedness (w = +-1)
    
    TVertex() = default;
    TVertex(const vec3f &p): Pos(p) {};
    TVertex(const vec3f &p, const tUtV &uv): Pos(p), TexCoord(uv) {};
    TVertex(const vec3f &p, const tUtV &uv, const TGLColor &clr): Pos(p), TexCoord(uv), Color(clr) {};
};

class TMesh
{
public:
    TRenderParams Mat;
    std::vector<TVertex> Vertexes;
    std::vector<IndexType> Indixes;
    
    std::vector<TCoordsCache> CoordsCache;
    
    TBoundBox BoundBox;
    
    TMesh() = default;
    ~TMesh();
    TMesh(const TMesh&);
    TMesh(TMesh&&) = default;
    
    TMesh &operator=(const TMesh&);
    TMesh &operator=(TMesh&&) = default;
    
    void RecalcBoundBox()
    {
        BoundBox = TBoundBox();
        for (const TVertex &v : Vertexes)
            BoundBox.Add(v.Pos);
    }
    
    // OpenGL
    // Do not copy it!
    GLuint glDataBuf = 0;
    GLuint glIndexBuf = 0;
    //GLuint glVao = 0;
};

struct TRenderNode
{
    enum
    {
        TYPE_MESH,
        TYPE_PARTICLE
    };
    
    uint8_t Type = TYPE_MESH;
    
    TMesh *Mesh = NULL;
    TMesh LocalMesh;
    
    int32_t coordsID = -1;
    
    ResBitmap *Tex = NULL;
    const TPbrMaterial *Pbr = NULL;
    
    uint32_t Flags = 0;
    TGLColor Color;
    
    mat4x4 TForm;
    int32_t TimeStamp = 0; 
    int32_t FrameTime = 0;
    
    float FogStart = 0.0;
    float FogLength = 0.0;
    
    float Distance = 0.0;
    
    float ParticleSize = 0.0;
    
    TRenderNode() = default;
    TRenderNode(TRenderNode &&) = default;
    TRenderNode(const TRenderNode &) = default;
    
    TRenderNode& operator=(const TRenderNode &) = default;
    TRenderNode& operator=(TRenderNode &&) = default;
    
    TRenderNode(uint8_t tp): Type(tp) {};
    
    static bool CompareSolid(TRenderNode *a, TRenderNode *b);
    static bool CompareTransparent(TRenderNode *a, TRenderNode *b);
    static bool CompareDistance(TRenderNode *a, TRenderNode *b);
};
    
enum
{
    DEFAULT_WIDTH = 640,
    DEFAULT_HEIGHT = 480,
};

struct TShaderProg
{
    uint32_t ID = 0;
    int32_t PosLoc = -1;
    int32_t ColorLoc = -1;
    int32_t UVLoc = -1;
    int32_t NormalLoc = -1;  // V2 program only
    int32_t TangentLoc = -1; // V2 program only

    TShaderProg() = default;
    TShaderProg(uint32_t id);
};

struct TColorEffectsProg : TShaderProg
{
    int32_t NormLoc = -1;
    int32_t InvLoc = -1;
    int32_t RandLoc = -1;
    int32_t ScrSizeLoc = -1;
    int32_t MillisecsLoc = -1;
    
    TColorEffectsProg() = default;
    TColorEffectsProg(uint32_t id);
};


struct GfxStates
{
    uint32_t Tex = 0;
    bool Shaded = true;
    bool Stipple = false;
    uint32_t SrcBlend = GL_ONE;
    uint32_t DstBlend = GL_ZERO;
    int8_t TexBlend = 2;
    bool AlphaBlend = false;
    bool Zwrite = true;
    bool LinearFilter = true;
    bool AlphaTest = false;
    bool Fog = false;
    float FogClip = 0.0; // COOP: > 0: fog by distance instead of by depth, and nothing drawn beyond this distance
    float FogStart = 3496.0;
    float FogLength = 600.0;
    bool AFog = false;
    float AFogStart = 3496.0;
    float AFogLength = 600.0;
    
    bool DepthTest = true;
    
    uint32_t DataBuf = 0;
    uint32_t IndexBuf = 0;
    TShaderProg Prog;
};

struct rstr_arg204
{
    ResBitmap *pbitm = NULL;
    Common::FRect float4;
    Common::FRect float14;
};

struct rstr_218_arg
{
    ResBitmap *bitm_intern;
    ResBitmap *bitm_intern2;
    int flg;
    Common::FRect rect1;
    Common::FRect rect2;
};

struct ColorFx
{
    int Id = 0;
    float Pwr = 1.0;
    
    ColorFx() {};
    ColorFx(int id, float pwr) : Id(id), Pwr(pwr) {};
};

struct displ_arg263
{
    ResBitmap *bitm = NULL;
    int pointer_id = 0;
};

struct windd_dlgBox
{
    const char *title;
    const char *ok;
    const char *cancel;
    const char *startText;
    int time;
    void (*timer_func)(int, int, int);
    void *timer_context;
    int replace;
    int maxLen;
    char *result;
};


struct TGFXDeviceInfo
{
    std::string name;
    std::string guid;
    bool isCurrent = false;
    
    TGFXDeviceInfo(const std::string &__name, const std::string &__guid)
    : name(__name), guid(__guid) {}
};

struct ScreenText
{
    float xFine = 0.0f; // COOP: fraction of interface px added to p1 at native resolution
    std::string string;
    int p1;
    int p2;
    int p3;
    int p4;
    int flag;
};

struct ScreenFont
{
    TTF_Font *ttfFont = NULL;
    int height = 0;
    std::string face;          // COOP: the same font at native size for the HD skin text
    TTF_Font *hiFont = NULL;
    int hiHeight = 0;
    uint8_t r = 0, g = 0, b = 0;

    std::list<ScreenText *> entries;
};
    
struct GfxMode
{
    int w = 0;
    int h = 0;
    int bpp = 0;
    bool windowed = false;
    SDL_DisplayMode mode = {0};
    std::string name;
    
    GfxMode() {};
    GfxMode(GfxMode &&g);
    GfxMode(const GfxMode &g);
    GfxMode(const Common::Point &sz);

    GfxMode& operator=(const GfxMode &g);    
    operator bool() const;
    
    bool operator==(const GfxMode &g) const;
    bool operator==(const Common::Point &g) const;
    bool operator!=(const GfxMode &g) const;
    bool operator!=(const Common::Point &g) const;
        
    GfxMode WithWindowed(bool state) const
    {
        GfxMode t = *this;
        t.windowed = state;
        return t;
    }
    
    operator Common::Point() const { return Common::Point(w, h); };
    
    static bool SortCompare(const GfxMode &a, const GfxMode &b);
    
    static std::string GenName(int w, int h);
    
};

enum WDD_ATT
{
    WDD_ATT_CURSOR = 0x80002000,
    WDD_ATT_TEXFILT = 0x80002001,
    WDD_ATT_DIS_LOWRES = 0x80002002,
    WDD_ATT_16BIT_TEX = 0x80002003,
    WDD_ATT_DRAW_PRIM = 0x80002004
};

enum DISP_ATT
{
    ATT_FGPEN       = 0x80001000,
    ATT_BGPEN       = 0x80001001,
    ATT_SHADE_RMP   = 0x80001002,
    ATT_TRACY_RMP   = 0x80001003,
    ATT_FGAPEN      = 0x80001004,
    ATT_WIDTH       = 0x80001005,
    ATT_HEIGHT      = 0x80001006,
    ATT_PALETTE     = 0x80001007,
    ATT_DISPLAY_ID  = 0x80001008,
    ATT_DISPLAY_INF = 0x80001009,
    ATT_DISPLAY_WIN = 0x8000100A,
};

enum RASTER
{
    RASTER_SOLID   = (1 << 0),
    RASTER_SKY     = (1 << 1),
    RASTER_ZEROTR  = (1 << 2),
    RASTER_LUMATR  = (1 << 3),
    RASTER_PARTICL = (1 << 4),
    
    RASTER_ALL = (RASTER_SOLID | RASTER_SKY | RASTER_ZEROTR | RASTER_LUMATR | RASTER_PARTICL)
};
    
class GFXEngine
{
public:
    static const std::array<vec3d, 8> _clrEff;
    
    static int can_srcblend;
    static int can_destblend;
    static int can_stippling;
    static uint32_t FpsMaxTicks;
    // COOP: frame limiter in microseconds (0 = none), see ApplyFrameRate / main.cpp
    static uint64_t FpsPeriodUs;
    // COOP: frame pacing with Max FPS. The old limiter waited after the swap, so images came out
    // 1.8-3 ms off (as long as each frame took). Now PaceFrameStart (main loop, before reading input)
    // sleeps until the next image minus what frames take, and PacePresent (first EndFrame of the loop,
    // before the swap) waits the rest: evenly spaced images and the input as fresh as possible.
    static void PaceFrameStart();
    static void PacePresent();
    static uint64_t PresentGapUs; // time between the last two images (the bench measures it)
    // COOP: Options -> VSync and Max FPS (0 = Auto: the monitor's refresh rate, 1000 = no limit),
    // saved in env/coop_display.txt; Auto with VSync on = no extra limit (VSync already does it)
    static const std::vector<int> &MaxFpsSteps();
    bool VsyncSetting() const;
    int MaxFpsSetting() const;
    void SetFrameRate(bool vsync, int maxFps);
    void ApplyFrameRate();
    int MonitorHz() const;

protected:
    static SDL_PixelFormat *_pixfmt;
    static GLint _glPixfmt, _glPixtype;
    static bool _staticInited;
    
    static void StaticInit();
    
public:
    void Init();
    void Deinit();
    
    void RecreateScreenSurface();
    void DrawScreenSurface();
    void DrawSurfaceQuad(SDL_Surface *surf, GLuint tex, float bottom = -1.0);
    
    uint32_t LoadShader(int32_t type, const std::string &fl);
    uint32_t CompileShader(int32_t type, const std::string &string);
    
    void SetFBOBlending(int mode);
    void DrawFBO();
    void UpdateFBOSizes();
    
    
    SDL_Surface *Screen();
    // COOP: rows of the 2D surface drawn this frame, in bands of LINE_BAND rows: only those are cleared and
    // uploaded (uploading the whole surface every frame cost ~0.5 ms). WHOEVER DRAWS INTO Screen() MUST CALL IT
    // (no-op while Screen() is the top bar). UA_SCRCHECK=1 logs pixels drawn outside the marked bands.
    // COOP: each band also keeps the columns drawn (x0..x1) and the columns cleared and not yet uploaded
    // (px0..px1): only that rectangle is cleared and uploaded (at 3440x1440 the HUD touches every band,
    // and whole bands = ~25 MB cleared and uploaded per frame: ~100 fps on an RTX 2070 Super)
    // Ring of 3 textures per layer: each frame goes into the one used longest ago (never into a texture
    // that frames still queued with VSync draw from: uploading only the bands drawn into the same texture
    // blinked with VSync, 04-11), with what was drawn in the last 4 frames (the 3 before, in hx0/hx1)
    static const int RING = 3;
    struct BandX
    {
        std::vector<int> x0, x1, px0, px1;
        std::vector<int> hx0[RING], hx1[RING];
        int hpos = 0;
        GLuint ring[RING] = {0, 0, 0};
        bool ringFull[RING] = {true, true, true};
        int ringW = 0, ringH = 0, slot = 0, logFrame = 0;
        void Reset(size_t n, int w)
        {
            x0.assign(n, INT_MAX); x1.assign(n, -1); px0.assign(n, 0); px1.assign(n, w - 1);
            for (int i = 0; i < RING; i++) { hx0[i].assign(n, INT_MAX); hx1[i].assign(n, -1); ringFull[i] = true; }
        }
        void Mark(int b, int a, int z) { if ( a < x0[b] ) x0[b] = a; if ( z > x1[b] ) x1[b] = z; }
        void MarkAll(int w) { for (size_t b = 0; b < x0.size(); b++) Mark(b, 0, w - 1); }
        void RingAllFull() { for (int i = 0; i < RING; i++) ringFull[i] = true; }
    };
    GLuint UploadRing(SDL_Surface *s, std::vector<uint8_t> &dirty, BandX &bx, bool linear);
    static void MarkBands(std::vector<uint8_t> &dirty, BandX &bx, int y0, int y1, int x0, int x1)
    {
        if ( y1 < y0 || dirty.empty() || bx.x0.size() != dirty.size() ) return;
        int b0 = std::max(0, y0 / LINE_BAND), b1 = std::min((int)dirty.size() - 1, y1 / LINE_BAND);
        for (int b = b0; b <= b1; b++) { dirty[b] = 1; bx.Mark(b, x0, x1); }
    }
    void MarkScreenRows(int y0, int y1, int x0 = 0, int x1 = INT_MAX / 2)
    {
        if ( ScreenSurface != _screenMain ) return;
        _markScrCount++;
        MarkBands(_scrDirty, _scrX, y0, y1, x0, x1);
    }
    void MarkScreenRect(const SDL_Rect &r) { if ( r.w > 0 && r.h > 0 ) MarkScreenRows(r.y, r.y + r.h - 1, r.x, r.x + r.w - 1); }
    

    uint8_t *MakeScreenCopy(int *ow, int *oh);
    uint8_t *MakeDepthScreenCopy(int *ow, int *oh);

    
    GfxMode windd_func0__sub0(const std::string &file);
    GfxMode sub_41F68C();
    
    int  GetGfxModeIndex(const Common::Point &res);

    void SetResolution(const Common::Point &res, bool windowed);
    void SetTracyRmp(ResBitmap *rmp);
    void SetShadeRmp(ResBitmap *rmp);

    void SetCursor(int curID, int force);
    GfxMode GetGfxMode();
    const std::vector<GfxMode> &GetAvailableModes();

    void SetTileset(TileMap *tileset, int id);
    TileMap * GetTileset(int id);

    bool LoadPalette(const std::string &palette_ilbm);
    SDL_Cursor *LoadCursor(const std::string &name);
    
    
    static SDL_PixelFormat *GetPixelFormat() { return _pixfmt; };
    static uint32_t GetPixelFormatU32() { return _pixfmt->format; };
    static void GetGlPixTypeFmt(GLint *format, GLint *type);
    static GLint GetGlPixFormat() { return _glPixfmt; };
    static GLint GetGlPixType() { return _glPixtype; };
    
    
    static void DrawLine(SDL_Surface *surface, const Common::Line &line, uint8_t cr, uint8_t cg, uint8_t cb);
    static void BlitScaleMasked(SDL_Surface *src, Common::Rect sRect, SDL_Surface *mask, uint8_t index, SDL_Surface *dst, Common::Rect dRect);
    static void DrawFill(SDL_Surface *src, const Common::Rect &sRect, SDL_Surface *dst, const Common::Rect &dRect);
    
    static void Draw(SDL_Surface *src, const Common::Rect &sRect, SDL_Surface *dst, Common::Point dPoint);
    static void Draw(SDL_Surface *src, const Common::Rect &sRect, SDL_Surface *dst, Common::PointRect dRect);
    
    static SDL_Color Color(uint8_t r = 255, uint8_t g = 255, uint8_t b = 255, uint8_t a = 255);
    static bool ColorCmp(const SDL_Color &a, const SDL_Color &b);
    
protected:
    template <typename T> 
    static void DrawFillIntCKey(SDL_Surface *src, const Common::Rect &sRect, SDL_Surface *dst, const Common::Rect &dRect);
    template <typename T> 
    static void DrawFillIntACpy(SDL_Surface *src, const Common::Rect &sRect, SDL_Surface *dst, const Common::Rect &dRect);
    static void DrawFillIntCpy(SDL_Surface *src, const Common::Rect &sRect, SDL_Surface *dst, const Common::Rect &dRect);
    
private:
    GFXEngine();
    ~GFXEngine();
    
    void AddGfxMode(const GfxMode &md);
    uint32_t CursPix(uint8_t *data, int ofs, int bpp);
    
    static int EventsWatcher(void *, SDL_Event *event);

public:
    virtual size_t func0(IDVList &stak);
    virtual size_t raster_func198(const Common::FLine &arg);
    virtual size_t raster_func199(const Common::Line &arg);
    virtual size_t raster_func200(const Common::FLine &arg);
    virtual size_t raster_func201(const Common::Line &r);
    virtual size_t raster_func202(rstr_arg204 *arg);
    virtual size_t raster_func204(rstr_arg204 *arg);
    virtual void raster_func207(int id, TileMap *tiles);
    virtual TileMap *raster_func208(int id);
    virtual int raster_func208(TileMap *tiles);
    
    virtual void ProcessDrawSeq(const CmdStream &cmdline, const CmdIncludes *arr = NULL);
    
    virtual void raster_func210(const Common::FRect &arg);
    virtual void raster_func211(const Common::Rect &arg);
    virtual void BeginScene();
    virtual void EndScene();
    virtual size_t raster_func217(SDL_Color color);
    virtual void raster_func218(rstr_218_arg *arg);
    virtual void raster_func221(const Common::Rect &arg);
    virtual void BeginFrame();
    virtual void EndFrame();
    virtual void SetColorEffectsPowers(const std::vector<ColorFx> &arg);

    virtual bool AllocTexture(ResBitmap *arg);
    virtual void FreeTexture(ResBitmap *arg);
    virtual void display_func271(IDVPair *stak);
    virtual void SaveScreenshot(const std::string & screenName);
    virtual void windd_func320(IDVPair *);
    virtual void windd_func321(IDVPair *);
    virtual void windd_func322(windd_dlgBox *dlgBox);
    
    virtual const std::vector<TGFXDeviceInfo>& GetDevices();
    virtual void SetDeviceByGUID(const std::string &guid, bool writefile = true);

    
    void MeshMakeVBO(TMesh *);
    void MeshFreeVBO(TMesh *);
    

    virtual void setWDD_cursor(int arg);
    virtual void setWDD_disLowRes(int arg);
    virtual void setWDD_16bitTex(int arg);
    virtual void setWDD_drawPrim(int arg);

    virtual int getWDD_16bitTex();
    virtual int getWDD_drawPrim();
    
    
    
    virtual void SetPalette(UA_PALETTE &pal);
    virtual void SetPen(SDL_Color pen);
    virtual void setRSTR_BGpen(uint32_t pen) {};
    virtual void setRSTR_shdRmp(ResBitmap *rmp) {};
    virtual void setRSTR_trcRmp(ResBitmap *rmp) {};
    virtual void setRSTR_FGApen(uint32_t pen) {};

    virtual UA_PALETTE *GetPalette();

    virtual int16_t GetScreenW() const { return _resolution.x; }
    virtual int16_t GetScreenH() const { return _resolution.y; }
    virtual Common::Point GetScreenSize() const { return _resolution; };
    
    
    
    
    // windd methods
    size_t windd_func0(IDVList &stak);

    virtual void setW3D_texFilt(int arg);

    void draw2DandFlush();
    
    void DrawVtxQuad(const std::array<GFX::TVertex, 4> &vtx);

    int LoadFontByDescr(const std::string &fontname);
    void matrixAspectCorrection(mat3x3 &inout, bool invert);
    void getAspectCorrection(float &cW, float &cH, bool invert);

    void setFrustumClip(float near, float far);

    virtual void ConvAlphaPalette(UA_PALETTE *dst, const UA_PALETTE &src, bool transp);

    virtual SDL_Surface *CreateSurfaceScreenFormat(int width, int height);
    virtual SDL_Surface *ConvertToScreenFormat(SDL_Surface *src);
    
    static SDL_Surface *ConvertSDLSurface(SDL_Surface *src, const SDL_PixelFormat * fmt);
        
    void fpsLimitter(int value);
    
    float GetColorEffectPower(int id);
    
    Common::Point ConvertPosTo2DStuff(const Common::Point &pos);
    void GetOutputRect(int &x, int &y, int &w, int &h) const; // COOP: where the game image goes in the window (keeps its aspect)
    void SetOutputViewport() const;
    // COOP: draw the 3D only in part of the game image (fractions of it, y from the top), cleared; PipEnd: back
    void PipBegin(float fx, float fy, float fw, float fh);
    void PipEnd();
    
    void RenderingMeshOld(TRenderNode *mesh);
    void RenderingMesh(TRenderNode *mesh);
    void RenderNode(TRenderNode *node);
    void Rasterize(uint32_t RasterEtapes = RASTER_ALL);
    
    void QueueRenderMesh(TRenderNode *mesh);
    TRenderNode &AllocRenderNode() { return _renderNodesCache.GetNext(); };
    
    float GetAlpha() const { return _alpha / 255.0; };
    
    GfxStates& States() { return _states; };
    const GfxStates& GetLastStates() { return _lastStates; };
    void ForgetBoundTex(GLuint t);
    void BindTexNow(GLuint t);
    
    const TShaderProg &GetStdShaderProg() { return _stdShaderProg; }; 
    
    void SetRenderStates(int arg);
    
    void BindVBOParameters(TShaderProg &shader);
    
    void CommitUBOParameters();
    
    void SetProjectionMatrix(const mat4x4f &mat);
    void SetModelViewMatrix(const mat4x4f &mat);
    
    const mat4x4f &GetProjectionMatrix() const { return _frustum; }; 
    float GetProjectionNear() const { return _frustumNear; }; 
    float GetProjectionFar() const { return _frustumFar; }; 
    
protected:
    void initPolyEngine();

    void DrawScreenText();
    void AddScreenText(const std::string &string, int p1, int p2, int p3, int p4, int flag);
    void DrawTextEntry(const ScreenText *txt);

    
    void win3d_func274__sub0(FSMgr::FileHandle *fil);

    static SDL_Cursor *wrapLoadCursor(const char *name);

    void _setFrustumClip(float near, float far);
    
    void sub_420EDC(Common::Line line, uint8_t r, uint8_t g, uint8_t b);
    char * windd_func322__sub0(const char *box_title, const char *box_ok, const char *box_cancel, const char *box_startText, uint32_t timer_time, void (*timer_func)(int, int, int), void *timer_context, int replace, int maxLen);
    
    void ApplyResolution();

    bool SetResVariables(Common::Point res);
    

public:
    //Data
    //static constexpr const char * __ClassName = ;
    
    
public:
    static GFXEngine Instance;

    // COOP (Remastered): explosion sprites of hdfx.cpp (animated from res/fx/atlas_anim.py), facing the camera,
    // drawn at the end of Rasterize (after the game's transparent meshes, depth test without depth write).
    // c = centre in camera space, s = half size, atlas 0 = fire light (added), 1 = smoke (alpha: darkens),
    // frame 0..15 of the 4 x 4 atlas, a = opacity 0..1, rot = turn in radians, r/g/b = tint
    struct HdFxQuad { vec3f c; float s = 1; float rot = 0; uint8_t atlas = 0; uint8_t frame = 0; float a = 1; float r = 1, g = 1, b = 1; };
    void HdFxAdd(const HdFxQuad &q) { _hdFx.push_back(q); }
    GLuint FxTexture(SDL_Surface *img) { return HudTexture(img); } // COOP (hdsprites.cpp): a GL texture kept for good
    void DrawHdFx(bool glowMask = false);
    std::vector<HdFxQuad> _hdFx;
    // COOP (Remastered): trails (hdtrails.cpp), any quad in camera space; tex 0 = hot (added), 1 = smoke (alpha)
    struct HdTrailQuad { vec3f p[4]; float u[4], v[4]; uint8_t tex = 0; float r = 1, g = 1, b = 1, a = 1; float z = 0; };
    void HdTrailAdd(const HdTrailQuad &q) { _hdTrails.push_back(q); }
    void DrawVtxBatch(const std::vector<TVertex> &vtx); // quads (4 vertices each) with the current states, one draw
    GLuint _fxVbo = 0;
    std::vector<HdTrailQuad> _hdTrails;
    // COOP (Remastered): GLOW (gfx_glow.cpp, port of UA Reforged's), bloom on the frame's lights
    bool _glowReplay = false;
    float _glowW = 1.0f, _glowPremul = 0.0f;
    std::vector<TRenderNode *> _glowNodes;
    int GlowLevel();
    bool GlowBuild();
    bool GlowEnsure(int w, int h);
    uint32_t GlowLink(const char *fs);
    void GlowReplayStates(const TRenderNode *node);
    void GlowSetUniforms();
    void GlowCollect(TRenderNode *node);
    void GlowApply();

private:
    std::vector<GfxMode> graphicsModes;
    std::array<SDL_Cursor *, 11> cursors;
    std::array<SDL_Cursor *, 11> _hdCursors = {}; // COOP (Remastered): CUR_<name>_<px>.png of this size
    int _hdCursorPx = 0; // their size in px, 0 = none loaded
    int _shownCursorKey = -1; // what is on screen: 0 Classic, otherwise the size of the HD ones
    SDL_Cursor *HdCursor(int id, int px);
    int HdCursorPx() const;
    int CurrentCursorID = -1;
    GfxMode GfxSelectedMode;
    
    SDL_Surface *ScreenSurface = NULL;
    GLuint screenTex = 0;
    // COOP: with the interface scaled up, HUD lines (crosshair, radar, arrows)
    // go to this native-size layer so they stay thin and sharp
    SDL_Surface *LineSurface = NULL;
    GLuint lineTex = 0;
    // COOP: rows of the line layer touched, in bands of LINE_BAND rows: only those are cleared and uploaded
    // (clearing and uploading the whole native layer every frame cost ~3 ms at 3440x1440)
    enum { LINE_BAND = 16 };
    std::vector<uint8_t> _lineDirty, _lineDirtyPrev;
    SDL_Surface *_screenMain = NULL; // ScreenSurface when it is not the top bar
    std::vector<uint8_t> _scrDirty, _scrDirtyPrev;
    BandX _scrX, _lineX;
    void ClearBands(SDL_Surface *s, std::vector<uint8_t> &dirty, std::vector<uint8_t> &prev, BandX &bx);
    void UploadBands(SDL_Surface *s, std::vector<uint8_t> &dirty, std::vector<uint8_t> &prev, BandX &bx);
    void ClearScreenSurface();
    void MarkLineRows(int y0, int y1, int x0 = 0, int x1 = INT_MAX / 2) { _markLineCount++; MarkBands(_lineDirty, _lineX, y0, y1, x0, x1); }
    void ClearLineSurface();
    void UploadLineSurface();
    void UiLine(const Common::Line &line, uint8_t r, uint8_t g, uint8_t b);
    void UpdateLineSurface();
    void HudSeg(float x1, float y1, float x2, float y2, float halfW, float feather, uint8_t r, uint8_t g, uint8_t b, float a);
public:
    // COOP (Remastered HUD): smooth line at native resolution on the line layer. Coordinates as
    // raster_func200 (-1..1). pass 0 = dark outline, pass 1 = colour: draw every line of a figure
    // with pass 0 first and then with pass 1, so the outlines never cover a neighbour's colour.
    // width in pixels of a 900-line screen (it grows with the resolution)
    void HudLineAA(const Common::FLine &l, int pass, uint8_t r, uint8_t g, uint8_t b, uint8_t a, float width, uint8_t outlineA);
    float HudPxScale() const; // native pixels per pixel of a 900-line screen
    // HD tile picture (DATA/HDUI/T<tileset>_<code>.png, RGBA) or NULL; drawn instead of the tile in Remastered.
    // tileset + 256 = the same tileset in the shell (menus: other pictures, DATA/HDUI/S<tileset>_<code>.png)
    SDL_Surface *HdTile(int tileset, int code, int faction = 0);
    // Same, as a place in an atlas with all the HD tiles of the tileset (one texture: drawn in batches)
    struct HdTileRef { SDL_Surface *img = NULL; float u0 = 0, v0 = 0, u1 = 1, v1 = 1; };
    HdTileRef HdTileAt(int tileset, int code);
    // Any HD picture by file name (cached, RGBA) or NULL, e.g. "data:hdui/TOP_r_pan_l.png"
    SDL_Surface *HdImage(const std::string &name);
    SDL_Surface *HdImageUncached(const std::string &name); // the caller frees it
    bool HdBytes(const std::string &name, std::vector<uint8_t> *out);
    bool HdInPak(const std::string &name); // data:hdui/<name> is in a pack (no file system lookup)
    bool PanoramaTexture(SDL_Surface *img, ResBitmap *out); // repeats left-right (rfsky.cpp)
    SDL_Surface *HdTopChar(int N, uint8_t c);
    bool HdMayExist(const std::string &name);
    void PreloadHdTiles();
    bool HasHudLayer() const { return LineSurface != NULL; }
    // COOP (Remastered): window skin tiles (fonts 0, 6, 9, 11-13, 24, 25) in HD only while the in-game
    // interface is drawn (the shell menus use the same fonts with their own look)
    bool HdSkin = false;
    // Tests (UA_TESTSWTILES): tiles without HD picture drawn the old way (2D layer) instead of as GPU pieces,
    // how many went the GPU way, and which (tileset, code)
    bool SwTileOld = false;
    int SwTileCount = 0;
    std::set<std::pair<int, int>> SwTileSeen;
    void TestFill2D(uint8_t r, uint8_t g, uint8_t b);
    int HudFaction = 0; // COOP: colour of the game interface: 0 Resistance, 1 Taerkasten, 2 Ghorkov, 3 Mykonier
    // COOP (Remastered): shell menus at native resolution. HdText = TTF text rasterized at native size
    // on the native layer (without the HD skin tiles). ShellBkg = picture drawn on the GPU under the
    // 2D surface for this frame (instead of blitting it into the 640x480 surface); the black bands
    // around the 4:3 menu are filled with a dimmed copy of it.
    bool HdText = false;
    float ShellTextScale = 1.0f; // COOP: size of HudTextImage in the shell (debriefing: titles and big numbers)
    // COOP: menu text in Remastered against the size of the original: 0.8 (06-11), 1 in the briefing (24-11:
    // the same size as Classic). Set every frame by ProcessGameShell
    float ShellTextBase = 0.8f;
    bool HdTextTitle = false; // COOP: main menu buttons (their big bars keep the full size text)
    // band: picture for the side bands, put next to img at its scale (NULL: img zoomed and dimmed)
    // blackBands: the sides of a wide window stay black, like Classic (briefing/debriefing, 24-11)
    void SetShellBkg(SDL_Surface *img, SDL_Surface *band = NULL, bool blackBands = false) { _shellBkg = img; _shellBand = band; _shellBlack = blackBands; }
    void ShellBkgForget();
    void ShellBkgForget(SDL_Surface *src); // only that picture (it is going to be freed)
    // a scaled picture (raster_func204) drawn the same way, under the 2D surface: true if queued
    bool ShellUnder(SDL_Surface *img, const Common::Rect &src, const Common::Rect &dst);
    // the part of an HD picture where an 8-bit mask (smaller, e.g. 640x480) is index, drawn the same way
    // (campaign map regions); sRect in mask pixels
    // under = the picture below it (same size as hd) or NULL: the colour of the transparent edge (no fringe)
    bool ShellUnderMasked(SDL_Surface *hd, SDL_Surface *mask, uint8_t index, const Common::Rect &sRect, const Common::Rect &dst, SDL_Surface *under = NULL);
    // HD picture loaded from a file (RGBA, NOT cached: free it with ShellBkgForget + SDL_FreeSurface) or NULL
    SDL_Surface *LoadHdPicture(const std::string &name);
    void ShellModeNext() { _shellModeNext = true; }
    float HudNativeScale() const { return LineSurface ? (float)LineSurface->h / _resolution.y : 1.0f; } // native px per interface px
    SDL_Surface *HudTextImage(const std::string &str, uint8_t r, uint8_t g, uint8_t b, float *pxPerUnit = NULL, float *pxPerUnitY = NULL);
    float HudTextCapMid(); // COOP: height of the middle of the capitals from the top of a text image, in its px
    float MenuTextWidth(const std::string &str); // COOP: width in interface px of a menu text as it is drawn in this style
    int TextWidthPx(const std::string &str); // COOP: width of str in interface px with the TTF font (-1: none)
    void HudForget(SDL_Surface *img);
    static void HudName(SDL_Surface *img, const std::string &name); // for the log of the blink detector
    float FogEnd = 0.0, FogLen = 0.0, FogClip = 0.0; // COOP: more view than the original: fog of everything drawn in the 3D view (0 = each its own)
    static std::string FlickerContext; // COOP: what is going on, for that log (empty until the first frame of a game)
    // COOP test aid (UA_TESTUI): tiles drawn by the 2D sequences, key = tileset<<16 | code<<8 | stretched
    std::map<uint32_t, std::string> *TileDump = NULL;
    // Picture scaled to a rectangle in interface pixels, at native resolution on the line layer
    void HudImagePx(SDL_Surface *img, float x, float y, float w, float h);
    // Same, multiplied by a colour (white pieces tinted, fades)
    void HudImagePxTint(SDL_Surface *img, float x, float y, float w, float h, uint8_t r, uint8_t g, uint8_t b, uint8_t a);
    // Same, only the part u0..u1 / v0..v1 (0..1) of the picture
    void HudImagePxSub(SDL_Surface *img, float u0, float v0, float u1, float v1, float x, float y, float w, float h);
    // Clip of the native layer drawing (interface px, absolute); ClearHudClip = whole screen
    void SetHudClip(float x0, float y0, float x1, float y1);
    void ClearHudClip() { _hudClipOn = false; }
    // COOP (Remastered, 08-12): a window drawn once into a texture and reused while nothing in it changes (the big
    // map: ~21000 pieces a frame, it halved the frame rate). HudCaptureBegin before drawing it, HudCaptureEnd after:
    // what it queued (pictures and fills) is drawn into the cache texture and replaced by one piece; its smooth lines
    // are kept to replay. false = not cached (it drew on the 2D or line layers, or a window inside it hid things):
    // drawn as always. HudCacheReplay puts the last one back (rect in interface px, the same as when it was made).
    void HudCaptureBegin();
    bool HudCaptureEnd(float x, float y, float w, float h);
    void HudCacheReplay();
    void HudCacheDrop() { _hudCacheOk = false; }
    bool HudCacheOk() const { return _hudCacheOk; }
    bool HudClipOn() const { return _hudClipOn; }
    void SetHudClipFromRaster(); // = the clip of the 2D drawing (raster_func211)
    // Erase the native layer in a rectangle (interface px): a window drawn on top hides what is below
    void HudClearRect(float x, float y, float w, float h);
    // Flat rectangle (interface px), on the GPU like the pictures
    void HudFillRectPx(float x, float y, float w, float h, uint8_t r, uint8_t g, uint8_t b, uint8_t a);
    // Smooth convex polygon, points in interface pixels (like FontUA / tiles); a = 0..255
    void HudPolyFillPx(const float *xy, int n, uint8_t r, uint8_t g, uint8_t b, uint8_t a);
    // Smooth line in interface pixels (pass as HudLineAA; width in 900-line pixels)
    void HudLinePx(float x1, float y1, float x2, float y2, int pass, uint8_t r, uint8_t g, uint8_t b, uint8_t a, float width, uint8_t outlineA);
    float HudUnitPx() const { return LineSurface ? HudPxScale() * _resolution.y / LineSurface->h : 1.0f; } // interface px per 900-line px
    float HudToPx(float v, bool y) const { return (v + 1.0f) * ((y ? _field_558 : _field_554) - 1.0f); } // -1..1 -> interface px

    // COOP: the top energy bar drawn small on its own surface and stretched
    // (gfx.barscale), so it can be bigger than the rest of the interface
    float BarScale() const;
    void ProcessDrawSeqBar(const CmdStream &drawSeq, int w, int h);

    // COOP: interface and energy bar sizes in % (0 = automatic), from the
    // Settings screen (env/coop_display.txt) or else NUCLEUS.INI
    int UiScalePct() const;
    int BarScalePct() const;
    int DisplayH() const { return GfxSelectedMode.h; } // COOP: window/screen height in pixels (the interface may be smaller)
    void SetScalePcts(int ui, int bar); // saves them; the next SetResolution applies
    bool ScaleDirty() const { return _scaleDirty; }

    // COOP: Classic (original look) / Remastered (new menus, HD textures, new HUD).
    // Settings screen, saved in env/coop_display.txt as "style"; UA_HD=0 forces Classic
    bool Remaster() const;
    static int RemasterForced(); // COOP tests: UA_HD=0/1 force Classic/Remastered (not saved); -1 = the setting
    void SetRemaster(bool on);
    // COOP 08-12: style Reforged = Remastered + UA Reforged's effects (trails, glow, fire/smoke sprites; later its
    // skies, ground, buildings...). Only with data:reforged.pak; saved as "style = reforged"; UA_REFORGED=0/1 forces
    bool Reforged() const;
    static bool ReforgedPack(); // data:reforged.pak is there
    int Style() const { return !Remaster() ? 0 : (Reforged() ? 2 : 1); } // 0 Classic, 1 Remastered, 2 Reforged
    static const char *StyleName(int st) { return st == 0 ? "Classic" : (st == 2 ? "Reforged" : "Remastered"); }
    void SetStyle(int st);
    // COOP: fps counter on screen (F11 in a game), saved in env/coop_display.txt
    bool ShowFps() const;
    void SetShowFps(bool on);
    // COOP: Options, slider of Horizon Depth: how far is drawn, in steps of 0.5 over the Far view of the original
    // (0 = x1, the original ... 2 = x2, the most), saved in env/coop_display.txt as "view" (in tenths)
    static constexpr int VIEW_STEPS = 3, VIEW_STEP_DEFAULT = 2;
    int ViewStep() const;
    void SetViewStep(int step);
private:
    void LoadScalePcts() const;
    void SaveScalePcts() const;
    mutable int _remaster = -1;
    mutable int _reforged = -1;
    mutable int _uiScalePct = -1;
    mutable int _barScalePct = -1;
    mutable int _vsyncSet = -1;
    mutable int _maxFpsSet = -1;
    mutable int _showFps = -1;
    mutable int _viewStep = -1;
    bool _scaleDirty = false;
    SDL_Surface *_shellBkg = NULL;
    SDL_Surface *_shellBand = NULL;
    bool _shellBlack = false;
    bool _shellModeNext = false; // the next SetResolution is for the shell: interface exactly the asked size
    bool _shellModeCur = false;
    void DrawShellBkg();
    struct UnderOp { SDL_Surface *img; Common::Rect src, dst; bool cut = false; }; // cut: RGBA with alpha, as is
    std::vector<UnderOp> _underOps;
    SDL_Surface *ShellConv(SDL_Surface *src);
    void DrawUnderOps();
    bool _hudClipOn = false;
    // COOP (Remastered): HD pictures and fills are queued and drawn on the GPU at the end of the frame,
    // just under the line layer (the CPU was far too slow at native resolution). A window drawn later
    // (HudClearRect) hides the queued ones below it: they are cut out when drawing.
    struct HudOp
    {
        GLuint tex;
        float u0, v0, u1, v1;
        float x0, y0, x1, y1; // native px
        uint8_t r, g, b, a;
        int level;
    };
    struct HudCut
    {
        int level;
        float x0, y0, x1, y1;
    };
    std::vector<HudOp> _hudOps;
    std::vector<HudCut> _hudCuts;
    int _hudLevel = 0;
    GLuint HudTexture(SDL_Surface *img);
    void HudQueue(GLuint tex, float u0, float v0, float u1, float v1, float X0, float Y0, float X1, float Y1, uint8_t r, uint8_t g, uint8_t b, uint8_t a);
    void HudFlush();
    void HudReset() { _hudOps.clear(); _hudCuts.clear(); _hudLevel = 0; }
    void HudDrawBatch(GLuint tex, const std::vector<TVertex> &vtx, bool bake = false);
    GLuint _hudVbo = 0, _hudIbo = 0;
    size_t _hudIboQuads = 0;
    // COOP (05-11): the smooth HUD lines (HudSeg) on the GPU, in their own layer (an FBO the size of the
    // line layer) above the line layer: drawn pixel by pixel on the CPU they took 43 ms per frame with
    // 1000 units a side at 3440x1440. Each line = 3x3 quads, coverage in the vertex alpha (premultiplied);
    // the clip of each call becomes a scissor and HudClearRect a scissored clear, in drawing order.
    struct SegOp
    {
        bool clear;           // HudClearRect: clear x1,y1..x2,y2
        float x1, y1, x2, y2; // native px
        float halfW, feather;
        float r, g, b, a;     // 0..1
        bool clip;
        float c0, c1, c2, c3; // clip, native px
    };
    std::vector<SegOp> _segOps;
    GLuint _segFbo = 0, _segTex = 0, _segWhite = 0;
    int _segW = 0, _segH = 0;
    bool _segGpu = false;
    void DrawSegLayer();
    void SegDrawBatch(const std::vector<TVertex> &vtx);
    // the cache of HudCaptureBegin/End
    size_t _capOps0 = 0, _capSegs0 = 0, _capCuts0 = 0;
    uint32_t _capScr0 = 0, _capLine0 = 0;
    uint32_t _markScrCount = 0, _markLineCount = 0; // MarkScreenRows / MarkLineRows calls (does a window draw there?)
    bool _hudCacheOk = false;
    GLuint _hudCacheFbo = 0, _hudCacheTex = 0;
    int _hudCacheW = 0, _hudCacheH = 0;
    float _hudCacheRect[4] = {0, 0, 0, 0}; // native px
    std::vector<SegOp> _hudCacheSegs;
    void HudCachePushOp();
    bool SwTileGpu(SDL_Surface *src, const Common::Rect &sRect, int x, int y);
    float _hudClip[4] = {0, 0, 0, 0}; // native px
    void HudBounds(int &bx0, int &by0, int &bx1, int &by1) const;
    SDL_Surface *BarSurface = NULL;
    GLuint barTex = 0;
    bool barDrawn = false;
    
    static const std::string _stdPShaderText;
    static const std::string _stdVShaderText;

public:
    int _forcesoftcursor;
    int _field_38;
    int _txt16bit;
    int _use_simple_d3d;
    int _disable_lowres;
    int _export_window_mode;
    int _flags;

    // From bigdata
    // \From bigdata

    int _dither;
    int _filter;
    int _antialias;
    int _alpha;
    int _zbuf_when_tracy;
    int _colorkey;

    
    
    std::list<TRenderNode *> _renderSolidList;
    std::list<TRenderNode *> _renderSkyBoxList;
    std::list<TRenderNode *> _renderZeroTracyList;
    std::list<TRenderNode *> _renderLumaTracyList;
    
    Common::CacheStorage<TRenderNode> _renderNodesCache;

    int _sceneBeginned;

    ScreenFont _font;

    float _corrW, _corrIW;
    float _corrH, _corrIH;
    bool _solidFont;
    
    bool _glext = false;
    bool _vbo = false;
    
    // Display class
    SDL_Color _field_4 = {0}; // Color?
    Common::Rect _clip;
    Common::Rect _inverseClip;
    std::array<TileMap *, 256> _tiles;
    int _field_54c   = 0;
    int _field_550   = 0;
    float _field_554 = 0;
    float _field_558 = 0;
    
    UA_PALETTE _palette;
    
protected:
    // Display class
    Common::Point _resolution;

    // Win3d
    mat4x4f _frustum;
    float _frustumNear;
    float _frustumFar;
    
    uint32_t _stdPsShader = 0;
    uint32_t _stdVsShader = 0;
    TShaderProg _stdShaderProg;

    // style Reforged: the atmosphere on the 1998 meshes (gfx_atmos.cpp, ../rfatmos.h)
    TShaderProg _atmStdProg;
    bool _atmTried = false;
    int _atmGen = -1;
    int32_t _atmLocCamRot = -1, _atmLocWin = -1;
    float _atmLastInv[9] = {};
    float _atmLastWin = 0.0f;
    bool AtmosUse(uint32_t flags);
    void AtmosSetup(TRenderNode *nod);
    float AtmosWindows(TRenderNode *nod);
    // style Reforged: the floor (gfx_ground.cpp)
    TShaderProg _gndProg;
    bool GroundLoad();
    bool GroundUse(TRenderNode *nod, uint32_t flags);
    void GroundSetup(TRenderNode *nod);
    // style Reforged: HD models with their PBR materials (gfx_pbr.cpp, port of UA Reforged's V2 program)
    TShaderProg _v2Prog;
    bool _v2Tried = false;
    int _v2Gen = -1;
    uint32_t _v2DefaultTex[3] = {0, 0, 0};
    std::map<std::string, int32_t> _v2Loc;
    int32_t V2Loc(const char *name);
    bool V2Use(TRenderNode *nod, uint32_t flags);
    void V2Setup(TRenderNode *nod);
public:
    bool V2AlbedoSrgb() const { return true; }
    ResBitmap *LoadDdsTexture(const std::string &path, bool srgb);
    ResBitmap *LoadDdsTextureMem(const uint8_t *data, size_t size, const std::string &name, bool srgb);
    ResBitmap *LoadRawTexture(SDL_Surface *surf, std::vector<SDL_Surface *> *mips, bool srgb);
public:
    static int RfGroundSet; // the set being loaded (yw_LoadSet): tags its floor atlases (ilbm.cpp)
protected:

    uint32_t _vboParams = 0;
    
    static constexpr int32_t _vboMProjOff = 0;   // 4 * 4 * 4 = 64
    static constexpr int32_t _vboMViewOff = 64;  // 4 * 4 * 4 = 64
    static constexpr int32_t _vboFogOff   = 128; // 3 * 4 = 12  ... + 4(because next vec3)
    static constexpr int32_t _vboAFogOff  = 144; // 3 * 4 = 12
    static constexpr int32_t _vboTextured = 156; // 4
    static constexpr int32_t _vboFlat     = 160; // 4
    static constexpr int32_t _vboATest    = 164; // 4
    static constexpr int32_t _vboParamsSize = 168; 
    static constexpr int32_t _vboParamsBlockBinding = 0;
    
    struct
    {
        mat4x4f Proj;
        mat4x4f View;
        float   Fog = 0.0;
        float   FogStart = 0.0;
        float   FogLength = 0.0;
        float   _pad1 = 0.0;
        float   AFog = 0.0;
        float   AFogStart = 0.0;
        float   AFogLength = 0.0;
        int32_t Textured = 0;
        int32_t Flat = 0;
        int32_t ATest = 0;
    } _vboStatesBlock;
    
    bool _vboStatesChanged = true;
    
    uint32_t _globalVao = 0;
    
    GfxStates _states;
    GfxStates _lastStates;
    
    uint32_t _stdQuadDataBuf = 0;
    uint32_t _stdQuadIndexBuf = 0;

    vec3d _normClr;
    vec3d _invClr;
    
    int32_t _colorEffects = 0;
    
    uint32_t _fbo = 0;
    uint32_t _fbod = 0;
    uint32_t _fboTex = 0;
    int32_t _fboBlend = 0;
    
    uint32_t _psShader = 0;
    uint32_t _vsShader = 0;
    TColorEffectsProg _colorEffectsShaderProg;
    
    static std::vector<TGFXDeviceInfo> _devices;
};
    
static constexpr GFXEngine &Engine = GFXEngine::Instance;






    
}

#endif // ENGINE_GFX_H_INCLUDED

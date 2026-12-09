#include "includes.h"
#include "nucleas.h"
#include "rsrc.h"
#include "ilbm.h"
#include "utils.h"
#include <SDL2/SDL_image.h>
#include "env.h"
#include <algorithm>
#include <condition_variable>
#include <map>
#include <mutex>
#include <set>
#include <thread>

// Remaster HD: if rsrc:hd/<NAME>.png exists (e.g. DATA/SET1/HD/BODEN1.ILBM.png), it is loaded instead
// of the original texture. RGBA PNG (alpha = colour key already resolved by the upscaling script). The engine's
// UVs are normalised (/256), so any size works. 3D textures only (convertColor).
static std::string s_hdSubdir;

void ILBM_SetHDSubdir(const std::string &sub)
{
    s_hdSubdir = sub;
}

// COOP (09-12): the set's HD pictures (25-32 of 1024x1024, ~25 ms each to read and decode, one after another: 0,7 s of
// every set load) are decoded beforehand on several threads, all of rsrc:hd/ at once, when the set load starts
// (ILBM_PrefetchHD); LoadHDTexture takes them from here, waiting for one still on its way. ILBM_PrefetchEnd (the set
// loaded) frees the ones nobody asked for. UA_HDPREFETCH=0: one after another as before (comparisons).
namespace
{
struct HdPrefetch
{
    std::mutex mu;
    std::condition_variable cv;
    std::map<std::string, SDL_Surface *> ready; // lower-case full path -> decoded picture (NULL: it failed)
    std::set<std::string> pending;
    std::vector<std::thread> workers;
    std::vector<std::string> queue; // the game's path (LoadHDTexture's hdName)
    std::vector<std::string> real;  // the file on disk
    size_t next = 0;
};
HdPrefetch *s_pre = NULL;

std::string PreKey(std::string p)
{
    std::replace(p.begin(), p.end(), '/', '\\');
    for (char &c : p)
        c = tolower((unsigned char)c);
    return p;
}

SDL_Surface *DecodeFile(const std::string &path)
{
    // path = the real file (resolved on the main thread: the game's file tree is not for threads)
    FILE *f = fopen(path.c_str(), "rb");
    if (!f)
        return NULL;
    std::vector<uint8_t> buf;
    uint8_t tmp[65536];
    size_t n;
    while ((n = fread(tmp, 1, sizeof(tmp), f)) > 0)
        buf.insert(buf.end(), tmp, tmp + n);
    fclose(f);
    if (buf.empty())
        return NULL;
    return IMG_Load_RW(SDL_RWFromConstMem(buf.data(), buf.size()), 1);
}

void PrefetchWork(HdPrefetch *p)
{
    while (true)
    {
        std::string path, real;
        {
            std::lock_guard<std::mutex> lk(p->mu);
            if (p->next >= p->queue.size())
                return;
            path = p->queue[p->next];
            real = p->real[p->next];
            p->next++;
        }
        SDL_Surface *s = DecodeFile(real);
        std::lock_guard<std::mutex> lk(p->mu);
        std::string k = PreKey(path);
        p->ready[k] = s;
        p->pending.erase(k);
        p->cv.notify_all();
    }
}

// the decoded picture of path if the prefetch has (or will have) it: true and *out (which may be NULL: it failed)
bool PrefetchTake(const std::string &path, SDL_Surface **out)
{
    if (!s_pre)
        return false;
    std::string k = PreKey(path);
    std::unique_lock<std::mutex> lk(s_pre->mu);
    if (!s_pre->ready.count(k) && !s_pre->pending.count(k))
        return false;
    s_pre->cv.wait(lk, [&] { return s_pre->ready.count(k) != 0; });
    *out = s_pre->ready[k];
    s_pre->ready.erase(k);
    return true;
}
}

void ILBM_PrefetchEnd()
{
    if (!s_pre)
        return;
    for (std::thread &t : s_pre->workers)
        t.join();
    int unused = 0;
    for (auto &kv : s_pre->ready)
        if (kv.second)
        {
            SDL_FreeSurface(kv.second);
            unused++;
        }
    if (unused)
        ypa_log_out("HD PREFETCH: %d pictures not asked for\n", unused);
    delete s_pre;
    s_pre = NULL;
}

void ILBM_PrefetchHD()
{
    ILBM_PrefetchEnd();
    if ( !GFX::Engine.Remaster() || !s_hdSubdir.empty() )
        return;
    static const bool off = SDL_getenv("UA_HDPREFETCH") && SDL_getenv("UA_HDPREFETCH")[0] == '0';
    static const bool forcePng = SDL_getenv("UA_HDPNG") != NULL;
    if ( off )
        return;
    std::string dir = Common::Env.ApplyPrefix("rsrc:hd");
    std::replace(dir.begin(), dir.end(), '/', '\\');
    // .webp first, as LoadHDTexture: a .png only when there is no .webp of the same name
    std::set<std::string> webp, png;
    FSMgr::DirIter it = FSMgr::iDir::readDir(dir);
    FSMgr::iNode *n = NULL;
    while ( it.getNext(&n) )
    {
        if ( !n || n->getType() != FSMgr::iNode::NTYPE_FILE )
            continue;
        std::string name = n->getName();
        std::string low = name;
        for (char &c : low)
            c = tolower((unsigned char)c);
        if ( low.size() > 5 && low.compare(low.size() - 5, 5, ".webp") == 0 )
            webp.insert(name);
        else if ( low.size() > 4 && low.compare(low.size() - 4, 4, ".png") == 0 )
            png.insert(name);
    }
    s_pre = new HdPrefetch();
    auto stemOf = [](const std::string &f) { return PreKey(f.substr(0, f.rfind('.'))); };
    std::set<std::string> webpStems;
    for (const std::string &f : webp)
        webpStems.insert(stemOf(f));
    if ( !forcePng )
        for (const std::string &f : webp)
            s_pre->queue.push_back(dir + "\\" + f);
    for (const std::string &f : png)
        if ( forcePng || !webpStems.count(stemOf(f)) )
            s_pre->queue.push_back(dir + "\\" + f);
    if ( s_pre->queue.empty() )
    {
        delete s_pre;
        s_pre = NULL;
        return;
    }
    std::vector<std::string> q2;
    for (const std::string &q : s_pre->queue)
    {
        FSMgr::iNode *nd = FSMgr::iDir::findNode(q);
        if ( !nd || nd->getType() != FSMgr::iNode::NTYPE_FILE )
            continue;
        q2.push_back(q);
        s_pre->real.push_back(nd->getPath());
        s_pre->pending.insert(PreKey(q));
    }
    s_pre->queue.swap(q2);
    if ( s_pre->queue.empty() )
    {
        delete s_pre;
        s_pre = NULL;
        return;
    }
    unsigned hw = std::thread::hardware_concurrency();
    int nt = (int)std::max(1u, std::min(8u, hw > 1 ? hw - 1 : 1u));
    nt = std::min(nt, (int)s_pre->queue.size());
    for (int i = 0; i < nt; i++)
        s_pre->workers.emplace_back(PrefetchWork, s_pre);
    ypa_log_out("HD PREFETCH: %d pictures of %s on %d threads\n", (int)s_pre->queue.size(), dir.c_str(), nt);
}

static SDL_Surface *LoadHDTexture(const std::string &resName, bool transp = false)
{
    if ( !GFX::Engine.Remaster() ) // COOP: Classic / Remastered (Settings)
        return NULL;

    std::string nm = resName;
    size_t z = nm.find(char(0)); // embedded names (EMRS) come padded with zeros
    if (z != std::string::npos)
        nm.resize(z);
    for (char &c : nm)
        if (c == '/' || c == '\\')
            c = '_';

    // COOP (08-11): .webp (much smaller) if there is one, else .png. UA_HDPNG=1: always the .png (comparisons)
    // (10-11: not through uaFileExist / uaOpenFileAlloc: their correctSeparatorAndExt cuts the extension to
    // 3 letters, ".webp" -> ".web", and since 228 the deploy leaves no .png next to a .webp: no HD at all)
    auto path = [](const std::string &p) { std::string s = Common::Env.ApplyPrefix(p); std::replace(s.begin(), s.end(), '/', '\\'); return s; };
    const std::string hdBase = "rsrc:hd/" + (s_hdSubdir.empty() ? std::string() : s_hdSubdir + "/") + nm;
    static const bool forcePng = SDL_getenv("UA_HDPNG") != NULL;
    std::string hdName = path(hdBase + ".webp");
    if ( forcePng || !FSMgr::iDir::fileExist(hdName) )
    {
        hdName = path(hdBase + ".png");
        if ( !FSMgr::iDir::fileExist(hdName) ) // no noise in ypa_log for every texture without a replacement
            return NULL;
    }

    SDL_Surface *loaded = NULL;
    if ( PrefetchTake(hdName, &loaded) )
    {
        log_main_alive();
        if (!loaded)
        {
            ypa_log_out("HD: %s: not decoded\n", nm.c_str());
            return NULL;
        }
    }
    else
    {
        FSMgr::FileHandle *fil = FSMgr::iDir::openFileAlloc(hdName, "rb");
        if (!fil)
            return NULL;

        std::vector<uint8_t> buf;
        uint8_t tmp[65536];
        size_t n;
        while ( (n = fil->read(tmp, sizeof(tmp))) > 0 )
            buf.insert(buf.end(), tmp, tmp + n);
        delete fil;

        if (buf.empty())
            return NULL;

        // COOP (15-11): loading a level on a slow disk takes more than the 15 s of the hang watch without
        // pumping events (false HANG: on the laptop with two games loading at once): each texture is progress
        log_main_alive();

        loaded = IMG_Load_RW(SDL_RWFromConstMem(buf.data(), buf.size()), 1);
        if (!loaded)
        {
            ypa_log_out("HD: %s: %s\n", nm.c_str(), SDL_GetError());
            return NULL;
        }
    }

    // Like ConvAlphaPalette(transp): with SRC_ALPHA blending (no destblend) the fx use alpha = brightness
    // and the normalised colour; otherwise the HD one is opaque (energy curtains hiding the sky).
    if ( transp && !GFX::Engine.can_destblend && GFX::Engine.can_srcblend )
    {
        SDL_Surface *rgba = SDL_ConvertSurfaceFormat(loaded, SDL_PIXELFORMAT_RGBA32, 0);
        SDL_FreeSurface(loaded);
        if (!rgba)
            return NULL;
        loaded = rgba;
        SDL_LockSurface(loaded);
        for (int y = 0; y < loaded->h; y++)
        {
            uint8_t *px = (uint8_t *)loaded->pixels + y * loaded->pitch;
            for (int x = 0; x < loaded->w; x++, px += 4)
            {
                if (px[3] == 0)
                    continue;
                int mx = std::max(px[0], std::max(px[1], px[2]));
                if (mx <= 8)
                {
                    px[0] = px[1] = px[2] = px[3] = 0;
                }
                else
                {
                    px[0] = 255 * px[0] / mx;
                    px[1] = 255 * px[1] / mx;
                    px[2] = 255 * px[2] / mx;
                    px[3] = mx;
                }
            }
        }
        SDL_UnlockSurface(loaded);
    }

    SDL_Surface *conv = GFX::Engine.ConvertToScreenFormat(loaded);
    SDL_FreeSurface(loaded);
    if (conv)
        ypa_log_out("HD: %s %dx%d\n", nm.c_str(), conv->w, conv->h);
    return conv;
}


size_t NC_STACK_ilbm::Init(IDVList &stak)
{
    if ( !NC_STACK_bitmap::Init(stak) )
        return 0;

    if ( stak.Get<bool>(ILBM_ATT_FMT, false) )
        _saveAsIlbm = true;

    return 1;
}


size_t NC_STACK_ilbm::ilbm_func5__sub0(NC_STACK_ilbm *obj, IFFile **pmfile)
{
    IFFile *mfile = *pmfile;

    int has_nam2 = 0;
    int has_opl = 0;

    char name[256];
    std::vector<tUtV> opls;

    while ( 1 )
    {
        int v6 = mfile->parse();

        if ( v6 == -2 )
            break;

        if ( v6 )
            return 0;

        const IFFile::Context &iff_chunk = mfile->GetCurrentChunk();

        if ( iff_chunk.Is(TAG_NAM2) )
        {
            mfile->read(name, 256);
            mfile->parse();

            has_nam2 = 1;
        }
        else if ( iff_chunk.Is(TAG_OTL2) )
        {
            uint8_t dst[128];

            mfile->read(&dst, 128);

            int opl_count = iff_chunk.TAG_SIZE / 2;
            opls.resize(opl_count);

            for (int i = 0; i < opl_count; ++i)
            {
                opls[i].tu = float(dst[0 + 2 * i]) / 256.0;
                opls[i].tv = float(dst[1 + 2 * i]) / 256.0;
            }

            mfile->parse();

            has_opl = 1;
        }
        else
        {
            mfile->skipChunk();
        }
    }

    if ( has_nam2 )
    {
        IDVList stk {
            {RSRC_ATT_NAME, std::string(name)},
            {RSRC_ATT_TRYSHARED, (int32_t)1},
            {BMD_ATT_CONVCOLOR, (int32_t)1}};

        if ( has_opl )
            stk.Add(BMD_ATT_OUTLINE, &opls);

        return NC_STACK_bitmap::Init(stk);
    }
    return 0;
}

size_t NC_STACK_ilbm::LoadingFromIFF(IFFile **file)
{
    if ( (*file)->GetCurrentChunk().TAG_EXTENSION == TAG_CIBO )
        return ilbm_func5__sub0(this, file);

    return 0;
}

size_t NC_STACK_ilbm::SavingIntoIFF(IFFile **pmfile)
{
    IFFile *mfile = *pmfile;

    std::string name = getRsrc_name();

    SetTime(1, 1);
    const std::vector<tUtV> &opl2 = GetOutline();

    if ( mfile->pushChunk(TAG_CIBO, TAG_FORM, -1) )
    {
        return 0;
    }
    else
    {

        mfile->pushChunk(0, TAG_NAM2, -1);
        mfile->write(name.c_str(), name.length() + 1);
        mfile->popChunk();

        if ( !opl2.empty() )
        {
            mfile->pushChunk(0, TAG_OTL2, opl2.size() * 2);
            
            for(tUtV uv : opl2)
            {
                mfile->writeU8(uv.tu * 256.0);
                mfile->writeU8(uv.tv * 256.0);
            }

            mfile->popChunk();
        }
        return mfile->popChunk() == IFFile::IFF_ERR_OK;
    }
    return 0;
}

void ILBM_BODY_READ__sub0(BMHD_type *bmhd, const std::vector<int8_t> &ilbm_data, ResBitmap *img)
{
    uint8_t masks[8] = {1, 2, 4, 8, 16, 32, 64, 128};

    SDL_LockSurface(img->swTex);
    uint8_t udp[1024];

    int pln_w = (bmhd->width + 7) / 8;
    pln_w += (pln_w & 1);
    
    int inByte = 0;

    for (int y = 0; y < bmhd->height; y++)
    {
        uint8_t *img_buffer = (uint8_t *)img->swTex->pixels + y * img->swTex->pitch;
        if ( bmhd->compression )
        {
            for (int plan = 0; plan < bmhd->nPlanes; plan++)
            {
                int planOff = plan << 7;

                int x = 0;

                while (x < pln_w)
                {
                    int n = ilbm_data[inByte];
                    inByte++;

                    if (n == -128)
                    {
                        ;
                    }
                    else if ( n < 0)
                    {
                        n = -n + 1;
                        int dat = ilbm_data[inByte];
                        inByte++;
                        for (int i = 0; i < n; i++)
                        {
                            udp[planOff + x] = dat;
                            x++;
                        }
                    }
                    else if (n >= 0)
                    {
                        int cnt = n + 1;
                        memcpy(udp + planOff + x, ilbm_data.data() + inByte, cnt);
                        inByte += cnt;
                        x += cnt;
                    }
                }
            }
        }
        else
        {
            for (int plan = 0; plan < bmhd->nPlanes; plan++)
            {
                int planOff = plan << 7;
                memcpy(udp + planOff, ilbm_data.data() + inByte, pln_w);
                inByte += pln_w;
            }
        }
        for (int x = 0; x < bmhd->width; x++)
        {
            int v16 = x / 8;

            uint8_t bt = 0;

            for (int plan = 0; plan < bmhd->nPlanes; plan++)
            {
                int planOff = plan << 7;

                if ( masks[7 - (x & 7)] & udp[planOff + v16] )
                    bt |= masks[plan];
            }
            *img_buffer = bt;
            img_buffer++;
        }
    }
    SDL_UnlockSurface(img->swTex);
}

int ILBM_BODY_READ(IFFile *mfile, BMHD_type *bmhd, ResBitmap *bitm)
{
    if ( !bitm->swTex )
        return false;

    const IFFile::Context &chunk = mfile->GetCurrentChunk();

    std::vector<int8_t> buffer;
    buffer.resize(chunk.TAG_SIZE);

    mfile->read(buffer.data(), chunk.TAG_SIZE);

    ILBM_BODY_READ__sub0(bmhd, buffer, bitm);

    return true;
}

rsrc * NC_STACK_ilbm::READ_ILBM(IDVList &stak, IFFile *mfil, int transp)
{
    int ILBM__OR__VBMP;

    BMHD_type bmhd;
    VBMP_type vbmp;
    
    rsrc *res = NC_STACK_rsrc::rsrc_func64(stak);
    int convertColor = stak.Get<int32_t>(BMD_ATT_CONVCOLOR, 0);
    int alphaPalette = stak.Get<int32_t>(ATT_ALPHAPALETTE, 1);
    
    if (!res)
        return NULL;

    ResBitmap *bitm = NULL;

    if ( mfil->parse() )
    {
        ypa_log_out("ilbm.class: Not an IFF file!\n");
        return NULL;
    }

    const IFFile::Context &formChunk = mfil->GetCurrentChunk();
    if ( !formChunk.Is(TAG_FORM) )
    {
        ypa_log_out("ilbm.class: Not an IFF FORM chunk!\n");
        return NULL;
    }

    if ( formChunk.TAG_EXTENSION == TAG_ILBM )
        ILBM__OR__VBMP = 1;
    else if ( formChunk.TAG_EXTENSION == TAG_VBMP )
        ILBM__OR__VBMP = 0;
    else
    {
        ypa_log_out("ilbm.class: Not an ILBM or VBMP file!\n");
        return NULL;
    }

    while ( true )
    {
        int v10 = mfil->parse();
        if ( v10 == IFFile::IFF_ERR_EOC )
            break;
        if ( v10 )
        {
            if ( res )
                rsrc_func65(res);

            return NULL;
        }

        const IFFile::Context &chunk = mfil->GetCurrentChunk();

        if ( chunk.Is(TAG_BMHD) )
        {
            bmhd.width = mfil->readU16B();
            bmhd.height = mfil->readU16B();
            bmhd.x = mfil->readU16B();
            bmhd.y = mfil->readU16B();
            bmhd.nPlanes = mfil->readS8();
            bmhd.masking = mfil->readS8();
            bmhd.compression = mfil->readS8();
            bmhd.flags = mfil->readS8();
            bmhd.transparentColor = mfil->readU16B();
            bmhd.xAspect = mfil->readS8();
            bmhd.yAspect = mfil->readS8();
            bmhd.pageWidth = mfil->readU16B();
            bmhd.pageHeight = mfil->readU16B();

            bitm = new ResBitmap;
            bitm->width = bmhd.width;
            bitm->height = bmhd.height;
            
            res->data = bitm;
            
            mfil->parse();
        }
        else if ( chunk.Is(TAG_HEAD) )
        {
            vbmp.width = mfil->readU16B();
            vbmp.height = mfil->readU16B();
            vbmp.flags = mfil->readU16B();
            
            bitm = new ResBitmap;
            bitm->width = vbmp.width;
            bitm->height = vbmp.height;
            
            res->data = bitm;

            mfil->parse();
        }
        else if ( chunk.Is(TAG_CMAP) )
        {
            if ( bitm )
            {
                if ( !bitm->palette )
                    bitm->palette = new UA_PALETTE;
                
                if ( bitm->palette )
                {
                    for (int i = 0; i < 256; i++)
                    {
                        bitm->palette->at(i).r = mfil->readU8();
                        bitm->palette->at(i).g = mfil->readU8();
                        bitm->palette->at(i).b = mfil->readU8();
                        bitm->palette->at(i).a = 255;
                    }
                }
            }
            mfil->parse();
        }
        else if ( chunk.Is(TAG_BODY) )
        {
            bool success = false;

            if ( bitm )
            {
                bitm->swTex = SDL_CreateRGBSurface(0, bitm->width, bitm->height, 8, 0, 0, 0, 0);
                
                if ( ILBM__OR__VBMP )
                {
                    success = ILBM_BODY_READ(mfil, &bmhd, bitm);
                }
                else if ( bitm->swTex )              // VBMP READ
                {
                    SDL_LockSurface(bitm->swTex);
                    for(int y = 0; y < bitm->height; y++)
                        mfil->read((uint8_t *)bitm->swTex->pixels + y * bitm->swTex->pitch, bitm->width);                   
                    SDL_UnlockSurface(bitm->swTex);
                    success = true;
                }
                else
                {
                    success = false;
                }
            }
            if ( !success )
            {
                rsrc_func65(res);
                return NULL;
            }
            mfil->parse();
        }
        else
        {
            mfil->skipChunk();
        }
    }
    
    if (bitm && bitm->swTex)
    {
        if (bitm->swTex->format->palette)
        {
            UA_PALETTE *pal = bitm->palette;
            if (!pal)
                pal = GFX::Engine.GetPalette();
            
            //if (alphaPalette && convertColor)
            if (alphaPalette)
            {
                UA_PALETTE tmp;
                GFX::Engine.ConvAlphaPalette(&tmp, *pal, transp);
                SDL_SetPaletteColors(bitm->swTex->format->palette, tmp.data(), 0, 256);
            }
            else
                SDL_SetPaletteColors(bitm->swTex->format->palette, pal->data(), 0, 256);
        }

        if ( convertColor )
        {
            SDL_Surface *screenFmt = GFX::Engine.ConvertToScreenFormat(bitm->swTex);
            if (screenFmt)
            {
                SDL_FreeSurface(bitm->swTex);
                bitm->swTex = screenFmt;

                if (bitm->palette)
                {
                    delete bitm->palette;
                    bitm->palette = NULL;
                }
            }
        }
    }
    return res;
}


// Create ilbm resource node and fill rsrc field data
// style Reforged: the sets' building facade atlases (berud = ruins + the panel-block towers), as UA Reforged
static bool FacadeAtlasName(std::string n)
{
    size_t z = n.find(char(0)); // embedded names (EMRS) come padded with zeros
    if ( z != std::string::npos )
        n.resize(z);
    size_t sl = n.find_last_of("/\:");
    if ( sl != std::string::npos )
        n = n.substr(sl + 1);
    for ( char &c : n )
        c = tolower((unsigned char)c);
    return n == "city1.ilbm" || n == "hype.ilbm" || n == "macht.ilbm" || n == "fcity1.ilbm" || n == "fhype.ilbm" ||
           n == "fmacht.ilbm" || n == "berud.ilbm" || n == "fberud.ilbm";
}

static rsrc *TagFacade(rsrc *res, const std::string &name)
{
    if ( res && res->data )
    {
        // the floor atlases of the set being loaded (gfx_ground.cpp)
        std::string n = name.substr(0, name.find(char(0)));
        size_t sl = n.find_last_of("/\:");
        if ( sl != std::string::npos )
            n = n.substr(sl + 1);
        if ( n.size() == 11 && !StriCmp(n.substr(0, 5), "boden") && !StriCmp(n.substr(6), ".ilbm") && n[5] >= '1' && n[5] <= '5' )
        {
            ((ResBitmap *)res->data)->groundAtlas = n[5] - '0';
            ((ResBitmap *)res->data)->groundSet = GFX::GFXEngine::RfGroundSet;
        }
    }
    if ( res && res->data && FacadeAtlasName(name) )
    {
        ((ResBitmap *)res->data)->facadeAtlas = true;
        ypa_log_out("COOP RFATMOS: facade atlas %s\n", name.c_str());
    }
    return res;
}

rsrc * NC_STACK_ilbm::rsrc_func64(IDVList &stak)
{
    const std::string resName = stak.Get<std::string>(RSRC_ATT_NAME, "");
    const char *reassignName = NULL;

    if ( resName.empty() )
        return NULL;

    if ( GFX::Engine.can_destblend )
    {
        if ( !StriCmp(resName, "fx1.ilbm") )
            reassignName = "hi/alpha/fx1.ilbm";
        else if ( !StriCmp(resName, "fx2.ilbm") )
            reassignName = "hi/alpha/fx2.ilbm";
        else if ( !StriCmp(resName, "fx3.ilbm") )
            reassignName = "hi/alpha/fx3.ilbm";
    }
    else if ( GFX::Engine.can_stippling )
    {
        if ( !StriCmp(resName, "fx1.ilbm") )
            reassignName = "hi/beta/fx1.ilbm";
        else if ( !StriCmp(resName, "fx2.ilbm") )
            reassignName = "hi/beta/fx2.ilbm";
        else if ( !StriCmp(resName, "fx3.ilbm") )
            reassignName = "hi/beta/fx3.ilbm";
    }
    else if ( GFX::Engine.can_srcblend )
    {
        if ( !StriCmp(resName, "fx1.ilbm") )
            reassignName = "hi/gamma/fx1.ilbm";
        else if ( !StriCmp(resName, "fx2.ilbm") )
            reassignName = "hi/gamma/fx2.ilbm";
        else if ( !StriCmp(resName, "fx3.ilbm") )
            reassignName = "hi/gamma/fx3.ilbm";
    }

    IFFile *mfile = stak.Get<IFFile *>(RSRC_ATT_PIFFFILE, NULL);

    int selfOpened = 0;

    if ( reassignName )
    {
        SDL_Surface *hd = LoadHDTexture(reassignName, true);
        if (hd)
        {
            if ( mfile )
            {
                mfile->parse();
                mfile->skipChunk();
            }
            rsrc *res = NC_STACK_rsrc::rsrc_func64(stak);
            if (!res)
            {
                SDL_FreeSurface(hd);
                return NULL;
            }
            ResBitmap *bitm = new ResBitmap;
            bitm->width = hd->w;
            bitm->height = hd->h;
            bitm->swTex = hd;
            res->data = bitm;
            return res;
        }

        if ( mfile )
        {
            stak.Add(BMD_ATT_CONVCOLOR, (int32_t)1);

            mfile->parse();
            mfile->skipChunk();
        }

        mfile = IFFile::RsrcOpenIFFile(reassignName, "rb");

        if ( !mfile )
            return NULL;

        selfOpened = 1;
    }
    else
    {
        if ( mfile || stak.Get<int32_t>(BMD_ATT_CONVCOLOR, 0) )
        {
            SDL_Surface *hd = LoadHDTexture(resName);
            if (hd)
            {
                if ( mfile )
                {
                    // Skip the embedded texture (as in the fx*.ilbm reassign)
                    mfile->parse();
                    mfile->skipChunk();
                }

                rsrc *res = NC_STACK_rsrc::rsrc_func64(stak);
                if (!res)
                {
                    SDL_FreeSurface(hd);
                    return NULL;
                }
                ResBitmap *bitm = new ResBitmap;
                bitm->width = hd->w;
                bitm->height = hd->h;
                bitm->swTex = hd;
                res->data = bitm;
                return TagFacade(res, resName);
            }
        }

        if ( mfile )
        {
            stak.Add(BMD_ATT_CONVCOLOR, (int32_t)1);
        }
        else
        {
            mfile = IFFile::RsrcOpenIFFile(resName, "rb");
            if ( !mfile )
                return NULL;

            selfOpened = 1;
        }
    }

    rsrc *res = READ_ILBM(stak, mfile, reassignName != 0);

    if ( selfOpened )
        delete mfile;

    return TagFacade(res, resName);
}

void ILBM__WRITE_TO_FILE_BMHD(IFFile *mfile, ResBitmap *bitm)
{
    mfile->pushChunk(0, TAG_BMHD, -1); //20 bytes

    mfile->writeU16B(bitm->width);
    mfile->writeU16B(bitm->height);
    mfile->writeU16B(0); // x
    mfile->writeU16B(0); // y
    mfile->writeU8(8); // nPlanes
    mfile->writeU8(0); // masking
    mfile->writeU8(0); // compression
    mfile->writeU8(0x80); //flags
    mfile->writeU16B(0); // transparentColor
    mfile->writeS8(22); // xAspect
    mfile->writeS8(22); // yAspect
    mfile->writeU16B(bitm->width); // pageWidth
    mfile->writeU16B(bitm->height); // pageHeight

    mfile->popChunk();
}

int ILBM__WRITE_TO_FILE_BODY(IFFile *mfile, ResBitmap *bitm)
{
    int planeSz = 2 * ((bitm->width + 15) / 16);
    std::vector<uint8_t> buf(planeSz);

    mfile->pushChunk(0, TAG_BODY, 8 * bitm->height * planeSz);

    SDL_LockSurface(bitm->swTex);
    const uint8_t *bfline = (uint8_t *)bitm->swTex->pixels;

    for (int i = bitm->height; i > 0; i-- )
    {
        for (int plane = 0; plane < 8; plane++)
        {
            std::fill(buf.begin(), buf.end(), 0);

            for (int x = 0; x < bitm->width; x++)
            {
                if ( (1 << plane) & bfline[x] )
                    buf[ x / 8 ] |= ( 1 << ( (x & 7) ^ 7) );
            }

            mfile->write((const void *)buf.data(), planeSz);
        }

        bfline += bitm->width;
    }
    SDL_UnlockSurface(bitm->swTex);

    mfile->popChunk();
    return 1;
}

int ILBM__WRITE_TO_FILE(IFFile *mfile, ResBitmap *bitm)
{
    if ( mfile->pushChunk(TAG_ILBM, TAG_FORM, -1) )
        return 0;


    ILBM__WRITE_TO_FILE_BMHD(mfile, bitm);

    if ( bitm->palette )
    {
        mfile->pushChunk(0, TAG_CMAP, 256 * 3);
        mfile->write(bitm->palette, 256 * 3);
        mfile->popChunk();
    }

    if ( !ILBM__WRITE_TO_FILE_BODY(mfile, bitm) )
        return 0;

    return mfile->popChunk() == IFFile::IFF_ERR_OK;
}

int VBMP__WRITE_TO_FILE(IFFile *mfile, ResBitmap *bitm)
{
    int pixelCount = bitm->height * bitm->width;
    if ( mfile->pushChunk(TAG_VBMP, TAG_FORM, -1) )
        return 0;

    mfile->pushChunk(0, TAG_HEAD, -1); // 6 bytes

    mfile->writeU16B(bitm->width);
    mfile->writeU16B(bitm->height);
    mfile->writeU16B(0); // flags

    mfile->popChunk();

    if ( bitm->palette )
    {
        mfile->pushChunk(0, TAG_CMAP, 256 * 3);
        mfile->write(bitm->palette, 256 * 3);
        mfile->popChunk();
    }

    mfile->pushChunk(0, TAG_BODY, pixelCount);
    
    SDL_LockSurface(bitm->swTex);
    mfile->write(bitm->swTex->pixels, pixelCount);
    SDL_UnlockSurface(bitm->swTex);
    
    mfile->popChunk();

    return mfile->popChunk() == IFFile::IFF_ERR_OK;
}

size_t NC_STACK_ilbm::rsrc_func66(rsrc_func66_arg *arg)
{
    IFFile *mfile;

    if ( arg->OpenedStream == 1 )
    {
        if ( !arg->filename )
            return 0;

        mfile = IFFile::RsrcOpenIFFile(arg->filename, "wb");
    }
    else
        mfile = arg->file;

    if ( !mfile )
        return 0;

    SetTime(1, 1);
    
    ResBitmap *bitm = GetBitmap();

    if ( !bitm || !bitm->swTex )
        return 0;

    int res;

    if ( _saveAsIlbm )
        res = ILBM__WRITE_TO_FILE(mfile, bitm);
    else
        res = VBMP__WRITE_TO_FILE(mfile, bitm);

    //// CHECK THIS---
    if ( res )
    {
        if ( arg->OpenedStream == 1 )
            delete mfile;
        res = arg->OpenedStream;
    }
    return res;
    //// CHECK THIS+++
}

void NC_STACK_ilbm::setILBM_saveFmt(int fmt)
{
    if ( fmt )
        _saveAsIlbm = true;
    else
        _saveAsIlbm = false;
}

int NC_STACK_ilbm::getILBM_saveFmt()
{
    return _saveAsIlbm;
}


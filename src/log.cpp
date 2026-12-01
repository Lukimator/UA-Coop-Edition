#ifdef _WIN32
#include <windows.h>
#include <process.h>
#define getpid _getpid
#else
#include <unistd.h>
#endif
#include <stdio.h>
#include <signal.h>
#include <exception>
#include <stdexcept>
#include <string.h>
#include <string>
#include <stdint.h>
#include <chrono>
#include <ctime>
#include <stdarg.h>
#include "log.h"
#include "system/fsmgr.h"
#include "utils.h"

// COOP: wall clock (HH:MM:SS.mmm) so both players' logs can be lined up
static void log_stamp(FSMgr::FileHandle *f)
{
    auto now = std::chrono::system_clock::now();
    std::time_t t = std::chrono::system_clock::to_time_t(now);
    int ms = (int)(std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() % 1000);
    std::tm tmv;
#ifdef _WIN32
    localtime_s(&tmv, &t);
#else
    localtime_r(&t, &tmv);
#endif
    f->printf("%02d:%02d:%02d.%03d ", tmv.tm_hour, tmv.tm_min, tmv.tm_sec, ms);
}

void ypa_log__ypa_general_log()
{
    // COOP: keep the previous run's log (it may hold a crash) as ypa_log_previous.txt and the last thirty
    // as ypa_log_previous_0..29.txt (ypa_log_slot.txt = the next one to fill; the date is in their first lines)
    {
        FSMgr::FileHandle *old = FSMgr::iDir::openFileAlloc("env/ypa_log.txt", "rb");
        if ( old )
        {
            FSMgr::FileHandle *prev = FSMgr::iDir::openFileAlloc("env/ypa_log_previous.txt", "wb");
            uint8_t buf[8192];
            size_t rd;
            std::string all;
            while ( (rd = old->read(buf, sizeof(buf))) > 0 )
            {
                if ( prev )
                    prev->write(buf, rd);
                all.append((const char *)buf, rd);
            }
            delete prev;
            delete old;

            int slot = 0;
            if ( FSMgr::FileHandle *sf = FSMgr::iDir::openFileAlloc("env/ypa_log_slot.txt", "rb") )
            {
                char num[16] = {0};
                sf->read(num, sizeof(num) - 1);
                slot = atoi(num);
                delete sf;
            }
            if ( slot < 0 || slot > 29 )
                slot = 0;

            char slotName[64];
            snprintf(slotName, sizeof(slotName), "env/ypa_log_previous_%d.txt", slot);
            if ( FSMgr::FileHandle *sl = FSMgr::iDir::openFileAlloc(slotName, "wb") )
            {
                sl->write(all.data(), all.size());
                delete sl;
            }
            if ( FSMgr::FileHandle *sf = FSMgr::iDir::openFileAlloc("env/ypa_log_slot.txt", "wb") )
            {
                sf->printf("%d\n", (slot + 1) % 30);
                delete sf;
            }

            // a crash also goes to a file of its own, and to the station owner in the next level
            // (CoopSendLogFile): reopening twice lost it (copilot 06-11)
            if ( all.find("CRASH:") != std::string::npos || all.find("HANG:") != std::string::npos )
            {
                char name[64];
                std::time_t now = std::time(NULL);
                std::strftime(name, sizeof(name), "env/ypa_crash_%Y%m%d_%H%M%S.txt", std::localtime(&now));
                if ( FSMgr::FileHandle *cr = FSMgr::iDir::openFileAlloc(name, "wb") )
                {
                    cr->write(all.data(), all.size());
                    delete cr;
                }
                if ( FSMgr::FileHandle *cr = FSMgr::iDir::openFileAlloc("env/ypa_crash_pending.txt", "ab") )
                {
                    cr->write(all.data(), all.size());
                    delete cr;
                }
            }
        }
    }

    FSMgr::FileHandle *v0 = FSMgr::iDir::openFileAlloc("env/ypa_log.txt", "w");
    if ( v0 )
    {
        char started[32];
        std::time_t now = std::time(NULL);
        std::strftime(started, sizeof(started), "%Y-%m-%d %H:%M:%S", std::localtime(&now));
        v0->printf("YPA General Log, started %s\n", started);
        v0->printf("---------------\n");
        delete v0;
    }
}

void ypa_log_out(const char *format, ...)
{
    va_list va;
    va_start(va, format);
    FSMgr::FileHandle *f = FSMgr::iDir::openFileAlloc("env/ypa_log.txt", "a");
    if ( f )
    {
        log_stamp(f);
        f->vprintf(format, va);
        delete f;
    }
    va_end(va);
}

void init_d3dlog()
{
    FSMgr::FileHandle *v0 = FSMgr::iDir::openFileAlloc("env/d3dlog.txt", "w");
    if ( v0 )
    {
        v0->printf("YPA DD/D3D driver log\n---------------------\n");
        delete v0;
    }
}

void log_d3dlog(const char *format, ...)
{
    va_list va;
    va_start(va, format);
    FSMgr::FileHandle *f = FSMgr::iDir::openFileAlloc("env/d3dlog.txt", "a");
    if ( f )
    {
        f->vprintf(format, va);
        delete f;
    }
    va_end(va);
}

void init_dinputlog()
{
    FSMgr::FileHandle *v0 = FSMgr::iDir::openFileAlloc("env/dinplog.txt", "w");
    if ( v0 )
    {
        v0->printf("YPA DirectInput log\n---------------------\n");
        delete v0;
    }
}


// COOP: when the game crashes, write where (module + offset of every frame) to the
// log. The offsets are translated with addr2line on the exe with symbols of the same
// version (the packaged exe is stripped).
#if defined(_WIN32) && defined(_M_X64) || defined(_WIN32) && defined(__x86_64__)
static void crash_frame(FSMgr::FileHandle *f, int n, DWORD64 pc)
{
    HMODULE mod = NULL;
    char name[MAX_PATH] = "?";
    if ( GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)pc, &mod) && mod )
    {
        GetModuleFileNameA(mod, name, sizeof(name));
        const char *slash = strrchr(name, '\\');
        f->printf("CRASH   #%02d %s+0x%llx\n", n, slash ? slash + 1 : name, (unsigned long long)(pc - (DWORD64)mod));
    }
    else
        f->printf("CRASH   #%02d 0x%llx\n", n, (unsigned long long)pc);
}

static void crash_walk(FSMgr::FileHandle *f, CONTEXT ctx);

static LONG WINAPI crash_filter(EXCEPTION_POINTERS *ep)
{
    FSMgr::FileHandle *f = FSMgr::iDir::openFileAlloc("env/ypa_log.txt", "a");
    if ( f )
    {
        log_stamp(f);
        f->printf("CRASH: exception 0x%08lx at 0x%llx (exe base 0x%llx)\n", ep->ExceptionRecord->ExceptionCode,
                  (unsigned long long)(DWORD64)ep->ExceptionRecord->ExceptionAddress, (unsigned long long)(DWORD64)GetModuleHandleA(NULL));
        if ( ep->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && ep->ExceptionRecord->NumberParameters >= 2 )
            f->printf("CRASH: %s address 0x%llx\n", ep->ExceptionRecord->ExceptionInformation[0] ? "writing" : "reading",
                      (unsigned long long)ep->ExceptionRecord->ExceptionInformation[1]);

        crash_walk(f, *ep->ContextRecord);
        f->printf("CRASH: end\n");
        delete f;
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

static void crash_walk(FSMgr::FileHandle *f, CONTEXT ctx)
{
        for ( int i = 0; i < 48 && ctx.Rip; i++ )
        {
            crash_frame(f, i, ctx.Rip);

            DWORD64 imageBase = 0;
            PRUNTIME_FUNCTION rf = RtlLookupFunctionEntry(ctx.Rip, &imageBase, NULL);
            if ( rf )
            {
                PVOID handlerData = NULL;
                DWORD64 establisher = 0;
                RtlVirtualUnwind(UNW_FLAG_NHANDLER, imageBase, ctx.Rip, rf, &ctx, &handlerData, &establisher, NULL);
            }
            else
            {
                ctx.Rip = *(DWORD64 *)ctx.Rsp;
                ctx.Rsp += 8;
            }
        }
}

// abort() / std::terminate (uncaught C++ exception, failed .at(), ...): Windows reports
// them as 0xc0000409 in ucrtbase.dll and the exception filter never sees them
static void crash_here(const char *why)
{
    static bool done = false;
    if ( done )
        return;
    done = true;

    FSMgr::FileHandle *f = FSMgr::iDir::openFileAlloc("env/ypa_log.txt", "a");
    if ( f )
    {
        log_stamp(f);
        f->printf("CRASH: %s\n", why);
        CONTEXT ctx;
        RtlCaptureContext(&ctx);
        crash_walk(f, ctx);
        f->printf("CRASH: end\n");
        delete f;
    }
}

static void crash_terminate()
{
    std::string why = "std::terminate";
    if ( std::exception_ptr e = std::current_exception() )
    {
        try { std::rethrow_exception(e); }
        catch ( const std::exception &ex ) { why = std::string("uncaught exception: ") + ex.what(); }
        catch ( ... ) { why = "uncaught exception (not std::exception)"; }
    }
    crash_here(why.c_str());
    abort();
}

static void crash_sigabrt(int)
{
    crash_here("abort() (SIGABRT)");
}

// COOP: a hang leaves no crash and Windows closes the game with no dump (copilot 06-11, 00:14:58). With the
// events unpumped for 15 s, write where the main thread is, three times a second apart: the same place or
// nearly = stuck there. Nothing that can allocate while it is suspended: it may hold the heap's lock.
static volatile LONG64 s_mainAlive = 0;
static HANDLE s_mainThread = NULL;

void log_main_alive()
{
    InterlockedExchange64(&s_mainAlive, (LONG64)GetTickCount64());
}

static int hang_capture(DWORD64 *pcs, int maxPcs)
{
    if ( SuspendThread(s_mainThread) == (DWORD)-1 )
        return 0;

    int n = 0;
    CONTEXT ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.ContextFlags = CONTEXT_FULL;
    if ( GetThreadContext(s_mainThread, &ctx) )
    {
        for ( ; n < maxPcs && ctx.Rip; n++ )
        {
            pcs[n] = ctx.Rip;

            DWORD64 imageBase = 0;
            PRUNTIME_FUNCTION rf = RtlLookupFunctionEntry(ctx.Rip, &imageBase, NULL);
            if ( !rf ) // no unwind data: the walk would be a guess, and reading the stack could fault
            {
                n++;
                break;
            }
            PVOID handlerData = NULL;
            DWORD64 establisher = 0;
            RtlVirtualUnwind(UNW_FLAG_NHANDLER, imageBase, ctx.Rip, rf, &ctx, &handlerData, &establisher, NULL);
        }
    }

    ResumeThread(s_mainThread);
    return n;
}

static DWORD WINAPI hang_watch(LPVOID)
{
    const LONG64 limit = 15000;
    bool reported = false;
    while ( true )
    {
        Sleep(1000);
        LONG64 alive = InterlockedCompareExchange64(&s_mainAlive, 0, 0);
        if ( !alive )
            continue;

        LONG64 quiet = (LONG64)GetTickCount64() - alive;
        if ( quiet < limit )
        {
            reported = false;
            continue;
        }
        if ( reported )
            continue;
        reported = true;

        for ( int s = 0; s < 3; s++ )
        {
            DWORD64 pcs[48];
            int n = hang_capture(pcs, 48);

            FSMgr::FileHandle *f = FSMgr::iDir::openFileAlloc("env/ypa_log.txt", "a");
            if ( f )
            {
                log_stamp(f);
                f->printf("HANG: main thread silent for %d s, sample %d\n", (int)(quiet / 1000), s + 1);
                for ( int i = 0; i < n; i++ )
                    crash_frame(f, i, pcs[i]);
                f->printf("HANG: end\n");
                delete f;
            }
            Sleep(1000);
        }
    }
    return 0;
}

void log_install_crash_handler()
{
    SetUnhandledExceptionFilter(crash_filter);
    std::set_terminate(crash_terminate);
    signal(SIGABRT, crash_sigabrt);

    if ( DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &s_mainThread, 0, FALSE, DUPLICATE_SAME_ACCESS) )
        CloseHandle(CreateThread(NULL, 0, hang_watch, NULL, 0, NULL));
}
#else
void log_install_crash_handler() {}
void log_main_alive() {}
#endif

void log_netlog(const char *format, ...)
{
    va_list va;
    va_start(va, format);
    FSMgr::FileHandle *f = FSMgr::iDir::openFileAlloc("env/ypa_log.txt", "a");
    if ( f )
    {
        log_stamp(f);
        f->printf("netlog[%d]: ", (int)getpid()); // COOP: tell apart instances sharing a log
        f->vprintf(format, va);
        delete f;
    }
    va_end(va);
}


void sub_412038(const char *msg)
{
    ypa_log_out("sub_412038: %s", msg);
}


void log_d3d_fail(const char *title, const char *msg, unsigned int errID)
{
    const char *err;
    switch(errID)
    {
    case 0x88760005:
        err = "AlreadyInitialized";
        break;
    case 0x8876023E:
        err = "CltFastCantClip";
        break;
    case 0x8876000A:
        err = "CannotAttachSurface";
        break;
    case 0x88760014:
        err = "CannotDetachSurface";
        break;
    case 0x88760249:
        err = "CantCreateDC";
        break;
    case 0x88760247:
        err = "CantDuplicate";
        break;
    case 0x887601B3:
        err = "CantLockSurface";
        break;
    case 0x88760280:
        err = "CantPageLock";
        break;
    case 0x88760294:
        err = "CantPageUnlock";
        break;
    case 0x88760237:
        err = "ClipperIsUsingHwnd";
        break;
    case 0x88760190:
        err = "ColorKeyNotSet";
        break;
    case 0x88760028:
        err = "CurrentlyNotAvail";
        break;
    case 0x8876026C:
        err = "DCAlreadyCreated";
        break;
    case 0x88760232:
        err = "DirectDrawAlreadyCreated";
        break;
    case 0x88760037:
        err = "Exception";
        break;
    case 0x88760245:
        err = "ExclusiveModeAlreadySet";
        break;
    case 0x80004005:
        err = "Generic";
        break;
    case 0x8876005A:
        err = "HeightAlign";
        break;
    case 0x8876023B:
        err = "HwndAlreadySet";
        break;
    case 0x8876023A:
        err = "HwndSubClassed";
        break;
    case 0x8876024C:
        err = "ImplicitlyCreated";
        break;
    case 0x8876005F:
        err = "IncompatiblePrimary";
        break;
    case 0x88760064:
        err = "InvalidCaps";
        break;
    case 0x8876006E:
        err = "InvalidClipList";
        break;
    case 0x88760231:
        err = "InvalidDirectDrawGUID";
        break;
    case 0x88760078:
        err = "InvalidMode";
        break;
    case 0x88760082:
        err = "InvalidObject";
        break;
    case 0x80070057:
        err = "InvalidParams";
        break;
    case 0x88760091:
        err = "InvalidPixelFormat";
        break;
    case 0x88760243:
        err = "InvalidPosition";
        break;
    case 0x88760096:
        err = "InvalidRect";
        break;
    case 0x88760250:
        err = "InvalidSurfaceType";
        break;
    case 0x887600A0:
        err = "LockedSurfaces";
        break;
    case 0x887600AA:
        err = "No3D";
        break;
    case 0x887600B4:
        err = "NoAlphaHW";
        break;
    case 0x8876023F:
        err = "NoBltHW";
        break;
    case 0x887600CD:
        err = "NoClipList";
        break;
    case 0x88760238:
        err = "NoClipperAttached";
        break;
    case 0x887600D2:
        err = "NoColorConvHW";
        break;
    case 0x887600D7:
        err = "NoColorKey";
        break;
    case 0x887600DC:
        err = "NoColorKeyHW";
        break;
    case 0x887600D4:
        err = "NoCooperativeLevelSet";
        break;
    case 0x8876024A:
        err = "NoDC";
        break;
    case 0x88760240:
        err = "NoDDRopsHW";
        break;
    case 0x88760233:
        err = "NoDirectDrawHW";
        break;
    case 0x887600DE:
        err = "NoDirectDrawSupport";
        break;
    case 0x88760235:
        err = "NoEmulation";
        break;
    case 0x887600E1:
        err = "NoExclusiveMode";
        break;
    case 0x887600E6:
        err = "NoFlipHW";
        break;
    case 0x887600F0:
        err = "NoGDI";
        break;
    case 0x8876024F:
        err = "NoMipMapHW";
        break;
    case 0x887600FA:
        err = "NoMirrorHW";
        break;
    case 0x88760242:
        err = "NoOverlayDest";
        break;
    case 0x88760104:
        err = "NoOverlayHW";
        break;
    case 0x8876023C:
        err = "NoPaletteAttached";
        break;
    case 0x8876023D:
        err = "NoPaletteHW";
        break;
    case 0x88760118:
        err = "NoRasterOpHW";
        break;
    case 0x88760122:
        err = "NoRotationHW";
        break;
    case 0x88760136:
        err = "NoStretchHW";
        break;
    case 0x8876013C:
        err = "Not4BitColor";
        break;
    case 0x8876013D:
        err = "Not4BitColorIndex";
        break;
    case 0x88760140:
        err = "Not8BitColor";
        break;
    case 0x88760244:
        err = "NotAOverlaySurface";
        break;
    case 0x8876014A:
        err = "NoTextureHW";
        break;
    case 0x88760246:
        err = "NotFlippable";
        break;
    case 0x887600FF:
        err = "NotFound";
        break;
    case 0x800401F0:
        err = "NotInitialized";
        break;
    case 0x88760248:
        err = "NotLocked";
        break;
    case 0x887602A8:
        err = "NotPageLocked";
        break;
    case 0x8876024D:
        err = "NotPalettized";
        break;
    case 0x8876014F:
        err = "NoVSyncHW";
        break;
    case 0x88760154:
        err = "NoZBufferHW";
        break;
    case 0x8876015E:
        err = "NoZOverlayHW";
        break;
    case 0x88760168:
        err = "OutOfCaps";
        break;
    case 0x8007000E:
        err = "OutOfMemory";
        break;
    case 0x8876017C:
        err = "OutOfVideoMemory";
        break;
    case 0x8876017E:
        err = "OverlayCantClip";
        break;
    case 0x88760180:
        err = "OverlayColorKeyOnlyOneActive";
        break;
    case 0x88760241:
        err = "OverlayNotVisible";
        break;
    case 0x88760183:
        err = "PaletteBusy";
        break;
    case 0x88760234:
        err = "PrimarySurfaceAlreadyExists";
        break;
    case 0x88760236:
        err = "RegionTooSmall";
        break;
    case 0x8876019A:
        err = "SurfaceAlreadyAttached";
        break;
    case 0x887601A4:
        err = "SurfaceAlreadyDependent";
        break;
    case 0x887601AE:
        err = "SurfaceBusy";
        break;
    case 0x887601B8:
        err = "SurfaceIsObscured";
        break;
    case 0x887601C2:
        err = "SurfaceLost";
        break;
    case 0x887601CC:
        err = "SurfaceNotAttached";
        break;
    case 0x887601D6:
        err = "TooBigHeight";
        break;
    case 0x887601E0:
        err = "TooBigSize";
        break;
    case 0x887601EA:
        err = "TooBigWidth";
        break;
    case 0x80004001:
        err = "Unsupported";
        break;
    case 0x887601FE:
        err = "UnsupportedFormat";
        break;
    case 0x88760208:
        err = "UnsupportedMask";
        break;
    case 0x8876024E:
        err = "UnsupportedMode";
        break;
    case 0x88760219:
        err = "VerticalBlankInProgress";
        break;
    case 0x8876021C:
        err = "WasStillDrawing";
        break;
    case 0x8876024B:
        err = "WrongMode";
        break;
    case 0x88760230:
        err = "XAlign";
        break;
    case 0x887602BC:
        err = "BadMajorVersion";
        break;
    case 0x887602BD:
        err = "BadMinorVersion";
        break;
    case 0x887602C6:
        err = "ExecuteCreateFailed";
        break;
    case 0x887602C7:
        err = "ExecuteDestroyFailed";
        break;
    case 0x887602C8:
        err = "ExecuteLockFailed";
        break;
    case 0x887602C9:
        err = "ExecuteUnlockFailed";
        break;
    case 0x887602CB:
        err = "ExecuteNotLocked";
        break;
    case 0x887602CC:
        err = "ExecuteFailed";
        break;
    case 0x887602CD:
        err = "ExecuteClippedFailed";
        break;
    case 0x887602D0:
        err = "TextureNoSupport";
        break;
    case 0x887602D1:
        err = "TextureCreateFailed";
        break;
    case 0x887602D2:
        err = "TextureDestroyFailed";
        break;
    case 0x887602D3:
        err = "TextureLockFailed";
        break;
    case 0x887602D4:
        err = "TextureUnlockFailed";
        break;
    case 0x887602D5:
        err = "TextureUnlockFailed";
        break;
    case 0x887602D6:
        err = "TextureSwapFailed";
        break;
    case 0x887602D7:
        err = "TextureLocked";
        break;
    case 0x887602D8:
        err = "TextureNotLocked";
        break;
    case 0x887602D9:
        err = "TextureGetSurfFailed";
        break;
    case 0x887602DA:
        err = "MatrixCreateFailed";
        break;
    case 0x887602DB:
        err = "MatrixDestroyFailed";
        break;
    case 0x887602DC:
        err = "MatrixSetDataFailed";
        break;
    case 0x887602DD:
        err = "MatrixGetDataFailed";
        break;
    case 0x887602DE:
        err = "SetViewportDataFailed";
        break;
    case 0x887602E4:
        err = "MaterialCreateFailed";
        break;
    case 0x887602E5:
        err = "MaterialDestroyFailed";
        break;
    case 0x887602E6:
        err = "MaterialSetDataFailed";
        break;
    case 0x887602E7:
        err = "MaterialGetDataFailed";
        break;
    case 0x887602EE:
        err = "LightSetFailed";
        break;
    case 0x887602F8:
        err = "SceneInScene";
        break;
    case 0x887602F9:
        err = "SceneNotInScene";
        break;
    case 0x887602FA:
        err = "SceneBeginFailed";
        break;
    case 0x887602FB:
        err = "SceneEndFailed";
        break;
    default :
        err = "";
    }
    log_d3dlog("FAIL MSG: title=%s, msg=%s, err=%s\n", title, msg, err);
}







void log_dinputlog(const char *format, ...)
{
    va_list va;
    va_start(va, format);
    FSMgr::FileHandle *f = FSMgr::iDir::openFileAlloc("env/dinplog.txt", "a");
    if ( f )
    {
        f->vprintf(format, va);
        delete f;
    }
    va_end(va);
}


void log_dinput_error(const char *title, const char *msg, unsigned int msgid)
{
    switch ( msgid )
    {
    case 0x800700AA:
        log_dinputlog("FAIL MSG: title=%s, msg=%s, err=%s\n", title, msg, "Acquired");
        break;
    case 0x80070077:
        log_dinputlog("FAIL MSG: title=%s, msg=%s, err=%s\n", title, msg, "BadDriverVer");
        break;
    case 0x80040201:
        log_dinputlog("FAIL MSG: title=%s, msg=%s, err=%s\n", title, msg, "DeviceFull");
        break;
    case 0x80040154:
        log_dinputlog("FAIL MSG: title=%s, msg=%s, err=%s\n", title, msg, "DeviceNotReg");
        break;
    case 0x80040208:
        log_dinputlog("FAIL MSG: title=%s, msg=%s, err=%s\n", title, msg, "EffectPlaying");
        break;
    case 0x80040204:
        log_dinputlog("FAIL MSG: title=%s, msg=%s, err=%s\n", title, msg, "HasEffects");
        break;
    case 0x80004005:
        log_dinputlog("FAIL MSG: title=%s, msg=%s, err=%s\n", title, msg, "Generic");
        break;
    case 0x80070005:
        log_dinputlog("FAIL MSG: title=%s, msg=%s, err=%s\n", title, msg, "HandleExists or ReadOnly");
        break;
    case 0x8007001E:
        log_dinputlog("FAIL MSG: title=%s, msg=%s, err=%s\n", title, msg, "InputLost");
        break;
    case 0x80070057:
        log_dinputlog("FAIL MSG: title=%s, msg=%s, err=%s\n", title, msg, "InvalidParam");
        break;
    case 0x80040110:
        log_dinputlog("FAIL MSG: title=%s, msg=%s, err=%s\n", title, msg, "NoAggregation");
        break;
    case 0x8007000C:
        log_dinputlog("FAIL MSG: title=%s, msg=%s, err=%s\n", title, msg, "NotAcquired");
        break;
    case 0x80040205:
        log_dinputlog("FAIL MSG: title=%s, msg=%s, err=%s\n", title, msg, "NotExclusiveAcquired");
        break;
    case 0x80040202:
        log_dinputlog("FAIL MSG: title=%s, msg=%s, err=%s\n", title, msg, "MoreData");
        break;
    case 0x80004002:
        log_dinputlog("FAIL MSG: title=%s, msg=%s, err=%s\n", title, msg, "NoInterface");
        break;
    case 0x80040203:
        log_dinputlog("FAIL MSG: title=%s, msg=%s, err=%s\n", title, msg, "NotDownloaded");
        break;
    case 0x80040207:
        log_dinputlog("FAIL MSG: title=%s, msg=%s, err=%s\n", title, msg, "NotBuffered");
        break;
    case 0x80070015:
        log_dinputlog("FAIL MSG: title=%s, msg=%s, err=%s\n", title, msg, "NotInitialized");
        break;
    case 0x80070002:
        log_dinputlog("FAIL MSG: title=%s, msg=%s, err=%s\n", title, msg, "ObjectNotFound");
        break;
    case 0x8007000E:
        log_dinputlog("FAIL MSG: title=%s, msg=%s, err=%s\n", title, msg, "OutOfMemory");
        break;
    case 0x80004001:
        log_dinputlog("FAIL MSG: title=%s, msg=%s, err=%s\n", title, msg, "Unsupported");
        break;
    default:
        log_dinputlog("FAIL MSG: title=%s, msg=%s, err=%s id = 0x%x\n", title, msg, "<unknown>", msgid);
        break;
    }
}

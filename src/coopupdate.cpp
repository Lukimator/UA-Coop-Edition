#include "coopupdate.h"

#ifdef _WIN32

#include <windows.h>
#include <curl/curl.h>

#include <atomic>
#include <cstdio>
#include <mutex>
#include <thread>
#include <vector>
#include <algorithm>

#include "fmtlib/printf.h"
#include "coop_version.h"
#include "log.h"
#include "yw.h"
#include "gui/uamsgbox.h"
#include "system/sound.h"

namespace CoopUpdate
{

namespace
{
    const char *URL_FILE  = "update_url.txt";
    const char *URL_FILE_OLD = "actualizar_url.txt"; // before 27-11: renamed on start (Init)
    const char *OLD_LIST  = "update_old.txt";
    const char *ZIP_FILE  = "update.zip";
    const char *TMP_DIR   = "update_tmp";
    const char *ZIP_NAME  = "UA_coop_update.zip";
    // 08-12: updates come from the GitHub Releases (the public zip carries update_url.txt with this address;
    // Ivan's own server is only for test channels now)
    const char *GITHUB_URL = "https://github.com/Lukimator/UA-Coop-Edition/releases/latest/download/";
    // UA Reforged's pack (CC BY-NC 4.0) is not in the mod: a file of its own in the Release, downloaded when
    // the player picks Options -> Style -> Reforged. REFORGED.txt = "<md5> <bytes>" of the one on the server
    const char *PACK_NAME = "REFORGED.pak";
    const char *PACK_TXT  = "REFORGED.txt";
    const char *PACK_DISK = "DATA\\REFORGED.pak";
    const char *PACK_DISK_TXT = "DATA\\REFORGED.txt";

    // COOP 27-11: as an OpenUA mod the updater works inside mods\<name>\ (the game folder is the
    // Standalone Package's and is never touched); "" = the classic layout, everything in the game folder
    std::string base;
    std::string At(const std::string &rel) { return base + rel; }

    enum State { ST_OFF, ST_CHECKING, ST_IDLE, ST_ASK, ST_DOWNLOAD, ST_INSTALL, ST_DONE };

    State             state = ST_OFF;
    std::string       baseUrl;
    std::string       serverVer;
    std::thread       worker;
    std::mutex        lock;
    std::atomic<bool> workDone{false};
    std::atomic<bool> workOk{false};
    std::atomic<int64_t> dlNow{0}, dlTotal{0};
    std::string       workError;
    bool              relaunch = false;
    bool              asked = false;
    bool              askedPack = false;
    int               job = 0;         // what ST_ASK / ST_DOWNLOAD are about: 0 the game, 1 the Reforged pack
    std::string       packServer;      // REFORGED.txt on the server ("" = none / not reached)
    int               musicClosed = 0; // menu track closed for the install (put back if it fails)

    std::string Trim(const std::string &s)
    {
        size_t a = s.find_first_not_of(" \t\r\n");
        size_t b = s.find_last_not_of(" \t\r\n");
        return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
    }

    bool SameVersion(const std::string &a, const std::string &b)
    {
        return _stricmp(a.c_str(), b.c_str()) == 0;
    }

    void Join()
    {
        if ( worker.joinable() )
            worker.join();
    }

    size_t ToString(char *p, size_t sz, size_t n, void *ud)
    {
        std::string *s = (std::string *)ud;
        if ( s->size() < 256 )
            s->append(p, sz * n);
        return sz * n;
    }

    size_t ToFile(char *p, size_t sz, size_t n, void *ud)
    {
        return fwrite(p, sz, n, (FILE *)ud) * sz;
    }

    int OnProgress(void *, curl_off_t total, curl_off_t now, curl_off_t, curl_off_t)
    {
        dlTotal = total;
        dlNow = now;
        return 0;
    }

    CURL *NewCurl(const std::string &url)
    {
        CURL *c = curl_easy_init();
        if ( !c )
            return NULL;
        curl_easy_setopt(c, CURLOPT_URL, url.c_str());
        curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
        curl_easy_setopt(c, CURLOPT_FAILONERROR, 1L);
        curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 10L);
        curl_easy_setopt(c, CURLOPT_LOW_SPEED_LIMIT, 1L);   // stalled for 30 s -> give up
        curl_easy_setopt(c, CURLOPT_LOW_SPEED_TIME, 30L);
        curl_easy_setopt(c, CURLOPT_SSL_OPTIONS, (long)CURLSSLOPT_NATIVE_CA); // Windows certificates
        curl_easy_setopt(c, CURLOPT_USERAGENT, "UA_source coop updater");
        return c;
    }

    CURLcode GetSmall(const std::string &name, std::string *body)
    {
        CURL *c = NewCurl(baseUrl + name);
        CURLcode r = CURLE_FAILED_INIT;
        if ( c )
        {
            curl_easy_setopt(c, CURLOPT_TIMEOUT, 15L);
            curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, ToString);
            curl_easy_setopt(c, CURLOPT_WRITEDATA, body);
            r = curl_easy_perform(c);
            curl_easy_cleanup(c);
        }
        return r;
    }

    void CheckWork()
    {
        std::string body, pack;
        CURLcode r = GetSmall("version.txt", &body);
        CURLcode rp = (r == CURLE_OK) ? GetSmall(PACK_TXT, &pack) : r;

        std::lock_guard<std::mutex> g(lock);
        if ( r == CURLE_OK )
            serverVer = Trim(body);
        if ( rp == CURLE_OK && Trim(pack).find(' ') != std::string::npos )
            packServer = Trim(pack);
        log_netlog("UPDATE: server version '%s' (%s), mine '%s'; Reforged pack '%s'\n", serverVer.c_str(),
                   r == CURLE_OK ? "ok" : curl_easy_strerror(r), UA_COOP_VERSION, packServer.c_str());
        workDone = true;
    }

    std::string ReadLine(const std::string &path)
    {
        FILE *f = fopen(path.c_str(), "r");
        char line[1024] = "";
        if ( f )
        {
            if ( !fgets(line, sizeof(line), f) )
                line[0] = 0;
            fclose(f);
        }
        return Trim(line);
    }

    // "<md5> <bytes>" -> "2.1 MB"
    std::string PackSize()
    {
        double mb = atof(packServer.substr(packServer.find(' ') + 1).c_str()) / 1048576.0;
        return fmt::sprintf("%.1f MB", mb);
    }

    // the game's zip, or the Reforged pack (to DATA\REFORGED.pak.tmp: put in place by the main thread)
    std::string DownloadTarget() { return job == 1 ? At(PACK_DISK) + ".tmp" : At(ZIP_FILE); }

    void DownloadWork()
    {
        const std::string target = DownloadTarget();
        FILE *f = fopen(target.c_str(), "wb");
        CURLcode r = CURLE_FAILED_INIT;
        if ( f )
        {
            CURL *c = NewCurl(baseUrl + (job == 1 ? PACK_NAME : ZIP_NAME));
            if ( c )
            {
                curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, ToFile);
                curl_easy_setopt(c, CURLOPT_WRITEDATA, f);
                curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
                curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, OnProgress);
                r = curl_easy_perform(c);
                curl_easy_cleanup(c);
            }
            fclose(f);
        }

        std::lock_guard<std::mutex> g(lock);
        workOk = (r == CURLE_OK);
        if ( !workOk )
        {
            workError = f ? curl_easy_strerror(r) : "can't write " + target;
            DeleteFileA(target.c_str());
        }
        log_netlog("UPDATE: download of %s %s\n", job == 1 ? PACK_NAME : ZIP_NAME, workOk ? "ok" : workError.c_str());
        workDone = true;
    }

    void RemoveTree(const std::string &dir)
    {
        WIN32_FIND_DATAA fd;
        HANDLE h = FindFirstFileA((dir + "\\*").c_str(), &fd);
        if ( h != INVALID_HANDLE_VALUE )
        {
            do
            {
                std::string n = fd.cFileName;
                if ( n == "." || n == ".." )
                    continue;
                std::string p = dir + "\\" + n;
                if ( fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY )
                    RemoveTree(p);
                else
                {
                    SetFileAttributesA(p.c_str(), FILE_ATTRIBUTE_NORMAL);
                    DeleteFileA(p.c_str());
                }
            } while ( FindNextFileA(h, &fd) );
            FindClose(h);
        }
        RemoveDirectoryA(dir.c_str());
    }

    void ListFiles(const std::string &root, const std::string &rel, std::vector<std::string> *out)
    {
        WIN32_FIND_DATAA fd;
        std::string dir = rel.empty() ? root : root + "\\" + rel;
        HANDLE h = FindFirstFileA((dir + "\\*").c_str(), &fd);
        if ( h == INVALID_HANDLE_VALUE )
            return;
        do
        {
            std::string n = fd.cFileName;
            if ( n == "." || n == ".." )
                continue;
            std::string r = rel.empty() ? n : rel + "\\" + n;
            if ( fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY )
                ListFiles(root, r, out);
            else
                out->push_back(r);
        } while ( FindNextFileA(h, &fd) );
        FindClose(h);
    }

    // Never touched by an update: the player's settings, profiles and logs
    bool Keep(const std::string &rel)
    {
        if ( !base.empty() ) // the mod's own copies of the game's folders (main.cpp SeedModFolders)
            for ( const char *d : {"Ghorsave\\", "Taersave\\", "Ghor_env\\", "Taer_env\\"} )
                if ( _strnicmp(rel.c_str(), d, strlen(d)) == 0 )
                    return true;
        return _stricmp(rel.c_str(), "NUCLEUS.INI") == 0 || _stricmp(rel.c_str(), URL_FILE) == 0
            || _stricmp(rel.c_str(), PACK_DISK) == 0 || _stricmp(rel.c_str(), PACK_DISK_TXT) == 0
            || _strnicmp(rel.c_str(), "SAVE\\", 5) == 0 || _strnicmp(rel.c_str(), "ENV\\", 4) == 0;
    }

    // 08-11: removed_files.txt (borrar.txt before 27-11; made by our packaging script) lists what earlier
    // versions had and this one no longer uses
    // (PNG turned into WebP, DATA\HDUI turned into HDUI.pak). Relative paths only, never what Keep()
    // protects; a file in use is renamed to .old and goes with the others on the next start.
    void RemoveDropped()
    {
        FILE *f = fopen(At("removed_files.txt").c_str(), "r");
        if ( !f )
            f = fopen(At("borrar.txt").c_str(), "r");
        if ( !f )
            return;
        char line[1024];
        int removed = 0;
        std::vector<std::string> dirs;
        FILE *old = NULL;
        while ( fgets(line, sizeof(line), f) )
        {
            std::string rel = Trim(line);
            for ( char &c : rel )
                if ( c == '/' )
                    c = '\\';
            if ( rel.empty() || rel.find("..") != std::string::npos || rel.find(':') != std::string::npos || rel[0] == '\\' || Keep(rel) )
                continue;
            // its folder and every folder above it (res\coop\tiles\FONTS, res\coop\tiles, res\coop), also
            // when the file is already gone: a folder left empty before goes too
            for ( size_t sl = rel.find_last_of('\\'); sl != std::string::npos && sl > 0; sl = rel.find_last_of('\\', sl - 1) )
                dirs.push_back(rel.substr(0, sl));
            const std::string disk = At(rel);
            if ( GetFileAttributesA(disk.c_str()) == INVALID_FILE_ATTRIBUTES )
                continue;
            if ( DeleteFileA(disk.c_str()) )
                removed++;
            else if ( MoveFileExA(disk.c_str(), (disk + ".old").c_str(), MOVEFILE_REPLACE_EXISTING) )
            {
                if ( !old )
                    old = fopen(At(OLD_LIST).c_str(), "a");
                if ( old )
                    fprintf(old, "%s.old\n", disk.c_str());
            }
        }
        fclose(f);
        if ( old )
            fclose(old);
        // folders left empty (DATA\HDUI): deepest first; RemoveDirectory fails on one that is not empty
        std::sort(dirs.begin(), dirs.end());
        dirs.erase(std::unique(dirs.begin(), dirs.end()), dirs.end());
        std::stable_sort(dirs.begin(), dirs.end(), [](const std::string &a, const std::string &b) { return a.size() > b.size(); });
        for ( const std::string &d : dirs )
            RemoveDirectoryA(At(d).c_str());
        log_netlog("UPDATE: %d files no longer used removed\n", removed);
    }

    void MakeParents(const std::string &rel)
    {
        for ( size_t i = rel.find('\\'); i != std::string::npos; i = rel.find('\\', i + 1) )
            CreateDirectoryA(rel.substr(0, i).c_str(), NULL);
    }

    bool Untar(std::string *err)
    {
        char sysDir[MAX_PATH];
        GetSystemDirectoryA(sysDir, MAX_PATH);
        std::string cmd = fmt::sprintf("\"%s\\tar.exe\" -xf ..\\%s", sysDir, ZIP_FILE);

        STARTUPINFOA si;
        PROCESS_INFORMATION pi;
        memset(&si, 0, sizeof(si));
        si.cb = sizeof(si);
        std::vector<char> buf(cmd.begin(), cmd.end());
        buf.push_back(0);

        if ( !CreateProcessA(NULL, buf.data(), NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, At(TMP_DIR).c_str(), &si, &pi) )
        {
            *err = "can't run tar.exe";
            return false;
        }
        WaitForSingleObject(pi.hProcess, 120000);
        DWORD code = 1;
        GetExitCodeProcess(pi.hProcess, &code);
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
        if ( code != 0 )
        {
            *err = "can't unpack the update";
            return false;
        }
        return true;
    }

    void InstallWork()
    {
        std::string err;
        bool ok = false;

        RemoveTree(At(TMP_DIR));
        CreateDirectoryA(At(TMP_DIR).c_str(), NULL);

        if ( Untar(&err) )
        {
            std::vector<std::string> files;
            ListFiles(At(TMP_DIR), "", &files);

            // In use files (the running exe, its DLLs) can't be overwritten but can be
            // renamed: the old one goes to .old and is deleted on the next start.
            std::vector<std::pair<std::string, std::string>> done; // dest, old copy ("" = was new)
            ok = !files.empty();
            if ( !ok )
                err = "the update is empty";

            for ( const std::string &rel : files )
            {
                if ( Keep(rel) )
                    continue;

                std::string src = At(TMP_DIR) + "\\" + rel;
                const std::string dst = At(rel);
                std::string old;
                MakeParents(dst);

                if ( GetFileAttributesA(dst.c_str()) != INVALID_FILE_ATTRIBUTES )
                {
                    old = dst + ".old";
                    DeleteFileA(old.c_str());
                    if ( !MoveFileExA(dst.c_str(), old.c_str(), MOVEFILE_REPLACE_EXISTING) )
                    {
                        err = "can't replace " + rel;
                        ok = false;
                        break;
                    }
                }

                if ( !MoveFileExA(src.c_str(), dst.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED) )
                {
                    if ( !old.empty() )
                        MoveFileExA(old.c_str(), dst.c_str(), MOVEFILE_REPLACE_EXISTING);
                    err = "can't write " + rel;
                    ok = false;
                    break;
                }
                done.push_back({dst, old});
            }

            if ( !ok )
            {
                // Put back what was already replaced: the game stays as it was
                for ( auto it = done.rbegin(); it != done.rend(); ++it )
                {
                    DeleteFileA(it->first.c_str());
                    if ( !it->second.empty() )
                        MoveFileExA(it->second.c_str(), it->first.c_str(), MOVEFILE_REPLACE_EXISTING);
                }
            }
            else
            {
                FILE *f = fopen(At(OLD_LIST).c_str(), "a");
                if ( f )
                {
                    for ( auto &d : done )
                        if ( !d.second.empty() )
                            fprintf(f, "%s\n", d.second.c_str());
                    fclose(f);
                }
                RemoveDropped();
            }
            log_netlog("UPDATE: install %s (%d files)\n", ok ? "ok" : err.c_str(), (int)done.size());
        }

        RemoveTree(At(TMP_DIR));
        DeleteFileA(At(ZIP_FILE).c_str());

        std::lock_guard<std::mutex> g(lock);
        workOk = ok;
        workError = err;
        workDone = true;
    }

    Gui::UAMessageBox *Box(UserData *usr)
    {
        return usr->_menuMsgBox ? usr->_menuMsgBox->GetMsgBox() : NULL;
    }

    void ShowBox(UserData *usr, const std::string &l1, const std::string &l2, bool okOnly, bool noButtons, float progress)
    {
        Gui::UAMessageBox *bx = Box(usr);
        if ( !bx )
            return;
        usr->ShowMenuMsgBox(0, l1, l2, okOnly);
        bx->Progress = progress;
        bx->SetNoButtons(noButtons);
    }

    void Ask(UserData *usr, const std::string &l1)
    {
        asked = true;
        job = 0;
        state = ST_ASK;
        ShowBox(usr, l1, fmt::sprintf("Update to version %s now? The game restarts.", ShortVersion(serverVer)), false, false, -1.0);
    }

    void AskPackBox(UserData *usr, const std::string &l1)
    {
        askedPack = true;
        job = 1;
        state = ST_ASK;
        ShowBox(usr, l1, fmt::sprintf("Download it now (%s)? The game restarts.", PackSize()), false, false, -1.0);
    }

    // a pack downloaded by the game whose REFORGED.txt differs from the server's
    bool PackOutdated()
    {
        if ( packServer.empty() || GetFileAttributesA(At(PACK_DISK).c_str()) == INVALID_FILE_ATTRIBUTES )
            return false;
        std::string mine = ReadLine(At(PACK_DISK_TXT));
        return !mine.empty() && mine != packServer; // no REFORGED.txt: put there by hand or by deploy.sh
    }

    // the downloaded pack in place (it is only opened while reading a picture), then Reforged and restart
    bool PackInstall(std::string *err)
    {
        const std::string dst = At(PACK_DISK);
        CreateDirectoryA(At("DATA").c_str(), NULL);
        if ( !MoveFileExA((dst + ".tmp").c_str(), dst.c_str(), MOVEFILE_REPLACE_EXISTING) )
        {
            DeleteFileA((dst + ".tmp").c_str());
            *err = "can't write " + std::string(PACK_DISK);
            return false;
        }
        FILE *f = fopen(At(PACK_DISK_TXT).c_str(), "w");
        if ( f )
        {
            fprintf(f, "%s\n", packServer.c_str());
            fclose(f);
        }
        GFX::Engine.SetStyle(2);
        log_netlog("UPDATE: Reforged pack %s installed\n", packServer.c_str());
        return true;
    }

    void Fail(UserData *usr, const std::string &why)
    {
        state = ST_IDLE;
        ShowBox(usr, "Update failed: " + why, "Try again later or ask for the zip.", true, false, -1.0);
    }
}

std::string ShortVersion(const std::string &v)
{
    size_t g = v.rfind("-g");
    if ( g == std::string::npos || g == 0 )
        return v;
    size_t d = v.rfind('-', g - 1);
    if ( d == std::string::npos || d + 1 >= g )
        return v;
    std::string n = v.substr(d + 1, g - d - 1);
    for ( char c : n )
        if ( c < '0' || c > '9' )
            return v;
    // what follows the commit is the branch ("-coop4"; "-M" = uncommitted changes, not shown): "281 coop4"
    size_t b = v.find('-', g + 2);
    while ( b != std::string::npos )
    {
        size_t e = v.find('-', b + 1);
        std::string part = v.substr(b + 1, e == std::string::npos ? std::string::npos : e - b - 1);
        if ( !part.empty() && part != "M" )
            n += " " + part;
        b = e;
    }
    return n;
}

void Init()
{
    // As an OpenUA mod (-mod, main.cpp StartAsInstalledMod) the folder is the game's: everything happens
    // inside mods\<name>\, and only with mods\<name>\update_url.txt (our own copies; the public zip
    // has none: no updater at all, and nothing here deletes or replaces a file)
    {
        std::vector<std::string> &cmdl = System::GetCmdLineArray();
        int32_t m = System::FindCmdLineArg("-mod");
        if ( m >= 0 )
        {
            if ( m + 1 >= (int32_t)cmdl.size() )
                return;
            base = "mods\\" + cmdl[m + 1] + "\\";
        }
        // the Spanish name it had before 27-11
        if ( GetFileAttributesA(At(URL_FILE).c_str()) == INVALID_FILE_ATTRIBUTES )
            MoveFileA(At(URL_FILE_OLD).c_str(), At(URL_FILE).c_str());
        if ( m >= 0 )
        {
            if ( GetFileAttributesA(At(URL_FILE).c_str()) == INVALID_FILE_ATTRIBUTES )
            {
                log_netlog("UPDATE: off (running as a mod)\n");
                return;
            }
        }
    }

    // What the last update replaced (the old exe and DLLs were still running). As a mod (our own copies,
    // with update_url.txt) also the game folder's list: the update to the mod layout (our packaging script,
    // transition) was installed there by the old exe, and the exe there now only launches the mod's
    FILE *f = NULL;
    for ( const std::string &list : base.empty() ? std::vector<std::string>{OLD_LIST} : std::vector<std::string>{At(OLD_LIST), OLD_LIST} )
    {
        if ( !(f = fopen(list.c_str(), "r")) )
            continue;
        char line[MAX_PATH + 8];
        while ( fgets(line, sizeof(line), f) )
        {
            std::string p = Trim(line);
            if ( !p.empty() && p.size() > 4 && _stricmp(p.c_str() + p.size() - 4, ".old") == 0 )
                DeleteFileA(p.c_str());
        }
        fclose(f);
        DeleteFileA(list.c_str());
    }

    // removed_files.txt: the exe that installed this version may be an older one that did not know about it
    RemoveDropped();

    // An automatic test (-cooptest or any UA_TEST* in the environment) never looks for updates: the
    // "new version" window stayed in front of a test bot and it never entered the game; if it did update,
    // it relaunched without its test parameters. UA_TESTUPDATE keeps the updater, to test it
    if ( !getenv("UA_TESTUPDATE") )
    {
        bool test = System::FindCmdLineArg("-cooptest") >= 0;
        for (char **e = environ; !test && e && *e; e++)
            test = !strncmp(*e, "UA_TEST", 7);
        if ( test )
        {
            log_netlog("UPDATE: off (automatic test)\n");
            return;
        }
    }

    if ( GetFileAttributesA(At(URL_FILE).c_str()) == INVALID_FILE_ATTRIBUTES )
        return; // dev folders: no updater
    baseUrl = ReadLine(At(URL_FILE));
    if ( baseUrl.empty() )
        return;
    // 08-12: our copies' channel on Ivan's server (".../mod/") is retired: from now on the GitHub Releases, like
    // everybody else's (his test channels, ".../pruebas/" and the like, stay)
    if ( !base.empty() && baseUrl.size() > 5 && baseUrl.compare(baseUrl.size() - 5, 5, "/mod/") == 0
         && baseUrl.find("github.com") == std::string::npos )
    {
        log_netlog("UPDATE: channel %s retired, now the GitHub Releases\n", baseUrl.c_str());
        baseUrl = GITHUB_URL;
        if ( (f = fopen(At(URL_FILE).c_str(), "w")) )
        {
            fprintf(f, "%s\n", baseUrl.c_str());
            fclose(f);
        }
    }
    // The file may hold the folder or the zip's own address
    if ( baseUrl.size() > 4 && _stricmp(baseUrl.c_str() + baseUrl.size() - 4, ".zip") == 0 )
        baseUrl.resize(baseUrl.rfind('/') + 1);
    if ( baseUrl.back() != '/' )
        baseUrl += '/';

    curl_global_init(CURL_GLOBAL_DEFAULT);
    state = ST_CHECKING;
    workDone = false;
    worker = std::thread(CheckWork);
}

bool PackOffered()
{
    return state != ST_OFF && state != ST_CHECKING && !packServer.empty() && !base.empty();
}

bool AskPack(UserData *usr)
{
    if ( !PackOffered() || state != ST_IDLE || !Box(usr) )
        return false;
    AskPackBox(usr, "Style Reforged needs the UA Reforged pack");
    return true;
}

bool Busy()
{
    return state == ST_ASK || state == ST_DOWNLOAD || state == ST_INSTALL || state == ST_DONE;
}

bool Offer(UserData *usr, const std::string &line1)
{
    if ( state != ST_IDLE || serverVer.empty() || SameVersion(serverVer, UA_COOP_VERSION) )
        return false;
    Ask(usr, line1);
    return true;
}

void Frame(UserData *usr)
{
    Gui::UAMessageBox *bx = Box(usr);
    if ( state == ST_OFF || !bx )
        return;

    switch ( state )
    {
    case ST_CHECKING:
        if ( workDone )
        {
            Join();
            state = ST_IDLE;
        }
        break;

    case ST_IDLE:
        // Offer it once, on the main menu
        if ( !asked && !serverVer.empty() && !SameVersion(serverVer, UA_COOP_VERSION) && usr->EnvMode == ENVMODE_TITLE
             && !usr->_menuMsgBox->IsEnabled() )
            Ask(usr, fmt::sprintf("New version %s available (you have %s)", ShortVersion(serverVer), ShortVersion(UA_COOP_VERSION)));
        else if ( !askedPack && usr->EnvMode == ENVMODE_TITLE && !usr->_menuMsgBox->IsEnabled() && PackOutdated() )
            AskPackBox(usr, "A new UA Reforged pack is available");
        // UA_TESTUPDATE=pack: as if Style -> Reforged had been chosen without the pack (and says yes by itself)
        else if ( !askedPack && usr->EnvMode == ENVMODE_TITLE && !usr->_menuMsgBox->IsEnabled() && getenv("UA_TESTUPDATE")
                  && !strcmp(getenv("UA_TESTUPDATE"), "pack") && !GFX::GFXEngine::ReforgedPack() && PackOffered() )
            AskPackBox(usr, "Style Reforged needs the UA Reforged pack");
        break;

    case ST_ASK:
        // UA_TESTUPDATE=auto: says yes by itself (test of the install without clicks)
        if ( bx->Result == 1 || (getenv("UA_TESTUPDATE") && (!strcmp(getenv("UA_TESTUPDATE"), "auto") || !strcmp(getenv("UA_TESTUPDATE"), "pack"))) )
        {
            state = ST_DOWNLOAD;
            workDone = false;
            dlNow = 0;
            dlTotal = 0;
            ShowBox(usr, job == 1 ? "Downloading the UA Reforged pack..." : "Downloading the update...", "", true, true, 0.0);
            worker = std::thread(DownloadWork);
        }
        else if ( bx->Result != 0 )
            state = ST_IDLE;
        break;

    case ST_DOWNLOAD:
        if ( workDone )
        {
            Join();
            std::string err;
            if ( workOk && job == 1 )
            {
                if ( PackInstall(&err) )
                {
                    state = ST_DONE;
                    relaunch = true;
                    bx->SetTexts("UA Reforged pack installed. Restarting...", "");
                    usr->envAction.action = EnvAction::ACTION_QUIT;
                }
                else
                    Fail(usr, err);
            }
            else if ( workOk )
            {
                state = ST_INSTALL;
                workDone = false;
                bx->SetTexts("Installing the update...", "");
                bx->Progress = 1.0;
                musicClosed = SFXEngine::SFXe.CloseMusicFile(); // music\*.ogg can't be replaced while open
                worker = std::thread(InstallWork);
            }
            else
                Fail(usr, workError);
        }
        else
        {
            int64_t now = dlNow, total = dlTotal;
            bx->Progress = total > 0 ? (float)now / (float)total : 0.0;
            bx->SetTexts(job == 1 ? "Downloading the UA Reforged pack..." : "Downloading the update...",
                         total > 0 ? fmt::sprintf("%.1f / %.1f MB", now / 1048576.0, total / 1048576.0)
                                   : fmt::sprintf("%.1f MB", now / 1048576.0));
        }
        break;

    case ST_INSTALL:
        if ( workDone )
        {
            Join();
            if ( workOk )
            {
                state = ST_DONE;
                relaunch = true;
                bx->SetTexts("Updated. Restarting...", "");
                usr->envAction.action = EnvAction::ACTION_QUIT;
            }
            else
            {
                SFXEngine::SFXe.ReopenMusicFile(musicClosed);
                Fail(usr, workError);
            }
        }
        break;

    case ST_DONE:
        usr->envAction.action = EnvAction::ACTION_QUIT;
        break;

    default:
        break;
    }
}

void RelaunchIfPending()
{
    Join();
    if ( !relaunch )
        return;

    char exe[MAX_PATH];
    GetModuleFileNameA(NULL, exe, MAX_PATH);

    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof(si));
    si.cb = sizeof(si);
    std::string cmd = fmt::sprintf("\"%s\"", exe);
    std::vector<char> buf(cmd.begin(), cmd.end());
    buf.push_back(0);
    if ( CreateProcessA(NULL, buf.data(), NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi) )
    {
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
    }
}

}

#else // not Windows: no updater

namespace CoopUpdate
{
void Init() {}
void Frame(UserData *) {}
bool Offer(UserData *, const std::string &) { return false; }
bool PackOffered() { return false; }
bool AskPack(UserData *) { return false; }
bool Busy() { return false; }
void RelaunchIfPending() {}
std::string ShortVersion(const std::string &v) { return v; }
}

#endif

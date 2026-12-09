#include "coopupdate.h"

// 09-12: Windows and Linux. Paths are kept with '\' (as in removed_files.txt and Keep()); on Linux every file
// call goes through Disk(), which turns them into '/'

#ifdef _WIN32
#include <windows.h>
#else
#include <dirent.h>
#include <limits.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#define _stricmp strcasecmp
#define _strnicmp strncasecmp
extern char **environ;
#endif
#include <curl/curl.h>

#include <atomic>
#include <cstdio>
#include <cstring>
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
    const char *TMP_DIR   = "update_tmp";
#ifdef _WIN32
    const char *ZIP_FILE  = "update.zip";
    const char *ZIP_NAME  = "UA_coop_update.zip";
    const char *VER_NAME  = "version.txt";
#else
    // Linux: its own files in the Release (a .tar.gz, unpacked with the system's tar; the Linux build can come
    // later than Windows': a Release without them offers nothing)
    const char *ZIP_FILE  = "update.tar.gz";
    const char *ZIP_NAME  = "UA_coop_update-linux.tar.gz";
    const char *VER_NAME  = "version-linux.txt";
#endif
    // 09-12: written before an install replaces any file and deleted once it is done or undone: still there at
    // the next start = the install was cut off (power, killed): the update is offered again even if the exe is
    // already the new one
    const char *INSTALL_MARK = "update_installing.txt";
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

    // ---- files, the same on both systems ----
#ifdef _WIN32
    const std::string &Disk(const std::string &p) { return p; }
    bool Exists(const std::string &p) { return GetFileAttributesA(p.c_str()) != INVALID_FILE_ATTRIBUTES; }
    bool Remove(const std::string &p) { return DeleteFileA(p.c_str()) != 0; }
    bool MoveOver(const std::string &a, const std::string &b)
    {
        return MoveFileExA(a.c_str(), b.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED) != 0;
    }
    void MkDir(const std::string &p) { CreateDirectoryA(p.c_str(), NULL); }
    void RmDir(const std::string &p) { RemoveDirectoryA(p.c_str()); }
    long long Size(const std::string &p)
    {
        WIN32_FILE_ATTRIBUTE_DATA fa;
        if ( !GetFileAttributesExA(p.c_str(), GetFileExInfoStandard, &fa) )
            return -1;
        return ((long long)fa.nFileSizeHigh << 32) | fa.nFileSizeLow;
    }
    // fn(name, is a folder) for what is in dir
    template <class F> void ForEach(const std::string &dir, F fn)
    {
        WIN32_FIND_DATAA fd;
        HANDLE h = FindFirstFileA((dir + "\\*").c_str(), &fd);
        if ( h == INVALID_HANDLE_VALUE )
            return;
        do
        {
            std::string n = fd.cFileName;
            if ( n != "." && n != ".." )
                fn(n, (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0);
        } while ( FindNextFileA(h, &fd) );
        FindClose(h);
    }
#else
    std::string Disk(const std::string &p)
    {
        std::string d = p;
        for ( char &c : d )
            if ( c == '\\' )
                c = '/';
        return d;
    }
    bool Exists(const std::string &p) { struct stat st; return stat(Disk(p).c_str(), &st) == 0; }
    bool Remove(const std::string &p) { return unlink(Disk(p).c_str()) == 0; }
    // rename() replaces the target, also a running program or library (it keeps the old file until it ends)
    bool MoveOver(const std::string &a, const std::string &b) { return rename(Disk(a).c_str(), Disk(b).c_str()) == 0; }
    void MkDir(const std::string &p) { mkdir(Disk(p).c_str(), 0755); }
    void RmDir(const std::string &p) { rmdir(Disk(p).c_str()); }
    long long Size(const std::string &p) { struct stat st; return stat(Disk(p).c_str(), &st) == 0 ? (long long)st.st_size : -1; }
    template <class F> void ForEach(const std::string &dir, F fn)
    {
        const std::string d = Disk(dir);
        DIR *h = opendir(d.c_str());
        if ( !h )
            return;
        while ( struct dirent *e = readdir(h) )
        {
            std::string n = e->d_name;
            if ( n == "." || n == ".." )
                continue;
            struct stat st;
            fn(n, stat((d + "/" + n).c_str(), &st) == 0 && S_ISDIR(st.st_mode));
        }
        closedir(h);
    }
#endif
    FILE *Open(const std::string &p, const char *mode) { return fopen(Disk(p).c_str(), mode); }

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
    bool              interrupted = false; // INSTALL_MARK found on start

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
#ifdef _WIN32
        curl_easy_setopt(c, CURLOPT_SSL_OPTIONS, (long)CURLSSLOPT_NATIVE_CA); // Windows certificates
#else
        // the bundled libcurl (Ubuntu 22.04) looks for /etc/ssl/certs/ca-certificates.crt: other distributions
        // keep the certificates elsewhere
        for ( const char *ca : {"/etc/ssl/certs/ca-certificates.crt", "/etc/pki/tls/certs/ca-bundle.crt",
                                "/etc/ssl/ca-bundle.pem", "/etc/ssl/cert.pem"} )
        {
            struct stat st;
            if ( stat(ca, &st) == 0 )
            {
                curl_easy_setopt(c, CURLOPT_CAINFO, ca);
                break;
            }
        }
#endif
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
        CURLcode r = GetSmall(VER_NAME, &body);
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
        FILE *f = Open(path, "r");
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

    // 09-12: md5 of a file in lower-case hex ("" if it can't be read), with the Windows crypto API / md5sum
#ifndef _WIN32
    std::string FileMd5(const std::string &path)
    {
        std::string out;
        // relative path made by us (no quotes in it)
        FILE *p = popen(("md5sum '" + Disk(path) + "' 2>/dev/null").c_str(), "r");
        if ( !p )
            return out;
        char buf[64] = "";
        if ( fgets(buf, sizeof(buf), p) )
            out.assign(buf, strnlen(buf, 32));
        if ( pclose(p) != 0 || out.size() != 32 )
            out.clear();
        return out;
    }
#else
    std::string FileMd5(const std::string &path)
    {
        std::string out;
        HCRYPTPROV prov = 0;
        HCRYPTHASH hash = 0;
        FILE *f = fopen(path.c_str(), "rb");
        if ( f && CryptAcquireContextA(&prov, NULL, NULL, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT)
             && CryptCreateHash(prov, CALG_MD5, 0, 0, &hash) )
        {
            std::vector<BYTE> buf(1 << 20);
            size_t n;
            bool ok = true;
            while ( ok && (n = fread(buf.data(), 1, buf.size(), f)) > 0 )
                ok = CryptHashData(hash, buf.data(), (DWORD)n, 0);
            BYTE md[16];
            DWORD len = sizeof(md);
            if ( ok && !ferror(f) && CryptGetHashParam(hash, HP_HASHVAL, md, &len, 0) && len == 16 )
                for ( BYTE b : md )
                    out += fmt::sprintf("%02x", b);
        }
        if ( hash )
            CryptDestroyHash(hash);
        if ( prov )
            CryptReleaseContext(prov, 0);
        if ( f )
            fclose(f);
        return out;
    }
#endif

    // 09-12: the downloaded pack is the one REFORGED.txt describes ("<md5> <bytes>"); "" = yes
    std::string PackCheck(const std::string &path, const std::string &desc)
    {
        const size_t sp = desc.find(' ');
        if ( sp == std::string::npos )
            return std::string(); // nothing to check against
        const std::string md5 = Trim(desc.substr(0, sp));
        const long long bytes = atoll(desc.substr(sp + 1).c_str());
        const long long have = Size(path);
        if ( have < 0 )
            return "the download is missing";
        if ( bytes > 0 && have != bytes )
            return fmt::sprintf("the download is incomplete (%lld of %lld bytes)", have, bytes);
        const std::string got = FileMd5(path);
        if ( got.empty() )
            return "can't read the download";
        if ( _stricmp(got.c_str(), md5.c_str()) != 0 )
            return "the download is damaged (md5 " + got + ")";
        return std::string();
    }

    void DownloadWork()
    {
        const std::string target = DownloadTarget();
        FILE *f = Open(target, "wb");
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

        // the pack: exactly the one REFORGED.txt describes (size and md5; ~2 s for 700 MB), else it is not used
        std::string bad;
        if ( r == CURLE_OK && job == 1 )
            bad = PackCheck(target, packServer);

        std::lock_guard<std::mutex> g(lock);
        workOk = (r == CURLE_OK && bad.empty());
        if ( !workOk )
        {
            // the detail goes to the log; the box gets a few words (09-12: the long text went out of it)
            const std::string detail = !bad.empty() ? bad : f ? std::string(curl_easy_strerror(r)) : "can't write " + target;
            log_netlog("UPDATE: download of %s failed: %s\n", job == 1 ? PACK_NAME : ZIP_NAME, detail.c_str());
            if ( !bad.empty() )
                workError = bad.compare(0, 26, "the download is incomplete") == 0 ? "incomplete file" : "damaged file";
            else if ( !f )
                workError = "can't write the file";
            else if ( r == CURLE_OPERATION_TIMEDOUT || r == CURLE_PARTIAL_FILE || r == CURLE_RECV_ERROR )
                workError = "connection lost";
            else if ( r == CURLE_COULDNT_RESOLVE_HOST || r == CURLE_COULDNT_CONNECT )
                workError = "no connection";
            else if ( r == CURLE_HTTP_RETURNED_ERROR )
                workError = "not on the server";
            else
                workError = "network error";
            Remove(target);
        }
        else
            log_netlog("UPDATE: download of %s ok\n", job == 1 ? PACK_NAME : ZIP_NAME);
        workDone = true;
    }

    void RemoveTree(const std::string &dir)
    {
        ForEach(dir, [&](const std::string &n, bool isDir)
        {
            const std::string p = dir + "\\" + n;
            if ( isDir )
                RemoveTree(p);
            else
            {
#ifdef _WIN32
                SetFileAttributesA(p.c_str(), FILE_ATTRIBUTE_NORMAL);
#endif
                Remove(p);
            }
        });
        RmDir(dir);
    }

    void ListFiles(const std::string &root, const std::string &rel, std::vector<std::string> *out)
    {
        std::string dir = rel.empty() ? root : root + "\\" + rel;
        ForEach(dir, [&](const std::string &n, bool isDir)
        {
            std::string r = rel.empty() ? n : rel + "\\" + n;
            if ( isDir )
                ListFiles(root, r, out);
            else
                out->push_back(r);
        });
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
        FILE *f = Open(At("removed_files.txt"), "r");
        if ( !f )
            f = Open(At("borrar.txt"), "r");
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
            if ( !Exists(disk) )
                continue;
            if ( Remove(disk) )
                removed++;
            else if ( MoveOver(disk, disk + ".old") )
            {
                if ( !old )
                    old = Open(At(OLD_LIST), "a");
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
            RmDir(At(d));
        log_netlog("UPDATE: %d files no longer used removed\n", removed);
    }

    void MakeParents(const std::string &rel)
    {
        for ( size_t i = rel.find('\\'); i != std::string::npos; i = rel.find('\\', i + 1) )
            MkDir(rel.substr(0, i));
    }

#ifdef _WIN32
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
#else
    // the system's tar, in update_tmp (relative paths of ours: no quotes in them)
    bool Untar(std::string *err)
    {
        const std::string cmd = "cd '" + Disk(At(TMP_DIR)) + "' && tar -xzf '../" + ZIP_FILE + "' 2>/dev/null";
        const int r = system(cmd.c_str());
        if ( r == -1 )
        {
            *err = "can't run tar";
            return false;
        }
        if ( !WIFEXITED(r) || WEXITSTATUS(r) != 0 )
        {
            *err = "can't unpack the update";
            return false;
        }
        return true;
    }
#endif

    void InstallWork()
    {
        std::string err;
        bool ok = false;

        RemoveTree(At(TMP_DIR));
        MkDir(At(TMP_DIR));

        if ( Untar(&err) )
        {
            std::vector<std::string> files;
            ListFiles(At(TMP_DIR), "", &files);
            // 09-12: the exes and VERSION.txt last: if the install is cut off, the exe left is most likely still
            // the old one, which offers the update again (INSTALL_MARK covers the rest)
            std::stable_partition(files.begin(), files.end(), [](const std::string &r)
            {
                const bool exe = (r.size() > 4 && _stricmp(r.c_str() + r.size() - 4, ".exe") == 0) || r == "UA_coop"; // Linux
                return !exe && _stricmp(r.c_str(), "VERSION.txt") != 0;
            });
            if ( FILE *m = Open(At(INSTALL_MARK), "w") )
            {
                fprintf(m, "%s\n", serverVer.c_str());
                fclose(m);
            }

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

                if ( Exists(dst) )
                {
                    old = dst + ".old";
                    Remove(old);
                    if ( !MoveOver(dst, old) )
                    {
                        err = "can't replace " + rel;
                        ok = false;
                        break;
                    }
                }

                if ( !MoveOver(src, dst) )
                {
                    if ( !old.empty() )
                        MoveOver(old, dst);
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
                    Remove(it->first);
                    if ( !it->second.empty() )
                        MoveOver(it->second, it->first);
                }
            }
            else
            {
                FILE *f = Open(At(OLD_LIST), "a");
                if ( f )
                {
                    for ( auto &d : done )
                        if ( !d.second.empty() )
                            fprintf(f, "%s\n", d.second.c_str());
                    fclose(f);
                }
                RemoveDropped();
            }
            // done or undone: the game is in one piece again
            Remove(At(INSTALL_MARK));
            log_netlog("UPDATE: install %s (%d files)\n", ok ? "ok" : err.c_str(), (int)done.size());
        }

        RemoveTree(At(TMP_DIR));
        Remove(At(ZIP_FILE));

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
        if ( packServer.empty() || !Exists(At(PACK_DISK)) )
            return false;
        std::string mine = ReadLine(At(PACK_DISK_TXT));
        return !mine.empty() && mine != packServer; // no REFORGED.txt: put there by hand or by deploy.sh
    }

    // the downloaded pack in place (it is only opened while reading a picture), then Reforged and restart
    bool PackInstall(std::string *err)
    {
        const std::string dst = At(PACK_DISK);
        MkDir(At("DATA"));
        if ( !MoveOver(dst + ".tmp", dst) )
        {
            Remove(dst + ".tmp");
            *err = "can't write " + std::string(PACK_DISK);
            return false;
        }
        FILE *f = Open(At(PACK_DISK_TXT), "w");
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
        // a few words in the box (the install's reasons carry a file name: whole in the log, cut here)
        std::string w = why.size() > 30 ? why.substr(0, 27) + "..." : why;
        ShowBox(usr, (job == 1 ? "Download failed: " : "Update failed: ") + w, "Try again later.", true, false, -1.0);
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
    // 09-12: "v1.0-486-g<commit>" (src/COOP_RELEASE): "1.0.486"; the ones before it ("playable-<date>-473-g..."): "473"
    if ( v.size() > 1 && v[0] == 'v' && v[1] >= '0' && v[1] <= '9' && d > 1 )
        n = v.substr(1, d - 1) + "." + n;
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
        if ( !Exists(At(URL_FILE)) && Exists(At(URL_FILE_OLD)) )
            MoveOver(At(URL_FILE_OLD), At(URL_FILE));
        if ( m >= 0 )
        {
            if ( !Exists(At(URL_FILE)) )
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
        if ( !(f = Open(list, "r")) )
            continue;
        char line[1024];
        while ( fgets(line, sizeof(line), f) )
        {
            std::string p = Trim(line);
            if ( !p.empty() && p.size() > 4 && _stricmp(p.c_str() + p.size() - 4, ".old") == 0 )
                Remove(p);
        }
        fclose(f);
        Remove(list);
    }

    // removed_files.txt: the exe that installed this version may be an older one that did not know about it
    RemoveDropped();

    // 09-12: what a download or an install cut off (game closed or killed, power) left behind: a half
    // downloaded pack (up to ~700 MB), the update's zip and its unpacked files. And an install that did not
    // finish: offered again (Offer / Frame), even if the exe is already the new one
    if ( Remove(At(PACK_DISK) + ".tmp") )
        log_netlog("UPDATE: removed a half downloaded Reforged pack\n");
    Remove(At(ZIP_FILE));
    if ( Exists(At(TMP_DIR)) )
        RemoveTree(At(TMP_DIR));
    if ( Exists(At(INSTALL_MARK)) )
    {
        interrupted = true;
        log_netlog("UPDATE: the last install (%s) was cut off: it is offered again\n", ReadLine(At(INSTALL_MARK)).c_str());
    }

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

    if ( !Exists(At(URL_FILE)) )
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
        if ( (f = Open(At(URL_FILE), "w")) )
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
    if ( state != ST_IDLE || serverVer.empty() || (SameVersion(serverVer, UA_COOP_VERSION) && !interrupted) )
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
        if ( !asked && !serverVer.empty() && (!SameVersion(serverVer, UA_COOP_VERSION) || interrupted) && usr->EnvMode == ENVMODE_TITLE
             && !usr->_menuMsgBox->IsEnabled() )
            Ask(usr, SameVersion(serverVer, UA_COOP_VERSION)
                         ? fmt::sprintf("The last update (%s) did not finish", ShortVersion(serverVer))
                         : fmt::sprintf("New version %s available (you have %s)", ShortVersion(serverVer), ShortVersion(UA_COOP_VERSION)));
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

#ifdef _WIN32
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
#else
    // the new binary has the old one's name (the running one was renamed to .old: the kernel then says
    // "<path>.old" or "<path> (deleted)")
    char exe[PATH_MAX];
    ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
    if ( n <= 0 )
        return;
    std::string path(exe, n);
    for ( const char *tail : {" (deleted)", ".old"} )
        if ( path.size() > strlen(tail) && path.compare(path.size() - strlen(tail), std::string::npos, tail) == 0 )
            path.resize(path.size() - strlen(tail));
    if ( fork() == 0 )
    {
        setsid();
        execl(path.c_str(), path.c_str(), (char *)NULL);
        _exit(127);
    }
#endif
}

}



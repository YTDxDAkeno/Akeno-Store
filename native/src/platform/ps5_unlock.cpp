// Akeno Gaming Hub - asking the homebrew enabler to let this process list /data (PS5).
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Adapted from Dulcamara / SwanStationPS5 (src/platform/ps5_unlock.c, GPL-3.0-or-later,
// github.com/Oliv3rmoon/Dulcamara): a sandboxed PS5 title can open and write files under /data
// but cannot list its folders. etaHEN, LegacyJB and OnionHEN lift that for one process on request:
//  - etaHEN's legacy command server on 127.0.0.1:9028 (HijackerCommand, JAILBREAK_CMD = 5),
//  - a request file {"PID":<pid>} in /download0/etahen_jailbreak or /download0/onionhen_jailbreak.
// Akeno's hub is started from the home screen and can list /data; play mode is a fresh process
// after sceSystemServiceLoadExec and could not (console test 29.11.2026: EasyRPG found no game).
// Asked first thing in main(), single-threaded. A marker file prevents a crash loop: if the
// previous request killed the title, this start skips the request once.
#include "platform/platform.hpp"

#include "platform/elevation/elevation.hpp"

#if defined(__PROSPERO__)
#include <arpa/inet.h>
#include <dirent.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

#include <cstdio>
#include <cstring>

extern "C" int sceKernelUsleep(unsigned microseconds);
// The system's lstat: the title's own lstat() falls back to stat() when refused
// (ps5/runtime/sandbox.c), which would hide exactly what is checked here.
extern "C" int __real_lstat(const char *path, struct stat *st);

namespace akeno::platform
{
namespace
{

constexpr const char *kRequests[] = {"/download0/etahen_jailbreak", "/download0/onionhen_jailbreak"};
constexpr const char *kCrashMarker = "/download0/akeno_unlock_attempt";
// The packaged upstream Lapy one-shot helper (MIT), built for PPSA90410 by ps5/tools/build-lapy-helper.py and
// shipped beside Akeno's other payloads. Absent when the build could not fetch/build it: the route then just
// reports "no helper ELF" and the others still run.
constexpr const char *kLapyHelper = "/app0/assets/payload/lapy.elf";

// Full access as the hub has it: /data can be listed AND examined with lstat(). A process started
// by sceSystemServiceLoadExec could list /data but lstat() answered EPERM (console test
// 29.11.2026: Wine moved its prefix away, EasyRPG crashed), so listing alone is not enough.
bool listable()
{
    DIR *d = opendir("/data");
    if (!d)
        return false;
    closedir(d);
    struct stat st;
    return __real_lstat("/data", &st) == 0 && __real_lstat("/data/akeno", &st) == 0;
}

bool file_exists(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0;
}

bool publish(const char *path, int pid)
{
    char staged[64];
    std::snprintf(staged, sizeof staged, "%s.tmp", path);
    unlink(staged);
    unlink(path);
    const int fd = open(staged, O_WRONLY | O_CREAT | O_EXCL, 0666);
    if (fd < 0)
        return false;
    fchmod(fd, 0666);
    char body[32];
    const int n = std::snprintf(body, sizeof body, "{\"PID\":%d}\n", pid);
    const bool ok = write(fd, body, static_cast<size_t>(n)) == n && fsync(fd) == 0;
    close(fd);
    if (!ok || rename(staged, path) != 0)
    {
        unlink(staged);
        return false;
    }
    return true;
}

// etaHEN's HijackerCommand layout.
struct HijackerCommand
{
    int magic; // 0xDEADBEEF
    int cmd;   // 5: jailbreak a process
    int pid;
    int ret; // -1337 until answered
    char msg1[0x500];
    char msg2[0x500];
};

bool request_over_tcp(int pid)
{
    const int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0)
        return false;
    timeval tv{2, 0};
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
    sockaddr_in a{};
    a.sin_len = sizeof a;
    a.sin_family = AF_INET;
    a.sin_port = htons(9028);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    bool ok = false;
    if (connect(s, reinterpret_cast<sockaddr *>(&a), sizeof a) == 0)
    {
        static HijackerCommand c;
        std::memset(&c, 0, sizeof c);
        c.magic = static_cast<int>(0xDEADBEEF);
        c.cmd = 5;
        c.pid = pid;
        c.ret = -1337;
        if (send(s, &c, sizeof c, 0) == static_cast<ssize_t>(sizeof c))
        {
            size_t got = 0;
            while (got < sizeof c)
            {
                const ssize_t n = recv(s, reinterpret_cast<char *>(&c) + got, sizeof c - got, 0);
                if (n <= 0)
                    break;
                got += static_cast<size_t>(n);
            }
            ok = got >= 16 && (c.ret == 0 || c.ret == -1337);
        }
    }
    close(s);
    return ok;
}

bool wait_listable(int polls)
{
    for (int i = 0; i < polls; ++i)
    {
        sceKernelUsleep(16667);
        if (listable())
            return true;
    }
    return false;
}

} // namespace

std::string ensure_data_listable()
{
    if (listable())
        return "full access (list and lstat)";
    if (file_exists(kCrashMarker))
    {
        unlink(kCrashMarker);
        return "request skipped once: the last request closed Akeno (start again to retry)";
    }
    if (const int marker = open(kCrashMarker, O_WRONLY | O_CREAT | O_TRUNC, 0666); marker >= 0)
    {
        fsync(marker);
        close(marker);
    }
    seteuid(geteuid()); // own credential before the enabler changes it
    const int pid = static_cast<int>(getpid());
    std::string result;
    // Route 1: etaHEN's legacy command server (refused at once when nothing listens, so it costs little to try).
    if (request_over_tcp(pid) && wait_listable(60))
        result = "granted by etaHEN (127.0.0.1:9028)";
    // Route 2: a jailbreak request file for LegacyJB / OnionHEN.
    if (result.empty())
    {
        int published = 0;
        for (const char *path : kRequests)
            published += publish(path, pid) ? 1 : 0;
        if (published > 0 && wait_listable(90))
            result = "granted through the request file";
        for (const char *path : kRequests)
            unlink(path);
    }
    // Route 3: the packaged one-shot Lapy helper streamed to the ELF loader (no command server needed). As with
    // etaHEN's command, only this running process is elevated; nothing on the system is changed.
    if (result.empty())
    {
        const elevation::Status status = elevation::request(elevation::Capability::filesystem, kLapyHelper);
        if (status == elevation::Status::ok && listable())
            result = std::string("granted by the Lapy helper (route ") + elevation::route() + ")";
        else
            result = std::string("no enabler answered (etaHEN, LegacyJB, OnionHEN); Lapy helper: ") +
                     elevation::describe(status);
    }
    unlink(kCrashMarker);
    return result;
}

} // namespace akeno::platform
#endif

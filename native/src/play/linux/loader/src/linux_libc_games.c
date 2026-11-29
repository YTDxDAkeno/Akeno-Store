// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Akeno Gaming Hub contributors
//
// Akeno (new file): the glibc functions that ordinary Linux games import on top of what PokeMMO's client needs. The list
// comes from native/tools/linux-abi-coverage.py over SuperTux 0.6.3, OpenTTD 13.4, Neverball 1.6, SuperTuxKart 1.4 and
// Godot 3.5.2 (Ubuntu 24.04 builds) and the libraries they bundle; see docs/runtimes/linux.md, "ABI-Abdeckung".
//
// Three kinds of entries:
//   - pure functions whose x86-64 calling convention and semantics match on both sides (libm, C-locale string and ctype
//     functions, wide-character functions: wchar_t is 32 bits on Linux and on the PS5's FreeBSD libc): the native ones;
//   - functions that touch the guest's view (files, environment, time, streams, errno): small adapters on the loader;
//   - what a PS5 title cannot do (processes, signals sent to others, shared memory, inotify, mount tables, iconv,
//     interface lists): refused the way Linux refuses them when unavailable (-1 with ENOSYS/EPERM, NULL), so the game
//     takes its own fallback path instead of reaching a trap.
#include "linux_libc_games.h"

#include "linux_abi.h"
#include "linux_directories.h"
#include "linux_files.h"
#include "linux_format.h"
#include "linux_libc_extra.h"
#include "linux_net.h"
#include "linux_process.h"
#include "linux_runtime.h"
#include "linux_semaphore.h"
#include "linux_stdio.h"

#include <math.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <wchar.h>

static int refuse(int error) {
    *linuxAbiErrnoLocation() = error;
    return -1;
}
static void *refuseNull(int error) {
    *linuxAbiErrnoLocation() = error;
    return NULL;
}
static int refuseNosys(void) { return refuse(LINUX_ENOSYS); }
static void *refuseNosysNull(void) { return refuseNull(LINUX_ENOSYS); }
static int refusePerm(void) { return refuse(LINUX_EPERM); }
static int zero(void) { return 0; }
static void nothing(void) {}
__attribute__((noreturn)) static void chkFail(const char *what) {
    char line[96];
    snprintf(line, sizeof(line), "*** %s: buffer overflow detected ***: terminated\n", what);
    linuxStdioFputs(line, *(void **)linuxStdioStderr);
    linuxRuntimeAbort();
}

// ---- libm and pure C functions with the same ABI ----------------------------------------------------------------
static float sinfN(float x) { return sinf(x); }
static void sincosfN(float x, float *s, float *c) {
    *s = sinf(x);
    *c = cosf(x);
}

// ---- strings ------------------------------------------------------------------------------------------------------
static size_t strlcpyA(char *target, const char *source, size_t size) {
    size_t length = strlen(source);
    if (size) {
        size_t copy = length < size - 1 ? length : size - 1;
        memcpy(target, source, copy);
        target[copy] = 0;
    }
    return length;
}
static size_t strlcatA(char *target, const char *source, size_t size) {
    size_t used = strnlen(target, size);
    if (used == size) return size + strlen(source);
    return used + strlcpyA(target + used, source, size - used);
}
// C-locale ctype of our own: the PS5 libc implements these inline over its rune tables (___tolower, __getCurrentRuneLocale).
static int cUpper(int c) { return c >= 0x41 && c <= 0x5A; }
static int cLower(int c) { return c >= 0x61 && c <= 0x7A; }
static int cAlpha(int c) { return cUpper(c) || cLower(c); }
static int cDigit(int c) { return c >= 0x30 && c <= 0x39; }
static int cAlnum(int c) { return cAlpha(c) || cDigit(c); }
static int cXdigit(int c) { return cDigit(c) || (c >= 0x41 && c <= 0x46) || (c >= 0x61 && c <= 0x66); }
static int cCntrl(int c) { return (c >= 0 && c < 0x20) || c == 0x7F; }
static int cPrint(int c) { return c >= 0x20 && c < 0x7F; }
static int cGraph(int c) { return c > 0x20 && c < 0x7F; }
static int cPunct(int c) { return cGraph(c) && !cAlnum(c); }
static int cSpace(int c) { return c == 0x20 || (c >= 0x09 && c <= 0x0D); }
static wint_t wLower(wint_t c) { return cUpper((int)c) ? c + 0x20 : c; }
static wint_t wUpper(wint_t c) { return cLower((int)c) ? c - 0x20 : c; }
static int wSpace(wint_t c) { return c < 0x80 && cSpace((int)c); }
static int wAlpha(wint_t c) { return c < 0x80 ? cAlpha((int)c) : c >= 0xC0; } // non-ASCII letters: treated as letters

// Own wide helpers: the PS5 libc lacks wcsnlen, wcscasecmp and wcsncasecmp.
static size_t wcsnlenA(const wchar_t *text, size_t limit) {
    size_t length = 0;
    while (length < limit && text[length]) ++length;
    return length;
}
static int wcsncasecmpA(const wchar_t *a, const wchar_t *b, size_t count) {
    for (size_t i = 0; i < count; ++i) {
        wint_t x = wLower((wint_t)a[i]), y = wLower((wint_t)b[i]);
        if (x != y) return x < y ? -1 : 1;
        if (!x) return 0;
    }
    return 0;
}
static int wcscasecmpA(const wchar_t *a, const wchar_t *b) { return wcsncasecmpA(a, b, (size_t)-1); }
static size_t wcslcpyA(wchar_t *target, const wchar_t *source, size_t size) {
    size_t length = wcslen(source);
    if (size) {
        size_t copy = length < size - 1 ? length : size - 1;
        wmemcpy(target, source, copy);
        target[copy] = 0;
    }
    return length;
}
static size_t wcslcatA(wchar_t *target, const wchar_t *source, size_t size) {
    size_t used = wcsnlenA(target, size);
    if (used == size) return size + wcslen(source);
    return used + wcslcpyA(target + used, source, size - used);
}
static wchar_t *wcsdupA(const wchar_t *text) {
    size_t bytes = (wcslen(text) + 1) * sizeof(wchar_t);
    wchar_t *copy = linuxAbiMalloc(bytes);
    if (copy) memcpy(copy, text, bytes);
    return copy;
}
static size_t mbstowcsA(wchar_t *target, const char *source, size_t count) {
    return linuxExtraMbsrtowcs((int32_t *)target, &source, count, NULL);
}
static const char *const signal_names[] = {"Unknown signal 0", "Hangup", "Interrupt", "Quit", "Illegal instruction",
                                           "Trace/breakpoint trap", "Aborted", "Bus error", "Floating point exception",
                                           "Killed", "User defined signal 1", "Segmentation fault", "User defined signal 2",
                                           "Broken pipe", "Alarm clock", "Terminated"};
static char *strsignalA(int signal) {
    static _Thread_local char text[32];
    if (signal >= 0 && signal < (int)(sizeof(signal_names) / sizeof(signal_names[0]))) return (char *)signal_names[signal];
    snprintf(text, sizeof(text), "Unknown signal %d", signal);
    return text;
}

// ---- fortified variants: check, then the plain function ---------------------------------------------------------
static char *strncpyChk(char *target, const char *source, size_t count, size_t object) {
    if (count > object) chkFail("strncpy");
    return strncpy(target, source, count);
}
static char *strncatChk(char *target, const char *source, size_t count, size_t object) {
    size_t used = strnlen(target, object), add = strnlen(source, count);
    if (used + add + 1 > object) chkFail("strncat");
    return strncat(target, source, count);
}
static wchar_t *wmemcpyChk(wchar_t *target, const wchar_t *source, size_t count, size_t object) {
    if (count > object) chkFail("wmemcpy");
    return wmemcpy(target, source, count);
}
static wchar_t *wmemsetChk(wchar_t *target, wchar_t value, size_t count, size_t object) {
    if (count > object) chkFail("wmemset");
    return wmemset(target, value, count);
}
static size_t mbstowcsChk(wchar_t *target, const char *source, size_t count, size_t object) {
    if (target && count > object) chkFail("mbstowcs");
    return mbstowcsA(target, source, count);
}
static size_t mbsrtowcsChk(wchar_t *target, const char **source, size_t count, void *state, size_t object) {
    if (target && count > object) chkFail("mbsrtowcs");
    return linuxExtraMbsrtowcs((int32_t *)target, source, count, state);
}
static size_t mbsnrtowcsChk(wchar_t *target, const char **source, size_t bytes, size_t count, void *state, size_t object) {
    if (target && count > object) chkFail("mbsnrtowcs");
    return linuxExtraMbsnrtowcs((int32_t *)target, source, bytes, count, state);
}
static int swprintfChk(wchar_t *target, size_t count, int flag, size_t object, const wchar_t *format, ...) {
    (void)flag;
    if (count > object) chkFail("swprintf");
    va_list arguments;
    va_start(arguments, format);
    int result = vswprintf(target, count, format, arguments);
    va_end(arguments);
    return result;
}
static int vfprintfChk(void *stream, int flag, const char *format, va_list arguments) {
    (void)flag;
    return linuxFormatVfprintf(stream, format, arguments);
}
static size_t freadChk(void *target, size_t object, size_t size, size_t count, void *stream) {
    if (size && count > object / size) chkFail("fread");
    return linuxStdioFread(target, size, count, stream);
}
static char *getcwdChk(char *buffer, size_t size, size_t object) {
    if (size > object) chkFail("getcwd");
    return linuxAbiGetcwd(buffer, size);
}
static char *realpathChk(const char *path, char *resolved, size_t object) {
    (void)object;
    return linuxRuntimeRealpath(path, resolved);
}
static int64_t recvChk(int fd, void *buffer, size_t count, size_t object, int flags) {
    if (count > object) chkFail("recv");
    return linuxAbiRecv(fd, buffer, count, flags);
}
static long fdeltChk(long descriptor) {
    if (descriptor < 0 || descriptor >= 1024) chkFail("fd_set");
    return descriptor / 64;
}
__attribute__((noreturn)) static void longjmpChk(jmp_buf environment, int value) { longjmp(environment, value); }

// ---- stdio ----------------------------------------------------------------------------------------------------------
static void perrorA(const char *prefix) {
    char line[320];
    const char *text = linuxExtraStrerror(*linuxAbiErrnoLocation());
    if (prefix && *prefix) snprintf(line, sizeof(line), "%s: %s\n", prefix, text);
    else snprintf(line, sizeof(line), "%s\n", text);
    linuxStdioFputs(line, *(void **)linuxStdioStderr);
}
static int putcharA(int character) { return linuxExtraFputc(character, *(void **)linuxStdioStdout); }
static int fscanfUnsupported(void *stream, const char *format, ...) {
    (void)stream, (void)format;
    return EOF;
}

// ---- environment ------------------------------------------------------------------------------------------------
static int setenvA(const char *name, const char *value, int overwrite) {
    if (!name || !*name || strchr(name, '=')) return refuse(LINUX_EINVAL);
    if (!overwrite && linuxRuntimeGetenv(name)) return 0;
    return linuxRuntimeSetenv(name, value ? value : "") ? 0 : refuse(LINUX_ENOMEM);
}
static int unsetenvA(const char *name) {
    if (!name || !*name || strchr(name, '=')) return refuse(LINUX_EINVAL);
    linuxRuntimeUnsetenv(name);
    return 0;
}

// ---- time ---------------------------------------------------------------------------------------------------------
static LinuxTm *gmtimeA(const int64_t *time) {
    static _Thread_local LinuxTm value;
    return linuxExtraGmtimeR(time, &value);
}
static LinuxTm *localtimeA(const int64_t *time) {
    static _Thread_local LinuxTm value;
    return linuxExtraLocaltimeR(time, &value);
}
static int64_t mktimeA(LinuxTm *tm) { return linuxExtraTimegm(tm); }  // the guest's zone is UTC (linux_libc_extra.c)
static double difftimeA(int64_t end, int64_t start) { return (double)(end - start); }
static unsigned sleepA(unsigned seconds) {
    LinuxTimespec request = {seconds, 0};
    linuxProcessNanosleep(&request, NULL);
    return 0;
}
static int usleepA(unsigned microseconds) {
    LinuxTimespec request = {microseconds / 1000000u, (microseconds % 1000000u) * 1000};
    return linuxProcessNanosleep(&request, NULL);
}

// ---- select over poll (glibc fd_set: 1024 bits) ------------------------------------------------------------------
typedef struct {
    uint64_t bits[16];
} LinuxFdSet;
static int selectA(int count, LinuxFdSet *readable, LinuxFdSet *writable, LinuxFdSet *failed, LinuxTimeval *timeout) {
    if (count < 0 || count > 1024) return refuse(LINUX_EINVAL);
    LinuxPollfd fds[64];
    unsigned used = 0;
    for (int fd = 0; fd < count; ++fd) {
        uint64_t bit = 1ull << (fd % 64);
        short events = 0;
        if (readable && (readable->bits[fd / 64] & bit)) events |= 0x001; // POLLIN
        if (writable && (writable->bits[fd / 64] & bit)) events |= 0x004; // POLLOUT
        if (failed && (failed->bits[fd / 64] & bit)) events |= 0x002;     // POLLPRI
        if (!events) continue;
        if (used == 64) return refuse(LINUX_EINVAL);
        fds[used++] = (LinuxPollfd){fd, events, 0};
    }
    int wait = timeout ? (int)(timeout->seconds * 1000 + timeout->microseconds / 1000) : -1;
    int ready = linuxAbiPoll(fds, used, wait);
    if (ready < 0) return ready;
    if (readable) memset(readable, 0, sizeof(*readable));
    if (writable) memset(writable, 0, sizeof(*writable));
    if (failed) memset(failed, 0, sizeof(*failed));
    int total = 0;
    for (unsigned i = 0; i < used; ++i) {
        uint64_t bit = 1ull << (fds[i].fd % 64);
        unsigned word = (unsigned)fds[i].fd / 64;
        if (readable && (fds[i].revents & (0x001 | 0x010 | 0x008))) readable->bits[word] |= bit, ++total; // IN, HUP, ERR
        if (writable && (fds[i].revents & 0x004)) writable->bits[word] |= bit, ++total;
        if (failed && (fds[i].revents & 0x002)) failed->bits[word] |= bit, ++total;
    }
    if (timeout) timeout->seconds = 0, timeout->microseconds = 0;
    return total;
}

// ---- signals: dispositions are recorded (linux_runtime.c); nothing is ever delivered to the guest ---------------
static uint64_t signalA(int signal, uint64_t handler) {
    LinuxSigaction action, old;
    memset(&action, 0, sizeof(action));
    action.handler = handler;
    action.flags = 0x10000000; // SA_RESTART, as glibc's signal()
    if (linuxRuntimeSigaction(signal, &action, &old) != 0) return (uint64_t)-1; // SIG_ERR
    return old.handler;
}
static int raiseA(int signal) {
    if (signal == 6) linuxRuntimeAbort(); // SIGABRT
    if (signal == 9 || signal == 15) linuxRuntimeExit(128 + signal);
    return 0; // others are ignored: no handler is ever called
}
static int killA(int process, int signal) {
    if (process == 0 || process == (int)linuxProcessGetpid()) return signal ? raiseA(signal) : 0;
    return refuse(3); // ESRCH: no other processes exist for the guest
}
static int sigtimedwaitA(const void *set, void *info, const LinuxTimespec *timeout) {
    (void)set, (void)info;
    if (timeout) linuxProcessNanosleep(timeout, NULL);
    return refuse(LINUX_EAGAIN);
}

static int sigrtminA(void) { return 34; } // glibc: 32 and 33 belong to NPTL

// ---- processes: a PS5 title cannot start a second process -------------------------------------------------------
static int forkA(void) { return refuse(LINUX_EAGAIN); }
static int waitpidA(int process, int *status, int options) {
    (void)process, (void)status, (void)options;
    return refuse(10); // ECHILD
}
static int systemA(const char *command) { return command ? 127 << 8 : 0; } // "no shell"
static void *popenA(const char *command, const char *mode) {
    (void)command, (void)mode;
    return refuseNull(LINUX_ENOSYS);
}

// ---- semaphores (the rest of sem_* on linux_semaphore.c) --------------------------------------------------------

// ---- identity -----------------------------------------------------------------------------------------------------
static LinuxPasswd *getpwuidA(uint32_t uid) {
    static _Thread_local LinuxPasswd value;
    static _Thread_local char buffer[256];
    LinuxPasswd *result = NULL;
    return linuxRuntimeGetpwuidR(uid, &value, buffer, sizeof(buffer), &result) == 0 ? result : NULL;
}

// ---- files ----------------------------------------------------------------------------------------------------------
static int mkostempA(char *template, int flags) {
    size_t length = template ? strlen(template) : 0;
    if (length < 6 || strcmp(template + length - 6, "XXXXXX")) return refuse(LINUX_EINVAL);
    static const char letters[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    for (int attempt = 0; attempt < 100; ++attempt) {
        uint64_t random = 0;
        linuxExtraGetrandom(&random, sizeof(random), 0);
        for (int i = 0; i < 6; ++i) template[length - 6 + i] = letters[(random >> (i * 6)) % 62];
        int fd = linuxAbiOpen(template, (flags & ~3) | 02 | 0100 | 0200, 0600); // O_RDWR | O_CREAT | O_EXCL
        if (fd >= 0 || *linuxAbiErrnoLocation() != 17) return fd;            // EEXIST: try another name
    }
    return refuse(17);
}
static int mkstempA(char *template) { return mkostempA(template, 0); }
static int chmodA(const char *path, unsigned mode) {
    (void)mode;
    return linuxAbiAccess(path, 0); // permissions do not exist on the title's file system; succeeds when the file does
}

// scandir/alphasort on the loader's directory streams. Entries are malloc'd copies the game frees.
static int alphasortA(const LinuxDirectoryEntry **a, const LinuxDirectoryEntry **b) { return strcoll((*a)->name, (*b)->name); }
static int scandirA(const char *path, LinuxDirectoryEntry ***list, int (*filter)(const LinuxDirectoryEntry *),
                    int (*compare)(const LinuxDirectoryEntry **, const LinuxDirectoryEntry **)) {
    void *directory = linuxAbiOpendir(path);
    if (!directory) return -1;
    LinuxDirectoryEntry **entries = NULL;
    size_t count = 0, capacity = 0;
    for (LinuxDirectoryEntry *entry; (entry = linuxAbiReaddir64(directory));) {
        if (filter && !filter(entry)) continue;
        if (count == capacity) {
            capacity = capacity ? capacity * 2 : 16;
            LinuxDirectoryEntry **grown = linuxAbiRealloc(entries, capacity * sizeof(*entries));
            if (!grown) goto failed;
            entries = grown;
        }
        entries[count] = linuxAbiMalloc(sizeof(LinuxDirectoryEntry));
        if (!entries[count]) goto failed;
        memcpy(entries[count++], entry, sizeof(LinuxDirectoryEntry));
    }
    linuxAbiClosedir(directory);
    if (compare && count > 1) qsort(entries, count, sizeof(*entries), (int (*)(const void *, const void *))compare);
    *list = entries;
    return (int)count;
failed:
    for (size_t i = 0; i < count; ++i) linuxAbiFree(entries[i]);
    linuxAbiFree(entries);
    linuxAbiClosedir(directory);
    return refuse(LINUX_ENOMEM);
}

// ---- network extras -----------------------------------------------------------------------------------------------
static const char *inetNtopA(int family, const void *source, char *target, unsigned size) {
    char text[48];
    const unsigned char *bytes = source;
    if (family == 2) // AF_INET
        snprintf(text, sizeof(text), "%u.%u.%u.%u", bytes[0], bytes[1], bytes[2], bytes[3]);
    else if (family == 10) { // AF_INET6 (Linux number), uncompressed form
        int at = 0;
        for (int i = 0; i < 16; i += 2) at += snprintf(text + at, sizeof(text) - (size_t)at, i ? ":%x" : "%x", (bytes[i] << 8) | bytes[i + 1]);
    } else
        return refuseNull(97); // EAFNOSUPPORT
    if (strlen(text) + 1 > size) return refuseNull(LINUX_ENOSPC);
    memcpy(target, text, strlen(text) + 1);
    return target;
}
static int getnameinfoA(const void *address, unsigned length, char *host, unsigned host_size, char *service, unsigned service_size,
                        int flags) {
    (void)length, (void)flags;
    const unsigned char *raw = address;
    uint16_t family = (uint16_t)(raw[0] | raw[1] << 8);
    if (host && host_size && !inetNtopA(family, raw + (family == 2 ? 4 : 8), host, host_size)) return -6; // EAI_FAMILY
    if (service && service_size) snprintf(service, service_size, "%u", (unsigned)(raw[2] << 8 | raw[3]));
    return 0;
}
static const uint8_t in6addr_any_value[16];
static const uint8_t in6addr_loopback_value[16] = {[15] = 1};

// ---- gettext: no translations, the message itself ---------------------------------------------------------------
static char *gettextA(const char *message) { return (char *)message; }
static char *dgettextA(const char *domain, const char *message) {
    (void)domain;
    return (char *)message;
}
static char *dcgettextA(const char *domain, const char *message, int category) {
    (void)domain, (void)category;
    return (char *)message;
}
static char *textdomainA(const char *domain) { return (char *)(domain ? domain : "messages"); }
static char *bindtextdomainA(const char *domain, const char *folder) {
    (void)domain;
    return (char *)(folder ? folder : "/usr/share/locale");
}
static char *bindCodesetA(const char *domain, const char *codeset) {
    (void)domain;
    return (char *)codeset;
}

// ---- iconv: unavailable (games fall back to their own UTF-8 code) -----------------------------------------------
static void *iconvOpenA(const char *to, const char *from) {
    (void)to, (void)from;
    return (void *)(intptr_t)refuse(LINUX_EINVAL);
}
static size_t iconvA(void *cd, char **in, size_t *in_left, char **out, size_t *out_left) {
    (void)cd, (void)in, (void)in_left, (void)out, (void)out_left;
    return (size_t)refuse(9); // EBADF
}
static int backtraceA(void **buffer, int size) {
    (void)buffer, (void)size;
    return 0;
}

// ---- pthread extras ---------------------------------------------------------------------------------------------
static int pthreadAffinityGet(uint64_t thread, size_t bytes, uint8_t *set) {
    (void)thread;
    if (!set || !bytes) return LINUX_EINVAL;
    memset(set, 0, bytes);
    unsigned cpus = (unsigned)linuxExtraGetNprocs();
    for (unsigned i = 0; i < cpus && i / 8 < bytes; ++i) set[i / 8] |= (uint8_t)(1u << (i % 8));
    return 0;
}
static int pthreadAffinitySet(uint64_t thread, size_t bytes, const uint8_t *set) {
    (void)thread, (void)bytes, (void)set;
    return 0; // the console schedules; accepted and ignored
}
static int pthreadSchedparamGet(uint64_t thread, int *policy, int *parameter) {
    (void)thread;
    if (policy) *policy = 0; // SCHED_OTHER
    if (parameter) *parameter = 0;
    return 0;
}
static int pthreadCanceltype(int type, int *old) {
    (void)type;
    if (old) *old = 0;
    return 0;
}

#define B(name, function) {name, (uintptr_t)(function)}
static const struct {
    const char *name;
    uintptr_t address;
} bindings[] = {
    // libm (pure, same ABI)
    B("acosf", acosf), B("asinf", asinf), B("atanf", atanf), B("atan2f", atan2f), B("expf", expf), B("logf", logf), B("sinf", sinfN),
    B("tanf", tanf), B("sincosf", sincosfN), B("atan2", atan2), B("atan", atan), B("asin", asin), B("tan", tan), B("fmodf", fmodf),
    B("roundf", roundf), B("round", round), B("log10f", log10f), B("log2f", log2f), B("log10", log10), B("log2", log2),
    B("cbrtf", cbrtf), B("ceilf", ceilf), B("ceil", ceil), B("floor", floor), B("floorf", floorf), B("cosh", cosh), B("sinh", sinh),
    B("tanh", tanh), B("exp2f", exp2f), B("exp2", exp2), B("fmax", fmax), B("fmaxf", fmaxf), B("fmin", fmin), B("fminf", fminf),
    B("ldexpf", ldexpf), B("llrint", llrint), B("lrint", lrint), B("lrintf", lrintf), B("lround", lround), B("lroundf", lroundf),
    B("modf", modf), B("modff", modff), B("remainder", remainder), B("scalbn", scalbn), B("scalbnf", scalbnf), B("trunc", trunc),
    B("truncf", truncf), B("hypot", hypot), B("hypotf", hypotf), B("fabs", fabs), B("fabsf", fabsf), B("cosf", cosf),
    B("exp", exp), B("logf", logf), B("powf", powf), B("cbrt", cbrt), B("acosh", acosh), B("asinh", asinh), B("atanh", atanh),
    B("expm1", expm1), B("log1p", log1p), B("nearbyint", nearbyint), B("rint", rint), B("rintf", rintf), B("copysign", copysign),
    B("copysignf", copysignf),
    // C-locale strings and ctype (pure)
    B("strtod", strtod), B("strtof", strtof), B("strncasecmp", strncasecmp), B("strcasecmp", strcasecmp), B("strcasestr", strcasestr),
    B("strtok", strtok), B("strtok_r", strtok_r), B("strpbrk", strpbrk), B("strlcpy", strlcpyA), B("strlcat", strlcatA),
    B("strsignal", strsignalA), B("isalpha", cAlpha), B("isalnum", cAlnum), B("iscntrl", cCntrl), B("isprint", cPrint),
    B("isxdigit", cXdigit), B("isupper", cUpper), B("islower", cLower), B("ispunct", cPunct), B("isgraph", cGraph),
    B("srand", srand), B("atoi", atoi), B("atol", atol), B("atof", atof), B("abs", abs), B("labs", labs), B("bsearch", bsearch),
    B("wcscpy", wcscpy), B("wcsncpy", wcsncpy), B("wcsncmp", wcsncmp), B("wcsstr", wcsstr), B("wcschr", wcschr), B("wcsrchr", wcsrchr),
    B("wcscasecmp", wcscasecmpA), B("wcsncasecmp", wcsncasecmpA), B("wcsnlen", wcsnlenA), B("wcsdup", wcsdupA), B("wcslcpy", wcslcpyA), B("wcslcat", wcslcatA),
    B("mbstowcs", mbstowcsA), B("towlower", wLower), B("towupper", wUpper), B("iswspace", wSpace), B("iswalpha", wAlpha),
    // fortified
    B("__longjmp_chk", longjmpChk), B("__fdelt_chk", fdeltChk), B("__strncpy_chk", strncpyChk), B("__strncat_chk", strncatChk),
    B("__wmemcpy_chk", wmemcpyChk), B("__wmemset_chk", wmemsetChk), B("__mbstowcs_chk", mbstowcsChk),
    B("__mbsrtowcs_chk", mbsrtowcsChk), B("__mbsnrtowcs_chk", mbsnrtowcsChk), B("__swprintf_chk", swprintfChk),
    B("__vfprintf_chk", vfprintfChk), B("__fread_chk", freadChk), B("__getcwd_chk", getcwdChk), B("__realpath_chk", realpathChk),
    B("__recv_chk", recvChk), B("__isoc23_fscanf", fscanfUnsupported), B("__isoc99_scanf", fscanfUnsupported),
    // stdio, environment, time
    B("perror", perrorA), B("putchar", putcharA), B("setenv", setenvA), B("unsetenv", unsetenvA), B("gmtime", gmtimeA),
    B("localtime", localtimeA), B("mktime", mktimeA), B("difftime", difftimeA), B("usleep", usleepA), B("sleep", sleepA), B("select", selectA),
    // signals and processes
    B("signal", signalA), B("raise", raiseA), B("kill", killA), B("sigtimedwait", sigtimedwaitA), B("__libc_current_sigrtmin", sigrtminA),
    B("fork", forkA), B("vfork", forkA), B("execvp", refuseNosys), B("execlp", refuseNosys), B("execv", refuseNosys),
    B("execve", refuseNosys), B("waitpid", waitpidA), B("system", systemA), B("popen", popenA), B("pclose", refuseNosys),
    B("setsid", refusePerm), B("_Exit", linuxRuntimeExitImmediate), B("quick_exit", linuxRuntimeExitImmediate),
    B("dup", refuseNosys), B("dup2", refuseNosys), B("dup3", refuseNosys),
    // identity, files
    B("getpwuid", getpwuidA), B("mkostemp", mkostempA), B("mkstemp", mkstempA), B("mkstemp64", mkstempA), B("chmod", chmodA),
    B("scandir", scandirA), B("scandir64", scandirA), B("alphasort", alphasortA), B("alphasort64", alphasortA),
    B("inotify_init", refuseNosys), B("inotify_init1", refuseNosys), B("inotify_add_watch", refuseNosys),
    B("inotify_rm_watch", refuseNosys), B("setmntent", refuseNosysNull), B("getmntent_r", refuseNosysNull), B("getmntent", refuseNosysNull), B("endmntent", zero),
    B("shmget", refuseNosys), B("shmat", refuseNosysNull), B("shmdt", refuseNosys), B("shmctl", refuseNosys),
    // network extras (no interface list, no DNS records beyond getaddrinfo)
    B("inet_ntop", inetNtopA), B("getnameinfo", getnameinfoA), B("getifaddrs", refuseNosys), B("freeifaddrs", nothing),
    B("if_nametoindex", zero), B("if_indextoname", refuseNosysNull), B("recvmsg", refuseNosys), B("sendmsg", refuseNosys),
    B("res_query", refuseNosys), B("__res_query", refuseNosys), B("dn_skipname", refuseNosys), B("ns_initparse", refuseNosys),
    B("ns_parserr", refuseNosys), B("ns_name_uncompress", refuseNosys), B("ns_get16", zero),
    // gettext, iconv, backtraces
    B("gettext", gettextA), B("dgettext", dgettextA), B("dcgettext", dcgettextA), B("textdomain", textdomainA),
    B("bindtextdomain", bindtextdomainA), B("bind_textdomain_codeset", bindCodesetA), B("iconv_open", iconvOpenA),
    B("iconv", iconvA), B("iconv_close", zero), B("backtrace", backtraceA), B("backtrace_symbols", refuseNosysNull),
    B("backtrace_symbols_fd", nothing),
    // threads and semaphores
    B("pthread_getaffinity_np", pthreadAffinityGet), B("pthread_setaffinity_np", pthreadAffinitySet),
    B("pthread_getschedparam", pthreadSchedparamGet), B("pthread_setcanceltype", pthreadCanceltype),
    B("pthread_setcancelstate", pthreadCanceltype), B("sem_trywait", linuxSemTryWait), B("sem_timedwait", linuxSemTimedWait),
    B("sem_getvalue", linuxSemGetValue),
};
static const struct {
    const char *name;
    uintptr_t address;
} objects[] = {B("in6addr_any", &in6addr_any_value), B("in6addr_loopback", &in6addr_loopback_value)};
#undef B

uintptr_t linuxGamesLookup(const char *name) {
    for (size_t i = 0; i < sizeof(bindings) / sizeof(bindings[0]); ++i)
        if (!strcmp(name, bindings[i].name)) return bindings[i].address;
    return 0;
}
uintptr_t linuxGamesObject(const char *name) {
    for (size_t i = 0; i < sizeof(objects) / sizeof(objects[0]); ++i)
        if (!strcmp(name, objects[i].name)) return objects[i].address;
    return 0;
}
unsigned linuxGamesCount(void) { return (unsigned)(sizeof(bindings) / sizeof(bindings[0]) + sizeof(objects) / sizeof(objects[0])); }
const char *linuxGamesName(unsigned index) {
    const unsigned functions = (unsigned)(sizeof(bindings) / sizeof(bindings[0]));
    if (index < functions) return bindings[index].name;
    index -= functions;
    return index < sizeof(objects) / sizeof(objects[0]) ? objects[index].name : NULL;
}

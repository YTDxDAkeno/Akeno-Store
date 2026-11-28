// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Akeno Gaming Hub contributors
// Based on PokeMMO-Prospero's loader/platform/host/platform_host.c and loader/platform/ps5/platform_ps5.c (commit aa3ff9c,
// GPL-3.0-or-later, Copyright (C) 2026 PokeMMO-Prospero contributors): the memory, directory and resolver parts are theirs,
// adapted to Akeno (log, audio, controller and ending come from Akeno's title through akeno_linux.h; no UDP log, no HTTP,
// no index-file listing).
//
// The platform layer of Akeno's Linux runtime (loader/include/platform.h), for the Linux host and the PS5 title:
//   memory     PS5: address space from sceKernelReserveVirtualRange, data blocks backed by direct memory at fixed addresses,
//              code blocks by flexible memory (the only kind that may become executable: RW, then mprotect to RX).
//              Host: anonymous mmap.
//   listing    PS5: open + getdents (opendir is refused inside titles). Host: readdir.
//   DNS        PS5: sceNetResolver (getaddrinfo crashes titles). Host: getaddrinfo.
#include "akeno_linux.h"
#include "linux_net_translate.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#ifdef __PROSPERO__
#include <pthread_np.h>
#include <sys/stat.h>
#else
#include <netdb.h>
#include <sys/random.h>
#endif

// ---- hooks from Akeno ----------------------------------------------------------------------------------------------------------
static AkenoLinuxHooks hooks;
void akenoLinuxSetHooks(const AkenoLinuxHooks *given) {
    AkenoLinuxHooks next = {0};
    if (given) next = *given;
    hooks = next;
}

const char *platformName(void) {
#ifdef __PROSPERO__
    return "ps5";
#else
    return "host";
#endif
}

// ---- logging -------------------------------------------------------------------------------------------------------------------
static pthread_mutex_t log_lock = PTHREAD_MUTEX_INITIALIZER;
void platformLogLine(const char *line) {
    if (hooks.log) {
        hooks.log(line);
        return;
    }
    pthread_mutex_lock(&log_lock);
    fprintf(stderr, "%s\n", line);
    fflush(stderr);
    pthread_mutex_unlock(&log_lock);
}
const char *platformLogPath(void) { return ""; }

// ---- time and randomness -------------------------------------------------------------------------------------------------------
uint64_t platformMonotonicNs(void) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * 1000000000u + (uint64_t)now.tv_nsec;
}
void platformSleepNs(uint64_t nanoseconds) {
    if (!nanoseconds) {
        sched_yield();
        return;
    }
    struct timespec wait = {(time_t)(nanoseconds / 1000000000u), (long)(nanoseconds % 1000000000u)};
    while (nanosleep(&wait, &wait) && errno == EINTR) {}
}
void platformYield(void) { sched_yield(); }
#ifdef __PROSPERO__
// No kernel randomness function is exported to titles outside the WebKit module, so the generator is seeded from the cycle
// counter and clocks (PokeMMO-Prospero): good enough for stack guards and hash seeds, not for keys.
static uint64_t splitmix(uint64_t *state) {
    uint64_t z = (*state += 0x9e3779b97f4a7c15ull);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return z ^ (z >> 31);
}
void platformRandom(void *buffer, size_t bytes) {
    static _Atomic uint64_t counter;
    uint32_t low, high;
    __asm__ volatile("rdtsc" : "=a"(low), "=d"(high));
    uint64_t state = ((uint64_t)high << 32 | low) ^ platformMonotonicNs() ^ (uint64_t)(uintptr_t)buffer ^ (atomic_fetch_add(&counter, 1) << 48);
    unsigned char *cursor = buffer;
    while (bytes) {
        uint64_t value = splitmix(&state);
        size_t take = bytes < sizeof(value) ? bytes : sizeof(value);
        memcpy(cursor, &value, take);
        cursor += take;
        bytes -= take;
    }
}
#else
void platformRandom(void *buffer, size_t bytes) {
    unsigned char *cursor = buffer;
    while (bytes) {
        ssize_t got = getrandom(cursor, bytes, 0);
        if (got <= 0) continue;
        cursor += got;
        bytes -= (size_t)got;
    }
}
#endif

// ---- memory --------------------------------------------------------------------------------------------------------------------
static int nativeProtection(int protection) {
    return (protection & PLATFORM_PROT_READ ? PROT_READ : 0) | (protection & PLATFORM_PROT_WRITE ? PROT_WRITE : 0) |
           (protection & PLATFORM_PROT_EXEC ? PROT_EXEC : 0);
}
int platformProtect(void *address, size_t bytes, int protection) { return mprotect(address, bytes, nativeProtection(protection)) ? errno : 0; }
void *platformAllocatePages(size_t bytes) {
    void *result = mmap(NULL, bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    return result == MAP_FAILED ? NULL : result;
}
void platformFreePages(void *address, size_t bytes) { munmap(address, bytes); }

#ifdef __PROSPERO__
int64_t sceKernelGetDirectMemorySize(void);
int32_t sceKernelAllocateDirectMemory(int64_t search_start, int64_t search_end, size_t length, size_t alignment, int memory_type,
                                      int64_t *physical_start);
int32_t sceKernelMapDirectMemory(void **address, size_t length, int protection, int flags, int64_t physical_start, size_t alignment);
int32_t sceKernelReleaseDirectMemory(int64_t physical_start, size_t length);
int sceKernelReserveVirtualRange(void **address, size_t length, int flags, size_t alignment);
#define SCE_KERNEL_MAP_FIXED 0x10
#define SCE_KERNEL_WB_ONION 12  // CPU-cached

size_t platformPageSize(void) { return 16384; }
// Every committed block is remembered: its physical memory (direct) or that it is flexible memory. A decommitted block keeps
// its memory (made inaccessible) and is reused by the next commit of the same address; everything is released with its
// reservation. Direct memory is never handed back piecemeal: releasing a mapped range would also drop the reservation there.
typedef struct {
    uintptr_t address;  // 0: empty slot
    int64_t physical;   // -1: flexible memory
} Block;
static Block *blocks;
static size_t block_capacity, block_count;
static pthread_mutex_t block_lock = PTHREAD_MUTEX_INITIALIZER;
static size_t blockSlot(uintptr_t address) { return (size_t)((address / PLATFORM_VM_BLOCK) * 0x9e3779b97f4a7c15ull >> 20) & (block_capacity - 1); }
static Block *blockFind(uintptr_t address) {
    if (!block_capacity) return NULL;
    for (size_t i = blockSlot(address);; i = (i + 1) & (block_capacity - 1)) {
        if (blocks[i].address == address) return &blocks[i];
        if (!blocks[i].address) return NULL;
    }
}
static bool blockInsert(uintptr_t address, int64_t physical);
static bool blockGrow(void) {
    size_t old_capacity = block_capacity;
    Block *old = blocks;
    size_t capacity = old_capacity ? old_capacity * 2 : 65536;
    Block *fresh = calloc(capacity, sizeof(*fresh));
    if (!fresh) return false;
    blocks = fresh;
    block_capacity = capacity;
    block_count = 0;
    for (size_t i = 0; i < old_capacity; ++i)
        if (old[i].address) blockInsert(old[i].address, old[i].physical);
    free(old);
    return true;
}
static bool blockInsert(uintptr_t address, int64_t physical) {
    if ((block_count + 1) * 10 > block_capacity * 7 && !blockGrow()) return false;
    for (size_t i = blockSlot(address);; i = (i + 1) & (block_capacity - 1))
        if (!blocks[i].address) {
            blocks[i] = (Block){address, physical};
            ++block_count;
            return true;
        }
}
static void blockRemove(Block *slot) {  // backward shift keeps linear probing correct without tombstones
    size_t i = (size_t)(slot - blocks);
    blocks[i].address = 0;
    --block_count;
    for (size_t j = (i + 1) & (block_capacity - 1); blocks[j].address; j = (j + 1) & (block_capacity - 1)) {
        Block moved = blocks[j];
        blocks[j].address = 0;
        --block_count;
        blockInsert(moved.address, moved.physical);
    }
}
int platformReserve(size_t bytes, void **address) {
    void *base = NULL;
    int rc = sceKernelReserveVirtualRange(&base, bytes, 0, PLATFORM_VM_BLOCK);
    if (rc || !base) return ENOMEM;
    *address = base;
    return 0;
}
int platformUnreserve(void *address, size_t bytes) {
    pthread_mutex_lock(&block_lock);
    for (uintptr_t at = (uintptr_t)address; at < (uintptr_t)address + bytes; at += PLATFORM_VM_BLOCK) {
        Block *block = blockFind(at);
        if (!block) continue;
        if (block->physical >= 0) sceKernelReleaseDirectMemory(block->physical, PLATFORM_VM_BLOCK);
        blockRemove(block);
    }
    pthread_mutex_unlock(&block_lock);
    return munmap(address, bytes) ? errno : 0;
}
static int commitRun(uintptr_t address, size_t bytes, int kind) {
    if (kind == PLATFORM_MEMORY_CODE) {
        void *mapped = mmap((void *)address, bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0);
        if (mapped == MAP_FAILED) return errno ? errno : ENOMEM;
        for (size_t offset = 0; offset < bytes; offset += PLATFORM_VM_BLOCK)
            if (!blockInsert(address + offset, -1)) return ENOMEM;
        return 0;
    }
    int64_t physical = 0;
    int rc = sceKernelAllocateDirectMemory(0, sceKernelGetDirectMemorySize(), bytes, PLATFORM_VM_BLOCK, SCE_KERNEL_WB_ONION, &physical);
    if (rc) return ENOMEM;
    void *where = (void *)address;
    rc = sceKernelMapDirectMemory(&where, bytes, PROT_READ | PROT_WRITE, SCE_KERNEL_MAP_FIXED, physical, PLATFORM_VM_BLOCK);
    if (rc || where != (void *)address) {
        sceKernelReleaseDirectMemory(physical, bytes);
        return ENOMEM;
    }
    for (size_t offset = 0; offset < bytes; offset += PLATFORM_VM_BLOCK)
        if (!blockInsert(address + offset, physical + (int64_t)offset)) return ENOMEM;
    return 0;
}
int platformCommit(void *address, size_t bytes, int kind) {
    int error = 0;
    pthread_mutex_lock(&block_lock);
    uintptr_t at = (uintptr_t)address, end = at + bytes;
    while (at < end && !error) {
        Block *block = blockFind(at);
        if (block) {  // kept from an earlier commit: make it accessible again
            if (mprotect((void *)at, PLATFORM_VM_BLOCK, PROT_READ | PROT_WRITE)) error = errno;
            at += PLATFORM_VM_BLOCK;
            continue;
        }
        uintptr_t run = at;
        while (run < end && !blockFind(run)) run += PLATFORM_VM_BLOCK;
        error = commitRun(at, run - at, kind);
        at = run;
    }
    pthread_mutex_unlock(&block_lock);
    return error;
}
int platformDecommit(void *address, size_t bytes) { return mprotect(address, bytes, PROT_NONE) ? errno : 0; }
#else
size_t platformPageSize(void) { return 4096; }
int platformReserve(size_t bytes, void **address) {
    size_t total = bytes + PLATFORM_VM_BLOCK;  // over-reserve by one block so the result can be aligned
    unsigned char *raw = mmap(NULL, total, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (raw == MAP_FAILED) return ENOMEM;
    uintptr_t aligned = ((uintptr_t)raw + PLATFORM_VM_BLOCK - 1) & ~(uintptr_t)(PLATFORM_VM_BLOCK - 1);
    if (aligned > (uintptr_t)raw) munmap(raw, aligned - (uintptr_t)raw);
    uintptr_t end = (uintptr_t)raw + total;
    if (end > aligned + bytes) munmap((void *)(aligned + bytes), end - (aligned + bytes));
    *address = (void *)aligned;
    return 0;
}
int platformUnreserve(void *address, size_t bytes) { return munmap(address, bytes) ? errno : 0; }
int platformCommit(void *address, size_t bytes, int kind) {
    (void)kind;
    void *result = mmap(address, bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
    return result == MAP_FAILED ? ENOMEM : 0;
}
int platformDecommit(void *address, size_t bytes) {
    void *result = mmap(address, bytes, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED | MAP_NORESERVE, -1, 0);
    return result == MAP_FAILED ? ENOMEM : 0;
}
#endif

// ---- threads -------------------------------------------------------------------------------------------------------------------
bool platformThreadStack(void **low, size_t *bytes) {
    pthread_attr_t attributes;
#ifdef __PROSPERO__
    pthread_attr_init(&attributes);
    bool ok = pthread_attr_get_np(pthread_self(), &attributes) == 0 && pthread_attr_getstack(&attributes, low, bytes) == 0;
#else
    if (pthread_getattr_np(pthread_self(), &attributes)) return false;
    bool ok = pthread_attr_getstack(&attributes, low, bytes) == 0;
#endif
    pthread_attr_destroy(&attributes);
    return ok;
}
unsigned platformCpuCount(void) {
    long count = sysconf(_SC_NPROCESSORS_ONLN);
    return count > 0 ? (unsigned)count : 8;
}

// ---- directory listing ---------------------------------------------------------------------------------------------------------
#ifdef __PROSPERO__
// The kernel's records (FreeBSD 11 layout): d_fileno (4), d_reclen (2), d_type (1), d_namlen (1), d_name.
struct PlatformDirectory {
    int fd;
    char buffer[65536];  // PokeMMO-Prospero loader-1: an 8 KiB buffer gave EINVAL on /app0 (PFS); 64 KiB is its largest block
    int filled, offset;
};
PlatformDirectory *platformDirectoryOpen(const char *path, int *error) {
    PlatformDirectory *directory = calloc(1, sizeof(*directory));
    if (!directory) {
        *error = ENOMEM;
        return NULL;
    }
    directory->fd = open(path, O_RDONLY | O_DIRECTORY);
    if (directory->fd >= 0) return directory;
    *error = errno;
    free(directory);
    return NULL;
}
int platformDirectoryRead(PlatformDirectory *directory, char name[256], uint8_t *type, uint64_t *inode, int *error) {
    for (;;) {
        if (directory->offset >= directory->filled) {
            int got = getdents(directory->fd, directory->buffer, (int)sizeof(directory->buffer));
            if (got < 0) {
                long base = 0;
                got = getdirentries(directory->fd, directory->buffer, (int)sizeof(directory->buffer), &base);
            }
            if (got < 0) {
                *error = errno;
                return -1;
            }
            if (got == 0) return 0;
            directory->filled = got;
            directory->offset = 0;
        }
        const unsigned char *record = (const unsigned char *)directory->buffer + directory->offset;
        uint16_t length;
        memcpy(&length, record + 4, sizeof(length));
        if (length < 8 || directory->offset + length > directory->filled) {
            *error = EIO;
            return -1;
        }
        directory->offset += length;
        uint32_t fileno;
        memcpy(&fileno, record, sizeof(fileno));
        unsigned name_length = record[7];
        if (!fileno || name_length > 255 || 8u + name_length > length) continue;
        memcpy(name, record + 8, name_length);
        name[name_length] = 0;
        if (!strcmp(name, ".") || !strcmp(name, "..")) continue;
        *type = record[6];  // DT_* values are the same as Linux's
        *inode = fileno;
        return 1;
    }
}
void platformDirectoryClose(PlatformDirectory *directory) {
    if (!directory) return;
    if (directory->fd >= 0) close(directory->fd);
    free(directory);
}
#else
struct PlatformDirectory {
    DIR *native;
};
PlatformDirectory *platformDirectoryOpen(const char *path, int *error) {
    DIR *native = opendir(path);
    if (!native) {
        *error = errno;
        return NULL;
    }
    PlatformDirectory *directory = malloc(sizeof(*directory));
    if (!directory) {
        closedir(native);
        *error = ENOMEM;
        return NULL;
    }
    directory->native = native;
    return directory;
}
int platformDirectoryRead(PlatformDirectory *directory, char name[256], uint8_t *type, uint64_t *inode, int *error) {
    for (;;) {
        errno = 0;
        struct dirent *entry = readdir(directory->native);
        if (!entry) {
            *error = errno;
            return errno ? -1 : 0;
        }
        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) continue;
        snprintf(name, 256, "%s", entry->d_name);
        *type = entry->d_type;
        *inode = entry->d_ino;
        return 1;
    }
}
void platformDirectoryClose(PlatformDirectory *directory) {
    if (!directory) return;
    closedir(directory->native);
    free(directory);
}
#endif

// ---- network -------------------------------------------------------------------------------------------------------------------
#ifdef __PROSPERO__
int sceNetInit(void);
int sceNetPoolCreate(const char *name, int size, int flags);
int sceNetResolverCreate(const char *name, int pool, int flags);
int sceNetResolverStartNtoa(int resolver, const char *hostname, struct in_addr *address, int timeout, int retries, int flags);
int sceNetResolverDestroy(int resolver);
static pthread_once_t net_once = PTHREAD_ONCE_INIT;
static int net_pool = -1;
static void netInit(void) {
    sceNetInit();  // Akeno's HTTP may have done it already: the second call's error is harmless
    net_pool = sceNetPoolCreate("akeno-linux-dns", 64 * 1024, 0);
}
int platformResolveIPv4(const char *name, uint32_t *address) {
    pthread_once(&net_once, netInit);
    if (net_pool < 0) return LINUX_EAI_FAIL;
    int resolver = sceNetResolverCreate("akeno-linux-dns", net_pool, 0);
    if (resolver < 0) return LINUX_EAI_AGAIN;
    struct in_addr result = {0};
    int rc = sceNetResolverStartNtoa(resolver, name, &result, 0, 0, 0);
    sceNetResolverDestroy(resolver);
    if (rc || !result.s_addr) return LINUX_EAI_NONAME;
    *address = result.s_addr;
    return 0;
}
#else
int platformResolveIPv4(const char *name, uint32_t *address) {
    struct addrinfo hints, *list = NULL;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    int code = getaddrinfo(name, NULL, &hints, &list);
    if (code) return code == EAI_NONAME ? LINUX_EAI_NONAME : code == EAI_AGAIN ? LINUX_EAI_AGAIN : LINUX_EAI_FAIL;
    int result = LINUX_EAI_NONAME;
    for (struct addrinfo *item = list; item; item = item->ai_next)
        if (item->ai_family == AF_INET && item->ai_addr) {
            *address = ((struct sockaddr_in *)item->ai_addr)->sin_addr.s_addr;
            result = 0;
            break;
        }
    freeaddrinfo(list);
    return result;
}
#endif
bool platformLocalIPv4(char out[16]) {
    (void)out;
    return false;  // not needed by Akeno's runtime (PokeMMO Prospero's upload page used it)
}

// ---- controller, user, audio, browser, end: Akeno's title -----------------------------------------------------------------------
bool platformPadRead(PlatformPad *pad) {
    *pad = (PlatformPad){0};
    return hooks.pad_read ? hooks.pad_read(pad) : false;
}
bool platformUser(int *id, char *name, size_t name_size) {
    if (id) *id = 0;
    if (name && name_size) name[0] = 0;
    return false;
}
int platformAudioOpen(unsigned frames) { return hooks.audio_open ? hooks.audio_open(frames) : -1; }
int platformAudioWrite(int handle, const int16_t *interleaved) { return hooks.audio_write ? hooks.audio_write(handle, interleaved) : -1; }
void platformAudioClose(int handle) {
    if (hooks.audio_close) hooks.audio_close(handle);
}
int platformOpenUrl(const char *url) { return hooks.open_url ? hooks.open_url(url) : -1; }
void platformQuit(void) {
    if (hooks.quit) hooks.quit();
    exit(0);
}
void platformFatal(const char *message) {
    char line[512];
    snprintf(line, sizeof(line), "FATAL %s", message);
    platformLogLine(line);
    platformQuit();
}

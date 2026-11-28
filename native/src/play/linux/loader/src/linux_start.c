// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Akeno Gaming Hub contributors
//
// Program start for ordinary Linux executables (see linux_start.h).
#include "linux_start.h"
#include "diagnostics.h"
#include "linux_runtime.h"
#include <stdatomic.h>
#include <string.h>

// rsp = the prepared stack, rdx = 0 (no rtld_fini), rbp = 0 (outermost frame), then jump to the entry. _start never returns.
__asm__(".text\n"
        ".balign 16\n"
        ".globl linuxStartJump\n"
        "linuxStartJump:\n"
        "  movq %rsi, %rsp\n"
        "  xorl %edx, %edx\n"
        "  xorl %ebp, %ebp\n"
        "  jmp *%rdi\n");
void linuxStartJump(uintptr_t entry, uint64_t *stack) __attribute__((noreturn));

static const ElfExecutable *start_image;
#define EXIT_HANDLERS 64
static struct {
    void (*function)(void *);
    void *argument;
} handlers[EXIT_HANDLERS];
static _Atomic unsigned handler_count;
static atomic_flag handlers_ran = ATOMIC_FLAG_INIT;
static _Atomic bool handlers_enabled;

void linuxStartSetImage(const ElfExecutable *image) {
    start_image = image;
    atomic_store(&handler_count, 0);
    atomic_flag_clear(&handlers_ran);
    atomic_store(&handlers_enabled, image != NULL);
}

int linuxStartCxaAtexit(void (*function)(void *), void *argument, void *dso) {
    (void)dso;
    if (!atomic_load(&handlers_enabled) || !function) return 0;  // main-export path: recorded nowhere, as upstream
    unsigned slot = atomic_fetch_add(&handler_count, 1);
    if (slot >= EXIT_HANDLERS) {
        diagnosticsTrace("start.atexit=FULL dropped=%p", (void *)function);
        return 0;
    }
    handlers[slot].function = function;
    handlers[slot].argument = argument;
    return 0;
}

int linuxStartAtexit(void (*function)(void)) { return linuxStartCxaAtexit((void (*)(void *))function, NULL, NULL); }

void linuxStartRunExitHandlers(void) {
    if (!atomic_load(&handlers_enabled) || atomic_flag_test_and_set(&handlers_ran)) return;
    unsigned count = atomic_load(&handler_count);
    if (count > EXIT_HANDLERS) count = EXIT_HANDLERS;
    diagnosticsTrace("start.exit_handlers count=%u", count);
    while (count--)
        if (handlers[count].function) handlers[count].function(handlers[count].argument);
}

typedef void (*Initializer)(int, char **, char **);
static void runArray(uintptr_t table, unsigned count, int argc, char **argv, char **envp) {
    const uint64_t *entries = (const uint64_t *)table;
    for (unsigned i = 0; entries && i < count; ++i)
        if (entries[i] && entries[i] != UINT64_MAX) ((Initializer)(uintptr_t)entries[i])(argc, argv, envp);
}

int linuxStartLibcStartMain(int (*main)(int, char **, char **), int argc, char **argv, void (*init)(int, char **, char **), void (*fini)(void),
                            void (*rtld_fini)(void), void *stack_end) {
    (void)fini;
    (void)rtld_fini;
    (void)stack_end;
    char **envp = argv + argc + 1;
    const ElfExecutable *image = start_image;
    diagnosticsTrace("start.libc_start_main argc=%d init=%s preinit=%u init_array=%u", argc, init ? "callback" : image && image->init ? "dt_init" : "none",
                     image ? image->preinit_array_count : 0, image ? image->init_array_count : 0);
    if (init)
        init(argc, argv, envp);  // __libc_csu_init of a binary linked before glibc 2.34: it runs the arrays itself
    else if (image) {
        runArray(image->preinit_array, image->preinit_array_count, argc, argv, envp);
        if (image->init) ((Initializer)image->init)(argc, argv, envp);
        runArray(image->init_array, image->init_array_count, argc, argv, envp);
    }
    int rc = main(argc, argv, envp);
    diagnosticsTrace("start.main_returned rc=%d", rc);
    linuxRuntimeExit(rc);
}

#define START_ARGUMENTS 32
void linuxStartRun(uintptr_t entry, int argc, char **argv) {
    // What the kernel leaves at the stack pointer: argc, argv[], NULL, envp[], NULL, auxv pairs, AT_NULL. 16-byte aligned.
    static unsigned char random_bytes[16];
    static const char platform[] = "x86_64";
    uint64_t vector[1 + START_ARGUMENTS + 1 + LINUX_ENV_MAX_ENTRIES + 1 + 2 * 12] __attribute__((aligned(16)));
    unsigned n = 0;
    if (argc > START_ARGUMENTS) argc = START_ARGUMENTS;
    vector[n++] = (uint64_t)argc;
    for (int i = 0; i < argc; ++i) vector[n++] = (uint64_t)(uintptr_t)argv[i];
    vector[n++] = 0;
    char **environment = linuxRuntimeEnviron;
    for (unsigned i = 0; environment && environment[i] && i < LINUX_ENV_MAX_ENTRIES; ++i) vector[n++] = (uint64_t)(uintptr_t)environment[i];
    vector[n++] = 0;
    const ElfExecutable *image = start_image;
    uintptr_t bias = image ? (uintptr_t)image->base - (uintptr_t)image->layout.minimum_vaddr : 0;
    memcpy(random_bytes, (const void *)&linuxRuntimeStackGuard, sizeof(linuxRuntimeStackGuard));
    const uint64_t auxv[][2] = {
        {LINUX_AT_PAGESZ, 4096},
        {3 /* AT_PHDR */, image ? bias + image->layout.program_header_offset : 0},
        {4 /* AT_PHENT */, 56},
        {5 /* AT_PHNUM */, image ? image->layout.program_header_count : 0},
        {7 /* AT_BASE */, 0},
        {9 /* AT_ENTRY */, entry},
        {LINUX_AT_UID, LINUX_UID},
        {LINUX_AT_EUID, LINUX_UID},
        {LINUX_AT_SECURE, 0},
        {LINUX_AT_RANDOM, (uint64_t)(uintptr_t)random_bytes},
        {LINUX_AT_PLATFORM, (uint64_t)(uintptr_t)platform},
        {0 /* AT_NULL */, 0},
    };
    for (unsigned i = 0; i < sizeof(auxv) / sizeof(auxv[0]); ++i) {
        vector[n++] = auxv[i][0];
        vector[n++] = auxv[i][1];
    }
    diagnosticsTrace("start.enter entry=0x%llx argc=%d words=%u", (unsigned long long)entry, argc, n);
    linuxStartJump(entry, vector);
}

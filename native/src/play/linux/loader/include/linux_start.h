// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Akeno Gaming Hub contributors
//
// Starting an ordinary Linux executable (Akeno). PokeMMO's GraalVM image exports `main`, which game.c calls directly; a
// normal program does not, so it is entered at e_entry like a kernel would: glibc's _start reads argc, argv, envp and the
// auxiliary vector from the stack and calls __libc_start_main(main, argc, argv, init, fini, rtld_fini, stack_end), which
// the registry provides here. It runs the executable's initializers (DT_PREINIT_ARRAY, DT_INIT, DT_INIT_ARRAY; or the
// old-style `init` callback of binaries linked before glibc 2.34), then main, then exit with main's result.
#pragma once
#include "elf_executable.h"
#include <stdbool.h>
#include <stdint.h>

// The executable whose initializers __libc_start_main runs. Also enables exit handlers (atexit/__cxa_atexit), which the
// main-export path (PokeMMO) leaves off as upstream does. NULL clears.
void linuxStartSetImage(const ElfExecutable *image);
// Enters the executable at `entry` with argv (argc entries) and the runtime's environment. Never returns: the program ends
// through exit (which unwinds to the thread's linuxRuntimeRun context).
void linuxStartRun(uintptr_t entry, int argc, char **argv) __attribute__((noreturn));

// glibc entry points provided by the registry (linux_abi.c).
int linuxStartLibcStartMain(int (*main)(int, char **, char **), int argc, char **argv, void (*init)(int, char **, char **), void (*fini)(void),
                            void (*rtld_fini)(void), void *stack_end);
int linuxStartCxaAtexit(void (*function)(void *), void *argument, void *dso);
int linuxStartAtexit(void (*function)(void));
// Runs (once, newest first) the handlers registered since linuxStartSetImage; called by exit before stdio is flushed.
void linuxStartRunExitHandlers(void);

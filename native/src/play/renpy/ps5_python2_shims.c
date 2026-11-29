/* Akeno Gaming Hub - C library functions CPython 2.7 and Ren'Py 7's modules call that the PS5 title libc lacks.
 * Found by native/tools/renpy7.sh's link check (ps5-link). Weak, so that the title's own or another runtime's
 * definitions win. Each does what a sandboxed console can (after Dulcamara's src/core/renpy/ps5_libc.c,
 * GPL-3.0-or-later): the nearest call, or the error a POSIX system gives for what it cannot do.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <errno.h>
#include <stddef.h>

#define WEAK __attribute__((weak))

WEAK int akeno_renpy7_shims_present(void) { return 1; }

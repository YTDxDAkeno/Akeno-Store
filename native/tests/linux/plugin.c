// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Akeno Gaming Hub contributors
//
// Two small shared libraries for guest.c: built once as libakeno-plugin.so (linked, DT_NEEDED) and once with -DDYNAMIC as
// libakeno-dynamic.so (opened with dlopen). The constructor proves that the loader runs a library's initializers.
#include <stdlib.h>

static int offset = 1000;
__attribute__((constructor)) static void construct(void) { offset = 0; }

#ifdef DYNAMIC
int dynamic_twice(int value) { return value * 2 + offset; }
#else
int plugin_add(int a, int b) {
    char *scratch = malloc(8);  // the library's imports are bound to the runtime too
    free(scratch);
    return a + b + offset;
}
#endif

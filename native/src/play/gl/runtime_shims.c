// Akeno Gaming Hub - libc functions ps5-opengl's compiler references but the title's libc lacks.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Only debug paths of Mesa/ACO call these (disassembly through a pipe, syslog, temporary files);
// they fail cleanly, as in ps5-opengl's own native-app/runtime_shims.c (GPL-3.0-or-later), from
// which the four stubs are taken. Its stdout redirect and test-exit hooks are not used here.
#include <errno.h>
#include <stdio.h>

int mkstemps(char *template_name, int suffix_length)
{
    (void)template_name;
    (void)suffix_length;
    errno = ENOSYS;
    return -1;
}

void openlog(const char *identifier, int option, int facility)
{
    (void)identifier;
    (void)option;
    (void)facility;
}

FILE *popen(const char *command, const char *mode)
{
    (void)command;
    (void)mode;
    errno = ENOSYS;
    return NULL;
}

int pclose(FILE *stream)
{
    (void)stream;
    errno = ENOSYS;
    return -1;
}

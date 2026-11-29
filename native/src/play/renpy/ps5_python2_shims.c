/* Akeno Gaming Hub - C library functions CPython 2.7 and Ren'Py 7's modules call that the PS5 title libc lacks.
 * Found by native/tools/renpy7.sh's link check (ps5-link). Weak, so that the title's own or another runtime's
 * definitions win; ps5_python_shims.c (CPython 3.12's set: timegm, __flt_rounds, nl_langinfo, getpwnam, chroot,
 * closefrom, fchdir, link, symlink) is linked with it. Each does what a sandboxed console can (after Dulcamara's
 * src/core/renpy/ps5_libc.c, GPL-3.0-or-later): the nearest call, or the error a POSIX system gives for what it
 * cannot do. Name lookups (gethostbyname ...) answer "not found": Ren'Py needs the network only for updates.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <errno.h>
#include <netdb.h>
#include <runetype.h>
#include <stddef.h>
#include <sys/stat.h>
#include <sys/types.h>

#define WEAK __attribute__((weak))

/* <ctype.h>'s inline tolower/isalpha ask this for the locale (the SDK's headers have no thread-local locale); the
 * console's libc has the variable but not the call. */
#undef _CurrentRuneLocale
WEAK const _RuneLocale *__getCurrentRuneLocale(void)
{
    return _CurrentRuneLocale ? _CurrentRuneLocale : &_DefaultRuneLocale;
}

static int h_errno_value;
WEAK int *__h_errno(void) { return &h_errno_value; }

WEAK struct hostent *gethostbyname(const char *name)
{
    (void)name;
    h_errno_value = HOST_NOT_FOUND;
    return NULL;
}

WEAK struct hostent *gethostbyaddr(const void *address, socklen_t length, int type)
{
    (void)address, (void)length, (void)type;
    h_errno_value = HOST_NOT_FOUND;
    return NULL;
}

WEAK struct protoent *getprotobyname(const char *name) { (void)name; return NULL; }
WEAK struct servent *getservbyname(const char *name, const char *proto) { (void)name, (void)proto; return NULL; }
WEAK struct servent *getservbyport(int port, const char *proto) { (void)port, (void)proto; return NULL; }

WEAK char *ttyname(int fd)
{
    (void)fd;
    errno = ENOTTY;
    return NULL;
}

static mode_t mask = 022;
WEAK mode_t umask(mode_t value)
{
    const mode_t old = mask;
    mask = value & 0777;
    return old;
}

/* Akeno Gaming Hub - libc functions CPython 3.12 references that the PS5 title's libc does not export.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Found by linking libpython3.12.a (native/tools/renpy.sh ps5-python) into a test ELF. Weak, so another
 * shim set (Ruby's ps5_ruby_shims.c, the GL foundation's runtime_shims.c) wins.
 */
#include <errno.h>

#define WEAK __attribute__((weak))
#include <time.h>

/* timegm: declared by the SDK headers, missing in the title libc (CPython's own fallback then clashes
 * with the declaration). UTC broken-down time to seconds, days from the civil calendar (proleptic Gregorian). */
WEAK time_t timegm(struct tm *tm)
{
    long long year = (long long)tm->tm_year + 1900 + tm->tm_mon / 12;
    int month = tm->tm_mon % 12;
    if (month < 0)
    {
        month += 12;
        --year;
    }
    year -= month < 2; /* March-based year */
    const long long era = (year >= 0 ? year : year - 399) / 400;
    const long long yoe = year - era * 400;
    const long long doy = (153 * (month + (month > 1 ? -2 : 10)) + 2) / 5 + tm->tm_mday - 1;
    const long long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    const long long days = era * 146097 + doe - 719468;
    return (time_t)(days * 86400 + tm->tm_hour * 3600LL + tm->tm_min * 60LL + tm->tm_sec);
}

/* Processes, users, links and changing root do not exist for a game in Akeno's title: ENOSYS, as CPython
 * expects from a platform without them (os.link, os.symlink, os.chroot raise OSError). */
#include <stddef.h>
#include <sys/types.h>
WEAK int __flt_rounds(void) { return 1; } /* FLT_ROUNDS: round to nearest (the SSE default) */
WEAK char *nl_langinfo(int item) { (void)item; return (char *)"UTF-8"; } /* CODESET; Ren'Py works in UTF-8 */
WEAK void *getpwnam(const char *name) { (void)name; return NULL; }
WEAK int chroot(const char *path) { (void)path; errno = ENOSYS; return -1; }
WEAK void closefrom(int lowfd) { (void)lowfd; } /* only used after fork, which does not exist here */
WEAK int fchdir(int fd) { (void)fd; errno = ENOSYS; return -1; }
WEAK int link(const char *from, const char *to) { (void)from; (void)to; errno = ENOSYS; return -1; }
WEAK int symlink(const char *from, const char *to) { (void)from; (void)to; errno = ENOSYS; return -1; }

/* Akeno Gaming Hub - libc functions Ruby 3.1 references that the PS5 title's libc does not export.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Found by linking libruby-static.a (native/tools/mkxpz.sh ps5-ruby) into a test ELF. None of
 * them is needed by RGSS games: processes, users and file ownership do not exist for a game in
 * Akeno's title. They fail with ENOSYS, as Ruby expects from a platform without them.
 * Weak, so another shim set (the GL foundation's runtime_shims.c has popen/pclose) wins.
 */
#include <errno.h>
#include <stdio.h>
#include <sys/types.h>

#define WEAK __attribute__((weak))

WEAK int __flt_rounds(void) { return 1; } /* FLT_ROUNDS: round to nearest (the SSE default) */
WEAK char *nl_langinfo(int item) { (void)item; return (char *)"UTF-8"; } /* CODESET */
WEAK char *crypt(const char *key, const char *salt) { (void)key; (void)salt; errno = ENOSYS; return NULL; }
WEAK int chown(const char *path, uid_t owner, gid_t group) { (void)path; (void)owner; (void)group; errno = ENOSYS; return -1; }
WEAK mode_t umask(mode_t mask) { (void)mask; return 022; }
WEAK int setgid(gid_t gid) { (void)gid; errno = ENOSYS; return -1; }
WEAK void *getpwnam(const char *name) { (void)name; return NULL; }
WEAK void endpwent(void) {}
WEAK int execl(const char *path, const char *arg, ...) { (void)path; (void)arg; errno = ENOSYS; return -1; }
WEAK int execle(const char *path, const char *arg, ...) { (void)path; (void)arg; errno = ENOSYS; return -1; }
WEAK FILE *popen(const char *command, const char *mode) { (void)command; (void)mode; errno = ENOSYS; return NULL; }
WEAK int pclose(FILE *stream) { (void)stream; errno = ENOSYS; return -1; }

/* Akeno Gaming Hub - host check of the PS5 title's lstat/access fallback (ps5/runtime/sandbox.c).
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The "system" functions are this file's: they refuse with EPERM under /refused, as the console
 * does under /data for a process started by sceSystemServiceLoadExec, and pass everything else
 * to the real calls. */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

int __wrap_lstat(const char *path, struct stat *st);
int __wrap_access(const char *path, int mode);

static const char *base;

static const char *mapped(const char *path, char *out, size_t size)
{
    /* /refused/... is the test folder, but the "system" refuses lstat/access there. */
    snprintf(out, size, "%s%s", base, path + strlen("/refused"));
    return out;
}

int __real_lstat(const char *path, struct stat *st)
{
    if (strncmp(path, "/refused", 8) == 0)
    {
        errno = EPERM;
        return -1;
    }
    return lstat(path, st);
}

int __real_access(const char *path, int mode)
{
    if (strncmp(path, "/refused", 8) == 0)
    {
        errno = EPERM;
        return -1;
    }
    return access(path, mode);
}

/* stat() of a /refused path works, as on the console. */
int stat(const char *path, struct stat *st)
{
    char buffer[1024];
    if (strncmp(path, "/refused", 8) == 0)
        path = mapped(path, buffer, sizeof buffer);
    return fstatat(AT_FDCWD, path, st, 0);
}

static int failures, checks;
#define CHECK(c)                                                                                                       \
    do                                                                                                                 \
    {                                                                                                                  \
        ++checks;                                                                                                      \
        if (!(c))                                                                                                      \
        {                                                                                                              \
            ++failures;                                                                                                \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);                                               \
        }                                                                                                              \
    } while (0)

int main(void)
{
    char dir[] = "/tmp/akeno-sandbox-XXXXXX";
    if (!mkdtemp(dir))
        return 1;
    base = dir;
    char file[600];
    snprintf(file, sizeof file, "%s/game.ini", dir);
    FILE *f = fopen(file, "w");
    fputs("x", f);
    fclose(f);
    chmod(file, 0444);

    struct stat st;
    /* Refused by the "system": the wrapper answers through stat(). */
    CHECK(__wrap_lstat("/refused", &st) == 0 && S_ISDIR(st.st_mode));
    CHECK(__wrap_lstat("/refused/game.ini", &st) == 0 && S_ISREG(st.st_mode) && st.st_size == 1);
    CHECK(__wrap_access("/refused/game.ini", F_OK) == 0);
    CHECK(__wrap_access("/refused/game.ini", R_OK) == 0);
    CHECK(__wrap_access("/refused/game.ini", W_OK) == -1 && errno == EACCES); /* read-only file */
    CHECK(__wrap_access("/refused", X_OK) == 0);                              /* a folder can be entered */
    /* A missing file stays missing (the original refusal is reported). */
    errno = 0;
    CHECK(__wrap_lstat("/refused/missing", &st) == -1 && errno == EPERM);
    CHECK(__wrap_access("/refused/missing", F_OK) == -1 && errno == EPERM);
    /* Real answers pass unchanged. */
    CHECK(__wrap_lstat(file, &st) == 0 && S_ISREG(st.st_mode));
    errno = 0;
    CHECK(__wrap_lstat("/nonexistent-akeno-path", &st) == -1 && errno == ENOENT);
    CHECK(__wrap_access("/nonexistent-akeno-path", F_OK) == -1 && errno == ENOENT);
    CHECK(__wrap_access(file, F_OK) == 0);

    unlink(file);
    rmdir(dir);
    printf("sandbox: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}

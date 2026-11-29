/* Akeno Gaming Hub (not from ps5-openrct2) - lstat() and access() for a title without full /data rights.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * A PS5 title started again by sceSystemServiceLoadExec (Akeno's play mode) may stat() and open
 * files under /data, but lstat() answers EPERM and access() fails although the path exists
 * (console test 29.11.2026: EasyRPG "Invalid --project-path", Wine moved its prefix away).
 * tools/ps5-link sends the title's lstat and access calls here: every library linked into the
 * eboot (EasyRPG, the JVM, libc++'s std::filesystem, QuickJS, Akeno) then sees the file as the
 * hub does. A real answer (success, ENOENT, ENOTDIR ...) is passed on unchanged; only a refusal
 * falls back to stat(). There are no symbolic links a title could create under /data, so
 * stat() and lstat() describe the same file there. Modules loaded at run time (Wine's ntdll.prx)
 * keep the system's own functions. */
#include <errno.h>
#include <sys/stat.h>
#include <unistd.h>

int __real_lstat(const char *path, struct stat *st);
int __real_access(const char *path, int mode);

static int refused(int error)
{
    return error == EPERM || error == EACCES || error == ENOSYS;
}

int __wrap_lstat(const char *path, struct stat *st)
{
    int result = __real_lstat(path, st);
    if (result != 0 && refused(errno))
    {
        const int saved = errno;
        result = stat(path, st);
        if (result != 0)
            errno = saved;
    }
    return result;
}

int __wrap_access(const char *path, int mode)
{
    int result = __real_access(path, mode);
    if (result != 0 && refused(errno))
    {
        const int saved = errno;
        struct stat st;
        if (stat(path, &st) != 0)
        {
            errno = saved;
            return -1;
        }
        /* The sandbox has no users: the owner's bits decide, as for the title's own files. */
        if (((mode & W_OK) && !(st.st_mode & S_IWUSR)) || ((mode & X_OK) && !(st.st_mode & S_IXUSR) && !S_ISDIR(st.st_mode)))
        {
            errno = EACCES;
            return -1;
        }
        result = 0;
    }
    return result;
}

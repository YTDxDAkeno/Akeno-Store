// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Akeno Gaming Hub contributors
//
// A small Linux program, built against the host's glibc, that Akeno's Linux runtime must run unchanged (make linux-test):
// stdio, files and folders, pthreads with a mutex and a condition variable, a constructor, atexit, the environment, errno,
// a library it links against (DT_NEEDED, bundled in lib/) and one it opens with dlopen. Each check prints "ok <name>"; the
// program ends with exit(7) so the runner can see that the status came through.
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

int plugin_add(int a, int b);  // libakeno-plugin.so, a DT_NEEDED entry

static int failures;
static void check(int condition, const char *name) {
    printf("%s %s\n", condition ? "ok" : "FAIL", name);
    if (!condition) ++failures;
}

static int constructed;
__attribute__((constructor)) static void construct(void) { constructed = 42; }

static void at_exit(void) {
    printf("ok atexit\n");
    fflush(stdout);
}

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t ready = PTHREAD_COND_INITIALIZER;
static long counter;
static int started;
static void *worker(void *argument) {
    pthread_mutex_lock(&lock);
    ++started;
    pthread_cond_broadcast(&ready);
    pthread_mutex_unlock(&lock);
    for (int i = 0; i < 10000; ++i) {
        pthread_mutex_lock(&lock);
        ++counter;
        pthread_mutex_unlock(&lock);
    }
    return argument;
}

int main(int argc, char **argv) {
    check(argc == 3 && !strcmp(argv[1], "eins") && !strcmp(argv[2], "zwei"), "arguments");
    check(argv[0] && strstr(argv[0], "guest") != NULL, "argv0");
    check(constructed == 42, "constructor");
    check(atexit(at_exit) == 0, "atexit-register");
    const char *home = getenv("HOME"), *hint = getenv("AKENO_TEST");
    check(home && *home == '/', "home");
    check(hint && !strcmp(hint, "ja"), "environment");

    // Files: write, read back, seek, stat, rename, unlink.
    FILE *file = fopen("/tmp/akeno-guest.txt", "w");
    check(file != NULL, "fopen-write");
    if (file) {
        fprintf(file, "Zeile %d: %s %.2f\n", 1, "Akeno", 3.25);
        fputs("zweite Zeile\n", file);
        fclose(file);
    }
    char line[128] = "";
    file = fopen("/tmp/akeno-guest.txt", "r");
    check(file && fgets(line, sizeof line, file) && !strcmp(line, "Zeile 1: Akeno 3.25\n"), "fgets");
    if (file) {
        fseek(file, 0, SEEK_END);
        check(ftell(file) == 33, "ftell");
        fclose(file);
    }
    struct stat info;
    check(stat("/tmp/akeno-guest.txt", &info) == 0 && info.st_size == 33 && S_ISREG(info.st_mode), "stat");
    check(rename("/tmp/akeno-guest.txt", "/tmp/akeno-guest-2.txt") == 0, "rename");
    errno = 0;
    check(fopen("/tmp/akeno-guest.txt", "r") == NULL && errno == ENOENT, "errno-enoent");
    check(unlink("/tmp/akeno-guest-2.txt") == 0, "unlink");

    // Folders: create, list, remove; the game folder is readable.
    check(mkdir("/tmp/ordner", 0755) == 0 || errno == EEXIST, "mkdir");
    file = fopen("/tmp/ordner/a.txt", "w");
    if (file) fclose(file);
    DIR *folder = opendir("/tmp/ordner");
    int seen = 0;
    for (struct dirent *entry; folder && (entry = readdir(folder));) seen += !strcmp(entry->d_name, "a.txt");
    if (folder) closedir(folder);
    check(seen == 1, "readdir");
    unlink("/tmp/ordner/a.txt");
    check(rmdir("/tmp/ordner") == 0, "rmdir");
    char cwd[256] = "";
    check(getcwd(cwd, sizeof cwd) && !strcmp(cwd, "/game"), "getcwd");
    check(access("data/hallo.txt", R_OK) == 0, "game-data");

    // Threads.
    pthread_t threads[4];
    for (int i = 0; i < 4; ++i) pthread_create(&threads[i], NULL, worker, (void *)(long)i);
    pthread_mutex_lock(&lock);
    while (started < 4) pthread_cond_wait(&ready, &lock);
    pthread_mutex_unlock(&lock);
    long joined = 0;
    for (int i = 0; i < 4; ++i) {
        void *result = NULL;
        pthread_join(threads[i], &result);
        joined += (long)result;
    }
    check(counter == 40000 && joined == 6, "pthreads");

    // Memory and formatting.
    char *text = malloc(16);
    text = realloc(text, 4096);
    snprintf(text, 4096, "%lld|%x|%s|%5.1f", 1234567890123LL, 0xbeef, "ok", 2.5);
    check(!strcmp(text, "1234567890123|beef|ok|  2.5"), "snprintf");
    free(text);

    // Libraries: the linked one and one opened at run time.
    check(plugin_add(40, 2) == 42, "needed-library");
    void *handle = dlopen("libakeno-dynamic.so", RTLD_NOW);
    int (*twice)(int) = handle ? (int (*)(int))dlsym(handle, "dynamic_twice") : NULL;
    check(twice && twice(21) == 42, "dlopen");

    printf("%s\n", failures ? "SOME CHECKS FAILED" : "ALL CHECKS PASSED");
    fflush(stdout);
    exit(failures ? 1 : 7);
}

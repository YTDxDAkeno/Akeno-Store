// Akeno Gaming Hub - the glibc functions ordinary Linux games import beyond PokeMMO's client (linux_libc_games.c), called
// the way SuperTux, OpenTTD, Neverball, SuperTuxKart and Godot call them. Run by tests/linux/run.sh inside the loader.
// SPDX-License-Identifier: GPL-3.0-or-later
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <math.h>
#include <semaphore.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/select.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <wchar.h>

static int failures;
static void check(int condition, const char *what) {
    printf("%s %s\n", condition ? "ok" : "FAIL", what);
    if (!condition) ++failures;
}
static int not_dot(const struct dirent *entry) { return entry->d_name[0] != '.'; }

int main(void) {
    volatile float angle = 0.5f;
    float s, c;
    sincosf(angle, &s, &c);
    check(fabsf(s - 0.4794255f) < 1e-5f && fabsf(c - 0.8775826f) < 1e-5f && fabsf(atan2f(1.0f, 1.0f) - 0.7853982f) < 1e-5f &&
              lroundf(2.5f) == 3 && fabs(log10(1000.0) - 3.0) < 1e-12,
          "libm (float and double)");
    check(fabs(strtod("3.25e2", NULL) - 325.0) < 1e-9 && strncasecmp("SuperTux", "supertuxkart", 8) == 0 && strcasestr("OpenTTD", "ttd"),
          "strtod, strncasecmp, strcasestr");
    char word[6];
    check(strlcpy(word, "Neverball", sizeof word) == 9 && !strcmp(word, "Never"), "strlcpy truncates");
    wchar_t wide[16];
    check(mbstowcs(wide, "Akeno", 16) == 5 && wcsncmp(wide, L"Akeno", 5) == 0 && wcsstr(wide, L"ken"), "mbstowcs, wcsncmp, wcsstr");

    check(setenv("AKENO_GAME", "eins", 1) == 0 && !strcmp(getenv("AKENO_GAME"), "eins"), "setenv adds");
    check(setenv("AKENO_GAME", "zwei", 0) == 0 && !strcmp(getenv("AKENO_GAME"), "eins"), "setenv keeps without overwrite");
    check(setenv("AKENO_GAME", "drei", 1) == 0 && !strcmp(getenv("AKENO_GAME"), "drei"), "setenv replaces");
    check(unsetenv("AKENO_GAME") == 0 && !getenv("AKENO_GAME") && getenv("HOME"), "unsetenv removes only that one");

    sem_t semaphore;
    sem_init(&semaphore, 0, 1);
    int value = -1;
    struct timespec deadline;
    clock_gettime(CLOCK_REALTIME, &deadline);
    deadline.tv_nsec += 20 * 1000 * 1000;
    if (deadline.tv_nsec >= 1000000000) deadline.tv_sec += 1, deadline.tv_nsec -= 1000000000;
    check(sem_trywait(&semaphore) == 0 && sem_trywait(&semaphore) == -1 && errno == EAGAIN, "sem_trywait");
    check(sem_timedwait(&semaphore, &deadline) == -1 && errno == ETIMEDOUT, "sem_timedwait times out");
    sem_post(&semaphore);
    check(sem_getvalue(&semaphore, &value) == 0 && value == 1, "sem_getvalue");
    sem_destroy(&semaphore);

    int pipe_fds[2];
    check(pipe(pipe_fds) == 0, "pipe");
    fd_set readable;
    FD_ZERO(&readable);
    FD_SET(pipe_fds[0], &readable);
    struct timeval zero = {0, 0};
    check(select(pipe_fds[0] + 1, &readable, NULL, NULL, &zero) == 0, "select: nothing to read yet");
    if (write(pipe_fds[1], "x", 1) != 1) check(0, "write to pipe");
    FD_ZERO(&readable);
    FD_SET(pipe_fds[0], &readable);
    struct timeval wait = {1, 0};
    check(select(pipe_fds[0] + 1, &readable, NULL, NULL, &wait) == 1 && FD_ISSET(pipe_fds[0], &readable), "select: readable");

    char name[] = "/tmp/akeno-XXXXXX";
    int fd = mkstemp(name);
    check(fd >= 0 && strncmp(name, "/tmp/akeno-", 11) == 0 && strcmp(name + 11, "XXXXXX") && write(fd, "ok", 2) == 2, "mkstemp");
    if (fd >= 0) close(fd);
    struct dirent **entries = NULL;
    int count = scandir("/tmp", &entries, not_dot, alphasort);
    int found = 0;
    for (int i = 0; i < count; ++i) {
        found |= !strcmp(entries[i]->d_name, name + 5);
        free(entries[i]);
    }
    free(entries);
    check(count >= 1 && found, "scandir with filter and alphasort");
    unlink(name);

    unsigned char address[4] = {192, 168, 1, 20};
    char text[INET_ADDRSTRLEN];
    check(inet_ntop(AF_INET, address, text, sizeof text) && !strcmp(text, "192.168.1.20"), "inet_ntop");

    check(signal(SIGPIPE, SIG_IGN) == SIG_DFL && signal(SIGPIPE, SIG_DFL) == SIG_IGN, "signal records dispositions");
    check(fork() == -1 && errno == EAGAIN, "fork is refused (one process per title)");
    check(waitpid(-1, NULL, WNOHANG) == -1 && errno == ECHILD, "waitpid: no children");
    time_t moment = 86400 * 365;
    struct tm *broken = gmtime(&moment);
    check(broken && broken->tm_year == 71 && broken->tm_yday == 0, "gmtime");
    check(usleep(1000) == 0, "usleep");
    if (failures) {
        printf("GAMES FAILED %d\n", failures);
        return 1;
    }
    printf("GAMES CHECKS PASSED\n");
    return 0;
}

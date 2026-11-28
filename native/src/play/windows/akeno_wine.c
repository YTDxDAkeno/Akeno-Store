/* SPDX-License-Identifier: LGPL-2.1-or-later */
/*
 * Akeno Gaming Hub - Wine's own Unix side inside Akeno's title (PS5).
 *
 * Adapted from Prospero Win's native/wine64_main.c at tag v0.3.0 (commit
 * 404cac6ebbb236d2486d2796fd28b9bd39f2caa6), Copyright the prospero-win
 * contributors, LGPL-2.1-or-later. What is kept is the game path of that file:
 * load ntdll.prx, register the title's sinks (frames, input, XInput pad, audio,
 * display release, stderr), prepare the prefix and environment, enter
 * __wine_main on its own thread and drive VideoOut, the DualSense, USB keyboard
 * and mouse, the on-screen keyboard and the in-game menu from this thread.
 *
 * Changed for Akeno: no launcher (Akeno's hub is the launcher), no /data
 * helper (Akeno runs with the /data its loader gives it; it does not change
 * the process's credentials), no unattended script mode, no ps5log client and
 * no second player. The runtime is the shared component under /data/akeno
 * instead of /app0/win, the profile comes from Akeno's library, and leaving
 * the program goes back to Akeno's hub through the caller.
 */
#define _DEFAULT_SOURCE 1
#include "akeno_wine.h"

#include "pw_wine_start.h"
#include "pw_game_menu.h"
#include "pw_present.h"
#include "pw_spinner.h"
#include "pw_tsc_calibrate.h"
#include "pw_osk.h"
#include "pw_audio_ps5.h"
#include "pw_pad_ps5.h"
#include "pw_hid_ps5.h"
#include "pw_osk_ps5.h"
#include "pw_videoout_ps5.h"
#include "pw_wine_display.h"
#include "pw_wine_prefix.h"
#include "../include/prospero_win.h"

#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

int32_t sceKernelLoadStartModule(const char *path, size_t argc, const void *argv, uint32_t flags,
                                 const void *option, int *result);
int sceKernelGetModuleInfo(int32_t handle, void *info);

/* Stages akeno_wine_run returns, negated. */
enum { AKENO_WINE_CONFIG = 1, AKENO_WINE_PROFILE, AKENO_WINE_ZINK, AKENO_WINE_LOAD, AKENO_WINE_START };

enum { MAX_FRAME = 1920 * 1200 * 4, TICK_US = 16000, TICKS_PER_S = 60, CLOSE_WAIT_S = 5, CLOSE_HOLD_S = 3,
       QUIESCE_MS = 500, SPINNER_DELAY_MS = 500, SPINNER_STEP_MS = 83, PRESENTING_MS = 1000 };
enum { PAD_CREATE = 0x1u, PAD_OPTIONS = 0x8u, PAD_CROSS = 0x4000u, PAD_CLOSE = PAD_OPTIONS | PAD_CREATE };
/* The pad core needs a key map to open; bindings come from the profile. */
static const PwPadKeyMap pad_open_map[] = { { PAD_CROSS, 0x20, 0, 0, "cross" } };

static const struct akeno_wine_config *cfg;

static void say(const char *format, ...) __attribute__((format(printf, 1, 2)));
static void say(const char *format, ...)
{
    char line[1024];
    va_list args;

    va_start(args, format);
    vsnprintf(line, sizeof(line), format, args);
    va_end(args);
    if (cfg && cfg->log) cfg->log(line);
}

static uint64_t now_ns(void)
{
    struct timespec value;

    if (clock_gettime(CLOCK_MONOTONIC, &value) != 0) return 0u;
    return (uint64_t)value.tv_sec * 1000000000u + (uint64_t)value.tv_nsec;
}

static uint64_t calibration_clock(void *context) { (void)context; return now_ns(); }
static uint64_t calibration_tsc(void *context) { (void)context; return __builtin_ia32_rdtsc(); }

/* ---- Wine's stderr sink, one line per text line ---------------------------- */

static char sink_line[1024];
static size_t sink_used;
static pthread_mutex_t sink_lock = PTHREAD_MUTEX_INITIALIZER;
static volatile unsigned long sink_calls;

static void wine_output_sink(const char *str, size_t len)
{
    sink_calls++;
    pthread_mutex_lock(&sink_lock);
    for (size_t i = 0; i < len; i++) {
        if (str[i] == '\n' || sink_used == sizeof(sink_line) - 1) {
            sink_line[sink_used] = 0;
            say("WINE %s", sink_line);
            sink_used = 0;
            if (str[i] == '\n') continue;
        }
        sink_line[sink_used++] = str[i];
    }
    pthread_mutex_unlock(&sink_lock);
}

/* ---- frames, the display hand-over to Vulkan, sound ------------------------ */

static PwWineFrameBox frames;
static uint8_t *frame_shown;

static int wine_present(void *context, const void *bgra, uint32_t width, uint32_t height, uint32_t stride)
{
    (void)context;
    return pw_wine_frame_box_put(&frames, bgra, width, height, stride);
}

static int display_request, display_closed;
static void *(*wine_dlsym_fn)(void *, const char *);
static PwOskPs5 osk_ps5;

/* Drains a Vulkan game's last flips before the process is replaced (Prospero
 * Win measured a title stuck at "Closing" without it). */
static void display_quiesce(const char *reason)
{
    int (*quiesce)(unsigned, unsigned *, int *);
    unsigned waited = 0;
    int pending = 0;

    pw_osk_ps5_close(&osk_ps5);
    if (!__atomic_load_n(&display_closed, __ATOMIC_ACQUIRE) || !wine_dlsym_fn) return;
    quiesce = (int (*)(unsigned, unsigned *, int *))(uintptr_t)wine_dlsym_fn(NULL, "pw_videoout_quiesce");
    if (!quiesce) return;
    int status = quiesce(QUIESCE_MS, &waited, &pending);
    say("akeno-wine display quiesce reason=%s status=%d waited_ms=%u pending=%d", reason, status, waited, pending);
}

static int wine_release_display(void *context)
{
    (void)context;
    __atomic_store_n(&display_request, 1, __ATOMIC_RELEASE);
    for (int waited = 0; waited < 5000; waited++) {
        if (__atomic_load_n(&display_closed, __ATOMIC_ACQUIRE)) return 0;
        usleep(1000);
    }
    return -1;
}

_Static_assert(PW_WINE_AUDIO_GRAIN == PW_AUDIO_PS5_GRAIN && PW_WINE_AUDIO_RATE == PW_AUDIO_PS5_RATE,
               "Wine's audio grain is the port's");
static PwAudioPs5Ops audio_ops;
static int audio_port = -1;
static volatile unsigned long audio_grains;

static int wine_audio(void *context, const int16_t *grain)
{
    (void)context;
    audio_grains++;
    return audio_ops.output(audio_port, grain) < 0 ? -1 : 0;
}

/* While a game loads it shows nothing for seconds: a spinner until its first
 * frame with content, or until it presented with Vulkan for a second. */
typedef struct Loading {
    int content;
    uint32_t *pixels;
    uint32_t step;
    uint64_t next_ns, presenting_since;
} Loading;

static void loading_done(Loading *loading, const char *by)
{
    if (loading->content) return;
    loading->content = 1;
    say("akeno-wine loading done by=%s spinner_steps=%u", by, loading->step);
}

static const PwPresentFrame *loading_frame(Loading *loading, uint64_t now, uint64_t started, PwPresentFrame *frame)
{
    if (loading->content || now - started < SPINNER_DELAY_MS * 1000000ull || now < loading->next_ns) return NULL;
    if (!loading->pixels) {
        void *pixels = mmap(NULL, (size_t)PW_SPINNER_WIDTH * PW_SPINNER_HEIGHT * 4, PROT_READ | PROT_WRITE,
                            MAP_PRIVATE | MAP_ANON, -1, 0);
        if (pixels == MAP_FAILED) {
            loading_done(loading, "no-memory");
            return NULL;
        }
        loading->pixels = pixels;
    }
    pw_spinner_draw(loading->pixels, PW_SPINNER_WIDTH, PW_SPINNER_HEIGHT, PW_SPINNER_WIDTH, loading->step++);
    loading->next_ns = now + SPINNER_STEP_MS * 1000000ull;
    *frame = (PwPresentFrame){ (const uint8_t *)loading->pixels, PW_SPINNER_WIDTH, PW_SPINNER_HEIGHT,
                               PW_SPINNER_WIDTH * 4, PW_PRESENT_BGRX8 };
    return frame;
}

static int loading_admits(Loading *loading, const PwPresentView *view)
{
    if (!loading->content && !pw_spinner_frame_blank(view->pixels, view->width, view->height, view->stride))
        loading_done(loading, "frame");
    return loading->content;
}

/* GDI frames once Vulkan owns the video output, shown through libvulkan.prx. */
typedef struct VulkanFrames {
    int resolved;
    int (*idle)(void);
    int (*show_tiled)(const void *, uint64_t, uint32_t, uint32_t);
    uint32_t *tiled;
    uint64_t shown, busy, failed;
} VulkanFrames;

static void vulkan_frames_resolve(VulkanFrames *vf)
{
    vf->resolved = 1;
    if (wine_dlsym_fn) {
        vf->idle = (int (*)(void))(uintptr_t)wine_dlsym_fn(NULL, "pw_videoout_idle");
        vf->show_tiled = (int (*)(const void *, uint64_t, uint32_t, uint32_t))(uintptr_t)wine_dlsym_fn(
            NULL, "pw_videoout_show_tiled");
    }
    if (vf->idle && vf->show_tiled) {
        void *tiled = mmap(NULL, PW_VIDEOOUT_PS5_FRAME_BYTES, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
        vf->tiled = tiled == MAP_FAILED ? NULL : tiled;
    }
    say("akeno-wine vulkan frames idle=%d show=%d buffer=%d", vf->idle != NULL, vf->show_tiled != NULL,
        vf->tiled != NULL);
}

static int vulkan_frames_flip(VulkanFrames *vf, const PwPresentFrame *frame, int scaling)
{
    if (pw_videoout_ps5_draw_scaled(frame, scaling, 0x000000u, vf->tiled) != PW_OK) {
        vf->failed++;
        return 0;
    }
    int status = vf->show_tiled(vf->tiled, PW_VIDEOOUT_PS5_FRAME_BYTES, PW_VIDEOOUT_PS5_WIDTH,
                                PW_VIDEOOUT_PS5_HEIGHT);
    if (status == 0) vf->shown++;
    else if (status == 1) vf->busy++;
    else if (!vf->failed++) say("akeno-wine vulkan frames show failed=%d", status);
    return status == 0;
}

static int vulkan_frames_show(VulkanFrames *vf, uint64_t *sequence, int scaling, Loading *loading, uint64_t now,
                              uint64_t started)
{
    PwPresentView view;
    PwPresentFrame spinner;
    const PwPresentFrame *next;

    if (!vf->tiled) return 0;
    if (!vf->idle()) {
        if (!loading->presenting_since) loading->presenting_since = now;
        else if (now - loading->presenting_since >= PRESENTING_MS * 1000000ull) loading_done(loading, "vulkan");
        return 0;
    }
    loading->presenting_since = 0;
    if (pw_wine_frame_box_take(&frames, sequence, frame_shown, MAX_FRAME, &view) == 1 && loading_admits(loading, &view)) {
        const PwPresentFrame frame = { view.pixels, view.width, view.height, view.stride, PW_PRESENT_BGRX8 };
        return vulkan_frames_flip(vf, &frame, scaling);
    }
    if ((next = loading_frame(loading, now, started, &spinner))) return vulkan_frames_flip(vf, next, PW_PRESENT_SCALE_FIT);
    return 0;
}

/* ---- fd 1 and fd 2 -> the log ------------------------------------------------ */

/* The in-process wineserver writes errors with fprintf(stderr) and a console
 * program's output reaches fd 1; a title shows neither. Each becomes one end
 * of a socket pair whose lines a thread forwards (pipe() is not available and
 * dup2 onto fd 2 is refused, as Prospero Win measured). */
typedef struct FdForward { int reader; const char *tag; } FdForward;

static void *forward_fd(void *arg)
{
    const FdForward *forward = arg;
    char buffer[1024];
    size_t used = 0;

    for (;;) {
        ssize_t got = read(forward->reader, buffer + used, sizeof(buffer) - 1 - used);
        if (got <= 0) break;
        used += (size_t)got;
        for (;;) {
            char *newline = memchr(buffer, '\n', used);
            if (!newline && used < sizeof(buffer) - 1) break;
            size_t line = newline ? (size_t)(newline - buffer) : used;
            buffer[line] = 0;
            if (line && buffer[line - 1] == '\r') buffer[line - 1] = 0;
            say("%s %s", forward->tag, buffer);
            line += newline ? 1u : 0u;
            memmove(buffer, buffer + line, used - line);
            used -= line;
        }
    }
    return NULL;
}

static int capture_fd(int fd, FdForward *forward)
{
    int pair[2];
    pthread_t thread;

    close(fd);
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, pair) != 0) return -1;
    if (pair[0] == fd || pair[1] == fd) {
        forward->reader = pair[0] == fd ? pair[1] : pair[0];
    } else {
        forward->reader = pair[0];
        if (dup2(pair[1], fd) != fd) return -3;
    }
    return pthread_create(&thread, NULL, forward_fd, forward) ? -4 : 0;
}

/* ---- leaving ------------------------------------------------------------------- */

static void leave(const char *reason)
{
    display_quiesce(reason);
    say("akeno-wine leave reason=%s sink_calls=%lu audio_grains=%lu", reason, sink_calls, audio_grains);
    if (cfg && cfg->leave) cfg->leave(reason);
    _exit(0);
}

/* Wine ends the process with exit() when its last program ends. */
static void on_exit_report(void) { leave("wine-exit"); }

/* Until Wine installs its own handlers, a fault inside ntdll would end the
 * process silently: report where it happened relative to ntdll's segments
 * (RIP at the ucontext offset Prospero Win measured, 224). */
static PwWineStart *fault_start;

static void early_fault(int sig, siginfo_t *info, void *opaque)
{
    uint64_t rip = 0, offset = 0;
    int segment = -1;
    char line[160];

    memcpy(&rip, (const uint8_t *)opaque + 224, sizeof(rip));
    for (uint32_t i = 0; fault_start && i < fault_start->segment_count; i++) {
        uint64_t base = (uint64_t)(uintptr_t)fault_start->segments[i].address;
        if (rip >= base && rip < base + fault_start->segments[i].size) {
            segment = (int)i;
            offset = rip - base;
            break;
        }
    }
    snprintf(line, sizeof(line), "akeno-wine fault signal=%d address=%p rip=%#llx ntdll_segment=%d offset=%#llx", sig,
             info ? info->si_addr : NULL, (unsigned long long)rip, segment, (unsigned long long)offset);
    if (cfg && cfg->log) cfg->log(line);
    _exit(3);
}

static void install_early_fault_report(PwWineStart *start)
{
    struct sigaction action;

    fault_start = start;
    memset(&action, 0, sizeof(action));
    action.sa_sigaction = early_fault;
    action.sa_flags = SA_SIGINFO;
    sigemptyset(&action.sa_mask);
    sigaction(SIGSEGV, &action, NULL);
    sigaction(SIGBUS, &action, NULL);
    sigaction(SIGILL, &action, NULL);
    sigaction(SIGABRT, &action, NULL);
}

/* ---- the start sequence's PS5 bindings ----------------------------------------- */

static int set_env(const char *name, const char *value) { return setenv(name, value, 1); }

struct thread_start { void (*entry)(void *); void *arg; };

static void *thread_trampoline(void *opaque)
{
    struct thread_start start = *(struct thread_start *)opaque;

    free(opaque);
    say("akeno-wine thread entered, calling __wine_main");
    start.entry(start.arg);
    say("akeno-wine __wine_main returned");
    return NULL;
}

static int start_thread(void (*entry)(void *), void *arg, size_t stack_bytes)
{
    pthread_attr_t attr;
    pthread_t thread;
    struct thread_start *start = malloc(sizeof(*start));
    int status;

    if (!start) return -1;
    start->entry = entry;
    start->arg = arg;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, stack_bytes);
    status = pthread_create(&thread, &attr, thread_trampoline, start);
    pthread_attr_destroy(&attr);
    if (status) free(start);
    return status;
}

static void hid_log(const char *line) { say("akeno-wine hid %s", line); }
static void osk_log(const char *line) { say("akeno-wine osk %s", line); }

/* [input] preset = <name>: <input_dir>/<name>.input, then the profile's own lines. */
static int load_input(const PwGameProfile *game, PwGameInput *input)
{
    int status = PW_OK;

    pw_game_input_init(input);
    if (game->input.preset[0] && cfg->input_dir) {
        char path[512];
        FILE *file;
        static uint8_t text[PW_APP_PROFILE_MAX_BYTES];
        size_t length = 0;

        snprintf(path, sizeof(path), "%s/%s.input", cfg->input_dir, game->input.preset);
        if ((file = fopen(path, "rb"))) {
            length = fread(text, 1, sizeof(text), file);
            fclose(file);
            status = pw_game_input_parse(text, length, input);
        } else {
            status = PW_ERR_NOT_FOUND;
        }
    }
    pw_game_input_overlay(input, &game->input);
    pw_game_input_default_mode(input);
    return status;
}

/* ---- one program ---------------------------------------------------------------- */

int akeno_wine_run(const struct akeno_wine_config *config)
{
    static PwGameProfile game;
    static char ntdll_dir[512], ntdll_path[512], prefix[512], radv_cache[512], desktop[24], view[8] = "window";
    enum { FIXED_ENV = 7, PROFILE_ENV = 3 + PW_GAME_GRAPHICS_ENV_MAX + PW_GAME_RUNTIME_ENV_MAX + PW_GAME_CPU_ENV_MAX +
                                      PW_GAME_CLOCK_ENV_MAX + PW_GAME_DEBUG_ENV_MAX };
    static PwWineStartEnv extra[FIXED_ENV + PROFILE_ENV] = {
        { "WINEDEBUG", "err+all,+loaddll,+process" },
        /* the i386 program runs in this process through WoW64; otherwise Wine
         * would start it from start.exe in a new process, which a title cannot */
        { "WINEARCH", "wow64" },
        { "HOME", prefix },
        { "USER", "prospero" },             /* the user prefixes are made for (C:\users\prospero) */
        { "WINE_PS5_TRACE_STARTUP", "1" },
        { "WINE_PS5_VIEW", view },
        { "MESA_SHADER_CACHE_DIR", radv_cache },
    };
    _Static_assert(FIXED_ENV + PROFILE_ENV <= PW_WINE_START_MAX_ENV, "more environment than pw_wine_start sets");
    static const char *wine_argv[2 + PW_WINE_LAUNCH_WORDS + 1] = { "wine" };
    static char argument_words[PW_APP_ARGUMENTS_CAPACITY];
    static char effective_dll_overrides[PW_APP_DLL_OVERRIDES_CAPACITY + sizeof(";opengl32=n")];
    static const PwWineStartOps ops = { sceKernelLoadStartModule, sceKernelGetModuleInfo, set_env, start_thread };
    static PwWineStartConfig start_config = {
        .ntdll_path = ntdll_path, .ntdll_dir = ntdll_dir, .prefix = prefix,
        .extra_env = extra, .extra_env_count = FIXED_ENV,
        .argc = 2, .argv = wine_argv, .stack_bytes = 16u << 20,
    };
    static PwWineStart start;
    static PwVideoOutPs5 video;
    static PwPadPs5 pad, game_pad;
    static PwHidPs5 hid;
    static PwGameInput game_input;
    static PwGameMenu game_menu;
    static PwOsk osk;
    static FdForward forward_stderr = { -1, "WINESERVER" }, forward_stdout = { -1, "STDOUT" };
    int (*post_input)(const PwWineInput *) = NULL;
    void (*set_pad)(const PwWinePad *) = NULL;
    int (*rumble)(uint32_t *, uint32_t *) = NULL;
    void (*set_menu)(const struct pw_title_menu *) = NULL;
    PwWinePointer pointer = { 0, 0 };
    PwPadPs5Ops pad_ops;
    VulkanFrames vulkan_frames = { 0 };
    Loading loading = { 0 };
    int scaling = PW_PRESENT_SCALE_FIT, status, video_status = PW_ERR_STATE, pad_status = PW_ERR_STATE;
    int hid_status = PW_ERR_STATE, osk_status = PW_ERR_STATE;
    uint64_t shown_sequence = 0, shown = 0, posted = 0, refused = 0, vibrations = 0;
    uint64_t close_requested = 0, combo_ticks = 0, started = now_ns();

    cfg = config;
    if (!config || !config->ntdll || !config->runtime || !config->prefix || !config->profile || !config->leave)
        return -AKENO_WINE_CONFIG;
    pw_hid_ps5_preload(hid_log);
    pw_osk_ps5_preload(osk_log);
    status = pw_game_profile_parse((const uint8_t *)config->profile, config->profile_length, &game);
    if (status != PW_OK) {
        say("akeno-wine profile refused: %s", pw_result_name(status));
        return -AKENO_WINE_PROFILE;
    }
    snprintf(prefix, sizeof(prefix), "%s", config->prefix);
    snprintf(radv_cache, sizeof(radv_cache), "%s", config->cache ? config->cache : config->prefix);
    snprintf(ntdll_path, sizeof(ntdll_path), "%s", config->ntdll);
    snprintf(ntdll_dir, sizeof(ntdll_dir), "%s", config->ntdll);
    if (strrchr(ntdll_dir, '/')) *strrchr(ntdll_dir, '/') = 0;
    wine_argv[1] = game.app.executable;

    /* The profile: scaling, view, desktop, DLL overrides, graphics, CPU and clock. */
    int input_status = load_input(&game, &game_input);
    scaling = (int)game.display.scaling;
    if (game.display.view == PW_GAME_VIEW_DESKTOP) snprintf(view, sizeof(view), "desktop");
    if (game.display.width) {
        snprintf(desktop, sizeof(desktop), "%ux%u", (unsigned)game.display.width, (unsigned)game.display.height);
        extra[start_config.extra_env_count++] = (PwWineStartEnv){ "WINE_PS5_DESKTOP", desktop };
    }
    if (pw_app_profile_effective_dll_overrides(&game.app, effective_dll_overrides, sizeof(effective_dll_overrides)) !=
        PW_OK) {
        say("akeno-wine DLL overrides refused");
        return -AKENO_WINE_PROFILE;
    }
    if (effective_dll_overrides[0])
        extra[start_config.extra_env_count++] = (PwWineStartEnv){ "WINEDLLOVERRIDES", effective_dll_overrides };
    {
        PwGameEnv env[PW_GAME_GRAPHICS_ENV_MAX];
        size_t count = pw_game_graphics_env(&game, env);
        for (size_t i = 0; i < count; i++)
            extra[start_config.extra_env_count++] = (PwWineStartEnv){ env[i].name, env[i].value };
    }
    if (game.app.graphics == PW_APP_GRAPHICS_ZINK) {
        char provider[512];
        unsigned copied = 0;
        snprintf(provider, sizeof(provider), "%s/mesa-zink/%s", config->runtime,
                 game.app.architecture == PW_APP_ARCH_PE32 ? "i386-windows" : "x86_64-windows");
        int provider_status = pw_wine_prefix_zink_install(prefix, provider, game.app.architecture, &copied);
        say("akeno-wine zink provider=%s copied=%u", pw_result_name(provider_status), copied);
        if (provider_status != PW_OK) return -AKENO_WINE_ZINK;
    }
    if (game_input.mode == PW_GAME_INPUT_XINPUT)
        extra[start_config.extra_env_count++] = (PwWineStartEnv){ "SDL_JOYSTICK_RAWINPUT", "0" };
    {
        PwGameEnv env[PW_GAME_RUNTIME_ENV_MAX];
        size_t count = pw_game_runtime_env(&game.runtime, env);
        for (size_t i = 0; i < count; i++)
            extra[start_config.extra_env_count++] = (PwWineStartEnv){ env[i].name, env[i].value };
    }
    if (game.runtime.fast_clock) {
        static char tsc_hz_text[24];
        uint64_t hz = 0;
        PwTscStatus clock_status = pw_tsc_measure(calibration_clock, calibration_tsc, NULL, &hz);
        if (clock_status == PW_TSC_OK) {
            snprintf(tsc_hz_text, sizeof(tsc_hz_text), "%llu", (unsigned long long)hz);
            extra[start_config.extra_env_count++] = (PwWineStartEnv){ "PW_QPC_TSC_VALIDATED", "1" };
            extra[start_config.extra_env_count++] = (PwWineStartEnv){ "PW_QPC_TSC_HZ", tsc_hz_text };
        }
        say("akeno-wine fast_clock=%s calibration=%s", clock_status == PW_TSC_OK ? "on" : "off",
            pw_tsc_status_name(clock_status));
    }
    {
        /* A 32-bit program runs on the native WoW64 CPU unless it asks for the
         * translator; WoW64 loads its CPU from the prefix's system32. */
        PwGameEnv env[PW_GAME_CPU_ENV_MAX];
        size_t count = pw_game_cpu_env(&game, env);
        int installed = -2;
        for (size_t i = 0; i < count; i++)
            extra[start_config.extra_env_count++] = (PwWineStartEnv){ env[i].name, env[i].value };
        if (count) {
            char source[512];
            snprintf(source, sizeof(source), "%s/wine/lib/wine/x86_64-windows/wow64native.dll", config->runtime);
            installed = pw_wine_prefix_cpu_install(prefix, source, "wow64native.dll");
        }
        say("akeno-wine cpu=%s prefix_cpu=%d", count ? "native" : "translator", installed);
    }
    if (game.winedebug[0]) extra[0].value = game.winedebug;
    {
        PwGameEnv env[PW_GAME_DEBUG_ENV_MAX];
        size_t count = pw_game_debug_env(&game, env);
        for (size_t i = 0; i < count; i++)
            extra[start_config.extra_env_count++] = (PwWineStartEnv){ env[i].name, env[i].value };
    }
    {
        static PwPrefixTemp temp;
        say("akeno-wine prefix temp folders=%d", pw_wine_prefix_temp_create(prefix, &temp));
    }
    int words = pw_wine_launch_split(game.app.arguments, argument_words, sizeof(argument_words), wine_argv + 2,
                                     PW_WINE_LAUNCH_WORDS);
    if (words > 0) start_config.argc = 2 + words;
    say("akeno-wine profile id=%s exe=%s arch=%s graphics=%d input=%s mode=%s words=%d prefix=%s ntdll=%s",
        game.app.id, game.app.executable, game.app.architecture == PW_APP_ARCH_PE64 ? "pe64" : "pe32",
        (int)game.app.graphics, pw_result_name(input_status),
        game_input.mode == PW_GAME_INPUT_XINPUT ? "xinput" : "keyboard", words, prefix, ntdll_path);

    status = capture_fd(2, &forward_stderr);
    if (status != 0) say("akeno-wine fd2_capture=failed status=%d", status);
    status = capture_fd(1, &forward_stdout);
    if (status != 0) say("akeno-wine fd1_capture=failed status=%d", status);

    status = pw_wine_start_load(&start, &start_config, &ops);
    say("akeno-wine load status=%d stage=%d module=0x%x segments=%u module_start=%d", status, start.stage,
        (unsigned)start.module, start.segment_count, start.module_start_result);
    if (status != PW_OK) return -AKENO_WINE_LOAD;
    install_early_fault_report(&start);
    wine_dlsym_fn = (void *(*)(void *, const char *))(uintptr_t)pw_prx_lookup(start.descriptor, "dlsym");
    atexit(on_exit_report);
    {
        void (*set_sink)(void (*)(const char *, size_t)) = (void (*)(void (*)(const char *, size_t)))(uintptr_t)
            pw_prx_lookup(start.descriptor, "__wine_ps5_set_output_sink");
        if (set_sink) set_sink(wine_output_sink);
    }
    void (*set_present)(PwWinePresentSink, void *) = (void (*)(PwWinePresentSink, void *))(uintptr_t)pw_prx_lookup(
        start.descriptor, "pw_wine_set_present_sink");
    post_input = (int (*)(const PwWineInput *))(uintptr_t)pw_prx_lookup(start.descriptor, "pw_wine_post_input");
    if (game_input.mode == PW_GAME_INPUT_XINPUT) {
        set_pad = (void (*)(const PwWinePad *))(uintptr_t)pw_prx_lookup(start.descriptor, "pw_wine_set_pad");
        rumble = (int (*)(uint32_t *, uint32_t *))(uintptr_t)pw_prx_lookup(start.descriptor, "pw_wine_rumble");
    }
    if (game.display.menu)
        set_menu = (void (*)(const struct pw_title_menu *))(uintptr_t)pw_prx_lookup(start.descriptor,
                                                                                    "pw_wine_set_menu");
    video_status = pw_videoout_ps5_open(&video);
    pad_status = pw_pad_ps5_platform_ops(&pad_ops);
    if (pad_status == PW_OK)
        pad_status = pw_pad_ps5_open(&pad, &pad_ops, pad_open_map, sizeof(pad_open_map) / sizeof(pad_open_map[0]));
    if (post_input) {
        int32_t user = pad_status == PW_OK ? pad.user_id : -1;
        if (user < 0 && pw_pad_ps5_platform_ops(&pad_ops) == PW_OK) {
            (void)pad_ops.user_initialize(NULL);
            (void)pad_ops.foreground_user(&user);
        }
        hid_status = pw_hid_ps5_open(&hid, pw_hid_ps5_system_ops(hid_log), user);
        osk_status = pw_osk_ps5_open(&osk_ps5, pw_osk_ps5_system_ops(osk_log), user);
        game_menu.keyboard = osk_status == PW_OK;
    }
    {
        /* Mapped, not static: the title's heap is small and the low range is the guest's. */
        uint8_t *storage = mmap(NULL, 2u * MAX_FRAME, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
        if (storage != MAP_FAILED && pw_wine_frame_box_init(&frames, storage, MAX_FRAME) == 0) {
            frame_shown = storage + MAX_FRAME;
            if (set_present) set_present(wine_present, NULL);
        }
    }
    {
        void (*set_release)(PwWineDisplayRelease, void *) = (void (*)(PwWineDisplayRelease, void *))(uintptr_t)
            pw_prx_lookup(start.descriptor, "pw_wine_set_display_release");
        if (set_release) set_release(wine_release_display, NULL);
    }
    {
        void (*set_audio)(PwWineAudioSink, void *) = (void (*)(PwWineAudioSink, void *))(uintptr_t)pw_prx_lookup(
            start.descriptor, "pw_wine_set_audio_sink");
        int audio_status = set_audio ? pw_audio_ps5_platform_ops(&audio_ops) : PW_ERR_NOT_FOUND;
        if (audio_status == PW_OK) audio_status = pw_audio_ps5_open_port(&audio_ops, &audio_port);
        if (audio_status == PW_OK) set_audio(wine_audio, NULL);
        say("akeno-wine display present_sink=%d frames=%d post_input=%d xinput=%d video=%s pad=%s hid=%s osk=%s "
            "audio=%s",
            set_present != NULL, frame_shown != NULL, post_input != NULL, set_pad != NULL, pw_result_name(video_status),
            pw_result_name(pad_status), pw_result_name(hid_status), pw_result_name(osk_status),
            pw_result_name(audio_status));
    }
    /* A title cannot chdir: ntdll keeps a logical working directory. */
    if (config->workdir && config->workdir[0]) {
        int (*set_cwd)(const char *) = (int (*)(const char *))(uintptr_t)pw_prx_lookup(start.descriptor, "pw_cwd_set");
        say("akeno-wine cwd=%s status=%d", config->workdir, set_cwd ? set_cwd(config->workdir) : -1);
    }
    status = pw_wine_start_environment(&start, &start_config, &ops);
    if (status == PW_OK) status = pw_wine_start_run(&start, &start_config, &ops);
    say("akeno-wine run status=%d stage=%d", status, start.stage);
    if (status != PW_OK) {
        /* Wine never started: give the screen and the pad back to the hub. */
        if (pad_status == PW_OK) (void)pw_pad_ps5_close(&pad);
        if (video_status == PW_OK) (void)pw_videoout_ps5_close(&video);
        return -AKENO_WINE_START;
    }

    for (uint64_t tick = 1;; tick++) {
        uint64_t now = now_ns();
        PwPresentView frame_view;
        PwWineInput events[2 * PW_GAME_BUTTON_COUNT + 1];
        int presented = 0;

        /* USB keyboard and mouse; one plugged in later is found by a retry. */
        if (post_input && hid.ops.load_module) {
            PwHidPs5Poll poll;
            PwWineInput input;
            int dialog = osk_ps5.showing;

            if (hid_status != PW_OK && tick % (5 * TICKS_PER_S) == 0) hid_status = pw_hid_ps5_retry(&hid);
            pw_hid_ps5_poll(&hid, &poll);
            if ((poll.dx || poll.dy) && !dialog) {
                input = (PwWineInput){ PW_WINE_INPUT_MOUSE_MOVE, 0, poll.dx, poll.dy, 0 };
                if (post_input(&input) == 0) posted++; else refused++;
            }
            if (poll.wheel) {
                input = (PwWineInput){ PW_WINE_INPUT_MOUSE_WHEEL, 0, poll.wheel, 0, 0 };
                if (post_input(&input) == 0) posted++; else refused++;
            }
            for (size_t i = 0; i < poll.count; i++) {
                if (dialog && poll.events[i].down) continue;
                input = (PwWineInput){ poll.events[i].kind == PW_HID_EVENT_KEY ? PW_WINE_INPUT_KEY :
                                       PW_WINE_INPUT_MOUSE_BUTTON, poll.events[i].code, 0, 0, poll.events[i].down };
                if (post_input(&input) == 0) posted++; else refused++;
            }
        }
        int pad_read = pad_status == PW_OK && post_input && pw_pad_ps5_read(&pad) == PW_OK;
        /* The menu and the on-screen keyboard take the pad while they are open. */
        const PwPadPs5 *seen = &pad;
        if (pad_read && (set_menu || osk_status == PW_OK)) {
            uint32_t held = pad.core.previous_buttons, pressed = pad.core.pressed_edges,
                     released = pad.core.released_edges;
            int neutral = 0;

            if (set_menu) {
                struct pw_title_menu menu_shown;
                PwGameMenuView menu_view;

                pw_game_menu_tick(&game_menu, held, pressed, released, &menu_shown, &menu_view);
                set_menu(&menu_shown);
                held = menu_view.held;
                pressed = menu_view.pressed;
                released = menu_view.released;
                neutral = menu_view.neutral;
                if (menu_view.action == PW_GAME_MENU_ACTION_KEYBOARD && osk_status == PW_OK) pw_osk_open(&osk);
            }
            if (osk_status == PW_OK) {
                PwOskView osk_view;

                neutral |= pw_osk_tick(&osk, held, pressed, released, pad.touch_fingers >= 2, &osk_view);
                held = osk_view.held;
                pressed = osk_view.pressed;
                released = osk_view.released;
            }
            game_pad = pad;
            game_pad.core.previous_buttons = held;
            game_pad.core.pressed_edges = pressed;
            game_pad.core.released_edges = released;
            if (neutral) {
                game_pad.left_stick.x = game_pad.left_stick.y = 0x80;
                game_pad.right_stick.x = game_pad.right_stick.y = 0x80;
                game_pad.l2 = game_pad.r2 = 0;
            }
            seen = &game_pad;
        }
        /* XInput controller 0: the DualSense. */
        if (set_pad && pad_read) {
            PwWinePad state;
            int connected = pw_wine_game_pad(seen, &state);
            set_pad(connected ? &state : NULL);
        }
        if (pad_read) {
            size_t count = pw_wine_game_inputs(&game_input, seen->core.pressed_edges, seen->core.released_edges, events,
                                               sizeof(events) / sizeof(events[0]) - 1);
            if (game_input.mouse != PW_GAME_STICK_NONE) {
                const PwPadPs5Stick *stick = game_input.mouse == PW_GAME_STICK_LEFT ? &seen->left_stick
                                                                                    : &seen->right_stick;
                count += (size_t)pw_wine_pointer_step(&pointer, stick->x, stick->y, game_input.mouse_speed, TICK_US,
                                                      &events[count]);
            }
            for (size_t i = 0; i < count; i++) {
                if (post_input(&events[i]) == 0) posted++; else refused++;
            }
            uint32_t left, right;
            if (rumble && rumble(&left, &right) == 1) {
                int vibrate = pw_pad_ps5_vibrate(&pad, (uint8_t)(left >> 8), (uint8_t)(right >> 8));
                if (!vibrations++ || vibrate != PW_OK)
                    say("akeno-wine rumble left=%u right=%u status=%s", (unsigned)left, (unsigned)right,
                        pw_result_name(vibrate));
            }
        }
        /* The console's own keyboard, its accepted line typed into the program. */
        if (osk_status == PW_OK && post_input) {
            char typed[PW_OSK_TEXT];
            PwOskKey osk_keys[PW_OSK_KEYS_PER_TICK];
            size_t count;

            if (pw_osk_request(&osk)) pw_osk_opened(&osk, pw_osk_ps5_show(&osk_ps5, game.app.name) == PW_OK);
            if (osk_ps5.showing) {
                int ended = pw_osk_ps5_poll(&osk_ps5, typed, sizeof(typed));
                if (ended) pw_osk_finished(&osk, ended == 1 ? typed : NULL);
            }
            count = pw_osk_keys(&osk, osk_keys, sizeof(osk_keys) / sizeof(osk_keys[0]));
            for (size_t i = 0; i < count; i++) {
                PwWineInput input = { PW_WINE_INPUT_KEY, osk_keys[i].vk, 0, 0, osk_keys[i].down };
                if (post_input(&input) == 0) posted++; else refused++;
            }
        }
        /* A Vulkan game asked for the video output. */
        if (__atomic_load_n(&display_request, __ATOMIC_ACQUIRE) && !__atomic_load_n(&display_closed, __ATOMIC_RELAXED)) {
            int closed = video_status == PW_OK ? pw_videoout_ps5_close(&video) : PW_OK;
            video_status = PW_ERR_STATE;
            __atomic_store_n(&display_closed, 1, __ATOMIC_RELEASE);
            say("akeno-wine display released to vulkan close=%s shown=%llu", pw_result_name(closed),
                (unsigned long long)shown);
        }
        if (video_status == PW_OK && frame_shown) {
            PwPresentFrame spinner;
            const PwPresentFrame *next;

            if (pw_wine_frame_box_take(&frames, &shown_sequence, frame_shown, MAX_FRAME, &frame_view) == 1 &&
                loading_admits(&loading, &frame_view)) {
                const PwPresentFrame frame = { frame_view.pixels, frame_view.width, frame_view.height,
                                               frame_view.stride, PW_PRESENT_BGRX8 };
                if (pw_videoout_ps5_present_scaled(&video, &frame, scaling, 0x000000u) == PW_OK) {
                    shown++;
                    presented = 1;
                }
            } else if ((next = loading_frame(&loading, now, started, &spinner)) &&
                       pw_videoout_ps5_present_scaled(&video, next, PW_PRESENT_SCALE_FIT, 0) == PW_OK) {
                presented = 1;
            }
        } else if (frame_shown && __atomic_load_n(&display_closed, __ATOMIC_ACQUIRE)) {
            if (!vulkan_frames.resolved) vulkan_frames_resolve(&vulkan_frames);
            (void)vulkan_frames_show(&vulkan_frames, &shown_sequence, scaling, &loading, now, started);
        }
        if (!presented) usleep(TICK_US);

        /* Closing: Options+Create held for 3 s sends Alt+F4; Wine's exit then
         * leaves through on_exit_report. A program that does not close is left. */
        combo_ticks = pad_status == PW_OK && (pad.core.previous_buttons & PAD_CLOSE) == PAD_CLOSE ? combo_ticks + 1 : 0;
        if (!close_requested && combo_ticks >= CLOSE_HOLD_S * TICKS_PER_S) {
            static const PwWineInput alt_f4[] = {
                { PW_WINE_INPUT_KEY, 0x12, 0, 0, 1 }, { PW_WINE_INPUT_KEY, 0x73, 0, 0, 1 },
                { PW_WINE_INPUT_KEY, 0x73, 0, 0, 0 }, { PW_WINE_INPUT_KEY, 0x12, 0, 0, 0 },
            };
            close_requested = now;
            if (rumble && pad_status == PW_OK) (void)pw_pad_ps5_vibrate(&pad, 0, 0);
            for (size_t i = 0; post_input && i < sizeof(alt_f4) / sizeof(alt_f4[0]); i++) (void)post_input(&alt_f4[i]);
            say("akeno-wine close requested by=combo");
        }
        if (close_requested && now - close_requested >= (uint64_t)CLOSE_WAIT_S * 1000000000u) leave("close-timeout");
        if (tick % (5 * TICKS_PER_S) == 0)
            say("akeno-wine alive tick=%llu frames_put=%llu shown=%llu rejected=%llu last=%ux%u inputs=%llu "
                "refused=%llu vk_shown=%llu audio=%lu",
                (unsigned long long)tick, (unsigned long long)frames.sequence, (unsigned long long)shown,
                (unsigned long long)frames.rejected, frames.width, frames.height, (unsigned long long)posted,
                (unsigned long long)refused, (unsigned long long)vulkan_frames.shown, audio_grains);
    }
}

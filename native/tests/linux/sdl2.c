// Akeno Gaming Hub - an SDL2 game in miniature for the Linux runtime's virtual libSDL2-2.0.so.0 (tests/linux/run.sh).
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Built on the host as an ordinary Linux program linked with -lSDL2 (DT_NEEDED libSDL2-2.0.so.0) and run inside Akeno's
// loader, where that library is Akeno's SDL2 bridge. It uses what SDL2 games use: video with a renderer and a streaming
// texture, events, timers, threads and atomics, the audio callback (called on SDL's own thread), the base and preference
// folders and files through SDL_RWops; then it reads its pixels back. Prints "SDL2 CHECKS PASSED" and exits with 0.
#include <SDL.h>
#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(condition, what)                                                                                                  \
    do {                                                                                                                       \
        if (condition) printf("ok %s\n", what);                                                                                \
        else {                                                                                                                 \
            printf("FAIL %s (%s)\n", what, SDL_GetError());                                                                    \
            ++failures;                                                                                                        \
        }                                                                                                                      \
    } while (0)

static SDL_atomic_t audio_calls, thread_sum;
static void audio(void *user, Uint8 *stream, int bytes) {
    (void)user;
    memset(stream, 0, (size_t)bytes);
    SDL_AtomicAdd(&audio_calls, 1);
}
static int worker(void *data) {
    for (int i = 0; i < 1000; ++i) SDL_AtomicAdd(&thread_sum, 1);
    return *(int *)data * 2;
}
static Uint32 timer(Uint32 interval, void *data) {
    SDL_Event event;
    SDL_zero(event);
    event.type = SDL_USEREVENT;
    event.user.code = 42;
    event.user.data1 = data;
    SDL_PushEvent(&event);
    return 0;
    (void)interval;
}

int main(int argc, char **argv) {
    (void)argc, (void)argv;
    SDL_version linked;
    SDL_GetVersion(&linked);
    printf("SDL %d.%d.%d (%s)\n", linked.major, linked.minor, linked.patch, SDL_GetPlatform());
    CHECK(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_TIMER | SDL_INIT_EVENTS) == 0, "init");

    char *base = SDL_GetBasePath();
    CHECK(base && !strcmp(base, "/game/"), "base path is the guest's /game/");
    SDL_free(base);
    char *pref = SDL_GetPrefPath("Akeno", "SDL2 Test");
    CHECK(pref && !strcmp(pref, "/home/akeno/.local/share/Akeno/SDL2 Test/"), "pref path in the guest's home");
    char file[512];
    snprintf(file, sizeof file, "%sstand.txt", pref ? pref : "/tmp/");
    SDL_RWops *out = SDL_RWFromFile(file, "wb");
    CHECK(out && SDL_RWwrite(out, "level=3\n", 1, 8) == 8, "SDL_RWFromFile write in the pref folder");
    if (out) SDL_RWclose(out);
    FILE *back = fopen(file, "rb"); // the guest's libc sees the same file
    char line[32] = "";
    if (back) {
        if (!fgets(line, sizeof line, back)) line[0] = 0;
        fclose(back);
    }
    CHECK(!strcmp(line, "level=3\n"), "the file is there for fopen too");
    SDL_free(pref);
    size_t size = 0;
    char *data = SDL_LoadFile("data/hallo.txt", &size); // relative to the working folder /game
    CHECK(data && size == 6 && !memcmp(data, "hallo\n", 6), "SDL_LoadFile relative to the working folder");
    SDL_free(data);
    const char *variable = SDL_getenv("AKENO_TEST");
    CHECK(variable && !strcmp(variable, "ja"), "SDL_getenv reads the guest environment");

    SDL_Window *window = SDL_CreateWindow("Akeno SDL2", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, 320, 180, 0);
    CHECK(window != NULL, "window");
    SDL_Renderer *renderer = window ? SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE) : NULL;
    CHECK(renderer != NULL, "software renderer");
    if (renderer) {
        SDL_Texture *texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, 16, 16);
        void *pixels;
        int pitch;
        if (texture && SDL_LockTexture(texture, NULL, &pixels, &pitch) == 0) {
            for (int y = 0; y < 16; ++y)
                for (int x = 0; x < 16; ++x) ((Uint32 *)((Uint8 *)pixels + y * pitch))[x] = 0xFF00FF00u;
            SDL_UnlockTexture(texture);
        }
        SDL_SetRenderDrawColor(renderer, 0, 0, 255, 255);
        SDL_RenderClear(renderer);
        SDL_Rect red = {10, 10, 20, 20}, green = {100, 50, 16, 16};
        SDL_SetRenderDrawColor(renderer, 255, 0, 0, 255);
        SDL_RenderFillRect(renderer, &red);
        if (texture) SDL_RenderCopy(renderer, texture, NULL, &green);
        Uint32 sample[3] = {0};
        SDL_Rect at_red = {15, 15, 1, 1}, at_green = {105, 55, 1, 1}, at_blue = {300, 170, 1, 1};
        SDL_RenderReadPixels(renderer, &at_red, SDL_PIXELFORMAT_ARGB8888, &sample[0], 4);
        SDL_RenderReadPixels(renderer, &at_green, SDL_PIXELFORMAT_ARGB8888, &sample[1], 4);
        SDL_RenderReadPixels(renderer, &at_blue, SDL_PIXELFORMAT_ARGB8888, &sample[2], 4);
        printf("pixels %08x %08x %08x\n", sample[0], sample[1], sample[2]);
        CHECK(sample[0] == 0xFFFF0000u && sample[1] == 0xFF00FF00u && sample[2] == 0xFF0000FFu, "rendered pixels");
        SDL_RenderPresent(renderer);
        if (texture) SDL_DestroyTexture(texture);
        SDL_DestroyRenderer(renderer);
    }

    SDL_AudioSpec want, have;
    SDL_zero(want);
    want.freq = 48000, want.format = AUDIO_S16SYS, want.channels = 2, want.samples = 512, want.callback = audio;
    SDL_AudioDeviceID device = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
    CHECK(device != 0, "audio device");

    int value = 21;
    SDL_Thread *thread = SDL_CreateThread(worker, "worker", &value);
    int result = 0;
    SDL_WaitThread(thread, &result);
    CHECK(thread && result == 42 && SDL_AtomicGet(&thread_sum) == 1000, "SDL thread and atomics");

    if (device) SDL_PauseAudioDevice(device, 0);
    SDL_AddTimer(20, timer, &value);
    Uint32 start = SDL_GetTicks();
    int got_event = 0;
    while (SDL_GetTicks() - start < 2000 && !(got_event && SDL_AtomicGet(&audio_calls) > 2)) {
        SDL_Event event;
        while (SDL_PollEvent(&event))
            if (event.type == SDL_USEREVENT && event.user.code == 42 && event.user.data1 == &value) got_event = 1;
        SDL_Delay(5);
    }
    CHECK(got_event, "timer callback and user event");
    CHECK(SDL_AtomicGet(&audio_calls) > 2, "audio callback on SDL's thread");
    if (device) SDL_CloseAudioDevice(device);
    if (window) SDL_DestroyWindow(window);
    SDL_Quit();
    if (failures) {
        printf("SDL2 FAILED %d\n", failures);
        return 1;
    }
    printf("SDL2 CHECKS PASSED\n");
    return 0;
}

/* Akeno Gaming Hub - link check for Ren'Py 7 on the PS5 (native/tools/renpy7.sh ps5): libakeno-renpy7.a (CPython
 * 2.7, Ren'Py's and pygame_sdl2's modules, FFmpeg, SDL2_image, FreeType, HarfBuzz, FriBidi ...) with Akeno's SDL2
 * and the console's libc stubs, as the title links it. Only linked and module-checked on the build host.
 * SPDX-License-Identifier: GPL-3.0-or-later */
int akeno_renpy7_main(const char *engine, const char *game, const char *saves, int (*should_return)(void),
                      void (*log_line)(const char *));

int main(int argc, char **argv)
{
    if (argc < 4)
        return 2;
    return akeno_renpy7_main(argv[1], argv[2], argv[3], 0, 0);
}

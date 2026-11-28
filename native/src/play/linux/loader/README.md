# Akeno's Linux x86-64 runtime: the generic loader

Vendored from [PokeMMO Prospero](https://github.com/Shabbypenguin/PokeMMO-Prospero) at commit
`aa3ff9ca72342a1081bb1880f53ecb2377fc5b97` (`loader/src`, `loader/include`), GPL-3.0-or-later. Most files are
adapted from [PokeMMO-NX](https://github.com/Petit-Prince-dev/PokeMMO-NX) by Petit_Prince and keep its MIT notice
(full text: [LICENSES/PokeMMO-NX-MIT.txt](LICENSES/PokeMMO-NX-MIT.txt)). Every file says in its header where it comes
from and what changed; Akeno's changes are marked "Akeno changes" (GPL-3.0-or-later).

`native/tools/linux-runtime.sh check` lists each file as same, changed or new against the pinned upstream commit.

## What is here

Only the generic part: the ELF loader (`elf_*`), the Linux ABI (`linux_*`: files, stdio, printf, threads, sync, memory,
sockets, epoll/eventfd, zlib, dlopen, traps, TLS), the OpenAL software mixer (`linux_audio.c`, `linux_al.c`,
`linux_audio_out.c`) and the runner (`game.c`). It depends on nothing but `include/platform.h`, which Akeno implements in
`../platform_akeno.c`.

Not here: PokeMMO's SDL3, EGL/GLX and GTK adapters and the overlays (on-screen keyboard, link box, loading screen). They
need OpenGL; `linux-runtime.sh adapters` fetches them at the same commit when a GL prefix (ps5-opengl) exists. PokeMMO
Prospero's title features (updater, ROM screen, upload servers, Google Drive backup) are replaced by Akeno's own code.

## Akeno changes

| File | Change |
| --- | --- |
| `elf_layout.c` | executables with a `PT_TLS` segment are refused (their thread-locals would be read through the title's `%fs`) |
| `elf_image.c`, `elf_image.h` | executables without an exported `main`; their initializers, `DT_PREINIT_ARRAY`, `DT_NEEDED`; `R_X86_64_COPY` |
| `elf_executable.c`, `elf_executable.h` | the same, plus `e_entry` |
| `game.c`, `game.h` | any program: guest path, argv[0], working folder, library path, environment, entry mode, more mounts, exit status; `DT_NEEDED` libraries opened before the program is mapped |
| `linux_dl.c`, `linux_dl.h` | search path lists; the program's `DT_NEEDED` libraries and import resolver; `_dl_find_object` (C++ exceptions) |
| `linux_runtime.c`, `linux_runtime.h` | Akeno user and home; `/proc/self/exe` and extra environment from the caller; exit handlers |
| `linux_abi.c` | `__libc_start_main`, `__cxa_atexit`/`atexit`, `_dl_find_object` bindings |
| `linux_al.c` | declared in `linux_openal.h` instead of `linux_sdl.h` |
| `linux_start.c`, `linux_start.h` (new) | entering an ordinary executable at `e_entry` (glibc `_start` → `__libc_start_main`) |
| `linux_openal.h` (new) | the virtual `libopenal` declaration |

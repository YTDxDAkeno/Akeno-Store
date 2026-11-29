# Akeno Gaming Hub - the build stages of native/tools/renpy7.sh (sourced by it, with its variables).
# Adapted from Dulcamara's tools/build-renpy7.sh and tools/renpy7/ps5.sh (GPL-3.0-or-later): CPython 2.7 with
# Setup.local's modules built in, Cython 0.29.32 writing pygame_sdl2's and Ren'Py's .pyx as C for a static build
# (PYGAME_SDL2_STATIC, RENPY_STATIC), the compiled-module inittab, the engine folder. Akeno links the modules
# against its own SDL2 port (no libretro frontend, no SDL renames): pygame_sdl2 opens the window through Akeno's SDL
# with the "ps5gl" GL driver (AKENO_GL=1).
# SPDX-License-Identifier: GPL-3.0-or-later

# Each stage is redone only when its key (the recipe's digest and its inputs) changed: $out/.<stage>.
recipe() { declare -f "$@" | sha256sum | cut -c1-16; }
digest() { cat "$@" | sha256sum | cut -c1-16; }
fresh() { [[ -f $1/.$2 && $(cat "$1/.$2") == "$3" ]]; }
stamp() { echo "$3" >"$1/.$2"; }
unpack() { rm -rf "$2" && mkdir -p "$2" && tar -xf "$dl/$1" -C "$2"; }
copy_tree() { rm -rf "$2" && mkdir -p "$2" && (cd "$1" && tar --exclude=.git --exclude='.akeno-*' -cf - .) | tar -xf - -C "$2"; }

hostpy="$host/python/bin/python2.7"

# ---------------------------------------------------------------------------------------------------------------
# Host: CPython 2.7.18, the Python that runs Cython and the setup.py of Ren'Py and pygame_sdl2, and that the host
# test binary embeds. Today's compilers make errors of what 2.7's C was written with: they stay warnings.
build_host_python() {
    log "CPython $python_version (host)"
    local work="$host/work/python" l="$host/logs/python.log" p
    copy_tree "$src/cpython2" "$work"
    : >"$l"
    for p in "$recipes"/patches/python-2.7.18-*.diff; do
        patch -d "$work" -p1 <"$p" >>"$l" 2>&1 || fail "patch $p" "$l"
    done
    cp "$recipes/Setup.local" "$work/Modules/Setup.local"
    # only here: setuptools imports ctypes (the engine's Python has none)
    printf '\n_ctypes _ctypes/_ctypes.c _ctypes/callbacks.c _ctypes/callproc.c _ctypes/stgdict.c _ctypes/cfield.c %s\n' \
        "$(pkg-config --cflags --libs libffi)" >>"$work/Modules/Setup.local"
    rm -rf "$host/python"
    (cd "$work" && ./configure --prefix="$host/python" --disable-shared --enable-unicode=ucs4 --without-ensurepip \
        CC=clang-18 CFLAGS="-O2 -fPIC -Wno-error=implicit-function-declaration -Wno-error=int-conversion \
-Wno-error=incompatible-function-pointer-types -Wno-error=incompatible-pointer-types") >>"$l" 2>&1 ||
        fail "CPython configure" "$l"
    { make -C "$work" -j"$jobs" && make -C "$work" install; } >>"$l" 2>&1 || fail "CPython make" "$l"
    "$hostpy" - <<'PY' || exit 1
import sys
need = {"_bisect", "_codecs_jp", "_collections", "_csv", "_ctypes", "_functools", "_heapq", "_io", "_json", "_locale",
        "_md5", "_multibytecodec", "_random", "_sha", "_sha256", "_sha512", "_socket", "_struct", "array", "binascii",
        "bz2", "cPickle", "cStringIO", "cmath", "datetime", "fcntl", "itertools", "math", "mmap", "operator",
        "pyexpat", "select", "strop", "time", "unicodedata", "zlib"}
missing = need - set(sys.builtin_module_names)
if missing:
    sys.exit("CPython was built without " + " ".join(sorted(missing)))
PY
}

# The pure-Python packages of wheels.txt of one kind, unpacked (no pip). A source archive (future's) gives the
# packages of its src folder with its licence; "license" lines give licence-less wheels their licence file.
unpack_wheels() {
    local kind=$1 into=$2 k hash url member info name top
    rm -rf "$into" "$host/work/sdist"
    mkdir -p "$into" "$host/work/sdist"
    while read -r k hash url member info; do
        [[ -z $k || $k == \#* ]] && continue
        [[ $k == "$kind" || ($kind == engine && $k == license) ]] || continue
        name=${url##*/}
        if [[ $k == license ]]; then
            [[ -d $into/$info ]] || { echo "no $info for ${member##*/}" >&2; exit 1; }
            tar -xzf "$dl/$name" -C "$host/work/sdist" "$member"
            cp "$host/work/sdist/$member" "$into/$info/"
        elif [[ $name == *.tar.gz ]]; then
            tar -xzf "$dl/$name" -C "$host/work/sdist"
            top="$host/work/sdist/${name%.tar.gz}"
            cp -R "$top/src/." "$into/"
            rm -f "$into/__init__.py"
            for info in "$top"/src/*.egg-info; do cp "$top"/LICENSE* "$into/${info##*/}/"; done
        else
            "$hostpy" -m zipfile -e "$dl/$name" "$into"
        fi
    done <"$recipes/wheels.txt"
    rm -rf "$host/work/sdist"
}

# pygame_sdl2's and Ren'Py's .pyx as C for a static build. Ren'Py's setup.py only checks that the libraries it would
# link exist: deps/lib holds empty stand-ins. Left out, as in Dulcamara: renpy.gl2.live2dmodel (Cubism SDK) and
# _renpytfd (desktop file dialogs).
build_generate() {
    log "pygame_sdl2's and Ren'Py's modules as C (Cython 0.29.32)"
    local psrc="$host/pygame_sdl2-src" rsrc="$host/renpy-src" deps="$host/deps" l="$host/logs/generate.log" lib
    copy_tree "$src/pygame_sdl2" "$psrc"
    copy_tree "$src/renpy7" "$rsrc"
    rm -rf "$deps" "$host/gen" && mkdir -p "$deps/lib" "$host/gen"
    printf "branch = 'fix'\nnightly = False\nofficial = False\nversion = '%s'\nversion_name = '%s'\n" \
        "$renpy_version" "$renpy_version_name" >"$rsrc/renpy/vc_version.py"
    (cd "$psrc" && PYGAME_SDL2_STATIC=1 PATH="$host/bin:$PATH" PYTHONPATH="$host/tools" CC=clang-18 \
        "$hostpy" setup.py generate) >"$l" 2>&1 || fail "pygame_sdl2 generate" "$l"
    for lib in SDL2 png freetype z avformat avcodec avutil swresample swscale fribidi; do : >"$deps/lib/lib$lib.a"; done
    (cd "$rsrc/module" && RENPY_STATIC=1 RENPY_CYTHON="$host/bin/cython" RENPY_DEPS_INSTALL="$deps" \
        PYTHONPATH="$psrc/src:$host/tools" CC=clang-18 "$hostpy" setup.py generate) >>"$l" 2>&1 ||
        fail "Ren'Py generate" "$l"
    [[ -d $psrc/gen-static && -d $rsrc/module/gen-static ]] || { echo "no gen-static written" >&2; exit 1; }
    mkdir -p "$deps/include/pygame_sdl2"
    cp "$psrc/src/pygame_sdl2/pygame_sdl2.h" "$psrc"/gen-static/pygame_sdl2.{rwobject,surface,display}_api.h \
        "$deps/include/pygame_sdl2/"
    local modules=() sources=() line parts s dir
    for dir in "$psrc" "$rsrc/module"; do
        while read -r line; do
            line=${line%%#*}
            read -r -a parts <<<"$line"
            [[ ${#parts[@]} -eq 0 || ${parts[0]} == renpy.gl2.live2dmodel ]] && continue
            modules+=("${parts[0]}")
            for s in "${parts[@]:1}"; do sources+=("$dir/${s/#gen\//gen-static/}"); done
        done <"$dir/Setup"
    done
    printf '%s\n' "${modules[@]}" >"$host/modules.txt"
    printf '%s\n' "${sources[@]}" | sort -u >"$host/sources.txt"
    {
        printf '/* Akeno - written by native/tools/renpy7.sh: Ren'"'"'Py 7'"'"'s compiled modules, built in. */\n'
        printf '#include <Python.h>\n\n'
        for s in "${modules[@]}"; do printf 'PyMODINIT_FUNC init%s(void);\n' "${s//./_}"; done
        printf '\nstatic struct _inittab akeno_renpy7_modules[] = {\n'
        for s in "${modules[@]}"; do printf '    {"%s", init%s},\n' "$s" "${s//./_}"; done
        printf '    {NULL, NULL},\n};\n\nvoid akeno_renpy7_extend_inittab(void)\n{\n'
        printf '    PyImport_ExtendInittab(akeno_renpy7_modules);\n}\n'
    } >"$host/gen/inittab.c"
}

# The engine folder renpy7/: Ren'Py's and pygame_sdl2's Python (compiled; sources left out except renpy.py,
# renpy/__init__.py, renpy/common and chardet's), the boot script, the standard library as an uncompressed
# lib/python27.zip and the pure-Python packages.
build_engine() {
    log "the engine folder"
    local rsrc="$host/renpy-src" psrc="$host/pygame_sdl2-src" engine="$host/engine/renpy7" l="$host/logs/engine.log"
    rm -rf "$engine" && mkdir -p "$engine/lib"
    cp -R "$rsrc/renpy" "$engine/renpy"
    find "$engine/renpy" \( -name '*.pyx' -o -name '*.pxd' -o -name '*.pxi' -o -name '*.c' -o -name '*.h' \) -delete
    cp "$rsrc/renpy.py" "$engine/renpy.py"
    mkdir -p "$engine/pygame_sdl2"
    (cd "$psrc/src/pygame_sdl2" && find . -name '*.py' | while read -r f; do
        mkdir -p "$engine/pygame_sdl2/$(dirname "$f")"
        cp "$f" "$engine/pygame_sdl2/$f"
    done)
    cp "$native/src/play/renpy/renpy7_boot.py" "$engine/akeno_boot.py"
    unpack_wheels engine "$engine/lib/site-packages"
    find "$engine/lib/site-packages" -name '*.pyc' -delete
    "$hostpy" -m compileall -q -x '/renpy/common/' "$engine/renpy" "$engine/pygame_sdl2" "$engine/lib/site-packages" \
        >"$l" 2>&1 || fail engine "$l"
    find "$engine/renpy" "$engine/pygame_sdl2" "$engine/lib/site-packages" -name '*.py' \
        ! -path "$engine/renpy/__init__.py" ! -path "$engine/renpy/common/*" ! -path "$engine/lib/site-packages/chardet/*" |
        while read -r f; do [[ -f ${f}c ]] && rm "$f"; done
    "$hostpy" - "$host/python/lib/python2.7" "$engine/lib/python27.zip" <<'PY' >>"$l" 2>&1 || fail engine "$l"
import os, py_compile, sys, tempfile, zipfile
stdlib, zip_path = sys.argv[1], sys.argv[2]
skip = {"test", "idlelib", "lib-tk", "lib2to3", "ensurepip", "pydoc_data", "site-packages", "lib-dynload", "bsddb",
        "curses", "msilib", "sqlite3", "hotshot", "distutils"}
compiled = os.path.join(tempfile.mkdtemp(), "m.pyc")
z = zipfile.ZipFile(zip_path, "w", zipfile.ZIP_STORED)
for folder, folders, files in os.walk(stdlib):
    relative_folder = os.path.relpath(folder, stdlib)
    top = relative_folder.split(os.sep)[0]
    if top in skip or top.startswith("config") or top.startswith("plat-"):
        folders[:] = []
        continue
    folders.sort()
    for name in sorted(files):
        if not name.endswith(".py"):
            continue
        relative = os.path.normpath(os.path.join(relative_folder, name))
        py_compile.compile(os.path.join(folder, name), cfile=compiled, dfile=relative, doraise=True)
        z.write(compiled, relative[:-3] + ".pyc")
z.close()
PY
}

module_includes() {
    printf -- '-I%s ' "$host/renpy-src/module" "$host/renpy-src/module/gen-static" "$host/pygame_sdl2-src" \
        "$host/pygame_sdl2-src/src" "$host/pygame_sdl2-src/gen-static" "$host/deps/include"
}

# compile_modules <cc> <objects dir> <archive> <ar> <flags...>: every generated C file, in parallel
compile_modules() {
    local cc=$1 objects=$2 archive=$3 ar=$4 l=$5
    shift 5
    rm -rf "$objects" && mkdir -p "$objects"
    : >"$l"
    local pids=() objs=() f o
    while read -r f; do
        o="$objects/$(basename "$(dirname "$f")")-$(basename "${f%.*}").o"
        objs+=("$o")
        "$cc" -std=gnu99 "$@" -c "$f" -o "$o" >>"$l" 2>&1 &
        pids+=($!)
        if ((${#pids[@]} >= jobs)); then wait "${pids[0]}" || fail "module $f" "$l"; pids=("${pids[@]:1}"); fi
    done <"$host/sources.txt"
    for f in "${pids[@]}"; do wait "$f" || fail modules "$l"; done
    rm -f "$archive"
    "$ar" rcs "$archive" "${objs[@]}"
}

host_pc="sdl2 SDL2_image freetype2 harfbuzz fribidi libpng libjpeg libwebp zlib"
build_host_modules() {
    log "Ren'Py's and pygame_sdl2's modules (host)"
    compile_modules clang-18 "$host/modules" "$host/libakeno-renpy7-modules.a" llvm-ar-18 "$host/logs/modules.log" \
        -O1 -fPIC -w -fno-strict-aliasing $(module_includes) -I"$host/python/include/python2.7" \
        $(pkg-config --cflags $host_pc libavformat)
}

# The host test binary: Akeno's embedding (src/play/renpy/renpy7_main.c) with the host's Python and libraries.
build_host_binary() {
    log "host test binary"
    local l="$host/logs/binary.log" pylibs
    pylibs=$("$hostpy" -c "import sysconfig; v = sysconfig.get_config_var; print(' '.join([v('LOCALMODLIBS') or '', v('LIBS') or '', v('SYSLIBS') or '']))")
    clang-18 -O1 -g -Wall -Wextra -isystem "$host/python/include/python2.7" $(pkg-config --cflags sdl2) -DAKENO_RENPY7_TEST_MAIN \
        "$native/src/play/renpy/renpy7_main.c" "$host/gen/inittab.c" "$host/libakeno-renpy7-modules.a" \
        "$host/python/lib/libpython2.7.a" $pylibs $(pkg-config --libs libffi) \
        $(pkg-config --libs $host_pc libavformat libavcodec libswscale libswresample libavutil) -lGL -lpthread -lm -ldl \
        -o "$host/akeno-renpy7" >"$l" 2>&1 || fail "host binary" "$l"
}

stage_host() {
    mkdir -p "$host/logs" "$host/bin"
    local key
    key="python-1 $(recipe build_host_python) $(digest "$recipes/Setup.local" "$recipes"/patches/python-2.7.18-*.diff)"
    if ! fresh "$host" python "$key"; then
        build_host_python
        unpack_wheels build "$host/tools"
        printf '#!/bin/sh\nPYTHONPATH="%s" exec "%s" -m cython "$@"\n' "$host/tools" "$hostpy" >"$host/bin/cython"
        chmod +x "$host/bin/cython"
        stamp "$host" python "$key"
    fi
    key="generate-1 $key $(recipe build_generate) ${pins[0]} ${pins[1]}"
    fresh "$host" generate "$key" || { build_generate; stamp "$host" generate "$key"; }
    local gkey=$key
    key="engine-1 $gkey $(recipe build_engine unpack_wheels) $(digest "$recipes/wheels.txt" "$native/src/play/renpy/renpy7_boot.py")"
    fresh "$host" engine "$key" || { build_engine; stamp "$host" engine "$key"; }
    key="modules-1 $gkey $(recipe build_host_modules compile_modules module_includes)"
    fresh "$host" modules "$key" || { build_host_modules; stamp "$host" modules "$key"; }
    build_host_binary
    # Ren'Py's common scripts compiled into the engine by Ren'Py's own compile command (the console's /app0 is
    # read-only, so Ren'Py could not write them there), as Dulcamara's build does.
    key="compile-1 $(cat "$host/.engine")"
    if ! fresh "$host" compile "$key"; then
        log "Ren'Py's common scripts, compiled"
        find "$host/engine/renpy7/renpy/common" -name '*.rpyc' -delete
        rm -rf "$host/work/compile" && mkdir -p "$host/work/compile/game/game"
        printf 'label start:\n    return\n' >"$host/work/compile/game/game/script.rpy"
        AKENO_RENPY_COMMAND=compile "$host/akeno-renpy7" "$host/engine/renpy7" "$host/work/compile/game" \
            "$host/work/compile/saves" >"$host/logs/compile.log" 2>&1 || fail compile "$host/logs/compile.log"
        local missing
        missing=$(find "$host/engine/renpy7/renpy/common" -name '*.rpy' | while read -r f; do [[ -f ${f}c ]] || echo "$f"; done)
        [[ -z $missing ]] || { echo "Ren'Py did not compile: $missing" >&2; exit 1; }
        stamp "$host" compile "$key"
    fi
    log "$(wc -l <"$host/modules.txt") modules built in; engine $host/engine/renpy7; binary $host/akeno-renpy7"
}

# The licences of what libakeno-renpy7.a and the engine folder contain (the wheels' own are in the engine).
copy_licenses() {
    local into=$1 pair w="$ps5/work"
    mkdir -p "$into"
    for pair in "$src/renpy7/sphinx/source/license.rst:RenPy7-MIT.rst" "$src/cpython2/LICENSE:CPython-2.7-PSF.txt" \
        "$src/pygame_sdl2/COPYING.ZLIB:pygame_sdl2-zlib.txt" "$src/pygame_sdl2/COPYING.LGPL21:pygame_sdl2-LGPL-2.1.txt" \
        "$src/ffmpeg/COPYING.LGPLv2.1:FFmpeg-LGPL-2.1.txt" "$src/freetype/docs/FTL.TXT:FreeType-FTL.txt" \
        "$src/libpng/LICENSE:libpng-1.6.43.txt" "$src/libwebp/COPYING:libwebp-BSD-3-Clause.txt" \
        "$w/harfbuzz/harfbuzz-8.3.0/COPYING:HarfBuzz-MIT.txt" "$w/fribidi/fribidi-1.0.13/COPYING:FriBidi-LGPL-2.1.txt" \
        "$w/jpeg/libjpeg-turbo-3.0.2/LICENSE.md:libjpeg-turbo.md" "$w/sdl_image/SDL2_image-2.8.2/LICENSE.txt:SDL2_image-zlib.txt" \
        "$w/bzip2/bzip2-bzip2-1.0.8/LICENSE:bzip2.txt"; do
        [[ -f ${pair%%:*} ]] || { echo "missing licence ${pair%%:*}" >&2; exit 1; }
        cp "${pair%%:*}" "$into/renpy7-${pair##*:}"
    done
}

main() {
    case $1 in
    licenses) copy_licenses "$2" ;;
    host) fetch && stage_host ;;
    ps5-deps) fetch && source "$recipes/ps5.sh" && stage_ps5_deps ;;
    ps5-python) fetch && stage_host && source "$recipes/ps5.sh" && stage_ps5_python ;;
    ps5) fetch && stage_host && source "$recipes/ps5.sh" && stage_ps5_deps && stage_ps5_python && stage_ps5_modules ;;
    test) bash "$native/tests/renpy7/run.sh" ;;
    *) echo "usage: $0 fetch|host|ps5-deps|ps5-python|ps5|test" >&2; exit 2 ;;
    esac
}

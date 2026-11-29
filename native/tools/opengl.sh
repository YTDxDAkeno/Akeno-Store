#!/usr/bin/env bash
# Akeno Gaming Hub - GPU graphics foundation: OpenGL 4.6 / EGL on the PS5 from ps5-opengl
# (BlackBearReloaded/darkxex, GPL-3.0-or-later; Mesa 26.2.0, MIT; OpenGNM PSBC compiler, MIT).
# SPDX-License-Identifier: GPL-3.0-or-later
#
#   native/tools/opengl.sh fetch    pinned sources into native/build/opengl/src
#   native/tools/opengl.sh ps5      the static SDK (libPS5OpenGL.a, EGL/GL headers) for x86_64-sie-ps5
#                                   in native/build/opengl/ps5/sdk, plus the AGC import stubs
#   native/tools/opengl.sh check    host check: the GL test diagnostic against the system's Mesa
#
# ps5-opengl is Mesa with its own Gallium driver that compiles NIR to native GPU code (OpenGNM
# PSBC, ACO) and submits through the console's AGC interface; no RADV, no software rasterizer.
# Upstream fetches Mesa as archive.mesa3d.org's tarball, which this environment cannot reach:
# here the same release comes from a Git mirror, pinned by commit, and upstream's Mesa patch is
# applied with `patch` (it must apply cleanly). Every other pin is upstream's dependencies.json.
set -euo pipefail

here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
native=$(cd "$here/.." && pwd)
repo=$(cd "$native/.." && pwd)
root="$native/build/opengl"
src="$root/src"
gl="$src/ps5-opengl"
jobs=${BUILD_JOBS:-2}

gl_url=https://github.com/darkxex/ps5-opengl
gl_tag=v1.0.2
gl_commit=6b6bb2039f741287ed7f1bc6bc4b2c589709a0ba
mesa_url=https://github.com/chaotic-cx/mesa-mirror
mesa_tag=mesa-26.2.0
mesa_commit=9f0a761020bca92f2b07156a0621e5360cb8eca5
python_pins=(meson==1.10.1 mako==1.3.10 pyyaml==6.0.2 packaging==25.0)
sdk="$repo/ps5/.deps/native-app/.deps/native/ps5-payload-sdk"

clone() { # url tag commit dir
    if [[ -e $4/.akeno-$3 ]]; then return; fi
    rm -rf "$4"
    git -c advice.detachedHead=false clone -q --depth 1 --branch "$2" "$1" "$4"
    local got
    got=$(git -C "$4" rev-parse HEAD)
    if [[ $3 != PENDING && $got != "$3" ]]; then echo "$4: expected $3, got $got" >&2; exit 1; fi
    echo "  $(basename "$4") $2 ($got)"
    touch "$4/.akeno-$3"
}

fetch() {
    mkdir -p "$src"
    clone "$gl_url" "$gl_tag" "$gl_commit" "$gl"
    if [[ ! -x $root/venv/bin/meson ]]; then
        python3 -m venv "$root/venv"
        "$root/venv/bin/pip" install -q "${python_pins[@]}"
    fi
    # Upstream's own fetcher for the compiler repositories (it verifies the patched PSBC tree).
    (cd "$gl" && "$root/venv/bin/python" -I - tools/fetch-sources.py <<'PY'
import importlib.util, sys
spec = importlib.util.spec_from_file_location("fetch", sys.argv[1])
fetch = importlib.util.module_from_spec(spec)
spec.loader.exec_module(fetch)
(fetch.ROOT / "third_party").mkdir(exist_ok=True)
for name in ("opengnm-psbc", "opengnm", "SPIRV-Headers", "Vulkan-Headers"):
    fetch.fetch_repo(name, fetch.PINS["repositories"][name])
PY
    )
    local mesa="$gl/third_party/mesa-26.2.0"
    if [[ ! -f $mesa/.akeno-patched ]]; then
        clone "$mesa_url" "$mesa_tag" "$mesa_commit" "$mesa"
        [[ $(cat "$mesa/VERSION") == 26.2.0 ]] || { echo "Mesa: unexpected VERSION" >&2; exit 1; }
        rm -rf "$mesa/.git"
        # The patch edits some files several times in sequence: apply it for real (as upstream does)
        # and drop the tree when any hunk fails.
        patch --batch --forward -p1 -d "$mesa" <"$gl/toolchain/mesa-ps5.patch" >"$root/mesa-patch.log" ||
            { rm -rf "$mesa"; tail "$root/mesa-patch.log" >&2; echo "Mesa: patch failed" >&2; exit 1; }
        touch "$mesa/.akeno-patched"
        echo "  Mesa 26.2.0: ps5-opengl platform patch applied"
    fi
}

# A finished SDK is reused without touching its tree (Mesa takes ~1.5 h, and ninja may start over
# when the build tree is reached through another path, e.g. a symlinked shared cache). The shims
# archive records the hash of runtime_shims.c it was built from (mtimes change on checkout).
# AKENO_GL_REBUILD=1 forces the full build.
cached_ps5() {
    local out="$root/ps5" want have=
    [[ ${AKENO_GL_REBUILD:-0} != 1 && -f $out/sdk/manifest.sha256 && -f $out/stubs/libSceAgc.so &&
        -f $out/libakeno-gl-shims.a ]] || return 1
    want=$(sha256sum "$native/src/play/gl/runtime_shims.c" | cut -c1-64)
    [[ -f $out/.shims-sha ]] && have=$(cat "$out/.shims-sha")
    # Caches from before this marker: accepted, the archive came from the same pinned file.
    [[ -z $have || $have == "$want" ]] || return 1
    (cd "$out/sdk" && sha256sum --check --strict --quiet manifest.sha256) || return 1
    echo "ps5-opengl SDK: $out/sdk (cached)"
}

build_ps5() {
    [[ -x $sdk/bin/prospero-clang ]] || { echo "payload SDK missing: run ps5/tools/fetch-toolchain.sh" >&2; exit 1; }
    export PATH="$root/venv/bin:$PATH" PS5_PAYLOAD_SDK="$sdk" PSBC_JOBS=$jobs MAKEFLAGS=-j$jobs
    local out="$root/ps5"
    mkdir -p "$out/stubs"
    # Upstream's sdk-gl46 target without the host compiler tests (`make test-compiler`,
    # AKENO_GL_TESTS=1 runs them) and with the Mesa patch already applied by fetch(). The host
    # compiler build also generates the format tables and packet headers the PS5 build needs.
    if [[ ! -f $root/.psbc-host ]]; then
        (cd "$gl" && bash toolchain/build-opengnm-psbc.sh)
        touch "$root/.psbc-host"
    fi
    (cd "$gl" && bash toolchain/build-opengnm-psbc-ps5.sh --if-needed)
    local mesa_script="$gl/toolchain/build-mesa-ps5.akeno.sh"
    sed 's|^bash "$project_dir/toolchain/apply-mesa-ps5-patch.sh".*$|: # patch applied by Akeno opengl.sh|' \
        "$gl/toolchain/build-mesa-ps5.sh" | sed "s|ninja -C \"\$build_dir\"|ninja -j$jobs -C \"\$build_dir\"|" >"$mesa_script"
    grep -q '^: # patch applied by Akeno' "$mesa_script" || { echo "build-mesa-ps5.sh changed" >&2; exit 1; }
    (cd "$gl" && PS5_MESA_CROSS_FILE="$sdk/toolchain/prospero.ini" bash "$mesa_script")
    if [[ ${AKENO_GL_TESTS:-0} == 1 ]]; then make -C "$gl" test-compiler; fi
    (cd "$gl" && bash toolchain/install-ps5-opengl-gl46.sh "$out/sdk")
    (cd "$out/sdk" && sha256sum --check --strict --quiet manifest.sha256)
    # AGC import stubs (link-only facades naming the system functions the driver imports).
    local name
    for name in agc_link_stub:libSceAgc agc_driver_link_stub:libSceAgcDriver; do
        "$repo/ps5/tools/ps5-cc" -std=gnu11 -O2 -fPIC -w -c "$gl/native-app/${name%%:*}.c" -o "$out/stubs/${name##*:}.o"
        "$sdk/bin/prospero-lld" --shared -soname "${name##*:}.prx" -o "$out/stubs/${name##*:}.so" "$out/stubs/${name##*:}.o"
    done
    # libc functions the compiler's debug paths reference (src/play/gl/runtime_shims.c).
    "$repo/ps5/tools/ps5-cc" -std=gnu11 -O2 -Wall -ffunction-sections -fdata-sections \
        -c "$native/src/play/gl/runtime_shims.c" -o "$out/runtime_shims.o"
    rm -f "$out/libakeno-gl-shims.a" && llvm-ar-18 rcs "$out/libakeno-gl-shims.a" "$out/runtime_shims.o"
    sha256sum "$native/src/play/gl/runtime_shims.c" | cut -c1-64 >"$out/.shims-sha"
    echo "ps5-opengl SDK: $out/sdk ($(du -sh "$out/sdk/lib/libPS5OpenGL.a" | cut -f1) libPS5OpenGL.a)"
}

# stubs <out dir> [other stub .so...]: libSceAgc.so and libSceAgcDriver.so naming every function that
# ps5-opengl's stubs and the given modules of the same name define (Wine's come from Prospero Win),
# so one eboot can carry both runtimes. The bodies are never run: the console binds the imports.
merge_stubs() {
    local out=$1 module
    shift
    mkdir -p "$out"
    for module in libSceAgc libSceAgcDriver; do
        local inputs=("$root/ps5/stubs/$module.o") other
        for other in "$@"; do [[ $(basename "$other") == "$module.so" ]] && inputs+=("$other"); done
        local input
        for input in "${inputs[@]}"; do
            if [[ $input == *.so ]]; then llvm-nm-18 -D --defined-only "$input"; else llvm-nm-18 --defined-only "$input"; fi
        done | awk '$2 == "T" { print $3 }' | sort -u | sed 's/.*/void &(void) {}/' >"$out/$module.c"
        "$repo/ps5/tools/ps5-cc" -std=gnu11 -O2 -fPIC -w -c "$out/$module.c" -o "$out/$module.o"
        "$sdk/bin/prospero-lld" --shared -soname "$module.prx" -o "$out/$module.so" "$out/$module.o"
    done
    echo "AGC stubs: $(grep -c . "$out/libSceAgc.c") + $(grep -c . "$out/libSceAgcDriver.c") functions in $out"
}

case ${1:-} in
fetch) fetch ;;
ps5) cached_ps5 || { fetch; build_ps5; } ;;
stubs) shift; merge_stubs "$@" ;;
*) echo "usage: $0 fetch|ps5|stubs <out> [stub.so...]" >&2; exit 2 ;;
esac

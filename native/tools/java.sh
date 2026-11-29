#!/usr/bin/env bash
# Akeno Gaming Hub - the PS5 Java runtime: HotSpot and the core JDK natives of the OpenJDK 25
# port ps5-java25-homebrew (mateo-cogeanu, GPL-2.0 with Classpath Exception), built on Linux
# with Akeno's toolchain (clang-18 / payload SDK v0.42, target x86_64-sie-ps5).
# SPDX-License-Identifier: GPL-3.0-or-later (this script); OpenJDK stays GPL-2.0+CPE.
#
#   native/tools/java.sh fetch      pinned sources: port + FreeBSD OpenJDK, port patches + Akeno patch
#   native/tools/java.sh configure  OpenJDK configure for x86_64-sie-ps5 (conf ps5-akeno)
#   native/tools/java.sh build      make hotspot java.base-libs (long: hours with BUILD_JOBS=2)
#   native/tools/java.sh archive    static archives in native/build/java/ps5/lib:
#                                   libakeno-jvm.a (HotSpot, constructors staged) and
#                                   libakeno-jdk.a (java, zip, jimage, net, nio, verify)
#   native/tools/java.sh all        everything above
#
# The port's own tools (Development/tools/*.py) hard-code macOS paths (/opt/homebrew, brew,
# gmake); this script does the same steps with Linux tools. Akeno patch: java.home is not
# /app0/assets/java25 but the value of AKENO_JVM_HOME, set by Akeno before JNI_CreateJavaVM
# (the component /data/akeno/runtimes/jvm/<version>/).
set -euo pipefail

here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
native=$(cd "$here/.." && pwd)
repo=$(cd "$native/.." && pwd)
root="$native/build/java"
port="$root/port"
jdk="$root/openjdk"
out="$root/ps5"
jobs=${BUILD_JOBS:-2}
conf=ps5-akeno
sdk="$repo/ps5/.deps/native-app/.deps/native/ps5-payload-sdk"
boot=${JAVA25_BOOT_JDK:-/usr/lib/jvm/java-25-openjdk-amd64}

port_url=https://github.com/mateo-cogeanu/ps5-java25-homebrew
port_commit=95fb41d8a11b7f0b66450b75ac6e17d095a1189f
jdk_url=https://github.com/freebsd/openjdk.git
jdk_commit=b219cdec88ca2e165711f63b8158ab78303facc8 # jdk-25.0.4+7-freebsd-1 (port: upstream.json)

pin() { # url commit dir
    if [[ -e $3/.akeno-$2 ]]; then return; fi
    rm -rf "$3"
    git init -q "$3"
    git -C "$3" fetch -q --depth 1 "$1" "$2"
    git -C "$3" -c advice.detachedHead=false checkout -q FETCH_HEAD
    [[ $(git -C "$3" rev-parse HEAD) == "$2" ]] || { echo "$3: not $2" >&2; exit 1; }
    touch "$3/.akeno-$2"
}

fetch() {
    mkdir -p "$root"
    pin "$port_url" "$port_commit" "$port"
    [[ $(python3 -I -c 'import json,sys;print(json.load(open(sys.argv[1]))["commit"])' \
        "$port/Development/java25/upstream.json") == "$jdk_commit" ]] || { echo "port pins another OpenJDK" >&2; exit 1; }
    pin "$jdk_url" "$jdk_commit" "$jdk"
    if [[ ! -e $jdk/.akeno-patched ]]; then
        local p
        for p in "$port"/Development/java25/patches/*.patch "$here"/java-patches/*.patch; do
            [[ -f $p ]] || continue
            git -C "$jdk" apply --whitespace=nowarn "$p" || { echo "patch failed: $p" >&2; exit 1; }
        done
        touch "$jdk/.akeno-patched"
        echo "  patches: $(ls "$port"/Development/java25/patches/*.patch | wc -l) port + $(ls "$here"/java-patches/*.patch | wc -l) Akeno"
    fi
}

# The port's java25_cc.py: C++ compilations through the C++ driver (libc++ headers first).
# With clang 18 the SDK driver appends crt1.o to every command without -c, -E included (the
# port's clang 22 does not); under "-x c" the preprocessor then reads crt1.o as C source and
# OpenJDK's generated SocketOptionRegistry.java gets its bytes. So -E adds -nostartfiles.
wrapper() {
    mkdir -p "$root/bin"
    cat >"$root/bin/ps5-cc" <<EOF
#!/bin/sh
for a; do if [ "\$a" = -E ]; then set -- -nostartfiles "\$@"; break; fi; done
for a; do case \$a in -std=c++*|-std=gnu++*|c++|c++-header|*.cpp|*.cc|*.cxx|*.hpp) exec "$sdk/bin/prospero-clang++" "\$@";; esac; done
exec "$sdk/bin/prospero-clang" "\$@"
EOF
    chmod +x "$root/bin/ps5-cc"
}

configure() {
    [[ -x $boot/bin/javac ]] || { echo "boot JDK 25 missing: apt-get install openjdk-25-jdk-headless or JAVA25_BOOT_JDK" >&2; exit 2; }
    [[ -x $sdk/bin/prospero-clang ]] || { echo "payload SDK missing: run ps5/tools/fetch-toolchain.sh" >&2; exit 2; }
    wrapper
    # Same options as java25_source.py --bootstrap, Linux paths; LLVM 18 instead of Homebrew's.
    # The boot JDK refuses to run with JAVA_TOOL_OPTIONS/_JAVA_OPTIONS (proxy settings of CI shells).
    (cd "$jdk" && unset JAVA_TOOL_OPTIONS _JAVA_OPTIONS && LLVM_CONFIG=$(command -v llvm-config-18) bash configure \
        --openjdk-target=x86_64-unknown-freebsd --with-jvm-variants=server --with-boot-jdk="$boot" \
        --disable-warnings-as-errors --enable-headless-only --with-toolchain-type=clang \
        --with-native-debug-symbols=none --with-freetype=bundled \
        CC="$root/bin/ps5-cc" CXX="$sdk/bin/prospero-clang++" BUILD_CC=clang-18 BUILD_CXX=clang++-18 \
        AR=llvm-ar-18 NM=llvm-nm-18 OBJCOPY=llvm-objcopy-18 STRIP=llvm-strip-18 BUILD_AR=llvm-ar-18 BUILD_NM=llvm-nm-18 \
        --enable-ps5-bootstrap --with-conf-name=$conf --with-jobs="$jobs" --with-sysroot="$sdk" \
        --with-stdc++lib=dynamic --with-extra-cxxflags=-fno-stack-protector --with-jvm-features=-dtrace) \
        >"$root/configure.log" 2>&1 || { tail -30 "$root/configure.log"; exit 1; }
    echo "  configure ok ($root/configure.log)"
}

build() {
    wrapper
    (unset JAVA_TOOL_OPTIONS _JAVA_OPTIONS; make -C "$jdk" CONF=$conf JOBS="$jobs" hotspot java.base-java java.base-libs) >"$root/build.log" 2>&1 \
        || { tail -40 "$root/build.log"; exit 1; }
    echo "  build ok ($root/build.log)"
}

# Like java25_embedded_hotspot.py / java25_builtin_runtime.py: one relocatable object per library,
# constructors moved to .data.rel.ro.jvm_init_array.* (run by Akeno when it starts the VM, not
# when the hub starts), JNI_OnLoad renamed per library.
archive() {
    local b="$jdk/build/$conf" lld=ld.lld-18 objcopy=llvm-objcopy-18 work="$out/obj"
    mkdir -p "$work" "$out/lib"
    stage() { # name object
        local s
        s=$(llvm-readelf-18 -SW "$2" | { grep -oE '\] +\.(init_array|ctors)[^ ]*' || true; } | sed 's/^\] *//' | sort -u)
        local args=() n
        for n in $s; do args+=(--rename-section "$n=.data.rel.ro.jvm_init_array.$1$n"); done
        ((${#args[@]} == 0)) || $objcopy "${args[@]}" "$2"
    }
    find "$b/hotspot/variant-server/libjvm/objs" -maxdepth 1 -name '*.o' | sort >"$work/jvm.rsp"
    [[ -s $work/jvm.rsp ]] || { echo "no HotSpot objects; run build" >&2; exit 1; }
    $lld -r @"$work/jvm.rsp" -o "$work/embedded-jvm.o"
    stage jvm "$work/embedded-jvm.o"
    local libs=() groups=(jvm="$work/embedded-jvm.o") name s
    for name in java zip jimage net nio verify; do
        find "$b/support/native/java.base/lib$name" -maxdepth 1 -name '*.o' | sort >"$work/$name.rsp"
        [[ -s $work/$name.rsp ]] || { echo "no objects for lib$name" >&2; exit 1; }
        $lld -r @"$work/$name.rsp" -o "$work/embedded-$name.o"
        local renames=() defined
        # (a variable, not nm | grep -q: grep -q ends early, nm gets SIGPIPE and pipefail says no)
        defined=$(llvm-nm-18 --defined-only --extern-only "$work/embedded-$name.o")
        for s in JNI_OnLoad JNI_OnUnload; do
            if grep -qE " $s\$" <<<"$defined"; then
                renames+=(--redefine-sym "$s=ps5_${name}_$s")
            fi
        done
        # libzip carries OpenJDK's bundled zlib; Akeno's eboot has its own zlib (EasyRPG, miniz
        # users). Only the JDK's entry points stay global, its zlib copy becomes private.
        if [[ $name == zip ]]; then
            awk '{print $3}' <<<"$defined" | grep -E '^(Java_|JNI_|ZIP_|JDK_)' >"$work/zip.keep" || true
            renames+=(--keep-global-symbols="$work/zip.keep")
        fi
        [[ $name != java ]] || renames+=(--redefine-sym jio_snprintf=ps5_java_jio_snprintf --redefine-sym jio_fprintf=ps5_java_jio_fprintf)
        ((${#renames[@]} == 0)) || $objcopy "${renames[@]}" "$work/embedded-$name.o"
        stage "$name" "$work/embedded-$name.o"
        libs+=("$work/embedded-$name.o")
        groups+=("$name=$work/embedded-$name.o")
    done
    # The JVM's dlopen family goes to the generated table; the rest of the eboot keeps libc's.
    local dl=()
    for s in dlopen dlsym dlclose dlerror dladdr; do dl+=(--redefine-sym "$s=akeno_jvm_$s"); done
    for s in "$work/embedded-jvm.o" "${libs[@]}"; do $objcopy "${dl[@]}" "$s"; done
    python3 -I "$here/java-lookup.py" "$work/lookup.cpp" llvm-nm-18 "${groups[@]}"
    "$repo/ps5/tools/ps5-c++" -std=c++20 -O2 -fno-exceptions -fno-rtti -c "$work/lookup.cpp" -o "$work/lookup.o"
    rm -f "$out/lib/libakeno-jvm.a" "$out/lib/libakeno-jdk.a"
    llvm-ar-18 rcs "$out/lib/libakeno-jvm.a" "$work/embedded-jvm.o"
    llvm-ar-18 rcs "$out/lib/libakeno-jdk.a" "${libs[@]}" "$work/lookup.o"
    # POSIX functions HotSpot and the JDK natives call that Akeno's eboot does not otherwise link
    # (passwd/group, getaddrinfo, pipe2, ...): the port links the SDK's whole libc.a; Akeno takes
    # only the members that define them, so the rest of the eboot keeps its own runtime.
    local members=(__xuname.o getloadavg.o grp.o netdb.o passwd.o pipe2.o syscalls.o times.o)
    rm -rf "$work/libc" && mkdir -p "$work/libc"
    (cd "$work/libc" && llvm-ar-18 x "$sdk/target/lib/libc.a" "${members[@]}")
    # Where Akeno's title runtime (ps5/runtime, libps5runtime.a) has its own version, that one wins.
    local runtime_lib="$repo/ps5/.deps/ps5/lib/libps5runtime.a" m
    [[ -f $runtime_lib ]] || { echo "libps5runtime.a missing: run ps5/tools/build-runtime.sh" >&2; exit 1; }
    llvm-nm-18 --defined-only --extern-only "$runtime_lib" 2>/dev/null | awk 'NF == 3 {print $3}' | sort -u >"$work/runtime.syms"
    for m in "${members[@]}"; do
        llvm-nm-18 --defined-only --extern-only "$work/libc/$m" | awk 'NF == 3 {print $3}' | sort -u |
            comm -12 - "$work/runtime.syms" >"$work/libc/$m.weak"
        [[ ! -s $work/libc/$m.weak ]] || $objcopy --weaken-symbols="$work/libc/$m.weak" "$work/libc/$m"
    done
    rm -f "$out/lib/libakeno-jvm-libc.a"
    llvm-ar-18 rcs "$out/lib/libakeno-jvm-libc.a" "${members[@]/#/$work/libc/}"
    mkdir -p "$out/include"
    cp "$b/support/modules_include/java.base/jni.h" "$b/support/modules_include/java.base/freebsd/jni_md.h" "$out/include/"
    cp "$port/Development/java25/EMBEDDED-RUNTIME-NOTICES.md" "$jdk/LICENSE" "$jdk/ASSEMBLY_EXCEPTION" \
        "$jdk/ADDITIONAL_LICENSE_INFO" "$out/"
    printf 'port %s\nopenjdk %s\n' "$port_commit" "$jdk_commit" >"$out/SOURCES"
    ls -l "$out/lib"
}

case ${1:-all} in
fetch) fetch ;;
configure) fetch; configure ;;
build) build ;;
archive) archive ;;
all) fetch; configure; build; archive ;;
*) echo "usage: $0 fetch|configure|build|archive|all" >&2; exit 2 ;;
esac

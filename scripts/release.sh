#!/usr/bin/env bash
# Builds a release of tgg-melee for one platform into dist/:
#
#   nix develop --command scripts/release.sh [version]                 Linux x86-64
#   nix develop .#windows --command scripts/release.sh --target windows \
#       --types build-release/types.bin [version]                      Windows x86-64
#   nix develop --command scripts/release.sh --target macos \
#       --types <types.bin> [version]                                  macOS arm64, on a Mac
#
# The version defaults to the tag on HEAD (v0.3.1 gives 0.3.1), else
# 0.0.0-dev.<commit>. Each build is a fresh tree (build-release/,
# build-release-windows/, build-release-macos/). The converter's types come
# from this checkout's own DWARF build on Linux; the other platforms take the
# types.bin a Linux build of the same commit wrote (--types), since the DWARF
# build only runs on Linux. For a platform <plat> (x86_64-linux, x86_64-windows,
# aarch64-macos) with target triple <triple>, dist/ gets:
#
#   tgg-melee-<version>-<plat>.tar.gz        the game: the executable, types.bin,
#                                            dat_symbols.txt, its libraries, tgg
#                                            and default-mods/
#   tgg-melee-sdk-<version>-<plat>.tar.gz    the SDK mods build against
#   tgg-melee-<version>-x86_64-linux-debug.tar.gz
#                                            Linux only: tgg-melee.debug, to unpack
#                                            over the game for gdb
#   release-<triple>.json                    the version, layout id and files
#   release.json                             Linux only: the same, for older tgg
#   SHA256SUMS-<triple>                      this platform's files
#
# Files of the other platforms in dist/ are left alone, so dist/ can collect a
# whole release.
#
# TGG_DEFAULT_MODS names mod source folders (manifest.json, src/, include/,
# files/, assets/), separated by spaces. Each is built against the packaged SDK
# into the game's default-mods/<id>/, as TggMod.cmake installs a mod; tgg
# installs them with the game. Without it the release has no default mods.
#
# Linux: the executable runs on glibc 2.34 and later and needs nothing else of
# the system but libgcc_s and what SDL3 opens at runtime (X11 or Wayland,
# a Vulkan driver, PulseAudio or ALSA, udev); zlib and zstd are in lib/. The
# script fails if anything needs a newer glibc or names the Nix store.
# Windows: the DLLs the game loads are beside it. Every DLL they import is a
# system DLL, one of them, or the Visual C++ runtime (SDL3 and nod are
# built with MSVC), which is bundled beside the game from $TGG_VC_RUNTIME.
# macOS: the libraries are in lib/, named through @executable_path, and nothing
# names the Nix store or Homebrew; everything is ad-hoc signed again after.
#
# Then it unpacks the archives, builds the SDK's examples and a mod with a static
# hook against the unpacked SDK, and loads them in the unpacked game headless,
# then the default mods, failing if any is refused (needs a disc image,
# TGG_MELEE_ISO; on Linux bwrap, on Windows Wine and bwrap).
set -euo pipefail

root=$(git rev-parse --show-toplevel)
cd "$root"
dist=dist

die() {
    echo "release.sh: $*" >&2
    exit 1
}

target=linux
types=
version=
while [ $# -gt 0 ]; do
    case $1 in
    --target)
        target=${2:?--target needs linux, windows or macos}
        shift 2
        ;;
    --types)
        types=${2:?--types needs a types.bin}
        shift 2
        ;;
    -*) die "unknown option $1" ;;
    *)
        version=$1
        shift
        ;;
    esac
done
case $target in
linux)
    plat=x86_64-linux
    triple=x86_64-linux-gnu
    exe=tgg-melee
    build=build-release
    ;;
windows)
    plat=x86_64-windows
    triple=x86_64-windows-gnu
    exe=tgg-melee.exe
    build=build-release-windows
    ;;
macos)
    plat=aarch64-macos
    triple=aarch64-apple-darwin
    exe=tgg-melee
    build=build-release-macos
    ;;
*) die "--target is linux, windows or macos, not $target" ;;
esac
if [ "$target" != linux ]; then
    [ -n "$types" ] || die "--target $target needs --types <types.bin> from a Linux build of this commit"
fi
if [ -n "$types" ]; then
    [ -f "$types" ] || die "no $types"
    types=$(cd "$(dirname "$types")" && pwd)/$(basename "$types")
fi

if [ -z "$version" ]; then
    if tag=$(git describe --tags --exact-match --match 'v[0-9]*' 2>/dev/null); then
        version=${tag#v}
    else
        version="0.0.0-dev.$(git rev-parse --short=12 HEAD)"
    fi
fi
[[ $version =~ ^[0-9]+\.[0-9]+\.[0-9]+(-[0-9A-Za-z.-]+)?$ ]] ||
    die "'$version' isn't a version like 0.3.1"
commit=$(git rev-parse HEAD)
# Archive times and the commit's time, so the same commit packs the same way.
SOURCE_DATE_EPOCH=$(git log -1 --format=%ct)
export SOURCE_DATE_EPOCH

# A buildFHSEnv parent exports this, and it links the FHS glibc.
unset NIX_CFLAGS_LINK

case $target in
linux)
    # The types the other platforms use too, when given (--types); else this
    # tree's own DWARF build
    if [ -n "$types" ]; then
        cmake -S . -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo \
            -DTGG_PORTABLE=ON -DTGG_VERSION="$version" -UMELEE_DWARF_ELF -DTGG_TYPES_FILE="$types"
    else
        cmake -S . -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo \
            -DTGG_PORTABLE=ON -DTGG_VERSION="$version" -UMELEE_DWARF_ELF -UTGG_TYPES_FILE
        ninja -C "$build" ${TGG_JOBS:+-j "$TGG_JOBS"} dwarf
    fi
    ;;
windows)
    cmake -S . -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo \
        -DCMAKE_TOOLCHAIN_FILE="$root/cmake/toolchains/mingw-w64-x86_64.cmake" \
        -DTGG_VERSION="$version" -DTGG_TYPES_FILE="$types"
    ;;
macos)
    cmake -S . -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo \
        -DCMAKE_TOOLCHAIN_FILE="$root/cmake/toolchains/macos.cmake" \
        -DTGG_VERSION="$version" -DTGG_TYPES_FILE="$types"
    ;;
esac
ninja -C "$build" ${TGG_JOBS:+-j "$TGG_JOBS"}
ctest --test-dir "$build" --output-on-failure -E '^gfx-(smoke|conformance)$' ${TGG_JOBS:+-j "$TGG_JOBS"}
ctest --test-dir "$build" -V -R '^gfx-(smoke|conformance)$'

sdk_json="$build/tgg-melee-sdk/tgg-game-sdk.json"
field() { python3 -c 'import json, sys; print(json.load(open(sys.argv[1]))[sys.argv[2]])' "$sdk_json" "$1"; }
abi=$(field game_abi)
api=$(field api)
api_version=$(field api_version)
glibc=$(field glibc)
[ "$(field target)" = "$triple" ] || die "the SDK is for $(field target), not $triple"
[ "$(field version)" = "$version" ] || die "the SDK says version $(field version), not $version"
if [ "$target" = windows ]; then
    # Bit-fields as on Linux, in mods too (cmake/toolchains/mingw-w64-x86_64.cmake)
    grep -q -- '"-mno-ms-bitfields"' "$sdk_json" || die "the Windows SDK's options lack -mno-ms-bitfields"
fi

name="tgg-melee-$version-$plat"
sdk_name="tgg-melee-sdk-$version-$plat"
stage="$dist/.stage-$plat"
rm -rf "$stage" "$dist/$name"*.tar.gz "$dist/$sdk_name.tar.gz" "$dist/release-$triple.json" \
    "$dist/SHA256SUMS-$triple"
[ "$target" = linux ] && rm -f "$dist/release.json"
game="$stage/$name"
mkdir -p "$game"
cp "$build/$exe" "$build/types.bin" "$build/dat_symbols.txt" "$game/"

package_linux() {
    mkdir -p "$game/lib" "$stage/debug/$name"
    # The debug info split out. The mod loader finds statics in a table the
    # build links in, so stripping the debug info costs it nothing.
    objcopy --only-keep-debug "$game/tgg-melee" "$stage/debug/$name/tgg-melee.debug"
    strip --strip-debug "$game/tgg-melee"
    objcopy --add-gnu-debuglink="$stage/debug/$name/tgg-melee.debug" "$game/tgg-melee"

    # The libraries it links go in lib/, but for glibc's own (libc, libm, libdl,
    # libpthread, librt, ld-linux) and libgcc_s, which every distribution has
    # and which have to match the system's glibc.
    local lib path file newest
    for lib in $(patchelf --print-needed "$game/tgg-melee"); do
        case $lib in
        libc.so.6 | libm.so.6 | libdl.so.2 | libpthread.so.0 | librt.so.1 | ld-linux-x86-64.so.2 | libgcc_s.so.1) ;;
        *)
            path=$(ldd "$build/tgg-melee" | awk -v lib="$lib" '$1 == lib { print $3 }')
            [ -f "$path" ] || die "can't find $lib"
            cp -L "$path" "$game/lib/$lib"
            chmod 644 "$game/lib/$lib"
            patchelf --remove-rpath "$game/lib/$lib"
            ;;
        esac
    done
    patchelf --set-interpreter /lib64/ld-linux-x86-64.so.2 --set-rpath '$ORIGIN/lib' "$game/tgg-melee"

    portable "$game/tgg-melee" "$game"/lib/*
    local reported
    reported=$("$game/tgg-melee" --version)
    [[ $reported == "tgg-melee $version (game layout $abi,"* ]] || die "--version says: $reported"
}

# Nothing may name the Nix store, and nothing may need a newer glibc than
# releases run on.
portable() { # portable <file>...
    local file newest
    for file in "$@"; do
        if readelf -ld "$file" | grep -q /nix/store; then
            die "$file still names the Nix store"
        fi
        # The versions the dynamic linker checks before anything runs, weak
        # references' included.
        newest=$(readelf -V "$file" | grep -o 'Name: GLIBC_[0-9.]*' | sed 's/.*GLIBC_//' |
            sort -V | tail -1)
        if [ -n "$newest" ] && [ "$(printf '%s\n%s\n' "$newest" "$glibc" | sort -V | tail -1)" != "$glibc" ]; then
            objdump -T "$file" | awk '/\*UND\*/ && /GLIBC_/ { print "  " $(NF-1), $NF }' |
                sort -V | tail -20 >&2
            die "$file needs glibc $newest; releases run on $glibc (host/glibc_compat.c)"
        fi
    done
}

# DLLs every Windows 10 and 11 has. api-ms-win-* and ext-ms-win-* are API sets
# the system resolves.
windows_system_dlls=" advapi32.dll bcrypt.dll cfgmgr32.dll comctl32.dll comdlg32.dll crypt32.dll
 d3d11.dll d3d12.dll d3dcompiler_47.dll dbghelp.dll dcomp.dll dwmapi.dll dxgi.dll gdi32.dll hid.dll
 bcryptprimitives.dll imm32.dll kernel32.dll msvcrt.dll ntdll.dll ole32.dll oleaut32.dll opengl32.dll powrprof.dll
 rpcrt4.dll secur32.dll setupapi.dll shell32.dll shlwapi.dll ucrtbase.dll user32.dll userenv.dll
 uxtheme.dll version.dll winmm.dll ws2_32.dll xinput1_4.dll iphlpapi.dll winhttp.dll mf.dll
 mfplat.dll mfreadwrite.dll propsys.dll dxcore.dll dinput8.dll "
# The Visual C++ runtime, which SDL3.dll and nod.dll need
windows_vc_dlls=" msvcp140.dll msvcp140_1.dll msvcp140_2.dll msvcp140_atomic_wait.dll vcruntime140.dll vcruntime140_1.dll concrt140.dll "

package_windows() {
    # The DLLs the build put beside the game: SDL3, nod and
    # the compiler's thread runtime
    local dll file import vc=
    for dll in "$build"/*.dll; do
        cp "$dll" "$game/"
    done
    x86_64-w64-mingw32-strip --strip-debug "$game/tgg-melee.exe"
    local bundled
    windows_system_dlls=$(echo $windows_system_dlls)
    windows_system_dlls=" $windows_system_dlls "
    bundled=" $(cd "$game" && ls *.dll | tr '[:upper:]' '[:lower:]' | tr '\n' ' ') "
    for file in "$game"/*.exe "$game"/*.dll; do
        for import in $(x86_64-w64-mingw32-objdump -p "$file" | awk '/DLL Name:/ { print tolower($3) }'); do
            case $import in
            api-ms-win-* | ext-ms-win-*) continue ;;
            esac
            if [[ $bundled == *" $import "* || $windows_system_dlls == *" $import "* ]]; then
                continue
            fi
            if [[ $windows_vc_dlls == *" $import "* ]]; then
                [[ $vc == *" $import "* ]] || vc+=" $import "
                continue
            fi
            die "$(basename "$file") imports $import, which isn't bundled or part of Windows"
        done
    done
    vc=$(echo $vc | tr ' ' '\n' | sort | tr '\n' ' ')
    # The Visual C++ runtime goes beside the game (app-local, as Microsoft's
    # redistribution terms allow), from $TGG_VC_RUNTIME: a folder with the
    # runtime's DLLs, which the release workflow takes from a Windows runner
    if [ -z "${TGG_VC_RUNTIME:-}" ]; then
        echo "release.sh: TGG_VC_RUNTIME unset: players need the Visual C++ runtime (${vc:-nothing})"
        return
    fi
    local src
    for dll in $vc; do
        src=$(find "$TGG_VC_RUNTIME" -maxdepth 1 -iname "$dll" | head -n 1)
        [ -n "$src" ] || die "TGG_VC_RUNTIME has no $dll"
        cp "$src" "$game/$dll"
    done
    echo "release.sh: bundled the Visual C++ runtime: ${vc:-nothing}"
}

# macos_bundle <executable>: every library the executable loads but the
# system's goes in lib/ beside it, named through @executable_path, followed
# through the libraries' own dependencies. A library named through @rpath is
# looked up in the build folder (nod) and the executable's rpaths. Then
# everything is signed again and checked to load nothing from outside.
macos_bundle() {
    local exe=$1 lib
    lib=$(dirname "$exe")/lib
    mkdir -p "$lib"
    local rpaths queue file dep base path
    rpaths=$(otool -l "$exe" | awk '/LC_RPATH/ { getline; getline; print $2 }')
    queue=("$exe")
    while [ ${#queue[@]} -gt 0 ]; do
        file=${queue[0]}
        queue=("${queue[@]:1}")
        # A library's first line after the header is its own id
        for dep in $(otool -L "$file" | tail -n +2 | awk '{ print $1 }'); do
            case $dep in
            /usr/lib/* | /System/*) continue ;;
            @executable_path/lib/*) continue ;;
            esac
            base=$(basename "$dep")
            [ "$base" = "$(basename "$file")" ] && continue
            if [ ! -f "$lib/$base" ]; then
                path=
                case $dep in
                @rpath/* | @executable_path/* | @loader_path/*)
                    local dir
                    for dir in "$root/$build" $rpaths; do
                        [ -f "$dir/$base" ] && { path=$dir/$base; break; }
                    done
                    ;;
                *) path=$dep ;;
                esac
                [ -f "$path" ] || die "can't find $dep, which $(basename "$file") loads"
                cp -L "$path" "$lib/$base"
                chmod 644 "$lib/$base"
                install_name_tool -id "@executable_path/lib/$base" "$lib/$base" 2>/dev/null
                queue+=("$lib/$base")
            fi
            install_name_tool -change "$dep" "@executable_path/lib/$base" "$file" 2>/dev/null
        done
    done
    local rpath
    for rpath in $rpaths; do
        install_name_tool -delete_rpath "$rpath" "$exe" 2>/dev/null
    done
    rmdir "$lib" 2>/dev/null || true
    # install_name_tool breaks the signatures; arm64 runs only signed code
    local files=("$exe")
    [ -d "$lib" ] && files+=("$lib"/*.dylib)
    for file in "${files[@]}"; do
        codesign --force --sign - "$file" 2>/dev/null || die "can't sign $file"
    done
    for file in "${files[@]}"; do
        if otool -L "$file" | tail -n +2 | grep -Eq '/nix/store|/opt/homebrew|/usr/local|@rpath'; then
            otool -L "$file" >&2
            die "$file still loads a library from outside the release"
        fi
        if otool -l "$file" | grep -A2 LC_RPATH | grep -Eq '/nix/store|/opt/homebrew'; then
            die "$file still has an rpath outside the release"
        fi
    done
}

package_macos() {
    macos_bundle "$game/tgg-melee"
    rm -f "$game"/*.dylib
    local reported
    reported=$("$game/tgg-melee" --version)
    [[ $reported == "tgg-melee $version (game layout $abi,"* ]] || die "--version says: $reported"
}

"package_$target"

# tgg goes beside the game: the game runs it to restart into a replay's mods
# (tgg/restart.h). The release of scripts/tgg-cli.version (TGG_CLI_VERSION
# overrides it), downloaded and checked against that release's SHA256SUMS.
# TGG_CLI_VERSION=none leaves it out, for a build that won't be published.
bundle_tgg() {
    local version=${TGG_CLI_VERSION:-$(cat scripts/tgg-cli.version)}
    if [ "$version" = none ]; then
        echo "release.sh: NO tgg: the game can't restart into a replay's mods" >&2
        return
    fi
    local triple archive exe
    case $target in
    linux) triple=x86_64-unknown-linux-musl archive=tar.gz exe=tgg ;;
    windows) triple=x86_64-pc-windows-msvc archive=zip exe=tgg.exe ;;
    macos) triple=universal-apple-darwin archive=tar.gz exe=tgg ;;
    esac
    local name="tgg-$version-$triple"
    local url="https://assets.textures.gg/cli/$version"
    local tmp="$stage/tgg"
    mkdir -p "$tmp"
    curl -fsSL --retry 5 --retry-all-errors -o "$tmp/$name.$archive" "$url/$name.$archive" ||
        die "can't download $name.$archive"
    curl -fsSL --retry 5 --retry-all-errors -o "$tmp/SHA256SUMS" "$url/SHA256SUMS" ||
        die "can't download tgg $version's SHA256SUMS"
    (cd "$tmp" && grep " $name.$archive\$" SHA256SUMS | sha256sum -c --quiet -) ||
        die "$name.$archive doesn't match its SHA256SUMS"
    if [ "$archive" = zip ]; then
        python3 -m zipfile -e "$tmp/$name.$archive" "$tmp"
    else
        tar -xzf "$tmp/$name.$archive" -C "$tmp"
    fi
    cp "$tmp/$name/$exe" "$game/$exe"
    chmod 755 "$game/$exe"
    [ -f "$tmp/$name/LICENSE" ] || die "$name.$archive has no LICENSE"
    cp "$tmp/$name/LICENSE" "$game/tgg-LICENSE"
    rm -rf "$tmp"
    echo "release.sh: bundled tgg $version"
}
bundle_tgg

# The SDK, as the build wrote it.
cp -r "$build/tgg-melee-sdk" "$stage/$sdk_name"
sdk="$root/$stage/$sdk_name"
# Its tgg-script runs on other distributions and Macs, as the game does
case $target in
linux)
    patchelf --set-interpreter /lib64/ld-linux-x86-64.so.2 --remove-rpath "$sdk/tools/tgg-script"
    portable "$sdk/tools/tgg-script"
    ;;
macos) macos_bundle "$sdk/tools/tgg-script" ;;
esac

# use_sdk <sdk folder>: the cmake arguments that build mods for this platform
# against that SDK
use_sdk() {
    mod_cmake_args=(-G Ninja -DTGG_SDK="$1")
    case $target in
    windows) mod_cmake_args+=(-DCMAKE_TOOLCHAIN_FILE="$root/cmake/toolchains/mingw-w64-x86_64.cmake") ;;
    macos)
        [ -f "$1/toolchain.cmake" ] || die "the macOS SDK has no toolchain.cmake"
        [ -f "$1/tools/macos-as.sh" ] || die "the macOS SDK has no tools/macos-as.sh"
        mod_cmake_args+=(-DCMAKE_TOOLCHAIN_FILE="$1/toolchain.cmake")
        ;;
    esac
}
use_sdk "$sdk"

# mod_licenses <source folder> <mod folder>: the license files in a mod's
# source (its own, and those of code it vendors, like Mbed TLS in tgg.http) go
# in its licenses/, at the same relative paths
mod_licenses() {
    local f
    (cd "$1" && find . -type f \( -iname 'LICEN[CS]E*' -o -iname 'COPYING*' -o -iname 'NOTICE*' \) |
        LC_ALL=C sort) | while read -r f; do
        mkdir -p "$2/licenses/$(dirname "$f")"
        cp "$1/$f" "$2/licenses/$f"
    done
}

# build_mod <source folder> <mods folder> <work folder>: builds the mod into
# <mods folder>/<id>/ as tgg mod build does, through a CMake project of its
# own naming the mod's manifest and src/**/*.c. A mod without sources (a script
# mod, or files only) is its manifest and folders. Either way it carries its
# license files (mod_licenses).
build_mod() {
    local src=$1 mods=$2 work=$3 id sources
    src=$(cd "$src" && pwd)
    [ -f "$src/manifest.json" ] || die "$src has no manifest.json"
    id=$(python3 -c 'import json, sys; print(json.load(open(sys.argv[1]))["id"])' "$src/manifest.json")
    sources=
    if [ -d "$src/src" ]; then
        sources=$(cd "$src" && find src -name '*.c' | LC_ALL=C sort | sed "s|^|        \"$src/|; s|\$|\"|")
    fi
    if [ -z "$sources" ]; then
        mkdir -p "$mods/$id"
        cp "$src/manifest.json" "$mods/$id/"
        local folder
        for folder in files assets include scripts; do
            [ -d "$src/$folder" ] && cp -r "$src/$folder" "$mods/$id/"
        done
        mod_licenses "$src" "$mods/$id"
        return 0
    fi
    mkdir -p "$work/$id/project"
    cat >"$work/$id/project/CMakeLists.txt" <<EOF
cmake_minimum_required(VERSION 3.25)
project(tgg-mod LANGUAGES C)
include("\${TGG_SDK}/TggMod.cmake")
tgg_use_sdk("\${TGG_SDK}")
tgg_add_mod(mod
    MANIFEST "$src/manifest.json"
    SOURCES
$sources)
EOF
    cmake -S "$work/$id/project" -B "$work/$id/build" "${mod_cmake_args[@]}" \
        -DTGG_MODS_DIR="$mods" --log-level=WARNING >/dev/null ||
        die "can't configure $id against the packaged SDK"
    ninja -C "$work/$id/build" >/dev/null || die "can't build $id against the packaged SDK"
    mod_licenses "$src" "$mods/$id"
}

# The default mods, in the game's default-mods/
if [ -n "${TGG_DEFAULT_MODS:-}" ]; then
    mkdir -p "$game/default-mods"
    for mod in $TGG_DEFAULT_MODS; do
        build_mod "$mod" "$root/$game/default-mods" "$root/$build/default-mods"
    done
    echo "release.sh: default mods: $(ls "$game/default-mods" | tr '\n' ' ')"
else
    echo "release.sh: NO DEFAULT MODS: set TGG_DEFAULT_MODS to the mod folders the release ships" >&2
fi

# The licenses, the third-party notices and where to get the source, in the
# game and the SDK. notices.py fails on a linked or bundled library that
# licenses/third-party.json doesn't cover.
if [[ $version == *-dev.* ]]; then source_ref=$commit; else source_ref=v$version; fi
python3 scripts/notices.py write --build "$build" --target "$target" --package "$game" \
    --package "$sdk" --version "$version" $([ -f "$game/tgg-LICENSE" ] && echo --tgg) \
    --out "$stage/THIRD-PARTY-NOTICES.txt" || die "the third-party notices are incomplete"
cat >"$stage/SOURCE.txt" <<SOURCE
The source of tgg-melee $version

This build was made from tgg-melee's commit
$commit.
tgg-melee is free software under the GNU General Public License, version 3 or
later (LICENSE). It includes the archive converter melee-dat, which is under
the GNU Affero General Public License, version 3 or later. You can get the
complete corresponding source code of this build, at no charge:

- at https://github.com/texturesgg/tgg-melee/tree/$source_ref
- or, if that page doesn't open for you, by writing to Saavylab LLC at
  contact@textures.gg and naming this version. This offer is good for three
  years after this version was released, or for as long as it is offered for
  download, whichever is longer.

The third-party software it is built with, and the licenses it comes under, are
in THIRD-PARTY-NOTICES.txt. LICENSES.md says what in the source is under what.
SOURCE
for folder in "$game" "$sdk"; do
    cp LICENSE LICENSES.md "$stage/THIRD-PARTY-NOTICES.txt" "$stage/SOURCE.txt" "$folder/"
done
rm "$stage/THIRD-PARTY-NOTICES.txt" "$stage/SOURCE.txt"

pack() { # pack <archive> <dir> <name>
    tar --sort=name --mtime="@$SOURCE_DATE_EPOCH" --owner=0 --group=0 --numeric-owner \
        --format=gnu -C "$2" -c "$3" | gzip -9n >"$1"
}
archives=("$name.tar.gz" "$sdk_name.tar.gz")
pack "$dist/$name.tar.gz" "$stage" "$name"
pack "$dist/$sdk_name.tar.gz" "$stage" "$sdk_name"
if [ "$target" = linux ]; then
    pack "$dist/$name-debug.tar.gz" "$stage/debug" "$name"
    archives+=("$name-debug.tar.gz")
fi
rm -rf "$stage"

# Runs the unpacked game headless for a few frames with the mods in <mods
# folder>, and checks it loaded every one and refused none.
run_check() { # run_check <check folder> <mods folder> <label>
    local check=$1 mods=$2 label=$3 status=0 log="$1/log-$3"
    local iso=$4
    mkdir -p "$check/home-$label/data" "$check/home-$label/cache" "$check/home-$label/config"
    local env=(HOME="$check/home-$label" XDG_CACHE_HOME="$check/home-$label/cache"
        XDG_CONFIG_HOME="$check/home-$label/config" XDG_DATA_HOME="$check/home-$label/data"
        TGG_NATIVE_PACK="$check/native.pack" SDL_AUDIODRIVER=dummy TGG_HEADLESS=1
        TGG_SYNC_DISC=1 TGG_SKIP_INTRO=1 TGG_EXIT_FRAME=30 TGG_MODS_DIR="$mods")
    case $target in
    linux)
        timeout -s ABRT -k 5 300 bwrap --dev-bind / / --tmpfs /dev/input --tmpfs /dev/bus/usb \
            --tmpfs /run/udev --tmpfs "/run/user/$(id -u)" \
            env -u WAYLAND_DISPLAY -u DISPLAY "${env[@]}" \
            "$check/$name/tgg-melee" "$iso" >"$log" 2>&1 || status=$?
        ;;
    windows)
        mkdir -p "$check/run" && chmod 700 "$check/run"
        timeout -s ABRT -k 5 600 bwrap --dev-bind / / --tmpfs /dev/input --tmpfs /dev/bus/usb \
            --tmpfs /run/udev --tmpfs "/run/user/$(id -u)" \
            env -i PATH="$PATH" "${env[@]}" XDG_RUNTIME_DIR="$check/run" \
            WINEPREFIX="$check/wine-prefix" WINEDEBUG=-all \
            WINEDLLOVERRIDES="mscoree,mshtml=;winepulse.drv,winealsa.drv,wineoss.drv=" \
            wine "$check/$name/tgg-melee.exe" "$iso" >"$log" 2>&1 || status=$?
        ;;
    macos)
        timeout -s ABRT -k 5 300 env -u DISPLAY "${env[@]}" \
            "$check/$name/tgg-melee" "$iso" >"$log" 2>&1 || status=$?
        ;;
    esac
    tr -d '\r' <"$log" >"$log.txt"
    if ! grep -q '^exit at frame' "$log.txt"; then
        tail -30 "$log.txt" >&2
        die "the packaged game didn't run (exit $status); log: $log.txt"
    fi
    if grep -E 'refused|can.t hook' "$log.txt" >&2; then
        die "the packaged game refused a mod; log: $log.txt"
    fi
    local mod
    for mod in "$mods"/*/; do
        grep -q "^mods: $(basename "$mod") " "$log.txt" ||
            die "the packaged game didn't load $(basename "$mod"); log: $log.txt"
    done
}

# Loads the SDK's examples and a mod with a static hook in the packaged game,
# then the default mods: the loader finds a static by its file in the table the
# build links in, which nothing else of the build proves once the executable is
# stripped. Without a disc image (or bwrap, or Wine for Windows) the check is
# skipped, loudly.
release_check() {
    local iso=${TGG_MELEE_ISO:-"$HOME/Games/Slippi/Super Smash Bros. Melee (USA) (En,Ja) (Rev 2).iso"}
    local missing=
    [ -f "$iso" ] || missing="a disc image (TGG_MELEE_ISO)"
    if [ "$target" != macos ] && ! command -v bwrap >/dev/null; then missing+=" bwrap"; fi
    if [ "$target" = windows ] && ! command -v wine >/dev/null; then missing+=" Wine"; fi
    if [ -n "$missing" ]; then
        echo "release.sh: SKIPPED the mod loading check: it needs $missing" >&2
        return 0
    fi
    local check="$root/$build/release-check"
    rm -rf "$check"
    mkdir -p "$check/mods"
    tar -xzf "$dist/$name.tar.gz" -C "$check"
    tar -xzf "$dist/$sdk_name.tar.gz" -C "$check"
    local sdk="$check/$sdk_name"
    use_sdk "$sdk"

    # The examples as the SDK ships them, and a mod hooking a static function
    # (the one hooks.md uses) and naming a static variable.
    mkdir -p "$check/static-hook/src"
    cat >"$check/static-hook/manifest.json" <<'EOF'
{ "api": "tgg-melee/1", "id": "release-check", "name": "Release check", "version": "0.1.0" }
EOF
    cat >"$check/static-hook/src/mod.c" <<'EOF'
#include "tgg/game/hooks.h"
#include "tgg/mod.h"

#include <melee/ft/types.h>

static void before_jab_check(Fighter_GObj* gobj) { (void) gobj; }
TGG_BEFORE_NAMED("ftCo_Attack1.c:checkAttack11", before_jab_check);

static void* g_camera;
TGG_GAME_SYMBOL(g_camera, "camera.c:game_camera");

static void init(void) { tgg_log("static hook and variable resolved"); }
TGG_INIT(init);
EOF
    # The templates share the id my-mod; a second one loads under its folder's
    # name. tgg-script checks each script example, where the SDK's runs here.
    local mod folder id ids=" " script_tool=
    [ "$target" != windows ] && script_tool=$sdk/tools/tgg-script
    for mod in "$sdk"/examples/*/ "$check/static-hook/"; do
        [ -f "$mod/manifest.json" ] || continue
        folder=$(basename "$mod")
        id=$(python3 -c 'import json, sys; print(json.load(open(sys.argv[1]))["id"])' "$mod/manifest.json")
        if [[ $ids == *" $id "* ]]; then
            rm -rf "$check/renamed/$folder"
            mkdir -p "$check/renamed"
            cp -r "$mod" "$check/renamed/$folder"
            mod=$check/renamed/$folder
            id=$id-$folder
            python3 - "$mod/manifest.json" "$id" <<'EOF'
import json, sys
m = json.load(open(sys.argv[1]))
m["id"] = sys.argv[2]
json.dump(m, open(sys.argv[1], "w"), indent=2)
EOF
        fi
        ids+="$id "
        if [ -n "$script_tool" ] && [ "$(python3 -c 'import json, sys; print(json.load(open(sys.argv[1])).get("script", False))' "$mod/manifest.json")" = True ]; then
            "$script_tool" check "$mod" >/dev/null || die "the packaged tgg-script refuses $folder"
        fi
        build_mod "$mod" "$check/mods" "$check/build"
    done
    run_check "$check" "$check/mods" examples "$iso"
    grep -q '^mods: ftCo_Attack1.c:checkAttack11: 1 before' "$check/log-examples.txt" ||
        die "the static hook wasn't installed; log: $check/log-examples.txt"
    echo "release.sh: the packaged game loads $(ls "$check/mods" | wc -l) mods, a static hook among them"
    if [ -d "$check/$name/default-mods" ]; then
        run_check "$check" "$check/$name/default-mods" default "$iso"
        echo "release.sh: the packaged game loads its $(ls "$check/$name/default-mods" | wc -l) default mods"
    fi
}
release_check

python3 - "$dist" "$sdk_json" "$version" "$commit" "$api" "$api_version" "$abi" "$triple" "$glibc" \
    "${archives[@]}" <<'EOF'
import hashlib, json, os, sys
dist, sdk_json, version, commit, api, api_version, abi, target, glibc, *archives = sys.argv[1:]
def describe(name):
    data = open(os.path.join(dist, name), "rb").read()
    return {"name": name, "size": len(data), "sha256": hashlib.sha256(data).hexdigest()}
release = {
    "name": "tgg-melee",
    "version": version,
    "commit": commit,
    "api": api,
    "api_version": api_version,
    "game_abi": abi,
    "target": target,
    "glibc": glibc,
    # The compiler the game was built with, and the nixpkgs revision flake.lock pins
    "toolchain": {
        "gcc": json.load(open(sdk_json))["compiler_version"],
        "nixpkgs": json.load(open("flake.lock"))["nodes"]["nixpkgs"]["locked"]["rev"],
    },
    "files": dict(zip(["game", "sdk", "debug"], map(describe, archives))),
}
with open(os.path.join(dist, f"release-{target}.json"), "w") as f:
    json.dump(release, f, indent=2)
    f.write("\n")
EOF
sums=("${archives[@]}" "release-$triple.json")
if [ "$target" = linux ]; then
    # What tgg before per-platform releases reads
    cp "$dist/release-$triple.json" "$dist/release.json"
    sums+=(release.json)
fi
(cd "$dist" && sha256sum -- "${sums[@]}" >"SHA256SUMS-$triple")
echo "release.sh: tgg-melee $version for $triple, game layout $abi, in $dist/"
(cd "$dist" && ls -l -- "${sums[@]}")

#!/usr/bin/env bash
# The Linux build's third-party packages, at the README's versions, into external/: pybind11,
# zlib, SDL3, dr_libs, FreeType, DirectXMath, and Python 2.7.18 built from its sources as a
# shared library (no distribution ships it any more). Run it again at any time: what is there
# and complete is left as it is. With --build it then configures and builds openciv4 with
# clang and Ninja into build/linux.
#   tools/setup-linux.sh [--build] [--jobs N]
# OC4_EXTERNAL=<folder> puts the packages elsewhere than external/ (a CI runner's cache that
# survives the checkout's cleaning); --build then points the build at them.
#
# System packages (headers for SDL3's backends, OpenSSL for the saves' MD5, the tools):
#   Ubuntu 26.04 / Debian:
#     sudo apt install clang cmake ninja-build pkg-config curl xz-utils libssl-dev \
#       libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxfixes-dev libxi-dev libxss-dev \
#       libxtst-dev libxkbcommon-dev libwayland-dev wayland-protocols libdecor-0-dev libegl-dev \
#       libgl-dev libdrm-dev libgbm-dev libvulkan-dev libasound2-dev libpulse-dev \
#       libpipewire-0.3-dev libdbus-1-dev libudev-dev \
#       libffi-dev libbz2-dev libreadline-dev libsqlite3-dev libncurses-dev zlib1g-dev \
#       libavcodec-dev libavformat-dev libavutil-dev libswscale-dev libswresample-dev
#   Arch Linux:
#     sudo pacman -S --needed clang cmake ninja pkgconf openssl libx11 libxext libxrandr \
#       libxcursor libxfixes libxi libxss libxtst libxkbcommon wayland wayland-protocols libdecor \
#       mesa libdrm vulkan-icd-loader vulkan-headers alsa-lib libpulse pipewire dbus systemd-libs \
#       libffi bzip2 readline sqlite ncurses zlib ffmpeg
#   The last lines (Python's modules, FFmpeg for the movies) are optional; a Vulkan driver too
#   for headless AI games.
set -euo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
ext="${OC4_EXTERNAL:-$root/external}"
dl="$ext/downloads"
build=0
jobs=$(nproc)
while [[ $# -gt 0 ]]; do
	case "$1" in
		--build) build=1 ;;
		--jobs) jobs="$2"; shift ;;
		-h|--help) sed -n '2,9p' "$0"; exit 0 ;;
		*) echo "unknown option: $1" >&2; exit 2 ;;
	esac
	shift
done

need() {
	local missing=()
	for c in "$@"; do command -v "$c" >/dev/null || missing+=("$c"); done
	if [[ ${#missing[@]} -gt 0 ]]; then
		echo "missing: ${missing[*]} (see the system packages at the top of $0)" >&2
		exit 1
	fi
}
need curl tar xz sha256sum make
[[ $build -eq 1 ]] && need clang clang++ cmake ninja pkg-config

# The C compiler for Python: clang as for the engine when there is one.
if [[ -z "${CC:-}" ]]; then
	if command -v clang >/dev/null; then CC=clang; else CC=cc; fi
fi

mkdir -p "$dl"

# fetch <url> <file> <sha256>: into external/downloads, checked
fetch() {
	local url="$1" file="$dl/$2" sum="$3"
	if [[ -f "$file" ]] && echo "$sum  $file" | sha256sum -c --quiet - 2>/dev/null; then
		return
	fi
	echo "fetching $2"
	curl -sSfL --retry 3 -o "$file.part" "$url"
	echo "$sum  $file.part" | sha256sum -c --quiet -
	mv "$file.part" "$file"
}

# unpack <archive> <folder made by the archive> <folder under external/>
unpack() {
	local archive="$dl/$1" made="$2" dest="$ext/$3"
	[[ -d "$dest" ]] && return
	echo "unpacking $1 into external/$3"
	local tmp
	tmp=$(mktemp -d "$ext/.unpack.XXXXXX")
	tar -xf "$archive" -C "$tmp"
	mv "$tmp/$made" "$dest"
	rm -rf "$tmp"
}

fetch https://github.com/pybind/pybind11/archive/refs/tags/v2.9.2.tar.gz pybind11-2.9.2.tar.gz \
	6bd528c4dbe2276635dc787b6b1f2e5316cf6b49ee3e150264e455a0d68d19c1
unpack pybind11-2.9.2.tar.gz pybind11-2.9.2 pybind11-2.9.2

fetch https://github.com/madler/zlib/releases/download/v1.3.1/zlib-1.3.1.tar.gz zlib-1.3.1.tar.gz \
	9a93b2b7dfdac77ceba5a558a580e74667dd6fede4585b91eefb60f03b72df23
unpack zlib-1.3.1.tar.gz zlib-1.3.1 zlib-1.3.1

fetch https://github.com/libsdl-org/SDL/releases/download/release-3.4.18/SDL3-3.4.18.tar.gz SDL3-3.4.18.tar.gz \
	9c75cf16330322c217dedd2e0609f1124f1b54b8633e763467b4684d0f4334a3
unpack SDL3-3.4.18.tar.gz SDL3-3.4.18 SDL3-3.4.18

fetch https://downloads.sourceforge.net/project/freetype/freetype2/2.13.3/freetype-2.13.3.tar.xz freetype-2.13.3.tar.xz \
	0550350666d427c74daeb85d5ac7bb353acba5f76956395995311a9c6f063289
unpack freetype-2.13.3.tar.xz freetype-2.13.3 freetype-2.13.3

# DirectXMath has no version in the README: the newest tag when this was written.
fetch https://github.com/microsoft/DirectXMath/archive/refs/tags/jun2026.tar.gz DirectXMath-jun2026.tar.gz \
	cb46002679b16a25fd11d0a2a13f6a7c7bf9c51bf04258fb5485e5b839da8474
unpack DirectXMath-jun2026.tar.gz DirectXMath-jun2026 DirectXMath

# dr_mp3.h at the commit the Windows build uses.
fetch https://raw.githubusercontent.com/mackron/dr_libs/aec2dd20667f54acfdb66031217df6d240f56c52/dr_mp3.h dr_mp3.h \
	f5c8020eeebb79877184432efdd2651f24869f5bb8f379d45450fd0aed1ee915
if [[ ! -f "$ext/dr_libs/dr_mp3.h" ]]; then
	mkdir -p "$ext/dr_libs"
	cp "$dl/dr_mp3.h" "$ext/dr_libs/dr_mp3.h"
fi

# Python 2.7.18, shared, with a 32-bit Py_UNICODE as wchar_t is here (ucs4).
py="$ext/python27"
python_ok() {
	[[ -f "$py/lib/libpython2.7.so" && -x "$py/bin/python2.7" ]] &&
		"$py/bin/python2.7" -c 'import sys, zlib; assert sys.maxunicode > 0xffff' 2>/dev/null
}
fetch https://www.python.org/ftp/python/2.7.18/Python-2.7.18.tar.xz Python-2.7.18.tar.xz \
	b62c0e7937551d0cc02b8fd5cb0f544f9405bafc9a54d3808ed4594812edef43
if ! python_ok; then
	echo "building Python 2.7.18 into external/python27 with $CC"
	rm -rf "$py" "$dl/Python-2.7.18"
	tar -xf "$dl/Python-2.7.18.tar.xz" -C "$dl"
	(
		cd "$dl/Python-2.7.18"
		# Today's compilers make errors of what this C code still does; gnu11 for its bool.
		./configure --quiet --prefix="$py" --enable-shared --enable-unicode=ucs4 --without-ensurepip \
			CC="$CC" CFLAGS="-std=gnu11 -Wno-error=implicit-function-declaration -Wno-error=incompatible-pointer-types -Wno-error=int-conversion" \
			LDFLAGS="-Wl,-rpath,$py/lib"
		{ make -j"$jobs" && make install; } >"$dl/python-build.log" 2>&1 ||
			{ tail -n 30 "$dl/python-build.log" >&2; exit 1; }
	)
	rm -rf "$dl/Python-2.7.18"
	python_ok || { echo "Python 2.7 did not build" >&2; exit 1; }
fi

# FFmpeg (optional, the movies): the system's, gathered into the include/ and lib/ layout the
# build looks for, header folders and libraries one by one so the system's own include folder
# is never added to the search path.
ffmpeg="$ext/ffmpeg-system"
ffmpeg_libs=(libavutil libavcodec libavformat libswscale libswresample)
if command -v pkg-config >/dev/null && pkg-config --exists "${ffmpeg_libs[@]}"; then
	if [[ ! -f "$ffmpeg/include/libavcodec/avcodec.h" ]]; then
		mkdir -p "$ffmpeg/include" "$ffmpeg/lib"
		for l in "${ffmpeg_libs[@]}"; do
			inc=$(pkg-config --variable=includedir "$l")
			lib=$(pkg-config --variable=libdir "$l")
			ln -sfn "$inc/$l" "$ffmpeg/include/$l"
			ln -sfn "$lib/$l.so" "$ffmpeg/lib/$l.so"
		done
	fi
else
	echo "FFmpeg development files not found: the movies will not play"
	ffmpeg=""
fi

echo "packages ready in $ext"

if [[ $build -eq 1 ]]; then
	args=(-S "$root" -B "$root/build/linux" -G Ninja -DCMAKE_BUILD_TYPE=Release
		-DOC4_SPIRV_SHADERS=ON -DOC4_PYTHON27_DIR="$py" -DOC4_PYBIND11_DIR="$ext/pybind11-2.9.2"
		-DOC4_ZLIB_DIR="$ext/zlib-1.3.1" -DOC4_SDL3_DIR="$ext/SDL3-3.4.18" -DOC4_DR_LIBS_DIR="$ext/dr_libs"
		-DOC4_FREETYPE_DIR="$ext/freetype-2.13.3" -DOC4_DIRECTXMATH_DIR="$ext/DirectXMath")
	[[ -n "$ffmpeg" ]] && args+=(-DOC4_FFMPEG_DIR="$ffmpeg")
	CC=clang CXX=clang++ cmake "${args[@]}"
	cmake --build "$root/build/linux" -j "$jobs"
	echo "built: build/linux/bin/oc4core; tests: ctest --test-dir build/linux"
fi

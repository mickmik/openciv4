#!/usr/bin/env bash
# One file to play on Linux: an AppImage of oc4core with what it needs that a desktop does not
# have (Python 2.7 and its standard library, the game core, an FFmpeg reduced to the game's Bink
# movies), and a start script that finds Beyond the Sword in Steam (tools/appimage/AppRun). Nothing
# of the game is in it: each player needs the game, from Steam (its Windows version).
#   tools/make-appimage.sh [--jobs N] [--update-url URL] [--mod <mod folder>]...
# Builds into build/appimage (with $ORIGIN library paths, apart from build/linux) and writes
# build/appimage/OpenCiv4-x86_64.AppImage, with OpenCiv4-x86_64.AppImage.version beside it (its
# version and SHA-256). With --update-url, the image looks at each start for these two files at
# URL and replaces itself when the version there differs: publishing is copying them there. Each
# --mod brings a mod built for OpenCiv4 (its folder, with Assets/oc4-mod-version.txt), which the
# image installs into the game's Mods folder at each start where it is not there in that version:
# every player then has the same. Needs what tools/setup-linux.sh --build needs, and
# mksquashfs (squashfs-tools). The image runs on distributions as recent as the build machine's
# (glibc, libstdc++), with a Vulkan driver.
set -euo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
ext="${OC4_EXTERNAL:-$root/external}"
dl="$ext/downloads"
out="$root/build/appimage"
jobs=$(nproc)
update_url=""
mods=()
while [[ $# -gt 0 ]]; do
	case "$1" in
		--jobs) jobs="$2"; shift ;;
		--update-url) update_url="${2%/}"; shift ;;
		--mod) mods+=("${2%/}"); shift ;;
		-h|--help) sed -n '2,15p' "$0"; exit 0 ;;
		*) echo "unknown option: $1" >&2; exit 2 ;;
	esac
	shift
done
command -v mksquashfs >/dev/null || { echo "missing: mksquashfs (squashfs-tools)" >&2; exit 1; }
for mod in "${mods[@]}"; do
	[[ -s "$mod/Assets/oc4-mod-version.txt" ]] || { echo "not a mod with its version: $mod (no Assets/oc4-mod-version.txt)" >&2; exit 2; }
done

# the packages (Python 2.7 among them), without building
"$root/tools/setup-linux.sh" --jobs "$jobs" >/dev/null
py="$ext/python27"

fetch() {
	local url=$1 file="$dl/$2" sum=$3
	if [[ -f "$file" ]] && echo "$sum  $file" | sha256sum -c --quiet - 2>/dev/null; then
		return
	fi
	echo "downloading $2"
	curl -fL --retry 3 -o "$file.part" "$url"
	echo "$sum  $file.part" | sha256sum -c --quiet -
	mv "$file.part" "$file"
}

# FFmpeg with only what Bink needs: a few libraries of 2 MB instead of the system's, which bring
# a hundred others.
fetch https://ffmpeg.org/releases/ffmpeg-8.1.tar.xz ffmpeg-8.1.tar.xz \
	b072aed6871998cce9b36e7774033105ca29e33632be5b6347f3206898e0756a
ffmpeg="$ext/ffmpeg-bink"
if [[ ! -f "$ffmpeg/lib/libavcodec.so" ]]; then
	echo "building FFmpeg 8.1 for Bink into $ffmpeg"
	rm -rf "$ffmpeg" "$dl/ffmpeg-8.1"
	tar -xf "$dl/ffmpeg-8.1.tar.xz" -C "$dl"
	(
		cd "$dl/ffmpeg-8.1"
		./configure --prefix="$ffmpeg" --cc="${CC:-clang}" --enable-shared --disable-static \
			--disable-programs --disable-doc --disable-everything --disable-autodetect --disable-x86asm \
			--disable-avdevice --disable-avfilter --disable-network \
			--enable-protocol=file --enable-demuxer=bink \
			--enable-decoder=bink,binkaudio_dct,binkaudio_rdft \
			--enable-swscale --enable-swresample >"$dl/ffmpeg-build.log" 2>&1 &&
		{ make -j"$jobs" && make install; } >>"$dl/ffmpeg-build.log" 2>&1 ||
			{ tail -n 30 "$dl/ffmpeg-build.log" >&2; exit 1; }
	)
	rm -rf "$dl/ffmpeg-8.1"
fi

# The AppImage runtime (the program at the head of the file that mounts the rest).
fetch https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime-x86_64 \
	appimage-runtime-x86_64-20251108 2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d

# oc4core, finding its libraries beside it ($ORIGIN) rather than where they were built.
CC=clang CXX=clang++ cmake -S "$root" -B "$out/build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
	-DOC4_SPIRV_SHADERS=ON -DOC4_PYTHON27_DIR="$py" -DOC4_PYBIND11_DIR="$ext/pybind11-2.9.2" \
	-DOC4_ZLIB_DIR="$ext/zlib-1.3.1" -DOC4_SDL3_DIR="$ext/SDL3-3.4.18" -DOC4_DR_LIBS_DIR="$ext/dr_libs" \
	-DOC4_FREETYPE_DIR="$ext/freetype-2.13.3" -DOC4_DIRECTXMATH_DIR="$ext/DirectXMath" \
	-DOC4_FFMPEG_DIR="$ffmpeg" \
	-DCMAKE_BUILD_WITH_INSTALL_RPATH=ON '-DCMAKE_INSTALL_RPATH=$ORIGIN/../lib;$ORIGIN' >/dev/null
cmake --build "$out/build" --target oc4core -j "$jobs"

# The image's folder.
app="$out/AppDir"
rm -rf "$app"
mkdir -p "$app/usr/bin" "$app/usr/lib"
cp "$out/build/bin/oc4core" "$app/usr/bin/"
strip "$app/usr/bin/oc4core"
core=$(find "$out/build" -name 'libCvGameCoreDLL-x64.so' -print -quit)
[[ -n "$core" ]] || { echo "no libCvGameCoreDLL-x64.so in $out/build" >&2; exit 1; }
cp "$core" "$app/usr/lib/"
cp -P "$py"/lib/libpython2.7.so* "$app/usr/lib/"
for l in avutil avcodec avformat swscale swresample; do
	cp -P "$ffmpeg"/lib/lib$l.so* "$app/usr/lib/"
done
strip --strip-unneeded "$app"/usr/lib/*.so* 2>/dev/null || true

# Python's standard library, where the engine looks first: python/Lib/os.py beside it (its
# Windows layout; Linux's lib/python2.7 is the same folder).
pyhome="$app/usr/bin/python"
mkdir -p "$pyhome/lib"
cp -r "$py/lib/python2.7" "$pyhome/lib/"
(
	cd "$pyhome/lib/python2.7"
	rm -rf test lib-tk idlelib lib2to3 ensurepip config site-packages/* bsddb/test ctypes/test \
		distutils/tests email/test json/tests sqlite3/test unittest/test
	find . -name '*.pyc' -o -name '*.pyo' | xargs -r rm -f
)
"$py/bin/python2.7" -m compileall -q "$pyhome/lib/python2.7" >/dev/null || true
ln -s lib/python2.7 "$pyhome/Lib"

install -m 755 "$root/tools/appimage/AppRun" "$app/AppRun"
cp "$root/tools/appimage/openciv4.desktop" "$root/tools/appimage/openciv4.svg" "$app/"
ln -s openciv4.svg "$app/.DirIcon"

# Its version (the build's time and commit), and where its updates are.
version="$(date -u +%Y%m%d.%H%M%S)-$(git -C "$root" rev-parse --short HEAD 2>/dev/null || echo local)"
mkdir -p "$app/usr/share/openciv4"
echo "$version" >"$app/usr/share/openciv4/version"
[[ -z "$update_url" ]] || echo "$update_url" >"$app/usr/share/openciv4/update-url"
# The mods it brings (AppRun installs them).
for mod in "${mods[@]}"; do
	mkdir -p "$app/usr/share/openciv4/mods"
	cp -rL "$mod" "$app/usr/share/openciv4/mods/"
done

# Nothing of the game: no file of its kinds may have come in.
if find "$app" -iregex '.*\.\(fpk\|nif\|kf\|kfm\|dds\|tga\|bik\|xml\|CivBeyondSwordSave\)' | grep -q .; then
	echo "files of the game's kinds in $app" >&2
	exit 1
fi

image="$out/OpenCiv4-x86_64.AppImage"
rm -f "$out/image.squashfs" "$image"
mksquashfs "$app" "$out/image.squashfs" -root-owned -noappend -comp zstd -quiet >/dev/null
cat "$dl/appimage-runtime-x86_64-20251108" "$out/image.squashfs" >"$image"
rm -f "$out/image.squashfs"
chmod +x "$image"
printf 'version=%s\nsha256=%s\n' "$version" "$(sha256sum "$image" | cut -d' ' -f1)" >"$image.version"
echo "built: $image ($(du -h "$image" | cut -f1)), version $version${update_url:+, updates from $update_url}${mods[*]:+, with ${#mods[@]} mod(s)}"

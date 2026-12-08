#!/usr/bin/env bash
# Builds the static FFmpeg + x264 libraries the mod links against.
#   scripts/build-ffmpeg.sh <linux|android32|android64|macos|windows>
# Result: third_party/ffmpeg/<platform>/{include,lib,link-libs.txt,BUILDINFO.txt}
# Env: X264_SYSTEM=1 use the system libx264 (dev/test on Linux), JOBS=n, WORK=dir, FFMPEG_SRC=dir (reuse a checkout),
#      FF_MINIMAL=1 only the components the tests need (minutes instead of an hour; never ship it)
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
# shellcheck disable=SC1091
source "$ROOT/scripts/versions.env"
PLAT="${1:?usage: build-ffmpeg.sh <linux|android32|android64|macos|windows>}"
OUT="$ROOT/third_party/ffmpeg/$PLAT"
WORK="${WORK:-$ROOT/.build-ffmpeg/$PLAT}"
JOBS="${JOBS:-$( (nproc || sysctl -n hw.ncpu || echo 4) 2>/dev/null )}"
die() { echo "build-ffmpeg: $*" >&2; exit 1; }
clone() { # url ref dir
  [ -d "$3/.git" ] && return 0
  git clone -q --depth 1 --branch "$2" "$1" "$3"
}

rm -rf "$OUT"; mkdir -p "$OUT" "$WORK"
export PKG_CONFIG_PATH="$OUT/lib/pkgconfig"
FF_SRC="${FFMPEG_SRC:-$WORK/FFmpeg}"
clone https://github.com/FFmpeg/FFmpeg.git "$FFMPEG_TAG" "$FF_SRC"

# ---- options shared by every platform ---------------------------------------------------------------------
# Default FFmpeg component set (like the original mod: every muxer/demuxer/decoder/filter), minus programs, docs,
# devices, network and anything auto-detected from the build machine. libx264 makes the build GPL.
ff_common() {
  FF_COMMON=(--prefix="$OUT" --enable-static --disable-shared --enable-pic --enable-gpl --enable-libx264
             --disable-programs --disable-doc --disable-debug --disable-network --disable-autodetect --disable-avdevice)
  X264_COMMON=(--prefix="$OUT" --enable-static --enable-pic --disable-cli --disable-opencl --disable-lavf --disable-swscale --disable-ffms --disable-gpac)
  if [ "${FF_MINIMAL:-0}" = 1 ]; then
    FF_COMMON+=(--disable-everything --enable-encoder=libx264,mpeg4,aac,rawvideo --enable-decoder=h264,mpeg4,aac,mp3float,vorbis,flac,rawvideo,pcm_s16le,pcm_s24le,pcm_f32le,pcm_u8
                --enable-muxer=mp4,mov,null,wav --enable-demuxer=mov,wav,mp3,ogg,flac,aac --enable-parser=h264,aac,mpeg4video,mpegaudio,vorbis,flac
                --enable-protocol=file --enable-bsf=aac_adtstoasc,extract_extradata,h264_mp4toannexb
                --enable-filter=buffer,buffersink,vflip,colorspace,scale,format,null,aresample,anull)
  fi
}
ff_common
FF_PLAT=(); FF_EXTRA_CFLAGS=""; FF_EXTRA_LDFLAGS=""; X264_PLAT=(); X264_ENV=()

fetch_x264() {
  [ "${X264_SYSTEM:-0}" = 1 ] && return 0
  [ -d "$WORK/x264/.git" ] && return 0
  git clone -q --depth 1 --branch "$X264_REF" "$X264_REPO" "$WORK/x264" 2>/dev/null \
    || git clone -q --depth 1 --branch "$X264_REF" "$X264_REPO_MIRROR" "$WORK/x264" || die "cannot fetch x264"
}
build_x264() { # extra configure args via X264_PLAT, environment via X264_ENV
  [ "${X264_SYSTEM:-0}" = 1 ] && return 0
  ( cd "$WORK/x264" && { make distclean >/dev/null 2>&1 || true; }
    env "${X264_ENV[@]}" ./configure "${X264_COMMON[@]}" "${X264_PLAT[@]}"
    make -j"$JOBS" && make install )
}
build_ffmpeg() {
  ( cd "$FF_SRC" && { make distclean >/dev/null 2>&1 || true; }
    ./configure "${FF_COMMON[@]}" "${FF_PLAT[@]}" ${FF_EXTRA_CFLAGS:+--extra-cflags="$FF_EXTRA_CFLAGS"} ${FF_EXTRA_LDFLAGS:+--extra-ldflags="$FF_EXTRA_LDFLAGS"} \
      || { tail -50 ffbuild/config.log; exit 1; }
    make -j"$JOBS" && make install )
}

# ---- per platform -----------------------------------------------------------------------------------------
case "$PLAT" in
linux)
  FF_PLAT=(--enable-zlib); fetch_x264; build_x264; build_ffmpeg ;;

android32|android64)
  NDK="${ANDROID_NDK_ROOT:-${ANDROID_NDK_LATEST_HOME:-${ANDROID_NDK_HOME:-}}}"; [ -d "$NDK" ] || die "set ANDROID_NDK_ROOT"
  case "$(uname -s)" in Darwin) HOST_TAG=darwin-x86_64;; *) HOST_TAG=linux-x86_64;; esac
  TC="$NDK/toolchains/llvm/prebuilt/$HOST_TAG"; API=23   # same minimum as Geode (Android 6+, so Android 9 and newer are covered)
  if [ "$PLAT" = android64 ]; then
    TRIPLE=aarch64-linux-android; CCT="aarch64-linux-android$API"; FF_ARCH=aarch64; FF_CPU=(); CF="-march=armv8-a"
  else
    TRIPLE=arm-linux-androideabi; CCT="armv7a-linux-androideabi$API"; FF_ARCH=arm; FF_CPU=(--cpu=armv7-a); CF="-march=armv7-a -mfloat-abi=softfp -mfpu=neon"
  fi
  export CC="$TC/bin/$CCT-clang" CXX="$TC/bin/$CCT-clang++" AR="$TC/bin/llvm-ar" RANLIB="$TC/bin/llvm-ranlib" STRIP="$TC/bin/llvm-strip" NM="$TC/bin/llvm-nm"
  export PKG_CONFIG_LIBDIR="$OUT/lib/pkgconfig"   # never pick up host libraries while cross compiling
  X264_PLAT=(--host="$TRIPLE" --cross-prefix="$TC/bin/llvm-"); X264_ENV=(AS="$CC" CFLAGS="$CF -fPIC")
  FF_PLAT=(--enable-cross-compile --target-os=android --arch="$FF_ARCH" "${FF_CPU[@]}" --cc="$CC" --cxx="$CXX" --ar="$AR" --ranlib="$RANLIB" --strip="$STRIP" --nm="$NM"
           --enable-jni --enable-mediacodec --enable-zlib --enable-neon)
  FF_EXTRA_CFLAGS="$CF"
  fetch_x264; build_x264; build_ffmpeg ;;

macos)
  command -v nasm >/dev/null || die "nasm missing (brew install nasm)"   # needed by the x86_64 slice of x264/FFmpeg
  fetch_x264
  FINAL="$OUT"
  for ARCH in arm64 x86_64; do
    OUT="$WORK/$ARCH"; rm -rf "$OUT"; mkdir -p "$OUT"; export PKG_CONFIG_PATH="$OUT/lib/pkgconfig"; ff_common
    if [ "$ARCH" = arm64 ]; then MIN=11.0; HOST=aarch64-apple-darwin; X264_AS="clang -arch arm64"; else MIN=10.15; HOST=x86_64-apple-darwin; X264_AS=nasm; fi   # x264 asm: clang on arm64, nasm on x86_64
    X264_PLAT=(--host="$HOST"); X264_ENV=(CC="clang -arch $ARCH -mmacosx-version-min=$MIN" AS="$X264_AS")
    FF_PLAT=(--enable-cross-compile --target-os=darwin --arch="$ARCH" --cc="clang -arch $ARCH" --enable-zlib --enable-videotoolbox --enable-audiotoolbox)
    FF_EXTRA_CFLAGS="-mmacosx-version-min=$MIN"; FF_EXTRA_LDFLAGS="-mmacosx-version-min=$MIN"
    build_x264; build_ffmpeg
  done
  OUT="$FINAL"; mkdir -p "$OUT/lib/pkgconfig" "$OUT/include"
  cp -R "$WORK/arm64/include/." "$OUT/include/"; cp "$WORK"/arm64/lib/pkgconfig/*.pc "$OUT/lib/pkgconfig/"
  for L in "$WORK"/arm64/lib/*.a; do lipo -create "$L" "$WORK/x86_64/lib/$(basename "$L")" -output "$OUT/lib/$(basename "$L")"; done
  sed -i.bak "s#$WORK/arm64#$OUT#g" "$OUT"/lib/pkgconfig/*.pc && rm -f "$OUT"/lib/pkgconfig/*.bak
  export PKG_CONFIG_PATH="$OUT/lib/pkgconfig" ;;

windows)  # MSYS2 shell with the MSVC environment loaded (ilammy/msvc-dev-cmd); needs: make nasm diffutils pkgconf git
  command -v cl >/dev/null || die "MSVC (cl) not on PATH"; command -v nasm >/dev/null || die "nasm missing"
  [ -f /usr/bin/link.exe ] && mv /usr/bin/link.exe /usr/bin/link.exe.msys   # MSYS link would shadow MSVC link
  X264_PLAT=(--host=x86_64-pc-mingw32); X264_ENV=(CC=cl)
  clone https://github.com/FFmpeg/nv-codec-headers.git "$NV_CODEC_HEADERS_TAG" "$WORK/nv-codec-headers"
  ( cd "$WORK/nv-codec-headers" && make install PREFIX="$OUT" )
  clone "$AMF_REPO" "$AMF_TAG" "$WORK/AMF"; mkdir -p "$OUT/include/AMF"; cp -R "$WORK/AMF/amf/public/include/." "$OUT/include/AMF/"
  FF_PLAT=(--toolchain=msvc --target-os=win64 --arch=x86_64 --as=nasm --enable-ffnvcodec --enable-nvenc --enable-amf --enable-d3d11va --enable-dxva2 --enable-mediafoundation)
  FF_EXTRA_CFLAGS="-I$OUT/include"; FF_EXTRA_LDFLAGS="-LIBPATH:$OUT/lib"
  fetch_x264; build_x264
  [ -f "$OUT/lib/libx264.lib" ] && cp -f "$OUT/lib/libx264.lib" "$OUT/lib/x264.lib"  # FFmpeg's msvc toolchain looks for x264.lib
  build_ffmpeg ;;

*) die "unknown platform $PLAT" ;;
esac

# ---- what the CMake side needs ----------------------------------------------------------------------------
# Link line in dependency order, straight from the .pc files FFmpeg installed (static: includes system libs/frameworks).
LIBS="$(pkg-config --static --libs libavformat libavcodec libavfilter libswscale libswresample libavutil x264 2>/dev/null \
        || pkg-config --static --libs libavformat libavcodec libavfilter libswscale libswresample libavutil)"
echo "$LIBS" > "$OUT/link-libs.txt"
{ echo "platform=$PLAT recipe=$RECIPE_REV ffmpeg=$FFMPEG_TAG"; [ -d "$WORK/x264/.git" ] && echo "x264=$(git -C "$WORK/x264" rev-parse HEAD)"; true; } > "$OUT/BUILDINFO.txt"
rm -rf "$OUT/share" "$OUT/bin"
echo "build-ffmpeg: done -> $OUT"; cat "$OUT/BUILDINFO.txt"

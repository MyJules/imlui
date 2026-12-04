#!/usr/bin/env bash
# Builds what cmake/toolchains/android-clang.cmake needs to cross-compile imlui for Android with the host clang: a
# static libc++/libc++abi with the `import std` module sources, built from the LLVM release the host clang is (the
# NDK's libc++ has no module sources). A dev-time script, not part of the build. Downloads the NDK and the LLVM
# sources (about 2.5 GB with the extracted NDK).
#
#   ROOT=<folder> bash tools/android/build-toolchain.sh        (Git Bash on Windows, or Linux)
#
# Environment: ROOT (required, everything goes under it), LLVM_VER (default: the host clang's version), NDK_VER
# (r30), NDK_SHA1 (checked when set; the default is r30's Windows zip), ABIS ("arm64-v8a x86_64"), LIB_API (21: the
# API level the runtime library is compiled for, the lowest the NDK supports).
#
# Layout produced, and what the toolchain file takes:
#   $ROOT/downloads/                        NDK zip + llvm-project source tarball
#   $ROOT/ndk/$NDK_VER/                     the NDK                                    -> ANDROID_NDK
#   $ROOT/src/llvm-project-$LLVM_VER.src/   runtime sources (a subset of the tarball)
#   $ROOT/build/                            build folders (can be deleted afterwards)
#   $ROOT/toolchain/llvm-$LLVM_VER-android/                                            -> IMLUI_ANDROID_LIBCXX
#       clang-resource/                     host clang resource dir + the NDK's Android builtins/libunwind
#       <abi>/{include/c++/v1,lib,share}    libc++ per ABI (libc++.a has libc++abi merged in)
set -euo pipefail

[ -n "${ROOT:-}" ] || { echo "set ROOT to the folder to download and build into" >&2; exit 1; }
case "$(uname -s)" in
  MINGW*|MSYS*|CYGWIN*) HOST=windows; NDK_HOST=windows-x86_64; EXE=.exe; topath() { cygpath -m "$1"; } ;;
  Linux)                HOST=linux;   NDK_HOST=linux-x86_64;   EXE=;     topath() { realpath -m "$1"; } ;;
  *) echo "unsupported host $(uname -s)" >&2; exit 1 ;;
esac
mkdir -p "$ROOT"
ROOT=$(topath "$ROOT")

HOST_VER=$(clang++ --version | sed -n 's/.*clang version \([0-9.]*\).*/\1/p' | head -1)
LLVM_VER=${LLVM_VER:-$HOST_VER}
[ "$HOST_VER" = "$LLVM_VER" ] || { echo "host clang is $HOST_VER, expected $LLVM_VER" >&2; exit 1; }
HOST_MAJOR=${LLVM_VER%%.*}
HOST_RES=$(topath "$(clang++ -print-resource-dir)")
HOST_BIN=$(topath "$(dirname "$(command -v clang++)")")
NDK_VER=${NDK_VER:-r30}
if [ -z "${NDK_SHA1+x}" ] && [ "$NDK_VER-$HOST" = "r30-windows" ]; then
  NDK_SHA1=9bf167a1985fa7d4a036186b78f702eab9179408   # android-ndk-r30-windows.zip (repository2-3.xml)
fi
ABIS=${ABIS:-"arm64-v8a x86_64"}
LIB_API=${LIB_API:-21}

DL=$ROOT/downloads
NDK=$ROOT/ndk/$NDK_VER
SRC=$ROOT/src/llvm-project-$LLVM_VER.src
OUT=$ROOT/toolchain/llvm-$LLVM_VER-android
BUILD=$ROOT/build/llvm-$LLVM_VER-android
mkdir -p "$DL" "$ROOT/ndk" "$ROOT/src" "$OUT" "$BUILD"

# ---- 1. NDK (only its sysroot, compiler-rt builtins and libunwind are used) ----------------------------------------
if [ ! -d "$NDK" ]; then
  zip=$DL/android-ndk-$NDK_VER-$HOST.zip
  [ -f "$zip" ] || curl -sSfLo "$zip" "https://dl.google.com/android/repository/android-ndk-$NDK_VER-$HOST.zip"
  [ -z "${NDK_SHA1:-}" ] || echo "$NDK_SHA1 *$zip" | sha1sum -c -
  tmp=$ROOT/ndk/.extract-$NDK_VER; rm -rf "$tmp"; mkdir -p "$tmp"
  unzip -q "$zip" -d "$tmp"
  mv "$tmp/android-ndk-$NDK_VER" "$NDK"; rmdir "$tmp"
fi
NDK_TC=$NDK/toolchains/llvm/prebuilt/$NDK_HOST
SYSROOT=$NDK_TC/sysroot
NDK_RES=$(ls -d "$NDK_TC"/lib/clang/* | head -1)

# ---- 2. LLVM runtime sources ---------------------------------------------------------------------------------------
if [ ! -d "$SRC" ]; then
  tarball=$DL/llvm-project-$LLVM_VER.src.tar.xz
  [ -f "$tarball" ] || curl -sSfLo "$tarball" \
    "https://github.com/llvm/llvm-project/releases/download/llvmorg-$LLVM_VER/llvm-project-$LLVM_VER.src.tar.xz"
  p=llvm-project-$LLVM_VER.src
  tar -C "$ROOT/src" -xJf "$tarball" $p/runtimes $p/libcxx $p/libcxxabi $p/libunwind $p/cmake \
      $p/llvm/cmake $p/llvm/utils/lit $p/llvm/utils/llvm-lit $p/libc $p/third-party
fi

# ---- 3. Resource dir: host clang headers + Android builtins/libunwind -----------------------------------------------
# The host clang has no Android compiler-rt; the NDK's (ABI-stable) builtins and libunwind go into a copy of the host
# resource dir, which the toolchain file selects with -resource-dir.
RES=$OUT/clang-resource
rm -rf "$RES"; mkdir -p "$RES/lib/linux"
cp -r "$HOST_RES/include" "$RES/"
[ -d "$HOST_RES/share" ] && cp -r "$HOST_RES/share" "$RES/"
for arch in aarch64 x86_64; do
  cp "$NDK_RES/lib/linux/libclang_rt.builtins-$arch-android.a" "$RES/lib/linux/"
  mkdir -p "$RES/lib/linux/$arch"
  cp "$NDK_RES/lib/linux/$arch/libunwind.a" "$NDK_RES/lib/linux/$arch/libatomic.a" "$RES/lib/linux/$arch/"
done

# ---- 4. libc++ + libc++abi per ABI ---------------------------------------------------------------------------------
for abi in $ABIS; do
  case $abi in
    arm64-v8a) arch=aarch64; cache=Arch-arm64.cmake ;;
    x86_64)    arch=x86_64;  cache=Arch-x86_64.cmake ;;
    *) echo "unsupported ABI $abi" >&2; exit 1 ;;
  esac
  triple=$arch-linux-android$LIB_API
  b=$BUILD/$abi; rm -rf "$b"
  cmake -S "$SRC/runtimes" -B "$b" -G Ninja \
    -C "$SRC/runtimes/cmake/android/$cache" \
    -C "$SRC/libcxx/cmake/caches/AndroidNDK.cmake" \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_ASM_COMPILER=clang \
    -DCMAKE_AR="$HOST_BIN/llvm-ar$EXE" -DCMAKE_RANLIB="$HOST_BIN/llvm-ranlib$EXE" \
    -DCMAKE_C_COMPILER_TARGET=$triple -DCMAKE_CXX_COMPILER_TARGET=$triple -DCMAKE_ASM_COMPILER_TARGET=$triple \
    -DANDROID_NATIVE_API_LEVEL=$LIB_API \
    -DCMAKE_SYSROOT="$SYSROOT" \
    -DCMAKE_INSTALL_PREFIX="$OUT/$abi" \
    -DLLVM_ENABLE_RUNTIMES="libcxx;libcxxabi" \
    -DLIBCXX_CXX_ABI=libcxxabi \
    -DLIBCXX_ENABLE_SHARED=OFF \
    -DLIBCXX_STATIC_OUTPUT_NAME=c++ \
    -DLIBCXX_STATICALLY_LINK_ABI_IN_STATIC_LIBRARY=ON \
    -DLIBCXX_HERMETIC_STATIC_LIBRARY=ON \
    -DLIBCXXABI_HERMETIC_STATIC_LIBRARY=ON \
    -DLIBCXX_INSTALL_MODULES=ON \
    -DLIBCXX_INCLUDE_TESTS=OFF -DLIBCXXABI_INCLUDE_TESTS=OFF -DLIBCXX_INCLUDE_BENCHMARKS=OFF \
    -DCMAKE_C_FLAGS="-fPIC -resource-dir=$RES" -DCMAKE_CXX_FLAGS="-fPIC -resource-dir=$RES" \
    -DCMAKE_ASM_FLAGS="-resource-dir=$RES"
  ninja -C "$b" install-cxx install-cxxabi
done

echo "Done."
echo "  ANDROID_NDK=$NDK"
echo "  IMLUI_ANDROID_LIBCXX=$OUT"

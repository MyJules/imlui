#!/usr/bin/env bash
# Sets up what imlui's Android build needs, under one folder, ROOT. Always: what cmake/toolchains/android-clang.cmake
# needs to cross-compile imlui with the host clang, a static libc++/libc++abi with the `import std` module sources,
# built from the LLVM release the host clang is (the NDK's libc++ has no module sources), and the NDK whose sysroot it
# uses. With SDK=1, also what imlui_add_app needs to package an APK: Google's Android command-line tools, a JDK and
# the SDK packages. A dev-time script, not part of the build. Downloads the NDK and the LLVM sources (about 2.5 GB with
# the extracted NDK; SDK=1 adds about 1 GB, EMULATOR=1 another 3 GB).
#
#   ROOT=<folder> bash tools/android/build-toolchain.sh               (Git Bash on Windows, or Linux)
#   ROOT=<folder> SDK=1 bash tools/android/build-toolchain.sh         the same, and the SDK and a JDK
#
# Then set IMLUI_ANDROID_ROOT=<folder> (environment, or -D on the first configure): the toolchain file and
# imlui_add_app find everything below in it.
#
# Environment:
#   ROOT          required: everything goes under it
#   LLVM_VER      default: the host clang's version
#   NDK_VER       r30
#   NDK_SHA1      checked when set; the default is r30's Windows zip
#   ABIS          "arm64-v8a x86_64"
#   LIB_API       21: the API level the runtime library is compiled for, the lowest the NDK supports
#   SKIP_LIBCXX=1 don't touch the NDK or libc++ (for SDK=1 alone). Without it, an ABI whose libc++ is already
#                 installed for this LLVM_VER (imlui-toolchain.txt present) is skipped; delete the folder to rebuild
#   SDK=1         also install the command-line tools, a JDK (Eclipse Temurin JDK_VER, 21 by default) and with
#                 sdkmanager platform-tools, the newest stable build-tools and platforms;android-$PLATFORM (36).
#                 The script shows each SDK licence $ROOT/sdk/licenses doesn't hold yet and asks you to accept it
#                 (in a terminal) before installing anything
#   EMULATOR=1    with SDK=1: also the emulator and the system image system-images;android-$PLATFORM;google_apis;x86_64
#   CLEAN=1       after a successful run, delete $ROOT/downloads, $ROOT/src and $ROOT/build
#
# Layout produced:
#   $ROOT/downloads/                        NDK zip, llvm-project source tarball, command-line tools and JDK archives
#   $ROOT/ndk/$NDK_VER/                     the NDK
#   $ROOT/src/llvm-project-$LLVM_VER.src/   runtime sources (a subset of the tarball)
#   $ROOT/build/                            build folders
#   $ROOT/toolchain/llvm-$LLVM_VER-android/ the libc++ (IMLUI_ANDROID_LIBCXX overrides the one the toolchain file finds)
#       imlui-toolchain.txt                 llvm=<version>, ndk=<NDK_VER>: what it was built from, which the
#                                           toolchain file checks against the host clang and takes the NDK from
#       clang-resource/                     host clang resource dir + the NDK's Android builtins/libunwind
#       <abi>/{include/c++/v1,lib,share}    libc++ per ABI (libc++.a has libc++abi merged in)
#   $ROOT/sdk/                              SDK=1: the Android SDK, cmdline-tools/latest and the packages
#   $ROOT/jdk/                              SDK=1: the JDK
set -euo pipefail

[ -n "${ROOT:-}" ] || { echo "set ROOT to the folder to download and build into" >&2; exit 1; }
case "$(uname -s)" in
  MINGW*|MSYS*|CYGWIN*) HOST=windows; NDK_HOST=windows-x86_64; EXE=.exe; BAT=.bat; topath() { cygpath -m "$1"; } ;;
  Linux)                HOST=linux;   NDK_HOST=linux-x86_64;   EXE=;     BAT=;     topath() { realpath -m "$1"; } ;;
  *) echo "unsupported host $(uname -s)" >&2; exit 1 ;;
esac
mkdir -p "$ROOT"
ROOT=$(topath "$ROOT")
DL=$ROOT/downloads
mkdir -p "$DL"

build_libcxx() {
HOST_VER=$(clang++ --version | sed -n 's/.*clang version \([0-9.]*\).*/\1/p' | head -1)
LLVM_VER=${LLVM_VER:-$HOST_VER}
[ "$HOST_VER" = "$LLVM_VER" ] || { echo "host clang is $HOST_VER, expected $LLVM_VER" >&2; exit 1; }
HOST_RES=$(topath "$(clang++ -print-resource-dir)")
HOST_BIN=$(topath "$(dirname "$(command -v clang++)")")
NDK_VER=${NDK_VER:-r30}
if [ -z "${NDK_SHA1+x}" ] && [ "$NDK_VER-$HOST" = "r30-windows" ]; then
  NDK_SHA1=9bf167a1985fa7d4a036186b78f702eab9179408   # android-ndk-r30-windows.zip (repository2-3.xml)
fi
ABIS=${ABIS:-"arm64-v8a x86_64"}
LIB_API=${LIB_API:-21}

NDK=$ROOT/ndk/$NDK_VER
SRC=$ROOT/src/llvm-project-$LLVM_VER.src
OUT=$ROOT/toolchain/llvm-$LLVM_VER-android
BUILD=$ROOT/build/llvm-$LLVM_VER-android
MARKER=$OUT/imlui-toolchain.txt

# The ABIs to build: those not installed yet, by this script with its marker.
todo=""
for abi in $ABIS; do
  if [ -f "$MARKER" ] && [ -f "$OUT/$abi/lib/libc++.modules.json" ]; then
    echo "libc++ for $abi and clang $LLVM_VER: already in $OUT"
  else
    todo="$todo $abi"
  fi
done
[ -n "$todo" ] || return 0
mkdir -p "$ROOT/ndk" "$ROOT/src" "$OUT" "$BUILD"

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
rm -f "$MARKER"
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
for abi in $todo; do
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

# Written last: its presence means the install is complete.
printf 'llvm=%s\nndk=%s\n' "$LLVM_VER" "$NDK_VER" > "$MARKER"
}

# ---- SDK=1: command-line tools, JDK, SDK packages ------------------------------------------------------------------
install_sdk() {
SDK_DIR=$ROOT/sdk
JDK_DIR=$ROOT/jdk
JDK_VER=${JDK_VER:-21}
PLATFORM=${PLATFORM:-36}

# The JDK: Eclipse Temurin's newest $JDK_VER build, checked against the SHA-256 Adoptium's API gives for it.
if [ ! -x "$JDK_DIR/bin/javac$EXE" ]; then
  case $HOST in windows) os=windows ;; linux) os=linux ;; esac
  json=$(curl -sSfL "https://api.adoptium.net/v3/assets/latest/$JDK_VER/hotspot?architecture=x64&image_type=jdk&os=$os&vendor=eclipse")
  pkg=$(printf '%s\n' "$json" | sed -n '/"package": *{/,/}/p')
  link=$(printf '%s\n' "$pkg" | sed -n 's/.*"link": *"\([^"]*\)".*/\1/p' | head -1)
  sum=$(printf '%s\n' "$pkg" | sed -n 's/.*"checksum": *"\([0-9a-f]*\)".*/\1/p' | head -1)
  name=$(printf '%s\n' "$pkg" | sed -n 's/.*"name": *"\([^"]*\)".*/\1/p' | head -1)
  [ -n "$link" ] && [ -n "$sum" ] && [ -n "$name" ] || { echo "no Temurin $JDK_VER JDK found for $os" >&2; exit 1; }
  archive=$DL/$name
  [ -f "$archive" ] || curl -sSfLo "$archive" "$link"
  echo "$sum *$archive" | sha256sum -c -
  tmp=$ROOT/.extract-jdk; rm -rf "$tmp"; mkdir -p "$tmp"
  case $name in
    *.zip) unzip -q "$archive" -d "$tmp" ;;
    *) tar -C "$tmp" -xzf "$archive" ;;
  esac
  rm -rf "$JDK_DIR"; mv "$tmp"/* "$JDK_DIR"; rmdir "$tmp"
fi
JAVA_HOME=$(topath "$JDK_DIR")
export JAVA_HOME

# Google's repository manifests, which sdkmanager reads too: the packages, their checksums and their licences.
repo=https://dl.google.com/android/repository
curl -sSfLo "$DL/repository2-3.xml" "$repo/repository2-3.xml"
curl -sSfLo "$DL/sys-img2-3.xml" "$repo/sys-img/google_apis/sys-img2-3.xml"
# The stable (channel-0) entry of package $2 in manifest $1, printed as the licence it uses.
licence_of() {
  awk -v p="path=\"$2\"" '
    index($0, "<remotePackage") && index($0, p) { inpkg = 1; lic = ""; ch = "" }
    inpkg && /<uses-license/ { match($0, /ref="[^"]*"/); lic = substr($0, RSTART + 5, RLENGTH - 6) }
    inpkg && /<channelRef/   { match($0, /ref="[^"]*"/); ch = substr($0, RSTART + 5, RLENGTH - 6) }
    inpkg && /<\/remotePackage>/ { inpkg = 0; if (ch == "" || ch == "channel-0") { print lic; exit } }' "$1"
}

# The command-line tools: the newest, with the SHA-1 the manifest gives.
CLI=$SDK_DIR/cmdline-tools/latest/bin
if [ ! -f "$CLI/sdkmanager$BAT" ]; then
  case $HOST in windows) os=win ;; linux) os=linux ;; esac
  entry=$(sed -n '/<remotePackage path="cmdline-tools;latest">/,/<\/remotePackage>/p' "$DL/repository2-3.xml" \
          | grep -B1 "<url>commandlinetools-$os-" || true)
  file=$(printf '%s\n' "$entry" | sed -n 's/.*<url>\([^<]*\)<\/url>.*/\1/p')
  sum=$(printf '%s\n' "$entry" | sed -n 's/.*<checksum type="sha1">\([0-9a-f]*\)<\/checksum>.*/\1/p')
  [ -n "$file" ] && [ -n "$sum" ] || { echo "no command-line tools for $os in $repo/repository2-3.xml" >&2; exit 1; }
  zip=$DL/$file
  [ -f "$zip" ] || curl -sSfLo "$zip" "$repo/$file"
  echo "$sum *$zip" | sha1sum -c -
  tmp=$SDK_DIR/.extract-cmdline-tools; rm -rf "$tmp"; mkdir -p "$tmp"
  unzip -q "$zip" -d "$tmp"
  mkdir -p "$SDK_DIR/cmdline-tools"
  rm -rf "$SDK_DIR/cmdline-tools/latest"; mv "$tmp/cmdline-tools" "$SDK_DIR/cmdline-tools/latest"; rmdir "$tmp"
fi

# The packages: the newest stable build-tools (no -rc), the platform, and with EMULATOR=1 the emulator and an image.
build_tools=$(grep -o '<remotePackage path="build-tools;[0-9.]*">' "$DL/repository2-3.xml" \
              | sed 's/.*;\([0-9.]*\)">/\1/' | sort -V | tail -1)
[ -n "$build_tools" ] || { echo "no build-tools in $repo/repository2-3.xml" >&2; exit 1; }
packages=(platform-tools "build-tools;$build_tools" "platforms;android-$PLATFORM")
image="system-images;android-$PLATFORM;google_apis;x86_64"
if [ "${EMULATOR:-0}" = 1 ]; then
  packages+=(emulator "$image")
fi

# The licences, asked here. The command-line tools since 24.0 (the Android CLI behind sdkmanager) record a licence as
# accepted without asking, so this script asks for each one $SDK_DIR/licenses doesn't hold yet, before installing.
licences=""
for pkg in "${packages[@]}"; do
  xml=$DL/repository2-3.xml; [ "$pkg" = "$image" ] && xml=$DL/sys-img2-3.xml
  id=$(licence_of "$xml" "$pkg")
  [ -n "$id" ] || { echo "no stable $pkg in $repo" >&2; exit 1; }
  if [ ! -f "$SDK_DIR/licenses/$id" ] && [[ " $licences " != *" $id "* ]]; then
    licences="$licences $id"
    [ -t 0 ] || { echo "the SDK licence $id must be accepted: run the script in a terminal" >&2; exit 1; }
    echo; echo "---------------------------------------- licence $id, for $pkg"
    sed -n "/<license id=\"$id\"/,/<\/license>/p" "$xml" | sed -e 's/^ *<license[^>]*>//' -e 's/<\/license>.*$//'
    echo "----------------------------------------"
    read -r -p "Accept the licence $id? (y/N) " answer
    [ "$answer" = y ] || [ "$answer" = Y ] || { echo "not accepted: nothing installed" >&2; exit 1; }
  fi
done

# The Android CLI takes build-tools/37.0.0 (sdkmanager.bat would split build-tools;37.0.0 at the `;`); an older
# sdkmanager takes the `;` form.
if [ -f "$CLI/android$EXE" ]; then
  "$CLI/android$EXE" --no-metrics "--sdk=$(topath "$SDK_DIR")" sdk install "${packages[@]//;//}"
else
  "$CLI/sdkmanager$BAT" "--sdk_root=$(topath "$SDK_DIR")" --install "${packages[@]}"
fi
for pkg in "${packages[@]}"; do
  [ -d "$SDK_DIR/${pkg//;//}" ] || { echo "$pkg did not install into $SDK_DIR" >&2; exit 1; }
done
}

if [ "${SKIP_LIBCXX:-0}" != 1 ]; then
  build_libcxx
fi
if [ "${SDK:-0}" = 1 ]; then
  install_sdk
fi
if [ "${CLEAN:-0}" = 1 ]; then
  rm -rf "$ROOT/downloads" "$ROOT/src" "$ROOT/build"
fi

echo "Done. Set, in the environment or with -D on the first configure:"
echo "  IMLUI_ANDROID_ROOT=$ROOT"

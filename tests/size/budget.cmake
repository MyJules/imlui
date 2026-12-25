# The size budget (tests/size/check_size.cmake, docs/development.md "Size budget"): per toolchain, the bytes of the
# smallest shipped app (probe.cpp, in a ship build) with no feature (CORE) and with every feature (ALL), and what each
# feature alone adds to the core (FEATURES). What is weighed is what ships: the executable, the APK on Android, the
# .wasm and .js on the web (tests/size/CMakeLists.txt). Changed only by hand: `ctest --preset <ship preset> -L size -V`
# prints the measured values as an entry to paste here.

# Windows, clang-ship, with Visual Studio 2026's standard library (December 2026).
imlui_size_budget(TOOLCHAIN "Windows Clang 22.1.7 MSVC 19.51"
                  CORE 6940672 ALL 9762304
                  FEATURES notifications 178688 charts 66048 audio 475136 filedialogs 107008 markdown 12288 calendar 303616 colorpicker 49664 table 102400 docking 245248 keyhints 88064 twemoji 652288 textshaping 456704 video 630784)

# Android arm64-v8a (devices), android-arm64-size: the APK, signed with the debug key (December 2026).
imlui_size_budget(TOOLCHAIN "Android Clang 22.1.7 arm64-v8a"
                  CORE 6472321 ALL 8950403
                  FEATURES notifications 81920 charts 57344 audio 458753 filedialogs 86017 markdown 12291 calendar 208899 colorpicker 40963 table 90115 docking 180224 keyhints 65539 twemoji 651267 textshaping 442371 video 614401)

# Android x86_64 (the emulator), android-x86_64-size: the APK, signed with the debug key (December 2026).
imlui_size_budget(TOOLCHAIN "Android Clang 22.1.7 x86_64"
                  CORE 6742654 ALL 9355904
                  FEATURES notifications 86016 charts 61440 audio 512001 filedialogs 90113 markdown 16387 calendar 229379 colorpicker 45059 table 90115 docking 196608 keyhints 73731 twemoji 655363 textshaping 458755 video 679937)

# The web, web-size: index.wasm and index.js, uncompressed (December 2026).
imlui_size_budget(TOOLCHAIN "Emscripten Clang 24.0.0 Emscripten 7.0.3"
                  CORE 5139967 ALL 7244642
                  FEATURES notifications 44454 charts 44524 audio 358960 filedialogs 65542 markdown 10729 calendar 181603 colorpicker 33792 table 71632 docking 164167 keyhints 59567 twemoji 653096 textshaping 421554 video 401236)

# Linux, clang-linux-ship (stripped, libc++ linked in), GNU ld 2.46, SDL with X11 only: WSL2 (Ubuntu 26.04) with the X11
# dev files unpacked by hand (docs/development.md, "Building on Linux"), December 2026. CI's runner builds SDL with X11,
# Wayland and KMSDRM: another toolchain, with no entry yet.
imlui_size_budget(TOOLCHAIN "Linux Clang 22.1.7 static libc++ SDL X11"
                  CORE 7094656 ALL 9788416
                  FEATURES notifications 102416 charts 65896 audio 520928 filedialogs 98336 markdown 16384 calendar 225352 colorpicker 49176 table 94208 docking 204840 keyhints 73960 twemoji 651264 textshaping 476336 video 697088)

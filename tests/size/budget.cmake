# The size budget (tests/size/check_size.cmake, docs/development.md "Size budget"): per toolchain, the bytes of the
# smallest shipped app (probe.cpp, in a ship build) with no feature (CORE) and with every feature (ALL), and what each
# feature alone adds to the core (FEATURES). What is weighed is what ships: the executable, the APK on Android, the
# .wasm and .js on the web (tests/size/CMakeLists.txt). Changed only by hand: `ctest --preset <ship preset> -L size -V`
# prints the measured values as an entry to paste here.

# Windows, clang-ship, with Visual Studio 2026's standard library (December 2026).
imlui_size_budget(TOOLCHAIN "Windows Clang 22.1.7 MSVC 19.51"
                  CORE 6974464 ALL 10103808
                  FEATURES notifications 178688 charts 66560 audio 505856 filedialogs 106496 markdown 12800 calendar 304128 colorpicker 49664 table 102912 docking 245760 keyhints 87040 twemoji 652800 textshaping 457216 video 939520)

# Android arm64-v8a (devices), android-arm64-size: the APK, signed with the debug key (December 2026).
imlui_size_budget(TOOLCHAIN "Android Clang 22.1.7 arm64-v8a"
                  CORE 6496897 ALL 9228931
                  FEATURES notifications 81920 charts 57344 audio 483329 filedialogs 86017 markdown 12291 calendar 208899 colorpicker 40963 table 90115 docking 180224 keyhints 65539 twemoji 651267 textshaping 442371 video 868353)

# Android x86_64 (the emulator), android-x86_64-size: the APK, signed with the debug key (December 2026).
imlui_size_budget(TOOLCHAIN "Android Clang 22.1.7 x86_64"
                  CORE 6771326 ALL 9654912
                  FEATURES notifications 81920 charts 57344 audio 540673 filedialogs 86017 markdown 12291 calendar 225283 colorpicker 45059 table 90115 docking 192512 keyhints 69635 twemoji 651267 textshaping 458755 video 950273)

# The web, web-size: index.wasm and index.js, uncompressed (December 2026).
imlui_size_budget(TOOLCHAIN "Emscripten Clang 24.0.0 Emscripten 7.0.3"
                  CORE 5140271 ALL 7404160
                  FEATURES notifications 44370 charts 44458 audio 370051 filedialogs 65479 markdown 10728 calendar 181606 colorpicker 33727 table 71643 docking 164100 keyhints 59428 twemoji 653036 textshaping 421562 video 560528)

# Linux, clang-linux-ship (stripped, libc++ linked in), GNU ld 2.46, SDL with X11 only: WSL2 (Ubuntu 26.04) with the X11
# dev files unpacked by hand (docs/development.md, "Building on Linux"), December 2026. CI's runner builds SDL with X11,
# Wayland and KMSDRM: another toolchain, with no entry yet.
imlui_size_budget(TOOLCHAIN "Linux Clang 22.1.7 static libc++ SDL X11"
                  CORE 7094656 ALL 10046496
                  FEATURES notifications 102416 charts 65896 audio 537328 filedialogs 98336 markdown 16384 calendar 225352 colorpicker 49176 table 94208 docking 204840 keyhints 73960 twemoji 651264 textshaping 476336 video 955152)

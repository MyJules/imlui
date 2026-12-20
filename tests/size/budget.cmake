# The size budget (tests/size/check_size.cmake, docs/development.md "Size budget"): per toolchain, the bytes of the
# smallest shipped app (probe.cpp, in a ship build) with no feature (CORE) and with every feature (ALL), and what each
# feature alone adds to the core (FEATURES). What is weighed is what ships: the executable, the APK on Android, the
# .wasm and .js on the web (tests/size/CMakeLists.txt). Changed only by hand: `ctest --preset <ship preset> -L size -V`
# prints the measured values as an entry to paste here.

# Windows, clang-ship, with Visual Studio 2026's standard library (December 2026).
imlui_size_budget(TOOLCHAIN "Windows Clang 22.1.7 MSVC 19.51"
                  CORE 6793728 ALL 9448448
                  FEATURES notifications 178688 charts 59904 audio 475648 filedialogs 104448 markdown 12800 calendar 290816 colorpicker 98304 table 99840 docking 207360 keyhints 80384 twemoji 652288 textshaping 437760)

# Android arm64-v8a (devices), android-arm64-size: the APK, signed with the debug key (December 2026).
imlui_size_budget(TOOLCHAIN "Android Clang 22.1.7 arm64-v8a"
                  CORE 6337153 ALL 8225411
                  FEATURES notifications 77824 charts 49152 audio 458753 filedialogs 81921 markdown 8195 calendar 200707 colorpicker 86019 table 86019 docking 151552 keyhints 61443 twemoji 651267)

# Android x86_64 (the emulator), android-x86_64-size: the APK, signed with the debug key (December 2026).
imlui_size_budget(TOOLCHAIN "Android Clang 22.1.7 x86_64"
                  CORE 6603390 ALL 8606336
                  FEATURES notifications 81920 charts 53248 audio 512001 filedialogs 86017 markdown 12291 calendar 217091 colorpicker 98307 table 90115 docking 163840 keyhints 65539 twemoji 651267)

# The web, web-size: index.wasm and index.js, uncompressed (December 2026).
imlui_size_budget(TOOLCHAIN "Emscripten Clang 24.0.0 Emscripten 7.0.3"
                  CORE 5003804 ALL 6636050
                  FEATURES notifications 44590 charts 40221 audio 349520 filedialogs 63844 markdown 10726 calendar 170621 colorpicker 70306 table 69951 docking 135921 keyhints 54266 twemoji 653196)

# Linux, clang-linux-ship (stripped, libc++ linked in), GNU ld 2.46, SDL with X11 only: WSL2 (Ubuntu 26.04) with the X11
# dev files unpacked by hand (docs/development.md, "Building on Linux"), December 2026. CI's runner builds SDL with X11,
# Wayland and KMSDRM: another toolchain, with no entry yet.
imlui_size_budget(TOOLCHAIN "Linux Clang 22.1.7 static libc++ SDL X11"
                  CORE 6914416 ALL 8955168
                  FEATURES notifications 98320 charts 57408 audio 508640 filedialogs 94256 markdown 12288 calendar 217152 colorpicker 102432 table 86016 docking 167968 keyhints 65536 twemoji 655360)

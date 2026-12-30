# The size budget (tests/size/check_size.cmake, docs/development.md "Size budget"): per toolchain, the bytes of the
# smallest shipped app (probe.cpp, in a ship build) with no feature (CORE) and with every feature (ALL), and what each
# feature alone adds to the core (FEATURES). What is weighed is what ships: the executable, the APK on Android, the
# .wasm and .js on the web (tests/size/CMakeLists.txt). Changed only by hand: `ctest --preset <ship preset> -L size -V`
# prints the measured values as an entry to paste here.

# Windows, clang-ship, with Visual Studio 2026's standard library (December 2026).
imlui_size_budget(TOOLCHAIN "Windows Clang 22.1.7 MSVC 19.51"
                  CORE 7001600 ALL 10769920
                  FEATURES notifications 178688 charts 64512 audio 504832 filedialogs 106496 markdown 12800 calendar 303616 colorpicker 49152 table 101888 docking 245248 keyhints 87040 twemoji 652288 textshaping 456704 video 1012224 camera 1266176 microphone 605696 recording 1461760 gallery 75776)

# Android arm64-v8a (devices), android-arm64-size: the APK, signed with the debug key (December 2026).
imlui_size_budget(TOOLCHAIN "Android Clang 22.1.7 arm64-v8a"
                  CORE 6546049 ALL 9847427
                  FEATURES notifications 81920 charts 57344 audio 483329 filedialogs 86017 markdown 12291 calendar 208899 colorpicker 40963 table 90115 docking 180224 keyhints 65539 twemoji 651267 textshaping 442371 video 921601 camera 1167361 microphone 569346 recording 1323009 gallery 77824)

# Android x86_64 (the emulator), android-x86_64-size: the APK, signed with the debug key (December 2026).
imlui_size_budget(TOOLCHAIN "Android Clang 22.1.7 x86_64"
                  CORE 6824574 ALL 10306176
                  FEATURES notifications 81920 charts 61440 audio 540673 filedialogs 90113 markdown 16387 calendar 229379 colorpicker 45059 table 90115 docking 196608 keyhints 73731 twemoji 655363 textshaping 458755 video 1003521 camera 1253377 microphone 626690 recording 1429505 gallery 77824)

# The web, web-size: index.wasm and index.js, uncompressed (December 2026).
imlui_size_budget(TOOLCHAIN "Emscripten Clang 24.0.0 Emscripten 7.0.3"
                  CORE 5173450 ALL 7726783
                  FEATURES notifications 44142 charts 44199 audio 369856 filedialogs 65222 markdown 10742 calendar 181409 colorpicker 33471 table 71472 docking 163846 keyhints 59307 twemoji 652807 textshaping 421338 video 572455 camera 709384 microphone 422914 recording 779006 gallery 44027)

# Linux, clang-linux-ship (stripped, libc++ linked in), GNU ld 2.46, SDL with X11 only: WSL2 (Ubuntu 26.04) with the X11
# dev files unpacked by hand (docs/development.md, "Building on Linux"), December 2026. CI's runner builds SDL with X11,
# Wayland and KMSDRM: another toolchain, with no entry yet.
imlui_size_budget(TOOLCHAIN "Linux Clang 22.1.7 static libc++ SDL X11"
                  CORE 7152064 ALL 10735000
                  FEATURES notifications 102416 charts 65888 audio 537328 filedialogs 98336 markdown 16384 calendar 217152 colorpicker 45072 table 94200 docking 204832 keyhints 73952 twemoji 655360 textshaping 476336 video 1020688 camera 1270704 microphone 627544 recording 1450960 gallery 77840)

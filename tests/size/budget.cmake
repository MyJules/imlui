# The size budget (tests/size/check_size.cmake, docs/development.md "Size budget"): per toolchain, the bytes of the
# smallest shipped app (probe.cpp, clang-ship) with no feature (CORE) and with every feature (ALL), and what each
# feature alone adds to the core (FEATURES). Changed only by hand: `ctest --preset clang-ship -L size -V` prints the
# measured values as an entry to paste here.

# Windows, clang-ship, with Visual Studio 2026's standard library (December 2026).
imlui_size_budget(TOOLCHAIN "Windows Clang 22.1.7 MSVC 19.51"
                  CORE 6902272 ALL 8480256
                  FEATURES notifications 178688 charts 59904 audio 476160 filedialogs 104448 markdown 13312 calendar 290304 colorpicker 98304 table 99328 docking 216064 keyhints 90112)

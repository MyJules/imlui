# The size budget (tests/size/check_size.cmake, docs/development.md "Size budget"): per toolchain, the bytes of the
# smallest shipped app (probe.cpp, clang-ship) with no feature (CORE) and with every feature (ALL), and what each
# feature alone adds to the core (FEATURES). Changed only by hand: `ctest --preset clang-ship -L size -V` prints the
# measured values as an entry to paste here.

# Windows, clang-ship, with Visual Studio 2026's standard library (December 2026).
imlui_size_budget(TOOLCHAIN "Windows Clang 22.1.7 MSVC 19.51"
                  CORE 6904832 ALL 8480768
                  FEATURES notifications 178688 charts 59392 audio 475648 filedialogs 104960 markdown 12800 calendar 290816 colorpicker 98304 table 98816 docking 215552 keyhints 87552)

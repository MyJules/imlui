# The size budget (tests/size/check_size.cmake, docs/development.md "Size budget"): per toolchain, the bytes of the
# smallest shipped app (probe.cpp, clang-ship) with no feature (CORE) and with every feature (ALL), and what each
# feature alone adds to the core (FEATURES). Changed only by hand: `ctest --preset clang-ship -L size -V` prints the
# measured values as an entry to paste here.

# Windows, clang-ship, with Visual Studio 2026's standard library (December 2026).
imlui_size_budget(TOOLCHAIN "Windows Clang 22.1.7 MSVC 19.51"
                  CORE 6765056 ALL 8200704
                  FEATURES notifications 179712 charts 61440 audio 477184 filedialogs 99840 markdown 14336 calendar 291840 colorpicker 98816 table 99328 docking 157184)

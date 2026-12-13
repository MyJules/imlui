# clang-tidy: readability-identifier-naming crashes on a file that imports modules

The crash the `tidy` target reports as `clang-tidy crashed on <file>: not checked`
([Development](../../../docs/development.md#clang-tidy-and-clice)), reduced to six modules and a two-line file. Not filed
yet: the text is in [REPORT.md](REPORT.md), to send with this folder's `.cppm` files and `run.ps1` attached.

```powershell
pwsh -File tools/repro/clang-tidy-identifier-naming/run.ps1 [-Out <folder>]
```

It needs `clang++` and `clang-tidy` on `PATH` and Visual Studio's `std` module. With 22.1.7 on Windows it ends with a
stack dump. Not run with a newer clang-tidy.

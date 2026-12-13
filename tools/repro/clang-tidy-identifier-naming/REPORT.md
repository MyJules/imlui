# [clang-tidy] readability-identifier-naming crashes (access violation) on a two-line file that imports modules

clang-tidy segfaults in `readability-identifier-naming`, with no configuration, on a module interface that only imports
another module:

```cpp
export module x;
import packed_mount;
```

Reproduced with clang-tidy 22.1.7 on `x86_64-pc-windows-msvc` with the MSVC STL's `std` module. clang itself compiles the
same file. Every run crashes.

```
Stack dump:
1.	<eof> parser at end of file
2.	ASTMatcher: Processing 'readability-identifier-naming' against:
	TranslationUnitDecl : <<invalid sloc>>
No bound nodes
Exception Code: 0xC0000005
```

`run.ps1` in the attached archive builds `std` and the six small modules and runs clang-tidy:

```
clang-tidy "--checks=-*,readability-identifier-naming" --config={} x.cppm -- -std=c++23 -O0 -ftrapv -D_DLL -D_MT
    -D_DEBUG -D_MBCS -fmodule-file=std=std.pcm -fmodule-file=packed_mount=packed_mount.pcm ...
```

Notes:

- The crash depends on how much is loaded, not on one construct: removing the unused and empty module `leak_report`, or
  the compile flag `-O0`/`-D_MBCS`, makes it go away. It looks like a pointer or a reference kept while the AST grows by
  deserializing.
- `log_mod.cppm` is what is left of spdlog and {fmt} (MIT) in a global module fragment; it was reduced automatically until
  no block could be removed with the crash remaining.

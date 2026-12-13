# clang: an importer emits the anonymous namespaces of a full BMI under its own name

A reduced repro of a clang bug to report upstream (not filed yet, the text is in [REPORT.md](REPORT.md); see [the roadmap](../../../docs/roadmap.md#next)).
It is why imlui's [code style](../../../CODE_STYLE.md#interface-first-implementation-in-the-private-module-fragment)
asks for names in anonymous namespaces that are unique across its modules.

## What happens

When a translation unit imports a module through a full BMI (`clang++ --precompile`, which is what CMake runs for
the modules of an *installed* package: `CMAKE_CXX_COMPILE_BMI` in `Modules/Compiler/Clang-CXX.cmake`), clang emits,
in the importer's object file, the namespace-scope variables of the module's anonymous namespace that need a dynamic
initializer or a destructor, the template instantiations and functions they use, and their initializers. It even does
so for entities after `module :private;`, which no importer can name. All of it is mangled with the *importer's*
anonymous-namespace name (`?A0x<hash of the importer's file>` with the MSVC ABI), not the module's. So two modules
whose anonymous namespaces declare the same name clash in any file that imports both, directly or not:

- `entry_a.cppm` and `entry_b.cppm` each have `namespace { struct Entry { int value; }; std::vector<Entry> ...; }`.
  `main_entry.cpp`, which imports both, fails to compile: `error: definition with same mangled name
  '??1?$vector@UEntry@?A0x43757C02@@...@std@@QEAA@XZ' as another definition`.
- `cache_a.cppm` and `cache_b.cppm` each have `namespace { std::map<int, int> cache; }`. `main_cache.cpp` compiles,
  but its two copies of `cache` are one symbol, constructed twice and destroyed twice: the program ends with
  `STATUS_HEAP_CORRUPTION` (exit `-1073740940`; AddressSanitizer reports a heap-use-after-free in `~map`).
- Not shown here: a function of the anonymous namespace that such an initializer calls clashes the same way when both
  modules have one of that name and signature, and every importer runs the initializers again (a namespace-scope
  `const bool registered = registerSomething();` registers once more per importing file).

With a reduced BMI (`-fmodule-output`, one-phase, what CMake runs for a module of the project itself) the importer
emits nothing of the module's anonymous namespace, and both cases build and run.

Both cases are valid C++: an anonymous namespace's entities are distinct in each translation unit, and an importer
should never emit a module's TU-local entities.

## Running it

```powershell
pwsh -File tools/repro/anon-namespace-mangling/run.ps1 [-Out <folder>]
```

It builds each case with `--precompile` and with `-fmodule-output`, using `clang++` from `PATH`, and prints each
step's exit code and errors. With clang 22.1.7 and 23.1.7 (`x86_64-pc-windows-msvc`, MSVC STL) on Windows:

| Case | `--precompile` (full BMI) | `-fmodule-output` (reduced BMI) |
|---|---|---|
| `entry` (same type name) | `main_entry.cpp`: definition with same mangled name | builds, runs, exit 0 |
| `cache` (same variable) | builds; run: heap corruption at exit | builds, runs, exit 0 |

The files use `#include` in the global module fragment rather than `import std`, so the repro needs no standard
library module and builds with plain `clang++` commands (imlui's own code imports `std`).

The Itanium ABI shows the type clash too ([Development](../../../docs/development.md#building-on-linux): the
anonymous namespace is `(anonymous namespace)` there, whatever the module). This repro was only run on Windows.

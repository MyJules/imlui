# [C++20] [Modules] Importer of a full BMI emits the module's anonymous-namespace variables, mangled as its own

When a TU imports a module through a full BMI (`--precompile`), clang emits the module's anonymous-namespace variables
that need a dynamic initializer or a destructor in the importer's object file, with their initializers and the
functions they use. It does so even for variables after `module :private;`. They are mangled with the *importer's*
anonymous-namespace name, so two modules that each have an internal entity of the same name clash in any TU that
imports both. Depending on the entity, that is a bogus compile error or a miscompile.

With a reduced BMI (`-fmodule-output`) the importer emits none of it and both cases below work.

Reproduced with clang 23.1.7 and 22.1.7, `x86_64-pc-windows-msvc`. CMake compiles the modules of an installed package
with `--precompile`, so projects meet this when they consume an installed library.

## Miscompile: two variables become one symbol

```cpp
// cache_a.cppm
module;
#include <map>
export module cache_a;
export int count_a();
module :private;
namespace { std::map<int, int> cache; }
int count_a() { cache[1] = 1; return static_cast<int>(cache.size()); }
```
```cpp
// cache_b.cppm: the same with cache_b and count_b
module;
#include <map>
export module cache_b;
export int count_b();
module :private;
namespace { std::map<int, int> cache; }
int count_b() { cache[1] = 1; return static_cast<int>(cache.size()); }
```
```cpp
// main_cache.cpp
import cache_a;
import cache_b;
int main() { return count_a() + count_b() == 2 ? 0 : 1; }
```
```
clang++ -std=c++23 --precompile cache_a.cppm -o cache_a.pcm
clang++ -std=c++23 --precompile cache_b.cppm -o cache_b.pcm
clang++ -std=c++23 -c cache_a.pcm -o cache_a.o
clang++ -std=c++23 -c cache_b.pcm -o cache_b.o
clang++ -std=c++23 -fmodule-file=cache_a=cache_a.pcm -fmodule-file=cache_b=cache_b.pcm -c main_cache.cpp -o main.o
clang++ main.o cache_a.o cache_b.o -o main.exe
```

Expected: exit code 0. Actual: it ends with 0xC0000374 (STATUS_HEAP_CORRUPTION). `main.o` holds a `cache` of its own
that both modules' initializers construct and whose destructor runs twice.

## Rejects valid: "definition with same mangled name"

```cpp
// entry_a.cppm
module;
#include <vector>
export module entry_a;
export int count_a();
module :private;
namespace {
struct Entry { int value; };
std::vector<Entry> entries_a;
}
int count_a() { entries_a.push_back({1}); return static_cast<int>(entries_a.size()); }
```

`entry_b.cppm` is the same with `entry_b`, `count_b` and `entries_b`; `main_entry.cpp` imports both. Built as above,
compiling `main_entry.cpp` fails:

```
vector:831:18: error: definition with same mangled name '??1?$vector@UEntry@?A0x15BB9B2A@@V?$allocator@UEntry@?A0x15BB9B2A@@@std@@@std@@QEAA@XZ' as another definition
```

Expected: it compiles. The two `Entry` are distinct types with internal linkage, and the importer has no reason to emit
either module's variables. It also runs the module's initializers once more in every importing TU.

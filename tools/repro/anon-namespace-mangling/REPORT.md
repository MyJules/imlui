Status: file as new issue
Suggested labels: `clang:modules`, `clang:codegen`, `miscompilation`

Before posting (not part of the body): LLVM's AI Tool Use Policy (https://llvm.org/docs/AIToolPolicy.html) requires AI-written issue text to be labelled and kept apart from human-written text. Replace the bracketed line at the top of the body with a sentence or two of your own, and keep the label under it.

Title: [C++20] [Modules] Importer of a full BMI emits and initializes the module's internal-linkage variables again

---

[Write one or two sentences in your own words here, for example how you ran into this.]

*The rest of this report was written with an AI assistant (Claude), which also ran the commands shown.*

### Summary

A TU imports a named module through a full BMI and calls an exported, non-inline function. If the body of that function uses a namespace-scope variable with internal linkage (`static`, or in an anonymous namespace) that has a dynamic initializer or a non-trivial destructor, clang emits a second copy of the variable in the importer's object file, and initializes and destroys it again there.

With two such modules, the copies can also collide in the importer.

### Reproducer

```cpp
// m.cppm
module;
#include <cstdio>
export module m;
static int s = std::puts("init");
export int f() { return s < 0; }
```
```cpp
// main.cpp
import m;
int main() { return f(); }
```
```sh
clang++ -std=c++20 --precompile m.cppm -o m.pcm
clang++ -std=c++20 -c m.pcm -o m.o
clang++ -std=c++20 -fmodule-file=m=m.pcm -c main.cpp -o main.o
clang++ main.o m.o -o main
./main
```

Expected output (and the output with clang 18.1.8):

```
init
```

Actual output:

```
init
init
```

### Consequence with two modules: a false error

`b.cppm` is the same file as `a.cppm`, with `b` and `f_b`:

```cpp
// a.cppm
export module a;
namespace { struct T { T() {} ~T() {} int v = 0; }; T s; }
export int f_a() { return s.v; }
```
```cpp
// main.cpp
import a;
import b;
int main() { return f_a() + f_b(); }
```

Built the same way, `main.cpp` does not compile:

```
b.cppm:3:55: error: definition with same mangled name '_ZN12_GLOBAL__N_11sE' as another definition
a.cppm:3:55: note: previous definition is here
```

On Windows the name is `'?s@?A0x74C3D617@@3UT@?A0x74C3D617@@A'`. Both variables are mangled as members of the importer's own anonymous namespace.

### Consequence with two modules: one object constructed and destroyed twice (Windows)

If both variables have the same type, there is no error:

```cpp
// t.h
extern "C" int printf(const char *, ...);
struct T {
  T() { printf("ctor %p\n", (void *)this); }
  ~T() { printf("dtor %p\n", (void *)this); }
  int v = 0;
};
```
```cpp
// a.cppm; b.cppm is the same with b and f_b. main.cpp is the one above.
module;
#include "t.h"
export module a;
namespace { T s; }
export int f_a() { return s.v; }
```

The program has two `T` objects, so two constructor calls are expected. On `x86_64-pc-windows-msvc` there are four, two of them on the same address:

```
ctor 00007FF631343B08
ctor 00007FF631343B08
ctor 00007FF631343B0C
ctor 00007FF631343B10
dtor 00007FF631343B10
dtor 00007FF631343B0C
dtor 00007FF631343B08
dtor 00007FF631343B08
```

With `std::map<int, int>` instead of `T`, the program ends with `0xC0000374` (`STATUS_HEAP_CORRUPTION`).

On `x86_64-unknown-linux-gnu` there are three constructor calls on three addresses: the importer has one extra object, and it is not destroyed twice.

### Consequence with two modules: a type name is enough

The variables can have different names. If `a.cppm` and `b.cppm` each have a type `Entry` of their own in an anonymous namespace, and a variable `std::vector<Entry> entries_a` (`entries_b`), `main.cpp` does not compile on either system: "definition with same mangled name", here for the vector's destructor (on Linux that of its base class).

### When it happens

- The BMI has to be a full one: `--precompile`, or `-fmodule-output -fno-modules-reduced-bmi`. With a reduced BMI (`-fmodule-output`, clang 22) the first reproducer prints `init` once.
- The importer has to call, or take the address of, a function whose own body uses the variable. If it only imports the module, or if no called function uses the variable, nothing extra is emitted. The same goes for a called function that reaches the variable only through another function of the module (`int g() { return s < 0; } export int f() { return g(); }`): `init` is printed once.
- Within that body, a use inside the initializer of a local variable (`int v = s;`) or inside a lambda does not trigger it. An assignment (`int v; v = s;`) does.
- A dynamic initializer is not needed. A `constinit` variable of a type with a `constexpr` constructor and a non-trivial destructor is copied too, and its destructor runs twice.
- Compiling the importer with `-O2` does not change it (tested with the shared-type case on Linux).
- `module :private;` does not matter. The two-class case fails the same way if everything after the declaration of `f_a` is in the private module fragment.

CMake uses `--precompile` to build BMIs for the modules of an installed (imported) target, so consumers of an installed library can hit this while the library's own build does not.

### Versions

| clang | target | result |
|---|---|---|
| 18.1.8 | Linux (libstdc++) | correct |
| 20.1.8, 21.1.8 | Linux (libstdc++) | bug |
| 22.1.7 (a255c1ed36a1) | Linux (libstdc++) | bug |
| 22.1.7 (a255c1ed36a1) | Windows (MSVC STL) | bug |

GCC 15.2 on Linux (libstdc++) is correct: the first reproducer prints `init` once, the two-class case compiles and runs, and the shared-type case has two constructor and two destructor calls.

19 was not tested. An earlier form of the two-module cases, with `std::vector` and `std::map`, also failed with 23.1.7 on Windows; the reduced files above were not run with 23. Trunk was not tested.

### Possible cause (from reading the source, not verified)

`shouldVarGenerateHereOnly` in `ASTWriterDecl.cpp` returns true only for `GVA_StrongExternal` and above, so an internal-linkage variable of a module interface is not marked as "emitted by the module's own object file". `ASTReader::isConsumerInterestedIn` then passes the variable to CodeGen as soon as something deserializes it, which the body of the called function seems to do. Both functions look the same in this respect on `main` at 8ac672c2454d.

Related:

- #59765 was the same symptom for variables with external linkage (fixed in 2023).
- `clang/test/Modules/pr212170.cppm`, added by #218304, checks that a consumer does not emit copies of the module's internal variables. Its consumer does not call a function that uses them, so it would not see this case.

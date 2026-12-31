# clang: an importer of a full BMI makes the module's internal variables again

A reduced repro of a clang bug. **Filed** as [llvm/llvm-project #257904](https://github.com/llvm/llvm-project/issues/257904); the text is in [REPORT.md](REPORT.md) (see
[the roadmap](../../../docs/roadmap.md#next)). It is why imlui's
[code style](../../../CODE_STYLE.md#interface-first-implementation-in-the-private-module-fragment) asks for names in
anonymous namespaces that are unique across its modules. The folder has the name of the first form found; the bug isn't
only about anonymous namespaces.

## What happens

A file imports a module through a full BMI and calls a function of it that isn't inline. The function's body uses a
variable at namespace scope that has internal linkage (`static`, or in an anonymous namespace) and needs code at the
start or the end of the program (a dynamic initializer, or a destructor). Then clang puts a second copy of that variable
into the importer's object file, and its initializer runs there again. The copy is mangled as if it were the importer's
own, so the copies of two modules can meet.

| Folder | What it has | What goes wrong |
|---|---|---|
| `one-module/` | one module with a `static` variable, 7 lines with its importer | the initializer runs twice |
| `same-name/` | two modules, each with a type `T` and a variable `s` of its own | the importer doesn't compile: "definition with same mangled name" |
| `same-type/` | two modules, each with a variable `s` of one shared type | Windows: one object is constructed twice and destroyed twice. Linux: one object too many |
| `type-name/` | two modules, each with a type `Entry` of its own in a `std::vector`; the variables have different names | the importer doesn't compile: the type's name is enough for the clash |

All of it is valid C++: such entities are distinct in each module, and an importer has no reason to emit them.

**When it happens**

- The BMI is a full one: `--precompile`, or `-fmodule-output -fno-modules-reduced-bmi`. CMake uses `--precompile` for the
  modules of an *installed* package, so a package's consumer can meet this while the package's own build doesn't. With a
  reduced BMI (`-fmodule-output` in clang 22) every case here is right.
- The importer calls a function whose own body uses the variable, or takes its address. A file that only imports the
  module gets nothing extra, and neither does one whose called function reaches the variable only through another
  function of the module. A variable that no function uses (`const bool registered = registerSomething();`) isn't
  initialized again.
- In that body, a use in the initializer of a local variable (`int v = s;`, `auto& r = s;`) or in a lambda doesn't
  count; one in any other statement does.
- The variable has a dynamic initializer or a destructor that does something: either is enough. A copied variable's
  initializer brings the internal variables it uses with it.
- The variable has internal linkage. One in a named namespace after `module :private;`, not exported and not `static`,
  has module linkage and isn't copied.
- `module :private;` doesn't matter: `same-name` fails the same way with the variable after it.

## Running it

On Windows, with `clang++` on `PATH`, all cases with both kinds of BMI:

```powershell
pwsh -File tools/repro/anon-namespace-mangling/run.ps1 [-Out <folder>]
```

Or by hand, on Windows (Git Bash) and Linux alike, in a copy of the folder. One module, in `one-module/`:

```sh
clang++ -std=c++20 --precompile m.cppm -o m.pcm
clang++ -std=c++20 -c m.pcm -o m.o
clang++ -std=c++20 -fmodule-file=m=m.pcm -c main.cpp -o main.o
clang++ main.o m.o -o main.exe
./main.exe
```

Two modules, in each of the other three folders:

```sh
clang++ -std=c++20 --precompile a.cppm -o a.pcm
clang++ -std=c++20 --precompile b.cppm -o b.pcm
clang++ -std=c++20 -c a.pcm -o a.o
clang++ -std=c++20 -c b.pcm -o b.o
clang++ -std=c++20 -fmodule-file=a=a.pcm -fmodule-file=b=b.pcm -c main.cpp -o main.o
clang++ main.o a.o b.o -o main.exe
./main.exe
```

## Output

From the commands above with clang 22.1.7 (folders cut from the paths, and the lines that quote the source left out).

Windows (`x86_64-pc-windows-msvc`):

```
one-module:
init
init

same-name:
b.cppm:3:55: error: definition with same mangled name '?s@?A0x74C3D617@@3UT@?A0x74C3D617@@A' as another definition
a.cppm:3:55: note: previous definition is here
1 error generated.

same-type:
ctor 00007FF6867E3B08
ctor 00007FF6867E3B08
ctor 00007FF6867E3B0C
ctor 00007FF6867E3B10
dtor 00007FF6867E3B10
dtor 00007FF6867E3B0C
dtor 00007FF6867E3B08
dtor 00007FF6867E3B08

type-name:
vector:831:18: error: definition with same mangled name '??1?$vector@UEntry@?A0x74C3D617@@V?$allocator@UEntry@?A0x74C3D617@@@std@@@std@@QEAA@XZ' as another definition
vector:831:18: note: previous definition is here
1 error generated.
```

Linux (`x86_64-unknown-linux-gnu`, libstdc++ 15):

```
one-module:
init
init

same-name:
b.cppm:3:55: error: definition with same mangled name '_ZN12_GLOBAL__N_11sE' as another definition
a.cppm:3:55: note: previous definition is here
1 error generated.

same-type:
ctor 0x63b48ba12040
ctor 0x63b48ba12048
ctor 0x63b48ba1203c
dtor 0x63b48ba1203c
dtor 0x63b48ba12048
dtor 0x63b48ba12040

type-name:
stl_vector.h:373:7: error: definition with same mangled name '_ZNSt12_Vector_baseIN12_GLOBAL__N_15EntryESaIS1_EED2Ev' as another definition
... (three more of the kind)
4 errors generated.
```

Right would be one `init`, two `ctor` and two `dtor` lines, and no error. With a reduced BMI (`run.ps1` builds that too)
it is so.

## Tested

| clang | Where | Result |
|---|---|---|
| 18.1.8 | Linux, libstdc++ | right |
| 20.1.8, 21.1.8 | Linux, libstdc++ | the bug |
| 22.1.7 | Linux, libstdc++, and Windows, MSVC STL | the bug |

GCC 15.2.0 (Linux, `g++ -std=c++20 -fmodules-ts -x c++`) is right in `one-module`, `same-name` and `same-type`, and its
`main.o` has no copy of a variable. `type-name` can't be compared: GCC refuses the module itself ("exposes TU-local
entity"). The finer points of [when it happens](#what-happens) were seen with 22.1.7 on Windows and 21.1.8 on Linux.

Not tested: 19, 23 and trunk. An earlier form of the two-module cases, with `std::vector` and `std::map`, failed with
23.1.7 on Windows too. With a `std::map<int, int>` instead of `T` in `same-type`, the program ends with
`STATUS_HEAP_CORRUPTION` (0xC0000374) on Windows (22.1.7).

Seen by the way, and not in the report: on Windows, an object file made from a full BMI (`-c m.pcm`) lacks the
initializer of an internal variable that nothing uses, so it never runs. On Linux it does. CMake doesn't build a
library's objects that way.

## What it means for imlui

An installed imlui's consumer gets such copies, and none of them does harm: [AUDIT.md](AUDIT.md).

## Reporting it

- LLVM's [AI Tool Use Policy](https://llvm.org/docs/AIToolPolicy.html) asks that text written with an AI is labelled and
  kept apart from a person's own. So REPORT.md needs both: the line that says it was written with an AI assistant stays,
  and the reporter replaces the line in brackets with words of their own.
- The closest issues, none of them this one: [#59765](https://github.com/llvm/llvm-project/issues/59765) (closed: the same
  for variables with external linkage, fixed in 2023), [#119947](https://github.com/llvm/llvm-project/issues/119947)
  (closed: the same error text, for templates over types of an unnamed namespace),
  [#219657](https://github.com/llvm/llvm-project/issues/219657),
  [#171548](https://github.com/llvm/llvm-project/issues/171548) and
  [#195661](https://github.com/llvm/llvm-project/issues/195661) (open: the same error text, for `static inline` functions of
  headers), [#234701](https://github.com/llvm/llvm-project/issues/234701) (open: lambdas),
  [#212170](https://github.com/llvm/llvm-project/issues/212170) (closed: its test nearly covers this case).

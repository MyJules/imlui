# C++ code style

These rules apply to all C++ in `src/`, `tools/` and `tests/`, and to apps built on imlui (they use
`imlui_set_warnings` too). Vendored code in `external/` keeps its own style.
`.clang-format` and `.clang-tidy` (naming checks) at the repo root enforce most of them. The CMake rules are in
[`CMAKE_STYLE.md`](CMAKE_STYLE.md).

## Language and modules

- C++23, **modules only**. Headers are included only in the global module fragment
  (`module;` ... `export module x;`) of a module, and only third-party headers.
- The standard library is **`import std;`**, never `#include <string>` and the like: the first import after the module
  declaration (CMake 4.5+ builds the module). `import std` exports no macros and nothing in the global
  namespace, so a file that needs a C macro (`EOF`, `SIZE_MAX`) or a non-standard C function (`_putenv_s`,
  `setenv`) includes the C header for it (`<stdio.h>`, `<stdlib.h>`) in its global module fragment and says why.
- An app's `main.cpp`, `tests/smoke_host/main.cpp` and every other non-module file use `import` only. They never `#include`.
  **Exception:** test files in `tests/` include `<gtest/gtest.h>`, because GoogleTest's `TEST`/`EXPECT_*` macros
  can't be exported from a module. They include nothing else and import everything they test (`import std;` after
  the include: clang can merge a header's declarations into an imported `std`, not the other way round).
- Third-party libraries and OS APIs are reached through wrapper modules in `src/wrap/` (`lua`, `imgui`,
  `imlui.platform.window`, `imlui.platform.log_output`). Other code imports the wrapper, never the library header.
  **Exception:** a wrapper only the build-time tools use lives in `tools/lib/` with them (`zstd.compress`, the zstd
  compressor). Every module in `src/` is compiled into the library, so a wrapper in `src/wrap/` would link a library
  the runtime doesn't need (it only decompresses, through `zstd`).

### Layers

The library's modules form layers, and **imports only go down**: a module imports its own layer and the ones below,
never one above. From the bottom:

1. the wrappers (`src/wrap/`: `lua`, `imgui`, `imlui.platform.*`) and the base modules
   (`imlui.log`, `imlui.color.*`, `imlui.theme.*`, the Lua bridge's `imlui.lua.node`/`value`/`errors`, `imlui.diag.cache_registry`,
   `imlui.input.pointer_input` and `imlui.input.keyboard`, which the platform's `imlui.platform.pointer_events` and
   `imlui.platform.text_input` feed);
2. `imlui.runtime.*`: services with no element in them (the clock, frame requests, the main thread, layout boxes and
   the layout cache, the animation core, the draw lists' transform and touch scrolling);
3. two layers side by side, neither importing the other: `imlui.types.*` (the type system, `Element`, `Frame` and the
   common props every element has) and the drawing layer (`imlui.widgets.*`, `imlui.skin.*`, `imlui.controls`);
4. `imlui.ui.*`: the `Renderer`, the layouts and the built-in elements, which draw through the skins;
5. the app: `imlui.app.*`, the Lua API's tables (`imlui.lua.native`, `painter`, `theme_table`), the `imlui` umbrella.

A lower layer that must call into a higher one does it through an interface it defines itself, which the higher one
implements, never by importing it: `Frame` renders its children through `RenderHost` (`imlui.types.render_host`), which
the `Renderer` implements, and the `Renderer` reaches the element types through `RenderHost::Types`, which the type
registry implements. The
[module map](docs/architecture.md#module-map) lists the imports that still go up, each with its reason.

### One thing per module

A module exports exactly one of:

- **one class**, including its nested types (`Window`, `Window::Config`), or
- **a family of related free functions**, together with the plain option/result structs and enums those functions
  take or return (`sliderRange` + `SliderRange`), or
- **a vocabulary of plain types** several families share, when no one family owns them (`imlui.controls`: the
  variants and options every skin's controls take).

If a module starts to hold two unrelated things, split it. Umbrella modules (`imlui`, `imlui.widgets`,
`imlui.widgets.common`, `imlui.skin.fluent.common`, `imlui.ui.elements`) only `export import` other modules.

### Interface first, implementation in the private module fragment

Each module is a single file:

```cpp
export module imlui.example;  // a global module fragment (`module;` + #include) only for third-party headers

import std;

import imlui.log;

export namespace imlui {

class Example {
public:
    explicit Example(std::string name);
    [[nodiscard]] const std::string& name() const;

private:
    std::string m_name;
};

} // namespace imlui

module :private;               // everything below is implementation

namespace imlui {

Example::Example(std::string name) : m_name{std::move(name)} {}
const std::string& Example::name() const { return m_name; }

} // namespace imlui
```

- The exported part holds **declarations only**: class definitions with member declarations, function
  declarations, and types.
- All function bodies, static/global state and helpers go **after `module :private;`**. Helpers that are not
  exported go in an anonymous namespace there.
- **A name declared in a module's anonymous namespace is unique across imlui's modules** within the same enclosing
  namespace: a type (struct, class, union, enum), a function or a variable, whatever its module (`FontEntry` and
  `CacheEntry`, not two `imlui::(anon)::Entry`; `saveHooksRegistered`, not a `registered` in every module that
  registers a cache). Aliases (`using X = ...;`, `namespace fs = ...;`) name no symbol and may repeat. A prefix of the
  module's subject is enough (`pakShown`, `tokenStack`). The reason is a clang bug, on Windows and Linux. A file
  imports a module through a full BMI (an installed imlui's modules) and calls a function of it whose body uses a
  variable with internal linkage (`static` or in an anonymous namespace) that has a dynamic initializer or a
  destructor. Then clang emits a copy of the variable in that file too, as if it were the file's own, and runs its
  initializer again.
  - *What the rule avoids*: the copies of two modules meeting in one file. With one name they clash ("definition with
    same mangled name"; a type's name is enough), or, on Windows, two variables of one name and type silently become one
    object constructed and destroyed twice.
  - *What it doesn't avoid*: the copy itself. The module's functions never use it, but its initializer runs once more
    in each such file of an installed imlui's consumer, with whatever that does outside the variable. A variable that
    no function uses (`const bool registered = registerCache(...);`) isn't copied.
  - The repro and what is known: [`tools/repro/anon-namespace-mangling/`](tools/repro/anon-namespace-mangling/README.md).
- Exceptions, because importers need the body: **templates** (e.g. `log::info<Args...>`,
  `Renderer::forEachChild<F>`), **`constexpr`** functions and constants, **`= default` / `= delete`**
  special members, and **`inline`** functions that other modules call on a hot path (clang inlines no function of
  another module that isn't `inline`; the module comment says why, as `imlui.types.instance_box`'s does).

## Naming

| Entity | Style | Example |
|---|---|---|
| Types (class, struct, enum, alias, concept) | `PascalCase` | `TextFieldOptions`, `ButtonVariant` |
| Functions and methods | `camelCase` | `renderStack()`, `parseHex()` |
| Variables, parameters, constants | `camelCase` | `rowHeight`, `defaultSeed` |
| Class data members (incl. static) | `m_` + `camelCase` | `m_window`, `m_elements`, `m_instance` |
| Enumerators | `PascalCase` | `TextStyle::BodyLarge` |
| Namespaces | `lower_case` | `imlui::md`, `imlui::luaui` |
| Modules | lowercase, dotted | `imlui.widgets.text_field` |
| Files | `snake_case`, named after the module's last segment | `text_field.cppm` |

- **`m_` is the only prefix.** Don't use `k`, `g_`, `s_`, `p`, `sz`, or `_` suffixes. Constants are `camelCase`
  (`hugeExtent`, not `kHuge`); file-local state is `camelCase` in an anonymous namespace (`pendingTheme`,
  not `g_pending`).
- Classes with behavior keep their data **private** (so it carries `m_`). Plain aggregates and value types
  whose fields *are* the interface (`Color{r, g, b, a}`, `Theme`, `TextFieldOptions`) use public fields
  without a prefix.
- Mirrored C APIs may keep their original casing when it is already a single lowercase word
  (`lua::gettop`, `lua::pushvalue`). Compound names become `camelCase` (`lua::toStringAny`).

## Formatting

- `.clang-format`: 4-space indent, 120 columns, braces on the same line, `T* p` / `T& r`.
- Short accessors may stay on one line, in the class. An accessor returns a member or a trivially derived value
  and has no side effects; anything else (a destructor, a mutator, a forwarding call), however short, has its body
  after `module :private;`.
- Prefer `[[nodiscard]]` on queries, `explicit` on single-argument constructors, and `std::string_view` for
  read-only string parameters.
- Comments explain *why*. Public declarations get a one-line `///` summary when the name isn't enough.

## Memory: owned or bounded

An app runs for hours and builds and drops elements all the while, so memory must level off whatever it does. Two
rules, checked in review (see the [review checklist](docs/development.md#review-checklist)):

- **Every per-ID or per-element structure is owned or bounded, and registered with the cache registry**
  (`imlui::diag::registerCache` with its `diag::Bound`, or a `diag::CacheRegistration` member; see
  [Memory stats, the overlay and leak warnings](docs/development.md#memory-stats-the-overlay-and-leak-warnings)), so
  the memory stats, the overlay and the leak suite see it and check its bound. *Owned*: released when its element
  dies, through the element's `windows::Owner` (`Element::ownedState()`, `imlui.runtime.owned_windows`) for what ImGui
  keeps by an ID the element made (windows, popups, tables, state storage entries), or a member of the element.
  *Bounded*: an LRU,
  an age (dropped after N unused frames or seconds), a cap or a byte budget, so whatever the app does it can't grow
  past it. A map keyed by an ID or an element that is neither (an entry added on first use and erased never) is a
  leak, however small its entries: a view that rebuilds its rows makes new IDs forever. A store kept for the whole
  process and never deleted (a singleton code may use during static destruction) is made by
  `platform::newUntilExit<T>()`, so the [exit-time leak report](docs/development.md#the-exit-time-leak-report) leaves
  it out.
- **C++ never holds a strong reference to a Lua value that can refer back to its C++ owner.** A registry reference
  (`lua::ref`) from an element's C++ side to a function, table or future that captures the element is a cycle
  through the registry the collector can't see: the element, its instance and all they refer to stay until the state
  closes. Keep such values with the element table instead: a `LuaFunction` taken inside the element's sync or method
  is (the `LuaFunction::Owner` scope, see [Lifetime](docs/extending.md#lifetime) and the changelog's
  "fix: Lua bridge leaks"); a link that must not keep its target alive is a `LuaFunction::weak` handle. A registry
  reference is fine for what can't refer back (a value of the state itself, a singleton's own function whose owner
  outlives the state).

The [leak suite](docs/development.md#the-leak-suite) and the exit-time leak report of debug builds catch what slips
through; `tools/check.ps1` runs both.

## Warnings and compiler checks

**Zero warnings.** Our targets (`imlui`, the tools, `imlui_tests`, `imlui_smoke_host`, and an app's own targets) build with the
`COMPILE_WARNING_AS_ERROR` property (CMake's `-Werror`), so any warning fails the build, in every configuration. It's
the property alone, not a literal `-Werror` too, so `cmake --compile-no-warning-as-error` can still turn it off for a
look at every warning at once. Release can surface
warnings Debug doesn't, so build both. The flags live in `cmake/ImluiWarnings.cmake` (`imlui_set_warnings`):

| Flag | Why |
|---|---|
| `-Wall -Wextra -Wpedantic` | The baseline, plus standard conformance (no compiler extensions). |
| `COMPILE_WARNING_AS_ERROR` (`-Werror`) | Warnings don't pile up. |
| `-Wshadow` | A local that hides another name is a classic source of wrong-variable bugs. Rename it. |
| `-Wconversion -Wsign-conversion` | Narrowing and signed/unsigned mixups are silent value changes. Write `static_cast` where the conversion is intended, or use the right type (`std::size_t` for indices). |
| `-Wdouble-promotion` | `float` to `double` is usually accidental. `lua::pushnumber(static_cast<double>(f))` says it isn't. |
| `-Wold-style-cast` | C casts can do any of `static_cast`/`const_cast`/`reinterpret_cast` without saying which. |
| `-Wcast-align` | Casts that increase alignment are UB on access. |
| `-Wnon-virtual-dtor -Woverloaded-virtual` | Polymorphic classes need a virtual destructor, and overloads mustn't hide base virtuals. |
| `-Wnull-dereference` | Paths the compiler can prove dereference null. |
| `-Wformat=2` | printf-style formats must be literals that match their arguments. |
| `-Wimplicit-fallthrough` | A `switch` case that falls through needs `[[fallthrough]]`. |
| `-Wunused -Wextra-semi` | Dead variables and stray `;`. Unused parameters are unnamed or `[[maybe_unused]]`, never silenced globally. |
| `-Wmissing-declarations` | A non-exported function belongs in an anonymous namespace (see above); otherwise it's exported. |

Rules:

- **Fix the code, don't silence the warning.** There's no `-Wno-*` for our targets, with one exception:
  `-Wno-include-angled-in-module-purview`. CMake compiles the `std` module with the options of the target that
  imports it, and the MSVC STL's `std.ixx` `#include`s its headers in the module purview, which fires this warning
  57 times, errors under `-Werror`; there's no way to give the `std` BMI options of its own. Our modules include only
  in the global module fragment (see above), so the warning
  has nothing to catch in our code either.
- **Suppressions only at the narrowest scope**, with a comment that says why the code is right and the warning
  can't be avoided:

  ```cpp
  // The format is the Slider's `format` prop: a printf format chosen by the script, ...
  #pragma clang diagnostic push
  #pragma clang diagnostic ignored "-Wformat-nonliteral"
  std::snprintf(buf, sizeof buf, valueFormat, static_cast<double>(*v));
  #pragma clang diagnostic pop
  ```

- **Third-party headers are SYSTEM.** Every target in `external/CMakeLists.txt` has the `SYSTEM` property, so
  its include directories reach us as `-isystem` and our flags don't fire inside vendored headers or their
  macros. Vendored code keeps its own flags.
- **Debug hardening** (`imlui_set_hardening`): our targets build with `-ftrapv` in Debug, so signed overflow
  traps. Debug uses `/MDd`, which turns on the MSVC STL's checked iterators (`_ITERATOR_DEBUG_LEVEL=2`).
  Vendored Lua doesn't get `-ftrapv`, because it relies on wrapping integer arithmetic.
- **clang-cl** (clang's MSVC-style driver, `CMAKE_CXX_COMPILER_FRONTEND_VARIANT` `MSVC`) takes the same flags with
  two spelled differently: `/W4` for `-Wall -Wextra` (its `-Wall` is cl's `/Wall`, which is clang's `-Weverything`),
  and `/clang:-ftrapv` (`imlui_trapv_flag`). The presets use `clang++`; clang-cl is not tested.
- **Run the sanitizer preset before merging larger changes** (`cmake --preset clang-asan`, then build and
  `ctest --preset clang-asan`, and start the app once). It builds everything, vendored libraries included, with
  AddressSanitizer and UndefinedBehaviorSanitizer. See [Development](docs/development.md#building-and-testing).

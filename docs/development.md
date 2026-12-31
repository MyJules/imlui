# Development

## Code style

The full rules are in [`CODE_STYLE.md`](../CODE_STYLE.md). `.clang-format` and `.clang-tidy` enforce most of
them. In short:

- **C++23, modules only.** `#include` appears only in a module's global module fragment, and only for third-party
  headers. The standard library is `import std;` (CMake 4.5+ builds the module), never a standard header; a C
  header only for a macro or a non-standard function `import std` doesn't export. `tests/smoke_host/main.cpp` (and
  an app's `main.cpp`) uses `import` only. Test files in `tests/` are the one exception: they include
  `<gtest/gtest.h>`, because the GoogleTest macros can't cross a module boundary, and nothing else.
- **Third-party code and OS APIs go through wrappers** in `src/wrap/` (`lua`, `imgui`, `imlui.platform.window`,
  `imlui.platform.log_output`).
- **One thing per module**: one class with its nested types, or one family of free functions with their
  option/result structs, or a vocabulary of plain types several families share (`imlui.controls`). Umbrella modules (`imlui`, `imlui.widgets`, `imlui.widgets.common`,
  `imlui.skin.fluent.common`, `imlui.ui.elements`) only `export import`.
- **Naming**: `PascalCase` types and enumerators, `camelCase` functions, variables and constants, `m_` +
  `camelCase` for private data members (the only prefix), `lower_case` namespaces, dotted lowercase module names,
  `snake_case.cppm` files named after the module's last segment. Name `lua::State*` parameters `state`, not `L`.
- **Formatting**: 4-space indent, 120 columns, braces on the same line, `T* p`. Comments explain *why*.
- **CMake** has its own rules, in [`CMAKE_STYLE.md`](../CMAKE_STYLE.md): per-target settings only, functions (not
  macros) that check their arguments, `imlui_`/`_imlui_`/`IMLUI_` names by scope, nothing left in an includer's
  scope, generator expressions for per-configuration choices, `VERBATIM` custom commands.

## Module conventions

Each module is one file. The interface comes first and holds declarations only. Everything else goes after
`module :private;`:

```cpp
export module imlui.example;    // a global module fragment (`module;` + #include) only for third-party headers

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

module :private;                  // bodies, file-local state, helpers

namespace imlui {
Example::Example(std::string name) : m_name{std::move(name)} {}
const std::string& Example::name() const { return m_name; }
} // namespace imlui
```

- Function bodies, static/global state and non-exported helpers (in an anonymous namespace) go in the private
  fragment. Templates, `constexpr` functions and `= default`/`= delete` members are the exceptions and stay in
  the interface, and so do `inline` functions other modules call on a hot path: clang inlines no function of another
  module that isn't `inline` (`imlui.types.instance_box`, whose module comment says which and why). One function lives in a separate implementation unit instead: `defaultConfig()`
  (`src/imlui/app/default_config.cpp`, `module imlui.app.config;`), compiled with the library's own files rather than
  with the modules ([Architecture](architecture.md#embedding-or-not)).
- **No module re-exports another** (umbrellas aside). Import the module that defines each type you name, for
  example `imlui.theme.scheme` for `Scheme` or `imlui.color` for `Color`.
- Namespaces: `imlui` (core, and the control vocabulary of `imlui.controls`), `imlui::md` (Material widgets), `imlui::luaui` (Lua bridge), `imlui::log`,
  `imlui::platform`, `lua`.
- `src/CMakeLists.txt` picks up `src/**/*.cppm` with a `CONFIGURE_DEPENDS` glob. New module files need no CMake
  edits, but you do need to re-run the build (which re-checks the glob). Keep `.cppm` files out of
  `src/resources/`, which holds the embedded resources only.

See [Architecture](architecture.md#module-map) for the module map.

## Adding an element

Every element is a **typed element**: an `Element` class whose `declare(TypeBuilder<T>&)` lists its properties,
signals and methods, registered under a Lua name. It has per-element C++ state, declared properties synced into
setters, `notify`/`emit`, and methods callable from Lua. [Registering C++ types](extending.md) is the full guide;
the built-ins in `src/imlui/ui/elements/` are the examples (see
[the built-ins as examples](extending.md#the-built-ins-as-examples)).

**1. Widget (C++, `imlui::md`).** Add the Material control in the Material skin's folder,
`src/imlui/skin/material/<name>.cppm` (`export module imlui.skin.material.<name>;`), and add it to the
`imlui.skin.material` umbrella. Behaviour the other skins will share (value rules, keys, a window's open and close)
goes into the core instead, `src/imlui/widgets/<name>.cppm` (`imlui.widgets.<name>`, namespace `imlui::widgets`, in
the `imlui.widgets` umbrella), with no look of its own. Draw the control with ImGui primitives using
`imlui.skin.material.common` (the core's `imlui.widgets.common` and Material's tokens, state layers and focus ring):

- `navButton(id, size)` for interaction: an `InvisibleButton` that keyboard navigation reaches (Tab, arrows; Space or
  Enter activate it) without ImGui's nav rectangle. Right after it, `const bool focused = focusVisible();`, and
  `if (focused) focusRing(dl, a, b, radius);` last, around what the state layer covers (Material's focus indicator,
  shown for keyboard focus only). A control that draws several items in a loop (tabs, segments) remembers the focused
  one's rect and draws its ring after the loop, so the next item doesn't paint over it. A plain `ImGui::InvisibleButton` only for what isn't a tab stop (a scrim, a text
  field's trailing icon).
- `scheme()` and `shape()` for colors and radii.
- `drawStateLayer(dl, {a, b, radius}, contentColor, {id, hovered, active, focused})` (or `lastItemInteraction()` for
  the interaction) right after the button, for the hover and focus layer and the press ripple, clipped to the shape;
  `stateLayer(id, hovered, active)` for a uniform layer without a ripple (a slider's handle).
- `itemDisabled()` with `disabledContent()`/`disabledContainer()` for the disabled state.
- `dp()` for every size.
- `animate(id, target)` for transitions. It requests frames while the value moves; for a value in pixels or dp pass
  `pixelEpsilon` as its settling distance (`animate(id, x, speed, pixelEpsilon)`). Anything else that changes on
  its own over time must call `requestFrame()` from `imlui.runtime.frame_request` (frames are rendered on demand).
- `layout::itemWidth(requested, natural)` so `width` behaves like the other widgets.
- `scopedWindowName(label, id)` to name a top-level window or a modal popup (`ImGui::Begin`, `BeginPopupModal`).
  ImGui names those by the string alone, ignoring the ID stack, so a fixed name would make two instances share one
  window; this one adds the hash of `id` in the element's ID scope and stays the same when the label changes.
- The shape helpers for anything rounded or outlined: `fillRoundRect`/`strokeRoundRect` (with optional
  `ImDrawFlags_Round*`), `fillCircle`/`strokeCircle`, `strokeArc`, and `hLine`/`vLine` for dividers. Don't
  use `ImDrawList::AddRect`/`AddRectFilled` with a rounding, or `AddCircle*`: ImGui shrinks the radius (a pill gets
  flat ends), uses few segments at small radii, and draws 1px strokes at fractional positions, so they look soft.
  The helpers use the true radius (clamped to half the side, so `radius = h / 2` is an exact pill), tessellate by
  arc length, snap to whole pixels, and keep strokes whole-pixel wide and inside the shape.
- `drawTextV(style, x, cy, ...)`, or `textTop(style, cy)` for the y of `drawText`, to center a label vertically.
  It centers the cap height on a whole pixel, so labels line up the same way in every widget.
- **Off-screen drawing is culled for you.** The shape, text, icon and shadow helpers check the draw list's clip rect
  (`rectVisible(dl, a, b)`) and build nothing outside it, so a widget scrolled out of view adds no vertices. Submit the
  item and update every animation (`animate`, `stateLayer`) as usual, out of view too, so a widget scrolling back in
  isn't mid-transition; only the drawing is skipped. Drawing that bypasses the helpers (`ImDrawList::AddPolyline`,
  `PrimReserve`, expensive label formatting) checks `rectVisible` over the item's rect first, as `widgets::drawChart`
  does. Never skip side effects (tooltips, popups, an active item's value label in the foreground draw list) by it.

Return what happened (`bool` changed/clicked, or a result struct).

**Then route it through the skin.** Add a pure virtual pair to `Skin` (`src/imlui/skin/base.cppm`), `rating` and
`ratingSize`, with the control's parameters and no default arguments, and implement it in every skin: `MaterialSkin`
(`src/imlui/skin/material/material_skin.cppm`, forwarding to `md::rating` and `md::ratingSize` inside its token and
nested-controls scopes) and `FluentSkin` (a `fluent::rating(look, ...)` module, [Adding a Fluent
control](architecture.md#adding-a-fluent-control)); the registry's `NullSkin` (`src/imlui/skin/registry.cppm`)
needs an empty one too. The element calls `skin().rating(...)`, so each design draws the control its own way
([Skins](architecture.md#skins)). A helper that decides no look (a shape, text or icon drawing helper) stays a direct
call into the core (`draw::`, `text::`).

**2. Element (C++).** One class per module, `src/imlui/ui/elements/<snake_name>.cppm`
(`export module imlui.ui.elements.<snake_name>;`), added to the `imlui.ui.elements` umbrella (`elements.cppm`) and
registered in `registerBuiltinTypes` (`builtin.cppm`). See [Writing a built-in element](#writing-a-built-in-element)
for the conventions.

```cpp
// Example: a hypothetical "Rating" element backed by a new md::rating() widget, drawn through Skin::rating().

/// A row of stars.
///
/// Props:   value = 0, count = 5
/// Signals: onChanged(self, value)
/// Two-way: value
class Rating final : public Element {
public:
    static void declare(TypeBuilder<Rating>& type);
    void render(Frame& frame) override;
    // value()/setValue(int), count()/setCount(int) ...
private:
    int m_value = 0;
    int m_count = 5;
};

module :private;

void Rating::declare(TypeBuilder<Rating>& type) {
    type.doc("A row of stars to rate with.")
        .property("value", &Rating::value, &Rating::setValue)
        .doc("The number of filled stars, 0..`count`.")
        .property("count", &Rating::count, &Rating::setCount)
        .doc("The number of stars.")
        .signal<int>("onChanged", {"value"})
        .doc("Called when the user picks a value.");
}

void Rating::render(Frame&) {
    if (skin().rating("##rating", &m_value, m_count)) {
        notify("value"); // two-way write-back (honours bind/binding), then onValueChanged
        emit("onChanged", m_value);
    }
}

// builtin.cppm
types.registerType<Rating>("Rating");
```

- Declared properties arrive through the setters before each `render()`, only when they changed.
- Use `frame.size("width")` for sizes (it handles `"fill"` and the type's fill policy: declare
  `type.fillsWidth()` if an unset width should fill, don't default it in the widget), `frame.dp()` and
  `frame.drawList()`. If the element knows its size before drawing, implement `intrinsicSize()` (exactly what
  `render()` takes), so layouts place it right on its first frame
  ([intrinsic sizes](extending.md#intrinsic-sizes)).
- After changing a property in C++, call `notify(name)` **before** `emit`, so the handler sees the new state.
- Containers call `frame.renderChildren()` or `frame.renderStack()`, or `frame.forEachChild(f)` with
  `Frame::Child` handles (`child.render()`, `child.expectedWidth()`, `child.as<T>()`) for custom layout.
  `frame.attachMenu(clicked)` supports a `menu` prop. `frame.node()` reaches raw Lua. See
  [Registering C++ types](extending.md#element-types) for the whole `Frame`.
- A prop `render()` reads from the table itself (`frame.size("size")`, an element prop, `menu`, a lazily read table)
  is declared with [`type.rawProperty`](extending.md#raw-properties) for the editor; a stacking container derives from `StackAlign`
  and calls `stackProps(type)` for `spacing`, `align` and `cull`.
- `type.nonVisual()` for elements that take no layout space (windows, timers); `setTicking(true)` for elements
  that act while they aren't rendered ([ticking elements](extending.md#ticking-elements)).

**3. Lua side.** Add the name to the `BUILTIN` list in `src/resources/imlui/_dsl/elements.lua`. Any Capitalized name
already works as a constructor, but a `BUILTIN` entry makes it a real `ui.*` field, so an element id or a global with
the same name can't shadow it. The type registry is installed before the DSL loads, so `BUILTIN` constructors of typed
elements create their
C++ instances too.

**4. Docs.** Add the element to [Elements](elements.md) and the README element table, and try it in a real window
(see [Trying changes in an app](#trying-changes-in-an-app)). Document it in `declare()` for the editor's hover text
([`doc(text)`](extending.md#docs-doctext)): the type and every property, raw property, signal and method, condensed from its
Elements section (the common props are documented already), with typed signals (`signal<Args...>(name, {"names"})`)
and named method parameters. `tests/element_docs_test.cpp` requires every built-in to be documented completely, so
a new element (or a new member of one) fails `ElementDocs.BuiltinsAreDocumented` until it has its docs; the failure
lists what's missing.

**5. Tests.** A test file `tests/elements_<family>_test.cpp` renders it through the
[headless frame harness](#the-headless-frame-harness): defaults, props reaching the instance, `nil` resets, two-way
write-back and signal arguments (with `h.click(...)` or `native.injectKey`).

Apps add elements the same way without touching imlui: `engine.registerType<MyThing>("MyThing")` before
`engine.run()`. See [Registering C++ types](extending.md).

## Writing a built-in element

The built-ins were ported from handler functions to typed elements in five groups at once; these are the
conventions they share, and new built-ins follow them:

1. **One module per element**, `src/imlui/ui/elements/<snake_name>.cppm`, one class. The file starts with a
   one-line `// Name: what it is, as a typed element.` comment. Keep `declare()` and every body in the private
   module fragment.
2. **The class doc comment** lists the Lua interface in one format: a summary, then `Props:` (declared, with
   defaults; `unset` for an empty `std::optional`; `(positional)` for the default property), `Raw:` (props read
   from the element table in `render()`: sizes, element-valued props, presence checks), `Signals:` with their
   arguments (`self` first) and `Two-way:`, each line left out when empty, then notes. [Elements](elements.md)
   is the reference built from these; keep both in step. `element_reference_test.cpp` checks it: every declared
   property and signal of every registered built-in must appear in the class doc comment (with its base class's,
   for a subclass) and in the type's section of elements.md (or its table row), each default property in the
   "Positional strings" table, and the "Non-visual elements" list must match the non-visual flag. The other way
   round, every prop a `| Prop |` table of a type's section lists must be one the type registers (the common props
   and the Lua-side containers' props aside).
3. **Register it** in `registerBuiltinTypes` (`builtin.cppm`) under its family comment, an alias on the next line
   (`registerType<Gauge>("Gauge")`, then `("Meter")`: Lua sees separate types).
4. **Two-way props**: set the member, `notify("prop")`, then `emit(...)`. `notify` writes the value back and emits
   `on<Prop>Changed`; don't also `emit` a declared signal of that same name (`onTextChanged` for `text`), or the
   handler runs twice.
5. **Props that are not declared** are readable through `frame.node()` (`node().has("checked")` for "is it
   checkable", a `__children` function, the `rows` table, a painter callback). Declared `std::optional<T>`
   properties distinguish "unset" from a value. Props that only the renderer reads (`visible`, `enabled`,
   `tooltip`, `id`) need nothing.
6. **Subclasses**: `TextArea::declare(TypeBuilder<TextArea>& type)` calls `type.extends<TextField>(...)`, then adds
   its own members. `extends<Base>()` declares the base's members with `Base::declare`; given another function of the
   base's (`extends<TextField>(&TextField::declareShared)`), only the members that one declares, for a subclass that
   doesn't take the base's members that mean nothing on it (a `TextArea`'s Enter types a new line: no `onAccepted`). A subclass without its own `declare` doesn't compile.
7. **Shared state between elements** goes through a small module of its own, like `imlui.ui.navigation_scope`
   (`NavigationScope`: the navigation containers tell `NavigationItem` which style to draw in).
8. **Test it** with the harness (`tests/elements_<family>_test.cpp`) and **compare it in an app** built against your checkout
   (see [Trying changes in an app](#trying-changes-in-an-app)) with screenshots from before the change, at desktop and
   phone size. Animated content (progress, canvas,
   chart) and timer texts differ by nature.
9. **Sizes** go through one rule: pass `frame.size("width")` to a skin control (the skin resolves it with
   `layout::itemWidth`), or resolve it yourself with `frame.resolvedWidth(natural)` / `frame.resolvedHeight(natural)`
   when the element sizes itself. Both use `resolveSize` (`imlui.runtime.item_size`), so a fill (`-1` in C++, `"fill"` in
   Lua) is exactly the available space everywhere. Don't compute `avail + w` by hand, and don't read
   `ImGui::GetContentRegionAvail()` for a width: `frame.available()` (the layout box, `imlui.runtime.layout_box`) knows
   what the parent gave, the window region doesn't.

## Adding a native function

`imlui.native` is the C++ library behind the Lua API. It lives in `imlui.lua.native`
(`luaui::registerNative(lua::State*, NativeHooks*)`, `src/imlui/lua/native.cppm`), which `Engine` calls when it
creates the Lua state. App actions (`quit`, `reload`, the zoom and the window size) go through `NativeHooks` callbacks, so the module
doesn't depend on `Engine`.

1. Add an entry `{"name", [](lua::State* state) -> int { ...; return nResults; }}` to the function table. Use
   `lua::error(state, "...")` for bad arguments. A C++ exception it throws becomes the Lua error
   `imlui.native.name: what`. Lua is compiled as C++, so a Lua error unwinds like an exception: the function may raise
   with C++ objects alive (a `std::string` message, ...). If the function needs the app, add a hook to `NativeHooks`.
2. Expose it from the prelude if scripts should call it directly: `ui.name = native.name` in
   `src/resources/imlui/_dsl/frame.lua` (with the other functions `ui` passes on). Scripts can always reach it as
   `native.name`.
3. Document it in [Lua API](lua-api.md#native).

## Logging

- **C++**: `import imlui.log;`, then `imlui::log::info("loaded {} in {} ms", path, ms)`. The levels are `trace`,
  `debug`, `info`, `warn`, `error` and `critical`, with `std::format` syntax. Formatting happens on the caller's side,
  and only when the level is on (`log::enabled(level)`, one atomic load), so the logger only receives the finished
  string. There's also `log::write(level, msg, source)` (source tag, for example `"lua"`), `log::setLevel(level)`,
  `log::flush()` and `log::addFileSink(path)` (a `std::filesystem::path`, so any file name on Windows; appends;
  returns false, with the reason logged, when the file can't be opened; safe to call while other threads log).
- Output goes to stderr: `[HH:MM:SS.mmm] [imlui] [level] msg`, in local time, the level one of `trace`, `debug`,
  `info`, `warning`, `error`, `critical`; a source tag comes before the message (`[lua] msg`). On a terminal the
  time, name and level are colored by level (ANSI escapes; on Windows the console's virtual terminal processing is
  turned on, and a console that can't shows no color); redirected to a file or a pipe, no escape codes. A log file
  gets `[YYYY-MM-DD HH:MM:SS.mmm] [imlui] [level] msg`, never colored. The default level is `debug`. Messages at
  `warn` and above are flushed immediately. On Android it goes to logcat instead, tag `imlui`, the message alone
  (logcat adds the time and level): `adb logcat -s imlui`; in a browser to its console, `[imlui] msg`, at the
  message's level. A terminal app holds stderr's lines while its screen is up (`log::holdConsole`).
- The logger is imlui's own (`src/imlui/log.cppm`, its OS calls in `src/wrap/log_output.cppm`): one fixed line
  format, one mutex around a line's writes (lines from several threads never interleave), never destroyed. It
  replaced spdlog, about 230 KB of every program (mostly its pattern formatter).
- **Lua**: `log.info("x = %d", x)` and the other levels, plus `print(...)` at info level. Script errors are logged
  at error level with the tag `[lua]`. SDL's log lines (warnings and errors, and why a window couldn't be created) are tagged `[sdl]`.

## clang-tidy and clice

- `.clang-tidy` turns on only `readability-identifier-naming`, configured for the naming rules above, and filters
  out vendored headers. The only names it lets through are those fixed by others: `c_str()` and `is_transparent`
  (the standard library's protocols) and `LLVMFuzzerTestOneInput` (libFuzzer's entry point). Run it with the `tidy`
  target, which exists only when imlui is the top-level project:

  ```sh
  cmake --build build/clang-debug --target tidy
  ```

  It checks every module and implementation unit in `src/`, every module in `tools/`, and the tests: the test files,
  `tests/support/`, the test host (`tests/smoke_host/main.cpp`), the fuzz targets and the benchmark
  (`tests/**/*.cpp`, `*.cppm`; not `tests/package/consumer/`, which a package test builds as a project of its own).
  The tests follow the same naming rules as the library (a test class's static counter is `m_constructions`). The
  names GoogleTest's macros generate (`Suite_Name_Test`, `TestBody`, `test_info_`) are declared inside the macro
  expansions, which the check doesn't report, so no filter is needed for them. It builds `imlui`, `imlui_pack`,
  `imlui_testing` and every target of the test tree first (the tests, `imlui_test_support`, `imlui_smoke_host`, the
  UI test apps, every fuzz target, `imlui_bench`: each named where it is defined, through `imlui_tidy_depends` in
  `tests/CMakeLists.txt`, so a new one isn't missed), then runs
  `clang-tidy -p build/clang-debug --warnings-as-errors=*` on each file, one Ninja command per file (so in parallel),
  and fails on any finding. A finding in a module shows up in every file that imports it. A file is checked again
  when it or any module changed. `cmake/ImluiTidy.cmake` defines it; it's skipped when `clang-tidy` isn't found. A
  single file: `clang-tidy -p build/clang-debug src/imlui/theme/scheme.cppm`.
- **Known crash: clang-tidy 22.1.7 segfaults on some modules** (an access violation in
  `readability-identifier-naming`, the stack dump ending in `ASTMatcher: Processing 'readability-identifier-naming'
  against: TranslationUnitDecl`). It is a clang-tidy bug with no workaround in our code, reduced to six small modules and a
  two-line file in [`tools/repro/clang-tidy-identifier-naming/`](../tools/repro/clang-tidy-identifier-naming/README.md).
  An open LLVM issue is about the same kind of crash,
  [#221463](https://github.com/llvm/llvm-project/issues/221463); the repro's `REPORT.md` is a comment for it, not sent
  yet. What is known:
  - **The likely cause**: clang-tidy walks a template's list of specializations while loading more declarations from the
    BMIs, which makes the list grow and move under the walk. That was traced on Linux with the files of #221463. That the
    crash on Windows is the same bug is an assumption, as LLVM's Windows binaries have no symbols. LLVM 22.1.0 fixed a
    part of it ([#176629](https://github.com/llvm/llvm-project/issues/176629)); 23 wasn't tried.
  - **Deterministic for a given set of BMIs, but which files crash depends on the build.** With fresh BMIs from one
    `clang-debug` build, 41 of 205 files crashed every time, alone or in parallel (most of `skin/fluent/*`,
    `skin/registry`, `skin/material/material_skin`, `widgets/{card,chart,dialog,dropdown,menu,navigation_drawer,
    progress,slider,snackbar,spin_box,tabs,text,widgets}`, `theme/{icons,font_scope,font_face_scope}`, `ui/props`,
    `types/lua_convert`, `lua/theme_table`, `resources/embedded_mount`); another agent's build of a nearby commit had a
    different list of 23. Rebuilding a module's BMI unchanged keeps the result; changing what a BMI holds moves it, and
    so does the length of the folders' paths: the repro, with the same sources, crashed for 10 of 24 folder names.
    So a list of known crashes goes stale with any change.
  - **It's the check's own AST walk over imported declarations.** The check matches the `TranslationUnitDecl` and
    walks the whole AST with its own visitor, imported modules' declarations included (modules put them all in the
    TU's lexical context). Other checks (`readability-else-after-return`, `misc-unused-using-decls`,
    `bugprone-unused-raii`) and `clang-query` matching `namedDecl()`, `typeLoc()`, `declRefExpr()`, `memberExpr()`,
    `nestedNameSpecifierLoc()` and `stmt()` over the same TU (hundreds of thousands of matches) don't crash.
    Neither the options (it crashes with none set, with `GetConfigPerFile: false`, with `--config-file`), nor the
    header filter (`--header-filter='^$'`), nor `-fmodules-reduced-bmi` change it.
  - **The trigger is a combination of imports, not one construct.** A file that is only `export module x; import
    imlui.theme.font_library;` crashes. Cut down by recompiling BMIs: `font_library` importing `imlui.log`,
    `imlui.resources` and `imlui.theme.font_check` crashes while any two of them don't; `font_check` with nothing but
    `#include <math.h>` in its global module fragment is enough on its side, and `imlui.log` needed its full
    implementation (then spdlog in its global module fragment and the private part using it), not just its interface.
    So it is about the textually included C/C++ standard declarations (UCRT `math.h`, spdlog's std headers) of several
    modules' global module fragments meeting `import std` in one TU. The same declarations inlined into the file
    instead of imported don't crash, and a file's own content can hide it: the real `fluent/slider.cppm` passes
    while a stub with its imports alone crashes.
  - **What the `tidy` target does about it.** Every file runs through `cmake/ImluiTidyFile.cmake`: a finding (or
    any other failure) fails the target, and a crash (an access violation or a segmentation fault) prints a warning,
    `clang-tidy crashed on <file>: not checked`, and passes. There is no list of files that crash, since it would go
    stale with any change. [`tools/check.ps1 -Tidy`](#before-merging-toolscheckps1) counts those warnings in
    `build/check/tidy.log`, shows the count, and fails when more than `-TidyCrashLimit` files crashed (20 by default;
    2 of 406 crashed in December 2026): a few crashes are the bug, many mean the check hardly ran. Rebuild first (`cmake --build build/clang-debug`, which the `tidy` target does), and don't
    run it while another build rewrites the BMIs. The `clang-release` and `clang-asan` builds work too after a
    build; before one, their compile commands lack the new modules and clang-tidy falls back to a guessed command
    (errors about `module;`).
- **clice** (a C++ language server with modules support) is configured by `clice.toml` to use
  `build/clang-debug`'s compile commands. Its cache lives in `.clice/`, which is git-ignored.
- **Lua in the editor.** Configuring imlui as the top-level project writes `.luarc.json` at the repo root and the
  definitions into `.lua-definitions/` (both git-ignored), as an app gets them from `imlui_add_lua_definitions(...
  ALL LUARC ...)` ([Editor support](extending.md#editor-support-lua-definitions)): `tests/CMakeLists.txt` calls it for
  `imlui_editor_host` (`tests/editor_host/main.cpp`), a host that links every feature, backend and skin, as the
  tests' scripts use them all, and copies the UI test files' `uitest.lua` there too. Every preset writes that one
  folder, after its first build. So lua-language-server (VS Code's **Lua** extension, `sumneko.lua`) knows the DSL,
  the elements and the `test`/`expect`/`t` of the UI test files with no setup; it asks once whether to trust the
  plugin. Ignored: the build trees, `external/`, `.claude/`, the inputs broken on purpose (`tests/fuzz/corpus/`,
  `tests/ui_app/failing/broken_test.lua`, `tests/lua_check/`, whose scripts `lua_check` expects diagnostics in), and
  the source copies of what the definitions folder holds (`src/resources/definitions/`, `src/testing/definitions/`,
  the features' `resources/definitions/`), which would declare everything twice. The repo has no diagnostic at all
  (`lua-language-server --check=. --checklevel=Information --trust_all_plugins=true` at the root, lua-language-server
  3.19.2), and `lua_check` keeps it so (below). A name the definitions folder lacks is declared in a `---@meta` file
  (a workspace file, never embedded, which an app's editor never sees):
  - one a test's own host registers: next to its app (`tests/ui_app/definitions.lua`, `tests/terminal/picker/`,
    `tests/terminal/watch/`, `tests/bench/`, `tests/camera_host/`), or next to the host when a file beside the app would change a test
    (`tests/smoke_host/definitions.lua`: `Probe`; `smoke.modes` compares the files of the smoke app's folder);
  - the DSL's internals that imlui's own scripts read (`ui.__load`, `ui.__dir`, `ui.__resolve`, `ui.__overlays`,
    `ui.__tick`), and what the UI test runner registers for its own scripts (`__uitest_host`, `__uitest_watch`,
    `UiTestOverlay`): `tests/editor_host/definitions.lua`. Not in `src/resources/definitions/imlui.lua`, which apps
    get: their scripts mustn't be offered `ui.__load`. Hand-written: a member the runner's scripts use that is
    missing there is an `undefined-field` or `inject-field` of the check.

  A sample app's lowercase globals are its tests' to read, on purpose: `---@diagnostic disable: lowercase-global` in
  `tests/ui_app/main.lua` and `tests/terminal/picker/main.lua`, `disable-next-line` for the one global of
  `tests/terminal/watch/main.lua` and `tests/bench/stress.lua` (lua-language-server has no per-folder setting).
  Elsewhere a type nit is fixed or annotated (`---@cast x -nil` after a `fail(...)` of the UI test library, which
  raises but the server can't know), not disabled. An app's copy of imlui (`vendor/imlui`) writes none of this.
- **Lua definitions check.** The `lua_check` target runs lua-language-server's own diagnostics
  (`lua-language-server --check`, Warning level and above) on the Lua definitions and fails on any problem:

  ```sh
  cmake --build build/clang-debug --target lua_check
  ```

  It checks the folder the test host writes (`imlui_smoke_host_lua_definitions`, `build/<preset>/tests/lua-definitions/`),
  so the hand-written `src/resources/definitions/imlui.lua` is checked next to the generated `types.lua` and
  `skin_tokens.lua` it refers to (the element classes, the enums): alone it would report those as undefined, and a field declared in both is a
  `duplicate-doc-field`. `cmake/ImluiLuaCheck.cmake` defines it, only when imlui is the top-level project with its
  tests; it's skipped when `lua-language-server` isn't found (on `PATH`, or `-DIMLUI_LUA_LANGUAGE_SERVER=<exe>`).
  Then it runs the editor plugin there (`plugin.lua`) in the language server: `tests/lua_check_ids.cmake` checks the
  scripts in `tests/lua_check/ids/` with a `.luarc.json` like an app's (`--trust_all_plugins`, so it doesn't ask) and
  compares the diagnostics with the scripts' marks: a line ending in `-- expect: <code>` must get exactly that
  diagnostic, every other line none. So app-level ids are declared and typed (a type mismatch through one is
  reported), scoped ones aren't, and the lines after the inserted declarations keep their numbers. Last, it checks
  the whole repo as imlui's editor sees it, through the root's `.luarc.json` and `.lua-definitions/` ("Lua in the
  editor" above; it depends on `imlui_editor_host_lua_definitions`, and is left out when cross-compiling, which writes
  neither): every Lua file not ignored there, at Information level (lowercase globals too), must have no diagnostic;
  a new one fails the target with the file, line and code (about 10 s more). So a Lua file you add to the repo, a
  scratch script too, is checked; an untracked one you keep goes under an ignored folder (`build/`). A
  `.luarc.json` you took over (its first line deleted, see `imlui_add_lua_definitions`) is the one used. Its logs go
  to `build/<preset>/lua-check/`. Last run with lua-language-server 3.19.2.
- Format with `clang-format -i <files>` (`.clang-format` at the repo root).

## Trying changes in an app

The library has no runner of its own: the tests cover it headlessly, and the smoke test runs `imlui_smoke_host`.
To see a change in a real UI, build an app against your working copy; it can also run another script
(`my_app path/to/try.lua`, [Command line](getting-started.md#command-line)):

- **Edit inside the app's submodule.** In the app's `vendor/imlui`, check out a branch, work and commit there, and
  push to (or fetch from) this repository. The app's build picks up every change, and with `IMLUI_DEV_PATHS=ON` the
  library's `src/resources/` (`vendor/imlui/src/resources/`) hot-reloads like the app's own scripts.
- **Point the submodule folder at this checkout.** In the app, `git submodule deinit -f vendor/imlui` (empties the
  folder), `rmdir vendor\imlui`, then `cmd /c mklink /J vendor\imlui <path to this checkout>` (a symlink elsewhere) and
  build. Edits here, including `src/resources/`, show up in the running app at once. Before committing in the
  app, put the submodule back: `rmdir vendor\imlui` (removes only the junction), then `git submodule update --init`.

imlui is built inside the app's build tree (`build/<preset>/vendor/imlui` in the app), so this repository's own
`build/` isn't involved. Once the library change is committed, update the app: `git submodule update --remote
vendor/imlui` (or check out the commit in `vendor/imlui`), build, run, and commit the new submodule commit in the
app.

## Building and testing

Presets (`CMakePresets.json`), all clang + Ninja, build into `build/<preset>/`:

| Preset | What |
|---|---|
| `clang-debug` | Debug, `/MDd` (STL checked iterators), `-ftrapv` on our targets. The everyday build. |
| `clang-release` | Release, still a dev build (`IMLUI_DEV_PATHS=ON`, with `IMLUI_DEV_PATHS_RELEASE_OK=ON` so the configure doesn't warn about it). Build it too before merging: optimization can surface other warnings. |
| `clang-ship` | Release with `IMLUI_DEV_PATHS=OFF`: everything embedded, no source paths, as shipped or installed. |
| `clang-pak` | Release with `IMLUI_DEV_PATHS=OFF` and `IMLUI_PACK_RESOURCES=ON`: nothing embedded, every manifest written to a `.pak` next to the executables (`bin/imlui.pak` for the library's files). See [Packed builds](architecture.md#packed-builds). |
| `clang-asan` | Debug code with AddressSanitizer + UndefinedBehaviorSanitizer on every target, vendored ones included. |
| `clang-fuzz` | RelWithDebInfo with ASan + UBSan + libFuzzer coverage on every target, and the libFuzzer executables. See [Fuzzing](#fuzzing). |
| `clang-linux-debug` | Linux only: Debug with libc++ (`-stdlib=libc++`), whose `libc++.modules.json` CMake builds `std` from. Test presets `clang-linux-debug` and `clang-linux-debug-headless`. See [Building on Linux](#building-on-linux). |
| `clang-linux-asan` | Linux only: `clang-linux-debug` with AddressSanitizer + UBSan, and LeakSanitizer, which ASan runs at exit there. Test presets `clang-linux-asan` and `clang-linux-asan-headless`. |
| `clang-linux-ship` | Linux only: `clang-ship` on Linux, Release with `IMLUI_DEV_PATHS=OFF`, libc++ and libc++abi linked in statically (`-nostdlib++`, `-l:libc++.a -l:libc++abi.a`, `-static-libgcc`: the program needs glibc and the system's libraries only) and the executables stripped (`-s`). Linux's Release build: `tools/check.ps1`'s `size` and `release` stages use it. |
| `android-arm64-size`, `android-x86_64-size`, `web-size` | `android-arm64`, `android-x86_64` and `web` with the [size probes](#size-budget) (`IMLUI_SIZE_PROBES=ON`). |
| `web-tests` | `web` with the [browser tests](#browser-tests) (`IMLUI_WEB_TESTS=ON`). |

**Configure time: SDL's checks are shared.** SDL's CMake runs about 170 configure checks (each a `try_compile`, about
1.3 s on Windows with clang, so about 4 minutes for a new build folder or `--fresh`; a re-configure keeps them in the
cache and takes a second). `cmake/ImluiCheckCache.cmake` records their results once per toolchain, after the first
configure, in `%LOCALAPPDATA%/imlui/check-cache` (elsewhere `$XDG_CACHE_HOME` or `~/.cache`, then `imlui/check-cache`),
and every later configure, in any build folder of any app, sets them before `add_subdirectory(SDL)`, so SDL skips
them: about 15 s instead of 4 minutes. It is SDL's own `SDL_PRESEED` (hand-written values for MSVC and Emscripten),
with values recorded from a real configure. A file is named by a hash of what the results depend on: the compilers
and their versions, target, sysroot, API level and flags, the headers the compiler searches (`clang -E -v`: the Visual
Studio, Windows SDK or NDK versions), the SDL options, and SDL's CMake files (an SDL update starts a new file). A
cached build's `SDL_build_config.h` is the same, byte for byte, as an uncached one's. `-DIMLUI_CHECK_CACHE=OFF` turns
it off, `-DIMLUI_CHECK_CACHE_DIR=<dir>` moves it; after a system change the hash can't see, delete the folder.

```sh
cmake --preset clang-debug
cmake --build --preset clang-debug
ctest --preset clang-debug

cmake --preset clang-release
cmake --build --preset clang-release

cmake --preset clang-ship
cmake --build --preset clang-ship
ctest --preset clang-ship

cmake --preset clang-pak
cmake --build --preset clang-pak
ctest --preset clang-pak

cmake --preset clang-asan
cmake --build --preset clang-asan
ctest --preset clang-asan           # includes the smoke test: the test host runs under the sanitizers
```

**Tests that need a window.** The smoke tests (`smoke.imlui_smoke_host`, `smoke.opengl`, `smoke.gpu`,
`smoke.direct3d12`, `smoke.vulkan`, `smoke.no_title_bar.opengl`, `smoke.no_title_bar.gpu`, `smoke.no_tick.opengl`,
`smoke.maximized`, `smoke.persist`, `smoke.rerun`, `smoke.timer_quit`, `smoke.lifecycle.opengl`, `smoke.lifecycle.gpu`,
`smoke.minimized`,
`smoke.device_lost.opengl`, `smoke.device_lost.gpu`, `smoke.device_removed`, `smoke.device_gone`, `smoke.modes`), the
UI tests' watch mode (`ui_tests.watch`, `ui_tests.watch_failing`, `ui_tests.watch_minimized`,
`ui_tests.watch_failing_minimized`, `ui_tests.watch_viewports`,
`ui_tests.watch_platform`, `ui_tests.watch_long_wait`, `ui_tests.watch_quit`, labelled `uitest` too), `window_icon_test.cpp`,
`window_fullscreen_test.cpp`, `window_recovery_test.cpp`, `window_vsync_test.cpp`, `gpu_texture_uploads_test.cpp`, `features/video/shader_test.cpp` and the package tests that run
the consumer app open a window with an OpenGL context or an SDL_GPU device, so they're labelled `gl`. Without a
desktop session or a GPU (a CI runner, a service account), skip them with `-LE gl`, or use the `-headless` test
presets, which also skip the slow package tests (`-LE "gl|package"`; the install and its licenses check, label
`install`, still run). [CI](#continuous-integration) runs the headless presets:

```sh
ctest --preset clang-debug -LE gl
ctest --preset clang-debug-headless
ctest --preset clang-asan-headless
```

The presets but `clang-ship` and `clang-pak` are dev builds (`IMLUI_DEV_PATHS=ON`), so `imlui_add_resources` doesn't embed
(`IMLUI_EMBED_RESOURCES` defaults to `OFF`), the library's own files included: the target `imlui` (what the tests and
the tools link) has an `imlui.embedded.imlui` that only names `src/resources/` and `external/fonts/`, as in an app's
dev build. Built on its own, imlui has its install rules on (`IMLUI_INSTALL`), so the build also has an embedded copy
of those files for the install (`imlui_files_install`, see [Architecture](architecture.md#embedding-or-not)), which
nothing in the build links: after editing the DSL (`src/resources/imlui.lua` or a part of it in
`src/resources/imlui/_dsl/`), a build only re-embeds that copy (embed, compile,
archive; the always-run file-list checks aside, nothing else runs). The tests check whichever shape the build has,
plus both shapes of the smoke app's manifest in every configuration (`imlui.embedded.smoke_embedded`, `EMBED ON`;
`imlui.embedded.smoke_sources`, `EMBED OFF`, dev builds only); the package tests check the install's copy. Before
merging resource changes, also build and test the embedded configurations:

```sh
cmake --preset clang-debug -B build/embed-on -DIMLUI_EMBED_RESOURCES=ON   # dev paths over embedded copies
cmake --preset clang-ship                                                 # as shipped: embedded, no source paths
cmake --preset clang-pak                                                  # as shipped with archives: imlui.pak
```

Our targets build with a strict warning set and `COMPILE_WARNING_AS_ERROR` (`-Werror`), so any warning fails the
build (configuring with `cmake --preset clang-debug --compile-no-warning-as-error` lists them all instead). See
[Warnings and compiler checks](../CODE_STYLE.md#warnings-and-compiler-checks) for the flags and the rules for
suppressions. Run `clang-asan` before merging larger changes.

**Sanitizers on Windows (`x86_64-pc-windows-msvc`).** `IMLUI_SANITIZERS` (`cmake/ImluiSanitizers.cmake`) adds
`-fsanitize=address,undefined -fno-sanitize-recover=undefined` to every target of imlui's (vendored ones included), and
makes the flags usage requirements of the library (`imlui_lua`, `src/CMakeLists.txt`): a module built with them can't
be imported without them, so an app that adds imlui with `IMLUI_SANITIZERS` set gets them on every target that links
`imlui::imlui`, with nothing else to do (the package test `package.subdirectory` checks it in a `clang-asan` build).
On this target:

- ASan needs the release dynamic CRT, so the preset sets `CMAKE_MSVC_RUNTIME_LIBRARY=MultiThreadedDLL`. The code
  is still `-O0 -g`, but the STL's debug iterators are off in this preset, since they need `/MDd`. Use
  `clang-debug` for those.
- The ASan runtime DLL (`clang_rt.asan_dynamic-<arch>.dll`, for the architecture the compiler targets) is copied
  to `build/clang-asan/bin` at configure time (to `bin/<config>/` for each configuration with a multi-config
  generator), so the tests and the app run without changing `PATH`.
- ASan is built without its stack-use-after-return instrumentation (`-fsanitize-address-use-after-return=never`,
  also a usage requirement): with it, throwing from a catch block (`throw;`, or a Lua error raised in a handler:
  Lua is compiled as C++) crashes with a bogus "stack-overflow". The check is off at run time by default anyway.
- Covered: ASan (heap, stack and global buffer overflows, use-after-free, double free), and the UBSan `undefined`
  group (signed overflow, shifts, null, alignment, bounds, enum/bool loads, float-cast overflow, unreachable,
  `function`, and more). UB aborts the process, so a test with UB fails.
- Vendored Lua is compiled with `-fwrapv`: it relies on signed integer arithmetic wrapping (a hex float's exponent
  in `lua_strx2number`, found by the `manifest` fuzz target), which UBSan would otherwise abort on.
- Executables get an 8 MiB stack (`/STACK:8388608`, also a usage requirement): ASan's redzones make a level of the
  element tree about 8 KiB of stack instead of 2, and the default 1 MiB would stop the renderer's stack check
  (`Renderer::stackReserve`, see [Architecture](architecture.md)) well before `Renderer::maxDepth`.
- Not covered: LeakSanitizer (not available on Windows), UBSan `vptr` (not supported for the MSVC ABI), and
  ThreadSanitizer/MemorySanitizer (not available for this target). Data races are looked for with stress tests
  instead (`async_stress_test.cpp`, see [Testing](#testing)), which turn a race into the use-after-free or double
  free ASan reports. To stress the threading suites, repeat them, in `clang-asan` and in `clang-release` (other
  timings):

  ```sh
  build/clang-asan/bin/imlui_tests --gtest_brief=1 --gtest_shuffle --gtest_repeat=200 \
      --gtest_filter='AsyncStress*:BackgroundTest*:RunAsyncTest*:LiveTest*:FutureTest*:LuaFutureTest*:Signal*:LuaFunctionTest*:LuaValues*:MainThreadTest*:ScriptObjectHandleTest*'
  ```

### Building on Linux

imlui builds on Linux x86_64 with clang and **libc++**, and its headless tests pass, under ASan + UBSan +
LeakSanitizer too; [CI](#continuous-integration) checks it on every change (`tools/check.ps1` on `ubuntu-24.04`). It
was checked on WSL2 (Ubuntu 26.04) with the LLVM 22.1.7 and CMake 4.5.1 release archives unpacked in the home folder,
no root needed (their `bin/` folders first on `PATH`). libc++ rather than libstdc++, as the Android port will use it; the LLVM archive carries
its module source (`lib/x86_64-unknown-linux-gnu/libc++.modules.json`), which CMake finds through
`clang++ -stdlib=libc++ -print-file-name=libc++.modules.json`.

```sh
# The toolchain's libc++ at run time: the executables need its libc++.so.1 (a system libc++1 of an older version
# could miss symbols), so give the build an RPATH to it.
LIBCXX_DIR=$(dirname "$(clang++ -stdlib=libc++ -print-file-name=libc++.so)")
cmake --preset clang-linux-debug -B ~/build/imlui-linux -DCMAKE_BUILD_RPATH="$LIBCXX_DIR"
cmake --build ~/build/imlui-linux
ctest --test-dir ~/build/imlui-linux -LE "gl|package" -j 16    # what the clang-linux-debug-headless test preset runs
```

`-B` is only for a build folder outside the source tree: under WSL a checkout on a Windows drive (`/mnt/e/...`) is
slow to build in, so the build goes to the Linux file system. In a native checkout `cmake --preset clang-linux-debug`,
`cmake --build --preset clang-linux-debug` and `ctest --preset clang-linux-debug-headless` work as on Windows (the
executables then find a system libc++ or none: pass the RPATH above), and so does
[`pwsh tools/check.ps1`](#before-merging-toolscheckps1), which adds the RPATH itself.

- **No X11 or Wayland dev packages** (and no root to install them): SDL's configure stops. Add
  `-DSDL_UNIX_CONSOLE_BUILD=ON` for a build without windows (SDL's dummy and offscreen video drivers): everything
  but the window tests (`gl`) runs. Or unpack the `-dev` packages into a folder (`apt download <pkg>`,
  `dpkg -x <deb> <folder>`, then point the `.so` links in it at the system's libraries) and configure with
  `-DCMAKE_PREFIX_PATH=<folder>/usr "-DCMAKE_C_FLAGS=-I<folder>/usr/include"` (and `-DSDL_X11_XTEST=OFF` without
  `libxtst-dev`).
- **Results** (December 18, 2026, WSL2, the windowed build with the X11 and GL dev files unpacked as above, through
  `pwsh tools/check.ps1`): `clang-linux-debug-headless` runs 3555 tests, `clang-linux-asan-headless` 3552 (ASan +
  UBSan + LeakSanitizer: no leak reported in any test process), all pass; the leak suite in long mode (1200 cycles)
  too. Skipped by design: the leak-report and heap-count tests that need the Windows debug CRT (`LeakReportTest.*`,
  `LifetimeLeakTest.ReloadsLeaveNothingBehind`), the names-without-UTF-8 tests (file names are bytes on Linux),
  `Storage.AFailedReplaceKeepsTheOldContents` (a rename replaces a locked file there), the churn's env-driven modes,
  `LuaDesignTest.FontsAreFilesSystemFontsIncluded`, `UserFileTest.WaitsForAFileHeldForAMoment`,
  `TwemojiTest.TheSystemsEmojiFontOnlyForWhatTwemojiLacks` and the `TextShapingTest.*` that draw Arabic, Hebrew or
  Devanagari (Windows' fonts and file locks), and the four
  `LinuxNotifications` tests on their own (the ctest `linux_notifications` runs them, with a D-Bus session and a
  notification server of its own); under ASan also the heap tests that read the process's memory and
  `TableTest.AListAtACollectedOnesAddressIsSorted`, which needs a freed address used again (ASan holds freed memory
  back).
  `feature_isolation.audio_formats` isn't added under ASan on Linux: with GNU ld an instrumented global stays in the
  program whether anything uses it or not (a two-line C file shows it), so miniaudio's decoder tables keep every
  decoder. **Window tests** under Xvfb (`xvfb-run ctest --preset clang-linux-debug -L gl -LE package`, Mesa's
  llvmpipe): 34 pass, among them the OpenGL smoke tests, `smoke.modes`, `smoke.rerun`, `smoke.maximized` and the UI
  test runner's `watch`, `watch_viewports` and `watch_platform`, in 86 s. Not passing there, not looked into further:
  the SDL_GPU ones (`smoke.gpu`, `smoke.vulkan`, `smoke.no_title_bar.gpu`, `smoke.lifecycle.gpu`,
  `smoke.device_lost.gpu`, `smoke.device_gone`, `GpuTextureUploadsTest.ATextureTheDeviceCantMakeFailsTheBatch`: SDL_GPU
  finds no device, though Mesa's lavapipe is installed) and `ui_tests.watch_failing` (its waits gave up after 200 frames
  before their time ran out: no vsync under llvmpipe, so frames came much faster than at 60 Hz; the runner paces them
  itself since, not run there again yet); CI's Xvfb step leaves
  these out.
- **Linux runs with address randomization**, which Windows' allocator hides more: a test that passes or fails by where
  something was allocated shows up there. Two did, fixed: a selectable `Text` that had the address of a text of a
  context that is gone dropped a long press (`RichText::startPress`), and the leak suite read the private bytes with
  glibc's free pages still resident. To tell, run the test under `setarch -R` (no randomization): if it then always
  passes or always fails, the address decides.
- **ThreadSanitizer** has no preset, but works here: `-DIMLUI_SANITIZERS=thread` with `clang-linux-debug` in a build folder
  of its own. Run so on December 29, 2026: the camera's and the recording's tests, without a report.
- **Videos** (`*DecoderTest.*`) need FFmpeg's libraries at run time and are skipped without. No root is needed for them
  either: `apt-get download` `libavformat62`, `libavcodec62` and what they depend on (`apt-get install -s` lists it),
  `dpkg -x` each into a folder, and run the tests with `LD_LIBRARY_PATH` naming its `usr/lib/x86_64-linux-gnu` and in
  that `blas`, `lapack` and `pulseaudio`. Another version is a small build from ffmpeg.org's sources (two minutes):
  `./configure --prefix=<folder> --enable-shared --disable-programs --disable-doc --disable-autodetect
  --disable-everything --enable-decoder=h264,aac --enable-parser=h264,aac --enable-demuxer=mov
  --enable-protocol=file,http,tcp`, `make install`, `LD_LIBRARY_PATH=<folder>/lib`. Run so on December 25, 2026 with
  FFmpeg 4.4, 5.1, 6.1, 7.1, 8.1 and 9.1 and Ubuntu's 8.0 (the only one of them with HEVC and AV1, for the HDR clips), and with Ubuntu 24.04's 6.1, which CI installs, under
  ASan too.
- **Decoding videos on the GPU** (`LinuxGpuTest.*`) is tested with a made-up device on every machine with FFmpeg, and by
  `LinuxGpuTest.RealGpu` with what the machine has: each clip as in software, picture by picture, and which way was
  taken is printed. On a Linux desktop (`vainfo` lists what its driver decodes):

  ```sh
  T=<build>/bin/imlui_feature_video_tests
  IMLUI_TEST_GPU=vaapi $T --gtest_filter=LinuxGpuTest.RealGpu   # fails when H.264 isn't decoded by VA-API; or =cuda
  IMLUI_TEST_GPU_CLIPS=<folder> $T --gtest_filter=LinuxGpuTest.RealGpu   # short videos of your own too
  IMLUI_TEST_GPU_CLIPS=<folder> <build>/bin/imlui_video_shader_tests --gtest_filter='*Files*'   # and by the shader
  LIBVA_DRIVER_NAME=none CUDA_VISIBLE_DEVICES= $T --gtest_filter='LinuxGpuTest.RealGpu:DecoderTest.*'   # software
  ```

  **In WSL2** both can run on the PC's GPU: NVIDIA's needs nothing but `/usr/lib/wsl/lib`; VA-API goes through Mesa's
  driver over Direct3D 12 (`mesa-va-drivers`, `libva2`), with `GALLIUM_DRIVER=d3d12 LIBVA_DRIVER_NAME=d3d12`, on a
  device the user may open: `IMLUI_TEST_GPU_NODE=/dev/dri/card0` for one who is in the group `video` and not in
  `render`. `MESA_D3D12_DEFAULT_ADAPTER_NAME=AMD` picks one of two GPUs. With
  `GALLIUM_DRIVER=d3d12` OpenGL draws on that GPU too, so `imlui_video_shader_tests` runs on it. The test clips are smaller than what some
  GPUs take in HEVC, VP9 and AV1. FFmpeg's small builds have it with `--enable-vaapi --enable-libdrm --enable-ffnvcodec
  --enable-nvdec --enable-cuda --enable-hwaccel=h264_vaapi,h264_nvdec` and the headers of `libva-dev`, `libdrm-dev` and
  `libffmpeg-nvenc-dev`, unpacked (4.4 and 5.1 with `--disable-inline-asm`, for a new assembler). Run so on December 26,
  2026, by NVIDIA's decoder and by VA-API, with FFmpeg 4.4, 5.1, 6.1, 7.1, 8.0 and 9.0 and Ubuntu's 8.0; a build without
  a software decoder for AV1 fails `DecoderTest.ShowsHdrOnAnyScreen` where the GPU doesn't take its small clips.
- **Recording** (`*EncoderTest.*` of `imlui_feature_recording_tests`) needs an FFmpeg with an H.264 encoder and is skipped
  without. Ubuntu's has all but OpenH264's; a small build of one's own has them with `--enable-gpl --enable-libx264
  --enable-libopenh264 --enable-vaapi --enable-libdrm --enable-ffnvcodec --enable-nvenc --enable-cuda
  --enable-muxer=mp4 --enable-encoder=aac,libx264,libopenh264,h264_nvenc,h264_vaapi` next to the decoder's options (4.4 and
  5.1 with the headers of NVIDIA's SDK 11). The log names the encoder that was taken. In WSL2 NVIDIA's works as it is, and VA-API
  with the environment above, `CUDA_VISIBLE_DEVICES=` keeping NVIDIA's out; `LIBVA_DRIVER_NAME=none
  CUDA_VISIBLE_DEVICES=` leaves software. WSL's Direct3D crashes a thread that used VA-API and ends after the driver was
  unloaded, as a recording's does: with `IMLUI_TEST_GPU_NODE` the test program holds the device open. Run so on
  December 29, 2026, with FFmpeg 4.4, 5.1, 6.1, 7.1 and 9.0 and Ubuntu's 8.0, OpenH264 with 4.4 to 9.0.
- **Package tests** (not in the check): `package.install`, `package.licenses`,
  `package.find_package` and `package.fetchcontent_find` pass (the consumer gets the parent's `CMAKE_CXX_FLAGS` and
  linker flags, so the same `-stdlib=libc++`); `package.subdirectory` and `package.fetchcontent` configure SDL afresh
  in the consumer, which doesn't get the unpacked X11 headers' prefix, so they pass only with the X11 dev packages
  installed on the system (not run again since the CI job came).
- `libunwind: __unw_add_dynamic_fde: bad fde` on stderr with Mesa's llvmpipe: the LLVM archive's libc++abi uses LLVM's
  libunwind, whose `__register_frame` takes one FDE where llvmpipe's JIT passes a whole `.eh_frame` (as libgcc's
  takes). Harmless here.
- clang 22.1.7 crashed once (exit 139) compiling `tests/ui_app/main.cpp` in a parallel build; the same build run again
  passed. Not reproduced.
- **The Itanium ABI shows what the MSVC ABI hides.** Two things that worked on Windows failed on Linux:
  - A type in an anonymous namespace is mangled `(anonymous namespace)::Name` whatever its module, where the MSVC ABI
    gives each translation unit's anonymous namespace a name of its own. When a module imports another (directly or
    not) and both instantiate a template with a file-local type of the same name (`std::map<std::string, Entry>` in
    both `imlui.theme.font_library` and `imlui.skin.registry`), clang emits two definitions with one mangled name
    ("definition with same mangled name"). Give such a type a name of its own (`SkinEntry`): the
    [code style](../CODE_STYLE.md#interface-first-implementation-in-the-private-module-fragment) asks it of every name
    in a module's anonymous namespace, for a clash that comes on Windows and Linux in a file that imports two modules
    through full BMIs ([the repro](../tools/repro/anon-namespace-mangling/README.md)).
  - Function arguments are evaluated in no set order: right to left on Windows, left to right on Linux.
    `f(std::move(p), use(*p))` worked on Windows only. Take what needs `p` into a local first.

## Testing

- Tests live in `tests/` and are ordinary (non-module) `.cpp` files. They `#include <gtest/gtest.h>`, and
  `import` the modules they test (and `import std;`, after the include). The only other includes are the OS headers
  the leak tests read the heap through, on Windows: `crtdbg.h` (`leak_churn_test.cpp`, `lifetime_leak_test.cpp`: the
  debug CRT's live bytes) and `windows.h` with `dbghelp.h` (`leak_churn_test.cpp`: the call stacks of
  `IMLUI_LEAK_TRACE`), and `window_icon_test.cpp` reads the process's GDI and USER objects and a window's icon back
  through `windows.h`, `window_fullscreen_test.cpp` a window's rect and styles. Run them with `ctest --preset clang-debug` (and `ctest --preset clang-asan`).
- The test-only modules (`tests/support/*.cppm`, `imlui.test.*`) are one static library, `imlui_test_support`, which
  `imlui_tests`, `imlui_bench` and the `churn` fuzz target link: built once.
- **Skins in the tests.** Every test program names its skins, as every program that links imlui must: `imlui_tests`,
  the smoke host, the benchmark, the `churn` fuzz target and the UI test apps name `material fluent`, every skin and
  icon pack imlui ships, Material first and so the default design ([Add-on skins](architecture.md#add-on-skins)): the
  Fluent tests and the leak suite's design churn always have `"fluent"`. The skin test kit's program,
  `imlui_skin_tests`, names `material fluent flat` ([The skin test kit](#the-skin-test-kit)).
  `linked_skins_test.cpp` checks that list, the default design, Fluent's registration and files and `ui.designs()`. One more executable, `imlui_material_only_tests`
  (`tests/material_only/material_only_test.cpp`, `imlui_set_skins(... material)`), checks a program that links
  Material only: no `"fluent"` design, the unknown-design error listing `'material'` alone, no Selawik, Noto Sans or Fluent
  icons in its files, every control icon from the pack `material`. A third, `imlui_fluent_only_tests`
  (`tests/fluent_only/fluent_only_test.cpp`, `imlui_set_skins(... fluent)`), checks a program that links Fluent's skin
  and pack only: Fluent the one design and the default (a theme with no `design` draws Fluent), `"material"` an
  unknown design, no Material Icons in its files or in `defaultConfig()`'s, every control icon from Fluent's glyphs, a
  name only Material has drawn as a placeholder. A fourth, `imlui_no_skins_tests` (`tests/no_skins/no_skins_test.cpp`,
  `imlui_set_skins(... none)`), checks a program that draws no UI: empty linked lists, no skin or design registered,
  scripts that run, and a frame, a theme, `skin()` and `Engine::run()` giving the "built with SKINS none" error.
  `ctest` runs all four. `icon_packs_test.cpp` checks the resolution order, qualified names, a skin switch and the
  placeholder and its warning. The CMake side of the choice is checked at configure time by `tests/cmake_skins/`: a
  stand-in project that includes imlui's CMake helpers with INTERFACE targets for imlui, `imlui::testing` and two
  skins and three packs, configured once per case (`cmake_skins.<case>`, label `cmake`, a few seconds each) by
  `run.cmake`: `imlui_add_ui_tests`' `APP` (an app chosen before the call; one made later in another directory with
  `imlui_add_app`; a chain of two `APP`s; imported stand-ins seen only in a subdirectory, as an installed imlui found
  there), `SKINS none`, and each of their configure errors, matched by text.
- **Optional features in the tests.** Each feature is tested alone and its absence is
  tested too ([Optional features](architecture.md#optional-features)):
  - **Each feature alone.** `imlui_add_feature_tests(<target> FEATURE <name> SOURCES ... [SKINS ...] [LINKS ...]
    [REQUIRE_OWN])` (`cmake/ImluiFeatureTests.cmake`) makes a GoogleTest program that links the feature and nothing
    else optional (label `feature`): `imlui_feature_notifications_tests` (`tests/features/notifications/`),
    `imlui_feature_charts_tests` (`tests/features/charts/`: Plot, the looks found per skin, along a base chain, the
    neutral one, an app's registered look, the charts' tokens), `imlui_feature_audio_tests` (`tests/features/audio/`:
    decoder round trips on tiny files in `data/`, the mixer on an offline device, a real device on miniaudio's null
    backend, and the Lua functions), `imlui_feature_filedialogs_tests`, `imlui_feature_markdown_tests`,
    `imlui_feature_calendar_tests` and `imlui_feature_colorpicker_tests` (`tests/features/calendar/`,
    `tests/features/colorpicker/`: the elements, the looks found per skin, the neutral look's calendar, popups and field
    drawn under both skins at their sizes), `imlui_feature_table_tests` (`tests/features/table/`: Table's columns,
    sorting, selection and scrolling, TreeNode, the table looks and their chrome) and `imlui_feature_docking_tests`
    (`tests/features/docking/`: DockSpace's layouts, saved layouts and persistence, Windows docking through the
    feature, the dock look's pass, the dock looks), `imlui_feature_video_tests` (`tests/features/video/`: the color
    conversion against the standards' formulas, the frame queue with a producer's thread, the presenter's frames on a
    simulated clock, the player and the `Video` element with a made-up video (`fake_video.cppm`: pictures whose
    brightness is their number, sound whose samples are their time) and the audio feature offline, so nothing is heard;
    imlui's own decoder of sound; subtitles, whole, cut short anywhere and with 20,000 random changes; pictures taken; the platform's decoder on clips of a few KB, HDR and a cut among them, how they were made in `data/README.md`, skipped where the system
    has no decoder for one, on Linux without FFmpeg ([with one that isn't installed](#building-on-linux)); on Windows
    all of those on the GPU and in software, and `GpuDecoder.*`: the same pictures from both, and the fallback, with devices
    that aren't there, aren't a GPU or are lost on the way (`gpu_device.cppm`), skipped without a GPU that decodes H.264; where an Android codec's buffer has its picture, on every machine),
    `imlui_feature_camera_tests` (`tests/features/camera/`: which format a wish takes, each raw layout and Motion JPEG to
    its colors, what a phone says of its cameras and how its planes lie, a system that calls back too late (on every machine), SDL's driver with a made-up device below it (`made_up_device.c`) in every format it lists, and the
    `Camera` element and `cameras()` with made-up cameras (`imlui.testing.fake_camera`, and what apps get of them, `MadeUpCameras`) behind the real threads:
    busy, unplugged, stalled, refused, turned, their photos; [no real one](#a-real-camera)),
    `imlui_feature_microphone_tests` (`tests/features/microphone/`: the `Microphone` element and `microphones()` with
    made-up microphones (`imlui.testing.fake_microphone`, `MadeUpMicrophones`), the sound a recorder gets, whole and with its times, the clock, and
    miniaudio's null device; [no real one](#a-real-microphone)) and `imlui_feature_recording_tests`
    (`tests/features/recording/`: the recorder's clock, silence and ends with an encoder that notes what it gets
    (`recorder_fakes.cppm`), the system's own encoder, whose files the video feature's decoder reads again: length, colors,
    tone, a click seen and heard, the turn, and what is left when it breaks on the way (`PlatformEncoderOptions::breaksAt`: its types taken away on
    Windows, stopped on Android, an error in its place on Linux); on the GPU and in software, skipped where there is none; on Linux what its FFmpeg may do (`linux_encoder_test.cpp`); and that sound asks
    for the `microphone` feature; and `RecordingTrouble`, with which an app's tests have a recording fail). `imlui_recording_sound_tests` has `Camera:record()` in scripts, in a program with
    `recording` and `microphone`, both made up. `imlui_feature_gallery_tests` (`tests/features/gallery/`:
    `saveToGallery()` into a folder of the test's own by `IMLUI_GALLERY_DIR`; the user's own folders are only asked
    for, never written to). A feature
    declared with `CONTROLS` also gets `<target>_skins`, the skin test kit with the feature, so its controls run under
    every linked skin ([The skin test kit](#the-skin-test-kit)); `REQUIRE_OWN` makes its FeatureLooks check fail for a
    skin without a look of its own (the charts', the calendar's, the color picker's, the table's, the docking's and the
    key hints' Material and Fluent). `tests/CMakeLists.txt` fails the configure when one of imlui's features has no test
    program or is missing from `imlui_tests`' `FEATURES` (which links them all, so the other tests see a full program).
  - **No feature.** `imlui_core_only_tests` (`tests/core_only/core_only_test.cpp`) links none: empty
    `linkedFeatures()` and `linkedLooks()`, `features()` empty, no feature functions in `imlui.native` and no feature
    files, no `Plot`, `DatePicker`, `Calendar`, `TimePicker`, `ColorPicker`, `Table`, `TreeNode`, `DockSpace`,
    `KeyHints`, `Video`, `Camera` or `Microphone` type
    (but `dateLocale()` works), a `Window` with `dock` floating, each known feature's Lua name raising the "isn't
    linked in this program" error at the
    caller's line, naming the feature and the `FEATURES` line to add, and a theme setting `charts.lineWidth` applied
    with that token ignored.
  - **Imports.** `FeatureIsolation` (in `imlui_tests`, `tests/feature_isolation_test.cpp`) reads every source under
    `src/` and fails when a file outside `src/imlui/features/<name>/` imports `imlui.features.<name>...`
    (`imlui.features.linked` is the core's).
  - **Symbols.** The core-only program and the feature tests are linked with a map (`tests/link_maps/<target>.map` in
    the build folder), and `feature_isolation.link_map.<feature>` (`tests/link_map_check.cmake`; `notifications`,
    `charts`, `audio`, `filedialogs`, `markdown`, `calendar`, `colorpicker`, `table`, `docking`, `keyhints`,
    `twemoji`, `textshaping`, `video`, `camera`, `microphone`, `recording`, `gallery`; for the camera also SDL's camera drivers, for audio miniaudio and SDL's audio, for twemoji its files' module, which holds the font) fails when the feature's namespace appears in the core-only map, and when it doesn't
    appear in its own test program's map (so the check can't pass by matching nothing). `feature_isolation.camera_without_recording`
    looks the same way for the recording feature's in the camera's test program. The calendar's namespace is
    the core date model's (`imlui::calendar`), so its patterns are its classes' (`CalendarLook`, `DatePicker`) as each
    ABI spells them.
- **Links in tests.** Tests of links (a folder linked in, a link to nothing, a link that leaves the base folder) make
  them with `test::TempDir::linkFolder`: a symbolic link to a folder, or on Windows without the privilege for one a
  directory junction, which needs none, so they run everywhere. A test that needs a symbolic link to a *file*
  (`ResourceManifest.IncludedFileLinksCantLeaveTheBaseFolder`, `SourceFiles.ScannedLinkedFilesKeepTheirOwnName`) is
  skipped on Windows without that privilege ("A required privilege is not held by the client"): turn on **Developer
  Mode** (Settings, System, For developers), or run as an administrator, to run them too.
- Good candidates are the pure modules: `imlui.color*` (hex parsing, OKLCH round trips), `imlui.theme.scheme`
  (role lookup, generation), `imlui.theme.color_spec` (`resolveColor`), and `imlui.lua.*` against a bare `lua::State`
  (prop resolution, `bind` write-back, `themeFromTable`).
- `element_reference_test.cpp` keeps the element reference honest: it registers the built-ins and checks
  `docs/elements.md` and the element classes' doc comments (read from the source tree through the
  `IMLUI_DOCS_DIR` and `IMLUI_ELEMENTS_DIR` compile definitions) against the declared members (see
  [Writing a built-in element](#writing-a-built-in-element)).
- `docs_links_test.cpp` keeps the markdown working: in `README.md`, `CODE_STYLE.md` and `docs/*.md`, every relative
  link names a file that exists and its `#anchor` a heading of the target (GitHub's slug rules), and no table row
  directly follows a paragraph line (it would render as text, not as part of the table above).
- `lua_wrapper_test.cpp` covers the Lua wrapper and the error boundary: a Lua error runs the destructors of the C++
  frames it unwinds (also across Lua frames), a `std::bad_alloc` under a protected call is a memory error,
  `catchCxx` converts C++ exceptions and passes Lua errors, `StackGuard` keeps an error's value on top.
- `types_test.cpp` covers the C++ type system without a window. It installs a `TypeRegistry` into a Lua state
  that runs `src/resources/imlui.lua` with a stub `imlui.native`, then checks conversion, sync, `nil` defaults,
  `notify`/`emit`, `__gc` lifetime, singletons (also `shared_ptr` ones), `overload` and reinstalling into a new
  state.
- `resources_test.cpp` covers the resource system: name normalization and resolving (`..` can't leave a prefix, OS
  paths are rejected), `DirectoryMount` (read, exists, list, modified, the read cache and the data it releases, a `ResourceSelection`
  serving only the manifest's files and new files matching a pattern, a listed manifest served, the previous bytes
  served while a changed file is locked (`test::FileLock`, `imlui.test.file_lock`: a handle without sharing on
  Windows, no permissions elsewhere) and its own time reported once it opens again, before a read, a locked file not
  served from a lower mount, no exceptions for names that aren't UTF-8, files whose names have no UTF-8 form left out, links to folders listed and walked
  but not one leading back up (to the folder itself or a parent, or two links leading to each other), a selection
  serving through links only what the build embeds (`resource_manifest_test.cpp` checks the two against each other), a selection listed recursively in one walk), mount stacking and mount points in
  `Resources` (`listRecursive` of a folder with or without its trailing slash), and the Lua side through the harness: `require "imlui"` and components through the
  searchers, chunk names in errors, and `ui.resource.*` resolving against the calling script. It uses two support
  modules: `test::TempDir` (`imlui.test.temp_dir`, a temporary folder removed afterwards, with `write`, `touch` and
  `linkFolder`: a symbolic link to a folder, or on Windows without the privilege for one a directory junction)
  and `test::MemoryMount` (`imlui.test.memory_mount`, an immutable in-memory mount, like an embedded one).
- `resources_packed_test.cpp` covers the packed mounts: the compression rule, `EmbeddedMount` (stored and
  compressed files, zero-copy reads, decompression on first read, decompressed files kept within a budget and
  decompressed again once let go, concurrent reads, bad paths, corrupt data),
  `.pak` archives written by the `imlui_pack` code (`tools::packFiles`) and read by `PakMount` (every truncation,
  a bad magic or version, an escaping path, a mount point that isn't a folder name, a path over the length or segment
  limit (a 1 MiB `a/a/a/...` path rejected at once) and corrupt compressed data are rejected cleanly; `PakMount::open` checks the header before reading a large junk file and never throws; an archive built by
  `imlui_add_pak` in `tests/CMakeLists.txt` from the smoke app, `tests/data/smoke_pak.lua`, opens), the override order embedded < `.pak` < directory, the library's
  embedded files and their packages against the sources, `defaultConfig` (release-style from embedded data alone;
  `.pak` archives in name order (the extension in any case; one at a skipped prefix read no further than its header,
  `PakMount::readMountPoint`) under the `app/` and `imlui/` override folders next to the executable; a package's
  dev source folder on top, serving only its selection, skipped with `IMLUI_DEV_PATHS=0` or when missing; the real
  executable path from `imlui.platform.process`; arguments starting with `-` never taken for a script; a script argument replacing every
  `app:/` mount, relative paths falling back to the executable's folder; a package without files mounting its source
  folder even with `IMLUI_DEV_PATHS=0`, and nothing but a logged error when that folder is missing), and the harness
  on the library's packages (`Options::embedded`: embedded data, or the source folders in a build that doesn't embed). `test::ScopedEnv` (`imlui.test.scoped_env`) sets an environment variable for one test. The tests link `imlui_pack_lib` for the writer.
- `lua_definitions_test.cpp` covers the [Lua definitions](extending.md#editor-support-lua-definitions): the LuaLS type
  of every built-in `LuaConvert` (and of one without the hook), named structs and enums declared once, a golden
  `types.lua` of a small registry (struct, enums, map, pair, variant, `Future`, `LuaFunction`, typed and untyped
  signals, parameter names, a default property, a singleton, a type name that isn't a Lua name, `connect`'s overload
  per signal), that the built-ins' `types.lua` and `src/resources/definitions/imlui.lua` compile as Lua, that every
  built-in signal is typed and every built-in method parameter named (no `...: any`, no `argN`), that the hand-written file defines every `ui`
  member the prelude has (and nothing else), that its `imlui.native` class declares every `native.X` the prelude
  uses and exactly the members of the real `imlui.native`, `writeLuaDefinitions` (unchanged files aren't rewritten,
  `plugin.lua` only with a plugin text) and the
  `--lua-defs` / `IMLUI_LUA_DEFS` options of `defaultConfig`. The ctest `lua_definitions.imlui_smoke_host`
  (`tests/lua_definitions_run.cmake`) runs the test host alone with both and checks the files (it opens no window,
  so it isn't labelled `gl`), with `IMLUI_SMOKE_SETUP_WORK=1` (a background task, a post, and a post holding
  the last copy of a promise, queued while the host sets up, as a singleton's first scan is): a `[leak report]` at exit fails it, so such a run must end that work as
  `Engine::run()` does at the end of a run. The `lua_check` target checks the written files with lua-language-server (see
  [clang-tidy and clice](#clang-tidy-and-clice)).
- `lua_id_plugin_test.cpp` covers the editor plugin (`src/resources/definitions/plugin.lua`) in a plain Lua state,
  loaded the way lua-language-server loads it: it declares app-level ids typed by their constructor (`ui.Name` too, a
  component instance's root, inside top-level blocks, each id once); skips the ids of `component(...)`, `delegate`
  functions and functions with an `ids` parameter, and what isn't an element id (comments, strings, long strings,
  plain and nested tables, method calls, built or escaped ids, non-names, keywords, Lua globals, names the definitions
  declare, assignments in handlers, `==`); puts the declarations before the chunk's final `return` or at the end; and
  the text it hands the server compiles.
- `language_test.cpp` covers the translations (`tr()`, the plural rules, which file a language takes, wrong files, a
  change of the language, imlui's own texts), `translation_scan_test.cpp` the check of what they lack, and that the file
  picker's texts are among imlui's own.
- `app_overlay_test.cpp` covers what imlui's own dialogs need over an app: `__overApp`, `__onKey` and the app's
  Shortcuts quiet under it. The [terminal's file picker](terminal.md#file-dialogs), which uses them, has its UI tests in
  `tests/terminal/picker/`, on temp folders of real files.
- `host_settings_test.cpp` covers `HostSettings`, the reload transaction `Engine::reloadNow` runs every load
  through (the Engine itself needs a window and has no unit tests): a load that
  fails puts back the title, zoom, window size, culling, date locale and theme it set.
- `saved_state_test.cpp` covers `savedState`: the defaults without a file, a hand-written file, values of another
  type, keys the defaults lack, a malformed file set aside, the save after the delay on the simulated clock, quit,
  the background and a hot reload (fresh or not), nothing written without a change, a failed write tried again, and
  the literals it writes read back. `window_memory_test.cpp` covers `ApplicationWindow { persist }`'s file and saves
  (`imlui.app.window_memory`): which saved sizes make sense, the zoom clamped, a save only after the window settled or
  at quit, none without a change. The Engine's part (the saved size applied before the window shows, the file left
  alone when nothing changed) is `smoke.persist` (label `gl`).
- `renderer_info_test.cpp` covers `native.renderer()` / `renderer()` over a `NativeHooks::renderer` that stands in
  for the window: desktop OpenGL, OpenGL ES after Vulkan fell back, SDL_GPU by its driver's name (also one imlui has no
  name for), the absent `version`/`device`, and `nil` without a hook, before the window opens and in the harness. The
  backends' `info()` need a window: the smoke app logs `renderer()` in its `onQuit`, and each `smoke.*` test
  (`smoke_run.cmake`, label `gl`) checks that it names the renderer asked for, without a fallback.
- `window_icon_test.cpp` (Windows, label `gl`: it opens a hidden window with OpenGL) changes the window's icon 200 times
  and fails when the process's GDI or USER objects grow (`GetGuiResources`); then the icon's size, colors and alpha, an
  unchanged icon kept, and the icon freed with its window.
- `window_fullscreen_test.cpp` (Windows, label `gl`) opens windows with OpenGL and with Direct3D 12 (skipped without
  it), with and without the title bar, that never take the focus (`Window::Config::activate`, as `--screenshot`'s) and
  turns fullscreen on and off: exactly the display's rect without a frame, then the old bounds, style and maximized
  state back, also when it was minimized, resized or maximized meanwhile.
- `window_vsync_test.cpp` (label `gl`: it opens a window with SDL_GPU) counts the event polls that paused vsync
  (`Window::vsyncPauses()`): none while the window is hidden and shown four times (each show renders one frame from
  inside the poll), one for a live resize of four steps inside one poll (on Windows, `imlui.test.window_events`'
  `resizeInNextPoll()` resizes from SDL's message hook), all four steps rendered, and none for a single step.
- `stream_texture_test.cpp` covers `StreamTexture`: frames of a color and of a pattern in the rasterizer's output, the
  buffers handed back, one upload a frame, a size change, the release (its frames counted, with the stream or its context
  gone), a lost device and the frames it refuses.
- `features/video/shader_test.cpp` (`imlui_video_shader_tests`, label `gl`) draws a video's planes through the shader on
  OpenGL, Vulkan and Direct3D 12 and compares the window's pixels with the CPU's conversion: every layout, depth, matrix
  and transfer, odd sizes, the clips of `data/` by the system's decoder, on the GPU and in software, a player's picture
  and its `capture()`; then a clip rect, a popup, a torn-off window, a lost device. A
  renderer that doesn't start is skipped. The windows are hidden, but Vulkan's (it has no picture for a hidden one),
  which doesn't take the focus. No Android build runs it by itself: linked into an app's `main` with the clips on the device it does (aside from
  its torn-off window, which Android hasn't, and the 10-bit H.264 and HEVC clips, which the emulator's decoders break off at). `features/video/planes_test.cpp` has the fallback, without a GPU (`fake_shader.cppm`), and the half floats.
- `gpu_texture_uploads_test.cpp` (label `gl`: it makes an SDL_GPU device without a window, through
  `imlui.test.gpu_device`, and skips without one) checks `GpuTextureUploader`, the SDL_GPU renderer's batched texture
  uploads: a few new textures in one submission from a staging buffer their size, 331 new 96 x 96 ones in as many
  submissions as the 1 MiB buffer takes, a texture larger than it in bands of rows, odd sizes, partial updates by
  `Updates` and by `UpdateRect`, `WantDestroy` only after an unused frame, a 1920 x 1080 texture updated in one submission each
  time and its buffer released with it, large updates sharing a submission, their buffer's bound, and a texture the device can't make failing
  the batch, each texture's pixels read back from the GPU. `GpuTextureUploadsGrowthTest` has new images in frames in a row, on Vulkan and Direct3D 12, while the
  staging buffer grows. `GpuTextureUploadsWindowTest` draws 331 new images in a frame of a hidden window on SDL_GPU with the GPU kept
  busy, lets them go, and prints the private bytes before, with them and after (what SDL and the driver keep);
  it also plays 1920 x 1080 frames through a `StreamTexture` four times and prints the same.
- `drawing_snapshot_test.cpp` compares screenshots of drawing that ImGui's `ImDrawList` placement decides (the Fluent
  caption buttons at rest, the close button hovered, the restore glyph with its button hovered, the Fluent check
  mark, and a Canvas scene of the painter's gradients, glow, paths, concave polygon and curves, each at DPI scale 1
  and 2) with golden PNGs in `tests/data/snapshots/drawing_snapshot_test/`, through the UI
  tests' CPU rasterizer and `imlui.testing.snapshots` ([Screenshots](ui-tests.md#screenshots)). No pixel may differ by
  more than 8/255, so a glyph's end moving by half a pixel after an ImGui update fails it. A mismatch writes the image
  taken and a diff under `imlui_tests-snapshots/` in the working folder; `IMLUI_UPDATE_SNAPSHOTS=1` writes the golden
  images instead (look at them before committing).
- The date and time pickers: `calendar_test.cpp` covers the calendar's logic (ISO strings, leap years, the years 1 and
  9999, every month's grid, what is read from a typed text and that a written date reads back, every day of a year in several languages, the locale's layers);
  `date_time_snapshot_test.cpp` compares both designs, light and dark, on a desktop and on a 360dp phone, with golden
  PNGs, and checks that the popups' parts stay in small, zoomed and turned windows, the safe area and above the
  keyboard, and that a theme change under an open popup works; `picker_reload_test.cpp` reloads the script with a popup
  open; `picker_pointer_test.cpp` has the pickers next to drag and drop, a swiped scroll view, and copy and paste. What a user does (mouse, touch, keys, typing, limits, locales, midnight) is in the UI tests
  (`tests/ui_app/tests/pickers_test.lua`).
- `text_size_test.cpp` covers the em size of text: advances and cap heights as ImGui bakes them against the font files'
  units (both designs, several DPI scales, a merged fallback and its baseline), fonts without a usable em, a collection,
  the longest glyph `checkFont` allows in the atlas at 512 pixels, accents and descenders drawn whole in inputs, in a
  `Text` with a width and at a scroll area's edges, and a `TextArea`'s line height.
- `log_test.cpp` covers `log::addFileSink`: a log file whose name is outside the ANSI code page, and a file that
  can't be opened reported as `false` without an exception.
- `resource_manifest_test.cpp` covers resource manifests (`imlui.tools.resource_manifest`): glob patterns (their corners, and pathological ones
  matched quickly), one group
  and a list of groups, include/exclude, the manifest never matching itself, new files found on the next parse (and
  the file listing changing), the compression override, errors (missing prefix, missing file, paths leaving the
  base folder, a listed file or an `include` folder spelled differently on disk or by a name that isn't an entry's
  own (Win32's trailing `.` or space, 8.3 short names), the sandbox and its instruction and memory limits, strings
  that aren't UTF-8, bad shapes; `evaluateManifest` and `resolveManifest` on their own), the scan and `collectFiles` past entries
that can't be queried, linked files named by their own path, a dev folder mount with a group's selection serving exactly the group's files through links to folders, `replaceFile` (concurrent writers, a reader holding the file open), the encoding cache (the same result as
  encoding, past damaged entries, and `imlui_rc` reruns writing the same blob), `manifestDependencies` and the dependency file format, merging groups into
  one `.pak` (`tools::mergeGroups`), and end to end: generated modules match their manifest. The library's packages
  hold exactly what `src/resources/resources.lua` lists (and not the manifest itself, which sits in the folder it
  embeds), or, not embedded, name its groups' folders; `imlui.embedded.smoke_embedded` (forced `EMBED ON`) is
  checked the embedded way and `imlui.embedded.smoke_sources` (forced `EMBED OFF`, dev builds) the other way, with
  its `mount()` mounting the folders.
- **Fuzz corpus replays** (`fuzz.pak`, `fuzz.font`, `fuzz.manifest`, `fuzz.names`, `fuzz.markdown`, `fuzz.image`, `fuzz.churn`, label `fuzz`): every fuzz
  target's seed corpus, crash regressions included, run once through the target in every build. See
  [Fuzzing](#fuzzing).
- **Smoke test** (`smoke.imlui_smoke_host`, `tests/smoke_run.cmake`) runs the test app host like a shipped release.
  `imlui_smoke_host` (`tests/smoke_host/main.cpp`, built only with the tests) embeds the smoke app
  (`tests/data/smoke_app/`: `main.lua`, a `Tile.lua` component, a `widgets/Label.lua` component in a nested folder,
  `data/notes.txt` and the manifest itself listed in `files`, and a test image from a second manifest group at
  `app:/images/`; always embedded, `EMBED ON`) and registers a layout probe as `Probe`. The executable is copied alone (plus the DLLs next to it, such as the ASan runtime) into an
  empty folder under `build/<preset>/tests/smoke/` and started with `IMLUI_DEV_PATHS=0` and
  `IMLUI_EXIT_AFTER_FRAMES=5`. It must exit with 0, log that its entry script came from its embedded data, and log
  no error. In a build that doesn't embed the library (`IMLUI_EMBED_RESOURCES=OFF`), `imlui:/` comes from the
  library's source folders, which `IMLUI_DEV_PATHS=0` doesn't skip as they're its only copy. It opens a window, so it needs a desktop session.
  Without `IMLUI_RENDERER` the window opens with `auto`, so it must log the platform's default: `renderer: SDL_GPU
  direct3d12` on Windows, `renderer: OpenGL 3.3` elsewhere.
  `smoke.opengl`, `smoke.gpu`, `smoke.direct3d12` (Windows) and `smoke.vulkan` (not on Apple platforms) run it the
  same way with `IMLUI_RENDERER` set (the `RENDERER` option of `imlui_add_smoke_test`) and also fail unless the window
  logged that renderer (`renderer: OpenGL 3.3`, `renderer: SDL_GPU <driver>`, `renderer: SDL_GPU direct3d12`,
  `renderer: SDL_GPU vulkan`): an SDL_GPU one fails on a machine whose GPU SDL_GPU can't drive with that driver (no
  Vulkan driver, say), where the window falls back to OpenGL. `smoke.rerun` sets `IMLUI_SMOKE_RUNS=2` (the `RUNS` option): the host calls `Engine::run()` twice on one
  `Engine`, and fails unless the second run renders the app too. `smoke.timer_quit` sets `IMLUI_SMOKE_TIMER_QUIT=1`
  (the `TIMER_QUIT` option), no frame limit and two runs: the host calls `Engine::requestQuit()` from a C++ timer while
  the app idles, and each run must end within three seconds of it, without any input.
  `smoke.lifecycle.opengl` and `smoke.lifecycle.gpu`
  set `IMLUI_SMOKE_LIFECYCLE=1` (the `LIFECYCLE` option): the smoke app sends itself to the background on its second
  frame while it asks for a frame on every one, gets a low-memory warning there and comes back 300 ms later, all
  through SDL's event watch as on a phone (`native.injectLifecycle`), and the run fails unless no frame was rendered
  in the background, the memory was trimmed and a frame followed the foreground. `smoke.minimized` sets
  `IMLUI_SMOKE_MINIMIZED=1` (the `MINIMIZED` option) and no frame limit: the smoke app minimizes its window on its
  third frame while it asks for a frame on every one, counts for a second how often its root's `title` binding is
  read (every laid-out frame reads it), restores the window from a timer and closes it; the run fails unless no frame
  was laid out while minimized, the timers and `onFrame` still ran, and frames followed the restore.
  `smoke.device_*` lose the graphics
  device while the app draws, with an image and a secondary window (`IMLUI_SMOKE_DEVICE_LOSS`, the `DEVICE_LOSS` option; see
  [Renderers](architecture.md#renderers)): `device_lost.*` simulate it, `device_removed` (Windows) removes the Direct3D 12
  device for real, and the app must go on with its image; `device_gone` never gets it back and must quit with an error.
  `window_recovery_test.cpp` has which renderer starts again when SDL says that the context was made again, and what the window keeps over such a loss (simulated on a hidden `platform::Window`, SDL's
  events pushed by `imlui.test.window_events`).
  An app can reuse
  `tests/smoke_run.cmake` for its own
  executable (`cmake -DEXE=... -DWORK=... -DEXPECT=... -P vendor/imlui/tests/smoke_run.cmake`).
- **`android.constants`** (`tests/android_constants.cmake`, every platform, no window) checks the numbers the C++
  side and `ImluiActivity`'s Java must agree on and no compiler compares: today the system bars' message,
  `platform::Window::androidSystemBarsCommand` and `ImluiActivity.COMMAND_SYSTEM_BARS`.
- **`linux_notifications`** (`tests/linux_notifications_run.py`, Linux with `dbus-run-session` and Python's `dbus` and `gi`
  modules; no window) runs `imlui_tests`' `LinuxNotifications.*`, skipped otherwise, with a notification server on a
  D-Bus session of their own and checks what it gets.
- **`web.library`** (`tests/web_library_test.mjs`, where CMake finds a `node`; no window) runs the functions of
  `web/imlui.lib.js` in Node.js with the browser's parts faked: the storage's database connection closed under the page, and
  the WebGL context lost and restored. What needs a real browser is in the [browser tests](#browser-tests).
- **`web.server`** (`tests/web/serve_test.mjs`, where CMake finds a `node`; no browser): the types the browser tests' server
  gives a page's files.
- **Dev/shipped parity test** (`smoke.modes`, `tests/smoke_modes.cmake`) runs the same host three ways, each copied
  alone into its own folder under `build/<preset>/tests/smoke/smoke.modes/`, and fails unless all three see the same
  thing: `dev` with the build's defaults (in a dev build the smoke app's source folders, filtered by the manifest,
  over the embedded copy; in `clang-ship` the same as the next), `embedded` with `IMLUI_DEV_PATHS=0`, and `pak` with
  `IMLUI_DEV_PATHS=0`, `IMLUI_SMOKE_NO_EMBEDDED_APP=1` (a switch of the test host only: it passes no app packages)
  and `smoke_app.pak` next to the executable (`imlui_add_pak` from the same manifest, built into
  `build/<preset>/tests/smoke_app_pak/`, not `bin/`, where every executable would mount it). Each run must exit with 0,
  log no error and log that `app:/main.lua` came from its mode's mount (a folder, the embedded data, the archive).
  After the run the host prints `summary:` lines: `list()` of every folder under `app:/`, every file of
  `listRecursive("app:/")` with its size and FNV-1a hash, and where the probe (the column's last element) was laid
  out and how many draw commands its window had by then, which follows from the fonts, texts and image the app got.
  The app prints a line per name it checks (size read, `exists()`) and asserts the expected answer: the manifest,
  `data/notes.txt`, `widgets/Label.lua` and the image are served; `hidden.txt`, `data/unlisted.txt` (on disk, not
  selected), `scratch/draft.lua` (excluded), the `scratch` folder, `data/Notes.txt` (wrong case) and the rest of the
  image group's folder are not. The script compares each run's lines with the `dev` run's and lists the lines only
  one of them printed (`only in dev: summary: file app:/data/notes.txt 93 ...`). In a dev build the `dev` run reads
  the source folders while the other two use what the last build embedded or packed, so run it after building: an
  edited smoke app file fails it until the next build.

### Running tests on an Android emulator

A test program built for Android runs on the emulator from `adb shell`, without an app. It looks for its files by the
paths they have in the source tree, taken as relative ones, so they are pushed under the folder it is started from with
their whole path (here `E:/imlui`). The video feature's, in Git Bash (`MSYS_NO_PATHCONV` keeps it from changing the
device's paths), with `IMLUI_ANDROID_ROOT` and `JAVA_HOME` set as for [any Android build](getting-started.md#android):

```sh
export MSYS_NO_PATHCONV=1
cmake --preset android-x86_64 -DIMLUI_BUILD_TESTS=ON
cmake --build build/android-x86_64 --target imlui_feature_video_tests
emulator -avd <name> -no-window -no-audio -camera-back none -camera-front none &

adb shell mkdir -p /data/local/tmp/imlui/E:/imlui/tests/features/video
adb push tests/features/video/data /data/local/tmp/imlui/E:/imlui/tests/features/video/
adb push build/android-x86_64/bin/imlui_feature_video_tests /data/local/tmp/imlui/
adb shell "cd /data/local/tmp/imlui && chmod 755 imlui_feature_video_tests && ./imlui_feature_video_tests"
```

Such a program has no Java, with which Android reads a URL and opens a `content://` address: the tests that need it are
skipped or not in it (`ContentAddress.*`). For those the decoder's tests are an app as well (`imlui_video_tests_app`,
`tests/features/video/android_app.cpp`), which uses the same pushed clips, takes GoogleTest's arguments from a system
property (91 characters at most) and writes what it prints to a file:

```sh
cmake --build build/android-x86_64 --target imlui_video_tests_app_apk
adb install -r build/android-x86_64/bin/imlui_video_tests_app-x86_64.apk
adb shell setprop debug.imlui.tests "'--gtest_filter=*Server*'"
adb shell am start -S -n org.imlui.videotests/org.imlui.ImluiActivity
adb shell cat /sdcard/Android/data/org.imlui.videotests/files/tests.txt     # "exit 0" is its last line
```

The tests that run Lua read the library's own files from the source tree as well: the microphone feature's tests need
`src/`'s next to theirs, or their Lua tests end in `module 'imlui' not found`:

```sh
git ls-files src | grep -vE '\.(cppm?|h|java|js)$' | tar cf lua.tar -T -
adb push lua.tar /data/local/tmp/imlui/
adb shell "cd /data/local/tmp/imlui/E:/imlui && tar xf ../../lua.tar"
```

The recording feature's tests are `imlui_feature_recording_tests`, whose `By/PlatformEncoderTest.*` run the device's
encoders and need no files, and `imlui_recording_sound_tests`, which run Lua. On Android 10 run
`By/PlatformEncoderTest.*` one test at a time (a loop over `--gtest_list_tests`): the system's extractor, which reads the
recorded files again, calls back into the program, and one without Java has no thread for that. After some files it
waits forever, and so does every program after it until `media.extractor` is killed (as root). An app has the thread. A
full disk is tried with `TMPDIR` in a small `tmpfs` (as root): `*AFullDisk*` of the same tests fills it, and is skipped where
the temporary folder's disk has more than 100 MB. On Linux nobody needs to be root for that:

```sh
unshare -rm sh -c 'mount -t tmpfs -o size=60m tmpfs /mnt && TMPDIR=/mnt imlui_feature_recording_tests --gtest_filter=*AFullDisk*'
```

A test that reads the log takes it with `imlui.test.log_capture`: on Android it goes to logcat, not to stderr. With
several devices `adb -s <serial>` picks one.

### A real camera

No test opens one: the camera feature's have made-up cameras, and its part for a window isn't in them. One program,
built with the tests and run by none, shows the computer's own:

```sh
build/clang-debug/bin/imlui_camera_host                 # lists the cameras and their formats, none is turned on
build/clang-debug/bin/imlui_camera_host on 5            # the first one's picture for 5 seconds: its light goes on
build/clang-debug/bin/imlui_camera_host on 5 default photo C:/shots/me.jpg    # and a photo of it, after a second and a half
build/clang-debug/bin/imlui_camera_host on 5 default record C:/shots/me.mp4         # and 5 seconds of it as a video
build/clang-debug/bin/imlui_camera_host on 5 default record C:/shots/me.mp4 sound   # with the default microphone; an id after that: another
build/clang-debug/bin/imlui_camera_host on 5 default photo gallery             # a photo into the user's own Pictures, album camera_host
build/clang-debug/bin/imlui_camera_host on 5 default record gallery            # a video into the user's own Videos (IMLUI_GALLERY_DIR=<folder>: into that one)
build/clang-debug/bin/imlui_camera_host on 5 default look                      # what the app's own C++ sees in it (light_finder.cppm)
```

`SDL_WINDOW_ACTIVATE_WHEN_SHOWN=0` keeps its window from taking the focus. What the camera does is logged as `camera_host:` lines.
The photo is two files, a PNG or JPEG by the name's end: `me.jpg` as shown (a webcam's is mirrored) and `me-unmirrored.jpg`.
A recording ends the program when its file is finished; the log says how long and large it is and whether the GPU encoded it.

Its window has a slider for the zoom, one for the brightness (grey for a camera without it), a switch for the light where the camera has one, and a click or tap on the picture focuses
and measures the light there; the log says what the camera can.

For Android it is an app, with a button for each camera, one that takes
a photo, and two that record a video, without sound and with it. They go to the phone's gallery (Pictures and Movies,
album `camera_host`; the log says the address), and the app shows the last of each again, the photo also after it was closed. Two fingers zoom, and two buttons choose the
photo's flash and whether it is the camera's own (`Photos: full`) or the picture shown (`Photos: stream`, as by itself); the log says how large it became, and how long it took. Beside its status it says what the app's own C++ sees in the picture. An emulator's own cameras are named when it starts, so that it
doesn't open the computer's webcam: `emulated` is a moving pattern, `virtualscene` (at the back) a room that turns with the
phone.

```sh
emulator -avd <name> -no-window -no-audio -camera-back virtualscene -camera-front emulated &
cmake --build build/android-x86_64 --target imlui_camera_host_app_apk       # configured with IMLUI_BUILD_TESTS=ON
adb install -r build/android-x86_64/bin/imlui_camera_host_app-x86_64.apk
adb shell am start -S -n org.imlui.camerahost/org.imlui.ImluiActivity
adb exec-out screencap -p > screen.png
adb emu rotate                                                              # the phone is turned by 90 degrees
adb logcat -d | grep camera_host:                                           # what the camera does, where a photo went
adb shell content query --uri content://media/external/images/media         # what the gallery has; video/media: the videos
```

### Leaving an Android app and coming back

Android takes an app's surface away while it draws ([what imlui does about it](architecture.md#app-lifecycle)). No test
has an Android window, so after a change to `imlui.platform.gpu_backend`, `imlui.platform.surface_claim` or SDL's
version run these loops on an emulator with the camera host's app (above), whose picture moves all the time: on Android
10 with `-gpu host` (its emulator has no renderer for imlui otherwise), and on a new one with it and without. In
`adb shell`:

```sh
app=org.imlui.camerahost; start="am start -n $app/org.imlui.ImluiActivity"; logcat -b crash -c
# Android destroys the activity, 40 times: each time the app ends, and must not crash
for i in $(seq 40); do $start; sleep 4; wm density $((400 + i % 2 * 20)); sleep 3; am force-stop $app; done; wm density reset
# in the background, the screen off, turned, 100 times: the same process, and it draws
settings put system accelerometer_rotation 0; $start; sleep 5; pidof $app
for i in $(seq 100); do
  case $((i % 4)) in
    0) input keyevent HOME; sleep 0.$((i % 10)); $start;;
    1) input keyevent SLEEP; sleep 0.$((i % 10)); input keyevent WAKEUP; wm dismiss-keyguard;;
    2) settings put system user_rotation $((i / 4 % 2));;
    3) input keyevent HOME; settings put system user_rotation $((i / 4 % 2)); sleep 0.$((i % 10)); $start;;
  esac; sleep 0.$((i * 7 % 10))
done
pidof $app; logcat -b crash -d | grep -E "Fatal signal|#0"
logcat -d -s imlui | grep -c "the renderer started again"    # 0 with Vulkan: a return is no lost device
```

The camera host's picture moves, so it hides a frame that is lost. A page that doesn't move is tried by itself after a
change to `imlui.platform.opengl_backend` or `imlui.platform.surface_frames`: an app with a few texts, once with
`renderer = "opengl"`, which on Android 10 needs `emulator -feature GLESDynamicVersion` (without it the log says that the
renderer is Vulkan). For the trial alone let `OpenGLBackend::present()` sleep for 600 ms first, so that only one frame is
drawn. The page must be whole after each return and each rotation:

```sh
$start; sleep 5
for i in $(seq 40); do input keyevent HOME; sleep 1.5; $start; sleep 4; screencap -p /data/local/tmp/$i.png; done
for i in $(seq 40); do settings put system user_rotation $((i % 2)); sleep 4; screencap -p /data/local/tmp/turn$i.png; done
```

What the camera's callbacks find as an app ends (`imlui.features.camera.callback_context`) shows in the first loop, but rarely: a
callback that found a destroyed object aborted one end in some tens. To see it each time, let `Manager::available` and
`unavailable` in `backends/gui/android.cpp` sleep for 30 ms first, for the trial alone, on Android 10 and on a new one.

### A real microphone

As with a camera, no test opens one, and one program does, when it is told to. It logs the level twice a second, and plays
and keeps nothing:

```sh
build/clang-debug/bin/imlui_microphone_host             # lists the microphones, none is turned on
build/clang-debug/bin/imlui_microphone_host on 10       # the default one for 10 seconds; an id after that: another
```

For Android it is an app too (`imlui_microphone_host_app_apk`, `org.imlui.microphonehost`) with a button. The emulator
gives the computer's microphone only when it is told to (`-allow-host-audio`), and with `-no-audio` no sound at all.

### Browser tests

`tests/web/` has apps built for the web, each driven in a real Chrome by a Node.js script (22 or later, no packages).
They aren't part of the native presets or of `tools/check.ps1` (a build of the library for the web, minutes long): run
them after a change to the video, camera or microphone feature or their JavaScript.

```sh
cmake --preset web-tests                                          # EMSDK set, as for `web`
cmake --build build/web-tests --target imlui_web_video_page imlui_web_camera_page imlui_web_microphone_page imlui_web_recording_page imlui_web_silent_recording_page imlui_web_gallery_page
ctest --preset web-tests -L web -V
```

- **`tests/web/browser.mjs`**: a server for the app's folder (each file by its type, in ranges, with other answers where a test wants them), a
  headless Chrome with a profile of its own, silent (`--mute-audio`), drawing in software unless `--gpu` is given, and
  its DevTools protocol: JavaScript in the page, clicks, screenshots, the colors in them. Chrome is found in its usual
  places or through the environment variable `CHROME`; without one the test is skipped. Its cameras and microphones are always made up
  (`--use-fake-device-for-media-stream`): *no browser is to be started for a test without that*, or a page allowed the camera
  or the microphone turns the computer's on.
- **`tests/web/lua_runner.cppm`**: how a script has its app run Lua (`page.lua(code)`).
- **`web.video`** (`tests/web/video/run.mjs`): the [`Video`](elements.md#video) element with the native tests' clips.
  The app hands its Lua to the script (`imlui_test_run`), and the page's pixels show which picture is seen. It covers
  playing, pausing, seeking, the loop, the end, sources (URLs, another site with and without its leave, resources,
  files), the errors, a refused start, the page hidden, the element hidden, dropped and reloaded, the WebGL context lost,
  a browser without `requestVideoFrameCallback`, the rate, the sound tracks (Chrome has them only behind a flag: the page
  has some of the test's), what has loaded, the poster, the subtitles, a picture taken, the volume and the subtitles' button through the transport, the wake lock,
  and full screen, which a headless Chrome refuses: the page has one of the test's that only says so. A file name after the clips' folder saves a screenshot.
- **`web.camera`** (`tests/web/camera/run.mjs`): the [`Camera`](elements.md#camera) element with Chrome's made-up cameras. The permission
  is set through the DevTools protocol, as a headless Chrome shows no question; for `"asking"` the page holds its answer
  back. It covers the list before and after a camera is allowed, a refusal, the permission given and taken back while the
  app runs, the picture, the element and the page hidden, another resolution, one camera shown twice and two at once, a photo (as shown and not mirrored, and why there is none), the zoom on
  the page and in a photo, the pictures the page's own C++ gets (`frameListener`), what a camera with a zoom, a light and a focus is told (the page has one of the test's), the
  errors (the page throws them), a track that ended, the WebGL context lost, an insecure page, and an app that quits. A
  file name after the app's folder saves a screenshot.
- **`web.microphone`** (`tests/web/microphone/run.mjs`): the [`Microphone`](elements.md#microphone) element with Chrome's made-up
  microphones, which beep twice a second: the list, the permission and the question as the camera's,
  the level, a recorder in C++ that gets every sample in time, the page and the element hidden, the errors, an insecure
  page, an app that quits, and that the page plays nothing but silence.
- **`web.gallery`** (`tests/web/gallery/run.mjs`): [`saveToGallery()`](lua-api.md#saving-to-the-gallery): the downloads of a photo and of a
  file, by name and bytes, the time a photo says it was taken, and that a recording isn't downloaded twice.
- **`web.recording`** (`tests/web/recording/run.mjs`): [`Camera:record()`](elements.md#camera) with both made up, in a program with the
  `microphone` feature and in one without. The page keeps what it would download, and each file is looked at in a muted `<video>`: its name and type,
  size, length, color, the clock at the left or mirrored at the right, its sound and none. It covers the pictures a second mirrored and not, a zoom on the way, `recordedTime`, the
  question for the microphone and a refusal, `cancel()`, each way it ends (the window really minimized too), a browser without H.264 or without any type, an encoder that fails (an `error` event of the test's),
  no room, and an app that quits. A file name after the two folders saves a recording.

### The skin test kit

One set of checks proves a skin works, whatever it is: the **skin test kit**, module `imlui.testing.skin_tests` in
`imlui_testing` (`src/testing/imlui/testing/skin_tests.cppm`). Nothing in it is specific to one skin, and it ships with
the library (`imlui::testing`, installed), so imlui's skins, an app's own skin and a third party's run the same code.
One CMake call makes a GoogleTest program of it:

```cmake
imlui_add_skin_tests(my_skin_tests SKINS mine material)   # cmake/ImluiSkinTests.cmake
```

`imlui_add_skin_tests(<target> SKINS <skin>... [DESIGNS <lua-file>...] [ICONS <pack>...] [LABELS <label>...]
[SOURCES <file>...] [FEATURES <feature>...] [REQUIRE_OWN <feature>...])` adds the
executable `<target>`, which links the skins named (`imlui_set_skins`), `imlui::testing` and GoogleTest (imlui's
`imlui::gtest`, else the project's `GTest::gtest`), and registers a CTest per check and skin,
`SkinTest.<Check>/<skin>`, labeled `skin` (and LABELS); its `main()` is `src/testing/skin_tests_main.cpp`, installed
next to the CMake helpers. Every skin the program links is tested, and the switching check goes through all of them,
so name together the skins an app ships together. `DESIGNS` names Lua scripts that register designs
([Designs from Lua](theming.md#designs-from-lua)), relative to the current source folder: the program runs them at
its start (`loadDesignScripts()`, the n-th with its folder mounted at `app:/designs/<n>/`, so relative font names resolve
there and two scripts of one file name stay apart) and
tests every design they register like a skin, `SkinTest.<Check>/<design>`; every check runs them again in its own Lua
state first, TextStyles checks the design's fonts, Icons that each of its icon aliases draws, and SkinSwitch
switches between the designs and the skins too (their bases must be among `SKINS`). `FEATURES` links optional features, whose
controls the checks draw too, under the look each skin gets ([Feature looks](extending.md#feature-looks)), noted by
FeatureLooks; `REQUIRE_OWN` names those each skin must have a look of its own for. imlui's own run is
`imlui_skin_tests` (`tests/CMakeLists.txt`: `material fluent flat`, the test skin `"flat"` of `tests/example_skin/`
included, and the designs of `tests/designs/`: `"ocean"` and `"highContrast"` built on Material, `"fluentHighContrast"`
on Fluent with its alias color tokens, and `"compactType"` on Material with only a denser type ramp (`compact_type.lua`,
whose extra text sizes fill the font atlas's first texture: see the draw lists' hash below); a configure check fails when one of
imlui's own add-on skins, those it ships and installs (`material`, `fluent`), is missing from it), about 30 seconds with
`-j8` (DeclaredTokens on Fluent's 120 tokens is the longest test, about 25 seconds); `ctest --preset clang-debug -L skin` runs it alone. The
package tests run it on the consumer app's own skin, from an installed imlui too (`consumer_plain_skin_tests`).

The checks call the `Skin`'s virtuals directly in a headless frame (a `Composite` element whose `render` runs a check's
body), select the skin with `theme { design = ... }`, and report into a `SkinTestReport` (the module knows no test
framework; the GoogleTest driver turns a failure into a test failure and prints the notes as `[ note     ]`):

- **Footprints** (`Footprints`, `DisabledFootprints`, `Cards`): every control that has a size function (buttons of each
  variant, icon buttons, checkbox, radio, switch, chips, segmented, slider, progress, circular progress, text fields,
  spin box, dropdown, a picker's field, list item, expander, tabs, the navigation items, divider, caption buttons, and
  each linked feature's controls (`LinkedFeature::controls`: the charts' chart, the calendar's three views, the color
  picker's field, drawn by the look for the skin); cards around their content) draws an ImGui item rect exactly the size
  function's for the same arguments, where the cursor was (placed at whole pixels, as the layouts place). Each is drawn
  with three labels (a word, none, one longer than the window), three icons (none, `<pack>:home` from the skin's own
  pack, or `app_icon:home` when the pack has no `home`, and a name no font has), off and on (checked, selected,
  outlined, with supporting text) and three widths (natural, fixed, fill), at each look: light and dark, at the small,
  medium and large token presets, at DPI scale 1.5 and zoom 0.8; and disabled.
- **Balanced stacks**, around every call and every begin/end pair (a begin that returns false too), in every check
  that draws: ImGui's window, ID, tree, color, style var, font, focus scope, group, item flag, popup, disabled and item
  width stacks, imlui's surfaces (`widgets::surfaceDepth()`) and cards (`widgets::cardDepth()`), and the skin's own
  scopes, which it lists with `Skin::scopeDepths()` (Material: its token scope and nested controls) and the kit puts
  back with `Skin::restoreScopes()`. An unbalanced call fails with what changed and is recovered from, so the run goes
  on; ImGui's recoverable errors are recorded and fail the check instead of asserting.
- **States** (`States`, `Dialogs`, `Menus`, `Overlays`): each control hovered, pressed, clicked, focused by Tab and
  disabled under the mouse, checked and not, in light and dark, through ImGui's input events; dialogs and drawers
  closed, opening, open and closed by Escape; a menu bar's menu with its submenus, an anchored menu; snackbars (one's
  action hovered and pressed), tooltips (shown, their button hovered past ImGui's delay, in each appearance) and
  a broken image (the table's cells and the dock tabs and frame are their features' controls, drawn in every check).
- **ChromeQueries**: every chrome query, the tokens and `drawOutset()` give finite, non-negative sizes and colors in
  range, in light and dark, at each preset.
- **Icons** (and the end of every check): each name `Skin::iconNames()` lists is in the skin's own pack (its design's
  `iconPack`), and every icon the controls draw (recorded through `setIconDrawRecorder`), but the app icons the checks
  pass, is one it lists. A name missing at some of the pack's design sizes is a note (the nearest size draws), at all
  of them a failure; a skin's own tests pin its known gaps (`FluentFontsTest.TheSkinsIconsHaveEveryDesignSize`).
- **TextStyles**: the design's text faces are the files it names, not ImGui's default font, and every style of its
  type ramp draws at its size with every glyph of a sample in the face.
- **TextContrast**: WCAG 2's contrast of the text the controls draw (labels on their fills, field text,
  placeholders, supporting text) and of body text on the window, in each card variant and in a dialog, light and
  dark, and both with `theme { highContrast = true }`: 4.5:1, 3:1 for large text (24 CSS px and up, `pixels / dpiScale()`). Disabled text, which WCAG exempts, needs
  `disabledTextContrast` (1.5:1): designs dim it below 3:1 on purpose, so this only asks that it shows. How it is
  measured (`imlui.testing.contrast`, whatever drew the text): a glyph is a quad of the font atlas whose texture
  coordinates are a baked glyph's (`imgui::bakedFonts()`), which gives its font and size (icon packs' glyphs are left
  out); its color is its vertices' (alpha included); what it is drawn over is the frame's pixel at its center with
  every glyph made transparent, rasterized in software (`imlui.testing.rasterizer`), so fills, state layers, cards
  and scrims count as the GPU would draw them. The controls are drawn in a column on pages (as many as fit), the
  dialog on a page of its own (the calendar feature's views are left out: their days outside the limits are
  disabled text in an enabled control). A glyph counts for the item whose rect, grown by its `drawOutset()`, holds its center
  (one outside every item is noted); an item whose size function measures its label must have a glyph measured, so a
  control whose text the kit can't find fails rather than passes unseen. The notes give the lowest ratios a skin
  reaches and how many glyphs were measured.
- **VisibleFocus**: for every control Tab gives the keyboard focus to (`NavId` set and the cursor shown), the draw
  lists (hashed as the token checks hash them, `drawListSignature()`: see below) differ from the unfocused frame's, both
  settled. A
  skin whose controls Tab never focuses fails.
- **Bounds**: what a control adds to its window's draw list, triangle by triangle (the vertices that show, alpha
  above 0, clipped to the command's clip rect), lies inside its item rect, grown by what the skin declares it draws
  past it, `Skin::drawOutset(ControlKind)` (a focus ring, a shadow, a label on a border), plus 1px; in its normal,
  hovered and focused states, at a natural and a fixed width, light and dark. It fails when no triangle was checked.
- **SkinSwitch**: from Lua, a page with an element of every registered type (it fails when a type registered later
  isn't on it) switched to every other skin of the program and back, in light and dark: no script error, no leak
  counter of the leak suite (`imlui.testing.leak_metrics`, shared with it) growing over two more rounds after a warm
  one, and every element laid out at the same size (`rectOf`) once back.
- **DeclaredTokens**: every token the design takes, the shared ones and its skin's own ([A skin's own
  tokens](theming.md#a-skins-own-tokens)), changes what it draws. Each is set alone (`theme { tokens = { name = v }
  }`) to another value: a number 30% of its range up, else down (a radius past a pill's changes nothing one way), a
  bool flipped, another choice, magenta (green for a magenta default); in light, else in dark. The scenario is the
  Overlays, Menus, Dialogs and States checks' (in that order, the cheap ones that draw the most first), each run
  starting from one state (a click on the root window's empty corner); each frame's draw lists are hashed
  (`drawListSignature()`, module `imlui.testing.draw_signature`: indices, vertex positions and colors, and the
  commands as runs of one clip rect with their index counts) with ImGui's style (its colors at 8 bits a channel and its metrics). A run is compared with
  the default theme's, where the default drew the same twice (what moves with the clock, a spinner, is left out; a
  first warm-up run goes before), and stops at the first part that differs. A token that changes nothing fails; one
  whose `TokenSpec::unchecked` says why (not drawn yet, or only in a state the kit doesn't reach) is a note "skipped
  '<name>': <why>", and it is tried anyway: one that does change the drawing says so, its reason stale.
  One whose `TokenSpec::feature` names a feature (drawn only by that feature's look: Fluent's calendar colors) is
  checked only in a program that links the feature, and is a note "skipped" elsewhere.
- **TokenDefaults**: every token set at once to the default `tokensOf()` lists for the mode (`default.light`,
  `default.dark`) draws the same as no tokens. On a difference, the tokens that make one alone are named.
- **FeatureLooks**: for each linked feature with controls, a note of where the skin's look comes from, `<skin>
  <feature>: own`, `inherited (from <base>)` or `neutral` (a Lua design's is its skin's: `ocean (skin material)
  charts: own`), and the feature's controls drawn balanced with it. `imlui_add_skin_tests(... REQUIRE_OWN
  <feature>...)` makes any but `own` a failure. The SkinSwitch page also holds a sample of each linked feature's
  elements (`LinkedFeature::sampleElements`), so a feature's element types are switched between skins like the
  built-ins.

The hash follows what is drawn, not the font atlas's history, which the same frame drawn twice doesn't share: it
leaves out texture coordinates (where a glyph lies in the atlas: the order the glyphs were first baked in) and where a
texture change split a command. ImGui packs the glyphs of every size drawn into one texture and, when it is full,
drops the sizes not drawn for two frames and repacks the rest into a new texture (`ImFontAtlasTextureMakeSpace`), in
the middle of a frame; the draw list starts a new command there. When that happens depends on every size baked
before, so runs of one scenario split at different frames, and TokenDefaults failed for a design whose type ramp
(`compactType`'s) baked a few sizes more than fit in the first 512x128 texture, naming every token alone, since any
run after the first two could hit a repack. Consecutive commands with the same clip rect and vertex offset (no
callback) are hashed as one, whatever their textures (`DrawSignatureTest`). VisibleFocus hashes its frames the same
way, so a repack between the unfocused and the focused frame can't pass for a visible focus.

### The leak suite

`tests/leak_churn_test.cpp` (suite `LeakChurnTest`, ctest label `leak`) builds and drops the same kind of UI over
and over and fails when something keeps growing. It runs with the other tests (a few seconds in all); `ctest
--preset clang-debug -L leak -V` runs it alone and prints its samples. Each scenario runs a warm-up, then two halves,
and samples after each, after a long idle stretch is simulated (1000 frames and a minute pass, so the caches that drop
by age have dropped what died) and Lua's garbage is collected with frames rendered until the Lua heap stops
shrinking. A metric may grow by its slack over the second half, so a cache that fills during the first half and
stays passes. What it samples:

- the heap: the debug CRT's live bytes in a debug build (exact; the private bytes otherwise), and the private bytes
  (not under ASan, whose quarantine and shadow memory make them meaningless), read after a forced `lua::trimMemory`
  as the Engine trims at a frame's start (else they'd keep the highest garbage peak the collector let the Lua pool
  reach; on Linux also after `malloc_trim(0)`, else glibc's free pages stay resident and the private bytes, RssAnon,
  move by MB with where the last frees fell);
- ImGui: windows, tables (alive, and the pool's ID map), tab bars, settings, every window's state storage entries,
  dock nodes, viewports, open popups, the text input's buffer, textures, the font atlas, its fonts and baked fonts;
- imlui, through the memory stats ([below](#memory-stats-the-overlay-and-leak-warnings)): live elements and
  `ScriptObject`s, the image cache, and **every store of the cache registry** (`cache.<name>`: the layout, culling,
  presence and transition caches, animation values, main timers, posts, background tasks, what dead elements released
  and ImGui hasn't deleted yet, the font library, the Lua side tables, the DSL's tables, ...), each allowed to grow by
  what its bound allows (a swept store up to twice what lives, an aged one by an age sweep's worth; the bytes of a
  budget not at all, other stores' bytes, an `IdMap`'s slots that follow its entries by powers of two, are printed
  only). A store registered
  tomorrow is sampled by every scenario without a change to the suite. Every sample also checks each store's hard
  bound (an LRU cap, a cap, a byte budget): one over it fails the scenario (`boundViolations`);
- Lua: the heap after a full collection, the stack, the registry, every table a function of the DSL keeps in an
  upvalue (timers, watchers, connections, tasks, ...) and the tables two levels below, and every object reachable
  (`lua.objects`; by root, printed to pinpoint what grows).

The scenarios: every built-in element type built and dropped under every registered design (`skinNames()`: the
built-ins and the test skin `"flat"`, which the fixture registers)
and both modes, `Repeater`, `ListView`,
`TabBar` and `Loader` models rebuilt, a user's picture resized, read again and replaced, dialogs, drawers, menus, tooltips and snackbars opened and closed, windows
created, docked, reset and dropped, hover, press and focus on elements that then die, zoom, `fontScale` and theme
switches, window resizes, wheel scrolling, touch flings and pinches, hot reloads (failed ones too) with a singleton,
and futures, timers, watchers, connections and `ui.storage` in bulk; then a minimal test per leak the audit found.
The harness plays the Engine's part between frames: the pending theme and a scale change applied, the posted
functions run, and the textures created and destroyed as a renderer backend does
(`HeadlessFrame::Options::textureBackend`); `HeadlessFrame::reload(code)` is a hot reload like the Engine's, which
carries the `state {}` values over (`HeadlessFrame::Options::keepState`; the random churn reloads each new setup
fresh, `reload { fresh = true }`, since its states have nothing to do with the last setup's).

**Long mode:** `IMLUI_LEAK_CYCLES=<n>` runs `n` cycles per scenario instead of the default (30 to 80), so a slow leak
(bytes per cycle) can't hide in the allowance: `IMLUI_LEAK_CYCLES=600 ctest --preset clang-debug -L leak -V`.

**Where it grows:** `IMLUI_LEAK_TRACE=1` (debug builds on Windows) records, through a debug CRT allocation hook, the
allocations each scenario's second half made and didn't free, and prints the biggest groups by call stack with their
source lines (`[leak] trace:`). A capacity that doubled shows up there too: look for many blocks from one site.

A growth found but not fixed yet goes into the scenario's `m_known` (printed as `KNOWN` with the reason, instead of
failing) with a minimal `DISABLED_` test; remove the entry and enable the test with the fix. None is left today.

#### Randomized churn

The scenarios churn what someone thought of; the randomized churn (`LeakRandomChurnTest` in the same file, the
generator in `tests/support/churn.cppm`, `imlui.test.churn`) churns what nobody did. From a seed it writes a UI script
and a list of actions on it, runs them under the same samples, and fails on a metric that keeps growing, on a Lua
error and on a crash (run it under `clang-asan` too).

- **The script** is a random tree of the element types the `TypeRegistry` holds, with random valid props: each prop's
  values come from its LuaLS type (a boolean, a number, a string, a color, a name of an `---@alias` such as
  `ButtonVariant`, a list), so a new element type or prop is churned without a change to the generator. What it knows
  by name: the containers (whose children may be anything), the types it places itself (`If`, `Loader`, `Repeater`,
  `ListView`, `TabBar`, the navigation, menus, dialogs, drawers, a `DockSpace` and its `Window`s), and the props whose
  valid values a type can't tell (`overrides()`: a `url` is never set, a `format` is a valid one, ...); every other type
  is a leaf. Props are plain values, bindings or `bind()`s to a `state` `s`; some elements get an id. The common props
  come too: `visible`, `enabled`, `tooltip`, the visual props, sizes, `transition`, `enter` / `exit`, `hovered`,
  `pressed`, the handlers.
- **The actions**: state writes (an `If`'s condition, a `Loader`'s page, a model edited with new and kept keys, a
  dialog or drawer opened, a bound prop), props set through ids (`nil` too), element methods without arguments,
  snackbars, a dock layout reset or reloaded, a window docked elsewhere, theme switches (any registered design: the
  model's `designs`, `skinNames()` when it was read; dark, seed, `fontScale`, tokens), zoom, window sizes, time passing, timers and watchers, hot reloads (some failing, at the
  script's start or end), and input through `ui.native` (moves, clicks, drags, the wheel, keys with modifiers, typed
  text, fingers, the pen), also a press, a change that may destroy what was pressed, then the release.
- **The samples**: the script runs, a tour bakes the fonts of every zoom, font scale and design, a fifth of the actions
  warm up, then four segments run. Before each sample `churn.reset()` puts back what the actions changed (the state,
  the props set through ids, the theme, the zoom, the size, the input), Escape closes what is open, and the font atlas
  is compacted to the sizes in use, so the samples compare the same UI. A metric fails when it grew past its allowance
  over each of the last three segments: a leak grows all along, while a cache that fills or a capacity that reaches a
  new high grows once in a while.

`IMLUI_CHURN_SEED` picks the seeds (`7`, `1,5,9` or `1-200`; default 1, 2, 3), each its own test
(`Seeds/LeakRandomChurnSeed.Churn/seed<n>`, a fresh harness: the same result alone or among others), and
`IMLUI_CHURN_STEPS` the actions per seed (default 90, a few seconds in all). The long mode is more of both, run by
ctest in parallel:

```sh
IMLUI_CHURN_SEED=1-500 IMLUI_CHURN_STEPS=2000 ctest --preset clang-debug -L leak -j 8
```

ctest asks the test executable for the seeds each time it runs (`tests/churn_seeds.cmake`), so it always runs the ones
the variable names now, and a value that names none (`9-1`) is a failing test, `churn_seeds`. The other tests are
`gtest_discover_tests`'s, which keeps its list until the executable changes: a variable that decides *which* tests exist
needs a script like this one (one that only changes what a test does, such as `IMLUI_LEAK_CYCLES`, doesn't).

A failure names the seed, the actions and the metric (`heap.bytes grew from ... over actions 120..299`), or the error
and the action that raised it. More:

- `IMLUI_CHURN_VERBOSE=1` prints each action as it runs (what ran last before a crash) and the samples. A crash in a
  debug build prints its call stack (a failed STL check too).
- `IMLUI_CHURN_PRINT=1` prints each seed's script.
- `IMLUI_LEAK_TRACE=1` with `IMLUI_CHURN_VERBOSE=1` prints where the last segment's allocations that stayed come from.
- `IMLUI_CHURN_SESSION=1` runs the seeds one after the other in one harness (`LeakRandomChurnTest.Session`), each
  script a hot reload of the last: what one left behind meets the next.

**The minimizer.** `IMLUI_CHURN_MINIMIZE=1` shrinks a failing seed to the smallest repro that still fails: the actions
(complements of chunks, ddmin), the operations inside them, then the elements and props of the script, again until
nothing more goes (at most `IMLUI_CHURN_MINIMIZE_SECONDS`, 900). A growth is checked with the actions repeated as a
cycle under the samples; when that doesn't show it (a reload in the cycle starts over what the run piled up), with the
run as it was, in a test process of its own (a fresh harness) for each candidate, `IMLUI_CHURN_MINIMIZE_TRIES` times
(default 1) for a growth that shows on some runs only (the order of a Lua table keyed by addresses differs from run to
run). An error is checked with the run as it was (its samples as `{ sample = true }` operations). A crash can't be
minimized in the process it kills: `IMLUI_CHURN_CRASH=<text>` (a function on the crash's stack, ASan's report) runs
each candidate in a test process of its own and keeps it while its output shows the text:

```sh
IMLUI_CHURN_SEED=36 IMLUI_CHURN_STEPS=300 IMLUI_CHURN_MINIMIZE=1 IMLUI_CHURN_CRASH=DockNodeUpdateHasCentralNodeChild \
    build/clang-debug/bin/imlui_tests --gtest_filter=Seeds/LeakRandomChurnSeed.Churn/seed36
```

The repro is printed and written to `churn-repro-<seed>.lua`: a Lua chunk returning `{ setup = <script>, cycle = {
<action>, ... } }`, each action a list of operations (`{ lua = "..." }`, `{ frames = n }`, `{ advance = s }`, `{ size =
{ w, h } }`, `{ text = "..." }`, `{ reload = true }`, `{ reload = false, at = 0 }`, `{ sample = true }`).
`IMLUI_CHURN_REPRO=<file>` runs one (`LeakRandomChurnTest.Repro`): its cycle repeated under the samples, once with
`IMLUI_CHURN_REPRO_ONCE=1` (a crash, an error), or as a seed's run with `IMLUI_CHURN_REPRO_LINEAR=1` (the repro says
which). In a regression test, `runRepro(text)` takes it as it is; the fixes
so far got tests of their own, written from the repro.

**The fuzz target.** `tests/fuzz/churn.cpp` is the same generator driven by a fuzzer's bytes instead of a seed (a
choice reads a byte or a few; zeros, once they run out, make the simplest script): crashes and Lua errors, no samples.
See [Fuzzing](#fuzzing).

### Memory stats, the overlay and leak warnings

`imlui::memoryStats(state)` (module `imlui.diag.memory_stats`, also `native.memoryStats()` in Lua, see
[Lua API](lua-api.md#native)) tells what an app holds now: the process's private bytes and private working set, the bytes allocated
in its heaps (`heapBytes`: live blocks only, so it doesn't move with fragmentation or with the driver's own memory; under ASan, whose allocator isn't a process heap, it counts only what bypasses it),
ImGui's windows, tables, tab bars, state storage entries, popups, textures and fonts, the live elements and
`ScriptObject`s, the Lua heap and live registry references (`lua::liveRefs`: Lua 5.5's `luaL_unref` leaves a freed slot
holding the next free one, an integer, which isn't counted), the image caches, and every store of the **cache
registry** with its size and bound ([Architecture](architecture.md#memory-diagnostics)).

**The cache registry.** Every cache and per-ID or per-element store registers once, next to its definition: a name, a
`diag::Bound` (`ownedByElement`, `ownedByScript`, `lru(cap, frames, seconds)`, `age(frames, seconds)`, `cap(n)`,
`budget(bytes)`, `swept(min)`, `perState`, `drained`) and a size function that reads without changing anything:

```cpp
namespace {
const bool registered = diag::registerCache("painter.colorSpecs", diag::Bound::cap(maxCachedSpecs),
                                            [](const diag::CacheContext&) {
                                                return diag::CacheSize{.entries = specCache.colors.size()};
                                            });
} // namespace
```

A store that holds what it can rebuild also passes a **trim function** (`diag::CacheTrimFn`, the last argument of
`registerCache` and of `CacheRegistration`): it drops the entries not in use now (never what the current or the
previous frame used), and `diag::trimCaches()` calls them all when the OS runs low on memory
([App lifecycle](architecture.md#app-lifecycle)). Trimmed today: `layout.cache` (every entry not live),
`image.cache` (`ImageCache::trim`: every image not drawn in the last two frames, and the failures) and
`fluent.shadowMeshes`.

A store an object owns keeps a `diag::CacheRegistration` member instead (`ImageCache`, `Renderer`); a Lua table in the
registry uses `diag::registerLuaTable(name, registryKey, bound)`; a table of the DSL is added to `ui.__memory()` in
`src/resources/imlui/_dsl/scripts.lua` (the part that makes it hands it on through `dsl`) and to `dslTables` in
`memory_stats.cppm` (a test checks both lists agree; a `ui.__memory()` that fails is reported once as a script error,
and its stores read 0). A store that knows its bytes reports them too
(`CacheSize::bytes`): the `IdMap` stores (`layout.cache`, `cull.pins`, `presence.states`, `renderer.childMemos`,
`renderer.cullMemos`, `renderer.tracked`) report their slot arrays, which shrink when the entries go. The leak suite
then samples it and checks its bound, and the overlay graphs it. Registered today: `layout.cache`, `cull.pins`,
`presence.states`, `transition.tables`, `props.memos`, `animation.values` (both skins' animated values),
`draw.capCenters`, `draw.fittedTexts`, `fluent.shadowMeshes`, `fluent.pendingMotion`, `bottomSheet.open`, `painter.colorSpecs`, `font.library`, `font.named`,
`font.checked`, `font.loggedErrors`, `font.warnedNames`, `windows.pending`, `uistate.pending`, `mainTimers`, `posted`, `backgroundTasks`,
`touch.gesture`, `pointer.pending`, `frame.requests`, `windowDrag.areas`, `docking.names`, `docking.windows`, `slider.reportedFormats`, `errors.recorded`,
`element.ticking`, `element.tickingOrder`, `scriptObjects`, `renderer.childMemos`, `renderer.cullMemos`,
`renderer.tracked`, `image.cache`, `image.textures`, `image.failures`, `image.released`, `image.streams.released` (in a program with a `StreamTexture`), `video.frames` (one per `FramePresenter`), `video.threads` and `video.closing` (the decode threads of the players there are, and of closed ones not done yet), `video.pictures` (the pictures taken that a script holds), `camera.inUse` (the cameras elements use) and `camera.threads` (one per camera that is on, or not done yet, and the one that looks for them), `recording.threads` (the recordings that go on or whose file isn't finished), `listModel.listeningStates`,
`saveHooks`, the Lua tables `lua.anchors`, `lua.parents`, `lua.propNames`, `lua.objects`, `lua.functionsOwned`, `lua.functionsOrphaned`,
`lua.functionsWeak`, `lua.functionsLife`, the ids of the live handles of elements' functions (`lua.functionsHeld`, one
store per Lua state), and the DSL's `lua.dsl.timers`, `frameCallbacks`, `lifecycleCallbacks`, `watchers`,
`watchKeys`, `stores`, `connections`, `modelConnections`, `appModelHolds`, `scopeModelHolds`, `inherited`, `scopeOf`,
`ownedFns`, `unhandled`, `tasks`, `coScopes`, `envCaches`, `pinned`, `scopes`, `reloadStates`, `uiStateKeys` and
`reportedProps`.

**The overlay.** In a dev build (`EngineConfig::memoryDiagnostics`, which `defaultConfig()` turns on when the library's
files are a dev variant, `IMLUI_DEV_PATHS=ON`, never in an installed or shipped build), **Ctrl+Shift+M** toggles the
memory overlay: a plain ImGui window, not part of the app's element tree, that graphs the key counters over the last
minute (private bytes and working set, the Lua heap and registry refs, live elements and `ScriptObject`s, ImGui
windows, storage, tables and textures, the image cache, the font atlas, posted functions) with their current values,
and lists every registered store with its bound (in red when over it). Closed, it asks for no frame; open, it samples
four times a second and asks for those frames. `EngineConfig::memoryOverlayHotkey` changes the key chord (empty: no
hotkey); `IMLUI_MEMORY_OVERLAY=0` turns the overlay and the warnings off, `1` on (in any build), `open` on with the
overlay open from the start.

To look at the overlay without a window, `MemoryOverlayTest.DISABLED_Screenshot` (`memory_stats_test.cpp`, disabled:
a tool, not a test) renders it headless over a page whose cards come and go and writes the pixels to the file
`IMLUI_OVERLAY_SHOT` names, as raw RGBA after a `<width> <height>` line:

```sh
IMLUI_OVERLAY_SHOT=overlay.rgba build/clang-debug/bin/imlui_tests --gtest_also_run_disabled_tests \
    --gtest_filter=MemoryOverlayTest.DISABLED_Screenshot
```

**Leak warnings.** With the overlay on, `imlui.diag.memory_watch` looks at the stats every 5 seconds, on frames the app
renders anyway, and logs one warning per counter (`possible leak: imgui.windows = 5012 (threshold 5000)`), again
only when the counter doubled: more than 5000 ImGui windows, 50000 state storage entries, 2000 tables or 200000 Lua
registry references; a registered store over twice its hard bound; live elements or `ScriptObject`s that grew at every
30-second sample for 5 minutes (by 100 or more). The thresholds are `MemoryThresholds`.

### The exit-time leak report

In a debug build on Windows (the debug CRT, `clang-debug`), the test executable and every app print what they left
allocated when the process ends (`imlui.platform.leak_report`, `src/wrap/leak_report.cppm`, the library's only file
with CRT debug headers):

```text
[leak report] imlui_tests: 1 blocks (24 bytes) allocated after startup still live at exit
[leak report]   #39182 24 bytes <deliberate leak > 64 65 6C 69 62 65 72 61 74 65 20 6C 65 61 6B 00
```

- **How.** Before the executable's static objects are constructed (an initializer in the CRT's `.CRT$XCT` section,
  which runs before a program's own in `.CRT$XCU`), the module marks the heap (a 1-byte block of its own, never freed,
  which the CRT's walk stops at) and registers a function with `std::atexit`. Exit functions and static destructors
  run in the reverse order of registration, so it runs after every static object is destroyed, those constructed on
  first use included, and a global container that grew has given its memory back. What the debug CRT then still
  lists, allocated after the mark, nothing owns: a leak. It's `_CrtMemDumpAllObjectsSince` read through a report
  hook, which allocates nothing while the CRT walks its list (an allocation there crashes the walk).
- **Who turns it on.** The `Engine` (its constructor: `platform::enableExitLeakReport`), which only prints, so an
  app's exit code is its own; the smoke tests (`tests/smoke_run.cmake`) fail on a `[leak report]` line. The test
  executable (`tests/leak_report_test.cpp`) makes a report fail the process with exit code 3; ctest runs each test in
  its own process, so a test that leaks fails by itself, and `imlui_tests` run whole reports for the whole run.
- **Clean today.** `imlui_smoke_host` and every test end with nothing to report: imlui frees what it made at
  shutdown (the Engine's `shutdown()`, the static caches' destructors), as do GoogleTest, SDL (after `SDL_Quit`) and
  ImGui (its context is destroyed with the window); drivers allocate from their own heaps, which the debug CRT doesn't
  see. So a new line is a new leak. What imlui keeps on purpose until the process ends is left out: the singletons
  never deleted because code may use them during static destruction (the main-thread queue and timers, the ticking
  list, the error list, docking's maps, presence, released windows, the background runner, the cache registry's
  entries) are made by
  `platform::newUntilExit<T>()`, allocated under a `LeakIgnoreScope` and emptied right before the report (the queue and
  the timers only when nothing is left in them: a function left queued is reported); the loggers are allocated under a
  `LeakIgnoreScope`. A new never-deleted singleton uses `newUntilExit` too. The test harness (`HeadlessFrame`) shuts
  the background pool down like the Engine; a test that leaves posts queued drops them (`clearPosted()`). The memory
  overlay and its leak warnings (on by default in dev builds) are Engine members and leave nothing: checked with
  `IMLUI_MEMORY_OVERLAY=open` over 800 frames of the smoke app.
- **Finding the site.** The number after `#` is the CRT's allocation number: `IMLUI_LEAK_BREAK=<n>` makes the
  debugger stop at that allocation (`_CrtSetBreakAlloc`), which finds it when the run is deterministic (a single test,
  `imlui_tests --gtest_filter=...`). The bytes in `<...>` often name it (a string, a Lua chunk name). In the leak
  suite, `IMLUI_LEAK_TRACE=1` prints call stacks instead.
- **Cost.** Nothing while the process runs: the debug CRT tracks every block in debug builds anyway. At exit, one
  walk of the blocks allocated since startup that are still live (none, normally). Off with `IMLUI_LEAK_REPORT=0`,
  for an app run under a tool that reports leaks itself, or to see a leaking test's own result without exit code 3.
- **Elsewhere.** Release builds and `clang-asan` (the release CRT: ASan needs it) have no report: the functions are
  no-ops and `leakReportsSupported()` is false. On Linux, LeakSanitizer (part of ASan, the `clang-linux-asan`
  preset) reports leaks at exit instead, and a test with a leak fails; on Windows ASan has no leak checking.
- **Tests.** `LeakReportTest` (`leak_report_test.cpp`): a live block is reported with its size and bytes, a freed one
  and one allocated under a `LeakIgnoreScope` aren't, a checkpoint holds when the block before it is freed. The ctest
  `leak_report.exit` (label `leak`, `tests/leak_report_run.cmake`) runs the executable on a test that leaks on purpose
  (it must print the report and exit with 3), on the same test with `IMLUI_LEAK_REPORT=0` and on a clean one (both
  exit 0, no report); in a build without the report, it checks all three stay quiet, and with LeakSanitizer
  (`clang-linux-asan`) that the leaking test ends with LeakSanitizer's report of the 24 bytes and exit code 1 (with
  `IMLUI_LEAK_REPORT=0` too: that switch is imlui's report's alone) and the clean one with neither.

### Before merging: `tools/check.ps1`

One command runs what a merge needs (PowerShell 7, from any folder, on Windows and on Linux;
[CI](#continuous-integration) calls it unchanged on both):

```powershell
pwsh tools/check.ps1           # leak suite at 1200 cycles per scenario
pwsh tools/check.ps1 -Quick    # no leak-long stage: the leak suite once, at its default cycles, in `tests`
pwsh tools/check.ps1 -Long     # 4000 cycles
pwsh tools/check.ps1 -Release  # also build clang-release
pwsh tools/check.ps1 -Tidy     # also clang-tidy (-TidyCrashLimit <n>: files it may crash on, 20 by default)
pwsh tools/check.ps1 -NoSize   # no size stage
```

| Stage | What | Time (16 threads; incremental / first build) |
|---|---|---|
| `build` | `cmake --preset clang-debug`, `cmake --build --preset clang-debug` | 11 s / about 15 min |
| `tests` | `ctest --preset clang-debug-headless` (everything but the `gl` and `package` labels: the leak suite in its default mode and the exit-time leak report included) | 25-30 s (about 1600 tests) |
| `leak-long` | the `leak` label again with `IMLUI_LEAK_CYCLES` (1200; `-Long`: 4000; `-LeakCycles <n>`); skipped with `-Quick` (unless `-LeakCycles` is given): `tests` already ran the suite at its default cycles | 1.5 min (1200 cycles; 300: 18 s) |
| `asan` | `cmake --preset clang-asan`, build, `ctest --preset clang-asan-headless` | 1.7 min / 8 min |
| `size` | `cmake --preset clang-ship`, build the size probes alone (`--target imlui_size_probes`), `ctest --preset clang-ship -L size -V`: the [size budget](#size-budget); skipped with `-NoSize` | 17 s / about 70 s (the library built for clang-ship, then 18 links) |
| `release` | with `-Release`: `cmake --preset clang-release`, `cmake --build --preset clang-release` (optimization can surface other warnings) | incremental / about 15 min |
| `lua-check` | the `lua_check` target: the definitions, the editor plugin, the sample UI tests and the whole repo's Lua (skipped when `lua-language-server` isn't on `PATH`) | 18 s |
| `tidy` | with `-Tidy`: the `tidy` target; a clang-tidy crash on a module is the [known upstream bug](#clang-tidy-and-clice) and only a warning, but the stage counts the crashes (`N of M files crashed clang-tidy` in the Note column) and fails above `-TidyCrashLimit` (20) | 2 min (all files; 2 of 406 crashed: warnings) |

**On Linux** the same command (`pwsh tools/check.ps1`, PowerShell 7 for Linux) runs the same stages with the Linux
presets, chosen once at its top: `build` and `tests` with `clang-linux-debug` and `clang-linux-debug-headless`,
`leak-long` the same, `asan` with `clang-linux-asan` and `clang-linux-asan-headless` (LeakSanitizer included: a test
that leaks fails), `size` and `release` with `clang-linux-ship`, and `lua-check`. It configures the Debug builds with
an RPATH to the toolchain's libc++ (`CMAKE_BUILD_RPATH`, from `clang++ -stdlib=libc++ -print-file-name=libc++.so`, as
in [Building on Linux](#building-on-linux)); `clang-linux-ship` links libc++ in and needs none. The size budget is
kept per toolchain, and on Linux SDL's video drivers are part of it: a machine whose SDL builds other drivers than the
budget's Linux entry has skips the test (it passes, and prints the entry to add). Skipped there, with the reason in
the table: `tidy` with `-Tidy` (the Windows check runs it on the same sources). It builds in the checkout's `build/`,
so under WSL run it in a checkout on the Linux file system, not under `/mnt/<drive>`. Times in WSL2 (Ubuntu 26.04,
6 build and test jobs): `build` 3 min from scratch, `tests` 3.2 min (about 3550 tests), `leak-long` 41 s (29 tests,
1200 cycles), `asan` 15 min from scratch (the build about 5 min, then the tests in 10.4 min), `lua-check` 20 s
(the whole repo included): about 22 minutes in all, on an otherwise idle machine.

It stops at the first stage that fails, prints each stage's time and a PASS / FAIL / SKIP table, then how many tests
ctest didn't run and which: `skipped tests` (a test that called `GTEST_SKIP`: the symbolic-link tests without
Developer Mode, see [Testing](#testing); the leak-report and heap tests under ASan) and `disabled tests` (`DISABLED_`
ones, run by other tests or by hand), each with its stage. It exits with 0 or 1, and needs PowerShell 7.2 or later
(before it, a native command's stderr with `$ErrorActionPreference = 'Stop'` can end a stage that passed). Each stage's output is also written to `build/check/<stage>.log`. Tests run in parallel (`-Jobs`, the processor
count by default). The window tests (`gl`) and the package tests aren't part of it: run `ctest --preset
clang-debug` for those on a desktop.

### Size budget

The binary-size work ([Architecture](architecture.md#binary-size), [Optional features](features.md)) is kept by a
check, not by memory: `tests/size/` builds the smallest app (`probe.cpp`, made by `imlui_add_app` with Material and
its icons) eighteen times in a ship build: with no feature (`imlui_size_core`), with each feature alone
(`imlui_size_<feature>`) and with all sixteen (`imlui_size_all`). The test `size.budget` (label `size`) weighs them
against `tests/size/budget.cmake`: the core's and the full program's bytes, and what each feature adds to the core.

- It fails when one is heavier than its budget by more than the margin: 1% for the core and the full program (at
  least 16 KB), 5% of a feature's own weight (at least 8 KB). So a feature that grows, or a core change that starts
  pulling in a feature's code (the core grows, the feature's weight shrinks: the
  [link-map check](#testing) names it), shows up.
- Lighter by more than the margin passes with a note: lower the budget to keep the saving.
- The probes are built only in a ship build (`Release`, `IMLUI_DEV_PATHS=OFF`, embedded files, no sanitizers);
  elsewhere the sizes mean nothing and there is no probe.
- What is weighed is what ships: on Windows and Linux the executable; on Android the APK (`<probe>-<ABI>.apk`, the
  stripped `libmain.so` stored in it with the Java and the resources); on the web `index.wasm` and `index.js`
  together, uncompressed (the page and the icon are the same for every probe; what a browser downloads compressed is
  in [Binary size](architecture.md#binary-size)).
- A budget belongs to a toolchain: another one gives other sizes, so a build whose toolchain has no entry skips the
  test (it prints the entry to add). The key is the system, the compiler and its version, and what else changes the
  sizes: on Windows the MSVC version clang targets (its standard library), on Android the ABI, on the web the
  Emscripten version (its libc, libc++, JavaScript glue and `wasm-opt`), on Linux the standard library as linked
  (`static libc++`) and the video drivers SDL builds (`SDL X11`, `SDL X11 WAYLAND KMSDRM`, `SDL no windows` for
  `SDL_UNIX_CONSOLE_BUILD`), which depend on the dev packages the machine has: `check_size.cmake` reads them from
  SDL's generated `SDL_build_config.h`. Two Linux machines whose SDL builds the same drivers but finds other
  extensions (XTest, libdecor) share a key, and their cores may differ a little (not measured).

The presets, one per platform:

| Platform | Configure, build, check | Entry in `budget.cmake` |
|---|---|---|
| Windows | `cmake --preset clang-ship`, `cmake --build --preset clang-ship --target imlui_size_probes`, `ctest --preset clang-ship -L size -V` (`tools/check.ps1`'s size stage) | `Windows Clang 22.1.7 MSVC 19.51` |
| Linux | the same with `clang-linux-ship` (`tools/check.ps1`'s size stage on Linux) | `Linux Clang 22.1.7 static libc++ SDL X11` (WSL2 with only the X11 dev files, see [Building on Linux](#building-on-linux); CI's runner, `SDL X11 WAYLAND KMSDRM`, has none) |
| Android | `cmake --preset android-arm64-size` (or `android-x86_64-size`), then the same build and `ctest` commands with that preset name | `Android Clang 22.1.7 arm64-v8a`, `Android Clang 22.1.7 x86_64` |
| The web | `cmake --preset web-size`, then the same with `web-size` | `Emscripten Clang 24.0.0 Emscripten 7.0.3` (the clang Emscripten 7.0.3 comes with) |

The Android and web presets are the `android-*` and `web` presets with `IMLUI_SIZE_PROBES=ON`: a cross-compiled build
has no tests (`IMLUI_BUILD_TESTS` is off there), and that option adds `tests/size/` alone. Their probes are never run,
only weighed, by `cmake -P` on the build machine. They need what their platform's builds need: `IMLUI_ANDROID_ROOT`
and a JDK (`JAVA_HOME`) for the APKs ([Android](getting-started.md#android)), `EMSDK` for the web
([Web](getting-started.md#web-experimental)). They aren't part of `tools/check.ps1` (each is a build of the library
for its platform, minutes long): run them when a change could weigh differently there (the toolchain files, the web's
link options, SDL's options), and before replacing an entry.

The budget changes only by hand. `ctest --preset <preset> -L size -V` prints the measured values as a `budget.cmake`
entry; when a change is meant to make the program heavier (a new element in the core, a feature's new control),
replace the toolchain's entry with it in the same commit and say why in the commit message, for the platforms
measured (an entry not measured again stays, and fails or notes the change the next time it runs). To find what grew,
see [how to measure](architecture.md#binary-size).

### Continuous integration

`.github/workflows/check.yml` runs the check on GitHub-hosted runners, in two jobs that run side by side: `check`,
`pwsh tools/check.ps1 -Tidy -NoSize` on Windows (`windows-2025`), and `check-linux`, `pwsh tools/check.ps1 -NoSize` on Linux
(`ubuntu-24.04`), on every push to `master`, on pull requests, and by hand (**Run workflow** on the Actions tab). One
run per branch at a time: on `master` a newer push waits for the running check to finish (only the newest of several
waiting pushes runs), while a newer push to a pull request cancels its run still going. Both jobs install the
toolchain imlui is developed with, pinned once at the top of the workflow (LLVM, CMake, Ninja, lua-language-server;
bump them there and in [Prerequisites](getting-started.md#prerequisites) together), and upload `build/check/*.log` and
ctest's `LastTest.log` files as an artifact, pass or fail (`check-logs`, `check-logs-linux`).

**Windows** sets up the MSVC developer environment for the STL and the Windows SDK, and runs every stage but `release`
and `size` (`-NoSize`: the runner's Visual Studio isn't pinned, and the [size budget](#size-budget) is kept per
toolchain, so with another MSVC standard library the stage would build the library for clang-ship only to skip). The
runner has 4 cores and no GPU, so the window tests (`gl`) and the package tests' consumer builds (`package`) aren't run
(`package.install` and `package.licenses`, label `install`, are): about 40 minutes in all (the first run that passed:
36 minutes).

**Linux** (`ubuntu-24.04`, named rather than `ubuntu-latest` so that a new image arrives as a change to the workflow)
removes the image's biggest preinstalled SDKs (Android, .NET, GHC: the LLVM archive, about 8 GB unpacked without
flang, MLIR and LLDB, and the two debug builds, 8 and 17 GB, wouldn't fit otherwise), installs with apt the dev packages
SDL's windowed build takes (X11 with XTest, Wayland with libdecor, xkbcommon, GL / EGL / GLES, libdrm and libgbm,
D-Bus), D-Bus and Python's `dbus` and `gi` modules (so `linux_notifications` runs), `libavformat60` (FFmpeg 6.1, with
its libavcodec and libavutil: so `*DecoderTest.*` run) and Xvfb with Mesa, and unpacks the pinned LLVM, CMake, Ninja and
lua-language-server release archives (the image's own clang, CMake and Ninja come after them on `PATH`; its PowerShell 7
runs the script). The check runs `build`, `tests`, `leak-long` (1200 cycles), `asan` (`clang-linux-asan`: ASan + UBSan +
LeakSanitizer) and `lua-check`; clang-tidy is left to Windows (same sources), and `size` is skipped (`-NoSize`): the
runner's SDL has X11, Wayland and KMSDRM, a toolchain the [size budget](#size-budget) has no entry for (its Linux entry
is WSL2's, X11 only), so the stage would build the library for `clang-linux-ship` only to skip. To add the runner's
entry, run the workflow once without `-NoSize` (`workflow_dispatch` on a branch): the size stage's log prints it. Then
`imlui_shaders_check` compares the checked-in [shaders](#shaders) with what their sources give and tries the rules for
them, and a
step that doesn't fail the job runs the window tests under Xvfb with Mesa's llvmpipe on the Debug build (`xvfb-run ctest
--preset clang-linux-debug -L gl -LE package`), without the SDL_GPU ones and `ui_tests.watch_failing`, which don't pass
under llvmpipe ([Building on Linux](#building-on-linux)); it can be made blocking once it has passed on the runner for a
while.

`build/` isn't cached: a checkout gives every source a new time stamp, so Ninja would rebuild it all anyway. The
repository is public, so GitHub-hosted runs cost nothing.

### Soak tests

The leak suite runs headless, with no driver, no real fonts or images and minutes of churn. A **soak test** runs a
real app, release build, on a real renderer for an hour or more, and checks that its memory levels off.

**The app's soak mode.** Each example app has one, a script under its `src/resources/dev/` that drives the real UI
with injected input in a loop, forever, the way a user would, puts the UI back where it started after each round,
runs a full Lua collection and logs one line of [`native.memoryStats()`](lua-api.md#native) counters:

```
soak: cycle=12, t=431.2, frame=..., privateBytes=..., privateWS=..., elements=..., scriptObjects=..., luaHeap=...,
      luaRefs=..., imguiWindows=..., imguiTables=..., imguiStorage=..., imguiTextures=..., bakedFonts=...,
      fontAtlasBytes=..., imageBytes=..., imageEntries=..., cache.<store>=<entries>, cacheBytes.<store>=<bytes>,
      cacheLimit.<store>=<its bound>, ...
```

(one line, every store of the cache registry included). Sampling at the same point of every round, after a
collection, makes a counter that holds steady read the same each time. The app's README describes its mode; the
example apps' modes take `IMLUI_SOAK_ROUNDS=n` to quit after `n` rounds, to try the mode.

**The runner**, `tools/soak.ps1` (PowerShell 7, a desktop session; a locked screen is fine, injected input works):

```sh
pwsh tools/soak.ps1 -Exe ../my-app -Release -Env 'MYAPP_SELFTEST=soak' -Minutes 60 -Renderer gpu
pwsh tools/soak.ps1 -Exe path/to/app.exe -Env 'MY_SOAK=1;OTHER=x' -Minutes 120 -Renderer opengl
pwsh tools/soak.ps1 -Log build/soak/<run>/app.log     # analyse a run again (other tolerances, another warm-up)
```

`-Exe` is the executable or the app's repository folder (then `build/clang-release/bin/<app>.exe` with `-Release`,
`clang-debug` without). It starts the app with `-Env` (a hashtable from PowerShell, `NAME=value;...` from
`pwsh -File`), `IMLUI_RENDERER` from `-Renderer`, and a scratch `IMLUI_STORAGE_DIR` (the user's settings stay
untouched), keeps imlui's log (stderr) as `app.log`, ends the app after `-Minutes` (an app that exits before is a
failure) and analyses the samples:

- the **warm-up** is dropped: 10% of the run, at least min(5 minutes, 30%) (`-WarmupMinutes`). Caches fill, ImGui
  meets every window, the image cache reaches its budget, the allocator finds its working size;
- each counter gets a **least-squares slope** over the rest;
- `heapBytes` (the bytes allocated in the process's heaps: what imlui, ImGui, Lua, SDL and the libraries hold,
  without the heaps' free space) fails above `-HeapMBPerHour` (1 MB an hour), `luaHeap` above `-LuaKBPerHour`
  (256 KB an hour), but neither on less than `-GrowthFloorKB` (256 KB) over the window;
- `privateBytes` and `privateWS` fail above `-MemoryMBPerHour`: 1 MB an hour, or 8 MB an hour when the app logs
  `heapBytes`, but not on less than `-MemoryFloorMB` (2 MB) over the window. Outside the heaps is mostly the graphics
  driver's memory, which creeps on its own (see below);
- the floors are for short runs, whose slope is mostly noise (30 KB of noise over a 5-minute window is 360 KB an
  hour). A window under 20 minutes after the warm-up gets `(too short for a verdict on slow growth)` after its
  verdict: a count still filling (a cache, a page not visited yet) can fail it too. Run an hour for a verdict;
- every other counter fails when its line rises by more than max(`-CountTolerance` 2, `-RelativeTolerance` 2% of its
  median) over the window, its last quarter's median is above its first quarter's **and** its last quarter
  reaches a new high: it keeps rising, rather than wobbling inside a bound or sawing (a store swept when it
  doubles). A registered store with a hard bound (`cap`, `lru`, `budget`: the soak scripts log it as
  `cacheLimit.<store>` or `cacheBytesLimit.<store>`) is checked against that bound instead: filling up to it is what
  it's for. `-Ignore 'cache.x*'` leaves counters out of the verdict;
- an `[error]` or `[critical]` line in the app's log fails the run, whatever the counters say: a soak round that
  logs an error every time is broken even if its memory is flat. `-AllowErrors` passes it anyway (the errors are
  still counted and listed in the report).

It writes `samples.csv` (one row per sample, one column per counter), `report.md` and `chart.html` (each key counter
over time, the warm-up shaded, a failing one in red) into `build/soak/<app>-<renderer>-<time>/` (`-OutDir`), prints
the report and exits 0 or 1. **Reading the report**: the table has each key counter's first sample, its value after
the warm-up and at the end, its range, slope and verdict, then any other counter that moved; counters that didn't
move after the warm-up are listed in one line. A failing count names the store that grows (`cache.layout.cache`,
`imguiWindows`, ...); the round's actions in the app's soak script are where to look next, then the
[leak suite](#the-leak-suite) for a minimal repro. Warnings and errors the app logged (a "possible leak" from the
[leak warnings](#memory-stats-the-overlay-and-leak-warnings), on in the apps' dev-path release builds) are listed too.

**What the runs show** (December 2026, Windows 11, an NVIDIA RTX 5070 Ti, 75 minutes per app and renderer, release
builds, three apps at a time): every imlui counter is flat after the warm-up in all three apps on both renderers
(elements, `ScriptObject`s, ImGui windows, tables and storage, textures, baked fonts, the Lua heap and registry, every
registered store), and so is `heapBytes` (0.1 to 0.5 MB an hour, a few capacities that doubled). The process's
private bytes are nearly flat with SDL_GPU (0.6 to 1.8 MB an hour) and creep by 2 to 5 MB an hour with OpenGL, outside the
heaps: the OpenGL driver's own memory (a probe that only renders frames, or only toggles the zoom, shows the same
creep with OpenGL and none with SDL_GPU). That is why the private-memory limit is looser when `heapBytes` is
sampled, and why it's worth running a soak on both renderers. Expected shapes that aren't leaks: the studio's element
count saws between about 400 and 1000 (its console keeps 400 lines and drops the oldest 100 at once; its
`ListView` keeps up to 256 built rows), `transition.tables` and `props.memos` saw under their sweep, the layout cache
fills toward its 16384 entries, and the first minutes bake fonts and decode images.

### Environment variables

| Variable | Effect |
|---|---|
| `IMLUI_EXIT_AFTER_FRAMES=n` | Quit after `n` rendered frames, with exit code 1 when a script error was reported (`EngineConfig::exitAfterFrames`, read by `defaultConfig`). For smoke runs. |
| `IMLUI_DEV_PATHS=0` | Ignore the source folders compiled into a dev build's embedded packages (`ResourcePackage::sourceDir`): run from the embedded data and the files next to the executable, like a release build. Packages that aren't embedded (`IMLUI_EMBED_RESOURCES=OFF`) still mount their folder, their only copy. |
| `IMLUI_BACKEND=<name>` | Start in the [backend](features.md#backends) `<name>` (`gui`, `tui`), of those the program links (`EngineConfig::backend`, read by `defaultConfig`, like the option `--backend <name>`, which wins) |
| `IMLUI_LUA_DEFS=<dir>` | Write the Lua language-server definitions into `<dir>` and exit instead of running (`EngineConfig::luaDefinitions`, read by `defaultConfig`, like the option `--lua-defs <dir>`, which wins; on Windows read in UTF-16, so any folder name works). See [Editor support](extending.md#editor-support-lua-definitions). |
| `IMLUI_RENDERER=<name>` | The renderer the window opens with, whatever the root's `renderer` prop says: `opengl`, `gpu`, `direct3d12`, `vulkan`, `metal` or `auto` (`EngineConfig::renderer`, read by `defaultConfig`; an unknown name is logged and ignored). For the smoke tests and for comparing the two renderers; the window still falls back to the other one when it can't start. See [Renderers](architecture.md#renderers). |
| `IMLUI_VIDEO_DECODING=software` | Every [`Video`](features.md#video) as if its `decoder` were `"software"`, whatever it says: none is decoded on the GPU (Windows, Linux; on Android as far as Android has a software decoder for it; nothing in a browser). To tell whether a problem is the GPU's. The log says what decodes each one. |
| `IMLUI_CAMERA=none` | The app finds no cameras ([camera](features.md#camera)): for a run that mustn't turn one on (a screenshot of an app that shows a `Camera`). |
| `IMLUI_MICROPHONE=none` | The app finds no microphones ([microphone](features.md#microphone)). A run with `--screenshot` finds none anyway. |
| `IMLUI_GALLERY_DIR=<dir>` | [`saveToGallery`](features.md#gallery) uses `<dir>/Pictures` and `<dir>/Videos` (created when missing) instead of the user's folders, on Windows and Linux. For tests and trying an app. |
| `IMLUI_STARTUP_TIMES=1` | Log the [startup timeline](#startup-timeline): each phase from the process's start to the first frame on screen, with its time and the private bytes after it, then the memory before the window opened and 3 s after it did (`imlui.platform.startup`). Any build. |
| `IMLUI_STORAGE_DIR=<dir>` | `ui.storage` and `DockSpace { persist }` keep the app's files in `<dir>` (created when missing) instead of the per-user folder the OS gives the app named by `ApplicationWindow { org, app }`; `app` is still required (`EngineConfig::storageDir`, read by `defaultConfig`; on Windows read in UTF-16). For tests and CI, and to run an app with fresh settings. See [Storage](lua-api.md#storage). |
| `IMLUI_MEMORY_OVERLAY=0\|1\|open` | The memory overlay and leak warnings: `0` off, `1` on (also in a release build), `open` on with the overlay open from the start (`EngineConfig::memoryDiagnostics`, `memoryOverlayOpen`; read by `defaultConfig`, which turns them on in dev builds). See [Memory stats, the overlay and leak warnings](#memory-stats-the-overlay-and-leak-warnings). |
| `IMLUI_LEAK_CYCLES=n` | Leak suite only (`tests/leak_churn_test.cpp`): run `n` cycles per scenario (the long mode). See [The leak suite](#the-leak-suite). |
| `IMLUI_LEAK_TRACE=1` | Leak suite only, debug builds on Windows: print the allocation sites of what each scenario's second half left. See [The leak suite](#the-leak-suite). |
| `IMLUI_CHURN_SEED=s` | Randomized churn only: the seeds (`7`, `1,5,9`, `1-200`), a test each. `IMLUI_CHURN_STEPS=n`: the actions per seed. See [Randomized churn](#randomized-churn). |
| `IMLUI_CHURN_MINIMIZE=1` | Randomized churn only: shrink a failing seed to a repro (`IMLUI_CHURN_CRASH=<text>` for a crash, `IMLUI_CHURN_MINIMIZE_SECONDS`, `IMLUI_CHURN_MINIMIZE_TRIES`). `IMLUI_CHURN_REPRO=<file>` runs one (`IMLUI_CHURN_REPRO_ONCE=1`: once; `IMLUI_CHURN_REPRO_LINEAR=1`: as a seed's run). Also `IMLUI_CHURN_VERBOSE=1`, `IMLUI_CHURN_PRINT=1`, `IMLUI_CHURN_SESSION=1`. See [Randomized churn](#randomized-churn). |
| `IMLUI_UPDATE_SNAPSHOTS=1` | `imlui_tests` only (`tests/drawing_snapshot_test.cpp`): write the golden images instead of comparing with them. See [Testing](#testing). |
| `IMLUI_LEAK_REPORT=0` | Debug builds on Windows: no [exit-time leak report](#the-exit-time-leak-report) (apps and the test executable; a leaking test then exits with its own code instead of 3). |
| `IMLUI_LEAK_BREAK=n` | Debug builds on Windows: stop the debugger at the CRT's allocation number `n` (`_CrtSetBreakAlloc`), the `#n` of an exit-time leak report. |
| `IMLUI_SMOKE_RUNS=n` | Test host only (`imlui_smoke_host`): call `Engine::run()` `n` times on the same `Engine`, failing when a run renders nothing. For `smoke.rerun`. |
| `IMLUI_SMOKE_LIFECYCLE=1` | Test host's smoke app only: go to the background and back, with a low-memory warning, as a phone would (`native.injectLifecycle`). For `smoke.lifecycle.*`. |
| `IMLUI_SMOKE_DEVICE_LOSS=simulated` | Test host and its smoke app only: lose the graphics device after 10 frames. `simulated`: the renderer starts again at once; `retry`: at the third try; `gone`: never; `removed`: the Direct3D 12 device is really removed (`tests/smoke_host/device_removal.cppm`). For `smoke.device_*`. |
| `IMLUI_SMOKE_TITLE_BAR=0` | Test host's smoke app only (`tests/data/smoke_app/main.lua`): open the window without the system title bar and draw the app's own `TitleBar`. For `smoke.no_title_bar.*`. |
| `IMLUI_OVERLAY_SHOT=<file>` | `MemoryOverlayTest.DISABLED_Screenshot` only: the file the overlay's headless screenshot is written to. See [Memory stats, the overlay and leak warnings](#memory-stats-the-overlay-and-leak-warnings). |
| `IMLUI_UI_APP_LANGUAGE=<tag>` | The UI test app only (`tests/ui_app/tests/language_test.lua`): the language the CTest passed with `--language` (`ui_tests.language`, `ui_tests.watch_language`). |
| `IMLUI_UI_APP_PLATFORM=<name>` | The UI test app only (`tests/ui_app/tests/platform_test.lua`): the platform the CTest passed with `--platform` (`ui_tests.platform`, `ui_tests.watch_platform` set it to `macos`), which the test expects `ui.platform` and the app's `saveShortcut` to follow. |
| `IMLUI_UI_FLAKY=1` | The failing UI test app only (`tests/ui_app/failing/flaky_test.lua`): registers a test that passes and fails at random, for `--repeat`'s `FLAKY` report (`ui_tests.failing` sets it for one run). |
| `IMLUI_SMOKE_TIMER_QUIT=1` | Test host only (`imlui_smoke_host`): quit each run from a C++ main timer after 1.5 seconds, while the app idles, failing when the run goes on after it. For `smoke.timer_quit`. |
| `IMLUI_UI_SAME_GOLDEN=1` | The failing UI test app only (`tests/ui_app/failing/snapshot_test.lua`): registers two tests whose golden images are the same file (`ui_tests.failing` sets it for its runs of them). |
| `IMLUI_SMOKE_NO_EMBEDDED_APP=1` | Test host only (`imlui_smoke_host`, read by `tests/smoke_host/main.cpp`, not the library): leave the embedded smoke app out, so `app:/` comes from the archives next to the executable. For the `pak` run of `smoke.modes`. |

### Resource tools

`tools/` builds two host tools with the same toolchain (see [Architecture](architecture.md#resource-manifests)).
Both read a Lua resource manifest (`resources.lua`). `imlui_rc`, which `imlui_add_resources(<target> <manifest>)`
runs, writes the blob, the `imlui.embedded.<name>` module and the dependency file `<name>.d` into
`build/<preset>/<dir>/imlui_resources/<target>/` (without embedding, `imlui_rc --source-dirs` writes only the module,
which names the groups' folders and depends on the manifest alone); `imlui_rc --list` (target
`imlui_resources_<target>_<name>_list`, run on every
build, only when embedding) rewrites `<name>.files` when the manifest's set of files changed, so a file added to a globbed folder
re-embeds even where Ninja misses the folder's new time. `imlui_pack` builds `.pak` archives
(`imlui_add_pak(<name> <manifest>)`, or by hand: `imlui_pack out.pak app:/ <folder> [files...]`). Their shared code
is the `imlui_resource_tools` library (`tools/lib/`, links the zstd compressor, `imlui_lua`, the Lua wrapper, and
`imlui_glob`, the manifest patterns, which the library also uses for dev source folders; it doesn't link `imlui`,
which is embedded with it), and the archive writer is `imlui_pack_lib` (links `imlui_core` for
`imlui.resources.pak_format`, not the library's files). Generated modules are not checked by `tidy`; the generator is. To see what a manifest
selects, run `build/<preset>/bin/imlui_rc --list <manifest> <file>` and read the file.

**Cross-compiling.** The tools run during the build, so a cross-compiling build (Android) can't use the ones it would
build. `cmake/ImluiResources.cmake` builds them for the build machine itself: an `ExternalProject` (target
`imlui_host_tools`) configures imlui's own source natively (Release, `IMLUI_HOST_C_COMPILER` and
`IMLUI_HOST_CXX_COMPILER`, default `clang` and `clang++` from `PATH`) in `IMLUI_HOST_TOOLS_BUILD_DIR` (default
`<build>/imlui_host_tools`; imlui's Android presets share `build/host-tools`) and builds `imlui_rc` and `imlui_pack`
there on every build (a no-op once built). It imports them as `imlui::imlui_rc` and `imlui::imlui_pack`; the custom
commands that run them depend on their files, which the external project's build step produces, and the file-list
targets depend on it, so nothing runs a tool before it's built. `tools/` then builds no executables (only its two
libraries, on demand). `-DIMLUI_HOST_TOOLS_DIR=<folder>` takes copies built elsewhere instead (e.g.
`build/clang-release/bin` after `cmake --build build/clang-release --target imlui_rc imlui_pack`, or a native
install's `bin/`); a cross-compiled install, which has no source to build them from, needs it. It works in a native
build too (one set of tools for several build trees).

#### Shaders

imlui's own shaders are written in [Slang](https://shader-slang.org), one source for every renderer, and their compiled
forms are checked in as C++ modules. **A plain build compiles no shader, downloads nothing for it and needs no shader
compiler**, and no program has one in it. After a change of a shader, on Windows or Linux:

```sh
cmake --build build/clang-debug --target imlui_shaders   # writes the modules again: commit them with the source
ctest --test-dir build/clang-debug -R "VideoShaderTest|shaders.current"
cmake --build build/clang-debug --target imlui_shaders_check
```

| Source | Module | Forms |
|---|---|---|
| `src/imlui/features/video/shaders/picture.slang` | `features/video/picture_shader_code.cppm` | SPIR-V, DXIL, GLSL |
| `src/imlui/image/shaders/picture_vertex.slang` | `image/picture_vertex_code.cppm` | DXIL |
| `src/imlui/image/shaders/shader_picture.slang` | none: what a picture's shader imports (planes, tint, uv) | |

**What makes them** (`cmake/ImluiShaders.cmake`; `imlui_add_shader` in the feature's `CMakeLists.txt`):

| Form | For | By |
|---|---|---|
| SPIR-V 1.0 | Vulkan | `slangc` |
| DXIL, shader model 6.0 | Direct3D 12 | `slangc` with DXC's library |
| GLSL, one text for 3.3 and ES 3.0 | OpenGL, OpenGL ES, WebGL 2 | SPIRV-Cross from the SPIR-V: Slang's own GLSL is 4.50 whatever version is asked for. `glslang` checks it as both |

- **The compilers are fetched** by the first build of the target: about 110 MB on Windows, 105 MB on Linux, 135 MB
  and 90 MB unpacked, into `build/shader-tools/<system>` (`-DIMLUI_SHADER_TOOLS_DIR=<folder>` for another).
  `cmake/ImluiShaderTools.cmake` has their versions and SHA-256 sums. Nothing is installed. x86-64 alone.
- `imlui_shader_pack` (`tools/shaders/`) writes the module: it takes the names out of the SPIR-V, makes the GLSL,
  refuses a shader that breaks [a rule](#writing-a-shader), and compresses each form with zstd.
- **Windows and Linux give the same bytes.** `imlui_shaders_check` makes the modules and fails when the checked-in ones
  differ, or when a shader of `tests/shaders/` isn't refused as it says; CI's Linux job runs it. The test `shaders.current` needs no compiler: a module's first line has a digest of
  its source, the imported modules and the tools' versions, so a source changed alone fails the headless tests.
- **DXIL, not DXBC**: DXBC's compiler exists for Windows alone. Direct3D 12 takes no pipeline of both, and ImGui's own
  shaders are DXBC, so a picture's shader comes with vertices in DXIL (`dxilVertices`, the same for each). ImGui's pipeline stays as it is. A driver without
  shader model 6 gets no such picture, and the video is converted on the CPU.

##### Writing a shader

A picture's shader is a file in a `shaders/` folder next to the C++ that uses it. This one shows a picture in gray, or
its light areas alone:

```slang
// A picture in gray, or its light areas alone. Its constants are filled by grayConstants() of <module>, the module made
// of it is ../gray_shader_code.cppm. (The example of docs/development.md, "Writing a shader", which has this text.)
import shader_picture;

public static const float modeGray = 1.0;
public static const float modeLight = 2.0;

[[vk::binding(0, 3)]] cbuffer Constants : register(b0, space3) {
    float strength; // 0: the picture as it is, 1: the mode's alone
    float mode;
};

// ITU-R BT.709's.
float luma(float3 color) { return dot(color, float3(0.2126, 0.7152, 0.0722)); }

[shader("fragment")]
float4 main(Pixel pixel) : SV_Target {
    float4 color = plane0.Sample(pixel.uv);
    float shown = luma(color.rgb);
    if (mode == modeLight) shown = shown * shown;
    color.rgb = lerp(color.rgb, float3(shown), strength);
    return color * pixel.tint;
}
```

What it has to keep to, and why. **Checked** means that the build of `imlui_shaders` refuses the rest, and says what to
do instead (`imlui_shader_pack`, by `imlui.tools.shader_rules`; `glslang` for what OpenGL lacks).

*It runs as SPIR-V 1.0, DXIL for shader model 6.0, GLSL 3.30 and GLSL ES 3.00:*

- **Only what all four have**: `float`, `int` and `uint`, `Sample` and `SampleLevel`, `ddx`, `ddy` and `fwidth`, loops
  and tables. Not `half`, `double` or integers of another size, nor `Sample` with an offset: they need what not every GPU
  has. Not `Load` and `GetDimensions`: for a plane, Slang's HLSL of them doesn't compile. Not `Gather`, `countbits` and
  `ddx_fine`: OpenGL 3.3 or ES 3.0 lacks them. **Checked.**
- **Its inputs come from `shader_picture`**: `plane0` to `plane2` and `Pixel`. The renderers fill nothing else. A picture
  with fewer planes has its last one in the places after it. **Checked.**
- **`pixel.uv` says where a pixel is, never the screen**: on OpenGL y goes up, so `SV_Position` differs (**checked**) and
  so does the sign of `ddy` (not checked).

*Its constants are `ShaderPicture::Constants`, four rows of four floats, which the C++ fills:*

- **One block, declared as above.** `[[vk::binding]]` is its place on Vulkan, `register` the one on Direct3D 12: without
  that it compiles, and gets nothing there. **Checked.**
- **`float` to `float4`, and arrays of `float4`.** An `int`, a `bool` or a matrix isn't the floats that the C++ writes.
  **Checked.**
- **Each row is full before the next one starts**, with floats that nothing reads where it must be: a `float2` starts at
  a row's first or third float, a `float3` or `float4` at its first. After a gap the forms differ: in
  `float a; float2 b;`, `b` is at byte 8 on Vulkan and at byte 4 on Direct3D 12. An empty line between rows shows them.
  **Checked.**
- **A switch is a float, on above 0.5. A mode is a float equal to a named one**, a `public static const float` with its
  number written out. The module has those as well (`picture_shader_code::transferPq`), so the C++ that fills the
  constant uses the same name and the number is in one place. **Checked**: the form of a public constant.

*Its result:*

- **The color times `pixel.tint`, alpha not multiplied in**: opacity, a tint and the disabled look come that way, and
  every renderer blends as ImGui does. **Checked**: that the tint is used, and that `main` returns a color alone.
- **No math without a result**: `pow` of a negative number, a division by 0, `log` or `sqrt` below 0 give each driver's
  own answer. A small function guards them (`power` in the video's), or a comment says why it can't happen.
- **A number has a name, or a comment with its standard** (`SMPTE ST 2084`), and the names are the standard's.
- **The feature works without the shader**, as [some renderers have none](architecture.md#renderers): the CPU does the
  same with the same numbers, and a test compares the two on every renderer that starts (as `VideoShaderTest` does).

*Its text:*

- **The file starts with what it draws, which C++ fills its constants, and which module is made of it.**
- **One shader with modes, not one for each**: every app that links the feature has each shader in every form.
- **What two shaders share is a module** in `src/imlui/image/shaders/`, for `import`; nothing is copied. Not before there
  is a second one.
- **The entry is `main`, marked `[shader("fragment")]`** (**checked**). The names are as in
  [C++](../CODE_STYLE.md#naming), and a function is small and named for what it returns.
- **It runs for every pixel of every frame**: each plane sampled once where that will do, and what is the same for all
  pixels worked out in C++. A branch on a constant costs next to nothing.

*Adding or changing one:*

1. A new one: `imlui_add_shader(shaders/<name>.slang MODULE <module> NAMESPACE <namespace> OUTPUT <file>.cppm)`, a file
   `OUTPUT` with its `export module` line (the feature's sources are found when CMake configures), a
   [`PictureShader`](architecture.md#renderers) of the module's constants, and a line in the table above.
2. Build `imlui_shaders`. The module it writes is never edited, and goes into the same commit as the source.
3. Run the shader's tests and `shaders.current`, and build `imlui_shaders_check`.

A new rule that a program can check goes into `tools/lib/shader_rules.cppm`, with a case in `tests/shader_rules_test.cpp`
(headless, no compiler) and a shader in `tests/shaders/refused/`, which `imlui_shaders_check` compiles. The shaders in
`tests/shaders/taken/`, the example above among them, have to compile.

#### Fonts made for the skins

**The arrows.** `external/fonts/Inter-Arrows-<face>.ttf`, one for each face of Material and Fluent, are made by
`tools/fonts/subset_inter_arrows.py` from the variable Inter of [google/fonts](https://github.com/google/fonts)
(`ofl/inter/`, version 4.001), in the same way as Selawik's companions below:

```sh
python tools/fonts/subset_inter_arrows.py "<download>/Inter[opsz,wght].ttf" external/fonts
```

`FluentFontsTest.BothDesignsDrawTheArrows` checks the result.

**Selawik's companions.** `external/fonts/NotoSans-Regular.ttf` and `NotoSans-Semibold.ttf`, the letters the Fluent
faces lack, are made by `tools/fonts/subset_noto_sans.py` from the variable Noto Sans of
[google/fonts](https://github.com/google/fonts) (`ofl/notosans/`, version 2.015). It finds the weight and the scale that
match each Selawik face and prints them. For another range of characters, add it to `RANGES` there, download the font
into an empty folder of its own and run

```sh
python tools/fonts/subset_noto_sans.py "<download>/NotoSans[wdth,wght].ttf" external/fonts
```

`FluentFontsTest.FluentDrawsOtherLanguages` checks the result.

**The Fluent icon subset.** `external/fonts/FluentSystemIcons-Regular.ttf` and `.codepoints` are made, not
downloaded: `tools/fonts/subset_fluent_icons.py` (Python 3 with fontTools, `pip install fonttools`; a dev-time
script, not part of the build) keeps the 16, 20 and 24px Regular glyphs of two lists of Fluent names, the ones the Fluent skin
draws (`FluentSkin::iconNames()` in `src/imlui/skin/fluent/fluent_skin.cppm`) and the common ones bundled for apps
(`tools/fonts/fluent_icons.txt`), re-encodes them from U+E000 and writes both files. After changing either list,
download Microsoft's font and its name map (`fonts/FluentSystemIcons-Regular.ttf` and `.json` of
[microsoft/fluentui-system-icons](https://github.com/microsoft/fluentui-system-icons), into an empty folder of their
own) and run

```sh
python -I tools/fonts/subset_fluent_icons.py <download>/FluentSystemIcons-Regular.ttf \
    <download>/FluentSystemIcons-Regular.json src/imlui/skin/fluent/fluent_skin.cppm tools/fonts/fluent_icons.txt \
    external/fonts
```

Download them from the commit the bundled subset was made from
(`a3de63245b4fa49c30e20d9838593a105affe774`) unless you mean to update every glyph: a later commit may redraw icons the
font already had. It fails on a Fluent name without a 16, 20 or 24px Regular icon. `FluentFontsTest.BundlesTheCommonFluentIcons`
and `FluentFontsTest.TheSkinsIconsHaveEveryDesignSize` check the result, as does the skin test kit.

### Package tests

`tests/package/` checks that an app can consume imlui each way [Getting started](getting-started.md#1-adding-imlui-to-your-project)
describes. `tests/package/consumer/` is a minimal app (`main.cpp`, `src/resources/` embedded as
`imlui.embedded.consumer`, `src/pak/` as `consumer_data.pak`, its own `CMAKE_RUNTIME_OUTPUT_DIRECTORY`, every helper)
whose `CMakeLists.txt` adds imlui as `IMLUI_CONSUMER_MODE` says. `tests/package/run.cmake` configures and builds it
with this build's generator, compilers and build type, then runs it alone in an empty folder with
`IMLUI_DEV_PATHS=0` and `IMLUI_EXIT_AFTER_FRAMES=5`; its `main.lua` asserts that `imlui:/`, `imlui:/fonts/` and the
archive are mounted, and that scripts get the whole `debug` library only when imlui was added as source (the app's
`IMLUI_DEV_PATHS`, ON there), never from the installed package (`IMLUI_CONSUMER_FULL_DEBUG`, set by `run.cmake`). It
must exit with 0 and log no error.

Added as source (`package.subdirectory`, `package.fetchcontent`), the consumer also builds `consumer_gtest`
(`gtest_test.cpp`, one GoogleTest test of an imlui function) against `imlui::gtest_main`, without
`IMLUI_BUILD_TESTS`; its `CMakeLists.txt` checks that imlui's GoogleTest targets are `EXCLUDE_FROM_ALL` there (built
only because the test links them), and `run.cmake` runs it and expects `[  PASSED  ] 1 test.`.

In every mode the consumer also builds programs from `skins_check.cpp` that check the skins a program links
(`imlui_set_skins`): `consumer_skins` chooses `fluent material` (both registered, Fluent the default design, both icon
packs), `consumer_material` Material only, `consumer_fluent` Fluent only (no Material design or icons),
`consumer_plain` the app's own skin, and `consumer_no_skins` `none` (no skin, design or pack). Added as source, it
also builds `consumer_ui_tests`, declared before the app with `imlui_add_ui_tests(consumer_ui_tests APP consumer)`, which
must take the app's `SKINS material fluent` when `imlui_add_app` chooses them (Material the default, both packs). `run.cmake`
runs them and expects 0. The consumer app itself names `SKINS material fluent`. With imlui added by
`add_subdirectory` or `find_package`, `run.cmake` also configures the consumer in a folder of its own with
`IMLUI_CONSUMER_UNCHOSEN=ON`, which adds `consumer_unchosen`, a plain `add_executable` linking `imlui::imlui` without
choosing: the configure must fail with the error that names it and shows `imlui_set_skins(consumer_unchosen
material)`.

| Test (label `package`, but `install` for the two that build no app) | imlui added with |
|---|---|
| `package.subdirectory` | `add_subdirectory(<this checkout>)`, in an app that has its own SDL3 (added before imlui: imlui must use it), `IMLUI_CONSUMER_OWN_DEPS` |
| `package.fetchcontent` | `FetchContent_Declare(imlui SOURCE_DIR <this checkout>)` + `FetchContent_MakeAvailable` (a `GIT_REPOSITORY` works the same: `-DIMLUI_GIT_REPOSITORY=<url> -DIMLUI_GIT_TAG=<rev>` on the consumer) |
| `package.install` | not an app: `cmake --install` of this build into `build/<preset>/tests/package/prefix`, the fixture of the three below |
| `package.licenses` | not an app: `tests/package/licenses.cmake` checks that prefix's `share/imlui/licenses/`: imlui's, each vendored library's and each font's license, every one with license text, and Lua's (`lua.txt`) the notice at the end of `external/lua/lua.h` as it stands |
| `package.find_package` | `find_package(imlui 0.1 CONFIG REQUIRED)` on that prefix; the app is configured with `IMLUI_DEV_PATHS=OFF`, so the executable carries everything |
| `package.fetchcontent_find` | `FetchContent_Declare(... FIND_PACKAGE_ARGS 0.1 CONFIG)`: fails unless it took the installed package |

They're slow the first time: each consumer builds the whole library (add_subdirectory, FetchContent) or compiles the
installed modules' BMIs again (find_package), a few minutes in all. Their build folders
(`build/<preset>/tests/package/<mode>/`) are kept, so later runs only rebuild what changed. They run one at a time
(`RUN_SERIAL`). `ctest --preset clang-debug -L package` runs the consumer builds (with `package.install`, their
fixture), `-LE package` everything else, and `-DIMLUI_PACKAGE_TESTS=OFF` leaves them out. `package.install` and
`package.licenses` build no app and open no window, so they're labelled `install`, not `package`: the `-headless`
presets, and so [CI](#continuous-integration), run them; `-L "package|install"` runs all six. They aren't added with a multi-config generator, and the two install
tests need `IMLUI_INSTALL=ON`. A sanitizer build (`clang-asan`) has only `package.subdirectory`, without the app's
own SDL3 but with `IMLUI_SANITIZERS` passed on: the consumer sets nothing else, so it checks that linking
`imlui::imlui` gives the app's targets the flags importing imlui's modules needs.

### Comparing the renderers

The [headless frame harness](#the-headless-frame-harness) has no GPU, so what the two renderers
([Renderers](architecture.md#renderers)) draw is compared on screen, by `tests/compare_renderers.ps1` (Windows,
PowerShell 7, a desktop session). It runs an app once per renderer with `IMLUI_RENDERER`, by default the test host
on `tests/data/renderer_compare.lua` (a still page: text at several sizes, icons, controls, images filtered and
nearest, a Canvas, a Plot), finds the process's window, puts it on top without activating it, copies its client area
from the screen, and compares each screenshot with the first: the largest channel difference, how many pixels differ,
and the mean brightness, which a gamma or sRGB mistake would move. It writes the screenshots and a diff image per pair
(red where they differ) to `build/<preset>/renderer_compare/`:

```sh
pwsh tests/compare_renderers.ps1 -Exe build/clang-debug/bin/imlui_smoke_host.exe
pwsh tests/compare_renderers.ps1 -Exe build/clang-debug/bin/imlui_smoke_host.exe -Renderers opengl,gpu -Script my_page.lua
```

It exits with 1 when a renderer didn't run as asked (the window logged `renderer X instead of Y`, or no `renderer:`
line, or not the one asked for: it would compare another renderer with the first; or a name isn't a renderer), or
when a screenshot differs from
the first in more than `-MaxDifferingPixels` pixels (200, by more than 2 in a channel) or by more than
`-MaxBrightnessDelta` (0.5) in mean brightness; 0 otherwise. On Windows 11 the expected result is about 20 differing
pixels, all in the window's rounded corners (the compositor's), and the same mean brightness: Direct3D 12 and Vulkan
draw what OpenGL does. It isn't a ctest: it needs the screen to itself for a few seconds.

### Startup timeline

How long a program takes to show its window, and what it holds then, phase by phase: run it with
`IMLUI_STARTUP_TIMES=1` (any build; nothing is measured without it). `imlui.platform.startup` keeps a mark at the end
of each phase (`startup::mark("fonts")`: the milliseconds since the process was created, from the OS's creation
time on Windows, so the loader counts too, and the private bytes then), and the engine logs them once the first frame
is on screen, then the memory once more 3 s after the window opened. Lines from a release build of a small
app (December 2026, an RTX 5070 Ti, the machine quiet, started from a shell):

```text
startup timeline (ms since the process started; the phase's own time; private bytes after it):
      39.7    +39.7     1.7 MB  the OS's loader (DLLs), until the static initializers
      39.9     +0.3     1.8 MB  until defaultConfig (the loader, static initializers)
      40.4     +0.4     1.8 MB  defaultConfig (resources mounted)
      40.4     +0.0     1.8 MB  until Engine
      41.0     +0.6     2.3 MB  element types registered
      41.0     +0.0     2.3 MB  main until Engine::run (config, types)
      41.2     +0.2     2.3 MB  until Window::create
      58.2    +17.0     3.2 MB  SDL_Init (video)
      59.3     +1.0     3.8 MB  system colors, locale, content scale
      64.3     +5.1     5.0 MB  fonts
      70.4     +6.0     8.1 MB  icons
      70.4     +0.0     8.1 MB  default theme
      70.7     +0.2     8.2 MB  Lua state, libraries, natives
      74.8     +4.1     8.9 MB  imlui.lua (the DSL)
      76.7     +1.9     9.9 MB  script loaded
      77.1     +0.4     9.9 MB  memory counted (the timeline's own cost)
      88.0    +11.0    10.0 MB  SDL_CreateWindow
     272.7   +184.6    96.2 MB  GPU device (made on its own thread from 59.0 to 272.6 ms)
     277.6     +5.0    98.4 MB  swapchain (SDL_ClaimWindowForGPUDevice)
     277.7     +0.0    98.4 MB  ImGui's SDL_GPU backend
     279.5     +1.8    99.9 MB  window set up (size, theme, title bar)
     281.0     +1.6    99.9 MB  window shown
     293.6    +12.6   106.8 MB  first frame built (layout, render)
     296.2     +2.6   107.3 MB  first frame presented
memory before the window (no graphics driver yet) (77.1 ms): private 9.9 MB, private working set 6.5 MB, heaps 5.5 MB
memory at rest (3290.9 ms): private 111.4 MB, private working set 53.9 MB, heaps 18.1 MB; of them the font atlas
0.2 MB, the Lua heap 0.6 MB, 0 images 0.0 MB, 1 ImGui textures
```

Read it as: imlui's own work, from `main` to the script loaded, is about 35 ms and 8 MB; the
graphics driver's is most of the rest. Creating the Direct3D 12 device takes 210 to 280 ms and adds about 86 MB of
private bytes (the driver's, committed but mostly never touched: the private working set at rest is 54 MB), which is
why it is made on a thread of its own ([Renderers](architecture.md#renderers)): here from right after `SDL_Init`, as
with `IMLUI_RENDERER` set; without, from the script loaded; the swapchain
and the first frame (the backend's pipelines, buffers and the font texture) add 11 MB more. Of the 18 MB in the heaps at rest, 5.5 MB were
there before the window; the driver and the first frames took the rest from the same heaps.

The first line, the time until the program's first static initializer, is the OS's and grows with the executable's
size: on this machine (Windows 11, Defender on) a C program reaches `main` in 11 ms with imlui's system DLLs, and in 36
ms with 8 MB of initialized data added (the same 8 MB uninitialized: 10 ms), at every start, not only the first. The OS
reads the whole file each time, about 3 ms per MB, which is 25 ms of the 8.6 MB app's 40: one more reason for the
[size budget](#size-budget). What a phase costs in
memory is the allocator's commits as much as the data (the icons' two fonts are 0.5 MB together).

Measure the median of 5 to 9 runs on a quiet machine: another build or a game on the GPU doubles every number, and
the device's time varies by 50 ms between runs. Start the program directly (a shell's `timeout 5 app.exe 2> log`),
not through PowerShell's `Start-Process`, whose own start adds 100 to 300 ms before the process exists.
`SDL_WINDOW_ACTIVATE_WHEN_SHOWN=0` keeps the windows of repeated runs from taking the focus. `SDL_GPU_DRIVER=direct3d12`
(an SDL hint) makes the same device without the background thread: an A/B of it on the same build.

A phase worth a mark of its own gets one where it ends (`import imlui.platform.startup;`); a mark is a no-op when the
timeline is off, and the marks stop once the timeline was logged. Marks come from the main thread only: work on
another thread reports its own start and end through `startup::now()`, as the background device does.

### The headless frame harness

Tests that render use `imlui::test::HeadlessFrame` (`import imlui.test.headless_frame;`, `tests/support/headless_frame.cppm`).
The harness itself is `imlui::testing::HeadlessFrame` (`imlui.testing.headless_frame`,
`src/testing/imlui/testing/headless_frame.cppm`) in the library `imlui_testing` (`imlui::testing`), which only test
executables link (the UI test runner, `imlui.testing.ui_tests`, is built on it): it mounts the library's files through
`imlui.embedded.imlui` (their source folders in a dev build, the embedded copies otherwise) and the UI test library at
`imlui:/uitest/`, unless `Options::mountLibrary` mounts them otherwise, and with `Options::overlays` renders
`ui.__overlays` after the tree, like the engine. The test wrapper derives from it and keeps the options the tests
pass, `embedded` among them: without it, the library's files come from the source tree (`IMLUI_RESOURCES_DIR`,
`IMLUI_FONT_DIR`). `tests/CMakeLists.txt` builds every `tests/support/*.cppm` into `imlui_test_support` as a public
`CXX_MODULES` file set, so test files import it like any module (they still include only `<gtest/gtest.h>`).

| Member | What |
|---|---|
| `HeadlessFrame{}` / `HeadlessFrame{{.width = ..., .height = ..., .deltaTime = ..., .builtins = true}}` | Creates an ImGui context with no window, backend or GPU (`RendererHasTextures`, so fonts aren't prebuilt; `RendererHasVtxOffset`, so a window may hold more than 64k vertices, like the OpenGL 3 backend), a `TypeRegistry` and a `Renderer`. It mounts `imlui:/` on `IMLUI_RESOURCES_DIR` (`src/resources/`) and `imlui:/fonts/` on `IMLUI_FONT_DIR` (`external/fonts`), or the library's embedded files with `.embedded = true`, and loads the Roboto text fonts and the icon fonts (Material Icons, Fluent UI System Icons) through those resources into the context, like the engine, so the widgets measure and draw as in the app; tests don't load fonts themselves. `builtins` registers the built-in element types first, like the engine. `fullDebug` gives the test scripts the whole `debug` library (`NativeHooks::fullDebug`, as `EngineConfig::fullDebugLibrary` does in an app); without it they get `debug.traceback` alone, as shipped, in every build: for the tests that use it to reach what the DSL and C++ hide. `checkProps` (on with `fullDebug`) warns about the props an element's type doesn't take, as a dev build does, and `firstWarning` says which of the warnings to log. Frames don't apply a pending theme: call `applyPendingTheme()` between frames to apply one (it also switches the theme's fonts; see `fonts_test.cpp`); the harness sets the default theme back when it goes (see the isolation notes below). |
| `registerType<T>(name)`, `renderer()`, `types()` | Register element types before the Lua state starts; the renderer (window title) and the registry. |
| `resources()`, `loadedResources()` | The harness's `Resources`: mount more (`app:/` on a `test::TempDir`) before the state starts. The names the Lua state read or loaded. |
| `images()` | The harness's `ImageCache`, which `Image` elements draw from (decoding from `resources()`). Its textures stay `WantCreate`: there is no backend. `renderFrame` ends with its `collect()`, like the Engine, so the byte budget applies. Without a backend the pixels stay in the texture (they're freed only once a texture's status is `OK`; a test that pretends an upload sets it). It decodes synchronously unless a test calls `setAsync(true)`; then `waitForPending()` waits for the background decodes and takes their results (they also post a frame request, one for the results the main thread takes together: `clearPosted()` afterwards). Test images live in `tests/data/` (`IMLUI_TEST_DATA_DIR`): mount `app:/` on it, or copy one into a `TempDir` with `write`. |
| `run(code) -> std::string` | Runs Lua in the UI script environment (`ui.env`: constructors, `state`, `bind`, ids, `ui`), starting the state on first use: the registered types, the real `imlui.native` with empty host hooks, the painter library, the resource loader and `imlui:/imlui.lua`. Returns the error message, `""` on success: `ASSERT_EQ(h.run("..."), "")`. Assignments to free names stay in the environment. |
| `textureBackend`, `keepTextures`, `afterRender`, `textures()` | `textureBackend` plays a backend's part with the textures after each frame (ids, statuses, destruction; the leak suite uses it); `keepTextures` keeps a CPU copy of each texture it creates or updates, as a GPU would hold it, and `textures()` serves them by id to `imlui::testing::rasterize` (`imlui.testing.rasterizer`, the CPU rasterizer of the UI tests' screenshots: see [UI tests](ui-tests.md#screenshots)). `afterRender` runs right after each frame's `ImGui::Render`, while `ImGui::GetDrawData()` holds the frame: where a test rasterizes it. |
| `renderFrame(name)`, `renderFrames(name, n)` | One ImGui frame each (time advances by `deltaTime`): runs `ui.__tick` (timers, `onFrame`), then renders the element held by `name` in a full-display window, inside `luaui::renderProtected` like the engine (an escaped Lua error is reported and ImGui recovered). Events queued before (`native.injectKey`, `native.injectMouse`, `ImGui::GetIO()`) are seen. |
| `click(root, x, y, framesAfter = 1)` | A left click at `(x, y)` (screen pixels) while rendering `root`: move, press and release through `native.injectMouse`, a frame after each, then `framesAfter - 1` more. Render one frame first on a fresh tree, so the window exists to be hovered. |
| `instance<T>(name)` | The C++ instance of the element held by `name`, synced like a parent's `Frame::Child::as<T>()`. |
| `state()`, `frames()` | The Lua state and the number of frames rendered. |
| `reload(code = "") -> std::string` | A hot reload as the Engine does it: a new Lua state (types and singletons installed) runs `code`; on success it replaces the old one (closed: its elements die), else it is closed and the old one stays, its singletons pointed back at it. Returns the error, or `""`. |
| `Options::textureBackend` | Plays a renderer backend's part with the textures after each frame (created, updated, destroyed once unused), so textures ImGui or the image cache drop are really destroyed. Off by default; the leak suite turns it on. |
| `time()`, `advanceTime(seconds)` | The harness replaces the app clock (`imlui.runtime.clock`) with a simulated one that starts at 0 and advances by `deltaTime` at the start of each frame. `advanceTime` moves it between frames, like the app idling (the next frame's ImGui `DeltaTime` includes the idle time, as with a backend). `ui.time()`, the timers, `Timer`, the snackbar and the frame requests all run on it. A wait for a device or another thread (`DeviceWait`) needs real time as well, which `advanceRealTime(seconds)` (`imlui.runtime.clock`) has pass at once. |

Script errors go to `luaui::errors()`, which the harness clears when it's created and destroyed. One harness at a
time (ImGui's context, the font pointers and the error list are global; every harness loads its own fonts).

What one test leaves must not reach the next (the suite runs ~2000 tests in one process, in any order with
`--gtest_shuffle`). The harness isolates the global state that every test touches:

- **The platform's input.** It starts and ends with `pointer::reset()`, `touch::reset()` and `keyboard::reset()`
  (pen samples, fingers, a touch gesture or fling, the on-screen keyboard), as a new process would; a new Lua state
  already drops the injected finger, pen, safe area, keyboard, permissions and notifications (`registerNative`).
- **The theme.** It is global (`imlui.theme.theme`): a harness that applied a theme, or left one pending, sets the
  default theme back when it goes (`setTheme(Theme{})` and `applyPendingTheme()` in its context). A test may still
  restore it itself; the harness only does so when the theme changed.
- **Per-context stores.** A store kept outside the ImGui context (the layout cache, the animated values, the Back
  press taken on a frame, the keyboard's reveal, the docking names, ...) tells contexts apart by `contextKey()`
  (`imlui.runtime.context_key`), never by the context's address: the allocator often places a harness's context
  where the last one was, and a store that compared addresses took the new context, whose frames count from 0
  again, for the old one. The harness calls `forgetContext()` before it destroys its context. A new store keyed by
  context uses `contextKey()` too.

The harness doesn't touch what a test registers by name. A fixture that registers a skin (`registerSkin`, the
example skin's `registerFlatSkin()`) or runs a script that registers a Lua design (`registerDesign`) makes a
`test::ScopedSkins` (`imlui.test.scoped_skins`) its first member: when it goes it clears the Lua designs and removes
the skins registered since it was made (`unregisterSkin`), with the design under each one's name, so a test that
lists the skins and designs (`linked_skins_test.cpp`) sees only the linked ones.

ctest runs each test in a process of its own (`gtest_discover_tests`), so it doesn't see a test that only fails after
another one: run the whole executable (`build/clang-debug/bin/imlui_tests.exe`, with `--gtest_shuffle` too) before
merging something that keeps state between tests.

Hunting a leak between tests: run the suite with `--gtest_shuffle --gtest_random_seed=<n>` (and `--gtest_repeat`), and
bisect the tests that run before the failing one with `--gtest_filter` (whole suites first, then single tests) until
one test alone before it makes it fail.

A test that checks memory going back to the OS doesn't compare the process's private bytes (`platform::privateBytes()`)
before and after: they hold what earlier tests left for the OS to take back late. A `gl` test that made a GPU device
(`gpu_texture_uploads_test.cpp`) leaves 75 to 110 MB of the graphics driver's mappings, which the OS unmaps about 6 s
after the device went, with no thread of the process; a measurement in that window sees the private bytes fall by
that much. Compare `platform::heapCommittedBytes()` instead (what the heaps hold from the OS, free space they haven't
given back included), with the private bytes only where it is nullopt, as `ImageCache.EvictionGivesTheMemoryBack`
does.

Two test elements in `tests/support/` are shared by the element tests; register them under any name
(`h.registerType<test::LastItemProbe>("Probe")`):

| Module | Class | What |
|---|---|---|
| `imlui.test.last_item_probe` | `test::LastItemProbe` | Renders its children and remembers the rect of the last visual one (`min()`, `max()`, `size()`, `center()`), so a test knows where to click. |
| `imlui.test.render_counter` | `test::RenderCounter` | A 10 x 10 dp box that counts its renders (`renders()`) and remembers the draw list of the ImGui window it last rendered into (`drawList()`). |

Tests of worker threads (`background_test.cpp`, `run_async_test.cpp`, `live_test.cpp`, `future_test.cpp`) wait with
`test::PostWaiter` (`imlui.test.post_waiter`): it installs the post wake handler, and `runUntil(pred)` runs the
main-thread queue until `pred()` holds, woken by the posts (a post wakes only an empty queue, and `runUntil` empties it before it waits); `waitForPosts(n)` waits for `n` wakes without running. No sleeps or
busy loops: workers signal with latches, condition variables and stop tokens. `async_stress_test.cpp` races them for
the sanitizers: objects dying while their `runAsync` jobs spin, report progress and hold stop callbacks; `Task::cancel`
from two threads against the jobs' ends (each task ends exactly once); the pool shut down while other threads queue
work (every task destroyed once); promise copies settling and reporting from several threads; main-thread cancels
against settling futures; `Live` writers against their owner's death. Their outcomes vary; the checks hold for every
interleaving.

`keyboard_test.cpp` covers the on-screen keyboard without a device: `textInputProperties` (SDL's type,
capitalization, autocorrect and multi-line, Android's input type and IME options, for each `InputType`, passwords and
PINs, the overrides, the action keys, a `TextArea`), what the field being edited asks for (`keyboard::requested()`:
a `TextField`'s props, a `TextArea`, a `SpinBox`), the Next action moving the focus past a read-only field and ending
the editing on the last one, `native.injectKeyboard` ending the work rect above it (`keyboardInset()`, `safeArea()`
without it), the field scrolled above the keyboard (also the last one of a `ScrollView`) and left alone when the user
scrolls away until it is typed in, the system's hide ending the editing, and a tap on the field being edited asking
for the keyboard. It resets `keyboard::reset()` around each test. `web_keyboard_test.cpp` covers a browser's: the page's
field and a `TextField` kept the same (`TextMirror`) while either changes, and the change between two texts.

`pointer_input_test.cpp` covers pen and touch through `native.injectTouch` / `native.injectPen`: touch drags
scrolling a `ScrollView` and a `ListView` (the pressed button not clicking), a tap clicking, the fling and a press
stopping it, a `Slider` in a scroll view waiting for the drag to decide (and a tap applied on release), the mouse and
the pen not drag-scrolling, the pen driving a slider and a button, a `Canvas`'s mouse, pen (pressure, tilt, eraser,
barrel, three samples in one frame) and finger strokes, a pen stroke that starts beside it, the two-finger gesture,
a canvas in a scroll view keeping its finger, one hidden during a stroke that is lifted meanwhile, the painter's pen
fields, `native.pen()` / `native.touches()`, the
injectors' argument checks, and `imlui.input.pointer_input` itself (one sample per pen update, the frame a sample
belongs to, fingers and the system pinch). It resets `pointer::reset()` and `touch::reset()` around each test (both
are global, like ImGui's context). `touch_gestures_test.cpp` drives the follow-ups the same way: nested scroll views
handing a drag and a fling on at their end (and a view across the drag staying out of it), the overscroll (its
rubber band and bound, dragging back, the spring back and its frames, the end of the content, a fling's bounce, the
wheel not overscrolling) and how it is drawn (a `DrawMarker` test element compares where it was drawn with where it
was laid out: stretched from the pulled edge by default, shifted with `"bounce"` and under Fluent, not at all with
`"none"`), a zoomable `ScrollView`'s pinch (the zoom, the point under the fingers kept, the range, no click, a
two-finger pan, a view that isn't zoomable, the system pinch, a `Canvas` keeping its pinch) and its Ctrl + wheel zoom
(`native.injectKey` holding Ctrl, `native.injectMouse`'s wheel: about the mouse, in and out and by a fraction of a
notch, the range, no scrolling while Ctrl is held, Ctrl + Alt, nested zoomable views, a view that isn't zoomable), and a `Canvas`'s
`onPointerHovered` / `onPointerLeft` (the pen's hover samples, a press and a lift, leaving the canvas and the range;
the mouse), the pen's distance, slider and tangential pressure, and the hover samples of `imlui.input.pointer_input`.
`scroll_view_position_test.cpp` covers a `ScrollView`'s position from a script and its scrollbars: `contentX` /
`contentY` following the wheel and setting the scroll (bound or not, clamped and written back, NaN ignored, no frames
asked for once settled), `scrollTo` / `scrollToTop` / `scrollToBottom` (also before the first render), a position set
with a `zoom` landing once the content grew, a position stopping a fling, a `ListView`'s `positionViewAtIndex` and
`scrollTo` replacing each other, the horizontal scrollbar shown only for content wider than the view (not for a frame
while its room shrinks), and the plain wheel over a row that scrolls only sideways scrolling the row (both ways, the
page left alone) until its end, where the page takes it.

`frame_test.cpp` (Frame, child handles, re-registration, unknown types), `element_test.cpp`
(`componentComplete`/`render` lifecycle, lazy sync, built-in defaults, Escape closing a `Dialog` and a
`ModalNavigationDrawer` through `native.injectKey`) and one `elements_<family>_test.cpp` per element family
(windows, layout, navigation, controls, inputs, data, system) use it. So does `culling_test.cpp`
([culling](architecture.md#culling): bindings of culled children don't run, positions and the scroll range are the
same with culling on and off, also on the first frame after a scroll, a `Timer`, a `Dialog`, a focused `TextField`
and nested `ScrollView`s out of view, no settle frames while scrolling, `cull = false` and `ui.setCulling`).

## Review checklist

Before a change merges:

- `pwsh tools/check.ps1` passes (with `-Tidy` when names changed), and the `gl` tests on a desktop
  (`ctest --preset clang-debug`) when rendering or the Engine changed; `clang-release` builds (other warnings).
- **Memory: owned or bounded.** Every new per-ID or per-element structure (a map keyed by an element, an ImGui ID, a
  key or a path; a cache) is owned, released when its element dies (`windows::Owner` / `Element::ownedState()`, a
  member of the element), or bounded (LRU, age, cap, budget), and registered with the cache registry
  (`imlui::diag::registerCache`, see [Memory stats, the overlay and leak warnings](#memory-stats-the-overlay-and-leak-warnings));
  a never-deleted singleton is made by `platform::newUntilExit<T>()`. C++ holds no strong reference to a Lua value that can refer back to its C++ owner (a `LuaFunction` kept with the
  element table, a weak handle). See [Memory: owned or bounded](../CODE_STYLE.md#memory-owned-or-bounded).
- **Anonymous-namespace names are unique across modules.** A type, function or variable declared in a module's
  anonymous namespace has a name no other module's anonymous namespace uses in the same enclosing namespace (common
  ones such as `registered`, `Entry`, `state()` and `clear` are taken): grep `src/` for it. A clang bug makes
  an importer of a full BMI (an installed imlui) emit some of them again under its own name, so two of one name clash or
  become one object. See [the rule](../CODE_STYLE.md#interface-first-implementation-in-the-private-module-fragment).
- A new kind of UI churn (an element that opens windows or popups, a cache, a timer source) has a leak suite scenario
  ([The leak suite](#the-leak-suite)); the exit-time leak report stays empty.
- Docs updated in the same change ([Changelog](changelog.md), the reference pages, this page for build or test
  changes).

## Benchmark

`imlui_bench` (`tests/bench/`) measures big UIs headlessly. It renders the stress scenarios of
`tests/bench/stress.lua` (the gallery app's stress page: `tiles`, a `Grid` of `Card`s; `controls`, a `Column` of
`Row`s of eight bound controls; `eager`, the same rows built by the script itself, without a `Repeater`, so its
`build` is the constructors' time for 8 elements a row; `listview`, ten `ListItem`s per count unit; `table`, a hundred `Table` rows per count
unit; `nested`, cards with stacks eight deep; `plots`; `cards`, a `Grid` of elevated `Card`s, each drawing its shadow
every frame; `rectangles`, count small rounded `Rectangle`s laid out on top of each other and moved by bound
`offsetX`/`offsetY`, and `cardboxes`, the same squares as filled `Card`s; `loader`, `controls` with a `Loader` whose item function builds a new `Text` on every call, so an item is
dropped every frame while the page's `Timer` ticks; `items` and `itemskey`, a `Repeater` over a Lua table of count
small item tables (static `Text`s) without and with a `key` function, so its frames are the `Repeater`'s walk over an
unchanged model; `scroll`, a `ScrollView` 600 dp tall of count static `Text`s built by the script, scrolled on by
40 dp on every `anim` frame, so its frames are the stack's walk over a long page's children, most of them
[culled](architecture.md#culling) (`--count 10000` for a long page); `stdlib`, a `Grid` of small `Text`s whose bindings call `math`,
`string.format` and `tostring`, built in `page.lua` so their free names are looked up as an app script's are) through the [headless frame harness](#the-headless-frame-harness)
in a 1180 x 820 display (`--size`), each inside a page-like `ScrollView`, under the default design (`--design fluent`:
another design's look, `theme { design = ... }` before each scenario). Per scenario and count it prints the time to build the
tree (`build`: `ui.__load` of `tests/bench/page.lua`, the page script, as an app loads its main script, so the
constructors; a `Repeater` builds its delegates on its first frame, so they count in `first`), the
first frame, and the median, mean and max time per frame over 100 frames (after 10 to settle) twice: `anim`, with a
`Timer` that changes a value every item reads through a binding on every frame, and `idle`, with nothing changing (a
forced frame: what any redraw costs). The max shows the longest frame, where a garbage collection that ran in one
step (the atomic step of a collection cycle with a large heap) or a slow first use would show. `resize` is the median and max over 100 frames whose display width changes by a few
pixels each (a live resize drag), each rendered again while its layout was stale, up to 3 passes, as the Engine does
after a size change ([frames after a size change](architecture.md)); `stale` is how many of them were stale on their
first pass (shown a frame late without the extra passes) and `passes` the passes per frame. `vertices` is ImGui's
vertex count of the last frame. The list-model scenarios
(`model`, `modelkey`, `luarows`, `luarowskey`) print a table of their own: one `ListView` of `--rows` rows (100 000 by
default) of `ListItem`s, from a C++ [`VectorModel`](extending.md#list-models) without and with keys, or from a Lua list
of row tables without and with a `key` function; `build` is filling the rows and building the tree, then the first
frame, the steady frame (median), the frame after one visible row changed and the frame after a row was inserted at
the top (medians), each with the delegates it built. `modelend` is `model` scrolled to the end (where a list that
added the heights up from the first item paid for every row above the view), `modelsparse` the same with a delegate
only for every 10 000th row (`nil` for the others: long runs of rows that take no space). `drop`, not in the default
list, measures memory instead: per count it builds `controls` (eight elements a row), renders it, replaces it with
an empty `Column` (a page left) and collects the garbage, then calls `lua::trimMemory` as the Engine does at the start
of a frame ([Lua memory](architecture.md#lua-memory)); it prints the process's private MiB fresh, at the peak, after
the drop and after the trim, the Lua heap at the peak and after the drop, and the pool's reserved MiB after the trim.
Run one count per process (`imlui_bench drop --count 10000`): the private bytes of an earlier one stay.
On a busy machine, compare two builds interleaved (A, B, A, B, ...) over several runs and take medians, each run pinned
to one core at a raised priority (`start /affinity 4000 /high`), since a first frame is a single measurement. It is built with the tests when imlui is the top-level project
and never run by ctest. Take numbers from a Release build:

```sh
cmake --preset clang-release
cmake --build --preset clang-release --target imlui_bench
build/clang-release/bin/imlui_bench                                  # every scenario at counts 1000 and 5000
build/clang-release/bin/imlui_bench controls listview --count 1000   # some scenarios, one count
build/clang-release/bin/imlui_bench nested --count 100,1000 --frames 300 --warmup 20 --size 1920x1080
build/clang-release/bin/imlui_bench cards --count 200 --design fluent --size 1600x3200   # every card in view
build/clang-release/bin/imlui_bench rectangles cardboxes --count 1000    # a moving shape against a Card
build/clang-release/bin/imlui_bench scroll --count 10000             # a long culled page, scrolled
build/clang-release/bin/imlui_bench model modelkey luarows luarowskey modelend modelsparse --rows 100000
build/clang-release/bin/imlui_bench drop --count 10000                # memory after leaving a big page
```

A frame here is ImGui's `NewFrame`, `ui.__tick`, the render pass and `ImGui::Render` (the draw lists), without a
backend or a swap. It exits with 1 when a scenario failed or reported a script error. Add a scenario as a builder in
`stress.lua` and its name to `stress.scenarios` and to the default list in `main.cpp`.

### Tried and measured

Changes that were measured and not kept, and costs that were looked at and left, so they aren't tried again blind.
Release builds of `imlui_bench`, interleaved runs pinned to one core, medians; times in ms unless said.

**Steady frames move with code layout.** The `RenderHost` merge measured steady frames 0 to 3% slower, which is real
but code layout, not work: 21 interleaved runs of 300 frames each, median `anim`, the commit before it (07effd7) / the
merge (0435cbf) / a later master (03ec64c): `controls` 5000 0.782 / 0.828 / 0.802, `nested` 5000 1.469 / 1.508 /
1.505, `eager` 5000 0.815 / 0.852 / 0.823, `loader` 5000 0.851 / 0.885 / 0.867 (all ten scenario rows 2 to 6% and 1
to 3% slower, in 13 to 21 of 21 paired runs). A sampling profile of `controls` 5000's steady frames (07effd7 / master)
has the same functions with the same inclusive shares; the exclusive differences are scattered over unchanged code
(`ImGui::GetCursorPosY`, `lua_getmetatable`, `layout::settledSize` up, the key reads `imlui_lua_rawgetkey` and
`lua_type` down), and the `RenderHost` virtual calls don't show. Built both with functions and loops aligned to 64
bytes (`-falign-functions=64 -falign-loops=64`), the difference is gone: master / 07effd7 -2.1 to +0.7% per row,
faster in about half the paired runs. So where the linker puts the hot loops moves steady frames by a few percent
either way; a change that measures within that needs the aligned build (or more scenarios) to tell.

**The per-child skip check.** Each question that reaches the `TypeRegistry` pays for the skip check's frame of calls
(`instanceBox`'s `__native` read, a stamp scan of the element table). A stamp once a frame is not enough: a write
that bypasses `luaui::changes()` (a raw `lua_setfield` from C++, a binding that writes) can land between two
questions of the same frame and must reach the render, and a `__newindex` can't see it (element tables are plain
tables: a write to a field they hold is a raw store). No gain from: a per-element memo of
`Frame::size("width"/"height")`; keeping a render pass's `__type`/`__inline` facts across frames (even unchecked, the
upper bound, it was within noise on `tiles`/`controls` at 5000; a safe version would also need to tell a recycled
table address apart); a `bind(t, k)` read without the pcall for a plain table or `__index` table (a protected call is
a try/catch here).

**What an element's build costs.** Profiled on `eager` 5000 (40 000 elements, 4.5 GHz; a sampling profiler of the
bench's main thread, and cycle counters around each step of `attachInstance`) before a constructor became one C++
call (`types.build`): 1.26 µs per element, of which `types.attach` 0.42 µs (the instance's own constructor 9 ns, its
`sharedDefaults` 1 ns; the userdata 52 ns; inserting into `imlui.anchors` 37 ns and the `imlui.objects` link 11 ns;
the type's name looked up in a `std::map` 37 ns; `__type` with the hash part resized 38 ns; the type's metatable
15 ns; the registry tables found by their names 25 ns), and `ui.element`'s Lua path around it 0.29 µs (Lua function
calls, about 40 ns each). Since then `types.build` is about 60% of the `eager` build (the instances' constructors
4%), the Lua around it (the rows' `state`s, `bind`s, closures and the constructors' own calls) the rest. What is left
per element is in the design rather than in code: the three weak side tables every element is entered in
(`imlui.anchors`, so the box outlives a dropped `__native`; `imlui.objects`, so C++ finds the table from the
instance; `parents`), about 100 ns together plus their share of every collector cycle (`imlui.anchors` is an
ephemeron table); the userdata; and `__type` and `__native` in the table's hash part.

**The box in the element table (taken back out: it patches Lua).** Lua stays stock (the upstream sources,
unchanged), so a gain has to come without patching them. Tried, measured and removed:

- *Step 1*, the box in the element table itself, under a key no script sees (a patch to `luaH_next` that skips it),
  so `imlui.anchors` was gone. 21 runs, master / hidden key: the first frames of `tiles`, `controls`, `nested` and
  `loader` 5000 4 to 6% shorter (42.8 / 41.3, 57.8 / 54.4, 63.7 / 60.5, 56.7 / 54.6), `eager` 5000's build about 5%
  (a bimodal measure: its lower mode 34.7 / 33.1), steady frames the same; memory (`drop --count 10000`) a little up,
  the element tables' hash parts sized for one more key against the side table they no longer fill: Lua heap peak
  76.3 / 77.3 MiB, private peak 91.3 / 93.3.
- *Step 2*, the instance finding its table through its box (`lua::pushuserdata` from the box's address, its user
  value the table; a second patch, in `lgc.c`'s `separatetobefnz`, marked the boxes the collector found
  unreachable, so a table being collected is never handed back; without it nothing tells C++ the box is doomed
  before its `__gc` runs), so elements no longer entered `imlui.objects` either. 21 runs, step 1 / step 2: first
  frames 5000 `tiles` 43.5 / 42.8, `controls` 56.1 / 54.5, `nested` 60.7 / 57.0, `loader` 57.0 / 53.9 (faster in 13
  to 21 of the 21 paired runs), `eager` 5000's build (lower mode) 35.3 / 32.6, steady frames of `loader` 5000 (a
  dropped item per frame) 0.865 / 0.810; memory 77.3 / 76.8 MiB Lua peak, 93.3 / 92.1 private peak (master 76.3,
  91.3), the Lua heap after the drop 5.2 / 4.0 MiB.
- Both together against master: first frames 5000 3 to 12% shorter (`nested` 65.6 / 57.0), `eager` 5000's build 8%
  (lower mode 35.6 / 32.6). Without the first patch the key shows in `pairs` over an element table. Even with both
  the parent had to stay in a side table: a hidden slot holds its value strongly, and a child a script keeps, moved
  out of its parent without a relink, would keep the whole old parent alive (`parent` must stay weak).
- Options weighed for the slot: a `Table` field (8 bytes more for every table, 16 in the pool's 16-byte classes, and
  the collector's traversal, barriers and weak-table clearing patched for it; the field alone, unused, measured
  `drop --count 10000` at 78.4 MiB Lua peak and 96.1 private against 76.8 and 92.1 with both changes), a key in the
  hash part (only element tables pay; the collector needs no change; the one tried), a per-table metatable (the
  shared metatables are what makes element tables cheap).

**No gain on the build**, measured: `types.build` checking its eight not-plain keys in one pass over a small hash
part's slots instead of eight lookups (`eager` 5000's build 34.6 → 35.7, `tiles` 5000's first frame 46.2 → 43.8,
median of 9: noise either way); on the Lua side of a delegate, one shared metatable for the scopes' `ids`, a scope
named without a closure per scope (`what`), a state's watcher and write-count tables made by its first watch or
write, and its `__pairs`/`__len` shared instead of a closure each (`tiles` 64.4 → 69.8, `eager` 81.3 → 83.1, median of
20, within noise); Lua's generational collector (under Lua 5.4; the states now run a tuned incremental mode, which
costs a large Lua list's build about a fifth more: [Lua memory](architecture.md#lua-memory)). A lazily built
`Repeater` would change what it means (all its children exist), so long lists stay `ListView`'s job.

**Standard globals in bindings.** A free name like `math`, `string` or `tostring` in an app script's binding goes
through its environment's lookup (`chunkEnv` in `src/resources/imlui/_dsl/scripts.lua`: a function call, then a
script global, the bound functions, `ui`, `_G`) every time it runs; only `ui` and the bound functions are cached.
Tried: caching the standard names found in `_G` in that cache, invalidated by a script global's assignment
(`ui.env`'s `__newindex`, as today). On the bench's `stdlib` (15 runs, median `anim`): 1.37 → 1.14 at 5000, the upper
bound, since it doesn't keep the semantics. Not adopted, because no write hook can see every shadowing: a `ui.x` of
the same name needs a `__newindex` on `ui` (and `rawset(ui, ...)` bypasses it), and replacing a standard function in
`_G` (`_G.tostring = f`, `_G.print = logger`, `lua_setglobal` from C++) assigns an existing key, which no metamethod
sees, so scripts would keep the old value. A cheaper exact miss (a plain table for the bound functions instead of
`rawget`) measured no gain (1.34): the miss's cost is the `__index` call itself. Worth it only if "standard globals
are read once per script; replace one before the UI scripts load" becomes acceptable.

## Fuzzing

The code that reads bytes it can't trust has fuzz targets in `tests/fuzz/`. Each is one file, `<name>.cpp`,
defining libFuzzer's `LLVMFuzzerTestOneInput`:

| Target | Input | What it checks |
|---|---|---|
| `pak` | a `.pak` archive | `PakMount::fromBytes` (`parsePak`) accepts or rejects it with a reason; every file of an accepted archive reads back at its declared size (zstd decompression in `PackedMount`, a file declaring more than 16 MiB is read only when that read is rejected before allocating: a compressed one whose zstd frame declares another size), and `exists`/`list` work on every folder. |
| `font` | font data | A font `checkFont` accepts is read with stb_truetype the way ImGui reads it (`imlui.fuzz.truetype`, `tests/fuzz/support/`): `stbtt_GetFontOffsetForIndex`, `stbtt_InitFont`, the vertical metrics, `stbtt_FindGlyphIndex` for every code point an `ImWchar` holds (each must map to a glyph the font has), every glyph found but 0 (the glyphs `checkFont` checks, and all ImGui ever loads) with its box and horizontal metrics, the outline of each that ImGui rasterizes (`stbtt_GetGlyphShape`, up to 8192 glyphs), and a bitmap for up to 64 of the glyphs found, spread over the font, as ImGui's `FontBakedLoadGlyph` makes it (`stbtt_MakeGlyphBitmapSubpixelPrefilter` with 2x horizontal oversampling, at a size from 4 to 64px picked by the input's length; a bitmap size ImGui would `IM_ASSERT` on aborts: 0 or less, or more than `fitsAtlas`, `checkFont`'s own limit, allows), with `STBTT_assert` aborting (for CFF fonts the box runs the glyph's charstring). |
| `manifest` | a resource manifest's Lua text | `evaluateManifest` (the sandbox, the instruction and memory limits) returns groups or an error; groups whose `base` stays inside the fixture `tests/fuzz/manifest_root/` are resolved against it (`resolveManifest`, `manifestListing`). |
| `names` | two strings, split at the first newline | Resource names and glob patterns (`imlui.resources.name`, `imlui.resources.glob`): a normalized path or name is a fixed point, a parsed name round-trips through `full()` and has a folder, a resolved name is normalized, `globMatch` agrees with a backtracking reference matcher on inputs up to 12 characters and with plain comparison on patterns without wildcards, and `globRoot` is a prefix of a valid pattern. |
| `markdown` | a `Text`'s Markdown | `markdownSpans`: no span is empty, two next to each other differ, the spans' text is made of the input's bytes in order, and a link's target is a piece of it. |
| `image` | PNG or JPEG bytes | `decodeImage` (stb_image) decodes or fails with a reason; a decoded image has `width * height * 4` bytes. Images over 4096 x 4096 pixels are skipped. |
| `churn` | the choices of the randomized churn | The leak suite's [randomized churn](#randomized-churn) (`tests/support/churn.cppm`) with its choices read from the input instead of a seed: a script of the built-in element types and up to 48 actions on it, run in a fresh headless harness (`tests/support/headless_frame.cppm`, from `imlui_test_support`). A Lua error (but a failing reload's own) aborts, with the script; no samples. Its corpus is random bytes. About 3 inputs a second; on Windows run it with `ASAN_OPTIONS=detect_container_overflow=0` (else ASan reports a `container-overflow` in `std::string` code on the first input: the STL's container annotations, which libFuzzer's runtime on Windows is built without; the replay under `clang-asan` checks them). |

Each target is built two ways (`tests/fuzz/CMakeLists.txt`, `imlui_add_fuzz_target`):

- **Always**, as `imlui_fuzz_replay_<name>`: the target with `tests/fuzz/replay_main.cpp`, which feeds it every file
  of its seed corpus once. The ctest test `fuzz.<name>` (label `fuzz`) runs it on `tests/fuzz/corpus/<name>/` plus
  the seeds too large to check in or built (the bundled fonts, the smoke app's `.pak`), so every `ctest` run, in
  every preset, replays the corpora, crash regressions included. It prints each file before running it, so the last
  name in a failed test's output is the input that crashed.
- **With `IMLUI_FUZZ=ON`** (the `clang-fuzz` preset), as `imlui_fuzz_<name>`: the libFuzzer executable
  (`-fsanitize=fuzzer`). The option adds `fuzzer-no-link` (libFuzzer's coverage instrumentation) to the sanitizer
  list, so every target, vendored ones included, is instrumented. When the compiler can't link a libFuzzer executable,
  configuring warns and only the replay tests are built.

On Windows (`x86_64-pc-windows-msvc`), LLVM's `clang_rt.fuzzer` is built against the static release CRT and without
the STL's ASan annotations, and the MSVC STL refuses to link objects that disagree on either. So `clang-fuzz` uses
`CMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded` (unlike `clang-asan`; ASan works with it), and `IMLUI_FUZZ` defines
`_DISABLE_STRING_ANNOTATION` and `_DISABLE_VECTOR_ANNOTATION` everywhere. The ASan runtime DLL is copied to
`build/clang-fuzz/bin` as for `clang-asan`.

```sh
cmake --preset clang-fuzz
cmake --build --preset clang-fuzz
ctest --preset clang-fuzz -L fuzz       # the replays, under the sanitizers

# Fuzz one target for 10 minutes. The first folder is the working corpus (new inputs go there), the others are read.
mkdir -p fuzz-work/pak
build/clang-fuzz/bin/imlui_fuzz_pak -max_total_time=600 -timeout=20 -rss_limit_mb=4096 \
    -dict=tests/fuzz/pak.dict -artifact_prefix=fuzz-work/ fuzz-work/pak tests/fuzz/corpus/pak build/clang-fuzz/tests/smoke.pak
```

`tests/fuzz/<name>.dict` are libFuzzer dictionaries (field names, magics, Lua tokens). A crash leaves
`crash-<hash>` (or `timeout-`, `oom-`) under `-artifact_prefix`; rerun it with `imlui_fuzz_<name> <file>`, shrink it
with `-minimize_crash=1 -runs=10000 <file>`, fix the bug, and check the minimized input in as
`tests/fuzz/corpus/<name>/regress-<what>` so the replay test keeps it fixed. Keep corpus files small (a few KiB);
larger seeds go in the `SEEDS` of `imlui_add_fuzz_target` from where they already live.

**Adding a target:** write `tests/fuzz/<name>.cpp` (declare `extern "C" int LLVMFuzzerTestOneInput(const
std::uint8_t* data, std::size_t size);`, then define it; `import` what it tests; return 0; call `std::abort()` when
an invariant breaks, such as a rejection without a reason), add a few seeds under `tests/fuzz/corpus/<name>/` (valid
samples and hand-made broken ones), and call `imlui_add_fuzz_target(<name> LIBRARIES <libs> [DEFINITIONS ...]
[SEEDS ...])` in `tests/fuzz/CMakeLists.txt`. Copy the input into a buffer of exactly `size` bytes when the code
under test might read past it, so ASan sees the overrun, and skip inputs that are valid but only slow (huge
declared sizes), which would trip the fuzzer's memory or time limit.

## Scripted UI tests

For an app's UI tests, use the test runner and its Lua library: see [UI tests](ui-tests.md). The functions below
are what it is built on, also usable from a running app's own scripts.

`native.injectMouse(x, y, down?, wheel?)` feeds ImGui a mouse event: a position in window coordinates, an optional
left-button state, and an optional vertical wheel delta. `native.injectKey(key, down, ctrl?, shift?, alt?)` feeds
a key event by name (`"Escape"`, `"Enter"`, `"Tab"`, `"A"`, `"Equal"`, ...), with the modifier states;
`native.injectKey("Escape", true); native.injectKey("Escape", false)` presses and releases Escape over two frames. Combine it with timers to drive the real UI from a script.

```lua
-- click at (200, 150) half a second after start, then check the result
setTimeout(function() native.injectMouse(200, 150) end, 500)
setTimeout(function() native.injectMouse(200, 150, true) end, 550)
setTimeout(function() native.injectMouse(200, 150, false) end, 600)
setTimeout(function()
    if s.count ~= 1 then log.error("expected one click, got %d", s.count) end
    quit()
end, 800)
```

To click an element rather than a position, ask where it is: `rectOf(target)` (an element, or an app-level id) is its
rect on the last frame rendered, in dp from the window's top-left, or `nil` when it wasn't rendered on it. The inject
functions take window pixels, so multiply by `native.dpiScale()`:

```lua
local function clickOn(id)
    local r = assert(rectOf(id), id .. " isn't on screen")
    local s = native.dpiScale()
    local x, y = (r.x + r.width / 2) * s, (r.y + r.height / 2) * s
    native.injectMouse(x, y)
    setTimeout(function() native.injectMouse(x, y, true) end, 50)
    setTimeout(function() native.injectMouse(x, y, false) end, 100)
end
```

The renderer keeps each visual element's identity and corner in the layout cache entry it writes the element's size to
anyway (`layout::recordElement`): three stores per element and frame, no extra lookup, and 24 bytes per entry. Against
the build before it, release `imlui_bench controls tiles nested --count 1000,5000 --frames 200`, 5 interleaved runs:
the medians were within the runs' spread (0.31 / 0.31 ms `controls` 1000, 1.23 / 1.22 ms `nested` 1000), and the
executable grew by 512 bytes. `rectOf` walks the cache (`layout::elementRect`), so it's for tests and tools, not for
every frame. `tests/rect_of_test.cpp` covers it.

Overlays aren't laid out, so nothing records them there: an element that draws one calls
`FrameContext::recordRect(min, size, part = {})` on each frame it shows (`layout::recordShown`: an entry of its own,
keyed by the element and the part's hash, `layout::partHash`, with the size as drawn and no settling). `Dialog` records
its popup window, `ModalNavigationDrawer` its sheet, `Snackbar` the bar and the parts `"action"` and `"close"` from the
rects the skin's `snackbar()` returns in `SnackbarResult` (`bar`, `action`, `close`; empty where it drew none). So does
`ListItem` its button, the part `"trailing"` (`ListItemResult::trailing`, from `widgets::trailingButton()`).
`rectOf(el, part)` and the query key `part` read a part. Entries age out as every layout entry does, so a closed
overlay's rect is gone the frame after. `OverlayRectTest` in `tests/rect_of_test.cpp` checks the three under Material
and Fluent, a click on the snackbar's action through hit testing included.

`native.injectTouch(id, phase, x, y, pressure?)` feeds a finger (`phase` `"down"`, `"move"`, `"up"` or `"cancel"`)
and `native.injectPen(x, y, opts?)` one pen update (`{ down, pressure, tiltX, tiltY, rotation, distance, slider,
tangentialPressure, eraser, barrel }`, a
field left out keeping its value, `{ proximity = false }` taking the pen away), each the way SDL sends them: into
`imlui.input.pointer_input` (what a `Canvas` and `native.pen()` / `native.touches()` read) and into ImGui's mouse, as a
touch screen (the first finger only) or as the pen. A touch press reaches ImGui a frame after its position (ImGui's
"no hover before a touch press"), so give a finger two frames before it moves:

```lua
native.injectTouch(1, "down", 200, 300)          -- then two frames
native.injectTouch(1, "move", 200, 250)          -- a frame per move: drag-scrolls a ScrollView under it
native.injectTouch(1, "up", 200, 250)
native.injectPen(100, 100)                       -- hovering
native.injectPen(100, 100, { down = true, pressure = 0.3, tiltX = 20 })
native.injectPen(140, 100, { pressure = 0.8 })   -- several updates in one frame are several samples
native.injectPen(140, 100, { down = false })
```

`tests/pointer_input_test.cpp` drives them through the headless harness. Pen and touch hardware isn't needed for any
test; what the platform layer (`imlui.platform.pointer_events`) does with SDL's own events is checked only by hand.

ImGui processes a press and its release in different frames, so leave at least a frame between them, as above.
`injectMouse` asks for the frames real input does, so the UI renders and reacts without real input: a press, a release or
the wheel starts the 0.3 s settle period, a move with no button held is hover (four frames in a row and one 0.06 s
later; what hover changes asks for its own).
Injected input owns ImGui's mouse until the next real mouse, pen or finger event of the app's windows: where the real
pointer is doesn't matter, with multi-viewports on or off. Each frame the ImGui SDL3 backend reads the OS pointer on
its own (`ImGui_ImplSDL3_UpdateMouseData`): with the window focused and the pointer outside it, it replaces the mouse
position with the pointer's, and with multi-viewports on and the pointer over no window of the app, it reports as
hovered a viewport without an OS window (its lookup of window id 0 matches the null handle of ImGui's implicit
`Debug##Default` window's viewport, which exists when that 400 x 400 window doesn't fit inside the app window), so ImGui
hit-tested no window and every injected click missed. While injected input owns the mouse, `Window::beginFrame`
drops those readings (`imlui.platform.pointer_events`, `dropOsPointerReadings`) and ImGui finds the hovered viewport
from the injected position. Real input is unchanged: nothing is dropped until something is injected. The vendored
backend is unpatched. `ui_tests.watch_viewports` (label `gl`) clicks through the sample app with multi-viewports on in
a 400 x 300 window; it failed before.
Script errors and `log.error` output appear on stderr, which a CI job can scan.

### Inside the UI test runner

How the [UI test](ui-tests.md) runner is put together, for work on it.

**Screenshots.** The runner registers `__uitest_snapshots` (`imlui.testing.snapshots`) for every test. `t:snapshot`
calls its `capture()`, renders one frame (the runner rasterizes `ImGui::GetDrawData()` right after that frame's
`ImGui::Render`, through `HeadlessFrame::Options::afterRender`), then `check(...)` crops, reads the golden image
(stb_image), compares, and writes PNGs (stb_image_write, vendored for `imlui_testing` only). The textures are read
from their `ImTextureData`'s CPU pixels (headless, nothing uploads them, so nothing frees them); with
`HeadlessFrame::Options::textureBackend`, `keepTextures` keeps a copy of each texture as it is created, and applies
its update rects to it, as a GPU would hold it (an image cache atlas page's buffer holds only the rects being
uploaded). The rasterizer is `imlui.testing.rasterizer`.

**In the terminal** the frame is text instead: `--backend tui` picks the linked backend, whose
`platform::CharacterScreen` gives the harness the cell font and the size, and reads each captured frame's cells
(`TextFrame`). `check(...)` then compares text files, and `text(...)` is what `t:screen` returns.

**Watch mode.** The runner registers the singleton `__uitest_watch` (`imlui.testing.watch_session`: the current test,
the options, the report, the input) and the element type `UiTestOverlay` (`imlui.testing.watch_overlay`) on an
`Engine` whose entry script is `imlui:/uitest/watch.lua`. That driver loads the app (`ui.__load`) and returns its
root, puts the overlay in `ui.__overlays`, starts the test and takes its first step right then (before the app's
first frame, as the headless runner steps it before its first `renderFrame`), steps it from `ui.onFrame` after, sets
`uitest.holdActions` so each action stops at a step `"action"` before its input, and reloads (`ui.native.reload()`)
for the next test or quits after the last. The step protocol is unchanged otherwise, and headless never sees
`"action"`. A `"quit"` step (`t:quit`) is the app's end: headless the runner calls `runQuitHooks` (`imlui.app.lifecycle`,
`ui.__quit`), which `Engine::runQuitCallbacks` runs when the loop ends; watched, the session posts
`Engine::runQuitCallbacks` itself, so it runs between frames and not again when the run ends (once per loaded script: a
reload lets the next test's run). An `"idle"` step (`t:wait`) longer than `--max-wait` sleeps that long (`ui.requestFrame` at the skip
time), then calls the session's `skipAhead(seconds)` with the rest, which moves the app clock forward for good
(`imlui::advanceClock`, `imlui.runtime.clock`: an offset `clockTime()` adds, 0 and free unless a watched run skips),
and requests a frame: the Engine's loop runs the C++ main timers now due, and that frame's `ui.__tick` the Lua timers,
exactly as headless `advanceTime` and its frame do. ImGui's `DeltaTime` comes from the SDL backend's own counter, so
it doesn't see the jump. The runner sets `EngineConfig::injectedLifecycleKeepsFrames`: `native.injectLifecycle`
then posts `handleLifecycle` (`imlui.app.lifecycle`, the app's part, as `HeadlessFrame`'s hook) and a frame request
instead of `Window::simulateLifecycle`, whose background would stop the frames the test waits for. And it sets
`Window::Config::drawMinimized`: someone may minimize the window meanwhile, and an app's minimized window renders no
frame while `ui.onFrame` goes on, so the driver stepped tests whose elements weren't on screen and whose bindings
nothing read (`ui_tests.watch_failing` failed so once: the test that breaks the app on its way out passed). A display
that shows no frame doesn't pace them either (a minimized window, a locked session, a software renderer without vsync),
so the runner sets a minimum frame interval of 10 ms (`setMinFrameInterval`): a wait's time is over before its frames
reach `maxFrames`. `ui_tests.watch_minimized` and `ui_tests.watch_failing_minimized` run both test apps minimized.

In the terminal `imlui.testing.watch_input` filters through a `platform::CharacterWatch` the session gives the backend
(`CharacterScreen::watch`) instead of SDL's event filter; a hotkey asks for a frame, as input that is kept makes none.
The same object hands each frame to a `Snapshots` for `t:screen` (less what the overlay drew in ImGui's foreground draw
list, `overlayIndices()`) and holds the size `t:resize` asked for and how much of it shows, where the overlay stays.
The runner prints through a `WatchReport`, which keeps the report until the Engine, and so the terminal's screen, is
gone. `tests/terminal/io_test.cpp` (`WatchedInAConsole`, `WatchedStops`) runs
`tests/terminal/watch/` so in a pseudo console.

**What every test starts with.** Before the app's entry script, both runners (headless: `testDefaults` in
`ui_tests.cppm`; watch: `watch.lua`) turn on the stand-ins for `openAppSettings` (`native.injectOpenAppSettings(true)`,
`imlui.app.permissions`) and the file dialogs when the program links them (`native.injectFileDialogs(true)`, the filedialogs feature's
`imlui.features.filedialogs.dialogs`),
give the test a clipboard of its own (`native.injectClipboard(true)`, `imlui.platform.clipboard`) and install `imlui:/uitest/clock.lua`, which replaces `os.time` and `os.date` with a clock
that starts at `clock.DEFAULT` and adds `ui.time()`'s progress (`t:setDate` calls its `set`). They go with the test's
Lua state, so the next test's new state starts from the defaults again; a new state outside the runner starts without
the stand-ins (`registerNative` clears them with the injected permissions). So do the designs a script registered (`registerDesign`): the headless runner clears them before every load, listing
included, and the watch mode before its first (the driver's reloads clear them after, `HostSettings::reload`), so each
load starts from the C++ designs alone (`freshDesignState` in `ui_tests.cppm`). Input a test left held goes too: a failed test
lets go of its mouse button, `t:drag`'s finger and `t:drop`'s drag (`cleanUp` in `uitest/init.lua`), and the next one starts
with no pointer, touch or drop state at all (headless: `HeadlessFrame`; watch: `WatchSession::begin`).

**`setUp` in watch mode.** The window's `Resources` is shared with its background loads, so a later test's `setUp`
gets a copy (`Resources` copies share their mounts' contents, not the mount list): reads see what the window has, and
mounts go into the copy. After the `setUp`s, the runner compares the copy's `describe()` with the window's and warns
once for the first mount the window doesn't have. `ui_tests.watch` checks the warning on stderr
(`watch_run.cmake`'s `ERR_LINES`).

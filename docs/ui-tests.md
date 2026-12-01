# UI tests

An app's UI tests are Lua scripts that drive the real UI: they click elements by id, type, press keys and check
what the app shows. They run without a window or a GPU, on a simulated clock, so they are fast, give the same
result every time and run on any platform imlui builds on. Each test runs in a fresh Lua state with the app loaded.

```lua
-- tests/ui/counter_test.lua
test("counts clicks", function(t)
    t:click("increment")
    t:click("increment")
    expect(t:text("label")):eq("Count: 2")
end)

test("a name can be typed", function(t)
    t:type("name", "Ann")
    expect(counter.name):eq("Ann")
end)
```

Nothing of it reaches the app you ship: the runner, the harness and the test library are a separate library
(`imlui::testing`) that only the test executable links, and the test scripts are embedded only in it. The app's
only part in it is [`rectOf`](lua-api.md#element-ids), which costs it three stores per element and frame into a
cache entry it writes anyway.

## How it runs

The test executable is the app without a window: the same scripts, the same C++ element types, rendered through the
same renderer into real Dear ImGui frames that nothing draws. Input is fed into ImGui the way the platform layer feeds
it (`native.injectMouse`, `injectKey`, `injectText`), so a click goes through hit testing, focus and the element's
handler exactly as in the app. What isn't covered: the GPU renderers and the translation of the OS's events into
ImGui's (see [Development](development.md#building-and-testing) for the tests that open a window).

For every test the runner:

1. creates a fresh harness and Lua state (the built-in elements, then the app's types), with `ui.storage` in a new
   temporary folder, removed afterwards;
2. mounts the app's files and the test files;
3. loads the app's entry script (`app:/main.lua`), whose result is the root it renders, with the snackbars and other
   overlays, in a 1280 x 800 display at a DPI scale of 1;
4. loads the test file (its top level runs again for every test, so it serves as a "before each") and runs the test.

A test fails when an expectation fails, when it raises an error, when the **app** reports a script error during the
test (a handler that raises, a binding that fails), or when it renders more than 100 000 frames.

**Time.** The app's clock is simulated: every frame advances it by 1/60 s, and `t:wait(ms)` advances it without
rendering. Timers, animations, `ui.time()` and frame requests all run on it, so a 2-second timeout takes no real
time. Work done on worker threads (C++ [`runAsync`](extending.md#threading-and-frame-requests)) still takes real time; what it posts back runs between frames, so wait for its result with `t:waitUntil`.

## Setting it up in an app

Two additions to the app's CMake project, next to the app's own executable, and a three-line `main.cpp`:

```cmake
# The test scripts: every *_test.lua under tests/ui/ becomes test:/...
#   tests/ui/resources.lua:  return { { prefix = "test", include = "**/*.lua" } }
add_executable(myapp_uitests tests/ui/main.cpp)
imlui_add_resources(myapp_uitests src/resources/resources.lua NAME myapp)        # the app's own files
imlui_add_resources(myapp_uitests tests/ui/resources.lua NAME myapp_uitests)    # the tests
imlui_add_ui_tests(myapp_uitests)
```

```cpp
// tests/ui/main.cpp
import imlui.testing;
import imlui.embedded.myapp;
import imlui.embedded.myapp_uitests;
import myapp.elements; // the app's C++ element types, if it has any

int main(int argc, char** argv) {
    imlui::testing::UiTests tests{imlui::testing::defaultConfig(argc, argv, imlui::embedded::myapp::packages(),
                                                                imlui::embedded::myapp_uitests::packages())};
    tests.registerType<myapp::Gauge>("Gauge"); // as with the Engine
    return tests.run();
}
```

`imlui_add_ui_tests(<target> [LABELS ...])` links `imlui::testing` and registers every UI test as a CTest test of its
own, named `<target>/<file>::<test name>` and labelled `uitest` (plus `LABELS`): when CTest starts, it asks the
executable for its tests (`--list`), so adding a test needs no CMake change. Run them with `ctest -L uitest`, or the
executable directly.

`UiTests` takes the app's types like the `Engine`: `registerType<T>(name)` and `registerSingleton(name, object)` (one
object serves every test). `defaultConfig` reads the command line; the `UiTestsConfig` it returns can be changed
before constructing `UiTests` (`entry`, `width`/`height`, `maxFrames`, `storageRoot`).

The library `imlui::testing` exists when imlui is added with `add_subdirectory` or `FetchContent` (as a subproject it
is built only when a target links it). An installed imlui (`find_package`) doesn't ship it yet.

In a file that has `using namespace imlui;`, `testing::` is ambiguous with GoogleTest's `::testing`: write
`imlui::testing::`.

### Command line

| Option | |
|---|---|
| `--list` | Prints the tests, one id per line (`counter_test.lua::counts clicks`), and exits. |
| `--filter <pattern>` | Runs the tests whose id is `<pattern>`, matches it as a glob (with `*` or `?`), or contains it. |
| `--size <W>x<H>` | The display size in pixels (default 1280x800). |

Exit code 0 when every test passed (or there are none), 1 when one failed or a filter matched nothing, 2 for a bad
option. The output reads like GoogleTest's:

```
[==========] Running 3 UI tests.
[ RUN      ] counter_test.lua::counts clicks
[       OK ] counter_test.lua::counts clicks (10 frames)
[ RUN      ] counter_test.lua::the label follows the count
test:/counter_test.lua:19: expected "Count: 2", got "Count: 1"
[  FAILED  ] counter_test.lua::the label follows the count (9 frames)
```

### Test files

Every `test:/**/*_test.lua` is a test file; other `.lua` files there (helpers a test file `require`s) are not. Test
ids are the file's path below `test:/` and the test's name. A file that doesn't load is reported as one failing test
named after the file.

## Writing tests

A test file's free names resolve like a UI script's: the app's globals (`counter` when the app's script assigned
`counter = state { ... }`), its app-level element ids, `ui.*`. Globals the test file assigns stay in the test file.

| | |
|---|---|
| `test(name, fn)` | Registers a test: `fn(t)` runs it. Names are unique in a file. Only at the file's top level. |
| `test.skip(name, fn)` | A test that doesn't run. |
| `test.only(name, fn)` | When a file has any, only those run. |
| `expect(value, label?)` | An expectation; `label` prefixes its failure messages. |

### Targets and waiting

A **target** is an element, or the id of an app-level element (`"increment"`). An element inside a component is passed
itself (`ids.save` where the component's `ids` are reachable).

Every action renders a frame first, so the screen shows what the test just changed, and then **waits** for its
target to be on screen, up to `t.timeout` (1000 ms of the simulated clock, settable per test): an element that a
click makes appear can be clicked by the next line. A target that doesn't appear fails the test with
`element 'save' is not on screen (no app-level element has this id) after 1000 ms`. "On screen" means
[`rectOf`](lua-api.md#element-ids) has a rect for it: rendered on the last frame, not culled out of view nor on a
hidden page.

### `t`

| Method | |
|---|---|
| `t:frames(n?)` | Renders `n` frames (1). |
| `t:wait(ms)` | Lets `ms` milliseconds pass without rendering (timers due by then fire), then renders a frame. |
| `t:waitUntil(fn, timeoutMs?, message?)` | Renders frames until `fn()` is truthy, and returns its value; fails after `timeoutMs` (2000). |
| `t:rect(target, timeoutMs?)` | The target's rect, `{ x, y, width, height }` in dp from the window's top-left. |
| `t:click(target, opts?)` | A left click at the target's center, or `opts.x`, `opts.y` dp from its top-left: move, press, release, a frame each. |
| `t:doubleClick(target, opts?)` | Two clicks. |
| `t:hover(target, opts?)` | Moves the mouse over it. |
| `t:drag(from, to, opts?)` | Presses on `from`, moves to `to` (a target, or `{ dx =, dy = }` in dp) in `opts.steps` (5) moves, releases. |
| `t:scroll(target, dy, opts?)` | Turns the wheel over it by `dy` notches (positive scrolls down). |
| `t:press(combo, ...)` | Presses and releases each key combination in turn: `"Enter"`, `"Ctrl+S"`, `"Shift+Tab"`. Keys are ImGui key names, as for `native.injectKey`; modifiers `Ctrl`, `Shift`, `Alt`. |
| `t:type(text)`, `t:type(target, text)` | Types `text` (into the focused item, or clicks `target` first). |
| `t:fill(target, text)` | Clicks `target`, selects all and types `text`, replacing what was there. |
| `t:prop(target, name)` | The value of a prop as the element shows it: a binding is called, as the renderer calls it. For a prop whose value is itself a function (`onClicked`, a `model` function), read the field instead. |
| `t:text(target)` | `t:prop(target, "text")`. |
| `t:log(...)` | Logs at info level, prefixed with the test's name. |
| `t:fail(message)` | Fails the test. |

`t`'s methods are called from the test function itself (not from a timer, a handler or an `async` function), since
each one renders frames.

### `expect`

Matchers return the expectation, so they chain. A failure points at the test file's line (in a helper function: the
helper's line) and shows both values: `expected 3, got 2`.

| Matcher | Passes when the value |
|---|---|
| `:eq(x)`, `:ne(x)` | equals `x` (tables compared by content) / doesn't |
| `:truthy()`, `:falsy()` | is neither `nil` nor `false` / is |
| `:near(x, eps?)` | is a number within `eps` (1e-6) of `x` |
| `:gt(x)`, `:ge(x)`, `:lt(x)`, `:le(x)` | compares so with `x` (numbers, or strings) |
| `:contains(x)` | is a string containing `x`, or a table holding an item equal to `x` |
| `:matches(pattern)` | is a string matching the Lua pattern |
| `:visible(timeoutMs?)`, `:hidden(timeoutMs?)` | is a target on screen / not on screen, waiting up to `t.timeout` |

## The library underneath

`imlui::testing` also exports the headless harness the runner is built on, `imlui::testing::HeadlessFrame`
(`import imlui.testing;`), for C++ tests of an app's own element types; imlui's own tests use it through
`tests/support/` (see [Development](development.md#the-headless-frame-harness)). The test library is
`imlui:/uitest/init.lua` (`require "uitest"`), served only in the test executable; its header comment describes the
protocol the runner drives it by.

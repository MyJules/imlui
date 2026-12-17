# imlui

[![check](https://github.com/MyJules/imlui/actions/workflows/check.yml/badge.svg)](https://github.com/MyJules/imlui/actions/workflows/check.yml)

**Desktop UI in Lua, rendered by C++ and Dear ImGui.**

You describe the whole UI in Lua, QML style: windows, layout, state, bindings and theme. imlui is the C++23 library
that runs those scripts and draws them every frame with [Dear ImGui](https://github.com/ocornut/imgui), in a
**Material 3** or **Fluent 2** look. Your C++ app stays small: it starts the engine and, when it needs to, registers
its own element types and objects for the scripts to use.

```lua
local s = state { count = 0 }
theme { seed = "#006A6A", dark = false }

return ApplicationWindow {
    title = "Counter", width = 420, height = 260,
    Column {
        spacing = 16,
        Text { text = function() return "Clicked " .. s.count .. " times" end, style = "headlineSmall" },
        Button { text = "Increment", onClicked = function() s.count = s.count + 1 end },
    },
}
```

Save the script while the app runs and the window updates in place.

## What you get

- **Declarative Lua UI:** elements are tables, properties can be bindings, `state {}` is observable, and there are
  signals (`onClicked`), ids, components, repeaters and list views.
- **Two designs:** Material 3 (a color scheme generated from one seed color, the M3 type scale, Material Icons) and
  Fluent 2. Each comes in light and dark, and fonts and icons are bundled. Each is an add-on an app links only when it
  chooses it, so a Material app carries none of Fluent and a Fluent app none of Material.
- **About 60 built-in elements:** buttons, fields, menus, dialogs, navigation, tabs, tables, plots, a `Canvas` you
  draw on from Lua, and docking windows.
- **Adaptive and DPI-aware:** window size classes, zoom, per-monitor DPI, and pen and touch input.
- **Several languages:** `tr()` with a file per language, plurals included, following the OS's language.
- **Extend from C++:** register your own element types and singletons, with properties, signals and methods.
- **Hot reload in development, one file to ship:** dev builds read scripts from the source tree. Release builds embed
  everything into the executable (or `.pak` archives).
- **Renderers:** OpenGL 3.3, or SDL_GPU (Direct3D 12, Vulkan, Metal).

## Not there yet

- **Accessibility:** screen readers see nothing of an imlui window (Dear ImGui keeps no accessibility tree). It's
  planned, through AccessKit: see the [roadmap](docs/roadmap.md#next).
- **Platforms:** imlui is developed and tested on Windows. Linux (x86_64, clang with libc++) builds and passes the
  headless tests, checked under WSL2 only: its windows, input and renderers have hardly been tried there (see
  [Building on Linux](docs/development.md#building-on-linux)). macOS is untested.
- **Android:** apps build for arm64-v8a and x86_64 (CMake makes the APK, no Gradle) and run on the emulator
  (Android 16 and 10); not yet checked on a device. See [Android](docs/getting-started.md#android).
- **Web (experimental):** apps build to WebAssembly with Emscripten and draw with WebGL 2, checked in Chrome and
  Firefox on a desktop and in Chrome on Android; storage, the clipboard and files work differently in a browser. See
  [Web](docs/getting-started.md#web-experimental).

## Using it in an app

imlui is a library: a CMake package that an app adds as a git submodule, with `FetchContent`, or with
`find_package`.

```cmake
add_subdirectory(vendor/imlui)                 # or FetchContent / find_package(imlui 0.1 CONFIG)

add_executable(my_app main.cpp)
target_link_libraries(my_app PRIVATE imlui::imlui)
imlui_set_skins(my_app material)                                  # the skins it draws with: material, fluent, or both
imlui_add_resources(my_app resources/resources.lua NAME my_app)   # resources/main.lua etc. become app:/
```

```cpp
import imlui;
import imlui.embedded.my_app;

int main(int argc, char** argv) {
    imlui::Engine engine{imlui::defaultConfig(argc, argv, imlui::embedded::my_app::packages())};
    return engine.run();
}
```

[Getting started](docs/getting-started.md) walks through it step by step.

## Building the library

It needs clang, CMake 4.5 or newer and Ninja; on Windows also the Windows SDK and MSVC's standard library (see
[Prerequisites](docs/getting-started.md#prerequisites)). Everything else is vendored in `external/`.

```
cmake --preset clang-debug
cmake --build build/clang-debug
ctest --preset clang-debug
```

## Documentation

**Using imlui**

| Page | What it covers |
|---|---|
| [Concepts](docs/concepts.md) | the ideas in a few minutes: elements, bindings, state, signals, ids |
| [How it behaves](docs/behavior.md) | when bindings run and frames are drawn, who owns a value, layout settling, culling, hot reload |
| [Getting started](docs/getting-started.md) | adding imlui to an app, hot reload, dev and ship builds |
| [Lua API](docs/lua-api.md) | everything a script can call |
| [Elements](docs/elements.md) | every built-in element and its props |
| [Optional features](docs/features.md) | what an app adds with `FEATURES`: notifications, charts, audio, file dialogs, tables and more |
| [Theming](docs/theming.md) | designs, colors, tokens, fonts |
| [Registering C++ types](docs/extending.md) | your own elements and singletons |
| [UI tests](docs/ui-tests.md) | testing an app's UI from Lua |

**Internals**

| Page | What it covers |
|---|---|
| [Architecture](docs/architecture.md) | how it works inside, and the repository layout |
| [Development](docs/development.md) | building, testing and the tooling for imlui itself |

[Changelog](docs/changelog.md) / [Roadmap](docs/roadmap.md): what changed, and what's next.

## License

[MIT](LICENSE). The vendored dependencies in `external/` keep their own licenses (MIT, zlib, BSD, Apache-2.0,
SIL OFL 1.1), and an install puts all of them in `share/imlui/licenses/`. The optional Twemoji emoji font
(`FEATURES twemoji`) is CC BY 4.0: an app that ships it credits it ([twemoji](docs/features.md#twemoji)).

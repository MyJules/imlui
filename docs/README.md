# imlui documentation

imlui is a declarative, QML-like UI toolkit. You describe the whole UI in **Lua**, including the window
title and size, layout, state and theme. A **C++23-modules** backend renders that description every frame
with **Dear ImGui 1.93** and a **Material 3** or **Fluent 2** look, each an add-on skin: Material's is a
seed-generated color scheme, the M3 type scale, Roboto, Material Icons, state layers and disabled colors.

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

Save the script while the app is running and it reloads immediately.

## Using imlui

| Page | What it covers |
|---|---|
| [Concepts](concepts.md) | Start here: the mental model in eight short sections (element tables, bindings and what they cost, on-demand frames, dynamic children, culling, C++ element types, skins, errors) |
| [How it behaves](behavior.md) | The rules behind most surprises: when bindings run, on-demand frames, who owns a value (plain, binding, `bind`), sizes that settle over a frame, culling, when elements start fresh, what a hot reload keeps |
| [Getting started](getting-started.md) | Prerequisites, using imlui in your app (adding it with `add_subdirectory`, `FetchContent` or `find_package`; `src/CMakeLists.txt`, `main.cpp`, `src/resources/`), the imlui-example app, hot reload, dev and ship builds (`IMLUI_DEV_PATHS`, `IMLUI_EMBED_RESOURCES`), shipping, a first script, building imlui on its own |
| [Lua API](lua-api.md) | The script environment: `state`, `savedState`, `watch`, `bind`, `component`, `Repeater`/`ListView`/`If`/`Loader`, `ui.resource`, `ui.storage`, theme functions, timers, snackbar, logging, `native` |
| [Elements](elements.md) | Every built-in element: props, defaults, signals, two-way props, common props, the Canvas painter |
| [Optional features](features.md) | What an app links only when it names it (`FEATURES`): notifications, charts, audio, file dialogs, Markdown, the calendar, the color picker, tables and docking, with what each gives, adds to a program and where it works |
| [In a terminal](terminal.md) | The same app drawn in characters in the terminal it was started in: how to build one, the keys, colors, what shows and what doesn't, testing it |
| [Theming](theming.md) | Material 3 scheme generation, color roles, the `theme{}` table, color specs, typography, icons, state layers |
| [Registering C++ types](extending.md) | Extending imlui from C++, QML style: element types (`Element`, `TypeBuilder`, `Frame`), properties, signals, methods, singletons, `LuaConvert`, lifetime, threading, ticking elements, skins and adding a design, the built-ins as examples, a complete example (imlui-example, tag `full-gallery`) |
| [UI tests](ui-tests.md) | An app's scripted UI tests: `test`/`t:click`/`expect` in Lua, run headless by `imlui::testing` (`imlui_add_ui_tests`), one CTest per test, nothing added to the shipped app |

## Internals

How imlui works inside, and how to work on it.

| Page | What it covers |
|---|---|
| [Architecture](architecture.md) | Layers, the frame loop, property resolution, signals, inline containers, hot reload, resources, the repository and install layouts, the module map, third-party wrappers |
| [Development](development.md) | Code style, module conventions, adding elements and native functions, logging, clang-tidy, clice, tests (including the package tests), scripted UI tests |

## History and plans

| Page | What it covers |
|---|---|
| [Status / changelog](changelog.md) | What exists today and what is in progress |
| [Roadmap](roadmap.md) | What's next |

The C++ code style lives in [`../CODE_STYLE.md`](../CODE_STYLE.md), the CMake code style in
[`../CMAKE_STYLE.md`](../CMAKE_STYLE.md).

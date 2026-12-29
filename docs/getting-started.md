# Getting started

imlui is a library. An app adds it to its CMake build in one of three ways (a git submodule with `add_subdirectory`,
`FetchContent`, or `find_package` on an installed copy), links `imlui::imlui`, and is then a few lines of C++ host
(`main.cpp`) plus its Lua scripts, embedded from a resource manifest (`src/resources/resources.lua`).

## Prerequisites

imlui is developed on Windows with clang. It also builds on Linux (x86_64, clang with libc++), where the headless
tests pass, also under the sanitizers, and [CI](development.md#continuous-integration) checks every change there too;
see [Building on Linux](development.md#building-on-linux). Other compilers aren't tested, and CMake warns
if the compiler isn't Clang.

Developed and tested with LLVM 22.1.7, CMake 4.5.1, Ninja 1.13.2 and lua-language-server 3.19.2 (optional: it checks
the Lua definitions), the versions [CI](development.md#continuous-integration) installs on Windows and on Linux
(`.github/workflows/check.yml`; bump them there and here together). On Linux the LLVM release archive
(`LLVM-22.1.7-Linux-X64.tar.xz`) brings libc++ with its module source too.

| Tool | Notes |
|---|---|
| **LLVM / clang** | `clang` and `clang++` must be on `PATH` (the presets set `CMAKE_C_COMPILER=clang`, `CMAKE_CXX_COMPILER=clang++`). It needs to be recent enough for C++23 and C++20 modules with CMake's module scanning. |
| **CMake ≥ 4.5** | imlui's modules `import std;`, and CMake 4.5 is the first to build the module `std` for clang on the MSVC STL (for any C++20-or-later target, nothing to set). |
| **Ninja** | The presets use the Ninja generator, which CMake requires for C++ modules. |
| **Visual Studio or Build Tools, with a Windows SDK** | On Windows, clang uses the MSVC STL and the Windows SDK libraries. If clang can't find them, configure from a *Developer PowerShell for VS*. imlui's modules `import std;`, which CMake builds from the STL's `modules/std.ixx` (MSVC toolset 14.36, Visual Studio 2022 17.6, or newer). Elsewhere the standard library must ship its module source (libc++ or libstdc++ with `*.modules.json`). |
| OpenGL | Provided by the system driver, loaded at run time: nothing links the GL library (`imgui_impl_opengl3` loads it itself, and imlui asks SDL for the few GL functions it calls), so no GL dev package is needed. |
| **Linux only** | **libc++ with its module source** (`libc++.modules.json`; the LLVM release archives have it, the `clang-linux-debug` preset passes `-stdlib=libc++`). For windows, SDL needs the **X11 or Wayland development packages** (`libx11-dev libxext-dev`, better also `libxcursor-dev libxi-dev libxrandr-dev libxfixes-dev libxss-dev`, and `libxtst-dev` or `-DSDL_X11_XTEST=OFF`, and `libgl-dev libegl-dev` for SDL's OpenGL support; or `libwayland-dev libxkbcommon-dev wayland-protocols`): without either SDL's configure stops, unless you add `-DSDL_UNIX_CONSOLE_BUILD=ON` for a build without windows (the headless tests run, the window tests can't). |
| Direct3D 12, Vulkan, Metal | For the SDL_GPU renderer (`ApplicationWindow { renderer = "gpu" }`): Direct3D 12 comes with the Windows SDK and the OS, Metal with macOS; Vulkan needs no SDK (SDL carries its headers and loads the system's loader at run time). |

You don't install anything else. Dear ImGui 1.93.1 (docking branch), Lua 5.5.1, SDL 3.4.20, stb_image
2.34 and zstd 1.5.7 are vendored in imlui's `external/` and built as plain static libraries. The fonts (Roboto
Regular/Medium, Material Icons Round, Selawik, Noto Sans, Inter's arrows, Fluent UI System Icons) are in `external/fonts/`; each skin and icon pack
embeds its own, so an app carries only those of the skins it chooses.

## Using imlui in your app

An app's repository looks like this (the names are up to you; `vendor/imlui` only with a submodule):

```
my_app/
  CMakeLists.txt        project setup, imlui (see below), add_subdirectory(src)
  CMakePresets.json     clang-debug, clang-release, clang-ship, clang-pak, clang-asan (copy imlui's)
  src/
    CMakeLists.txt      the app's targets and imlui_add_resources
    main.cpp            the host, and the app's own C++ modules (registered types)
    resources/
      resources.lua     the resource manifest: which files are embedded as app:/
      main.lua          the entry script, plus components, images, data
  vendor/imlui/         this repository, as a git submodule (the first way below)
```

imlui is laid out the same way: its targets are in `src/CMakeLists.txt` and its own resources in `src/resources/`.
Keeping the resources in their own folder means a manifest pattern like `**` can't pick up C++ sources, and the
module globs (`*.cppm`) don't see the scripts.

### 1. Adding imlui to your project

Every way gives the app the same names: the targets `imlui::imlui`, `imlui::skin_material` and `imlui::skin_fluent`, the
helpers `imlui_add_app`, `imlui_add_resources`, `imlui_add_pak`, `imlui_set_skins`, `imlui_set_backends`,
`imlui_set_features`, `imlui_skin`,
`imlui_icon_pack`, `imlui_feature`, `imlui_add_skin`, `imlui_add_icon_pack`, `imlui_add_feature`, `imlui_set_warnings`
and `imlui_set_hardening`, the feature targets (`imlui::feature_notifications`), and the options
`IMLUI_DEV_PATHS`, `IMLUI_EMBED_RESOURCES`, `IMLUI_SKINS` and `IMLUI_ICONS` (table below). The top-level
`CMakeLists.txt` starts the same way in all three:

```cmake
cmake_minimum_required(VERSION 4.5)
project(my_app LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/bin)
```

imlui is C++23 (`cxx_std_23` is a public compile feature of `imlui::imlui`, so the app's targets that link it are
C++23 too). Then one of these, then `add_subdirectory(src)`.

`cmake_minimum_required(VERSION 4.5)` is the part that matters for `import std`: imlui's modules, and the module
`imlui_add_resources` generates, import `std`, which CMake 4.5 builds for every C++20-or-later target with module
scanning (the default), the app's too, with that target's own compile options. There's nothing to turn on (CMake 4.5 has no
`CMAKE_CXX_MODULE_STD` any more). An app that compiles its targets with `-Werror` and its own warning flags (not
`imlui_set_warnings`) adds `-Wno-include-angled-in-module-purview`: `std` is compiled with them, and the MSVC STL's
`std.ixx` includes its headers in the module purview.

**a) Git submodule and `add_subdirectory`**. The app's repository pins the imlui commit,
and changing `vendor/imlui` while working on the app is a normal edit-build loop.

```sh
git submodule add -b master <imlui repository URL> vendor/imlui
```

```cmake
add_subdirectory(vendor/imlui)
```

With `IMLUI_SANITIZERS` set (the `clang-asan` preset), every target that links `imlui::imlui` is compiled and linked
with imlui's sanitizer flags: they're usage requirements of the library, since a module built with
`-fsanitize=address` can't be imported without it. To instrument the app's targets that don't link imlui too,
`include(vendor/imlui/cmake/ImluiSanitizers.cmake)` before `add_subdirectory`.

A clone of the app then needs `git clone --recursive`, or `git submodule update --init` after a plain clone. To
move to a newer imlui: `git submodule update --remote vendor/imlui`, build, and commit the new submodule commit.

**b) `FetchContent`**: CMake clones imlui at configure time into the build folder. Nothing to vendor; the commit is
pinned in `CMakeLists.txt`. imlui's own dependencies are vendored in its repository, so nothing else is fetched.

```cmake
include(FetchContent)
FetchContent_Declare(imlui
    GIT_REPOSITORY <imlui repository URL>   # also a local clone: a path or a file:// URL
    GIT_TAG        <commit or tag>          # a commit hash keeps the build reproducible
    FIND_PACKAGE_ARGS 0.1 CONFIG            # optional (CMake 3.24+): prefer an installed imlui (c) if there is one
)
FetchContent_MakeAvailable(imlui)
```

With `FIND_PACKAGE_ARGS`, `FetchContent_MakeAvailable` first tries `find_package(imlui 0.1 CONFIG)` and clones only
when that finds nothing (`-DCMAKE_PREFIX_PATH=<prefix>` points it at an install,
`-DFETCHCONTENT_TRY_FIND_PACKAGE_MODE=NEVER` always clones). `-DFETCHCONTENT_SOURCE_DIR_IMLUI=<path>` builds a local
checkout instead of cloning, handy while changing both.

**c) `find_package` on an installed imlui**: build and install imlui once, with the compiler and generator the app
uses (clang + Ninja), then point the app's configure at the prefix:

```sh
# in imlui's checkout
cmake --preset clang-ship
cmake --build build/clang-ship
cmake --install build/clang-ship --prefix C:/libs/imlui
```

```cmake
find_package(imlui 0.1 CONFIG REQUIRED)   # configure the app with -DCMAKE_PREFIX_PATH=C:/libs/imlui
```

The package is `SameMinorVersion`-compatible: while imlui is 0.x, `find_package(imlui 0.1)` accepts 0.1.*, not
0.2. An installed imlui always carries its own files (Lua, fonts) embedded and without source paths, whatever the
app's options say and whichever build it was installed from (`IMLUI_INSTALL`,
[Architecture](architecture.md#install-layout), which also lists what is installed where).

C++20 modules aren't installed as compiled BMIs, which belong to one compiler and one set of flags: the module
sources are, and the app's CMake (4.5+, Ninja) compiles their BMIs again inside the app's build (the first build
and after a reinstall: a minute or two). So the app needs the same compiler (clang), and the installed libraries
must be ABI-compatible with it: the same target, and on Windows the same C runtime (a Debug app links a Debug
install: `/MDd` and `/MD` don't mix). Installing a dev build works too: the library's own files are embedded for
the install either way.

**What the app gets**, in all three ways:

| What | Notes |
|---|---|
| target `imlui::imlui` | The library, with its C++20 modules (`import imlui;`, also `imgui` and the other wrappers) and its own embedded files (the Lua DSL, `src/resources/imlui.lua` and its parts in `src/resources/imlui/_dsl/`; no fonts: they are the skins' and icon packs'). Linking it is enough, also for modules that `import imgui;`. In Debug it adds `-ftrapv` to the targets that link it: a BMI records that setting, and clang refuses to import a module built with a different one. As a subproject the target is also called `imlui`. |
| `imlui_add_app(<target> <source>... BACKENDS <backend>... SKINS <skin>... [PACKAGE <id>] [LABEL <text>] [ICONS <pack>...] ...)` | Creates `<target>` and links `imlui::imlui`, the backends `BACKENDS` names (required: `gui`, `tui` or both), the skins `SKINS` names (required) and their icon packs, and the packs `ICONS` adds: an executable, or on Android `libmain.so` and the target `<target>_apk` that packages the APK ([Your first Android app](#your-first-android-app)). The same `CMakeLists.txt` builds both. |
| `imlui_set_skins(<target> <skin>... [ICONS <pack>...])` | The skins and icon packs program `<target>` links ([Designs](theming.md#designs), [Icons](theming.md#icons)): one or more of `material`, `fluent` and your own, the first being the default design (a theme with no `design`). Only the skins named are registered: `imlui_set_skins(app fluent)` has no Material design. Each skin brings its icon pack (`material` brings `material`, `fluent` brings `fluent`); `ICONS` adds packs (`material`, `fluent`, `all`). `imlui_add_app` calls it with its `SKINS` and `ICONS`; call it yourself for a target made with `add_executable`. Every program that links `imlui::imlui` must choose: one that doesn't stops the configure with an error naming it. `imlui_set_skins(<target> none)` is the choice of a program that links imlui and draws no UI (a parser's tests, a command-line tool): no skin and no icon pack is linked, registered or packed, and a frame, a theme or `Engine::run()` is an error saying "this program was built with SKINS none"; `none` with a skin or with `ICONS` is a configure error, and `imlui_add_app` and `imlui_add_ui_tests` don't take it (they draw). Once per target. |
| `imlui_skin(<name> [DIR <dir>] [ICONS <pack>] [BASE <skin>] [LINKS <target>...] ...)` | Builds a skin of your own from its folder (its `*.cppm` modules, `*.cpp` units and `resources.lua`) and declares it, which `SKINS` and `imlui_set_skins` then accept by name: `imlui_skin(myskin DIR src/myskin ICONS material BASE material)` for one deriving from `MaterialSkin` ([Adding a design](extending.md#adding-a-design)); `BASE` links that skin and makes yours inherit its looks of the features ([BASE skins](extending.md#base-skins)): its entry module is `myskin.skin`, declaring `myskin::linkedSkin` (`MODULE` and `ENTRY` name others). `ICONS` names the icon pack it draws with, which a program that chooses the skin links too. imlui's own skins are declared this way: `imlui_skin(material ICONS material)`, `imlui_skin(fluent ICONS fluent)`. |
| `imlui_set_features(<target> [<feature>...])` | The optional features program `<target>` links ([Optional features](#optional-features), below): `notifications`, `charts`, `audio`, `filedialogs`, `markdown`, `calendar`, `colorpicker`, `table`, `docking`, `keyhints`, `twemoji`, `textshaping`, `video`, `camera`, `microphone`, `recording`, `gallery` or your own, each with the features it depends on. `imlui_add_app` and `imlui_add_ui_tests` call it with their `FEATURES`; call it yourself for a target made with `add_executable`. No call, or none named, is the core alone, which is not an error. Once per target, before or after `imlui_set_skins`. |
| `imlui_set_backends(<target> <backend>...)` | What program `<target>` is shown in: `gui`, `tui` or both, the first being the one it starts in ([Backends](features.md#backends)). `imlui_add_app` calls it with its `BACKENDS`; a target made with `add_executable` has `gui` without it. |
| `imlui_feature(<name> [DIR <dir>] [DEPENDS <feature>...] [CONTROLS] [LINKS <target>...] ...)` | Builds a feature of your own from its folder (its `*.cppm` modules, `*.cpp` units and `resources.lua`) and declares it, which `FEATURES` and `imlui_set_features` then accept by name ([Adding a feature](extending.md#adding-a-feature)): its entry module is `<name>.feature`, declaring `<name>::linkedFeature` (`MODULE` and `ENTRY` name others). `DEPENDS` names features it needs, linked with it. `CONTROLS` says it has elements, so its tests also run under every skin. imlui's own are declared this way: `imlui_feature(notifications)`. `imlui_add_feature(<name> TARGET <target> MODULE <module> ENTRY <expression> ...)` is the lower-level declaration. |
| `imlui_icon_pack(<name> [DIR <dir>] ...)` | The same for an icon pack of your own (entry module `<name>.icons`, declaring `<name>::linkedIconPack`), which `ICONS`, `imlui_set_skins` and a skin's `ICONS` then accept by name ([Adding an icon pack](extending.md#adding-an-icon-pack)). imlui declares `material` and `fluent`. |
| `imlui_add_skin(<name> TARGET <target> MODULE <module> ENTRY <expression> [ICONS <pack>])`, `imlui_add_icon_pack(<name> TARGET <target> MODULE <module> ENTRY <expression>)` | The lower-level declarations `imlui_skin` and `imlui_icon_pack` make: for a skin or pack whose target you build yourself. |
| target `imlui::feature_notifications` | The notifications feature (`notify`, `cancelNotification`, `onNotification`; [Notifications](lua-api.md#notifications)): the platforms' code and libraries (WinRT on Windows, D-Bus loaded at run time on Linux, JNI on Android). Linked by the programs that name it in `FEATURES`. |
| target `imlui::feature_charts` | The charts feature (the `Plot` element; [Plot](elements.md#plot)) and its looks for Material and Fluent (`imlui::feature_charts_look_material`, `imlui::feature_charts_look_fluent`, linked with the skin). Linked by the programs that name it in `FEATURES`. |
| target `imlui::feature_filedialogs` | The file dialogs and the user's files (`pickFile`, `pickFiles`, `pickSaveFile`, `pickFolder`, `readFile`, `writeFile`; [File dialogs](lua-api.md#file-dialogs-and-the-users-files)), with the browser's side of them on the web. Linked by the programs that name it in `FEATURES`. The system's dialogs (SDL's) are `imlui::feature_filedialogs_backend_gui`, linked when such a program is also shown in `gui`; the picker imlui draws in a terminal is `imlui::feature_filedialogs_backend_tui`, linked with `tui`. |
| target `imlui::feature_markdown` | Inline Markdown for a `Text`'s `format = "markdown"` ([Markdown](elements.md#markdown)): the parser, which the core's `Text` reads through a hook. Linked by the programs that name it in `FEATURES`. |
| targets `imlui::feature_calendar`, `imlui::feature_colorpicker` | The calendar feature (the [`DatePicker`](elements.md#datepicker), [`Calendar`](elements.md#calendar) and [`TimePicker`](elements.md#timepicker) elements) and the color picker feature (the [`ColorPicker`](elements.md#colorpicker) element), each with its looks for Material, Fluent and the terminal (`imlui::feature_calendar_look_material`, ...). Linked by the programs that name them in `FEATURES`; `dateLocale()` is the core's. |
| target `imlui::feature_table` | The table feature (`Table`, `TreeNode`; [Table](elements.md#table)) and its looks for Material, Fluent and the terminal (`imlui::feature_table_look_material`, `_fluent`, `_terminal`). Linked by the programs that name it in `FEATURES`. |
| target `imlui::feature_docking` | The docking feature (`DockSpace`, docking `Window`s; [DockSpace](elements.md#dockspace)) and its looks for Material and Fluent (`imlui::feature_docking_look_material`, `imlui::feature_docking_look_fluent`). Linked by the programs that name it in `FEATURES`. ImGui's own docking code is in every program. |
| target `imlui::feature_twemoji` | The twemoji feature: the Twemoji color emoji font and its license at `imlui:/fonts/`, the first emoji font of every text face ([twemoji](features.md#twemoji)). Linked by the programs that name it in `FEATURES`; an error in one shown only in a terminal. |
| targets `imlui::skin_material`, `imlui::skin_fluent` | The Material skin (`import imlui.skin.material;`: `MaterialSkin`, the `md::` controls, `material::design()`) and the Fluent skin (`import imlui.skin.fluent;`: `FluentSkin`, `fluent::design()`), each with its fonts. Linked by the programs that choose them; link one yourself to derive from its skin class in a library of yours. |
| `imlui_add_resources(<target> <manifest> [NAME <name>] [EMBED ON\|OFF] [DEV_PATHS ON\|OFF] [PACK ON\|OFF])` | Embeds the files a manifest lists into `<target>` as module `imlui.embedded.<name>` ([Shipping an app](#shipping-an-app)); in dev builds it only records their folders ([Dev and ship builds](#dev-and-ship-builds)); in a packed build it writes them to `<name>.pak` next to the executables instead (in an Android app's APK, `imlui_add_app` puts it into `assets/`). `EMBED`, `DEV_PATHS` and `PACK` override `IMLUI_EMBED_RESOURCES`, `IMLUI_DEV_PATHS` and `IMLUI_PACK_RESOURCES` for this call. On Windows it also compiles the file icon (Explorer, a pinned task bar button) into an executable `<target>`: imlui's own unless `imlui_add_app`'s `ICON` or `imlui_set_app_icon` says otherwise. |
| `imlui_set_app_icon(<target> <file.ico>\|NONE)` | The `.ico` compiled into executable `<target>` on Windows instead of imlui's own or `imlui_add_app`'s `ICON` (before or after `imlui_add_resources`, after `imlui_add_app`; e.g. a multi-size `.ico` drawn for small sizes); `NONE` compiles none in, for an app whose own `.rc` has an icon (id 1 would clash). Does nothing elsewhere. The window's own icon is the root's [`icon`](elements.md#applicationwindow) prop. |
| `imlui_add_pak(<name> <manifest> [OUTPUT <file>])` | A target that builds a `.pak` archive (default: `<name>.pak` in `CMAKE_RUNTIME_OUTPUT_DIRECTORY`). |
| `imlui_set_warnings(<target>)`, `imlui_set_hardening(<target>)` | imlui's warning policy (strict flags, `-Werror`) and Debug hardening ([CODE_STYLE.md](../CODE_STYLE.md#warnings-and-compiler-checks)), only on the targets you call them on. |
| targets `imlui::imlui_rc`, `imlui::imlui_pack` | The build-time resource tools the functions above run: built on demand from source (a, b), or the installed executables (c). |
| option `IMLUI_DEV_PATHS` (default `ON`) | Dev builds bake each embedded group's source folder in, for hot reload; `OFF` for a build you ship ([Dev and ship builds](#dev-and-ship-builds)). Applies to the app's `imlui_add_resources` calls, and as a subproject to the library's own files too. |
| option `IMLUI_DEV_PATHS_RELEASE_OK` (default `OFF`) | Silences the configure warning about `IMLUI_DEV_PATHS=ON` in a `Release` or `MinSizeRel` build ([Dev and ship builds](#dev-and-ship-builds)). |
| option `IMLUI_EMBED_RESOURCES` (default: `OFF` with `IMLUI_DEV_PATHS` or `IMLUI_PACK_RESOURCES`, else `ON`) | Whether `imlui_add_resources` embeds the files: `OFF` in dev builds, so editing a resource needs no build; `ON` for a build you ship. `OFF` needs `IMLUI_DEV_PATHS=ON` or `IMLUI_PACK_RESOURCES=ON`. |
| cache variable `IMLUI_SKINS` (default empty) | The skins `imlui_add_app` and `imlui_add_ui_tests` link when a call gives no `SKINS` (nor, for the UI tests, `APP`): names (`material fluent`). Empty, so each call names its own. Programs made with `add_executable` don't follow it. |
| cache variable `IMLUI_ICONS` (default empty) | The icon packs `imlui_add_app` links besides its skins' when a call gives no `ICONS`: empty (the skins' packs alone), `all`, or names (`material`). `imlui_add_ui_tests` links them too, unless given `ICONS`. |
| option `IMLUI_PACK_RESOURCES` (default `OFF`) | Ship the files as `.pak` archives next to the executables instead of embedding them ([Dev and ship builds](#dev-and-ship-builds)). As a subproject, the library's own files too (`imlui.pak`). |
| option `IMLUI_IMGUI_DEMO` (default: `IMLUI_DEV_PATHS`) | Compiles Dear ImGui's demo window, which the [`ImGuiDemo`](elements.md#imguidemo) element shows. On in dev builds; off in a build you ship (`clang-ship`, `clang-pak`, Android, web), which then defines `IMGUI_DISABLE_DEMO_WINDOWS` for ImGui and everything that includes it: `ImGuiDemo` is still registered but shows nothing. |
| option `IMLUI_LTO` (default `OFF`) | Link-time optimization (clang's ThinLTO) of imlui, its vendored libraries and every target that links `imlui::imlui`: faster frames (about 17% in two benchmark scenes) for a slower build. For a `Release` build. Needs lld. Untested on other systems. Leave it `OFF` for an imlui you install: its libraries would only link with the same clang. |
| cache variables `IMLUI_HOST_TOOLS_DIR`, `IMLUI_HOST_TOOLS_BUILD_DIR`, `IMLUI_HOST_C_COMPILER`, `IMLUI_HOST_CXX_COMPILER` | Cross-compiling: where the build-machine copies of the resource tools come from ([Android](#android)). |
| variable `imlui_VERSION` | `0.1.0`: the `project()` version, or the found package's. |
| options `IMLUI_BUILD_TESTS`, `IMLUI_INSTALL` | As a subproject (a, b): default `OFF` (`ON` when imlui is the top-level project). |
| options `IMLUI_CHECK_CACHE`, `IMLUI_CHECK_CACHE_DIR` | SDL's configure-check results shared between build folders: `ON`, in `%LOCALAPPDATA%/imlui/check-cache` (`~/.cache/imlui/check-cache` elsewhere). A new build folder configures in seconds instead of minutes once one has run with the same toolchain ([Configure time](development.md#building-and-testing)). |
| cache variable `IMLUI_SANITIZERS` | As a subproject: e.g. `address,undefined` (see `cmake/ImluiSanitizers.cmake`). The flags reach imlui, its vendored libraries and every target that links `imlui::imlui`. On Windows ASan also needs `CMAKE_MSVC_RUNTIME_LIBRARY=MultiThreadedDLL` (as in the `clang-asan` preset). |

As a subproject imlui sets no global flags, doesn't set `CMAKE_RUNTIME_OUTPUT_DIRECTORY` or
`CMAKE_EXPORT_COMPILE_COMMANDS`, adds no install rules and has no `tidy` target: those are the app's choice. Its
vendored libraries are targets named `imlui_ext_<name>` (aliases `ext::<name>`), so they don't clash with an app's own
copies, with one exception and one shortcut:

- **SDL3** keeps its upstream target names (`SDL3-static`, `SDL3_Headers`, the aliases `SDL3::SDL3`,
  `SDL3::SDL3-static`, `SDL3::Headers`; its own CMake builds it, as a static library). If the app already has an
  `SDL3::SDL3` target when it adds imlui (its own copy, or `find_package(SDL3)`), imlui uses that one; an app that
  adds its own SDL3 *after* imlui must guard it with `if(NOT TARGET SDL3::SDL3)`. One executable can only hold one SDL
  anyway.
- **GoogleTest**: if the app already has `GTest::gtest_main` (for imlui's own tests) when it adds imlui, imlui uses
  the app's copy. Added after imlui, the app's copy doesn't clash, but both get linked: keep them the same version, or
  add the app's first. imlui logs through a logger of its own, so an app may use any logging library (spdlog
  included) without meeting a copy of imlui's.
- **GoogleTest for the app's own C++ tests**: added as source, imlui defines `imlui::gtest` and `imlui::gtest_main`
  (its vendored copy, or the app's `GTest::gtest_main` when the app has one), without `IMLUI_BUILD_TESTS`. They're
  built only when something links them, so an app without C++ tests pays nothing:
  `target_link_libraries(myapp_tests PRIVATE imlui::imlui imlui::gtest_main)` and, as for every program that links
  imlui, `imlui_set_skins(myapp_tests material)`. See
  [UI tests](ui-tests.md#the-library-underneath). An installed imlui ships its copy as the same targets, with
  `imlui::testing` (`imlui_add_ui_tests`, and `imlui_add_skin_tests` for an app's own skin).

imlui can't install a library it took from the app, so `IMLUI_INSTALL=ON` with an app's SDL3 stops the
configure. An installed imlui exports its vendored libraries as `imlui::ext_*`.

### 2. src/CMakeLists.txt

The same in all three ways:

```cmake
# src/CMakeLists.txt: paths are relative to src/
add_executable(my_app main.cpp)
target_sources(my_app PRIVATE FILE_SET CXX_MODULES BASE_DIRS ${CMAKE_CURRENT_SOURCE_DIR} FILES my_type.cppm) # if any
target_link_libraries(my_app PRIVATE imlui::imlui)
imlui_set_skins(my_app material)  # the skins it draws with: required (material, fluent, or both)
imlui_set_warnings(my_app)   # imlui's warning policy: strict flags, -Werror
imlui_set_hardening(my_app)  # -ftrapv in Debug
imlui_add_resources(my_app resources/resources.lua NAME my_app)  # generates module imlui.embedded.my_app
```

`imlui_add_app(my_app main.cpp BACKENDS gui SKINS material ...)` may stand for the first, third and fourth lines: the same
executable, and on Android an APK ([Your first Android app](#your-first-android-app)).

**Every app made with `imlui_add_app` says what it is shown in**: `BACKENDS gui`, `BACKENDS tui`
([In a terminal](terminal.md)), or both, the first being the one it starts in. Without it the configure stops.

**Every app lists its skins.** There is no default: a program that links `imlui::imlui` and names no skin stops the
configure with an error that names it. List the skins the app draws with, `SKINS material` (Material only),
`SKINS fluent` (Fluent only) or `SKINS material fluent` (both), in `imlui_add_app`, or in `imlui_set_skins(my_app ...)`
after `add_executable` ([Designs](theming.md#designs)). Only those are registered, and the first one is the app's
default design, what a theme with no `design` draws with. A skin left out costs nothing: an app built with
`SKINS material` carries neither Fluent's code nor its fonts. Each skin brings its icon pack, so `SKINS fluent` links
Fluent's icons and not Material Icons; add `ICONS material` for icons of the app's own named the Material way
([Icons](theming.md#icons)). Its UI test executable, if it has one, is a program of its own that takes the app's
choice: `imlui_add_ui_tests(my_app_uitests APP my_app)` links the skins and icon packs `my_app` chose, in the same
order, wherever and whenever `my_app` is made ([UI tests](ui-tests.md)).

A program that links imlui but draws no UI, such as the C++ tests of a parser of yours, chooses `none`:
`imlui_set_skins(my_parser_tests none)`. It carries no skin and no icon pack (so no fonts); a frame or a theme it
asks for anyway is an error that says "this program was built with SKINS none", not a crash.

#### Optional features

Some of imlui's larger parts are **features**, which an app links only when it names them: `FEATURES charts calendar`
in `imlui_add_app` (or `imlui_set_features(my_app charts calendar)` after `add_executable`). Without a `FEATURES` line
an app has the core alone, which is not an error: the app then carries none of the features' code, platform libraries
or Lua files. **[Optional features](features.md)** lists them (notifications, charts, audio, file dialogs, Markdown,
the calendar, the color picker, tables, docking and more) with what each gives and adds to a program. An app with `audio` can link only the decoders it needs:
`AUDIO_FORMATS wav ogg` (all four without it). The configure says
which ones the app links and what else there is:

```
-- imlui: my_app (gui) links the features: charts calendar. Also available (FEATURES <name>, docs/features.md):
  notifications  notify, onNotification: the system's notifications (Windows, Linux, Android)
  audio          playSound and the AudioPlayer element: WAV, Ogg, MP3 and FLAC, the output devices
  ...
```

A script can list the features its program has with [`features()`](lua-api.md#optional-features), and a call into a
feature the program doesn't link is an error that names the feature and the line to add (the editor shows those names
struck through, with the same hint):

```
main.lua:12: notify: the notifications feature isn't linked in this program: add it to the program's FEATURES
(imlui_add_app(<target> ... FEATURES notifications))
```

The build also reads the app's scripts and warns at the first use of an unlinked feature's name in each, with its line
(`booking.lua:40: warning: DatePicker is the calendar feature's, which my_app doesn't link: add calendar to its
FEATURES ...`); `-DIMLUI_FEATURES_STRICT=ON` makes that an error ([The build checks the
scripts](features.md#the-build-checks-the-scripts)).

`imlui_add_ui_tests(my_app_uitests APP my_app)` takes the app's features as it takes its skins; without `APP` it takes
`FEATURES` of its own.

### 3. main.cpp

The host names no file paths. It passes the app's embedded packages to `defaultConfig`, registers its C++ types and
singletons (if any, see [Registering C++ types](extending.md)) and runs:

```cpp
// src/main.cpp: module-only translation unit (no #include)
import imlui;
import imlui.embedded.my_app;

int main(int argc, char** argv) {
    imlui::Engine engine{imlui::defaultConfig(argc, argv, imlui::embedded::my_app::packages())};
    // engine.registerType<my_app::Gauge>("Gauge");
    // engine.registerSingleton("backend", backend);
    return engine.run();
}
```

### 4. resources.lua and the scripts

```lua
-- src/resources/resources.lua: the app's files, embedded as app:/ (app:/main.lua is the entry script)
return {
    prefix = "app",
    base = ".", -- this folder; the manifest itself is never matched by a pattern
    include = { "**/*.lua", "**/*.png", "**/*.jpg" },
}
```

`src/resources/main.lua` returns the root element; see [Your first script](#your-first-script). A file added under
`src/resources/` is embedded on the next build; no CMake change. The manifest format (groups, mount folders, `exclude`,
`compress`) is in [Architecture](architecture.md#resource-manifests).

### 5. Build and run

```sh
cmake --preset clang-debug
cmake --build build/clang-debug
build/clang-debug/bin/my_app
```

The executable carries everything inside: the library's Lua and fonts, and the app's files. It runs on its own,
copied anywhere.

The window starts hidden. It appears once the script has loaded, with the title and size taken from the root
`ApplicationWindow`.

## Command line

`my_app [script.lua]`: a script argument replaces the app's own `app:/` files. Its folder is mounted at `app:/`
and it becomes the entry script. A relative path is taken relative to the current directory, and when no such file
exists there, relative to the executable's folder. Any imlui app can so run another script, which is handy for
trying one out: `build/clang-debug/bin/my_app path/to/hello.lua`. The script is the first argument that ends
in `.lua` (any case) and doesn't start with `-`: options are never taken for it (the host's own, or `-psn_...`, which
macOS passes to an app started from the Finder), so name a script that starts with `-` as `./-name.lua`.

**The script's arguments.** Every other argument goes to the script, as `args` (UTF-8, also from Windows' UTF-16
command line) and through `option(name)`: `my_app --page lists notes.txt`, or in a dev run `my_app main.lua --page
lists`. imlui's own options below are taken out first; everything after `--` is the script's alone, imlui's option
names and `.lua` files included (`my_app -- --screenshot` gives the script `--screenshot`). A shipped app gets them
the same way. A relative file name among them becomes a full path with `absolutePath(name)`. On Android, iOS and in a
browser the list is empty. See [Command line](lua-api.md#command-line).

`my_app --screenshot <file.png>` saves the window as a PNG once the UI has settled (no frame asked for: the start's
transitions over, images loaded) and exits, with 1 when it couldn't save it: for docs, a tool or a quick look at a
page. A UI that never settles (a spinner) is taken 5 seconds after the window opened. `--screenshot-after <seconds>`
takes it that long after the window opened instead. The image is the window's client area in physical pixels, what
the GPU drew (any renderer); it needs a desktop with a display (not a headless CI runner). The window shows but never
takes the focus on Windows, maximized or fullscreen neither, so it can run while you type elsewhere (`window.focused` is
`false` in it); on Linux it asks the window manager not to give it. Scripts take one with
[`screenshot(path)`](lua-api.md#screenshots).

```sh
my_app --screenshot lists.png -- --page lists        # the app opens its lists page, the screenshot, then exit
my_app main.lua --screenshot-after 2 --screenshot s.png
```

`my_app --backend <name>` (or `IMLUI_BACKEND=<name>`) starts an app that links several [backends](features.md#backends) in
that one: `--backend tui`. A terminal's colors are found by themselves; `IMLUI_TERMINAL_COLORS` (`16`, `256`, `true`)
decides instead ([In a terminal](terminal.md#colors)).

`my_app --lua-defs <dir>` (or `IMLUI_LUA_DEFS=<dir>`) writes the editor definitions of the DSL and of every type the
app registered into `<dir>` and exits, without a window. Point the Lua language server at that folder for completion
and type checks in your scripts: see [Editor support: Lua definitions](extending.md#editor-support-lua-definitions).

## Hot reload

While the app runs, the engine checks every 400 ms for changed `.lua` files: those in the app's folders (`app:/`,
including subfolders) and the library (`imlui:/`, `src/resources/`), and every file the running script read through
`ui.resource` (a file it no longer reads after a reload stops being watched), looked for with `ui.resource.exists`, or
tried to read or `require` without finding it (creating it reloads). A script given on the command line (`my_app
tool.lua`) is watched only that way: its folder's subfolders aren't searched for new `.lua` files, since it may be any
folder. When a file changes, it builds a **fresh Lua state** and runs the script again:

- Lua state (element-local values, timers, connections) starts over, and the theme resets to the default before the
  script runs. The `state{}` tables keep their values: plain data (numbers, strings, booleans, tables of those) carries
  over to the matching state of the new script, by order within the file or by name (`state("prefs", { ... })`). See
  [State across a hot reload](lua-api.md#state-across-a-hot-reload).
- The window size is applied again only if the script changed `width`/`height`.
- If the new script fails to load, the **previous UI keeps running**. The error appears in an overlay at the
  bottom of the window, with **Dismiss** and **Reload** buttons.

You can also reload from Lua with `reload()`, from a menu item for example; `reload { fresh = true }` also starts the
states from their initial values.

What a reload keeps and what it builds anew, in one list: [What a hot reload keeps](behavior.md#what-a-hot-reload-keeps).

## Dev and ship builds

Two options decide where a build reads its files from; the second follows the first unless you set it:

```sh
cmake --preset clang-debug   # dev: source folders, nothing embedded
cmake --preset clang-ship    # ship: Release, everything embedded, no source paths (IMLUI_DEV_PATHS=OFF)
cmake --preset clang-pak     # ship with archives: Release, files in .pak next to the executable (IMLUI_PACK_RESOURCES=ON)
```

| | `IMLUI_DEV_PATHS` | `IMLUI_EMBED_RESOURCES` | Files come from |
|---|---|---|---|
| Dev build (default, also the `clang-release` preset) | `ON` | `OFF` | the source folders: editing a Lua file, an image or a font hot-reloads and needs no build (`ninja: no work to do`) |
| Build you ship (the `clang-ship` preset) | `OFF` | `ON` | the executable alone, plus whatever `.pak` or folder you put next to it |
| Build you ship with archives (the `clang-pak` preset, `IMLUI_PACK_RESOURCES=ON`) | `OFF` | `OFF` | the `.pak` archives the build writes next to the executable (`<name>.pak` per `imlui_add_resources`, `imlui.pak` for the library's files when imlui is a subproject): ship the executable with them. A smaller executable, and the files can be replaced without relinking it |
| Dev build that embeds (`-DIMLUI_EMBED_RESOURCES=ON`) | `ON` | `ON` | the source folders over the embedded copies; editing a file re-embeds on the next build. Run it with the environment variable `IMLUI_DEV_PATHS=0` to try it as it would ship |
| (error at configure) | `OFF` | `OFF` | nothing, unless `IMLUI_PACK_RESOURCES=ON`: the configure stops |

`clang-ship` is `clang-release` with `IMLUI_DEV_PATHS=OFF` (`IMLUI_EMBED_RESOURCES` then defaults to `ON`); the other
presets set neither option, so `clang-release` is an optimized dev build. Without the preset, configure a build you
ship in a fresh build folder with `-DIMLUI_DEV_PATHS=OFF`; in a folder that was configured as a dev build, also pass
`-DIMLUI_EMBED_RESOURCES=ON`, as the cached `OFF` stays. `IMLUI_DEV_PATHS` defaults to `ON` in every build type, so
a configure with `CMAKE_BUILD_TYPE` `Release` or `MinSizeRel` that leaves it `ON` prints a warning (nothing embedded,
absolute source paths in the executable): it's usually meant to be a build you ship. A Release build that keeps dev
paths on purpose sets `-DIMLUI_DEV_PATHS_RELEASE_OK=ON` to silence it, as imlui's `clang-release` preset does. A dev build's
executable needs the source tree: moved elsewhere, it logs an error naming each missing source folder.
Scripts get the whole Lua `debug` library only in a dev build of imlui's own files, that is with imlui added as source
(`add_subdirectory`, FetchContent) and `IMLUI_DEV_PATHS=ON`; a build you ship, and every app built against an
installed imlui (`find_package`), gives them `debug.traceback` alone. Set `EngineConfig::fullDebugLibrary` on the
config `defaultConfig()` returns to choose yourself.
For faster frames at the price of a slower build, add `-DIMLUI_LTO=ON` (link-time optimization) to a build you ship.
Dear ImGui's demo window ([`ImGuiDemo`](elements.md#imguidemo)) follows `IMLUI_DEV_PATHS` too (`IMLUI_IMGUI_DEMO`): a
build you ship doesn't carry it, and an `ImGuiDemo` in its UI shows nothing.
`imlui_add_resources(... EMBED ON)` embeds one manifest whatever the option says (a test that runs an executable
alone, say).

| `IMLUI_DEV_PATHS` | Effect |
|---|---|
| `ON` (default) | Every package remembers the folder its files come from (the `base` of its group in the resource manifest: the app's `src/resources/`, imlui's `src/resources/` and `external/fonts/`, ...), and `defaultConfig` mounts those folders (over the embedded copies, if any), so editing them hot-reloads without rebuilding. Each folder serves only the files its manifest group selects, as the build embeds them: a file the manifest leaves out isn't found in development either, and a new file that matches a pattern is there at once. In an app that's the app's own `src/resources/`, and `vendor/imlui/src/resources/` and `vendor/imlui/external/fonts/` for the library. Setting the environment variable `IMLUI_DEV_PATHS=0` ignores them at runtime where the files are embedded. |
| `OFF` | No source paths are compiled in: the app runs from its embedded files. Use this for a build you move or ship. |

Either way, files next to the executable override the embedded ones: any `*.pak` archive (`.PAK` too), which mounts itself where
it was built for (see [Shipping an app](#shipping-an-app)), and, above those, a folder named after a prefix: `app/`
for `app:/` (the app's files) and `imlui/` for `imlui:/` (the library's Lua side; `imlui/fonts/` for the fonts).
The app's files are [resources](lua-api.md#resources); the entry script is always `app:/main.lua` (or the script
given on the command line).

## Shipping an app

The app lists its scripts and data in its resource manifest and embeds them with `imlui_add_resources`, as above.
Text and fonts are stored zstd-compressed and decompressed on first read. Configure the build you ship with
`-DIMLUI_DEV_PATHS=OFF`, so it holds no source paths and embeds every file (`IMLUI_EMBED_RESOURCES` defaults to `ON`
then); the executable then needs nothing next to it.

An `app/` folder next to the executable overrides single embedded `app:/` files. To update files without
rebuilding, ship a `.pak` next to the executable: `imlui_add_pak(patch patch/resources.lua)` in CMake (a manifest
like the one above), or `imlui_pack patch.pak app:/ <folder>` by hand. Archives override embedded files, and loose
folders override both (see [Architecture](architecture.md#embedding-and-archives)).

An app with `FEATURES video` plays its videos on Linux with the FFmpeg of the user's system, which not every
distribution installs by default: a package of the app's names it as a dependency (Debian and Ubuntu: `ffmpeg`, or
the `libavformat` of the release packaged for; Arch: `ffmpeg`; Fedora: `ffmpeg` from RPM Fusion, as Fedora's own
`ffmpeg-free` can't decode H.264). Without it the app runs and its videos say what to install
([video](features.md#video)).

## Your first script

`src/resources/main.lua` of a new app, or a script anywhere, run with `my_app path/to/hello.lua`:

```lua
-- hello.lua
local s = state { name = "", clicks = 0 }

theme { seed = "#0061A4", dark = false }

return ApplicationWindow {
    title = "Hello", width = 480, height = 320,

    Column {
        spacing = 16,
        Text { text = "Hello, imlui", style = "headlineMedium" },
        TextField { label = "Your name", icon = "person", text = bind(s, "name") },
        Row {
            spacing = 8,
            Button {
                text = "Greet", icon = "waving_hand",
                enabled = function() return s.name ~= "" end,
                onClicked = function()
                    s.clicks = s.clicks + 1
                    snackbar("Hi, " .. s.name .. "!")
                end,
            },
            Text { text = function() return ("%d greetings"):format(s.clicks) end, color = "onSurfaceVariant" },
        },
    },
}
```

How it works:

- The script **returns the root element**, usually an `ApplicationWindow`.
- Every element type (`Column`, `Button`, ...) and every helper (`state`, `bind`, `theme`, `snackbar`, ...) is a
  global in the script. See [Lua API](lua-api.md).
- `function() ... end` property values are **bindings** that are evaluated again every frame. `bind(s, "name")`
  is a **two-way binding**: typing in the field writes `s.name`.
- To reuse a piece of UI, put it in its own file next to the script and `require` it. See
  [components](lua-api.md#components-and-require).

To keep the user's choices between runs, name the app (its [storage](lua-api.md#storage) folder) and make the
state a [`savedState`](lua-api.md#savedstatefile-defaults---proxy): it starts from the file the last run saved and
saves itself when it changes. `persist = true` reopens the window at the size, zoom and maximized state it was
left in:

```lua
ui.app { app = "Hello" }
local s = savedState("settings.lua", { name = "", clicks = 0 })
...
return ApplicationWindow {
    title = "Hello", width = 480, height = 320, persist = true,
    ...
}
```

Next: [Elements](elements.md) for all props, and [Theming](theming.md) for colors and typography.

## Building imlui on its own

On its own, imlui builds the library, the resource tools and the tests (no app):

```sh
cmake --preset clang-debug            # or clang-release, clang-ship, clang-asan
cmake --build --preset clang-debug    # same as: cmake --build build/clang-debug
ctest --preset clang-debug
```

| Preset | Build dir | Build type |
|---|---|---|
| `clang-debug` | `build/clang-debug` | Debug |
| `clang-release` | `build/clang-release` | Release |
| `clang-ship` | `build/clang-ship` | Release with `IMLUI_DEV_PATHS=OFF`: everything embedded, no source paths (a build you ship or install) |
| `clang-asan` | `build/clang-asan` | Debug + AddressSanitizer + UBSan |
| `web` | `build/web` | Release build for the browser, everything embedded (needs `EMSDK`, see [Web](#web-experimental)) |
| `android-arm64`, `android-x86_64` | `build/android-arm64`, `build/android-x86_64` | Release cross build for Android, everything embedded ([Android](#android)) |

Every `src/**/*.cppm` file is picked up by a `CONFIGURE_DEPENDS` glob (in `src/CMakeLists.txt`), so adding or removing a
module needs no CMake edits. `compile_commands.json` is exported, which clangd, clice and clang-tidy use. To try a
library change in a real app, see [Development](development.md#trying-changes-in-an-app).

Built on its own, imlui also has install rules and a CMake package (`IMLUI_INSTALL`, `ON` when it's the top-level
project): `cmake --install build/clang-ship --prefix <prefix>` lays out a prefix that apps use with
`find_package(imlui CONFIG)` ([way c](#1-adding-imlui-to-your-project)). An installed copy has no source folders to
read, so with `IMLUI_INSTALL=ON` a dev build also builds an embedded copy of the library's files for the install
(target `imlui_files_install`). Nothing in the build links it: editing `src/resources/` re-embeds that copy only,
and rebuilds nothing the tests use. The package tests
(`ctest --preset clang-debug -L package`, see [Development](development.md#package-tests)) build a small app against
imlui in each of the three ways.

## Android

imlui builds for Android (arm64-v8a for devices, x86_64 for the emulator), and an app runs on the emulator (x86_64,
Android 16 and 10), not yet checked on a device. The NDK's own clang and libc++ can't build it (no `import std`), so
the build uses the host clang (the one the [prerequisites](#prerequisites) ask for) with the NDK's sysroot and a
libc++ built from the same LLVM release, with its module sources. No Gradle: CMake builds the APK.

**1. Set up, once.** `tools/android/build-toolchain.sh` (Git Bash on Windows, or Linux) puts everything under one
folder, `ROOT`: it downloads the NDK (r30) and the LLVM sources of the host clang's version and builds a static libc++
per ABI; with `SDK=1` it also installs the Android SDK and a JDK, which packaging an app needs (building imlui alone
doesn't):

```sh
ROOT=E:/Android SDK=1 bash tools/android/build-toolchain.sh
```

With `SDK=1` it downloads Google's command-line tools to `$ROOT/sdk/cmdline-tools/latest` and a JDK (Eclipse
Temurin 21) to `$ROOT/jdk`, each checked against the checksum its vendor publishes, and installs `platform-tools`, the
newest stable build-tools and `platforms;android-36`. It shows each SDK licence not yet accepted and asks you to
accept it before installing anything, so run it in a terminal. `EMULATOR=1` adds the emulator and the system image
`system-images;android-36;google_apis;x86_64`; `CLEAN=1` deletes the downloads, the LLVM sources and the build
folders afterwards (about 2 GB). About 2.5 GB under `ROOT` without them, 1 GB more for the SDK and the JDK.

It ends by printing the one variable to set, as an environment variable or with `-D` on the first configure:

```sh
export IMLUI_ANDROID_ROOT=E:/Android
```

The toolchain file `cmake/toolchains/android-clang.cmake` finds the libc++ for the host clang in it
(`$ROOT/toolchain/llvm-<version>-android`) and the NDK that libc++ was built with (`$ROOT/ndk/r30`), and
`imlui_add_app` finds `$ROOT/sdk` and `$ROOT/jdk`. All of it is cached, so a re-configure needs no environment.

**After a clang upgrade**, run the script again: the libc++ must come from the compiler's own LLVM release, and the
configure stops with both versions when it doesn't. The script builds only what is missing (a libc++ already
installed for this clang is kept; `SKIP_LIBCXX=1` skips the NDK and libc++ altogether, to add the SDK to an existing
setup).

**Overrides**, each `-D` or an environment variable of the same name, taking precedence over the root:

| Variable | Default |
|---|---|
| `IMLUI_ANDROID_LIBCXX` | `$ROOT/toolchain/llvm-<host clang version>-android` |
| `ANDROID_NDK` (or `ANDROID_NDK_ROOT`, `ANDROID_NDK_HOME`) | The NDK named in the libc++'s `imlui-toolchain.txt`; for an older install without it, the newest `$ROOT/ndk/*` with a sysroot |
| `ANDROID_HOME` (or `ANDROID_SDK_ROOT`) | `$ROOT/sdk`, else Android Studio's SDK: `%LOCALAPPDATA%/Android/Sdk` (Windows), `~/Library/Android/sdk` (macOS), `~/Android/Sdk` (Linux) |
| `JAVA_HOME` | `$ROOT/jdk`, else `javac` on `PATH`, else Android Studio's bundled JBR (`%ProgramFiles%/Android/Android Studio/jbr`, `/Applications/Android Studio.app/Contents/jbr/Contents/Home`, `/opt/android-studio/jbr`) |
| `ANDROID_ABI` | `arm64-v8a`, or `x86_64` (the presets set it) |
| `ANDROID_PLATFORM` | The minimum API level, 29 |

So an SDK and a JDK from Android Studio need no setting at all, and a JDK of your own is `JAVA_HOME` (17 or later).

**Building imlui alone** for Android: the presets `android-arm64` and `android-x86_64` (Release, everything embedded):

```sh
cmake --preset android-arm64
cmake --build --preset android-arm64    # build/android-arm64; android-x86_64 the same
```

The resource tools `imlui_rc` and `imlui_pack` run during the build, so they must be built for the build machine:
the first build does that itself (`build/host-tools`, which both presets share; see
[Resource tools](development.md#resource-tools)).

### Your first Android app

An Android app is the same app as on the desktop: a `main.cpp` with a plain `main`, and its Lua. Three changes make
it build an APK too.

**1. `src/CMakeLists.txt`: `imlui_add_app` instead of `add_executable`.** It creates the target, links
`imlui::imlui` and the skins `SKINS` names (instead of `imlui_set_skins`): an executable on the desktop, and on Android `libmain.so` plus a target `<target>_apk` that packages
it with SDL's Java side and imlui's activity, `ImluiActivity`, into `bin/<target>-<ABI>.apk`. Nothing else changes,
and the same file builds both:

```cmake
# src/CMakeLists.txt
imlui_add_app(my_app main.cpp BACKENDS gui SKINS material PACKAGE org.example.my_app LABEL "My app")
imlui_set_warnings(my_app)
imlui_set_hardening(my_app)
imlui_add_resources(my_app resources/resources.lua NAME my_app)
```

`main.cpp` stays as on the desktop, with `main` visible to the dynamic linker (it is by default; with
`-fvisibility=hidden`, mark it `[[gnu::visibility("default")]]`):

```cpp
int main(int argc, char** argv) {
    imlui::Engine engine{imlui::defaultConfig(argc, argv, imlui::embedded::my_app::packages())};
    return engine.run();
}
```

**2. `CMakePresets.json`: a preset per ABI**, inheriting imlui's (here imlui is the submodule `vendor/imlui`), next
to the desktop ones:

```json
{
  "version": 6,
  "include": ["vendor/imlui/cmake/presets/android.json"],
  "configurePresets": [
    { "name": "android-arm64", "inherits": "imlui-android-arm64" },
    { "name": "android-x86_64", "inherits": "imlui-android-x86_64" }
  ]
}
```

`cmake/presets/android.json` (presets version 4, so the app's file must be version 4 or later; the include is
relative to it) holds three hidden presets. `imlui-android-base` has the Ninja generator, clang, imlui's toolchain
file `$env{IMLUI_CMAKE_DIR}/toolchains/android-clang.cmake`, Release, the build folder `build/<preset>` and
`IMLUI_HOST_TOOLS_BUILD_DIR` set to `build/host-tools`, so both ABIs share one build of the resource tools.
`imlui-android-arm64` and `imlui-android-x86_64` add `ANDROID_ABI`. An app's preset can add or override cache
variables, as below for several ABIs. `IMLUI_CMAKE_DIR` is imlui's `cmake` folder, set in the presets' `environment`:
`${sourceDir}/vendor/imlui/cmake` unless the app's preset sets it, for imlui elsewhere
(`"environment": { "IMLUI_CMAKE_DIR": "${sourceDir}/external/imlui/cmake" }`). The presets file can't find the
toolchain file next to itself: CMake expands `${fileDir}` in an inherited field as the inheriting preset's file.

`IMLUI_DEV_PATHS` is `OFF` by default when cross-compiling, so the app's resources are embedded: a device has no
source tree. With `IMLUI_PACK_RESOURCES=ON` and `IMLUI_EMBED_RESOURCES=OFF` they go into the APK's assets as `.pak`
archives instead (see Resources, below).

An installed imlui (`find_package`) has the presets file in `<prefix>/lib/cmake/imlui/presets/android.json` and the
toolchain file in `<prefix>/lib/cmake/imlui/toolchains/`: the include names the presets file by its full path, or, in
presets version 7 and later, through an environment variable
(`"$penv{IMLUI_PREFIX}/lib/cmake/imlui/presets/android.json"`), and `IMLUI_CMAKE_DIR` is `<prefix>/lib/cmake/imlui`
(`"$penv{IMLUI_PREFIX}/lib/cmake/imlui"`). `IMLUI_HOST_TOOLS_BUILD_DIR` is unused there: such a build takes the
resource tools from `IMLUI_HOST_TOOLS_DIR` (see What else is in place, below).

**3. Build, install, run:**

```sh
export IMLUI_ANDROID_ROOT=E:/Android                         # the first configure only
cmake --preset android-x86_64
cmake --build build/android-x86_64 --target my_app_run      # builds the APK, installs it on the emulator, starts it
cmake --build build/android-x86_64 --target my_app_logcat   # the app's log (imlui's tag is imlui); Ctrl+C stops
```

`my_app_run` builds `my_app_apk` (`build/android-x86_64/bin/my_app-x86_64.apk`), installs it (`adb install -r`),
stops the app if it runs (`am force-stop`: the activity is single-instance, so a start alone would only bring the old
build back to the front) and starts it (`am start -W`), so every run starts the new build afresh. It fails, and says
why, when there is no device, when the install fails (for example over an app of the same package signed with another
key: `adb uninstall` it) or when the app no longer runs once started. `my_app_logcat` streams the app's log until
Ctrl+C: while the app runs, every line its process logged since it started (`logcat --pid`); when it doesn't (it
crashed), the lines tagged `imlui`, `SDL`, `AndroidRuntime` and `DEBUG`, where a native crash's backtrace is. Both use
the SDK's adb (`$ANDROID_HOME/platform-tools`, else `adb` on `PATH`) and the only device or emulator; with several,
`-DIMLUI_ANDROID_SERIAL=<serial>` (a serial from `adb devices`) or the environment's `ANDROID_SERIAL` picks one. With
adb alone, the same is:

```sh
adb install -r build/android-x86_64/bin/my_app-x86_64.apk
adb shell am force-stop org.example.my_app
adb shell am start -W -n org.example.my_app/org.imlui.ImluiActivity
adb logcat --pid=$(adb shell pidof org.example.my_app)        # or: adb logcat -s imlui SDL AndroidRuntime DEBUG
```

The APK is signed with the debug key `~/.android/debug.keystore` (created on first use, password `android`), as
Android Studio's debug builds are: fine for sideloading, not for a store.

**`imlui_add_app`** (`cmake/ImluiAndroid.cmake`):

```cmake
imlui_add_app(<target> <source>... BACKENDS <backend>... SKINS <skin>...
              [PACKAGE <id>] [LABEL <text>] [ICON <png>] [NOTIFICATION_ICON <png or xml>]
              [VERSION_CODE <n>] [VERSION_NAME <text>] [MIN_SDK <api>] [TARGET_SDK <api>]
              [ACTIVITY <class>] [JAVA_SOURCES <file>...] [RES_DIR <dir>] [MANIFEST <file>]
              [PERMISSIONS <name>...] [ICONS <pack>...] [FEATURES <feature>...] [AUDIO_FORMATS <format>...]
              [PWA] [BACKGROUND <color>]
              [KEYSTORE <file>] [KEY_ALIAS <alias>] [KEYSTORE_PASS <spec>] [KEY_PASS <spec>])
```

| Option | Notes |
|---|---|
| `PACKAGE` | The application id, e.g. `org.example.my_app`. Required on Android; checked everywhere. |
| `LABEL` | The name under the launcher icon (default: `<target>`): the string resource `imlui_app_label`, which `RES_DIR` may translate (`values-fr/strings.xml`). |
| `ICON` | The app's icon, a PNG (default: imlui's), 256 x 256 at best. On Android the launcher icon (`mipmap-xxxhdpi/ic_launcher.png`); on Windows the executable's icon (Explorer, a pinned task bar button): the PNG wrapped into an `.ico` as it is (`imlui_rc --png-ico`; Windows scales it for small sizes, a hand-drawn multi-size `.ico` given to `imlui_set_app_icon` after `imlui_add_app` replaces it). The window's own icon is the root's [`icon`](elements.md#applicationwindow) prop, at run time. macOS and Linux keep an app's icon outside the executable. |
| `NOTIFICATION_ICON` | Android: the notifications' small icon (the status bar's, and the one in a notification's header), white on transparent, since Android draws it from its alpha alone: a vector drawable (`.xml`, every density) or a PNG (`.png`, put at xxxhdpi: 96 x 96). Default: imlui's, a disc with an "i" (`android/res/drawable/imlui_notification.xml`). It becomes the drawable `imlui_notification`, which a `RES_DIR` file of that name replaces too. See [Notifications](#notifications), below. |
| `VERSION_CODE`, `VERSION_NAME` | Default `1` and `1.0`. |
| `MIN_SDK` | Default: the toolchain's `ANDROID_PLATFORM` (29), which `libmain.so` is built for; not lower. |
| `TARGET_SDK` | Default: the newest platform in the SDK, whose `android.jar` the Java is compiled against. |
| `ACTIVITY` | The activity class (default `org.imlui.ImluiActivity`): a subclass of `ImluiActivity` from `JAVA_SOURCES`. `.Name` means `<PACKAGE>.Name`. |
| `JAVA_SOURCES` | The app's own `.java` files. |
| `RES_DIR` | The app's own Android resources (a `res/` folder), over imlui's: a file of the same name and configuration replaces imlui's (the theme `ImluiTheme`, the icon, the label). |
| `MANIFEST` | The app's own `AndroidManifest.xml` template instead of imlui's (`android/AndroidManifest.xml.in`), configured the same way (`@IMLUI_APK_PACKAGE@`, `@IMLUI_APK_ACTIVITY@`, `@IMLUI_APK_PERMISSIONS@`): for intent filters, other activities, manifest entries `PERMISSIONS` doesn't write. With `PERMISSIONS`, the template must have `@IMLUI_APK_PERMISSIONS@` on a line of its own inside `<manifest>` (the configure stops otherwise). |
| `PERMISSIONS` | The permissions the app may ask for at run time (see [Permissions](#permissions), below): `camera`, `microphone`, `location`, `photos`, `contacts`, `bluetooth`, `internet`, a feature's own (`notifications`, which needs `FEATURES notifications`), or a permission's full name (`android.permission.VIBRATE`), passed through. Any other name stops the configure, and so does a feature's name without the feature. Unlike the other Android options it matters on every platform. |
| `BACKENDS` | Required: what the app is shown in, `gui`, `tui` or both (`imlui_set_backends`), the first being the one it starts in. `tui` next to `gui` is left out on Android, iOS and the web. On Windows an app for `gui` alone opens no console in a build to ship (`IMLUI_DEV_PATHS=OFF`). See [Backends](features.md#backends). |
| `SKINS` | Required: the skins the app registers, with their code, their fonts and their icon packs (`imlui_set_skins`): `material`, `fluent` or your own, the first being the default design. Without it, `IMLUI_SKINS` (default empty); no skin at all stops the configure. Like `PERMISSIONS` it matters on every platform; on Android a skin left out keeps `libmain.so` and the APK smaller. See [Designs](theming.md#designs). |
| `ICONS` | The icon packs the app links besides its skins' packs (`imlui_set_skins`): `material`, `fluent`, `all`, or your own. Default: `IMLUI_ICONS` (none). `SKINS fluent ICONS material` adds Material Icons for the app's own icons named the Material way. On Android a pack left out keeps the APK smaller. See [Icons](theming.md#icons). |
| `FEATURES` | The optional features the app links (`imlui_set_features`), with those they depend on: `notifications`, `charts`, `audio`, `filedialogs`, `markdown`, `calendar`, `colorpicker`, `table`, `docking`, `keyhints`, `twemoji`, `textshaping`, `video`, `camera`, `microphone`, `recording`, `gallery` or your own. Default: none, the core alone ([Optional features](#optional-features)). On Android a feature's files go into the APK as its own `.pak` when packed. |
| `AUDIO_FORMATS` | With `FEATURES audio`: the formats the app decodes (`wav`, `ogg`, ...; all four without it), so the other decoders aren't linked. See [Optional features](#optional-features). |
| `PWA` | The web build: an app the browser offers to install, which starts without a network after the first visit. See [Web](#web-experimental). |
| `BACKGROUND` | The web build: the page's color (`#rrggbb`) until the app draws, also an installed app's start screen; give it the theme's background. With or without `PWA`. See [Web](#web-experimental). |
| `KEYSTORE`, `KEY_ALIAS`, `KEYSTORE_PASS`, `KEY_PASS` | Sign with this keystore instead of the debug one. The passwords in apksigner's forms (`pass:<text>`, `env:<variable>`, `file:<file>`; prefer `env:`: the command line is in the build files); without them apksigner asks. |

The tools are found at configure time and cached: the SDK from `ANDROID_HOME` (`-D`, or the environment's
`ANDROID_HOME` or `ANDROID_SDK_ROOT`), its newest build-tools (`IMLUI_ANDROID_BUILD_TOOLS` picks a version), the JDK
from `JAVA_HOME` (else `javac` on `PATH`). When one is missing the configure warns, `<target>_apk` fails saying what
is missing, and `libmain.so` still builds. adb is found the same way (`ANDROID_HOME`'s `platform-tools`, else `PATH`):
without it `<target>_run` and `<target>_logcat` fail and say so. `<target>_apk` isn't part of `all` (a build preset can name it in
`targets`). It runs javac (Java 11 bytecode) and d8 on SDL's Java side and imlui's activity (plus `JAVA_SOURCES`),
aapt2 on the manifest and resources, adds `libmain.so` stripped and stored uncompressed (`extractNativeLibs="false"`:
Android maps it from the APK), aligns it to 16 KB pages (`zipalign -P 16`) and signs it (`apksigner`). In a packed build the `.pak` archives go
into `assets/`, stored uncompressed too (see Resources, below).

`<target>_apk` holds one ABI: the ABI of its build. Phones are arm64-v8a, the emulator on a PC x86_64.

**One APK, several ABIs.** An APK that runs on both, one `lib/<abi>/libmain.so` each as Gradle's are, comes from one
build that names the others: the cache variable `IMLUI_ANDROID_ABI_BUILDS` lists the build folders of the same app
for other ABIs (relative paths: to this build's folder). It adds the target `<target>_multi_apk`, which builds
`<target>` in each of them (`cmake --build`, after this build's own library), reads each library's ABI from its ELF
header, and packages them all with this build's into `bin/<target>.apk`, every library stripped, stored and 16
KB-aligned as in `<target>_apk` (which is unchanged), and `<target>_multi_run`, which installs and starts that APK
as `<target>_run` does its own. In the presets above:

```json
{ "name": "android-arm64", "inherits": "imlui-android-arm64",
  "cacheVariables": { "IMLUI_ANDROID_ABI_BUILDS": "${sourceDir}/build/android-x86_64" } }
```

```sh
cmake --preset android-x86_64                       # once: the other builds must be configured
cmake --preset android-arm64
cmake --build build/android-arm64 --target my_app_multi_apk   # build/android-arm64/bin/my_app.apk: arm64-v8a, x86_64
cmake --build build/android-arm64 --target my_app_multi_run   # that APK, on a phone or the emulator
```

imlui's presets file has no preset for this: the folder it names is the app's own x86_64 preset's.

The other builds must be of the same app with the same output folders (the library is looked for at the same path
relative to the build folder) and the same `ANDROID_PLATFORM`; a build that isn't configured, a library that isn't
there after its build, or two builds of one ABI stop the build with a message. The APK is packaged again only when
a library changed (the build keeps their MD5s in `abis.txt`).

**`ImluiActivity`** (`android/java/org/imlui/ImluiActivity.java`) is SDL's `SDLActivity` set up for imlui: it loads
`libmain.so` (SDL is linked into it: there is no `libSDL3.so`) and calls its `main`, keeps the window edge to edge
with the safe area that imlui expects, applies imlui's requests for the system bars' icons, sets up the on-screen
keyboard (both below) and hands imlui the system's dynamic color palettes (`getSystemPalettes()`, Android 12 and
later: see [System colors and dynamic color](theming.md#system-colors-and-dynamic-color)) and answers imlui's
permission and notification calls (below). It is used as is (the manifest names it); an app that needs Java of its own (an intent)
subclasses it, passes the file in `JAVA_SOURCES` and names the class in `ACTIVITY`. Its methods are all overridable
(`getLibraries`, `getMainFunction`, `createSDLSurface`, `applyEdgeToEdge`, `applySystemBarsAppearance`,
`getSystemPalettes`, `applySoftInputMode`, `handleTextInputMessage`, `textEdit`, `permissionStates`,
`requestPermissions`, `permissionRequestInFlight`, `openAppSettings`, `declaredPermissions`, `feature`). The
Java of the optional features the app links (`FEATURES`) comes with them: the notifications feature's
`org.imlui.notifications.ImluiNotifications`, which `ImluiActivity` makes as an `ImluiActivity.Feature`; an app
without the feature has none of it. SDL's Java side
(`org.libsdl.app`) is vendored unmodified with SDL, from the same release
(`external/SDL/android-project/app/src/main/java`); imlui adds one class to its package,
`android/java/org/libsdl/app/ImluiTextEdit.java` (below).

**Underneath.** On Android `imlui_add_app` makes `<target>` a shared library named `main` (`libmain.so`, what
`SDLActivity` loads), with the version script `android/libmain.map`: it exports only `main` (the activity's
`getMainFunction()`), SDL's `JNI_OnLoad`, which registers SDL's Java methods when the library loads and must stay
in its dynamic symbols, and `ImluiActivity`'s own native methods (`Java_org_imlui_ImluiActivity_*`, which Java looks
up by name: the keyboard's height, a permission request's result, a tap on a notification). Everything else is local, so `--gc-sections` drops what nothing calls. The library links the
C++ runtime statically and hides it (`--exclude-libs` on the runtime's archives, in the toolchain file), so an app is
one `libmain.so`, which needs only system libraries: `libc`, `libm`, `libdl`, `liblog`, `libandroid` and `libGLESv3`
(and `libGLESv1_CM` and `libGLESv2`, which SDL links and which provide some of the same GL functions; every device has
all three), and `libmediandk` with `FEATURES video`.

**Resources.** Embedded by default (`IMLUI_DEV_PATHS` is `OFF` when cross-compiling), so `libmain.so` carries them.
A packed build (`-DIMLUI_PACK_RESOURCES=ON -DIMLUI_EMBED_RESOURCES=OFF`, as the desktop's `clang-pak` preset) keeps
them out of the library: `imlui_add_app` puts the `.pak` archives of the app's target (its `imlui_add_resources`
calls, which may come before or after `imlui_add_app`), the library's `imlui.pak` and those of the skins it chose
and icon packs (`imlui_skin_material.pak`, `imlui_icons_material.pak`, ...) into the APK's `assets/`,
stored uncompressed like `libmain.so`. On Android the executable is the system's app process, so there is nothing
next to it: `defaultConfig()` mounts every `*.pak` at the root of the APK's assets instead (`mountAssetPaks`, in file
name order, where the desktop mounts those next to the executable), and a packed module's `mount()` opens its
`<name>.pak` there. The archives are used in place (`AAssetManager`, `AAsset_getBuffer`: an asset stored
uncompressed is mapped from the APK, not read into memory). Only the archives `imlui_add_resources` packs for the
app's target, the library and its chosen skins go in: there is no option yet for other assets.

#### Permissions

An app names the permissions it may ask for in `imlui_add_app`'s `PERMISSIONS`, and checks and asks
for them at run time from Lua ([Lua API](lua-api.md): `permission`, `requestPermission`, `openAppSettings`):

```cmake
imlui_add_app(my_app main.cpp BACKENDS gui SKINS material PACKAGE org.example.my_app
              PERMISSIONS camera photos android.permission.VIBRATE)
```

On Android each name becomes the manifest's `<uses-permission>` lines (each once), and for hardware a
`<uses-feature android:required="false">`, so the store still offers the app to devices without it:

| Name | Manifest |
|---|---|
| `camera` | `CAMERA`; feature `android.hardware.camera` |
| `microphone` | `RECORD_AUDIO`; feature `android.hardware.microphone` |
| `location` | `ACCESS_FINE_LOCATION`, `ACCESS_COARSE_LOCATION`; feature `android.hardware.location` |
| `notifications` (the notifications feature's: `FEATURES notifications` too) | `POST_NOTIFICATIONS` |
| `photos` | `READ_MEDIA_IMAGES`, `READ_MEDIA_VISUAL_USER_SELECTED`, `READ_EXTERNAL_STORAGE` up to API 32 (`maxSdkVersion`) |
| `contacts` | `READ_CONTACTS` |
| `bluetooth` | `BLUETOOTH_CONNECT`, `BLUETOOTH_SCAN` (`usesPermissionFlags="neverForLocation"`), `BLUETOOTH` and `BLUETOOTH_ADMIN` up to API 30; feature `android.hardware.bluetooth` |
| `internet` | `INTERNET` |
| `android.permission.X` (any name with a dot) | that permission, as it is |

A feature's own name (`notifications`) belongs to the feature: its manifest lines are the feature's
(`imlui_feature_permission`, [Extending](extending.md#adding-a-feature)), and without the feature in `FEATURES` the
name stops the configure.

The short names' permissions are `android.permission.*`. On every platform `imlui_add_app` also adds a generated source to the
target (`<build dir>/imlui_app/<target>/imlui_permissions.cpp`, rewritten only when the list changes), which hands the
names, as written, to `imlui::declarePermissions` before `main`. A target without `PERMISSIONS` gets neither.

`ImluiActivity` answers the C++ side through JNI, from SDL's thread: `permissionStates(String[])` gives each
permission's state (0 granted, 1 prompt, 2 denied, 3 blocked, 4 not in the manifest),
`requestPermissions(String[])` shows the system's dialog on the UI thread with the request code
`REQUEST_PERMISSIONS` (`0x494D`; false while one of imlui's requests is in flight), whose result calls the native
`nativePermissionsResult()`, `permissionRequestInFlight()` says whether a request still waits for its result (false
only once `nativePermissionsResult()` was called), and `openAppSettings()` opens the app's page in the system
settings. A request whose result never comes doesn't wait forever: the activity ends it when it is resumed after the
dialog (Android delivers the result before `onResume`, so a subclass that overrides `onRequestPermissionsResult`
without calling the base one still ends it), and the C++ side settles a request the activity says is no longer in
flight when the app comes back to the foreground or the next request comes. Android doesn't
tell a permission never asked for from one the user said "don't ask again" to (neither is granted, neither has a
rationale to show), so the activity remembers each permission whose rationale Android asked to show (it does after a
first denial) in the shared preferences `imlui.permissions`: not granted with a rationale is denied, without one but
with one before is blocked (only the settings grant it then), else prompt. A permission seen granted forgets its
rationale, so a grant "only this time" that expired, or one the system took back, asks again instead of reading
blocked. A first dialog dismissed by tapping outside it (or with Back) leaves no rationale, so the permission stays
prompt. SDL's own permission requests (other request codes) still go
to `SDLActivity`.

#### Notifications

The app needs `FEATURES notifications`, which puts the feature's Java side into the APK
(`org.imlui.notifications.ImluiNotifications`, in `src/imlui/features/notifications/android/java/`). The C++ side
(`src/imlui/features/notifications/platform/android.cpp`, the platform's part of
`imlui.features.notifications.platform`) gets it from the activity (`ImluiActivity.feature("notifications")`) and
calls it through JNI from SDL's thread, passing the activity:

- **The channel.** Android 8 and later put every notification in a channel, which the user can mute or switch off in
  the settings. `initialize(activity, name)` makes one, id `imlui`, named after the app (its display name; the
  label when empty), with the default importance (a sound, no pop-up over other apps). Calling it again renames it.
- **The permission.** On Android 13 (API 33) and later an app shows notifications only once the user granted
  `POST_NOTIFICATIONS`: name `notifications` in `imlui_add_app`'s `PERMISSIONS` (the feature's permission, so
  `FEATURES notifications` too; without it the manifest doesn't declare it, the app can't ask, and nothing shows)
  and ask for it at run time (`requestPermission("notifications")`, above). Before 13 there is no such permission: notifications are on unless the user switched them off.
  `enabled(activity)` is true when the permission is granted (13 and later), the app's notifications are on
  (`NotificationManager.areNotificationsEnabled()`) and the channel isn't switched off: imlui reads that as available,
  otherwise as blocked. An activity that isn't an `ImluiActivity` (or an APK without the feature's Java) has none of
  these methods: notifications are unavailable then.
- **Showing, replacing, cancelling.** `show(activity, tag, title, text)` posts it under its tag
  (`NotificationManager.notify(tag, 0, ...)`), so a second one with the same tag replaces the first, and
  `cancel(activity, tag)` removes it. It has the title, the text (shown whole when expanded), the small icon and no
  large one (Android shows the app's name and the small icon in its header), and it goes away once tapped.
- **The small icon** is the drawable `imlui_notification`: imlui's (a white disc with an "i" cut out), or the app's
  through `imlui_add_app`'s `NOTIFICATION_ICON` (above) or a file of that name in `RES_DIR`. Android draws it from
  its alpha alone, tinted, so a colored icon shows as a white blob: draw it white on transparent, without fine detail
  (24 x 24 dp).
- **A tap** opens the activity (it is `singleInstance`: the running one gets `onNewIntent`, a finished one is created
  again) with the tag and a run token in the intent's extras. The token is random per process: when it is this
  process's, `ImluiNotifications` (told of the activity's creation and new intents) calls the native
  `nativeNotificationTapped(tag)` (on the UI thread; the C++ side
  posts it to the main thread) and drops the extras, so the same intent isn't reported again; a recreated activity
  (`savedInstanceState`) or one reopened from the recent apps doesn't report its old intent either. A notification
  left from an earlier run (the app was closed or killed since) has another token: tapping it just opens the app, and
  no tap is reported; so does one left by a build that had the feature, in a build without it. A tap that comes while the C++ side has no handler (the activity created again in the same
  process, before the app's `main` set notifications up) is kept, the last one, and reported once it does.
- **Bundles.** Android groups an app's notifications that have no group of their own under a summary it makes (on
  Android 16 from the second one, earlier from the fourth). Expanded, each one in the bundle is tapped as above. A tap
  on the collapsed bundle is a tap on Android's summary: it starts the app's launcher intent (no tag, so no tap is
  reported) and, the summary being auto-cancelled, removes every notification in it. imlui doesn't group its
  notifications itself (yet).

#### What else is in place

- **Cross-compiling.** The resource tools come from a native build that the build makes itself (an `ExternalProject`,
  target `imlui_host_tools`, with `IMLUI_HOST_C_COMPILER` and `IMLUI_HOST_CXX_COMPILER`: `clang` and `clang++` on
  `PATH`, in `IMLUI_HOST_TOOLS_BUILD_DIR`: `<build>/imlui_host_tools` unless set; builds that share one mustn't run at
  once), or from `IMLUI_HOST_TOOLS_DIR`, a folder with copies built natively (a native build's or install's `bin/`). A
  cross-compiled install of imlui has neither the tools nor their source: an app built against it sets
  `IMLUI_HOST_TOOLS_DIR`. The tests are off by default (`IMLUI_BUILD_TESTS`), and an app's `imlui_add_lua_definitions`
  and `imlui_add_ui_tests` register nothing (the executables can't run on the build machine; a native build of the app
  does that).
- **Rendering.** `renderer = "auto"` is SDL_GPU on Vulkan, falling back to OpenGL ES 3.0 (`"opengl"` on Android); see
  [Renderers](architecture.md#renderers).
- **Logging** goes to logcat, tag `imlui`.
- **SDL** is built with the same trimmed options; `SDL3.jar` isn't built (`imlui_add_app` compiles SDL's Java with the
  app's).

On the emulator (Android 16, x86_64) an app starts on SDL_GPU with Vulkan when the emulator passes the host's GPU
through (`-gpu host`), and on OpenGL ES 3.0 with SwiftShader's software GPU (no Vulkan for SDL_GPU there); it draws at
the display's density, and its touch input, touch scrolling and fling, the on-screen keyboard, rotation and pausing
and resuming (Home, then back to the app) work with both, and so does a packed build, its resources read from the
APK's assets. Not done: a real device.

**Edge to edge and the system bars.** imlui lays the content out inside the [safe area](elements.md#the-safe-area)
SDL reports, and paints the background (and a bottom `NavigationBar`'s) under the bars. For that the window must be
edge to edge, which is the activity's choice, not SDL's: SDL's activity sets no transparent bars, and every change of
the window's style it makes (`COMMAND_CHANGE_WINDOW_STYLE`: fullscreen or not, at start-up too) resets the system UI
flags. `ImluiActivity` does the four things below; an activity of an app's own that doesn't subclass it must do the
same (Android 10 is the fifth point):

- in its theme (`ImluiTheme`, `android/res`): transparent `statusBarColor` and `navigationBarColor`,
  `enforceStatusBarContrast` and `enforceNavigationBarContrast` off, `windowLayoutInDisplayCutoutMode` `always`, and
  not a `Fullscreen` theme;
- in `onCreate` and after each `COMMAND_CHANGE_WINDOW_STYLE` (`sendCommand` posts to the main looper, which runs after
  SDL's handler; it also leaves out SDL's wait for a surface of another size, which edge to edge never comes, so that
  leaving fullscreen stopped the app for half a second): `getWindow().setDecorFitsSystemWindows(false)`, the transparent bars and
  `layoutInDisplayCutoutMode = LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS`;
- the bars' icons: imlui sends `SDL_SendAndroidMessage(0x8100, light)` (`platform::Window::androidSystemBarsCommand`,
  `ImluiActivity.COMMAND_SYSTEM_BARS`; the test `android.constants` checks the two agree) whenever the app's
  background turns light (`light` 1: dark icons wanted) or dark (0), and `onUnhandledMessage(0x8100, Integer)` calls
  `getWindowInsetsController().setSystemBarsAppearance` with
  `APPEARANCE_LIGHT_STATUS_BARS | APPEARANCE_LIGHT_NAVIGATION_BARS` set or cleared. An activity that doesn't handle
  it logs SDL's "error handling message" once per change, harmless;
- the gesture insets: SDL's surface (`SDLSurface.onApplyWindowInsets`) reports the system gestures' insets in the
  safe area too, which with gesture navigation are a band on the left and right edges (the back gesture's) and a
  taller one at the bottom: the whole UI would move inwards. They aren't for content (Android keeps only draggable
  things out of them), so `createSDLSurface` returns `ImluiActivity.Surface`, whose `onApplyWindowInsets` sets
  `WindowInsets.Type.systemGestures()` and `mandatorySystemGestures()` to `Insets.NONE` before calling SDL's, and
  `tappableElement()`, which is the bars' again but keeps the status bar's while fullscreen hides it: the safe area is
  then the bars that show and the cutout;
- Android 10 (API 29): SDL's surface reports no insets there (it reads them with API 30's `WindowInsets.Type`), and
  `setDecorFitsSystemWindows`, `WindowInsetsController` and the cutout mode `always` don't exist yet. `ImluiActivity`
  lays the window out behind the bars with the system UI flags `SYSTEM_UI_FLAG_LAYOUT_STABLE |
  LAYOUT_HIDE_NAVIGATION | LAYOUT_FULLSCREEN`, plus `SYSTEM_UI_FLAG_LIGHT_STATUS_BAR | LIGHT_NAVIGATION_BAR` for dark
  icons (`applySystemUiFlags`), with the cutout mode `shortEdges` (a phone's cutout is on a short edge, which in
  landscape is the left or right one: covered too). The flags go on SDL's surface view, not the decor view: a
  window's flags are all its views' together, and SDL sets the decor view's at each window style change, dropping the
  layout flags and waiting for the window to shrink inside the bars; setting them again afterwards (as on 11) makes
  the window shrink and grow back at once, and the frames stayed drawn at the shrunk size, stretched. SDL never
  touches its surface's flags. `ImluiActivity.Surface` reports the safe area to SDL itself
  (`SDLActivity.onNativeInsetsChanged`, what SDL's surface calls on 11 and later): the bars' stable insets (the bars'
  sizes, which the keyboard doesn't change; read from `getRootWindowInsets()`, since the decor view consumes them
  before its children see them; none in SDL's fullscreen mode) and the cutout's safe insets (`getDisplayCutout`).
  Android 10 puts no system gesture insets in the window's insets, so there is nothing to drop. A cutout on a long
  edge (rare) isn't covered by `shortEdges`: the window keeps out of it there, and a black band shows instead of the
  app's background.

**The on-screen keyboard.** imlui lays the content out above the keyboard and scrolls the field being typed in into
view ([Elements](elements.md#the-on-screen-keyboard), [Architecture](architecture.md#on-screen-keyboard)); the window
itself must neither pan nor resize for it, and imlui must know how high it is. `ImluiActivity` does three things for
that (an activity of an app's own does the same, or does without: the keyboard then pans the window as SDL's does):

- the soft input mode `adjustResize` (`applySoftInputMode()`, and `android:windowSoftInputMode` in the manifest
  `imlui_add_app` writes): edge to edge the window then neither pans nor resizes, and gets the keyboard's insets
  instead;
- the keyboard's height: `ImluiActivity.Surface` reports the IME's window inset (`WindowInsets.Type.ime()`, pixels
  over the window's bottom edge) through the native method `nativeKeyboardInset`, from `onApplyWindowInsets` and,
  while the keyboard slides, from a `WindowInsetsAnimation` callback's `onProgress` (so the content follows it). On
  Android 10, which has neither, the keyboard is the bottom system window inset when that is more than the stable one
  (the navigation bar's), counted from the window's bottom edge like the IME's inset (the navigation bar it covers
  included), reported once the keyboard is up or down: the content moves at once instead of following the slide. There
  `Surface` also tells SDL when the keyboard goes down (`SDLActivity.onNativeScreenKeyboardHidden`, as SDL's surface
  does on 11 and later; SDL itself only knows of the hides it makes), so the keyboard's own hide key ends the editing
  there too;
- the keyboard's action key and type: SDL sets no IME options, so imlui sends them (`SDL_SendAndroidMessage(0x8101,
  imeOptions)`, `COMMAND_IME_OPTIONS`) before each text input starts, and `textEdit()` puts
  `org.libsdl.app.ImluiTextEdit` in place of SDL's invisible editor view (SDL only makes its own when there is none):
  a subclass in SDL's package, whose `onCreateInputConnection` adds them. A field that asks for another keyboard while
  it is up sends `0x8102` (`COMMAND_RESTART_INPUT`) with its input type, and the input restarts with it
  (`InputMethodManager.restartInput`). `ImluiTextEdit` restarts the input itself whenever it is given an input type
  (SDL's, as it shows the keyboard, or imlui's) while it has the focus and the keyboard's connection was made with
  another type or other IME options: after the keyboard's own hide key SDL's editor view keeps the focus (SDL moves it
  away only when it hides the keyboard itself), and the keyboard would come back for the next field with the
  previous field's type. The test `android.constants` checks the numbers.

## Web (experimental)

An app builds to WebAssembly and draws with WebGL 2 on a canvas that fills the page. Checked in Chrome and
Firefox on a desktop, and in Chrome on Android.

Needs [emsdk](https://emscripten.org/docs/getting_started/downloads.html) with Emscripten 7.0.3 or later (4.0.19, for
one, has no module `std`): `emsdk install latest`, `emsdk activate latest`, and the environment variable `EMSDK` set to
its folder on the first configure. The preset `web` builds imlui alone.

**The app** uses `imlui_add_app`, as for Android (`LABEL` is the page's title, `ICON` its icon), and makes its engine
`static`: in a browser `run()` returns at once and the page runs the frames, so the engine must outlive `main()`.

```cpp
int main(int argc, char** argv) {
    static imlui::Engine engine{imlui::defaultConfig(argc, argv, imlui::embedded::my_app::packages())};
    return engine.run();
}
```

```sh
cmake -G Ninja -B build/web -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE=vendor/imlui/cmake/toolchains/emscripten.cmake
cmake --build build/web --target my_app_run     # builds it, serves it and opens the browser
```

The folder `my_app/` in the runtime output folder (`index.html`, `index.js`, `index.wasm`, `icon.png`) is the site: any
web server can host it, with nothing to set up. The smallest app (Material, no feature) is 4.77 MB of `index.wasm` and
`index.js`, 1.85 MB as a browser downloads them compressed with brotli (2.26 MB with gzip): let the server compress
them, as most hosts do for `.wasm` and `.js` ([Binary size](architecture.md#binary-size)).

**An app to install** (a PWA): with `PWA` the browser offers to install it, with its own icon and window, and it starts
without a network after the first visit.

```cmake
imlui_add_app(my_app main.cpp BACKENDS gui SKINS material LABEL "My app" ICON icon.png PWA BACKGROUND "#111417")
```

- `ICON` is square, 192 x 192 or more. `BACKGROUND`, which works without `PWA` too, is the color of the start screen
  until the app draws: give it the theme's background. Without it Android's start screen is white.
- The folder also gets `manifest.webmanifest` and `sw.js`, a service worker that keeps the app's files. Publish all of it,
  over `https`.
- **Updates**: a start uses the kept files and fetches a newer build in the background; the next start takes it. An
  upload that isn't through yet is left alone until `index.js` and `index.wasm` are the new build's.
- **On `localhost`** the server's files come first, so a build shows at once. The kept ones are used when the server is off.
- **Installing**: the browser's menu or address bar; on an iPhone, Share, then Add to Home Screen (unchecked).
- **Going back** to an app without `PWA`: users who have visited keep getting the old files. Publish this as `sw.js` next
  to the new files, and leave it there:

```js
addEventListener('install', () => skipWaiting());
addEventListener('activate', (event) => event.waitUntil(registration.unregister()));
```

What works differently:

- **Storage**: `ui.storage` keeps its files in the browser (IndexedDB), for this site and this user. A write reaches it a
  moment later, so one made as the page closes may be lost. A [`savedState`](lua-api.md#savedstatefile-defaults---proxy)
  saves a second after a change, so it doesn't wait for the page to close. In a private window the files last as long
  as the page. A file the browser can't store is a warning in its console.
- **Graphics**: a browser may take them from a page (a GPU reset, too many pages with WebGL). The app draws again once it
  gets them back; after three seconds without them the page asks the user to reload it.
- **Clipboard**: copying works as elsewhere (on `https` and `localhost`). A page can't read the system's clipboard when
  it wants to, so the user pastes with Ctrl+V; `clipboardText()` is the last text copied or pasted in the app.
- **Files** (`FEATURES filedialogs`): `pickFile` shows the browser's picker and gives the path of a copy in memory. `pickSaveFile` asks nothing, and
  `writeFile` downloads the file, each time. `pickFolder` fails with a message. See
  [File dialogs](lua-api.md#file-dialogs-and-the-users-files).
- **Videos** (`FEATURES video`): the browser plays them, hidden, and its pictures are drawn on the canvas.
  - With sound it starts one only after the user's first click or key, else `playing` turns `false` again; `muted` starts
    always. `volume` doesn't amplify, and `audio.output` doesn't move a video's sound.
  - A URL on another site needs that site's `Access-Control-Allow-Origin`: without it `onError` says so. It is asked for
    without cookies. To seek, its server must answer in ranges.
  - A resource is copied for the browser while its `Video` lives. A path is one in the page's memory, such as
    `pickFile`'s. A video next to `index.html` is a URL: give its full address.
  - A [picture taken](elements.md#a-picture-taken) is downloaded by `save`.
  - Browsers without `requestVideoFrameCallback` (Firefox before 132, Safari before 15.4) don't say when a picture is
    new, so there the app looks 30 times a second.
  - Checked in Chrome on a desktop; Firefox, Safari and phones aren't yet.
- **Drops**: `onDropped` gets the paths of copies in memory, like `pickFile`'s: `writeFile` to one is a download, and the
  oldest are freed past 256 MB. Folders are left out.
- **Phones**: touch and the [on-screen keyboard](elements.md#the-on-screen-keyboard) work as in an app, with its corrections
  and suggestions (checked in Chrome on Android). There [`byPlatform` and `isPlatform`](lua-api.md#platform) count the
  browser as `mobile`. Turning the phone closes the keyboard; a tap on the field brings it back. Typing in a text with
  Windows line ends (`\r\n`) turns them into `\n`. Back goes to the last page. In an `<iframe>` the page isn't told how
  high the keyboard is, so it may cover the field.
- **Around the page**: the content keeps clear of a cutout and the gesture bar ([the safe area](elements.md#the-safe-area)).
  The browser's bars, or an installed app's status bar, take the window's background color, if the browser does that.
- **Keys**: F5, F11, F12 and Ctrl+Shift+I / J stay the browser's. An app can't bind them.
- **Threads**: there are none. `runAsync` tasks and image decodes run on the main thread, so a long one stops the UI.
  Hot reload is off.
- **Fonts**: only the app's and imlui's. There are no system fonts for characters those don't have.

What is missing:

- **iPhones** are unchecked, and Safari as a whole. Safari shows its keyboard only when asked in the tap itself, so a
  field may need a second tap.
- **Typing Chinese, Japanese or Korean** with a desktop's keyboard (an input method) is unchecked.
- A page is a canvas: no screen readers, no find in page.

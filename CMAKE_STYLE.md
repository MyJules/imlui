# CMake code style

These rules apply to every CMake file of ours: `CMakeLists.txt` files, the modules in `cmake/` (installed with the
package, so an app runs them too), the toolchain file, and the `cmake -P` scripts in `cmake/` and `tests/`. Vendored
code in `external/*/` keeps its own style; `external/CMakeLists.txt`, which builds it, is ours.
The C++ rules are in [`CODE_STYLE.md`](CODE_STYLE.md).

## Layout and formatting

- **4-space indent, 120 columns, no tabs**, as the C++. Commands are lowercase (`add_library`, not `ADD_LIBRARY`),
  with no space before `(`. Block ends are empty: `endif()`, `endforeach()`, `endfunction()`, not `endif(cond)`.
  A literal that can't break (a URL, a long regex) may run past 120 columns.
- A call that doesn't fit on one line continues with its keyword arguments, each group on a line of its own and
  indented one level (or aligned under the first argument). A long list is built in a variable first, never one
  300-column line:

  ```cmake
  set(lines "[  PASSED  ] 40 tests."
            "[       OK ] counter_test.lua::counts clicks")
  add_test(NAME ui_tests.watch
           COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:imlui_ui_app_tests> "-DLINES=${lines}"
                   -P ${CMAKE_CURRENT_SOURCE_DIR}/watch_run.cmake)
  ```

- A file of more than a few targets is cut into sections with a banner,
  `# ------------------------------------------------------------------ <what>`.
- A comment never goes at the end of a long line: it goes on the line above.

## Comments

- **Every file starts with a comment** that says what it is and who includes or runs it. A module documents each
  public function's signature in the form `#   imlui_x(<target> [NAME <name>] [EMBED ON|OFF])`, then each argument,
  with its default. A `-P` script documents its command line: `#   cmake -DEXE=<executable> -DWORK=<folder> -P x.cmake`.
- Comments explain *why*, as in the C++: the reason for a flag, a property, an order that matters, a workaround and
  what it works around. The comment is kept true when the code changes (a signature line that misses an argument is a
  bug).

## Naming

| Thing | Style | Example |
|---|---|---|
| Public function (the API an app calls) | `imlui_<verb>_<noun>` | `imlui_add_resources`, `imlui_set_warnings` |
| Internal function | `_imlui_<verb>_<noun>` | `_imlui_manifest_path` |
| Function in a `-P` script or a test directory | `<verb>_<noun>`, no prefix | `run_case`, `imlui_add_smoke_test` |
| Our target | `imlui_<name>`, public aliases `imlui::<name>` | `imlui_core`, `imlui::testing` |
| Vendored library target | `imlui_ext_<name>`, alias `ext::<name>` | `imlui_ext_lua`, `ext::lua` |
| Cache variable, `option()` | `IMLUI_<NAME>` | `IMLUI_EMBED_RESOURCES` |
| Variable passed between directories or files | `IMLUI_<NAME>` | `IMLUI_TEST_PAK_FILE`, `IMLUI_SANITIZER_LINK_OPTIONS` |
| Variable local to a function or a directory | `lower_snake_case` | `manifest`, `dev_paths`, `zstd_dir` |
| Temporary at a module's file scope | `_imlui_<name>`, `unset()` after use | `_imlui_tools_dir` |
| Global property | `IMLUI_<NAME>`; internal `_IMLUI_<NAME>` | `IMLUI_DEFAULT_APP_ICON` |
| `cmake_parse_arguments` prefix | `arg` | `arg_NAME`, `arg_UNPARSED_ARGUMENTS` |
| `-P` script input (`-D`) | `UPPER_CASE` | `-DEXE=...`, `-DWORK=...` |
| Module file in `cmake/` | `Imlui<Topic>.cmake` | `ImluiResources.cmake` |
| Test runner script | `<what>_run.cmake` | `smoke_run.cmake` |

A lowercase name is always local: `IMLUI_*` is how a reader tells a value that crosses a scope (cache, another
directory, the installed package) from one that doesn't.

## Functions

- **Functions, not macros.** A function has its own scope; a macro writes every variable it touches into the caller's.
  A function returns through an output variable, **the first parameter** (`function(_imlui_manifest_path out ...)`,
  `set(${out} ... PARENT_SCOPE)`).
- Keyword arguments through `cmake_parse_arguments(PARSE_ARGV <n> arg ...)` (`PARSE_ARGV` keeps empty values and
  `;`). A function rejects what it doesn't know: `arg_UNPARSED_ARGUMENTS` is a `FATAL_ERROR`, unless it takes a
  trailing list on purpose (`imlui_add_app`'s sources), and says so.
- A public function checks its inputs before doing anything (the target exists, a file exists, a name matches its
  pattern) and fails with `"<function>(<target>): <what is wrong>"`.
- Relative paths an app passes are resolved against `CMAKE_CURRENT_SOURCE_DIR` (inputs) or `CMAKE_CURRENT_BINARY_DIR`
  (outputs), with `cmake_path(ABSOLUTE_PATH ... NORMALIZE)`.
- A function that must find a file next to its own module uses `CMAKE_CURRENT_FUNCTION_LIST_DIR`, or a global property
  set at the module's include. `CMAKE_CURRENT_LIST_DIR` inside a function is the *caller's* folder.

## Modules (`cmake/*.cmake`)

- Start with `include_guard(GLOBAL)`: the package config and imlui's own `CMakeLists.txt` may both include one.
- A module defines functions and options; what it must do at include time stays out of the includer's scope:
  temporaries are `_imlui_*` and `unset()` afterwards, or the work is a function the module calls once. A module
  never leaves a plain `file`, `ext` or `dir` behind in the directory that included it.
- `cmake_minimum_required` belongs to projects (`CMakeLists.txt` with `project()`) and `-P` scripts, never to a module
  or the toolchain file, which run inside a project that has already set it. Where it appears, it says `VERSION 4.5`,
  the version imlui needs.
- A check that sets `CMAKE_REQUIRED_*` wraps them in `cmake_push_check_state()` / `cmake_pop_check_state()`, so the
  includer's own values survive.

## Targets and usage requirements

- **Everything is per target.** No `include_directories`, `link_libraries`, `add_definitions`,
  `add_compile_definitions` or `set(CMAKE_CXX_FLAGS ...)`. The one exception is `cmake/ImluiSanitizers.cmake`'s
  `add_compile_options`/`add_link_options`, which must reach the vendored libraries too (its header says why). A
  toolchain file sets `CMAKE_<LANG>_FLAGS_INIT`, never `CMAKE_<LANG>_FLAGS`.
- Every `target_*` call names its scope (`PUBLIC`, `PRIVATE`, `INTERFACE`). `PUBLIC` only for what an importer needs to
  compile against the target: for a module library that includes the flags its BMIs record (`-ftrapv`, the
  sanitizers, `-pthread`), see the comments in `src/CMakeLists.txt`.
- Each of our targets calls `imlui_set_warnings` and `imlui_set_hardening`
  ([Warnings and compiler checks](CODE_STYLE.md#warnings-and-compiler-checks)).
- A vendored library is `SYSTEM ON` and `CXX_SCAN_FOR_MODULES OFF` and has its `ext::` alias
  ([`external/CMakeLists.txt`](external/CMakeLists.txt)'s header).
- Modules go in `FILE_SET CXX_MODULES` with `BASE_DIRS`; module files are globbed with `CONFIGURE_DEPENDS`, so a new
  file needs no CMake change. Other configure-time `file(GLOB)` also uses `CONFIGURE_DEPENDS`; a `-P` script globs at
  run time and needs none.
- **Paths are relative to this project**: `PROJECT_SOURCE_DIR`, `CMAKE_CURRENT_SOURCE_DIR`, `CMAKE_CURRENT_BINARY_DIR`,
  never `CMAKE_SOURCE_DIR`, which is the app's when imlui is a subproject. `CMAKE_BINARY_DIR` only where the top-level
  build folder is what's meant (where the host tools are built, the build tree to hide from the editor), with a comment.

## Configurations and generators

- A choice that depends on the configuration is a generator expression (`$<CONFIG:Debug>`), not a test of
  `CMAKE_BUILD_TYPE`, which is empty with a multi-config generator. `CMAKE_BUILD_TYPE` is read only for a configure-time
  message, or where a test can't work otherwise (and the code says so).
- An output under the runtime output folder accounts for multi-config generators (`$<CONFIG>` subfolders; see
  `_imlui_executables_folder`).

## Custom commands and tests

- `add_custom_command` and a `COMMAND` of `add_custom_target` always take `VERBATIM`, and a `COMMENT` that says what is
  made. `DEPENDS` lists the tool target, the inputs and the `-P` script that runs, so editing any of them reruns it.
- Build-time work that's more than one tool call is a `-P` script with its inputs as `-D` arguments, not shell syntax
  in a `COMMAND`: it runs the same on Windows and elsewhere.
- A `-P` script checks every `execute_process` (`RESULT_VARIABLE`, or `COMMAND_ERROR_IS_FATAL ANY`) unless the failure
  is the answer (a probe, a log that runs until Ctrl+C), and its messages name what failed and how to fix it.
- A test that runs a script gets a `TIMEOUT` and `LABELS` (`gl` for one that opens a window, `package`, `install`, `fuzz`,
  `leak`, `uitest`, `skin`, `cmake`, as [Development](docs/development.md#building-and-testing) lists them).

## Values and quoting

- Quote a variable that may be empty, or that holds a `;` that must survive: `if(EXISTS "${path}")`,
  `if(NOT IS_ABSOLUTE "${dir}")`, `"${caller}"` passed as one argument, every `message()` text. An unquoted empty value
  disappears from the argument list. A path made of two known-nonempty parts may stay unquoted in commands.
- Iterate a list variable with `foreach(x IN LISTS var)`, literal items with `foreach(x IN ITEMS a b)` or
  `foreach(x a b)`; not `foreach(x ${var})`, which drops empty elements.
- `cmake_path` for paths (`GET ... PARENT_PATH`, `ABSOLUTE_PATH`, `IS_PREFIX`), not `get_filename_component`.
- A value with `;` that must cross a command line as one argument is joined with another separator (`|`, as
  `IMLUI_ANDROID_ABI_BUILDS`) or written to a file the script reads.

## Messages

- `FATAL_ERROR` for misuse (a bad argument, a missing file, options that contradict each other), `WARNING` for what is
  probably a mistake but builds (dev paths in a Release build), `STATUS` for what was chosen (`imlui: using the
  project's SDL3::SDL3`). Messages start with `imlui:` or the function's name, and say what to do.

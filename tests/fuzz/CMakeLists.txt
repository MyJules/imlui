# Fuzz targets for the code that reads untrusted bytes (docs/development.md#fuzzing). Each target is one file,
# <name>.cpp, defining LLVMFuzzerTestOneInput, built two ways:
#
#   imlui_fuzz_replay_<name>  always: with replay_main.cpp, which feeds it every file of its seed corpus
#                             (corpus/<name>/, plus the SEEDS given below) once. The ctest test fuzz.<name> (label
#                             `fuzz`) runs it, so every test run replays the corpora, crash regressions included.
#   imlui_fuzz_<name>         with IMLUI_FUZZ=ON (the clang-fuzz preset), when the compiler has libFuzzer: the fuzzer
#                             itself (-fsanitize=fuzzer), to run by hand, e.g.
#                             `imlui_fuzz_pak -max_total_time=120 <work corpus> tests/fuzz/corpus/pak`.

# imlui.fuzz.truetype: stb_truetype read the way ImGui reads a font (the `font` target). ImGui's copy is static inside
# imgui_draw.cpp, so the module compiles its own from ImGui's imstb_truetype.h (ext::imgui's include folder).
add_library(imlui_fuzz_support STATIC)
target_sources(imlui_fuzz_support
    PUBLIC
        FILE_SET CXX_MODULES
        BASE_DIRS ${CMAKE_CURRENT_SOURCE_DIR}/support
        FILES support/truetype.cppm
)
target_link_libraries(imlui_fuzz_support PUBLIC imlui_core PRIVATE ext::imgui)
imlui_set_warnings(imlui_fuzz_support)
imlui_set_hardening(imlui_fuzz_support)
imlui_tidy_depends(imlui_fuzz_support)

# imlui_add_fuzz_target(<name> LIBRARIES <libs...> [DEFINITIONS <defs...>] [SEEDS <files or folders...>])
#   SEEDS: more inputs for the replay test, besides corpus/<name>/: files too large to check in, or built.
#   The targets are added to the `tidy` target's dependencies (imlui_tidy_depends, ../CMakeLists.txt).
function(imlui_add_fuzz_target name)
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "" "LIBRARIES;DEFINITIONS;SEEDS")
    if(arg_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "imlui_add_fuzz_target(${name}): unknown arguments ${arg_UNPARSED_ARGUMENTS}")
    endif()
    if(NOT arg_LIBRARIES)
        message(FATAL_ERROR "imlui_add_fuzz_target(${name}): LIBRARIES is required")
    endif()
    set(targets imlui_fuzz_replay_${name})
    add_executable(imlui_fuzz_replay_${name} replay_main.cpp ${name}.cpp)
    if(IMLUI_FUZZ_SUPPORTED)
        add_executable(imlui_fuzz_${name} ${name}.cpp)
        target_link_options(imlui_fuzz_${name} PRIVATE ${IMLUI_FUZZ_LINK_OPTIONS})
        list(APPEND targets imlui_fuzz_${name})
    endif()
    foreach(target IN LISTS targets)
        target_link_libraries(${target} PRIVATE ${arg_LIBRARIES})
        target_compile_definitions(${target} PRIVATE ${arg_DEFINITIONS})
        imlui_set_warnings(${target})
        imlui_set_hardening(${target})
    endforeach()
    imlui_tidy_depends(${targets})
    add_test(NAME fuzz.${name}
             COMMAND imlui_fuzz_replay_${name} ${CMAKE_CURRENT_SOURCE_DIR}/corpus/${name} ${arg_SEEDS})
    set_tests_properties(fuzz.${name} PROPERTIES LABELS fuzz TIMEOUT 300)
endfunction()

# .pak archives: parsePak, PakMount::fromBytes, reading every file (zstd). Seeds: the smoke app's archive
# (tests/CMakeLists.txt, imlui_test_pak).
imlui_add_fuzz_target(pak LIBRARIES imlui_core SEEDS ${IMLUI_TEST_PAK_FILE})
add_dependencies(imlui_fuzz_replay_pak imlui_test_pak)

# A font with color glyphs (COLR and CPAL), the color glyph tests' (imlui.test.color_font, ../support/), written at
# build time as a seed of the `font` target: the repo keeps no such font.
add_executable(imlui_fuzz_color_font_seed color_font_seed.cpp)
target_link_libraries(imlui_fuzz_color_font_seed PRIVATE imlui_test_fonts)
imlui_set_warnings(imlui_fuzz_color_font_seed)
imlui_set_hardening(imlui_fuzz_color_font_seed)
imlui_tidy_depends(imlui_fuzz_color_font_seed)
set(color_font_seed ${CMAKE_CURRENT_BINARY_DIR}/color_font_seed.ttf)
add_custom_command(OUTPUT ${color_font_seed}
                   COMMAND imlui_fuzz_color_font_seed ${color_font_seed}
                   DEPENDS imlui_fuzz_color_font_seed)
add_custom_target(imlui_fuzz_color_font_seed_file DEPENDS ${color_font_seed})

# Fonts: checkFont, then stb_truetype on what it accepts. Seeds: the bundled fonts (TrueType and CFF outlines) and the
# color font above.
imlui_add_fuzz_target(font LIBRARIES imlui_core imlui_fuzz_support
                      SEEDS ${PROJECT_SOURCE_DIR}/external/fonts/Roboto-Regular.ttf
                            ${PROJECT_SOURCE_DIR}/external/fonts/MaterialIconsRound-Regular.otf
                            ${color_font_seed})
add_dependencies(imlui_fuzz_replay_font imlui_fuzz_color_font_seed_file)

# Resource manifests: the Lua sandbox, then the groups resolved against manifest_root/.
imlui_add_fuzz_target(manifest LIBRARIES imlui_resource_tools
                      DEFINITIONS IMLUI_FUZZ_MANIFEST_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/manifest_root")

# Resource names and glob patterns: normalizing, parsing, resolving, matching (against a backtracking reference).
imlui_add_fuzz_target(names LIBRARIES imlui_core)

# Inline Markdown (a Text's `format = "markdown"`): the markdown feature's parser.
imlui_add_fuzz_target(markdown LIBRARIES imlui_feature_markdown)

# PNG and JPEG decoding (stb_image).
imlui_add_fuzz_target(image LIBRARIES imlui_core)

# The leak suite's randomized churn (tests/support/churn.cppm), driven by the input's bytes: a script of the built-in
# element types and actions on it, run in the headless harness (tests/support/headless_frame.cppm), both from the
# test support library the tests link (imlui_test_support, ../CMakeLists.txt). Seeds: corpus/churn/ (random bytes).
imlui_add_fuzz_target(churn LIBRARIES imlui_test_support)
# It links imlui (through imlui_test_support), so it names its skins, as every test program: both of imlui's; and the
# features whose elements its scripts build (Table, TreeNode, DockSpace), and markdown, for a Text's
# `format = "markdown"` (the built-in types' props: without it, an error).
foreach(target imlui_fuzz_replay_churn imlui_fuzz_churn)
    if(TARGET ${target})
        imlui_set_skins(${target} material fluent)
        imlui_set_features(${target} charts table docking markdown)
    endif()
endforeach()

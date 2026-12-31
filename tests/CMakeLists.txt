# imlui_tidy_depends(<targets...>): the `tidy` target (cmake/ImluiTidy.cmake) checks the files of the test tree with
# the BMIs these targets build, so it depends on them. Every target of the test tree that compiles a file is named here.
function(imlui_tidy_depends)
    set_property(GLOBAL APPEND PROPERTY IMLUI_TIDY_DEPENDS ${ARGN})
endfunction()

# Test-only modules (support/*.cppm, imlui.test.*): the headless ImGui frame harness's wrapper
# (imlui.test.headless_frame, over imlui_testing's imlui.testing.headless_frame), the randomized churn's generator
# (imlui.test.churn), temporary folders, locked files, ... Built once, for the tests, the benchmark (bench/) and the
# `churn` fuzz target (fuzz/).
file(GLOB test_modules CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/support/*.cppm)
# The fonts with color glyphs the tests build (imlui.test.color_font): a library of its own, of the standard library
# alone, so the `font` fuzz target's seed writer (fuzz/) links it without the harness. It links imlui_lua only for the
# flags its importers need (-ftrapv in Debug, the sanitizers), as imlui_glob does.
list(REMOVE_ITEM test_modules ${CMAKE_CURRENT_SOURCE_DIR}/support/color_font.cppm)
add_library(imlui_test_fonts STATIC)
target_sources(imlui_test_fonts
    PUBLIC
        FILE_SET CXX_MODULES
        BASE_DIRS ${CMAKE_CURRENT_SOURCE_DIR}/support
        FILES support/color_font.cppm
)
target_link_libraries(imlui_test_fonts PUBLIC imlui_lua)
target_compile_features(imlui_test_fonts PUBLIC cxx_std_23)
imlui_set_warnings(imlui_test_fonts)
imlui_set_hardening(imlui_test_fonts)
add_library(imlui_test_support STATIC)
target_sources(imlui_test_support
    PUBLIC
        FILE_SET CXX_MODULES
        BASE_DIRS ${CMAKE_CURRENT_SOURCE_DIR}/support
        FILES ${test_modules}
)
target_link_libraries(imlui_test_support PUBLIC imlui imlui_testing imlui_test_fonts ext::lua ext::imgui ext::sdl3)
# The harness loads src/resources/imlui.lua (and its parts) from the source tree, and the skins' fonts from
# external/fonts.
target_compile_definitions(imlui_test_support PRIVATE IMLUI_RESOURCES_DIR="${PROJECT_SOURCE_DIR}/src/resources"
                                                      IMLUI_FONT_DIR="${PROJECT_SOURCE_DIR}/external/fonts")
imlui_set_warnings(imlui_test_support)
imlui_set_hardening(imlui_test_support)

# The "flat" example skin (example_skin/, module example.flat_skin): a design added from outside the library, for the
# tests only (imlui ships "material" and "fluent"), declared as an app declares its own skin (imlui_skin's DIR form:
# the target imlui_skin_flat). It builds on Material's controls (FlatSkin derives from MaterialSkin): BASE material
# links the Material skin, as an app's own skin would, and gives it Material's feature looks (it has none of its own:
# the skin test kit reports its charts look as inherited from material). It can use nothing an app can't. imlui_tests
# links it without choosing it (example_skin_test registers it itself); imlui_skin_tests chooses it.
imlui_skin(flat DIR example_skin MODULE example.flat_skin ENTRY ::example::linkedSkin ICONS material BASE material)
# The "plain" skin (plain_skin/, module example.plain_skin): a skin written from scratch as far as the features know,
# declared without BASE, so every feature draws it its neutral look. Its controls are Material's (it links
# imlui::skin_material without building on it). imlui_tests links it without choosing it (neutral_pickers_test
# registers it itself); imlui_skin_tests chooses it, so the kit checks the neutral looks as it checks a skin's own.
imlui_skin(plain DIR plain_skin MODULE example.plain_skin ENTRY ::example::linkedPlainSkin ICONS material
           LINKS imlui::skin_material)

# Unit tests (GoogleTest). Test files include <gtest/gtest.h> and import the modules they test.
file(GLOB test_sources CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/*.cpp)
add_executable(imlui_tests ${test_sources})
# imlui_pack_lib: the .pak writer and the resource encoding, for the round-trip tests (resources_packed_test).
target_link_libraries(imlui_tests PRIVATE imlui_test_support imlui_skin_flat imlui_skin_plain imlui imlui_testing imlui_pack_lib
                                          ext::lua ext::imgui ext::sdl3 ext::gtest_main)
# Both skins imlui ships, Material first (the default design: a theme with no `design`), and so both icon packs; and
# every feature imlui ships (the "everything" program: its tests see the features working together; each feature's own
# tests are in a program of their own, below).
imlui_set_features(imlui_tests notifications charts audio filedialogs markdown calendar colorpicker table docking
                   keyhints twemoji textshaping video camera microphone recording gallery)
imlui_set_backends(imlui_tests gui tui) # with both, for the features' parts for each
imlui_set_skins(imlui_tests material fluent)
imlui_set_warnings(imlui_tests)
imlui_set_hardening(imlui_tests)
# lua_library_test loads src/resources/imlui.lua (and its parts) from the source tree, other tests the skins' fonts
# from external/fonts.
target_compile_definitions(imlui_tests PRIVATE IMLUI_RESOURCES_DIR="${PROJECT_SOURCE_DIR}/src/resources"
                                               IMLUI_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data"
                                               IMLUI_FONT_DIR="${PROJECT_SOURCE_DIR}/external/fonts")
# element_reference_test checks docs/elements.md and the element classes' doc comments against the registered types.
target_compile_definitions(imlui_tests PRIVATE IMLUI_DOCS_DIR="${PROJECT_SOURCE_DIR}/docs"
                                               IMLUI_ELEMENTS_DIR="${PROJECT_SOURCE_DIR}/src/imlui/ui/elements")
# design_isolation_test reads every source file: only src/imlui/skin/fluent/ may know the Fluent design, and only
# src/imlui/skin/material/ the Material design (each with the exceptions the test lists).
target_compile_definitions(imlui_tests PRIVATE IMLUI_SOURCE_DIR="${PROJECT_SOURCE_DIR}/src")
# An archive built through imlui_add_pak (the smoke app's scripts at app:/smoke/, manifest data/smoke_pak.lua), read
# back by resources_packed_test.
set(IMLUI_TEST_PAK_FILE ${CMAKE_CURRENT_BINARY_DIR}/smoke.pak) # also a seed of the `pak` fuzz target (fuzz/)
imlui_add_pak(imlui_test_pak data/smoke_pak.lua OUTPUT ${IMLUI_TEST_PAK_FILE})
add_dependencies(imlui_tests imlui_test_pak)
target_compile_definitions(imlui_tests PRIVATE IMLUI_TEST_PAK="${IMLUI_TEST_PAK_FILE}"
                                               IMLUI_SMOKE_APP_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data/smoke_app")
# Both shapes of a generated module, whatever IMLUI_EMBED_RESOURCES says: the smoke app's manifest embedded
# (imlui.embedded.smoke_embedded) and, in dev builds, not embedded (imlui.embedded.smoke_sources: source folders only).
# The library's own imlui.embedded.imlui (target imlui, src/CMakeLists.txt) follows the option, which
# IMLUI_TEST_EMBED_RESOURCES tells the tests (the embedded copy an install carries isn't linked here).
imlui_add_resources(imlui_tests data/smoke_app/resources.lua NAME smoke_embedded EMBED ON)
if(IMLUI_DEV_PATHS)
    imlui_add_resources(imlui_tests data/smoke_app/resources.lua NAME smoke_sources EMBED OFF)
    target_compile_definitions(imlui_tests PRIVATE IMLUI_TEST_DEV_PATHS=1)
endif()
if(IMLUI_EMBED_RESOURCES)
    target_compile_definitions(imlui_tests PRIVATE IMLUI_TEST_EMBED_RESOURCES=1)
endif()
# A packed build (IMLUI_PACK_RESOURCES=ON) writes the library's files to imlui.pak next to the tests instead.
if(IMLUI_PACK_RESOURCES AND NOT IMLUI_EMBED_RESOURCES AND NOT IMLUI_DEV_PATHS)
    target_compile_definitions(imlui_tests PRIVATE IMLUI_TEST_PACKED_RESOURCES=1)
endif()

include(GoogleTest)
# The leak suite (leak_churn_test.cpp: suite LeakChurnTest, and the randomized churn, LeakRandomChurnTest and a test
# per seed, Seeds/LeakRandomChurnSeed) gets the label `leak`: `ctest -L leak` runs it alone (with IMLUI_LEAK_CYCLES=<n>
# for the long mode, IMLUI_CHURN_SEED / IMLUI_CHURN_STEPS for the churn's, see docs/development.md). It also runs with
# the rest by default.
set(leak_suite "LeakChurnTest.*:LeakRandomChurnTest.*")
set(churn_seeds "Seeds/LeakRandomChurnSeed.*")
# The tests of a window's icon (window_icon_test.cpp, Windows only), of its renderer starting again
# (window_recovery_test.cpp), of fullscreen (window_fullscreen_test.cpp, Windows only), of its vsync pauses
# (window_vsync_test.cpp) and of SDL_GPU's texture uploads
# (gpu_texture_uploads_test.cpp) and what SDL is told of drops once a window is gone (drop_events_test.cpp) open a
# window or a GPU device: label `gl`, as the smoke tests below.
set(window_suite "WindowIconTest.*:Renderers/WindowFullscreenTest.*:WindowRecoveryTest.*:WindowReturnTest.*:WindowVsyncTest.*:GpuTextureUploadsTest.*")
string(APPEND window_suite ":GpuTextureUploadsWindowTest.*:DropEventsWindowTest.*")
gtest_discover_tests(imlui_tests DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 60
    TEST_FILTER "-${leak_suite}:${churn_seeds}:${window_suite}")
gtest_discover_tests(imlui_tests DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 60
    TEST_FILTER "${leak_suite}" PROPERTIES LABELS leak)
gtest_discover_tests(imlui_tests DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 60 TEST_FILTER "${window_suite}"
                     PROPERTIES LABELS gl TIMEOUT 120 RUN_SERIAL ON)
# The churn's seeds come from IMLUI_CHURN_SEED, which ctest must read each time it runs: churn_seeds.cmake asks the
# executable for them. (gtest_discover_tests caches the list.) Per configuration with a multi-config generator, as the
# executable's path differs.
set(churn_content "set(CHURN_EXE [==[$<TARGET_FILE:imlui_tests>]==])
set(CHURN_WORKING_DIR [==[${CMAKE_CURRENT_BINARY_DIR}]==])
set(CHURN_CMAKE [==[${CMAKE_COMMAND}]==])
include([==[${CMAKE_CURRENT_SOURCE_DIR}/churn_seeds.cmake]==])
")
set(churn_file ${CMAKE_CURRENT_BINARY_DIR}/churn_seeds)
get_property(multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(multi_config)
    file(GENERATE OUTPUT ${churn_file}_$<CONFIG>.cmake CONTENT "${churn_content}")
    file(WRITE ${churn_file}.cmake "if(CTEST_CONFIGURATION_TYPE)
    include(\"${churn_file}_\${CTEST_CONFIGURATION_TYPE}.cmake\")
endif()
")
else()
    file(GENERATE OUTPUT ${churn_file}.cmake CONTENT "${churn_content}")
endif()
set_property(DIRECTORY APPEND PROPERTY TEST_INCLUDE_FILES ${churn_file}.cmake)
add_test(NAME churn_seeds.environment
         COMMAND ${CMAKE_COMMAND} -DCTEST=${CMAKE_CTEST_COMMAND} -DBUILD=${CMAKE_CURRENT_BINARY_DIR} -DCONFIG=$<CONFIG>
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/churn_seeds_run.cmake)
set_tests_properties(churn_seeds.environment PROPERTIES LABELS leak TIMEOUT 240)

# The exit-time leak report end to end (leak_report_run.cmake): a test that leaks on purpose makes the test executable
# print the report and exit with 3 (each test above runs in its own process, so one that leaks fails the same way).
# Only a debug build on Windows has the report (the debug CRT: Debug, with the default runtime library or a debug one
# named); elsewhere the script checks it stays quiet. $<CONFIG>, so a multi-config build decides per configuration.
# With AddressSanitizer on Linux, LeakSanitizer (on by default there) reports the leak at exit instead, and the script
# checks that it does.
if(WIN32 AND (NOT CMAKE_MSVC_RUNTIME_LIBRARY OR CMAKE_MSVC_RUNTIME_LIBRARY MATCHES "Debug"))
    set(leak_report_supported "$<CONFIG:Debug>")
else()
    set(leak_report_supported 0)
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND IMLUI_SANITIZERS MATCHES "address")
    set(leak_sanitizer 1)
else()
    set(leak_sanitizer 0)
endif()
add_test(NAME leak_report.exit
         COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:imlui_tests> -DSUPPORTED=${leak_report_supported}
                 -DLEAK_SANITIZER=${leak_sanitizer} -P ${CMAKE_CURRENT_SOURCE_DIR}/leak_report_run.cmake)
set_tests_properties(leak_report.exit PROPERTIES LABELS leak TIMEOUT 120)

# The order of a program's icon packs (cmake/ImluiSkins.cmake, _imlui_resolve_icons), checked at configure time: its
# skins' packs in the order of its skins, then ICONS, `all` adding the other declared packs in declaration order
# (imlui's own in folder name order, then an app's in the order it declared them).
foreach(case "material,fluent|all|material,fluent" "fluent,material|all|fluent,material" "fluent|all|fluent,material"
             "material|-|material" "fluent|material|fluent,material")
    string(REPLACE "|" ";" parts "${case}")
    list(GET parts 0 skins)
    list(GET parts 1 icons)
    list(GET parts 2 expected)
    string(REPLACE "," ";" skins "${skins}")
    string(REPLACE "," ";" expected "${expected}")
    if(icons STREQUAL "-")
        set(icons "")
    endif()
    _imlui_resolve_icons(packs "icon pack order check" "${skins}" "${icons}")
    if(NOT packs STREQUAL expected)
        message(FATAL_ERROR "icon pack order: SKINS ${skins} ICONS ${icons} gave '${packs}', expected '${expected}'")
    endif()
endforeach()

# The skin choices at configure time (cmake_skins/: imlui's helpers on stand-in targets, a configure each, a few
# seconds): imlui_add_ui_tests' APP (an app chosen before, or made later in another directory with imlui_add_app),
# SKINS none, and their errors. One CTest per case, `cmake_skins.<case>`; a case with an expected error must fail the
# configure with it (cmake_skins/run.cmake), one with `ok:<text>[|<absent>]` must succeed and print <text> (and not
# <absent>). Not when cross-compiling: the stand-in project takes the compiler alone.
set(cmake_skins_cases
    "ui_tests_app|"
    "ui_tests_app_later|"
    "none|"
    "error_app_and_skins|APP app with SKINS or ICONS"
    "error_app_and_icons|APP app with SKINS or ICONS"
    "error_app_missing|APP no_such_app): no target no_such_app (by the end of the configure)"
    "error_app_unchosen|imlui_add_ui_tests(app_tests APP app): app chose no skins"
    "error_app_none|imlui_add_ui_tests(app_tests APP app): app chose SKINS none"
    "ui_tests_app_chain|"
    "ui_tests_app_imported|"
    "error_app_chain|APP app_tests): app_tests takes its skins from no_such_app (APP), and no target no_such_app"
    "error_app_cycle|in a cycle (APP): one_tests -> two_tests -> one_tests"
    "error_none_mixed|imlui_set_skins(parser_tests): `none` (a program that draws no UI) with skins (alpha)"
    "error_none_icons|imlui_set_skins(parser_tests): `none` (a program that draws no UI) with ICONS gamma"
    "error_none_app|imlui_add_app(app): SKINS none is only for a program that draws no UI"
    "error_none_ui_tests|imlui_add_ui_tests(app_tests): SKINS none is only for a program that draws no UI"
    "error_skin_named_none|imlui_add_skin(none): the name must be"
    "error_feature_permission|PERMISSIONS beeps is the delta feature's: add it to FEATURES (FEATURES delta)"
    "features_listed|ok:imlui: app (gui) links the features: charts. Also available (FEATURES <name>, docs/features.md): \
calendar picking dates|imlui: app_tests"
    "feature_check|"
    "feature_check_cross|"
    "error_feature_name_taken|imlui_add_feature(more): NAMES Plot is the charts feature's already"
    "feature_option|"
    "backends|ok:imlui: app (gui, tui) links the features: none|without its skin"
    "backend_skin_missing|ok:imlui_add_app(app): BACKENDS tui without its skin: the app will look rough there. \
Add terminal to its SKINS."
    "error_backends_missing|imlui_add_app(app): no BACKENDS: say what the app is shown in, e.g. BACKENDS gui"
    "error_tui_without_console|app has the tui backend (BACKENDS) and WIN32_EXECUTABLE"
    "error_backend_unknown|imlui_add_app(app): no backend 'browser'."
    "error_backend_in_features|imlui_add_app(app): 'tui' is what the app is shown in, not a feature: name it in \
BACKENDS"
    "error_option_without_feature|app: audio formats wav without the audio feature: add audio to its FEATURES"
    "error_feature_only_in|app: FEATURES emoji: emoji does something only in gui, and app is shown in tui: leave it out"
    "error_feature_only_in_depends|app: FEATURES chat (which needs emoji): emoji does something only in gui, and app is \
shown in tui"
    "error_feature_only_in_no_ui|app: FEATURES emoji: emoji does something only in gui, and app draws no UI (SKINS none)"
    "error_only_in_unknown|imlui_add_feature(emoji): ONLY_IN gpu, which isn't a declared backend (declared: gui, tui)"
    "error_only_in_backend|imlui_add_feature(web): ONLY_IN is for a feature, and web is a BACKEND"
    "error_feature_typo|no feature 'chart'. Did you mean 'charts'? The features this build has (docs/features.md): \
charts the Plot element calendar picking dates")
if(NOT WIN32)
    list(FILTER cmake_skins_cases EXCLUDE REGEX "^error_tui_without_console")
endif()
if(CMAKE_CROSSCOMPILING)
    set(cmake_skins_cases "")
endif()
foreach(entry IN LISTS cmake_skins_cases)
    string(FIND "${entry}" "|" bar)
    string(SUBSTRING "${entry}" 0 ${bar} case)
    math(EXPR bar "${bar} + 1")
    string(SUBSTRING "${entry}" ${bar} -1 expect)
    set(expect_arg "")
    if(expect MATCHES "^ok:([^|]*)\\|?(.*)$")
        set(expect_arg "-DEXPECT_OUTPUT=${CMAKE_MATCH_1}")
        if(CMAKE_MATCH_2)
            list(APPEND expect_arg "-DEXPECT_ABSENT=${CMAKE_MATCH_2}")
        endif()
    elseif(expect)
        set(expect_arg "-DEXPECT=${expect}")
    endif()
    add_test(NAME cmake_skins.${case}
             COMMAND ${CMAKE_COMMAND} -DCASE=${case} -DSOURCE=${PROJECT_SOURCE_DIR}
                     -DWORK=${CMAKE_CURRENT_BINARY_DIR}/cmake_skins/${case} -DGENERATOR=${CMAKE_GENERATOR}
                     -DMAKE_PROGRAM=${CMAKE_MAKE_PROGRAM} -DCXX_COMPILER=${CMAKE_CXX_COMPILER} ${expect_arg}
                     -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake_skins/run.cmake)
    set_tests_properties(cmake_skins.${case} PROPERTIES LABELS cmake TIMEOUT 120)
endforeach()

# The build's check of an app's scripts for features its program doesn't link (imlui_rc --check-features,
# cmake/ImluiFeatures.cmake), on feature_check/: its warnings and their lines, none for a comment, a string or a name
# the script makes its own, and --strict failing. The tokens it reads are unit-tested (feature_scan_test.cpp); the
# configure's part is cmake_skins' feature_check case.
if(TARGET imlui_rc)
    add_test(NAME feature_check.scripts
             COMMAND ${CMAKE_COMMAND} -DRC=$<TARGET_FILE:imlui_rc>
                     -DWORK=${CMAKE_CURRENT_BINARY_DIR}/feature_check
                     -P ${CMAKE_CURRENT_SOURCE_DIR}/feature_check/run.cmake)
    set_tests_properties(feature_check.scripts PROPERTIES LABELS feature)
endif()

# The skin test kit (imlui.testing.skin_tests, docs/development.md "The skin test kit") on imlui's skins and the
# tests' "flat", as an app runs it on its own (imlui_add_skin_tests, cmake/ImluiSkinTests.cmake): a test per check and
# skin, SkinTest.<Check>/<skin>, label `skin`. Every skin imlui ships must be in it (checked below), so a new skin
# folder can't miss the kit. DESIGNS: designs built from Lua (registerDesign), three on Material (one with only a
# denser type ramp, which fills the font atlas's first texture) and one on Fluent made with its alias color tokens,
# checked as the skins are.
# FEATURES: every feature with controls, so the kit draws them under each skin and FeatureLooks reports where each
# skin's look comes from (flat's charts: inherited from material; every look of plain's: neutral).
imlui_add_skin_tests(imlui_skin_tests SKINS material fluent flat plain
                     DESIGNS designs/ocean.lua designs/high_contrast.lua designs/fluent_high_contrast.lua
                     designs/compact_type.lua
                     FEATURES charts calendar colorpicker table docking keyhints)
get_property(declared_skins GLOBAL PROPERTY IMLUI_SKINS_DECLARED)
get_target_property(tested_skins imlui_skin_tests IMLUI_SKINS)
foreach(skin IN LISTS declared_skins)
    get_property(own GLOBAL PROPERTY _IMLUI_ADDON_EXPORT_skin_${skin})
    if(own AND NOT skin IN_LIST tested_skins AND NOT skin STREQUAL "terminal") # tests/terminal/: in cells
        message(FATAL_ERROR "imlui's skin '${skin}' isn't in imlui_skin_tests (tests/CMakeLists.txt)")
    endif()
endforeach()

# A program that chooses Material only (imlui_set_skins, cmake/ImluiSkins.cmake): it links the Material skin and only
# Material's icon pack, so it has no "fluent" design and none of Fluent's files (material_only/material_only_test.cpp).
# Every other test program chooses `material fluent`, every skin and icon pack imlui ships.
add_executable(imlui_material_only_tests material_only/material_only_test.cpp)
target_link_libraries(imlui_material_only_tests PRIVATE imlui imlui_testing ext::gtest_main)
imlui_set_skins(imlui_material_only_tests material)
imlui_set_warnings(imlui_material_only_tests)
imlui_set_hardening(imlui_material_only_tests)
gtest_discover_tests(imlui_material_only_tests DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 60)

# A program that chooses the Fluent skin alone (imlui_set_skins with `fluent`): Fluent is its only registered design and
# its default, and it links the icon pack "fluent" and no other, so Material Icons is neither in it nor mounted
# (fluent_only/fluent_only_test.cpp).
add_executable(imlui_fluent_only_tests fluent_only/fluent_only_test.cpp)
target_link_libraries(imlui_fluent_only_tests PRIVATE imlui imlui_testing ext::gtest_main)
imlui_set_skins(imlui_fluent_only_tests fluent)
imlui_set_warnings(imlui_fluent_only_tests)
imlui_set_hardening(imlui_fluent_only_tests)
gtest_discover_tests(imlui_fluent_only_tests DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 60)

# A program that links imlui and draws no UI (imlui_set_skins with `none`): no skin and no icon pack linked or
# registered, and a frame or a theme is a clear error, not a crash (no_skins/no_skins_test.cpp).
add_executable(imlui_no_skins_tests no_skins/no_skins_test.cpp)
target_link_libraries(imlui_no_skins_tests PRIVATE imlui imlui_testing ext::gtest_main)
imlui_set_skins(imlui_no_skins_tests none)
imlui_set_warnings(imlui_no_skins_tests)
imlui_set_hardening(imlui_no_skins_tests)
gtest_discover_tests(imlui_no_skins_tests DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 60)

# ------------------------------------------------------------------ the optional features (cmake/ImluiFeatures.cmake)
# Each feature alone: a program with the core and that feature (and what it declares it depends on), nothing else
# (imlui_add_feature_tests), under both skins imlui ships, label `feature`. Every feature imlui ships must have one
# (checked below). The tests' files are in features/<name>/.
imlui_add_feature_tests(imlui_feature_notifications_tests FEATURE notifications SKINS material fluent
                        SOURCES features/notifications/notifications_test.cpp LINKS imlui_test_support)
# The charts (Plot, its looks): under Material and Fluent, each with a look of its own (REQUIRE_OWN), and "flat"
# (BASE material) in imlui_skin_tests above; the look resolution (own, inherited, neutral, an app's registered look) and
# the feature's tokens in its own program.
imlui_add_feature_tests(imlui_feature_charts_tests FEATURE charts SKINS material fluent REQUIRE_OWN
                        SOURCES features/charts/charts_test.cpp LINKS imlui_test_support)
imlui_add_feature_tests(imlui_feature_audio_tests FEATURE audio SKINS material fluent
                        SOURCES features/audio/audio_test.cpp features/audio/converter_test.cpp
                                features/audio/time_stretch_test.cpp LINKS imlui_test_support)
# The decoders' test files: a quarter second of a 440 Hz tone in each format, a few KB each.
target_compile_definitions(imlui_feature_audio_tests PRIVATE
                           IMLUI_AUDIO_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/features/audio/data")
# Audio with one format (AUDIO_FORMATS wav): the others are errors that name the line, and not linked (below).
add_executable(imlui_audio_wav_only_tests features/audio/wav_only_test.cpp)
target_link_libraries(imlui_audio_wav_only_tests PRIVATE imlui imlui_testing imlui_test_support ext::gtest_main)
imlui_set_features(imlui_audio_wav_only_tests audio)
imlui_set_audio_formats(imlui_audio_wav_only_tests wav)
imlui_set_skins(imlui_audio_wav_only_tests material)
target_compile_definitions(imlui_audio_wav_only_tests PRIVATE
                           IMLUI_AUDIO_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/features/audio/data")
imlui_set_warnings(imlui_audio_wav_only_tests)
imlui_set_hardening(imlui_audio_wav_only_tests)
gtest_discover_tests(imlui_audio_wav_only_tests DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 60 PROPERTIES LABELS feature)
# The file dialogs and the user's files (no controls): the dialogs' request and answer, the Lua functions, reading and
# writing a file.
imlui_add_feature_tests(imlui_feature_filedialogs_tests FEATURE filedialogs SKINS material fluent
                        SOURCES features/filedialogs/file_dialogs_test.cpp LINKS imlui_test_support)
imlui_set_backends(imlui_feature_filedialogs_tests gui tui) # both parts: the system's dialogs and imlui's own picker
# The same in a program for the window alone, which has none of the picker (its link map, below).
imlui_add_feature_tests(imlui_filedialogs_gui_tests FEATURE filedialogs SKINS material
                        SOURCES features/filedialogs/gui_only_test.cpp LINKS imlui_test_support)
# Inline Markdown (no controls): the parser, and a Text's `format = "markdown"` reading it once the feature is linked.
imlui_add_feature_tests(imlui_feature_markdown_tests FEATURE markdown SKINS material fluent
                        SOURCES features/markdown/markdown_test.cpp LINKS imlui_test_support)
# The calendar (Calendar, DatePicker, TimePicker, their looks) and the color picker (ColorPicker, its looks), alike: a
# look of their own under Material and Fluent, the neutral look under a skin without one.
imlui_add_feature_tests(imlui_feature_calendar_tests FEATURE calendar SKINS material fluent REQUIRE_OWN
                        SOURCES features/calendar/calendar_test.cpp LINKS imlui_test_support)
imlui_add_feature_tests(imlui_feature_colorpicker_tests FEATURE colorpicker SKINS material fluent REQUIRE_OWN
                        SOURCES features/colorpicker/colorpicker_test.cpp LINKS imlui_test_support)
# The table (Table, TreeNode, their looks): the same, the Table's rows, sorting and selection in its own program.
imlui_add_feature_tests(imlui_feature_table_tests FEATURE table SKINS material fluent REQUIRE_OWN
                        SOURCES features/table/table_test.cpp features/table/looks_test.cpp LINKS imlui_test_support)
# The docking (DockSpace, a Window's docking, the dock looks): the same, the layouts and saved layouts in its own
# program. ImGui's docking code stays in every program (imgui.cpp); only imlui's part is the feature's.
imlui_add_feature_tests(imlui_feature_docking_tests FEATURE docking SKINS material fluent REQUIRE_OWN
                        SOURCES features/docking/docking_test.cpp features/docking/dock_chrome_test.cpp
                                features/docking/looks_test.cpp LINKS imlui_test_support)
# The key hints (KeyHints, its looks): the same, the hints' order, merging, fitting, layers and clicks in its own program.
imlui_add_feature_tests(imlui_feature_keyhints_tests FEATURE keyhints SKINS material fluent REQUIRE_OWN
                        SOURCES features/keyhints/keyhints_test.cpp LINKS imlui_test_support)
# Twemoji (no controls): the first emoji font, its files, and each emoji font read only when needed.
imlui_add_feature_tests(imlui_feature_twemoji_tests FEATURE twemoji SKINS material fluent
                        SOURCES features/twemoji/twemoji_test.cpp LINKS imlui_test_support)
# Text shaping (no controls): Arabic, Hebrew and Devanagari shaped and reordered, wrapping and cutting at clusters, the
# glyph fonts and the cache. The scripts' fonts are the system's (skipped where it has none).
imlui_add_feature_tests(imlui_feature_textshaping_tests FEATURE textshaping SKINS material fluent
                        SOURCES features/textshaping/textshaping_test.cpp LINKS imlui_test_support)
# Video: the color conversion against the standards' formulas, the frame queue and the presenter on a simulated clock,
# the player and the Video element with a made-up video (fake_video.cppm), offline sound; subtitles, whole and broken;
# pictures taken; the platform's decoder and
# imlui's own of sound on files of a few KB (features/video/data).
imlui_add_feature_tests(imlui_feature_video_tests FEATURE video SKINS material fluent
                        SOURCES features/video/convert_test.cpp features/video/codec_picture_test.cpp
                                features/video/mp4_edits_test.cpp features/video/subtitles_test.cpp
                                features/video/picture_test.cpp
                                features/video/playback_test.cpp features/video/planes_test.cpp
                                features/video/player_test.cpp features/video/video_test.cpp
                                features/video/decoder_test.cpp features/video/sound_decoder_test.cpp
                        LINKS imlui_test_support)
target_sources(imlui_feature_video_tests PRIVATE FILE_SET CXX_MODULES BASE_DIRS features/video
                                                 FILES features/video/fake_video.cppm features/video/fake_shader.cppm
                                                       features/video/log_capture.cppm)
# What is Windows' own: its decoder on the GPU, and devices for it that fail.
if(WIN32)
    target_sources(imlui_feature_video_tests PRIVATE features/video/gpu_decoder_test.cpp
                   PRIVATE FILE_SET CXX_MODULES FILES features/video/gpu_device.cppm)
    target_link_libraries(imlui_feature_video_tests PRIVATE d3d11 d3d12 dxguid)
endif()
target_compile_definitions(imlui_feature_video_tests PRIVATE
                           IMLUI_VIDEO_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/features/video/data")
# Camera: a made-up camera (imlui.testing.fake_camera, imlui_testing_camera) through the threads, the queue and the presenter to the element; which
# format is taken; each raw format to a frame. Never a real one: the system's come only with a window
# (imlui.features.camera.backends.gui), and IMLUI_CAMERA=none shuts them out there too.
imlui_add_feature_tests(imlui_feature_camera_tests FEATURE camera SKINS material fluent
                        SOURCES features/camera/camera_test.cpp features/camera/formats_test.cpp
                                features/camera/raw_picture_test.cpp features/camera/phone_camera_test.cpp
                                features/camera/upright_picture_test.cpp features/camera/frame_listener_test.cpp
                                features/camera/made_up_cameras_test.cpp
                                features/camera/callback_context_test.cpp
                        LINKS imlui_test_support imlui_testing_camera)
target_sources(imlui_feature_camera_tests PRIVATE FILE_SET CXX_MODULES BASE_DIRS features
                                                  FILES features/camera/camera_pictures.cppm
                                                        features/video/fake_shader.cppm
                                                        features/video/log_capture.cppm)
# Microphone: made-up microphones (imlui.testing.fake_microphone, imlui_testing_microphone) through the converter and the clock to the element and a
# recorder. Never a real one: the system's come only with a window (imlui.features.microphone.backends.gui), and
# IMLUI_MICROPHONE=none shuts them out there too.
imlui_add_feature_tests(imlui_feature_microphone_tests FEATURE microphone SKINS material fluent
                        SOURCES features/microphone/microphone_test.cpp features/microphone/made_up_microphones_test.cpp
                        LINKS imlui_test_support imlui_testing_microphone)
# Recording, without the microphone feature, which it doesn't bring: the recorder with an encoder that notes what it gets
# (recorder_fakes.cppm), the platform's own encoders with what the test makes, read again by the video decoder, and what
# Camera:record() says to an app that asks for sound.
imlui_add_feature_tests(imlui_feature_recording_tests FEATURE recording SKINS material
                        SOURCES features/recording/recorder_test.cpp features/recording/codec_input_test.cpp
                                features/recording/whole_mp4_test.cpp features/recording/platform_encoder_test.cpp
                                features/recording/without_microphone_test.cpp
                                features/recording/recording_trouble_test.cpp
                        LINKS imlui_test_support imlui_testing_camera imlui_testing_recording)
target_sources(imlui_feature_recording_tests PRIVATE FILE_SET CXX_MODULES BASE_DIRS features
                                                     FILES features/camera/camera_pictures.cppm
                                                           features/recording/recorder_fakes.cppm
                                                           features/video/log_capture.cppm)
if(LINUX) # what its FFmpeg may do to a recording
    target_sources(imlui_feature_recording_tests PRIVATE features/recording/linux_encoder_test.cpp
                   PRIVATE FILE_SET CXX_MODULES FILES features/video/linux_ffmpeg.cppm)
endif()
# And with it, as an app that records sound has the two: Camera:record() in scripts, with made-up cameras and
# microphones.
add_executable(imlui_recording_sound_tests features/recording/recording_test.cpp)
target_link_libraries(imlui_recording_sound_tests PRIVATE imlui imlui_testing imlui_testing_camera
                                                          imlui_testing_microphone imlui_test_support ext::gtest_main)
target_sources(imlui_recording_sound_tests PRIVATE FILE_SET CXX_MODULES BASE_DIRS features
                                                   FILES features/camera/camera_pictures.cppm
                                                         features/recording/recorder_fakes.cppm)
imlui_set_features(imlui_recording_sound_tests recording microphone)
imlui_set_skins(imlui_recording_sound_tests material)
imlui_set_warnings(imlui_recording_sound_tests)
imlui_set_hardening(imlui_recording_sound_tests)
gtest_discover_tests(imlui_recording_sound_tests DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 60 PROPERTIES LABELS feature)
if(TARGET ext::sdl_camera)
    # SDL's driver and what imlui has around it, on a made-up device: made_up_device.c includes imlui_sdl_camera.c, so
    # it is compiled as ext::sdl_camera is, in its place.
    add_library(imlui_test_camera_device STATIC features/camera/made_up_device.c)
    target_include_directories(imlui_test_camera_device
        PUBLIC features/camera ${PROJECT_SOURCE_DIR}/external
        PRIVATE $<TARGET_PROPERTY:SDL3-static,INCLUDE_DIRECTORIES>)
    target_compile_definitions(imlui_test_camera_device PRIVATE $<TARGET_PROPERTY:SDL3-static,COMPILE_DEFINITIONS>)
    target_link_libraries(imlui_test_camera_device PUBLIC $<TARGET_PROPERTY:ext::sdl_camera,INTERFACE_LINK_LIBRARIES>)
    target_sources(imlui_feature_camera_tests PRIVATE features/camera/sdl_camera_test.cpp)
    target_link_libraries(imlui_feature_camera_tests PRIVATE imlui_test_camera_device)
endif()
if(ANDROID) # its decoder with a URL: a server on the device
    target_sources(imlui_feature_video_tests PRIVATE FILE_SET CXX_MODULES FILES features/video/http_server.cppm)
    # The decoder's as an app, for Java, with which Android reads a URL. Built when asked for (its _apk, _run).
    file(READ ${PROJECT_SOURCE_DIR}/android/AndroidManifest.xml.in manifest)
    string(REPLACE "<application" "<application android:usesCleartextTraffic=\"true\"" manifest "${manifest}")
    file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/video_tests_manifest.xml.in "${manifest}")
    imlui_add_app(imlui_video_tests_app features/video/android_app.cpp features/video/decoder_test.cpp
                  features/video/content_address_test.cpp
                  BACKENDS gui SKINS material FEATURES video PERMISSIONS internet PACKAGE org.imlui.videotests
                  MANIFEST ${CMAKE_CURRENT_BINARY_DIR}/video_tests_manifest.xml.in)
    target_sources(imlui_video_tests_app PRIVATE FILE_SET CXX_MODULES BASE_DIRS features/video
                                                 FILES features/video/http_server.cppm features/video/log_capture.cppm)
    target_link_libraries(imlui_video_tests_app PRIVATE imlui_test_support imlui_testing ext::sdl3 ext::gtest)
    target_compile_definitions(imlui_video_tests_app PRIVATE
                               IMLUI_VIDEO_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/features/video/data")
    imlui_set_warnings(imlui_video_tests_app)
    imlui_set_hardening(imlui_video_tests_app)
    set_target_properties(imlui_video_tests_app PROPERTIES EXCLUDE_FROM_ALL ON)
endif()
if(LINUX) # its decoder on the GPU, a made-up one and this machine's
    target_sources(imlui_feature_video_tests PRIVATE features/video/linux_gpu_test.cpp
                   PRIVATE FILE_SET CXX_MODULES FILES features/video/linux_ffmpeg.cppm)
endif()
# Its pictures through the shader, on each renderer: a program of its own, as it opens windows.
add_executable(imlui_video_shader_tests features/video/shader_test.cpp)
target_link_libraries(imlui_video_shader_tests PRIVATE imlui ext::gtest_main)
imlui_set_features(imlui_video_shader_tests video)
imlui_set_skins(imlui_video_shader_tests material)
imlui_set_warnings(imlui_video_shader_tests)
imlui_set_hardening(imlui_video_shader_tests)
target_compile_definitions(imlui_video_shader_tests PRIVATE
                           IMLUI_VIDEO_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/features/video/data")
if(LINUX)
    target_sources(imlui_video_shader_tests PRIVATE FILE_SET CXX_MODULES BASE_DIRS features/video
                                                    FILES features/video/linux_ffmpeg.cppm)
endif()
gtest_discover_tests(imlui_video_shader_tests DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 60
                     PROPERTIES LABELS gl TIMEOUT 120 RUN_SERIAL ON)
# The shaders' compiled modules are what their sources gave (cmake/ImluiShaders.cmake).
if(TARGET imlui_shaders)
    get_property(shaders GLOBAL PROPERTY _IMLUI_SHADERS)
    add_test(NAME shaders.current
             COMMAND ${CMAKE_COMMAND} "-DSHADERS=${shaders}" -DMODULES=${PROJECT_SOURCE_DIR}/src/imlui/image/shaders
                     -DROOT=${PROJECT_SOURCE_DIR} -P ${CMAKE_CURRENT_SOURCE_DIR}/shaders_current.cmake)
    # And the compilers refuse what the rules for shaders do. Not a test: it needs them, as imlui_shaders_check does.
    add_custom_target(imlui_shader_rules_check
        COMMAND ${CMAKE_COMMAND} -DMODULES=${PROJECT_SOURCE_DIR}/src/imlui/image/shaders
                -DWORK=${CMAKE_CURRENT_BINARY_DIR}/shaders -DTOOLS=${IMLUI_SHADER_TOOLS_DIR}
                -DPACK=$<TARGET_FILE:imlui_shader_pack> -DROOT=${PROJECT_SOURCE_DIR}
                -P ${CMAKE_CURRENT_SOURCE_DIR}/shader_rules_run.cmake
        COMMENT "Are the rules for shaders kept to?"
        VERBATIM)
    add_dependencies(imlui_shader_rules_check imlui_shader_pack)
    add_dependencies(imlui_shaders_check imlui_shader_rules_check)
endif()
# Joined emoji as one glyph, with Twemoji, so the emoji are the same on every machine: shaped alone, in rich text (its
# Markdown too) and in the editors.
add_executable(imlui_textshaping_emoji_tests features/textshaping/emoji_test.cpp
                                             features/textshaping/emoji_rich_text_test.cpp)
target_link_libraries(imlui_textshaping_emoji_tests PRIVATE imlui imlui_testing imlui_test_support ext::gtest_main)
imlui_set_features(imlui_textshaping_emoji_tests textshaping twemoji markdown)
imlui_set_skins(imlui_textshaping_emoji_tests material)
imlui_set_warnings(imlui_textshaping_emoji_tests)
imlui_set_hardening(imlui_textshaping_emoji_tests)
gtest_discover_tests(imlui_textshaping_emoji_tests DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 60
                     PROPERTIES LABELS feature)
# The gallery (no controls): saveToGallery() into folders of the test's own (IMLUI_GALLERY_DIR), never the user's.
imlui_add_feature_tests(imlui_feature_gallery_tests FEATURE gallery SKINS material
                        SOURCES features/gallery/gallery_test.cpp LINKS imlui_test_support)
# A feature declared as an app declares its own (outside imlui's source folder: the app's defaults), alone: its NAMES
# reach every program of the build, so the others' scripts get the "isn't linked" error for them (features/app_style).
imlui_feature(app_style DIR features/app_style/feature NAMES appStyleGreet)
imlui_feature_backend(app_style gui SOURCE features/app_style/feature/backends/gui.cppm)
imlui_add_feature_tests(imlui_feature_app_style_tests FEATURE app_style SKINS material
                        SOURCES features/app_style/app_style_test.cpp LINKS imlui_testing)
get_property(declared_features GLOBAL PROPERTY IMLUI_FEATURES_DECLARED)
foreach(feature IN LISTS declared_features)
    get_property(own GLOBAL PROPERTY _IMLUI_ADDON_EXPORT_feature_${feature})
    # A backend isn't tested beside the others: `gui` is in every program here that names none (imlui_tests' window
    # suite, the smoke tests).
    get_property(backend GLOBAL PROPERTY _IMLUI_FEATURE_BACKEND_${feature})
    if(backend)
        continue()
    endif()
    if(own AND NOT TARGET imlui_feature_${feature}_tests)
        message(FATAL_ERROR "imlui's feature '${feature}' has no imlui_add_feature_tests (tests/CMakeLists.txt)")
    endif()
    get_target_property(everything imlui_tests IMLUI_FEATURES)
    if(own AND NOT feature IN_LIST everything)
        message(FATAL_ERROR "imlui's feature '${feature}' isn't in imlui_tests' features (tests/CMakeLists.txt)")
    endif()
endforeach()

# The core alone (no FEATURES): no feature is linked, and a feature's Lua names raise an error that names it
# (core_only/core_only_test.cpp).
add_executable(imlui_core_only_tests core_only/core_only_test.cpp)
target_link_libraries(imlui_core_only_tests PRIVATE imlui imlui_testing ext::gtest_main)
imlui_set_skins(imlui_core_only_tests material fluent)
imlui_set_warnings(imlui_core_only_tests)
imlui_set_hardening(imlui_core_only_tests)
gtest_discover_tests(imlui_core_only_tests DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 60 PROPERTIES LABELS feature)

# And none of a feature's code is in it, by its link map: a feature's code left in the core (or pulled into it) has the
# feature's symbols in every program. The feature's own test program is the check's control: its map must have them,
# so a pattern that no longer matches the feature's symbols fails instead of passing for nothing. The patterns: the
# feature's namespaces as each ABI mangles them (MSVC: `@notifications@`; Itanium: `13notifications`), or as a map
# demangles them (`notifications::`). Where the linker
# writes a map: lld-link (/MAP) and GNU-style linkers (-Map); not a web build.
if(NOT EMSCRIPTEN)
    if(CMAKE_CXX_SIMULATE_ID STREQUAL "MSVC" OR MSVC)
        set(map_option "/MAP:")
    else()
        set(map_option "-Map=")
    endif()
    set(feature_patterns_notifications "@notifications@" "13notifications" "notifications::")
    set(feature_patterns_charts "@charts@" "6charts" "charts::")
    # Audio's also miniaudio (C names), and SDL's audio, which must stay out of every program (SDL_AUDIO is off:
    # SDL's own init and event pump would reach it, external/CMakeLists.txt).
    set(feature_patterns_audio "@audio@imlui@@" "5imlui5audio" "imlui::audio::" "ma_context_init" "SDL_audio.c"
                               "SDL_InitAudio")
    set(feature_patterns_filedialogs "@filedialogs@" "11filedialogs" "filedialogs::" "@file_dialogs@" "12file_dialogs"
                                     "file_dialogs::")
    set(feature_patterns_markdown "@markdown@" "8markdown" "markdown::")
    # The calendar feature's namespace is the core date model's (imlui::calendar): its classes' names instead.
    set(feature_patterns_calendar "CalendarLook@calendar@imlui@@" "DatePicker@imlui@@" "12CalendarLook"
                                  "5imlui10DatePicker" "calendar::CalendarLook" "imlui::DatePicker")
    set(feature_patterns_colorpicker "@colorpicker@" "11colorpicker" "colorpicker::")
    set(feature_patterns_table "@table@imlui@" "5imlui5table" "imlui::table::")
    set(feature_patterns_docking "@docking@imlui@" "5imlui7docking" "imlui::docking::")
    set(feature_patterns_keyhints "@keyhints@imlui@" "5imlui8keyhints" "imlui::keyhints::")
    # Its files' module too: the font's bytes are its data.
    set(feature_patterns_twemoji "@twemoji@imlui@" "5imlui7twemoji" "imlui::twemoji::" "imlui_feature_twemoji")
    # HarfBuzz's and SheenBidi's code too (C and C++ names).
    set(feature_patterns_textshaping "@textshaping@imlui@" "5imlui11textshaping" "imlui::textshaping::" "hb_shape"
                                     "SBAlgorithmCreate")
    set(feature_patterns_video "@video@imlui@" "5imlui5video" "imlui::video::")
    # SDL's camera drivers too (C names); SDL's own SDL_camera.c is in none.
    set(feature_patterns_camera "@camera@imlui@" "5imlui6camera" "imlui::camera::" "MEDIAFOUNDATION_bootstrap"
                                "V4L2_bootstrap" "SDL_CameraInit")
    set(feature_patterns_microphone "@microphone@imlui@" "5imlui10microphone" "imlui::microphone::")
    set(feature_patterns_recording "@recording@imlui@" "5imlui9recording" "imlui::recording::")
    set(feature_patterns_gallery "@gallery@imlui@" "5imlui7gallery" "imlui::gallery::")
    set(imlui_core_only_tests_map ${CMAKE_CURRENT_BINARY_DIR}/link_maps/imlui_core_only_tests.map)
    target_link_options(imlui_core_only_tests PRIVATE "LINKER:${map_option}${imlui_core_only_tests_map}")
    foreach(feature notifications charts audio filedialogs markdown calendar colorpicker table docking keyhints twemoji
                    textshaping video camera microphone recording gallery)
        set(program imlui_feature_${feature}_tests)
        set(map ${CMAKE_CURRENT_BINARY_DIR}/link_maps/${program}.map)
        target_link_options(${program} PRIVATE "LINKER:${map_option}${map}")
        list(JOIN feature_patterns_${feature} "," patterns)
        add_test(NAME feature_isolation.link_map.${feature}
                 COMMAND ${CMAKE_COMMAND} -DABSENT=${imlui_core_only_tests_map} -DPRESENT=${map}
                         "-DPATTERNS=${patterns}" -P ${CMAKE_CURRENT_SOURCE_DIR}/link_map_check.cmake)
        set_tests_properties(feature_isolation.link_map.${feature} PROPERTIES LABELS feature)
    endforeach()
    # Recording's in a program that shows a camera alone, which it extends: the camera feature's knows nothing of it.
    list(JOIN feature_patterns_recording "," patterns)
    add_test(NAME feature_isolation.camera_without_recording
             COMMAND ${CMAKE_COMMAND} -DABSENT=${CMAKE_CURRENT_BINARY_DIR}/link_maps/imlui_feature_camera_tests.map
                     -DPRESENT=${CMAKE_CURRENT_BINARY_DIR}/link_maps/imlui_feature_recording_tests.map
                     "-DPATTERNS=${patterns}" -P ${CMAKE_CURRENT_SOURCE_DIR}/link_map_check.cmake)
    set_tests_properties(feature_isolation.camera_without_recording PROPERTIES LABELS feature)
    # The file picker's code, the feature's part for tui: not in the file dialogs' program for gui alone.
    set(dialogs_gui_map ${CMAKE_CURRENT_BINARY_DIR}/link_maps/imlui_filedialogs_gui_tests.map)
    target_link_options(imlui_filedialogs_gui_tests PRIVATE "LINKER:${map_option}${dialogs_gui_map}")
    add_test(NAME feature_isolation.file_picker
             COMMAND ${CMAKE_COMMAND} -DABSENT=${dialogs_gui_map}
                     -DPRESENT=${CMAKE_CURRENT_BINARY_DIR}/link_maps/imlui_feature_filedialogs_tests.map
                     "-DPATTERNS=listFolder,folderPlaces,resolvePath,shownFileDialog,closeFileDialog"
                     -P ${CMAKE_CURRENT_SOURCE_DIR}/link_map_check.cmake)
    set_tests_properties(feature_isolation.file_picker PROPERTIES LABELS feature)
    # The formats a program leaves out of AUDIO_FORMATS: their decoders (dr_flac's, dr_mp3's, stb_vorbis) are in the
    # audio feature's test program (all four) and not in the one that decodes WAV alone.
    set(wav_only_map ${CMAKE_CURRENT_BINARY_DIR}/link_maps/imlui_audio_wav_only_tests.map)
    target_link_options(imlui_audio_wav_only_tests PRIVATE "LINKER:${map_option}${wav_only_map}")
    # What isn't reached is dropped in every configuration here (outside Debug it is anyway: cmake/ImluiSections.cmake).
    # Without folding: /OPT:REF alone turns lld-link's ICF on, and ASan reports folded constants as an ODR violation.
    if(CMAKE_CXX_SIMULATE_ID STREQUAL "MSVC" OR MSVC)
        target_link_options(imlui_audio_wav_only_tests PRIVATE "LINKER:/OPT:REF" "LINKER:/OPT:NOICF")
    else()
        target_link_options(imlui_audio_wav_only_tests PRIVATE "LINKER:--gc-sections")
    endif()
    # Not with AddressSanitizer on Linux: with GNU ld, an instrumented global stays in the program whether anything
    # uses it or not (a two-line C file shows it, -fsanitize-address-globals-dead-stripping and -z start-stop-gc
    # change nothing), so miniaudio's decoder tables keep every decoder. The Debug build checks it.
    if(NOT (CMAKE_SYSTEM_NAME STREQUAL "Linux" AND IMLUI_SANITIZERS MATCHES "address"))
        add_test(NAME feature_isolation.audio_formats
                 COMMAND ${CMAKE_COMMAND} -DABSENT=${wav_only_map}
                         -DPRESENT=${CMAKE_CURRENT_BINARY_DIR}/link_maps/imlui_feature_audio_tests.map
                         "-DPATTERNS=ma_dr_flac_,ma_dr_mp3_,stb_vorbis_"
                         -P ${CMAKE_CURRENT_SOURCE_DIR}/link_map_check.cmake)
        set_tests_properties(feature_isolation.audio_formats PROPERTIES LABELS feature)
    endif()
    file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/link_maps)
endif()

if(TARGET imlui_feature_tui)
    add_subdirectory(terminal)
endif()

# The test app host (smoke_host/main.cpp): the smoke app in data/smoke_app, embedded from its resources.lua like any
# app's files, plus a registered C++ type (a layout probe as `Probe`). Built only with the tests. Always embedded
# (EMBED ON), so the smoke test below runs it alone in every configuration; when the library itself isn't embedded
# (IMLUI_EMBED_RESOURCES=OFF), its imlui:/ files come from their source folders.
add_executable(imlui_smoke_host smoke_host/main.cpp)
target_sources(imlui_smoke_host PRIVATE FILE_SET CXX_MODULES FILES smoke_host/device_removal.cppm)
target_link_libraries(imlui_smoke_host PRIVATE imlui)
imlui_set_features(imlui_smoke_host notifications charts filedialogs markdown calendar colorpicker table docking
                   keyhints)
imlui_set_skins(imlui_smoke_host material fluent)
if(WIN32)
    target_link_libraries(imlui_smoke_host PRIVATE d3d12 dxgi)
endif()
imlui_set_warnings(imlui_smoke_host)
imlui_set_hardening(imlui_smoke_host)
imlui_add_resources(imlui_smoke_host data/smoke_app/resources.lua EMBED ON)

# The computer's cameras in a window, by hand (camera_host/main.cpp): in no test, as it is the one program here that can
# turn a real camera on, and for a recording's sound a microphone.
add_executable(imlui_camera_host camera_host/main.cpp)
target_sources(imlui_camera_host PRIVATE FILE_SET CXX_MODULES FILES camera_host/light_finder.cppm)
target_link_libraries(imlui_camera_host PRIVATE imlui)
imlui_set_features(imlui_camera_host recording microphone gallery)
imlui_set_skins(imlui_camera_host material)
imlui_set_warnings(imlui_camera_host)
imlui_set_hardening(imlui_camera_host)
imlui_add_resources(imlui_camera_host camera_host/resources.lua EMBED ON)
if(ANDROID) # the phone's, as an app: its _apk
    imlui_add_app(imlui_camera_host_app camera_host/main.cpp BACKENDS gui SKINS material
                  FEATURES recording microphone gallery PERMISSIONS camera microphone PACKAGE org.imlui.camerahost LABEL "imlui camera")
    target_sources(imlui_camera_host_app PRIVATE FILE_SET CXX_MODULES FILES camera_host/light_finder.cppm)
    imlui_set_warnings(imlui_camera_host_app)
    imlui_set_hardening(imlui_camera_host_app)
    imlui_add_resources(imlui_camera_host_app camera_host/resources.lua EMBED ON)
    # A folder of its own: every app's library is libmain.so.
    set_target_properties(imlui_camera_host_app PROPERTIES EXCLUDE_FROM_ALL ON
                          LIBRARY_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/camera_host)
endif()
# And its microphones (microphone_host/main.cpp): the one that can turn a real microphone on.
add_executable(imlui_microphone_host microphone_host/main.cpp)
target_link_libraries(imlui_microphone_host PRIVATE imlui)
imlui_set_features(imlui_microphone_host microphone)
imlui_set_skins(imlui_microphone_host material)
imlui_set_warnings(imlui_microphone_host)
imlui_set_hardening(imlui_microphone_host)
imlui_add_resources(imlui_microphone_host microphone_host/resources.lua EMBED ON)
if(ANDROID)
    imlui_add_app(imlui_microphone_host_app microphone_host/main.cpp BACKENDS gui SKINS material
                  FEATURES microphone PERMISSIONS microphone PACKAGE org.imlui.microphonehost LABEL "imlui microphone")
    imlui_set_warnings(imlui_microphone_host_app)
    imlui_set_hardening(imlui_microphone_host_app)
    imlui_add_resources(imlui_microphone_host_app microphone_host/resources.lua EMBED ON)
    set_target_properties(imlui_microphone_host_app PROPERTIES EXCLUDE_FROM_ALL ON
                          LIBRARY_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/microphone_host)
endif()
imlui_tidy_depends(imlui_test_fonts imlui_test_support imlui_skin_flat imlui_skin_plain imlui_tests
                   imlui_material_only_tests imlui_fluent_only_tests
                   imlui_no_skins_tests imlui_skin_tests imlui_smoke_host imlui_feature_notifications_tests
                   imlui_feature_charts_tests imlui_feature_audio_tests imlui_feature_filedialogs_tests
                   imlui_feature_markdown_tests imlui_feature_calendar_tests imlui_feature_colorpicker_tests
                   imlui_feature_table_tests imlui_feature_docking_tests imlui_feature_keyhints_tests
                   imlui_feature_twemoji_tests imlui_feature_textshaping_tests imlui_textshaping_emoji_tests
                   imlui_feature_video_tests imlui_feature_camera_tests imlui_camera_host
                   imlui_feature_microphone_tests imlui_microphone_host
                   imlui_feature_recording_tests imlui_recording_sound_tests imlui_feature_gallery_tests
                   imlui_video_shader_tests imlui_audio_wav_only_tests imlui_core_only_tests)

# Release-style smoke runs: the executable is copied alone (with the DLLs next to it, e.g. the ASan runtime) into an
# empty folder and started with IMLUI_DEV_PATHS=0 (no source tree) and IMLUI_EXIT_AFTER_FRAMES (quit after a few
# frames, exit 1 on a script error), so it must run from its embedded Lua, fonts and app script alone (the library's
# imlui:/ files from its source folders when the build doesn't embed them, IMLUI_EMBED_RESOURCES=OFF).
# Label `gl`: they open a window with an OpenGL context or an SDL_GPU device, which a CI runner doesn't have
# (`ctest -LE gl` skips them, like the `-headless` test presets, clang-debug-headless and clang-asan-headless).
#
#   imlui_add_smoke_test(<name> [TARGET <target>] [EXPECT <text>] [RENDERER <renderer> EXPECT_RENDERER <text>]
#                        [RUNS <n>] [TITLE_BAR 0] [NO_TICK 1] [MAXIMIZED 1] [LIFECYCLE 1]
#                        [TIMER_QUIT 1])
#
# TARGET: the executable (default: the test host, imlui_smoke_host).
# EXPECT: a line it must log (default: that its main.lua was the embedded smoke app's).
# RENDERER: run with IMLUI_RENDERER set to it, and fail unless the window logged EXPECT_RENDERER.
# RUNS: IMLUI_SMOKE_RUNS, how many times the test host calls Engine::run() on one Engine.
# TITLE_BAR: 0 runs the smoke app without the system title bar (IMLUI_SMOKE_TITLE_BAR=0, its own TitleBar).
# NO_TICK: 1 has the smoke app clear ui.__tick (IMLUI_SMOKE_NO_TICK=1).
# MAXIMIZED: 1 opens the smoke app maximized (IMLUI_SMOKE_MAXIMIZED=1, the root's `maximized`).
# LIFECYCLE: 1 sends the smoke app to the background and back (IMLUI_SMOKE_LIFECYCLE=1).
# TIMER_QUIT: 1 has the test host quit from a C++ timer while the app idles (IMLUI_SMOKE_TIMER_QUIT=1).
function(imlui_add_smoke_test name)
    cmake_parse_arguments(PARSE_ARGV 1 arg ""
                          "TARGET;EXPECT;RENDERER;EXPECT_RENDERER;RUNS;TITLE_BAR;NO_TICK;MAXIMIZED;LIFECYCLE;TIMER_QUIT;DEVICE_LOSS;PERSIST;MINIMIZED"
                          "")
    if(arg_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "imlui_add_smoke_test(${name}): unknown arguments ${arg_UNPARSED_ARGUMENTS}")
    endif()
    if(NOT arg_TARGET)
        set(arg_TARGET imlui_smoke_host)
    endif()
    if(NOT arg_EXPECT)
        set(arg_EXPECT "embedded 'smoke_app (app:/)' main.lua")
    endif()
    add_test(NAME ${name}
             COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:${arg_TARGET}>
                     -DWORK=${CMAKE_CURRENT_BINARY_DIR}/smoke/${name} -DEXPECT=${arg_EXPECT}
                     -DRENDERER=${arg_RENDERER} -DEXPECT_RENDERER=${arg_EXPECT_RENDERER} -DRUNS=${arg_RUNS}
                     -DTITLE_BAR=${arg_TITLE_BAR} -DNO_TICK=${arg_NO_TICK} -DMAXIMIZED=${arg_MAXIMIZED}
                     -DLIFECYCLE=${arg_LIFECYCLE} -DTIMER_QUIT=${arg_TIMER_QUIT} -DDEVICE_LOSS=${arg_DEVICE_LOSS}
                     -DPERSIST=${arg_PERSIST} -DMINIMIZED=${arg_MINIMIZED}
                     -P ${CMAKE_CURRENT_SOURCE_DIR}/smoke_run.cmake)
    set_tests_properties(${name} PROPERTIES LABELS gl TIMEOUT 120 RUN_SERIAL ON)
endfunction()
# The renderer the smoke app's root asks for (none: `auto`, Direct3D 12 on Windows and OpenGL 3.3
# elsewhere, defaultGraphicsApi()), then each renderer by IMLUI_RENDERER. The SDL_GPU ones fail on a machine whose GPU SDL_GPU
# can't drive with that driver (the window would fall back to OpenGL and log another renderer); Direct3D 12 is Windows
# only.
if(WIN32)
    imlui_add_smoke_test(smoke.imlui_smoke_host EXPECT_RENDERER "renderer: SDL_GPU direct3d12")
else()
    imlui_add_smoke_test(smoke.imlui_smoke_host EXPECT_RENDERER "renderer: OpenGL 3.3")
endif()
imlui_add_smoke_test(smoke.opengl RENDERER opengl EXPECT_RENDERER "renderer: OpenGL 3.3")
imlui_add_smoke_test(smoke.gpu RENDERER gpu EXPECT_RENDERER "renderer: SDL_GPU ")
if(WIN32)
    imlui_add_smoke_test(smoke.direct3d12 RENDERER direct3d12 EXPECT_RENDERER "renderer: SDL_GPU direct3d12")
endif()
# SDL loads the Vulkan loader (vulkan-1) at run time: a machine without a Vulkan driver fails this one.
if(NOT APPLE)
    imlui_add_smoke_test(smoke.vulkan RENDERER vulkan EXPECT_RENDERER "renderer: SDL_GPU vulkan")
endif()
# `--screenshot` and the script's arguments (screenshot_run.cmake): the window saved once settled, then the exit; the
# script's screenshot() too. On the default renderer and OpenGL (each reads its frames back its own way).
foreach(renderer default opengl)
    set(renderer_arg)
    if(NOT renderer STREQUAL "default")
        set(renderer_arg -DRENDERER=${renderer})
    endif()
    add_test(NAME smoke.screenshot.${renderer}
             COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:imlui_smoke_host>
                     -DWORK=${CMAKE_CURRENT_BINARY_DIR}/smoke/screenshot.${renderer} ${renderer_arg}
                     -P ${CMAKE_CURRENT_SOURCE_DIR}/screenshot_run.cmake)
    set_tests_properties(smoke.screenshot.${renderer} PROPERTIES LABELS gl TIMEOUT 90 RUN_SERIAL ON)
endforeach()
# Without the system title bar (ApplicationWindow { titleBar = false } and a TitleBar), on each renderer.
imlui_add_smoke_test(smoke.no_title_bar.opengl RENDERER opengl EXPECT_RENDERER "renderer: OpenGL 3.3" TITLE_BAR 0)
imlui_add_smoke_test(smoke.no_title_bar.gpu RENDERER gpu EXPECT_RENDERER "renderer: SDL_GPU " TITLE_BAR 0)
# A script that clears ui.__tick: the engine calls no tick (no error on every frame).
imlui_add_smoke_test(smoke.no_tick.opengl RENDERER opengl EXPECT_RENDERER "renderer: OpenGL 3.3" NO_TICK 1)
# Opened maximized (the root's `maximized`): window.normalWidth/normalHeight in onQuit are still the root's size, not the monitor's.
imlui_add_smoke_test(smoke.maximized RENDERER opengl EXPECT_RENDERER "renderer: OpenGL 3.3" MAXIMIZED 1)
# ApplicationWindow { persist = true }: it opens at the size a saved window file says, and leaves the file alone.
imlui_add_smoke_test(smoke.persist RENDERER opengl EXPECT_RENDERER "renderer: OpenGL 3.3" PERSIST 1)
# A phone's lifecycle simulated through SDL's event watch: no frame in the background, a frame when back, a
# low-memory trim (on both renderers: neither may draw or present in the background).
imlui_add_smoke_test(smoke.lifecycle.opengl RENDERER opengl EXPECT_RENDERER "renderer: OpenGL 3.3" LIFECYCLE 1)
imlui_add_smoke_test(smoke.lifecycle.gpu RENDERER gpu EXPECT_RENDERER "renderer: SDL_GPU " LIFECYCLE 1)
# A minimized window while the app animates: no frame is laid out or drawn, timers and onFrame still run, and it
# renders again once restored (Engine::tickWhileMinimized).
imlui_add_smoke_test(smoke.minimized MINIMIZED 1)
# The graphics device lost while the app draws, with a secondary window and images: the renderer starts again and the app
# goes on. Simulated (on both renderers, at once and at the third try); for real, by removing the Direct3D 12 device under
# SDL; and never back, when the app must log it and quit (about 12 s: the pauses between the tries).
imlui_add_smoke_test(smoke.device_lost.opengl RENDERER opengl EXPECT_RENDERER "renderer: OpenGL 3.3"
                     DEVICE_LOSS simulated)
imlui_add_smoke_test(smoke.device_lost.gpu RENDERER gpu EXPECT_RENDERER "renderer: SDL_GPU " DEVICE_LOSS retry)
if(WIN32)
    imlui_add_smoke_test(smoke.device_removed RENDERER direct3d12 EXPECT_RENDERER "renderer: SDL_GPU direct3d12"
                         DEVICE_LOSS removed)
endif()
imlui_add_smoke_test(smoke.device_gone RENDERER gpu EXPECT_RENDERER "renderer: SDL_GPU " DEVICE_LOSS gone)
# Engine::run() twice on one Engine: the second run opens the window and renders the app again.
imlui_add_smoke_test(smoke.rerun RUNS 2)
# requestQuit() from a C++ timer while nothing else would wake the loop: it ends at once, not at the next input.
imlui_add_smoke_test(smoke.timer_quit TIMER_QUIT 1 RUNS 2)

# smoke.modes (smoke_modes.cmake): the smoke app run three ways, from the source folders over the embedded copy (the
# build's defaults: dev builds only), from the embedded copy alone (IMLUI_DEV_PATHS=0) and from an archive of the same
# manifest next to the executable (IMLUI_SMOKE_NO_EMBEDDED_APP=1, a switch of the test host), which must all see the
# same files and render the same layout. The archive goes to its own folder: a .pak in bin/ would be mounted by
# every executable there. Label `gl`, like the smoke test.
imlui_add_pak(imlui_smoke_app_pak data/smoke_app/resources.lua
              OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/smoke_app_pak/smoke_app.pak)
add_dependencies(imlui_smoke_host imlui_smoke_app_pak)
add_test(NAME smoke.modes
         COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:imlui_smoke_host>
                 -DPAK=${CMAKE_CURRENT_BINARY_DIR}/smoke_app_pak/smoke_app.pak
                 -DWORK=${CMAKE_CURRENT_BINARY_DIR}/smoke/smoke.modes -DDEV_PATHS=${IMLUI_DEV_PATHS}
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/smoke_modes.cmake)
set_tests_properties(smoke.modes PROPERTIES LABELS gl TIMEOUT 300 RUN_SERIAL ON)

# The editor definitions of the test host (imlui_add_lua_definitions: `cmake --build <build> --target
# imlui_smoke_host_lua_definitions` writes them to <build>/tests/lua-definitions/), and a test that runs the host alone
# with --lua-defs and IMLUI_LUA_DEFS (lua_definitions_run.cmake). FEATURES: the host's features with definitions
# (markdown, C++ alone, has none).
imlui_add_lua_definitions(imlui_smoke_host)
add_test(NAME lua_definitions.imlui_smoke_host
         COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:imlui_smoke_host>
                 -DWORK=${CMAKE_CURRENT_BINARY_DIR}/smoke/lua_definitions
                 -DFEATURES=notifications,charts,filedialogs,calendar,colorpicker,table,docking,keyhints
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/lua_definitions_run.cmake)
set_tests_properties(lua_definitions.imlui_smoke_host PROPERTIES TIMEOUT 120)

# The numbers ImluiActivity's Java shares with the C++ side (android_constants.cmake): checked on every platform, as
# the files are the same everywhere.
add_test(NAME android.constants
         COMMAND ${CMAKE_COMMAND} -DSOURCE=${PROJECT_SOURCE_DIR} -P ${CMAKE_CURRENT_SOURCE_DIR}/android_constants.cmake)

# The web page's JavaScript (web/imlui.lib.js) in Node.js with the browser's parts faked, where there is a node: what the
# C++ tests can't reach, as the library's functions only exist in an Emscripten build.
find_program(IMLUI_NODE node DOC "Node.js, for the web.library and web.server tests")
mark_as_advanced(IMLUI_NODE)
if(IMLUI_NODE)
    add_test(NAME web.library
             COMMAND ${IMLUI_NODE} ${CMAKE_CURRENT_SOURCE_DIR}/web_library_test.mjs
                     ${PROJECT_SOURCE_DIR}/web/imlui.lib.js)
    # And what the browser tests' server says each file is.
    add_test(NAME web.server COMMAND ${IMLUI_NODE} ${CMAKE_CURRENT_SOURCE_DIR}/web/serve_test.mjs)
endif()

# The notifications on Linux, through a D-Bus session and a notification server of the test's own, where the machine has
# what they take (dbus-run-session; Python with its dbus and gi modules).
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_program(IMLUI_DBUS_RUN_SESSION dbus-run-session DOC "For the linux_notifications test")
    find_program(IMLUI_DBUS_PYTHON python3 DOC "Python with the dbus and gi modules, for the linux_notifications test")
    mark_as_advanced(IMLUI_DBUS_RUN_SESSION IMLUI_DBUS_PYTHON)
    if(IMLUI_DBUS_RUN_SESSION AND IMLUI_DBUS_PYTHON)
        execute_process(COMMAND ${IMLUI_DBUS_PYTHON} -c "import dbus, dbus.mainloop.glib, gi.repository.GLib"
                        RESULT_VARIABLE dbus_python_result OUTPUT_QUIET ERROR_QUIET)
        if(dbus_python_result EQUAL 0)
            add_test(NAME linux_notifications
                     COMMAND ${IMLUI_DBUS_RUN_SESSION} -- ${IMLUI_DBUS_PYTHON}
                             ${CMAKE_CURRENT_SOURCE_DIR}/linux_notifications_run.py
                             $<TARGET_FILE:imlui_feature_notifications_tests>)
            set_tests_properties(linux_notifications PROPERTIES TIMEOUT 60)
        endif()
    endif()
endif()

# The UI test runner end to end (ui_app/CMakeLists.txt): a small app and its scripted UI tests, through
# imlui_add_ui_tests (label `uitest`), and a runner whose tests fail on purpose.
add_subdirectory(ui_app)

# Made-up cameras and microphones, and recordings that fail, in an app's UI tests (devices_app/CMakeLists.txt).
add_subdirectory(devices_app)

# The fuzz targets and their corpus replay tests (fuzz/CMakeLists.txt, label `fuzz`).
add_subdirectory(fuzz)

# The package tests: a consumer app built with imlui added by add_subdirectory, FetchContent and find_package
# (package/CMakeLists.txt, label `package`).
add_subdirectory(package)

# The benchmark (bench/CMakeLists.txt, imlui_bench): built with the tests when imlui is the top-level project, never
# run by ctest.
if(PROJECT_IS_TOP_LEVEL)
    add_subdirectory(bench)
endif()

# The size budget (size/CMakeLists.txt): the core and each optional feature weighed in a shipped program against
# size/budget.cmake, label `size`. Ship builds only.
add_subdirectory(size)

# ------------------------------------------------------------------ the editor's .luarc.json for imlui's own repo
# What an app gets from imlui_add_lua_definitions(... ALL LUARC), for the scripts of imlui's tests: a git-ignored
# .luarc.json at the repo root and the definitions in .lua-definitions/ (one folder for every preset), written by a host
# that links every feature, backend and skin (editor_host/main.cpp), plus the UI test files' uitest.lua. Top level
# only: an app's copy of imlui (vendor/imlui) writes nothing into it. Last in this file, after every
# imlui_add_ui_tests: it moves IMLUI_LUA_DEFINITIONS_DIR, and the sample UI tests keep copying uitest.lua into the
# smoke host's folder, which `lua_check` checks. Ignored besides the build trees: the vendored sources, the agents'
# worktrees, the inputs that are broken on purpose (the fuzz corpus, a UI test file that doesn't compile, the scripts
# `lua_check` expects diagnostics in), and the
# source copies of the files the definitions folder holds (imlui.lua, plugin.lua, the features' and uitest.lua), which
# would declare everything twice. What the host can't write is in editor_host/definitions.lua (the DSL's internals,
# the UI test runner's names), a workspace file: no app sees it. `lua_check` checks the whole repo with these
# (cmake/ImluiLuaCheck.cmake).
if(PROJECT_IS_TOP_LEVEL)
    add_executable(imlui_editor_host editor_host/main.cpp)
    target_link_libraries(imlui_editor_host PRIVATE imlui)
    imlui_set_features(imlui_editor_host notifications charts audio filedialogs markdown calendar colorpicker table
                       docking keyhints twemoji textshaping video camera microphone recording gallery)
    set(editor_skins material fluent)
    if(TARGET imlui_feature_tui)
        imlui_set_backends(imlui_editor_host gui tui)
        list(APPEND editor_skins terminal)
    endif()
    imlui_set_skins(imlui_editor_host ${editor_skins})
    imlui_set_warnings(imlui_editor_host)
    imlui_tidy_depends(imlui_editor_host)
    set(editor_ignores build external .claude tests/fuzz/corpus tests/ui_app/failing/broken_test.lua tests/lua_check
                       src/resources/definitions src/testing/definitions "src/imlui/features/*/resources/definitions")
    imlui_add_lua_definitions(imlui_editor_host ALL LUARC ${PROJECT_SOURCE_DIR} IGNORE ${editor_ignores})
    if(NOT CMAKE_CROSSCOMPILING)
        # The same path imlui_add_ui_tests copies it from (ImluiUiTests.cmake): spelled another way, the configure
        # would depend on it twice, which Ninja refuses.
        get_property(editor_definitions GLOBAL PROPERTY IMLUI_LUA_DEFINITIONS_DIR)
        get_property(uitest_definitions GLOBAL PROPERTY IMLUI_UI_TESTS_DEFINITIONS)
        file(MAKE_DIRECTORY ${editor_definitions})
        file(COPY_FILE ${uitest_definitions} ${editor_definitions}/uitest.lua ONLY_IF_DIFFERENT)
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${uitest_definitions})
    endif()
endif()

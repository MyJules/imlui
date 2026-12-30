# imlui_testing (alias imlui::testing): the test support, a library of its own that a shipping app never links: the UI
# test runner and harness, and the skin test kit. Included by src/CMakeLists.txt with add_subdirectory(testing); paths
# here are relative to this folder.
#
#   imlui.testing.headless_frame  HeadlessFrame: real ImGui frames without a window, on a simulated clock
#   imlui.testing.ui_tests        UiTests: runs an app's scripted UI tests (test:/**/*_test.lua) headless, or in a
#                                 window or the terminal to watch them (--watch)
#   imlui.testing.watch_session   the watch mode's session, the singleton its driver (resources/uitest/watch.lua) uses
#   imlui.testing.watch_overlay   the watch mode's overlay (UiTestOverlay): the pointer, the target, the caption
#   imlui.testing.watch_input     the watch mode's hold on the real input (an SDL event filter, the pointer; in the
#                                 terminal a platform::CharacterWatch)
#   imlui.testing.rasterizer      rasterize(): ImGui's draw data drawn on the CPU, deterministically (screenshots)
#   imlui.testing.test_platform   URLs a test opens are noted instead of opened
#   imlui.testing.png             PNG files of those images (imlui.image.encode's encoder)
#   imlui.testing.snapshots       t:snapshot's side: the captured frame compared with a golden PNG
#   imlui.testing.files           mountTestingFiles(): the files below (defined by the files targets, files.cpp)
#   imlui.testing.leak_metrics    the leak suite's counters (ImGui, imlui's memory stats, Lua) and their allowances
#   imlui.testing.contrast        WCAG 2 contrast, and every glyph of a frame with the color under it
#   imlui.testing.draw_signature  drawListSignature(): what a draw list draws as one number (the kit's token checks)
#   imlui.testing.skin_tests      the skin test kit: the checks every skin runs (imlui_add_skin_tests,
#                                 cmake/ImluiSkinTests.cmake, makes a GoogleTest program of them with
#                                 skin_tests_main.cpp)
#   imlui.testing                 the umbrella of the harness and the runner
#   imlui.testing.made_up_cameras, made_up_microphones
#                                 cameras and microphones for an app's tests, over the ones imlui's own tests take
#                                 (fake_camera, fake_microphone); each in a target of its own (below), as it brings its
#                                 feature
#   imlui.testing.recording_trouble
#                                 recordings that fail, in a target of its own for the same reason
#
# Its own files (resources/resources.lua: the Lua side of the tests, imlui:/uitest/, `require "uitest"`) are embedded
# here, as the module imlui.embedded.imlui_testing, not in the library's own manifest: an app that doesn't link
# imlui_testing carries none of it. As the library's own files (src/CMakeLists.txt), they come in two variants that
# share one compiled set of modules (imlui_testing_core): the modules declare mountTestingFiles() and the target that
# embeds the files defines it (imlui/testing/files.cpp), so the modules never import the generated module, and mount the
# library's files through imlui::mountLibraryFiles() (imlui.app.config), not imlui.embedded.imlui.
#
#   imlui_testing_core           the modules; exported as imlui::testing by an install
#   imlui_testing                the build tree's: the core and the files, embedded as IMLUI_EMBED_RESOURCES says, with
#                                their source folder as IMLUI_DEV_PATHS says; links `imlui` (the library's own files)
#   imlui_testing_files_install  with IMLUI_INSTALL=ON: installed as imlui::testing_files, always embedded, without
#                                source folders; imlui::testing links it
#
# imlui_add_ui_tests (cmake/ImluiUiTests.cmake) and imlui_add_skin_tests (cmake/ImluiSkinTests.cmake) link it to a test
# executable. Always defined, so an app that added imlui as a subproject can link it, but built by `all` only when
# something links it there; built with the rest when imlui is the top-level project with its tests, and when it is
# installed.
add_library(imlui_testing_core STATIC)
target_sources(imlui_testing_core
    PUBLIC
        FILE_SET CXX_MODULES
        BASE_DIRS ${CMAKE_CURRENT_SOURCE_DIR}
        FILES imlui/testing.cppm
              imlui/testing/contrast.cppm
              imlui/testing/draw_signature.cppm
              imlui/testing/expected_errors.cppm
              imlui/testing/files.cppm
              imlui/testing/headless_frame.cppm
              imlui/testing/leak_metrics.cppm
              imlui/testing/runner_host.cppm
              imlui/testing/png.cppm
              imlui/testing/rasterizer.cppm
              imlui/testing/skin_tests.cppm
              imlui/testing/snapshots.cppm
              imlui/testing/test_platform.cppm
              imlui/testing/ui_tests.cppm
              imlui/testing/watch_input.cppm
              imlui/testing/watch_overlay.cppm
              imlui/testing/watch_session.cppm
)
# imlui's modules. SDL: the watch mode's input filter (imlui.testing.watch_input), the one module here that includes
# it.
target_link_libraries(imlui_testing_core PUBLIC imlui_core PRIVATE ext::lua ext::imgui ext::sdl3)
target_compile_features(imlui_testing_core PUBLIC cxx_std_23)
imlui_set_warnings(imlui_testing_core)
imlui_set_hardening(imlui_testing_core)

# A variant of the files (see above): <target> compiles files.cpp and embeds resources/resources.lua as the module
# imlui.embedded.imlui_testing, as EMBED and DEV_PATHS say.
function(_imlui_add_testing_files target embed dev_paths)
    add_library(${target} STATIC)
    target_sources(${target} PRIVATE imlui/testing/files.cpp)
    imlui_set_warnings(${target})
    imlui_set_hardening(${target})
    imlui_add_resources(${target} resources/resources.lua NAME imlui_testing EMBED ${embed} DEV_PATHS ${dev_paths}
                        ${ARGN})
endfunction()

_imlui_add_testing_files(imlui_testing ${IMLUI_EMBED_RESOURCES} ${IMLUI_DEV_PATHS} PRIVATE)
# imlui: the library and its own files (mountLibraryFiles() is defined there).
target_link_libraries(imlui_testing PUBLIC imlui_testing_core imlui)
# The back edge: imlui_testing_core calls mountTestingFiles(), which imlui_testing defines, so a link line must name
# imlui_testing again after the core (a single-pass linker, GNU ld, would leave it undefined). CMake resolves the
# cycle by repeating them. An install has the same edge to imlui::testing_files (below). Not for
# imlui_testing_files_install, which links the core itself: it is the other copy of imlui.embedded.imlui_testing, and
# seeing both, CMake reports two locations for that module.
set(not_files_install $<NOT:$<STREQUAL:$<TARGET_PROPERTY:NAME>,imlui_testing_files_install>>)
target_link_libraries(imlui_testing_core INTERFACE $<BUILD_INTERFACE:$<${not_files_install}:imlui_testing>>)
unset(not_files_install)
add_library(imlui::testing ALIAS imlui_testing)

# imlui_testing_camera (alias imlui::testing_camera) and imlui_testing_microphone (imlui::testing_microphone): what a test
# of an app with the feature links besides. The program names the feature itself (FEATURES), as the app does.
foreach(device camera microphone)
    _imlui_add_module_target(imlui_testing_${device} ${CMAKE_CURRENT_SOURCE_DIR}
                             "imlui/testing/fake_${device}.cppm;imlui/testing/made_up_${device}s.cppm"
                             imlui_feature_${device}_core ON)
    _imlui_export_addon(testing_${device} imlui_testing_${device} imlui_testing_${device} "" "")
endforeach()
# imlui_testing_recording (imlui::testing_recording): the same for an app that records.
_imlui_add_module_target(imlui_testing_recording ${CMAKE_CURRENT_SOURCE_DIR} imlui/testing/recording_trouble.cppm
                         imlui_feature_recording ON)
_imlui_export_addon(testing_recording imlui_testing_recording imlui_testing_recording "" "")
if(NOT (PROJECT_IS_TOP_LEVEL AND IMLUI_BUILD_TESTS))
    set_target_properties(imlui_testing PROPERTIES EXCLUDE_FROM_ALL ON)
    if(NOT IMLUI_INSTALL)
        set_target_properties(imlui_testing_core PROPERTIES EXCLUDE_FROM_ALL ON)
    endif()
endif()

if(IMLUI_INSTALL)
    _imlui_add_testing_files(imlui_testing_files_install ON OFF PRIVATE)
    # PRIVATE, as imlui_files_install's link to imlui_core (src/CMakeLists.txt): the imported targets imlui::testing
    # and imlui::testing_files link each other.
    target_link_libraries(imlui_testing_files_install PRIVATE imlui_testing_core)
    set_target_properties(imlui_testing_files_install PROPERTIES EXPORT_NAME testing_files
                                                                 OUTPUT_NAME imlui_testing_files)
    set_target_properties(imlui_testing_core PROPERTIES EXPORT_NAME testing)
    target_link_libraries(imlui_testing_core INTERFACE $<INSTALL_INTERFACE:imlui::testing_files>)
    # Here, in the target's own directory: CMake records where a module file set is installed only from install rules
    # there. The modules keep this folder's layout (imlui/testing/...) under the library's.
    install(TARGETS imlui_testing_core imlui_testing_files_install EXPORT imluiTargets
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        FILE_SET CXX_MODULES DESTINATION ${IMLUI_INSTALL_MODULEDIR}
    )
endif()

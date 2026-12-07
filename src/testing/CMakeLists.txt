# imlui_testing (alias imlui::testing): the UI test support, a library of its own that a shipping app never links.
# Included by src/CMakeLists.txt with add_subdirectory(testing); paths here are relative to this folder.
#
#   imlui.testing.headless_frame  HeadlessFrame: real ImGui frames without a window, on a simulated clock
#   imlui.testing.ui_tests        UiTests: runs an app's scripted UI tests (test:/**/*_test.lua) headless, or in a
#                                 window to watch them (--watch)
#   imlui.testing.watch_session   the watch mode's session, the singleton its driver (resources/uitest/watch.lua) uses
#   imlui.testing.watch_overlay   the watch mode's overlay (UiTestOverlay): the pointer, the target, the caption
#   imlui.testing.watch_input     the watch mode's hold on the real input (an SDL event filter, the pointer)
#   imlui.testing.rasterizer      rasterize(): ImGui's draw data drawn on the CPU, deterministically (screenshots)
#   imlui.testing.test_platform   a test's own clipboard, and URLs noted instead of opened
#   imlui.testing.png             PNG files of those images (stb_image_write, wrapped by wrap/stb_image_write.cppm)
#   imlui.testing.snapshots       t:snapshot's side: the captured frame compared with a golden PNG
#   imlui.testing                 the umbrella of the harness and the runner
#
# Its own files (resources/resources.lua: the Lua side of the tests, imlui:/uitest/, `require "uitest"`) are embedded
# here, as the module imlui.embedded.imlui_testing, not in the library's own manifest: an app that doesn't link
# imlui_testing carries none of it. imlui_add_ui_tests (cmake/ImluiUiTests.cmake) links it to a test executable.
#
# Always defined, so an app that added imlui as a subproject can link it, but built by `all` only when something links
# it there; built with the rest when imlui is the top-level project with its tests.
#
# TODO: not installed yet (cmake/ImluiInstall.cmake). An install needs a second variant of this target, as the library's
# files have (imlui_files_install in src/CMakeLists.txt): its files embedded without source folders, and a way to mount
# the library's own files without importing imlui.embedded.imlui, which an install keeps private to imlui::imlui_files.
add_library(imlui_testing STATIC)
add_library(imlui::testing ALIAS imlui_testing)
target_sources(imlui_testing
    PUBLIC
        FILE_SET CXX_MODULES
        BASE_DIRS ${CMAKE_CURRENT_SOURCE_DIR}
        FILES imlui/testing.cppm
              imlui/testing/expected_errors.cppm
              imlui/testing/headless_frame.cppm
              imlui/testing/runner_host.cppm
              imlui/testing/png.cppm
              imlui/testing/rasterizer.cppm
              imlui/testing/snapshots.cppm
              imlui/testing/test_platform.cppm
              imlui/testing/ui_tests.cppm
              imlui/testing/watch_input.cppm
              imlui/testing/watch_overlay.cppm
              imlui/testing/watch_session.cppm
              wrap/stb_image_write.cppm
)
# imlui: the library and its own files (the harness mounts them through imlui.embedded.imlui). SDL: the watch mode's
# input filter (imlui.testing.watch_input), the one module here that includes it. stb_image_write: the screenshots'
# PNGs (imlui.testing.png), vendored for this library only.
target_link_libraries(imlui_testing PUBLIC imlui PRIVATE ext::lua ext::imgui ext::sdl3 ext::stb_image_write)
target_compile_features(imlui_testing PUBLIC cxx_std_23)
imlui_set_warnings(imlui_testing)
imlui_set_hardening(imlui_testing)
# Public, like the library's imlui.embedded.imlui: the harness's module (public) imports it.
imlui_add_resources(imlui_testing resources/resources.lua NAME imlui_testing)
if(NOT (PROJECT_IS_TOP_LEVEL AND IMLUI_BUILD_TESTS))
    set_target_properties(imlui_testing PROPERTIES EXCLUDE_FROM_ALL ON)
endif()

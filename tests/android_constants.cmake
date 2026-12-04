# android.constants (tests/CMakeLists.txt): what the C++ side and ImluiActivity's Java agree on, which no compiler
# checks across the two languages:
#  * the system bars' message: platform::Window::androidSystemBarsCommand (src/wrap/window.cppm) and
#    ImluiActivity.COMMAND_SYSTEM_BARS;
#  * the dynamic color palettes: platform::androidSystemPalettesMethod and androidSystemPalettesCount
#    (src/wrap/system_appearance.cppm) and ImluiActivity.getSystemPalettes(), its SYSTEM_PALETTES in the order the
#    C++ side reads them (accent1, accent2, accent3, neutral1, neutral2; stops 0, 10, 50, 100, ..., 1000).

# android.constants (tests/CMakeLists.txt): the numbers the C++ side and ImluiActivity's Java agree on, which no
# compiler checks across the two languages: the system bars' message (platform::Window::androidSystemBarsCommand,
# src/wrap/window.cppm, and ImluiActivity.COMMAND_SYSTEM_BARS) and the text input's two (below).
#
#   cmake -DSOURCE=<imlui source> -P android_constants.cmake
file(READ ${SOURCE}/src/wrap/window.cppm cpp)
file(READ ${SOURCE}/src/wrap/system_appearance.cppm cpp_colors)
file(READ ${SOURCE}/android/java/org/imlui/ImluiActivity.java java)
if(NOT cpp MATCHES "androidSystemBarsCommand = (0x[0-9A-Fa-f]+|[0-9]+);")
    message(FATAL_ERROR "no androidSystemBarsCommand in src/wrap/window.cppm")
endif()
set(cpp_value ${CMAKE_MATCH_1})
if(NOT java MATCHES "COMMAND_SYSTEM_BARS = (0x[0-9A-Fa-f]+|[0-9]+);")
    message(FATAL_ERROR "no COMMAND_SYSTEM_BARS in android/java/org/imlui/ImluiActivity.java")
endif()
set(java_value ${CMAKE_MATCH_1})
math(EXPR cpp_number "${cpp_value}")
math(EXPR java_number "${java_value}")
if(NOT cpp_number EQUAL java_number)
    message(FATAL_ERROR "Window::androidSystemBarsCommand is ${cpp_value}, ImluiActivity.COMMAND_SYSTEM_BARS "
                        "${java_value}: they must be the same message")
endif()
message("system bars message: ${cpp_value} in both")

# android.constants (tests/CMakeLists.txt): what the C++ side and ImluiActivity's Java agree on, which no compiler
# checks across the two languages:
#  * the system bars' message: platform::Window::androidSystemBarsCommand (src/wrap/window.cppm) and
#    ImluiActivity.COMMAND_SYSTEM_BARS;
#  * the dynamic color palettes: platform::androidSystemPalettesMethod and androidSystemPalettesCount
#    (src/wrap/system_appearance.cppm) and ImluiActivity.getSystemPalettes(), its SYSTEM_PALETTES in the order the
#    C++ side reads them (accent1, accent2, accent3, neutral1, neutral2; stops 0, 10, 50, 100, ..., 1000);
#  * the text input's two messages (below).

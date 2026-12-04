# android.constants (tests/CMakeLists.txt): the numbers the C++ side and ImluiActivity's Java agree on, which no
# compiler checks across the two languages. Today one: the system bars' message, platform::Window::
# androidSystemBarsCommand (src/wrap/window.cppm) and ImluiActivity.COMMAND_SYSTEM_BARS.
#
#   cmake -DSOURCE=<imlui source> -P android_constants.cmake
file(READ ${SOURCE}/src/wrap/window.cppm cpp)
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

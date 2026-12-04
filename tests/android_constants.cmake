# android.constants (tests/CMakeLists.txt): the numbers the C++ side and ImluiActivity's Java agree on, which no
# compiler checks across the two languages: the system bars' message (platform::Window::androidSystemBarsCommand,
# src/wrap/window.cppm, and ImluiActivity.COMMAND_SYSTEM_BARS) and the text input's two (below).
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

# The text input's messages: platform::androidImeOptionsCommand and androidRestartInputCommand
# (src/wrap/text_input.cppm), ImluiActivity.COMMAND_IME_OPTIONS and COMMAND_RESTART_INPUT.
file(READ ${SOURCE}/src/wrap/text_input.cppm text_input)
foreach(pair "androidImeOptionsCommand;COMMAND_IME_OPTIONS" "androidRestartInputCommand;COMMAND_RESTART_INPUT")
    list(GET pair 0 cpp_name)
    list(GET pair 1 java_name)
    if(NOT text_input MATCHES "${cpp_name} = (0x[0-9A-Fa-f]+|[0-9]+);")
        message(FATAL_ERROR "no ${cpp_name} in src/wrap/text_input.cppm")
    endif()
    set(cpp_value ${CMAKE_MATCH_1})
    if(NOT java MATCHES "${java_name} = (0x[0-9A-Fa-f]+|[0-9]+);")
        message(FATAL_ERROR "no ${java_name} in android/java/org/imlui/ImluiActivity.java")
    endif()
    set(java_value ${CMAKE_MATCH_1})
    math(EXPR cpp_number "${cpp_value}")
    math(EXPR java_number "${java_value}")
    if(NOT cpp_number EQUAL java_number)
        message(FATAL_ERROR "${cpp_name} is ${cpp_value}, ImluiActivity.${java_name} ${java_value}: they must be the "
                            "same message")
    endif()
    message("${java_name}: ${cpp_value} in both")
endforeach()

# android.constants (tests/CMakeLists.txt): what the C++ side and ImluiActivity's Java agree on, which no compiler
# checks across the two languages:
#  * the system bars' message: platform::Window::androidSystemBarsCommand (src/wrap/window.cppm) and
#    ImluiActivity.COMMAND_SYSTEM_BARS;
#  * the dynamic color palettes: platform::androidSystemPalettesMethod and androidSystemPalettesCount
#    (src/wrap/system_appearance.cppm) and ImluiActivity.getSystemPalettes(), its SYSTEM_PALETTES in the order the
#    C++ side reads them (accent1, accent2, accent3, neutral1, neutral2; stops 0, 10, 50, 100, ..., 1000).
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

# The dynamic color palettes.
if(NOT cpp_colors MATCHES "androidSystemPalettesMethod = \"([A-Za-z_0-9]+)\";")
    message(FATAL_ERROR "no androidSystemPalettesMethod in src/wrap/system_appearance.cppm")
endif()
set(method ${CMAKE_MATCH_1})
if(NOT cpp_colors MATCHES "androidSystemPalettesCount = ([0-9]+);")
    message(FATAL_ERROR "no androidSystemPalettesCount in src/wrap/system_appearance.cppm")
endif()
set(count ${CMAKE_MATCH_1})
if(NOT java MATCHES "public int\\[\\] ${method}\\(\\)")
    message(FATAL_ERROR "ImluiActivity has no `public int[] ${method}()`, which the C++ side calls")
endif()
set(expected "")
foreach(palette accent1 accent2 accent3 neutral1 neutral2)
    foreach(stop 0 10 50 100 200 300 400 500 600 700 800 900 1000)
        list(APPEND expected "system_${palette}_${stop}")
    endforeach()
endforeach()
string(REGEX MATCHALL "android\\.R\\.color\\.system_[a-z]+[0-9]_[0-9]+" found "${java}")
list(TRANSFORM found REPLACE "^android\\.R\\.color\\." "")
list(LENGTH found found_count)
if(NOT found_count EQUAL count)
    message(FATAL_ERROR "ImluiActivity.SYSTEM_PALETTES has ${found_count} colors, androidSystemPalettesCount "
                        "${count}: they must be the same")
endif()
if(NOT found STREQUAL expected)
    message(FATAL_ERROR "ImluiActivity.SYSTEM_PALETTES isn't in the order the C++ side reads: ${found}")
endif()
message("dynamic color palettes: ${method}() with ${count} colors in both")

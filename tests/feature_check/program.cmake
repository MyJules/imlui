# A stand-in for an app's program in run.cmake: run as `cmake -DOWN=<names> -P program.cmake --lua-defs <dir>`, it
# writes <dir>/own_names.txt with OWN's names, as a program writes its Lua definitions; with no OWN it fails, as a
# program that can't run here would.
if(NOT OWN)
    message(FATAL_ERROR "can't run")
endif()
# CMAKE_ARGV0 to 3: cmake -DOWN=... -P program.cmake
if(NOT CMAKE_ARGV4 STREQUAL "--lua-defs")
    message(FATAL_ERROR "expected --lua-defs, got '${CMAKE_ARGV4}'")
endif()
file(WRITE ${CMAKE_ARGV5}/own_names.txt "${OWN}\n")

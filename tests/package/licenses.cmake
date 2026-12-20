# package.licenses (tests/package/CMakeLists.txt): the installed prefix's share/imlui/licenses/ has a license for
# imlui and for every vendored library and font, each a non-empty file with license text, and Lua's (lua.txt, from
# external/lua_cxx/LICENSE.txt) is the notice at the end of external/lua/lua.h as it stands (a Lua update that changes
# the notice, its years, must update the copy); SheenBidi's NOTICE is there too, with its copyright.
#
#   cmake -DPREFIX=<installed imlui> -DSOURCE=<imlui source> -P licenses.cmake
set(dir ${PREFIX}/share/imlui/licenses)
set(expected imlui.txt lua.txt imgui.txt SDL.txt stb.txt zstd.txt miniaudio.txt googletest.txt LICENSE-Roboto.txt
             LICENSE-MaterialIcons.txt LICENSE-Selawik.txt LICENSE-NotoSans.txt LICENSE-FluentSystemIcons.txt
             LICENSE-Twemoji.txt LICENSE-Inter.txt harfbuzz.txt harfbuzz-ms-use.txt sheenbidi.txt)
# The notices an Apache 2.0 library asks to be passed on with it: its copyright lines, no license text.
set(notices sheenbidi-NOTICE.txt)
# Only these are checked: the prefix isn't emptied between installs, so a file an older build installed may remain.
foreach(name IN LISTS expected)
    if(NOT EXISTS "${dir}/${name}")
        message(FATAL_ERROR "${dir}/${name} isn't installed")
    endif()
    file(READ ${dir}/${name} text)
    string(TOLOWER "${text}" lower)
    # Each says what may be done with the code: a grant of permission, a license's name, or a public-domain dedication.
    if(NOT lower MATCHES "permission|license|licence|public domain")
        message(FATAL_ERROR "${dir}/${name} holds no license text")
    endif()
endforeach()
foreach(name IN LISTS notices)
    if(NOT EXISTS "${dir}/${name}")
        message(FATAL_ERROR "${dir}/${name} isn't installed")
    endif()
    file(READ ${dir}/${name} text)
    if(NOT text MATCHES "Copyright")
        message(FATAL_ERROR "${dir}/${name} holds no copyright notice")
    endif()
endforeach()

# lua.h's notice: the lines between "* Copyright" and the closing row of stars, without their "* " prefix.
file(STRINGS ${SOURCE}/external/lua/lua.h lines)
set(notice "")
set(inside FALSE)
foreach(line IN LISTS lines)
    if(line MATCHES "^\\* Copyright")
        set(inside TRUE)
    elseif(inside AND line MATCHES "^\\*\\*\\*\\*")
        break()
    endif()
    if(inside)
        string(REGEX REPLACE "^\\* ?|\r$" "" line "${line}")
        string(APPEND notice "${line}\n")
    endif()
endforeach()
if(notice STREQUAL "")
    message(FATAL_ERROR "no license notice found at the end of ${SOURCE}/external/lua/lua.h")
endif()
file(READ ${dir}/lua.txt installed)
string(REPLACE "\r\n" "\n" installed "${installed}")
if(NOT installed STREQUAL notice)
    message(FATAL_ERROR "${dir}/lua.txt (external/lua_cxx/LICENSE.txt) isn't lua.h's notice:\n${notice}")
endif()
message("${dir}: ${expected}")

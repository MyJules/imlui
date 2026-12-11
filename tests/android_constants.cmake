# android.constants (tests/CMakeLists.txt): what the C++ side and ImluiActivity's Java agree on, which no compiler
# checks across the two languages:
#  * the system bars' message: platform::Window::androidSystemBarsCommand (src/wrap/window.cppm) and
#    ImluiActivity.COMMAND_SYSTEM_BARS;
#  * the dynamic color palettes: platform::androidSystemPalettesMethod and androidSystemPalettesCount
#    (src/wrap/system_appearance.cppm) and ImluiActivity.getSystemPalettes(), its SYSTEM_PALETTES in the order the
#    C++ side reads them (accent1, accent2, accent3, neutral1, neutral2; stops 0, 10, 50, 100, ..., 1000);
#  * the text input's two messages: platform::androidImeOptionsCommand and androidRestartInputCommand
#    (src/wrap/text_input.cppm), ImluiActivity.COMMAND_IME_OPTIONS and COMMAND_RESTART_INPUT;
#  * the permissions: platform::androidPermissionsRequestCode and the four methods' names (src/wrap/permissions.cppm),
#    ImluiActivity.REQUEST_PERMISSIONS and its public permissionStates(String[]), requestPermissions(String[]),
#    openAppSettings() and permissionRequestInFlight();
#  * the notifications: the four methods' names and JNI signatures
#    (src/imlui/features/notifications/platform/android.cpp) and ImluiActivity's public
#    initializeNotifications(String), notificationsEnabled(), showNotification(String, String, String) and
#    cancelNotification(String), and its native nativeNotificationTapped(String), which the C++ file exports.
#
#   cmake -DSOURCE=<imlui source> -P android_constants.cmake
file(READ ${SOURCE}/src/wrap/window.cppm cpp)
file(READ ${SOURCE}/src/wrap/system_appearance.cppm cpp_colors)
file(READ ${SOURCE}/src/wrap/text_input.cppm text_input)
file(READ ${SOURCE}/src/wrap/permissions.cppm cpp_permissions)
file(READ ${SOURCE}/src/imlui/features/notifications/platform/android.cpp cpp_notifications)
file(READ ${SOURCE}/android/java/org/imlui/ImluiActivity.java java)

# A number both sides name: `cpp_name = <n>;` in `cpp_text` (from `cpp_file`), `java_name = <n>;` in the activity.
function(check_number cpp_text cpp_file cpp_name java_name what)
    if(NOT cpp_text MATCHES "${cpp_name} = (0x[0-9A-Fa-f]+|[0-9]+);")
        message(FATAL_ERROR "no ${cpp_name} in ${cpp_file}")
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
                            "same ${what}")
    endif()
    message("${java_name}: ${cpp_value} in both")
endfunction()

check_number("${cpp}" src/wrap/window.cppm androidSystemBarsCommand COMMAND_SYSTEM_BARS message)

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

# The text input's messages.
check_number("${text_input}" src/wrap/text_input.cppm androidImeOptionsCommand COMMAND_IME_OPTIONS message)
check_number("${text_input}" src/wrap/text_input.cppm androidRestartInputCommand COMMAND_RESTART_INPUT message)

# The permissions: the dialog's request code, and the methods the C++ side calls with their signatures.
check_number("${cpp_permissions}" src/wrap/permissions.cppm androidPermissionsRequestCode REQUEST_PERMISSIONS
             "request code")
foreach(entry "androidPermissionStatesMethod;int\\[\\];[^)]*String\\[\\][^)]*"
              "androidRequestPermissionsMethod;boolean;[^)]*String\\[\\][^)]*"
              "androidOpenAppSettingsMethod;void;"
              "androidPermissionRequestInFlightMethod;boolean;")
    list(GET entry 0 cpp_name)
    list(GET entry 1 result)
    list(GET entry 2 parameters)
    if(NOT cpp_permissions MATCHES "${cpp_name} = \"([A-Za-z_0-9]+)\";")
        message(FATAL_ERROR "no ${cpp_name} in src/wrap/permissions.cppm")
    endif()
    set(method ${CMAKE_MATCH_1})
    if(NOT java MATCHES "public ${result} ${method}\\(${parameters}\\)")
        message(FATAL_ERROR "ImluiActivity has no public ${method}() returning ${result} with the parameters the C++ "
                            "side passes")
    endif()
    message("permissions: ${method}() in both")
endforeach()

# The notifications: each method the C++ side calls, its name and JNI signature there (`<cpp_name>Method = "<name>";`,
# `<cpp_name>Signature = "<signature>";`) and the Java method with the result and parameters the signature says.
function(check_notification_method cpp_name result parameters signature)
    if(NOT cpp_notifications MATCHES "${cpp_name}Method = \"([A-Za-z_0-9]+)\";")
        message(FATAL_ERROR "no ${cpp_name}Method in src/imlui/features/notifications/platform/android.cpp")
    endif()
    set(method ${CMAKE_MATCH_1})
    string(FIND "${cpp_notifications}" "${cpp_name}Signature = \"${signature}\";" at)
    if(at EQUAL -1)
        message(FATAL_ERROR "${cpp_name}Signature in src/imlui/features/notifications/platform/android.cpp isn't "
                            "\"${signature}\", the JNI signature of ImluiActivity.${method}()")
    endif()
    if(NOT java MATCHES "public ${result} ${method}\\(${parameters}\\)")
        message(FATAL_ERROR "ImluiActivity has no public ${method}() returning ${result} with the parameters the C++ "
                            "side passes")
    endif()
    message("notifications: ${method}() in both")
endfunction()
set(string_parameter "String [A-Za-z_0-9]+")
check_notification_method(androidInitializeNotifications boolean "${string_parameter}" "(Ljava/lang/String;)Z")
check_notification_method(androidNotificationsEnabled boolean "" "()Z")
check_notification_method(androidShowNotification boolean
                          "${string_parameter}, ${string_parameter}, ${string_parameter}"
                          "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)Z")
check_notification_method(androidCancelNotification void "${string_parameter}" "(Ljava/lang/String;)V")
# The tap: Java's native method and the C++ file's export, which takes the tag (jstring).
if(NOT java MATCHES "static native void nativeNotificationTapped\\(String [A-Za-z_0-9]+\\)")
    message(FATAL_ERROR "ImluiActivity has no `static native void nativeNotificationTapped(String)`")
endif()
if(NOT cpp_notifications MATCHES
   "void JNICALL Java_org_imlui_ImluiActivity_nativeNotificationTapped\\(JNIEnv\\* [a-z]*, *jclass,[ \t\r\n]*jstring")
    message(FATAL_ERROR "src/imlui/features/notifications/platform/android.cpp doesn't export "
                        "Java_org_imlui_ImluiActivity_nativeNotificationTapped(JNIEnv*, jclass, jstring)")
endif()
message("notifications: nativeNotificationTapped(String) in both")

# android.constants (tests/CMakeLists.txt): what the C++ side and ImluiActivity's Java agree on, which no compiler
# checks across the two languages:
#  * the system bars' message: platform::SdlWindow::androidSystemBarsCommand (src/imlui/features/gui/sdl_window.cppm) and
#    ImluiActivity.COMMAND_SYSTEM_BARS;
#  * the dynamic color palettes: platform::androidSystemPalettesMethod and androidSystemPalettesCount
#    (src/wrap/system_appearance.cppm) and ImluiActivity.getSystemPalettes(), its SYSTEM_PALETTES in the order the
#    C++ side reads them (accent1, accent2, accent3, neutral1, neutral2; stops 0, 10, 50, 100, ..., 1000);
#  * the motion and contrast settings: platform::androidSystemAccessibilityMethod and its result's bits (the same
#    file) and ImluiActivity.getSystemAccessibility();
#  * the text input's two messages: platform::androidImeOptionsCommand and androidRestartInputCommand
#    (src/imlui/features/gui/text_input.cppm), ImluiActivity.COMMAND_IME_OPTIONS and COMMAND_RESTART_INPUT;
#  * the permissions: platform::androidPermissionsRequestCode and the four methods' names (src/wrap/permissions.cppm),
#    ImluiActivity.REQUEST_PERMISSIONS and its public permissionStates(String[]), requestPermissions(String[]),
#    openAppSettings() and permissionRequestInFlight();
#  * the notifications: the four methods' names and JNI signatures
#    (src/imlui/features/notifications/platform/android.cpp) and ImluiActivity's public
#    initializeNotifications(String), notificationsEnabled(), showNotification(String, String, String) and
#    cancelNotification(String), and its native nativeNotificationTapped(String), which the C++ file exports.
#
#   cmake -DSOURCE=<imlui source> -P android_constants.cmake
file(READ ${SOURCE}/src/imlui/features/gui/sdl_window.cppm cpp)
file(READ ${SOURCE}/src/wrap/system_appearance.cppm cpp_colors)
file(READ ${SOURCE}/src/imlui/features/gui/text_input.cppm text_input)
file(READ ${SOURCE}/src/wrap/permissions.cppm cpp_permissions)
file(READ ${SOURCE}/src/imlui/features/notifications/platform/android.cpp cpp_notifications)
file(READ ${SOURCE}/src/imlui/features/gallery/platform/android.cpp cpp_gallery)
file(READ ${SOURCE}/android/java/org/imlui/ImluiActivity.java java)
file(READ ${SOURCE}/src/imlui/features/notifications/android/java/org/imlui/notifications/ImluiNotifications.java
     java_notifications)
file(READ ${SOURCE}/src/imlui/features/gallery/android/java/org/imlui/gallery/ImluiGallery.java java_gallery)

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

check_number("${cpp}" src/imlui/features/gui/sdl_window.cppm androidSystemBarsCommand COMMAND_SYSTEM_BARS message)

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

# The motion and contrast settings.
check_number("${cpp_colors}" src/wrap/system_appearance.cppm accessibilityReducedMotion ACCESSIBILITY_REDUCED_MOTION bit)
check_number("${cpp_colors}" src/wrap/system_appearance.cppm accessibilityHighContrast ACCESSIBILITY_HIGH_CONTRAST bit)
if(NOT cpp_colors MATCHES "androidSystemAccessibilityMethod = \"([A-Za-z_0-9]+)\";")
    message(FATAL_ERROR "no androidSystemAccessibilityMethod in src/wrap/system_appearance.cppm")
endif()
set(method ${CMAKE_MATCH_1})
if(NOT java MATCHES "public int ${method}\\(\\)")
    message(FATAL_ERROR "ImluiActivity has no `public int ${method}()`, which the C++ side calls")
endif()

# The text input's messages.
check_number("${text_input}" src/imlui/features/gui/text_input.cppm androidImeOptionsCommand COMMAND_IME_OPTIONS message)
check_number("${text_input}" src/imlui/features/gui/text_input.cppm androidRestartInputCommand COMMAND_RESTART_INPUT message)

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

# The notifications: the C++ side finds the feature's Java object with ImluiActivity's feature(String), then calls
# each method on it, its name and JNI signature there (`<cpp_name>Method = "<name>";`, `<cpp_name>Signature =
# "<signature>";`) and the Java method of ImluiNotifications with the result and parameters the signature says.
if(NOT cpp_notifications MATCHES "androidFeatureSignature = \"\\(Ljava/lang/String;\\)Lorg/imlui/ImluiActivity\\$Feature;\";")
    message(FATAL_ERROR "androidFeatureSignature in src/imlui/features/notifications/platform/android.cpp isn't "
                        "ImluiActivity.feature(String)'s")
endif()
if(NOT java MATCHES "public Feature feature\\(String [A-Za-z_0-9]+\\)")
    message(FATAL_ERROR "ImluiActivity has no `public Feature feature(String)`")
endif()
if(NOT java_notifications MATCHES "public String name\\(\\) {[ \t\r\n]*return \"notifications\";")
    message(FATAL_ERROR "ImluiNotifications.name() isn't \"notifications\", the name the C++ side asks for")
endif()
function(check_notification_method cpp_name result parameters signature)
    if(NOT cpp_notifications MATCHES "${cpp_name}Method = \"([A-Za-z_0-9]+)\";")
        message(FATAL_ERROR "no ${cpp_name}Method in src/imlui/features/notifications/platform/android.cpp")
    endif()
    set(method ${CMAKE_MATCH_1})
    string(REPLACE "\n" "" flat "${cpp_notifications}")
    string(REGEX REPLACE "\"[ \t]+\"" "" flat "${flat}")
    string(REGEX REPLACE "Signature =[ \t]+" "Signature = " flat "${flat}")
    string(FIND "${flat}" "${cpp_name}Signature = \"${signature}\";" at)
    if(at EQUAL -1)
        message(FATAL_ERROR "${cpp_name}Signature in src/imlui/features/notifications/platform/android.cpp isn't "
                            "\"${signature}\", the JNI signature of ImluiNotifications.${method}()")
    endif()
    if(NOT java_notifications MATCHES "public ${result} ${method}\\(${parameters}\\)")
        message(FATAL_ERROR "ImluiNotifications has no public ${method}() returning ${result} with the parameters the "
                            "C++ side passes")
    endif()
    message("notifications: ${method}() in both")
endfunction()
set(activity_parameter "Activity [A-Za-z_0-9]+")
set(string_parameter "String [A-Za-z_0-9]+")
check_notification_method(androidInitializeNotifications boolean "${activity_parameter}, ${string_parameter}"
                          "(Landroid/app/Activity;Ljava/lang/String;)Z")
check_notification_method(androidNotificationsEnabled boolean "${activity_parameter}" "(Landroid/app/Activity;)Z")
check_notification_method(androidShowNotification boolean
                          "${activity_parameter}, ${string_parameter}, ${string_parameter}, ${string_parameter}"
                          "(Landroid/app/Activity;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)Z")
check_notification_method(androidCancelNotification void "${activity_parameter}, ${string_parameter}"
                          "(Landroid/app/Activity;Ljava/lang/String;)V")
# The tap: Java's native method and the C++ file's export, which takes the tag (jstring).
if(NOT java_notifications MATCHES "static native void nativeNotificationTapped\\(String [A-Za-z_0-9]+\\)")
    message(FATAL_ERROR "ImluiNotifications has no `static native void nativeNotificationTapped(String)`")
endif()
if(NOT cpp_notifications MATCHES "Java_org_imlui_notifications_ImluiNotifications_nativeNotificationTapped\\(JNIEnv\\* [a-z]*, *jclass, *jstring")
    message(FATAL_ERROR "src/imlui/features/notifications/platform/android.cpp doesn't export "
                        "Java_org_imlui_notifications_ImluiNotifications_nativeNotificationTapped(JNIEnv*, jclass, "
                        "jstring)")
endif()
# ImluiActivity keeps no notification code: it is the feature's.
if(java MATCHES "NotificationManager")
    message(FATAL_ERROR "ImluiActivity uses NotificationManager: the notifications' Java side is the feature's "
                        "(ImluiNotifications)")
endif()
message("notifications: nativeNotificationTapped(String) in both")

# The gallery: the same between src/imlui/features/gallery/platform/android.cpp and ImluiGallery.
string(REPLACE "\n" "" flat_gallery "${cpp_gallery}")
string(REGEX REPLACE "Signature =[ \t]+" "Signature = " flat_gallery "${flat_gallery}")
if(NOT java_gallery MATCHES "public String name\\(\\) {[ \t\r\n]*return \"gallery\";" OR
   NOT cpp_gallery MATCHES "NewStringUTF\\(\"gallery\"\\)")
    message(FATAL_ERROR "ImluiGallery.name() isn't the \"gallery\" that the C++ side asks for")
endif()
function(check_gallery_method cpp_name result parameters signature)
    if(NOT cpp_gallery MATCHES "${cpp_name}Method = \"([A-Za-z]+)\";")
        message(FATAL_ERROR "no ${cpp_name}Method in src/imlui/features/gallery/platform/android.cpp")
    endif()
    set(method ${CMAKE_MATCH_1})
    string(FIND "${flat_gallery}" "${cpp_name}Signature = \"${signature}\";" at)
    if(at EQUAL -1)
        message(FATAL_ERROR "${cpp_name}Signature isn't \"${signature}\", the JNI signature of "
                            "ImluiGallery.${method}()")
    endif()
    if(NOT java_gallery MATCHES "public ${result} ${method}\\(${parameters}\\)")
        message(FATAL_ERROR "ImluiGallery has no public ${method}() returning ${result} with the parameters the C++ side "
                            "passes")
    endif()
    message("gallery: ${method}() in both")
endfunction()
check_gallery_method(androidGalleryInsert String
                     "${activity_parameter}, boolean [a-z]+, ${string_parameter}, ${string_parameter}, long [a-z]+"
                     "(Landroid/app/Activity;ZLjava/lang/String;Ljava/lang/String;J)Ljava/lang/String;")
check_gallery_method(androidGalleryOpen int "${activity_parameter}, ${string_parameter}"
                     "(Landroid/app/Activity;Ljava/lang/String;)I")
check_gallery_method(androidGalleryPublish String "${activity_parameter}, ${string_parameter}"
                     "(Landroid/app/Activity;Ljava/lang/String;)Ljava/lang/String;")
check_gallery_method(androidGalleryDiscard void "${activity_parameter}, ${string_parameter}"
                     "(Landroid/app/Activity;Ljava/lang/String;)V")

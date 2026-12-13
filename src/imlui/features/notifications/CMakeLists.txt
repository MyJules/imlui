# The notifications feature, an add-on (cmake/ImluiFeatures.cmake, imlui_feature()): its modules (every *.cppm here),
# its files (resources.lua: its Lua part and editor definitions) and linked.cpp, linked by a program that names
# `notifications` in its FEATURES. NAMES: its part's Lua functions, which a program without it turns into errors that
# name the feature.
imlui_feature(notifications DESCRIPTION "notify, onNotification: the system's notifications (Windows, Linux, Android)"
              NAMES notify cancelNotification onNotification)
# Its runtime permission (described at run time by linked.cppm's `permissions`): PERMISSIONS notifications needs
# FEATURES notifications.
imlui_feature_permission(notifications notifications
    MANIFEST [[<uses-permission android:name="android.permission.POST_NOTIFICATIONS" />]])
# Its Java side (android/java): in the APK of an app that links it, made by ImluiActivity.
imlui_feature_android(notifications JAVA android/java CLASS org.imlui.notifications.ImluiNotifications)

# imlui.features.notifications.platform's implementation for the platform (platform.cppm), with the modules.
if(ANDROID)
    set(platform platform/android.cpp)
elseif(WIN32)
    set(platform platform/windows.cpp)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(platform platform/linux.cpp)
else()
    set(platform platform/other.cpp)
endif()
target_sources(imlui_feature_notifications_core PRIVATE ${platform})
# SDL: Android's activity and JNI environment, Linux's loading of libdbus.
if(ANDROID OR CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_libraries(imlui_feature_notifications_core PRIVATE ext::sdl3)
endif()
# Windows' toasts are WinRT (runtimeobject); the registry (advapi32) for the app's AppUserModelID.
if(WIN32)
    target_link_libraries(imlui_feature_notifications_core PRIVATE runtimeobject advapi32)
endif()

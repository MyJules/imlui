# The notifications feature, an add-on (cmake/ImluiFeatures.cmake, imlui_feature()): its modules (every *.cppm here),
# its files (resources.lua: its Lua part and editor definitions) and linked.cpp, linked by a program that names
# `notifications` in its FEATURES.
imlui_feature(notifications)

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
# Windows' toasts are WinRT (runtimeobject); the registry (advapi32) for the app's AppUserModelID.
if(WIN32)
    target_link_libraries(imlui_feature_notifications_core PRIVATE runtimeobject advapi32)
endif()

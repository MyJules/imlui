# The gallery feature, an add-on (cmake/ImluiFeatures.cmake, imlui_feature()): saveToGallery(), which puts a picture or
# a video where the user's others are. Of its own and with no DEPENDS: an app may have pictures to save and no camera, and
# one with a camera may only show it. Its modules (every *.cppm here), its files (resources.lua: its Lua part and editor
# definitions) and linked.cpp, linked by a program that names `gallery` in its FEATURES.
imlui_feature(gallery DESCRIPTION "saveToGallery: a picture or a video among the user's others (a browser: a download)"
              NAMES saveToGallery)

# Where they are (platform.cppm): Android's MediaStore, a browser's downloads, folders elsewhere.
if(ANDROID)
    # Its Java side (android/java): in the APK of an app that links it, made by ImluiActivity. No permission: an app may
    # add to the collections from API 29, imlui's least, on.
    imlui_feature_android(gallery JAVA android/java CLASS org.imlui.gallery.ImluiGallery)
    target_sources(imlui_feature_gallery_core PRIVATE platform/android.cpp)
    target_link_libraries(imlui_feature_gallery_core PRIVATE ext::sdl3) # the activity and Java's environment
elseif(EMSCRIPTEN)
    set(library ${CMAKE_CURRENT_SOURCE_DIR}/web/gallery.lib.js)
    target_sources(imlui_feature_gallery_core PRIVATE platform/web.cpp)
    target_link_options(imlui_feature_gallery_core INTERFACE "SHELL:--js-library \"${library}\"")
    set_property(TARGET imlui_feature_gallery_core APPEND PROPERTY INTERFACE_LINK_DEPENDS ${library})
else()
    target_sources(imlui_feature_gallery_core PRIVATE platform/folders.cpp)
    if(WIN32)
        target_link_libraries(imlui_feature_gallery_core PRIVATE shell32 ole32) # the user's known folders
    endif()
endif()

# An imlui app's target, for the desktop and for Android from the same CMakeLists.txt (imlui_add_app), and its APK.
# imlui's CMakeLists.txt includes this file, and so does the installed package's imluiConfig.cmake. See
# docs/getting-started.md, "Your first Android app".
#
#   imlui_add_app(<target> <source>...
#                 [PACKAGE <id>] [LABEL <text>] [ICON <png>] [NOTIFICATION_ICON <png or xml>]
#                 [VERSION_CODE <n>] [VERSION_NAME <text>] [MIN_SDK <api>] [TARGET_SDK <api>]
#                 [ACTIVITY <class>] [JAVA_SOURCES <file>...] [RES_DIR <dir>] [MANIFEST <file>]
#                 SKINS <skin>... [FEATURES <feature>...] [PERMISSIONS <name>...] [ICONS <pack>...] [PWA]
#                 [BACKGROUND <#rrggbb>]
#                 [KEYSTORE <file>] [KEY_ALIAS <alias>] [KEYSTORE_PASS <spec>] [KEY_PASS <spec>])
#
#     Creates <target> from <source>... and links imlui::imlui, the skins SKINS names, the icon packs of those skins
#     and of ICONS, and the features FEATURES names (below): an executable
#     on the desktop; on Android (the toolchain file cmake/toolchains/android-clang.cmake) a shared library named `main`
#     (libmain.so, which ImluiActivity loads and whose `main` it calls), exporting only `main` and SDL's JNI_OnLoad
#     (android/libmain.map), plus the target <target>_apk, which packages it into
#     <runtime output dir>/<target>-<ABI>.apk (the runtime output dir: CMAKE_RUNTIME_OUTPUT_DIRECTORY, else the current
#     binary dir): SDL's Java side (vendored with SDL, external/SDL/android-project), ImluiActivity (android/java), the
#     Java sides of the features it links (imlui_feature_android) and JAVA_SOURCES through javac and d8, a manifest and resources through aapt2, libmain.so stripped, stored
#     uncompressed and 16 KB-aligned (zipalign -P 16), signed with apksigner. Not built by `all`: `cmake --build <dir>
#     --target <target>_apk` (<target>_run also installs and starts it, below). With IMLUI_ANDROID_ABI_BUILDS (below)
#     also <target>_multi_apk, the same APK with several ABIs: <runtime output dir>/<target>.apk. Everything else
#     (warnings, imlui_add_resources) the app adds as for any target. In a packed build (IMLUI_PACK_RESOURCES=ON) the
#     .pak archives of <target>, of the library and of the skins, packs and features it chose (their IMLUI_PAKS,
#     ImluiResources.cmake) go
#     into the APK's assets/, stored uncompressed, where defaultConfig() mounts them in place (imlui_add_resources may
#     come after this call).
#     In a web build (cmake/toolchains/emscripten.cmake) <target> is the folder to publish, with LABEL as the page's
#     title and ICON as its icon, and <target>_run opens it in the browser (cmake/ImluiWeb.cmake).
#       PWA           only for a web build: the app can be installed (its own icon and window) and starts without a
#                     network. Needs a square ICON of 192 x 192 or more
#       BACKGROUND    only for a web build: the color shown until the app draws, the page's and an installed app's
#                     start screen's: the theme's background, #rrggbb (default: the browser's)
#       SKINS         required, on every platform: the skins the app registers, with their code, their files and their
#                     icon packs (imlui_set_skins, cmake/ImluiSkins.cmake): names declared with imlui_add_skin
#                     (`material`, `fluent`, the app's own), the first being the app's default design (a theme with
#                     no `design`). `SKINS fluent` registers Fluent alone. Without it, the cache variable IMLUI_SKINS
#                     (default empty); no skin at all is a configure error, and so is `none` (imlui_set_skins' choice
#                     for a program that draws no UI: an app draws). In a packed Android build the chosen skins'
#                     archives go into the APK's assets with the library's
#       FEATURES      on every platform: the optional features the app uses (imlui_set_features,
#                     cmake/ImluiFeatures.cmake): names declared with imlui_feature (imlui's `notifications`, an app's
#                     own), with what they depend on. Without it the app links the core alone: a feature's Lua functions
#                     then raise an error that names the feature (docs/lua-api.md, "Optional features")
#       AUDIO_FORMATS on every platform, with FEATURES audio: the audio formats the app decodes, of wav, ogg, mp3 and
#                     flac (imlui_set_audio_formats, cmake/ImluiFeatures.cmake); the others' decoders aren't linked,
#                     and a file of theirs is an error naming this line. Default: all four
#       OWN_NAMES     on every platform: the Lua names the app makes its own in C++ that are also an optional
#                     feature's (imlui_set_own_names, cmake/ImluiFeatures.cmake): `OWN_NAMES audio` for an app's own
#                     `audio` singleton without FEATURES audio. The build's check of its scripts then doesn't take
#                     them for the feature's; a name of a feature it links is an error
#       ICONS         on every platform: the icon packs the app links besides those of its skins (imlui_set_skins'
#                     ICONS): `all` or names (`material`). `SKINS fluent ICONS material` adds Material Icons, for app
#                     icons named the Material way. Default: the cache variable IMLUI_ICONS (default: none)
#     The options other than these, LABEL, ICON and PERMISSIONS only matter on Android, and all are checked everywhere:
#       PACKAGE       the application id, e.g. org.example.app (required on Android)
#       LABEL         the name under the launcher icon (default: <target>); a string resource, imlui_app_label,
#                     which RES_DIR may translate (values-fr/strings.xml)
#       ICON          the app's icon, a PNG (default: imlui's): on Android the launcher icon
#                     (mipmap-xxxhdpi/ic_launcher.png), on Windows the executable's icon (Explorer, a pinned task bar
#                     button), the PNG wrapped into an .ico as it is (imlui_rc --png-ico; 256 x 256 is the largest size
#                     an .ico states; imlui_set_app_icon after this call replaces it, e.g. by a multi-size .ico). The
#                     window's own icon is the root's `icon` prop, at run time, as for any app; macOS and Linux keep
#                     an app's icon outside the executable
#       NOTIFICATION_ICON  the notifications' small icon (the status bar's), white on transparent (Android draws it
#                     from the alpha alone): a vector drawable (.xml, any density) or a PNG (.png, xxxhdpi: 96 x 96).
#                     Default: imlui's, android/res/drawable/imlui_notification.xml. The drawable imlui_notification
#                     (ImluiActivity.NOTIFICATION_ICON)
#       VERSION_CODE  default 1; VERSION_NAME default 1.0
#       MIN_SDK       default: the toolchain's ANDROID_PLATFORM (29), which libmain.so is built for; not lower
#       TARGET_SDK    default: the newest platform installed in the SDK, whose android.jar the Java is compiled with
#       ACTIVITY      the activity's class (default: org.imlui.ImluiActivity): a subclass of it, from JAVA_SOURCES;
#                     `.Name` means <PACKAGE>.Name
#       JAVA_SOURCES  the app's own .java files
#       RES_DIR       the app's own Android resources (res/ layout), over imlui's: a file of the same name and
#                     configuration replaces imlui's (the theme ImluiTheme, the icon, the label)
#       MANIFEST      the app's AndroidManifest.xml instead of imlui's (android/AndroidManifest.xml.in), configured
#                     the same way (@IMLUI_APK_PACKAGE@, @IMLUI_APK_ACTIVITY@, @IMLUI_APK_PERMISSIONS@)
#       PERMISSIONS   the permissions the app may ask for at run time (the Lua side's permission(),
#                     requestPermission()): camera microphone location photos contacts bluetooth internet, a
#                     feature's own (imlui_feature_permission: notifications, with FEATURES notifications), or a
#                     permission's full name (android.permission.VIBRATE), passed through. On Android
#                     their <uses-permission> and <uses-feature android:required="false"> lines, each once, at
#                     @IMLUI_APK_PERMISSIONS@ in the manifest (a MANIFEST without it is an error). On every platform a
#                     generated source of <target> (imlui_app/<target>/imlui_permissions.cpp in the current binary dir)
#                     calls imlui::declarePermissions with the names as written (each once), before main
#       KEYSTORE      the keystore to sign with (default: the debug keystore ~/.android/debug.keystore, created with
#                     keytool on first use, password `android`, alias androiddebugkey: for sideloading, not a store)
#       KEY_ALIAS, KEYSTORE_PASS, KEY_PASS  for KEYSTORE: the key's alias (default: its only key), and the passwords in
#                     apksigner's forms: pass:<text>, env:<variable>, file:<file> (default: apksigner asks)
#
# The tools come from the Android SDK and a JDK (17 or later), found at configure time:
#   ANDROID_HOME               the SDK: build-tools and platforms/android-<TARGET_SDK>/android.jar. -D, else the
#                              environment's ANDROID_HOME or ANDROID_SDK_ROOT, else <IMLUI_ANDROID_ROOT>/sdk (the
#                              toolchain file caches IMLUI_ANDROID_ROOT; build-toolchain.sh SDK=1 installs it), else
#                              Android Studio's: %LOCALAPPDATA%/Android/Sdk, ~/Library/Android/sdk, ~/Android/Sdk
#   IMLUI_ANDROID_BUILD_TOOLS  the build-tools version (default: the newest installed)
#   JAVA_HOME                  the JDK: javac, jar, keytool, and the java that d8 and apksigner run. -D, else the
#                              environment's, else <IMLUI_ANDROID_ROOT>/jdk, else javac on PATH, else Android Studio's
#                              bundled JBR (Windows %ProgramFiles%/Android/Android Studio/jbr, macOS
#                              /Applications/Android Studio.app/Contents/jbr/Contents/Home, Linux
#                              /opt/android-studio/jbr or ~/android-studio/jbr)
# Both cached, so a re-configure needs no environment. When one is missing, <target>_apk fails and says what is
# missing; libmain.so still builds.
#
# One APK, several ABIs: IMLUI_ANDROID_ABI_BUILDS (-D or a preset's cacheVariables) lists the build folders of the same
# app for other ABIs (relative: to this build's folder), each configured (cmake --preset) for the same ANDROID_PLATFORM.
# It adds <target>_multi_apk, which builds <target> in each of them (cmake --build, after this build's library) and
# packages every libmain.so, one lib/<ABI>/libmain.so each, into <runtime output dir>/<target>.apk, as Gradle's APKs
# hold several ABIs. <target>_apk is unchanged.
#
# On a device or the emulator, with adb (ANDROID_HOME's platform-tools/adb, else adb on PATH, found at configure time;
# without it these targets fail and say so):
#   <target>_run          builds <target>_apk, installs it (adb install -r), stops the app (am force-stop) and starts
#                         ACTIVITY (am start -W), so every run starts the new build afresh; fails when there is no
#                         device or the app doesn't run after the start. With <target>_multi_apk also
#                         <target>_multi_run, the same with that APK
#   <target>_logcat       streams the app's log: its process's lines (logcat --pid, from its start) while it runs, else
#                         the lines tagged imlui, SDL, AndroidRuntime and DEBUG (a native crash's backtrace); Ctrl+C
#                         stops it
#   IMLUI_ANDROID_SERIAL  the device both use (adb -s), for when there are several; empty: the environment's
#                         ANDROID_SERIAL at build time (adb reads it), else the only one
include_guard(GLOBAL)

# imlui's Android files: next to this file in an installed package (ImluiInstall.cmake), else imlui's source tree.
if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/android/libmain.map")
    set_property(GLOBAL PROPERTY IMLUI_ANDROID_DIR ${CMAKE_CURRENT_LIST_DIR}/android)
    set_property(GLOBAL PROPERTY IMLUI_ANDROID_SDL_JAVA_DIR ${CMAKE_CURRENT_LIST_DIR}/android/sdl-java)
    set_property(GLOBAL PROPERTY IMLUI_ANDROID_ICON ${CMAKE_CURRENT_LIST_DIR}/android/ic_launcher.png)
else()
    cmake_path(GET CMAKE_CURRENT_LIST_DIR PARENT_PATH _imlui_root)
    set_property(GLOBAL PROPERTY IMLUI_ANDROID_DIR ${_imlui_root}/android)
    set_property(GLOBAL PROPERTY IMLUI_ANDROID_SDL_JAVA_DIR
                 ${_imlui_root}/external/SDL/android-project/app/src/main/java)
    set_property(GLOBAL PROPERTY IMLUI_ANDROID_ICON ${_imlui_root}/src/resources/icon/icon.png)
    unset(_imlui_root)
endif()
set_property(GLOBAL PROPERTY IMLUI_ANDROID_APK_SCRIPT ${CMAKE_CURRENT_LIST_DIR}/ImluiAndroidApk.cmake)

function(imlui_add_app target)
    set(one_value PACKAGE LABEL ICON NOTIFICATION_ICON VERSION_CODE VERSION_NAME MIN_SDK TARGET_SDK ACTIVITY RES_DIR
                  MANIFEST KEYSTORE KEY_ALIAS KEYSTORE_PASS KEY_PASS BACKGROUND)
    cmake_parse_arguments(PARSE_ARGV 1 arg "PWA" "${one_value}"
                          "JAVA_SOURCES;PERMISSIONS;SKINS;ICONS;FEATURES;AUDIO_FORMATS;OWN_NAMES")
    set(caller "imlui_add_app(${target})")
    set(sources ${arg_UNPARSED_ARGUMENTS})
    if(NOT sources)
        message(FATAL_ERROR "${caller}: no source files")
    endif()
    if(DEFINED arg_PACKAGE AND NOT arg_PACKAGE MATCHES "^[A-Za-z][A-Za-z0-9_]*(\\.[A-Za-z][A-Za-z0-9_]*)+$")
        message(FATAL_ERROR "${caller}: PACKAGE '${arg_PACKAGE}' isn't an application id (e.g. org.example.app)")
    endif()
    string(REPEAT "[0-9A-Fa-f]" 6 rrggbb)
    if(DEFINED arg_BACKGROUND AND NOT arg_BACKGROUND MATCHES "^#${rrggbb}$")
        message(FATAL_ERROR "${caller}: BACKGROUND '${arg_BACKGROUND}' isn't a color as \"#rrggbb\"")
    endif()
    foreach(number VERSION_CODE MIN_SDK TARGET_SDK)
        if(DEFINED arg_${number} AND NOT arg_${number} MATCHES "^[1-9][0-9]*$")
            message(FATAL_ERROR "${caller}: ${number} '${arg_${number}}' isn't a positive number")
        endif()
    endforeach()
    foreach(path ICON NOTIFICATION_ICON RES_DIR MANIFEST KEYSTORE)
        if(DEFINED arg_${path})
            cmake_path(ABSOLUTE_PATH arg_${path} BASE_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} NORMALIZE)
            if(NOT EXISTS "${arg_${path}}" AND NOT path STREQUAL "KEYSTORE")
                message(FATAL_ERROR "${caller}: ${path} '${arg_${path}}' doesn't exist")
            endif()
        endif()
    endforeach()
    if(DEFINED arg_NOTIFICATION_ICON AND NOT arg_NOTIFICATION_ICON MATCHES "\\.(png|xml)$")
        message(FATAL_ERROR "${caller}: NOTIFICATION_ICON '${arg_NOTIFICATION_ICON}' isn't a .png or a .xml (a vector "
                            "drawable)")
    endif()
    set(java_sources "")
    foreach(file IN LISTS arg_JAVA_SOURCES)
        cmake_path(ABSOLUTE_PATH file BASE_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} NORMALIZE)
        list(APPEND java_sources ${file})
    endforeach()
    # SKINS: given, else the build's IMLUI_SKINS; none at all is an error. Checked now.
    if(arg_SKINS)
        set(skins "${arg_SKINS}")
    else()
        set(skins "${IMLUI_SKINS}")
    endif()
    _imlui_resolve_skins(skins "${caller}" ${target} "${skins}")
    # ICONS: given (`ICONS ""` and `ICONS` alone mean none besides the skins'), else the build's IMLUI_ICONS. Checked
    # now.
    if(DEFINED arg_ICONS OR "ICONS" IN_LIST arg_KEYWORDS_MISSING_VALUES)
        set(icons "${arg_ICONS}")
    else()
        set(icons "${IMLUI_ICONS}")
    endif()
    _imlui_resolve_icons(icon_names "${caller}" "${skins}" "${icons}")
    # FEATURES: none means the core alone. Checked now.
    _imlui_resolve_features(features "${caller}" "${arg_FEATURES}")
    # AUDIO_FORMATS: with the audio feature only. Checked now.
    if(DEFINED arg_AUDIO_FORMATS OR "AUDIO_FORMATS" IN_LIST arg_KEYWORDS_MISSING_VALUES)
        if(NOT "audio" IN_LIST features)
            message(FATAL_ERROR "${caller}: AUDIO_FORMATS without the audio feature: add audio to its FEATURES")
        endif()
        _imlui_check_audio_formats("${caller}" "${arg_AUDIO_FORMATS}")
    endif()
    # PERMISSIONS: the names as written, each once, and their manifest lines, each once (a feature's name needs the
    # feature).
    set(permissions ${arg_PERMISSIONS})
    list(REMOVE_DUPLICATES permissions)
    set(permission_lines "")
    foreach(name IN LISTS permissions)
        _imlui_app_permission_lines(lines "${caller}" "${name}" "${features}")
        list(APPEND permission_lines ${lines})
    endforeach()
    list(REMOVE_DUPLICATES permission_lines)

    if(NOT ANDROID)
        add_executable(${target} ${sources})
        target_link_libraries(${target} PRIVATE imlui::imlui)
        if(arg_AUDIO_FORMATS)
            set_target_properties(${target} PROPERTIES IMLUI_AUDIO_FORMATS "${arg_AUDIO_FORMATS}")
        endif()
        imlui_set_features(${target} ${features})
        imlui_set_skins(${target} ${skins} ICONS ${icons})
        if(arg_OWN_NAMES)
            imlui_set_own_names(${target} ${arg_OWN_NAMES})
        endif()
        _imlui_app_declare_permissions(${target} "${permissions}")
        if(EMSCRIPTEN)
            set(title ${target})
            if(DEFINED arg_LABEL)
                set(title "${arg_LABEL}")
            endif()
            get_property(icon GLOBAL PROPERTY IMLUI_ANDROID_ICON)
            if(DEFINED arg_ICON)
                set(icon ${arg_ICON})
            endif()
            # ImluiWeb.cmake isn't installed (its header says why): say so rather than fail on an unknown command.
            if(NOT COMMAND _imlui_setup_web_app)
                message(FATAL_ERROR "imlui_add_app(${target}): a web build takes imlui as source (add_subdirectory or "
                                    "FetchContent), not an installed package (find_package): the web build steps "
                                    "aren't installed. See docs/getting-started.md, \"Web (experimental)\".")
            endif()
            _imlui_setup_web_app(${target} "${title}" ${icon} ${arg_PWA} "${arg_BACKGROUND}")
        elseif(WIN32)
            # The executable's icon (ImluiResources.cmake): ICON wrapped into an .ico as it is (imlui_rc --png-ico, no
            # pixel converted), else imlui's; an imlui_set_app_icon after this call replaces it.
            if(DEFINED arg_ICON)
                set(ico ${CMAKE_CURRENT_BINARY_DIR}/imlui_resources/${target}/app_icon.ico)
                add_custom_command(OUTPUT ${ico}
                    COMMAND imlui::imlui_rc --png-ico ${arg_ICON} ${ico}
                    DEPENDS imlui::imlui_rc ${arg_ICON}
                    COMMENT "Making ${target}'s icon from ${arg_ICON}"
                    VERBATIM)
                # A source of the target, so the icon is made before the .rc that includes it is compiled.
                target_sources(${target} PRIVATE ${ico})
                set_target_properties(${target} PROPERTIES IMLUI_APP_ICON ${ico})
            endif()
            _imlui_app_icon(${target})
        endif()
        return()
    endif()

    if(NOT arg_PACKAGE)
        message(FATAL_ERROR "${caller}: PACKAGE (the application id, e.g. org.example.app) is required on Android")
    endif()
    get_property(android_dir GLOBAL PROPERTY IMLUI_ANDROID_DIR)
    get_property(sdl_java_dir GLOBAL PROPERTY IMLUI_ANDROID_SDL_JAVA_DIR)

    # SDLActivity loads libmain.so and calls its `main` (ImluiActivity.getMainFunction()). The version script keeps
    # `main` and SDL's JNI_OnLoad in its dynamic symbols, nothing else.
    add_library(${target} SHARED ${sources})
    target_link_libraries(${target} PRIVATE imlui::imlui)
    if(arg_AUDIO_FORMATS)
        set_target_properties(${target} PROPERTIES IMLUI_AUDIO_FORMATS "${arg_AUDIO_FORMATS}")
    endif()
    imlui_set_features(${target} ${features})
    imlui_set_skins(${target} ${skins} ICONS ${icons})
    if(arg_OWN_NAMES)
        imlui_set_own_names(${target} ${arg_OWN_NAMES})
    endif()
    set_target_properties(${target} PROPERTIES OUTPUT_NAME main LINK_DEPENDS ${android_dir}/libmain.map)
    target_link_options(${target} PRIVATE "LINKER:--version-script=${android_dir}/libmain.map")
    _imlui_app_declare_permissions(${target} "${permissions}")

    # ------------------------------------------------------------------ the tools
    set(errors "")
    _imlui_android_find_tools()
    set(sdk ${ANDROID_HOME})
    set(exe ${CMAKE_HOST_EXECUTABLE_SUFFIX})
    if(CMAKE_HOST_WIN32)
        set(bat .bat)
    else()
        set(bat "")
    endif()
    set(build_tools "")
    set(android_jar "")
    set(target_sdk "")
    if(NOT sdk OR NOT IS_DIRECTORY "${sdk}")
        list(APPEND errors "no Android SDK: set ANDROID_HOME (environment or -D) to it")
    else()
        if(NOT IMLUI_ANDROID_BUILD_TOOLS)
            _imlui_android_newest(newest ${sdk}/build-tools "^[0-9]+(\\.[0-9]+)*$" "")
            set(IMLUI_ANDROID_BUILD_TOOLS "${newest}" CACHE STRING "The Android SDK build-tools version (newest)")
        endif()
        set(build_tools ${sdk}/build-tools/${IMLUI_ANDROID_BUILD_TOOLS})
        if(NOT IMLUI_ANDROID_BUILD_TOOLS OR NOT IS_DIRECTORY "${build_tools}")
            list(APPEND errors "no build-tools '${IMLUI_ANDROID_BUILD_TOOLS}' in ${sdk} "
                               "(sdkmanager \"build-tools;<version>\", or set IMLUI_ANDROID_BUILD_TOOLS)")
        else()
            foreach(tool aapt2${exe} d8${bat} zipalign${exe} apksigner${bat})
                if(NOT EXISTS "${build_tools}/${tool}")
                    list(APPEND errors "no ${tool} in ${build_tools}")
                endif()
            endforeach()
        endif()
        set(target_sdk ${arg_TARGET_SDK})
        if(NOT target_sdk)
            _imlui_android_newest(target_sdk ${sdk}/platforms "^android-[0-9]+$" "android-")
        endif()
        set(android_jar ${sdk}/platforms/android-${target_sdk}/android.jar)
        if(NOT target_sdk OR NOT EXISTS "${android_jar}")
            list(APPEND errors "no platform android-${target_sdk} in ${sdk} (sdkmanager \"platforms;android-<api>\")")
        endif()
    endif()
    foreach(tool javac jar keytool)
        if(JAVA_HOME AND EXISTS "${JAVA_HOME}/bin/${tool}${exe}")
            set(${tool} ${JAVA_HOME}/bin/${tool}${exe})
        else()
            string(TOUPPER ${tool} cache_name)
            find_program(IMLUI_ANDROID_${cache_name} ${tool} NO_CMAKE_FIND_ROOT_PATH)
            set(${tool} ${IMLUI_ANDROID_${cache_name}})
            if(NOT ${tool})
                list(APPEND errors "no ${tool}: set JAVA_HOME (environment or -D) to a JDK 17 or later")
            endif()
        endif()
    endforeach()
    # The NDK's llvm-strip (the toolchain file caches ANDROID_NDK), else CMake's strip.
    if(CMAKE_HOST_WIN32)
        set(ndk_host windows-x86_64)
    elseif(CMAKE_HOST_APPLE)
        set(ndk_host darwin-x86_64)
    else()
        set(ndk_host linux-x86_64)
    endif()
    set(strip ${ANDROID_NDK}/toolchains/llvm/prebuilt/${ndk_host}/bin/llvm-strip${exe})
    if(NOT ANDROID_NDK OR NOT EXISTS "${strip}")
        set(strip ${CMAKE_STRIP})
    endif()

    set(min_sdk ${ANDROID_NATIVE_API_LEVEL})
    if(NOT min_sdk)
        set(min_sdk 29)
    endif()
    if(arg_MIN_SDK)
        if(arg_MIN_SDK LESS min_sdk)
            message(FATAL_ERROR "${caller}: MIN_SDK ${arg_MIN_SDK} is below the API level libmain.so is built for "
                                "(${min_sdk}, ANDROID_PLATFORM)")
        endif()
        set(min_sdk ${arg_MIN_SDK})
    endif()

    # ------------------------------------------------------------------ the manifest and resources (configure time)
    set(work ${CMAKE_CURRENT_BINARY_DIR}/imlui_android/${target})
    set(IMLUI_APK_PACKAGE ${arg_PACKAGE})
    set(IMLUI_APK_ACTIVITY org.imlui.ImluiActivity)
    if(arg_ACTIVITY)
        set(IMLUI_APK_ACTIVITY ${arg_ACTIVITY})
    endif()
    set(manifest_in ${android_dir}/AndroidManifest.xml.in)
    if(arg_MANIFEST)
        set(manifest_in ${arg_MANIFEST})
        if(permissions)
            file(READ ${manifest_in} text)
            string(FIND "${text}" "@IMLUI_APK_PERMISSIONS@" at)
            if(at EQUAL -1)
                message(FATAL_ERROR "${caller}: MANIFEST '${manifest_in}' has no @IMLUI_APK_PERMISSIONS@, where "
                                    "PERMISSIONS puts its <uses-permission> lines: add it on a line of its own "
                                    "inside <manifest>, before <application>")
            endif()
        endif()
    endif()
    # A line each, indented as in imlui's template, whose placeholder is on a line of its own (empty without any).
    set(IMLUI_APK_PERMISSIONS "")
    foreach(line IN LISTS permission_lines)
        string(APPEND IMLUI_APK_PERMISSIONS "    ${line}\n")
    endforeach()
    configure_file(${manifest_in} ${work}/AndroidManifest.xml @ONLY)
    set(label ${target})
    if(DEFINED arg_LABEL)
        set(label "${arg_LABEL}")
    endif()
    # Android resource strings: XML escapes, and \ ' " @ ? escaped for aapt2.
    string(REPLACE "&" "&amp;" label "${label}")
    string(REPLACE "<" "&lt;" label "${label}")
    string(REPLACE ">" "&gt;" label "${label}")
    string(REGEX REPLACE "([\\\\'\"])" "\\\\\\1" label "${label}")
    string(REGEX REPLACE "^([@?])" "\\\\\\1" label "${label}")
    set(strings "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n<!-- Generated by imlui_add_app(${target}) -->\n")
    string(APPEND strings "<resources>\n    <string name=\"imlui_app_label\">${label}</string>\n</resources>\n")
    file(CONFIGURE OUTPUT ${work}/res/values/imlui_app.xml CONTENT "${strings}" @ONLY)
    configure_file(${android_dir}/res/values/styles.xml ${work}/res/values/styles.xml COPYONLY)
    configure_file(${android_dir}/res/values-v30/styles.xml ${work}/res/values-v30/styles.xml COPYONLY)
    get_property(icon GLOBAL PROPERTY IMLUI_ANDROID_ICON)
    if(arg_ICON)
        set(icon ${arg_ICON})
    endif()
    configure_file(${icon} ${work}/res/mipmap-xxxhdpi/ic_launcher.png COPYONLY)
    # The notifications' small icon, the drawable imlui_notification: one file of that name, a vector drawable for every
    # density or a PNG at xxxhdpi (as the launcher icon), the other kind's left from an earlier configure removed.
    set(notification_icon ${android_dir}/res/drawable/imlui_notification.xml)
    if(arg_NOTIFICATION_ICON)
        set(notification_icon ${arg_NOTIFICATION_ICON})
    endif()
    set(notification_xml ${work}/res/drawable/imlui_notification.xml)
    set(notification_png ${work}/res/drawable-xxxhdpi/imlui_notification.png)
    if(notification_icon MATCHES "\\.png$")
        set(notification_res ${notification_png})
        file(REMOVE ${notification_xml})
    else()
        set(notification_res ${notification_xml})
        file(REMOVE ${notification_png})
    endif()
    configure_file(${notification_icon} ${notification_res} COPYONLY)
    set(res_files ${work}/res/values/imlui_app.xml ${work}/res/values/styles.xml ${work}/res/values-v30/styles.xml
                  ${work}/res/mipmap-xxxhdpi/ic_launcher.png ${notification_res})
    if(arg_RES_DIR)
        file(GLOB_RECURSE app_res CONFIGURE_DEPENDS ${arg_RES_DIR}/*)
        list(APPEND res_files ${app_res})
    endif()

    # ------------------------------------------------------------------ the APK (build time)
    get_property(script GLOBAL PROPERTY IMLUI_ANDROID_APK_SCRIPT)
    set(out_dir ${CMAKE_RUNTIME_OUTPUT_DIRECTORY})
    if(NOT out_dir)
        set(out_dir ${CMAKE_CURRENT_BINARY_DIR})
    endif()
    set(apk ${out_dir}/${target}-${ANDROID_ABI}.apk)
    if(errors)
        list(JOIN errors "\n  " text)
        message(WARNING "${caller}: ${target}_apk can't build an APK:\n  ${text}")
        list(JOIN errors "; " text)
        set(apk_targets ${target}_apk)
        if(IMLUI_ANDROID_ABI_BUILDS)
            list(APPEND apk_targets ${target}_multi_apk)
        endif()
        foreach(apk_target IN LISTS apk_targets)
            add_custom_target(${apk_target}
                COMMAND ${CMAKE_COMMAND} -E echo "${caller}: can't build the APK: ${text}"
                COMMAND ${CMAKE_COMMAND} -E false
                VERBATIM)
        endforeach()
        _imlui_android_device_targets(${target} ${arg_PACKAGE} ${IMLUI_APK_ACTIVITY} ${apk} ${out_dir}/${target}.apk)
        return()
    endif()

    file(GLOB_RECURSE sdl_java CONFIGURE_DEPENDS ${sdl_java_dir}/*.java)
    # imlui's: ImluiActivity, and ImluiTextEdit, its subclass of SDL's text editor view (in SDL's package, whose
    # constructor it needs).
    file(GLOB_RECURSE imlui_java CONFIGURE_DEPENDS ${android_dir}/java/*.java)
    # The features' Java sides (imlui_feature_android), and ImluiFeatures, the generated class that lists them for
    # ImluiActivity (cmake/ImluiFeatures.cmake).
    _imlui_feature_android_sources(feature_java features_class ${work} "${features}")
    set(all_java ${sdl_java} ${imlui_java} ${feature_java} ${features_class} ${java_sources})
    list(TRANSFORM all_java REPLACE "^(.*)$" "\"\\1\"" OUTPUT_VARIABLE quoted)
    list(JOIN quoted "\n" quoted)
    file(CONFIGURE OUTPUT ${work}/java_sources.txt CONTENT "${quoted}\n" @ONLY)
    # The .pak archives for assets/ (packed builds): the app's, the library's and those of the skins, icon packs and
    # features it chose, read at generate time, so imlui_add_resources may come after this call.
    set(paks "$<TARGET_PROPERTY:${target},IMLUI_PAKS>")
    get_target_property(skin_targets ${target} _IMLUI_SKIN_TARGETS)
    get_target_property(icon_targets ${target} _IMLUI_ICON_TARGETS)
    get_target_property(feature_targets ${target} _IMLUI_FEATURE_TARGETS)
    foreach(library imlui::imlui ${skin_targets} ${icon_targets} ${feature_targets})
        if(NOT TARGET ${library})
            continue()
        endif()
        # imlui's own build; an install embeds its files (and its skins' and packs')
        get_target_property(aliased ${library} ALIASED_TARGET)
        if(aliased)
            set(library ${aliased})
        endif()
        get_target_property(imported ${library} IMPORTED)
        if(NOT imported)
            list(APPEND paks "$<TARGET_PROPERTY:${library},IMLUI_PAKS>")
        endif()
    endforeach()
    set(paks "$<REMOVE_DUPLICATES:${paks}>")
    file(GENERATE OUTPUT ${work}/assets.txt CONTENT "$<JOIN:${paks},\n>")
    set(common -DJAVA_HOME=${JAVA_HOME} -DWORK=${work} -DANDROID_JAR=${android_jar} -DBUILD_TOOLS=${build_tools}
               -DJAR=${jar} -P ${script})
    add_custom_command(OUTPUT ${work}/dex/classes.dex
        COMMAND ${CMAKE_COMMAND} -DSTEP=dex -DJAVAC=${javac} -DMIN_SDK=${min_sdk} ${common}
        DEPENDS ${all_java} ${work}/java_sources.txt ${script}
        COMMENT "Compiling ${target}'s Java to classes.dex (javac, d8)"
        VERBATIM)
    set(package -DSTEP=package -DLIB=$<TARGET_FILE:${target}> -DABI=${ANDROID_ABI}
                -DSTRIP=${strip} -DMANIFEST=${work}/AndroidManifest.xml -DAPP_RES=${arg_RES_DIR}
                -DMIN_SDK=${min_sdk} -DTARGET_SDK=${target_sdk} -DVERSION_CODE=${arg_VERSION_CODE}
                -DVERSION_NAME=${arg_VERSION_NAME} -DKEYTOOL=${keytool} -DKEYSTORE=${arg_KEYSTORE}
                -DKEY_ALIAS=${arg_KEY_ALIAS} -DKEYSTORE_PASS=${arg_KEYSTORE_PASS} -DKEY_PASS=${arg_KEY_PASS}
                -DASSETS=${work}/assets.txt)
    # paks stays out of the list, quoted where it's used: the generator expression holds a `;` an unquoted
    # expansion would split.
    set(package_depends ${target} ${work}/dex/classes.dex ${work}/AndroidManifest.xml ${res_files} ${script}
                        ${work}/assets.txt)
    add_custom_command(OUTPUT ${apk}
        COMMAND ${CMAKE_COMMAND} ${package} -DAPK=${apk} ${common}
        DEPENDS ${package_depends} "${paks}"
        COMMENT "Packaging ${apk} (aapt2, zipalign, apksigner)"
        VERBATIM)
    add_custom_target(${target}_apk DEPENDS ${apk})

    # ------------------------------------------------------------------ one APK, several ABIs
    # IMLUI_ANDROID_ABI_BUILDS: the build folders of the same app for other ABIs. <target>_multi_apk builds <target>
    # in each (cmake --build), then packages their libmain.so with this build's into <target>.apk. The abis step
    # rewrites abis.txt (each ABI, library and MD5) only when one changed, so the APK is packaged again only then.
    if(IMLUI_ANDROID_ABI_BUILDS)
        set(builds "")
        foreach(dir IN LISTS IMLUI_ANDROID_ABI_BUILDS)
            cmake_path(ABSOLUTE_PATH dir BASE_DIRECTORY ${CMAKE_BINARY_DIR} NORMALIZE)
            string(REGEX REPLACE "(.)/$" "\\1" dir "${dir}")
            cmake_path(COMPARE "${dir}" EQUAL "${CMAKE_BINARY_DIR}" self)
            if(self)
                message(FATAL_ERROR "${caller}: IMLUI_ANDROID_ABI_BUILDS names this build (${dir}): list the other "
                                    "ABIs' build folders")
            endif()
            list(APPEND builds ${dir})
        endforeach()
        # A list can't go through a custom command's arguments as one: `|` separates the folders.
        list(JOIN builds "|" builds)
        set(abis ${work}/abis.txt)
        set(multi_apk ${out_dir}/${target}.apk)
        add_custom_target(${target}_abis
            COMMAND ${CMAKE_COMMAND} -DSTEP=abis -DTARGET=${target} -DLIB=$<TARGET_FILE:${target}>
                    -DBINARY_DIR=${CMAKE_BINARY_DIR} -DBUILDS=${builds} -DOUT=${abis} -P ${script}
            BYPRODUCTS ${abis}
            COMMENT "Building ${target} for the other ABIs (IMLUI_ANDROID_ABI_BUILDS)"
            USES_TERMINAL
            VERBATIM)
        # After this build's own library: the first build of each also builds the resource tools, which builds
        # sharing IMLUI_HOST_TOOLS_BUILD_DIR mustn't do at once.
        add_dependencies(${target}_abis ${target})
        add_custom_command(OUTPUT ${multi_apk}
            COMMAND ${CMAKE_COMMAND} ${package} -DSTAGE=${work}/multi_apk -DABI_LIBS=${abis} -DAPK=${multi_apk}
                    ${common}
            DEPENDS ${package_depends} "${paks}" ${abis}
            COMMENT "Packaging ${multi_apk} (several ABIs)"
            VERBATIM)
        add_custom_target(${target}_multi_apk DEPENDS ${multi_apk})
    endif()
    _imlui_android_device_targets(${target} ${arg_PACKAGE} ${IMLUI_APK_ACTIVITY} ${apk} ${out_dir}/${target}.apk)
endfunction()

# <target>_run (after <target>_apk), <target>_multi_run (after <target>_multi_apk, when there is one) and
# <target>_logcat: the cmake -P steps run and logcat (ImluiAndroidApk.cmake) with adb, the SDK's
# (platform-tools/adb), else adb on PATH. Without adb they fail and say so.
function(_imlui_android_device_targets target package activity apk multi_apk)
    set(caller "imlui_add_app(${target})")
    set(adb "")
    if(ANDROID_HOME AND EXISTS "${ANDROID_HOME}/platform-tools/adb${CMAKE_HOST_EXECUTABLE_SUFFIX}")
        set(adb ${ANDROID_HOME}/platform-tools/adb${CMAKE_HOST_EXECUTABLE_SUFFIX})
    else()
        find_program(IMLUI_ANDROID_ADB adb NO_CMAKE_FIND_ROOT_PATH)
        if(IMLUI_ANDROID_ADB)
            set(adb ${IMLUI_ANDROID_ADB})
        endif()
    endif()
    set(IMLUI_ANDROID_SERIAL "" CACHE STRING
        "The device of the _run and _logcat targets (adb -s); empty: ANDROID_SERIAL (environment), else the only one")
    # `.Name`: in PACKAGE, as the manifest reads it.
    if(activity MATCHES "^\\.")
        set(activity ${package}${activity})
    endif()

    set(runs ${target}_run ${apk} ${target}_apk)
    if(TARGET ${target}_multi_apk)
        list(APPEND runs ${target}_multi_run ${multi_apk} ${target}_multi_apk)
    endif()
    if(NOT adb)
        foreach(device_target ${target}_run ${target}_multi_run ${target}_logcat)
            if(device_target STREQUAL "${target}_multi_run" AND NOT TARGET ${target}_multi_apk)
                continue()
            endif()
            add_custom_target(${device_target}
                COMMAND ${CMAKE_COMMAND} -E echo "${caller}: no adb: install the SDK's platform-tools (sdkmanager "
                        "platform-tools) in ANDROID_HOME, or put adb on PATH, and configure again"
                COMMAND ${CMAKE_COMMAND} -E false
                VERBATIM)
        endforeach()
        return()
    endif()

    get_property(script GLOBAL PROPERTY IMLUI_ANDROID_APK_SCRIPT)
    set(common -DADB=${adb} -DSERIAL=${IMLUI_ANDROID_SERIAL} -DPACKAGE=${package} -P ${script})
    while(runs)
        list(POP_FRONT runs run_target run_apk apk_target)
        add_custom_target(${run_target}
            COMMAND ${CMAKE_COMMAND} -DSTEP=run -DAPK=${run_apk} -DACTIVITY=${activity} ${common}
            COMMENT "Installing ${run_apk} and starting ${package}/${activity} (adb)"
            USES_TERMINAL
            VERBATIM)
        add_dependencies(${run_target} ${apk_target})
    endwhile()
    add_custom_target(${target}_logcat
        COMMAND ${CMAKE_COMMAND} -DSTEP=logcat ${common}
        COMMENT "The log of ${package} (adb logcat; Ctrl+C stops)"
        USES_TERMINAL
        VERBATIM)
endfunction()

# The manifest lines (a list) of PERMISSIONS' <name> in <out>: a short name's permissions and, for hardware, a feature
# that isn't required (so the store still shows the app to devices without it); a full name (with a dot) as it is; an
# optional feature's name (imlui_feature_permission), the lines it declared, when <features> has the feature.
# Permissions with a maxSdkVersion are the older ones a newer permission replaced (photos: READ_EXTERNAL_STORAGE before
# Android 13; bluetooth: BLUETOOTH and BLUETOOTH_ADMIN before Android 12).
function(_imlui_app_permission_lines out caller name features)
    set(lines "")
    get_property(feature GLOBAL PROPERTY _IMLUI_PERMISSION_FEATURE_${name})
    if(feature)
        if(NOT feature IN_LIST features)
            message(FATAL_ERROR "${caller}: PERMISSIONS ${name} is the ${feature} feature's: add it to FEATURES "
                                "(FEATURES ${feature})")
        endif()
        get_property(lines GLOBAL PROPERTY _IMLUI_PERMISSION_MANIFEST_${name})
        set(${out} "${lines}" PARENT_SCOPE)
        return()
    endif()
    if(name STREQUAL "camera")
        list(APPEND lines [[<uses-permission android:name="android.permission.CAMERA" />]]
                          [[<uses-feature android:name="android.hardware.camera" android:required="false" />]])
    elseif(name STREQUAL "microphone")
        list(APPEND lines [[<uses-permission android:name="android.permission.RECORD_AUDIO" />]]
                          [[<uses-feature android:name="android.hardware.microphone" android:required="false" />]])
    elseif(name STREQUAL "location")
        list(APPEND lines [[<uses-permission android:name="android.permission.ACCESS_FINE_LOCATION" />]]
                          [[<uses-permission android:name="android.permission.ACCESS_COARSE_LOCATION" />]]
                          [[<uses-feature android:name="android.hardware.location" android:required="false" />]])
    elseif(name STREQUAL "photos")
        list(APPEND lines
            [[<uses-permission android:name="android.permission.READ_MEDIA_IMAGES" />]]
            [[<uses-permission android:name="android.permission.READ_MEDIA_VISUAL_USER_SELECTED" />]]
            [[<uses-permission android:name="android.permission.READ_EXTERNAL_STORAGE" android:maxSdkVersion="32" />]])
    elseif(name STREQUAL "contacts")
        list(APPEND lines [[<uses-permission android:name="android.permission.READ_CONTACTS" />]])
    elseif(name STREQUAL "bluetooth")
        # Scanning isn't used to find where the device is: no location permission for it (Android 12 and later).
        set(scan [[<uses-permission android:name="android.permission.BLUETOOTH_SCAN"]])
        string(APPEND scan [[ android:usesPermissionFlags="neverForLocation" />]])
        list(APPEND lines
            [[<uses-permission android:name="android.permission.BLUETOOTH_CONNECT" />]]
            "${scan}"
            [[<uses-permission android:name="android.permission.BLUETOOTH" android:maxSdkVersion="30" />]]
            [[<uses-permission android:name="android.permission.BLUETOOTH_ADMIN" android:maxSdkVersion="30" />]]
            [[<uses-feature android:name="android.hardware.bluetooth" android:required="false" />]])
    elseif(name STREQUAL "internet")
        list(APPEND lines [[<uses-permission android:name="android.permission.INTERNET" />]])
    elseif(name MATCHES "^[A-Za-z][A-Za-z0-9_]*(\\.[A-Za-z0-9_]+)+$")
        list(APPEND lines "<uses-permission android:name=\"${name}\" />")
    else()
        get_property(declared GLOBAL PROPERTY IMLUI_FEATURES_DECLARED)
        set(feature_names "")
        foreach(feature IN LISTS declared)
            get_property(names GLOBAL PROPERTY _IMLUI_FEATURE_PERMISSIONS_${feature})
            foreach(feature_name IN LISTS names)
                string(APPEND feature_names "${feature_name} (FEATURES ${feature}), ")
            endforeach()
        endforeach()
        message(FATAL_ERROR "${caller}: PERMISSIONS '${name}' isn't a known permission: camera, microphone, "
                            "location, photos, contacts, bluetooth, internet, ${feature_names}or a permission's "
                            "full name (android.permission.VIBRATE)")
    endif()
    set(${out} "${lines}" PARENT_SCOPE)
endfunction()

# PERMISSIONS on every platform: a source of <target>, generated in the build tree, that hands the names to the
# library before main (imlui::declarePermissions). Written only when it changed (file(CONFIGURE)); none without names.
function(_imlui_app_declare_permissions target permissions)
    if(NOT permissions)
        return()
    endif()
    list(TRANSFORM permissions REPLACE "^(.*)$" "\"\\1\"" OUTPUT_VARIABLE quoted)
    list(JOIN quoted ", " quoted)
    set(source ${CMAKE_CURRENT_BINARY_DIR}/imlui_app/${target}/imlui_permissions.cpp)
    file(CONFIGURE OUTPUT ${source} CONTENT [=[
// Generated by imlui_add_app(@target@) (cmake/ImluiAndroid.cmake): the permissions its PERMISSIONS names.
import imlui;

namespace {
[[maybe_unused]] const bool imluiPermissionsDeclared = (imlui::declarePermissions({@quoted@}), true);
}
]=] @ONLY)
    target_sources(${target} PRIVATE ${source})
endfunction()

# ANDROID_HOME and JAVA_HOME in the caller's scope (and cached), in the order the header lists. JAVA_HOME stays empty
# when javac is on PATH and neither -D, the environment nor the root names a JDK: the tools are then found on PATH.
function(_imlui_android_find_tools)
    set(root "${IMLUI_ANDROID_ROOT}")
    if(NOT root AND DEFINED ENV{IMLUI_ANDROID_ROOT})
        file(TO_CMAKE_PATH "$ENV{IMLUI_ANDROID_ROOT}" root)
    endif()
    set(root_sdk "")
    set(root_jdk "")
    if(root)
        set(root_sdk "${root}/sdk")
        set(root_jdk "${root}/jdk")
    endif()
    if(CMAKE_HOST_WIN32)
        file(TO_CMAKE_PATH "$ENV{LOCALAPPDATA}/Android/Sdk" sdk_usual)
        file(TO_CMAKE_PATH "$ENV{ProgramFiles}/Android/Android Studio/jbr" jbr_usual)
    elseif(CMAKE_HOST_APPLE)
        set(sdk_usual "$ENV{HOME}/Library/Android/sdk")
        set(jbr_usual "/Applications/Android Studio.app/Contents/jbr/Contents/Home")
    else()
        set(sdk_usual "$ENV{HOME}/Android/Sdk")
        set(jbr_usual /opt/android-studio/jbr "$ENV{HOME}/android-studio/jbr")
    endif()
    _imlui_android_cache_path(ANDROID_HOME "the Android SDK (build-tools, platforms)"
                              ENV ANDROID_HOME ANDROID_SDK_ROOT DIRS ${root_sdk} ${sdk_usual})
    _imlui_android_cache_path(JAVA_HOME "a JDK 17 or later (javac, jar, keytool)" ENV JAVA_HOME DIRS ${root_jdk})
    if(NOT JAVA_HOME)
        find_program(IMLUI_ANDROID_JAVAC javac NO_CMAKE_FIND_ROOT_PATH)
        if(NOT IMLUI_ANDROID_JAVAC)
            unset(IMLUI_ANDROID_JAVAC CACHE)
            _imlui_android_cache_path(JAVA_HOME "a JDK 17 or later (javac, jar, keytool)" DIRS ${jbr_usual})
        endif()
    endif()
    set(ANDROID_HOME "${ANDROID_HOME}" PARENT_SCOPE)
    set(JAVA_HOME "${JAVA_HOME}" PARENT_SCOPE)
endfunction()

# <var> from -D<var>, else the first of the environment variables ENV <env>... that is set, else the first of the
# folders DIRS <dir>... that exists; cached as a PATH.
function(_imlui_android_cache_path var doc)
    cmake_parse_arguments(PARSE_ARGV 2 arg "" "" "ENV;DIRS")
    if(NOT ${var})
        foreach(env IN LISTS arg_ENV)
            if(DEFINED ENV{${env}} AND NOT "$ENV{${env}}" STREQUAL "")
                file(TO_CMAKE_PATH "$ENV{${env}}" value)
                set(${var} "${value}" CACHE PATH "${doc}" FORCE)
                break()
            endif()
        endforeach()
    endif()
    if(NOT ${var})
        foreach(dir IN LISTS arg_DIRS)
            if(IS_DIRECTORY "${dir}")
                set(${var} "${dir}" CACHE PATH "${doc}" FORCE)
                break()
            endif()
        endforeach()
    endif()
    set(${var} "${${var}}" PARENT_SCOPE)
endfunction()

# The highest-versioned folder of <dir> whose name matches <regex>, without <prefix>, in <out> ("" when none).
function(_imlui_android_newest out dir regex prefix)
    file(GLOB entries LIST_DIRECTORIES true RELATIVE ${dir} ${dir}/*)
    set(best "")
    foreach(entry IN LISTS entries)
        if(IS_DIRECTORY "${dir}/${entry}" AND entry MATCHES "${regex}")
            string(REPLACE "${prefix}" "" version "${entry}")
            if(best STREQUAL "" OR version VERSION_GREATER best)
                set(best ${version})
            endif()
        endif()
    endforeach()
    set(${out} "${best}" PARENT_SCOPE)
endfunction()

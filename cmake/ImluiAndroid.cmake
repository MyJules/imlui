# An imlui app's target, for the desktop, the web and Android from the same CMakeLists.txt, and its APK. imlui's
# CMakeLists.txt includes this file, and so does the installed package's imluiConfig.cmake. The options, the tools it
# finds and the targets it adds are documented in docs/getting-started.md ("src/CMakeLists.txt", "Android", "Web"):
#
#   imlui_add_app(<target> <source>...
#                 BACKENDS gui|tui...
#                 SKINS <skin>... [ICONS <pack>...] [FEATURES <feature>...] [AUDIO_FORMATS <format>...]
#                 [PERMISSIONS <name>...]
#                 [PACKAGE <id>] [LABEL <text>] [ICON <png>] [NOTIFICATION_ICON <png or xml>]
#                 [VERSION_CODE <n>] [VERSION_NAME <text>] [MIN_SDK <api>] [TARGET_SDK <api>]
#                 [ACTIVITY <class>] [JAVA_SOURCES <file>...] [RES_DIR <dir>] [MANIFEST <file>]
#                 [PWA] [BACKGROUND <#rrggbb>]
#                 [KEYSTORE <file>] [KEY_ALIAS <alias>] [KEYSTORE_PASS <spec>] [KEY_PASS <spec>])
#
#     <target> links imlui::imlui and chooses what it is shown in, its skins, packs, features and their options
#     (cmake/ImluiSkins.cmake, cmake/ImluiFeatures.cmake): an executable on the desktop; on Android libmain.so (exporting `main` and SDL's
#     JNI_OnLoad only, android/libmain.map) and the targets <target>_apk, <target>_run, <target>_logcat (and with
#     IMLUI_ANDROID_ABI_BUILDS <target>_multi_apk, <target>_multi_run); on the web the folder to publish
#     (cmake/ImluiWeb.cmake). Every option is checked on every platform. The SDK and the JDK (ANDROID_HOME, JAVA_HOME,
#     IMLUI_ANDROID_BUILD_TOOLS) are found at configure time and cached; a missing one fails <target>_apk, not the
#     configure.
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

# An app for the terminal marked as a Windows program without a console starts, shows nothing and says nothing.
function(_imlui_check_console target)
    get_target_property(windowed ${target} WIN32_EXECUTABLE)
    if(windowed)
        message(FATAL_ERROR "${target} has the tui backend (BACKENDS) and WIN32_EXECUTABLE: without a console it would "
                            "start and show nothing. Remove WIN32_EXECUTABLE; imlui_add_app sets it by itself for "
                            "BACKENDS gui alone.")
    endif()
endfunction()

function(imlui_add_app target)
    set(one_value PACKAGE LABEL ICON NOTIFICATION_ICON VERSION_CODE VERSION_NAME MIN_SDK TARGET_SDK ACTIVITY RES_DIR
                  MANIFEST KEYSTORE KEY_ALIAS KEYSTORE_PASS KEY_PASS BACKGROUND)
    cmake_parse_arguments(PARSE_ARGV 1 arg "PWA" "${one_value}"
                          "JAVA_SOURCES;PERMISSIONS;BACKENDS;SKINS;ICONS;FEATURES;AUDIO_FORMATS")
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
    # BACKENDS: required, so a CMakeLists.txt says what kind of app it makes. Checked now.
    _imlui_resolve_backends(backends "${caller}" "${arg_BACKENDS}")
    # SKINS: given, else the build's IMLUI_SKINS; none at all is an error. Checked now.
    if(arg_SKINS)
        set(skins "${arg_SKINS}")
    else()
        set(skins "${IMLUI_SKINS}")
    endif()
    _imlui_resolve_skins(skins "${caller}" ${target} "${skins}")
    _imlui_check_backend_skins("${caller}" "${backends}" "${skins}")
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
        _imlui_check_feature_option("${caller}" audio formats "${arg_AUDIO_FORMATS}")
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

    # The program: an executable, or on Android libmain.so, which SDLActivity loads and calls the `main` of
    # (ImluiActivity.getMainFunction()).
    if(ANDROID)
        add_library(${target} SHARED ${sources})
    else()
        add_executable(${target} ${sources})
    endif()
    target_link_libraries(${target} PRIVATE imlui::imlui)
    if(arg_AUDIO_FORMATS)
        imlui_set_audio_formats(${target} ${arg_AUDIO_FORMATS})
    endif()
    imlui_set_backends(${target} ${backends})
    imlui_set_features(${target} ${features})
    imlui_set_skins(${target} ${skins} ICONS ${icons})
    _imlui_app_declare_permissions(${target} "${permissions}")

    if(NOT ANDROID)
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
            # A window alone needs no console, which Windows opens for a program of the console kind started from Explorer.
            # A build that reads its files from the source tree keeps it: the log shows there. main() stays a plain
            # main(), so the entry point is the C runtime's console one.
            if(backends STREQUAL "gui" AND NOT IMLUI_DEV_PATHS)
                set_target_properties(${target} PROPERTIES WIN32_EXECUTABLE TRUE)
                if(MSVC OR CMAKE_CXX_SIMULATE_ID STREQUAL "MSVC")
                    target_link_options(${target} PRIVATE "LINKER:/ENTRY:mainCRTStartup")
                endif()
            endif()
            if("tui" IN_LIST backends) # at the directory's end: the property is set after this call
                cmake_language(EVAL CODE "cmake_language(DEFER CALL _imlui_check_console [[${target}]])")
            endif()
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

    # The version script keeps `main` and SDL's JNI_OnLoad in libmain.so's dynamic symbols, nothing else.
    set_target_properties(${target} PROPERTIES OUTPUT_NAME main LINK_DEPENDS ${android_dir}/libmain.map)
    target_link_options(${target} PRIVATE "LINKER:--version-script=${android_dir}/libmain.map")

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

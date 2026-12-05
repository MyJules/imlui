# The build steps of imlui_add_app's <target>_apk (ImluiAndroid.cmake), run with cmake -P:
#
#   STEP=dex      javac (Java 11 bytecode, against android.jar) on the sources WORK/java_sources.txt lists, then d8:
#                 WORK/dex/classes.dex
#   STEP=package  aapt2 compiles WORK/res (imlui's theme, the icon, the label) and APP_RES (the app's, over them) and
#                 links them with MANIFEST; classes.dex and LIB (stripped, as lib/ABI/libmain.so) are added uncompressed
#                 (jar), so Android maps the library from the APK (extractNativeLibs="false"); zipalign -P 16 puts it
#                 on a 16 KB boundary; apksigner signs with KEYSTORE (default: the debug keystore, created if missing)
#                 The files the file ASSETS lists (one per line: the .pak archives) go in as assets/<file name>,
#                 uncompressed too, so they're read in place.
#
# Common: JAVA_HOME (d8 and apksigner run its java), WORK, ANDROID_JAR, BUILD_TOOLS, JAR.
cmake_minimum_required(VERSION 4.0)

if(CMAKE_HOST_WIN32)
    set(exe .exe)
    set(bat .bat)
else()
    set(exe "")
    set(bat "")
endif()
if(JAVA_HOME)
    set(ENV{JAVA_HOME} "${JAVA_HOME}")
endif()

function(run)
    execute_process(COMMAND ${ARGN} RESULT_VARIABLE result)
    if(NOT result EQUAL 0)
        list(JOIN ARGN " " command)
        message(FATAL_ERROR "imlui_add_app: failed (${result}): ${command}")
    endif()
endfunction()

if(STEP STREQUAL "dex")
    file(REMOVE_RECURSE ${WORK}/classes ${WORK}/dex)
    file(MAKE_DIRECTORY ${WORK}/classes ${WORK}/dex)
    run(${JAVAC} --release 11 -nowarn -Xlint:none -XDsuppressNotes -encoding UTF-8 --class-path ${ANDROID_JAR}
        -d ${WORK}/classes @${WORK}/java_sources.txt)
    run(${JAR} --create --file ${WORK}/classes.jar -C ${WORK}/classes .)
    run(${BUILD_TOOLS}/d8${bat} --release --min-api ${MIN_SDK} --lib ${ANDROID_JAR} --output ${WORK}/dex
        ${WORK}/classes.jar)

elseif(STEP STREQUAL "package")
    set(stage ${WORK}/apk)
    file(REMOVE_RECURSE ${stage})
    file(MAKE_DIRECTORY ${stage}/lib/${ABI})
    if(STRIP)
        run(${STRIP} --strip-unneeded -o ${stage}/lib/${ABI}/libmain.so ${LIB})
    else()
        file(COPY_FILE ${LIB} ${stage}/lib/${ABI}/libmain.so)
    endif()
    file(COPY_FILE ${WORK}/dex/classes.dex ${stage}/classes.dex)
    set(assets "")
    if(ASSETS)
        file(STRINGS ${ASSETS} asset_files)
        foreach(file IN LISTS asset_files)
            cmake_path(GET file FILENAME name)
            file(MAKE_DIRECTORY ${stage}/assets)
            file(COPY_FILE ${file} ${stage}/assets/${name})
            set(assets -C ${stage} assets)
        endforeach()
    endif()

    set(aapt2 ${BUILD_TOOLS}/aapt2${exe})
    run(${aapt2} compile --dir ${WORK}/res -o ${stage}/res.zip)
    set(overlay "")
    if(APP_RES)
        run(${aapt2} compile --dir ${APP_RES} -o ${stage}/app_res.zip)
        set(overlay -R ${stage}/app_res.zip --auto-add-overlay)
    endif()
    if(NOT VERSION_CODE)
        set(VERSION_CODE 1)
    endif()
    if(NOT VERSION_NAME)
        set(VERSION_NAME 1.0)
    endif()
    run(${aapt2} link -o ${stage}/unaligned.apk -I ${ANDROID_JAR} --manifest ${MANIFEST}
        --min-sdk-version ${MIN_SDK} --target-sdk-version ${TARGET_SDK} --version-code ${VERSION_CODE}
        --version-name ${VERSION_NAME} ${stage}/res.zip ${overlay})
    # Stored, not compressed: the library is mapped from the APK, classes.dex too may be read in place, and so are
    # the assets (the .pak archives).
    run(${JAR} --update --file ${stage}/unaligned.apk --no-manifest --no-compress -C ${stage} classes.dex
        -C ${stage} lib ${assets})

    run(${BUILD_TOOLS}/zipalign${exe} -f -P 16 4 ${stage}/unaligned.apk ${stage}/aligned.apk)
    run(${BUILD_TOOLS}/zipalign${exe} -c -P 16 4 ${stage}/aligned.apk)

    if(NOT KEYSTORE)
        # Android's debug key, as Android Studio makes it: ~/.android/debug.keystore.
        if(CMAKE_HOST_WIN32)
            file(TO_CMAKE_PATH "$ENV{USERPROFILE}" home)
        else()
            set(home "$ENV{HOME}")
        endif()
        set(KEYSTORE ${home}/.android/debug.keystore)
        set(KEY_ALIAS androiddebugkey)
        set(KEYSTORE_PASS pass:android)
        set(KEY_PASS pass:android)
        if(NOT EXISTS ${KEYSTORE})
            message(STATUS "imlui_add_app: creating the debug keystore ${KEYSTORE}")
            file(MAKE_DIRECTORY ${home}/.android)
            run(${KEYTOOL} -genkeypair -keystore ${KEYSTORE} -storepass android -keypass android
                -alias androiddebugkey -keyalg RSA -keysize 2048 -validity 10000
                -dname "CN=Android Debug,O=Android,C=US")
        endif()
    elseif(NOT EXISTS ${KEYSTORE})
        message(FATAL_ERROR "imlui_add_app: KEYSTORE ${KEYSTORE} doesn't exist")
    endif()
    set(sign --ks ${KEYSTORE})
    if(KEY_ALIAS)
        list(APPEND sign --ks-key-alias ${KEY_ALIAS})
    endif()
    if(KEYSTORE_PASS)
        list(APPEND sign --ks-pass ${KEYSTORE_PASS})
    endif()
    if(KEY_PASS)
        list(APPEND sign --key-pass ${KEY_PASS})
    endif()
    run(${BUILD_TOOLS}/apksigner${bat} sign ${sign} --out ${APK} ${stage}/aligned.apk)
    run(${BUILD_TOOLS}/apksigner${bat} verify ${APK})
    file(SIZE ${APK} size)
    math(EXPR kb "${size} / 1024")
    message(STATUS "imlui_add_app: ${APK} (${kb} KB, ${ABI})")

else()
    message(FATAL_ERROR "ImluiAndroidApk.cmake: unknown STEP '${STEP}'")
endif()

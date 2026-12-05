# The build steps of imlui_add_app's <target>_apk (ImluiAndroid.cmake), run with cmake -P:
#
#   STEP=dex      javac (Java 11 bytecode, against android.jar) on the sources WORK/java_sources.txt lists, then d8:
#                 WORK/dex/classes.dex
#   STEP=package  aapt2 compiles WORK/res (imlui's theme, the icon, the label) and APP_RES (the app's, over them) and
#                 links them with MANIFEST; classes.dex and LIB (stripped, as lib/ABI/libmain.so) are added uncompressed
#                 (jar), so Android maps the library from the APK (extractNativeLibs="false"); zipalign -P 16 puts it
#                 on a 16 KB boundary; apksigner signs with KEYSTORE (default: the debug keystore, created if missing).
#                 With ABI_LIBS (the abis step's OUT), each other ABI's library too, as lib/<its ABI>/libmain.so; STAGE
#                 is the folder it is put together in (default: WORK/apk). The files the file ASSETS lists (one per
#                 line: the .pak archives) go in as assets/<file name>, uncompressed too, so they're read in place.
#   STEP=abis     for each build folder of BUILDS (`|`-separated), cmake --build it --target TARGET, then find its
#                 library where LIB is relative to BINARY_DIR and read its ABI from the ELF header; OUT gets a line
#                 per ABI, `<abi>|<library>|<md5>`, rewritten only when it changes
#   STEP=run      adb (ADB, with -s SERIAL when set) installs APK (install -r), stops PACKAGE (am force-stop) and starts
#                 ACTIVITY (am start -W), so every run starts the app afresh; then reports its process id
#   STEP=logcat   adb logcat: the lines of PACKAGE's process when it runs (--pid), else the tags imlui, SDL,
#                 AndroidRuntime and DEBUG (a native crash's backtrace)
#
# Common: JAVA_HOME (d8 and apksigner run its java), WORK, ANDROID_JAR, BUILD_TOOLS, JAR. run and logcat take only
# ADB, SERIAL and PACKAGE.
cmake_minimum_required(VERSION 4.5)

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

# <out>: the Android ABI of the ELF library <file>, from its header's class (32 or 64 bits) and machine.
function(_imlui_elf_abi out file)
    file(READ ${file} header LIMIT 20 HEX)
    string(SUBSTRING "${header}" 0 8 magic)
    string(SUBSTRING "${header}" 8 2 class)
    string(SUBSTRING "${header}" 36 4 machine)
    set(abi "")
    if(magic STREQUAL "7f454c46")
        if(class STREQUAL "02" AND machine STREQUAL "b700")
            set(abi arm64-v8a)
        elseif(class STREQUAL "02" AND machine STREQUAL "3e00")
            set(abi x86_64)
        elseif(class STREQUAL "01" AND machine STREQUAL "2800")
            set(abi armeabi-v7a)
        elseif(class STREQUAL "01" AND machine STREQUAL "0300")
            set(abi x86)
        elseif(class STREQUAL "02" AND machine STREQUAL "f300")
            set(abi riscv64)
        endif()
    endif()
    if(NOT abi)
        message(FATAL_ERROR "imlui_add_app: ${file} isn't an Android library (arm64-v8a, x86_64, armeabi-v7a, x86 "
                            "or riscv64)")
    endif()
    set(${out} ${abi} PARENT_SCOPE)
endfunction()

function(run)
    execute_process(COMMAND ${ARGN} RESULT_VARIABLE result)
    if(NOT result EQUAL 0)
        list(JOIN ARGN " " command)
        message(FATAL_ERROR "imlui_add_app: failed (${result}): ${command}")
    endif()
endfunction()

# <out>: the process id of PACKAGE on the device `adb` (the caller's: ADB and its -s SERIAL) names, "" when it doesn't
# run. A probe: pidof fails when there is no such process.
function(_imlui_app_pid out)
    execute_process(COMMAND ${adb} shell pidof ${PACKAGE} OUTPUT_VARIABLE pid ERROR_QUIET
                    OUTPUT_STRIP_TRAILING_WHITESPACE)
    string(REGEX MATCH "^[0-9]+" pid "${pid}")
    set(${out} "${pid}" PARENT_SCOPE)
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
    if(STAGE)
        set(stage ${STAGE})
    endif()
    file(REMOVE_RECURSE ${stage})
    set(libs "${ABI}|${LIB}")
    if(ABI_LIBS)
        file(STRINGS ${ABI_LIBS} lines)
        list(APPEND libs ${lines})
    endif()
    set(abis "")
    foreach(line IN LISTS libs)
        string(REPLACE "|" ";" fields "${line}")
        list(GET fields 0 abi)
        list(GET fields 1 lib)
        list(APPEND abis ${abi})
        file(MAKE_DIRECTORY ${stage}/lib/${abi})
        if(STRIP)
            run(${STRIP} --strip-unneeded -o ${stage}/lib/${abi}/libmain.so ${lib})
        else()
            file(COPY_FILE ${lib} ${stage}/lib/${abi}/libmain.so)
        endif()
    endforeach()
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
        if(NOT EXISTS "${KEYSTORE}")
            message(STATUS "imlui_add_app: creating the debug keystore ${KEYSTORE}")
            file(MAKE_DIRECTORY ${home}/.android)
            run(${KEYTOOL} -genkeypair -keystore ${KEYSTORE} -storepass android -keypass android
                -alias androiddebugkey -keyalg RSA -keysize 2048 -validity 10000
                -dname "CN=Android Debug,O=Android,C=US")
        endif()
    elseif(NOT EXISTS "${KEYSTORE}")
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
    list(JOIN abis ", " abis)
    message(STATUS "imlui_add_app: ${APK} (${kb} KB, ${abis})")

elseif(STEP STREQUAL "abis")
    cmake_path(RELATIVE_PATH LIB BASE_DIRECTORY ${BINARY_DIR} OUTPUT_VARIABLE relative)
    _imlui_elf_abi(this_abi ${LIB})
    set(seen ${this_abi})
    set(lines "")
    string(REPLACE "|" ";" builds "${BUILDS}")
    foreach(build IN LISTS builds)
        if(NOT EXISTS "${build}/CMakeCache.txt")
            message(FATAL_ERROR "imlui_add_app: IMLUI_ANDROID_ABI_BUILDS: ${build} isn't a configured build: "
                                "configure it first (cmake --preset <its preset>)")
        endif()
        message(STATUS "imlui_add_app: building ${TARGET} in ${build}")
        run(${CMAKE_COMMAND} --build ${build} --target ${TARGET})
        set(lib ${build}/${relative})
        if(NOT EXISTS "${lib}")
            message(FATAL_ERROR "imlui_add_app: IMLUI_ANDROID_ABI_BUILDS: no ${lib} after building ${TARGET} in "
                                "${build}: it must be a build of the same app, with the same output folders")
        endif()
        _imlui_elf_abi(abi ${lib})
        if(abi IN_LIST seen)
            message(FATAL_ERROR "imlui_add_app: IMLUI_ANDROID_ABI_BUILDS: ${build} is a second ${abi} build")
        endif()
        list(APPEND seen ${abi})
        file(MD5 ${lib} md5)
        string(APPEND lines "${abi}|${lib}|${md5}\n")
    endforeach()
    set(old "")
    if(EXISTS "${OUT}")
        file(READ ${OUT} old)
    endif()
    if(NOT old STREQUAL lines)
        file(WRITE ${OUT} "${lines}")
    endif()

elseif(STEP STREQUAL "run" OR STEP STREQUAL "logcat")
    set(adb ${ADB})
    if(SERIAL)
        list(APPEND adb -s ${SERIAL})
    endif()
    # The server first, its output not captured: a server started by a command whose output is captured would keep
    # the pipe open, and the step would wait for it. Started in adb's folder: the server lives on in the folder it was
    # started in, which Windows then can't delete (the build folder otherwise).
    cmake_path(GET ADB PARENT_PATH adb_dir)
    execute_process(COMMAND ${ADB} start-server WORKING_DIRECTORY ${adb_dir} RESULT_VARIABLE result)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "imlui_add_app: failed (${result}): ${ADB} start-server")
    endif()
    # One device, ready: get-state fails without one, with several (and no serial), or when it isn't authorized.
    execute_process(COMMAND ${adb} get-state RESULT_VARIABLE result OUTPUT_VARIABLE state ERROR_VARIABLE error
                    OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_STRIP_TRAILING_WHITESPACE)
    if(NOT result EQUAL 0 OR NOT state STREQUAL "device")
        message(FATAL_ERROR "imlui_add_app: no device to use (adb: ${error}${state}): start the emulator or connect a "
                            "device (`adb devices` lists them); with several, pick one with IMLUI_ANDROID_SERIAL "
                            "(cmake -D) or the environment's ANDROID_SERIAL")
    endif()
    if(STEP STREQUAL "run")
        execute_process(COMMAND ${adb} install -r ${APK} RESULT_VARIABLE result OUTPUT_VARIABLE output
                        ERROR_VARIABLE output ECHO_OUTPUT_VARIABLE ECHO_ERROR_VARIABLE)
        if(NOT result EQUAL 0)
            set(hint "")
            if(output MATCHES "INSTALL_FAILED_UPDATE_INCOMPATIBLE")
                set(hint ": the installed ${PACKAGE} is signed with another key; `adb uninstall ${PACKAGE}` removes "
                         "it, and its data")
            elseif(output MATCHES "INSTALL_FAILED_NO_MATCHING_ABIS")
                set(hint ": the APK has no library for this device's ABI (the emulator on a PC is x86_64, a phone "
                         "arm64-v8a)")
            endif()
            message(FATAL_ERROR "imlui_add_app: adb install failed (${result}): ${APK}${hint}")
        endif()
        # Stopped first: the activity is singleInstance, so a start would only bring a running one to the front.
        run(${adb} shell am force-stop ${PACKAGE})
        execute_process(COMMAND ${adb} shell am start -W -n ${PACKAGE}/${ACTIVITY} RESULT_VARIABLE result
                        OUTPUT_VARIABLE output ERROR_VARIABLE output ECHO_OUTPUT_VARIABLE ECHO_ERROR_VARIABLE)
        # am reports some failures (no such activity) on its output with a status of 0.
        if(NOT result EQUAL 0 OR output MATCHES "Error|Exception")
            message(FATAL_ERROR "imlui_add_app: adb shell am start -n ${PACKAGE}/${ACTIVITY} failed")
        endif()
        _imlui_app_pid(pid)
        if(pid)
            message(STATUS "imlui_add_app: ${PACKAGE} runs (pid ${pid})")
        else()
            message(FATAL_ERROR "imlui_add_app: ${PACKAGE} started but no longer runs: see its log (the target "
                                "<target>_logcat, or adb logcat -s imlui SDL AndroidRuntime DEBUG)")
        endif()
    else()
        _imlui_app_pid(pid)
        if(pid)
            message(STATUS "imlui_add_app: the log of ${PACKAGE} (pid ${pid}), from its start; Ctrl+C stops")
            execute_process(COMMAND ${adb} logcat --pid=${pid})
        else()
            message(STATUS "imlui_add_app: ${PACKAGE} doesn't run: the log's lines tagged imlui, SDL, AndroidRuntime "
                           "and DEBUG (a native crash's backtrace); Ctrl+C stops")
            execute_process(COMMAND ${adb} logcat -s imlui SDL AndroidRuntime DEBUG)
        endif()
    endif()

else()
    message(FATAL_ERROR "ImluiAndroidApk.cmake: unknown STEP '${STEP}'")
endif()

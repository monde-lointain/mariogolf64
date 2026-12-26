# Packs libmain.so into an Android app, an APK, with Gradle, which runs
# from SDL's own Android project: its wrapper, and its Java sources, which
# match the SDL linked in. Gradle needs a Java between 17 and 23, which
# MG64_JAVA_HOME names, and downloads its Android plugin on its first run.
#
#   cmake --build --preset android-arm64 --target mg64_apk
#
# builds a debug APK, signed with the SDK's debug key, into the top of the
# build tree. The licenses that packaging/ holds are in its assets.

if(MG64_USE_SYSTEM_SDL)
    message(FATAL_ERROR "The Android app needs SDL's sources, which MG64_USE_SYSTEM_SDL lacks")
endif()

set(MG64_JAVA_HOME "$ENV{JAVA_HOME}" CACHE PATH "The Java, 17 to 23, that Gradle runs on")
if(NOT IS_DIRECTORY "${MG64_JAVA_HOME}")
    message(WARNING "MG64_JAVA_HOME names no Java, so mg64_apk can't run Gradle")
endif()

# The NDK is the SDK's ndk/<version>
cmake_path(GET CMAKE_ANDROID_NDK PARENT_PATH ndk_versions)
cmake_path(GET ndk_versions PARENT_PATH android_sdk)

set(sdl_project "${sdl3_SOURCE_DIR}/android-project")
if(CMAKE_HOST_WIN32)
    set(gradle "${sdl_project}/gradlew.bat")
else()
    set(gradle "${sdl_project}/gradlew")
endif()

set(native_library "${CMAKE_CURRENT_BINARY_DIR}/jniLibs/${CMAKE_ANDROID_ARCH_ABI}/libmain.so")
set(gradle_dir "${CMAKE_CURRENT_BINARY_DIR}/gradle")
set(gradle_apk "${gradle_dir}/app/outputs/apk/debug/app-debug.apk")
set(apk "${PROJECT_BINARY_DIR}/${PROJECT_NAME}-${PROJECT_VERSION}-android-arm64.apk")

# Read again whenever a notice changes
set(asset_dir "${CMAKE_CURRENT_BINARY_DIR}/assets")
foreach(notice_file IN LISTS MG64_NOTICE_FILES)
    cmake_path(GET notice_file STEM name)
    configure_file("${notice_file}" "${asset_dir}/${name}.txt" COPYONLY)
    list(APPEND assets "${asset_dir}/${name}.txt")
endforeach()

set(gradle_sources
    settings.gradle
    build.gradle
    gradle.properties
    app/build.gradle
    app/src/main/AndroidManifest.xml
    app/src/main/java/org/mariogolf64/MainActivity.java
    app/src/main/res/values/strings.xml
)
list(TRANSFORM gradle_sources PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/")

# Gradle takes each ABI's libraries from a directory of the ABI's name. The
# app's copy has no debugging symbols; mariogolf64's own file keeps them.
cmake_path(GET native_library PARENT_PATH native_library_dir)
add_custom_command(
    OUTPUT "${native_library}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${native_library_dir}"
    COMMAND "${CMAKE_STRIP}" --strip-unneeded -o "${native_library}" "$<TARGET_FILE:mariogolf64>"
    DEPENDS mariogolf64
    COMMENT "Stripping libmain.so for Gradle"
    VERBATIM
)

add_custom_command(
    OUTPUT "${apk}"
    COMMAND "${CMAKE_COMMAND}" -E env
        "ANDROID_HOME=${android_sdk}"
        "JAVA_HOME=${MG64_JAVA_HOME}"
        "${gradle}" --quiet
            --project-dir "${CMAKE_CURRENT_SOURCE_DIR}"
            --project-cache-dir "${gradle_dir}/cache"
            "-Pmg64.sdlJavaDir=${sdl_project}/app/src/main/java"
            "-Pmg64.nativeLibDir=${CMAKE_CURRENT_BINARY_DIR}/jniLibs"
            "-Pmg64.assetDir=${asset_dir}"
            "-Pmg64.buildDir=${gradle_dir}"
            "-Pmg64.versionName=${PROJECT_VERSION}"
            "-Pmg64.minSdk=${ANDROID_PLATFORM_LEVEL}"
            assembleDebug
    COMMAND "${CMAKE_COMMAND}" -E copy "${gradle_apk}" "${apk}"
    DEPENDS "${native_library}" ${assets} ${gradle_sources}
    COMMENT "Packing the Android app"
    VERBATIM
    USES_TERMINAL
)

add_custom_target(mg64_apk DEPENDS "${apk}")

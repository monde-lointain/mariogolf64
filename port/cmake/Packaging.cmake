# Packs the program for players: a zip on Windows, and an AppImage on Linux.
# After a build:
#
#   cpack --preset PRESET
#
# writes the package into the build tree. It holds the program without its
# debugging symbols, how to play, and the licenses. The Android app, which
# Gradle packs, takes the licenses from here (see android/CMakeLists.txt).
#
# The AppImage needs CPack 4.2, appimagetool, and patchelf, which
# packaging/Containerfile installs. It starts only where the C library is as
# new as the one it was built with, so that container also has an old one.

set(MG64_PACKAGING_DIR "${CMAKE_CURRENT_SOURCE_DIR}/packaging")
set(MG64_NOTICE_FILES
    "${PROJECT_SOURCE_DIR}/LICENSE"
    "${MG64_PACKAGING_DIR}/third-party-notices.txt"
)

# The notices are those of one SDL's sources, and of what's inside them
file(READ "${MG64_PACKAGING_DIR}/third-party-notices.txt" notices)
string(FIND "${notices}" "\nSDL ${MG64_SDL_VERSION}\n" notices_place)
if(notices_place EQUAL -1)
    message(FATAL_ERROR
        "port/packaging/third-party-notices.txt isn't for SDL ${MG64_SDL_VERSION}. "
        "Compare its notices with those in the new SDL's sources, and put the version in it."
    )
endif()

if(WIN32)
    set(program_dir ".")
    set(document_dir ".")
    set(system_name windows)
    set(CPACK_GENERATOR ZIP)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    include(GNUInstallDirs)
    set(program_dir "${CMAKE_INSTALL_BINDIR}")
    set(document_dir "${CMAKE_INSTALL_DOCDIR}")
    set(system_name linux)
    set(CPACK_GENERATOR AppImage)
    # Without a runtime here, appimagetool downloads its newest
    if(DEFINED ENV{MG64_APPIMAGE_RUNTIME})
        set(CPACK_APPIMAGE_RUNTIME_FILE "$ENV{MG64_APPIMAGE_RUNTIME}")
    endif()
    install(FILES "${MG64_PACKAGING_DIR}/mariogolf64.desktop"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/applications"
    )
    install(FILES "${MG64_PACKAGING_DIR}/mariogolf64.svg"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps"
    )
else()
    return()
endif()

install(TARGETS mariogolf64 RUNTIME DESTINATION "${program_dir}")
install(FILES "${PROJECT_SOURCE_DIR}/LICENSE" DESTINATION "${document_dir}" RENAME LICENSE.txt)
install(FILES
    "${MG64_PACKAGING_DIR}/README.txt"
    "${MG64_PACKAGING_DIR}/third-party-notices.txt"
    DESTINATION "${document_dir}"
)

# Windows calls the same processor AMD64
string(TOLOWER "${CMAKE_SYSTEM_PROCESSOR}" processor)
string(REPLACE amd64 x86_64 processor "${processor}")
set(CPACK_PACKAGE_FILE_NAME "${PROJECT_NAME}-${PROJECT_VERSION}-${system_name}-${processor}")
set(CPACK_PACKAGE_VENDOR "${PROJECT_NAME}")
set(CPACK_PACKAGE_ICON mariogolf64.svg)
set(CPACK_RESOURCE_FILE_LICENSE "${PROJECT_SOURCE_DIR}/LICENSE")
set(CPACK_STRIP_FILES ON)
set(CPACK_VERBATIM_VARIABLES ON)
include(CPack)

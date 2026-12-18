cmake_minimum_required(VERSION 3.16)
project(BeeRAR VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

find_package(Qt6 6.4 REQUIRED COMPONENTS Widgets Concurrent Svg)
find_package(LibArchive 3.4 REQUIRED)

# Tombol jendela BOS (SVG dekorasi KWin), dipakai di toolbar sebagai pengganti tombol lama.
set(BOS_BUILD_EXAMPLE OFF CACHE BOOL "" FORCE)
add_subdirectory(qt-integration)

set(BEERAR_SOURCES
    src/ArchiveEngine.cpp
    src/ArchiveEngine.h
    src/ArchiveModel.cpp
    src/ArchiveModel.h
    src/BreadcrumbBar.cpp
    src/BreadcrumbBar.h
    src/Dialogs.cpp
    src/Dialogs.h
    src/MainWindow.cpp
    src/MainWindow.h
    src/ProgressDialog.cpp
    src/ProgressDialog.h
    src/TaskRunner.cpp
    src/TaskRunner.h
    src/Theme.cpp
    src/Theme.h
    src/Util.cpp
    src/Util.h
    src/WindowChrome.cpp
    src/WindowChrome.h
    resources/resources.qrc
)

add_executable(BeeRAR WIN32 src/main.cpp ${BEERAR_SOURCES})

target_link_libraries(BeeRAR PRIVATE
    Qt6::Widgets
    Qt6::Concurrent
    Qt6::Svg
    LibArchive::LibArchive
    bos-window-controls
)

if(MSVC)
    target_compile_options(BeeRAR PRIVATE /W4 /utf-8)
else()
    target_compile_options(BeeRAR PRIVATE -Wall -Wextra)
endif()

# --- Tes mesin arsip (tanpa GUI): cmake -DBEERAR_BUILD_TESTS=ON ---
option(BEERAR_BUILD_TESTS "Bangun tes mesin arsip" OFF)
if(BEERAR_BUILD_TESTS)
    find_package(Qt6 REQUIRED COMPONENTS Core)
    add_executable(engine_test
        tests/engine_test.cpp
        src/ArchiveEngine.cpp
        src/ArchiveEngine.h
        src/Util.cpp
        src/Util.h
    )
    add_executable(gui_flow tests/gui_flow.cpp ${BEERAR_SOURCES})
    target_include_directories(gui_flow PRIVATE src)
    target_link_libraries(gui_flow PRIVATE Qt6::Widgets Qt6::Concurrent Qt6::Svg LibArchive::LibArchive bos-window-controls)
    add_executable(gui_smoke tests/gui_smoke.cpp ${BEERAR_SOURCES})
    target_include_directories(gui_smoke PRIVATE src)
    target_link_libraries(gui_smoke PRIVATE Qt6::Widgets Qt6::Concurrent Qt6::Svg LibArchive::LibArchive bos-window-controls)
    target_include_directories(engine_test PRIVATE src)
    target_link_libraries(engine_test PRIVATE Qt6::Core LibArchive::LibArchive)
endif()

# --- Instalasi (Linux) ---
include(GNUInstallDirs)
install(TARGETS BeeRAR RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
if(UNIX AND NOT APPLE)
    install(FILES packaging/beerar.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    install(FILES resources/beerar.svg
            DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps
            RENAME beerar.svg)
    install(FILES packaging/copyright
            DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/beerar)
    find_program(BEERAR_GZIP gzip REQUIRED)
    set(BEERAR_PACKAGING_DOCS
        "${CMAKE_CURRENT_BINARY_DIR}/packaging/changelog.gz"
        "${CMAKE_CURRENT_BINARY_DIR}/packaging/BeeRAR.1.gz"
    )
    add_custom_command(
        OUTPUT ${BEERAR_PACKAGING_DOCS}
        COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/packaging"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_CURRENT_SOURCE_DIR}/packaging/changelog"
                "${CMAKE_CURRENT_BINARY_DIR}/packaging/changelog"
        COMMAND ${BEERAR_GZIP} -9 -n -f "${CMAKE_CURRENT_BINARY_DIR}/packaging/changelog"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_CURRENT_SOURCE_DIR}/packaging/BeeRAR.1"
                "${CMAKE_CURRENT_BINARY_DIR}/packaging/BeeRAR.1"
        COMMAND ${BEERAR_GZIP} -9 -n -f "${CMAKE_CURRENT_BINARY_DIR}/packaging/BeeRAR.1"
        DEPENDS packaging/changelog packaging/BeeRAR.1
        VERBATIM
    )
    add_custom_target(beerar_packaging_docs ALL DEPENDS ${BEERAR_PACKAGING_DOCS})
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/packaging/changelog.gz"
            DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/beerar)
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/packaging/BeeRAR.1.gz"
            DESTINATION ${CMAKE_INSTALL_MANDIR}/man1)
endif()

# --- Paket Debian: cmake --build build && (cd build && cpack -G DEB) ---
set(CPACK_GENERATOR "DEB")
set(CPACK_PACKAGE_NAME "beerar")
set(CPACK_PACKAGE_VENDOR "BeeRAR")
set(CPACK_PACKAGE_CONTACT "merdekasoft <merdekasoft@gmail.com>")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Qt 6 desktop archive manager with RAR, ZIP, 7-Zip and TAR support")
set(CPACK_PACKAGE_DESCRIPTION "BeeRAR is a Qt 6 desktop archive manager built on libarchive.
It opens and extracts ZIP, 7-Zip, RAR/RAR5, TAR, ISO, CAB and other formats
supported by libarchive. It creates ZIP, 7-Zip and TAR archives with five
compression levels and AES-256 passwords for ZIP. When the proprietary rar
tool is installed, it can also create password-protected RAR5 archives.
It can add, delete and test entries inside ZIP, 7-Zip and TAR archives.")
set(CPACK_DEBIAN_PACKAGE_SECTION "utils")
set(CPACK_DEBIAN_PACKAGE_PRIORITY "optional")
set(CPACK_PACKAGING_INSTALL_PREFIX "/usr")
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
set(CPACK_STRIP_FILES TRUE)
include(CPack)

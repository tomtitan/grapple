# SPDX-FileCopyrightText: 2026 Thomas Pinske
# SPDX-License-Identifier: MIT

cmake_minimum_required(VERSION 3.21)

project(Grapple VERSION 1.0.0
        DESCRIPTION "Lightweight file manager for Windows"
        LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets)

set(SOURCES
    src/main.cpp
    src/mainwindow.cpp
    src/mainwindow.h
    src/fileentry.h
    src/directoryreader.cpp
    src/directoryreader.h
    src/foldermodel.cpp
    src/foldermodel.h
    src/navigationmodel.cpp
    src/navigationmodel.h
    src/navigationpane.cpp
    src/navigationpane.h
    src/thumbnailprovider.cpp
    src/thumbnailprovider.h
    src/addressbar.cpp
    src/addressbar.h
    src/fileviews.cpp
    src/fileviews.h
    src/shellintegration.cpp
    src/shellintegration.h
    src/pathutil.h
)

if(WIN32)
    list(APPEND SOURCES resources/grapple.rc)
endif()

qt_add_executable(Grapple ${SOURCES} resources/grapple.qrc)

target_compile_definitions(Grapple PRIVATE GRAPPLE_VERSION="${PROJECT_VERSION}")

if(WIN32)
    target_compile_definitions(Grapple PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00)
    target_link_libraries(Grapple PRIVATE shell32 ole32 oleaut32 uuid shlwapi comctl32 mpr)
    set_target_properties(Grapple PROPERTIES WIN32_EXECUTABLE ON)
endif()

target_link_libraries(Grapple PRIVATE Qt6::Widgets)

# Non-compiled project files: listed as sources so Qt Creator shows them in the project tree
target_sources(Grapple PRIVATE README.md)
set_source_files_properties(README.md PROPERTIES HEADER_FILE_ONLY ON)

install(TARGETS Grapple RUNTIME DESTINATION .)
install(FILES LICENSE DESTINATION .)

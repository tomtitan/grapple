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

find_package(Qt6 REQUIRED COMPONENTS Widgets Svg LinguistTools)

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
    src/async.cpp
    src/async.h
    src/folderwatcher.cpp
    src/folderwatcher.h
    src/iconloader.cpp
    src/iconloader.h
    src/statusoverlay.cpp
    src/statusoverlay.h
    src/fileviews.cpp
    src/fileviews.h
    src/icons.cpp
    src/icons.h
    src/localization.cpp
    src/localization.h
    src/shellintegration.cpp
    src/shellintegration.h
    src/windowsintegration.cpp
    src/windowsintegration.h
    src/pathutil.h
)

if(WIN32)
    list(APPEND SOURCES resources/grapple.rc)
endif()

qt_add_executable(Grapple ${SOURCES} resources/grapple.qrc)

target_compile_definitions(Grapple PRIVATE GRAPPLE_VERSION="${PROJECT_VERSION}")

if(WIN32)
    target_compile_definitions(Grapple PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00)
    target_link_libraries(Grapple PRIVATE shell32 ole32 oleaut32 uuid shlwapi comctl32 mpr runtimeobject)
    set_target_properties(Grapple PROPERTIES WIN32_EXECUTABLE ON)
endif()

target_link_libraries(Grapple PRIVATE Qt6::Widgets Qt6::Svg)

# Translations. English is the source language; grapple_en.ts only holds plural forms.
# Every catalog is embedded as ":/i18n/grapple_<lang>.qm" together with the translations of Qt
# in the same language (MERGE_QT_TRANSLATIONS), so nothing has to be deployed separately.
# A new language only needs a new .ts file here; the language menu finds it automatically.
# Update the .ts files after changing texts:  cmake --build build/Release --target update_translations
qt_add_translations(Grapple
    TS_FILES
        translations/grapple_de.ts
        translations/grapple_fr.ts
    PLURALS_TS_FILE translations/grapple_en.ts
    RESOURCE_PREFIX /i18n
    MERGE_QT_TRANSLATIONS)

# Non-compiled project files: listed as sources so Qt Creator shows them in the project tree
target_sources(Grapple PRIVATE README.md THIRD_PARTY_NOTICES.md)
set_source_files_properties(README.md THIRD_PARTY_NOTICES.md PROPERTIES HEADER_FILE_ONLY ON)
set_property(TARGET Grapple PROPERTY QT_EXCLUDE_SOURCES_FROM_TRANSLATION README.md THIRD_PARTY_NOTICES.md)

install(TARGETS Grapple RUNTIME DESTINATION .)
install(FILES LICENSE THIRD_PARTY_NOTICES.md DESTINATION .)
install(DIRECTORY licenses DESTINATION .)

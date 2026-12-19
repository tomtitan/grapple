@echo off
rem SPDX-FileCopyrightText: 2026 Thomas Pinske
rem SPDX-License-Identifier: MIT
rem ---------------------------------------------------------------------------
rem  Grapple - Build mit Qt 6.12.0 (llvm-mingw_64), CMake und Ninja
rem  Aufruf:  build.cmd [Debug|Release]      (Standard: Release)
rem ---------------------------------------------------------------------------
setlocal

set "TOOLS_ROOT=C:\workspaces\tools\qt"
set "KIT_DIR=%TOOLS_ROOT%\6.12.0\llvm-mingw_64"

rem Neuesten passenden Compiler verwenden
set "COMPILER_DIR=%TOOLS_ROOT%\Tools\llvm-mingw2217_64"
if not exist "%COMPILER_DIR%\bin" set "COMPILER_DIR=%TOOLS_ROOT%\Tools\llvm-mingw1706_64"

set "PATH=%COMPILER_DIR%\bin;%TOOLS_ROOT%\Tools\CMake_64\bin;%TOOLS_ROOT%\Tools\Ninja;%KIT_DIR%\bin;%PATH%"

set "BUILD_TYPE=%~1"
if "%BUILD_TYPE%"=="" set "BUILD_TYPE=Release"
set "BUILD_DIR=%~dp0build\%BUILD_TYPE%"

cmake -S "%~dp0." -B "%BUILD_DIR%" -G Ninja ^
      -DCMAKE_BUILD_TYPE=%BUILD_TYPE% ^
      -DCMAKE_PREFIX_PATH="%KIT_DIR%" ^
      -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++
if errorlevel 1 goto :error

cmake --build "%BUILD_DIR%" --parallel
if errorlevel 1 goto :error

rem Laufzeitbibliotheken von Qt neben die EXE kopieren
rem (Uebersetzungen von Grapple und Qt sind als Ressource in der EXE, daher --no-translations)
windeployqt --no-translations --no-system-d3d-compiler --no-opengl-sw "%BUILD_DIR%\Grapple.exe"
if errorlevel 1 goto :error

rem Laufzeit von llvm-mingw (falls windeployqt sie nicht kopiert hat)
for %%F in (libc++.dll libunwind.dll libwinpthread-1.dll) do (
    if not exist "%BUILD_DIR%\%%F" (
        if exist "%COMPILER_DIR%\x86_64-w64-mingw32\bin\%%F" (
            copy /y "%COMPILER_DIR%\x86_64-w64-mingw32\bin\%%F" "%BUILD_DIR%\" >nul
        ) else if exist "%COMPILER_DIR%\bin\%%F" (
            copy /y "%COMPILER_DIR%\bin\%%F" "%BUILD_DIR%\" >nul
        )
    )
)

echo.
echo Fertig: "%BUILD_DIR%\Grapple.exe"
exit /b 0

:error
echo.
echo Build fehlgeschlagen.
exit /b 1

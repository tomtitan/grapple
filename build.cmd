@echo off
rem SPDX-FileCopyrightText: 2026 Thomas Pinske
rem SPDX-License-Identifier: MIT
rem ---------------------------------------------------------------------------
rem  Grapple - Build with Qt 6.12.1 (llvm-mingw_64), CMake and Ninja
rem  Usage:   build.cmd [Debug|Release]      (default: Release)
rem           build.cmd installer            (Release and the installer)
rem ---------------------------------------------------------------------------
setlocal

set "TOOLS_ROOT=C:\workspaces\tools\qt"
set "KIT_DIR=%TOOLS_ROOT%\6.12.1\llvm-mingw_64"
set "IFW_DIR=%TOOLS_ROOT%\Tools\QtInstallerFramework\4.11"

rem Use the newest suitable compiler
set "COMPILER_DIR=%TOOLS_ROOT%\Tools\llvm-mingw2217_64"
if not exist "%COMPILER_DIR%\bin" set "COMPILER_DIR=%TOOLS_ROOT%\Tools\llvm-mingw1706_64"

set "PATH=%COMPILER_DIR%\bin;%TOOLS_ROOT%\Tools\CMake_64\bin;%TOOLS_ROOT%\Tools\Ninja;%KIT_DIR%\bin;%PATH%"

set "BUILD_TYPE=%~1"
if "%BUILD_TYPE%"=="" set "BUILD_TYPE=Release"
set "INSTALLER="
if /i "%BUILD_TYPE%"=="installer" (
    set "INSTALLER=1"
    set "BUILD_TYPE=Release"
)
set "BUILD_DIR=%~dp0build\%BUILD_TYPE%"

cmake -S "%~dp0." -B "%BUILD_DIR%" -G Ninja ^
      -DCMAKE_BUILD_TYPE=%BUILD_TYPE% ^
      -DCMAKE_PREFIX_PATH="%KIT_DIR%" ^
      -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++
if errorlevel 1 goto :error

cmake --build "%BUILD_DIR%" --parallel
if errorlevel 1 goto :error

rem Copy the runtime libraries of Qt next to the EXE
rem (the translations of Grapple and Qt are resources inside the EXE, hence --no-translations)
windeployqt --no-translations --no-system-d3d-compiler --no-opengl-sw "%BUILD_DIR%\Grapple.exe"
if errorlevel 1 goto :error

rem Runtime of llvm-mingw (if windeployqt has not copied it)
for %%F in (libc++.dll libunwind.dll libwinpthread-1.dll) do (
    if not exist "%BUILD_DIR%\%%F" (
        if exist "%COMPILER_DIR%\x86_64-w64-mingw32\bin\%%F" (
            copy /y "%COMPILER_DIR%\x86_64-w64-mingw32\bin\%%F" "%BUILD_DIR%\" >nul
        ) else if exist "%COMPILER_DIR%\bin\%%F" (
            copy /y "%COMPILER_DIR%\bin\%%F" "%BUILD_DIR%\" >nul
        )
    )
)

rem License texts that have to accompany the binaries
copy /y "%~dp0LICENSE" "%BUILD_DIR%\" >nul
if errorlevel 1 goto :error
copy /y "%~dp0THIRD_PARTY_NOTICES.md" "%BUILD_DIR%\" >nul
if errorlevel 1 goto :error
xcopy /y /i /q "%~dp0licenses" "%BUILD_DIR%\licenses" >nul
if errorlevel 1 goto :error

echo.
echo Done: "%BUILD_DIR%\Grapple.exe"
if not defined INSTALLER exit /b 0

rem ---------------------------------------------------------------------------
rem  Installer (Qt Installer Framework). CMake has written the configuration to
rem  %BUILD_DIR%\installer; the program files are collected from scratch, so
rem  that nothing else from the build folder gets into the installer.
rem ---------------------------------------------------------------------------
set "INSTALLER_DIR=%BUILD_DIR%\installer"
set "DATA_DIR=%INSTALLER_DIR%\packages\org.pinske.grapple.app\data"
set /p VERSION=<"%INSTALLER_DIR%\version.txt"
set "SETUP=%~dp0build\Grapple-%VERSION%-Setup.exe"

if exist "%DATA_DIR%" rmdir /s /q "%DATA_DIR%"
if exist "%DATA_DIR%" goto :error
cmake --install "%BUILD_DIR%" --prefix "%DATA_DIR%"
if errorlevel 1 goto :error
windeployqt --no-translations --no-system-d3d-compiler --no-opengl-sw "%DATA_DIR%\Grapple.exe"
if errorlevel 1 goto :error
for %%F in (libc++.dll libunwind.dll libwinpthread-1.dll) do (
    copy /y "%BUILD_DIR%\%%F" "%DATA_DIR%\" >nul
    if errorlevel 1 goto :error
)
"%IFW_DIR%\bin\binarycreator.exe" --offline-only -c "%INSTALLER_DIR%\config\config.xml" -p "%INSTALLER_DIR%\packages" "%SETUP%"
if errorlevel 1 goto :error

echo.
echo Done: "%SETUP%"
exit /b 0

:error
echo.
echo Build failed.
exit /b 1

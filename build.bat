@echo off
rem ============================================================
rem  WinMenu build script (MSVC, static CRT, single-file output)
rem  Usage: build.bat          -> release build
rem         build.bat clean    -> remove build and dist
rem ============================================================
setlocal EnableDelayedExpansion

set "ROOT=%~dp0"
set "SRC=%ROOT%src"
set "OBJ=%ROOT%build"
set "DIST=%ROOT%dist"

if /i "%~1"=="clean" (
    if exist "%OBJ%" rd /s /q "%OBJ%"
    if exist "%DIST%" rd /s /q "%DIST%"
    echo [clean] removed build and dist
    exit /b 0
)

rem ---- locate Visual Studio ----
set "VCVARS="
set "VSINSTALL="
rem Prefer vswhere on machines with non-standard VS installations.
if exist "%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" (
    for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSINSTALL=%%i"
)
if defined VSINSTALL if exist "!VSINSTALL!\VC\Auxiliary\Build\vcvars64.bat" set "VCVARS=!VSINSTALL!\VC\Auxiliary\Build\vcvars64.bat"
if not defined VCVARS if defined VCINSTALLDIR if exist "%VCINSTALLDIR%Auxiliary\Build\vcvars64.bat" set "VCVARS=%VCINSTALLDIR%Auxiliary\Build\vcvars64.bat"

if not defined VCVARS (
    echo [error] vcvars64.bat not found.
    echo         Set VCINSTALLDIR to your Visual Studio VC directory, or install Visual Studio
    echo         2019/2022 or later with the "Desktop development with C++" workload.
    exit /b 1
)

call "%VCVARS%" >nul 2>&1
if errorlevel 1 (
    echo [error] failed to initialize MSVC environment
    exit /b 1
)

if not exist "%OBJ%" mkdir "%OBJ%"
if not exist "%DIST%" mkdir "%DIST%"

echo [1/4] compiling resources
rc /nologo /fo "%OBJ%\app.res" "%SRC%\app.rc"
if errorlevel 1 exit /b 1

echo [2/4] compiling and linking
cl /nologo /std:c++17 /EHsc /MT /O2 /W3 /utf-8 /DUNICODE /D_UNICODE /DWIN32_LEAN_AND_MEAN /DNOMINMAX ^
   /Fo"%OBJ%\\" /Fe"%DIST%\WinMenu.exe" ^
   "%SRC%\main.cpp" "%SRC%\json.cpp" "%SRC%\config.cpp" "%SRC%\theme.cpp" ^
   "%SRC%\util.cpp" "%SRC%\shell.cpp" "%SRC%\icons.cpp" ^
   "%SRC%\launcher.cpp" "%SRC%\settings.cpp" "%SRC%\textlayout.cpp" ^
   "%OBJ%\app.res" ^
   /link /SUBSYSTEM:WINDOWS /OPT:REF /OPT:ICF ^
   d2d1.lib dwrite.lib windowscodecs.lib dwmapi.lib shlwapi.lib ^
   shell32.lib ole32.lib oleaut32.lib user32.lib gdi32.lib ^
   comctl32.lib comdlg32.lib uxtheme.lib advapi32.lib uuid.lib
if errorlevel 1 exit /b 1

rem ---- UPX packing (optional) ----
rem Skip with: build.bat nopack
rem Note: do NOT use "UPX" as the variable name, upx.exe reads that env var as its options.
set "UPXEXE="
if /i not "%~1"=="nopack" (
    where upx >nul 2>&1 && set "UPXEXE=upx"
    if not defined UPXEXE if exist "%ROOT%tools\upx\upx.exe" set "UPXEXE=%ROOT%tools\upx\upx.exe"
)

if defined UPXEXE (
    echo [3/4] packing with UPX
    for %%F in ("%DIST%\WinMenu.exe") do echo     before: %%~zF bytes
    "%UPXEXE%" --best --lzma -q --force "%DIST%\WinMenu.exe"
    if errorlevel 1 (
        echo [warn] UPX packing failed, keeping the uncompressed binary
    )
) else (
    echo [3/4] UPX not found, skipped ^(install UPX or use: build.bat nopack^)
)

echo [4/4] done
for %%F in ("%DIST%\WinMenu.exe") do echo     output: %%~fF  (%%~zF bytes)
endlocal

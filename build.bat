@echo off
REM -- Build ElementalTooltipsExpanded.dll --
REM
REM Hooks the icon assembly function to render element icons for ALL
REM element bitmask bits, not just the 11 hardcoded in vanilla.
REM
REM Usage:
REM   build.bat            (build DLL into this directory)
REM   build.bat deploy     (also copy mod files into game's Mewtator mods)
REM
REM Deploy assumes MEWGENICS_DIR is set, e.g.:
REM   set MEWGENICS_DIR=C:\Program Files (x86)\Steam\steamapps\common\Mewgenics

setlocal

REM -- Locate Visual Studio via vswhere --
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (
    echo ERROR: vswhere.exe not found. Is Visual Studio installed?
    pause
    exit /b 1
)

for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR (
    echo ERROR: Could not find a Visual Studio installation.
    pause
    exit /b 1
)

if not exist "%VSDIR%\VC\Auxiliary\Build\vcvarsall.bat" (
    echo ERROR: vcvarsall.bat not found at "%VSDIR%\VC\Auxiliary\Build\"
    pause
    exit /b 1
)

echo Setting up x64 MSVC environment...
call "%VSDIR%\VC\Auxiliary\Build\vcvarsall.bat" x64 >nul 2>&1

REM -- Build --
pushd "%~dp0"
echo.
echo Building ElementalTooltipsExpanded.dll...
cl /LD /O2 /GS- /W3 /D_CRT_SECURE_NO_WARNINGS ElementalTooltipsExpanded.c /Fe:ElementalTooltipsExpanded.dll

if %ERRORLEVEL% NEQ 0 (
    echo.
    echo Build FAILED.
    popd
    pause
    exit /b 1
)

echo.
echo Build succeeded: ElementalTooltipsExpanded.dll

REM Clean intermediate files
del /Q ElementalTooltipsExpanded.obj 2>nul
del /Q ElementalTooltipsExpanded.lib ElementalTooltipsExpanded.exp 2>nul
popd

REM -- Deploy (optional) --
if /I "%1"=="deploy" (
    if not defined MEWGENICS_DIR (
        echo.
        echo WARNING: MEWGENICS_DIR not set. Cannot deploy.
        echo Set it to your Mewgenics install directory, e.g.:
        echo   set MEWGENICS_DIR=C:\Program Files ^(x86^)\Steam\steamapps\common\Mewgenics
        pause
        exit /b 1
    )
    set "DEST=%MEWGENICS_DIR%\mods\ElementalTooltipsExpanded"
    if not exist "%DEST%" (
        mkdir "%DEST%"
    )
    if not exist "%DEST%\swfs" (
        mkdir "%DEST%\swfs"
    )
    copy /Y "%~dp0ElementalTooltipsExpanded.dll" "%DEST%\"
    copy /Y "%~dp0description.json" "%DEST%\"
    copy /Y "%~dp0elements.swf" "%DEST%\swfs\"
    copy /Y "%~dp0swflist.gon.append" "%DEST%\swfs\"
    echo Deployed to %DEST%
)

pause

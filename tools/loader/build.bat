@echo off
rem Build the ReJet loader (x86, Release) into build\loader.
rem Usage: tools\loader\build.bat [folder instead of build\loader]
setlocal
set "OUT=%~1"
if not defined OUT set "OUT=build\loader"
set "PATH=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer;%PATH%"
rem Find Visual Studio with the C++ tools (vswhere comes with the Visual Studio installer).
set "VS="
for /f "usebackq delims=" %%i in (`vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath 2^>nul`) do set "VS=%%i"
if not defined VS set "VS=C:\Program Files\Microsoft Visual Studio\18\Community"
call "%VS%\VC\Auxiliary\Build\vcvars32.bat" >nul || exit /b 1
set "PATH=%VS%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin;%VS%\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja;%PATH%"
cd /d "%~dp0..\.."
python -I tools\loader\gen_kernel.py || exit /b 1
python -I tools\loader\gen_xdk_addrs.py || exit /b 1
python -I tools\loader\gen_version.py || exit /b 1
rem fs_patches.gen.c needs orig\Default.xbe; it is committed, so only regenerate when present.
rem It needs capstone too: a Python without it (a git hook may find another one) builds with the committed file.
set "FS_PATCHES="
if exist orig\Default.xbe python -I -c "import capstone" 2>nul && set "FS_PATCHES=1"
if defined FS_PATCHES python -I tools\loader\gen_fs_patches.py || exit /b 1
cmake -S loader -B "%OUT%" -G Ninja -DCMAKE_BUILD_TYPE=Release || exit /b 1
cmake --build "%OUT%" || exit /b 1
rem SDL3.dll, for controllers that aren't XInput (input\pads.c): checked against its known SHA-256.
python -I tools\loader\fetch_sdl.py "%OUT%" || exit /b 1

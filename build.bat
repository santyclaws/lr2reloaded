@echo off
rem Builds dinput8.dll (32-bit) on Windows with MinGW-w64.
rem Needs a 32-bit (i686) MinGW-w64 gcc on PATH, e.g.:
rem   - MSYS2 (https://www.msys2.org): pacman -S mingw-w64-i686-gcc, then use the "MSYS2 MINGW32" shell or add C:\msys64\mingw32\bin to PATH
rem   - WinLibs (https://winlibs.com): the "Win32" (i686) zip, add its mingw32\bin to PATH
setlocal
cd /d "%~dp0"
set CC=i686-w64-mingw32-gcc
where %CC% >nul 2>nul || set CC=gcc
where %CC% >nul 2>nul || (echo No MinGW-w64 gcc found on PATH - see the notes at the top of build.bat & exit /b 1)
for /f %%m in ('%CC% -dumpmachine') do set MACH=%%m
echo %MACH% | findstr /b "i686" >nul || (echo %CC% builds for %MACH% - a 32-bit ^(i686^) MinGW-w64 is needed & exit /b 1)
if not exist build mkdir build
%CC% -O2 -s -shared -static-libgcc -Wl,--no-insert-timestamp -o build\dinput8.dll src\lr2online.c src\dinput8.def ^
  -lole32 -loleaut32 -lstrmiids -luuid -luser32 -lgdi32 -lwinmm -Wl,--enable-stdcall-fixup -Wl,--kill-at || exit /b 1
echo built build\dinput8.dll - copy it into the game folder

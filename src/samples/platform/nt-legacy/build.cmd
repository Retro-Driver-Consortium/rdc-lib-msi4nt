@echo off
rem SPDX-License-Identifier: MPL-2.0
rem Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
rem One classic image for NT 3.1, 3.5, 3.51 and 4.0; output out\samples\classic.
setlocal
set HERE=%~dp0
for %%I in ("%HERE%..\..\..\..") do set ROOT=%%~fI
if "%MSVC6_ROOT%"=="" set MSVC6_ROOT=%ROOT%\tools\MSVC600
if "%NT4DDK_ROOT%"=="" set NT4DDK_ROOT=%ROOT%\tools\nt4ddk
set OUT=%ROOT%\out\samples\classic
if not exist "%OUT%" mkdir "%OUT%"
set D4=%NT4DDK_ROOT%
set PATH=%MSVC6_ROOT%\VC98\Bin;%MSVC6_ROOT%\Common\MSDev98\Bin;%SystemRoot%\system32
set CFLAGS=/nologo /c /W3 /WX /Gz /O2 /Oy- /Gy /GF /Zl /D_X86_=1 /Di386=1 /DSTD_CALL /DCONDITION_HANDLING=1 /DNT_UP=0 /DNT_INST=0 /DWIN32=100 /D_NT1X_=100 /DWINNT=1 /D_WIN32_WINNT=0x0400 /DWIN32_LEAN_AND_MEAN=1 /DDEVL=1 /DFPO=0 /DNDEBUG /DMSGSMPL_CLASSIC_NT /DMSI4NT_NT4_DDK /I"%ROOT%\src\include" /I"%ROOT%\src\samples\common" /I"%D4%\inc" /I"%MSVC6_ROOT%\VC98\Include"
set LFLAGS=/nologo /driver /align:0x200 /entry:DriverEntry@8 /base:0x10000 /nodefaultlib /release /incremental:no /map
set LIBS="%D4%\lib\i386\free\NTOSKRNL.LIB" "%D4%\lib\i386\free\HAL.LIB"
set LIBLIST=%ROOT%\test\build\imports-classic.txt
set GLUE=%HERE%imports-glue-classic.txt
set VER=3.10
call :one msgsmpl "" || exit /b 1
call :one msgsmplh "/DMSI4NT_TEST_BUILD /DMSI4NT_TEST_TARGET_HIGHEST=1" || exit /b 1
call :one msgsmple "/DMSI4NT_PIC_ENABLE /DMSI4NT_TEST_BUILD /DMSI4NT_TEST_PIC_SOFTOFF=1" || exit /b 1
call :one msgsmplr "/DMSI4NT_TEST_BUILD /DMSI4NT_TEST_PIC_NOTE_PORT=0xE9" || exit /b 1
cl /nologo /W3 /WX /O1 /MT /DMSGSOAK_NT3 /I"%ROOT%\src\samples\common" /I"%MSVC6_ROOT%\VC98\Include" /Fo"%OUT%\msgsoak.obj" /Fe"%OUT%\msgsoak4.exe" "%ROOT%\src\samples\msgsoak\msgsoak.c" /link /subsystem:console,4.00 /libpath:"%MSVC6_ROOT%\VC98\Lib" kernel32.lib advapi32.lib || exit /b 1
if "%NT31SDK_ROOT%"=="" set NT31SDK_ROOT=%ROOT%\tools\nt31sdk
cl /nologo /c /W3 /WX /O1 /Zl /DMSGPING_DIAG /I"%ROOT%\src\samples\common" /I"%MSVC6_ROOT%\VC98\Include" /Fo"%OUT%\msgping.obj" "%ROOT%\src\samples\msgping\msgping.c" || exit /b 1
link /nologo /subsystem:console,3.10 /osversion:3.10 /nodefaultlib /release /incremental:no /out:"%OUT%\msgping.exe" "%OUT%\msgping.obj" "%NT31SDK_ROOT%\LIB\I386\LIBC.LIB" "%NT31SDK_ROOT%\LIB\I386\KERNEL32.LIB" "%NT31SDK_ROOT%\LIB\I386\ADVAPI32.LIB" || exit /b 1
for %%F in ("%OUT%\msgping.exe") do echo build.cmd: 3.10 msgping.exe, %%~zF bytes, in %OUT%
rem msgsoak.exe for NT 3.1: the NT 3.5x build's source and switch, marked
rem 3.10 and linked as msgping.exe is above
cl /nologo /c /W3 /WX /O1 /Zl /DMSGSOAK_NT3 /I"%ROOT%\src\samples\common" /I"%MSVC6_ROOT%\VC98\Include" /Fo"%OUT%\msgsoak.obj" "%ROOT%\src\samples\msgsoak\msgsoak.c" || exit /b 1
link /nologo /subsystem:console,3.10 /osversion:3.10 /nodefaultlib /release /incremental:no /out:"%OUT%\msgsoak.exe" "%OUT%\msgsoak.obj" "%NT31SDK_ROOT%\LIB\I386\LIBC.LIB" "%NT31SDK_ROOT%\LIB\I386\KERNEL32.LIB" "%NT31SDK_ROOT%\LIB\I386\ADVAPI32.LIB" || exit /b 1
for %%F in ("%OUT%\msgsoak.exe") do echo build.cmd: 3.10 msgsoak.exe, %%~zF bytes, in %OUT%
exit /b 0

rem :one <image> <flags>: ..\msgsmpl.c built as <image>.sys and held to the
rem two manifests
:one
cl %CFLAGS% %~2 /Fo"%OUT%\%1.obj" "%HERE%..\msgsmpl.c" || exit /b 1
link %LFLAGS% /subsystem:native,%VER% /version:%VER% /osversion:%VER% /out:"%OUT%\%1.sys" /map:"%OUT%\%1.map" "%OUT%\%1.obj" %LIBS% || exit /b 1
link /dump /imports "%OUT%\%1.sys" > "%OUT%\%1.imports.txt" || exit /b 1
set BAD=
set MOD=
for /f "usebackq tokens=1,2,3" %%a in ("%OUT%\%1.imports.txt") do call :entry "%%a" "%%b" "%%c"
if defined BAD (echo build.cmd: %1.sys imports what neither manifest lists & exit /b 1)
findstr /r /c:"msi4nt [0-9][0-9]* (c) 2026 Yeo Kheng Meng" "%OUT%\%1.sys" > nul || (echo build.cmd: %1.sys lacks the msi4nt signature & exit /b 1)
for %%F in ("%OUT%\%1.sys") do echo build.cmd: %VER% %1.sys, %%~zF bytes, in %OUT%
exit /b 0

rem :entry <token 1> <token 2> <token 3>: one line of link /dump /imports,
rem as test\build\run.cmd reads it
:entry
if not "%~3"=="" exit /b 0
if not "%~2"=="" goto entryname
if /i "%~1"=="Summary" set MOD=
if /i "%~1"=="ntoskrnl.exe" set MOD=ntoskrnl.exe
if /i "%~1"=="hal.dll" set MOD=HAL.dll
exit /b 0
:entryname
if "%MOD%"=="" exit /b 0
findstr /x /l /c:"%MOD%!%~2" "%LIBLIST%" > nul && exit /b 0
findstr /x /l /c:"%MOD%!%~2" "%GLUE%" > nul && exit /b 0
echo build.cmd: the image imports %MOD%!%~2, on neither list
set BAD=1
exit /b 0

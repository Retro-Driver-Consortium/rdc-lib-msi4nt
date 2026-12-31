@echo off
rem SPDX-License-Identifier: MPL-2.0
rem Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
rem calls.cmd - builds and runs test_calls.c, the host tests of whole public
rem calls, with Visual C++ 6.0 and the Windows 2000 DDK (MSVC6_ROOT,
rem DDK_ROOT; defaults under <repo>\tools), and once more for x64 with WDK
rem 7.1 (WDK71_ROOT) where that is found. The kernel routines the tests do
rem not reach stay unresolved, which the linker is told to accept.
rem   calls.cmd [directory of another msi4nt.h]
setlocal
for %%I in ("%~dp0..\..") do set ROOT=%%~fI
if "%MSVC6_ROOT%"=="" set MSVC6_ROOT=%ROOT%\tools\MSVC600
if "%DDK_ROOT%"=="" set DDK_ROOT=%ROOT%\tools\ntddk
set HDR=%ROOT%\src\include
if not "%~1"=="" set HDR=%~f1
set PATH=%MSVC6_ROOT%\VC98\Bin;%MSVC6_ROOT%\Common\MSDev98\Bin;%SystemRoot%\system32
set OUT=%ROOT%\out\host
if not exist "%OUT%" mkdir "%OUT%"
rem all of them run, whichever fails
set BAD=0
call :one calls "" || set BAD=1
call :one classic "/DMSI4NT_CLASSIC_NT" || set BAD=1
call :one enable "/DMSI4NT_CLASSIC_NT /DMSI4NT_PIC_ENABLE" || set BAD=1
call :one layer "/DTEST_LAYER" || set BAD=1
if not exist "%WDK71_ROOT%\bin\x86\amd64\cl.exe" (echo calls.cmd: no WDK 7.1 at WDK71_ROOT, x64 skipped& exit /b %BAD%)
call :x64 || set BAD=1
exit /b %BAD%

:x64
set PATH=%WDK71_ROOT%\bin\x86\amd64;%WDK71_ROOT%\bin\x86;%SystemRoot%\system32
cl /nologo /c /W3 /WX /O2 /GS- /D_AMD64_=1 /DAMD64 /D_WIN64 /D_WIN32_WINNT=0x0502 /DWINVER=0x0502 /DNTDDI_VERSION=0x05020100 /DNDEBUG /I"%HDR%" /I"%WDK71_ROOT%\inc\ddk" /I"%WDK71_ROOT%\inc\api" /I"%WDK71_ROOT%\inc\crt" "%~dp0test_calls.c" /Fo"%OUT%\test_x64.obj" || (echo calls.cmd: FAILED: the x64 test does not compile with "%HDR%\msi4nt.h"& exit /b 1)
link /nologo /subsystem:console,5.02 /machine:amd64 /force:unresolved /incremental:no /libpath:"%WDK71_ROOT%\lib\wnet\amd64" /libpath:"%WDK71_ROOT%\lib\crt\amd64" "%OUT%\test_x64.obj" msvcrt.lib kernel32.lib /out:"%OUT%\test_x64.exe" > "%OUT%\test_x64.link" || (type "%OUT%\test_x64.link" & exit /b 1)
"%OUT%\test_x64.exe"
exit /b

:one
cl /nologo /c /W3 /WX /Gz /O2 /Oy- /D_X86_=1 /Di386=1 /DSTD_CALL /DCONDITION_HANDLING=1 /DNT_UP=0 /DNT_INST=0 /DWIN32=100 /D_NT1X_=100 /DWINNT=1 /D_WIN32_WINNT=0x0500 /DDEVL=1 /DFPO=0 /DNDEBUG %~2 /I"%HDR%" /I"%DDK_ROOT%\inc\ddk" /I"%DDK_ROOT%\inc" /I"%MSVC6_ROOT%\VC98\Include" "%~dp0test_calls.c" /Fo"%OUT%\test_%1.obj" || exit /b 1
link /nologo /subsystem:console /force:unresolved /incremental:no /libpath:"%MSVC6_ROOT%\VC98\Lib" "%OUT%\test_%1.obj" libc.lib kernel32.lib /out:"%OUT%\test_%1.exe" > "%OUT%\test_%1.link" || (type "%OUT%\test_%1.link" & exit /b 1)
"%OUT%\test_%1.exe"

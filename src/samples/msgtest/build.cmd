rem SPDX-License-Identifier: MPL-2.0
@echo off
rem Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
rem build.cmd - builds msgtest.sys (default and hosted; on x86 also a legacy
rem build with the legs of the library's thread) for x86 with Visual
rem C++ 6.0 and the Windows 2000 DDK, and for amd64 with WDK 7.1 (x64 WNET).
rem
rem   build.cmd [x86|amd64]       (default x86)
rem
rem Kits (docs/contributing/build-and-test.md, "Toolchains"): MSVC6_ROOT
rem (default <repo>\tools\MSVC600), DDK_ROOT (default <repo>\tools\ntddk),
rem WDK71_ROOT (default <repo>\tools\WinDDK71). Output: <repo>\out\msgtest\<arch>\.
setlocal
set HERE=%~dp0
for %%I in ("%HERE%..\..\..") do set ROOT=%%~fI
if "%MSVC6_ROOT%"=="" set MSVC6_ROOT=%ROOT%\tools\MSVC600
if "%DDK_ROOT%"=="" set DDK_ROOT=%ROOT%\tools\ntddk
if "%WDK71_ROOT%"=="" set WDK71_ROOT=%ROOT%\tools\WinDDK71
set ARCH=%1
if "%ARCH%"=="" set ARCH=x86
set OUT=%ROOT%\out\msgtest\%ARCH%
if not exist "%OUT%" mkdir "%OUT%"
if /i "%ARCH%"=="x86" (
    call "%ROOT%\src\helper\build.cmd" || exit /b 1
    copy /y "%ROOT%\out\helper\x86\msi4hlpr.sys" "%OUT%\" > nul || exit /b 1
)
copy /y "%HERE%*.inf" "%OUT%\" > nul || exit /b 1
set INCS=/I"%ROOT%\src\include"
rem every supported configuration of the library first (test/build/run.cmd):
rem one that does not compile or link fails this build
call "%ROOT%\test\build\run.cmd" %ARCH% || exit /b 1
rem the developer guide's example driver, and the guides' quotes of it
call "%ROOT%\src\samples\guide\build.cmd" %ARCH% || exit /b 1

if /i "%ARCH%"=="amd64" goto amd64

set PATH=%MSVC6_ROOT%\VC98\Bin;%MSVC6_ROOT%\Common\MSDev98\Bin;%SystemRoot%\system32
set CFLAGS=/nologo /c /W3 /WX /Gz /O2 /Oy- /Gy /GF /Zl /D_X86_=1 /Di386=1 /DSTD_CALL /DCONDITION_HANDLING=1 /DNT_UP=0 /DNT_INST=0 /DWIN32=100 /D_NT1X_=100 /DWINNT=1 /D_WIN32_WINNT=0x0500 /DWIN32_LEAN_AND_MEAN=1 /DDEVL=1 /DFPO=0 /DNDEBUG %INCS% /I"%DDK_ROOT%\inc\ddk" /I"%DDK_ROOT%\inc" /I"%MSVC6_ROOT%\VC98\Include"
set LIBS="%DDK_ROOT%\libfre\i386\ntoskrnl.lib" "%DDK_ROOT%\libfre\i386\hal.lib"
set LFLAGS=/nologo /driver /subsystem:native,5.00 /entry:DriverEntry@8 /base:0x10000 /nodefaultlib /release /incremental:no /map
call :one msgtest "" || exit /b 1
call :one msgtesth "/DMSGTEST_HOSTED" || exit /b 1
rem msgtes2.sys: the same driver once more under another name, for the legs
rem with two drivers (design record 05, section 2.10); its console is port 403h
call :one msgtes2 "/DMSGTEST_PORT=0x403" || exit /b 1
rem msgbench.sys: the bench build for real machines (no port writes, the device's
rem registers never touched; docs/contributing/build-and-test.md, "The bench kit")
call :one msgbench "/DMSGTEST_BENCH" || exit /b 1
rem msgtesta.sys and msgtestb.sys: the default and the hosted build with the legs of
rem the library's thread (design record 01, section 11.10; the header's test hooks),
rem installed in a guest under the names and INFs of msgtest.sys and msgtesth.sys
call :one msgtesta "/DMSGTEST_THREAD_LEGS" || exit /b 1
call :one msgtestb "/DMSGTEST_HOSTED /DMSGTEST_THREAD_LEGS" || exit /b 1
rem msgtestq.sys: the hosted build with the two readings of roadmap Q3 (the
rem roll-back of a failed connect and the EOI leg; design record 01, section 2),
rem installed in a guest under the name of msgtest.sys; in no release
call :one msgtestq "/DMSGTEST_HOSTED /DMSGTEST_Q3_LEGS" || exit /b 1
rem msgtestl.sys: the library's legacy build (MSI4NT_CLASSIC_NT) with the legs of its
rem thread, for 2000 and XP (design record 01, section 7.5, point 9), installed
rem under the name and INF of msgtest.sys
call :one msgtestl "/DMSGTEST_LEGACY /DMSGTEST_THREAD_LEGS" || exit /b 1
rem msginst.exe, the in-guest installer (Win32 console, VC6 headers and libraries)
setlocal
set INCLUDE=%MSVC6_ROOT%\VC98\Include
set LIB=%MSVC6_ROOT%\VC98\Lib
cl /nologo /W3 /WX /O1 /Fo"%OUT%\msginst.obj" /Fe"%OUT%\msginst.exe" "%HERE%msginst.c" /link /subsystem:console,4.00 setupapi.lib advapi32.lib || exit /b 1
endlocal
echo build.cmd: x86 done in %OUT%
exit /b 0

:amd64
set WB=%WDK71_ROOT%\bin\x86\amd64
set PATH=%WB%;%WDK71_ROOT%\bin\x86;%SystemRoot%\system32
set CFLAGS=/nologo /c /W3 /WX /O2 /Gy /GF /Zl /GS- /D_AMD64_=1 /DAMD64 /D_WIN64 /D_WIN32_WINNT=0x0502 /DWINVER=0x0502 /DNTDDI_VERSION=0x05020100 /DNDEBUG %INCS% /I"%WDK71_ROOT%\inc\ddk" /I"%WDK71_ROOT%\inc\api" /I"%WDK71_ROOT%\inc\crt"
set LIBS="%WDK71_ROOT%\lib\wnet\amd64\ntoskrnl.lib" "%WDK71_ROOT%\lib\wnet\amd64\hal.lib"
set LFLAGS=/nologo /driver /subsystem:native,5.02 /entry:DriverEntry /base:0x10000 /nodefaultlib /release /incremental:no /map /machine:amd64
call :one msgtest "" || exit /b 1
call :one msgtesth "/DMSGTEST_HOSTED" || exit /b 1
rem msgtes2.sys: the same driver once more under another name, for the legs
rem with two drivers (design record 05, section 2.10); its console is port 403h
call :one msgtes2 "/DMSGTEST_PORT=0x403" || exit /b 1
call :one msgbench "/DMSGTEST_BENCH" || exit /b 1
rem msgtesta.sys and msgtestb.sys: the default and the hosted build with the legs of
rem the library's thread (design record 01, section 11.10; the header's test hooks),
rem installed in a guest under the names and INFs of msgtest.sys and msgtesth.sys
call :one msgtesta "/DMSGTEST_THREAD_LEGS" || exit /b 1
call :one msgtestb "/DMSGTEST_HOSTED /DMSGTEST_THREAD_LEGS" || exit /b 1
rem msgtestq.sys: the hosted build with the two readings of roadmap Q3 (the
rem roll-back of a failed connect and the EOI leg; design record 01, section 2),
rem installed in a guest under the name of msgtest.sys; in no release
call :one msgtestq "/DMSGTEST_HOSTED /DMSGTEST_Q3_LEGS" || exit /b 1
rem msginst.exe for XP x64 (a 32-bit installer cannot install a device there)
setlocal
cl /nologo /W3 /WX /O1 /MD /GS- /D_AMD64_=1 /DWIN32 /I"%WDK71_ROOT%\inc\api" /I"%WDK71_ROOT%\inc\crt" /Fo"%OUT%\msginst.obj" /Fe"%OUT%\msginst.exe" "%HERE%msginst.c" /link /subsystem:console,5.02 /machine:amd64 /libpath:"%WDK71_ROOT%\lib\wnet\amd64" /libpath:"%WDK71_ROOT%\lib\crt\amd64" setupapi.lib advapi32.lib kernel32.lib msvcrt.lib || exit /b 1
endlocal
echo build.cmd: amd64 done in %OUT%
exit /b 0

:one
cl %CFLAGS% %~2 /Fo"%OUT%\%1.obj" "%HERE%msgtest.c" || exit /b 1
link %LFLAGS% /out:"%OUT%\%1.sys" /map:"%OUT%\%1.map" "%OUT%\%1.obj" %LIBS% || exit /b 1
rem the library's signature must be in every image (docs/using/api.md, "The signature")
findstr /r /c:"msi4nt [0-9][0-9]* (c) 2026 Yeo Kheng Meng" "%OUT%\%1.sys" > nul || (echo build.cmd: %1.sys lacks the msi4nt signature & exit /b 1)
if /i "%ARCH%"=="x86" if /i not "%1"=="msgtestl" (
    link /dump /imports "%OUT%\%1.sys" > "%OUT%\%1.imports.txt" || exit /b 1
    "%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -ExecutionPolicy Bypass -File "%ROOT%\src\helper\check-imports.ps1" "%OUT%\%1.imports.txt" "%HERE%imports-x86.txt" -AllowSubset || exit /b 1
)
exit /b 0

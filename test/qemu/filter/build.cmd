@echo off
rem SPDX-License-Identifier: MPL-2.0
rem build.cmd - builds the TEST SCAFFOLDING of the lifecycle rows of test/qemu
rem (docs/contributing/build-and-test.md, "The test filter"): the lower filter
rem m4nflt.sys, its console program m4nfltc.exe, and the test builds of the two
rem function drivers the filter's rows install over it: msgsmplt.sys, the
rem samples' driver built from its own source with its opt-in trace at port
rem 403h, and msgtestt.sys, the test driver built from its own source. Each of
rem the two is built with M4NFLT_TEST_REQUIREMENTS, which compiles m4nreq.h of
rem this directory into it: the change of the device's resource requirements
rem that the filter's program asks for. This file is the only one that defines
rem that macro, and no other build has this directory on its include path. None
rem of the four is in a release; the rig stages them for its own rows only.
rem For x86 with Visual C++ 6.0 and the Windows 2000 DDK, for amd64 with
rem WDK 7.1 (x64 WNET), as the samples are built.
rem
rem   build.cmd [x86|amd64|all]       (default all)
rem
rem Kits (docs/contributing/build-and-test.md, "Toolchains"): MSVC6_ROOT,
rem DDK_ROOT, WDK71_ROOT. Output: <repo>\out\m4nflt\<arch>\.
setlocal
set HERE=%~dp0
for %%I in ("%HERE%..\..\..") do set ROOT=%%~fI
if "%MSVC6_ROOT%"=="" set MSVC6_ROOT=%ROOT%\tools\MSVC600
if "%DDK_ROOT%"=="" set DDK_ROOT=%ROOT%\tools\ntddk
if "%WDK71_ROOT%"=="" set WDK71_ROOT=%ROOT%\tools\WinDDK71
set WHAT=%1
if "%WHAT%"=="" set WHAT=all
if /i "%WHAT%"=="all" (
  call "%~f0" x86 || exit /b 1
  call "%~f0" amd64 || exit /b 1
  exit /b 0
)
set ARCH=%WHAT%
set OUT=%ROOT%\out\m4nflt\%ARCH%
if not exist "%OUT%" mkdir "%OUT%"
set SMPL=%ROOT%\src\samples\platform\msgsmpl.c
set TEST=%ROOT%\src\samples\msgtest\msgtest.c
set SINCS=/I"%ROOT%\src\include" /I"%ROOT%\src\samples\common"
rem the test builds only: the macro, and this directory for m4nreq.h
set TDEFS=/DM4NFLT_TEST_REQUIREMENTS /I"%HERE%."
if /i "%ARCH%"=="amd64" goto amd64
if /i not "%ARCH%"=="x86" (echo build.cmd: x86, amd64 or all & exit /b 1)

set PATH=%MSVC6_ROOT%\VC98\Bin;%MSVC6_ROOT%\Common\MSDev98\Bin;%SystemRoot%\system32
set CFLAGS=/nologo /c /W3 /WX /Gz /O2 /Oy- /Gy /GF /Zl /D_X86_=1 /Di386=1 /DSTD_CALL /DCONDITION_HANDLING=1 /DNT_UP=0 /DNT_INST=0 /DWIN32=100 /D_NT1X_=100 /DWINNT=1 /D_WIN32_WINNT=0x0500 /DWIN32_LEAN_AND_MEAN=1 /DDEVL=1 /DFPO=0 /DNDEBUG /I"%DDK_ROOT%\inc\ddk" /I"%DDK_ROOT%\inc" /I"%MSVC6_ROOT%\VC98\Include"
set LIBS="%DDK_ROOT%\libfre\i386\ntoskrnl.lib" "%DDK_ROOT%\libfre\i386\hal.lib"
set LFLAGS=/nologo /driver /subsystem:native,5.00 /entry:DriverEntry@8 /base:0x10000 /nodefaultlib /release /incremental:no
call :drivers || exit /b 1
setlocal
set INCLUDE=%MSVC6_ROOT%\VC98\Include
set LIB=%MSVC6_ROOT%\VC98\Lib
cl /nologo /W3 /WX /O1 /MT /I"%ROOT%\src\samples\common" /Fo"%OUT%\m4nfltc.obj" /Fe"%OUT%\m4nfltc.exe" "%HERE%m4nfltc.c" /link /subsystem:console,4.00 kernel32.lib advapi32.lib user32.lib setupapi.lib || exit /b 1
endlocal
goto done

:amd64
set WB=%WDK71_ROOT%\bin\x86\amd64
set PATH=%WB%;%WDK71_ROOT%\bin\x86;%SystemRoot%\system32
set CFLAGS=/nologo /c /W3 /WX /O2 /Gy /GF /Zl /GS- /D_AMD64_=1 /DAMD64 /D_WIN64 /D_WIN32_WINNT=0x0502 /DWINVER=0x0502 /DNTDDI_VERSION=0x05020100 /DNDEBUG /I"%WDK71_ROOT%\inc\ddk" /I"%WDK71_ROOT%\inc\api" /I"%WDK71_ROOT%\inc\crt"
set LIBS="%WDK71_ROOT%\lib\wnet\amd64\ntoskrnl.lib" "%WDK71_ROOT%\lib\wnet\amd64\hal.lib"
set LFLAGS=/nologo /driver /subsystem:native,5.02 /entry:DriverEntry /base:0x10000 /nodefaultlib /release /incremental:no /machine:amd64
call :drivers || exit /b 1
cl /nologo /W3 /WX /O1 /MD /GS- /D_AMD64_=1 /DWIN32 /I"%WDK71_ROOT%\inc\api" /I"%WDK71_ROOT%\inc\crt" /I"%ROOT%\src\samples\common" /Fo"%OUT%\m4nfltc.obj" /Fe"%OUT%\m4nfltc.exe" "%HERE%m4nfltc.c" /link /subsystem:console,5.02 /machine:amd64 /libpath:"%WDK71_ROOT%\lib\wnet\amd64" /libpath:"%WDK71_ROOT%\lib\crt\amd64" kernel32.lib advapi32.lib user32.lib setupapi.lib msvcrt.lib || exit /b 1

:done
echo build.cmd: %ARCH% done in %OUT%
exit /b 0

:drivers
cl %CFLAGS% /Fo"%OUT%\m4nflt.obj" "%HERE%m4nflt.c" || exit /b 1
link %LFLAGS% /out:"%OUT%\m4nflt.sys" "%OUT%\m4nflt.obj" %LIBS% || exit /b 1
rem the samples' driver with its trace and the test requirements: the same
rem source, two more macros
cl %CFLAGS% %SINCS% %TDEFS% -DMSGSMPL_TRACE=0x403 /Fo"%OUT%\msgsmplt.obj" "%SMPL%" || exit /b 1
link %LFLAGS% /out:"%OUT%\msgsmplt.sys" "%OUT%\msgsmplt.obj" %LIBS% || exit /b 1
rem the test driver with the test requirements: the same source, one more macro
cl %CFLAGS% %SINCS% %TDEFS% /Fo"%OUT%\msgtestt.obj" "%TEST%" || exit /b 1
link %LFLAGS% /out:"%OUT%\msgtestt.sys" "%OUT%\msgtestt.obj" %LIBS% || exit /b 1
exit /b 0

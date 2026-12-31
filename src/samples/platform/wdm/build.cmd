rem SPDX-License-Identifier: MPL-2.0
@echo off
rem Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
rem build.cmd - builds the samples' WDM driver msgsmpl.sys (the one source
rem ..\msgsmpl.c, without MSGSMPL_CLASSIC_NT) and, with a
rem program's name, that console program beside it: for x86 with Visual
rem C++ 6.0 and the Windows 2000 DDK, for amd64 with WDK 7.1 (x64 WNET).
rem With msgsoak it also builds msgsmp2.sys, the same driver once more with
rem its own copy of the library and its own device names, for msgsoak's
rem two drivers (design record 02, section 6), with msgsmp2.inf.
rem
rem   build.cmd [x86|amd64] [msginfo|msgping|msgsoak]  (default x86, the driver only)
rem
rem src\samples\msginfo\build.cmd, src\samples\msgping\build.cmd and
rem src\samples\msgsoak\build.cmd call it.
rem Kits (docs/contributing/build-and-test.md, "Toolchains"): MSVC6_ROOT,
rem DDK_ROOT, WDK71_ROOT. Output: <repo>\out\samples\<arch>\.
rem MSGSMPL_DEFS, when set, is added to the compiler options of msgsmpl.sys
rem (its opt-in trace: set MSGSMPL_DEFS=-DMSGSMPL_TRACE=0x403).
rem
rem The import manifest: every import of msgsmpl.sys and msgsmp2.sys must be
rem on imports-x86.txt for x86, or on the library and glue lists for amd64.
rem The x86 list includes both library and sample glue; amd64 keeps the
rem library and sample lists separate. An image built with
rem MSGSMPL_DEFS is a test build and is not checked.
setlocal
set HERE=%~dp0
for %%I in ("%HERE%..\..\..\..") do set ROOT=%%~fI
if "%MSVC6_ROOT%"=="" set MSVC6_ROOT=%ROOT%\tools\MSVC600
if "%DDK_ROOT%"=="" set DDK_ROOT=%ROOT%\tools\ntddk
if "%WDK71_ROOT%"=="" set WDK71_ROOT=%ROOT%\tools\WinDDK71
set ARCH=%1
if "%ARCH%"=="" set ARCH=x86
set PROG=%2
set OUT=%ROOT%\out\samples\%ARCH%
if not exist "%OUT%" mkdir "%OUT%"
if /i "%ARCH%"=="x86" (
    call "%ROOT%\src\helper\build.cmd" || exit /b 1
    copy /y "%ROOT%\out\helper\x86\msi4hlpr.sys" "%OUT%\" > nul || exit /b 1
)
set INCS=/I"%ROOT%\src\include" /I"%ROOT%\src\samples\common"
set SRC=%ROOT%\src\samples
set LIBLIST=%ROOT%\test\build\imports-default.txt
set GLUELIST=%HERE%imports-glue.txt
if /i "%ARCH%"=="amd64" goto amd64

set PATH=%MSVC6_ROOT%\VC98\Bin;%MSVC6_ROOT%\Common\MSDev98\Bin;%SystemRoot%\system32
set CFLAGS=/nologo /c /W3 /WX /Gz /O2 /Oy- /Gy /GF /Zl /D_X86_=1 /Di386=1 /DSTD_CALL /DCONDITION_HANDLING=1 /DNT_UP=0 /DNT_INST=0 /DWIN32=100 /D_NT1X_=100 /DWINNT=1 /D_WIN32_WINNT=0x0500 /DWIN32_LEAN_AND_MEAN=1 /DDEVL=1 /DFPO=0 /DNDEBUG %INCS% /I"%DDK_ROOT%\inc\ddk" /I"%DDK_ROOT%\inc" /I"%MSVC6_ROOT%\VC98\Include"
set LIBS="%DDK_ROOT%\libfre\i386\ntoskrnl.lib" "%DDK_ROOT%\libfre\i386\hal.lib"
rem Set the PE WDM driver flag and native subsystem version for NTKERN.
set LFLAGS=/nologo /driver:wdm /subsystem:native,1.10 /osversion:5.00 /entry:DriverEntry@8 /base:0x10000 /nodefaultlib /release /incremental:no /map
call :driver msgsmpl "%MSGSMPL_DEFS%" "%HERE%msgsmpl.inf" || exit /b 1
copy /y "%HERE%msp9x.inf" "%OUT%\" > nul || exit /b 1
if /i "%PROG%"=="msgsoak" call :driver msgsmp2 "/DMSGSMPL_SECOND" "%SRC%\msgsoak\msgsmp2.inf" || exit /b 1
if /i "%PROG%"=="msginfo" call :infod || exit /b 1
if "%PROG%"=="" goto done
set INCLUDE=%MSVC6_ROOT%\VC98\Include
set LIB=%MSVC6_ROOT%\VC98\Lib
cl /nologo /W3 /WX /O1 /MT /I"%ROOT%\src\samples\common" /Fo"%OUT%\%PROG%.obj" /Fe"%OUT%\%PROG%.exe" "%SRC%\%PROG%\%PROG%.c" /link /subsystem:console,4.00 kernel32.lib advapi32.lib version.lib setupapi.lib || exit /b 1
goto done

:amd64
set LIBLIST=%ROOT%\test\build\imports-default-amd64.txt
set GLUELIST=%HERE%imports-glue-amd64.txt
set WB=%WDK71_ROOT%\bin\x86\amd64
set PATH=%WB%;%WDK71_ROOT%\bin\x86;%SystemRoot%\system32
set CFLAGS=/nologo /c /W3 /WX /O2 /Gy /GF /Zl /GS- /D_AMD64_=1 /DAMD64 /D_WIN64 /D_WIN32_WINNT=0x0502 /DWINVER=0x0502 /DNTDDI_VERSION=0x05020100 /DNDEBUG %INCS% /I"%WDK71_ROOT%\inc\ddk" /I"%WDK71_ROOT%\inc\api" /I"%WDK71_ROOT%\inc\crt"
set LIBS="%WDK71_ROOT%\lib\wnet\amd64\ntoskrnl.lib" "%WDK71_ROOT%\lib\wnet\amd64\hal.lib"
set LFLAGS=/nologo /driver /subsystem:native,5.02 /entry:DriverEntry /base:0x10000 /nodefaultlib /release /incremental:no /map /machine:amd64
call :driver msgsmpl "%MSGSMPL_DEFS%" "%HERE%msgsmpl.inf" || exit /b 1
if /i "%PROG%"=="msgsoak" call :driver msgsmp2 "/DMSGSMPL_SECOND" "%SRC%\msgsoak\msgsmp2.inf" || exit /b 1
if /i "%PROG%"=="msginfo" call :infod || exit /b 1
if "%PROG%"=="" goto done
cl /nologo /W3 /WX /O1 /MD /GS- /D_AMD64_=1 /DWIN32 /I"%ROOT%\src\samples\common" /I"%WDK71_ROOT%\inc\api" /I"%WDK71_ROOT%\inc\crt" /Fo"%OUT%\%PROG%.obj" /Fe"%OUT%\%PROG%.exe" "%SRC%\%PROG%\%PROG%.c" /link /subsystem:console,5.02 /machine:amd64 /libpath:"%WDK71_ROOT%\lib\wnet\amd64" /libpath:"%WDK71_ROOT%\lib\crt\amd64" kernel32.lib advapi32.lib version.lib setupapi.lib msvcrt.lib || exit /b 1

:done
echo build.cmd: %ARCH% %PROG% done in %OUT%
exit /b 0

rem :driver <image> <compiler options> <its INF>
:driver
cl %CFLAGS% %~2 /Fo"%OUT%\%1.obj" "%HERE%..\msgsmpl.c" || exit /b 1
link %LFLAGS% /out:"%OUT%\%1.sys" /map:"%OUT%\%1.map" "%OUT%\%1.obj" %LIBS% || exit /b 1
rem the library's signature must be in every image (docs/using/api.md, "The signature")
findstr /r /c:"msi4nt [0-9][0-9]* (c) 2026 Yeo Kheng Meng" "%OUT%\%1.sys" > nul || (echo build.cmd: %1.sys lacks the msi4nt signature & exit /b 1)
copy /y "%~3" "%OUT%\" > nul
if not "%~2"=="" if /i not "%~2"=="/DMSGSMPL_SECOND" exit /b 0
link /dump /imports "%OUT%\%1.sys" > "%OUT%\%1.imports.txt" || (echo build.cmd: the imports of %1.sys cannot be listed & exit /b 1)
call :check "%OUT%\%1.imports.txt" || (echo build.cmd: %1.sys imports what neither the library list nor the glue list names & exit /b 1)
exit /b 0

rem msginfod.sys, the driver of msginfo.exe (no hardware, no INF). It is a
rem service and no WDM driver, so it does not get the WDM mark of the others:
rem XP does not stop a service whose image has it (error 1052), and the driver
rem would stay loaded after a run.
:infod
set LFLAGS=%LFLAGS:/driver:wdm=/driver%
cl %CFLAGS% /Fo"%OUT%\msginfod.obj" "%SRC%\msginfo\msginfod.c" || exit /b 1
link %LFLAGS% /out:"%OUT%\msginfod.sys" /map:"%OUT%\msginfod.map" "%OUT%\msginfod.obj" %LIBS% || exit /b 1
findstr /r /c:"msi4nt [0-9][0-9]* (c) 2026 Yeo Kheng Meng" "%OUT%\msginfod.sys" > nul || (echo build.cmd: msginfod.sys lacks the msi4nt signature & exit /b 1)
if /i "%ARCH%"=="x86" (
    link /dump /imports "%OUT%\msginfod.sys" > "%OUT%\msginfod.imports.txt" || exit /b 1
    call :check "%OUT%\msginfod.imports.txt" || exit /b 1
)
exit /b 0

rem :check <listing>: fails when the listing (link /dump /imports) names no
rem import, or one outside the selected manifests. Module names are compared in any case
rem (the loader does), routine names exactly (the loader does).
:check
if /i "%ARCH%"=="x86" (
    "%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -ExecutionPolicy Bypass -File "%ROOT%\src\helper\check-imports.ps1" "%~1" "%HERE%imports-x86.txt" -AllowSubset
    exit /b
)
set MOD=
set BAD=
set SEEN=
for /f "usebackq tokens=1,2,3" %%a in ("%~1") do call :entry "%%a" "%%b" "%%c"
if not defined SEEN (echo build.cmd: no import table read in %~1 & exit /b 1)
if defined BAD exit /b 1
exit /b 0

:entry
if not "%~3"=="" exit /b 0
if not "%~2"=="" goto entryname
if /i "%~1"=="Summary" set MOD=
if /i "%~x1"==".exe" set MOD=%~1
if /i "%~x1"==".dll" set MOD=%~1
if /i "%~1"=="ntoskrnl.exe" set MOD=ntoskrnl.exe
if /i "%~1"=="hal.dll" set MOD=HAL.dll
exit /b 0
:entryname
if not defined MOD exit /b 0
set SEEN=1
findstr /x /l /c:"%MOD%!%~2" "%LIBLIST%" > nul && exit /b 0
findstr /x /l /c:"%MOD%!%~2" "%GLUELIST%" > nul && exit /b 0
echo build.cmd: %MOD%!%~2 is on neither list
set BAD=1
exit /b 0

rem SPDX-License-Identifier: MPL-2.0
@echo off
rem Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
rem build.cmd - builds MSI4NT Monitor for Windows 2000 and XP and for XP x64
rem (docs/using/msi4nt-monitor.md): the driver msgdemo.sys and the program
rem M4NMON.EXE. For x86 the driver is built with Visual C++ 6.0 and the
rem Windows 2000 DDK (as ../msgtest/build.cmd does) and the program with
rem Visual C++ 6.0, and the host test of the xHCI code is built and run; for
rem amd64 both are built with WDK 7.1 (x64 WNET), as the samples'
rem platform/wdm/build.cmd does.
rem
rem   build.cmd [x86|amd64|all]               (default all)
rem   build.cmd [driver|program|host]         (one part of the x86 build)
rem
rem Kits (docs/contributing/build-and-test.md, "Toolchains"): MSVC6_ROOT
rem (default <repo>\tools\MSVC600), DDK_ROOT (default <repo>\tools\ntddk),
rem WDK71_ROOT (default <repo>\tools\WinDDK71).
rem Output: x86 in <repo>\out\demo\ (release) and <repo>\out\demo-qemu\ (the
rem driver also logs to QEMU's debug console, port E9h); amd64 in the amd64
rem subfolder of each.
setlocal
set HERE=%~dp0
for %%I in ("%HERE%..\..\..") do set ROOT=%%~fI
if "%MSVC6_ROOT%"=="" set MSVC6_ROOT=%ROOT%\tools\MSVC600
if "%DDK_ROOT%"=="" set DDK_ROOT=%ROOT%\tools\ntddk
if "%WDK71_ROOT%"=="" set WDK71_ROOT=%ROOT%\tools\WinDDK71
rem The monitor's title carries the header's version: the three version lines of msi4nt.h.
set VMAJ=
set VMIN=
set VPAT=
for /f "usebackq tokens=1,2,3" %%A in ("%ROOT%\src\include\msi4nt.h") do if "%%A"=="#define" (
    if "%%B"=="MSI4NT_VERSION_MAJOR" set VMAJ=%%C
    if "%%B"=="MSI4NT_VERSION_MINOR" set VMIN=%%C
    if "%%B"=="MSI4NT_VERSION_PATCH" set VPAT=%%C
)
for %%V in (VMAJ VMIN VPAT) do call :chkver %%V || exit /b 1
set VERDEF=/DMSIMON_VMAJOR=%VMAJ% /DMSIMON_VMINOR=%VMIN% /DMSIMON_VPATCH=%VPAT%
set ARCH=x86
set WHAT=%1
if "%WHAT%"=="" set WHAT=all
set OUT=%ROOT%\out\demo
set OUTQ=%ROOT%\out\demo-qemu
if not exist "%OUT%" mkdir "%OUT%"
if not exist "%OUTQ%" mkdir "%OUTQ%"
set PATH=%MSVC6_ROOT%\VC98\Bin;%MSVC6_ROOT%\Common\MSDev98\Bin;%SystemRoot%\system32;%SystemRoot%
if /i "%WHAT%"=="amd64" goto amd64
if /i "%WHAT%"=="host" goto host
if /i "%WHAT%"=="program" goto program

:driver
set CFLAGS=/nologo /c /W3 /WX /Gz /O2 /Oy- /Gy /GF /Zl /D_X86_=1 /Di386=1 /DSTD_CALL /DCONDITION_HANDLING=1 /DNT_UP=0 /DNT_INST=0 /DWIN32=100 /D_NT1X_=100 /DWINNT=1 /D_WIN32_WINNT=0x0500 /DWIN32_LEAN_AND_MEAN=1 /DDEVL=1 /DFPO=0 /DNDEBUG /I"%ROOT%\src\include" /I"%DDK_ROOT%\inc\ddk" /I"%DDK_ROOT%\inc" /I"%MSVC6_ROOT%\VC98\Include"
set LIBS="%DDK_ROOT%\libfre\i386\ntoskrnl.lib" "%DDK_ROOT%\libfre\i386\hal.lib"
set LFLAGS=/nologo /driver /subsystem:native,5.00 /entry:DriverEntry@8 /base:0x10000 /nodefaultlib /release /incremental:no /map
call :one "%OUT%" "" || exit /b 1
call :one "%OUTQ%" "/DMD_QEMU" || exit /b 1
copy /y "%HERE%nt-wdm\msgdemo.inf" "%OUT%\" > nul
copy /y "%HERE%nt-wdm\msgdemo.inf" "%OUTQ%\" > nul
copy /y "%HERE%nt-wdm\msgclean.cmd" "%OUT%\" > nul
copy /y "%HERE%nt-wdm\msgclean.cmd" "%OUTQ%\" > nul
if /i "%WHAT%"=="driver" goto done

:program
setlocal
set INCLUDE=%MSVC6_ROOT%\VC98\Include
set LIB=%MSVC6_ROOT%\VC98\Lib
cl /nologo /W3 /WX /O1 /MT %VERDEF% /Fo"%OUT%\msimon.obj" /Fe"%OUT%\M4NMON.EXE" "%HERE%common\msimon.c" /link /subsystem:windows,4.00 kernel32.lib user32.lib gdi32.lib comctl32.lib advapi32.lib || exit /b 1
endlocal
copy /y "%OUT%\M4NMON.EXE" "%OUTQ%\" > nul
if /i "%WHAT%"=="program" goto done

:host
setlocal
set INCLUDE=%MSVC6_ROOT%\VC98\Include
set LIB=%MSVC6_ROOT%\VC98\Lib
if not exist "%OUT%\host" mkdir "%OUT%\host"
cl /nologo /W3 /WX /Od /MT /DMSX_HOST_TEST /Fo"%OUT%\host\\" /Fe"%OUT%\host\msxtest.exe" "%HERE%test\msxtest.c" "%HERE%common\msxhci.c" || exit /b 1
"%OUT%\host\msxtest.exe" || exit /b 1
cl /nologo /W3 /WX /Od /MT /Fo"%OUT%\host\\" /Fe"%OUT%\host\msnaptest.exe" "%HERE%test\msnaptest.c" || exit /b 1
"%OUT%\host\msnaptest.exe" || exit /b 1
endlocal
if /i "%WHAT%"=="all" goto amd64
goto done

:amd64
set ARCH=amd64
set OUT=%ROOT%\out\demo\amd64
set OUTQ=%ROOT%\out\demo-qemu\amd64
if not exist "%OUT%" mkdir "%OUT%"
if not exist "%OUTQ%" mkdir "%OUTQ%"
set WB=%WDK71_ROOT%\bin\x86\amd64
set PATH=%WB%;%WDK71_ROOT%\bin\x86;%SystemRoot%\system32
set CFLAGS=/nologo /c /W3 /WX /O2 /Gy /GF /Zl /GS- /D_AMD64_=1 /DAMD64 /D_WIN64 /D_WIN32_WINNT=0x0502 /DWINVER=0x0502 /DNTDDI_VERSION=0x05020100 /DNDEBUG /I"%ROOT%\src\include" /I"%WDK71_ROOT%\inc\ddk" /I"%WDK71_ROOT%\inc\api" /I"%WDK71_ROOT%\inc\crt"
set LIBS="%WDK71_ROOT%\lib\wnet\amd64\ntoskrnl.lib" "%WDK71_ROOT%\lib\wnet\amd64\hal.lib"
set LFLAGS=/nologo /driver /subsystem:native,5.02 /entry:DriverEntry /base:0x10000 /nodefaultlib /release /incremental:no /map /machine:amd64
set ARCH=amd64
call :one "%OUT%" "" || exit /b 1
call :one "%OUTQ%" "/DMD_QEMU" || exit /b 1
copy /y "%HERE%nt-wdm\msgdemo.inf" "%OUT%\" > nul
copy /y "%HERE%nt-wdm\msgdemo.inf" "%OUTQ%\" > nul
copy /y "%HERE%nt-wdm\msgclean.cmd" "%OUT%\" > nul
copy /y "%HERE%nt-wdm\msgclean.cmd" "%OUTQ%\" > nul
cl /nologo /W3 /WX /O1 /MT /GS- /D_AMD64_=1 /DWIN32 %VERDEF% /I"%WDK71_ROOT%\inc\api" /I"%WDK71_ROOT%\inc\crt" /Fo"%OUT%\msimon.obj" /Fe"%OUT%\M4NMON.EXE" "%HERE%common\msimon.c" /link /subsystem:windows,5.02 /machine:amd64 /libpath:"%WDK71_ROOT%\lib\wnet\amd64" /libpath:"%WDK71_ROOT%\lib\crt\amd64" kernel32.lib user32.lib gdi32.lib comctl32.lib advapi32.lib || exit /b 1
copy /y "%OUT%\M4NMON.EXE" "%OUTQ%\" > nul

:done
echo build.cmd: %WHAT% done in %OUT%
exit /b 0

rem :one <out> <defines>: msgdemo.sys (x86 or amd64, by the variables set)
:one
cl %CFLAGS% %~2 /Fo"%~1\msgdemo.obj" "%HERE%nt-wdm\msgdemo.c" || exit /b 1
link %LFLAGS% /out:"%~1\msgdemo.sys" /map:"%~1\msgdemo.map" "%~1\msgdemo.obj" %LIBS% || exit /b 1
rem the library's signature must be in the image (docs/using/api.md, "The signature")
findstr /r /c:"msi4nt [0-9][0-9]* (c) 2026 Yeo Kheng Meng" "%~1\msgdemo.sys" > nul || (echo build.cmd: msgdemo.sys lacks the msi4nt signature & exit /b 1)
if /i not "%ARCH%"=="amd64" (
    link /dump /imports "%~1\msgdemo.sys" > "%~1\msgdemo.imports.txt" || exit /b 1
    "%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -ExecutionPolicy Bypass -File "%ROOT%\src\helper\check-imports.ps1" "%~1\msgdemo.imports.txt" "%HERE%imports-x86.txt" -AllowSubset || exit /b 1
)
exit /b 0
:chkver
rem %1 names VMAJ, VMIN or VPAT: it must be a number read from msi4nt.h.
call set "V=%%%1%%"
if "%V%"=="" (echo build.cmd: %1 not read from msi4nt.h & exit /b 1)
for /f "delims=0123456789" %%X in ("%V%") do (echo build.cmd: %1 is not a number: %V% & exit /b 1)
exit /b 0

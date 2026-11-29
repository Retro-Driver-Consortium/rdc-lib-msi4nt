rem SPDX-License-Identifier: MPL-2.0
@echo off
rem Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
rem build.cmd - compiles and links the developer guide's example driver,
rem msgguide.sys, for x86 with Visual C++ 6.0 and the Windows 2000 DDK and
rem for amd64 with WDK 7.1 (x64 WNET), with the flags of
rem src/samples/msgtest/build.cmd, then checks that every block the guides
rem quote from it is its text (test/guide/quotes.c). Either failing fails
rem the build.
rem
rem   build.cmd [x86|amd64|all]       (default all)
rem
rem Kits (docs/contributing/build-and-test.md, "Toolchains"): MSVC6_ROOT
rem (default <repo>\tools\MSVC600), DDK_ROOT (default <repo>\tools\ntddk),
rem WDK71_ROOT (default <repo>\tools\WinDDK71). Output: <repo>\out\guide\<arch>\.
setlocal
set HERE=%~dp0
for %%I in ("%HERE%..\..\..") do set ROOT=%%~fI
if "%MSVC6_ROOT%"=="" set MSVC6_ROOT=%ROOT%\tools\MSVC600
if "%DDK_ROOT%"=="" set DDK_ROOT=%ROOT%\tools\ntddk
if "%WDK71_ROOT%"=="" set WDK71_ROOT=%ROOT%\tools\WinDDK71
set ARCH=%1
if "%ARCH%"=="" set ARCH=all
if /i not "%ARCH%"=="x86" if /i not "%ARCH%"=="amd64" if /i not "%ARCH%"=="all" (echo build.cmd: unknown architecture %ARCH% & exit /b 1)
set INCS=/I"%ROOT%\src\include"
if /i "%ARCH%"=="amd64" goto amd64

setlocal
set OUT=%ROOT%\out\guide\x86
if not exist "%OUT%" mkdir "%OUT%"
set PATH=%MSVC6_ROOT%\VC98\Bin;%MSVC6_ROOT%\Common\MSDev98\Bin;%SystemRoot%\system32
set CFLAGS=/nologo /c /W3 /WX /Gz /O2 /Oy- /Gy /GF /Zl /D_X86_=1 /Di386=1 /DSTD_CALL /DCONDITION_HANDLING=1 /DNT_UP=0 /DNT_INST=0 /DWIN32=100 /D_NT1X_=100 /DWINNT=1 /D_WIN32_WINNT=0x0500 /DWIN32_LEAN_AND_MEAN=1 /DDEVL=1 /DFPO=0 /DNDEBUG %INCS% /I"%DDK_ROOT%\inc\ddk" /I"%DDK_ROOT%\inc" /I"%MSVC6_ROOT%\VC98\Include"
set LIBS="%DDK_ROOT%\libfre\i386\ntoskrnl.lib" "%DDK_ROOT%\libfre\i386\hal.lib"
set LFLAGS=/nologo /driver /subsystem:native,5.00 /entry:DriverEntry@8 /base:0x10000 /nodefaultlib /release /incremental:no
call :one msgguide "" || exit /b 1
rem msgguidt.sys: the same driver with the edu test device's routines
rem (src/samples/guide/test/gdtest.h), for the project's own test machines
call :one msgguidt "/DGD_TEST_DEVICE /I%HERE%test" || exit /b 1
copy /y "%HERE%test\msgguidt.inf" "%OUT%\" > nul
copy /y "%HERE%test\msgguids.inf" "%OUT%\" > nul
copy /y "%HERE%test\msgguidx.inf" "%OUT%\" > nul
rem the quote check, a host program
set INCLUDE=%MSVC6_ROOT%\VC98\Include
set LIB=%MSVC6_ROOT%\VC98\Lib
cl /nologo /W3 /WX /O1 /MT /Fo"%OUT%\quotes.obj" /Fe"%OUT%\quotes.exe" "%ROOT%\test\guide\quotes.c" > "%OUT%\quotes-build.log" || (type "%OUT%\quotes-build.log" & exit /b 1)
"%OUT%\quotes.exe" "%ROOT%" "%ROOT%\docs\using\developer-guide.md" "%ROOT%\docs\using\getting-started.md" || (echo build.cmd: a guide's quote is not the sample's text & exit /b 1)
echo build.cmd: x86 done in %OUT%
endlocal
if /i "%ARCH%"=="x86" exit /b 0

:amd64
set ARCH=amd64
set OUT=%ROOT%\out\guide\amd64
if not exist "%OUT%" mkdir "%OUT%"
set WB=%WDK71_ROOT%\bin\x86\amd64
set PATH=%WB%;%WDK71_ROOT%\bin\x86;%SystemRoot%\system32
set CFLAGS=/nologo /c /W3 /WX /O2 /Gy /GF /Zl /GS- /D_AMD64_=1 /DAMD64 /D_WIN64 /D_WIN32_WINNT=0x0502 /DWINVER=0x0502 /DNTDDI_VERSION=0x05020100 /DNDEBUG %INCS% /I"%WDK71_ROOT%\inc\ddk" /I"%WDK71_ROOT%\inc\api" /I"%WDK71_ROOT%\inc\crt"
set LIBS="%WDK71_ROOT%\lib\wnet\amd64\ntoskrnl.lib" "%WDK71_ROOT%\lib\wnet\amd64\hal.lib"
set LFLAGS=/nologo /driver /subsystem:native,5.02 /entry:DriverEntry /base:0x10000 /nodefaultlib /release /incremental:no /machine:amd64
call :one msgguide "" || exit /b 1
echo build.cmd: amd64 done in %OUT%
exit /b 0

:one
cl %CFLAGS% %~2 /Fo"%OUT%\%1.obj" "%HERE%msgguide.c" || exit /b 1
link %LFLAGS% /out:"%OUT%\%1.sys" /map:"%OUT%\%1.map" "%OUT%\%1.obj" %LIBS% || exit /b 1
rem the library's signature must be in the image (docs/using/api.md, "The signature")
findstr /r /c:"msi4nt [0-9][0-9]* (c) 2026 Yeo Kheng Meng" "%OUT%\%1.sys" > nul || (echo build.cmd: %1.sys lacks the msi4nt signature & exit /b 1)
if /i not "%ARCH%"=="amd64" (
    link /dump /imports "%OUT%\%1.sys" > "%OUT%\%1.imports.txt" || exit /b 1
    "%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -ExecutionPolicy Bypass -File "%ROOT%\src\helper\check-imports.ps1" "%OUT%\%1.imports.txt" "%HERE%imports-x86.txt" -AllowSubset || exit /b 1
)
exit /b 0

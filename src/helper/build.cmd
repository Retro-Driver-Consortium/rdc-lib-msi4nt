rem SPDX-License-Identifier: MPL-2.0
@echo off
rem Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
rem x86, Visual C++ 6.0 and the Windows 2000 DDK; set MSVC6_ROOT/DDK_ROOT.
setlocal
set HERE=%~dp0
for %%I in ("%HERE%..\..") do set ROOT=%%~fI
set TOOLS=%ROOT%\tools
if not exist "%TOOLS%" set TOOLS=D:\OneDrive\git-projects\msi4nt\tools
if "%MSVC6_ROOT%"=="" set MSVC6_ROOT=%TOOLS%\MSVC600
if "%DDK_ROOT%"=="" set DDK_ROOT=%TOOLS%\ntddk
if not "%~1"=="" if /i not "%~1"=="x86" exit /b 1
set OUT=%ROOT%\out\helper\x86
if not exist "%OUT%" mkdir "%OUT%"
set INCS=/I"%ROOT%\src\include"
set PATH=%MSVC6_ROOT%\VC98\Bin;%MSVC6_ROOT%\Common\MSDev98\Bin;%SystemRoot%\system32
set CFLAGS=/nologo /c /W3 /WX /Gz /O2 /Oy- /Gy /GF /Zl /D_X86_=1 /Di386=1 /DSTD_CALL /DCONDITION_HANDLING=1 /DNT_UP=0 /DNT_INST=0 /DWIN32=100 /D_NT1X_=100 /DWINNT=1 /D_WIN32_WINNT=0x0500 /DWIN32_LEAN_AND_MEAN=1 /DDEVL=1 /DFPO=0 /DNDEBUG %INCS% /I"%DDK_ROOT%\inc\ddk" /I"%DDK_ROOT%\inc" /I"%MSVC6_ROOT%\VC98\Include"
set LIBS="%DDK_ROOT%\libfre\i386\ntoskrnl.lib" "%DDK_ROOT%\libfre\i386\hal.lib"
set LFLAGS=/nologo /driver /subsystem:native,5.00 /entry:DriverEntry@8 /base:0x10000 /nodefaultlib /release /incremental:no /map
cl %CFLAGS% /Fo"%OUT%\msi4hlpr.obj" "%HERE%msi4hlpr.c" || exit /b 1
link %LFLAGS% /out:"%OUT%\msi4hlpr.sys" /map:"%OUT%\msi4hlpr.map" "%OUT%\msi4hlpr.obj" %LIBS% || exit /b 1
link /dump /imports "%OUT%\msi4hlpr.sys" > "%OUT%\msi4hlpr.imports.txt" || exit /b 1
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -ExecutionPolicy Bypass -File "%HERE%check-imports.ps1" "%OUT%\msi4hlpr.imports.txt" "%HERE%imports-helper.txt" || exit /b 1
copy /y "%HERE%msi4hlpr.inf" "%OUT%\" > nul || exit /b 1
echo build.cmd: x86 helper done in %OUT%
exit /b 0

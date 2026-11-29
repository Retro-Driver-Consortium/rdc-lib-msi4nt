@echo off
rem SPDX-License-Identifier: MPL-2.0
rem Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
rem build.cmd - builds msgsoak.exe and the samples' driver msgsmpl.sys it
rem talks to, with msgsmp2.sys (the same driver with its own copy of the
rem library, for msgsoak's two drivers) and msgsmp2.inf, for x86 and for
rem amd64, into <repo>\out\samples\<arch>\. Each driver's imports are
rem checked against its manifest (src\samples\platform\wdm\build.cmd).
rem
rem   build.cmd [x86|amd64|all]       (default all)
setlocal
set WHAT=%1
if "%WHAT%"=="" set WHAT=all
if /i not "%WHAT%"=="amd64" call "%~dp0..\platform\wdm\build.cmd" x86 msgsoak || exit /b 1
if /i not "%WHAT%"=="x86" call "%~dp0..\platform\wdm\build.cmd" amd64 msgsoak || exit /b 1
exit /b 0

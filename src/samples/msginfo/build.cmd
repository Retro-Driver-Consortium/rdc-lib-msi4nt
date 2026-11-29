@echo off
rem SPDX-License-Identifier: MPL-2.0
rem Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
rem build.cmd - builds msginfo.exe and the samples' driver msgsmpl.sys it
rem talks to, for x86 and for amd64, into <repo>\out\samples\<arch>\.
rem
rem   build.cmd [x86|amd64|all]       (default all)
setlocal
set WHAT=%1
if "%WHAT%"=="" set WHAT=all
if /i not "%WHAT%"=="amd64" call "%~dp0..\platform\wdm\build.cmd" x86 msginfo || exit /b 1
if /i not "%WHAT%"=="x86" call "%~dp0..\platform\wdm\build.cmd" amd64 msginfo || exit /b 1
exit /b 0

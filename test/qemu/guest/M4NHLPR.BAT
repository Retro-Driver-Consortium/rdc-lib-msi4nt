@echo off
rem SPDX-License-Identifier: MPL-2.0
rem Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
rem Make the lookup device available on the XP test overlay.
copy /y "%~dp0msi4hlpr.sys" "%SystemRoot%\System32\drivers\msi4hlpr.sys" > nul || exit /b 1
rem On XP sc can print a service error and still return success.
sc query msi4hlpr | find "SERVICE_NAME" > nul || sc create msi4hlpr type= kernel start= demand binPath= "%SystemRoot%\System32\drivers\msi4hlpr.sys"
sc start msi4hlpr
sc query msi4hlpr | find /i "RUNNING" > nul || exit /b 1
exit /b 0

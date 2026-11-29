@echo off
rem SPDX-License-Identifier: MPL-2.0
rem Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
rem
rem msgclean.cmd - what the MSI4NT Monitor demo's install leaves behind
rem (Windows XP; docs/using/msi4nt-monitor.md, "Removing it"). Run it as an
rem administrator after uninstalling every "MSI4NT Monitor demo" entry in
rem Device Manager. It deletes two things, and only when they are the demo's:
rem   - the CriticalDeviceDatabase entry pci#cc_0c0330, only when its Service
rem     value is exactly msgdemo (with it Windows gives the demo to the next
rem     xHCI controller it finds, without asking);
rem   - each %windir%\inf\oemN.inf that is a copy of msgdemo.inf (it names
rem     both msgdemo.sys and "msgdemo.inf - MSI4NT Monitor's driver"), and
rem     its oemN.pnf.
rem With "check" it deletes nothing and reports what is there.
rem Windows 2000 has no reg.exe unless its Support Tools are installed: there,
rem follow the page's steps with regedit.

setlocal
set CDB=HKLM\SYSTEM\CurrentControlSet\Control\CriticalDeviceDatabase\pci#cc_0c0330
set FOUND=0
set SVC=

for /f "tokens=2,*" %%a in ('reg query "%CDB%" /v Service 2^>nul ^| find /i "REG_SZ"') do set SVC=%%b
if /i not "%SVC%"=="msgdemo" goto infs
set FOUND=1
if /i "%1"=="check" (
    echo Still present: the CriticalDeviceDatabase entry pci#cc_0c0330 for msgdemo.
) else (
    reg delete "%CDB%" /f > nul && echo Deleted the CriticalDeviceDatabase entry pci#cc_0c0330 for msgdemo.
)

:infs
for /f "delims=" %%f in ('findstr /m /i /c:"msgdemo.sys" "%windir%\inf\oem*.inf" 2^>nul') do call :inf "%%f" %1
if "%FOUND%"=="0" echo Nothing of the demo's install is left.
endlocal
goto :eof

:inf
findstr /i /c:"msgdemo.inf - MSI4NT Monitor's driver" "%~1" > nul
if errorlevel 1 goto :eof
set FOUND=1
if /i "%2"=="check" (
    echo Still present: %~1
    goto :eof
)
del "%~1" && echo Deleted %~1
if exist "%~dpn1.pnf" del "%~dpn1.pnf" && echo Deleted %~dpn1.pnf
goto :eof

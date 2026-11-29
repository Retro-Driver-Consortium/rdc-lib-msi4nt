@echo off
rem SPDX-License-Identifier: MPL-2.0
rem Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
rem Run beside msgping.exe with the classic driver already loaded.
set M4NRCLM=1
:run
echo == reclaim run %M4NRCLM%
.\msgping.exe /isa /nofallback /w:1 > m4nrclm%M4NRCLM%.out 2>&1
if errorlevel 1 goto pingfail
type m4nrclm%M4NRCLM%.out
echo rc=0
"%SystemRoot%\System32\find.exe" "run 1: route ISA IRQ " < m4nrclm%M4NRCLM%.out > m4nrclm%M4NRCLM%.irq
if errorlevel 1 goto fail
"%SystemRoot%\System32\find.exe" "run 1: disconnect OK, release OK," < m4nrclm%M4NRCLM%.out > nul
if errorlevel 1 goto fail
"%SystemRoot%\System32\find.exe" "RESULT PASS" < m4nrclm%M4NRCLM%.out > nul
if errorlevel 1 goto fail
if "%M4NRCLM%"=="2" goto compare
set M4NRCLM=2
goto run
:compare
"%SystemRoot%\System32\fc.exe" /b m4nrclm1.irq m4nrclm2.irq > nul
if errorlevel 1 goto fail
goto pass
:pingfail
type m4nrclm%M4NRCLM%.out
echo rc=1
:fail
echo == reclaim verdict
echo M4NRCLM FAIL
echo rc=1
goto end
:pass
echo == reclaim verdict
echo M4NRCLM PASS
echo rc=0
:end
set M4NRCLM=

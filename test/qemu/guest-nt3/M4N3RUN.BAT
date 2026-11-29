@echo off
rem SPDX-License-Identifier: MPL-2.0
rem Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
rem M4N3RUN.BAT <transfer drive>: one run of m4nnt3.py on NT 3.51, 3.5 or
rem 3.1 (roadmap Phase 14; design record 11, section 10). M4NOUT.BAT on the
rem transfer disk sets TOKEN (the launch) and CELL (the driver image). The
rem control image and the driver loaded with m4nload (the driver kept
rem running), msgping six ways (the last 20000 triggers), then m4nevt,
rem each block to COM1 between
rem the launch markers. NT 3.x has no command extensions (no call :label,
rem set /a or for /l): the exit code is read with a chain of if errorlevel.
rem With SOAK=1 (a soak cell; design record 02, section 6.6) the driver is
rem started and kept as above, and in place of the control image and
rem msgping the msgsoak command lines of M4NSOAK.BAT run, which m4nnt3.py
rem writes onto the transfer disk, in c:\m4n (the disk load's file).
rem With RECLAIM=1, run M4NRCLM.BAT in c:\m4n after loading msgsmpl.
set O=COM1
set X=%1
if "%X%"=="" goto end
call %X%\M4NOUT.BAT
md c:\m4n
echo.>> %O%
echo M4N start %TOKEN% >> %O%
copy %X%\m4nload.exe c:\m4n > nul
copy %X%\m4nevt.exe c:\m4n > nul
copy %X%\%CELL%.sys %SystemRoot%\System32\drivers > nul
if "%SOAK%"=="1" goto soak
copy %X%\msgping.exe c:\m4n > nul
copy %X%\m4nctl.sys %SystemRoot%\System32\drivers > nul
echo == ver >> %O%
ver >> %O%
echo == m4nload m4nctl >> %O%
c:\m4n\m4nload m4nctl System32\drivers\m4nctl.sys > c:\m4n\out.txt 2>&1
set RC=none
if errorlevel 0 set RC=0
if errorlevel 1 set RC=1
if errorlevel 2 set RC=2
if errorlevel 3 set RC=3
if errorlevel 4 set RC=4
if errorlevel 5 set RC=5
if errorlevel 6 set RC=6
if errorlevel 7 set RC=7
if errorlevel 8 set RC=8
if errorlevel 9 set RC=9
if errorlevel 127 set RC=127
if errorlevel 255 set RC=255
echo rc=%RC% >> c:\m4n\out.txt
type c:\m4n\out.txt >> %O%
echo == m4nload %CELL% keep >> %O%
c:\m4n\m4nload %CELL% System32\drivers\%CELL%.sys keep > c:\m4n\out.txt 2>&1
set RC=none
if errorlevel 0 set RC=0
if errorlevel 1 set RC=1
if errorlevel 2 set RC=2
if errorlevel 3 set RC=3
if errorlevel 4 set RC=4
if errorlevel 5 set RC=5
if errorlevel 6 set RC=6
if errorlevel 7 set RC=7
if errorlevel 8 set RC=8
if errorlevel 9 set RC=9
if errorlevel 127 set RC=127
if errorlevel 255 set RC=255
echo rc=%RC% >> c:\m4n\out.txt
type c:\m4n\out.txt >> %O%
if "%RECLAIM%"=="1" goto reclaim
echo == msgping >> %O%
c:\m4n\msgping > c:\m4n\out.txt 2>&1
set RC=none
if errorlevel 0 set RC=0
if errorlevel 1 set RC=1
if errorlevel 2 set RC=2
if errorlevel 3 set RC=3
if errorlevel 4 set RC=4
if errorlevel 5 set RC=5
if errorlevel 6 set RC=6
if errorlevel 7 set RC=7
if errorlevel 8 set RC=8
if errorlevel 9 set RC=9
if errorlevel 127 set RC=127
if errorlevel 255 set RC=255
echo rc=%RC% >> c:\m4n\out.txt
type c:\m4n\out.txt >> %O%
echo == msgping /own >> %O%
c:\m4n\msgping /own > c:\m4n\out.txt 2>&1
set RC=none
if errorlevel 0 set RC=0
if errorlevel 1 set RC=1
if errorlevel 2 set RC=2
if errorlevel 3 set RC=3
if errorlevel 4 set RC=4
if errorlevel 5 set RC=5
if errorlevel 6 set RC=6
if errorlevel 7 set RC=7
if errorlevel 8 set RC=8
if errorlevel 9 set RC=9
if errorlevel 127 set RC=127
if errorlevel 255 set RC=255
echo rc=%RC% >> c:\m4n\out.txt
type c:\m4n\out.txt >> %O%
echo == msgping /own /nofallback >> %O%
c:\m4n\msgping /own /nofallback > c:\m4n\out.txt 2>&1
set RC=none
if errorlevel 0 set RC=0
if errorlevel 1 set RC=1
if errorlevel 2 set RC=2
if errorlevel 3 set RC=3
if errorlevel 4 set RC=4
if errorlevel 5 set RC=5
if errorlevel 6 set RC=6
if errorlevel 7 set RC=7
if errorlevel 8 set RC=8
if errorlevel 9 set RC=9
if errorlevel 127 set RC=127
if errorlevel 255 set RC=255
echo rc=%RC% >> c:\m4n\out.txt
type c:\m4n\out.txt >> %O%
echo == msgping /nofallback >> %O%
c:\m4n\msgping /nofallback > c:\m4n\out.txt 2>&1
set RC=none
if errorlevel 0 set RC=0
if errorlevel 1 set RC=1
if errorlevel 2 set RC=2
if errorlevel 3 set RC=3
if errorlevel 4 set RC=4
if errorlevel 5 set RC=5
if errorlevel 6 set RC=6
if errorlevel 7 set RC=7
if errorlevel 8 set RC=8
if errorlevel 9 set RC=9
if errorlevel 127 set RC=127
if errorlevel 255 set RC=255
echo rc=%RC% >> c:\m4n\out.txt
type c:\m4n\out.txt >> %O%
echo == msgping /isa >> %O%
c:\m4n\msgping /isa > c:\m4n\out.txt 2>&1
set RC=none
if errorlevel 0 set RC=0
if errorlevel 1 set RC=1
if errorlevel 2 set RC=2
if errorlevel 3 set RC=3
if errorlevel 4 set RC=4
if errorlevel 5 set RC=5
if errorlevel 6 set RC=6
if errorlevel 7 set RC=7
if errorlevel 8 set RC=8
if errorlevel 9 set RC=9
if errorlevel 127 set RC=127
if errorlevel 255 set RC=255
echo rc=%RC% >> c:\m4n\out.txt
type c:\m4n\out.txt >> %O%
echo == msgping /own /nofallback /n:20000 >> %O%
c:\m4n\msgping /own /nofallback /n:20000 > c:\m4n\out.txt 2>&1
set RC=none
if errorlevel 0 set RC=0
if errorlevel 1 set RC=1
if errorlevel 2 set RC=2
if errorlevel 3 set RC=3
if errorlevel 4 set RC=4
if errorlevel 5 set RC=5
if errorlevel 6 set RC=6
if errorlevel 7 set RC=7
if errorlevel 8 set RC=8
if errorlevel 9 set RC=9
if errorlevel 127 set RC=127
if errorlevel 255 set RC=255
echo rc=%RC% >> c:\m4n\out.txt
type c:\m4n\out.txt >> %O%
goto evt
:soak
copy %X%\msgsoak.exe c:\m4n > nul
echo == ver >> %O%
ver >> %O%
echo == m4nload %CELL% keep >> %O%
c:\m4n\m4nload %CELL% System32\drivers\%CELL%.sys keep > c:\m4n\out.txt 2>&1
set RC=none
if errorlevel 0 set RC=0
if errorlevel 1 set RC=1
if errorlevel 2 set RC=2
if errorlevel 3 set RC=3
if errorlevel 4 set RC=4
if errorlevel 5 set RC=5
if errorlevel 6 set RC=6
if errorlevel 7 set RC=7
if errorlevel 8 set RC=8
if errorlevel 9 set RC=9
if errorlevel 127 set RC=127
if errorlevel 255 set RC=255
echo rc=%RC% >> c:\m4n\out.txt
type c:\m4n\out.txt >> %O%
c:
cd \m4n
call %X%\M4NSOAK.BAT
goto evt
:reclaim
copy %X%\M4NRCLM.BAT c:\m4n > nul
c:
cd \m4n
call .\M4NRCLM.BAT > reclaim.txt 2>&1
type reclaim.txt >> %O%
:evt
echo == m4nevt >> %O%
c:\m4n\m4nevt > c:\m4n\out.txt 2>&1
set RC=none
if errorlevel 0 set RC=0
if errorlevel 1 set RC=1
if errorlevel 2 set RC=2
if errorlevel 3 set RC=3
if errorlevel 4 set RC=4
if errorlevel 5 set RC=5
if errorlevel 6 set RC=6
if errorlevel 7 set RC=7
if errorlevel 8 set RC=8
if errorlevel 9 set RC=9
if errorlevel 127 set RC=127
if errorlevel 255 set RC=255
echo rc=%RC% >> c:\m4n\out.txt
type c:\m4n\out.txt >> %O%
echo M4N done %TOKEN% >> %O%
:end

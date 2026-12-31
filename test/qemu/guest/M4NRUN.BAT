@echo off
rem SPDX-License-Identifier: MPL-2.0
rem M4NRUN.BAT: what a guest runs by itself at logon (C:\M4NAUTO.BAT calls it
rem from the transfer drive). It installs the samples' driver on the edu
rem device, then runs msginfo and msgping and writes each program's output
rem and exit code to what M4NOUT.BAT names: COM1, or for an image whose
rem system has no serial port under its HAL, the file RESULT.TXT on the small
rem disk m4nqemu.py attaches for it (the one with M4NDISK.TAG). m4nqemu.py
rem reads either from the emulator's side.
rem
rem One launch of the emulator is one run. M4NOUT.BAT carries the launch's
rem token; the first invocation makes the directory C:\m4n\lock-<token>, and
rem an invocation that finds it there (the batch started a second time in
rem the same launch, after or beside the first) writes one "M4N again" line
rem and does nothing else. Each invocation has an id of its own, in its
rem markers and in the name of its temporary file, so no two share a file.
rem The "M4N from" lines say when and by which command line an invocation
rem was started; they are for whoever reads a capture and are not compared.
rem A marker has exactly four fields (M4N, start, done or again, the token,
rem the id), and "M4N done" is the last line of a launch: m4nqemu.py takes
rem no run that has anything after it, an "M4N again" included, or a marker
rem of another form, so nothing here may add a field to one or write after
rem the done marker.
rem
rem The commands are the seven below, or for an image that has a list of its
rem own (cmds in images.ini) the lines of M4NCMDS.TXT on the transfer drive,
rem each run as one command in the same way.
set O=COM1
set TOKEN=none
set LOCKED=
set ID=%RANDOM%-%RANDOM%
md c:\m4n 2> nul
rem The port may not be there yet: after a change of HAL the system finds
rem its ports again, and that can take minutes of the first start.
set N=0
:w
if exist %~dp0M4NOUT.BAT call %~dp0M4NOUT.BAT
if "%O%"=="" goto w2
if defined LOCKED goto w1
md c:\m4n\lock-%TOKEN% 2> nul || goto again
set LOCKED=1
rem the lock must refuse a second taker, or it is no lock
md c:\m4n\lock-%TOKEN% 2> nul && goto nolock
:w1
echo M4N start %TOKEN% %ID% >> %O% && goto go
:w2
set /a N=N+1
if %N%==90 goto :eof
ping -n 6 127.0.0.1 > nul
goto w
:go
echo M4N from %ID% %TIME% %CMDCMDLINE% >> %O%
copy /y %~dp0*.* c:\m4n > nul
cd /d c:\m4n
if exist %~dp0M4NCMDS.TXT goto list
call :r msginst c:\m4n\msgsmpl.inf "PCI\VEN_1234&DEV_11E8&SUBSYS_11001AF4&REV_10"
call :r msginst -l "PCI\VEN_1234&DEV_11E8"
call :r msginfo
call :r msgping /own
call :r msgping /isa
call :r msgping
call :r msgping /nofallback
goto end
:list
for /f "usebackq delims=" %%c in ("%~dp0M4NCMDS.TXT") do call :r %%c
:end
echo M4N done %TOKEN% %ID% >> %O%
goto :eof
:again
echo M4N again %TOKEN% %ID% >> %O%
echo M4N from %ID% %TIME% %CMDCMDLINE% >> %O%
goto :eof
:nolock
echo M4N guard: a second md of the lock directory succeeded >> %O%
goto :eof
rem The disk of %O% can be away for a moment while Windows still finds its
rem devices ("The system cannot find the path specified" on the screen, and
rem the line was lost): each write is tried for up to a minute.
:r
set N=0
:r1
echo == %* >> %O% && goto r2
set /a N=N+1
if %N%==30 goto r2
ping -n 3 127.0.0.1 > nul
goto r1
:r2
%* > c:\m4n\t-%ID%.txt 2>&1
echo rc=%errorlevel% >> c:\m4n\t-%ID%.txt
set N=0
:r3
type c:\m4n\t-%ID%.txt >> %O% && goto :eof
set /a N=N+1
if %N%==30 goto :eof
ping -n 3 127.0.0.1 > nul
goto r3

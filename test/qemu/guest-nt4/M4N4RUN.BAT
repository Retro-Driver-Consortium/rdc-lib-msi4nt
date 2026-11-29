@echo off
rem SPDX-License-Identifier: MPL-2.0
rem M4N4RUN.BAT <transfer drive>: one cell of NT 4.0's load probe (design
rem record 01, section 7.2) or of its binding probe (section 7.4), run at
rem logon by M4N4AUTO.BAT. M4NOUT.BAT on the transfer disk sets TOKEN (the
rem launch's), CELL (the image's name) and LOADARG ("read" for a cell whose
rem device m4nload reads after the open, "keep" for the legacy sample
rem driver of design record 01, section 7.7, which m4nload starts and
rem leaves running for msgping.exe, run twice after it, as the system
rem reports the line and with /own; "soak" for a soak cell of roadmap Phase
rem 8, the same driver started and left running for the msgsoak.exe
rem command lines of M4NSOAK.BAT, which m4nprobe.py writes onto the
rem transfer disk from the cell's list in guest-nt4, each line of it the
rem command's echo, the command and a call back here with "rcout" for its
rem exit code and output; "none" for the others).
rem It copies the image to System32\drivers, writes the processor count the
rem system reports, starts the image with m4nload and prints the System
rem log's records of this start with m4nevt, each command's output and exit
rem code to COM1 in the blocks and between the markers of M4NRUN.BAT
rem (m4nqemu.py reads them the same way).
rem
rem Written for NT 4.0's command processor: no %RANDOM%, %TIME%,
rem %CMDCMDLINE% or %ERRORLEVEL%, which it does not have. The invocation's
rem id is the first number n for which C:\m4n\id-<token>-<n> could be made,
rem and the exit code is read with "if errorlevel" (:rc). An empty line
rem goes before the start marker: the port's first line holds what the
rem system's own detection sent to it.
set O=COM1
set X=%1
if "%X%"=="" goto end
if "%2"=="rcout" goto rcout
call %X%\M4NOUT.BAT
md c:\m4n 2> nul
md c:\m4n\lock-%TOKEN% 2> nul
if errorlevel 1 goto again
md c:\m4n\lock-%TOKEN% 2> nul
if not errorlevel 1 goto nolock
call :id
echo.>> %O%
echo M4N start %TOKEN% %ID% >> %O%
copy %X%\m4nload.exe c:\m4n > nul
copy %X%\m4nevt.exe c:\m4n > nul
copy %X%\%CELL%.sys %SystemRoot%\System32\drivers > nul
echo == processors >> %O%
echo NUMBER_OF_PROCESSORS %NUMBER_OF_PROCESSORS% > c:\m4n\t.txt
echo rc=0 >> c:\m4n\t.txt
type c:\m4n\t.txt >> %O%
if "%LOADARG%"=="read" goto read
if "%LOADARG%"=="keep" goto keep
if "%LOADARG%"=="soak" goto soak
echo == m4nload %CELL% System32\drivers\%CELL%.sys >> %O%
c:\m4n\m4nload %CELL% System32\drivers\%CELL%.sys > c:\m4n\t.txt 2>&1
goto loaded
:read
echo == m4nload %CELL% System32\drivers\%CELL%.sys read >> %O%
c:\m4n\m4nload %CELL% System32\drivers\%CELL%.sys read > c:\m4n\t.txt 2>&1
:loaded
call :rc
echo rc=%RC% >> c:\m4n\t.txt
type c:\m4n\t.txt >> %O%
goto evt
:keep
copy %X%\msgping.exe c:\m4n > nul
echo == m4nload %CELL% System32\drivers\%CELL%.sys keep >> %O%
c:\m4n\m4nload %CELL% System32\drivers\%CELL%.sys keep > c:\m4n\t.txt 2>&1
call :rc
echo rc=%RC% >> c:\m4n\t.txt
type c:\m4n\t.txt >> %O%
echo == msgping >> %O%
c:\m4n\msgping > c:\m4n\t.txt 2>&1
call :rc
echo rc=%RC% >> c:\m4n\t.txt
type c:\m4n\t.txt >> %O%
echo == msgping /own >> %O%
c:\m4n\msgping /own > c:\m4n\t.txt 2>&1
call :rc
echo rc=%RC% >> c:\m4n\t.txt
type c:\m4n\t.txt >> %O%
goto evt
:soak
copy %X%\msgsoak.exe c:\m4n > nul
echo == m4nload %CELL% System32\drivers\%CELL%.sys keep >> %O%
c:\m4n\m4nload %CELL% System32\drivers\%CELL%.sys keep > c:\m4n\t.txt 2>&1
call :rc
echo rc=%RC% >> c:\m4n\t.txt
type c:\m4n\t.txt >> %O%
c:
cd \m4n
call %X%\M4NSOAK.BAT %X%
:evt
echo == m4nevt >> %O%
c:\m4n\m4nevt > c:\m4n\t.txt 2>&1
call :rc
echo rc=%RC% >> c:\m4n\t.txt
type c:\m4n\t.txt >> %O%
echo M4N done %TOKEN% %ID% >> %O%
goto end
:again
call :id
echo M4N again %TOKEN% %ID% >> %O%
goto end
:nolock
echo M4N guard: a second md of the lock directory succeeded >> %O%
goto end
:rcout
rem the exit code and the output of the command M4NSOAK.BAT has just run
call :rc
echo rc=%RC% >> c:\m4n\t.txt
type c:\m4n\t.txt >> %O%
goto end
:id
set N=0
:id1
set /a N=N+1
if %N%==100 goto end
md c:\m4n\id-%TOKEN%-%N% 2> nul
if errorlevel 1 goto id1
set ID=%N%-1
goto end
:rc
rem RC is set to a word first: setting an undefined variable to nothing
rem is an error on NT 4.0, which would change the exit code read here
set RC=none
for /l %%n in (0,1,255) do if errorlevel %%n set RC=%%n
goto end
:end

@echo off
rem SPDX-License-Identifier: MPL-2.0
rem M4NPREP.BAT <hal> <hal in the cabinet> <kernel> <kernel in the cabinet>
rem Run once in a guest, from the transfer drive, when its prepared image is
rem made (m4nqemu.py prep). It does two things, both by the system's own means:
rem 1. C:\M4NAUTO.BAT and a value in the Run key, so that every later logon
rem    runs M4NRUN.BAT from the transfer drive when there is one.
rem 2. Unless <hal> is "-": the HAL (and, unless <kernel> is "-", the kernel)
rem    is expanded from the cabinets of the system's own driver cache, into a
rem    directory emptied first, and copied into system32 under the name
rem    given; boot.ini keeps every line it had and gets one more start entry,
rem    with /HAL= (and /KERNEL=), put first under [operating systems]: the
rem    loader starts the first entry that names the default path, and both
rem    name the same one. The one line changed is the menu's timeout, to 3
rem    seconds. The installed hal.dll and ntoskrnl.exe are not touched;
rem    boot.ini as it was is kept as C:\BOOT.M4N: a copy made here and
rem    compared with boot.ini byte for byte, or a C:\BOOT.M4N that is there
rem    already and compares equal to boot.ini as it is now. One that is
rem    there and differs is refused: it is not boot.ini as it was.
rem
rem The new boot.ini is made in C:\m4nini from findstr's numbered listing of
rem the old one (findstr /n "^" lists every line, a blank one and one that
rem begins with a semicolon included, which a FOR /F over the file itself
rem would pass over), and what was made is then checked for what it has to
rem be, by other means than it was made with: the alternate entry is there
rem once, byte for byte as written, on the line after [operating systems];
rem the timeout line is there once, on the line it was on, and is timeout=3;
rem and with those two lines taken out of the new file and the timeout line
rem out of the old one, the two are the same bytes (fc /b), so every other
rem line is a line boot.ini had, in its order, and none is missing or
rem changed. That last comparison is of two outputs of findstr, which ends
rem every line it writes with a line end and so would not show a last
rem line that had none; what makes it a statement about boot.ini's own
rem bytes is a check made before anything is written: the numbered listing,
rem written back line by line as the new file is written, must be boot.ini
rem byte for byte (fc /b against C:\BOOT.M4N). A boot.ini of which that
rem does not hold is refused there: one whose last line has no line end,
rem one with a line that begins with a colon, one with a line the listing
rem or echo does not carry over unchanged. None is normalised.
rem
rem boot.ini's attributes (system, hidden, read-only) are read first, from
rem attrib's own listing, cleared to read and write the file, and set again
rem as they were found, not as they are expected to be; attrib's exit code
rem is not relied on: after each change the listing is read again, and a
rem state that is not the wanted one is a failure. The batch never says
rem "done" with boot.ini's attributes other than it found them.
rem
rem Every step is checked. A step that fails before the new file is put in
rem place ends the batch with "M4N prep FAILED: <the step>" and leaves
rem boot.ini's contents as they were (its attributes are set again as they
rem were found, and the line says so when that could not be confirmed). The
rem last step, the copy over boot.ini and its comparison, is the one that
rem writes boot.ini: if that fails, the batch copies C:\BOOT.M4N back,
rem compares, and says in the same line whether boot.ini is as it was or
rem could not be put back.
rem
rem What the batch reports goes to what M4NOUT.BAT on the transfer drive
rem names, as M4NRUN.BAT's output does: COM1, or for a base that has no
rem serial port (prepout in images.ini) the file RESULT.TXT on the small
rem disk m4nqemu.py attaches. With nowhere to report to, nothing is done.
set O=COM1
if exist %~dp0M4NOUT.BAT call %~dp0M4NOUT.BAT
if "%O%"=="" goto :eof
echo M4N prep start >> %O%
ver > c:\m4nver.txt
type c:\m4nver.txt >> %O%
set HAL=%1
set ATTR=
set WHY=copying M4NAUTO.BAT to C:\
copy /y %~dp0M4NAUTO.BAT c:\M4NAUTO.BAT > nul || goto fail
fc /b %~dp0M4NAUTO.BAT c:\M4NAUTO.BAT > nul || goto fail
set WHY=adding the Run value
regedit /s %~dp0M4NAUTO.REG || goto fail
if exist c:\m4nrun.reg del c:\m4nrun.reg
regedit /e c:\m4nrun.reg "HKEY_LOCAL_MACHINE\SOFTWARE\Microsoft\Windows\CurrentVersion\Run"
type c:\m4nrun.reg | find /i "m4nauto" > nul || goto fail
if "%1"=="-" goto done
set DC=%SystemRoot%\Driver Cache\i386
set WHY=emptying the extraction directory C:\m4nhal
if exist c:\m4nhal rd /s /q c:\m4nhal
if exist c:\m4nhal goto fail
md c:\m4nhal || goto fail
set HALCAB=
set KRNCAB=
set XFAIL=
for %%c in (driver.cab sp1.cab sp2.cab sp3.cab sp4.cab) do if exist "%DC%\%%c" call :x "%DC%\%%c" %%c %2 %4
set WHY=expanding from the driver cache (expand reported an error for a file it wrote)
if defined XFAIL goto fail
set WHY=finding %2 in the driver cache's cabinets
if not defined HALCAB goto fail
set WHY=copying the HAL into system32 as %1
copy /y c:\m4nhal\%HALCAB%\%2 %SystemRoot%\system32\%1 > nul || goto fail
fc /b c:\m4nhal\%HALCAB%\%2 %SystemRoot%\system32\%1 > nul || goto fail
echo M4N prep: %SystemRoot%\system32\%1 is %2 of %HALCAB%.cab >> %O%
dir %SystemRoot%\system32\%1 | find /i "%1" >> %O%
set K=
if "%3"=="-" goto ini
set WHY=finding %4 in the driver cache's cabinets
if not defined KRNCAB goto fail
set WHY=copying the kernel into system32 as %3
copy /y c:\m4nhal\%KRNCAB%\%4 %SystemRoot%\system32\%3 > nul || goto fail
fc /b c:\m4nhal\%KRNCAB%\%4 %SystemRoot%\system32\%3 > nul || goto fail
echo M4N prep: %SystemRoot%\system32\%3 is %4 of %KRNCAB%.cab >> %O%
dir %SystemRoot%\system32\%3 | find /i "%3" >> %O%
set K= /KERNEL=%3
:ini
rem ---- before publication: boot.ini's contents are not written here
set WHY=emptying the work directory C:\m4nini
if exist c:\m4nini rd /s /q c:\m4nini
if exist c:\m4nini goto fail
md c:\m4nini || goto fail
set WHY=reading the attributes of boot.ini
if not exist c:\boot.ini goto fail
call :attr A0
if not defined A0 goto fail
set WHY=clearing the attributes of boot.ini, which were %A0%: they are not clear after it
set ATTR=1
attrib -s -h -r c:\boot.ini
call :attr A1
if not "%A1%"=="-" goto fail
set WHY=keeping boot.ini as C:\BOOT.M4N: a C:\BOOT.M4N is there already and is not boot.ini as it is now
if exist c:\boot.m4n fc /b c:\boot.ini c:\boot.m4n > nul || goto fail
set WHY=keeping boot.ini as C:\BOOT.M4N
if not exist c:\boot.m4n copy /y c:\boot.ini c:\boot.m4n > nul || goto fail
fc /b c:\boot.ini c:\boot.m4n > nul || goto fail
set WHY=reading boot.ini as it was: its numbered listing written back is not boot.ini byte for byte (a last line with no line end, a line that begins with a colon, or a line the listing or echo changes)
for /f "tokens=1* delims=:" %%a in ('findstr /n "^" c:\boot.m4n') do >> c:\m4nini\same.txt echo(%%b
if not exist c:\m4nini\same.txt goto fail
fc /b c:\boot.m4n c:\m4nini\same.txt > nul || goto fail
set WHY=finding the default= line of boot.ini
set ARC=
for /f "tokens=1,* delims==" %%a in ('findstr /b /i "default=" c:\boot.m4n') do set ARC=%%b
if "%ARC%"=="" goto fail
set WHY=reading boot.ini as it was: it must have one [operating systems] line and one timeout= line
set S1=
set SC=0
for /f "delims=:" %%n in ('findstr /n /b /i /l /c:"[operating systems]" c:\boot.m4n') do set S1=%%n& set /a SC=SC+1
if not "%SC%"=="1" goto fail
set T1=
set TC=0
for /f "delims=:" %%n in ('findstr /n /b /i "timeout=" c:\boot.m4n') do set T1=%%n& set /a TC=TC+1
if not "%TC%"=="1" goto fail
set WHY=reading boot.ini as it was: it already has an entry with /HAL=%HAL%
findstr /i /l /c:"/HAL=%HAL%" c:\boot.m4n > nul && goto fail
set WHY=writing the alternate entry
> c:\m4nini\alt.txt echo %ARC%="msi4nt %HAL%" /fastdetect /HAL=%HAL%%K%
if not exist c:\m4nini\alt.txt goto fail
set WHY=writing the new boot.ini
rem every line of the old file by its number: line T1 becomes the new
rem timeout, every other line is written as it is, and the alternate entry
rem follows line S1
for /f "tokens=1* delims=:" %%a in ('findstr /n "^" c:\boot.m4n') do (
  if "%%a"=="%T1%" >> c:\m4nini\boot.new echo timeout=3
  if not "%%a"=="%T1%" >> c:\m4nini\boot.new echo(%%b
  if "%%a"=="%S1%" type c:\m4nini\alt.txt >> c:\m4nini\boot.new
)
if not exist c:\m4nini\boot.new goto fail
set WHY=checking the new boot.ini: the alternate entry must be there once, as it was written
findstr /i /l /c:"/HAL=%HAL%" c:\m4nini\boot.new > c:\m4nini\alt2.txt
fc /b c:\m4nini\alt.txt c:\m4nini\alt2.txt > nul || goto fail
set WHY=checking the new boot.ini: the alternate entry must be the line after [operating systems]
set S2=
set SC=0
for /f "delims=:" %%n in ('findstr /n /b /i /l /c:"[operating systems]" c:\m4nini\boot.new') do set S2=%%n& set /a SC=SC+1
if not "%SC%"=="1" goto fail
if not "%S2%"=="%S1%" goto fail
set A2=
for /f "delims=:" %%n in ('findstr /n /i /l /c:"/HAL=%HAL%" c:\m4nini\boot.new') do set A2=%%n
set /a WANT=S1+1
if not "%A2%"=="%WANT%" goto fail
set WHY=checking the new boot.ini: the timeout line must be there once, on the line it was on, and read timeout=3 and nothing else
set T2=
set TC=0
for /f "delims=:" %%n in ('findstr /n /b /i "timeout=" c:\m4nini\boot.new') do set T2=%%n& set /a TC=TC+1
if not "%TC%"=="1" goto fail
set WANT=%T1%
if %T1% GTR %S1% set /a WANT=T1+1
if not "%T2%"=="%WANT%" goto fail
set T3=
for /f "delims=:" %%n in ('findstr /n /x /l /c:"timeout=3" c:\m4nini\boot.new') do set T3=%%n
if not "%T3%"=="%T2%" goto fail
set WHY=checking the new boot.ini: every other line must be a line boot.ini had, in its order, unchanged, and none missing
findstr /v /b /i "timeout=" c:\boot.m4n > c:\m4nini\old.txt
findstr /v /i /l /c:"/HAL=%HAL%" c:\m4nini\boot.new > c:\m4nini\new1.txt
findstr /v /b /i "timeout=" c:\m4nini\new1.txt > c:\m4nini\new2.txt
findstr /b /i /l /c:"[operating systems]" c:\m4nini\old.txt > nul || goto fail
fc /b c:\m4nini\old.txt c:\m4nini\new2.txt > nul || goto fail
set WHY=checking the new boot.ini: it must have one line more than boot.ini had, blank lines counted
set N1=
set N2=
for /f %%n in ('find /c /v "" ^< c:\boot.m4n') do set N1=%%n
for /f %%n in ('find /c /v "" ^< c:\m4nini\boot.new') do set N2=%%n
if "%N1%"=="" goto fail
set /a WANT=N1+1
if not "%N2%"=="%WANT%" goto fail
echo M4N prep: boot.ini had %N1% lines, each with its line end, the new one has %N2%: line %A2% is the alternate entry, line %T2% the timeout, the others compare equal >> %O%
rem ---- publication: the one step that writes boot.ini
set WHY=putting the new boot.ini in place (the copy over boot.ini, or its comparison)
copy /y c:\m4nini\boot.new c:\boot.ini > nul || goto unpub
fc /b c:\m4nini\boot.new c:\boot.ini > nul || goto unpub
set WHY=setting the attributes of boot.ini again as they were found, after the new boot.ini was put in place
call :reattr
if not defined AOK goto fail
set ATTR=
echo M4N prep: the attributes of boot.ini were %A0%, were cleared, and are %A1% again >> %O%
echo M4N prep: boot.ini as it was: >> %O%
type c:\boot.m4n >> %O%
echo M4N prep: boot.ini now: >> %O%
type c:\boot.ini >> %O%
:done
echo M4N prep done >> %O%
goto :eof
:unpub
rem the publication itself failed: boot.ini may hold anything now. What it
rem was is put back and compared, and the line says which of the two it is.
copy /y c:\boot.m4n c:\boot.ini > nul
fc /b c:\boot.m4n c:\boot.ini > nul && set WHY=%WHY%; boot.ini was then put back from C:\BOOT.M4N and compares equal to it
fc /b c:\boot.m4n c:\boot.ini > nul || set WHY=%WHY%; boot.ini could NOT be put back from C:\BOOT.M4N: it is not what it was, and this image must not be used
:fail
if not defined ATTR goto fail1
call :reattr
if not defined AOK set WHY=%WHY%; and the attributes of boot.ini could not be set again as they were found: %A0% wanted, %A1% there
:fail1
echo M4N prep FAILED: %WHY% >> %O%
goto :eof
:attr
rem :attr <variable>: the system, hidden and read-only attributes of boot.ini
rem as attrib lists them, as a word in the variable: "-" and then S, H, R for
rem those that are set. The variable stays undefined when the listing gives
rem no line to read. The letters stand before the path in attrib's line;
rem what is read is the line up to its first colon, less the drive's letter.
set %1=
set AL=
for /f "tokens=1 delims=:" %%a in ('attrib c:\boot.ini') do set AL=%%a
if not defined AL goto :eof
set AL=%AL:~0,-1%
set AW=-
echo x%AL%| find "S" > nul && set AW=%AW%S
echo x%AL%| find "H" > nul && set AW=%AW%H
echo x%AL%| find "R" > nul && set AW=%AW%R
set %1=%AW%
goto :eof
:reattr
rem sets the attributes read at the start (A0) again and reads them back
rem (A1); AOK is defined only when they are then the same
set AOK=
set AA=
echo x%A0%| find "S" > nul && set AA=%AA% +s
echo x%A0%| find "H" > nul && set AA=%AA% +h
echo x%A0%| find "R" > nul && set AA=%AA% +r
if defined AA attrib%AA% c:\boot.ini
call :attr A1
if "%A1%"=="%A0%" set AOK=1
goto :eof
:x
rem :x <cabinet> <its name> <hal in the cabinet> <kernel in the cabinet or ->
rem expands into a directory of the cabinet's own, new and empty; the later
rem cabinet that holds a file is the one it is taken from
md c:\m4nhal\%~n2 || set XFAIL=1
expand %1 -F:%3 c:\m4nhal\%~n2 > c:\m4nhal\%~n2-hal.txt 2>&1
set E=%errorlevel%
if exist c:\m4nhal\%~n2\%3 set HALCAB=%~n2
if exist c:\m4nhal\%~n2\%3 echo M4N prep: %3 expanded from the driver cache's %2, expand returned %E% >> %O%
if exist c:\m4nhal\%~n2\%3 if not "%E%"=="0" set XFAIL=1
if "%4"=="-" goto :eof
expand %1 -F:%4 c:\m4nhal\%~n2 > c:\m4nhal\%~n2-krn.txt 2>&1
set E=%errorlevel%
if exist c:\m4nhal\%~n2\%4 set KRNCAB=%~n2
if exist c:\m4nhal\%~n2\%4 echo M4N prep: %4 expanded from the driver cache's %2, expand returned %E% >> %O%
if exist c:\m4nhal\%~n2\%4 if not "%E%"=="0" set XFAIL=1
goto :eof

@echo off
rem SPDX-License-Identifier: MPL-2.0
rem M4NBIND.BAT <image>: one start of a binding probe (design record 01, section
rem 7.4; test/build/bind.c) on 2000 or XP, as M4N4RUN.BAT starts one on NT 4.0:
rem the image copied to System32\drivers, the processor count the system reports,
rem then m4nload, which starts the image, reads its device and stops and deletes
rem the service; its exit code is this batch's.
copy /y c:\m4n\%1.sys %SystemRoot%\System32\drivers > nul
echo NUMBER_OF_PROCESSORS %NUMBER_OF_PROCESSORS%
c:\m4n\m4nload %1 System32\drivers\%1.sys read

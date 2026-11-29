@echo off
rem SPDX-License-Identifier: MPL-2.0
rem M4N4AUTO.BAT: put by m4nprobe.py into the Startup folder of All Users of
rem an NT 4.0 variant image, so that every logon runs M4N4RUN.BAT from the
rem transfer disk when one is attached, with that disk's letter.
for %%d in (D E F G H) do if exist %%d:\M4N4RUN.BAT call %%d:\M4N4RUN.BAT %%d:

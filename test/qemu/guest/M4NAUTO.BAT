@echo off
rem SPDX-License-Identifier: MPL-2.0
rem C:\M4NAUTO.BAT in a prepared image: run at every logon (the Run key),
rem it starts M4NRUN.BAT from the transfer drive when one is attached.
for %%d in (D E F G) do if exist %%d:\M4NRUN.BAT call %%d:\M4NRUN.BAT

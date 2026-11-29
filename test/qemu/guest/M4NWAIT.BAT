@echo off
rem SPDX-License-Identifier: MPL-2.0
rem M4NWAIT.BAT <seconds>: waits, and writes nothing. For a command list that
rem has to let the system finish something before its next command.
ping -n %1 127.0.0.1 > nul

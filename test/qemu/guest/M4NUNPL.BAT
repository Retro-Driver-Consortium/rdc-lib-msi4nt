@echo off
rem SPDX-License-Identifier: MPL-2.0
rem M4NUNPL.BAT <seconds>: waits, and writes nothing, while the host asks the
rem emulator to unplug the edu device: m4nqemu.py does that when the batch begins
rem this command, for an image whose "unplug" names it (images.ini).
ping -n %1 127.0.0.1 > nul

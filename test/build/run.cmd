@echo off
rem SPDX-License-Identifier: MPL-2.0
rem Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
rem run.cmd - compiles and links the library in every supported
rem configuration (test/build/configs.c; the hosted ones after ntddk.h
rem and again after wdm.h, which is enough for them), for x86 with Visual
rem C++ 6.0 and the Windows 2000 DDK and for amd64 with WDK 7.1 (x64 WNET),
rem with the flags of src/samples/msgtest/build.cmd, and checks each
rem image's imports against the library's list for that build
rem (imports-default.txt, imports-default-amd64.txt, imports-hosted.txt,
rem imports-caller.txt, imports-caller-amd64.txt, imports-classic.txt, the
rem lists of docs/using/integration.md, "Imports"). Each configuration
rem is built twice, as C and as C++ (/TP; the C++ image's name ends in
rem _cpp), and both images are held to the same list; the declarations
rem alone (CONFIGS_DECLARATIONS_ONLY) are compiled, not linked, in both
rem languages for the default, hosted and (on x86) classic builds. The
rem first configuration that does not compile or link (/opt:noref keeps every
rem routine, so every import must resolve), or that imports anything
rem not on its list (a compiler helper such as _allmul, a memset), fails
rem the run. Every x86 WDM build (default or hosted) compiles class 4.
rem The PIC path is included unless MSI4NT_NO_PIC_MODE (design record 14).
rem
rem   run.cmd [x86|amd64|nt4|all]   (default all: x86 and amd64)
rem
rem nt4 builds, instead, the NT 4.0 load probe of design record 01, section
rem 7 (probe.c: the control with the NT 4.0 DDK, and the probe with the NT
rem 4.0 DDK and again with the Windows 2000 DDK, and the two name probes of
rem section 7.3), the binding probe of section 7.4 (bind.c: m4nbind.sys with
rem the NT 4.0 DDK, m4nbinq.sys with the Windows 2000 DDK), the program
rem that starts them in a guest (m4nload.c) and the one that prints the
rem guest's System log of that start (m4nevt.c), and
rem checks each image's imports exactly against its manifest; it is not
rem part of all, and it runs nothing.
rem
rem check-98.py <imports list> <wdm9x.csv> checks the 98 FE/SE and ME floor.
rem check-exports.py is the separate proof against the four systems' own
rem kernel and HAL export tables; run it separately, never from this file.
rem Kits as in build.cmd: MSVC6_ROOT, DDK_ROOT, WDK71_ROOT, and for nt4
rem NT4DDK_ROOT (defaults under <repo>\tools). Output:
rem <repo>\out\configs\<arch>\.
setlocal
set HERE=%~dp0
for %%I in ("%HERE%..\..") do set ROOT=%%~fI
if "%MSVC6_ROOT%"=="" set MSVC6_ROOT=%ROOT%\tools\MSVC600
if "%DDK_ROOT%"=="" set DDK_ROOT=%ROOT%\tools\ntddk
if "%WDK71_ROOT%"=="" set WDK71_ROOT=%ROOT%\tools\WinDDK71
if "%NT4DDK_ROOT%"=="" set NT4DDK_ROOT=%ROOT%\tools\nt4ddk
set IMAGES=0
set DECLARATIONS=0
set REFUSALS=0
set ARCH=%1
if "%ARCH%"=="" set ARCH=all
set INCS=/I"%ROOT%\src\include"
rem the import check itself first, on two fixed listings: a module name in
rem another case passes, a routine name in another case does not (a PE
rem import is found by its exact spelling)
set QUIET=1
call :check "%HERE%fixture-module-case.txt" "%HERE%imports-hosted.txt" || (echo run.cmd: the import check refuses fixture-module-case.txt & exit /b 1)
call :check "%HERE%fixture-routine-case.txt" "%HERE%imports-hosted.txt" && (echo run.cmd: the import check passes fixture-routine-case.txt & exit /b 1)
set QUIET=
rem the name check (noname.c), built for the host with Visual C++ 6.0: an
rem image without MSI4NT_CALLER_AFFINITY holds no reference to the revert
rem routine, as an import or as a resolver's string, and one with it does
set CHK=%ROOT%\out\configs\noname.exe
if not exist "%ROOT%\out\configs" mkdir "%ROOT%\out\configs"
setlocal
set PATH=%MSVC6_ROOT%\VC98\Bin;%MSVC6_ROOT%\Common\MSDev98\Bin;%SystemRoot%\system32
set INCLUDE=%MSVC6_ROOT%\VC98\Include
set LIB=%MSVC6_ROOT%\VC98\Lib
cl /nologo /W3 /WX "%HERE%noname.c" /Fo"%ROOT%\out\configs\noname.obj" /Fe"%CHK%" > nul || (echo run.cmd: noname.c does not build & exit /b 1)
endlocal
if /i "%ARCH%"=="nt4" goto nt4
if /i "%ARCH%"=="amd64" goto amd64
if /i not "%ARCH%"=="x86" if /i not "%ARCH%"=="all" (echo run.cmd: unknown architecture %ARCH% & exit /b 1)

setlocal
set DEFAULT_LIST=default
set OUT=%ROOT%\out\configs\x86
if not exist "%OUT%" mkdir "%OUT%"
set PATH=%MSVC6_ROOT%\VC98\Bin;%MSVC6_ROOT%\Common\MSDev98\Bin;%SystemRoot%\system32
set CFLAGS=/nologo /c /W3 /WX /Gz /O2 /Oy- /Gy /GF /Zl /D_X86_=1 /Di386=1 /DSTD_CALL /DCONDITION_HANDLING=1 /DNT_UP=0 /DNT_INST=0 /DWIN32=100 /D_NT1X_=100 /DWINNT=1 /D_WIN32_WINNT=0x0500 /DWIN32_LEAN_AND_MEAN=1 /DDEVL=1 /DFPO=0 /DNDEBUG %INCS% /I"%DDK_ROOT%\inc\ddk" /I"%DDK_ROOT%\inc" /I"%MSVC6_ROOT%\VC98\Include"
set LIBS="%DDK_ROOT%\libfre\i386\ntoskrnl.lib" "%DDK_ROOT%\libfre\i386\hal.lib"
set LFLAGS=/nologo /driver /subsystem:native,5.00 /entry:DriverEntry@8 /base:0x10000 /nodefaultlib /release /incremental:no /opt:noref
call :decl decl "" || exit /b 1
call :decl declnopic "/DMSI4NT_NO_PIC_MODE" || exit /b 1
call :decl declhosted "/DMSI4NT_LOADS_ON_9X /DMSI4NT_NO_NATIVE" || exit /b 1
call :decl declhostedw "/DMSI4NT_LOADS_ON_9X /DMSI4NT_NO_NATIVE /DCONFIGS_WDM_H" || exit /b 1
call :decl declhostedpic "/DMSI4NT_LOADS_ON_9X /DMSI4NT_NO_NATIVE /DMSI4NT_PIC_MODE" || exit /b 1
call :decl declhostedpicw "/DMSI4NT_LOADS_ON_9X /DMSI4NT_NO_NATIVE /DMSI4NT_PIC_MODE /DCONFIGS_WDM_H" || exit /b 1
call :decl declclassic "/DMSI4NT_CLASSIC_NT" || exit /b 1
call :one default "" default || exit /b 1
call :one nopic "/DMSI4NT_NO_PIC_MODE" default || exit /b 1
call :one nonative "/DMSI4NT_NO_NATIVE" default || exit /b 1
call :one nopublish "/DMSI4NT_NO_PUBLISH" default || exit /b 1
call :one nohistory "/DMSI4NT_NO_HISTORY" default || exit /b 1
call :both hosted "/DMSI4NT_LOADS_ON_9X /DMSI4NT_NO_NATIVE" hosted || exit /b 1
rem design record 14: the WDM build (default or hosted) compiles the path
rem by default; opting out changes neither build's import list
call :both hostednopic "/DMSI4NT_LOADS_ON_9X /DMSI4NT_NO_NATIVE /DMSI4NT_NO_PIC_MODE" hosted || exit /b 1
call :both hostedpic "/DMSI4NT_LOADS_ON_9X /DMSI4NT_NO_NATIVE /DMSI4NT_PIC_MODE" hosted || exit /b 1
rem One classic image for NT 3.1 through 4.0, with exact import lists.
call :one classic "/DMSI4NT_CLASSIC_NT" classic || exit /b 1
call :one classicnopub "/DMSI4NT_CLASSIC_NT /DMSI4NT_NO_PUBLISH" classic-nopub || exit /b 1
call :one classicnohist "/DMSI4NT_CLASSIC_NT /DMSI4NT_NO_HISTORY" classic || exit /b 1
call :one classicnopic "/DMSI4NT_CLASSIC_NT /DMSI4NT_NO_PIC_MODE" classic || exit /b 1
call :one classicen "/DMSI4NT_CLASSIC_NT /DMSI4NT_PIC_ENABLE" classic || exit /b 1
call :one classicnote "/DMSI4NT_CLASSIC_NT /DMSI4NT_TEST_BUILD /DMSI4NT_TEST_PIC_NOTE_PORT=0xE9" classic || exit /b 1
call :one classiclegacy "/DMSI4NT_LEGACY_NT" classic || exit /b 1
call :one classicnt35 "/DMSI4NT_CLASSIC_NT /DMSI4NT_NT35" classic || exit /b 1
call :one classicnt31 "/DMSI4NT_CLASSIC_NT /DMSI4NT_NT31" classic || exit /b 1
call :one classicpic "/DMSI4NT_CLASSIC_NT /DMSI4NT_PIC_MODE" classic || exit /b 1
call :one classicold "/DMSI4NT_LEGACY_NT /DMSI4NT_NT35 /DMSI4NT_NT31 /DMSI4NT_PIC_MODE" classic || exit /b 1
call :both hostedold "/DMSI4NT_HOSTED /DMSI4NT_NO_NATIVE" hosted || exit /b 1
for %%N in (hostedold hostedold_cpp hostedoldw hostedoldw_cpp) do call :sameimports %%N hosted || exit /b 1
call :nocompile nt35wdm "/DMSI4NT_NT35" || exit /b 1
call :refusal nt35wdm "MSI4NT_NT35 is for the classic build" || exit /b 1
call :nocompile nt31wdm "/DMSI4NT_NT31" || exit /b 1
call :refusal nt31wdm "MSI4NT_NT31 is for the classic build" || exit /b 1
call :nocompile enablewdm "/DMSI4NT_PIC_ENABLE" || exit /b 1
call :refusal enablewdm "MSI4NT_PIC_ENABLE is for the classic PIC-mode path only" || exit /b 1
call :nocompile enablenopic "/DMSI4NT_CLASSIC_NT /DMSI4NT_PIC_ENABLE /DMSI4NT_NO_PIC_MODE" || exit /b 1
call :refusal enablenopic "MSI4NT_PIC_ENABLE is for the PIC-mode path, which MSI4NT_NO_PIC_MODE leaves out" || exit /b 1
call :nocompile softoffalone "/DMSI4NT_CLASSIC_NT /DMSI4NT_PIC_ENABLE /DMSI4NT_TEST_PIC_SOFTOFF=1" || exit /b 1
call :refusal softoffalone "MSI4NT_TEST_PIC_SOFTOFF is for test builds" || exit /b 1
call :nocompile notealone "/DMSI4NT_CLASSIC_NT /DMSI4NT_TEST_PIC_NOTE_PORT=0xE9" || exit /b 1
call :refusal notealone "MSI4NT_TEST_PIC_NOTE_PORT is for test builds with the PIC-mode path only" || exit /b 1
call :nocompile notenopic "/DMSI4NT_CLASSIC_NT /DMSI4NT_NO_PIC_MODE /DMSI4NT_TEST_BUILD /DMSI4NT_TEST_PIC_NOTE_PORT=0xE9" || exit /b 1
call :refusal notenopic "MSI4NT_TEST_PIC_NOTE_PORT is for test builds with the PIC-mode path only" || exit /b 1
call :both picwdm "/DMSI4NT_PIC_MODE" default || exit /b 1
call :nocompile nopicpic "/DMSI4NT_NO_PIC_MODE /DMSI4NT_PIC_MODE" || exit /b 1
call :refusal nopicpic "MSI4NT_NO_PIC_MODE and MSI4NT_PIC_MODE contradict each other" || exit /b 1
call :nocompile piccaller "/DMSI4NT_PIC_MODE /DMSI4NT_CALLER_AFFINITY" || exit /b 1
call :refusal piccaller "MSI4NT_PIC_MODE in a WDM build is for x86 without MSI4NT_CALLER_AFFINITY" || exit /b 1
call :nocompile pichostedcaller "/DMSI4NT_LOADS_ON_9X /DMSI4NT_NO_NATIVE /DMSI4NT_PIC_MODE /DMSI4NT_CALLER_AFFINITY" || exit /b 1
call :refusal pichostedcaller "MSI4NT_PIC_MODE in a WDM build is for x86 without MSI4NT_CALLER_AFFINITY" || exit /b 1
call :nocompile pichostedenable "/DMSI4NT_LOADS_ON_9X /DMSI4NT_NO_NATIVE /DMSI4NT_PIC_MODE /DMSI4NT_PIC_ENABLE" || exit /b 1
call :refusal pichostedenable "MSI4NT_PIC_ENABLE is for the classic PIC-mode path only" || exit /b 1
call :one caller "/DMSI4NT_CALLER_AFFINITY" default revert || exit /b 1
call :both hostedcaller "/DMSI4NT_LOADS_ON_9X /DMSI4NT_NO_NATIVE /DMSI4NT_CALLER_AFFINITY" hosted revert || exit /b 1
rem The classic image spans NT 3.1 through 4.0; the caller's-thread
rem method cannot load there: the compiler must refuse
rem MSI4NT_CALLER_AFFINITY with MSI4NT_CLASSIC_NT, the declarations alone
rem included, and by the header's own message, not by another error
call :nocompile classiccaller "/DMSI4NT_CLASSIC_NT /DMSI4NT_CALLER_AFFINITY" || exit /b 1
call :refusal classiccaller "(MSI4NT_CLASSIC_NT), whose image must load on NT 4.0" || exit /b 1
call :nocompile classiccallerhist "/DMSI4NT_CLASSIC_NT /DMSI4NT_CALLER_AFFINITY /DMSI4NT_NO_HISTORY" || exit /b 1
call :refusal classiccallerhist "(MSI4NT_CLASSIC_NT), whose image must load on NT 4.0" || exit /b 1
call :nocompile declclassiccaller "/DMSI4NT_CLASSIC_NT /DMSI4NT_CALLER_AFFINITY /DCONFIGS_DECLARATIONS_ONLY" || exit /b 1
call :refusal declclassiccaller "(MSI4NT_CLASSIC_NT), whose image must load on NT 4.0" || exit /b 1
rem MSI4NT_NT4_DDK must not compile outside the classic build or with the
rem Windows 2000 DDK's headers (which have basetsd.h)
call :nocompile nt4on2000 "/DMSI4NT_CLASSIC_NT /DMSI4NT_NT4_DDK" || exit /b 1
call :nocompile nt4wdm "/DMSI4NT_NT4_DDK" || exit /b 1
call :refusal nt4wdm "MSI4NT_NT4_DDK is for" || exit /b 1
rem the thread's fault hook (MSI4NT_TEST_THREAD_STATUS) is taken only by a
rem build that also defines MSI4NT_TEST_BUILD, and only with a failure
rem status: alone, or with a success status, it must not compile
call :one testhook "/DMSI4NT_TEST_BUILD /DMSI4NT_TEST_THREAD_STATUS=0xC000009AL" default || exit /b 1
call :nocompile hookalone "/DMSI4NT_TEST_THREAD_STATUS=0xC000009AL" || exit /b 1
call :nocompile hooksuccess "/DMSI4NT_TEST_BUILD /DMSI4NT_TEST_THREAD_STATUS=0" || exit /b 1
call :nocompile hookpending "/DMSI4NT_TEST_BUILD /DMSI4NT_TEST_THREAD_STATUS=0x103L" || exit /b 1
rem the two hooks of the bound work (MSI4NT_TEST_TARGET_HIGHEST, the
rem processor a connect takes; MSI4NT_TEST_DRAIN_REJECT, a drain that does
rem not count) likewise: with MSI4NT_TEST_BUILD they compile, and the image
rem imports nothing more; alone they must not, and the second not in a
rem MSI4NT_CALLER_AFFINITY build either, whose drain cannot fail
call :one testbound "/DMSI4NT_TEST_BUILD /DMSI4NT_TEST_TARGET_HIGHEST=1 /DMSI4NT_TEST_DRAIN_REJECT=1" default || exit /b 1
call :one testboundcaller "/DMSI4NT_TEST_BUILD /DMSI4NT_CALLER_AFFINITY /DMSI4NT_TEST_TARGET_HIGHEST=1" default revert || exit /b 1
call :nocompile targetalone "/DMSI4NT_TEST_TARGET_HIGHEST=1" || exit /b 1
call :nocompile drainalone "/DMSI4NT_TEST_DRAIN_REJECT=1" || exit /b 1
call :nocompile draincaller "/DMSI4NT_TEST_BUILD /DMSI4NT_CALLER_AFFINITY /DMSI4NT_TEST_DRAIN_REJECT=1" || exit /b 1
rem the hook of the IDT confirmation (MSI4NT_TEST_IDT_REJECT, x86 only;
rem record 01, section 2, the roll-back readings of roadmap Q3) likewise:
rem with MSI4NT_TEST_BUILD it compiles and imports nothing more, alone
rem it must not
call :one testidt "/DMSI4NT_TEST_BUILD /DMSI4NT_TEST_IDT_REJECT=1" default || exit /b 1
call :both testidthosted "/DMSI4NT_LOADS_ON_9X /DMSI4NT_NO_NATIVE /DMSI4NT_TEST_BUILD /DMSI4NT_TEST_IDT_REJECT=1" hosted || exit /b 1
call :both testidpic "/DMSI4NT_LOADS_ON_9X /DMSI4NT_NO_NATIVE /DMSI4NT_PIC_MODE /DMSI4NT_TEST_BUILD /DMSI4NT_TEST_IDT_REJECT=1" hosted || exit /b 1
call :nocompile idtalone "/DMSI4NT_TEST_IDT_REJECT=1" || exit /b 1
rem whole public calls, in a program with these kits
call "%HERE%..\host\calls.cmd" || exit /b 1
echo run.cmd: x86 configurations done in %OUT%: %IMAGES% images, %DECLARATIONS% declaration checks, %REFUSALS% refusal checks
endlocal
if /i "%ARCH%"=="x86" exit /b 0

:amd64
set DEFAULT_LIST=default-amd64
set OUT=%ROOT%\out\configs\amd64
if not exist "%OUT%" mkdir "%OUT%"
set WB=%WDK71_ROOT%\bin\x86\amd64
set PATH=%WB%;%WDK71_ROOT%\bin\x86;%SystemRoot%\system32
set CFLAGS=/nologo /c /W3 /WX /O2 /Gy /GF /Zl /GS- /D_AMD64_=1 /DAMD64 /D_WIN64 /D_WIN32_WINNT=0x0502 /DWINVER=0x0502 /DNTDDI_VERSION=0x05020100 /DNDEBUG %INCS% /I"%WDK71_ROOT%\inc\ddk" /I"%WDK71_ROOT%\inc\api" /I"%WDK71_ROOT%\inc\crt"
set LIBS="%WDK71_ROOT%\lib\wnet\amd64\ntoskrnl.lib" "%WDK71_ROOT%\lib\wnet\amd64\hal.lib"
set LFLAGS=/nologo /driver /subsystem:native,5.02 /entry:DriverEntry /base:0x10000 /nodefaultlib /release /incremental:no /opt:noref /machine:amd64
call :decl decl "" || exit /b 1
call :decl declhosted "/DMSI4NT_LOADS_ON_9X /DMSI4NT_NO_NATIVE" || exit /b 1
call :decl declhostedw "/DMSI4NT_LOADS_ON_9X /DMSI4NT_NO_NATIVE /DCONFIGS_WDM_H" || exit /b 1
call :one default "" default || exit /b 1
call :one nonative "/DMSI4NT_NO_NATIVE" default || exit /b 1
call :one nopublish "/DMSI4NT_NO_PUBLISH" default || exit /b 1
call :one nohistory "/DMSI4NT_NO_HISTORY" default || exit /b 1
call :both hosted "/DMSI4NT_LOADS_ON_9X /DMSI4NT_NO_NATIVE" hosted || exit /b 1
call :one caller "/DMSI4NT_CALLER_AFFINITY" default revert || exit /b 1
call :both hostedcaller "/DMSI4NT_LOADS_ON_9X /DMSI4NT_NO_NATIVE /DMSI4NT_CALLER_AFFINITY" hosted revert || exit /b 1
rem MSI4NT_TEST_IDT_REJECT is for x86: on amd64 it must not compile, with
rem MSI4NT_TEST_BUILD or without
call :nocompile idtamd64 "/DMSI4NT_TEST_BUILD /DMSI4NT_TEST_IDT_REJECT=1" || exit /b 1
rem design record 14: the WDM PIC-mode path is x86 only
call :nocompile picamd64 "/DMSI4NT_LOADS_ON_9X /DMSI4NT_NO_NATIVE /DMSI4NT_PIC_MODE" || exit /b 1
call :refusal picamd64 "MSI4NT_PIC_MODE in a WDM build is for x86 without MSI4NT_CALLER_AFFINITY (class 4 is off)" || exit /b 1
call :nocompile picwdmamd64 "/DMSI4NT_PIC_MODE" || exit /b 1
call :refusal picwdmamd64 "MSI4NT_PIC_MODE in a WDM build is for x86 without MSI4NT_CALLER_AFFINITY (class 4 is off)" || exit /b 1
call :nocompile classicamd64 "/DMSI4NT_CLASSIC_NT" || exit /b 1
call :refusal classicamd64 "MSI4NT_CLASSIC_NT is for x86" || exit /b 1
echo run.cmd: amd64 configurations done in %OUT%: %IMAGES% images, %DECLARATIONS% declaration checks, %REFUSALS% refusal checks
exit /b 0

:nt4
rem The NT 4.0 load probe (design record 01, section 7, step 2): Visual C++
rem 6.0 with the NT 4.0 DDK's headers and libraries, linked as that kit
rem links a driver (operating system, image and subsystem version 4.00,
rem section alignment 20h). Every image must import exactly its manifest,
rem no name more and none fewer: the control imports-probe-control.txt; a
rem probe the control's names and the library's (imports-classic.txt)
rem together. m4nprb.sys is the classic build from the NT 4.0 DDK's headers
rem and libraries alone (MSI4NT_NT4_DDK), m4nprbk.sys the same from the
rem Windows 2000 DDK's alone. Until 2026-11-22 these two, and three reduced
rem forms, were built with the method the classic build had before record
rem 01, section 7.5, and the image as it now is was m4nprbn.sys. Each
rem image is built as C and as C++,
rem as the configurations are; m4nload.exe and m4nevt.exe, user-mode
rem programs that do not include the header, as C only. Nothing is run.
set OUT=%ROOT%\out\configs\nt4
if not exist "%OUT%" mkdir "%OUT%"
set PATH=%MSVC6_ROOT%\VC98\Bin;%MSVC6_ROOT%\Common\MSDev98\Bin;%SystemRoot%\system32
set D4=%NT4DDK_ROOT%
set BASE=/nologo /c /W3 /WX /Gz /O2 /Oy- /Gy /GF /Zl /D_X86_=1 /Di386=1 /DSTD_CALL /DCONDITION_HANDLING=1 /DNT_UP=0 /DNT_INST=0 /DWIN32=100 /D_NT1X_=100 /DWINNT=1 /DWIN32_LEAN_AND_MEAN=1 /DDEVL=1 /DFPO=0 /DNDEBUG %INCS%
set CFLAGS=%BASE% /D_WIN32_WINNT=0x0400 /I"%D4%\inc" /I"%MSVC6_ROOT%\VC98\Include"
set LFLAGS=/nologo /driver /subsystem:native,4.00 /version:4.00 /osversion:4.00 /align:0x20 /entry:DriverEntry@8 /base:0x10000 /nodefaultlib /release /incremental:no /opt:noref
set LIBS="%D4%\lib\i386\free\NTOSKRNL.LIB" "%D4%\lib\i386\free\HAL.LIB"
set PROBE_LFLAGS=%LFLAGS%
set LFLAGS=/nologo /driver /subsystem:native,3.10 /osversion:3.10 /version:3.10 /align:0x200 /entry:DriverEntry@8 /base:0x10000 /nodefaultlib /release /incremental:no /opt:noref
call :decl declauto "" || exit /b 1
call :one autodetect "" classic || exit /b 1
call :one autont35 "/DMSI4NT_NT35" classic || exit /b 1
call :one autont31 "/DMSI4NT_NT31" classic || exit /b 1
call :one autopic "/DMSI4NT_PIC_MODE" classic || exit /b 1
call :one classic "/DMSI4NT_CLASSIC_NT /DMSI4NT_NT4_DDK" classic || exit /b 1
set LFLAGS=%PROBE_LFLAGS%
call :probe m4nctl "" control || exit /b 1
call :probe m4nprb "/DPROBE_LIBRARY /DMSI4NT_CLASSIC_NT /DMSI4NT_NT4_DDK" library || exit /b 1
rem the two name probes (record 01, section 7.3): the control and one
rem reference of probe.c's own, not the library's, to a routine NT 4.0's
rem kernel was found not to export. The NT 4.0 DDK's libraries carry
rem neither name, so each comes from the Windows 2000 DDK's ntoskrnl.lib,
rem named last for these two links only, so that nothing the NT 4.0 DDK's
rem libraries have can be taken from it; the manifest is the control's
rem and that one name
set LIBS4=%LIBS%
set LIBS=%LIBS% "%DDK_ROOT%\libfre\i386\ntoskrnl.lib"
call :probe m4nnams "/DPROBE_NAME_AFFINITY" control ntoskrnl.exe!KeSetSystemAffinityThread || exit /b 1
call :probe m4nnamq "/DPROBE_NAME_ACTIVE" control ntoskrnl.exe!KeQueryActiveProcessors || exit /b 1
set LIBS=%LIBS4%
rem the full probe once more, compiled and linked with the Windows 2000
rem DDK alone (the x86 configurations' flags), linked as above: whether NT
rem 4.0's loader takes that kit's classic build is the first half of
rem roadmap Q9
set CFLAGS=%BASE% /D_WIN32_WINNT=0x0500 /I"%DDK_ROOT%\inc\ddk" /I"%DDK_ROOT%\inc" /I"%MSVC6_ROOT%\VC98\Include"
set LIBS="%DDK_ROOT%\libfre\i386\ntoskrnl.lib" "%DDK_ROOT%\libfre\i386\hal.lib"
call :probe m4nprbk "/DPROBE_LIBRARY /DMSI4NT_CLASSIC_NT" library || exit /b 1
rem the binding probe (bind.c; design record 01, section 7.4), which calls
rem section 7.1's replacement for the two names without the library:
rem m4nbinq.sys with the Windows 2000 DDK and KeQueryActiveProcessors
rem besides (for 2000 and XP only), then m4nbind.sys with the NT 4.0 DDK
rem alone, each held to its own manifest
call :bind m4nbinq "/DBIND_ACTIVE" imports-probe-binq.txt || exit /b 1
set CFLAGS=%BASE% /D_WIN32_WINNT=0x0400 /I"%D4%\inc" /I"%MSVC6_ROOT%\VC98\Include"
set LIBS="%D4%\lib\i386\free\NTOSKRNL.LIB" "%D4%\lib\i386\free\HAL.LIB"
call :bind m4nbind "" imports-probe-bind.txt || exit /b 1
rem the program that starts an image in the guest, against the NT 4.0
rem DDK's user-mode libraries and without the C run-time library
cl /nologo /c /W3 /WX /O1 /Gz /Zl /DWIN32_LEAN_AND_MEAN=1 /D_WIN32_WINNT=0x0400 /I"%MSVC6_ROOT%\VC98\Include" /Fo"%OUT%\m4nload.obj" "%HERE%m4nload.c" || (echo run.cmd: m4nload.c does not compile & exit /b 1)
link /nologo /subsystem:console,4.00 /version:4.00 /osversion:4.00 /entry:m4nloadStart /nodefaultlib /release /incremental:no /out:"%OUT%\m4nload.exe" "%OUT%\m4nload.obj" "%D4%\lib\i386\free\KERNEL32.LIB" "%D4%\lib\i386\free\ADVAPI32.LIB" || (echo run.cmd: m4nload.exe does not link & exit /b 1)
call :novouch "%OUT%\m4nload.exe" || exit /b 1
link /dump /imports "%OUT%\m4nload.exe" > "%OUT%\m4nload.imports.txt" || exit /b 1
link /dump /headers "%OUT%\m4nload.exe" > "%OUT%\m4nload.headers.txt" || exit /b 1
call :v400 "%OUT%\m4nload.headers.txt" || (echo run.cmd: m4nload.exe is not marked 4.00 & exit /b 1)
findstr /v /b /c:";" "%HERE%imports-probe-load.txt" > "%OUT%\m4nload.expected.txt"
call :exact "%OUT%\m4nload.imports.txt" "%OUT%\m4nload.expected.txt" || (echo run.cmd: m4nload.exe does not import exactly imports-probe-load.txt & exit /b 1)
for %%F in ("%OUT%\m4nload.exe") do echo run.cmd: m4nload.exe, %%~zF bytes
rem the program that prints the guest's System log of the present start,
rem built the same way
cl /nologo /c /W3 /WX /O1 /Gz /Zl /DWIN32_LEAN_AND_MEAN=1 /D_WIN32_WINNT=0x0400 /I"%MSVC6_ROOT%\VC98\Include" /Fo"%OUT%\m4nevt.obj" "%HERE%m4nevt.c" || (echo run.cmd: m4nevt.c does not compile & exit /b 1)
link /nologo /subsystem:console,4.00 /version:4.00 /osversion:4.00 /entry:m4nevtStart /nodefaultlib /release /incremental:no /out:"%OUT%\m4nevt.exe" "%OUT%\m4nevt.obj" "%D4%\lib\i386\free\KERNEL32.LIB" "%D4%\lib\i386\free\ADVAPI32.LIB" || (echo run.cmd: m4nevt.exe does not link & exit /b 1)
call :novouch "%OUT%\m4nevt.exe" || exit /b 1
link /dump /imports "%OUT%\m4nevt.exe" > "%OUT%\m4nevt.imports.txt" || exit /b 1
link /dump /headers "%OUT%\m4nevt.exe" > "%OUT%\m4nevt.headers.txt" || exit /b 1
call :v400 "%OUT%\m4nevt.headers.txt" || (echo run.cmd: m4nevt.exe is not marked 4.00 & exit /b 1)
findstr /v /b /c:";" "%HERE%imports-probe-evt.txt" > "%OUT%\m4nevt.expected.txt"
call :exact "%OUT%\m4nevt.imports.txt" "%OUT%\m4nevt.expected.txt" || (echo run.cmd: m4nevt.exe does not import exactly imports-probe-evt.txt & exit /b 1)
for %%F in ("%OUT%\m4nevt.exe") do echo run.cmd: m4nevt.exe, %%~zF bytes
rem the two programs again, marked 3.10, for NT 3.1, which runs no program
rem marked 4.00 (design record 11, section 11): m4nload31.exe, m4nevt31.exe
link /nologo /subsystem:console,3.10 /osversion:3.10 /entry:m4nloadStart /nodefaultlib /release /incremental:no /out:"%OUT%\m4nload31.exe" "%OUT%\m4nload.obj" "%D4%\lib\i386\free\KERNEL32.LIB" "%D4%\lib\i386\free\ADVAPI32.LIB" || (echo run.cmd: m4nload31.exe does not link & exit /b 1)
call :novouch "%OUT%\m4nload31.exe" || exit /b 1
link /nologo /subsystem:console,3.10 /osversion:3.10 /entry:m4nevtStart /nodefaultlib /release /incremental:no /out:"%OUT%\m4nevt31.exe" "%OUT%\m4nevt.obj" "%D4%\lib\i386\free\KERNEL32.LIB" "%D4%\lib\i386\free\ADVAPI32.LIB" || (echo run.cmd: m4nevt31.exe does not link & exit /b 1)
call :novouch "%OUT%\m4nevt31.exe" || exit /b 1
set /a IMAGES+=4 > nul
echo run.cmd: nt4 probe images done in %OUT%: %IMAGES% images, %DECLARATIONS% declaration checks, %REFUSALS% refusal checks
exit /b 0

rem :probe <name> <flags> <control|library> [module!routine]: the image as
rem C and again as C++ (/TP; <name>_cpp.sys), both held to the same
rem manifest (:probelang each); the guest runs the C images
:probe
call :probelang %1 %2 %3 %4 || exit /b 1
call :probelang %1_cpp "%~2 /TP" %3 %4 || exit /b 1
exit /b 0

rem :probelang <name> <flags> <control|library>: probe.c built as the image
rem <name>.sys, with the control's manifest alone or, for a probe, with the
rem library's (imports-classic.txt) beside it, and for a name probe with
rem its one name more
:probelang
cl %CFLAGS% /DPROBE_NAME=\"%1\" %~2 /Fo"%OUT%\%1.obj" "%HERE%probe.c" || (echo run.cmd: probe %1 does not compile & exit /b 1)
link %LFLAGS% /out:"%OUT%\%1.sys" "%OUT%\%1.obj" %LIBS% || (echo run.cmd: probe %1 does not link & exit /b 1)
set /a IMAGES+=1 > nul
call :novouch "%OUT%\%1.sys" || exit /b 1
link /dump /imports "%OUT%\%1.sys" > "%OUT%\%1.imports.txt" || exit /b 1
link /dump /headers "%OUT%\%1.sys" > "%OUT%\%1.headers.txt" || exit /b 1
call :v400 "%OUT%\%1.headers.txt" || (echo run.cmd: probe %1 is not marked 4.00 & exit /b 1)
findstr /c:"1 subsystem (Native)" "%OUT%\%1.headers.txt" > nul || (echo run.cmd: probe %1 is not a native image & exit /b 1)
findstr /v /b /c:";" "%HERE%imports-probe-control.txt" > "%OUT%\%1.expected.txt"
if not "%3"=="control" for /f "usebackq eol=; delims=" %%L in ("%HERE%imports-classic.txt") do call :manline "%%L" "%OUT%\%1.expected.txt"
if not "%4"=="" >> "%OUT%\%1.expected.txt" echo %4
call :exact "%OUT%\%1.imports.txt" "%OUT%\%1.expected.txt" || (echo run.cmd: probe %1 does not import exactly its manifest & exit /b 1)
for %%F in ("%OUT%\%1.sys") do echo run.cmd: %1.sys, %%~zF bytes
exit /b 0

rem :bind <name> <flags> <manifest>: bind.c built as <name>.sys and again
rem as C++ (<name>_cpp.sys), each image held to the manifest exactly; the
rem guest runs the C images
:bind
call :bindlang %1 %2 %3 || exit /b 1
call :bindlang %1_cpp "%~2 /TP" %3 || exit /b 1
exit /b 0
:bindlang
cl %CFLAGS% /DPROBE_NAME=\"%1\" %~2 /Fo"%OUT%\%1.obj" "%HERE%bind.c" || (echo run.cmd: %1 does not compile & exit /b 1)
link %LFLAGS% /out:"%OUT%\%1.sys" "%OUT%\%1.obj" %LIBS% || (echo run.cmd: %1 does not link & exit /b 1)
set /a IMAGES+=1 > nul
call :novouch "%OUT%\%1.sys" || exit /b 1
link /dump /imports "%OUT%\%1.sys" > "%OUT%\%1.imports.txt" || exit /b 1
link /dump /headers "%OUT%\%1.sys" > "%OUT%\%1.headers.txt" || exit /b 1
call :v400 "%OUT%\%1.headers.txt" || (echo run.cmd: %1 is not marked 4.00 & exit /b 1)
findstr /c:"1 subsystem (Native)" "%OUT%\%1.headers.txt" > nul || (echo run.cmd: %1 is not a native image & exit /b 1)
findstr /v /b /c:";" "%HERE%%3" > "%OUT%\%1.expected.txt"
call :exact "%OUT%\%1.imports.txt" "%OUT%\%1.expected.txt" || (echo run.cmd: %1 does not import exactly %3 & exit /b 1)
for %%F in ("%OUT%\%1.sys") do echo run.cmd: %1.sys, %%~zF bytes
exit /b 0

rem :manline <module!routine> <manifest>: one name of the library's list
rem into a probe's manifest; a name the control imports as well is counted
rem once and named as shared
:manline
findstr /x /l /c:"%~1" "%~2" > nul && (echo run.cmd: %~1 is the control's and the library's: counted once, shared& exit /b 0)
>> "%~2" echo %~1
exit /b 0

rem :v400 <headers>: operating system and subsystem version 4.00
:v400
findstr /c:"4.00 operating system version" "%~1" > nul || exit /b 1
findstr /c:"4.00 subsystem version" "%~1" > nul || exit /b 1
exit /b 0

rem :exact <listing> <manifest>: the listing's imports, as module!routine,
rem are exactly the manifest's lines (order aside; routine names compared
rem in their exact spelling, module names as :entry gives them)
:exact
set GOT=%~dpn1.got.txt
if exist "%GOT%" del "%GOT%"
set MOD=
for /f "usebackq tokens=1,2,3" %%a in ("%~1") do call :gather "%%a" "%%b" "%%c"
if not exist "%GOT%" (echo run.cmd: no import table read in %~1 & exit /b 1)
sort "%GOT%" /o "%GOT%.sorted"
sort "%~2" /o "%~2.sorted"
fc "%GOT%.sorted" "%~2.sorted" > nul && exit /b 0
fc "%GOT%.sorted" "%~2.sorted"
exit /b 1
:gather
if not "%~3"=="" exit /b 0
if not "%~2"=="" goto gathername
if /i "%~1"=="Summary" set MOD=
if /i "%~x1"==".exe" set MOD=%~1
if /i "%~x1"==".dll" set MOD=%~1
if /i "%~1"=="ntoskrnl.exe" set MOD=ntoskrnl.exe
if /i "%~1"=="hal.dll" set MOD=HAL.dll
exit /b 0
:gathername
if not defined MOD exit /b 0
>> "%GOT%" echo %MOD%!%~2
exit /b 0

rem a WDM configuration and again with CONFIGS_WDM_H: hosted builds use
rem wdm.h alone there; default builds still need ntddk.h's HAL declarations
:both
call :one %1 %2 %3 %4 || exit /b 1
call :one %1w "%~2 /DCONFIGS_WDM_H" %3 %4 || exit /b 1
exit /b 0

rem :decl <name> <flags>: the header's declarations alone compile, as C and
rem as C++
:decl
cl %CFLAGS% %~2 /DCONFIGS_DECLARATIONS_ONLY /Fo"%OUT%\%1.obj" "%HERE%configs.c" || (echo run.cmd: the declarations of %1 do not compile as C & exit /b 1)
cl %CFLAGS% %~2 /DCONFIGS_DECLARATIONS_ONLY /TP /Fo"%OUT%\%1_cpp.obj" "%HERE%configs.c" || (echo run.cmd: the declarations of %1 do not compile as C++ & exit /b 1)
set /a DECLARATIONS+=2 > nul
exit /b 0

rem :refusal <name> <text>: the compiler's output for a configuration that
rem :nocompile found refused holds the header's own message, as C and as
rem C++, so the refusal is the one meant and not another error
:refusal
findstr /c:"%~2" "%OUT%\%1.log" > nul || (echo run.cmd: configuration %1 is refused, but not by the message "%~2" & exit /b 1)
findstr /c:"%~2" "%OUT%\%1_cpp.log" > nul || (echo run.cmd: configuration %1 is refused as C++, but not by the message "%~2" & exit /b 1)
exit /b 0

rem :nocompile <name> <flags>: the configuration must be refused by the
rem compiler, as C and as C++
:nocompile
cl %CFLAGS% %~2 /Fo"%OUT%\%1.obj" "%HERE%configs.c" > "%OUT%\%1.log" 2>&1 && (echo run.cmd: configuration %1 compiles and must not & exit /b 1)
cl %CFLAGS% %~2 /TP /Fo"%OUT%\%1_cpp.obj" "%HERE%configs.c" > "%OUT%\%1_cpp.log" 2>&1 && (echo run.cmd: configuration %1 compiles as C++ and must not & exit /b 1)
set /a REFUSALS+=2 > nul
exit /b 0

rem :one <name> <flags> <import list> [revert]: the configuration as C and
rem again as C++ (:lang each)
:one
if "%3"=="default" if "%4"=="revert" if "%DEFAULT_LIST%"=="default-amd64" (call :one %1 %2 caller-amd64 %4 & exit /b)
if "%3"=="default" if "%DEFAULT_LIST%"=="default-amd64" (call :one %1 %2 default-amd64 %4 & exit /b)
if "%3"=="default" if "%4"=="revert" (call :one %1 %2 caller %4 & exit /b)
call :lang %1 %2 %3 %4 || exit /b 1
call :lang %1_cpp "%~2 /TP" %3 %4 || exit /b 1
exit /b 0

rem :lang <name> <flags> <import list> [revert]: with "revert" the image is
rem a MSI4NT_CALLER_AFFINITY build and must name the revert routine;
rem without, it must not
:lang
cl %CFLAGS% %~2 /Fo"%OUT%\%1.obj" "%HERE%configs.c" || (echo run.cmd: configuration %1 does not compile & exit /b 1)
set IMAGE_LFLAGS=%LFLAGS%
if "%3"=="classic" set IMAGE_LFLAGS=/nologo /driver /subsystem:native,3.10 /osversion:3.10 /version:3.10 /align:0x200 /entry:DriverEntry@8 /base:0x10000 /nodefaultlib /release /incremental:no /opt:noref
if "%3"=="classic-nopub" set IMAGE_LFLAGS=/nologo /driver /subsystem:native,3.10 /osversion:3.10 /version:3.10 /align:0x200 /entry:DriverEntry@8 /base:0x10000 /nodefaultlib /release /incremental:no /opt:noref
link %IMAGE_LFLAGS% /out:"%OUT%\%1.sys" "%OUT%\%1.obj" %LIBS% || (echo run.cmd: configuration %1 does not link & exit /b 1)
link /dump /imports "%OUT%\%1.sys" > "%OUT%\%1.imports.txt" || (echo run.cmd: the imports of %1 cannot be listed & exit /b 1)
call :check "%OUT%\%1.imports.txt" "%HERE%imports-%3.txt" || (echo run.cmd: configuration %1 imports what imports-%3.txt does not list & exit /b 1)
if "%1"=="default" call :manifestexact %1 %3 || exit /b 1
if "%1"=="default_cpp" call :manifestexact %1 %3 || exit /b 1
if "%3"=="caller" call :manifestexact %1 %3 || exit /b 1
if "%3"=="caller-amd64" call :manifestexact %1 %3 || exit /b 1
if "%3"=="classic" call :configexact %1 %3 || exit /b 1
if "%3"=="classic-nopub" call :configexact %1 %3 || exit /b 1
set /a IMAGES+=1 > nul
call :floor %1 %3 %4 || exit /b 1
"%CHK%" "%OUT%\%1.sys" KeRevertToUserAffinityThread
if errorlevel 2 (echo run.cmd: the name check failed on %1 & exit /b 1)
if "%4"=="revert" goto onerevert
if errorlevel 1 (echo run.cmd: configuration %1 refers to KeRevertToUserAffinityThread & exit /b 1)
exit /b 0
:onerevert
if not errorlevel 1 (echo run.cmd: configuration %1 does not refer to KeRevertToUserAffinityThread & exit /b 1)
exit /b 0

rem :floor <name> <import list> [revert]: no image may name WkHostVouch.
rem A default or hosted image holds PsGetVersion as a resolver string,
rem never an import. On x86 without MSI4NT_CALLER_AFFINITY it also holds
rem KeGetCurrentProcessorNumber (class 4, design record 12, section 3.1);
rem amd64 and caller-affinity images must hold no such name. The import
rem lists exclude both resolver names, which :check holds.
:floor
call :novouch "%OUT%\%1.sys" || exit /b 1
if /i "%2"=="default" call :helperfloor %1 || exit /b 1
if /i "%2"=="caller" call :helperfloor %1 || exit /b 1
if /i not "%2"=="default" if /i not "%2"=="default-amd64" if /i not "%2"=="caller" if /i not "%2"=="caller-amd64" if /i not "%2"=="hosted" exit /b 0
"%CHK%" "%OUT%\%1.sys" PsGetVersion
if errorlevel 2 (echo run.cmd: the name check failed on %1 & exit /b 1)
if not errorlevel 1 (echo run.cmd: configuration %1 does not ask for PsGetVersion & exit /b 1)
"%CHK%" "%OUT%\%1.sys" KeGetCurrentProcessorNumber
if errorlevel 2 (echo run.cmd: the name check failed on %1 & exit /b 1)
if /i "%OUT%"=="%ROOT%\out\configs\amd64" goto floornocpu
if "%3"=="revert" goto floornocpu
if not errorlevel 1 (echo run.cmd: configuration %1 does not ask for KeGetCurrentProcessorNumber & exit /b 1)
exit /b 0
:floornocpu
if errorlevel 1 (echo run.cmd: configuration %1 refers to KeGetCurrentProcessorNumber & exit /b 1)
exit /b 0

rem :novouch <image>: the removed host service is neither imported nor
rem held as an ASCII or UTF-16 resolver name, in any build.
:novouch
"%CHK%" "%~1" WkHostVouch
if errorlevel 2 (echo run.cmd: the name check failed on %~nx1 & exit /b 1)
if errorlevel 1 (echo run.cmd: image %~nx1 refers to WkHostVouch & exit /b 1)
exit /b 0

rem :check <listing> <list>: fails when the listing (link /dump /imports)
rem names no import, or one not on the list
:check
set LIST=%~2
set MOD=
set BAD=
set SEEN=
for /f "usebackq tokens=1,2,3" %%a in ("%~1") do call :entry "%%a" "%%b" "%%c"
if defined SEEN goto checkseen
if not defined QUIET echo run.cmd: no import table read in %~1
exit /b 1
:checkseen
if defined BAD exit /b 1
exit /b 0

rem :entry <token 1> <token 2> <token 3>: one line of link /dump /imports. A
rem module's name alone starts its routines; "Summary" ends them; within, a
rem routine is a hint and a name. Module names are compared in any case
rem (the loader does), routine names exactly (the loader does).
:entry
if not "%~3"=="" exit /b 0
if not "%~2"=="" goto entryname
if /i "%~1"=="Summary" set MOD=
if /i "%~x1"==".exe" set MOD=%~1
if /i "%~x1"==".dll" set MOD=%~1
if /i "%~1"=="ntoskrnl.exe" set MOD=ntoskrnl.exe
if /i "%~1"=="hal.dll" set MOD=HAL.dll
exit /b 0
:entryname
if not defined MOD exit /b 0
set SEEN=1
findstr /x /l /c:"%MOD%!%~2" "%LIST%" > nul && exit /b 0
if not defined QUIET echo run.cmd: %MOD%!%~2 is not on the library's list (%LIST%)
set BAD=1
exit /b 0

:configexact
findstr /v /b /c:";" "%HERE%imports-%2.txt" > "%OUT%\%1.expected.txt"
call :exact "%OUT%\%1.imports.txt" "%OUT%\%1.expected.txt" || exit /b 1
link /dump /headers "%OUT%\%1.sys" > "%OUT%\%1.headers.txt" || exit /b 1
for %%V in ("3.10 operating system version" "3.10 image version" "3.10 subsystem version" "200 section alignment") do findstr /c:%%V "%OUT%\%1.headers.txt" > nul || exit /b 1
exit /b 0

rem :sameimports <name> <reference>: an alias keeps the same import set.
:sameimports
set GOT=%OUT%\%2.alias-expected.txt
if exist "%GOT%" del "%GOT%"
set MOD=
for /f "usebackq tokens=1,2,3" %%a in ("%OUT%\%2.imports.txt") do call :gather "%%a" "%%b" "%%c"
call :exact "%OUT%\%1.imports.txt" "%OUT%\%2.alias-expected.txt" || exit /b 1
exit /b 0

rem Default x86 images must carry the UTF-16 helper name and no newer imports.
:helperfloor
"%CHK%" "%OUT%\%1.sys" Msi4Hlpr utf16
if errorlevel 2 (echo run.cmd: the helper name check failed on %1 & exit /b 1)
if not errorlevel 1 (echo run.cmd: configuration %1 has no UTF-16 helper name & exit /b 1)
for %%N in (MmGetSystemRoutineAddress KeQueryActiveProcessors HalGetBusDataByOffset) do findstr /r /c:" %%N$" "%OUT%\%1.imports.txt" > nul && (echo run.cmd: configuration %1 imports %%N & exit /b 1)
exit /b 0

:manifestexact
findstr /v /b /c:";" "%HERE%imports-%2.txt" > "%OUT%\%1.expected.txt"
call :exact "%OUT%\%1.imports.txt" "%OUT%\%1.expected.txt"
exit /b %errorlevel%

# Build and test

Toolchains, test devices and test rigs. No DDK, WDK, SDK or OS image is in the
tree: build docs say "install DDK X and set `DDK_ROOT`"
([legal and provenance](legal-provenance.md)).

The library compiles into each client driver. Build the x86 lookup
helper in src/helper as well as the sample drivers that include the
header ([record 16](design/16-default-image-and-helper.md)).
The current contracts below supersede earlier descriptions in the dated
readings that follow.

## Current images and import checks

No build-choice macro is required. WDM is the default; a kit without
IRP_MJ_PNP selects the classic image. MSI4NT_CLASSIC_NT is an advanced
override for a classic driver built with a later kit. MSI4NT_NT4_DDK
is detected without _BASETSD_H_ in classic; its override is kept.

| Image | Import contract |
|---|---|
| default x86 WDM | test/build/imports-default.txt; only names 98 FE, 98 SE and ME export; NT lookup through MSI4HLPR.SYS or MSGIRQ_HOST.Resolve |
| classic x86 | test/build/imports-classic.txt, 26 names shared by NT 3.1/3.5/3.51/4.0; imports-classic-nopub.txt omits KeQuerySystemTime, ZwCreateKey and ZwSetValueKey |
| deprecated hosted compatibility names | test/build/imports-hosted.txt, record 03's unchanged set; the driver's Resolve also answers ZwOpenKey and ZwClose for the NT test |
| default amd64 | unchanged import contract; MmGetSystemRoutineAddress imported directly, no helper |
| MSI4HLPR.SYS | src/helper's import manifest; x86, native on 2000 and later |

Run `test/build/check-exports.py <list> <label>=<dir> [...]` against
each system's own kernel and HAL exports to check every module!name
pair in the classic manifests. Check `imports-classic.txt`,
`imports-classic-nopub.txt` and `resolves-classic-isa.txt` from
`test/build` on NT 3.1, 3.5, 3.51 and 4.0. The last manifest covers
the classic claim's run-time lookup, including the older resource
reporter and the upper pool's ledger routines. Also check
`resolves-classic-isa-pirq.txt` on NT 3.5, 3.51 and 4.0 for the HAL
routine the PIRQ scan uses. NT 3.1 uses the PCI configuration-port
route in place of the HAL ByOffset names
([record 15](design/15-one-classic-image.md)). Keep OS files and their
paths outside the tree. Run `test/build/check-98.py test/build/imports-default.txt <wdm9x.csv>`
to check the default x86 manifest against the 98 FE, 98 SE and ME export
table. Configuration builds
compare each compiled image's imports with its manifest, in C and C++.
The classic image links as version 3.10 with section alignment 200h;
its reader resolves PsGetVersion and the two HAL ByOffset names, and
its imported NtSetInformationThread binds only its own system thread.

Build the helper with `src\helper\build.cmd`; src/helper also
contains its source, NT-only INF fragment and import manifest. Ship it
as the msi4hlpr kernel service, system start, on NT unless the driver
supplies Resolve. The tested WDMHOST build supplies the endpoint.
A host that lacks it can load the helper as a hosted image.

Host tests cover the platform gate before WDM version probing,
including a poisoned host table, unrecognized platform values and the
original table size. They also cover helper replies and record 15's
classic reader and run-time choices. These checks do not establish
guest loading or MSI delivery. Record 16 section 10 lists the WDM/helper
guest results and remaining checks. Record 15 lists the same-binary
classic readings owed.

### Automatic ISA claim

The owner chose own-line first with ISA fallback on 2026-11-28
([record 05](design/05-extra-interrupt.md)). The 2026-11-28 runs are in
[Results](../RESULTS.md#automatic-isa-claim-and-msgping-route-overrides).
The claim routines use run-time lookup in all images, including classic,
so run the import checks above.

On NT 3.1, 3.51 and 4.0 with the classic and WDMHOST drivers, and
on Windows 2000, XP x86, XP x64 and Server 2003 x64, run plain
`msgping` on a shared or otherwise ineligible own line. Check that it
reports ISA and meets the delivery criterion. Include an eligible
Standard PC HAL for the older NT PIC path and an APIC-mode HAL where
available. Previous MPS results document that the default candidates
can be exhausted. Record the HAL and candidate outcome with each run.

| Command | Route to check |
|---|---|
| `msgping /own` | private line first, with ISA after a safe refusal |
| `msgping /own /noisa` | only the asserted private line |
| `msgping /noisa` | device-exclusive own line only, then client INTx on refusal |
| `msgping /isa` | ISA even with an acceptable own line. The classic driver uses the library's automatic claim. The WDM driver claims on its cancellable claim thread and passes the claim to connect |
| `msgping /irq:N[,N...]` | use the explicitly claimed candidate when the ISA route is taken. This option accepts IRQs 3, 4, 5, 6, 7, 10 and 11 in the order given |

The automatic-claim lifecycle uses these QEMU rows. All passed on
2026-11-28. [Route results](../RESULTS.md#automatic-isa-claim-and-msgping-route-overrides)

| Guest | Command | Result |
|---|---|---|
| NT 3.1 Standard PC | `python test/qemu/m4nnt3.py run nt31 reclaim` | `M4NRCLM PASS` |
| NT 3.51 Standard PC | `python test/qemu/m4nnt3.py run nt351 reclaim` | `M4NRCLM PASS` |
| NT 4.0 SP1, `halapic.dll` | Run `test/qemu/guest-nt3/M4NRCLM.BAT` beside `msgping.exe` with the classic driver loaded | `M4NRCLM PASS` |
| XP SP3 x86, `halmacpi.dll`, one CPU | `python test/qemu/m4nqemu.py run xp-halmacpi-isa-auto 1` | MSI4HLPR running, IRQ 3, nine checks passed, `MT: RESULT PASS fails 0` |
| XP x64 SP2, one CPU | `python test/qemu/m4nqemu.py run xpx64-hal-1-isa-auto 1` | IRQ 3, nine checks passed, `MT: RESULT PASS fails 0` |

`M4NRCLM` runs `msgping /isa /nofallback /w:1` twice in one boot.
Both runs must report the same ISA IRQ, `release OK` and `RESULT PASS`.
Reclaim with a new named owner checks the old reporter's withdrawal.

The WDM rows set `IsaAuto=1` in the test device's driver key. The x86 row
uses the hosted test build. Its resolver needs MSI4HLPR running before
the driver loads, so the row stages and starts the helper before running
`msginst`. The x64 row uses the default build. The leg runs during
start with an ineligible own line. It checks invalid PCI location
refusal, automatic claim and release, configuration failures before and
after a claim, same-boot reclaim, and reuse, retention and release of
an explicit claim.
A completed PASS shows that start finished on that guest. The WDM sample
driver keeps arbitration outside PnP and power wait chains because
completion during a request is undocumented. See
[record 02, section 5](design/02-sample-drivers.md#5-phase-3-the-plan-2026-11-16).

Check invalid combinations (`/isa /own`, `/isa /noisa` and
`/noisa /irq:N`). Check that no
free candidate or an unsupported HAL gives an existing fallback status
and leaves INTx to the client. On stock 98 SE and ME in QEMU on
2026-11-28, the default image started the edu, `msgping` showed mode
`none` and connect `UNSUPPORTED`, and the sample delivered 1,000 of
1,000 interrupts over INTx for `RESULT FALLBACK PASS`.
[Guest readings](../RESULTS.md#windows-98-se-and-me-intx-fallback)

The developer guide's tagged code blocks are checked by
`test/guide/quotes.c`. The sample build compiles and runs that checker
against the developer guide and getting-started documents.

## Toolchains

### The 2000 DDK: the WDM build

The WDM sample drivers are built with the **Windows 2000 DDK and Visual C++
6.0** (owner, 2026-11-01): the compiler that DDK's `build.exe` was made for,
and the proven route for drivers on 2000 and XP. The console front-ends are
built with Open Watcom 2.0 (Visual C++ 6.0 also works).

The header and the samples' driver also build with Open Watcom 2.0 and
MinGW-w64 (GCC 13, x86 and x64). `test/compilers/check-compilers.py`
builds every configuration with each compiler, compares the binary layout
and the routines with inline assembly, runs the host tests and checks the
images. With MinGW-w64 it also compiles the header, the README's example,
the guide's driver and the sample driver as C89 to C17 and as C++11 to
C++23 (`-std=gnu89` to `-std=gnu++23`), with
`-Wall -Wextra -Werror` (the examples also with `-Wno-unused-function`). The build scripts and the releases use the kits in the table
below. The [README](../../README.md#compilers) lists what ran in guests.

| Builds | Toolchain |
|---|---|
| WDM sample driver for 2000/XP (and Vista+ through forwarding) | Windows 2000 DDK (`build.exe`) + Visual C++ 6.0 |
| WDM sample driver for XP x64 and Server 2003 x64 (Phase 2b) | WDK 7.1, `x64` `WNET` environment ([design record 03](design/03-hosted-builds.md), section 5) |
| Console front-ends (`msginfo.exe`, `msgping.exe`, `msgsoak.exe`) | Open Watcom 2.0 or Visual C++ 6.0 |
| Test guests | QEMU with `q35` ("Virtual machines", below) |

Each kit lives on the developer's machine, by default under `tools/`, which
`.gitignore` excludes; none is ever committed. An environment variable
overrides each default.

| Kit | Default location | Override | Notes |
|---|---|---|---|
| Visual C++ 6.0 | `tools/MSVC600` | `MSVC6_ROOT` | run in place, no installer: `VC98\BIN` and `Common\MSDev98\Bin` on `PATH`; `cl.exe` 12.00.8804 |
| Windows 2000 DDK | `tools/ntddk` | `DDK_ROOT` | `inc\ddk`, `inc`, `libfre`/`libchk`, `build.exe`; its `bin\ml.exe` is MASM 6.13. It has no `inc\crt`, so the CRT headers (`excpt.h` and friends) come from VC6's `VC98\Include` |
| WDK 7.1 | `tools/WinDDK71` | `WDK71_ROOT` | the amd64 build only (`bin\setenv.bat <root> fre x64 WNET`) |
| Open Watcom 2.0 | `tools/watcom` | `WATCOM_ROOT` | the compiler check only; its DDK headers and libraries are in `h\nt\ddk` and `lib386\nt\ddk` |
| MinGW-w64, GCC 13 | WSL | `MINGW_PREFIX` | the compiler check only; its DDK headers are part of it |

Checked on 2026-11-01: VC6 compiles a `DriverEntry` against the
2000 DDK's `ntddk.h` with `/Gz /D_X86_=1 /Di386=1 /DSTD_CALL`, the DDK's
`inc\ddk` and `inc`, and VC6's `VC98\Include`.

**Import check.** Every sample driver build lists its imports (`dumpbin
/imports`) and compares the module and routine pairs against the build's
allowed set; a hosted build's set is exactly
[design record 03](design/03-hosted-builds.md), section 2, plus what the
sample's own glue imports, which is listed separately so that the
library's share stays visible. Built for the samples' driver
(2026-11-21, with `msgsoak`): `src\samples\platform\wdm\build.cmd` lists
the imports of `msgsmpl.sys` and `msgsmp2.sys` and fails an image that
imports anything on neither `test/build/imports-default.txt` (the
library's) nor `src/samples/platform/wdm/imports-glue.txt` (the driver's
own: its PnP, power, lock and port routines, and on x86 the three
compiler helpers that `ntoskrnl.exe` exports); a build with
`MSGSMPL_DEFS` (the trace) is a test build and is not checked. The other
sample drivers are not checked this way yet.

### The legacy DDKs

NT 4.0 was an attempt, kept only if it works (owner, 2026-11-16, and
2026-11-17 for NT 4.0 alone); it worked and is kept ([roadmap](roadmap.md),
Phase 5, open from 2026-11-21 and closed 2026-11-22). The
attempt compiles the header under the NT 4.0 DDK below where the
2000-DDK legacy build does not load. As Phase 5's preparation (owner,
2026-11-21, before the phase opened that day) the NT 4.0 load probe of
[design record 01](design/01-fake-irq.md), section 7, step 2, is built
with this kit and Visual C++ 6.0 (`test\build\run.cmd nt4`, below), the
legacy build under `MSI4NT_NT4_DDK` (section 7.1 of that record; the
name accepted, owner, 2026-11-21); nothing built with it has been run. NT 3.5, NT 3.51 and NT 3.1 were
dropped (owner, 2026-11-17; NT 3.1 had been closed as out of reach on
2026-11-16, Phase 7: no APIC-mode HAL) and taken up again by Phase 14
(owner, 2026-11-22): the legacy sample for them is built with the NT 4.0
DDK (and, for NT 3.1, the NT 3.1 DDK's libraries), as the rows below
say; no build under the NT 3.51 DDK itself is made.

| Phase | Builds | Toolchain | On hand |
|---|---|---|---|
| 5 | NT 4.0 legacy sample, where the 2000-DDK build will not load | NT 4.0 DDK (4.0.1381) + Visual C++ 6.0 | yes: `tools/nt4ddk` |
| none (it was Phase 5's until 2026-11-17, dropped; Phase 14 uses the NT 4.0 DDK's build, next row) | NT 3.51 and 3.5: nothing is built under this kit, and none is planned | NT 3.51 DDK (3.51.1057.1) + Visual C++ 6.0 | yes: `tools/nt351ddk` |
| 14 (owner, 2026-11-22) | NT 3.5 and 3.51: the legacy sample with `MSGSMPL_NT35` and `MSGSMPL_PIC` (design record 11); the NT 3.51 DDK is not needed: the NT 4.0 DDK's build loads there | NT 4.0 DDK + Visual C++ 6.0 (`src\samples\platform\nt-legacy\build.cmd`, into `out\samples\nt35`) | yes |
| 14 (owner, 2026-11-22) | NT 3.1: the legacy sample with `MSGSMPL_NT31` and `msgping.exe` marked 3.10 (design record 11, section 11) | the NT 4.0 DDK's headers, the NT 3.1 DDK's import libraries (`NT31DDK_ROOT`), the NT 3.1 Win32 SDK's run-time library for `msgping.exe` (`NT31SDK_ROOT`), Visual C++ 6.0 | yes |
| 7 (closed as out of reach 2026-11-16; dropped 2026-11-17; taken up by Phase 14, 2026-11-22) | NT 3.1: nothing is built for Phase 7 itself | NT 3.1 DDK + Visual C++ 6.0 | yes: `tools/nt31ddk`, `tools/nt31sdk` |
| 11 | KMDF sample | a DDK/WDK with KMDF 1.x for 2000 SP4/XP (roadmap Q10) | no |

Only the parts that build x86 drivers were taken from each disc: `bin`, `inc`
and the x86 libraries, never the MIPS, Alpha or PowerPC trees, help files,
test kits, sample sources or localised editions.

| Kit | Location | Contents | Checked on 2026-11-01 |
|---|---|---|---|
| NT 4.0 DDK | `tools/nt4ddk` | `bin` (x86), `inc`, `lib\i386\free` and `checked` | VC6 compiles and links a test driver against `inc` and `NTOSKRNL.LIB` |
| NT 3.51 DDK | `tools/nt351ddk` | `BIN` (x86), `INC`, `LIB\I386\FREE` and `CHECKED` | the same |
| NT 3.1 DDK | `tools/nt31ddk` | `BIN` (incl. `I386\FREE`/`CHECKED`: `BUILD.EXE`, kernel debugger), `INC`, `LIB\I386\FREE` and `CHECKED` | the same, linked with `/subsystem:native,3.10` |
| NT 3.1 Win32 SDK | `tools/nt31sdk` | `BIN\I386` (`LINK32`, `LIB32`, `MASM386`, `NMAKE`), `H`, `LIB\I386` | - |

**NT 3.1 has no x86 compiler on the disc**: the NT 3.1 Win32 SDK ships C
compilers for MIPS and Alpha only, the x86 one having been a separate
product. VC6 compiling against the NT 3.1 DDK's headers and libraries builds
and links a driver; whether the result loads on NT 3.1 was never tried (Phase 7 closed
without a guest).

Whether the NT 4.0 DDK is needed at all depends on whether the 2000-DDK
legacy build loads on NT 4.0, which Phase 5 tests early: its first step
is to confirm that the routines of the library's thread and the
affinity routine exist on NT 4.0 and behave there (roadmap Q9).

## Test devices

MSI can only be demonstrated with a device that (a) has an MSI/MSI-X
capability and (b) can be made to raise an interrupt on demand with no
external stimulus.

| Back-end | Device | Why | Trigger | Where |
|---|---|---|---|---|
| `edu` | QEMU `-device edu` (`1234:11E8`) | purpose-built test device: MSI-capable, raises an IRQ on a register write | write any non-zero value to `0x60`; ack by writing it back to `0x64` | QEMU only |
| `e1000e` | Intel 82574L (`8086:10D3`) first; other family members only after their own capability check and register variant | cheap real PCIe NIC with MSI and MSI-X, fully public datasheet, software-triggerable interrupts | unmask the cause in `IMS`, then set it in `ICS` (Interrupt Cause Set); acknowledge per mode (below) | QEMU `-device e1000e`, VMware, real hardware |

`ICS` raises only causes unmasked in `IMS`. Acknowledgement depends on the
interrupt mode: a blanket `ICR` read clears every pending cause, including
those of other MSI-X vectors, so in MSI-X mode the back-end maps causes to
vectors in `IVAR` and acknowledges only its own cause, by a write-1-to-clear
of that cause in `ICR`. The back-end turns auto-clear and auto-mask off
(`EIAC`, `0x000DC`, and `IAM`, `0x000E0`, zero): on the 82574 an `EIAC`
auto-clear also clears the cause's `IMS` bit, which would leave every later
trigger masked unless each interrupt re-enabled it. The 82574 datasheet's
sections on interrupts (7.4) and the interrupt registers (10.2.4) own the
exact sequence; the back-end source cites them.

One trigger is not always one message on this device as QEMU models it:
its interrupt throttling sends a message at the end of an interval for
any enabled cause that is still pending, also one it has already sent a
message for, so the routine can be entered once more and find no cause.
The samples report such entries and do not count them as duplicates
([design record 02](design/02-sample-drivers.md), section 5, "What is
counted", and section 5.2).

That sequence is the 82574's. The family is not uniform: the 82573 has no
MSI-X; the discrete I210 and I211 use the extended `EICS`/`EIMS`/`EICR`
registers for MSI-X; and the chipset-integrated I217, I218 and I219 have no
MSI-X at all. The back-end matches explicit device IDs and adds a variant
per part, never the whole family by vendor ID.

**Not usable:** QEMU `e1000` (no MSI), VirtualBox's `82540EM/82545EM` (no
MSI).

## The Phase 2 test driver and the host tests

- **Host tests**: `test\host\run.cmd` builds `test/host/test_core.c` with
  Visual C++ 6.0 and runs the header's pure core (the capability walk, the
  MSI and MSI-X sequences, the command register, the small decisions of
  design record 01, `MsgIrqUninitialize`'s among them) against a simulated
  function, with fault injection.
  It first runs `test/host/check-header.ps1`, which fails when the header's
  "Version" and "Last edited" comment lines differ from its macros or
  `MSI4NT_DATE` is older than the last commit that touched the header.
  It then uses Python 3.7 or later and Git with `git archive --mtime`
  support to verify the package, rebuild its ZIP from the local
  `v1.1.2` tag and run the release verifier tests. By default, missing
  Python, Git, the checkout or the local tag produces a warning and
  the host tests continue. Passing a ZIP path requires release
  verification and checks that archive.
  [Release verification](../../releases/README.md)
- **Whole calls**: `test\host\calls.cmd`, also run by
  `test\build\run.cmd x86`, builds `test/host/test_calls.c` with the
  Windows 2000 DDK, as the WDM build, as the classic one, and as that with
  `MSI4NT_PIC_ENABLE`, and with WDK 7.1, where it is found, for x64. A
  fifth build is the default WDM one, for what `MsgIrqInitialize` asks a WDM
  layer for on each system. It runs `MsgIrqReArm` and `MsgIrqConnect` as a
  driver has them, in a program, against a small stand-in for the kernel,
  the processor, the local APIC and the function.
- **Configurations**: `test\build\run.cmd [x86|amd64|all]` compiles
  and links the library alone as C and C++, including declarations-only
  builds and supported tuning options. Each image is held to its import
  manifest. Classic uses imports-classic*.txt; imports-legacy*.txt are
  retired. Deprecated HOSTED/LOADS_ON_9X and LEGACY_NT names build;
  NT35, NT31 and PIC_MODE are accepted and ignored where formerly used.
  NO_PIC_MODE is accepted with classic; PIC_ENABLE is classic-only and
  refused with NO_PIC_MODE. CLASSIC_NT is refused on amd64 and with
  CALLER_AFFINITY. The nt4 configuration also builds with that kit.
  Publication is on for class 4 and classic unless NO_PUBLISH; system 0
  does not publish. Before 2000 registry and thread handles omit
  OBJ_KERNEL_HANDLE and close within the same library call. Publication
  guest readings remain owed. The WDM image checks the platform
  before it asks the WDM level. Missing lookup on qualifying NT reports
  InitReason 8. Record 16 owns these checks.
  The earlier C++ configuration set was run on 2026-11-21 with Visual C++ 6.0 and
  the 2000 DDK (x86) and WDK 7.1 (amd64): every configuration compiles
  and links as C++ with no warning at `/W3 /WX`, and each C++ image
  imports exactly what its C image does. The header needed no change for
  it; `configs.c` includes the kit's header inside `extern "C"` for the
  2000 DDK ([integration](../using/integration.md), "C++ drivers"). It then lists each image's imports (`link /dump
  /imports`) and fails when one is not on its build's list
  (`test/build/imports-default.txt`, `imports-hosted.txt`,
  `imports-legacy.txt`; [integration](../using/integration.md),
  "Imports"), so a compiler helper such as `_allmul` cannot slip in.
  Module names are compared in any case, routine names exactly (the
  loader finds an import by its exact spelling); two fixed listings,
  `fixture-module-case.txt` (must pass) and `fixture-routine-case.txt`
  (must fail), check the check itself before anything is built.
  `test\build\run.cmd nt4` (not part of `all`; `NT4DDK_ROOT`, default
  `tools\nt4ddk`) builds instead, into `out\configs\nt4\`, the NT 4.0
  load probe's images and `m4nload.exe`, the program that starts them
  in a guest, and `m4nevt.exe`, which prints the guest's System log of
  that start ([design record 01](design/01-fake-irq.md), sections 7.2
  and 9.1; built 2026-11-21, and run in NT 4.0 guests the same day:
  "NT 4.0's load probe", below, and section 7.3 of that record): the
  control `m4nctl.sys`, the
  probe `m4nprb.sys` (the legacy build, from the NT 4.0 DDK alone) and
  the probe built with the Windows 2000 DDK alone, `m4nprbk.sys` (since
  2026-11-22 both are the legacy build as it is; until then they, and
  the probe without the two routines the NT 4.0 DDK lacks and with each
  of them alone, were built with the method the legacy build had before
  section 7.5 of that record, behind a test macro that is gone); the
  two name probes `m4nnams.sys` and `m4nnamq.sys` (2026-11-22), the
  control with one reference of its own to `KeSetSystemAffinityThread`
  or to `KeQueryActiveProcessors`, never called, which keep section
  7.3's finding readable from the tree; and the binding probe of section 7.4 (`bind.c`,
  2026-11-21), which calls section 7.1's replacement for the two
  routines without the library: `m4nbind.sys` with the NT 4.0 DDK, and
  `m4nbinq.sys` with the Windows 2000 DDK and `KeQueryActiveProcessors`
  besides, for 2000 and XP only. Each is linked as the NT 4.0 DDK links a driver
  (versions 4.00, section alignment `20h`) and must import **exactly**
  its manifest, no name more and none fewer: the control
  `imports-probe-control.txt`, a probe that list and
  `imports-legacy.txt` together, a name probe the control's list and
  its one name (given in `run.cmd`),
  `m4nbind.sys` `imports-probe-bind.txt` (20 names, among them
  `ZwSetInformationThread` and the data import `KeNumberProcessors`),
  `m4nbinq.sys` `imports-probe-binq.txt` (those and
  `KeQueryActiveProcessors`),
  `m4nload.exe` `imports-probe-load.txt`, `m4nevt.exe`
  `imports-probe-evt.txt`. As the configurations are,
  each driver image is built as C and again as C++
  (`<name>_cpp.sys`, held to the same manifest; `probe.c` includes the
  kit's header inside `extern "C"` for C++), both kept (owner,
  2026-11-21, "both kept for every configuration"); built so on
  2026-11-21, every C++ image importing exactly its manifest. A guest
  is given the C images. `m4nload.exe` and `m4nevt.exe`, user-mode
  programs that do not include the header, are built as C only.
  `src\samples\msgtest\build.cmd` runs it for its architecture first, so
  a configuration that does not compile, link or pass the import check
  fails the build. (The test driver's own code is not held to the
  library's lists: its timing arithmetic uses `_alldiv`.)
- **The samples of Phase 3**: `src\samples\msginfo\build.cmd` and
  `src\samples\msgping\build.cmd` (`x86`, `amd64` or, the default,
  both) each build their program and the driver it talks to into
  `out\samples\<arch>\`: `msginfo.exe` with `msginfod.sys`, `msgping.exe`
  with `msgsmpl.sys` and `msgsmpl.inf`; every driver image is checked for
  the library's signature. The x86 build sets the PE WDM driver flag
  and native subsystem version 1.10 and stages `msp9x.inf` for NTKERN
  on Windows 98 SE and ME. [Sample link settings](../RESULTS.md#9x-compatible-sample-regression-on-nt)
  Install the INF for the QEMU edu with `msgsmpl.sys` beside it
  and use `msgping.exe` to exercise INTx fallback after the device starts.
  `msgsmpl.sys` is built with the ISA claim and `MSI4NT_NO_PUBLISH`. It
  uses the standard bus interface on NT and PCI configuration IRPs on 9x.
  The [sample lifecycle](design/02-sample-drivers.md#51-the-drivers-lifecycle)
  covers the device and claim threads and the 9x configuration wait.
  Stop, removal, power transitions and unload remain unverified on 9x.
  `msginfod.sys` has an unload routine: `msginfo.exe` starts its service,
  asks and stops it again within one run, under a named mutex. The
  samples' decisions that need no system (`msgrule.h`) are run by
  `test\host\run.cmd` (`test_samples.c`). Both drivers compile and link
  for x86 and amd64 and were run in QEMU on 2000 SP4, XP SP3 and XP x64
  SP2 on 2026-11-16 and 17: section 5.2 of the record holds what was
  run, what was read and what was not shown, and "The Phase 3 samples
  in a virtual machine", below, how.
- **Test driver**: `src\samples\msgtest\build.cmd x86` (or `amd64`, with
  `WDK71_ROOT`) builds `msgtest.sys` (default build), `msgtesth.sys`
  (hosted build), their two builds with the legs of the library's
  thread (below) and, on x86, `msginst.exe` into `out\msgtest\<arch>\`.
  In a guest with QEMU's `edu` device, `msginst <inf> [hardware id]`
  installs one of the two INFs on it (Windows 2000 wants the full hardware
  ID, `PCI\VEN_1234&DEV_11E8&SUBSYS_11001AF4&REV_10`); installing the other
  one then exercises the removal path. The driver runs its checks at
  `IRP_MN_START_DEVICE` and writes one `MT: <check> PASS|FAIL` line each,
  then `MT: RESULT PASS|FAIL`, to the debug console at port `E9h`
  (`-device isa-debugcon,iobase=0xe9`), together with the library's own
  trace lines (`msi4nt: ...`). Its unload ends the library's copy with
  `MsgIrqUninitialize`, starts it again and ends it again, and writes
  `MT: uninit-init-uninit` and `MT: uninit-mapping-released` (the local
  APIC page's address is valid before the end and not after it); a start
  with a live connection writes `MT: uninit-while-connected-in-use`
  ([design record 01](design/01-fake-irq.md), section 10). The legs of
  the roadmap's questions Q3, Q15, Q16 and Q14 (the held message, the
  IDT gate, the configuration routes at a removal, the quarantine and
  the image it keeps) are selected by driver key values of their own,
  off by default, and run by the rows of that name in the unattended
  runs ("The rows of Q3, Q15, Q16 and Q14", below); `msginst -q
  <service>` prints a service's state as the service controller gives
  it, which for a kernel driver is `RUNNING` while the driver is
  loaded.
- **The ISA claim's test devices** ([design record 05](design/05-extra-interrupt.md),
  section 7): QEMU's `rocker` (`1B36:0006`, MSI-X only, no INTx pin) with
  `msgtestr.inf`, and `pc-testdev`, whose ports `2000h` + *n* set the
  level of ISA input *n* (the listen and brake stimuli). `pc-testdev`'s
  own ports `E8h`-`EBh` shadow a debug console at `E9h`, so the test driver
  writes every line to port `402h` as well: add a second
  `-device isa-debugcon,iobase=0x402` and read that log. The driver key's
  values that select each test are listed at the top of `msgtest.c`.
- **The second pool's test machines** (record 05, sections 2.9, 3.5 and
  7): an emulator whose machine can be given IOAPIC inputs above 23 (a
  second IOAPIC, or one IOAPIC of 120 inputs), devices declared in its
  ACPI tables with interrupts there (present, hidden by `_STA`, hidden
  by `_OSI`), and a test line the host can move to any such input and
  pulse or hold over the monitor. The legs of section 3.5 used a build
  of the owner's QEMU fork with three machine options for this
  (`ioapic2`, `ioapic-wide`, `acpi-irq-test`, all off by default); stock
  QEMU has none of them, and on it the pool can only be shown to find
  no input.

## The bench kit (real machines, before the test devices)

The test driver above is the emulator's: it writes its log to debug
consoles at ports `E9h` and `402h`/`403h` (on a board such a port can be
a chipset register; on many Intel ones `402h` is the ACPI PM1 enable
register) and raises interrupts through the `edu` and `rocker`
registers, a thousand pings at a time. It must never be bound to a real
device. `build.cmd` therefore also builds **`msgbench.sys`**, the same
source with `MSGTEST_BENCH`, for a first look at real machines with a
spare card that cannot be made to interrupt:

- No port I/O of its own (the library's claim still reads the ELCR, as
  in any client), no debug console: the lines go to
  `%SystemRoot%\MSGBENCH.LOG`, appended at `PASSIVE_LEVEL`.
- The function's BARs are never mapped or touched; MSI only (MSI-X
  would have the library write the table in the device's memory);
  nothing is raised and nothing waits for a message.
- Settings from the service's `Parameters` key (a `.reg` file sets them
  on 2000, which has no `reg.exe`): `Isa`, `IsaShare`, `IsaQuiet`,
  `IsaExclude`, `IsaPools` (the second pool only with `BenchHigh` 1 as
  well, its budget at most 16 translations a boot), `UseLastIrq` (the
  claim's only candidate is the ISA IRQ the last claim of an IRQ of its
  own got, kept as `LastIrq`). Every stimulus and expectation of the
  emulator legs is left out.
- The sequence at each start: the mode; the capability; the parameter
  refusals. For the own-line-only check (without `Isa`), a line
  reported shared must be refused before any device write; an exclusive
  one is not connected (a
  level line with a routine that claims nothing). With `Isa`: the claim
  with its listen and the reason for each IRQ (and, in the second pool,
  each input); the refusals while it is held; the connect on it, the
  vector and IRQL and whether they agree, MSI and Bus Master Enable on
  and Interrupt Disable set in configuration space; two seconds in
  which the routine must not be entered; the refusals while connected;
  the disconnect, MSI off; the release; a claim of the same IRQ again
  (or a join of it again); a connection kept until the stop or removal.
- A function the firmware routes no interrupt for (some laptops of 2012
  with the Intel 7 Series USB 3 controller) is started all the same, as
  xHCI98 does from its 3.4.2.0: at `IRP_MN_FILTER_RESOURCE_REQUIREMENTS`
  on XP and XP x64 a copy of the PCI driver's one configuration without
  its interrupt follows it, and on Windows 2000 the interrupt is taken
  out (asking 2000's ACPI to route it can stop the system with 0xA5); a
  list of another shape passes unchanged on XP and is withdrawn on 2000
  (the start then fails), and a list with no interrupt passes unchanged.
  The start then reports no own line, and the claim goes on. The test
  value `BenchStripAll` 1 makes XP take 2000's route.
- `msgbench.inf` offers it only to class codes `0C0330` (xHCI) and
  `0200` (Ethernet), and `msginst -b <inf> <bus> <dev> <func>` installs
  it only on such a function that has no driver running (none
  installed, or disabled since the last power-on). `msginst -w`, `-d`,
  `-e` and `-x` show, disable, enable and remove the function at a
  location; `-l PCI\` gives each PCI function's location and name. `-e` enables
  globally and for the current hardware profile (Device Manager's
  Disable sets the profile's flag, `CSCONFIGFLAG_DISABLED`, which a
  global enable leaves set), and `-e`, `-d` and `-b` read the device's
  state back and fail when it is not what was asked.

What a spare card shows this way: the HAL's mode, the free ISA IRQs and
the claim, exclusive and (with two cards) joined, the vector and IRQL
agreement, MSI armed and disarmed, a listen and a window that hear
nothing, the release and a clean removal, and on a machine with a wide
IOAPIC the second pool's scan. What it cannot show: a message arriving,
the brake, the listen hearing something, delivery after a re-arm or a
resume. A message arriving on real hardware is the MSI4NT Monitor
demo's part. The kit itself (batch files, a run list, the `.reg` files)
is assembled outside the tree. Its first real machine (2026-11-12, XP
on `halmacpi`, a USB 3 controller the firmware gives no interrupt) is in
[design record 05](design/05-extra-interrupt.md), section 3.3, and so
is the demo's first run on a real machine (2026-11-12, an HP EliteBook
8470p, XP x86, the same kind of controller with no interrupt line):
ten messages raised through a claimed ISA IRQ, ten taken, none lost;
plain MSI on one machine and one device, with no sleep cycle and no
sharing. The same machine under XP x64 (2026-11-16, by the owner's
report): it worked, and the claim was given IRQ 6; the device, the
message count and the tool's output were not recorded.

## Test rigs

### Virtual machines (primary, scriptable)

**Initial testing is on QEMU** (owner, 2026-11-01). Every phase up to
Phase 8 is developed and closed on QEMU alone; real hardware enters at Phase
9 ([roadmap](roadmap.md)).

**The machine is `q35`** (owner, 2026-11-01): ICH9 with PCI Express, LAPIC
and IOAPIC - the kind of platform MSI is actually used on. The scripts name
the machine type in one place per base system (`test/qemu/images.ini`), so
that a versioned type (`pc-q35-<version>`) can be pinned there and the
slot-to-PIRQ routing does not move between QEMU releases; the runs of
2026-11-17 were made with one emulator build and the plain names `q35` and
`pc`, and no versioned type is pinned yet. `edu` is a conventional PCI device and
sits on the root bus; `e1000e` is a PCIe device and sits on a root port or
the root bus. The ICH9 routes the slots' INTx lines onto PIRQ A to H, which
reach GSIs 16 to 23; which pin each test device really lands on is read
from the guest (its translated resource, and `msginfo`), not assumed from
the command line.

- **Storage on `q35`.** Its built-in disk controller is ICH9 AHCI. 2000
  ships no AHCI driver and XP needs one supplied at Setup; NT 4.0 has
  none at all. **2000, XP and XP x64 boot from an added PIIX3 IDE
  controller**, the answer recorded for roadmap Q4 ([design record
  09](design/09-q35-boot-disk.md), section 6, which holds the owner's
  decision): for a machine whose name begins `q35` or `pc-q35`,
  `test/qemu/m4nqemu.py` adds `-device
  piix3-ide,id=pide,bus=pcie.0,addr=0x1e` (the guest sees it at 0:30.0,
  `8086:7010`, beside the ICH9's AHCI function, which stays in the
  machine unused) and puts the boot disk on it as `ide-hd`, unit 0 of
  the first channel, first in the boot order, with the geometry
  `lcyls=1024,lheads=255,lsecs=63`; the folder the guest takes its
  programs from is a second `ide-hd` on the second channel, the result
  disk unit 1 of the first, and `-boot strict=on` keeps the firmware to
  that order. The bases of 2000 also carry `-global
  ide-device.win2k-install-hack=on`. Every `q35` base was installed,
  moved or prepared that way (record 09, section 2). A boot disk for the
  NT 4.0 guest on `q35` is not covered by that answer: it is an item of
  roadmap Phase 5 ([design record 01](design/01-fake-irq.md), section
  7).
- **Accelerator.** On a Windows host, `-accel whpx,kernel-irqchip=off`, with
  `-accel tcg` as the fallback where WHPX wedges a guest's Setup. Probe WHPX
  on a new host first.
- **Accelerator differential.** An interrupt storm or lost interrupt seen
  under TCG may be the accelerator's: reproduce it under WHPX before
  treating it as an msi4nt defect.

For every guest:

- `-device edu` and `-device e1000e`, in slots whose INTx lines map to
  different PIRQs from each other and from the ICH9's own devices, so that
  each borrowed pin is private (roadmap Q11); the scripts fix the slot
  numbers and the machine version, and the first run on a new QEMU release
  confirms the routing.
- `-smp 1` for the uniprocessor HALs; `-smp 2` for `halmacpi` / `halmps`.
- Check with the monitor's `info pci` that the devices are present where
  expected, with `msginfo` that each device's MSI/MSI-X capability is there,
  and with `msgping` that a test interrupt arrives under each accelerator in
  use (TCG, WHPX). On a Linux host, KVM with its in-kernel LAPIC
  (`kernel-irqchip=on`, the default) and with QEMU's (`off`) count as two
  more accelerators for the differential, since the two deliver MSI through
  different code.
- The scripts in `test/qemu/` boot each image, have it run the samples
  by itself from an attached folder, and capture what they write
  ("The unattended runs (`test/qemu`)", below).
- XP x64 (Phase 2b) on `q35` with `-smp 2`, from its own image; Server
  2003 x64 the same way, from an image installed for it (2026-11-22;
  "Windows Server 2003 x64", below).
- Images, one per row of the [HAL matrix](../msi-info/nt-hal-matrix.md):
  2000 and XP each on `halaacpi`, `halmacpi`, `halapic`, `halmps`, `hal.dll`
  and `halacpi.dll` (roadmap Phase 4; the MPS HALs are run on a machine
  without ACPI tables, `acpi=off`); NT 4.0 on `halapic`/`halmps` and on
  `hal.dll` for Phase 5's attempt; for NT 3.1, 3.5 and 3.51 the Standard PC image of Phase 14 (they were dropped on 2026-11-17 and taken up again on 2026-11-22).
- OS images are external files that the scripts reference; none is checked
  in.

### The monitor demo in a virtual machine

The `q35` guests above have a QEMU xHCI controller behind a PCI Express
root port, an emulator's model of a USB 3 controller. QEMU's `qemu-xhci`
has MSI-X only (MSI with `msi=on`), its `nec-usb-xhci` both; the demo
driver asks for MSI where there is one, else MSI-X. `out\demo-qemu\`
holds a driver that also writes its steps to QEMU's debug console (port
`E9h`).
The demo builds for amd64 too (`src\samples\demo\build.cmd amd64`, WDK 7.1;
owner, 2026-11-23: "Add amd64 build (Recommended)"), into the `amd64`
subfolders of `out\demo\` and `out\demo-qemu\`, for XP x64 guests.

On the guest (an APIC-mode HAL, such as XP's "ACPI Multiprocessor PC"):

1. Copy `msgdemo.sys`, `msgdemo.inf` and `M4NMON.EXE` to a folder.
2. Install the driver on the controller
   ([MSI4NT Monitor](../using/msi4nt-monitor.md), "Installing the
   driver"). On a `q35` guest with a shared controller line, the driver
   proceeds from the own-line refusal to an explicit ISA claim. If no
   usable ISA IRQ is found, the window says "The controller's IRQ may be
   shared: set PinPrivate to 1 if it is not (NO_VECTORS)". Set `PinPrivate`
   only when the controller's line is private.
3. Run `M4NMON.EXE`. **Fire interrupt** makes the controller interrupt
   once; attaching a USB device to the controller (QEMU's monitor:
   `device_add usb-tablet,bus=xh.0`) or removing it counts as a port
   change.

The 2000 `q35` base runs the "Standard PC" HAL, so the window shows
`HAL_UNSUPPORTED` there. In QEMU on XP, a second controller model that
appeared after the demo's install was given the demo by Windows without
a question, and both the CriticalDeviceDatabase entry and `oem0.inf`
were there after the install (the monitor page's warning).

### The developer guide's example in a virtual machine

`src/samples/guide/build.cmd` also builds `msgguidt.sys`: the guide's
example driver with the edu device's routines of `src/samples/guide/test/gdtest.h`
in place of its empty "your device" routines, installed on the edu by
`src/samples/guide/test/msgguidt.inf` (`msginst.exe msgguidt.inf
"PCI\VEN_1234&DEV_11E8&SUBSYS_11001AF4&REV_10"`) or `msgguids.inf`. It
writes its steps to port `402h`: each unmask raises the edu 20 times and
counts what reached the ISR; the DPC's work reads a register and counts
a run with the device unmapped or not in D0 as a defect. A few seconds
after the first start it raises a burst and at once takes the device to
D3, brings it back to D0, and sends it a query-stop and a cancel-stop of
its own; then with `msgguidt.inf` (`GtMode` 0) it raises without pause
until the device is removed, and with `msgguids.inf` (`GtMode` 1) it
sends a query-stop and a stop and leaves the device stopped.
`msginst -r "PCI\VEN_1234&DEV_11E8"` removes it; `M4NMON /save <file>`
shows its snapshot and history.

On XP SP3 (`q35`, ACPI Multiprocessor PC, `-smp 2`, 2026-11-12): the
claim took ISA IRQ 3, the connect gave vector 1B2h, data 00B2h; 20 of 20
raises reached the ISR after the connect, after the D3-D0 re-arm and
after the cancel-stop's connect on the same claim; no DPC work ran with
the device out of D0 or unmapped. Removed while raising (some 2800
interrupts, every 1 ms or so): no DPC work after the unmap, the guest
went on. Removed after a stop: no register hook ran at the removal. Each
time the disconnect and the claim's release returned OK and the history
held every event.

With `msgguidx.inf` (`GtMode` 2) on QEMU's qemu-xhci, which has MSI-X
only: a query-stop in D3 was refused with nothing called; after the D0
re-arm, a surprise removal of the function, still there, disconnected
it with OK and released the claim, and the removal after it ran no
register hook. Whether that controller model really enters D3hot was not
checked.

The same legs again on the example in its later form (the removal shuts the gate
first, probes three ways and quarantines whenever in doubt), XP SP3,
`-smp 2`, 2026-11-12: with `msgguidx.inf` the query-stop in D3 was
refused, and the surprise removal of the present function was probed
present, made quiet and disconnected with OK; with `msgguidt.inf` a
removal while raising (some 1700 interrupts) ran no DPC work after the
unmap. The gone and unknown rows of the guide's teardown table were not
reached in a guest: these guests have no way to make the bus driver
refuse a configuration read or to pull the function.

Again on the example with `MSGIRQ_DISCONNECT_ABSENT_ONLY` for a function
not found there at a removal, and without the Memory Space Enable step
out of D0 (msi4nt now leaves an MSI-X table alone outside D0), XP SP3,
`-smp 2`, 2026-11-12: with `msgguidx.inf` the query-stop in D3 was
refused (`C0000001`), the D0 re-arm returned OK, and the surprise removal
of the present function disconnected it with OK and released the claim
(7 events); with `msgguidt.inf` the whole sequence as before, and a
removal while raising (some 2200 interrupts) ran no DPC work after the
unmap, with the disconnect and the release OK (9 events). The
`ABSENT_ONLY` call itself was not reached, for the reason above.

### The library's thread in a virtual machine

The runs of [design record 01](design/01-fake-irq.md), section 11.10
(2026-11-17), were made with the guests and the tools of the next
section: the test driver's default and hosted
builds installed over each other (their results are the lines the
driver writes to its debug port), and the samples' driver in three
builds: the tree's, one with `set MSGSMPL_DEFS=-DMSI4NT_CALLER_AFFINITY`
and one with `MSI4NT_TEST_THREAD_STATUS=0xC000009AL`,
which makes `MsgIrqInitialize` behave as if the thread's creation had
failed with that status. The macro is for test builds only: the header
refuses it (a compile error) unless `MSI4NT_TEST_BUILD` is defined
too, and refuses a status that is not a failure; `test\build` checks
both refusals. So: `set MSGSMPL_DEFS=-DMSI4NT_TEST_BUILD
-DMSI4NT_TEST_THREAD_STATUS=0xC000009AL`. (The runs of 2026-11-17
were made before the second macro was required.) A driver image
that a run left loaded for the boot (a claim or a release left behind,
record 02, section 5.2) is not replaced by installing another build
over it: such a leg goes last in a boot.

The legs of that section's second table are in the test driver.
`src\samples\msgtest\build.cmd` also builds `msgtesta.sys` (the
default build) and `msgtestb.sys` (the hosted build) with
`MSGTEST_THREAD_LEGS`, which defines `MSI4NT_TEST_BUILD` and the
header's two hooks `MSI4NT_TEST_TARGET_HIGHEST` and
`MSI4NT_TEST_DRAIN_REJECT`; like the creation's hook, each is a compile
error without `MSI4NT_TEST_BUILD`, and `test\build` checks the
refusals. The two images have no INF of their own: they are copied to
the guest as `msgtest.sys` and `msgtesth.sys` and installed with those
drivers' INFs, one over the other as above. At each start, after the
usual checks, the legs write one line for each check, `MT:
<leg>-<check> PASS|FAIL` (the legs `target`, `reject-disconnect`,
`unwind`, `reject-connect`, `reject-disconnect-claim`,
`reject-connect-claim` and `own-thread`; the hosted build has them all,
the default build those that need no failing configuration access).
`target` needs two processors, and its `MT: affinity probe` lines say
what the probe of the caller's affinity found each time. Neither image
is in any release.

`build.cmd` builds `msgtestq.sys` too (2026-11-22), for x86 and amd64:
the hosted build with `MSGTEST_Q3_LEGS`, which defines
`MSI4NT_TEST_BUILD` and, on x86, the header's hook
`MSI4NT_TEST_IDT_REJECT` (a compile error without `MSI4NT_TEST_BUILD`,
and on amd64, which has no IDT confirmation; `test\build` checks both
refusals), and adds the roll-back leg and the EOI leg of roadmap Q3
([design record 01](design/01-fake-irq.md), section 2, "The roll-back
and the EOI, read"). They run at each start after the usual checks, and
the hosted build is used because there the pool and the configuration
access are the driver's own and can be made to fail. The image is
installed by the `-q3` rows of `test/qemu` (below) with the INF
`test/qemu/guest/M4NQ3.INF`, staged as `msgtest.sys`, and is in no
release.

### The Phase 3 samples in a virtual machine

How the runs of [design record 02](design/02-sample-drivers.md),
section 5.2, were made (2026-11-16 and 17), for whoever repeats them.

- Guests: XP SP3 and XP x64 SP2 on `q35` with two CPUs; 2000 SP4 with
  `halmacpi` on the `pc` machine with two CPUs (the `q35` 2000 guest
  runs the "Standard PC" HAL, which is the PIC-mode leg); `-device edu`
  at 0:5.0, and for the `e1000e` legs `-device e1000e` at 0:7.0; none
  of the three systems has a driver of its own for the 82574L. With
  the driver on both devices the `e1000e` is the second
  (`msgping /d:1`).
- The `e1000e` legs were made with the emulator's trace of the model's
  interrupt events beside them (`-trace "e1000e_irq_*" -D <file>`): the
  lines `e1000e_irq_msi_notify` and `e1000e_irq_msi_notify_postponed`
  are the messages the model sent, to be set against the routine's
  entries (the record, "The `e1000e` back-end"). On this device
  `msgping` ends a run through msi4nt that met entries without a cause
  with `RESULT QUALIFIED` and exit code 5, not with a pass: the
  program cannot tell a message the device sent twice from a routine
  entered twice, and that trace is the evidence that can. A send that
  follows a send with no `e1000e_irq_icr_clear_nonmsix_icr_read`
  between them is a repeat.
- The driver's own trace is a build option, off unless asked for:
  `set MSGSMPL_DEFS=-DMSGSMPL_TRACE=0x403` before the build, and
  `-chardev file,id=t,path=<file> -device isa-debugcon,iobase=0x403,chardev=t`
  on the guest. The port must be one nothing else of the machine
  decodes (not E9h where `-device pc-testdev` is present: its byte
  ports are E8h to EBh). A line is the time-stamp counter, the
  interrupt time in milliseconds, the processor, a word and two
  values, all hexadecimal; the emulator writes the file with some
  delay.
- Files, in one folder on the guest: from `out\samples\<arch>\` the two
  programs, `msgsmpl.sys`, `msgsmpl.inf` and `msginfod.sys`, and
  `msginst.exe` from `out\msgtest\<arch>\`. On XP x64 everything is the
  amd64 build: the x86 `msginst.exe` cannot install a device there
  (error E0000235h, inside WOW64).
- `msginst <folder>\msgsmpl.inf "PCI\VEN_1234&DEV_11E8&SUBSYS_11001AF4&REV_10"`
  installs the driver (2000 wants the full hardware ID). XP x64 asks
  at the install whether the unsigned driver is wanted ("Security
  Alert - Driver Installation"); Yes is enough, and no test signing is
  needed on that system.
- `msginfo`, then `msgping /own`, `msgping /isa`, `msgping`; a 2000 or
  XP guest that has just started shows Found New Hardware wizards for
  the test devices, which must be closed before anything is typed.
- Removal is `msginst -r "PCI\VEN_1234&DEV_11E8"`, `msginst -s` finds
  the device again, and `msginst -l "PCI\VEN_1234&DEV_11E8"` shows the
  device node's status. Whether `msgsmpl.sys` is loaded is the state of
  the service `msgsmpl` (`sc query msgsmpl` on XP; 2000 has no `sc`).
- A disable or a removal made by a program reaches the driver a second
  or two after the program starts, and on the x86 guests four to
  seventeen seconds after it with a run in progress: a run's trials slow
  kernel-mode work on the other virtual processor there (the record,
  "Where the time went"; not on XP x64). So an event is not aimed at a
  phase of a run by a delay: short runs are repeated in the background
  and the event lands where it lands (the record's loop legs).
- What these guests cannot do by themselves: a surprise removal (the
  emulator refuses to unplug from `q35`'s root bus, and on `pc` the
  unplug is the system's own eject), a stop, a start on a started
  device. For the runs of the record's section 5.3 a test-only filter
  driver made Windows send them.
- The filter rig (the record, section 5.3): **a test tool used for
  those runs (2026-11-17) and not kept in the tree** (owner,
  2026-11-17); it was in no release, and the record describes it. It
  was an upper filter, `msgflt.sys`, above `msgsmpl.sys`, installed
  with an INF of its own (`msgsmplf.inf`, in place of `msgsmpl.inf`)
  that named it in the device's `UpperFilters`, and a program,
  `msgfltc.exe`, that had it report a Plug and Play state for the
  device: `msgfltc fail` had the device removed by surprise, `msgfltc
  both` had it stopped and started, and `msgfltc rebalance` had
  Windows start it while it was started, with no stop before; on the
  three systems that start was followed by the removal of the device
  as failed. Where the start fails is known from one traced leg on XP
  only: the stack below the sample returned `STATUS_FAIL_CHECK`, which
  lower driver is not identified, and nothing of the kind was traced
  on 2000 or XP x64 (the record, section 5.3). Built with a port
  named, the filter logged each Plug and Play request it was sent to
  a debug console of the guest (as the driver's trace does; the two on
  different ports). Phase 4 has a test filter of its own, another
  one, which is in the test tree: "The test filter", below.
- A guest that was kept with the filter installed is not on the
  ordinary stack, and stays so: `msgsmplf.inf` wrote `UpperFilters` =
  `msgflt` into the device's hardware key (under
  `HKLM\SYSTEM\CurrentControlSet\Enum\PCI\VEN_1234&DEV_11E8...\<instance>`),
  and installing `msgsmpl.inf` over it does not take the value out.
  Go back to a snapshot from before that installation, or make the
  guest's overlay again. Where neither is to be had, by hand (written
  from the registration's documented form, and not run here): delete
  the `UpperFilters` value in every instance key of the device,
  restart and check that the device is started without it, and only
  then delete the service `msgflt` and `msgflt.sys` in
  `system32\drivers`; a device whose key names a filter that cannot
  be loaded is not started. A run made on such a guest afterwards is
  to be recorded as such, not as a run on a clean guest.
- In those runs, after `msgfltc fail` the device node had problem 43
  on XP and XP x64, where a disable and an enable brought it back; on
  2000 it came back only with a restart of the system (so there one
  such leg cost one boot). After `msgfltc rebalance` it had problem 12
  (XP, XP x64) or 10 (2000) and came back with a restart on each.
- Hibernation on XP and XP x64: `powercfg /hibernate on` makes the
  file; the XP SP3 guest offers S4 (and S3) only when it is started
  with no display adapter (`-vga none`), and then shows nothing. The
  emulator's process ends when the guest has written the file (S4 is
  a power-off), and the same disk started again resumes; XP x64 then
  waits at its welcome screen while the batch goes on behind it. What
  the attempts gave, and what they do not establish (no power request
  was traced one by one, and no failure or removal race was entered),
  is in the record, section 5.3.

### The unattended runs (`test/qemu`)

Roadmap Phase 4: one image per row of the
[HAL matrix](../msi-info/nt-hal-matrix.md), each started headless, running
`msginfo` and `msgping` by itself, and its output compared with a file
kept in the tree.

**The files.** `test/qemu/m4nqemu.py` (Python 3, nothing beyond its
standard library) is the whole host side. `images.ini` lists the base
systems and the images; `guest/` holds the three batch files and the
registry file a guest uses, and the command lists and installation
files of the images that run something else than the usual seven
commands; `filter/` holds test scaffolding that is in no release, a
filter driver and its program for the lifecycle rows ("The test
filter", below); `expected/<image>-<n>cpu.txt` is the
expected output of an image run with *n* processors. No image, emulator
or path is in the tree: a local file named by the environment variable
`M4N_LOCAL` says where the emulator, the base systems' disk images, the
prepared images and a work directory are (the script's first lines give
its form), and the samples are taken from `out\`, so the builds come
first (`src\samples\msginfo\build.cmd`, `src\samples\msgping\build.cmd`,
`src\samples\msgtest\build.cmd` for `msginst.exe`, and for the
filter's rows `test\qemu\filter\build.cmd`).

**A base and an image.** A base is an installed Windows as it is kept
outside the tree, never written to: every disk the script makes is a
copy-on-write overlay. `m4nqemu.py prep <image>` makes the prepared
image, once:

1. It starts the base on the machine the base was installed for,
   waits, and types one command (Win+R, the batch on the attached
   folder; `images.ini` says which keyboard layout the base has). That
   is the only typing in the whole rig.
2. The command, `guest/M4NPREP.BAT`, copies `M4NAUTO.BAT` to `C:\` and
   adds it to the system's `Run` key, so that every later logon runs
   `M4NRUN.BAT` from the attached folder when one is attached. For an
   image whose HAL is not the one the base was installed on, it then
   **adds a start entry for the HAL**: the HAL file (and where the
   HAL needs the other kernel, the kernel) is expanded with the
   system's own `expand` from the cabinets of the system's own driver
   cache (`%SystemRoot%\Driver Cache\i386`: `driver.cab`, then the
   service pack's cabinet, the later one that holds the file being the
   one it is taken from), each cabinet into a directory of its own
   under `C:\m4nhal`, which is removed and made again first, so that
   no file left from an earlier attempt can be taken for an expanded
   one. The file is copied into `system32` under the name
   `images.ini` gives and compared with what was expanded (`fc /b`).
   `boot.ini` keeps every line it had and gets one more entry, with
   `/HAL=` (and `/KERNEL=`), put first under `[operating systems]`:
   the loader starts the first entry that names the default path, and
   both entries name the same one. One line is changed, the menu's
   `timeout`, to 3 seconds. The installed `hal.dll` and
   `ntoskrnl.exe` are not touched, nothing is copied in from outside
   the guest, and `boot.ini` as it was is kept as `C:\BOOT.M4N`: a copy
   the batch makes and compares with `boot.ini` byte for byte (`fc
   /b`). A `C:\BOOT.M4N` that is there already is used only when it
   compares equal to `boot.ini` as it is now; one that differs is
   refused and the batch ends with nothing changed, since it would be
   an older `boot.ini`, and a new file made from it would drop
   whatever had been added since (the batch before this one kept any
   backup it found and built on it; no base used here had one). What
   the batch wrote, with the cabinet each file came from, the files'
   sizes and dates, the line numbers it checked and both forms of
   `boot.ini`, is kept beside the image as `<image>.prep.txt`.

   *How the new `boot.ini` is made, and checked.* The batch writes it
   from `findstr /n "^"`'s numbered listing of the old file, which
   lists every line, a blank one and one that begins with a semicolon
   included. (The batch before this one read the file with `FOR /F`,
   which passes over both kinds, and its line count left blank lines
   out, so the loss of such a line would have gone unnoticed. The
   `boot.ini` of each base used here has five lines and none of
   either kind, so no image lost one.) Only the guest's own tools are
   used: the command processor, `findstr`, `find`, `fc`, `copy`,
   `attrib`. What was written is then checked for what it has to be,
   by other means than it was made with:
   - the alternate entry is in the new file once, byte for byte as it
     was written, on the line after `[operating systems]`, which is on
     the line it was on;
   - the timeout line is there once, on the line it was on, and reads
     `timeout=3` and nothing else;
   - with those two lines taken out of the new file and the timeout
     line out of the old one, the two are the same bytes (`fc /b`):
     every other line is a line `boot.ini` had, in its order,
     unchanged, and none is missing;
   - the new file has one line more than the old one, blank lines
     counted.

   *What those checks prove, and what they rest on.* The third is a
   comparison of two outputs of `findstr` (the old file without its
   timeout line, the new one without its two lines), not of
   `boot.ini`'s own bytes, and `findstr` ends every line it writes
   with a line end. By itself it therefore takes a `boot.ini` whose
   last line has no line end for one that has: tried with made-up
   files on a host (2026-11-17), the two outputs compared equal and
   the counts were five and six, so such a file would have been
   accepted and its missing line end silently added. The text here
   said until then that the comparison fails in that case; it did
   not. The batch now checks the listing against the file itself, and
   first, before it writes anything: every line of the numbered
   listing, written back with `echo` exactly as the new file's lines
   are written, must give `boot.ini` byte for byte (`fc /b` against
   `C:\BOOT.M4N`, itself compared with `boot.ini`). A `boot.ini` of
   which that does not hold is refused with nothing changed, and
   nothing is normalised: a last line without its line end, a line
   that begins with a colon (the listing's separator), a line end
   other than CR LF, any line the listing or `echo` would alter. Once
   it holds, the listing is `boot.ini`, line for line and line end
   for line end, and the three checks of the new file are statements
   about `boot.ini`'s bytes: one entry added as written, one line
   changed to `timeout=3`, every other byte as it was.

   A file the batch cannot treat so is refused, not approximated: a
   `boot.ini` with no or several `timeout=` lines, with other than one
   `[operating systems]` line, or with an entry for the same `/HAL=`
   already; a `C:\BOOT.M4N` from before that is not `boot.ini` as it
   is now; and a file the listing written back does not reproduce
   byte for byte (above). The batch's `boot.ini` part was also run on
   a host's command processor against made-up files with blank lines,
   semicolon lines, tabs, leading and trailing blanks and the command
   processor's special characters, with a last line that has no line
   end and with a line that begins with a colon (both refused,
   `boot.ini` unchanged), with a `C:\BOOT.M4N` already there that
   matched and one that did not, and with the last step made to fail;
   that tries its logic, not the guests' tools, which the checks
   above try at every preparation.

   *What a failure leaves.* Every step is checked (each copy's result
   and comparison, each cabinet's directory, the checks above), and a
   step that fails ends the batch with `M4N prep FAILED: <the step>`;
   `prep` then ends with exit code 2, and the image file it had made
   stays where it is, a failed preparation to be removed before
   another is made (the script writes over none). There are two
   kinds of failure, and they leave different things:
   - *Before publication*: any step up to and including the checks of
     the new file. `boot.ini`'s contents are as they were. Changed by
     then are `C:\M4NAUTO.BAT` and the `Run` value (the first step),
     the files expanded under `C:\m4nhal`, the HAL's and kernel's
     copies in `system32` under the names `images.ini` gives if the
     failure came after them, `C:\BOOT.M4N`, the work files in
     `C:\m4nini`, and for the length of the batch `boot.ini`'s
     attributes (below).
   - *The publication itself*: the last step copies the new file over
     `boot.ini` and compares the two (`fc /b`). It is the one step
     that writes `boot.ini`, and if the copy or the comparison fails
     the file may hold anything. The batch then copies `C:\BOOT.M4N`
     back, compares, and says in the failure's line which it is:
     `boot.ini` put back and equal to what it was, or not put back,
     and then the image is not what the base was and must not be
     used. Either way it is a failed preparation.

   *`boot.ini`'s attributes.* The batch reads them first (system,
   hidden, read-only, from `attrib`'s own listing of the file), clears
   them to read and write the file, and sets them again **as it found
   them**, whatever they were, on every way out, a failure's
   included. The batch before this one set all three whatever the
   file had had, and looked at no result. `attrib`'s exit code is not
   relied on: after the clearing and after the setting the listing is
   read again. Attributes that are not clear after the clearing end
   the batch before anything is made; attributes that are not as they
   were found after the new file is in place end it with `M4N prep
   FAILED`, the line naming what was wanted and what is there, so
   that the batch never reports completion with `boot.ini` protected
   otherwise than it was; and a failure of another step says in its
   line when the attributes could not be set again. A completed
   preparation's `<image>.prep.txt` has the line "the attributes of
   boot.ini were ..., were cleared, and are ... again". On the host
   the batch's logic was run with the file starting with all three,
   with none, with read-only alone and with hidden alone, ending well
   and failing: the file had the same attributes afterwards each
   time.
3. The guest is shut down, and started again on the image's own
   machine, in place: the first run. An image marked `settle` gets one start before
   that which is left alone and ended (below). These starts are made
   with the most processors the image is run with, so that no later
   run is the first to show the system a processor.

`m4nqemu.py run <image> <cpus>` then makes a throwaway overlay of the
prepared image, starts it with the folder attached, and waits. Nothing
is typed: the logon runs `M4NRUN.BAT`, which installs `msgsmpl.sys` on
the `edu` (at 0:5.0, the only test device of these machines) with
`msginst`, and runs `msginfo`, `msgping /own`, `msgping /isa`,
`msgping` and `msgping /nofallback`, writing each command, its output
and `rc=<exit code>` to COM1, which the emulator keeps in a file. Until
the batch's first line arrives the script sends Esc now and then, which
closes a Found New Hardware wizard; on XP x64 it answers the
unsigned-driver question (Alt+Y) when the output stands still, and
sends Esc when that brings nothing, for a wizard in front of the
question; the screen is saved before each such answer
(`answer-<token>-<n>.png`, with the launch's token, as the screen
saved every minute and at a failed end is `screen-<token>.png`, so
that no later launch writes over an earlier one's), and what was
answered can be seen afterwards. A saved screen is a record for
afterwards; it does not check which dialog took the key.
The emulator is ended over its control port; the script stops only the
process it started, by that process's handle, and does so on every
path, an error of its own or an interruption included. That holds
from the moment the process exists: the script's first write after
starting it (the line in `pids.txt`) and its connection to the control
port are inside the same protection, so a failure or an interruption
there ends the emulator before the script goes on, where earlier the
write stood outside it. Every launch's capture is kept in the work
directory under the time and the launch's token, and it is written
inside that protection too: a launch that an error or an interruption
ends leaves `capture-<time>-<token>-error.txt` with what the guest had
written until then, and a preparation so ended leaves its
`<image>.prep.txt`. A launch that ends while its emulator is still
being started has no such caller to keep its capture (the process
that could not be started; the process that was started and ended
again because the script's first write or the control port failed),
and until 2026-11-17 it left none, against what this paragraph said;
the code that starts the emulator now writes it itself, an `-error`
capture with the reason, whatever the guest wrote (as a rule
nothing) and the end of the emulator's own output, and a failure to
write it changes neither the ending of the process nor the error
that is reported. What leaves no capture is what is no launch: a
refusal before any emulator is started (no prepared image, a control
port in use, an expected file that cannot be used, an overlay that
could not be made).

**One run.** A run is one invocation of the batch in one start of the
system. The script gives each launch a token. The batch's first
invocation makes the directory `C:\m4n\lock-<token>`; an invocation
that finds it writes `M4N again` and nothing else, so a batch started
a second time in the same launch, beside the first or after it, adds
no command output. Each invocation has an id of its own, in its
markers (`M4N start <token> <id>`, `M4N done <token> <id>`) and in the
name of its temporary file, so two invocations share no file. The
script takes the output only when it holds exactly one start and one
done marker of the launch's token, with the same id, in that order,
each of exactly its four fields, and nothing after the done marker:
no output, no `M4N again` and no `M4N from` line (before the done
marker a refused invocation's `M4N again` is counted and reported, and
an `M4N from` line must be that of an invocation already there); any
other line that begins with `M4N` ends the launch as no clean run.
**A reset of the machine is the launch's final failure.** The script
asks the emulator for it before it takes anything the output says,
at every reading and once more after the last capture, and a reset
once seen is never withdrawn: the launch ends with exit code 2
whatever the output holds then or comes to hold, a completed frame
included, whether it completed before the reset, beside it or after
it. A restart of the guest is not a run.

**The comparison** is by command block: a `== <command>` line, the
command's output and `rc=<exit code>`. The output must be the expected
file's blocks, in their order, and each block the expected block line
for line: a line too many or too few, an error message nobody
expected, another verdict or another exit code is a difference. `*`
in an expected line stands for any text, and is there only for the
fields that vary: the latency figures and the clock rate on every
image, and the interrupt Windows gives the device on the PIC-mode
images; `{n}` stands for a decimal number. `m4nqemu.py expect <image>
<cpus>` writes the file from the result of a run made with
`--nocompare`, by those rules; an expected file is never edited by
hand.

**The two refusal files.** On the two `q35` Standard PC images
(`w2k-hal-q35`, `xp-hal-q35`) the INTx fallback receives at one start
and not at another (below), so their files, written with `expect
--refusal`, give each of the three fallback blocks, from its counts
on, in two whole forms between `{{` and `}}`: 1000 of 1000 delivered
with `RESULT FALLBACK PASS` and exit code 4, or the first trigger
lost (1 sent, none delivered, no routine entry) with `RESULT FAIL`
and exit code 1. The output must be one of the two as a whole; counts
of one with the verdict or the exit code of the other, any other
count, verdict or exit code, differ, and `expect --refusal` itself
refuses a run whose fallback is neither. Everything else in those
files is compared as on every image: the installation, the device,
the system and HAL, mode none, `HAL_UNSUPPORTED` from the connect and
from the claim, the path taken, the teardown lines, and the `FAIL` of
`/nofallback`. **A `MATCH` of these two files is a check of the
refusal only. It is never a pass of the INTx fallback and is not
counted as one anywhere**: the script's line says so and gives the
three blocks' exit codes as they were, and the fallback on the
Standard PC HAL is shown by the `pc` images alone.

The script's exit code The script's exit code: 0
the output matched; 1 it did not; 2 everything else, namely a run that
did not start or end or was not one clean run, an expected file that
is missing, unreadable, empty or holds no command block (such a file
can never count as a match), and any other failure of the rig.
`msgping`'s codes in the files are the explicit ones: 0 `PASS`, 4
`FALLBACK PASS`, 5 `QUALIFIED`, 1 `FAIL`, 2 an error, 3 `HELD` (`/hold`: a
handle kept open and no run made); `msginfo` gives 0
with `RESULT USABLE` and 1 with `RESULT NONE`. An image's `FAIL` of
`msgping /nofallback` is an expected one: with no option it asks for
the line as Windows reports it, shared, which the library refuses with
`NO_VECTORS` on an APIC-mode HAL (`HAL_UNSUPPORTED` on a PIC-mode one),
and with the fallback forbidden there is then no run.
`python test/qemu/selftest.py` checks all of this without a guest:
the framing (trailing output, a marker with a field too many or too
few, the other refused forms), the reset's precedence over a completed
frame in each order the two can come (with a stand-in for the
emulator, through the script's own exit code), the comparison, the two
forms of the refusal files with the pairings they must reject, the
refusals of an expected file, and, with a stand-in for the emulator's
process, that a failure or an interruption after the process exists
ends it, that the capture of a launch ended by an error is kept, a
launch's that ended while the emulator was being started too,
that two launches' saved screens have different names, and what the
keys of "More than the usual run", below, do: how an image's
processors are offered and that only the two `halmps` images of XP
ask for sockets, the staging of a command list and of more files
with its refusals, and the block made from a debug console's log;
and of the installed images' rows (below) that none names a HAL to
switch to, which images ask for sockets, the two forms of the
command prep types (with the automatic logon set first, or without),
and where the preparation's batch reports, and that the base of 2000
on `halaacpi.dll` without the adapter is its installation's machine
with the adapter left out and nothing else changed; of the test filter's
rows ("The test filter", below) that each runs on the prepared image
of its row with that row's machine, that the filter and its program
are staged by those rows and named by their lists alone, which rows
have the samples' driver with its trace, and which ask the system
to sleep; and that a guest started again after its power-off keeps
its result disk.

**More than the usual run.** An image may name four more things in
`images.ini`, and most name none. `smp = sockets` offers the image's
processors each as a socket of its own (`-smp n,sockets=n,cores=1,
threads=1`) where the script otherwise gives the count alone (`-smp
n`); with one processor the argument is `1` either way. `prepared`
names the image whose prepared image this one runs on, for a row that
differs from another only in what it runs. `cmds` names a file of
`guest/` whose lines the logon batch runs, each as one command with
its output and exit code as always, in place of its usual seven, and
`stage` names more files for the guest (from the build output, or
from `src/`). `console` gives the machine a debug console at the
port named, which the emulator keeps in `debug.log`; of that log the
test driver's verdict lines (`MT: <check> PASS` or `FAIL`, without
the detail word after them) are added to the run's output as one
more block, made by the script, whose `rc=` is the number of lines
that say `FAIL`, and it is compared like every other block. The rest
of the log, the library's trace among it, is kept and not compared.
Two more keys serve the hibernation rows: `vga` gives an image
another display adapter than its base's (`none`: no adapter), and
`wakes = n` lets the guest power itself off in the middle of its run
up to *n* times: the emulator's process ends when a hibernating guest
has written its memory to the disk, and the script then starts the
same disk again, with the same token, keeps what the guest had
written and reads the output of both parts as one run (an image that
writes to the result disk keeps that disk across the wake, with what is
on it; until 2026-11-18 the script refused `wakes` for such an image). A power-off
the image has no wake left for is not a run, a reset stays the
launch's final failure after a wake as before it, and a control
connection that breaks because the process ended in the middle of a
question to it counts as the power-off only when the process is
then gone.

Two keys serve the removal rows (2026-11-21; "The rows of Q3, Q15,
Q16 and Q14", below), on a `q35` machine only: `edu = port` puts the
`edu` device behind a PCI Express root port whose slot is hot-plug
capable (QEMU's `pcie-root-port` at the device's usual address, the
device below it at device 0 of the port's bus) in place of the device
on the root bus; and `unplug = <command>` has the script ask the
emulator once for `device_del` of that device when the guest's output
first holds the line `== <command>` (the batch has begun that command;
the rows name a wait, `guest/M4NUNPL.BAT`), and add a block of its
own after the guest's: `(host) device_del of the edu device`, with the
emulator's answer and whether it reported the device deleted
(`DEVICE_DELETED`) by the end of the run, compared like the others.
Every other image is started as before.

**Three keys of a base**, for the systems installed on their HAL
("The installed images", below); no other base has them. `prepcpus`
is the number of processors prep's first start offers, for a base
installed with more than one. `logon = ret` is for a base that stops
at its logon box with the account's name in it and a blank password:
prep sends one Enter there before it types its command, and the
command first copies `guest/M4NLOGON.REG` to `C:\` and applies it,
which has the system log that account on by itself at the next start
and adds a second `Run` value that applies the file again at every
logon. `prepout = disk` is for a base installed on a machine with no
serial port: prep's first start then has the image's ports (none)
and the small disk, and the batch reports there. For that
`M4NPREP.BAT` reports to what `M4NOUT.BAT` on the transfer drive
names, as the logon batch does, and with nothing named to COM1; until
2026-11-18 it had COM1 written in each of its lines. No step of the
batch changed with that.

**The images, and how each was made** (2026-11-17; all on one emulator
build, x86 guests with `-cpu pentium3`):

| Image | Base system | The HAL, and how it got there | Machine | Processors run |
|---|---|---|---|---|
| `xp-halmacpi` | XP SP3 | `halmacpi.dll`: the HAL it was installed on | `q35` | 1 and 2 |
| `xp-halaacpi` | the same | `halaacpi.dll` from the driver cache's `sp3.cab`, with the uniprocessor kernel from the same cabinet: `/HAL=halaacpi.dll /KERNEL=ntkrnlup.exe` | `q35` | 1 |
| `xp-halmps` | the same | `halmps.dll` from `sp3.cab`: `/HAL=halmps.dll` | `q35`, `acpi=off` | 1, and 2 each a socket of its own |
| `xp-halmps-high` | the same prepared image | the same; the test driver's build with the legs of the library's thread in place of the samples' driver | the same, with a debug console | 2, each a socket of its own |
| `xp-halapic` | the same | `halapic.dll` and the uniprocessor kernel from `sp3.cab`: `/HAL=halapic.dll /KERNEL=ntkrnlup.exe` | `q35`, `acpi=off` | 1 |
| `xp-halmps-isa`, `xp-halapic-isa`, `w2k-halmps-isa`, `w2k-halapic-isa` | the prepared image of each MPS row | that row's HAL; the test driver asked for a claimed ISA interrupt in place of the samples' driver ("The claimed ISA interrupt on the MPS HALs", below) | that row's, with a debug console | 1 |
| `xp-hal` | XP SP3 installed on an ACPI HAL, on `pc` | the Standard PC HAL, `hal.dll` in `sp3.cab`, put beside the installed one as `halstd.dll`, and the uniprocessor kernel: `/HAL=halstd.dll /KERNEL=ntkrnlup.exe` | `pc` | 1 |
| `xp-hal-q35` | XP SP3, the `q35` base of the first row | the same | `q35` | 1 |
| `xp-halacpi` | the same | `halacpi.dll` and the uniprocessor kernel from `sp3.cab`: `/HAL=halacpi.dll /KERNEL=ntkrnlup.exe` | `q35`, no serial or parallel port | 1 |
| `w2k-halmacpi` | 2000 SP4 installed on the ACPI Multiprocessor PC HAL, on `pc` | `halmacpi.dll`: the HAL it was installed on | `pc` | 1 and 2 |
| `w2k-halaacpi` | the same | `halaacpi.dll` and the uniprocessor kernel from the driver cache's `sp4.cab`: `/HAL=halaacpi.dll /KERNEL=ntkrnlup.exe` | `pc` | 1 |
| `w2k-halmps` | 2000 SP4 installed on the Standard PC HAL, moved to `q35` | `halmps.dll` and the multiprocessor kernel from `sp4.cab`: `/HAL=halmps.dll /KERNEL=ntkrnlmp.exe` | `q35`, `acpi=off` | 1 and 2 |
| `w2k-halapic` | the same | `halapic.dll` from `sp4.cab`: `/HAL=halapic.dll` | `q35`, `acpi=off` | 1 |
| `w2k-hal` | 2000 SP4 installed on the Standard PC HAL, on `pc` | `hal.dll`: the HAL it was installed on | `pc` | 1 |
| `w2k-hal-q35` | that system moved to `q35` | the same | `q35` | 1 |
| `w2k-halacpi` | 2000 SP4 installed on the ACPI PC HAL, on `q35` | `halacpi.dll`: the HAL it was installed on | `q35` | 1 |
| `xpx64-hal` | XP x64 SP2 | its one HAL | `q35`, `-cpu qemu64` | 2 |
| `xpx64-hal-1` | the same | the same | the same | 1 |
| `ws2003x64-hal`, `ws2003x64-hal-1`, and the sixteen other rows of `xpx64-hal` under the same suffixes (`-s4`, `-life`, `-rebal`, `-fsm`, `-fmt`, `-fpw`, `-irq`, `-gone`, `-glate`, `-dark`, `-quar`, `-qdev`, `-soak`, `-soak-s4`, `-soak-s4k`, `-soak-long`), and `ws2003x64-hal-1-q3` as `xpx64-hal-1-q3` | Server 2003 Standard x64 SP1, installed for these rows on 2026-11-22 ("Windows Server 2003 x64", below) | its one HAL, which Setup chose | as XP x64's row of the same suffix | as XP x64's row of the same suffix |
| `xp-halmacpi-life`, `w2k-halmacpi-life`, `w2k-hal-life`, `w2k-halacpi-life`, `xpx64-hal-life` | the prepared image of each installed row | that row's HAL; the test driver with the stop query and its cancel run by the driver ("The lifecycle cells", below) | that row's, with a debug console | 2, 2, 1, 1, 2 |
| `...-rebal`, the same five | the same | the same; the test driver asks for a rebalance; no expected file | the same | the same |
| `xp-halmacpi-s4`, `xpx64-hal-s4` | the prepared image of the row | that row's HAL; the samples across a hibernation | that row's, with a debug console; XP with no display adapter | 2 |
| `xp-halaacpi-inst`, `xp-halmps-inst`, `xp-halapic-inst`, `xp-hal-inst`, `xp-hal-q35-inst`, `xp-halacpi-inst`, `w2k-halmps-inst` | a system of its own each: XP SP3 (six) and 2000 SP4 (one) installed with that HAL chosen at Setup ("The installed images", below) | the HAL it was installed on; nothing of a HAL is changed | the machine it was installed on: `q35`; `q35`, `acpi=off` for the three MPS ones; `pc` for `xp-hal-inst`; `q35` with no serial or parallel port for `xp-halacpi-inst` | 1; the two `halmps` ones 1, and 2 each a socket of its own |
| `xp-halmps-inst-high`, `w2k-halmps-inst-high` | the prepared image of that installed row | the same; the test driver's build with the legs of the library's thread, as in `xp-halmps-high` | the same, with a debug console | 2, each a socket of its own |
| `xp-halmps-inst-isa`, `xp-halapic-inst-isa`, `w2k-halmps-inst-isa` | the prepared image of that installed row | the same; the test driver asked for a claimed ISA interrupt, as in the switched `-isa` rows | the same, with a debug console | 1 |
| `w2k-halaacpi-inst`, `w2k-halapic-inst` | a system of its own each: 2000 SP4 installed with that HAL chosen at Setup, with one network adapter that is connected to nothing ("The installed images", below) | the HAL it was installed on; nothing of a HAL is changed | the machine it was installed on, the adapter included: `pc`; `q35`, `acpi=off` | 1 |
| `w2k-halapic-inst-isa` | the prepared image of that installed row | the same; the test driver asked for a claimed ISA interrupt, as in the switched `-isa` rows | the same, with a debug console | 1 |
| `w2k-halaacpi-inst-own` | the prepared image of that installed row | the same; the test driver on the device's own line, for the library's trace of a connect that was refused; no expected file | the same, with a debug console | 1 |
| `w2k-halaacpi-inst-nonic`, `-nonic-own`; `-nonic-back`, `-nonic-back-own` | an overlay of that prepared image, made by hand and started once in place without the adapter: a diagnostic, no row of the matrix ("A start without the adapter", below) | the same; the samples, and the test driver on the device's own line; no expected file | `pc` **without** the adapter, which is not the machine of the installation; the two `-back` ones with it again | 1 |
| `w2k-halaacpi-inst-noadapter`, `-noadapter-own` | the installed disk of `w2k-halaacpi-inst`, prepared by the script on its machine without the adapter, with a settle start (2026-11-21; "2000 on `halaacpi.dll` without the adapter", below): not a fresh installation | the HAL it was installed on; nothing of a HAL is changed; the samples, and the test driver on the device's own line; with expected files | `pc` **without** the adapter | 1 |
| `...-inst-life`, `...-inst-rebal`, for the seven installed images of the first installed row above (XP's six and `w2k-halmps-inst`); the two uniprocessor installations of 2000 have no such rows | the prepared image of that installed row | the same; the test driver's lifecycle legs, as in the `-life` and `-rebal` rows | the same, with a debug console | the most that row is run with |
| `xp-halaacpi-inst-s4`, `xp-halacpi-inst-s4` | the prepared image of that installed row | the same; the samples, their driver built with its trace, across a hibernation | the same with no display adapter, and a debug console | 1 |
| `...-fsm`, `...-fmt`, `...-fpw`, for twenty images and no other: the twelve switched ones `xp-halmacpi`, `xp-halaacpi`, `xp-halmps`, `xp-halapic`, `xp-hal`, `xp-halacpi`, `w2k-halmacpi`, `w2k-halaacpi`, `w2k-halmps`, `w2k-halapic`, `w2k-hal`, `w2k-halacpi`; `xpx64-hal`, and `ws2003x64-hal` from 2026-11-22; and the six installed ones `xp-halaacpi-inst`, `xp-halmps-inst`, `xp-halapic-inst`, `xp-hal-inst`, `xp-halacpi-inst`, `w2k-halmps-inst`. Not the two `q35` Standard PC images or their installed counterpart (they lose the device's interrupt after the first start), and not the two uniprocessor installations of 2000 or the diagnostic starts, which did not exist when the nineteen were chosen and have no such rows: none was run on them | the prepared image of that image's row | that row's HAL; the samples' driver, built with its trace, or the test driver, each in the test build that the filter's own build makes of it, over the test filter ("The test filter", below: test scaffolding, in no release) | that row's, with a debug console; in the `-fpw` row of XP on an ACPI HAL with no display adapter | the most that row is run with |
| `...-fd0`, `...-fkq`, for `xp-halmacpi`, `w2k-halmacpi` and `xpx64-hal` (2026-11-22; the filter's third round, below) | the prepared image of that image's row | that row's HAL; `-fd0` the test driver, `-fkq` the samples' driver with its trace, each in the filter's test build, over the test filter | that row's, with a debug console | 2 |

No system was installed for the images of 2026-11-17 (every row of the
table down to the hibernation rows; the installed ones came a day
later and are the section after this paragraph), and no HAL was changed
in any other
way than the start entry. **That is also the limit of these images**: a
start entry with `/HAL=` and `/KERNEL=` chooses the binaries that are
loaded and does not make the system one that was installed on that
HAL; which rows that weakens, and how much, is in the HAL matrix,
"What the switched images are, and are not". The nine switched images
(`xp-halaacpi`, `xp-halmps`, `xp-halapic`, `xp-hal`, `xp-hal-q35`,
`xp-halacpi`, `w2k-halaacpi`, `w2k-halmps`, `w2k-halapic`) are the
ones the batch's `boot.ini` part touches, and they were made again
each time that part changed: once when it began to keep `boot.ini`'s
lines (it wrote a file of one entry before), once more with the
batch that lists every line and checks the new file, and a fourth
time on 2026-11-18 with the batch as it is now, which also refuses a
backup that is not `boot.ini` as it stands, checks the listing
against the file's own bytes before it writes anything, and sets
`boot.ini`'s attributes again as it found them. Each of the nine
preparations reported five lines before and six after, the entry on
line 5 and the timeout on line 2, the others equal; those of
2026-11-18 also that each of the five lines had its line end, and
that the attributes were system and hidden, were cleared, and were
system and hidden again. (So the batch before this one, which set
system, hidden and read-only whatever it found, had left the nine
images of 2026-11-17 with a read-only `boot.ini` that their base
systems do not have; nothing in a run depends on that attribute, and
the images are replaced.) Each of the nine rows was then run on its
new image and matched its expected file, as did the rows that run on
those prepared images (the four `-isa` rows, `xp-halmps-high`).
`xp-halmps` was prepared three times that day: once before the batch
was corrected, when the rig first offered it two sockets, and twice
after, the first of those two set aside for the start that stalled
(above). The other seven images run only the batch's first step,
which did not change, and were not made again. Every image and processor
count was then run once more through the script as it is now (the
reset and framing rules, the two refusal files' forms): twenty runs,
of which nineteen matched their expected files, the nine new images'
among them, and one differed (below, "An installation cancelled
once") and matched when it was repeated. What each run gave is in the
[HAL matrix](../msi-info/nt-hal-matrix.md), "What was run". After the
batch's report was given its destination by `M4NOUT.BAT` (2026-11-18;
"Three keys of a base", above), two of the nine, `xp-halaacpi` and
`w2k-halmps`, were made once more with it: each preparation's report
was byte for byte the report of the preparation before, and each row
matched its expected file in the one run made. The other seven
switched images were not made again with that batch.

**The installed images** (2026-11-18). Nine installed images cover
the eight switched OS/HAL rows, Standard PC of XP on both
machines: each is Windows installed
from its medium in a guest, the computer type chosen at text-mode
Setup, on the machine the row runs on. Six are XP SP3, on its five
switched HALs: on
`halaacpi.dll`; on `halmps.dll`, installed with two processors, each a
socket; on `halapic.dll`; on `hal.dll`, one on `pc` and one on `q35`;
and on `halacpi.dll`, on a machine with no serial or parallel port.
Three are 2000 SP4: on `halmps.dll`, installed with two processors,
each a socket, so a multiprocessor installation; and, made and run
later the same day than the other seven, on `halaacpi.dll` (on `pc`)
and on `halapic.dll` (on `q35` without ACPI tables), each with one
processor. **The two uniprocessor installations of 2000 are not on
the machine of the other seven: theirs has a network adapter.** With
no adapter their Setup did not complete (its graphical part restarted
itself during "Installing Components", in every variation tried);
with one emulated `rtl8139` that is connected to nothing (`-device
rtl8139` beside `-nic none`: a device with no back end, so no network
of any kind) it completed, and the installed systems have that
adapter and its driver. Their rows are run with the same adapter, so
that each start is on the machine the system was installed on; a
start without it is no row and was made once as a diagnostic ("A
start without the adapter", below). What the adapter changes in the rows,
and the one cell it leaves not shown, is in "The two uniprocessor
installations of 2000, and their adapter", below. The
installations were made apart from this tree, which holds no medium,
no key and no answer file; each disk image was checked against the
checksum recorded when it was made before it was used, and again
after the last run, and is used as a base, never written to.

*How they are prepared.* By `m4nqemu.py prep`, as every image, with no
HAL named: the batch runs its first step only (the logon batch and
the `Run` value), no start entry is added and `boot.ini` is not
touched. `msginfo` then names the HAL from the version resource of
the `hal.dll` the system started with, as on every row. Three things
are particular to these bases ("Three keys of a base", above):

- The two `halmps` bases are started with two sockets from prep's
  first start on.
- 2000 as installed stops at its logon box. Prep sends one Enter there
  and sets the automatic logon. Set once, in the first preparation,
  that held for one start: the preparation's second start logged on
  by itself and ran its commands, and each of the eight runs then
  made on that image stood at the logon box until the script's time
  ran out (exit code 2; the saved screen shows the box, the account's
  name in it and an empty password field). The setting had been used
  up by the one logon; why was not examined further (Microsoft
  documents that the system turns the automatic logon off after one
  use when no password is set for it). The registry file is now kept
  on `C:\` and a second `Run` value applies it again at every logon;
  the image was prepared again so, and every start of it since logged
  on by itself. This is a change to the installed system beyond the
  batch's first step: its logon, and nothing of its HAL or devices.
  The two uniprocessor installations of 2000 stop at the same box and
  were prepared the same way, once each; every start of them since
  logged on by itself.
- XP on `halacpi.dll` was installed on a machine with no serial port.
  Prep's first start gives every machine one, for the batch's report,
  and on this base it came up to the desktop with that port present
  in two preparations and the batch reported nothing in either;
  whether the command ran, or ran and found no COM1, was not looked
  into. Its preparation now has the machine as it was installed,
  without the ports, and the batch reports to the small disk. (The
  switched image on this HAL did not get past its start screen with
  a serial port present; the installed one does.)

The installed XP systems on `halmps.dll`, `halapic.dll` and `hal.dll`
have their COM1 and write to it, and were given no result disk and no
`settle` start: "XP on a HAL without ACPI has no COM1", below, is
about the switched images only.

*What was run, and what it gave.* For each row one run on a fresh
overlay of the prepared image, from which its expected file was made,
and three more compared with that file: all three matched, on every
row (seventeen expected files, fifty-one compared runs; fourteen and
forty-two of them the first seven images'). The exit
codes are in brackets; `msgping /nofallback` ended `FAIL` (1) with no
run on every row, as it must.

| Row | `msginfo`: the HAL, the processors, the mode | `msgping /own` | `msgping /isa` | `msgping` |
|---|---|---|---|---|
| `xp-halaacpi-inst`, 1 | `halaacpi.dll` 5.1.2600.5512; `00000001`; fake IRQ, `USABLE` (0) | `PASS` (0): vector 183h, IRQL 7 | `PASS` (0): IRQ 3 claimed, 1B2h, IRQL 10 | `NO_VECTORS`, then `FALLBACK PASS` (4) |
| `xp-halmps-inst`, 1 | `halmps.dll` 5.1.2600.5512; `00000001`; fake IRQ, `USABLE` (0) | `PASS` (0): 172h, IRQL 6 | the claim `NO_VECTORS`, then `FALLBACK PASS` (4) | `FALLBACK PASS` (4) |
| `xp-halmps-inst`, 2 | the same; `00000003` | `PASS` (0): 172h, IRQL 6, the message to local APIC ID 0, the run on processor 0 | the same (4); the line's affinity `00000003` | `FALLBACK PASS` (4); affinity `00000003` |
| `xp-halapic-inst`, 1 | `halapic.dll` 5.1.2600.5512; `00000001`; fake IRQ, `USABLE` (0) | `PASS` (0): 172h, IRQL 6 | the claim `NO_VECTORS`, then `FALLBACK PASS` (4) | `FALLBACK PASS` (4) |
| `xp-hal-inst`, 1 (`pc`) | `hal.dll` 5.1.2600.5512; `00000001`; none, `RESULT NONE` (1) | the connect `HAL_UNSUPPORTED`, then `FALLBACK PASS` (4) | the claim `HAL_UNSUPPORTED`, then `FALLBACK PASS` (4) | `FALLBACK PASS` (4) |
| `xp-hal-q35-inst`, 1 | the same on `q35`; none, `RESULT NONE` (1) | the connect `HAL_UNSUPPORTED`; the fallback lost its first trigger, `FAIL` (1) | the claim `HAL_UNSUPPORTED`; the same, `FAIL` (1) | `FAIL` (1) |
| `xp-halacpi-inst`, 1 | `halacpi.dll` 5.1.2600.5512; `00000001`; none, `RESULT NONE` (1) | the connect `HAL_UNSUPPORTED`, then `FALLBACK PASS` (4) | the claim `HAL_UNSUPPORTED`, then `FALLBACK PASS` (4) | `FALLBACK PASS` (4) |
| `w2k-halmps-inst`, 1 | `halmps.dll` 5.00.2195.6691; `00000001`; fake IRQ, `USABLE` (0) | `PASS` (0): 82h, IRQL 7 | the claim `NO_VECTORS`, then `FALLBACK PASS` (4) | `FALLBACK PASS` (4) |
| `w2k-halmps-inst`, 2 | the same; `00000003` | `PASS` (0): 82h, IRQL 7, the message to local APIC ID 0, the run on processor 0 | the same (4); the line's affinity `00000003` | `FALLBACK PASS` (4); affinity `00000003` |
| `w2k-halaacpi-inst`, 1 (`pc`, with the adapter) | `halaacpi.dll` 5.00.2195.6691; `00000001`; fake IRQ, `USABLE` (0) | **the connect `NO_VECTORS`, then `FALLBACK PASS` (4)**: the line's vector 81h, IRQL 7; not a pass of the library on the device's own line (below) | `PASS` (0): IRQ 3 claimed, 51h, IRQL 4 | `FALLBACK PASS` (4) |
| `w2k-halapic-inst`, 1 (with the adapter) | `halapic.dll` 5.00.2195.6691; `00000001`; fake IRQ, `USABLE` (0) | `PASS` (0): 72h, IRQL 6 | the claim `NO_VECTORS`, then `FALLBACK PASS` (4) | `FALLBACK PASS` (4) |

Every run of 1000 triggers in the rows that pass, by message or by
INTx, delivered 1000 with none lost, duplicated or late. On the
PIC-mode rows the interrupt Windows gave the device, which the
expected files leave out, was: on `xp-hal-inst` IRQ 10 (vector 3Ah)
at the start that installed the driver and IRQ 11 (3Bh) at the four
starts after it, received on both; on `xp-halacpi-inst` IRQ 5 (35h)
at all five starts. **`xp-hal-q35-inst` is a refusal row, like its
switched counterpart**, and its file a refusal file ("The two refusal
files", above): at the start that installed the driver Windows
reported IRQ 10 (3Ah) and the fallback took 1000 of 1000; at each of
the five starts after it Windows reported IRQ 11 (3Bh) and the first
trigger was not delivered, in all three fallback blocks. So a system
installed on the Standard PC HAL on `q35` meets what the switched and
the moved ones met ("Why the Standard PC HAL on `q35` loses it",
below, which had this as not tried); nothing further was read on it.
A match of that file is a check of the refusal and no pass of the
fallback.

*Two processors on the installed `halmps` systems, XP and 2000.* Both
start both processors (`msginfo`: `00000003`) at every start that
offered two sockets, and the samples' message goes to the lowest
processor of the line's affinity, as designed. The rows
`xp-halmps-inst-high` and `w2k-halmps-inst-high` run the test
driver's build with the legs of the library's thread, as
`xp-halmps-high` does on the switched image. In each of the four
runs of each row the `target` leg's nine checks passed, and the
driver's lines in `debug.log` read the same on both systems, in all
eight runs: active processors `00000003`, the line's affinity
`00000003`, lowest processor 0, highest 1; the caller bound to
processor 0; the connect `OK` with affinity `00000002` and the
message's address `FEE01000h`, local APIC ID 1; 100 messages, a
re-arm and 100 more, and a run of 1000, the client's routine entered
on processor 1 and on no other (the mask of processors it was entered
on is 2 each time); the disconnect `OK`; the caller on processor 0
after the calls. **That is the library on the second processor of an
MPS HAL on a system installed on that HAL, on XP and on 2000**, and
for 2000 the first two-processor run on `halmps.dll` of any kind (the
switched 2000 image cannot be offered two). The same two verdict
lines say `FAIL` as on the switched row, in every run on both
systems, and for the same reason (`reject-disconnect-claim-claim` and
`own-thread-claim` begin with a claim in the library's own order,
which finds no candidate: the next paragraph); the files hold them as
they are, `rc=2`, and every other verdict line is `PASS`. No start
stalled: ten starts of the XP image with two sockets (two of its
preparation, four of each row), and eleven of the 2000 image as it
was prepared the second time (two of the preparation, one more run
made first to see that it logged on, four of each row); the six
two-socket starts of 2000's first preparation are the two of that
preparation and four that stood at the logon box (above).

*The claimed ISA interrupt on the installed MPS systems, with and
without the user's choice.* The samples' `msgping /isa` reports the
claim as `NO_VECTORS` and runs over INTx on all three installed MPS
systems (XP on `halmps.dll` and `halapic.dll`, 2000 on `halmps.dll`),
a fallback pass, as on the switched ones (the fourth, 2000 on
`halapic.dll`, is in the section after this one, and gave the same).
The rows
`xp-halmps-inst-isa`, `xp-halapic-inst-isa` and `w2k-halmps-inst-isa`
put the question to the test driver as the switched `-isa` rows do,
with one processor, four runs each. In the library's own order, the
same on all three and in every run: IRQ 0, 1, 2, 8, 9 and 12 to 15
are never taken, 10 and 11 are level, 4, 6 and 7 are configured, and
**3 and 5 are named by a device's possible configurations**, so no
candidate is left and the claim ends `NO_VECTORS` with nothing asked
of the arbiter or of the HAL. The library's trace has the same shape
as on the switched images: a device whose configuration is IRQ 7 on
the ISA bus, followed by two lists that name each interrupt from 3 to
15. With IRQ 3 named as the user's choice the claim succeeded on all
three, in every run: vector 191h, IRQL 8 on XP's two HALs, 91h, IRQL
8 on 2000, and the test driver's whole sequence on the claimed
interrupt passed (`MT: RESULT PASS` for both installations of the
driver in each run). So the limit stated for the switched rows, that
their device tree was another installation's, is not what makes the
rule fire: a system that Setup put on an MPS HAL on this machine
describes that device the same way. The design question (whether such
a catch-all list should count) is unchanged and was not touched; the
samples still have no option for the user's choice.

*The two uniprocessor installations of 2000, and their adapter*
(2026-11-18, after the other seven). In an emulator only: QEMU 11.1.2
with its TCG accelerator (no hardware virtualisation), `-cpu
pentium3`, one processor, the machines of the two rows (`pc` with
ACPI for `halaacpi.dll`; `q35` with `acpi=off` for `halapic.dll`).
Every start had the adapter of the installation, `-device rtl8139`
beside `-nic none`, and nothing else of a network: no back end, no
forwarding, nothing of the host. The adapter stands where it stood
at the installation, 0:3.0 on `pc` and 0:2.0 on `q35`, which was
checked on a stopped machine with no disk in both orders of the
devices (the installation's, and the rig's, which names the `edu`
first at 0:5.0); `msginfo` lists it at those addresses (`10ec:8139`,
class 020000, no MSI), so the expected files of these rows hold one
function more than the switched ones'. The samples and the test
driver were built again from the same sources for these runs: the
files have the sizes of those the seven images were run with and
differ from them in three to six bytes each, which were not examined
(a build is not reproduced byte for byte). The rows are those of the
XP counterparts: `w2k-halaacpi-inst`, `w2k-halapic-inst`, and
`w2k-halapic-inst-isa`; each was run once more first, without a
comparison, to see that the system logged on, and those two runs gave
what the rows then gave.

- *2000 installed on `halapic.dll`: as the switched row, on another
  vector.* Mode fake IRQ, `msgping /own` `PASS` with 1000 of 1000,
  the claim of `/isa` `NO_VECTORS` and a fallback pass, the fallback
  of `msgping`, in all five runs. The line's vector is 72h, IRQL 6,
  where the switched row and 2000 installed on `halmps.dll` have 82h,
  IRQL 7, for the same interrupt as Windows reports it (20); the
  message's data is 0072h. Why the HAL gives this machine's line the
  other vector was not examined; the machine has one device with an
  interrupt more.
- *2000 installed on `halaacpi.dll`: the connect on the device's own
  line is refused, in every run.* `msginfo` reports the fake-IRQ path
  and `RESULT USABLE`. `msgping /isa` claims IRQ 3 and passes on it
  (vector 51h, IRQL 4, 1000 of 1000 by message, disconnect and
  release `OK`), as on the switched row. `msgping /own` does not: the
  connect returns `NO_VECTORS` and the run goes over INTx, 1000 of
  1000, `FALLBACK PASS`, exit code 4, where the switched row has
  `PASS` on vector 81h. The same in all five runs; the expected file
  holds it as it is. **So this row does not show the library on the
  device's own line on a 2000 installed on `halaacpi.dll`; it shows
  it there on a claimed ISA interrupt, and a clean refusal with a
  working fallback on the device's own line.** The row
  `w2k-halaacpi-inst-own` was added to see the refusal's reason: the
  test driver on the device's own line with the debug console, run
  three times without an expected file, the three logs the same. The
  device's interrupt is 11 as Windows reports it, translated to
  vector 81h, IRQL 7; the library's checks up to the connect pass;
  the connect itself reaches the kernel and comes back refused,
  `msi4nt: IoConnectInterrupt c000000d`, the test driver's `connect`
  check fails with status 4 (`NO_VECTORS`) and its INTx check passes
  (100 of 100). `msginst -l` shows the adapter's node started, with
  its driver (`problem 0`, service `rtl8139`). The library asks for
  the vector exclusively and takes a refusal as final
  ([design record 01](design/01-fake-irq.md), section 2, step 4, and
  "The vector is exclusive"), so this is what it does when another
  driver is connected on the line, and the adapter with its driver is
  what this machine has and the switched row's has not; the two other
  2000 systems on `pc` with an APIC-mode ACPI HAL have no adapter,
  give the `edu` the same vector 81h, and their connect passes
  (`halmacpi.dll` as installed, whose test driver's log of the
  lifecycle row has the same interrupt 11 for it, and the switched
  `halaacpi.dll`, by the samples). **What was not read: the adapter's
  own interrupt**
  (nothing in the rig prints another device's resources), so that the
  two devices are on one line was the likely reading and was not
  shown by these runs. A start without the adapter leaves the machine
  the system was installed on; it was made afterwards as a diagnostic
  (the next paragraph but one). Not tried: the adapter in another
  slot.
- *The claimed ISA interrupt on 2000 installed on `halapic.dll`*
  (`w2k-halapic-inst-isa`, four runs): the account of the three other
  installed MPS systems, line for line in the per-interrupt reasons.
  In the library's own order IRQ 3 and 5 are named by a device's
  possible configurations, 10 and 11 are level, 4, 6 and 7
  configured, the rest never taken, and the claim ends `NO_VECTORS`;
  with IRQ 3 as the user's choice it is claimed on vector 91h, IRQL
  8, and the test driver's sequence passes (`MT: RESULT PASS` for
  both installations of the driver in each run). The verdict lines
  are those of `w2k-halmps-inst-isa`, in their order.

*A start without the adapter: a diagnostic, not a row* (owner,
2026-11-18; run the same day). To see whether the adapter is what the
refusal on 2000 installed on `halaacpi.dll` comes from, that system
was started without it. **This is not the installed configuration**:
the machine lacks a device the system was installed with, Windows
meets a removed device, and nothing here is a result of the matrix;
the row's recorded result on the installed machine stands as it is.
In the same emulator and under the same conditions as the rows (QEMU
11.1.2, TCG, `-cpu pentium3`, `pc` with ACPI, one processor), with
the same builds of the samples and the test driver, and with
`-device rtl8139` left out of the command line and nothing else
changed. The disk is an overlay of the row's prepared image, which
was not written to: started once in place without the adapter, so
that the system had met the removal before anything was read, and
then run on a fresh overlay of that state each time, as every image
is.

- *Without the adapter, three runs of the samples and three of the
  test driver, and the start in place before them: the connect on
  the device's own line passes in all seven.* `msginfo` lists six PCI
  functions, the adapter not among them, mode fake IRQ, `RESULT
  USABLE`. `msgping /own`: the line's vector 81h, IRQL 7, as on the
  installed machine; connect `OK`, path msi4nt, 1000 of 1000 by
  message, disconnect `OK`, `RESULT PASS`, exit code 0. The other
  blocks as on the installed machine (`/isa` `PASS` on the claimed
  IRQ 3, `msgping` a fallback pass, `/nofallback` `FAIL`). The test
  driver (`w2k-halaacpi-inst-nonic-own`): the device's interrupt 11,
  vector 81h, IRQL 7, as before; `MT: connect PASS`, every check
  `PASS`, `MT: RESULT PASS`, with no `IoConnectInterrupt` line in the
  library's trace. `msginst -l` shows the adapter's node as not
  present, its service name still `rtl8139`.
- *With the adapter again, on a fresh overlay of the same state, one
  run of each: the refusal is back.* `msginfo` lists the adapter at
  0:3.0, seven functions; `msgping /own` gets `NO_VECTORS` from the
  connect and ends `FALLBACK PASS`, exit code 4; the test driver's
  trace has `msi4nt: IoConnectInterrupt c000000d` and `MT: connect
  FAIL`; the adapter's node is started.

**What that confirms, and what it does not.** It confirms that the
adapter's presence is what the refusal goes with: the same system,
disk state, emulator and builds, the connect refused with the adapter
in the machine (the five runs of the row, the three of
`w2k-halaacpi-inst-own`, and the two here) and passing without it
(seven here), the `edu` on the same interrupt and vector both times.
That agrees with the reading that the adapter's driver is connected
on the `edu`'s line, which the library then cannot have exclusively
and declines, the client falling back to INTx: the designed
behaviour, stated in [design record 01](design/01-fake-irq.md),
section 2, step 4, and "The vector is exclusive", and in the
[API](../using/api.md)'s status table under `NO_VECTORS`. It does not
show the sharing itself: the adapter's own interrupt was still not
read. And it is not evidence of an installation: **the library on
the device's own line on 2000 installed on `halaacpi.dll`, on the
machine it was installed on, remains not shown**; what is shown is
that the same installed system connects there once the adapter is
taken out of the machine. Seven starts without the adapter and two
with it, in an emulator only.

*2000 on `halaacpi.dll` without the adapter: rows with expected
files* (2026-11-21). The owner decided (owner, 2026-11-21): "Redo (a)
first, then close": make the 2000 `halaacpi.dll` reading without the
adapter, and if the `/own` cell passes, Phase 4 closes with point (e)
accepted as it stands. The reading was made by the first of three
routes named for it, which gave a clean `/own` cell, so the other two
were not tried: (1) the installed system started without the
adapter; (2) the same with the adapter in another slot or of another
model; (3) a fresh installation without the adapter. **Route 1 is not
a fresh installation, and these rows say so**. **The owner accepted
this reading for point (a), with that qualification, and closed
Phase 4** (owner, 2026-11-21: "Yes, close Phase 4"; [roadmap](roadmap.md),
Phase 4): the qualification below ("How this differs from a fresh
installation without the adapter") stands with the reading.

- *What was run.* A base of its own, `w2ki-halaacpi-noadapter`: the
  installed disk of `w2ki-halaacpi` itself (read only, as every base;
  its checksum the one recorded when it was made, before the runs and
  after them), on `pc` with every setting of the installation's
  machine but `-device rtl8139`, which is left out; the emulator's
  command lines of a run with and without it differ in those two words
  and in nothing else but the paths and the port. The image
  `w2k-halaacpi-inst-noadapter` is prepared by `m4nqemu.py prep` from
  that disk, unlike the diagnostic above, which was an overlay made by
  hand of an image prepared with the adapter: prep's first start is
  the system's first start without the adapter, where Windows meets
  the removed device; the image has a `settle` start of 300 seconds,
  left alone and ended (its saved screen shows the Found New Hardware
  wizard for the `edu`, which has no driver yet, and the Getting
  Started window); and the first run is the third start without the
  adapter. Then one run made the expected file and three more were
  compared with it; the row `w2k-halaacpi-inst-noadapter-own`, the test
  driver on the device's own line with the debug console (the commands
  of `w2k-halaacpi-inst-own`), the same: one run for the file, three
  compared. QEMU 11.1.2, TCG, `-cpu pentium3`, one processor, the
  samples and the test driver built from the tree as it was that day.
- *What it gave.* **`msgping /own` passed in every run**: the line's
  vector 81h, IRQL 7, connect `OK`, path msi4nt, the message to local
  APIC ID 0 with data 0081h, 1000 of 1000 delivered with none lost,
  duplicated or late, disconnect `OK`, `RESULT PASS`, exit code 0; in
  the preparation's run in place, the run the file was made from, and
  the three compared runs, each of which matched (`MATCH`, 7 blocks).
  The other blocks are those of `w2k-halaacpi-inst`: `msginfo` names
  `halaacpi.dll` 5.00.2195.6691 from the `hal.dll` the system started,
  start options `FASTDETECT`, mode fake IRQ, `RESULT USABLE`, and lists
  six PCI functions, the adapter not among them; `msgping /isa` passes
  on the claimed IRQ 3 (51h, IRQL 4); `msgping` is a fallback pass and
  `/nofallback` `FAIL`, as on every APIC-mode row. The test driver's
  row: every verdict line `PASS` (`MT: connect PASS` among them), no
  `IoConnectInterrupt` line in the library's trace, in all four runs,
  the three compared ones matching. Its `msginst -l` of the adapter's
  node: present in the registry with its service `rtl8139`, *not
  present*. So the expected file of `w2k-halaacpi-inst-noadapter`
  differs from that of `w2k-halaacpi-inst` in the adapter's line and
  the count of `msginfo`, and in the `msgping /own` block, and nowhere
  else.
- *The control with the adapter, the same day and builds.* The image
  `w2k-halaacpi-inst` was prepared again from the same disk, with the
  adapter, and one run compared with its file matched: the refusal of
  the connect and the fallback pass of `/own`, as recorded on
  2026-11-18.
- *Where the two devices' interrupts stand.* Read this time, from the
  emulator's own listing of the PCI functions (`info pci`, over a
  control port of a start made for it alone, from an overlay of each
  prepared image, after the system had been up for 90, 300 and 540
  seconds; the same each time): with the adapter, the adapter at
  0:3.0 and the `edu` at 0:5.0 both have interrupt line 11, pin A.
  Without the adapter the `edu` has interrupt line 11, pin A, as
  before, and no other function has 11. That is the interrupt-line register of each function,
  which the firmware writes and which Windows was seen to leave alone
  on `q35` ("What the images taught", below), so it says where the
  firmware routed the two functions: both to IRQ 11, the interrupt
  Windows reports for the `edu` (vector 81h). It agrees with the
  reading that the adapter's driver is connected on the `edu`'s line,
  and it is still not a reading of what Windows gave the adapter or of
  the interrupt controller.
- *How this differs from a fresh installation without the adapter.*
  The system was installed by a Setup that completed with the adapter
  in the machine and only so (without one, graphical Setup restarted
  itself at the configuration of the Distributed Transaction
  Coordinator, every time it was tried: "The installed images",
  above). So it holds what that Setup installed for the adapter: its
  driver `rtl8139.sys` and service, a network connection and the
  network components Setup set up with it, and the adapter's device
  node, which without the adapter is not present and is kept. It was
  started with the adapter at the end of its installation, and is
  started without it from prep's first start on, so Windows has met
  the device's removal; a fresh installation without the adapter would
  have met no such device. The HAL and the kernel are those Setup
  installed, `halaacpi.dll` as `hal.dll` and nothing of either changed
  (no start entry, `boot.ini` untouched); the machine is the
  installation's but for the adapter. What prep adds is what it adds
  to every installed image (the logon batch, the `Run` values, the
  automatic logon). That a fresh installation would give the same
  cell is not shown by these rows; that the edu's interrupt and vector
  are the same with and without the adapter (IRQ 11, 81h) is.

*Every difference between an installed row and its switched
counterpart.* The expected files were compared line for line, row by
row. They differ in these lines and in no other:

- `msginfo`'s start options and HAL file: the installed systems have
  no `/HAL=` or `/KERNEL=` and start `system32\hal.dll` (XP:
  `NOEXECUTE=OPTIN  FASTDETECT`; 2000: `FASTDETECT`), where the
  switched ones show the options and the file of their start entry
  (`HAL=HALMPS.DLL`, `C:\WINDOWS\system32\HALMPS.DLL`, and so on).
  The HAL's original name and its version are the same in each pair.
- `msginst -l` on the four XP rows whose switched image is an ACPI
  installation run without ACPI (`halmps`, `halapic`, `hal.dll` on
  both machines, and their `-high` and `-isa` rows): the switched
  image lists a second device node for the `edu`, "not present", left
  from the installation's own enumeration, and "listed 2"; the
  installed system lists the one device.
- 2000 on `halmps.dll` with two processors offered: the installed
  system starts both (`00000003`, and the fallback's line affinity
  `00000003`), where the switched one starts the one processor its
  one socket's table gives it and cannot be offered two.
- The two uniprocessor installations of 2000: `msginfo`'s list of PCI
  functions has the adapter, and its count is one higher.
- 2000 installed on `halapic.dll`: the line's vector and IRQL, 72h
  and 6 for 82h and 7, in the four `msgping` blocks, and the
  message's data with them. Its `-isa` file is the switched one's
  line for line.
- 2000 installed on `halaacpi.dll`: the `msgping /own` block, a
  refused connect and a fallback pass (exit code 4) for a pass on
  the line's vector (0).

Everything else is the same line: every vector and IRQL on the
APIC-mode rows but the one just named, the claim's result, the path
taken but in the one block just named, the counts, the
verdicts and exit codes, and in the `-high` and `-isa` rows every
verdict line of the test driver in its order. Outside the files: the
interrupt on the PIC-mode rows (above; the switched `halacpi.dll`
image was given IRQ 11 and then IRQ 5 from one start to the next),
and the rig's side of it (no result disk and no `settle` start for
three of the installed XP systems, the logon of 2000, the report of
the `halacpi.dll` preparation).

*Not run on the installed images* when the rows above were: the
lifecycle and hibernation rows. They were run later the same day on
the seven images that had been installed by then, and the test
filter's rows on six of those seven ("The lifecycle cells handed
over from Phase 3", below). **The two uniprocessor installations of
2000 were made after that and have none of those rows**: no
lifecycle, hibernation or filter row was run on them, nor on the
diagnostic starts or the rows without the adapter. Of
those two installations besides: no start without
their adapter but the diagnostic ones on `halaacpi.dll` and the rows
of 2026-11-21 there (above; none on `halapic.dll`), none with the
adapter in another slot, none with more than one processor, and
nothing on other than the emulator named above; the library on the
device's own line on 2000 installed on `halaacpi.dll` is not shown on
the machine of the installation, with its adapter, and is shown on
that installed system without the adapter (2026-11-21, above), which
is not a fresh installation without it.

**What the images taught** (2026-11-17):

- *XP on a HAL without ACPI has no COM1.* XP installed on an ACPI HAL
  and started on `halmps`, `halapic` or the Standard PC HAL finds its
  devices again at the first start, asks for a restart, and until that
  restart takes no key; after it there is still no serial port (`mode
  com1`: "Illegal device name"). For such an image (`out = disk`) the
  script attaches a 16 MB disk with one FAT16 partition, made by the
  script, and the batch writes `RESULT.TXT` there; the script reads
  the file out of the disk image from the host's side. `settle` is the
  first start that is left alone for four minutes and ended. 2000
  installed on the Standard PC HAL keeps its COM1 on the MPS HALs.
- *XP on `halacpi.dll`* did not get past its start screen on `q35`
  with the machine's serial port present; with no serial and no
  parallel port (`ports = none`) it starts. (A 2000 base on that HAL
  on `q35` exists only with a boot sector that rewrites two ACPI
  tables in memory before the loader, one of them the serial port's
  interrupt descriptor; that base came so and was not made here.)
- *The Standard PC HAL on `q35` loses the device's INTx after the
  first start, on 2000 and on XP.* At the start in which the driver
  was installed Windows reported the `edu`'s line as IRQ 10 (vector
  3Ah) and the fallback took 1000 of 1000; at each later start (three
  on 2000, two on XP) it reported IRQ 11 (vector 3Bh), the first
  trigger was never delivered, and every fallback run failed, while
  the emulator still showed the device's interrupt line register at
  10, as the firmware left it (read on 2000). The refusal was the same
  at every start. Why is in the item after this one. On the `pc` machine
  the same HAL's fallback passes at later starts too (both systems report IRQ 11 there as
  well, and it arrives), so
  `w2k-hal` and `xp-hal` are `pc` images, and the expected files of
  `w2k-hal-q35` and `xp-hal-q35` hold the refusal only. XP on
  `halacpi.dll` on `q35` is given another interrupt from one start to
  the next as well (IRQ 11, then IRQ 5) and receives on each; the
  expected files of the PIC-mode images therefore leave the line out.
- *The test filter (`test/qemu/filter`): test scaffolding, in no
  release* (2026-11-18). The first round of the lifecycle cells (the
  item after this one) ended with four cells that no guest drives by
  itself; the phase does not close with them stated as not driven
  (owner, 2026-11-18), so the means to drive them were built. They
  are files of the test tree, two test builds of the function
  drivers that only the test tree makes, and one option of a sample,
  and none of it is in the library or in what a user is given:

  - `m4nflt.sys`, a **lower filter driver** for the `edu` test device
    (`test/qemu/filter/m4nflt.c`). It sits between the function
    driver (the samples' `msgsmpl.sys` or the test driver
    `msgtest.sys`) and the bus driver, so every request it sees has
    been seen and passed down by the function driver first. It passes
    everything on unchanged except what it has been asked for, and it
    touches nothing of the device, no register and no configuration
    space. (Since 2026-11-21 it has one command that writes, for the
    removal rows only: `cut` switches off the slot of the PCI Express
    port above the device, a write to that port's Slot Control through
    the HAL, or on the i440FX machine has the emulator's ACPI PCI
    hot-plug controller eject the device's slot, two writes to that
    controller's I/O ports; "The rows of Q3, Q15, Q16 and Q14", below.)
    Asked, it does four things itself and keeps a fifth for
    the driver above it: it **fails** the next
    `IRP_MN_QUERY_STOP_DEVICE`, `IRP_MN_QUERY_REMOVE_DEVICE` or
    `IRP_MN_QUERY_POWER` (for a system state or for a device state)
    with `STATUS_UNSUCCESSFUL`, once for each time it was armed; it
    **reports a device state** to Windows once
    (`IoInvalidateDeviceState`, then its bits in the answer to
    `IRP_MN_QUERY_PNP_DEVICE_STATE`): "failed" and "resource
    requirements changed" together, which Microsoft documents as "the
    device must be stopped before the PnP manager assigns new
    hardware resources"; it **asks for a
    device power state itself** (`PoRequestPowerIrp`); and it **holds
    the next device set-power below D0** for a given time, or until
    the device's removal reaches it. (Since 2026-11-22, for the third
    round below, it can hold the next set-power **to D0** instead, let
    the device's removal overtake it, and complete it itself two
    seconds after the remove has gone down, as a lower driver that
    completes a request late, saying in its log whether the function
    driver above was still attached at that moment; and it can ask for
    D0 and, as that request comes back up through it before the
    function driver sees it completed, ask for D3 at once, so that the
    D3 waits for the function driver to let the next power request
    start.) The fifth is **a change of the
    next resource requirements**, once: the memory range to "anywhere
    below where it is now", or the interrupt to one number. The
    filter does not make that change. Microsoft's documentation of
    `IRP_MN_FILTER_RESOURCE_REQUIREMENTS` has a filter driver pass
    the request on without changing or completing it, and the filter
    does so: it only keeps what its program armed (`m4nfltc move`),
    for the function driver's test build to ask for (the third item
    here). (As first built, on 2026-11-18, the filter changed the
    list itself on the request's way back up and completed the
    request with success whatever the drivers below had answered;
    that was against that rule and could have hidden a failure from
    below, and it was moved out of the filter the same day. The rows
    were made again after it: "Who changes the requirements",
    below.) The filter keeps a log, in memory, of
    the requests it was sent and of its own steps, which its program
    prints; so the log is in a row's output and in its expected file.
  - `m4nfltc.exe`, its console program (`m4nfltc.c`): one command to
    the filter per call (`arm`, `report`, `move`, `power`, `hold`,
    since 2026-11-21 `cut`, and since 2026-11-22 `hold <ms> d0` and
    `chain`),
    `log`, and three things that are not the filter's. (After a
    `report` the program waits twelve seconds before it returns: what
    Windows does on the report took the batch's output port away for
    a moment on the ACPI systems, and lines written to COM1 just
    after it were lost, in every cell on 2000's `halacpi.dll` image
    and after the interrupt cell on XP x64. The wait is a workaround
    for the lost output and no more: why the lines were lost is not
    established, and which other devices Windows touched then was
    not looked into.) The three: `sleep
    standby|hibernate` asks the system to sleep, not forced
    (`SetSuspendState`), so that a driver that fails the query stops
    it; `disable` and `enable` are Device Manager's Disable and
    Enable for the device, asked of the configuration manager
    directly so that its answer can be printed (0, or 23 when the
    removal was vetoed); `bg` starts a command and leaves it running.
    (Since 2026-11-22 a fourth: `keeprun <seconds>` asks the samples'
    driver for runs of 100000 triggers in the keep-connection mode,
    back to back, until one was kept across a sleep or failed or the
    time is over, and prints that run's result in words that do not
    vary from run to run.)
  - `msgsmplt.sys` and `msgtestt.sys`, **the function drivers' test
    builds**: the samples' driver built from its own source with its
    opt-in trace at port 403h ("The Phase 3 samples in a virtual
    machine", above), and the test driver built from its own source,
    each with one more macro, `M4NFLT_TEST_REQUIREMENTS`, and staged
    in the filter's rows under the names `msgsmpl.sys` and
    `msgtest.sys`. The macro compiles `test/qemu/filter/m4nreq.h`
    into the driver: at `IRP_MN_FILTER_RESOURCE_REQUIREMENTS` the
    driver passes the request down, waits, and then asks the filter,
    at its control device, what is armed. With nothing armed, or with
    no filter loaded, it completes the request as the drivers below
    left it. With a change armed it makes the change itself, as the
    function driver, which is the driver that may: in a list a
    driver below has made, or else in a copy of the PnP manager's.
    **A failure from below is never turned into success**: if the
    drivers below completed the request with any status but success
    or `STATUS_NOT_SUPPORTED` (nobody below handled it), the driver
    changes nothing and returns that status. Each step is written
    into the filter's log in a line that names the driver ("changed
    by the function driver above the filter (msgsmpl, test build)").
    `test\qemu\filter\build.cmd` is the only file that defines the
    macro and the only build with that directory on its include
    path; the samples' own builds and the test driver's own builds
    (the bench build among them) do not have the code, and
    `msi4nt.h` has no part in it. The samples' driver's trace lines
    in a row's `debug.log` are what that driver itself was sent,
    beside the filter's log of what reached the filter below it.
  - `msgping /hold:<seconds>` (the sample program; proposed in design
    record 02, section 5.3, and built now): it opens the device as
    always, makes no run, keeps the handle open and idle for the
    time given, says whether the driver still answers through it,
    and ends with `RESULT HELD` and exit code 3. It touches neither
    the driver nor the library.

  `test\qemu\filter\build.cmd` builds the four for x86 and amd64
  with the samples' toolchains into `out\m4nflt\<arch>\`; no other
  build makes them or knows of them. The filter is installed by the
  rig's own installation files and by nothing else:
  `guest/M4NFS.INF` (the samples' driver over the filter),
  `guest/M4NFT.INF` and `guest/M4NFTP.INF` (the test driver over
  it; the second for a PIC-mode HAL), each of which names `m4nflt`
  in the device's `LowerFilters`. `msgsmpl.inf` and `msgtest.inf`
  know nothing of it. Its control device is made when the driver
  loads and never deleted, so the driver stays loaded until the
  guest restarts, and **a guest that had it installed is not a clean
  guest again** (the `LowerFilters` value stays in the device's
  hardware key): every row that uses it runs on a throwaway overlay,
  as all rows do.

  **Who did what, in every row that uses it.** The filter's log
  marks its own acts in capitals (`FAILED BY THE FILTER, as armed`,
  `HELD BY THE FILTER`) and says "the filter asks ..." for the two
  requests it makes itself; a change of the resource requirements
  is in a line that names the function driver that made it.
  Everything else in the log is a request Windows sent. So in "a stop cancelled by Windows" the report that
  starts the stop and the failing of the query are the filter's, and
  the stop query and its cancel are Windows'; and the device
  set-power requests of the last two power cells are the filter's
  own, with no system power request behind them, which the table
  says in each such cell.

  **What it cannot show.** A device that has really gone (the `edu`
  is there and answers throughout: no all-ones read, no failing
  configuration access, no quarantine: roadmap Q14 and Q16; shown
  since, 2026-11-21, by the removal rows, "The rows of Q3, Q15, Q16
  and Q14", below, for which the filter got its one command that
  writes); the bus
  driver's part of a removal or of a rebalance; a stop, a removal or
  a power request aimed at one step of a run (the cells here meet an
  idle device, a held handle or a finished run; Phase 3's legs with
  a run in progress are in design record 02, section 5.3); and a
  resume from standby, which stays with Phase 8.
- *The lifecycle cells handed over from Phase 3* (2026-11-18). The
  cells are those of
  [design record 02](design/02-sample-drivers.md), section 5.1, as
  section 5.3's last table assigns them. They were run in two rounds
  that day, and the two are not the same kind of evidence. **First**
  what a guest can be made to run by itself, on the five systems that
  were installed on their HAL then (XP on `halmacpi.dll`; 2000 on
  `halmacpi.dll`, `hal.dll` and `halacpi.dll`; XP x64): Windows cannot
  be told from a batch to stop a device, to cancel anything or to
  restart a started device, so that round had the test driver, which
  can ask the PnP manager for a rebalance and can run its own
  stop-query and cancel-stop work, and the system's own power
  commands. **Then with the test filter** of the item before this
  one, on nineteen images, where Windows itself sends the stop query
  and its cancel, the removal query and its cancel, the stop and the
  start with other resources, and the power queries. The test driver
  writes every PnP request it is sent to the debug console, and the
  samples' driver built with its trace does the same, so a row's
  `debug.log` says what the function driver was sent; the filter's
  log, in the row's output, says what reached the filter below it.

  **By the guest itself** (the first round; the `-rebal`, `-life` and
  `-s4` rows):

  | Cell | Driven by | Run on | Result |
  |---|---|---|---|
  | **A start on a started device** (P1r) | the test driver asks the PnP manager for one rebalance after its start (`Rebalance`; the `-rebal` rows, `guest/M4NREB.TXT`) | the five, once each; and the seven images installed by then, three times each (below) | The same on all: Windows asked for the device's state, sent **a start with no stop before it**, then a surprise removal and a remove, and left the device node with problem 12 (XP, XP x64) or 10 (2000). On the five, the driver's checks before the request had all passed (27 on the APIC-mode systems; 16 on the PIC-mode ones, where every connect is refused as it must be); on the installed images too, but for the one check that fails on the installed `q35` Standard PC image (below). **A start that succeeds on a started device was obtained on no system**: the start fails below the driver, as it did in Phase 3's legs and in design record 05's. The filter changes nothing in that: the state it reports for the cells below is the one that has the device stopped first |
  | **A cancelled stop, the library's part** (the disconnect at the query and the connect at the cancel) | the test driver runs the work of its two handlers itself, once, at the end of its start (`SelfQuery`; the `-life` rows, `guest/M4NLIFE.TXT`): **no request of Windows is in it** | the five, twice each (the run the expected file was made from, and a run compared with it); the seven images installed by then, three times each (below) | On XP `halmacpi`, 2000 `halmacpi` and XP x64: the query's `MsgIrqDisconnect` returned `OK`, the cancel's connect was made on the same line, and 100 messages of 100 arrived on the new connection (`cancel-stop-reconnect PASS`); every verdict line a `PASS`. On 2000 `hal.dll` and `halacpi.dll` there is no connection to give up (the library refuses under a PIC-mode HAL), so the leg does nothing there and the rows record the refusals. The stop query and the cancel that Windows sends are in the next table |
  | **The power requests one by one** (W1, W2, W3, W3q) | the batch enables hibernation (`powercfg /hibernate on`) and asks for it (`rundll32 powrprof.dll,SetSuspendState`); the guest writes its memory and powers itself off, the script starts the same disk again (`wakes = 1`; the `-s4` rows, `guest/M4NS4.TXT`) | XP `halmacpi` (with no display adapter: it offers no hibernation otherwise), three hibernations; XP x64, two, after one the script did not survive (below); and the two installed images with ACPI sleeping states (below) | Before the sleep `msgping /own` passed; the system hibernated and resumed; after the wake `msgping /own`, `msgping /isa` and the INTx fallback each took 1000 of 1000 with their usual verdicts (each row's expected file was made from one such run and matched by the next). In the run made with the samples' driver built with its trace, the driver was sent, in this order: a system query for S4, a device query for D3, a system set-power to S4, a device set-power to D3, and after the wake a system set-power to S0 and a device set-power to D0 (the whole sequence read on XP; on XP x64 the four before the sleep, in the run the script did not survive). The device was idle at the sleep. Not entered by these rows: a power request that fails (the next table), a run in progress at the sleep (Phase 3 has two of those), standby, and anything on 2000, which has no `powercfg` to enable hibernation from a batch and whose standby starts from cold (design record 02, section 5.2) |

  The `-rebal` rows have no expected file: the same installation
  reported "installed" at one run and "installed, restart needed" at
  another, according to when the device's removal landed, so they are
  run with `--nocompare` and read. The first runs of two `-life` rows
  were made with installation files that named the device wrongly (a
  slip in making them: the installation failed, as the output said)
  and were made again with the files as they are now. XP x64's first
  hibernation ended the script with an error: the guest powered
  itself off while the script was in the middle of a question to the
  emulator; the script now takes that for the power-off when the
  process is gone, and XP x64's two hibernations counted above came
  after it.

  **The first round's rows on the installed images** (2026-11-18).
  The seven images that were installed then (XP's six and 2000 on
  `halmps.dll`) had not been through these rows ("Not run on the
  installed images", above, as it stood). The two uniprocessor
  installations of 2000 were made later that day and are not among
  them: none of these rows, and none of the filter's, was run on
  either, or on the diagnostic starts. Each row was run
  three times on its image, with the most processors that image is
  run with: the `-life` and `-s4` rows once for an expected file and
  twice compared with it, every run matching; the `-rebal` rows three
  times uncompared.

  - *The rebalance* (`-rebal`), all seven, 21 runs: the test driver's
    log has the same requests every time, a start, its own request
    for the rebalance, the state query, **a start on the started
    device**, a surprise removal and a remove; the device node then
    had problem 12 on the six XP images and 10 on 2000. No start on a
    started device succeeded here either. The driver's checks before
    its request passed on six of the seven; on XP on `hal.dll` on
    `q35` one fails in every run, `intx-fallback` (the next item).
  - *The driver's own stop query and cancel* (`-life`): on XP on
    `halaacpi.dll`, `halmps.dll` (two processors) and `halapic.dll`
    and on 2000 on `halmps.dll` (two processors) the disconnect at
    the query returned `OK`, the connect at the cancel took 100 of
    100 (`cancel-stop-reconnect PASS`), and all 21 verdict lines are
    `PASS`. On XP on `hal.dll` (`pc`) and on `halacpi.dll` every
    connect is refused as it must be and the leg has nothing to give
    up: nine verdict lines, all `PASS`. On XP on `hal.dll` on `q35`
    the same nine, of which one is a `FAIL` in every run,
    `intx-fallback`: the test driver's own check of the INTx line
    fails on that machine as the samples' fallback does ("Why the
    Standard PC HAL on `q35` loses it", below), and the expected file
    holds it as it is.
  - *The hibernation* (`-s4`): the two installed systems that have
    ACPI sleeping states, XP on `halaacpi.dll` and XP on
    `halacpi.dll`, each with no display adapter, three runs each. All
    six hibernated and resumed, and the samples' driver, built with
    its trace here, was sent the same six requests each time: the
    system query for S4, the device query for D3, the system
    set-power to S4, the device set-power to D3, and after the wake
    the system set-power to S0 and the device set-power to D0. Before
    the sleep and three times after the wake the runs gave their
    usual verdicts: on `halaacpi.dll` `PASS`, then `PASS`, `PASS`
    (`/isa`) and `FALLBACK PASS`; on `halacpi.dll`, where the library
    refuses, `FALLBACK PASS` four times. The second of the two writes
    to the result disk, which the script could not carry across a
    power-off until now (it made a new disk at every start); it keeps
    the disk when it starts a guest again after its power-off. The
    installed systems on the MPS HALs and on the Standard PC HAL have
    no sleeping state and no such row (a request for standby is refused there at once: the filter rows, below).

  **With the test filter** (the second round). Three rows for each
  image, each on a fresh overlay of the prepared image of that
  image's row, with the most processors that row is run with:

  - `-fsm`, the samples' driver (the build with its trace) over the
    filter, `guest/M4NFSM.TXT`: a run; the stop cancelled; a run; the
    removal cancelled by the filter; a run; the removal cancelled for
    a held handle; a run; the stop and start with the memory moved;
    `msgping /own`, `/isa` and with no option; the stop and start
    asked with another interrupt; `msgping /own` and with no option.
  - `-fmt`, the test driver over the filter, `guest/M4NFMT.TXT`
    (`M4NFMTP.TXT` on a PIC-mode HAL): the driver's start, after
    which it keeps its connection through the library; the stop
    cancelled; the stop and start with the memory moved; a set-power
    to D3 and to D0 from the filter; the stop and start asked with
    another interrupt.
  - `-fpw`, the samples' driver over the filter and the power
    requests, `guest/M4NFPW.TXT` (XP on an ACPI HAL, with no display
    adapter, and XP x64: the six images that can be asked to sleep)
    or `M4NFPW2.TXT` (2000, and every image with no ACPI tables or
    on the Standard PC HAL: one attempt at the first power cell,
    then the last two).

  Each row was run three times: once for its expected file and twice
  compared with it. The nineteen images are the twelve x86 rows of
  the matrix that run on `pc` or on `q35` with a working fallback
  (the two `q35` Standard PC images are left out: they lose the
  device's interrupt at every later start, "Why the Standard PC HAL on
  `q35` loses it", below), XP x64, and six of the seven images that
  were installed when these rows were run (all but the installed
  `q35` Standard PC one, for the same reason). By name: `xp-halmacpi`,
  `xp-halaacpi`, `xp-halmps`, `xp-halapic`, `xp-hal`, `xp-halacpi`,
  `w2k-halmacpi`, `w2k-halaacpi`, `w2k-halmps`, `w2k-halapic`,
  `w2k-hal`, `w2k-halacpi`; `xpx64-hal`; `xp-halaacpi-inst`,
  `xp-halmps-inst`, `xp-halapic-inst`, `xp-hal-inst`,
  `xp-halacpi-inst`, `w2k-halmps-inst`. The two uniprocessor
  installations of 2000 (`w2k-halaacpi-inst`, `w2k-halapic-inst`)
  were made after these rows were first run and are not among the
  nineteen, and the rows have not been extended to them; nor to the
  diagnostic starts.

  | Cell | What made Windows send it | What Windows sent, and what the drivers did | Result |
  |---|---|---|---|
  | **A stop cancelled by Windows** (P2, P3) | The filter, armed for one stop query, reports "failed" and "resource requirements changed" (`m4nfltc arm stop`, `m4nfltc report both`). The report and the refusal are the filter's | Windows queried the device state and sent `IRP_MN_QUERY_STOP_DEVICE`; the function driver handled it and passed it down; the filter failed it; **Windows sent `IRP_MN_CANCEL_STOP_DEVICE`**, and nothing after it: no stop, no removal, no problem code. The samples' driver went to its stop-pending state at the query (admission closed) and back to started at the cancel. The test driver gave its connection up at the query (`MsgIrqDisconnect` `OK`) and at the cancel connected again on the same line and took 100 messages of 100 (`cancel-stop-reconnect PASS`) | On all nineteen images, in every run of both rows. The run after the cancel gave the image's usual verdict: `PASS` through msi4nt on the thirteen APIC-mode images, `FALLBACK PASS` on the six PIC-mode ones. The test driver's reconnect at the cancel passed in all 39 runs of the thirteen; on the six PIC-mode images the same two requests went through it and there was no connection to give up or to take again |
  | **A removal cancelled by Windows, a driver refusing** (P5, P6) | The filter, armed for one removal query; then a disable of the device (`m4nfltc arm remove`, `m4nfltc disable`). The refusal is the filter's | `IRP_MN_QUERY_REMOVE_DEVICE`, handled by the samples' driver (remove-pending: no new handle) and passed down; failed by the filter; **`IRP_MN_CANCEL_REMOVE_DEVICE` from Windows**; the configuration manager answered the disable with 23, "the removal was vetoed". The driver was back in its started state | On all nineteen, in every run: the disable refused with 23, the query and the cancel in the filter's log and in the driver's trace, the next run with the image's usual verdict |
  | **A removal cancelled by Windows for an open handle** (P5, P6): no driver refuses | `msgping /hold:30` is started and left running with its handle open and idle; then the same disable. Nothing is armed: the filter only logs | `IRP_MN_QUERY_REMOVE_DEVICE` went through the samples' driver and through the filter, both passing it; **Windows itself refused the removal for the open handle and sent `IRP_MN_CANCEL_REMOVE_DEVICE`**; the configuration manager answered 23 again. `msgping` reported afterwards that the driver still answered through the held handle (`RESULT HELD`, exit code 3) | On all nineteen, in every run: the same, with `RESULT HELD` and "the driver still answers through the handle" from the program that held it, and the next run with the image's usual verdict |
  | **A stop and a start with other resources: the memory range** | The filter is armed for the next resource requirements (`m4nfltc move mem`: the device's memory range anywhere below where it is, and nowhere else) and reports the two state bits again. The filter passes the requirements request on unchanged; the function driver's test build changes the list on the request's way back up. The report is the filter's, the changed requirement the function driver's; the assignment, the stop and the start are Windows' | `IRP_MN_QUERY_STOP_DEVICE` (passed by all), the requirements filtered, `IRP_MN_STOP_DEVICE`, then **`IRP_MN_START_DEVICE` with the memory range 1 MB lower** (`FEA00000h` before, `FE900000h` after, on every image) and, on all but XP's `halacpi.dll`, the interrupt as it was. The samples' driver gave its mapping back at the stop and mapped the new range at the start; the test driver ran its whole start again on the new start: query, refusals, connect, 100 messages, re-arm, disconnect, cycles | On all nineteen, in every run. `msgping /own`, `/isa` and with no option then gave what they give on that image (the next table), and the test driver's start on the new range ended `RESULT PASS` with no `FAIL` line on every image. On XP on `halacpi.dll`, switched and installed, this start also carried another interrupt than the one before, which nobody had asked for (the next row) |
  | **A stop and a start with another interrupt** | The same with `m4nfltc move irq other`: the function driver's test build narrows the interrupt requirement to one other number that the list allows (10 or 11 for a line below 16, the neighbouring I/O APIC input above) | The same four requests. What the start then carried depends on the system | **2000 on `halmacpi.dll` and on `halaacpi.dll`, the `pc` machine**: asked for 10, the device, on IRQ 11 (vector 81h, IRQL 7), was started on **IRQ 10 (vector 71h, IRQL 6)**; `msgping /own` then passed through msi4nt on vector 71h, and the test driver's whole start passed on it, in every run of both rows on both images. **XP on `halacpi.dll`, switched and installed**: Windows gives the device another interrupt at each restart there by itself, whatever is asked: IRQ 5 (vector 35h) at the first start, IRQ 11 (3Bh) at the restart for the memory, IRQ 5 again at this one, where 10 was asked; the INTx fallback took 1000 of 1000 on each (the library refuses under this HAL and is not in the path). **Everywhere else the start carried the interrupt the device had**: on XP on `halmacpi.dll` and `halaacpi.dll`, on XP x64, on the Standard PC HAL of both systems and on 2000 on `halacpi.dll` the list offered 0 to 255 and the narrowed list was not what decided; on the seven images of the MPS HALs the list names one interrupt, 20, and there was nothing to ask for |
  | **A system power query that fails** (W3q) | The filter, armed for one (`m4nfltc arm qsys`); then the system is asked to hibernate, not forced (`m4nfltc sleep hibernate`, which is `SetSuspendState`). The refusal is the filter's; the request to sleep is the batch's, as in the `-s4` rows | The samples' driver was sent the system query for S4 and passed it down; the filter failed it; the system did not sleep (`SetSuspendState` returned failure) and **Windows sent a system set-power to S0**, on which the driver asked for, and was sent, a device set-power to D0 | On the six images that can be asked (XP on `halmacpi.dll`; on `halaacpi.dll` and on `halacpi.dll`, each switched and installed; XP x64), in every run. **Windows named the device in a dialog of its own**, which the program prints and closes: "System Hibernation Failed", "The device driver for the 'msi4nt sample device (edu, msgsmpl) over the test filter m4nflt' device is preventing the machine from entering hibernation". The next run gave the image's usual verdict. Not on the other thirteen images: below |
  | **A device power query that fails** (W3q, W4) | The same, armed for a device query (`m4nfltc arm qdev`): the query the samples' driver sends its own device when the system query comes back up | The system query for S4 passed through; the samples' driver asked for a device query for D3, which the filter failed; the driver completed the system query with that failure; the system did not sleep, and the set-power to S0 and to D0 followed as above | On the same six images, in every run, with the same dialog and the next run as usual. The driver's trace has the system query, its own device query, and then the set-power to S0 and to D0 |
  | **A device set-power to D3 and to D0 outside any system transition** (W1, W2) | **The filter itself** asks for them (`m4nfltc power d3`, `d0`: `PoRequestPowerIrp`). No power request of Windows is behind them, and the cell is not one of Windows' power transitions | The function driver was sent the two device requests as it would be sent a system's. The samples' driver refused a run while in D3 ("the driver made no run", not ready) and ran again after D0. The test driver, whose connection is live, re-armed it on the D0 path and took its messages (`resume-rearm PASS`) | On all nineteen, in every run: no run in D3, the image's usual verdict after D0. `resume-rearm PASS` in all 39 runs of the thirteen APIC-mode images; on the six PIC-mode ones the test driver has no connection to re-arm |
  | **A removal while a device set-power is pending** (W1, P8) | The filter is told to hold the next device set-power below D0 for up to twenty seconds and asks for D3 itself; then the device is removed (`msginst -r`, Device Manager's Uninstall). The set-power and its holding are the filter's; the removal is Windows' | The samples' driver passed the set-power to D3 down, where the filter held it; **Windows sent `IRP_MN_QUERY_REMOVE_DEVICE` and `IRP_MN_REMOVE_DEVICE` while it was pending**; the driver's remove went down, the filter let the held request go when the remove reached it, and the driver's removal ended (its trace's `removed` line follows the remove within the same or the next 16 ms tick). `msginst -s` then found the device again, the filter and the driver were added and started | On all nineteen, in every run (57 removals): the driver's `removed` line came in the same clock tick as the remove or in the next (0 to 16 ms); the device node had no problem code after it was found again, and the run on it gave the image's usual verdict |

  What each image gave, read from the three rows' kept results (the
  letters after "run" are the verdicts of the runs in their order: P
  `RESULT PASS`, F `RESULT FALLBACK PASS`, the INTx fallback, which is
  the result of `msgping` with no option on every image and of every
  run on a PIC-mode HAL and of `/isa` on the MPS HALs):

  | Image, processors | First start: memory, interrupt (vector, IRQL) | The cells that are the same everywhere (stop cancelled; removal cancelled twice; D3 and D0; removal with D3 held) | Restart with the memory moved | Restart with another interrupt asked | Power queries | Test driver (`-fmt`) | Runs alike (`-fsm`, `-fmt`, `-fpw`) |
  |---|---|---|---|---|---|---|---|
  | `xp-halmacpi`, 2 | fea00000, 21 (183h, 7) | as the table above, every run after them `PASS` | fea00000 to fe900000; runs P P F | list 0 to 255, 20 asked: still 21; runs P F | S4 query failed: S0, D0, run P; D3 query failed: S0, D0, run P | 63 verdict lines, 0 `FAIL`; reconnect at the cancel `PASS`; `RESULT PASS` 3 times; starts fea0/21, fe90/21, fe90/21 | 3 of 3, 3 of 3, 3 of 3 |
  | `xp-halaacpi`, 1 | fea00000, 21 (183h, 7) | as the table above, every run after them `PASS` | fea00000 to fe900000; runs P P F | list 0 to 255, 20 asked: still 21; runs P F | S4 query failed: S0, D0, run P; D3 query failed: S0, D0, run P | 63 verdict lines, 0 `FAIL`; reconnect at the cancel `PASS`; `RESULT PASS` 3 times; starts fea0/21, fe90/21, fe90/21 | 3 of 3, 3 of 3, 3 of 3 |
  | `xp-halmps`, 2 | fea00000, 20 (172h, 6) | as the table above, every run after them `PASS` | fea00000 to fe900000; runs P F F | list 20 to 20: no other to ask for; still 20; runs P F | standby refused at once, no power request sent: no sleeping state | 63 verdict lines, 0 `FAIL`; reconnect at the cancel `PASS`; `RESULT PASS` 3 times; starts fea0/20, fe90/20, fe90/20 | 3 of 3, 3 of 3, 3 of 3 |
  | `xp-halapic`, 1 | fea00000, 20 (172h, 6) | as the table above, every run after them `PASS` | fea00000 to fe900000; runs P F F | list 20 to 20: no other to ask for; still 20; runs P F | standby refused at once, no power request sent: no sleeping state | 63 verdict lines, 0 `FAIL`; reconnect at the cancel `PASS`; `RESULT PASS` 3 times; starts fea0/20, fe90/20, fe90/20 | 3 of 3, 3 of 3, 3 of 3 |
  | `xp-hal`, 1 | fea00000, 11 (3bh, 16) | as the table above, every run after them `FALLBACK PASS` | fea00000 to fe900000; runs F F F | list 0 to 255, 10 asked: still 11; runs F F | standby refused at once, no power request sent: no sleeping state | 27 verdict lines, 0 `FAIL`; no connection to take again; `RESULT PASS` 3 times; starts fea0/11, fe90/11, fe90/11 | 3 of 3, 3 of 3, 3 of 3 |
  | `xp-halacpi`, 1 | fea00000, 5 (35h, 22) | as the table above, every run after them `FALLBACK PASS` | fea00000 to fe900000, and **the interrupt 5 to 11 (3bh, IRQL 16)**, unasked; runs F F F | list 0 to 255, 10 asked: **11 to 5 (35h, IRQL 22)**, not the one asked; runs F F | S4 query failed: S0, D0, run F; D3 query failed: S0, D0, run F | 27 verdict lines, 0 `FAIL`; no connection to take again; `RESULT PASS` 3 times; starts fea0/5, fe90/11, fe90/5 | 3 of 3, 3 of 3, 3 of 3 |
  | `w2k-halmacpi`, 2 | fea00000, 11 (81h, 7) | as the table above, every run after them `PASS` | fea00000 to fe900000; runs P P F | list 0 to 255, 10 asked: **11 to 10 (71h, IRQL 6)**, as asked; runs P F | standby refused by the display driver first; the device not asked | 63 verdict lines, 0 `FAIL`; reconnect at the cancel `PASS`; `RESULT PASS` 3 times; starts fea0/11, fe90/11, fe90/10 | 3 of 3, 3 of 3, 3 of 3 |
  | `w2k-halaacpi`, 1 | fea00000, 11 (81h, 7) | as the table above, every run after them `PASS` | fea00000 to fe900000; runs P P F | list 0 to 255, 10 asked: **11 to 10 (71h, IRQL 6)**, as asked; runs P F | standby refused by the display driver first; the device not asked | 63 verdict lines, 0 `FAIL`; reconnect at the cancel `PASS`; `RESULT PASS` 3 times; starts fea0/11, fe90/11, fe90/10 | 3 of 3, 3 of 3, 3 of 3 |
  | `w2k-halmps`, 2 | fea00000, 20 (82h, 7) | as the table above, every run after them `PASS` | fea00000 to fe900000; runs P F F | list 20 to 20: no other to ask for; still 20; runs P F | standby refused at once, no power request sent: no sleeping state | 63 verdict lines, 0 `FAIL`; reconnect at the cancel `PASS`; `RESULT PASS` 3 times; starts fea0/20, fe90/20, fe90/20 | 3 of 3, 3 of 3, 3 of 3 |
  | `w2k-halapic`, 1 | fea00000, 20 (82h, 7) | as the table above, every run after them `PASS` | fea00000 to fe900000; runs P F F | list 20 to 20: no other to ask for; still 20; runs P F | standby refused at once, no power request sent: no sleeping state | 63 verdict lines, 0 `FAIL`; reconnect at the cancel `PASS`; `RESULT PASS` 3 times; starts fea0/20, fe90/20, fe90/20 | 3 of 3, 3 of 3, 3 of 3 |
  | `w2k-hal`, 1 | fea00000, 11 (3bh, 16) | as the table above, every run after them `FALLBACK PASS` | fea00000 to fe900000; runs F F F | list 0 to 255, 10 asked: still 11; runs F F | standby refused at once, no power request sent: no sleeping state | 27 verdict lines, 0 `FAIL`; no connection to take again; `RESULT PASS` 3 times; starts fea0/11, fe90/11, fe90/11 | 3 of 3, 3 of 3, 3 of 3 |
  | `w2k-halacpi`, 1 | fea00000, 11 (3bh, 16) | as the table above, every run after them `FALLBACK PASS` | fea00000 to fe900000; runs F F F | list 0 to 255, 10 asked: still 11; runs F F | standby refused by the display driver first; the device not asked | 27 verdict lines, 0 `FAIL`; no connection to take again; `RESULT PASS` 3 times; starts fea0/11, fe90/11, fe90/11 | 3 of 3, 3 of 3, 3 of 3 |
  | `xpx64-hal`, 2 | fea00000, 21 (171h, 7) | as the table above, every run after them `PASS` | fea00000 to fe900000; runs P P F | list 0 to 255, 20 asked: still 21; runs P F | S4 query failed: S0, D0, run P; D3 query failed: S0, D0, run P | 63 verdict lines, 0 `FAIL`; reconnect at the cancel `PASS`; `RESULT PASS` 3 times; starts fea0/21, fe90/21, fe90/21 | 3 of 3, 3 of 3, 3 of 3 |
  | `xp-halaacpi-inst`, 1 | fea00000, 21 (183h, 7) | as the table above, every run after them `PASS` | fea00000 to fe900000; runs P P F | list 0 to 255, 20 asked: still 21; runs P F | S4 query failed: S0, D0, run P; D3 query failed: S0, D0, run P | 63 verdict lines, 0 `FAIL`; reconnect at the cancel `PASS`; `RESULT PASS` 3 times; starts fea0/21, fe90/21, fe90/21 | 3 of 3, 3 of 3, 3 of 3 |
  | `xp-halmps-inst`, 2 | fea00000, 20 (172h, 6) | as the table above, every run after them `PASS` | fea00000 to fe900000; runs P F F | list 20 to 20: no other to ask for; still 20; runs P F | standby refused at once, no power request sent: no sleeping state | 63 verdict lines, 0 `FAIL`; reconnect at the cancel `PASS`; `RESULT PASS` 3 times; starts fea0/20, fe90/20, fe90/20 | 3 of 3, 3 of 3, 3 of 3 |
  | `xp-halapic-inst`, 1 | fea00000, 20 (172h, 6) | as the table above, every run after them `PASS` | fea00000 to fe900000; runs P F F | list 20 to 20: no other to ask for; still 20; runs P F | standby refused at once, no power request sent: no sleeping state | 63 verdict lines, 0 `FAIL`; reconnect at the cancel `PASS`; `RESULT PASS` 3 times; starts fea0/20, fe90/20, fe90/20 | 3 of 3, 3 of 3, 3 of 3 |
  | `xp-hal-inst`, 1 | fea00000, 11 (3bh, 16) | as the table above, every run after them `FALLBACK PASS` | fea00000 to fe900000; runs F F F | list 0 to 255, 10 asked: still 11; runs F F | standby refused at once, no power request sent: no sleeping state | 27 verdict lines, 0 `FAIL`; no connection to take again; `RESULT PASS` 3 times; starts fea0/11, fe90/11, fe90/11 | 3 of 3, 3 of 3, 3 of 3 |
  | `xp-halacpi-inst`, 1 | fea00000, 5 (35h, 22) | as the table above, every run after them `FALLBACK PASS` | fea00000 to fe900000, and **the interrupt 5 to 11 (3bh, IRQL 16)**, unasked; runs F F F | list 0 to 255, 10 asked: **11 to 5 (35h, IRQL 22)**, not the one asked; runs F F | S4 query failed: S0, D0, run F; D3 query failed: S0, D0, run F | 27 verdict lines, 0 `FAIL`; no connection to take again; `RESULT PASS` 3 times; starts fea0/5, fe90/11, fe90/5 | 3 of 3, 3 of 3, 3 of 3 |
  | `w2k-halmps-inst`, 2 | fea00000, 20 (82h, 7) | as the table above, every run after them `PASS` | fea00000 to fe900000; runs P F F | list 20 to 20: no other to ask for; still 20; runs P F | standby refused at once, no power request sent: no sleeping state | 63 verdict lines, 0 `FAIL`; reconnect at the cancel `PASS`; `RESULT PASS` 3 times; starts fea0/20, fe90/20, fe90/20 | 3 of 3, 3 of 3, 3 of 3 |

  "3 of 3" in the last column: the row's three runs gave the same
  output, line for line, but for the latency figures. The numbers
  are as the programs print them: memory addresses and vectors in
  hexadecimal, interrupts and IRQLs in decimal. `w2k-halmps` is
  offered two processors and starts one, as its own row records.
  The test driver's column counts the verdict lines of the whole
  row, three starts' worth: 63 on an APIC-mode HAL, 27 where every
  connect is refused.

  **What the function drivers themselves were sent.** The filter's
  log is what reached the filter. What the driver above it was sent
  is in the driver's own lines in each run's `debug.log`, which were
  read for every run of the three rows (171 runs): the samples'
  driver's trace has one line for each PnP and each power request,
  with its minor code, and the test driver names each PnP request it
  handles. Within a row kind every run of every image has the same
  sequence, apart from the power queries that only six images send
  and the test driver's own lines about a connection, which the six
  PIC-mode images do not have: in `-fsm` (57 runs) a start, the stop
  query and its cancel, the removal query and its cancel twice, then
  twice a stop query, a stop and a start; in `-fmt` (57 runs) a
  start, the stop query and its cancel, then twice a stop query, a
  stop and a start, with the driver's own lines between them (the disconnect at each stop query
  with status 0, the reconnect at the cancel, its `RESULT PASS` after
  each of the three starts, the D3 and the D0); in `-fpw` the start,
  on the six images that can be asked the system query for S4 and
  the set-power to S0 and D0, then that again with the device query
  for D3 between them (18 runs; the other 39 have none of it), the
  set-power to D3 and to D0, the set-power to D3 that is held, the
  removal query, the remove, and the start of the device found
  again. In the 57 removals with a set-power held, the
  driver's last line of its removal, written after it has waited for
  every request it had passed down, came in the same clock tick or in the next (0 to 16 ms) after the remove
  arrived.

  **Once more, on the tree as it is.** After the last change to the
  test files and a build of everything, each of the sixty-six rows
  that has an expected file from this work (the fifty-seven above,
  and the seven `-life` and two `-s4` rows of the installed images)
  was run a fourth time and compared: sixty-six matches, the
  outputs the same as the first runs' but for the latency figures,
  and the drivers' own traces the same sequences again. The counts
  in this item are those of the first three runs; with the fourth,
  each of the three filter rows has 76 runs and there are 76
  removals with a set-power held.

  **Who changes the requirements: the rows made again**
  (2026-11-18). All the runs counted so far were made with the
  filter as first built, which changed the resource requirements
  itself. When that change was moved into the function drivers'
  test builds ("The test filter", above), the thirty-eight `-fsm`
  and `-fmt` rows were run again with the new builds, once each,
  and their expected files were made again from those runs. Each
  new file differs from the one before in the lines of the filter's
  log that say who changed the requirements, and in no other line:
  `changed by the filter:` became `changed by the function driver
  above the filter (msgsmpl, test build):` in the `-fsm` files and
  `(msgtest, test build):` in the `-fmt` ones. That is sixty-two
  lines in thirty-eight files: two in each of the twenty-four files
  of the images whose list offers a range of interrupts (the memory
  cell and the interrupt cell), one in each of the fourteen files of
  the seven MPS images, where the interrupt cell has no other number
  to ask for and changes nothing. Everything else in those files is
  line for line what it was: the same requests, the same starts with
  the memory 1 MB lower, the interrupt changed where it had changed
  before and nowhere else, the same verdicts. The `-fpw` files were
  not made again: those rows arm no change of the requirements.
  **What these rows do not show**: a failure from below being kept.
  In every run the drivers below completed the request so that the
  change could be made; the path on which the function driver's test
  build returns a failure from below unchanged was not entered by
  any row.

  **What was not produced, and why.**

  - *A start with another interrupt that was asked for, except on
    2000 on `pc` with ACPI.* The list the function driver is shown offers one
    range, 0 to 255, on every ACPI system and on the Standard PC HAL,
    and one number on the MPS HALs. 2000 on `halmacpi.dll` and
    `halaacpi.dll` honoured the narrowed list (the table's row). 2000
    on `hal.dll` on the same machine did not, nor 2000 on
    `halacpi.dll` on `q35`, nor XP or XP x64 anywhere: given a list
    narrowed to one other number, each stopped the device and started
    it on an interrupt of its own choosing, the old one everywhere
    but on XP's `halacpi.dll`, which changes it at every restart.
    What decides there was not looked into (no file or memory of a
    guest was read). On the MPS HALs there is no other number to ask
    for. So **the library on another interrupt after a restart is
    shown on 2000's two ACPI APIC-mode HALs alone**: the other
    APIC-mode systems of these machines never gave the device
    another, and the one system that changes it by itself is a
    PIC-mode one, where the library refuses. (The first
    choice of the "other" interrupt, in trials before the rows, was
    the lowest the list allows, which is 0. That was a careless
    choice and is not what the rows do: XP started the device on its
    old interrupt; 2000 did so in one trial and in another sent the
    stop and no start, after which the guest's batch wrote nothing
    more and the guest was ended. The choice was changed to 10 or
    11, the two a PCI line of these machines is routed to below 16.)
  - *A rebalance that Windows begins by itself*, the route that needs
    no filter: a second device added to the running machine whose
    needs force the first to move. No such device was found for
    these machines, and none was tried in a guest: a PCI function's
    needs are sized ranges that the arbiter places wherever there is
    room, and the `edu`'s one megabyte lies in a window with hundreds
    free, so no demand that can be met at all needs that megabyte;
    interrupt lines are shared and not contended; and a function that
    is added is given resources only when a driver starts it. What
    was produced instead is a changed requirement of the device's
    own function driver, in its test build: the
    device's own needs change, and Windows stops it, assigns again
    and starts it. That is a rebalance of one device asked for from
    inside its stack, and it is called that here, not a rebalance
    Windows began.
  - *A power query that fails, on thirteen of the nineteen images.*
    Their `-fpw` rows make one attempt, with standby asked for, not
    forced, the filter armed. On the ten images with no ACPI tables
    or on the Standard PC HAL (XP and 2000 on `halmps.dll`,
    `halapic.dll` and `hal.dll`, switched and installed)
    `SetSuspendState` returned failure at once and the filter's log
    has no power request: there is no sleeping state to ask for. On
    2000's three ACPI images (`halmacpi.dll`, `halaacpi.dll`,
    `halacpi.dll`) the display adapter's driver refused first and the
    device was never asked (the filter's log is empty there too);
    2000 says so in a dialog whose words the row's output has: "The
    device driver for the 'Cirrus Logic 5446 Compatible Graphics
    Adapter' device is preventing the machine from entering standby".
    Started with no display adapter, the one time it was tried, the
    2000 guest reset itself before its batch ran. A forced request
    was not tried: it is not what a failing query stops, and this
    guest starts from cold after a standby. So **no power request
    was seen to fail on 2000, and none at all on a system without
    ACPI**.
  - *A set-power that fails*, which the filter does not do (it fails
    queries, the requests a driver may refuse); *a removal during a
    system's power transition* (the removal met a set-power the
    filter had asked for itself and held below the driver; the
    emulator cannot take the device away while a system sleeps); *a
    resume from standby* (Phase 8); and *any of these cells with a
    run in progress*: the device was idle, or held by an idle handle,
    each time. Phase 3's legs with a run in progress at a stop, a
    start and a surprise removal are in design record 02, section
    5.3.
  - *A start that succeeds on a started device*: as in the first
    round, on twelve systems now.
  - *Any of these cells on the two uniprocessor installations of
    2000*, or on the diagnostic starts of one of them without its
    adapter: those images were made after the rows of both rounds
    were first run, and no lifecycle, hibernation or filter row was
    run on them then or since. What a system installed on `halaacpi.dll` or `halapic.dll`
    of 2000 does at these cells is shown on the switched images of
    those two HALs only.

  **Two runs the script refused, and one thing lost that it could
  not see.** Two launches of this round ended with exit
  code 1 as "not a list of command blocks": the first command's
  header line was missing from the output, with the command's own
  output and exit code there, once on `xp-hal` and once on
  `xp-halacpi-inst`, both images that write to the result disk, one
  in a filter row and one in a `-life` row. Each row was made again
  at once and its three runs then agreed. Why that one line was not
  written is not established. And before the program waited after a
  report ("The test filter", above), lines of the batch's output were
  lost on the serial port in the seconds after one, which left the
  output of five launches no list of blocks and that of others a
  list with lines missing: a first pass over the 2000 and XP x64 rows
  was stopped for that, thrown away and made again from the start
  with the wait.
- *The test filter's third round: a D0 kept by its driver, a removal
  while a D0 is pending below, and a removal query while a connection
  is kept asleep* (2026-11-22). Three cells that no row drove, each
  for a defect found by reading the code and fixed the same day: the
  test driver completed its set-power to D0 before its work item had
  re-armed (so a set-power out of D0 could reach it first), and its
  power IRPs held nothing of its device (so a removal could delete it
  while a D0 was pending below); the samples' driver admitted register
  accesses out of D0 whenever no removal was reported, which a stop or
  removal query during a kept sleep reached. Two rows on each of
  `xp-halmacpi`, `w2k-halmacpi` and `xpx64-hal`, two processors,
  with the filter's new commands ("The test filter", above):

  - `-fd0`, the test driver over the filter, `guest/M4NFD0.TXT`: the
    device sent to D3; then a D0 with a D3 asked for as that D0 comes
    back up through the filter (`chain`), and a D0 after it; then a D3,
    a D0 held by the filter (`hold 30000 d0`) and the device removed
    while it is held (`msginst -r`), the filter passing the remove
    down first and completing the D0 two seconds after it; then a
    rescan. The test driver's verdict lines: `resume-rearm` now also
    requires that no set-power out of D0 went down while the re-arm
    and its deliveries were made, and the first set-power out of D0
    after a kept D0 writes `dx-after-d0-continuation-finished`, which
    passes when the D0's work is over.
  - `-fkq`, the samples' driver (its trace build) over the filter,
    `guest/M4NFKQ.TXT`: `msgping /own`; keep-mode runs left running in
    the background (`m4nfltc keeprun 20`); the device sent to D3 by the
    filter, which the run in progress keeps its connection across; the
    device disabled (`m4nfltc disable`), which has Windows send the
    removal query while the function is out of D0; a D0 from the
    filter; the background run's result; `msgping /own` again.

  **Before the fix**, the drivers of the branch's tip before it with
  the new filter (XP on `halmacpi.dll`, one run each, no expected
  file): in `-fd0` the D3 asked for at the D0's completion reached the
  test driver before its work item ran ("MT: power D3" before "MT:
  resume 1"), the work item's deliveries then fell short
  (`resume-rearm FAIL`, 93 of 100), and at the removal the filter
  found the test driver **no longer attached** when it completed the
  held D0, whose completion routine was then given the extension of
  a device already deleted (the guest happened not to stop); in
  `-fkq` the removal query passed, the kept wait ended without a D0,
  the run ended "a stop or removal asked" and ended its connection,
  masking the causes, on a function out of D0, and the device was
  disabled (problem 22). **After it**, on the three images: in
  `-fd0` the D3 came only after the kept D0's work was over
  (`dx-after-d0-continuation-finished PASS`, `RESULT resume PASS`,
  twice), and the removal waited for the D0 below ("MT: remove:
  waiting for 1 power request(s) still below"; the filter: "still
  attached: it waited for this request"); in `-fkq` the disable was
  vetoed (configuration manager code 23), the run kept its
  connection across the sleep, re-armed with the connect's vector and
  data and passed all 100000 triggers, and `msgping /own` passed
  after it. The expected files were made from those runs, and each row then
  matched its file twice more; the 2000 `-fkq` row once of those after
  its wait for the background run was made 240 s instead of 90 s (on a
  busy host the run's 100000 triggers outlasted 90 s: the run was still
  going, its re-arm made and its end a pass, when the batch read its
  output), and one launch of it stopped before its batch began, a
  failure of the run. Read again the same day against their expected
  files, all matching: the power and hibernation rows `-soak-s4` and
  `-soak-s4k` on `xp-halmacpi`, `w2k-halmacpi` and `xpx64-hal` (the
  last `-soak-s4k` once INCOMPLETE, the hibernation coming after the
  round's run had ended, and matching when run again); `-fmt`, `-fpw`
  and `-fsm` on the same three; the removal and quarantine rows
  `-quar`, `-qdev`, `-gone`, `-glate` on `xp-halmacpi` and `xpx64-hal`
  and `-eject`, `-ejlate` on `w2k-halmacpi`; the plain rows of
  `xp-halmacpi`, `xp-halaacpi`, `xp-halmps`, `xp-halapic`,
  `w2k-halmacpi`, `xpx64-hal` and the PIC-mode `xp-hal`; and NT 4.0's
  `msgsmpl` cells on `halapic` and `halmps` and `msgsmplh` on `halmps`
  (one `halmps` launch stopped at the logon with the STOP of "A STOP at
  the logon on two processors", below, and was repeated).

- *The claimed ISA interrupt on the MPS HALs: refused by the
  library's own rule, not by the HAL* (looked into 2026-11-18). On the
  four MPS images `msgping /isa` reports the claim as `NO_VECTORS` and
  runs over INTx. The samples print the refusal and not each
  candidate's reason, so the question was put to the test driver,
  which prints both, in four rows of their own (`xp-halmps-isa`,
  `xp-halapic-isa`, `w2k-halmps-isa`, `w2k-halapic-isa`; one
  processor each). Each installs the test driver twice over the same
  device: with the claim in the library's own order, which must end
  with `NO_VECTORS` for the driver's check to pass
  (`guest/M4NISA.INF`), and then with IRQ 3 named as the user's
  choice (`MSGIRQ_ISA_FLAG_OVERRIDE`, `guest/M4NISAO.INF`).

  *The claim path, as the header has it.* Before it asks the system
  for anything, the claim gives each of the sixteen ISA interrupts the
  first reason that rules it out
  ([design record 05](design/05-extra-interrupt.md), section 2.3):
  the ones never taken (0, 1, 2, 8, 9, 12 to 15), the ACPI event
  interrupt, an interrupt the ACPI tables redirect, one the board's
  edge/level register marks as level, one a device is configured on,
  and one that a device's *possible* configurations name; the last is
  waived when the client says that the candidates are the user's
  choice. The configured and the possible interrupts are read from
  every device's key in the registry's device tree: the boot and
  allocated configurations, and the list of alternatives the system
  keeps there for the device (an `IO_RESOURCE_REQUIREMENTS_LIST`,
  whose alternatives are by the kit's documentation the configurations
  the device could be given). Only what is left is offered to the
  system's arbiter and translated by the HAL.

  *What the four images gave*, the same on all four. No ACPI tables
  (the machine has none for these HALs), so the sources were the
  edge/level register, the bridge's routing registers and the
  registry. IRQ 10 and 11 are level (the PCI interrupts); 4, 6 and 7
  are configured (the serial port, the diskette controller, the
  parallel port's usual lines); **3 and 5, the only two left, are
  named by a possible configuration**, and with that no candidate is
  left: `NO_VECTORS`, with nothing asked of the arbiter or of the HAL.
  The library's trace shows where the two come from on XP: one device
  key, whose boot configuration is IRQ 7 on the ISA bus, carries two
  alternative lists that each name every interrupt from 3 to 15, one
  by one. (The trace prints the ranges and not the key's name, so the
  device is not named here; IRQ 7 on the ISA bus is the parallel
  port's line by convention.) Under an ACPI HAL the same machine's
  devices are described by the ACPI tables instead, with one
  interrupt each, and there the library's order claims IRQ 3, as the
  `halmacpi` and `halaacpi` rows show.

  *The HAL does not refuse.* With IRQ 3 named as the user's choice
  the claim succeeded on all four: the arbiter granted it, the HAL
  translated it (vector 191h, IRQL 8 on XP's two HALs; 91h, IRQL 8 on
  2000's two), nothing was heard on it in the listen, and the test
  driver's whole sequence on the claimed interrupt passed, the
  message delivered through it, the queries, the re-arm, the
  disconnect and the cycles (`MT: RESULT PASS` in each of the two
  runs of each row; the rows' expected files hold the verdict lines,
  none of them a `FAIL`).

  *So:* on these images the claim's refusal is the library's rule
  about possible configurations doing what it was written to do, on
  a machine whose description without ACPI offers a legacy device
  every interrupt from 3 to 15; it is not a refusal by the MPS HAL,
  which gives a vector when it is asked. A client that knows the
  interrupt is free can have it by saying so. Whether the rule should
  treat such a catch-all list differently is a design question for
  record 05 and was not touched here. Limits: all four are switched
  images, whose device tree is that of another installation with
  what the new HAL's starts added (the library reads every key,
  present device or not); `msgping` itself has no option for the
  user's choice, so the samples still show a fallback pass there and
  the claim on an MPS HAL is shown by the test driver alone. (The
  four installed MPS systems gave the same account, 2026-11-18: "The
  installed images", above.)
- *Why the Standard PC HAL on `q35` loses it: the firmware's routing
  table describes another machine* (looked into 2026-11-18). Three
  things were read, none of them from a running guest's memory.

  *When.* Every start after the one in which the driver was installed,
  not some of them and not progressively: each run of the two images
  is a fresh overlay of the prepared image, so each is the first
  start after that one, and in every one of them (four of
  `w2k-hal-q35` and four of `xp-hal-q35` that day, after the five
  of the day before) Windows reported the line as IRQ 11, vector
  3Bh, and every fallback run lost its first trigger. Whether
  it is the driver's installation or simply the second start that
  moves the device was not separated.

  *What the sample saw.* The library is not in this path: under this
  HAL it refuses at initialisation (mode none), the connect and the
  claim return `HAL_UNSUPPORTED`, and the run goes over the line as
  Windows gave it to the driver, connected by the sample with the
  kernel's own call. The sample's report of such a run is that the
  line was vector 3Bh, level, shared, that one trigger was sent, and
  that its routine was entered **not once**, with or without the
  device's cause: no interrupt reached the driver at all, where a
  lost or misread cause would have shown entries.

  *Where the interrupt went.* The runs were repeated with the
  trigger's timeout at ten seconds (`msgping /t:10000`), and the
  emulator was asked for the state of its two 8259 interrupt
  controllers every two seconds (`info pic` over the control port:
  the emulated devices' own state). While a trigger stood undelivered,
  on both systems, the second controller showed **input 2 pending,
  which is IRQ 10, and masked, with input 3, IRQ 11, unmasked**
  (`irr=04 imr=26`): the device's interrupt was arriving on IRQ 10
  while Windows had connected the driver to IRQ 11. At the end of
  such a start the emulator listed the device's interrupt line
  register as 11, so Windows had written its choice there; that
  register is a note for software and routes nothing. On the `pc`
  machine the same runs delivered 20 of 20 and no input was seen
  pending.

  *Why Windows cannot move it.* A system without ACPI learns the
  routing of PCI interrupts from the firmware's PCI interrupt routing
  table (`$PIR`). Read from the emulator's memory after the firmware
  alone had run, with no system started, that table is **the same on
  `q35` as on `pc`**: it names the interrupt router as the device at
  bus 0, device 1, function 0, compatible with Intel's PIIX
  (`8086:122E`), and gives device 5's INTA the link value 60h with
  IRQs 3 to 7, 9 to 12, 14 and 15 possible. On `pc` that is the
  machine: the PIIX3 bridge is at 0:1.0 and its registers 60h to 63h
  route the four lines. On `q35` it is not: the device at 0:1.0 is
  the display adapter, the router is the ICH9 bridge at 0:31.0, and
  this pin is routed by that bridge's register 69h, which the
  firmware had set to IRQ 10 (read in the same firmware-only start,
  through the machine's configuration window). So when Windows gives
  the device IRQ 11 at a later start, nothing it can do by that table
  changes the chipset's routing: the pin stays on IRQ 10. At the
  start in which the driver was installed Windows used the
  firmware's assignment as it stood, IRQ 10, which is why that one
  start works.

  *So it is the emulated machine and its firmware*, not the library
  (which is not in the path), not the samples (whose routine is never
  entered) and not the rig, whose only part is having put this HAL on
  this machine. What is not observed is the step inside Windows: why
  it chooses IRQ 11 at a later start, and what, if anything, it writes
  to the router the table names; no file or memory of the system was
  read for it. Not tried then: a system installed on this HAL on `q35`
  (both images are a moved or a switched one), which would meet the
  same table; XP installed so was run the same day and lost its
  fallback in the same way ("The installed images", above). The `q35`
  images of this HAL stay refusal-only, and
  the Standard PC rows stay on `pc`, where the table is true.
- *A restart in the middle of a run, and two install headers in one
  expected file.* The expected file first made for XP x64 with two
  processors held the install command's header twice. The cause,
  found from a run with the batch's lock and its `M4N from` lines and
  from the screen saved before each answer: the image had been
  prepared with one processor; started with two, XP x64 installed a
  device and asked "System Settings Change ... Do you want to restart
  your computer now?"; the script's Alt+Y, meant for the
  unsigned-driver question behind it, answered that with Yes; the
  system restarted while `msginst` waited, the first invocation died
  after its header, and the logon after the restart ran the batch
  again, two minutes and nine seconds after the first, by the same
  `Run` command line. Both invocations wrote to the one capture, and
  the old comparison (expected lines found in order, anything allowed
  between them) took the second header as one more line. With no key
  sent, the same start showed no second invocation in five minutes.
  It was the rig's doing, in that one image and processor count; the
  one-processor file and the x86 files had one header. What was
  changed: prep starts an image with the most processors it is run
  with, and XP x64 has a `settle` start for the question; a restart
  during a run ends it with exit code 2; the lock and the block
  comparison would each have refused that output; and the file was
  made again from one clean run. The first try of that showed the
  other half: the image prepared with two processors and run with one
  met the same question (the screen saved before the answer shows
  it), and the run ended with exit code 2 as it now must. XP x64
  therefore has an image for each processor count, `xpx64-hal` and
  `xpx64-hal-1`, each prepared with its own. On the x86 systems the
  script answers nothing after the batch has started, so the question,
  if it comes, stays unanswered there.
- *XP x64 starts one processor of two at the first start after the
  count offered grew, and at no other* (looked into 2026-11-18). The
  earlier records have XP x64 "sometimes" coming up with one
  processor when two were offered. The guess that it is the first
  start after the offered count changed was tried on disks of our
  own: overlays of the two prepared images (the one prepared with one
  processor, the one prepared with two), each started again and again
  **in place**, the same disk every time, shut down through the power
  button in between, with the count offered changed between some of
  the starts. The batch ran `msginfo` alone, so no question came up
  and nothing was answered. Nineteen starts on three disks:

  | Disk | Offered, start by start | Active, start by start |
  |---|---|---|
  | from the image prepared with one | 2, 2, 2, 1, 1, 2, 2 | **1**, 2, 2, 1, 1, **1**, 2 |
  | from the image prepared with two | 2, 2, 1, 2, 2 | 2, 2, 1, **1**, 2 |
  | from the image prepared with one, each processor a socket of its own | 2, 2, 2, 1, 2, 2, 2 | **1**, 2, 2, 1, **1**, 2, 2 |

  Every start that offered two after a start that had offered one
  came up with one processor, five of five; every other start that
  offered two came up with both, ten of ten; nothing was seen that
  the rule does not give. Offering the two as sockets, which is what
  the MPS HAL needed, changes nothing here. At a start of each kind
  the batch also printed the system's own count and `boot.ini`: the
  start options are the same (`NOEXECUTE=OPTIN FASTDETECT`, no option
  that limits processors), `boot.ini` is the same five lines, and the
  system's `NUMBER_OF_PROCESSORS` is 1 at the one and 2 at the other.

  So the "sometimes" of the earlier records was this start: the
  first images were prepared with one processor and then run with
  two, and their first two-processor start had one. It is the system
  and not the emulator, whose arguments are the same at the start
  with one and at the next with two; the only thing that differs is
  what the disk holds from the start before. It is the same start at
  which XP x64 finds a device and asks to be restarted (above, "A
  restart in the middle of a run"), which fits a system that takes a
  processor it has not seen before into use only from the next start
  on; **why it does so is not established**: no file or registry of
  the guest was read for it. Not tried: a count that grows from two to
  more. The rig already keeps the rows clear of it, with an image for
  each count, each prepared and settled with its own, so that no run
  is such a first start; a start that did come up with one would not
  match the two-processor file and would be a difference, not a pass.
- *A first start on a new HAL in which the batch never ran.* Once, in
  the last round of preparations: after `w2k-halapic`'s batch had
  ended well, the first start on `halapic.dll` came up with a Found
  New Hardware wizard on the screen and the logon batch wrote nothing
  in the 25 minutes the script waits (the batch itself gives up after
  nine minutes without its output port). The script ended with exit
  code 2, the image was set aside as a failed preparation, and the
  same preparation made again went through in six minutes, as it had
  both times before. Why that one start differed is not established.
- *An installation cancelled once.* In the twenty runs with the script
  as it is now, one run of `w2k-halacpi` differed from its expected
  file in its first block alone: `msginst: failed, error 1223` (the
  system's code for an operation that was cancelled) and exit code 1,
  where the file has `installed` and 0; the device was listed with
  the driver all the same, and the five commands after it gave their
  expected lines. The script ended with exit code 1, as it must. A
  suspected cause, not shown: the Esc the script sends while it has
  not yet read the batch's start (to close a wizard that stands in
  the way) is sent up to two seconds after that reading, and one sent
  just after the batch had started would have reached the
  installation. The script now reads the output again at the last
  moment before that key and sends none once it has read the batch's
  start; the run repeated after that matched, and so did one more.
  That is a sound suspicion and no more: the cancellation's cause is
  not established, and two matching runs do not show that this was
  it. Nor is the window closed. Reading the output and sending the
  key are two steps with time between them, and what the guest has
  written can reach the file the script reads later than the batch
  ran, so a key can still arrive after the batch has started; the
  second reading makes that window narrower, not empty. A run it
  happens in differs from its expected file and ends with exit code
  1, as that one did.
- *`halmps` started one processor of two, on 2000 and on XP.* With
  `-smp 2` `msginfo` reported one active processor on `w2k-halmps` (a
  system installed as a uniprocessor one, started with the
  multiprocessor kernel and HAL from its driver cache) and on
  `xp-halmps` (a system installed as a multiprocessor one), on XP
  with ACPI tables present as well; the firmware's log names two
  processors and an MP table. The
  two-processor results are those of `xp-halmacpi` and
  `w2k-halmacpi`; the expected files `xp-halmps-2cpu` and
  `w2k-halmps-2cpu` record the one processor as it was seen.

  *Looked into the same day, with no new image.* The firmware's MP
  table is what leaves the processor out. Read from the emulator's
  memory after the firmware alone had run (no system started), the MP
  configuration table of `q35` without ACPI tables holds **one**
  processor entry with `-smp 2` as the script gives it, which this
  emulator build lays out as two cores of one socket, and **two**
  (local APIC IDs 0 and 1) with `-smp 2,sockets=2,cores=1,threads=1`.
  An MPS HAL has no other list of processors than that table. Started
  once with the second form, `xp-halmps` came up with both processors
  (`msginfo`: `00000003`), and `msgping /own` passed there (vector
  172h, the message addressed to local APIC ID 0, the run on
  processor 0). `w2k-halmps`, started the same way, did not start. The
  screen it stopped with, as it was saved, reads: `STOP: c0000249
  {UP/MP Image Mismatch}`, "The image ntdll.dll has been modified for
  use on a uniprocessor system, but you are running it on a
  multiprocessor machine. Please reinstall the image file." That
  screen is all that was read. It names one file and one direction (a
  file for a uniprocessor system, a multiprocessor machine); which of
  the files that start were loaded as which build, and whether
  `ntdll.dll` is the only one concerned, was not examined (no file of
  the guest was read), so the actual mismatch of the loaded builds is
  not established beyond the screen's words. Those words agree with
  what the image is, a system installed as a uniprocessor one and
  started with the multiprocessor kernel and HAL from its driver
  cache, everything else as it was installed; and with one processor
  in the table no such stop had shown. So the one processor seen until now was the table's
  doing and not a refusal of the HAL's; XP's switched image can run
  with two; 2000's switched image cannot, and two processors on
  2000's `halmps` need a system installed as a multiprocessor one.
  Not shown by this: the library's work on the second processor (the
  samples send to the lowest processor of the line's affinity), the
  same on a system installed on `halmps`, and why the firmware lists
  one entry for two cores of a socket (its own rule; not read here).

  *Two processors on XP's `halmps` image, and the library on the
  second* (2026-11-17 and 18). The rig now offers that image's
  processors as sockets (`smp = sockets` in `images.ini`, for
  `xp-halmps` and the row below and for no other image), the image
  was prepared again so, and its two-processor expected file was made
  again from a run: `msginfo` reports both processors (`00000003`),
  `msgping /own` passes with the message addressed to local APIC ID 0
  and the run on processor 0 (vector 172h, IRQL 6), and the two INTx
  fallback runs report the line's affinity as `00000003`; nothing
  else in the file changed. Three more runs matched it.

  The samples cannot put the message anywhere else: the library
  connects on the lowest processor of the line's affinity, by design,
  `msgping` has no option for the target, and none is proposed, since
  the library offers a client no such choice either. What chooses
  another processor is the header's test hook
  `MSI4NT_TEST_TARGET_HIGHEST`, which exists in test builds only, and
  the test driver's `target` leg uses it ("The library's thread in a
  virtual machine", above). The row `xp-halmps-high` therefore
  installs that build of the test driver (`msgtesta.sys`, staged as
  `msgtest.sys` with `msgtest.inf`) on the same prepared image with
  two processors and compares its verdict lines. In each of its three
  runs the leg's nine checks passed, and the driver's own lines in
  `debug.log` say what they stand for: the line's affinity `00000003`,
  lowest processor 0, highest 1; the caller bound to processor 0; the
  connect `OK` with affinity `00000002` and the message's address
  `FEE01000h`, local APIC ID 1; 100 messages, a re-arm and 100 more,
  and a run of 1000, the client's routine entered on processor 1 and
  on no other (the mask of processors it was entered on is 2 each
  time); the disconnect `OK`; the caller on processor 0 after every
  call. That is the library on the second processor of an MPS HAL:
  the message delivered to it and handled on it.

  Two verdict lines of that row say `FAIL`, in every run, and the
  expected file holds them as they are (its last block ends `rc=2`):
  `reject-disconnect-claim-claim` and `own-thread-claim`, the two legs
  that begin by claiming an ISA interrupt in the library's own order.
  On this image that claim finds no candidate (`NO_VECTORS`; "The
  claimed ISA interrupt on the MPS HALs", below), so the two legs do
  not get as far as what they test. They are failures of the legs'
  precondition on this system, recorded as such and not as passes;
  every other verdict line of the row is `PASS`.

  *One start that stalled.* Of the twelve starts of this image with
  two sockets that were made to run the batch (one before the rig had
  the option, eleven with it: three second starts of a preparation, five
  runs of `xp-halmps` and three of `xp-halmps-high`), one did not
  end: the second start of the second preparation ran the first five
  commands with their usual results and wrote nothing after the
  header of the sixth, `msgping` with no option (the INTx fallback on
  the shared line), for some twenty minutes, until the script's time ran
  out and it ended the guest with exit code 2. The emulator reported
  no reset. The screen saved at the end shows the system's start logo
  in the corner of the desktop's frame and no desktop, which was not
  explained. That image was set aside and the preparation made
  again. What stalled is not known: the samples' driver had no trace
  in that build, the run in question goes over INTx and not through
  the library's connection, and the eleven other starts ran the same
  command to its usual end. It is recorded as an unexplained stall of
  one start in twelve, on a switched image, under an emulator on a
  heavily loaded host; it is not shown to be the library's doing and
  not shown not to be. A start that stalls so cannot pass for a run:
  the script ends it with exit code 2.

  *Still not shown.* Any of this on a system installed on
  `halmps.dll` (this image is a switched one). 2000: its switched
  image is a uniprocessor installation and stops with two processors
  in the table (above), so it is still offered one socket, its
  two-processor expected file still records the one processor it
  starts, and two processors on 2000's `halmps` wait for a 2000
  installed as a multiprocessor system on that HAL. (Both were shown
  later that day, on XP and on 2000 installed on `halmps.dll` with
  two sockets: "The installed images", above.)

  *No other row changed by it.* For every image but those two the
  emulator's arguments are what they were (the command lines of the
  runs before and after the change are the same but for the work
  directory and the control port), and each was run once more with
  the script as it is now: the nineteen existing rows other than
  `xp-halmps` with two processors matched their expected files as
  they stood, the one-processor run of `xp-halmps` among them. One of
  those runs had to be made twice: at the first start of `w2k-hal`
  the batch wrote nothing in eight minutes (it gives up after seven
  and a half without its output port, and its window was gone from
  the saved screen), with the same emulator arguments as every start
  of that image before; the start made next matched. Why COM1 did
  not open at that one start is not established; it is the second
  start of the kind seen (the first is "A first start on a new HAL in
  which the batch never ran", above, on another image).

**The rows of Q3, Q15, Q16 and Q14** (2026-11-21). Twenty-nine rows
for four of the roadmap's open questions, each on the prepared image
of a row above (prepared again for these runs from the same bases),
with that row's machine and the most processors it is run with, and
each run three times on QEMU 11.1.2 with TCG: the first run made the
expected file and the other two were compared with it: 58 compared
runs, 58 matches.
The test driver runs the legs; the values of its driver key that
select them are listed at the top of `msgtest.c`, and the rows'
installation files set them (`guest/M4NIRQ.INF`, `M4NFG.INF`,
`M4NFGL.INF`, `M4NQ.INF`, `M4NQD.INF`). Its verdict lines are
compared; the numbers behind them are in each run's `debug.log`. The
answers are in [design record 01](design/01-fake-irq.md), section 2,
which owns the subject; what follows is how they were obtained.

- *The `-irq` rows (Q3 and Q15)*, on the fourteen x86 APIC-mode
  images (XP and 2000 on `halmacpi`, `halaacpi`, `halmps` and
  `halapic`, switched, and the six installed ones) and XP x64. After
  its connect and its thousand messages the test driver (`HeldLeg 1`,
  `IdtLeg 1`):
  - reads, on x86, every gate of the target processor's IDT and
    requires exactly one to lead into the window of the connection's
    interrupt object, at the system vector's low byte, which must
    also be the message's data; on XP x64, whose gates do not lead
    into the object, it requires the data to be the low byte, and the
    deliveries around it are the evidence;
  - holds a message: bound to the target processor and raised to the
    line's IRQL, then to `HIGH_LEVEL`, it has the device send one and
    waits 20 ms, ten times at each level, and requires the routine
    not to be entered while it waits, the vector's bit set in the
    local APIC's request register (IRR) and clear in its trigger-mode
    register (TMR: accepted as an edge, so that its EOI goes to no I/O
    APIC), exactly one entry when IRQL drops, made at the line's IRQL,
    and the in-service bit (ISR) clear after it; then 100 of 100
    messages. The APIC's registers are read through the library's
    mapping of the page and never written;
  - connects once with the other interrupt mode than the translated
    resource's (`Latched`, for these level-sensitive lines), takes 100
    of 100 messages and disconnects.

  **What they gave.** On thirteen of the fourteen x86 images and on XP
  x64 every verdict passed in every run. The IDT gate leading into the
  object was the one at the system vector's low byte, and no other, on
  every x86 image: system vector 183h and gate 83h, IRQL 7, on XP's ACPI
  HALs (`halmacpi`, `halaacpi`, switched and installed); 172h and 72h,
  IRQL 6, on its MPS HALs (`halmps`, `halapic`, switched and installed);
  and on 2000, whose system vectors are one byte, 81h on its ACPI HALs
  (on i440FX), 82h on its MPS HALs (switched on `q35`, and installed on
  `halmps.dll`) and 72h, IRQL 6, installed on `halapic.dll`; each the
  same at the three starts. On XP x64 the system vector was 171h, IRQL
  7, at each start, the message's data 71h, and the routine connected to
  171h took every message. The held message: ten of ten at each level
  on every image (the request bit set while held, the trigger-mode bit
  clear, one entry when IRQL dropped, at the line's IRQL, the
  in-service bit clear after it, and 100 of 100 messages after the
  twenty), at IRQL 7 or 6 and at `HIGH_LEVEL` (31 on x86, 15 on XP
  x64). The other mode: `Latched` connected, took 100 of 100 and
  disconnected on every image. **On 2000 installed on `halaacpi.dll`
  the legs did not run**: the exclusive connect on the device's own
  line was refused (`IoConnectInterrupt` `STATUS_INVALID_PARAMETER`, the
  connect `NO_VECTORS`), as `msgping /own` was refused on that
  installation in Phase 4 ("The two uniprocessor installations of 2000,
  and their adapter", above, has the account), and the row records that
  refusal; the same HAL is covered by 2000's switched `halaacpi` image.
- *The removal rows (Q16, and Q14 where it follows)*, with the test
  driver over the test filter (`GoneLeg 1`: at the surprise removal
  and at the removal the driver reads the function's first dword
  through `IRP_MN_READ_CONFIG` and through `HalGetBusDataByOffset`,
  then says how its final teardown ended and tries an exclusive
  connect of another routine on the line). A function that is really
  gone was produced in two ways, neither of them Windows' own
  hot-plug, which these systems do not have for these slots:
  - **On `q35`, behind a PCI Express root port** (`edu = port`; XP SP3
    on `halmacpi.dll` and XP x64 SP2). The script asks the emulator
    for `device_del` of the device (`unplug`). The emulator's answer
    is to press the slot's attention button and wait for the guest's
    hot-plug software, and 2000 and XP have no driver for PCI Express
    native hot-plug: nothing in the guest moved, and when the filter
    next looked, the slot still read the device present and the
    button pressed. The filter then switches the slot off, power
    indicator off too (`m4nfltc cut gone`); on that the emulator
    completes the unplug, the slot reads the device absent, and the
    emulator reports it deleted. The machine's ACPI hot-plug for
    bridges stays off, as on every `q35` base. Windows is not told:
    `msginst -s` has it enumerate the bus again, the PCI driver finds
    the function missing, and Windows sends the surprise removal and
    then the removal. The `-glate` rows do the same with `GoneLate 1`:
    the driver leaves its final teardown from the surprise removal to
    the removal that follows. The `-dark` rows ask nothing of the
    emulator: the filter switches the slot's power off with its
    indicator left on (`cut dark`), on which the emulator keeps the
    device without power, reading all ones, and the device is then
    disabled: a removal Windows reports, of a device that no longer
    answers.
  - **On the i440FX machine, on the root bus** (2000 SP4 on
    `halmacpi.dll`). 2000 has no image on `q35` with an APIC-mode HAL
    and ACPI, and on its MPS HALs there (installed on `halmps.dll`,
    with the port as above, and again with the port asking the
    firmware for no I/O and no prefetchable window) it left the port
    unstarted, not enough resources (Code 12), and never found the
    device behind it: diagnostic starts, made with a copy of the rig
    outside the tree, which left no row. On i440FX `device_del` would
    reach Windows as an ACPI eject request, which it carries out
    itself, an orderly removal of a device that is still there; so
    no `device_del` is asked, and the filter has the emulator's ACPI
    PCI hot-plug controller eject the device's slot (`cut eject`, the
    two I/O writes the firmware's eject method makes), on which the
    emulator unplugs it at once. `msginst -s` follows as above
    (`-eject`, and `-ejlate` with `GoneLate 1`).

  **What they gave**, the same on the three systems in every run. At
  the surprise removal `IRP_MN_READ_CONFIG` completed with success and
  four bytes of all ones, and `HalGetBusDataByOffset` returned two bytes,
  `FFFFh`, for the four asked for; the disconnect with
  `MSGIRQ_DISCONNECT_ABSENT_OK` returned `OK` (the library's trace:
  absent, released), and the other routine's exclusive connect on the
  vector then succeeded: the vector was free. At the removal after it
  `IRP_MN_READ_CONFIG` failed, `STATUS_NO_SUCH_DEVICE` (`C000000Eh`),
  with no bytes, and `HalGetBusDataByOffset` again returned two bytes.
  The driver, whose unload routine was set, was unloaded after the
  removal (its unload checks are in the log, and its service was then
  stopped). With the teardown left to that removal (`-glate`,
  `-ejlate`) the disconnect returned `CONFIG_ACCESS` twice, the driver
  quarantined the connection, the other routine's connect was refused
  (`STATUS_INVALID_PARAMETER`) at once and again after the last
  function device object had gone, and the image stayed (the thread's
  line, and the service running at the end), as in the quarantine rows
  below. In the `-dark` rows (XP and XP x64) the removal
  found `IRP_MN_READ_CONFIG` completing with all ones and
  `HalGetBusDataByOffset` returning two bytes, the absence proof held,
  the connection was released and the vector was free. In every run
  behind the port the filter's log has the slot read with the device
  present before the cut, with the attention button pressed where
  `device_del` had been asked for and not pressed where it had not, and
  read without the device after a `cut gone` and with it after a `cut
  dark`; the emulator reported the device deleted in every `-gone` and
  `-glate` run, and nothing in the guest had moved between its
  `device_del` and the cut.
- *The quarantine rows (Q14)*, on XP SP3 (`halmacpi.dll`), XP x64 and
  2000 SP4 (`halmacpi.dll`, on i440FX), the device in its usual place.
  The test driver keeps its connection after its start; `msginst -d 0
  5 0` disables the device; at the removal the driver
  (`RemoveQuarantine 1`) quarantines the connection without trying a
  disconnect, as a client that cannot silence its device must, and
  keeps its image by a NULL `DriverUnload` (`-quar`) or by a device
  object of its own, its `DriverUnload` left set (`-qdev`,
  `KeepByDevice 1`). It then tries an exclusive connect of another
  routine on the line, which must fail; a thread of its image waits
  until the last function device object has been deleted, then five
  seconds more, says that it ran and tries the connect again; and
  `msginst -q msgtest` prints the driver's service state.

  **What they gave**, the same on the three systems in every run: the
  other routine's exclusive connect was refused on the quarantined
  vector at the removal (`STATUS_INVALID_PARAMETER`) and again five
  seconds after the last function device object had been deleted; the
  thread's line came at that time, so the image was still there; the
  service controller reported the driver's service running at the end
  of the run; and in the `-qdev` rows, whose driver kept its unload
  routine, the unload routine was not called (its own checks, which it
  writes when it runs, are not in the log). The system went on: the
  rest of each run's commands ran and nothing stopped.
- *What these rows do not show.* A removal on 2000 behind a PCI
  Express port, and a device on 2000 that only stops answering (the
  i440FX root bus has no slot power to take away); a real device that can be removed while connected (the
  bench, roadmap Q16); a function that is present and reads all ones
  and later answers again with its MSI still enabled (the residual case
  of record 01, section 2: the emulator brings an unpowered device back
  from reset); a quarantine reached because the disable of a present
  function failed (the quarantines here are the late teardown's, after a
  read that failed, and the ones the setting asked for); the legacy
  route as a library route (only the HAL's answer to the read was
  taken); a resume, on any system, with these legs; and that exactly
  one EOI is issued per message: the in-service bit shows that the one
  was not missing, not that none was doubled (read since by the `-q3`
  rows, below).

**The `-q3` rows** (2026-11-22). The two items of roadmap Q3 that the
rows above left (the failure roll-back on each HAL, and exactly one EOI
per message), on the prepared images of nine rows above: XP on
`halmacpi` (switched) and on `halaacpi`, `halmps` and `halapic`
(installed), 2000 on `halmacpi` (switched) and on `halaacpi` (installed,
started without its adapter), `halmps` and `halapic` (installed), and XP
x64 (`xpx64-hal-1`), each with one processor, so that every EOI write in
the emulator's trace is the target processor's. The batch
(`guest/M4NQ3.TXT`) installs `msgtestq.sys` with `guest/M4NQ3.INF` and
lists the device node; the driver runs the usual checks, then the
roll-back leg and the EOI leg, and writes its verdicts to the debug
console. The image key `apictrace` has `m4nqemu.py` switch three of the
emulator's trace events of the local APIC on and off at the EOI leg's
two marks (QMP `trace-event-set-state`, written with `-D` to the run's
`trace.log`) and add a block of its own, made from that trace, whose
counts are kept in the run's `apictrace.txt`; the design of both legs
and of the count is in [design record 01](design/01-fake-irq.md),
section 2, "The roll-back and the EOI, read", which owns the results.
Each row was run three times on QEMU 11.1.2 with TCG, the first run
making the expected file and the other two compared with it. XP x64's
expected file has no line for the IDT confirmation's point, which amd64
does not have. **What they gave**: every verdict passed in every run,
and the script's block said "1" in every run: 18 compared runs, 17
matches and one difference, on XP x64, where the trace was switched off
late and held the leg's next hundred messages; the script was changed
to count the leg's own messages only (record 01, section 2, has the
account), and two more compared runs on XP x64 matched. The first of
XP x64's three runs, from which its expected file was made, and the
first of `xp-halmacpi-q3`'s were made before that change; their blocks
are the same under it.
#### The `msgsoak` rows (written ahead of Phase 8, 2026-11-21)

`msgsoak` and its rows were written ahead of roadmap Phase 8 with the
owner's permission (owner, 2026-11-21); their runs are first readings
that show the program working, not Phase 8's rows, and what they gave
is in [design record 02](design/02-sample-drivers.md), section 6.1.
QEMU readings, all of them.

- **The rows.** `xp-halmacpi-soak` (1 and 2 processors),
  `w2k-halmacpi-soak` (1 and 2, the `pc` machine) and `xpx64-hal-soak`
  (2) run `guest/M4NSOAK.TXT` (`M4NSOAKP.TXT` on the `pc` machine):
  `msgsmp2.sys`, the samples' driver built a second time, installed on
  a second edu at 0:6.0, then the samples' driver on the edu at 0:5.0
  and that device disabled and enabled; then four short soaks: five
  rounds of 10000 with the second connect (`/second`), four of 5000
  with the device disabled and enabled between them (`/cycle`), three
  of 10000 with the disk load (`/load`) and three of 10000 on the two
  drivers at once (`/two`). `xp-halmacpi-soak-s4` (1, no display
  adapter), `w2k-halmacpi-soak-s4` (1) and `xpx64-hal-soak-s4` (2) run
  `guest/M4NSOAK4.TXT`: three rounds with hibernation asked for in the
  second (`/s4:2`), with `wakes = 1`: the round's connection is ended at
  the device's power request. `xp-halmacpi-soak-s4k`,
  `w2k-halmacpi-soak-s4k` and `xpx64-hal-soak-s4k`, on the same settings
  as those three, run `guest/M4NSOAKK.TXT`, the same soak with `/keep`:
  the run in progress keeps its connection across the hibernation and
  re-arms it after the wake (record 02, section 6.2). The sleep leg is
  the two rows together. The programs are staged with
  `stage` (`out:samples/msgsoak.exe` and the second driver and its
  INF), so `src\samples\msgsoak\build.cmd` comes first.
- **Two new keys of `images.ini`.** `args` at an image: more emulator
  arguments of the image's own, after the base's, at a run and never at
  a preparation (the second edu). `s3wake = <seconds>`: the script asks
  the emulator for its state while it waits, and wakes a guest that has
  been suspended (a standby) for that long with `system_wakeup`, each
  time noted in `pids.txt`. No row uses `s3wake` now (below).
- **The driver of the prepared disk.** The prepared images carry the
  samples' driver they were prepared with, loaded at the start. An
  installation of the staged one does not replace the image in memory
  while any device still holds it: installed on one instance only
  (`msginst ... "&28"`) it left the old image loaded on XP and 2000,
  and on 2000 so did an installation by the hardware ID, which had put
  the driver on the second edu too; the old driver then refused the
  new flag (error 87) and answered with the old size. The lists
  therefore move the second edu to `msgsmp2.sys` first, install the
  samples' driver on 0:5.0, and disable and enable that device, after
  which no device holds the old image and the staged one is loaded.
- **The second edu's line on the `pc` machine.** 2000 there gives the
  second edu the first one's interrupt (IRQ 11, vector 81h), at 0:6.0
  and at 0:7.0 alike, so that `/own`, which asserts that the line is
  private, is false for the second device; with it the second driver's
  connect was refused (`NO_VECTORS`) in every round, which is what the
  library must do with a borrowed line already connected. On `q35` XP
  and XP x64 gave the second edu a line of its own (vectors 173h and
  161h beside 183h and 171h). With `/isa` for both drivers on the `pc`
  machine, the one ISA interrupt free there (IRQ 3) went to one driver
  and the other's claim was refused (`NO_VECTORS`) in every round. So on
  that machine the second driver claims an ISA interrupt and the first
  keeps its own line (`msgsoak /own /b:isa ... /two`).
- **Standby is in no row.** Asked for with `msgsoak /s3:2` (the
  samples' driver built with its trace, `msgsmplt.sys` of
  `test/qemu/filter/build.cmd`, and the debug console at 403h): on
  2000 (`pc`, Cirrus adapter) the system reported S3 among its states
  and `SetSuspendState` returned FALSE with no error code, the driver
  having been sent no power request; on XP x64 (standard VGA) the system
  reported no S3, and the same; on XP with a Cirrus adapter no sleeping
  state at all. XP with no display adapter reported S3 and entered it:
  the trace has the system and device queries and set-powers for S3
  and D3 and the round cut with nothing lost, the emulator reported the
  guest suspended and, within the 60 seconds after which the script
  would have woken it, no longer suspended; no set-power to S0 or D0
  reached the driver and the batch did not go on in the seven and the ten
  minutes the two attempts were given. A resume from standby is therefore
  still shown on no system (record 02, section 6.1).
- **Expected files.** `expect` leaves open what varies from run to run
  in `msgsoak`'s output: the latencies and the rate, the two drivers'
  overlap, the disk load's count, and in a sleep's round the number of
  runs before the sleep and the counts of the round the sleep cut (and
  so the totals' sent and delivered); the verdicts, every other count
  and the vectors are compared. With `/keep` the round's run across the
  sleep keeps its counts (it must deliver all its triggers), and only
  where the sleep fell in it (its counts before and after the re-arm) is
  left open; the function's state at the wake, the re-arm's status, and
  the vector, address and data after it are compared.

#### Phase 8's rows (2026-11-22)

Roadmap Phase 8's rows, added to those above; what they gave is in
[design record 02](design/02-sample-drivers.md), section 6.4, and in
[`docs/RESULTS.md`](../RESULTS.md). QEMU readings, all of them.

- **The rows.** For each installed APIC-mode image (XP on
  `halaacpi.dll`, `halmps.dll`, `halapic.dll`; 2000 on `halaacpi.dll`,
  `halmps.dll`, `halapic.dll`) four rows on its prepared image and
  machine: `<image>-soak` (the short soaks), `-soak-s4` and `-soak-s4k`
  (a hibernation in drop and in keep mode) and `-soak-long` (ten
  minutes, run without an expected file and judged by its verdict and
  exit code); the MPS multiprocessor HAL's rows with one processor and
  with two (two sockets). XP x64 with one processor: `xpx64-hal-1-soak`,
  `-s4`, `-s4k`. The hibernation rows of XP's and 2000's ACPI
  Multiprocessor HAL now also run with two processors (`cpus = 1 2`).
  Each PIC-mode image (XP and 2000, each installed on `hal.dll` and on
  `halacpi.dll`) has `<image>-soak` with
  `guest/M4NSOAKN.TXT`: three rounds, which msi4nt refuses at the first
  connect, `RESULT NOT APPLICABLE` and exit code 6.
- **Lists of their own on two images.** 2000 installed on `halaacpi.dll`
  (the `pc` machine, with its unconnected adapter): the edu's own line
  is held by another driver there (`msgping /own` is refused on that
  installation, Phase 4's reading), so its four rows claim an ISA
  interrupt (`guest/M4NSOAI.TXT`, `M4NSOAI4.TXT`, `M4NSOAIK.TXT`,
  `M4NSOAIL.TXT`: the same soaks with `/isa`), and with the machine's
  one free ISA interrupt no second driver is run. 2000 installed on
  `halapic.dll` (with its adapter): a second edu at 0:6.0, and at 0:7.0
  as well, was given vector 82h, a line another driver holds, and its
  driver's `/own` connect was refused (`NO_VECTORS`) in every round
  while the first driver's rounds passed; the MPS HALs leave no ISA
  interrupt to claim in the library's own order. That row runs
  `guest/M4NSOAK3.TXT`, the short soaks without the second driver.
  The two drivers are run there by `w2k-halapic-inst-soak2` (2026-11-22,
  the owner's decision in the roadmap's Phase 8 row; design record 02,
  section 6.5): its base `w2ki-halapic-nicbr` is the same installed disk
  on the same machine with the adapter moved from 0:2.0 to a PCI bridge
  at 0:8.0 (`-device pci-bridge,id=m4nbr,bus=pcie.0,addr=0x8,chassis_nr=1
  -device rtl8139,bus=m4nbr,addr=0x1`), and it runs on the prepared image
  of `w2k-halapic-inst` with `guest/M4NSOAK.TXT` and the second edu at
  0:6.0, as the other installed images do. The firmware's MP table routes
  the root bus's functions to IRQ 10 and 11 alone and names no line
  below a bridge; Windows finds the adapter there as new hardware and
  leaves it without a driver (its Found New Hardware question stays on
  the screen), so it holds no line and the second edu has the line the
  adapter held. Not the machine of the installation. `selftest.py`
  checks that the base differs from `w2ki-halapic` in the adapter's
  place alone and that the row is the one image on it.
- **A system with no ACPI and its hibernation.** XP and 2000 on
  `halmps.dll` and `halapic.dll` start with ACPI off. Asked to
  hibernate, 2000 wrote its memory and showed "It is now safe to turn
  off your computer" with both processors turning at one instruction
  with interrupts disabled, and the emulator's process stayed, so
  `wakes` never applied and the first runs ended at the script's limit
  ("the batch did not end"). The key `halted = <seconds>` (with
  `wakes`): while the batch is open the script reads the processors'
  registers (`info registers -a`) every ten seconds, and a machine whose
  every processor stood at the same instruction with interrupts
  disabled for that long is taken as powered off: the emulator is ended
  and the same disk started again, as for a power-off, noted in
  `pids.txt`. Started so, the system resumed from its hibernation file.
  The hibernation rows of those four HALs have `halted = 30`
  (`selftest.py` checks that only they have it). XP on `halmps.dll` with
  the standard VGA adapter reported no S4 and refused the hibernation
  (`SetSuspendState` FALSE, `RESULT INCOMPLETE`), so its rows keep `vga =
  none`, as XP's `halmacpi` rows do.
- **The keep rows and the retried hibernation.** With `/keep` `msgsoak`
  asks for the hibernation again, up to three in all, when one missed the
  run's trials with nothing lost (design record 02, section 6.4), so every
  `-soak-s4k` row has `wakes = 3` (`selftest.py` checks it beside the
  drop row's one); `expect` leaves open the two counts of the line
  "sleep: N hibernation(s) asked in round K, M of them missing the run's
  trials". `ws2003x64-hal-soak-s4kt` is Server 2003 x64's keep row with
  the samples' traced driver (`msgsmplt.sys`) and its debug console at
  403h, run without an expected file, which placed the power requests
  against the run's trials; `xpx64-hal-1-soak-s4kt` is XP x64's with one
  processor, which showed a keep run judged FAIL on Bus Master (record
  02, section 6.4). A failing round's line names the check it failed
  ("FAIL (bus master)").
- **XP x64's keep row with two processors** (`xpx64-hal-soak-s4k`,
  2026-11-22; design record 02, section 6.5) runs `guest/M4NSOAKX.TXT`: the keep
  soak with `/sn:5000000`, so that the sleep's round has runs of 5000000
  triggers (some 30 s each there) in place of 100000 (under a second),
  and the device's power request comes during the round's first run;
  three hibernations in a row had once missed the trials there. The
  soak's line ends ", its runs of 5000000 triggers". The other keep rows
  keep `M4NSOAKK.TXT`; `selftest.py` checks that this row alone has the
  list and that it is `M4NSOAKK.TXT`'s with `/sn:5000000`.
- **NT 4.0.** `nt4.ini`'s cells `msgsoak` and `msgsoakl` (the section
  above, "NT 4.0's load probe"): the legacy sample driver started and
  left running, then `guest-nt4/MSGSOAK.TXT` (five rounds with the
  second connect, three with the disk load) or `MSGSOAKL.TXT` (ten
  minutes with the load, no expected file). NT 4.0 has no Plug and Play
  and no sleeping state and the legacy driver is built once: no cycle,
  no hibernation and no second driver there.

#### Windows Server 2003 x64 (2026-11-22)

Then outside the stated range, and read for Phase 2b's row of the
[roadmap](roadmap.md), which names the amd64 build for XP x64 and
Server 2003 x64: one installation of Server 2003 x64, run with the
rows XP x64 has.

- **The base, `ws2003x64`.** Windows Server 2003 Standard x64 Edition
  from an R2 medium (its first disc; the R2 part on the second disc,
  which Setup asks for at the first logon, was cancelled and never
  installed), which installs version 5.2.3790 with Service Pack 1.
  Installed in QEMU for these rows, unattended (an answer file on a
  floppy image made for the installation and deleted at the end of
  its text mode; the product key the owner's, and in no file of this
  repository), on the machine of XP x64's image: `q35` with the PIIX3
  IDE controller of "Storage on `q35`" and the disk on it, `-cpu
  qemu64`, two processors, 2048 MB, `-vga std`, no network adapter,
  the two `-global` options of XP x64's base. **The HAL was left to
  Setup** (no F5): it chose "ACPI Multiprocessor x64-based PC", whose
  file is `hal.dll`, version 5.2.3790.1830 by its resource (XP x64
  SP2's is 5.2.3790.3959). After Setup the system was set to log on
  by itself, with the shutdown reason, the Manage Your Server page and
  the screen saver off; it was restarted twice from inside to see that
  it reaches its desktop with no dialog, then shut down by the power
  button. Its keyboard is US (`keys = qwerty`), XP x64's Dvorak.
- **Not activated.** The system runs in its 30-day grace period. So
  that the period never runs out, the base's `args` end with `-rtc
  base=2026-11-22T12:00:00`, which takes the place of the script's
  `-rtc base=localtime` (the emulator keeps the last value): every
  start has the same clock, just after the installation. The guest's
  clock was seen at 12:00 in a run.
- **Driver signing** is as on XP x64: Server 2003 x64 asks the same
  "Security Alert - Driver Installation" question and loads the
  unsigned driver once it is answered (`yes = y`); no test signing.
- **The rows.** `ws2003x64-hal` (two processors) and `ws2003x64-hal-1`
  (one), each with a `settle` start and its runs at its own count as
  XP x64's (the preparation's first start has two processors here,
  `prepcpus = 2`, the count the base was installed with; a count that
  falls is not the start of "XP x64 starts one processor of two",
  above), and the sixteen other rows of XP x64 under the same suffixes,
  with the same keys on this base (`images.ini`; the table of images
  above). XP x64 has no `-isa` row: the claimed ISA interrupt and the
  borrowed line of design record 05, section 3.2, are `msgping /isa`
  and `msgping /own` in the base row, here as there; the legs of that
  section made by hand outside the rig were not repeated.

**What was read** (2026-11-22, QEMU under TCG, one emulator build, the
samples and the test driver built from the sources of that day; QEMU
readings only). Each row with an expected file was run once to make
it (`--nocompare`, then `expect`) and twice compared with it; `-rebal`
and `-soak-long` once each, as XP x64's. The work of the Q3 readings
came into the tree after those runs: with it the library's amd64
configuration images, the samples, the guide's example and the
filter's programs are the same as before, byte for byte but for the
link's time stamps and debug identifiers, and the test driver's amd64
images are not, so each row with the test driver (`-irq`, `-life`,
`-gone`, `-glate`, `-dark`, `-quar`, `-qdev`, `-fmt`, and `-rebal`)
was run once more on the new builds, each with the same result.

| Rows | Result |
|---|---|
| `ws2003x64-hal` (2), `ws2003x64-hal-1` (1) | both compared runs `MATCH`. `msginfo`: "5.2 build 3790 Service Pack 1", `hal.dll` version 5.2.3790.1830 (srv03_sp1_rtm.050324-1447), the library's mode fake IRQ, `RESULT USABLE`. `msgping /own` `PASS` on 171h, IRQL 7, message data 0071h; `msgping /isa` `PASS` on IRQ 3 claimed, 1A2h, IRQL 10; `msgping` `FALLBACK PASS` (4); `msgping /nofallback` `FAIL` (1), as on every image. At the start that installed the driver, in the preparation, the line was 1B2h, IRQL 11, as in XP x64's first images |
| `-irq`, `-life`, `-s4`, `-fsm`, `-fmt`, `-fpw`, `-quar`, `-qdev`, `-soak`, `-soak-s4`, and `-1-q3` (Q3's roll-back and EOI legs with the emulator's trace of the local APIC; its row came with a later merge and was run on the builds after it) | both compared runs of each `MATCH`. Each expected file is XP x64's, line for line, but for its header: the same verdicts, vectors, IRQLs, counts and exit codes. Among them the hibernation of `-s4` and `-soak-s4` (in each of their six runs the system hibernated and resumed), the system power query the filter failed and the dialog that named the device (`-fpw`), and the quarantine rows |
| `-gone`, `-glate`, `-dark` | both compared runs of each `MATCH`. Each expected file is XP x64's but for one line: the filter's start reports the device's memory at `fe900000` where XP x64's has `fe800000` (behind the root port; the interrupt, 21, vector 1A1h, IRQL 10, is the same) |
| `-rebal` (once) | as on XP x64: every verdict line of the test driver `PASS`, and the device left with problem 12 after the start on a started device |
| `-soak-long` (once) | ten minutes, 1748 rounds of 10000 with the disk load: 17480000 sent and delivered, none lost, duplicated or late, every round `PASS`, the disk load's 485960 compares without an error, `RESULT PASS` |
| `-soak-s4k` | the expected file is XP x64's, line for line, and was matched twice, **but not every run matched**: of six runs, three kept the connection across the hibernation and passed (the run the file was made from, and two compared runs: 50936, 95530 and 18861 trials before the sleep), and three ended `RESULT INCOMPLETE` (3) with nothing lost: in one the sleep's round ran three runs of 100000 and its last run ended before the device left D0; in two the run in progress was ended at the device's power request ("ended early: the device left D0", "the round was cut") and so not kept. XP x64 passed three of three (design record 02, section 6.3). Why the keep mode is not kept in those two runs on this system is **not established**; it is a matter of the sample `msgsoak`, not of the library, whose every message was delivered |

The HAL Setup chose, and the system's own name for it, are in the
[HAL matrix](../msi-info/nt-hal-matrix.md). Nothing in these runs
differed from XP x64 in what the library did: the same vectors, the
same IRQLs, the same message address and data, the same claimed ISA
interrupt.

### Phase 14's runs on NT 3.5 and 3.51

Design record 11, section 10 (2026-11-22; QEMU readings). Each run is
one start of a fresh qcow2 overlay over an installed NT 3.5 or NT 3.51
disk (another project's, installed by its own Setup on "Standard PC",
kept outside the tree and used read-only as the backing file, its
SHA-256 compared before and after), `-machine pc -cpu pentium -m 64`,
one processor, QEMU's `edu` at 0:5.0, a FAT16 transfer disk
(`m4nqemu.fat_make`) on the primary slave, COM1 to a file. The
emulator's keys log on as the installed administrator (blank password)
and open a command prompt from Program Manager (File, Run), where a
batch on the transfer disk copies the images, runs `m4nload` on the
load probe's control image and on the driver (kept running), `msgping`
plain, `/own`, `/own /nofallback`, `/nofallback` and `/isa`, and
`m4nevt`, each block to COM1. NT 3.5x's command processor has no
command extensions, so the batch has no `call :label` or `set /a`; its
exit codes are read with a chain of `if errorlevel`, which NT 3.5 did not
set. The runs of 2026-11-22 before the owner's follow-up of that day were
made with a scratch copy of the runner; since then the runner is
`test/qemu/m4nnt3.py` and the batch `test/qemu/guest-nt3/M4N3RUN.BAT`
(owner, 2026-11-22: the NT 3.x runner brought into the tree), with a sixth
`msgping` step, `/own /nofallback /n:20000`. `m4nnt3.py run <system>
[<cell>]` (system `nt351`, `nt35` or `nt31`) takes the local file of
`m4nqemu.py` (`M4N_LOCAL`): `[local] qemu`, `work`, `out`, `port`, and the
installed disk under `[bases]` by the system's name. It compares nothing
with an expected file: it prints COM1 and keeps it, with the screens, in
the run's work directory, and its exit code says only whether the
batch's done marker came. On NT 3.1 it takes `msgping.exe` from
`out\samples\nt31` and the load probe's programs marked 3.10
(`m4nload31.exe`, `m4nevt31.exe`, `run.cmd nt4`). The images are the
tree's (`run.cmd nt4`, `src\samples\platform\nt-legacy\build.cmd`,
`src\samples\msgping\build.cmd x86`).

**The soak cells** (2026-11-22; the owner's decision to soak NT 3.x,
roadmap Phase 14's row; [design record 02](design/02-sample-drivers.md),
section 6.6): `m4nnt3.py run <system> msgsoak` and `... msgsoakl` start
the legacy driver as above and then, in place of the control image and
`msgping`, the `msgsoak` command lines of NT 4.0's cells of the same
names (`guest-nt4/MSGSOAK.TXT`, `MSGSOAKL.TXT`), which the host writes
into `M4NSOAK.BAT` with the same `if errorlevel` chain; the batch runs
them in `C:\m4n`, where the disk load writes its file. `msgsoak.exe` is
the build with `MSGSOAK_NT3` (`nt-legacy\build.cmd`: `out\samples\nt35`
for NT 3.5 and 3.51, linked as the x86 programs; `out\samples\nt31`,
marked 3.10 and linked as NT 3.1's `msgping.exe`): the x86 build imports
`setupapi.dll` and the waitable timer, which NT 3.x lacks, so that build
leaves out the cycle and the sleep and refuses `/cycle`, `/s3`, `/s4` and
`/keep`. `--timeout` defaults to 5400 s for a soak cell, and `--tag`
names the work directory so that runs of one cell go at once.

### NT 4.0's load probe (`test/qemu`, `m4nprobe.py`)

The first step of Phase 5 (owner, 2026-11-21: Phase 5 open; [design
record 01](design/01-fake-irq.md), section 7.2, the run plan; section
7.3, what the runs gave). Run on 2026-11-21 in QEMU 11.1.0 under TCG:
**QEMU readings**, an emulation only.

*The base.* An NT 4.0 Workstation installation with Service Pack 1
(build 1381), made by that system's own Setup from its install medium
on the emulator's `pc` machine (IDE disk, `-cpu pentium`, 64 MB, one
processor), by another project and outside this tree, which holds no
medium, key or disk. It is used only as the read-only backing file of
the variants' qcow2 images (its SHA-256 compared before and after each
variant is made). Its Setup chose **"MPS Uniprocessor PC"**: Setup's
log (`repair\setup.log`) records `hal.dll` copied from `halapic.dll`
and `ntoskrnl.exe` from `ntoskrnl.exe`, and the installed files are
byte for byte the medium's `I386\HALAPIC.DLL` and `I386\NTOSKRNL.EXE`
(version resource 4.00, original name `hal.dll` for every HAL of that
medium, so the log and the bytes are what tell them apart). `boot.ini`
has the default entry and the `[VGA mode]` one, `timeout=30`, and is
not changed by anything here.

*The two variants* (`test/qemu/nt4.ini`; `m4nprobe.py prep`), each the
base with files written into its FAT system partition by
`m4nfat.py` (written from the FAT specification; each file read back
and compared), then started once in place, logged on and shut down
from the Start menu, so that a run is never the account's first logon
(at the first logon, on a run's overlay, the Startup folder's batch
did not run) and the file system is left clean:

- `halapic`: the base as Setup made it, `M4N4AUTO.BAT` added to the
  Startup folder of All Users. One processor. **This is an
  installation whose Setup chose its HAL.**
- `halmps`: the same, and the medium's `I386\HALMPS.DLL` written over
  `system32\hal.dll` and `I386\NTKRNLMP.EXE` over
  `system32\ntoskrnl.exe`; two processors offered as two sockets
  (`-smp 2,sockets=2,cores=1,threads=1`), as on the 2000 and XP MPS
  rows. **This is a switched installation, not one whose Setup chose
  "MPS Multiprocessor PC"**: NT 4.0 chooses the HAL and kernel at
  Setup and has no start option that names other files, so the files
  themselves were replaced. With the HAL and kernel alone it did not
  start: `STOP: c0000249 {UP/MP Image Mismatch} The image ntdll.dll
  has been modified for use on a uniprocessor system, but you are
  running it on a multiprocessor machine.` (the banner above it: "2
  System Processors [64 MB Memory] MultiProcessor Kernel"). Compared
  with the medium, three installed images differ from it by Setup's
  uniprocessor change (lock prefixes, `F0h`, made `90h`, and their
  header's checksum): `ntdll.dll`, `kernel32.dll` and `win32k.sys`;
  with the medium's own copies of those three written over them (the
  first two expanded from `NTDLL.DLL` and `KERNEL32.DL_`, the third
  from `WIN32K.SY_`) the system starts, logs on, sees both processors
  (`NUMBER_OF_PROCESSORS` 2) and shuts down. What else a Setup that
  chose "MPS Multiprocessor PC" would have done differently (in the
  registry, or in a file no start reads) is not known; a fresh
  installation on that HAL was thought to need a product key and was
  not made then; one was made on 2026-11-22, and its Setup asked for no
  key (below, "The installation whose Setup chose `halmps.dll`")
  ([roadmap](roadmap.md), Phase 5).

*A run* (`m4nprobe.py run <variant> <cell>`) is one start of a fresh
qcow2 overlay of the variant, so a failed image leaves nothing for the
next: the transfer disk (`m4nqemu.fat_make`'s, with
`guest-nt4/M4N4RUN.BAT`, `M4NOUT.BAT`, `m4nload.exe`, `m4nevt.exe` and
the cell's image) on the second IDE position, COM1 to a file. The
script logs on (Ctrl+Alt+Del, Enter: the account's name is kept and
its password is blank); `M4N4AUTO.BAT` calls the batch, which copies
the image to `System32\drivers`, writes `NUMBER_OF_PROCESSORS`, runs
`m4nload <name> System32\drivers\<name>.sys` and then `m4nevt`, the
System log's records since the event log service started
(`test/build/m4nevt.c`), each as a command block between the launch's
markers, read and compared as `m4nqemu.py` reads and compares. When
the batch stands still for 90 seconds the script saves the screen and
sends Enter, for a message box of the system's own (a driver whose
import is not found stops the start until its box is answered), and
the number of such answers is one more block. The batch is written for
NT 4.0's command processor (no `%RANDOM%`, `%TIME%`, `%CMDCMDLINE%`
or `%ERRORLEVEL%`; an exit code is read with `if errorlevel`). No
debugger is attached, so the probes' own debug lines are not read.
Each cell was run twice: the first run made the expected file
(`expected/nt4-<variant>-<cell>.txt`) and the second was compared with
it. The guest images are the C images of `test\build\run.cmd nt4`.
A later run of `halmps`'s `m4nprb` differed from its file by one
record: `m4nevt` printed, between the event log's start and the 7000,
the System log's "Application Popup" record (event 26) of the system's
box, with the box's title and text as its strings; the system writes it
before `m4nevt` reads the log at some starts and not at others. So
`expect` writes such a record between `{{?` and `}}`, a run of lines
the comparison takes whole or not at all (`m4nqemu.py`; `selftest.py`
checks it), and that cell's file was written again from the run that
had it (2026-11-21); the files of the other cells that fail with error
127 were made from runs without it and do not leave it open.

*The binding probe* (2026-11-21; [design record
01](design/01-fake-irq.md), section 7.4, which has what the runs gave).
On NT 4.0 it is the cell `m4nbind` of both variants, one of the cells
`nt4.ini` lists under `read`: for those `m4nprobe.py` writes
`LOADARG=read` into `M4NOUT.BAT` (`none` for the others), and the batch
runs `m4nload <name> System32\drivers\<name>.sys read`, which reads the
probe's device between its open and its stop and prints what it
returns; the expected file leaves open only the number of waits after
which the thread was found on its processor. On 2000 and XP it is the
rows `xp-halmacpi-bind`, `xp-halmps-inst-bind`, `w2k-halmacpi-bind`
and `w2k-halmps-inst-bind` of `images.ini` (two processors, each on
the prepared image of its row), whose list `guest/M4NBIND.TXT` runs
`guest/M4NBIND.BAT` for `m4nbind.sys` and then for `m4nbinq.sys`: the
image copied to `System32\drivers`, the processor count, then `m4nload
... read`. Those rows stage the three files from `out\configs\nt4\`
(`stage = out:configs/nt4/<file>`: a three-part `out:` path names a
directory of the build output whatever the architecture), so `run.cmd
nt4` comes first. Each was run twice, the first run making the
expected file and the second matching it.

*The legacy build's thread legs on 2000 and XP* (2026-11-22; design
record 01, section 7.5, which has what they gave). The rows
`xp-halmacpi-legacy`, `xp-halmps-inst-legacy`, `w2k-halmacpi-legacy` and
`w2k-halmps-inst-legacy` of `images.ini`, each on the prepared image of
its row, with one and with two processors: the test driver built as the
library's legacy build with its thread legs (`msgtestl.sys` of
`src\samples\msgtest\build.cmd`, the claim's legs compiled out),
staged as `msgtest.sys` with its INF, the command list
`guest/M4NHIGH.TXT`, the debug console at `E9h`. Each was run three
times, the first making the expected file and the two after it
matching it.

*The legacy build's own cells* (2026-11-22; [design record
01](design/01-fake-irq.md), sections 7.5 and 7.7). `m4nprb` is the
probe of the legacy build as it is, which binds its thread with
`ZwSetInformationThread` (`run.cmd nt4` builds it from the NT 4.0 DDK
alone), and `m4nprbk` the same from the Windows 2000 DDK alone. Until
2026-11-22 that image was the cell `m4nprbn`, and `m4nprb`, `m4nprbk`
and the reduced probes `m4nprb0`, `m4nprbs` and `m4nprba` were built
with the earlier method, as section 7.3 ran them; the reduced probes
and their cells are gone with it, and what they showed stays in that
section as it was read. `m4nnams` and `m4nnamq` are the name probes,
whose cells on `halapic.dll` keep that finding readable: each is
expected not to start (error 127 and the service controller's event
7000). `msgsmpl` is the samples'
legacy driver (`src\samples\platform\nt-legacy\build.cmd`, the one
source `src\samples\platform\msgsmpl.c` with `MSGSMPL_LEGACY_NT`, into
`out\samples\nt4\`), a cell listed under `keep`: `m4nprobe.py`
gives such a cell's guest QEMU's `edu` at 0:5.0 and puts the x86
build's `msgping.exe` on the transfer disk, and the batch runs `m4nload
msgsmpl ... keep` (started and left running), `msgping` and `msgping
/own`, then `m4nevt`; `expect` leaves `msgping`'s latency line open as
`m4nqemu.py` does. `msgsmplh` is the same cell with the driver's test
build whose connect takes the highest processor of the line (design
record 01, section 7.8).

*The cells read again for the three choices* (2026-11-22; design record
01, section 7.5, "The three choices, re-read", which has the results):
`m4nprb` and `m4nprbk` on `halapic`, `halmps` and `halmps-setup`, their
expected files made from one run each and matched by two; `m4nctl`,
`m4nbind`, `msgsmpl` (on `halapic`, `halapic-q35`, `halpc`, `halmps`,
`halmps-setup` and `halmps-setup-q35`) and `msgsmplh` (on `halmps` and
`halmps-setup`) matched twice against their existing files; `m4nnams`
and `m4nnamq` on `halapic`, made and matched twice. Every cell passed.
Three runs on the two-processor variants stopped before the batch and
were repeated as failures of the run ("A STOP at the logon on two
processors", below).

*The variants of section 7.8* (2026-11-22): a variant may name its own
`machine` and `cpu`. On a `q35` machine `m4nprobe.py` puts both disks on
an added `piix3-ide` at 0:30.0, as `m4nqemu.py` does for 2000 and XP
(above, "Virtual machines"): `halapic-q35` and `halmps-setup-q35`.
`halpc` is a switched installation, the medium's `HAL.DLL` (expanded
from `HAL.DL_` with the host's `expand.exe`, into the local file's
`nt4media`) over the `halapic.dll` base's `hal.dll`. `halmps-setup-1`
(one processor), `halmps-setup-p3` (`-cpu pentium3`) and `halmps-sp6a`
(the base `nt4sp6`: the `nt4mps` installation with Service Pack 6a
applied in the guest, kept outside the tree as a read-only raw disk)
are the look at the two-processor STOP.

*The installation whose Setup chose `halmps.dll`* (2026-11-22; design
record 01, section 7.6): the base `nt4mps` of `nt4.ini`, NT 4.0
Workstation SP1 installed by its own Setup on the `pc` machine with two
processors offered as two sockets, its variant `halmps-setup` with no
file switched. The disk is kept outside the tree, read-only, used only
as the backing file of the variant's qcow2 image; no key, medium or
answer file is in the tree, and none was needed (Setup asked for no
product key).

*A STOP at the logon on two processors* (design record 01, section
7.6, which has the count): on 2026-11-22 some starts of the
two-processor variants stopped before the batch began with `STOP
0x0000000A (0, 2, 0, 80116EBE) IRQL_NOT_LESS_OR_EQUAL` in
`ntoskrnl.exe`, `Fastfat.sys` on the stack, the cell's image not
loaded. The cause was found in Phase 8 (2026-11-22; design record 01,
section 7.9): a race in NT 4.0's multiprocessor kernel between two
threads mapping and unmapping an image header
(`MiMapImageHeaderInHyperSpace` waits on an object it reads after
releasing the lock that guards it, and finds it NULL), present in
Service Pack 6a's kernel too, which the emulator makes likely;
`Fastfat.sys`'s addresses on the screen are stale values in the trap
frame. No emulator setting that keeps two processors avoids it. Such a
run is a failure of the run (exit code 2, "no clean run"), repeated,
never a result of the cell.
`[local] accel` (the emulator's `-accel`, by default `tcg` and with
more than one processor `tcg,thread=multi`) exists for trying another
accelerator on such a guest; the readings are of the default.

*Local file* (`M4N_LOCAL`, as for `m4nqemu.py`): `[bases] nt4 =` the
base's raw disk (and `nt4mps =` the second base's), and `[local] nt4media =` a directory holding
`HALMPS.DLL`, `NTKRNLMP.EXE`, `NTDLL.DLL`, `KERNEL32.DLL` and
`WIN32K.SYS` copied or expanded from the medium's `I386` folder
(nothing run from the medium).

### Real hardware (required before calling a platform supported)

**Since 2026-11-22** (owner: "no need for real hardware tests"): Phase 9 is dropped; the first release does not wait for board readings, and its platforms are stated as read on QEMU. The plan below stays as written, for a later phase if the owner reopens it.

- One Core 2 / early Core i era board with a legacy BIOS (no UEFI CSM
  surprises) and a PCIe x1 slot.
- An Intel 82574L NIC (e.g. EXPI9301CT) as the `e1000e` back-end.
- Boots every row of the [HAL matrix](../msi-info/nt-hal-matrix.md) that
  the board can run: 2000 SP4 and XP SP3 on each of their six HALs (the MPS
  HALs only if the board's BIOS publishes an MP table); and, only if
  Phase 5 kept it, NT 4.0 on `halapic`/`halmps` and `hal.dll`. Every row gets a board result or an explicit OS/HAL-specific reason
  in `RESULTS.md` (no MP table, OS will not boot the chipset, ...); none is
  silently skipped. Vista and 7 after the first release.
- Results go into `docs/RESULTS.md` as a platform x sample matrix with the
  measured latency numbers.

## Test matrix

`docs/RESULTS.md` (a skeleton written ahead of roadmap Phase 8 with the
owner's permission, 2026-11-21), filled in Phase 8 (from 2026-11-22) with one row per OS and HAL
of the [HAL matrix](../msi-info/nt-hal-matrix.md) in scope (2000, XP,
XP x64 and Server 2003 x64; NT 4.0 for Phase 5's attempt), a QEMU
column and a board column, against the definition of "works" in
[design record 02](design/02-sample-drivers.md). With Phase 9 dropped
the board column holds the readings on real machines already made and
"not read" elsewhere; Phase 12 adds the Vista and later rows, and the
legacy-against-WDM build comparison per OS.

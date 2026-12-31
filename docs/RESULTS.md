# Results

The platform x sample matrix of roadmap Phase 8: for every row of the
[HAL matrix](msi-info/nt-hal-matrix.md) in the range, what `msginfo`,
`msgping` and `msgsoak` gave, with the measured latencies, in QEMU.
**The platforms are stated as read in QEMU.** Roadmap Phase 9, the
readings on a real board, is dropped (the roadmap's Phase 9 row), and
the first release does not wait for board readings: the board column
records the readings on real machines already made and says "not read:
Phase 9 dropped" everywhere else. What a row must show to pass is
[design record 02](contributing/design/02-sample-drivers.md), section 4,
"Definition of works"; `msgsoak`'s own criterion is section 2.3 of that
record, as section 6 builds it.

**Status (2026-11-22; roadmap Phase 8 is closed, owner, 2026-11-22): the cells are filled from Phase 8's
final run, two of them from readings made after it on the owner's
decision (design record 02, section 6.5); no board result exists.** The table was written ahead of Phase 8
with `msgsoak`, with the owner's permission (owner, 2026-11-21). The
Phase 8 matrix records **QEMU readings** of 2026-11-22 (QEMU 11.1.2 under TCG
for 2000, XP, XP x64 and Server 2003 x64; QEMU 11.1.0 for NT 4.0), an emulation only,
made on a host running other guests at the same time. The runs of earlier phases are not
carried into it: what `msginfo` and `msgping` gave in Phases 3 and 4 is
in the [HAL matrix](msi-info/nt-hal-matrix.md), "What was run", and the
first readings of `msgsoak` are in design record 02, section 6.1. How
the rows were run, with what each gave, is design record 02, section
6.4; the rows themselves are in [build and
test](contributing/build-and-test.md), "Phase 8's rows".

## How a cell is filled

- A cell names the result, the exit code, the date and where the run is
  recorded (an expected file of `test/qemu/expected`, or the record's
  section). It says "QEMU" or "board"; a QEMU reading is never written
  into a board column.
- `pass` only where the sample's own criterion held. A qualified run
  (`RESULT QUALIFIED`, exit code 5), an incomplete soak (`RESULT
  INCOMPLETE`, exit code 3), a fallback pass on an APIC-mode row and a
  run made on a switched image in place of an installed one are written
  as what they are, never as `pass`.
- A clean-refusal row (a PIC-mode HAL) passes on the refusal: `msginfo`
  reports mode none, `msgping` is refused with `HAL_UNSUPPORTED` and
  completes over its INTx fallback, and `msgsoak` is "not applicable"
  (exit code 6).
- The latencies are those `msgping` prints (min / avg / max in
  microseconds), and under TCG they say little about a real machine; no
  ceiling is set (record 02, section 2.2), and with Phase 9 dropped no
  board figures are planned.

## Version 1.1.2

**2026-12-31, QEMU.** The rows of the first table ran with two states of
the header before the final one. What came after them is the look at the
resource map before an ISA claim, which only NT 3.1 to 4.0 make. On x64
the final header gives the same drivers, all 34 of them but for time
stamps, so those rows stand for it. The rows under
[The System log](#the-system-log-in-112) and the MSI4NT Monitor rows ran
with the final header but for the wording of its counters, which was
changed for C++20 afterwards; the drivers made from it are the same (see
"C++20" below). Every row ended with exit code 0 unless a line
below says otherwise: it matched its expected file, or, where
none exists, every command gave the result named here. "Soak" is
`msgsoak`: every interrupt sent was delivered, none lost, twice or late.

| System | HAL, processors | What ran | Result |
|---|---|---|---|
| NT 3.1, 3.5, 3.51 | Standard PC, 1 | `msgping` over ISA IRQ 3 and the own line, 20,000 on the own line; soak of 80,000 | `PASS`, each command |
| NT 4.0 SP1 | `halapic.dll`, 1 | `msgping`; soak | matches |
| NT 4.0 SP1 | `halmps.dll` (its own Setup), 2 | `msgping`; soak | matches (new expected file) |
| NT 4.0 SP1 | Standard PC (its own Setup), 1 | `msgping` over ISA IRQ 3 and the own line | `PASS`, each command |
| NT 4.0 SP1 | `halmps.dll` (switched), 2; `halapic.dll` and `halmps.dll` on `q35`, 1 and 2; `hal.dll` (switched), 1 | `msgping` | matches (new expected files) |
| Windows 2000 SP4 | `halmps.dll`, 1 and 2 | `msginfo`, `msgping`; ISA claim | matches |
| Windows 2000 SP4 | `halmps.dll`, 2 | the guide's example driver with the xHCI controller | works |
| XP SP3 | `halmacpi.dll`, 1 and 2 | `msginfo`, `msgping` | matches |
| XP SP3 | `halmacpi.dll`, 2 | the test driver's lifecycle; hibernation; the device gone; the device silent; soak | matches |
| XP SP3 | `halmacpi.dll`, 2 | the guide's example driver, on `edu` and on the xHCI controller | works |
| XP SP3 | `halaacpi.dll` and `halacpi.dll` (switched), 1 | `msginfo`, `msgping` | matches |
| XP SP3 | `halmps.dll` (switched), 1 and 2 | `msginfo`, `msgping`; ISA claim; the second processor | matches |
| XP SP3 | `halapic.dll` (switched), 1 | `msginfo`, `msgping`; ISA claim | matches (see below) |
| XP SP3, 2000 SP4, XP x64 SP2 | `halmacpi.dll`, 1; `halmps.dll`, 1; ACPI x64, 2 | MSI4NT Monitor and its demo driver on the xHCI controller | the interrupts arrive; the README's pictures |
| XP x64 SP2 | ACPI x64, 2 | `msginfo`, `msgping`; lifecycle; hibernation; the device gone; soak | matches |
| Server 2003 x64 SP1 | ACPI x64, 2 | `msginfo`, `msgping`; hibernation | matches |

- On 2000 with `halmps.dll` the PC has no free ISA line. Plain `msgping`
  and `/isa` then end with `FALLBACK PASS`, and `/nofallback`, which
  forbids the fallback, with `RESULT FAIL`. The expected files say so; the
  own line passes.
- **New expected files:** those of NT 4.0's `msgsmpl` and `msgsmplh` cells
  were made before `msgping` used a free ISA line by itself, which it has
  done since 1.0.0. Each was made from one run and matched by a second.
  1.1.1's image gives the same lines (read on `halmps.dll` with two
  processors).
- **XP on `halapic.dll`**: some runs lose the
  first heading of the result file, with 1.1.1 as with 1.1.2: Windows takes
  the small result disk away for less than a second while it still finds
  its devices, and the test script's first write fails. Of three runs each
  with a script that writes down the reason, 1.1.1 had one such run and
  1.1.2 none; its three match the expected file. Two runs of an earlier
  state of 1.1.2 had it as well. The script now tries each write again
  until the disk answers.
- **`msginfo` on XP:** 1.1.1's image did not match the expected file,
  because its driver did not stop (error 1052). The file was right; the
  image is corrected.
- **Not covered by a row:** a device at an address the kernel cannot map.
  The host tests show the refusal, and a probe on XP, XP x64 and Server
  2003 x64 shows that these kernels do drop address bits and say so when
  asked
  ([record 04](contributing/design/04-msi-programming.md)).
- **Not run again for 1.1.2:** the rows on systems whose own Setup chose
  another HAL (`-inst`), the `q35` rows of 2000 and XP, the switched
  HALs of 2000, and the long soaks. No row was run on Windows 7 or later.

**C++20 (2026-12-31).** C++20 deprecates `++` on a
volatile, and GCC warned at 14 lines of the header. There the header now
counts in a function of its own; C, older C++ and the other compilers get
the same `++` as before. `check-compilers.py` compiles the header in every
configuration, the README's example, the guide's driver and the sample
driver as C89, C99, C11, C17, C++11, C++17, C++20 and C++23 with
`-Wall -Wextra -Werror` (the examples also with `-Wno-unused-function`;
MinGW-w64: x86, x86 with `-mrtd`, x64): no warning. Every
configuration's driver image, before and after, is the same but for time
stamps with Visual C++ 6.0, Open Watcom, MinGW-w64 and WDK
7.1 x64; with WDK 7.1 x86 the objects were compared. Three sample drivers
differ: Visual C++'s WDM sample in line numbers and its path, and Open
Watcom's two, which no longer read back counters they have just set to
zero, before the interrupt is connected. The Monitor's driver, `msginfo`'s
and `msgtest`'s are built with Microsoft's compilers only and are not in
this check.

These three sample drivers, built with the final header, passed in QEMU:

| System | HAL, processors | Driver built with | Result |
|---|---|---|---|
| NT 3.1 | Standard PC, 1 | Open Watcom | six forms of `msgping`: `PASS` |
| NT 4.0 SP1 | Standard PC (its own Setup), 1 | Open Watcom | `msgping`, `/own`: `PASS` |
| XP SP3 | `halmacpi.dll`, 1 | Open Watcom | matches |
| XP SP3 | `halmacpi.dll`, 1 | Visual C++ 6.0 | matches |

### The System log in 1.1.2

**2026-12-31, QEMU.** With a free ISA interrupt a claim
no longer leaves an error (event 24, source `msgsmpl`) in the System log.
"Entries" counts these errors after all the row's commands; Windows'
own errors are left out. Every claim and every verdict is the same with
both headers.

| System | HAL | What ran | IRQ claimed | Entries, 1.1.2 | Entries, 1.1.1 |
|---|---|---|---|---|---|
| NT 3.1 | Standard PC | `msgping`, six forms | 3 | 0 | 6 |
| NT 3.5 | Standard PC | the same | 3 | 0 | 6 |
| NT 3.51 | Standard PC | the same | 3 | 0 | 6 |
| NT 4.0 SP1 | Standard PC (its own Setup) | `msgping`, `/own` | 3 | 0 | 1 |
| NT 4.0 SP1 | Standard PC (`hal.dll`, switched) | the same | 3 | 0 | 1 |
| NT 4.0 SP1 | `halapic.dll`; `halmps.dll`, two processors | the same | 7 | 0 | 0 |
| NT 3.1, NT 3.51 | Standard PC | two devices in one driver | 6, and 3 beside it | 0 | 4 |
| NT 4.0 SP1 | Standard PC (its own Setup) | the same | 6, and 3 beside it | 0 | 1 |
| NT 3.1, 3.5, 3.51 | Standard PC | `/irq:6,4`, both held | none: `FALLBACK PASS` | 4 | not run |
| NT 4.0 SP1 | Standard PC (its own Setup) | the same | none: `FALLBACK PASS` | 3 | 5 |
| NT 4.0 SP1 | `halapic.dll`; `halmps.dll`, two processors | the same | none: `FALLBACK PASS` | 3 | not run |

- **All held:** when every IRQ of the request is held, the library asks
  Windows for each after all, so the errors appear as with 1.1.1. The
  driver then uses its normal interrupt line.
- **Two devices** were run with a test build of the classic sample, which
  is not in the tree: it connects the second device, sends 1,000
  interrupts and disconnects it while the first one's claim is held. IRQ 6 is
  free in these rows because the guest has no floppy drive.
- **Not covered by a row:** a claim through a WDM layer that answers
  `IoReportResourceForDetection` on NT 3.1 to 4.0. The host tests show
  that the look at the resource map is then made too.

## Automatic ISA claim and `msgping` route overrides

**2026-11-28, QEMU**, using `edu`. Each `PASS` and `FALLBACK PASS` below
sent 1,000 interrupts and delivered 1,000, with zero lost, duplicate or
late. The classic driver makes its automatic claim inside `MsgIrqConnect`.
In the WDM sample, including under WDMHOST, a worker makes the claim
when the own-line attempt is unavailable or refused, then connect uses it.
All successful ISA rows reported `disconnect OK, release OK`.
See [record 05, section 2.4](contributing/design/05-extra-interrupt.md#24-lifetime)
and [build and test](contributing/build-and-test.md#automatic-isa-claim).

| System | HAL | Driver | Plain `msgping` | `msgping /own` |
|---|---|---|---|---|
| NT 3.1 | Standard PC | classic | ISA IRQ 3, `PASS` | own line, `PASS` |
| NT 3.5 | Standard PC | classic | ISA IRQ 3, `PASS` (read for 1.1.2) | own line, `PASS` |
| NT 3.51 | Standard PC | classic | ISA IRQ 3, `PASS` | own line, `PASS` |
| NT 4.0 SP1 | `halapic.dll` | classic | ISA IRQ 7, `PASS` | own line, `PASS` |
| NT 4.0 SP1 | Standard PC | classic | ISA IRQ 3, `PASS` (read for 1.1.2) | own line, `PASS` |
| NT 4.0 SP1 | `halmps.dll`, two processors | classic | ISA IRQ 7, `PASS` (read for 1.1.2) | own line, `PASS` |
| NT 3.1 | Standard PC, one processor | WDMHOST | ISA IRQ 3, `PASS` | own line, `PASS` |
| NT 3.51 | Standard PC | WDMHOST | ISA IRQ 3, `PASS` | own line, `PASS` |
| NT 4.0 SP1 | `halmps.dll`, two processors | WDMHOST | ISA IRQ 7, `PASS` | own line, `PASS` |
| Windows 2000 SP4 | `halaacpi.dll` | WDM x86 | ISA IRQ 3, `PASS` (0) | own line, `PASS` (0) |
| Windows XP SP3 | `halmacpi.dll`, one processor | WDM x86 | ISA IRQ 3, `PASS` (0) | own line, `PASS` (0) |
| Windows XP x64 SP2 | ACPI x64, two processors | WDM amd64 | ISA IRQ 3, `PASS` (0) | own line, `PASS` (0) |
| Windows Server 2003 x64 SP1 | ACPI x64, two processors | WDM amd64 | ISA IRQ 3, `PASS` (0) | own line, `PASS` (0) |

The classic and WDMHOST NT rows give the program's printed verdict.
The screenshot run on XP SP3 `halmacpi.dll` repeated the own-line
pass with two processors.

| Check | QEMU reading |
|---|---|
| Classic `M4NRCLM`, NT 3.1 Standard PC | two passes (0), ISA IRQ 3 and `release OK` both times in the same boot |
| Classic `M4NRCLM`, NT 3.51 Standard PC | two passes (0), ISA IRQ 3 and `release OK` both times in the same boot |
| Classic `M4NRCLM`, NT 4.0 SP1 `halapic.dll` | two passes (0), ISA IRQ 7 and `release OK` both times in the same boot |
| `/own /noisa`, XP SP3 and XP x64 SP2 | own line, `PASS` (0) on both |
| `/noisa`, XP SP3 and XP x64 SP2 | `NO_VECTORS`, then client INTx, `FALLBACK PASS` (4) on both |
| `/isa`, XP SP3 and XP x64 SP2 | ISA IRQ 3, `PASS` (0) on both |
| `/irq:11,3`, XP SP3 and XP x64 SP2 | ISA IRQ 3, `PASS` (0) on both. Separate probes reproduced `NO_VECTORS` for IRQ 11 alone (1) and passed with IRQ 3 alone (0) |
| Windows 98 SE, stock | edu started, problem 0. Mode `none`, connect `UNSUPPORTED`, INTx `FALLBACK PASS` (4) |
| Windows ME, stock | edu started, problem 0. Mode `none`, connect `UNSUPPORTED`, INTx `FALLBACK PASS` (4) |

On 2026-11-28 in QEMU, `msgtest` passed all nine `IsaAuto` checks on
XP SP3 x86 (`xp-halmacpi`, one CPU, MSI4HLPR running) and on XP x64 SP2
(ACPI x64, one CPU). Both used ISA IRQ 3 and printed
`MT: RESULT PASS fails 0`. The x86 run used the hosted test driver.

- `isa-auto-invalid-location`
- `isa-auto-connect`
- `isa-auto-disconnect-releases`
- `isa-auto-config-refused-before-claim`
- `isa-auto-failed-connect-releases`
- `isa-auto-reclaim-same-irq`
- `isa-auto-reuses-explicit-claim`
- `isa-auto-explicit-claim-retained`
- `isa-auto-explicit-release`

The classic NT 3.5 ISA route was read for [1.1.2](#version-112).

### 9x-compatible sample regression on NT

For the 9x build fix, `/driver:wdm` set
`IMAGE_DLLCHARACTERISTICS_WDM_DRIVER` (`0x2000`) in the PE optional
header's `DllCharacteristics` field. `/subsystem:native,1.10` kept the
subsystem Native (`1`) and changed its version from 5.00 to 1.10.
`/osversion:5.00` changed the
separate PE operating system version from 4.00 to 5.00. The 9x INF
selects NTKERN as the loader and names `msgsmpl.sys` as its driver.
The guest runs exercised the combined fix.

On 2026-11-28 in QEMU, the six runs in the table below used the
resulting x86 `msgsmpl.sys`. Its SHA-256 was
`454771593408E1553B95684DEF97ADC12A412DBEFE523FAB052490B0EAB61AB6`.
The 2000 and XP runs used MSI4HLPR.SYS. Each run sent and delivered
1,000 interrupts, with zero lost, duplicate or late, and printed
`RESULT PASS`.

| Guest | Plain `msgping` | `msgping /own` |
|---|---|---|
| Windows 2000 SP4, `halaacpi.dll`, one processor | ISA IRQ 3 | |
| Windows XP SP3, `halmacpi.dll`, one processor | ISA IRQ 3 | own line |
| NT 3.51 Standard PC under WDMHOST | ISA IRQ 3 | |
| NT 4.0 SP1, `halmps.dll`, two processors, under WDMHOST | ISA IRQ 7 | own line |

The own-line passes on 2000 and NT 3.51 in the earlier route table
predate the link change.

The NT 3.1 Standard PC runs used the rebuilt 9x-compatible x86
`msgsmpl.sys`, a console-subsystem 3.10 `msgping.exe` and WDMHOST on one
Pentium CPU. WDMHOST started the sample and supplied the routine-lookup
endpoint.
The separate MSI4HLPR image returned `STATUS_OBJECT_NAME_COLLISION`
at driver entry because WDMHOST already owned that endpoint. Plain
`msgping` used ISA IRQ 3 and reported `disconnect OK, release OK`.
`msgping /own` used the isolated edu device's own line. Each run
delivered 1,000 of 1,000 MSI messages, with zero lost, duplicate or
late, and printed `RESULT PASS`.
[Sample fixes](contributing/design/02-sample-drivers.md#8-nt-31-under-wdmhost)

### Windows 98 SE and ME INTx fallback

The PE subsystem version 1.10 is linker metadata. The sample's INTx
path runs on the WDM 1.00 that stock 98 SE provides. On 2026-11-28,
both guests installed the default x86 WDM sample from
`msp9x.inf` through Add New Hardware. The live edu instance reported
`DN_STARTED` with problem 0 on both the install and verification boots.
On each stock guest, `msgping` reported mode `none`, connect
`UNSUPPORTED` and route `INTx fallback`. Each run delivered 1,000 of
1,000 interrupts with zero lost, duplicate or late and printed
`RESULT FALLBACK PASS` (4). The ISA claim was uncalled and the sample
read back MSI Enable clear. The 98 SE run reported no latency measurement.

With an earlier sample build, Windows 98 SE displayed fatal exception
`0E 0028:C00312EB` on the bind boot before the batch ran. Earlier
install attempts also cancelled the wizard and lost the live edu node.
Both guests stalled on the requested restart after the bind, so
verification used cold boots from new overlays backed by the installed
disks. Both verification batches completed before the guests stalled on
the final restart. Coverage of 9x stop, removal, power transitions and
unload remains open. [Sample lifecycle](contributing/design/02-sample-drivers.md#51-the-drivers-lifecycle)

### Regressions after the NT 3.1 sample fixes

On 2026-11-28 in QEMU, the rebuilt samples delivered 1,000 of 1,000
interrupts with zero lost, duplicate or late in each run below. Every
ISA run reported `disconnect OK, release OK`.

| Sample | Guest | Command | Route | Verdict |
|---|---|---|---|---|
| WDM x86 | Windows 2000 SP4, `halaacpi.dll` | `msgping` | ISA IRQ 3 | `RESULT PASS` |
| WDM x86 | Windows XP SP3, `halmacpi.dll` | `msgping` | ISA IRQ 3 | `RESULT PASS` |
| WDM amd64 | Windows XP x64 SP2, two processors | `msgping` | ISA IRQ 3 | `RESULT PASS` |
| WDM amd64 | Windows Server 2003 x64 SP1, two processors | `msgping` | ISA IRQ 3 | `RESULT PASS` |
| Classic | NT 3.1 Standard PC | `msgping` | ISA IRQ 3 | `RESULT PASS` |
| Classic | NT 3.51 Standard PC | `msgping` | ISA IRQ 3 | `RESULT PASS` |
| Classic | NT 4.0 SP1, `halapic.dll` | `msgping` | ISA IRQ 7 | `RESULT PASS` |
| WDMHOST | NT 4.0 SP1, `halmps.dll`, two processors | `msgping` | ISA IRQ 7 | `RESULT PASS` |
| WDMHOST | NT 3.51 Standard PC | `msgping` | ISA IRQ 3 | `RESULT PASS` |
| WDM x86 | Windows XP SP3, `halmacpi.dll` | `msgping /own` | own line | `RESULT PASS` |
| WDM x86 | Windows 98 SE, stock | `msgping` | INTx fallback | `RESULT FALLBACK PASS` (4) |
| WDM x86 | Windows ME, stock | `msgping` | INTx fallback | `RESULT FALLBACK PASS` (4) |

The 98 SE and ME bind boots stalled on restart. Cold verification
booted both installed overlays and found the NTKERN binding persisted
and the edu device started with problem 0. Both guests again reported
mode `none` and connect `UNSUPPORTED`. The verification batches
completed before the guests stalled on the final restart.

## The matrix

The `msgsoak` legs are those of record 02, section 2.3: a long run with
its counts checked (no lost and no duplicated interrupt), the cycles
(connect and disconnect, the device's removal and start), the
coexistence load, a resume from standby (S3) and from hibernation (S4),
each sleep in two modes, the round's connection ended at the device's
power request and kept across the sleep and re-armed (record 02,
sections 6 and 6.2), the cell naming both, two drivers with their own copies of the library side by side, and two
processors (roadmap Q2) where the HAL has them.

| System | HAL | Kind | `msginfo` | `msgping` (latency) | `msgsoak`: long run | cycles | load | S3 | S4 | two drivers | two processors (Q2) | QEMU | board |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 2000 SP4 | `halmacpi.dll` | APIC mode | fake IRQ, `USABLE` (0); 1 and 2 [a] | `PASS` (0): 1 processor 7.8 / 13.3 / 135.7 us, 2 processors 16.2 / 39.3 / 234.6 us [a] | pass (0), 2 processors [i] | pass (0), 1 and 2 [b] | pass (0), 1 and 2 [b] | not asked [g] | pass (0), drop and keep, 1 and 2 [c] | pass (0), the second driver on a claimed ISA interrupt (`pc`) [b] | pass [h] | green | not read: Phase 9 dropped |
| 2000 SP4 | `halaacpi.dll` | APIC mode | fake IRQ, `USABLE` (0) [a] | `/own`: `FALLBACK PASS` (4), the line held by the unconnected adapter's driver; `/isa`: `PASS` (0), 35.4 / 56.9 / 604.6 us [a] | pass (0), on `/isa` [d] | pass (0), on `/isa` [d] | pass (0), on `/isa` [d] | not asked [g] | pass (0), drop and keep, on `/isa` [d] | not run: the own line is held and the machine has one free ISA interrupt [d] | - | green on `/isa`; `/own` as Phase 4 recorded it [d] | not read: Phase 9 dropped |
| 2000 SP4 | `halmps.dll` | APIC mode, no ACPI | fake IRQ, `USABLE` (0); 1 and 2 [a] | `PASS` (0): 1 processor 8.2 / 11.3 / 86.8 us, 2 processors 20.1 / 35.6 / 277.2 us [a] | pass (0), 2 processors [i] | pass (0), 1 and 2 [b] | pass (0), 1 and 2 [b] | - | pass (0), drop and keep, 1 and 2, after the system's stand-still [e] | pass (0) [b] | pass [h] | green | not read: Phase 9 dropped |
| 2000 SP4 | `halapic.dll` | APIC mode, no ACPI | fake IRQ, `USABLE` (0) [a] | `PASS` (0), 9.3 / 16.9 / 199.4 us [a] | pass (0) [i] | pass (0) [b] | pass (0) [b] | - | pass (0), drop and keep, after the system's stand-still [e] | pass (0), the adapter moved behind a PCI bridge, not the installation's machine [n] | - | green; the two-driver leg not on the installation's machine [n] | not read: Phase 9 dropped |
| 2000 SP4 | `halacpi.dll` | PIC mode | mode none, `NONE` [a] | refused (`HAL_UNSUPPORTED`), the INTx fallback `FALLBACK PASS` (4), 1.6 / 2.0 / 202.1 us [a] | not applicable (6) [f] | - | - | - | - | - | - | green (the refusal) | not read: Phase 9 dropped |
| 2000 SP4 | `hal.dll` | PIC mode | mode none, `NONE` [a] | refused, `FALLBACK PASS` (4), 1.5 / 2.2 / 276.1 us [a] | not applicable (6) [f] | - | - | - | - | - | - | green (the refusal) | not read: Phase 9 dropped |
| XP SP3 | `halmacpi.dll` | APIC mode | fake IRQ, `USABLE` (0); 1 and 2 [a] | `PASS` (0): 1 processor 35.2 / 43.0 / 227.3 us, 2 processors 67.6 / 87.5 / 668.6 us [a] | pass (0), 2 processors [i] | pass (0), 1 and 2 [b] | pass (0), 1 and 2 [b] | not asked [g] | pass (0), drop and keep, 1 and 2 [c] | pass (0) [b] | pass [h] | green | the ISA claim on a function with no line, connect and disconnect, no message raised; ten of ten messages through the MSI4NT Monitor on a claimed ISA interrupt on XP (the HAL not named) [m] |
| XP SP3 | `halaacpi.dll` | APIC mode | fake IRQ, `USABLE` (0) [a] | `PASS` (0), 33.2 / 54.1 / 388.1 us [a] | pass (0) [i] | pass (0) [b] | pass (0) [b] | not asked [g] | pass (0), drop and keep [c] | pass (0) [b] | - | green | not read: Phase 9 dropped |
| XP SP3 | `halmps.dll` | APIC mode, no ACPI | fake IRQ, `USABLE` (0); 1 and 2 [a] | `PASS` (0): 1 processor 3.8 / 6.1 / 38.0 us, 2 processors latency not measured (the clock read no advance) [a] | pass (0), 2 processors [i] | pass (0), 1 and 2 [b] | pass (0), 1 and 2 [b] | - | pass (0), drop and keep, 1 and 2, after the system's stand-still; no adapter [e] | pass (0) [b] | pass [h] | green | not read: Phase 9 dropped |
| XP SP3 | `halapic.dll` | APIC mode, no ACPI | fake IRQ, `USABLE` (0) [a] | `PASS` (0), 15.7 / 27.5 / 237.3 us [a] | pass (0) [i] | pass (0) [b] | pass (0) [b] | - | pass (0), drop and keep, after the system's stand-still; no adapter [e] | pass (0) [b] | - | green | not read: Phase 9 dropped |
| XP SP3 | `halacpi.dll` | PIC mode | mode none, `NONE` [a] | refused, `FALLBACK PASS` (4), 1.0 / 1.8 / 211.4 us [a] | not applicable (6) [f] | - | - | - | - | - | - | green (the refusal) | not read: Phase 9 dropped |
| XP SP3 | `hal.dll` | PIC mode | mode none, `NONE` [a] | refused, `FALLBACK PASS` (4), 1.0 / 1.9 / 271.5 us [a] | not applicable (6) [f] | - | - | - | - | - | - | green (the refusal) | not read: Phase 9 dropped |
| XP x64 SP2 | its one HAL | APIC mode | fake IRQ, `USABLE` (0); 1 and 2 [a] | `PASS` (0): 1 processor 1.3 / 1.7 / 154.7 us, 2 processors 1.8 / 2.1 / 179.7 us [a] | pass (0), 2 processors [i] | pass (0), 1 and 2 [b] | pass (0), 1 and 2 [b] | not asked [g] | drop: pass (0), 1 and 2; keep: pass (0) with 1, and with 2 on runs of 5000000 in the sleep's round, six runs, each `RESULT PASS` (0), one hibernation each and none missing the trials [j] | pass (0) [b] | pass [h] | green [j] | not read: Phase 9 dropped |
| Server 2003 x64 SP1 | its one HAL | APIC mode | fake IRQ, `USABLE` (0); 1 and 2 [a] | `PASS` (0): 1 processor 1.0 / 1.4 / 115.3 us, 2 processors 1.2 / 1.9 / 143.4 us [a] | pass (0), 2 processors [i] | pass (0) [b] | pass (0) [b] | not asked [g] | pass (0), drop and keep [c] [j] | pass (0) [b] | pass [h] | green | not read: Phase 9 dropped |
| NT 4.0 SP1 | `halapic.dll`, `halmps.dll` (Setup's and switched) | APIC mode, no ACPI | - (`msginfo`'s driver is WDM) | `msgping /own` `PASS` (0), the legacy sample driver [l] | pass (0) [l] | - (no Plug and Play) | pass (0) [l] | - | - (no sleeping state) | - (one driver) | pass, `halmps.dll` with 2 [l] | green [l] | not read: Phase 9 dropped |

Every cell is a QEMU reading of 2026-11-22, the reading of Phase 8's
final run
(the same day, on the builds after roadmap Phase 14 and the review
fixes, the roadmap's Phase 8 row), whose every row with an expected file
matched it, but for one run, XP x64's keep run with two processors
([j]); that cell and the two-driver cell of 2000 on `halapic.dll` ([n])
are from readings made after the final run, the same day. "1 and 2" are the
processor counts the row was run with; a number in parentheses is the
exit code; the latencies are `msgping /own`'s min / avg / max (`/isa`'s
where `/own` is not msi4nt's path), under TCG, which says little about a
real machine. "green" in the QEMU column is the roadmap's word for a row
that passes as record 02, section 4 defines it. Where each cell is
recorded:

- [a] the row's run (`xp-halmacpi`, `w2k-hal`, ...), matching its
  expected file of Phase 4 (Server 2003 x64's of roadmap Phase 2b) (`test/qemu/expected`); 2000's `halaacpi.dll`
  row is the installation with its unconnected adapter, on which Phase 4
  read the same refusal (`msgping /own` passes on that system started
  without the adapter: [build and test](contributing/build-and-test.md),
  "2000 on `halaacpi.dll` without the adapter").
- [b] `<image>-soak` (the short soaks: the second connect, three
  cycles, the disk load, two drivers at once): one run made the
  expected file and two matched it, or, for the rows of design record
  02, section 6.1 and Server 2003 x64's, two runs matched its file;
  the final run matched it once more. 2000's ACPI Multiprocessor
  row is on the `pc` machine, where its second edu shares the first's
  line, so its second driver claims an ISA interrupt; 2000 installed on
  `halapic.dll` gives a second edu a line another driver holds, so the
  two-driver leg is run there on the machine of [n] (record 02,
  sections 6.4 and 6.5).
- [c] `<image>-soak-s4` and `-soak-s4k`: the hibernation with the
  round's connection ended at the device's power request (drop) and
  kept and re-armed (keep), the round after the wake passing; three
  runs each before the final run, which matched once more (the
  two-processor rows of the ACPI Multiprocessor HALs are roadmap Phase
  8's own addition).
- [d] the rows of 2000 installed on `halaacpi.dll`, on a claimed ISA
  interrupt (`/isa`), the edu's own line being held there by another
  driver (`NO_VECTORS` in every round with `/own`).
- [e] on the MPS HALs, which have no ACPI, the system hibernates and
  stands still at "It is now safe to turn off your computer"; the rig
  takes that as the power-off (`halted`) and the system resumes from
  its hibernation file (build and test, "Phase 8's rows").
- [f] `<image>-soak`: refused at the first round's connect
  (`HAL_UNSUPPORTED`), `RESULT NOT APPLICABLE`, the clean-refusal row.
- [g] standby is not required for the first release (record 02,
  section 6, question (f)); hibernation is the resume leg.
- [h] on every two-processor row the message went to LAPIC ID 0 and was
  handled on processor 0 in every round, nothing moving in the minutes
  the soaks ran; that is all a soak in an emulator says of Q2.
- [i] `<image>-soak-long`, ten minutes with the disk load, one run in
  the final run (and XP on `halmps.dll` once before it), `RESULT PASS`
  and exit code 0 each.
- [j] the keep mode with a hibernation that misses the run's trials:
  record 02, section 6.4. In the final run XP x64's keep row with two
  processors ended `RESULT INCOMPLETE` (3) once, its three hibernations
  each missing the run's trials, nothing lost, three more runs passing.
  On the owner's decision (owner, 2026-11-22: "Fix (1) and (2)"; the
  roadmap's Phase 8 row) the row's sleep round has runs of 5000000
  triggers (`msgsoak /sn:5000000`, `guest/M4NSOAKX.TXT`), so that the
  device's power request comes during the round's first run: six runs,
  the first making the row's expected file anew and five matching it,
  each `RESULT PASS` and exit code 0, one hibernation asked in each and
  none missing the trials, the device's power request coming 379509 to
  493166 triggers into the round's first run (record 02, section 6.5).
- [n] `w2k-halapic-inst-soak2`, 2000 installed on `halapic.dll` with the
  second edu at 0:6.0 and the short soaks of the other installed images,
  the two drivers at once among them, on the owner's decision (owner,
  2026-11-22: "Fix (1) and (2)"; the roadmap's Phase 8 row). The machine
  has two lines for PCI functions, and the adapter the system was
  installed with holds the one a second edu is given; the row runs on
  that installation's disk with the adapter moved behind a PCI bridge
  (base `w2ki-halapic-nicbr`), where the firmware names no line for it
  and Windows leaves it without a driver, so that each edu has a line of
  its own: **not the machine of the installation**, as the start of 2000
  on `halaacpi.dll` without its adapter is not. Four runs, the first
  making the expected file and three matching it, every soak `RESULT
  PASS` and exit code 0, the first edu on vector 82h, the second on 72h,
  the two drivers' rounds overlapping for 6.9 to 8.2 s (record 02,
  section 6.5). The other cells of the row are on the installation's own
  machine.
- [m] the two readings on real machines, both of 2026-11-12, HP laptops
  of 2012 with their built-in USB 3 controller, which the firmware gives
  no interrupt line: the bench kit on XP SP3 on `halmacpi.dll` (a claim
  of ISA IRQ 6, the connect and the disconnect, every check passing, no
  message raised), and the MSI4NT Monitor demo on XP (ten Fire interrupt
  commands, ten messages taken on the claimed IRQ 6, none lost)
  ([design record 05](contributing/design/05-extra-interrupt.md),
  section 3.3). Not `msginfo`, `msgping` or `msgsoak`: the samples were
  never run on a board.
- [l] NT 4.0's cells: `msgsmpl` (`msgping /own` through the legacy
  sample driver) and its processor-1 test build `msgsmplh`, matching
  their files of Phase 5; `msgsoak` (the second connect and the disk
  load), three runs on each of `halapic.dll` (`pc`, `q35`), the switched
  `halmps.dll` system and the installation whose Setup chose `halmps.dll`
  (one and two processors on `pc`, two on `q35`), each passing, and the
  final run once more; the ten-minute cell `msgsoakl` once on each of
  `halapic.dll`, the switched and the Setup-chosen `halmps.dll` system
  and the latter on `q35`, `RESULT PASS`. A two-processor start of NT
  4.0 can stop before the batch (design record 01, section 7.9); such a
  run is repeated. NT 4.0 is Phase 5's attempt, closed and kept (owner,
  2026-11-22).

A "-" is a leg the row does not have: no second processor on a
uniprocessor HAL; no standby on a system without ACPI sleeping states
(the MPS HALs; hibernation needs no ACPI and is asked for there); no
`msgsoak` leg on a clean-refusal row. Whether a row with sleeping states
offers them on its machine (XP offers none with a display adapter on the
QEMU guests; 2000's display driver refused standby there) is a finding
of the run, written into the cell, not a reason to drop the leg.

NT 4.0's row stands for roadmap Phase 5's attempt, which ran it and kept
it (owner, 2026-11-22: "Yes, /own passing counts"). Server 2003 x64 has a row
as XP x64's; Server 2003 x86 has no recorded run and no row.

## NT 3.5, 3.51 and 3.1 on the PIC-mode path (Phase 14)

Roadmap Phase 14's readings (2026-11-22; **QEMU readings**; [design
record 11](contributing/design/11-pic-mode.md), sections 10, 11 and 13),
recorded here as they stand; they are not Phase 8 rows (their soak,
decided by the owner the same day, is below). The samples'
legacy driver built for each system with the PIC-mode path, on the
Standard PC HAL, one processor, QEMU's `edu`.

| System | `msgping /own` | 20,000 triggers (`/own /nofallback /n:20000`) | INTx fallback (`msgping`) |
|---|---|---|---|
| NT 3.51 (1057) | pass, 1000 of 1000 (every run) | **a loss in three of four long runs**: one message each, at the 4,102nd, the 13,048th and the 275th; the connection quarantined at its disconnect | `FALLBACK PASS` |
| NT 3.5 (807) | pass, 1000 of 1000 | pass, 20,000 of 20,000 | fail: the routine entered twice per interrupt (the HAL's) |
| NT 3.1 (511) | pass, 1000 of 1000 | pass, 20,000 of 20,000 | fail, as NT 3.5 |
| NT 4.0 SP1, `hal.dll` (switched) | pass, 1000 of 1000 | not run | `FALLBACK PASS` |

**NT 3.51's loss is a documented limit** (owner, 2026-11-22: "Allow it, document the loss", to the question "MSI4NT on NT 3.51 (PIC-mode path): about one message in several thousand is lost (the NT 3.51 HAL seems to drop a message arriving while it is busy; NT 3.5 and 3.1 don't). The teardown catches it and quarantines. What should the first release do on NT 3.51?"; the option read: "Connect works on 3.51; the loss and quarantine are documented limits."): On NT 3.51 a message is lost now and then: in QEMU, three of four runs of many triggers lost one message each, at the 4,102nd, the 13,048th and the 275th (of 20,000, 20,000 and 1,000), the other messages delivered; NT 3.5 and NT 3.1 lost none in 22,000 each. The cause is inferred, not read in the HAL: NT 3.51's Standard PC HAL appears to dismiss a message that arrives while the IRQL is at or above the line's and not to dispatch it again, so the message's vector stays in service in the local APIC and every later message of the connection is held. The client sees its interrupts stop; at its disconnect the library finds the vector still in service and quarantines the connection (`MsgIrqDisconnect` does not return `OK`), which then holds until the restart. A client that must not lose an interrupt on NT 3.51 keeps its own line interrupt (INTx) there and does not connect through msi4nt.

**The three systems are soaked** (owner, 2026-11-22: "Soak them also",
to the question "When Phase 8 closes, I'll ask how to state NT 4.0, and
whether NT 3.x needs a soak before the first release or ships as 'works,
not soaked'."), as NT 4.0's cells were: the legacy driver started and
left running, then `msgsoak`'s legs these systems have, with an NT 3.x
build of the program ([design record
02](contributing/design/02-sample-drivers.md), section 6.6). Every
result below is a **QEMU reading** of 2026-11-22 (QEMU 11.1.0 under
TCG, machine `pc`, one processor), an emulation only, made on a host
running other guests at the same time. Every round is on the message
path (`msgsoak` never asks for the INTx fallback, which fails on NT 3.5
and 3.1). These are Phase 14's soak rows, beside the Phase 8 matrix, not
in it.

| System | `msgsoak`: long run | cycles | load | S3 | S4 | two drivers | two processors | the ten-minute cell (`msgsoakl`) |
|---|---|---|---|---|---|---|---|---|
| NT 3.5 (807) | pass (0), 50000 of 50000 with the second connect `IN_USE`, three runs [n] | - (no Plug and Play) | pass (0), 30000 of 30000, three runs [n] | - | - (no sleeping state) | - (one driver) | - (one processor) | `RESULT PASS`: 1194 rounds, 11,940,000 of 11,940,000 [n] |
| NT 3.1 (511) | pass (0), 50000 of 50000, `IN_USE`, three runs [n] | - | pass (0), 30000 of 30000, three runs [n] | - | - | - | - | `RESULT PASS`: 1904 rounds, 19,040,000 of 19,040,000 [n] |
| NT 3.51 (1057) | **one loss in each of three runs**, at the 3,510th, the 21,584th and the 19,990th trigger, each run then `RESULT ERROR` (2) [o] | - | not run: the connection quarantined by the loss, the driver refuses runs until the restart (`RESULT ERROR`, 0 rounds), three runs [o] | - | - | - | - | **a loss at the 962nd trigger**, `RESULT ERROR` (2) [o] |

- [n] `m4nnt3.py run <system> msgsoak` (three runs) and `msgsoakl` (one
  run), nothing compared with an expected file: no trial lost, duplicated
  or late, no entry without the device's cause, every disconnect `OK`,
  the message to LAPIC ID 0 with vector `3Ah` in every round, the disk
  load with no error. NT 3.5's command processor left every exit code at
  0; the verdict lines were read. An earlier series on the builds before
  Phase 8's last changes read the same.
- [o] Each loss is one message, the connection then quarantined at its
  disconnect, the documented limit above: the soak stops at a boot's
  first loss, so one loss is the most a run can show. Three more runs of
  the load leg alone lost one each, at the 3,129th, the 412th and the
  1,247th trigger, and an earlier series of the same runs on the builds
  before Phase 8's last changes lost one in every run too (record 02,
  section 6.6): fifteen soaks, fifteen losses, sooner with the disk busy. By
  `msgsoak`'s rule (record 02, section 2.3) a lost
  trial fails the soak, and after the quarantine the program ends on its
  refused call with `RESULT ERROR`: no NT 3.51 soak cell is a pass, and
  the rule was not changed (the owner's options are in record 02,
  section 6.6).

**NT 3.51 kept, the limit stated plainly** (owner, 2026-11-22: "Keep, state it plainly (Recommended)", to the question "msi4nt on NT 3.51: a device's interrupts stop (until restart) after one lost message, which came within 48-3,129 messages under disk load. NT 3.5 and 3.1 are clean. What should the release say about NT 3.51?"; the option read: "NT 3.51 stays supported with the limit documented in strong terms: interrupts can stop within minutes under load. The soak verdict is changed to RESULT FAIL so the results say a message was lost."; the other options were "Keep, as read" (the soak cells stay `RESULT ERROR`), "Mark NT 3.51 unsupported" and "Investigate first" (hold the release to find the cause)), beside the
earlier decision above. Since then `msgsoak` ends such a soak `RESULT
FAIL` (1), naming the round that lost and the refused round after it,
and the user documents say it plainly: **on NT 3.51 a lost message stops
the device's interrupts until the restart**, with the disk busy within
48 to 3,840 messages, minutes or less on a busy device; NT 3.5 and NT
3.1 do not show it. Read with the new verdict (2026-11-22, QEMU
readings, one run of each cell; record 02, section 6.6): `msgsoak`'s
first leg lost one message at the 334th trigger, **`RESULT FAIL`** (1),
its load leg finding the driver quarantined, `RESULT ERROR` (2), no
round; `msgsoakl` lost one at the 3,840th trigger with the disk busy,
**`RESULT FAIL`** (1). The NT 3.51 row above is the earlier reading, as
it was made; NT 3.51's soak cells are now read `RESULT FAIL`. Seventeen
soaks, seventeen losses.

**NT 3.51 with the fix** (owner, 2026-11-22: "Can you try to fix that
then?"; [design record 11](contributing/design/11-pic-mode.md), section
14): the loss is NT 3.51's HAL dropping a deferred interrupt of a line
connected level-sensitive, and a PIC-mode connection is now connected
`Latched`. Read with it (2026-11-22, QEMU readings, as above):

| System | `msgsoak`: long run | load | the ten-minute cell (`msgsoakl`) |
|---|---|---|---|
| NT 3.51 (1057), with the fix | pass (0), 50000 of 50000 with the second connect `IN_USE`, three runs | pass (0), 30000 of 30000, three runs | `RESULT PASS` (0): 1143 rounds, 11,430,000 of 11,430,000, the load 58367 with no error |
| NT 3.5 (807), with the fix | pass (0), 50000 of 50000, one run | pass (0), 30000 of 30000, one run | not run again |
| NT 3.1 (511), with the fix | pass (0), 50000 of 50000, one run | pass (0), 30000 of 30000, one run | not run again |

Nothing was compared with an expected file; no trial lost, duplicated
or late, every disconnect `OK`. The NT 3.51 rows above are the readings
before the fix, as they were made. Not covered by the fix: a line the
client connected level-sensitive earlier in the same boot (its own INTx
connection) keeps NT 3.51's level handling until the restart: `msgping
/own /nofallback /n:20000` after `msgping`'s INTx fallback in the same
boot lost one message at the 1,419th trigger. NT 4.0 on `hal.dll`
(`msgsmplp`) matched its expected file with the fix.

**NT 3.51 with the recovery** (owner, 2026-11-22: "Update docs; build recovery (Recommended)", to the question "msi4nt NT 3.51: the fix (connect 'edge-triggered' on the PIC-mode path) removed the loss: 4 of 4 soaks clean in QEMU, 11.4 million messages. One case remains: if the client driver itself connected the same line as level-triggered earlier in the same boot (e.g. its own INTx fallback), NT 3.51's hardware layer keeps its level handling until restart and a message can still be lost (seen once). What next?"; the option read: docs say the loss is fixed, with the one remaining condition stated plainly (connect through msi4nt before ever connecting the line yourself, or restart); also build the timer recovery already proposed in design record 11 to cover that case, then squash; the other options were "Update docs only, then squash" and "Keep the strong limit"): the user documents now say
that in QEMU every message is delivered on these systems, with the one
remaining condition stated, and the library ends a message NT 3.51's
HAL dropped on a line the client itself connected level-sensitive
earlier in the boot: its own thread finds the message still in service
and runs the trampoline for it, so that the message is delivered late,
not lost ([design record 11](contributing/design/11-pic-mode.md),
section 15). Read with it (2026-11-22, QEMU readings, as above):

| System | Cell | Runs | What was read |
|---|---|---|---|
| NT 3.51 (1057) | `msgsmpl` (`msgping` five ways, its INTx fallback first, then `/own /nofallback /n:20000`, one boot) | 3 | each: `msgping` `FALLBACK PASS` (its level-sensitive INTx connection switching the line), `/own` and `/own /nofallback` 1000 of 1000 `RESULT PASS`, and **20,000 of 20,000, `RESULT PASS`**: nothing lost, duplicated or late, every disconnect `OK`; the largest latency of the long run 10.7, 11.2 and 16.2 ms (the average 3 to 7 us); the local APIC afterwards: nothing in service or requested |
| NT 3.51 (1057) | `msgsmplr` (the same, with the test image of section 15's hook) | 4 | the same verdicts in every run, every disconnect `OK`; **recoveries counted 3, 4, 1 and 3** (over each run's 22,000 messages through msi4nt), every message delivered; the largest latency 16.5, 16.0, 10.4 and 29.1 ms |
| NT 3.51 (1057) | `msgsoak` | 1 | `RESULT PASS` in both legs: 50,000 of 50,000 with the second connect `IN_USE`, 30,000 of 30,000 with the disk load (160 writes and reads compared, no error) |
| NT 3.51 (1057) | `msgsoakl` (ten minutes, disk load) | 1 | **`RESULT PASS`** (0): 1,010 rounds, 10,100,000 of 10,100,000, nothing lost, duplicated or late, the load 46,858 writes and reads with no error; the largest latency 12.2 ms (the average 4.1 us) |
| NT 3.5 (807) | `msgsoak` | 1 | `RESULT PASS` in both legs, 50,000 and 30,000 of each |
| NT 3.1 (511) | `msgsoak` | 1 | `RESULT PASS` in both legs, 50,000 and 30,000 of each |
| NT 4.0 SP1, `hal.dll` (switched) | `msgsmplp` (`test/qemu/nt4.ini`) | 1 | matches its expected file: `msgping` `FALLBACK PASS`, then `msgping /own` in the same boot 1000 of 1000 `RESULT PASS` |

Nothing was compared with an expected file but NT 4.0's. The rows above
are the readings before the recovery, as they were made.

**Release scope for the three systems** (owner, 2026-11-22: "Supported, QEMU-read (Recommended)", to the question "msi4nt first release: what should the README and developer guide say about NT 3.1/3.5/3.51? (They said 'not supported, no attempt planned'; the soak now shows NT 3.5 and 3.1 clean and NT 3.51 with its stated loss, all in QEMU only. The same files also still say NT 4.0 'does not load', which is out of date.)"; the option read: "List NT 3.1, 3.5 and 3.51 as supported on the PIC-mode path, noted as read in QEMU only, with NT 3.51's loss stated plainly; also fix the stale NT 4.0 'does not load' lines."): NT 3.1, NT 3.5 and NT 3.51 are listed as supported on the PIC-mode path, noted as read in QEMU only, with NT 3.51's loss stated plainly (above); the stale "does not load" lines for NT 4.0 in the user documents were corrected to its readings in this file (the legacy build loads on NT 4.0 SP1 and the samples' legacy driver passes).

## Not covered by this table

The lifecycle cells one by one (record 02, section 5.1; build and
test, "The test filter") and the cases of roadmap Q14 and Q16 (the
quarantine, the absence proof) are recorded where they were run, not
here.

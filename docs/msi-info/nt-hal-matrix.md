# NT HAL matrix

Which HAL Windows NT runs on decides whether the library can deliver MSI.
The path itself is [design record 01](../contributing/design/01-fake-irq.md).

## Windows 2000 and XP (and Server 2003)

| HAL file | Setup name | Mode | Library path |
|---|---|---|---|
| `hal.dll` | Standard PC | 8259 PIC | `MSGIRQ_STATUS_HAL_UNSUPPORTED`: the stated behaviour (owner, 2026-11-16; roadmap Phase 6 is dropped) |
| `halacpi.dll` | Advanced Configuration and Power Interface (ACPI) PC | 8259 PIC | as `hal.dll` |
| `halaacpi.dll` | ACPI Uniprocessor PC | LAPIC + IOAPIC | fake IRQ (Phase 2), as `halmacpi.dll` |
| `halmacpi.dll` | ACPI Multiprocessor PC | LAPIC + IOAPIC | fake IRQ (Phase 2) |
| `halapic.dll` / `halmps.dll` | MPS Uniprocessor / Multiprocessor | LAPIC + IOAPIC, no ACPI | fake IRQ (Phase 2) |

Every row of this table was run with the samples on 2026-11-17: "What
was run", below.

**The uniprocessor APIC HALs are taken like the multiprocessor ones.**
Nothing in the HAL-mode probe or the connect depends on the number of
processors ([design record 01](../contributing/design/01-fake-irq.md),
section 1): the probe asks whether the local APIC is enabled (and in xAPIC
mode) and whether the line's vector is an APIC-mode one; the target CPU is
the lowest in the line's affinity, which is CPU 0 when there is one; the
LAPIC ID is read from that CPU's ID register, the IDT gate confirmed there,
and the drain runs there. So `halaacpi` (and `halapic`) take the fake-IRQ
path wherever `halmacpi` (and `halmps`) do. `halmacpi` is shown in QEMU on
2000 and XP, and `halaacpi` on XP and on 2000 (record 05, sections 3.2 and 3.5);
with the samples, `halapic` and `halmps` take it on both systems too
("What was run").

## XP x64 and Server 2003 x64

One HAL family, always in APIC mode: the fake-IRQ path, amd64 build
([design record 03](../contributing/design/03-hosted-builds.md), section 5).
On both systems in QEMU it is `hal.dll`, which Setup of Server 2003
x64 SP1 names "ACPI Multiprocessor x64-based PC" ("What was run").
The HAL-mode probe still runs and decides
([design record 01](../contributing/design/01-fake-irq.md), section 1).

## What was run

Roadmap Phase 4 (2026-11-17, in QEMU): every row of the two tables
above as an image of its own, started headless and running `msginfo`
and `msgping` by itself against the `edu` device
([build and test](../contributing/build-and-test.md), "The unattended
runs (`test/qemu`)", which also says how each image was made: a HAL the
system was not installed on is started through a `boot.ini` entry with
`/HAL=`, the file expanded from the system's own driver cache; such
a row is a switched one, with the limits set out below). The
header is the one with the library's own thread
([design record 01](../contributing/design/01-fake-irq.md), section
11): on the fake-IRQ path the connect and the disconnect below ran on
that thread. The results are those of the images as they stand: the
switched images and XP x64's were made again the same day, after the
preparation and the comparison had been corrected, and gave what the
first ones had given; the nine switched images were then made a
third time, with the preparation that lists every line of `boot.ini`
and checks the file it wrote, and every row was run once more
through the script after its reset and framing rules had been
tightened, with the same results (twenty runs; one, 2000 on
`halacpi.dll`, differed in its install line alone and matched when
repeated: [build and test](../contributing/build-and-test.md), "An
installation cancelled once"). The two `q35` Standard PC images are
compared for the refusal only: a match of theirs is never a pass of
the INTx fallback, which failed in each of their runs that day after
the first start. Each result was read in the image's first run,
in the run its expected file was made from, and in a run compared with
that file line for line. `msginfo` names the HAL by
the original file name in the version resource of the HAL the system
started with. The exit codes are in brackets.

| System | HAL | Machine, processors | `msginfo`: the library's mode | `msgping /own` | `msgping /isa` | `msgping` (the line as Windows reports it) |
|---|---|---|---|---|---|---|
| XP SP3 | `halmacpi.dll` | `q35`; 1, and 2 | fake IRQ, `RESULT USABLE` (0) | `PASS` (0): vector 183h, IRQL 7 | `PASS` (0): IRQ 3 claimed, vector 1B2h, IRQL 10 | `NO_VECTORS`, then `FALLBACK PASS` (4) |
| XP SP3 | `halaacpi.dll` | `q35`; 1 | fake IRQ, `USABLE` (0) | `PASS` (0): 183h, IRQL 7 | `PASS` (0): IRQ 3, 1B2h, IRQL 10 | `FALLBACK PASS` (4) |
| XP SP3 | `halmps.dll` | `q35` without ACPI tables; 1, and 2 each a socket of its own (below) | fake IRQ, `USABLE` (0) | `PASS` (0): 172h, IRQL 6 | the claim `NO_VECTORS`, then `FALLBACK PASS` (4) | `FALLBACK PASS` (4) |
| XP SP3 | `halapic.dll` | `q35` without ACPI tables; 1 | fake IRQ, `USABLE` (0) | `PASS` (0): 172h, IRQL 6 | the claim `NO_VECTORS`, then `FALLBACK PASS` (4) | `FALLBACK PASS` (4) |
| XP SP3 | `hal.dll` | `pc`; 1 | none, `RESULT NONE` (1) | the connect `HAL_UNSUPPORTED`, then `FALLBACK PASS` (4) | the claim `HAL_UNSUPPORTED`, then `FALLBACK PASS` (4) | `FALLBACK PASS` (4) |
| XP SP3 | `halacpi.dll` | `q35` with no serial port; 1 | none, `RESULT NONE` (1) | the connect `HAL_UNSUPPORTED`, then `FALLBACK PASS` (4) | the claim `HAL_UNSUPPORTED`, then `FALLBACK PASS` (4) | `FALLBACK PASS` (4) |
| 2000 SP4 | `halmacpi.dll` | `pc`; 1, and 2 | fake IRQ, `USABLE` (0) | `PASS` (0): 81h, IRQL 7 | `PASS` (0): IRQ 3, 51h, IRQL 4 | `FALLBACK PASS` (4) |
| 2000 SP4 | `halaacpi.dll` | `pc`; 1 | fake IRQ, `USABLE` (0) | `PASS` (0): 81h, IRQL 7 | `PASS` (0): IRQ 3, 51h, IRQL 4 | `FALLBACK PASS` (4) |
| 2000 SP4 | `halmps.dll` | `q35` without ACPI tables; 1 (2 offered, one started) | fake IRQ, `USABLE` (0) | `PASS` (0): 82h, IRQL 7 | the claim `NO_VECTORS`, then `FALLBACK PASS` (4) | `FALLBACK PASS` (4) |
| 2000 SP4 | `halapic.dll` | `q35` without ACPI tables; 1 | fake IRQ, `USABLE` (0) | `PASS` (0): 82h, IRQL 7 | the claim `NO_VECTORS`, then `FALLBACK PASS` (4) | `FALLBACK PASS` (4) |
| 2000 SP4 | `hal.dll` | `pc`; 1 | none, `RESULT NONE` (1) | the connect `HAL_UNSUPPORTED`, then `FALLBACK PASS` (4) | the claim `HAL_UNSUPPORTED`, then `FALLBACK PASS` (4) | `FALLBACK PASS` (4) |
| 2000 SP4 | `halacpi.dll` | `q35`; 1 | none, `RESULT NONE` (1) | the connect `HAL_UNSUPPORTED`, then `FALLBACK PASS` (4) | the claim `HAL_UNSUPPORTED`, then `FALLBACK PASS` (4) | `FALLBACK PASS` (4) |
| XP x64 SP2 | its one HAL (`hal.dll`) | `q35`; 1, and 2 (an image for each count) | fake IRQ, `USABLE` (0) | `PASS` (0): 171h, IRQL 7 (1B2h, IRQL 11, at the start that installed the driver, in the first images) | `PASS` (0): IRQ 3, 1A2h, IRQL 10 | `FALLBACK PASS` (4) |
| Server 2003 Standard x64 SP1 (2026-11-22; below) | its one HAL (`hal.dll`, 5.2.3790.1830), which Setup chose: "ACPI Multiprocessor x64-based PC" | `q35`; 1, and 2 (an image for each count) | fake IRQ, `USABLE` (0) | `PASS` (0): 171h, IRQL 7 (1B2h, IRQL 11, at the start that installed the driver) | `PASS` (0): IRQ 3, 1A2h, IRQL 10 | `FALLBACK PASS` (4) |

**Server 2003 x64** (2026-11-22), the last row, is in the range as XP x64
(owner, 2026-11-22) and was not one of Phase 4's rows: one installation of Windows
Server 2003 Standard x64 Edition with Service Pack 1, made in QEMU on
the machine of XP x64's image, with two processors and the HAL left to
Setup, and run with the rows XP x64 has
([build and test](../contributing/build-and-test.md), "Windows Server
2003 x64"). The two rows of this table have expected files that
differ from XP x64's in the system's name, its service pack, the HAL's
version and the start option `NOEXECUTE=OPTOUT` alone; the other rows'
differences are in build and test.

Every run of 1000 triggers above, by message or by INTx, delivered
1000 with none lost, duplicated or late. `msgping /nofallback` with no
other option was the fifth command on every image and ended `FAIL` (1)
with no run, as it must: the line as Windows reports it is shared, so
the connect returns `NO_VECTORS` (`HAL_UNSUPPORTED` on the PIC-mode
HALs), and the fallback was forbidden.

**The same rows on systems installed on their HAL** (2026-11-18).
The eight switched rows of that table were run again on an
installation, from nine installed images (the Standard PC HAL of XP
on both machines): a system installed with that HAL chosen at Setup,
on the row's machine (for the two uniprocessor installations of
2000, that machine with one network adapter more, connected to
nothing: below), prepared with nothing of a HAL changed
([build and test](../contributing/build-and-test.md), "The installed images", which has how they were prepared, every
difference from the switched rows and what was particular). Each row
was run four times, the last three compared with the file made from
the first; all matched.

| System, installed on | Machine, processors | `msginfo`: the HAL as its version resource names it, the library's mode | `msgping /own` | `msgping /isa` | `msgping` |
|---|---|---|---|---|---|
| XP SP3, ACPI Uniprocessor PC | `q35`; 1 | `halaacpi.dll`; fake IRQ, `USABLE` (0) | `PASS` (0): 183h, IRQL 7 | `PASS` (0): IRQ 3, 1B2h, IRQL 10 | `FALLBACK PASS` (4) |
| XP SP3, MPS Multiprocessor PC | `q35` without ACPI tables; 1, and 2 each a socket of its own (both start) | `halmps.dll`; fake IRQ, `USABLE` (0) | `PASS` (0): 172h, IRQL 6 | the claim `NO_VECTORS`, then `FALLBACK PASS` (4) | `FALLBACK PASS` (4) |
| XP SP3, MPS Uniprocessor PC | `q35` without ACPI tables; 1 | `halapic.dll`; fake IRQ, `USABLE` (0) | `PASS` (0): 172h, IRQL 6 | the claim `NO_VECTORS`, then `FALLBACK PASS` (4) | `FALLBACK PASS` (4) |
| XP SP3, Standard PC | `pc`; 1 | `hal.dll`; none, `RESULT NONE` (1) | the connect `HAL_UNSUPPORTED`, then `FALLBACK PASS` (4) | the claim `HAL_UNSUPPORTED`, then `FALLBACK PASS` (4) | `FALLBACK PASS` (4) |
| XP SP3, Standard PC | `q35`; 1 | `hal.dll`; none, `RESULT NONE` (1) | the connect `HAL_UNSUPPORTED`; the fallback's first trigger lost, `FAIL` (1): the refusal only | the claim `HAL_UNSUPPORTED`; the same | the same |
| XP SP3, ACPI PC | `q35` with no serial port; 1 | `halacpi.dll`; none, `RESULT NONE` (1) | the connect `HAL_UNSUPPORTED`, then `FALLBACK PASS` (4) | the claim `HAL_UNSUPPORTED`, then `FALLBACK PASS` (4) | `FALLBACK PASS` (4) |
| 2000 SP4, MPS Multiprocessor PC | `q35` without ACPI tables; 1, and 2 each a socket of its own (both start) | `halmps.dll`; fake IRQ, `USABLE` (0) | `PASS` (0): 82h, IRQL 7 | the claim `NO_VECTORS`, then `FALLBACK PASS` (4) | `FALLBACK PASS` (4) |
| 2000 SP4, ACPI Uniprocessor PC | `pc`, with an unconnected network adapter; 1 | `halaacpi.dll`; fake IRQ, `USABLE` (0) | **the connect `NO_VECTORS`, then `FALLBACK PASS` (4)**: the line's vector 81h, IRQL 7 | `PASS` (0): IRQ 3, 51h, IRQL 4 | `FALLBACK PASS` (4) |
| 2000 SP4, MPS Uniprocessor PC | `q35` without ACPI tables, with an unconnected network adapter; 1 | `halapic.dll`; fake IRQ, `USABLE` (0) | `PASS` (0): 72h, IRQL 6 | the claim `NO_VECTORS`, then `FALLBACK PASS` (4) | `FALLBACK PASS` (4) |

**The two uniprocessor installations of 2000 are the last two rows,
and they are qualified** (run later on 2026-11-18;
[build and test](../contributing/build-and-test.md), "The two
uniprocessor installations of 2000, and their adapter"). Their Setup
completed only with a network adapter in the machine, an emulated
`rtl8139` connected to nothing, and their rows were run with that
adapter, on the machine of the installation: so they are not on the
machine of the switched rows they stand beside. In QEMU 11.1.2 under
its TCG accelerator, as an emulation only. On `halapic.dll` the row
gave what the switched one gave, on another vector (72h, IRQL 6, for
82h, IRQL 7). **On `halaacpi.dll` `msgping /own` did not pass: the
connect on the device's own line was refused in every run**
(`NO_VECTORS`; the kernel refused the exclusive connect, as the test
driver's trace shows) and the run went over INTx, a fallback pass;
the claimed ISA interrupt passed by message. That refusal is what
the library does when another driver is connected on the line, and
the adapter is what this machine has more; the adapter's own
interrupt was not read, so that reading is likely and not shown. **An
installation of 2000 on `halaacpi.dll` with the library on the
device's own line is therefore still not shown**; for that cell the
switched run above is all there is, with what it shows on a claimed
ISA interrupt and of the refusal added by the installed one.

*A diagnostic on that cell, which changes nothing in the table*
(2026-11-18; [build and test](../contributing/build-and-test.md), "A
start without the adapter"). The same installed system was started
without the adapter, which is not the machine it was installed on:
`msgping /own` then passed on the same vector 81h in each of the four
such starts that ran it (connect `OK`, 1000 of 1000 by message), and
the test driver's connect passed in each of three more; started with
the adapter again from the same
disk state, the refusal was back. So the refusal goes with the
adapter's presence, which agrees with the shared-line reading; the
adapter's own interrupt was still not read. That the library declines
a line it cannot connect exclusively and the client falls back to
INTx is the designed behaviour
([design record 01](../contributing/design/01-fake-irq.md), section
2, step 4). The cell's result on the installed machine is the
refusal, as the table has it, and the cell stays not shown there. In
QEMU 11.1.2 under TCG, as an emulation only.

*The same cell read again without the adapter, with expected files*
(2026-11-21; [build and test](../contributing/build-and-test.md),
"2000 on `halaacpi.dll` without the adapter"). On the owner's decision
(owner, 2026-11-21: "Redo (a) first, then close"), the installed disk
was prepared by the script on its machine with the adapter left out
and nothing else changed, and run as a row of its own: `halaacpi.dll`
5.00.2195.6691 as Setup installed it, fake IRQ, `msgping /own` `PASS`
(0) on vector 81h, IRQL 7, in every run, the three compared runs
matching their file; the test driver's connect on the line passed as
well, and a control with the adapter still refused. **That row is the
installed system without the adapter, not a fresh installation
without it** (none has completed): it keeps the adapter's driver and
its device node, not present. The table above keeps the row of the
installation's machine as it is; the owner accepted this reading for
Phase 4's point (a), with that qualification, and closed the phase
(owner, 2026-11-21). In QEMU 11.1.2 under TCG, as an
emulation only.

In every other pair the installed row gave what the switched row
gave: the same mode, vectors, IRQLs, claim results, counts, verdicts
and exit codes. What differs is the start options and the HAL's file
name, a second device node the switched ACPI installations of XP
carry, that 2000 on `halmps.dll` starts both processors, and on the
two uniprocessor installations of 2000 the adapter in `msginfo`'s
list. The HAL versions are the same as on the switched images
(5.1.2600.5512 on XP, 5.00.2195.6691 on 2000).

**What the switched images are, and are not.** Of the twelve x86 rows
four are a system on the HAL it was installed on: XP on `halmacpi.dll`,
and 2000 on `halmacpi.dll`, `hal.dll` and `halacpi.dll`. The other
eight are *switched*: XP on `halaacpi.dll`, `halmps.dll`,
`halapic.dll`, `hal.dll` and `halacpi.dll`, and 2000 on
`halaacpi.dll`, `halmps.dll` and `halapic.dll`. XP x64 on its one HAL
is a thirteenth row, outside the twelve, and an installation on that
HAL. (Corrected 2026-11-17: this paragraph said five and seven,
counting XP x64 among the twelve.) In a switched row the
installed system is
started with `/HAL=` (and `/KERNEL=`) in `boot.ini`. Those options
choose the binaries the loader loads. They do not do what Setup does
when a computer type is installed: the computer's device node and its
driver remain the installation's, and the registry's device
enumeration and resource history are the installation's with whatever
the new HAL's first starts added to them. That the system finds its
devices again and is restarted does not show that those differences
are gone. Microsoft describes a start on another HAL of this kind as a
troubleshooting configuration and limits the HAL changes it supports
(Knowledge Base article 309283). A switched row is therefore evidence
of how the library and the samples behave with that HAL and kernel
loaded on that system; it is **not** evidence of an installation on
that HAL, and no row above may be read as one unless it is one of
those four or XP x64's. Evidence of an installation, for the eight,
is the second table above (2026-11-18), on systems of their own, two
of them on a machine with an adapter more and one of those with its
`/own` cell refused (the paragraph under that table); the switched
rows remain what they were.

The rows most weakened by this:

- XP on `halmps.dll`, `halapic.dll` and `hal.dll`: an ACPI
  installation run without ACPI. These are the furthest from an
  installation: the system loses its serial port, finds its devices
  again and wants a restart
  ([build and test](../contributing/build-and-test.md)).
- XP on `halacpi.dll`: an installation on an APIC-mode ACPI HAL run in
  PIC mode, and only with the machine's serial and parallel ports
  taken away.
- 2000 on `halmps.dll` and `halapic.dll`: a Standard PC installation's
  history under an MPS HAL, and for `halmps.dll` a uniprocessor
  installation started with the multiprocessor kernel.
- XP and 2000 on `halaacpi.dll`: the nearest (a multiprocessor ACPI
  installation started with the uniprocessor ACPI HAL and kernel), and
  still a HAL and kernel chosen by hand, not an installation.

Two more qualifications. The files come from the cabinets of the
system's own driver cache, which does not by itself guarantee that
they are at the installed system's hotfix level or that HAL and kernel
are a matched pair; `msginfo` prints the version of the HAL that
started (5.1.2600.5512 on the XP images, 5.00.2195.6691 on the
switched 2000 ones), and the kernel's version is not printed. And the
row of 2000 on `halacpi.dll`, though an installation on that HAL, is
not an unmodified machine: its base image starts through a boot
sector of its own that rewrites two of the machine's ACPI tables in
memory before the loader runs (the FADT, to an ACPI 1.0 one, and the
serial port's interrupt descriptor), without which that system does
not start on `q35`. That base was made before this work and was used
as it came.

**The probe** (roadmap Q6;
[design record 01](../contributing/design/01-fake-irq.md), section 1)
**classified every HAL of the table as it should**: the four APIC-mode
HALs of each system as APIC mode, the two PIC-mode HALs as not, and no
HAL was misclassified. On the fake-IRQ path the line's vector had a low
byte of 51h to B2h; under the PIC-mode HALs Windows reported vectors
35h to 3Bh. All of the PIC-mode refusals came at initialisation
(`MSGIRQ_MODE_NONE`, the probe's first step); the second step, the
refusal of a line whose vector is below 50h on a PIC-mode HAL that
left the local APIC enabled, was again reached in no guest and stays
host-tested only. The message's data was the vector's low byte on
every APIC-mode row (roadmap Q15: 83h for 183h, B2h for 1B2h, 72h for
172h, and the one-byte vectors of 2000 as they are; since 2026-11-21 the
IDT gate is read too on the x86 APIC-mode images, and the mapping was
seen at three starts of each of them and of XP x64: [design record
01](../contributing/design/01-fake-irq.md), section 2).

**What the table does not show.** Each of the following is to be
obtained or investigated before Phase 4 closes, and none is descoped
(owner, 2026-11-17; [roadmap](../contributing/roadmap.md), Phase 4,
which also asks for an installed image for each of the eight switched
rows).

- *Two processors on an MPS HAL.* Offered two processors, XP and 2000
  on `halmps.dll` each started one (`msginfo`: processors `00000001`),
  with ACPI tables present as well as without (tried on XP). The
  firmware's log names two processors and an MP table, which does not
  show that Windows could start the second. Looked into afterwards
  (2026-11-17; [build and test](../contributing/build-and-test.md),
  "`halmps` started one processor of two"): the MP table the firmware
  builds lists one processor when the two are cores of one socket,
  which is how the runs offered them, and two when each has a socket
  of its own; offered so, XP's switched image started both and
  `msgping /own` passed with the message on processor 0, and 2000's
  switched image, a uniprocessor installation, stopped at its start
  with the system's UP/MP image mismatch screen (its words, which
  name `ntdll.dll` as modified for a uniprocessor system on a
  multiprocessor machine, are in build and test; which loaded files
  are of which build was not examined). **Obtained on XP's switched
  image** (2026-11-18; build and test, "Two processors on XP's
  `halmps` image, and the library on the second"): the rig offers
  that image's two processors as sockets, `msginfo` reports both,
  `msgping /own` passes with the message on processor 0, the lowest
  of the line's affinity, as designed, and the test driver's `target`
  leg, which through the header's test hook connects on the highest
  processor of the line's affinity, passed its nine checks in each of
  three runs: the connect with the message addressed to local APIC ID
  1, 1200 messages in three batches, the routine entered on processor
  1 only. One of the twelve starts of that image with two sockets
  stalled in an INTx run and was ended by the script, unexplained.
  **Obtained on systems installed on `halmps.dll`, XP and 2000**
  (2026-11-18; build and test, "The installed images"): each
  installed with two sockets, each starts both processors at every
  start, `msgping /own` passes with the message on processor 0, and
  the `target` leg passed its nine checks in each of four runs on
  each system, the message addressed to local APIC ID 1 and the
  routine entered on processor 1 only; none of the twenty-one starts
  of those two images with two sockets that ran their commands
  stalled. For 2000 that is the
  first run with two processors on this HAL: its switched image, a
  uniprocessor installation, still cannot be offered two.
  The samples themselves always send to the lowest processor; a
  target other than processor 0 is the test driver's leg
  ([design record 01](../contributing/design/01-fake-irq.md), section
  11.10).
- *XP x64 with two processors, every time.* In the first images, of
  three starts of XP x64 with two processors offered the first came
  up with one active (`00000001`) and the other two with both; all
  three passed alike. The earlier runs on that system met the same
  ([design record 01](../contributing/design/01-fake-irq.md), section
  11.10). **Investigated (2026-11-18), to a rule and a limit**
  ([build and test](../contributing/build-and-test.md), "XP x64
  starts one processor of two at the first start after the count
  offered grew"): on disks started in place nineteen times with the
  offered count changed between starts, every start that offered two
  after a start that had offered one came up with one processor
  (five of five), and every other start that offered two came up
  with both (ten of ten), with the same start options and the same
  emulator arguments at both kinds; offering the processors as
  sockets changes nothing. It is the system's own doing at the start
  at which it first meets the second processor, the start at which
  it also asks to be restarted; why it then starts one is not
  established. The rows are not such starts: XP x64 has an image for
  each count, each prepared with its own
  ([build and test](../contributing/build-and-test.md)), and a start
  that comes up with one does not match the two-processor expected
  file.
- *The claimed ISA interrupt on an MPS HAL.* On the four MPS images
  the claim of `msgping /isa` returned `NO_VECTORS` and the run went
  over INTx, a fallback pass, exit code 4, not a pass of the claim.
  **Investigated (2026-11-18), and the refusal is the library's own
  rule, not the HAL's**
  ([build and test](../contributing/build-and-test.md), "The claimed
  ISA interrupt on the MPS HALs"): asked of the test driver, which
  prints each interrupt's reason, all four images give the same
  account. IRQ 3 and 5, the only two not never-taken, level or
  configured, are named by a device's possible configurations (on XP
  one device key's alternatives name every interrupt from 3 to 15),
  and the library leaves such an interrupt alone
  ([design record 05](../contributing/design/05-extra-interrupt.md),
  section 2.3), so no candidate remains and neither the arbiter nor
  the HAL is asked. Named as the user's choice, IRQ 3 was claimed on
  all four (vector 191h on XP, 91h on 2000, IRQL 8) and the test
  driver's sequence on it passed. The samples have no option for the
  user's choice, so by the samples the claim on an MPS HAL stays a
  fallback pass; and the four images are switched ones. **The same
  on the three installed MPS systems** (2026-11-18; XP on
  `halmps.dll` and `halapic.dll`, 2000 on `halmps.dll`; build and
  test, "The installed images"): the same reason for each interrupt,
  IRQ 3 and 5 named by a possible configuration, `NO_VECTORS` in the
  library's order, and IRQ 3 claimed as the user's choice with the
  same vectors and a passing sequence. So the rule fires on a system
  that Setup put on an MPS HAL as it does on a switched one. 2000
  installed on `halapic.dll`, the fourth installed MPS system, gave
  the same account later that day (IRQ 3 claimed on vector 91h as
  the user's choice).
- *The INTx fallback on the Standard PC HAL on `q35`.* On `q35` both
  systems on `hal.dll` refuse as above at every start, but the
  fallback received nothing at the starts after the one in which the
  driver was installed: Windows then reports the device's line as
  IRQ 11 while the firmware routed it to IRQ 10
  ([build and test](../contributing/build-and-test.md)). The rows of
  `hal.dll` above are therefore from the `pc` machine, where the same
  HAL's fallback passes at every start; the `q35` images of that HAL
  are kept for the refusal alone. **Investigated (2026-11-18), and
  the cause is the emulated machine's firmware table**
  ([build and test](../contributing/build-and-test.md), "Why the
  Standard PC HAL on `q35` loses it"). It happens at every start
  after the one that installed the driver. The sample's routine is
  then never entered. While a trigger stands undelivered the
  emulator's interrupt controller has IRQ 10 pending and masked and
  IRQ 11 unmasked: the interrupt arrives where the firmware routed
  it, and Windows listens where it moved the device. And the
  firmware's PCI interrupt routing table, the only description of
  that routing a system without ACPI has, is on `q35` the table of
  the `pc` machine: it names a PIIX-compatible router at 0:1.0, where
  `q35` has its display adapter, and not the ICH9 bridge at 0:31.0
  that routes the pin, so nothing Windows does by that table moves
  the pin from IRQ 10. The library is not in that path (it refuses
  under this HAL, and the run is the sample's own INTx connection),
  and the rig's part is only that it put this HAL on this machine.
  Not observed: the step inside Windows, why it chooses IRQ 11 at a
  later start and what it writes to the router the table names. Not
  tried then: an installation on this HAL on `q35`, which would meet
  the same table. XP installed on this HAL on `q35` was run on
  2026-11-18 (the second table above): IRQ 10 and 1000 of 1000 at the
  start that installed the driver, IRQ 11 and the first trigger lost
  at each of the five starts after it.
- *The lifecycle cells assigned to Phase 4 from Phase 3.* Run in two
  rounds (2026-11-18;
  [build and test](../contributing/build-and-test.md), "The test
  filter" and "The lifecycle cells handed over from Phase 3"). As far
  as a guest can be made to run them by itself, on the five systems
  installed on their HAL and then on the seven images that were
  installed by then (not on the two uniprocessor installations of
  2000, which were made later that day): a
  rebalance asked of the PnP manager brought a start on the started
  device, which failed below the driver and ended in the device's
  removal, on all twelve; the test driver's own run of the stop query
  and its cancel passed on every APIC-mode one of them (on the
  PIC-mode HALs there is no connection to give up); a hibernation
  asked for from the batch, on XP `halmacpi.dll` and XP x64 and on XP
  installed on `halaacpi.dll` and on `halacpi.dll`, showed the power
  requests one by one and the usual runs after the wake. Then with a
  test filter (test scaffolding of the test tree, in no release) and
  `msgping /hold`, on nineteen images (the twelve switched x86 ones
  whose fallback works, XP x64 and six of those seven installed
  ones; again not the two uniprocessor installations of 2000), three
  runs of each of three
  rows: on every image a stop that Windows cancels, a removal that
  Windows cancels (once for a driver that refuses, once for an open
  handle), a stop and a start with the memory range moved, and a
  removal with a device set-power pending; on 2000 on `halmacpi.dll`
  and `halaacpi.dll` a start with another interrupt, the runs through
  msi4nt passing on it; on XP's ACPI HALs and XP x64 a system and a
  device power query that fail. **Not obtained**: a start that
  succeeds on a started device, another interrupt that was asked for
  on any other system, a rebalance Windows begins by itself, a power
  request that fails on 2000 or without ACPI, any of it with a
  run in progress, and any lifecycle cell on the two uniprocessor
  installations of 2000; build and test says for each why.

**Publication update (owner, 2026-11-27).** Publication is enabled on NT 3.1
to 4.0, both class 4 under any WDM layer passing the checks and the legacy
build; `MSI4NT_NO_PUBLISH` opts out ([record
07](../contributing/design/07-published-state.md), section 8). The earlier
import counts and guest readings below remain history. The legacy
publication imports add `KeQuerySystemTime`, `ZwCreateKey` and
`ZwSetValueKey`; `ZwClose` was already imported. `MSI4NT_NO_PUBLISH` keeps
the three additions out. Publication guest readings are still owed on NT
3.1, 3.5, 3.51 and 4.0, under rdc-winwdm and with the legacy build alone.

## NT 3.x and 4.0

Scope (owner, 2026-11-17): **NT 4.0 was an attempt** (roadmap Phase 5),
the only one among the older systems: it was to be in the range only if
`msgping` passed on it in QEMU. It did, and the phase is closed with NT
4.0 kept (owner, 2026-11-22: "Yes, /own passing counts"). **NT 3.5, NT 3.51 and NT 3.1 were dropped** (2026-11-17): no attempt
was to be made on them, and they were in scope of neither the first
release nor what follows it unless the owner reopened them. The owner did
(2026-11-22, Phase 14, below), and they are now supported on the PIC-mode
path on their Standard PC HAL, read in QEMU only (owner, 2026-11-22:
"Supported, QEMU-read (Recommended)"). Before that (owner,
2026-11-16) NT 3.51 and 3.5 were part of the same attempt as NT 4.0,
and NT 3.1 was closed as out of reach (Phase 7): it has no APIC-mode
HAL, and the PIC-mode path is not built. Nothing has been loaded or
run on any of the four. What follows is what was known on 2026-11-11,
with the NT 3.1 row as its CD showed it on 2026-11-16; the rows of the
dropped systems are kept as a record of what was found.

**Reopened** (owner, 2026-11-22). NT 3.5 and NT 3.51 are reopened as an
attempt, kept if it works, after the first release, with a build of
their own under the NT 3.51 DDK where needed (roadmap Phase 14). It
reopens those two only: NT 3.1 stays dropped (no APIC-mode HAL on its
CD). It does not change the first release's scope or hold it. The
lines above stand as they were written; what the attempt finds is in
"NT 3.5 and 3.51: Phase 14's first steps", below.

**The PIC-mode path is revived for this phase** (owner, 2026-11-22: "Can we revive PIC-mode path? But still allow MPS option in theory?", asked after the readings above: no MPS HAL of NT 3.5 or 3.51 starts a system in QEMU, and most NT 3.x installations, all of NT 3.1 and the single-processor ones of 3.5 and 3.51, run the Standard PC HAL, where MSI needs msi4nt itself to use the local APIC, the path dropped with Phase 6 on 2026-11-16). Main's reading of it, confirmed with the owner: the attempt uses the PIC-mode path on the Standard PC HAL (`hal.dll`); the MPS (APIC-mode HAL) route stays supported in theory through the same legacy build with the NT 3.5x import fixes, and is documented as untested on NT 3.5x until an MPS system, or an emulator that starts one, is at hand. Phase 6's drop stands as written: the revival is for Phase 14's systems, not for 2000 and XP. The design is [design record 11](../contributing/design/11-pic-mode.md).

**NT 3.1 is added to the attempt** (owner, 2026-11-22: "yes do it", to the proposal "add NT 3.1 to the Phase 14 attempt, after the PIC-mode path works on 3.51 and 3.5. The import gaps would be checked the same way they were for 3.5x."): NT 3.1 ships no APIC-mode HAL, so the PIC-mode path is its only route, with a build of its own under the NT 3.1 DDK, whose import library lacks five routines beyond the gaps of NT 3.5x; it is taken up after the path works on NT 3.51 or 3.5, and its results are kept in rows of their own. The rows of NT 3.1 written on 2026-11-16 and 2026-11-17 stand as written.

**Before Phase 8's final run** (owner, 2026-11-22: "Phase 14 first, then soak", of the options put to the owner on the order of Phase 14 and the soak, now that a confirming soak after a change to shared code takes one to two hours; that option read "Hold the soak's final run until Phase 14 lands or is closed."): Phase 14 now comes before Phase 8's final run, so the first release waits for Phase 14 to land or to be closed as out of reach. The lines that put Phase 14 after the first release stand as written. Shared code may change where Phase 14 needs it, as little as it can, and the soak runs after.

**WDM image, 2026-11-27:** the default or hosted x86 image now serves
NT 3.1 to 4.0 under a WDM layer answering the 2000-style names
(rdc-winwdm's `WDMHOST.SYS` with its record 0045): WDM 1.10,
`PsGetVersion` major 3 or 4 and the three resolved NT-family names
select class 4, guarded by the arrival look. The PIC path is compiled
in unless `MSI4NT_NO_PIC_MODE`, taken on class 4 with
`KeQueryActiveProcessors() == 1h` and the library's own HAL/local-APIC
reads. WDMHOST needs record 0045, sections 3.1, 3.2 and 3.7 (no release
yet); an older host missing `KeGetCurrentProcessorNumber` is refused.
On one processor a no-op affinity routine is correct. MSI only when
the driver asks through msi4nt's connect; no registry switch.
[Design record 14](../contributing/design/14-one-wdm-image.md) owns
this change; no guest reading establishes it yet (Phase 15). The
legacy results below remain readings of their own build.

| Version | APIC-mode HAL | Library path |
|---|---|---|
| NT 4.0 | `halapic.dll` (MPS Uniprocessor PC), `halmps.dll` (MPS Multiprocessor PC) | fake IRQ, `MSI4NT_CLASSIC_NT` build (Phase 5's attempt) |
| NT 3.5, 3.51 (dropped, 2026-11-17; the row as it was written, reopened below) | an MPS HAL was expected and never confirmed for either version (the former roadmap Q8, not answered for them) | none: no attempt was made then |
| NT 3.5, 3.51 (reopened as an attempt, owner, 2026-11-22: roadmap Phase 14) | NT 3.5: `halmps.dll` ("MPS 1.1 Multiprocessor PC") only; NT 3.51: `halapic.dll` ("MPS Uniprocessor PC") and `halmps.dll` ("MPS Multiprocessor PC"), from each CD (Q8, 2026-11-22). None of the three has started a system in QEMU (below, "NT 3.5 and 3.51: Phase 14's first steps") | the attempt's: none built yet |
| NT 3.1 (dropped, 2026-11-17; the row as it was written, reopened below) | none: its CD (NT 3.1 Workstation, build 511: the files of its `I386` directory and the `[Computer]` list of its `TXTSETUP.INF`) has `HAL.DLL` ("Standard PC"), `HAL486C.DLL` ("Standard PC with C-Step i486"), `HALMCA.DLL` (Micro Channel) and six vendor multiprocessor HALs (`HALSP.DLL`, `HALWYSE7.DLL`, `HALNCR.DLL`, `HALOLI.DLL`, `HALAST.DLL`, `HALCBUS.DLL`), and no MPS HAL (the former roadmap Q8, answered for NT 3.1 on 2026-11-16) | none: only a PIC-mode path could serve it, and none is built (Phase 6 is dropped). Whether its HAL answers a PCI configuration read is not established |
| NT 3.5, 3.51 Standard PC (Phase 14, owner, 2026-11-22) | none: `hal.dll`, the PIC-mode HAL, which their own Setup chooses on a single-processor machine | the PIC-mode path (`MSI4NT_PIC_MODE` with the legacy build; [design record 11](../contributing/design/11-pic-mode.md)); results below, "The PIC-mode path on NT 3.5 and 3.51" |
| NT 3.1 (reopened, owner, 2026-11-22: Phase 14) | none (the row above) | the PIC-mode path, a build of its own (`MSI4NT_NT31`; built 2026-11-22, linked with the NT 3.1 DDK's libraries; run in QEMU the same day, `msgping /own` passing: design record 11, section 11) |
| all | `hal.dll` (PIC) | as the 2000/XP PIC HALs |

**What is known and what needs media** (roadmap Q8 and Q9, looked at
2026-11-11). No installation media of NT 3.1, 3.5, 3.51 or 4.0 was at
hand, only the three DDKs, so:

- *Q8, which HALs NT 3.5 and 3.51 ship and whether NT 3.1 has an MPS
  HAL*: **not answered: media needed.** The answer is in each release's
  Setup file list (`TXTSETUP.SIF` and the HAL list Setup offers), which
  the DDKs do not carry. The rows above stay as they were.
- *Q9, which build serves NT 3.5x and 4.0*: answered in part, from a
  minimal legacy driver built with the Windows 2000 DDK
  (`MSI4NT_CLASSIC_NT`, every public routine referenced, linked
  `/subsystem:native,4.00`) and the import libraries of the NT 4.0
  (4.0.1381), NT 3.51 (3.51.1057) and NT 3.1 DDKs. The image's header
  says operating system version 4.00 and subsystem version 4.00. Its
  imports, and whether each DDK's `NTOSKRNL.LIB` or `HAL.LIB` has the
  name:

  | Import | NT 4.0 DDK | NT 3.51 DDK | NT 3.1 DDK |
  |---|---|---|---|
  | `IoConnectInterrupt`, `IoDisconnectInterrupt`, `KeSynchronizeExecution`, `KeInitializeEvent`, `KeSetEvent`, `KeWaitForSingleObject`, `MmMapIoSpace`, `MmUnmapIoSpace`, `ExFreePool`, `KeGetCurrentIrql` (HAL) | yes | yes | yes |
  | `ExAllocatePoolWithTag`; `KfRaiseIrql`, `KfLowerIrql`, `HalGetBusDataByOffset`, `HalSetBusDataByOffset` (HAL) | yes | yes | no |
  | `PsGetVersion` | yes | no | no |
  | `KeSetSystemAffinityThread`, `KeRevertToUserAffinityThread` | no | no | no |

  So the 2000-DDK legacy build cannot be said to load on NT 4.0 from
  the DDKs alone: the two affinity routines, which the fake-IRQ path
  needs to read the target processor's local APIC ID and to drain
  ([design record 01](../contributing/design/01-fake-irq.md), section
  4), are in none of the three import libraries. An import library
  lists what a DDK lets a driver link to, which can be less than the
  kernel exports (the Windows 2000 kernel exports both although that
  DDK's header does not declare them), so **whether NT 4.0 SP6's
  kernel exports them needs its `ntoskrnl.exe`: media needed.** If it
  does not, an image that imports them does not load there at all, on
  one processor or several: the legacy build would then need a variant
  without the two imports (another way to run on one chosen processor,
  none is designed; or a uniprocessor-only variant, where the current
  processor is the only one). The same caution applies to the other
  rows: `PsGetVersion` is absent from the NT 3.51 DDK's library and
  five more names from the NT 3.1 DDK's, which says what those DDKs
  offer, not yet what those kernels export. If the kernels lack them
  too, the version check needs another route on NT 3.51, and NT 3.51
  and NT 3.1 are builds of their own, as the roadmap already supposed.
  Whether NT 4.0's loader takes an image linked by the newer linker was
  not tried (no guest).

**Since then** (owner, 2026-11-17; the three were taken up again by Phase 14 on 2026-11-22). NT 3.1, 3.5 and 3.51 were dropped,
so the parts of the two questions that concern them are no longer
asked. Q8 has left the roadmap: its answer for NT 3.1 is the row
above, and for NT 3.5 and 3.51 it was never answered. Q9 is about
NT 4.0 only. The NT 3.51 and NT 3.1 columns of the table above stay as
they were read and decide nothing any more; no build under the NT 3.51
DDK or the NT 3.1 DDK is planned. For NT 4.0 the caution above stands,
and settling it is the first step of Phase 5's attempt: to confirm on
an NT 4.0 system that the routines of the library's thread and the
affinity routine exist and behave there. The legacy build's imports
have changed since the table was made (2026-11-17;
[design record 01](../contributing/design/01-fake-irq.md), section
11.8): it imports `KeSetSystemAffinityThread` without
`KeRevertToUserAffinityThread`, which only a `MSI4NT_CALLER_AFFINITY`
build imports, and it adds the thread's routines, none of which is in
the table.

**The first step of Phase 5's attempt** (2026-11-17; from the kits'
headers and import libraries, the medium's file list and Microsoft's
reference pages; nothing was loaded or run on NT 4.0, no guest was
made, and no binary of the system was read). The legacy build's
imports today are the 24 names of `test/build/imports-legacy.txt`.
Against the NT 4.0 DDK (4.0.1381), whose `NTDDK.H` either declares a
name or does not and whose `NTOSKRNL.LIB` and `HAL.LIB` (free and
checked alike) either have it or do not:

| What the legacy build imports | In the NT 4.0 DDK's header and library |
|---|---|
| The thread: `PsCreateSystemThread`, `PsTerminateSystemThread`, `ZwClose`, `KeGetCurrentThread` | yes, all four |
| The reference and dereference by pointer: `ObfReferenceObject`, `ObfDereferenceObject` (the names the Windows 2000 DDK's macros come to) | yes, both (the library also has `ObReferenceObjectByPointer`, `ObDereferenceObject` and `ObReferenceObjectByHandle`) |
| The interrupt: `IoConnectInterrupt`, `IoDisconnectInterrupt`, `KeSynchronizeExecution` | yes |
| The wait and the events: `KeWaitForSingleObject`, `KeInitializeEvent`, `KeSetEvent` | yes |
| `ExAllocatePoolWithTag`, `ExFreePool`, `MmMapIoSpace`, `MmUnmapIoSpace`, `PsGetVersion`; from the HAL `HalGetBusDataByOffset`, `HalSetBusDataByOffset`, `KeGetCurrentIrql`, `KfRaiseIrql`, `KfLowerIrql` | yes |
| The affinity routine, `KeSetSystemAffinityThread` | **no**: not declared, not in the library. Microsoft's reference page gives it as available in Windows 2000 and later |
| `KeQueryActiveProcessors` (the thread's check of the target processor) | **no**: not declared, not in the library. The reference page gives it as available starting with Windows 2000 |

So 22 of the 24 names are in the NT 4.0 DDK and two are not, and the
two are documented as beginning with Windows 2000. An image that
imports them is therefore not expected to load on NT 4.0: a driver
image with an import the kernel does not export is not loaded. That is
an expectation, not a finding: an import library can list less than a
kernel exports (above), and what the kernel of NT 4.0 with Service
Pack 1 exports is not known here. It is shown by starting an image
there, not by reading the kernel, and not with the image `test/build`
makes today: that one is linked for subsystem version 5.00 and its
entry routine always fails, so its failing to start would say nothing
about imports. The probe is specified in
[design record 01](../contributing/design/01-fake-irq.md), section 7,
step 2: a control image and the probe, whose imports are the
control's and the library's 24 together, each list checked by itself.
A probe that fails where the control starts, with no sign of its
entry, shows a failure before the entry and not by itself an
unresolved import: the system's actual error is recorded, and an
import is named as the cause only when a probe without the two names
starts. That 22 names are present says nothing of how those routines
behave on NT 4.0.

What the NT 4.0 DDK does declare and carry in its library (none of
it built or tried, and none of it a drop-in for the two; what each
would have to be shown to do is in
[design record 01](../contributing/design/01-fake-irq.md), section 7):
`KeNumberProcessors`, which is a count of processors and not a mask of
the active ones, and which is a pointer to an 8-bit count before XP
and the count itself from XP (the reference page of
`KeQueryActiveProcessors`), so that one binary for NT 4.0, 2000 and XP
has to read it by the system's version; `ZwSetInformationThread` with
the `ThreadAffinityMask` class, the candidate to investigate for
binding the library's own thread, for which a declared class and a
library entry show that it compiles and links and nothing about when
the thread is on the processor asked for; `KeSetTargetProcessorDpc`
with `KeInitializeDpc` and `KeInsertQueueDpc`, which chooses the
processor a DPC is queued to and does not move a thread (so it cannot
serve the drain, whose point is a processor running at
`PASSIVE_LEVEL`, nor the connect and disconnect). `KeSetAffinityThread`
is in the library and in no DDK header, so it is no candidate. With
one processor none of this is needed: on `halapic` the current
processor is the only one.

The medium at hand is NT 4.0 Workstation with Service Pack 1 (build
1381). Its `I386` directory has `HALAPIC.DLL` and `HALMPS.DLL`, and
its `TXTSETUP.SIF` offers "MPS Uniprocessor PC" and "MPS
Multiprocessor PC" beside "Standard PC" (and "Standard PC with C-Step
i486", "MPS Multiprocessor Micro Channel PC" and the vendor machines),
which confirms the row of NT 4.0 above from the medium. It has both
kernels (`NTOSKRNL.EXE`, `NTKRNLMP.EXE`), and its mass-storage list
names "IDE CD-ROM (ATAPI 1.2)/PCI IDE Controller", the driver a guest
with an added IDE controller would boot from (roadmap Q4, not tried).
The NT 4.0 DDK is at hand as a kit (`bin`, `inc`, the free and checked
x86 libraries; [build and test](../contributing/build-and-test.md)).
The plan of the attempt, and what is not known, is in
[design record 01](../contributing/design/01-fake-irq.md), section 7.

**Since then** (2026-11-21, Phase 5's preparation; from the kits, not
run): every image `test/build` makes was read against the NT 4.0 DDK's
libraries, which confirmed the two names above and found no third for
the legacy build, and the load probe's images were built with the NT
4.0 DDK; the table, what the kits say of the MPS HALs' part and of a
client without Plug and Play, the replacement for the two names on
paper and the first step's run plan are in
[design record 01](../contributing/design/01-fake-irq.md), sections
9.1, 7.1 and 7.2.

**Legacy resource reporting.** Earlier classic builds could only
borrow a private own line. They did not have the WDM detection
reporter. The owner removed the ISA build split on 2026-11-28. The
classic reader can resolve `IoReportResourceUsage` for the claim
when the detection reporter is absent. The ISA pool can use a
valid classic PIC-mode translation on an eligible Standard PC HAL.
Classic NT 3.1 and 3.51 on Standard PC and NT 4.0 SP1 on
`halapic.dll` delivered through automatic claims and reclaimed the
same IRQ in one boot. The classic NT 3.5 ISA route remains unread.
See [Results](../RESULTS.md#automatic-isa-claim-and-msgping-route-overrides).
[Design record 05](../contributing/design/05-extra-interrupt.md)
gives the route and claim checks.

**NT 3.5 and 3.51: Phase 14's first steps** (2026-11-22; roadmap Phase
14, Q8 and Q9 for these two). The media are NT 3.5 Workstation (build
807) and NT 3.51 Workstation (build 1057) as first issued, no service
pack. Their files were read from copies; nothing from them was run on
the host.

*Q8, which HALs ship.* From each CD's `I386` directory and the
`[Computer]` and `[Hal]` sections of its `TXTSETUP.SIF`:

| | NT 3.5 (807) | NT 3.51 (1057) |
|---|---|---|
| APIC-mode HALs | `HALMPS.DLL`, offered as "MPS 1.1 Multiprocessor PC" (`mps11_mp`), with the multiprocessor kernel | `HALAPIC.DLL`, "MPS Uniprocessor PC" (`mps_up`), with the uniprocessor kernel; `HALMPS.DLL`, "MPS Multiprocessor PC" (`mps_mp`), with the multiprocessor kernel |
| Others | `HAL.DLL` ("Standard PC"), `HAL486C.DLL`, `HALMCA.DLL`, and the vendor multiprocessor HALs (`HALAST`, `HALCBUS`, `HALNCR`, `HALOLI`, `HALSP`, `HALWYSE7`) | the same set |

So NT 3.5 has an MPS HAL for a multiprocessor machine only, and NT 3.51
has both, as NT 4.0 has. The strings of all three name the platform
"MPS 1.1 - APIC platform" (`HALAPIC.DLL`: "UP MPS 1.1").

*Q8, whether they start in QEMU* (QEMU 11.1.0, TCG, machine `pc` with
its own firmware, 64 MB, `-cpu pentium` with its local APIC, one and
two processors as sockets; QEMU readings). No NT 3.5x system installed
on an MPS HAL was at hand: the installed NT 3.5 and NT 3.51 systems of
another project's guest tests were made by their own Setup on "Standard
PC" (`hal.dll` and the uniprocessor kernel, compared with the CDs). Each
was used read-only, as the backing file of a qcow2 image of its own
whose system partition had the HAL written over `hal.dll` (and, for
`halmps.dll`, the multiprocessor kernel over `ntoskrnl.exe` and the
CD's own `ntdll.dll`, `kernel32.dll` and `winsrv.dll` over the copies
Setup had modified for one processor, the three files that differ from
the CD): switched installations, as NT 4.0's first `halmps.dll` system
was ([build and test](../contributing/build-and-test.md), "NT 4.0's load
probe"). The backing images' hashes were the same after as before.

| System, HAL | Processors | What the screen and the emulator showed |
|---|---|---|
| NT 3.5, `halmps.dll` | 1, 2 | halts at once: "HAL: APIC not verified", then "HAL: This HAL.DLL requires an MPS versions 1.1 system ... The system is halting". The local APIC and the IOAPIC are as the firmware left them (no redirection entry programmed, the PICs not masked): the HAL stops before APIC mode |
| NT 3.51, `halapic.dll` | 1 | STOP `0x00000050` (`PAGE_FAULT_IN_NONPAGED_AREA`), address `FFBC3014`, a read, `hal.dll` loaded with `HALAPIC.DLL`'s time stamp; by then the HAL has the system in APIC mode (local APIC enabled with spurious vector 1Fh, task priority 41h, the IOAPIC's input 8, the clock, at vector D1h, both PICs masked) |
| NT 3.51, `halmps.dll` | 1, 2 | the same STOP at the same address, with the same APIC state |
| NT 3.51, `hal.dll` (the installed system, a control) | 1 | starts to its logon box with the same local APIC present |

The same STOP at the same address is what the other project recorded
for NT 3.51's text-mode Setup on this emulator with a local APIC; it
installed with the APIC taken out of the processor, so Setup chose
"Standard PC". Neither reading changed with the IOAPIC's version set
to 11h, with the firmware's ACPI tables off, with `-cpu pentium2` or
`pentium3`, with 32 MB, or under `-icount` (each tried on one HAL of
the two systems, not every pairing). The HALs' strings tell "APIC not
verified" apart from "Bad APIC Version", "No IO APIC Found" and the MP
table's checksum and signature errors, so on NT 3.5 the firmware's
table was found and accepted and a check of the local APIC itself
failed. Why, and what NT 3.51's HALs read at `FFBC3014`, is not known:
no HAL was disassembled. So on this emulator no MPS HAL of NT 3.5 or
3.51 starts a system, on one processor or two, and the third step (the
2000-DDK legacy image and the sample driver on such a guest) was not
run. Not tried: another machine type or firmware, and an installation
whose own Setup chose an MPS HAL (NT 3.51's Setup stops with the same
STOP on this emulator when it has a local APIC).

*Q9 for NT 3.5x, which build serves them.* The legacy build's 24
imports (`test/build/imports-legacy.txt`), checked by reading the
export tables of the CDs' `NTOSKRNL.EXE` and `NTKRNLMP.EXE` and of
`HAL.DLL`, `HALMPS.DLL` and `HALAPIC.DLL` (the files were read, not
run). The two kernels and the HALs of each version export the same
names of the 24:

| Import | NT 3.5 | NT 3.51 |
|---|---|---|
| the five HAL names (`HalGetBusDataByOffset`, `HalSetBusDataByOffset`, `KeGetCurrentIrql`, `KfRaiseIrql`, `KfLowerIrql`) | yes | yes |
| `ExAllocatePoolWithTag`, `ExFreePool`, `IoConnectInterrupt`, `IoDisconnectInterrupt`, `KeGetCurrentThread`, `KeInitializeEvent`, `KeNumberProcessors`, `KeSetEvent`, `KeSynchronizeExecution`, `KeWaitForSingleObject`, `MmMapIoSpace`, `MmUnmapIoSpace`, `ObfDereferenceObject`, `PsCreateSystemThread`, `PsTerminateSystemThread`, `ZwClose`, `ZwSetInformationThread` | yes | yes |
| `ObfReferenceObject` | **no** | **no** |
| `PsGetVersion` | **no** | **no** |

Two gaps, the same on both, and each with a route the kernels do
export (proposals, nothing built):

- `ObfReferenceObject` (the reference by pointer on the library's
  thread): `ObReferenceObjectByPointer(thread, 0, *PsThreadType,
  KernelMode)`, both exported by NT 3.5 and 3.51 (and documented on
  NT 4.0, 2000 and XP), under the header's NT 3.5x macro; the
  dereference stays `ObfDereferenceObject`, which both export.
- `PsGetVersion` (the legacy build asks it only whether the system is
  Vista or later): no call. A build for NT 3.5x is never on Vista, so
  under the macro the system is taken as "NT before Vista" without
  asking. If one image is to serve NT 3.5x and NT 4.0 to XP alike,
  the version would come from elsewhere: `NtBuildNumber` is exported
  by NT 3.51 and not by NT 3.5, so it is no route for both; the
  registry's `CurrentVersion` is one for the owner to weigh.

The samples' legacy driver adds its own imports
(`src/samples/platform/nt-legacy/imports-glue.txt`): the compiler's
helpers `_allmul`, `_aulldiv` and `_aullrem` are exported by neither
version, and `InterlockedExchange` not by NT 3.5 (NT 3.51 has it; NT
3.5 exports `Exfi386InterlockedExchangeUlong` and
`Exi386InterlockedExchangeUlong`). A sample for NT 3.5x would do its
64-bit arithmetic with routines the kernels export
(`RtlExtendedLargeIntegerDivide`, `RtlEnlargedUnsignedDivide` and
`RtlExtendedIntegerMultiply` are exported by both) or without 64-bit
division, and take its exchange inline. Whether these loaders take an
image whose header says version 4.00 is not known.

**The PIC-mode path on NT 3.5 and 3.51** (2026-11-22; [design record
11](../contributing/design/11-pic-mode.md), section 10, which has the
detail; QEMU readings, each system run twice). On NT 3.51 and NT 3.5 as
their own Setup installed them on "Standard PC", with the processor's
local APIC left enabled by the firmware: the legacy sample driver built
for NT 3.5x with the PIC-mode path loads (an image marked 4.00 is taken),
and **`msgping /own` connects through msi4nt on the line's vector `3Ah`
(IRQL 17) and passes, 1000 of 1000, on both**, as does `/own
/nofallback`. In those runs plain `msgping` was refused on the shared line and fell back
to INTx, which passes on NT 3.51 and fails on NT 3.5 (the sample's routine
entered twice for each interrupt of the line, not the library's path).
**Since then** (2026-11-22, the same record and section): runs of 20000
triggers pass on NT 3.5 and NT 3.1; **NT 3.51 loses a message now and
then** (one in several thousand; its HAL dismisses a message that comes
while the IRQL is at or above the line's and does not dispatch it again,
inferred), the connection then quarantined; a recovery is proposed for
the owner. **Stated plainly after the soak** (owner, 2026-11-22: "Keep, state it plainly"; [design record 02](../contributing/design/02-sample-drivers.md), section 6.6): within 48 to 3,840 messages with the disk busy, then no interrupt until the restart. **Decided: allowed, the loss documented** (owner, 2026-11-22: "Allow it, document the loss", to the question "MSI4NT on NT 3.51 (PIC-mode path): about one message in several thousand is lost (the NT 3.51 HAL seems to drop a message arriving while it is busy; NT 3.5 and 3.1 don't). The teardown catches it and quarantines. What should the first release do on NT 3.51?"; the option read: "Connect works on 3.51; the loss and quarantine are documented limits."): the
connect works on NT 3.51 and the loss and its quarantine are documented
limits ([API](../using/api.md), `MSI4NT_PIC_MODE`;
[integration](../using/integration.md); [results](../RESULTS.md)); a
client that must not lose an interrupt there keeps its line interrupt.
**Since fixed** (2026-11-22; [design record
11](../contributing/design/11-pic-mode.md), sections 14 and 15): NT
3.51's HAL drops a deferred interrupt of a line connected
level-sensitive; a PIC-mode connection is now connected `Latched`, and
for a line the client itself connected level-sensitive earlier in the
boot the library's thread ends a dropped message late (owner,
2026-11-22: "Update docs; build recovery (Recommended)"); in QEMU every
message is delivered.
**NT 3.1 passes** (`/own` 1000 of 1000, 20000 of 20000), with
the NT 3.1 build. NT 4.0 on the Standard PC HAL passes `msgping /own`
with the path as well (not a Phase 14 system).

**NT 3.1: the imports, read** (2026-11-22; Phase 14, the NT 3.1 part
added by the owner that day; read, not run). The export tables of NT 3.1
Workstation's (build 511) `NTOSKRNL.EXE` (618 names) and `HAL.DLL` (69
names, the Standard PC HAL), copies of the CD's files read as data,
against the imports of the NT 3.5x build of the legacy sample driver
(`out\samples\nt35\msgsmpl.sys`: the library's 24 names of
`imports-legacy35.txt` and the driver's 16 of `imports-glue35.txt`).
Thirty-two are exported; eight are not:

| Not exported by NT 3.1 | Whose | What NT 3.1 exports instead | Proposed replacement (nothing built) |
|---|---|---|---|
| `ZwSetInformationThread` | library (the thread's binding) | `NtSetInformationThread` | none needed on the PIC-mode path, which takes one processor only: an NT 3.1 build does not bind its thread |
| `ExAllocatePoolWithTag` | library | `ExAllocatePool` | `ExAllocatePool` under the NT 3.1 build |
| `KfRaiseIrql`, `KfLowerIrql` | library (the HAL's) | `KeRaiseIrql`, `KeLowerIrql` (the HAL's) | what the NT 3.1 DDK's headers name: `KeRaiseIrql` and `KeLowerIrql` |
| `HalGetBusDataByOffset` | library (configuration reads) | `HalGetBusData` (from offset 0) | `HalGetBusData` of the first bytes up to the offset wanted, under the NT 3.1 build; whether NT 3.1's HAL answers a PCI configuration read at all is not established |
| `HalSetBusDataByOffset` | library (configuration writes) | none: the HAL exports no write of bus data | no HAL route: configuration mechanism 1 (ports `CF8h` and `CFCh`) at `HIGH_LEVEL`, either the client's own access routine (`MSGIRQ_CONFIG_ACCESS`, the route the API already has) or the NT 3.1 build's own |
| `IofCompleteRequest` | sample | `IoCompleteRequest` | what the NT 3.1 DDK's headers name |
| `HalAssignSlotResources` | sample | none | the driver reads the function's BAR and interrupt line itself and reports them with `IoReportResourceUsage` (exported) |

Exported by NT 3.1 and so no gap: `ObReferenceObjectByPointer` and
`PsThreadType` (the NT 3.5x build's replacements), `KeNumberProcessors`,
`HalGetInterruptVector`, `HalTranslateBusAddress`, the thread's and the
interrupt's routines. Not exported, as on NT 3.5x, and already replaced
there: `PsGetVersion`, `ObfReferenceObject`, `InterlockedExchange` and
the compiler's 64-bit helpers. The NT 3.1 build is made only after the
PIC-mode path has delivered a message on NT 3.51 or 3.5 (owner,
2026-11-22).

## OEM and other HALs

NT 3.1 to 4.0 also shipped OEM HALs for specific machines (`halast`,
`halcbus`, `halmca`, `halncr`, `haloli`, `halsp`, `halwyse7` and others),
and 2000/XP accept vendor HALs. They are **outside the release matrix**:
none runs on QEMU `q35`, and their interrupt-controller programming is not
documented in the references the project builds from. On such a HAL the
library decides at run time by the same detection as everywhere
([design record 01](../contributing/design/01-fake-irq.md), section 1): an
APIC-mode result takes the fake-IRQ path, anything else refuses with
`MSGIRQ_STATUS_HAL_UNSUPPORTED`, and the detection is designed to refuse
when it cannot classify the HAL. "Every HAL" in the project's scope means
every HAL in the two tables above.

Setup on these versions installs an MPS HAL when it finds an MP table and
`hal.dll` otherwise, and the choice can be forced at Setup. Which HAL each
test image ends up with is checked with `msginfo`, not assumed.

## What ACPI does and does not affect

ACPI is irrelevant to MSI; **APIC mode** is what matters. ACPI only
influences:

- which HAL Setup picks;
- where LAPIC IDs come from (MADT against MP tables) - the library does not
  care, because it reads the ID register (LAPIC base + `20h`) on the bound
  CPU ([MSI background](background.md), "The local APIC");
- INTx routing (`_PRT`): MSI signalling needs none of it, but on the
  fake-IRQ path it decides which line, vector and IOAPIC pin the device is
  given, and so whether the library has a private pin to borrow (roadmap
  Q11) and what the client falls back to;
- S3/S4, which connections survive through the client's `MsgIrqReArm`
  ([design record 01](../contributing/design/01-fake-irq.md), "Resume").

## Where the vector can come from

The message needs an IDT vector held by a connected interrupt object.
On the fake-IRQ path connect tries the device's own INTx line when
device-exclusive or asserted private, then uses an existing claim or
claims ISA if that route is unavailable. `ISA_LINE` skips the own line
and `NO_ISA` skips claims. An eligible older NT PIC-mode HAL uses the
same order with its PIC vector checks. A client can explicitly request
the IOAPIC pool above 23. Earlier tables used the policy before
2026-11-28. The later readings include ISA delivery on NT 3.1 and
3.51 Standard PC and NT 4.0 SP1 `halmps.dll` under WDMHOST.
NT 3.1 under WDMHOST also passed on the device's own line.
The WDM test driver
passed all nine automatic claim lifecycle checks on IRQ 3 on XP SP3
x86 (`halmacpi.dll`, one CPU, MSI4HLPR running) and XP x64 SP2 (ACPI
x64, one CPU).
[Route results](../RESULTS.md#automatic-isa-claim-and-msgping-route-overrides)

On stock 98 SE and ME in QEMU on 2026-11-28, the WDM sample started
and `msgping` reported mode `none` and `INTx fallback`, delivered 1,000
of 1,000 interrupts and printed `RESULT FALLBACK PASS`.
[Guest readings](../RESULTS.md#windows-98-se-and-me-intx-fallback)

**Inputs 16 to 23 are not offered as a source of the vector, and inputs
above 23 only on the client's request** (measured
2026-11-11 in QEMU; the detail is
[design record 05](../contributing/design/05-extra-interrupt.md), section 5,
"IOAPIC inputs above 15"):

- **Inputs 16-23** (the PCI inputs of the first IOAPIC): rejected. The PnP
  arbiter grants a claim on them even where the ACPI routing assigns the
  input to a device that has no driver, so a grant proves nothing about
  what is wired there; and the HAL programs them level-triggered, active
  low, so anything holding one low re-fires without end.
- **Inputs 24 and up** (a second IOAPIC, or a wider one): measured, and
  available as a pool the client must explicitly request. On 2000 SP4
  and XP SP3 with the ACPI Multiprocessor HAL, with a
  second 24-input IOAPIC and with one IOAPIC of 120 inputs, both systems
  start; on the inputs tried a claim is granted (under InterfaceType
  `PCIBus` only), the input is translated and connects, and an input
  that does not exist is not translated (reporting one anyway is
  refused on XP and stops 2000 with a second IOAPIC, so the library
  must never report an input the HAL did not translate). The trigger
  follows the connect:
  level-triggered, active low for a level-sensitive connect,
  edge-triggered, active high for a latched one.
- **What the firmware declares, Windows records** (measured
  2026-11-11 in QEMU with test devices in the ACPI tables at boot). A
  device described there with an interrupt above 23 got a devnode on
  2000 and XP with no driver given, with the interrupt in its boot and
  possible configurations under `Enum` (interface type `PNPBus`, level
  and vector the input's number, intact above 23), and the arbiter
  refused a claim on that input. A device the firmware reports as not
  present, by a fixed `_STA` or one that depends on `_OSI`, leaves no
  devnode, no key and no reservation. So the registry walk the ISA
  picker already makes can exclude the declared inputs with no AML
  reader; what it cannot see is an input fed by something no device
  declares (the chipsets with a 120-input IOAPIC list general-purpose
  I/O and eSPI among those inputs' sources; not measured), a device
  hidden from this Windows but left enabled, and a PCI interrupt the
  firmware routes to such an input for a device that has no driver or
  is not there yet (the reason inputs 16-23 are rejected; the emulator
  routes nothing above 23). A
  latched claim bounds what any of them can do: an input held asserted
  makes one entry, the listen rejects one that fires during the claim,
  and the brake stops the client's routine being called for one that
  fires later (all three measured on an upper input, record 05,
  section 3.5); a source fast enough to occupy the processor is not
  answered. That is on x86. On XP x64 (measured in the same emulator)
  the claim, the connect and the messages work alike, but an edge on
  an input claimed this way never reached a connected routine: the
  processor took it at the claim's vector and the system dismissed
  it, so there the listen and the brake see nothing; an ISA input's
  edges are handed over on XP x64 as on x86. Traced from the emulator's
  side, the library's message and a pulse of the claimed input reach
  the processor as the same interrupt (vector, processor, edge, the
  interrupted context), and only the message is followed by the
  client routine's work: the traces show no difference in delivery,
  the system's dismissal is inferred, the cause unknown, and the
  library does not refuse the pool there (owner, 2026-11-11). A PCI
  slot the firmware routes to an input above 23 is not seen by the
  pool: in the emulator a device started there after a claim of that
  input was refused (problem code
  12) until the restart (record 05, section 2.9). The pool built on these terms is record 05, section
  2.9: the inputs above 23 that no devnode configuration names, on any
  IOAPIC, after the ISA pool and only when the client asks for it,
  always exclusive and latched.
- **A translation is not free on these HALs** (measured 2026-11-11 on
  2000 SP4 and XP SP3 `halmacpi` with a 120-input IOAPIC).
  `HalGetInterruptVector` gives an input that has no vector yet one
  for the rest of the boot, from the priority bands the HAL keeps for
  devices. Asked for all 96 upper inputs, the HAL ran those bands
  over: from the 76th new input on XP and the 91st on 2000 it gave
  vectors of the next band up under the old band's IRQL, and from then
  on it returned, for vectors it had given before, an IRQL one lower
  than before; an interrupt connected on such a pair was entered
  inside its driver's raised-IRQL section, and the 2000 guest hung.
  The IRQL the HAL returns is otherwise the vector's priority class
  less one on x86 (the class itself on XP x64), for the ISA
  translations of every leg as for the upper ones. So the library
  translates an upper input only when it is about to report it, lets a
  driver have at most its budget (16 unless it sets 1 to 32) of
  different ones translated in a boot, charged in a volatile key of
  the driver's own so that a reload does not give them back, uses no
  translation whose vector and IRQL do not agree in either pool, and
  translates a claim's interrupt again at every connect (record 05,
  section 2.9, "A translation allocates").

## Test coverage this implies

Every row of the two tables above is meant to be its own installation,
on its own image, for every OS in scope (the images run on 2026-11-17
are not all that: "What the switched images are, and are not", above): for 2000 and XP that is six
images each (the two ACPI HALs, the two MPS HALs, `hal.dll` and
`halacpi.dll`), and for NT 4.0, for Phase 5's attempt and if that keeps
it, the MPS HALs and `hal.dll` ([build and test](../contributing/build-and-test.md), "Virtual
machines"). The PIC
images prove that the library refuses cleanly with
`MSGIRQ_STATUS_HAL_UNSUPPORTED`
([build and test](../contributing/build-and-test.md)).

# MSI4NT Monitor (demo)

MSI4NT Monitor shows msi4nt at work in a window: a small driver takes one
USB 3 (xHCI) controller, connects the controller's interrupt through
msi4nt as a message-signaled interrupt, and counts what arrives; a
program lists each such controller with its vector, its interrupt count
and rate, and makes it interrupt on request. It also lists what every
driver's copy of msi4nt has published about its connections, with or
without the demo driver, so it is a tool for a driver writer whose own
driver uses msi4nt ("What the window shows"). The demo driver is a
demonstration, not a USB driver: while it is installed, the controller
it was given runs no USB device at all.

> **Warning.** The demo's driver matches every USB 3 (xHCI) controller.
> Once it is installed, Windows 2000 and XP may give it to other xHCI
> controllers of the machine too, without asking - any that has no better
> driver, including one plugged in later: the install leaves Windows a
> copy of the INF and an entry that names the demo for every xHCI
> controller, and both stay after an Uninstall until they are deleted
> ("Removing it", step 2). Every controller that gets it
> stops running USB devices until the demo is removed and the controller
> has its own USB 3 driver again ("Removing it", below). Do not use the demo on a machine whose keyboard or mouse is on
> an xHCI controller.

## What is in it

All of it is under `src/samples/demo/` and is MPL-2.0-licensed, as every
sample is ([legal and provenance](../contributing/legal-provenance.md)).

| File | What |
|---|---|
| `nt-wdm/msgdemo.c` | `msgdemo.sys`, the WDM driver for Windows 2000 and XP: the default build with `MSI4NT_NO_NATIVE`, following [integration](integration.md), "WDM drivers" |
| `nt-wdm/msgdemo.inf` | its INF, with a models section for amd64 (below, "Installing the driver") |
| `nt-wdm/msgclean.cmd` | deletes what the install left Windows (XP; "Removing it", step 2) |
| `common/msimon.c` | `M4NMON.EXE`, the program (ANSI) |
| `common/msimon.h` | what the driver and the program say to each other |
| `common/msilog.h` | the event history's reader and texts (msi4nt's history: [design record 08](../contributing/design/08-event-history.md)) |
| `common/msxhci.c`, `msxhci.h` | the little of the xHCI specification the driver needs (below, "How the demo drives the controller") |
| `test/msxtest.c` | a host test of `msxhci.c` against a model of a controller |
| `test/msnaptest.c` | a host test of the program's reading of msi4nt's published snapshot (`msimon_nt_parse` in `common/msimon.h`) and history (`common/msilog.h`) |
| `build.cmd` | builds all of it, for x86 and for amd64 (`[x86|amd64|all]`) |

## Building

With the kits of [build and test](../contributing/build-and-test.md),
"Toolchains" (Visual C++ 6.0 in `MSVC6_ROOT`, the Windows 2000 DDK in
`DDK_ROOT`; `build.cmd x86` needs only these, `amd64` and the default
`all` also need WDK 7.1 in `WDK71_ROOT`):

```
src\samples\demo\build.cmd
```

builds `msgdemo.sys` (as `src/samples/msgtest/build.cmd` builds the
test driver, and checks that the library's signature is in it),
`M4NMON.EXE` (ANSI, static run-time, nothing beyond `KERNEL32`,
`USER32`, `GDI32`, `COMCTL32` and `ADVAPI32`), and the host tests, which
it runs. The driver is built in msi4nt's default configuration and
checks at compile time that the program's copy of the snapshot is the
library's.
The results are in `out\demo\`; `out\demo-qemu\` holds a test build
for the project's own test machines
([build and test](../contributing/build-and-test.md)).
`build.cmd host` builds and runs the host tests alone.

`build.cmd amd64` builds the driver and the program for Windows XP x64
with WDK 7.1 (`WDK71_ROOT`, default `tools\WinDDK71`), from the same
source, into `out\demo\amd64\` and `out\demo-qemu\amd64\`; the INF is
the same file, whose `Models.NTamd64` section is the one XP x64 reads
(owner, 2026-11-23: "Add amd64 build (Recommended)"). `build.cmd x86`
builds the x86 pair and `build.cmd all` (the default) both.

On Windows 2000 and XP with a PIC-mode HAL ("Standard PC"), the window
shows the library's answer, "Windows does not run an APIC HAL here, so
there is no MSI (HAL_UNSUPPORTED)".

## Installing the driver

The x86 demo needs the [MSI4HLPR.SYS lookup helper](../../src/helper/README.md).
Build it from the same source version and follow the standalone install
instructions in the helper INF on the demo system before installing the
demo driver. The amd64 build resolves routines directly.

`msgdemo.inf` matches the xHCI class code (`PCI\CC_0C0330`) as a
compatible ID, so it fits every xHCI controller; a driver written for the
controller ranks above it. (Windows XP's Have Disk list does not offer a
model whose ID matches nothing on the device, so the INF cannot use an ID
no device reports, as the 98 / ME one does, and no INF entry was found
that keeps Have Disk working while stopping Windows from choosing the
driver later.) **Before installing it, read the warning at the top of
this page.** The user gives it to one controller by hand:

1. Device Manager: the controller (with no driver it is "Universal
   Serial Bus (USB) Controller" under "Other devices") > Update Driver,
   or the Found New Hardware wizard that Windows opens for it.
2. XP: "No, not this time"; "Install from a list or specific location
   (Advanced)"; "Don't search. I will choose the driver to install."; the
   type "System devices"; **Have Disk**, the folder with `msgdemo.inf`.
   2000 (Device Manager > the controller > Properties > Driver > Update
   Driver): Next; "Display a list of the known drivers for this device so
   that I can choose a specific driver"; the type "System devices";
   **Have Disk**, the folder with `msgdemo.inf`.
3. Pick "MSI4NT Monitor demo (USB 3 xHCI controller)", Next, Finish. The
   driver starts at once; the device is then under "System devices".

**Windows keeps the INF once it has installed it** (as `oemNN.inf` in
`%windir%\inf`), and because the INF matches the class code it also adds
a CriticalDeviceDatabase entry,
`HKLM\SYSTEM\CurrentControlSet\Control\CriticalDeviceDatabase\pci#cc_0c0330`,
whose `Service` is `msgdemo`. From then on Windows gives the demo by
itself, with no question, to any other xHCI controller that has no better
driver, including one plugged in later. Each such
controller's USB ports stop working; they work again once the demo is
removed and the controller has a USB 3 driver of its own ("Removing it",
below). While it is installed the demo also
replaces the chosen controller's previous driver. **Do not use it on a
machine whose keyboard or mouse is on an xHCI controller.**

### PinPrivate

On 2000 and XP the demo tries the controller's own line first when
it is device-exclusive or the driver asserts that it is private. Most
PCI lines are marked shared. For a shared or missing line, or after
an own-line route refusal, the demo tries an ISA claim. It makes
the claim explicitly so it can log why each IRQ was taken or refused,
and releases it after disconnect.

When the driver key's `PinPrivate` is 1, the demo tries the line
as private. The key is
`HKLM\SYSTEM\CurrentControlSet\Control\Class\{4D36E97D-E325-11CE-BFC1-08002BE10318}\nnnn`;
its `MatchingDeviceId` is `pci\cc_0c0330` and the INF writes 0.
Set it only when no other device shares the controller's IRQ (Device
Manager > the controller > Resources), then disable and enable the
device, or restart. See [integration](integration.md#choosing-the-interrupt-route)
for the library flags and automatic claim.

### A controller with no interrupt line

Some machines' firmware gives a built-in xHCI controller no INTx line at
all (laptops of 2012 with an Intel 7 Series chipset): XP would leave the
device at Code 12. On XP the driver therefore adds, after the
configuration Windows offers, a copy of it without the interrupt, so the
device starts with no line where Windows can give none (a controller that
has a line still gets it). With no line the demo goes straight to its ISA claim. It scans the
ISA pool in the default order, listens for quiet and connects on the
claimed IRQ's vector with `MSGIRQ_CONNECT_FLAG_ISA_LINE`. It releases
its claim at stop or removal after disconnect.
`PinPrivate` plays no part there. A claim the library keeps for the boot
(`CLAIM_KEPT`) fails the device's start and keeps the driver loaded until
Windows restarts (MSI4NT Monitor's clients list shows it as "claim kept for
the boot"). When the
claimed IRQ fires too often without the controller, the library's brake
stops it; the driver then stops the controller and gives the claim back,
and the window says so. On Windows 2000 the configuration is passed on as
it is (a 2000 ACPI HAL asked to route an interrupt the firmware has none
for can stop the machine), so such a controller does not start there.

For a test on a machine whose controller has a line, `NoLineTest` = 1
(DWORD) in the driver's key, then a restart, makes the XP configuration
the copy alone: the controller starts with no line and the claim is used.

## What the window shows

One row per controller the driver has started:

| Column | Meaning |
|---|---|
| Demo controller | the maker, from the PCI vendor ID (Renesas, NEC, ASMedia, VIA, Etron, Fresco Logic, Intel, AMD, QEMU; else "USB 3"), and vendor:device ID |
| Location | PCI bus:device.function |
| Type | `MSI` or `MSI-X`, the kind of message msi4nt connected; `-` when none |
| Vector | the interrupt vector the message raises (the low byte of its data, hexadecimal): on 2000 and XP the vector of the controller's own line, or of the claimed ISA IRQ |
| Interrupts | how many times the controller's interrupt was taken (one interrupt may carry several events) |
| Per second | interrupts in the last second |
| Last cause | the event of the last interrupt: "Command completion" (Fire interrupt's No Op), "Port change (port n)", or "Other" |
| Status | "Running", "Running (ISA IRQ n claimed)", "Running (no interrupt line from the firmware: ISA IRQ n claimed)", each with "; MESSAGES LOST" when a message did not arrive, or why not (below) |

Under the list, the selected row (else the first) in full: the status,
the message's address and data, and the counts that tell a delivered
message from a lost one: the No Op commands sent, completed and still
waiting; the interrupts taken, the calls of the driver's interrupt
routine and those that were not for this controller; the port changes and
other events; and "messages lost": the times the driver found an event
the controller had written waiting in its event ring at two looks in a
row (a quarter of a second apart) with no interrupt between them. The
driver looks on its own timer whenever it is connected, with the window
open or not (the window only reads its counts), and the same look acts on
a tripped brake. With a
claimed IRQ it adds the IRQ and how often its vector was entered, and how
many of those entries were not the controller's. When the controller is not running it shows what msi4nt
reported about its MSI and MSI-X capabilities. Without the demo driver
the list stays empty and says "The demo driver runs on no controller:
the view below needs no demo driver."

Publication is enabled on NT 3.1 to 4.0 too, both class 4 under any
eligible WDM layer and the legacy build (owner, 2026-11-27), unless
`MSI4NT_NO_PUBLISH`. The monitor reads the same snapshot and history keys
there; guest readings on NT 3.1, 3.5, 3.51 and 4.0 are still owed under
rdc-winwdm and with the legacy build alone. This is not yet a claim that
the monitor's reading has been shown on those guests.

**msi4nt clients.** msi4nt has no machine-wide core: each driver carries
its own copy. A copy that publishes its state
([design record 07](../contributing/design/07-published-state.md))
writes one snapshot per PCI function it has worked on to the volatile
registry, `HKLM\HARDWARE\msi4nt-state\<copy>\<bus>_<dev>_<func>`, at
each connect, disconnect, re-arm, claim and release; the window reads
those, for every driver, and needs no demo driver for it. The list has
one row per function and copy:

| Column | Meaning |
|---|---|
| Function | PCI bus_device_function |
| Copy | the copy's identity (the address of its data), and the driver's name when an explicit `MsgIrqIsaClaim` named it ([record 07, section 5](../contributing/design/07-published-state.md#5-sources-of-the-fields)). An automatic claim publishes no driver name |
| State (as reported) | "connected", "live, not proven safe", "disconnected", "quarantined", ..., and the claim: "claimed", "claim kept for the boot", "claim released"; "incomplete:" before them when the snapshot says it may be missing earlier calls (below) |
| Source | where the interrupt comes from: "own line" and its vector, "ISA IRQ" or "upper input" and its number ("joinable" when shared), "native" |
| Type, Vector, IRQL | the message, and the vector and IRQL as msi4nt's connect gave them to the driver (the HAL's numbering: on XP's ACPI Multiprocessor HAL 183h for a message whose data is 0083h, which the demo's row shows as 83h) |
| Last call | the last call ("connect", "disconnect", "re-arm", "ISA claim", "ISA release") and its status in capitals with its number |

Under the list, the selected row in full, which begins "Function ...,
copy ..., as last reported": the snapshot's number and the copy's load
time, the state, the last call's status in words with its detail (an
`NTSTATUS`, a configuration offset or a physical address), the HAL's
reason when there is one, the source, the members of a shared claim, the
message's address and data, the upper inputs charged and the budget at
the last claim (that attempt's, even when it failed),
the calls to the driver's routine and those it said were not for it (or
"calls not counted"), and the msi4nt version of that copy. Above the
list, for each driver with an upper-pool ledger, how many upper inputs
are charged to it for the boot.

**The history.** A copy that keeps its event history
([design record 08](../contributing/design/08-event-history.md))
writes it beside its snapshots, as one value of its copy key. The
detail under the list ends with "History (n lost):" and the selected
function's last three events with the copy's own, each as "#sequence,
how many seconds before the copy wrote the history (not before the read): what happened, with the function"
("-" for the copy's own events; a connect with its vector, IRQL, message
type, source and
the checks it passed; a refusal with its status and detail; a claim and
its reasons by IRQ; the brake; "not mine" answers; a re-arm "and n
more" when repeats were folded), only when the history and the
snapshot are of the same load of the driver; otherwise it says that the
copy's history is of another load, or "No history (the driver's msi4nt
is older, or is built without it)". "Copy all" adds each copy's whole
history, one line per event, after the snapshots. The history, too, is
what the copy last wrote: events at interrupt time reach the registry
at the driver's next msi4nt call.

**What is published is what each copy last reported**, not a live view:
a driver that stopped without disconnecting, or a write that failed,
leaves its last snapshot, and the counts are as of that snapshot. A
copy built not to publish (`MSI4NT_NO_PUBLISH`),
an older msi4nt, or a driver that has not connected writes no snapshot;
that is normal, and the window then says "No published msi4nt state
(normal, not an error): the client's msi4nt is older, is built not to
publish, or has not connected." A copy with the history that has only
started has written its history and no snapshot: the window then says
"No published snapshot yet (normal, not an error)", and such a copy has
a row of its own after the snapshots' rows (function "-", state
"started (history only)", its number of events), whose detail is its
last events.

**An incomplete snapshot** is one the library marked so: its table of
32 functions per copy was full, so this function's earlier calls may
not be in it, and its state, claim and route may be missing what they
did. The window shows it as "incomplete: ..." in the list, and its
detail says "INCOMPLETE (earlier calls may be missing; not the whole
state):" before its state. Treat it as a record of the last call only.

**Copy all** puts the whole view as text on the clipboard ("The whole
view is on the clipboard."): a heading with the date and the Windows
version, every demo controller in full, every client snapshot in full,
and each demo driver's own log: its last 64 lines, each with the time
("hh:mm:ss.mmm"), what happened and a number - the start, the claim and
every ISA IRQ's reason, the vector, each Fire, each change of the
interrupt count, a lost message, the stops. `M4NMON /save <file>` writes
the same text to a file without showing the window. That text is what to send with a report of something that does
not work. The window reads everything again four times a second and redraws only
what changed, so it does not flicker.

A status other than "Running" names the step that stopped the start and
the library's own status in capitals:

| Status | Meaning |
|---|---|
| The controller's IRQ may be shared: set PinPrivate to 1 if it is not (`NO_VECTORS`) | The driver tried an ISA claim after the own-line refusal and could not obtain a usable ISA vector. Set `PinPrivate` only if the line is private. See "PinPrivate" above |
| The firmware gave this controller no interrupt line, and no free ISA IRQ could be claimed for it (the driver's log names each IRQ's reason) (`NO_VECTORS`) | "A controller with no interrupt line", above; Copy all shows the reasons |
| The claimed ISA IRQ fired too often without the controller, so msi4nt stopped it (`BRAKED`) | the brake of record 05, section 2.7; what the driver then does is section 2.5 |
| Windows does not run an APIC HAL here, so there is no MSI (`HAL_UNSUPPORTED`) | Windows 2000 or XP is running a PIC-mode HAL, where msi4nt declines MSI |
| The controller has no MSI or MSI-X (`NO_MSI_CAP`) | the card offers no message-signaled interrupt |
| The BIOS did not hand the controller over (4, ...) | the firmware kept the controller (USB legacy support) |
| The controller did not stop / did not finish its reset / stayed not ready | the controller did not answer as the xHCI specification says; the number after it is the register read |
| Stopped for standby: disable and enable the device to restart it | the demo does not resume after standby |

A connect that fails with `IN_USE` or `CONFIG_ACCESS`, and a claim that
fails with `IN_USE`, `CLAIM_KEPT` or `BRAKED`, fail the device's
start (Device Manager shows it as not working, and the window has no row
for it), as [integration](integration.md) requires. Every other failure
leaves the device started, so that the window can say why: a controller
the demo had halted and reset stays so; one the firmware kept, or that
did not halt or reset, is not written again.

## On a real computer

- **A card:** any PCI Express USB 3 card (an xHCI controller with MSI or
  MSI-X) in a machine that runs Windows 2000 or XP with an APIC-mode HAL.
  Renesas (NEC) uPD720201 / uPD720202, ASMedia ASM1042 / ASM1142 and VIA
  VL805 cards are common; the demo uses only what the xHCI specification
  guarantees, so another maker's card should work too.
- **The driver:** as "Installing the driver" above, on the card's
  controller only; leave the keyboard and mouse on another controller or
  on PS/2. Check the card's IRQ in Device Manager; set `PinPrivate` only
  when no other device shares it.
- **What the window should show:** the card's row with Type `MSI` (or
  `MSI-X` on a card that has only that), Status "Running"; each **Fire
  interrupt** adds one to Interrupts with Last cause "Command
  completion", and plugging a USB device into the card adds a port
  change.
- **A built-in controller with no interrupt line:** as above, "A
  controller with no interrupt line"; on such a controller every
  message comes in on the claimed ISA IRQ's vector. The counts under
  the list, and the driver's log in Copy all, say for each Fire whether
  its message arrived.
- **If it does not:** send the window's text (Copy all, or
  `M4NMON /save <file>`) with the card's maker and model, the machine's
  board and the HAL (Device Manager > Computer).

## Removing it

To remove the demo and get the USB ports back:

1. Device Manager > System devices: for **every** "MSI4NT Monitor demo
   (USB 3 xHCI controller)" entry, Uninstall (or Update Driver and choose
   the controller's own driver, for example xHCI98's).
2. Delete what the install left Windows. Without this step Windows
   gives the demo again to the next xHCI controller it finds.
   - The CriticalDeviceDatabase entry: in regedit,
     `HKEY_LOCAL_MACHINE\SYSTEM\CurrentControlSet\Control\CriticalDeviceDatabase\pci#cc_0c0330`,
     **only when its `Service` value is `msgdemo`** (another driver's
     entry there belongs to that driver: leave it).
   - The demo's INF in `%windir%\inf` (a hidden folder): the `oemNN.inf`
     whose text names `msgdemo`, and the `oemNN.pnf` of the same number.

   On XP, `msgclean.cmd` (next to `msgdemo.inf` in `out\demo`), run as an
   administrator, does both, deleting each only when it is the demo's;
   `msgclean.cmd check` deletes nothing and lists what is still there.
   Windows 2000 has no `reg.exe` unless its Support Tools are installed:
   there, use regedit and Explorer as above.
3. Action > Scan for hardware changes (or restart): each controller comes
   back as Windows sees it without the demo - with its own driver if one
   is installed, else under "Other devices", where its ports still do not
   work.
4. Give every such controller its USB 3 driver (2000 and XP have none of
   their own: xHCI98, or the card maker's), and restart if Windows asks.
   Only then do its USB ports work again.

At a
stop the driver halts and resets the controller, ends the connection
with MSI disabled (the library confirms it), undoes the firmware handoff
(the SMI settings it found back, OS Owned cleared when it had set it),
and puts the command register's Memory Space, Bus Master and Interrupt
Disable bits back as it found them, so that the next driver finds the
line as the firmware left it (msi4nt itself leaves Interrupt Disable
set: [API](api.md), "Rules for clients"). When the controller does not
halt or reset, the driver keeps the controller's memory for the rest of
the boot and writes it no more; when the library cannot confirm MSI
disabled, the connection is quarantined with Bus Master Enable off and
the driver stays loaded until restart; a surprise removal writes nothing
to the controller.

## How the demo drives the controller

`msxhci.c` is written from the eXtensible Host Controller Interface for
USB specification, revision 1.2, and uses no more of it than a
controller needs to interrupt on request:

- the capability registers (5.3), the USB Legacy Support capability's
  handoff (7.1: OS Owned set, at most a second's wait for BIOS Owned to
  clear, the SMI enables cleared), a halt (Run/Stop cleared, HCHalted)
  and a reset (HCRST, then Controller Not Ready clear) before anything
  is programmed (4.2);
- a device context base address array for one slot, with the
  scratchpad buffers the controller asks for (4.20; at most 256), a
  command ring of one page with a Link TRB, one event ring segment of one
  page, and interrupter 0 (5.5), all in common buffers below 4 GB from
  the driver's DMA adapter;
- **Fire interrupt** puts a No Op Command TRB (6.4.3.1) on the command
  ring and rings doorbell 0; the controller answers with a Command
  Completion Event, and the event raises interrupter 0's message;
- the interrupt routine takes every event the event ring holds, clears a
  port's change bits after a Port Status Change Event (4.19.2), and moves
  the event ring's dequeue pointer with Event Handler Busy cleared
  (4.9.4), so that the next event interrupts again;
- every register is read as a whole dword (a narrower read is not one an
  xHCI controller has to answer).

Nothing is enumerated and nothing is transferred: no device on the
controller is addressed.

## Limits

- No suspend and resume: a standby stops the controller and nothing
  starts it again.
- One message: before Vista msi4nt grants one, and the demo uses
  interrupter 0 only (MSI-X table entry 0).
- A controller whose firmware does not release it is shown as such, not
  taken by force.
- `MessageType` in the driver's key (0, the default: MSI, else MSI-X; 1:
  MSI only; 2: MSI-X only) chooses the message type.

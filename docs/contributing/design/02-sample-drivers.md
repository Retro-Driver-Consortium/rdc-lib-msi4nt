# 02 - The sample drivers: `msginfo`, `msgping`, `msgsoak`

**Routing update (owner, 2026-11-28).** Plain `msgping` tries an
acceptable own line, then the existing or automatic ISA claim.
`/own` asserts a private line and tries it first. `/own /noisa`
keeps the run on that line, `/noisa` skips ISA without asserting
privacy, `/isa` forces the claim route, and `/irq:N[,N...]`
selects an ordered list through an explicit claim. The program
reports the route taken. The earlier command descriptions and
readings below record the switches as used at the time. The new
guest test plan is in [build and test](../build-and-test.md#automatic-isa-claim).

Design record for the samples that prove msi4nt works (roadmap Phases 3
and 8, first on 2000 and XP). The project is not "done" on a platform until
all three pass there. Status: `msginfo` and `msgping` built and run
(section 5); `msgsoak` written ahead of Phase 8 (owner, 2026-11-21) and
proposed in section 6, with first readings and no Phase 8 result; its
keep-connection mode, decided in section 6, question (b), is designed in
section 6.2. NT 3.5, 3.51 and 3.1 on the PIC-mode path are soaked
(owner, 2026-11-22), with an NT 3.x build of `msgsoak`: section 6.6.

**Scope note, 2026-11-16.** The range is now Windows 2000 and XP (x86) and
XP x64 (owner; [roadmap](../roadmap.md), "Priority"). The NT 3.5x / 4.0
row of section 3 belongs to roadmap Phase 5, an attempt, each version
kept only if it works there; NT 3.1 gets no row (Phase 7 closed as out of
reach). Phase 6 is dropped: no PIC-mode path will be delivered, and the
clean-refusal row of section 4 is the whole of what a PIC-mode HAL image
must show; what sections 2.1 and 4 say of "once Phase 6 delivers" is
overtaken.

**Scope note, 2026-11-17.** The owner has narrowed Phase 5 to NT 4.0
and dropped NT 3.5, NT 3.51 and NT 3.1: the legacy row of section 3 is
for NT 4.0 only, and the three dropped systems get no row. (Phase 14 took
the three up again on 2026-11-22; section 6.6 and record 11 have them.)

## 1. Structure

One shared source for the test logic and the ISR (`src/samples/common/`),
thin glue per driver model (`src/samples/platform/<target>/`), and a device
back-end abstraction so no sample is tied to one piece of hardware. Each
sample is a driver (`msgsmpl.sys`) that includes `msi4nt.h` like any
client, plus a console front-end talking to it through `DeviceIoControl`.

### 1.1 Device back-ends

Selected at run time by vendor/device ID. The two back-ends, `edu` and
`e1000e`, and the devices that cannot be used are in
[build and test](../build-and-test.md), "Test devices". Both expose the same
interface:

`probe(bus,dev,func)`, `map_bars()`, `mask()`, `unmask()`, `trigger(msg)`,
`ack()`, `unmap()`.

`mask()` makes the device quiet and `unmask()` lets the test's causes
through again:

- `e1000e`: `mask()` clears every cause through `IMC`; `unmask()` sets the
  test's causes in `IMS`.
- `edu`: the back-end uses only the software raise register (`0x60`) and
  never starts the factorial or DMA engines, so with the factorial
  interrupt bit (`0x80` of `0x20`) left clear they raise nothing. `edu` has
  no global interrupt enable - a write to `0x60` always raises - so its
  `mask()` stops the back-end issuing triggers and acknowledges anything
  pending by writing the interrupt status (`0x24`) to `0x64`; its
  `unmask()` lets the back-end issue triggers again.

They exist for the API's masking rule: causes are masked whenever a
connection is made or broken ([API](../../using/api.md), "Rules for
clients"). Register access is through BAR0 MMIO mapped with
`MmMapIoSpace`.

## 2. The three samples

### 2.1 `msginfo` - no interrupts, no hardware assumptions

Enumerates PCI and prints every device's MSI / MSI-X capability (maximum
messages, 64-bit capable, per-vector mask, MSI-X table size), the mode
`MsgIrqGetMode` reports (fake IRQ / native / none) and the HAL family.
Exit code 0 if a path is usable. This is the first thing to run on any new
machine or VM. On a PIC-mode HAL image, until roadmap Q5 is settled and
built (Phase 6), it must report mode none cleanly rather than fault, and a
connect must return `MSGIRQ_STATUS_HAL_UNSUPPORTED`: that is the fallback
every client relies on. Once Phase 6 delivers a PIC-mode path, the same
image must instead report that path, and `msgping` and `msgsoak` run on it
like on any other.

### 2.2 `msgping` - the core demo

1. Find a supported test device (or take `bus:dev.fn` on the command line).
2. `mask()`, then `MsgIrqConnect` with 1 message, then `unmask()` only once
   the connect has succeeded; then, if the device supports several, a
   second run asking for N and testing every message the connect actually
   granted (`MessageCount`). On the fake-IRQ path the expected grant is 1
   ([01](01-fake-irq.md), section 2); the run checks that a request for N
   succeeds with 1 rather than failing.
3. Trigger the device from software 1000 times, one trigger outstanding at
   a time: trigger, wait for the interrupt with a timeout, acknowledge, then
   the next. The ISR records a timestamp and increments a counter (timing
   contract in section 2.2.1). Before the first trigger the sample checks
   the command register's Bus Master Enable bit, so that a missing bit is
   reported as such and not as lost interrupts.
4. Print delivered / lost / duplicated counts, min/avg/max latency in microseconds, and
   the vector(s) and LAPIC ID used.
5. `mask()`, then `MsgIrqDisconnect`; verify the device no longer raises
   anything and MSI Enable is clear. Every failure path between steps 2 and
   5 masks before it disconnects, too.
6. **Attach-mode run** (not part of the first release: roadmap Phase 13
   since 2026-11-16; until attach mode is built `msgping` must refuse
   the run, or label it so that its outcome can never be read as an
   attach-mode result). The sample stands in for a port driver, in the
   order a miniport would see: `mask()`; `MsgIrqConnect` with
   `MSGIRQ_CONNECT_FLAG_ATTACH` and the device's `LineInterrupt` (prepare,
   at passive level); `IoConnectInterrupt(ShareVector = TRUE)` on that line
   with its own ISR (the port driver's connect); `MsgIrqArm` from a DIRQL
   context (inside `KeSynchronizeExecution` on that object); `unmask()`;
   steps 3 and 4 with the interrupts arriving through its own interrupt
   object; `mask()`; `MsgIrqDisarm`; `IoDisconnectInterrupt`; then
   `MsgIrqDisconnect(Info, 0)` to release, and the step 5 checks. It proves
   delivery through an interrupt object the library did not create, which
   is what a miniport under SCSIport, Storport or NDIS needs.
7. **Shared-chain run** (expected to fail by design; like step 6 not
   part of the first release: it counts attach-mode deliveries, so it is
   roadmap Phase 13's since 2026-11-16). On a QEMU image with
   the two test devices placed on one deliberately shared pin, the sample
   connects a second, foreign ISR for the other device on the same vector,
   fires both devices together, and counts the attach-mode device's
   deliveries. The run documents the coalescing loss design record 01
   predicts for a shared level-sensitive chain; its pass criterion is that
   `MsgIrqConnect` refused the shared disposition in the first place, and
   the measurement is taken only with the refusal overridden by a test
   switch (roadmap Q11, Q12).

**Pass** = 1000/1000 delivered, 0 duplicates, latency under a
platform-specific ceiling (documented per OS once measured).

#### 2.2.1 Timing contract

Latency is the time from the trigger write to the ISR's first instruction,
and both timestamps must come from one clock:

- **Same CPU.** The trigger is issued on the CPU the message targets (the
  thread is pinned to it on MP systems), so the trigger and ISR timestamps
  are read on one processor and an unsynchronised TSC between CPUs cannot
  skew them.
- **Calibrated against an independent clock.** `RDTSC` is converted to
  microseconds with a frequency measured at start-up, and re-measured at the
  end, against a reference that is not the TSC: the ACPI PM timer
  (3.579545 MHz, fixed) where the platform has one, otherwise PIT channel 2.
  A mismatch beyond a few percent marks the run's latency figures invalid.
  The sample reads those timers directly; `KeQueryPerformanceCounter` is
  never the reference, because on 2000/XP it may be the TSC itself and its
  reported frequency does not prove otherwise.
- **Fallback.** Where the TSC is unusable (absent, or varying with power
  states on that machine), the independent reference itself is used and its
  resolution is printed with the results. With no independent reference,
  latency is reported as not measured.

A run whose latency figures are invalid can still pass on delivery and
duplicates; its latency is reported as not measured, never as a pass.

### 2.3 `msgsoak` - does it survive the real world

- 10 minutes at a configurable rate (default 5 kHz), with loss and duplicate
  accounting. Same-vector messages that arrive before the ISR has run
  coalesce in the LAPIC, so the accounting cannot count ISR runs against
  triggers. The protocol, the same for `msgping`:
  - **One trigger outstanding.** The front-end writes a 32-bit token
    (a counter, never 0, wrapping to 1) to a non-paged shared word, then
    triggers; it issues the next trigger only after the ISR has reported the
    token or the wait has timed out.
  - **The ISR reads the token** from that shared word, not from the device,
    since neither back-end has a device register that counts events
    (`e1000e`'s cause bits are latched flags; `edu`'s status register is
    OR-accumulated). The ISR records `(token, timestamp)` in a ring and
    acknowledges the device.
  - **Classification.** A token reported exactly once before its timeout is
    delivered. Reported more than once is a **duplicate ISR entry**: the
    count is of ISR runs, not of device messages, since several messages
    can still coalesce into one run. Never reported before its timeout is a
    **loss**, and the trial is then unresolved.
  - **Quiescence after a timeout.** The front-end writes 0 to the token
    word, calls `mask()` and `ack()` on the device, and waits one full
    timeout; an ISR entry during that window reads token 0 and is counted
    as **late**, apart from loss. Only then does the next token go out. A
    message delayed beyond that window cannot be told from the next trial's,
    so `msgping` ends its run on the first unresolved trial (the run has
    already failed), and `msgsoak` records the loss, which already fails
    the run (below, "Pass"), then continues for diagnosis only: every count
    after the first unresolved trial is reported as **attribution
    unreliable**, since a message delayed past the quiescence window could
    satisfy a later trial while that trial's own message is lost.
  Ordinary coalescing cannot occur under this protocol; the duplicate count
  says how many ISR entries were observed, not how many messages were sent.
- **Coexistence:** runs while a legacy INTx device (the timer tick, the
  keyboard, a second NIC in INTx mode) is busy, to prove the IOAPIC paths
  are untouched.
- **Two drivers:** two sample drivers, **built with different
  `MSI4NT_VERSION`s**, on two devices at once, proving independent copies
  of the library coexist. A second connect on the **same** device must get
  `MSGIRQ_STATUS_IN_USE`.
- **Two CPUs:** on `halmacpi` with `-smp 2`, run long enough to see any HAL
  rebalancing (roadmap Q2).
- **2000/XP:** force an S3 (or S4) cycle mid-run, then confirm interrupts
  resume after `MsgIrqReArm`.

**Pass** = the run completes with 0 loss, 0 late, 0 duplicate ISR entries
and no ring overflow; delivery resumes after every S3/S4 cycle with no
loss across it; the coexistence device kept working; the two-driver run
delivered on both devices and the same-device second connect got
`MSGIRQ_STATUS_IN_USE`; and, on `-smp 2`, no trial was lost to a vector
move (roadmap Q2). A run with any unresolved trial fails, whatever the
later counts say.

How `msgsoak` is built, and where it departs from this section: section 6
(a proposal of 2026-11-21, written ahead of Phase 8 with the owner's
permission).

## 3. Platform glue

| Target | Glue | Front-end |
|---|---|---|
| NT 4.0 | legacy driver built with `MSI4NT_CLASSIC_NT`, manual PCI scan through `HalGetBusData` | `msgping.exe` (console) |
| 2000 / XP | WDM driver bound to the test device, `IoGetDeviceProperty` for the location | the same `msgping.exe` |
| 2000 SP4 / XP, KMDF | KMDF 1.x driver (roadmap Phase 11) | the same |
| Vista / 7 | the **unchanged** 2000/XP WDM binary; the library forwards to the native API (roadmap Phase 10) | proves the portability claim |

One `msgsmpl` driver source with `#ifdef`s covers the legacy and WDM
builds; KMDF is a separate source. That is `src/samples/platform/msgsmpl.c`
since 2026-11-22: the legacy build is the same file compiled with
`MSGSMPL_LEGACY_NT` (`platform/nt-legacy/build.cmd`), and what the two
share (the run, the trial protocol, the interrupt routine, the clock) is
written once; from 2026-11-21 until then the NT 4.0 driver was a source
of its own ([design record 01](01-fake-irq.md), section 7.7). NT 3.1, 3.5 and 3.51 get no row:
they are dropped (owner, 2026-11-17).

## 4. Definition of "works"

A platform row (one OS on one HAL) **passes in an environment** (QEMU, or
the real board) when, in that environment:

- `msginfo` reports a usable path (fake IRQ, native on Vista and later, or
  the PIC-mode path once Phase 6 exists);
- `msgping` passes with 0 loss and 0 duplicate ISR entries;
- `msgsoak` passes by its own criterion in section 2.3 ("Pass"), including
  the platform-specific extras (resume on 2000/XP, two library versions side
  by side).

A **clean-refusal row** (a PIC-mode HAL for which Phase 6 has not delivered
a path) passes instead when `msginfo` reports mode none without faulting,
`msgping` gets `MSGIRQ_STATUS_HAL_UNSUPPORTED` from its connect and then
completes its 1000 triggers over its INTx fallback with 0 loss, and
`msgsoak` is recorded as not applicable.

A row is **green on QEMU** when it passes there (roadmap Phase 8 closes on
that), and **green** when it also passes on the real board (Phase 9). A row
whose OS, or whose HAL, the bench board cannot run (an MPS HAL needs an MP
table the board may not publish; an OS may not boot the board at all) is
recorded as green on QEMU only, with the reason; it does not block the
release but is not called supported on real hardware.

Results go into `docs/RESULTS.md` as a platform x sample matrix with the
measured latencies and a QEMU column and a board column per row (roadmap
Phase 8, real-board columns in Phase 9).

## 5. Phase 3: the plan (2026-11-16)

How roadmap Phase 3 is built, for Windows 2000 and XP (x86) and XP x64.
Where this section and sections 1 to 3 differ, this section is what is
built; the differences are named.

**What is built.**

- `src/samples/common/msgsmpl.h`: the contract between the driver and the
  console programs (the device's name, the control codes, the structures,
  every field of a fixed width so that a 32-bit program talks to the
  amd64 driver).
- `src/samples/common/msgbe.h`: the two back-ends, `edu` and `e1000e`
  (the 82574L, MSI only at first), behind the interface of section 1.1,
  chosen by vendor and device ID.
- `src/samples/platform/msgsmpl.c` (built by `platform/wdm/build.cmd`;
  until 2026-11-22 it was `platform/wdm/msgsmpl.c`, and since then the
  same source also makes the NT 4.0 driver, section 3): the WDM driver `msgsmpl.sys`, a
  function driver for one test device, with `msgsmpl.inf`. It keeps no
  connection of its own: a connection lives for one run, and a run is
  one control call. Its start, stop, removal, power and request handling
  is written down first, as the table of section 5.1, and the code
  follows the table.
- `src/samples/common/msgrule.h`: the samples' decisions that need no
  system: the check of a run's parameters, the deadline arithmetic, the
  capability walk and its four outcomes, what the Enable bits say after
  a run, the pass rule, and the comparison of a service's image path
  with a file's. Plain C, included by the drivers, by the programs and
  by the host tests (`test/host/test_samples.c`), which run every one
  of them.
- `src/samples/msginfo/msginfod.c`: `msginfod.sys`, a separate small
  driver for `msginfo` alone, with no Plug and Play part and no hardware
  of its own (below, "`msginfo` needs no test device").
- `src/samples/msginfo/msginfo.c` and `src/samples/msgping/msgping.c`: the
  console programs, with a `build.cmd` each that builds the driver first.
  The installer is the test driver's `msginst.exe`, unchanged.

**Differences from sections 1 to 3.**

- *One trial loop, in the driver.* `msgping.exe` asks for a run with one
  control call and prints what comes back; the token, the trigger, the
  wait and the classification of section 2.3 run in the driver, in a
  thread bound to the processor the message targets, as the timing
  contract (2.2.1, "Same CPU") needs. A console program cannot bind
  itself to a processor and write a device register in one step.
- *The reference clock is PIT channel 2*, read directly, on every system:
  it is there on the MPS HALs' guests too, and needs no ACPI table. The
  ACPI PM timer is not used.
- *`msginfo` takes the HAL from the HAL's own file*: the original file
  name in the version resource of the HAL the system started with
  (`hal.dll`, or the file a `/HAL=` start option names), since a HAL that
  Setup installed is always called `hal.dll` on disk.
- *`msginfo` needs no test device* (section 2.1: no hardware
  assumptions), and gets a driver of its own for that, `msginfod.sys`,
  rather than a control device inside `msgsmpl.sys`. The reason is
  ownership: stopping a service is no way to unload a Plug and Play
  driver, and a control device in `msgsmpl.sys` would tie the
  diagnostic's lifetime to the arrival and removal of test devices. With
  two images each has one owner:
  - `msginfod.sys` is a non-PnP driver (no `AddDevice`). `DriverEntry`
    makes one device, `\\.\MSGINFOD`. **It registers no unload routine
    and stays loaded until the restart.** `MsgIrqInitialize` keeps a
    mapping of the local APIC's page on an APIC-mode HAL, and the
    library has no call that gives it back, so a driver that was loaded
    and unloaded at every run would leave one mapping behind each time;
    loaded once, it holds one. (A call that undoes the initialisation
    would be a change to the header's contract, and is not made here.)
    The driver holds no connection, no thread and no timer.
  - The service `msginfod` is `msginfo.exe`'s, and nothing else's: the
    program never opens, stops or deletes the `msgsmpl` service, whether
    a test device is present or not. At each run it creates the service
    for the file beside the program, or opens the one that is there, and
    starts it; "exists" and "already running" are the ordinary answers
    of a second run, of two runs at once, and of a run after one that
    died, and need no recovery. An existing service must be a kernel
    driver whose image is that same file: one that is not running is
    pointed at the file again, and one that runs another image is
    refused, with both paths printed. The program never stops the
    service (nothing would unload), so there is no stop to fail against
    another program's open handle. `msginfo /remove` marks the service
    for deletion; the driver then goes with the restart, and until then
    a new run reports that the restart is needed.
  - "That same file" is a comparison of whole paths. The image path the
    service control manager returns is accepted in the forms it is
    known to store (a drive path, the same behind `\??\` or `\\?\`,
    `\SystemRoot\...`, and a path relative to the Windows folder), is
    brought to a drive path, and is compared with the program's own
    folder plus `msginfod.sys`, the whole string, without regard to
    case. Any other form is not this program's service. A program path
    that `GetModuleFileName` could not return whole is refused.
  - Query, point again, start and the check after the start are one
    transaction under a named mutex, so that two copies of the program
    in two folders cannot both find the service stopped and each point
    it at its own file. After the start the program reads the service
    again and goes on only if it is still a kernel driver for its own
    file. `msginfo /remove` takes the same mutex and makes the same
    check before it deletes: a service named `msginfod` that is not
    this program's is left alone, with both paths printed.
  - The programs open the devices for shared reading and writing, so
    that two diagnostic runs at once both get in.
  - *With an unload routine*: the plan for the samples once they are
    built with a header that has `MsgIrqUninitialize`, the call that
    gives the mapping back. `msginfod.sys` registers `DriverUnload`,
    which deletes its name and its device and calls
    `MsgIrqUninitialize` last; `DriverEntry` makes the same call when
    it fails after the initialisation. `msginfo.exe` then keeps its
    whole run inside the mutex: the service validated or created, one
    left running by a run that died stopped (inside the mutex it is
    nobody's), pointed at this program's file, started, the device
    opened, asked and closed, and the service stopped again. Two
    copies then run one after the other, each with its own file;
    nothing stays loaded between runs, so nothing has to be found
    running and trusted; and `/remove` stops and deletes at once, with
    no restart. A stop that fails is reported and the run refused.
    **This is what is built** (the header has the call); the paragraphs
    above are the form before it. Since 1.1.2 the x86 image is linked
    without the WDM mark (`/driver`, not `/driver:wdm`): XP answered a
    stop of a service whose image has it with error 1052, so the driver
    stayed loaded there after every run.
  - Its two calls only read: the mode (`MsgIrqInitialize`,
    `MsgIrqGetMode`), and a bounded scan of PCI configuration space
    through `HalGetBusDataByOffset` (buses until the HAL reports none,
    at most 256; at most 48 capabilities a function; every returned
    length checked; nothing written; the result is a snapshot, and a
    function that comes or goes during it may be missed). A
    hardware operation (a ping) exists only in `msgsmpl.sys`, on the
    device it owns. The WDM sample uses the standard bus interface on NT
    and PCI configuration IRPs on 9x (section 5.1).
- *Who may open the devices.* `\\.\MSGINFOD` and `\\.\MSGSMPL<n>` are
  named devices, and a named device made with `IoCreateDevice` gets a
  default protection that lets any user open it. `IoCreateDeviceSecure`
  would set an ACL, but it comes in `wdmsec.lib` of a later DDK than the
  Windows 2000 DDK the samples are built with, and the routines that
  build an ACL by hand are declared only in the IFS kit. Both drivers
  therefore check at the open itself: their `IRP_MJ_CREATE` routine
  completes with `STATUS_ACCESS_DENIED` unless the caller holds the
  load-driver privilege, enabled (`SeSinglePrivilegeCheck`, which the
  Windows 2000 DDK declares), made in the create routine itself, at
  `PASSIVE_LEVEL` in the caller's context, with the request's own
  requestor mode. A caller who holds it can load any driver
  already, so the devices give it nothing new; an administrator's
  program enables it first, as `msginfo.exe` and `msgping.exe` do. The
  devices carry `FILE_DEVICE_SECURE_OPEN`, and every open, whatever name
  follows the device's, goes through that routine.
  What `msginfo` cannot say without a test device is whether a message
  arrives: that is `msgping`.
- *Where the vector comes from is the caller's choice*: `msgping /own`
  asserts that the device's line is private
  (`MSGIRQ_CONNECT_FLAG_PIN_PRIVATE`), `msgping /isa` claims an ISA
  interrupt (record 05), and with neither the line is offered as the
  system reported it, which on a `q35` guest is shared and is refused
  (roadmap Q11).
- *The INTx fallback is in the driver*: after a status in the fallback
  list the run is made over the device's own line with
  `IoConnectInterrupt`, and reported as such. That is the clean-refusal
  row of section 4. msi4nt leaves Interrupt Disable set after a
  disconnect, so the driver clears the bit first, with the causes
  masked, and reads it back: a bit that cannot be read, written or seen
  clear ends the run without a connection.
- *A run is a pending request with one owner.* The control call is
  checked (its size, source, flags, count and timeout, each against a
  stated limit), marked pending and handed to the device's own system
  thread, which is not one of the system's shared worker threads: a
  run of minutes must not occupy one. That thread alone connects,
  triggers, disconnects and completes the
  request; the claim and its release it asks of one more thread of
  the driver's, at `PASSIVE_LEVEL`,
  so that nothing the system waits for is ever inside the PnP
  manager's arbitration (section 5.1). Every other party (the program's cancel, a closed handle, a
  power transition, a stop, a removal) only closes admission, asks the
  run to end and, where it must, waits until the run is finished, which
  is after its last read and not merely after its disconnect (section
  5.1).
- *The trials do not wait.* After each trigger the worker looks for
  the delivery in steps of a microsecond's stall, for up to 2 ms, and
  only then falls back to waits of 10 ms: a wait would put the
  scheduler's delay into every trial. So while the deliveries arrive in
  time the thread, bound to the target processor and at a system
  thread's ordinary priority, does not give that processor up between
  trials, for the length of the run. Every trial is a write to the
  device, a message, and the routine's accesses to the device. What
  that load costs the other processor's work under an emulator is in
  section 5.2 ("Where the time went").
- *The connection never leaves D0.* The API offers two ways through a
  power transition: keep the connection with its causes masked and
  re-arm it after D0, or end it first. The driver ends it: a
  connection here belongs to one measured run, a run that slept
  through a transition has measured nothing, and a re-arm would repair
  a connection whose result is already void. The device's power IRP is
  held, pending, until the run has masked, disconnected and made its
  last read, in D0, and new runs are refused until a D0 IRP has
  completed with success. (The retained
  connection and its re-arm are the developer guide's example's
  subject, `src/samples/guide`.)
- *What is counted.* The routine counts its entries and, separately,
  the entries at which the device's own cause was pending: on a shared
  line the first includes the other devices' interrupts, which are no
  fault of this one. The window of 100 ms after the mask is **before
  the disconnect**: an owned cause in it fails the run, an entry
  without one is only reported, and the window says nothing about the
  time after the disconnect, which the read of the Enable bits covers.
  That read has three answers (clear, set, not known): a walk that
  fails or finds a malformed list leaves it not known, and only clear
  passes.
- *An entry without a cause, on a vector of the device's own,* is
  judged by the device. "No duplicate ISR entry" (section 2.3) is a
  statement about the path under test: the routine was not entered
  more often than messages arrived. The driver cannot count messages.
  It counts causes, and it takes an entry that finds none for a second
  entry on a message already served; that step needs a device that
  sends exactly one message for a trigger. `edu` is one: a write to
  its raise register sends one message. There such an entry has no
  innocent source, it is counted as a duplicate, and it fails the run.
  The 82574 as QEMU models it is not one: its interrupt throttling
  sends a message at the end of an interval whenever an enabled cause
  is pending, also for the cause it sent a message for when the
  interval began (section 5.2). There an entry without a cause may be
  a message the device sent twice, or the routine entered twice for
  one message, and **the driver cannot tell which**: both give one
  entry that reads the cause and one that reads nothing. So for a
  back-end whose device may repeat (`MsgBeRepeats` in `msgbe.h`;
  `e1000e`) the driver neither counts these entries as duplicates nor
  excuses them. It reports them apart, and a run that has any is
  **qualified**, which is not a pass:
  - the control call's answer carries the verdict
    (`MSGRULE_VERDICT_QUALIFIED`, beside `PASS` and `FAIL`), and INFO
    says of the device that it may repeat (`Repeats`);
  - `msgping` prints `RESULT QUALIFIED` and under it "delivery checks
    passed; the duplicate-dispatch check is unresolved without
    independent evidence of the messages the device sent", and ends
    with exit code 5, which is neither the pass's 0 nor the failure's
    1. (The verdict, its wording and the code were confirmed by the
    owner on 2026-11-17.)

  No count turns such a run into a pass. A library that entered the
  routine twice for every message it delivered would show every
  trigger delivered, as many entries without a cause as deliveries,
  and no duplicate by the tokens: a rule that allowed "one for each
  delivery" would pass it. That bound is kept, but only as a limit on
  what the model's mechanism can produce (more entries than that fail
  the run); it is not evidence about the path. A run on such a device
  with no entry without a cause at all is a plain pass: the strict
  rule held. An entry that finds the cause *again* for a token already
  reported is a duplicate on every device.
  `MsgBeRepeats` answers for the whole back-end, so the qualification
  covers an 82574 on a board as it covers the emulator's model: what a
  real device does was not read, and nothing here assumes it repeats
  or does not. What can resolve a qualified run is a record of the
  messages the device sent, kept outside the driver and on the
  sender's own clock; under the emulator that is its trace (section
  5.2). The `edu` runs, where the strict rule applies without
  exception, are the evidence about the library.
- *When a latency is reported.* The time-stamp counter is read on the
  triggering thread and in the routine, so both must be on one
  processor: the routine records the processor it ran on at each
  delivery, and the driver reports the times as valid only when the
  thread was bound to one processor and every delivery was taken
  there. On a line whose affinity is several processors the program
  then prints that no latency was measured. The two calibrations
  against PIT channel 2 are made under one lock for the whole driver,
  since the channel is one for the machine; another driver's use of
  it shows as two calibrations that disagree, which the program
  already refuses.
- *The back-ends take the device over before they use it*: `edu`'s
  factorial and DMA engines are waited for and their completion
  interrupts turned off; the 82574L's receiver and transmitter are
  turned off and read back. A device that does not come to rest is not
  started, and a run checks again before it connects.
- *Attach mode is reserved.* The owner decided (2026-11-16) that Phase 3
  closes on connect mode and that attach mode is roadmap Phase 13, after
  a first release. `msgping /attach` prints "attach mode is
  reserved; unsupported in this release" and ends before it opens a
  device; the driver's control call has no attach flag and refuses the
  bit; no run of any kind is made that could be read as an attach-mode
  result.
- *No legacy glue yet*: the NT 4.0 row of section 3 belongs to
  roadmap Phase 5's attempt and is not written in Phase 3.

**What is reused, and what is new.**

- Unchanged: `msginst.exe` of `src/samples/msgtest` installs the driver
  on a test device; `msgsmpl.inf` has the shape of `msgtest.inf`.
- Adapted from the developer guide's example (`src/samples/guide`): the
  WDM start, stop and removal around the lower drivers, the gate
  that keeps the routine away from the device, the fallback list, and
  the claim, connect, disconnect and quarantine order.
- Adapted from the test driver (`src/samples/msgtest`): the `edu`
  registers and how the device is raised and acknowledged, moved behind
  the back-end interface of section 1.1.
- Adapted from the demo (`src/samples/demo/common`): the reply shape of
  the control calls, each structure starting with its size, so that a
  program and a driver of different builds can tell.
- New: the token accounting of section 2.3. The test driver's ping loop
  counts routine entries against raises, which cannot tell a duplicate
  entry or a late one from a delivery; it is not reused.
- The test driver, the demo and the example stay as they are: they are
  the Phase 2 evidence, the release sample and the guide's quoted text.

**Steps, each with its run in QEMU recorded here.**

1. The driver, `msginfo` and `msgping` in connect mode with the `edu`
   back-end, x86: XP SP3 and 2000 SP4 on `halmacpi`, with `/own` and with
   `/isa`.
2. The amd64 build, on XP x64.
3. The `e1000e` back-end, on QEMU's `e1000e`.
4. The clean-refusal run on a PIC-mode HAL guest (the fallback).
5. The lifecycle runs, on each guest of steps 1 and 2: the program
   ended in the middle of a run, the device disabled and removed in the
   middle of a run, standby or hibernation where the guest offers it,
   an INTx fallback run after an msi4nt run and again the other way
   round, several times, and two `msginfo` at once.

The attach-mode run (section 2.2, step 6) and the shared-chain run
(step 7) are not part of Phase 3 (owner, 2026-11-16): they are roadmap
Phase 13's, the header's attach mode is not built, and `msgping
/attach` makes no run.

**What passes.** Section 2.2's criterion, as the driver's rule
(`MsgRuleVerdict` in `msgrule.h`; `MsgRulePass` is its plain pass):
the run ended by itself and not on a request to end; every trigger
sent and delivered (1000 of 1000 by default), none lost; no duplicate
and no late entry; on the msi4nt path no entry without a cause; no
cause of the device's own in the window before the disconnect; Bus
Master Enable read as set before the first trigger; on the msi4nt path
the disconnect `OK` and nothing quarantined, on the fallback Interrupt
Disable read back clear; and after the disconnect the MSI and MSI-X
Enable bits both read, and clear. On a device that may repeat a
message, a run that meets all of that except for entries without a
cause, at most one for each delivery, is **qualified** and not passed
("What is counted", above). No latency ceiling is set yet: the figures
of the first runs are recorded, and under TCG they say little about a
real machine.

### 5.1 The driver's lifecycle

`msgsmpl.sys` is written against this section: the words first, then
the table of states and events, then what each cell does.

**What describes a device.**

- its **PnP state**: *added* (no start yet, or a start that failed and
  undid itself), *started*, *stop pending*, *stopped*, *remove pending*,
  *surprise-removed*, *removed*; with the pending states the state they
  were entered from is saved (*prior*);
- its **power**, two facts that are kept apart. The *hardware power*:
  D0 from a start or a device IRP for D0 that completed with success
  until the moment the device's thread passes a device IRP for another
  state down, and not D0 otherwise. *A transition pending*: from the
  dispatch of such an IRP until the thread has passed it down or
  resolved it. Admission needs D0 and no transition pending. The
  removal teardown asks only for the hardware power, which is still D0
  while the IRP that would end it is held;
- its **run slot**: *free*, or *reserved* for one ping request from its
  admission until its worker's last step (below);
- the **removal flag** (*gone*): set at a surprise removal and at a
  remove, never cleared. It is the one monotonic fact of a removal, and
  three things hang on it and on nothing else: the removal teardown of
  a run (whatever reason first asked the run to end), the end of every
  register access (the section, below), and the end of everything the
  driver does with power IRPs except completing them (the power cells).

Four driver-wide facts stand beside them, under a driver-wide spin
lock, which admission takes inside the device's state lock (below), so
that a change on one device and an admission on another are in one
order.

- The **residency latch**, set once and never cleared when something
  may still point into the image for a time the driver does not
  control: msi4nt keeps a quarantine, or `MSGIRQ_STATUS_CLAIM_KEPT` came
  from either `MsgIrqIsaClaim` or `MsgIrqIsaRelease`, or the claim
  thread was left alone inside a claim or a release (below). With it
  `DriverUnload` is NULL for the rest of the boot. The driver passes
  msi4nt no spin lock of its own (the kernel's lock in the interrupt
  object is used), so there is no lock storage to keep; after a
  quarantine msi4nt no longer calls the routine, and the image it
  would call is the image that stays.
- The **quarantine**, which also closes admission for the whole driver
  until the restart: a later run, on this device or another, after a
  restart of the device or a new `AddDevice`, is refused, and INFO says
  why. A kept claim alone does not: msi4nt decides what a later claim
  gets. A run admitted before the quarantine was published goes on to
  its own end, and none is admitted after.
- The **device numbers**: the `n` of `MSGSMPL<n>` is a bit in one
  word. `AddDevice` finds a free bit and sets it in one step under the
  driver's lock, lets the lock go, and only then creates the device
  object; the bit is cleared under the same lock when `AddDevice`
  fails after it, and at the remove once the device object is on its
  way out. No lock is held across the creation of an object.
- The **run token**: at most one run is admitted in the whole driver,
  and none while the claim thread is at work. The driver is a test
  tool for one device at a time; the rule is what lets the paragraphs
  on waiting, below, be said without a condition about a second
  device, because msi4nt serialises its connects, disconnects, claims
  and releases with one lock of its own, and a claim holds it for
  seconds.

**One protocol.** Three spin locks, taken only in this order: the
system's cancel spin lock, the device's state lock, the driver's lock.
No request is completed, no IRP sent and nothing waited for, a thread
included, under any of them. The interrupt routine takes none of them:
it runs above their level and could interrupt their holder. What it
shares with the rest of the driver is the section, which needs no
lock.

- *The device's thread.* Each device has one system thread of its own,
  created at `AddDevice` in the system process and ended at the remove
  (P8). It carries out the device's run and resolves the device power
  IRPs that are held, one thing at a time, in the order given under
  W1. The driver uses none of the system's shared worker threads: a
  run may last ten minutes, and whatever waited for it would hold a
  shared worker as long, among them workers the lower drivers need to
  answer the run. Where this section says "the worker", it is this
  thread at work on a run.
- *How a thread is made, joined and unmade.* `AddDevice` creates the
  device object and its name, initialises everything the thread reads
  (the locks, the events, the list, the remove lock, the two words of
  the section), attaches to the stack and takes the lower device
  object's flags; any failure up to here undoes what was done, and no
  thread exists yet. Creating the thread is the last step of
  `AddDevice` that can fail. On failure, `AddDevice` detaches, deletes
  the name and the device object and returns the failure.

  In the default x86 WDM sample, `DriverEntry` sets `SmOn9x` from the
  library's `HelperState` after initialization, when the state is
  `MSGIRQP_HELPER_NOT_NT`. For both the device and claim threads, the
  creator waits for the *started* event and closes the creation handle
  in the context that opened it. It signals the thread to end and joins
  it before freeing anything the thread reads or uninitializing the
  library.

  On NT, `PsCreateSystemThread` receives `OBJ_KERNEL_HANDLE`. The new
  thread gets and references its own thread object with
  `PsGetCurrentThread` and `ObReferenceObject`, stores the pointer, then
  signals *started*. The reference by pointer cannot fail. To join,
  the waiter waits indefinitely for the thread object, then drops
  the reference. The thread leaves the image through
  `PsTerminateSystemThread`, which never returns. Using the object
  reference also avoids a fallible `ObReferenceObjectByHandle` lookup
  and a dependency on `ZwWaitForSingleObject`, which the Windows 2000
  DDK leaves undeclared.

  The worker uses `KeSetSystemAffinityThread` to bind to the target
  processor and later to restore eligibility on all active processors.
  The x86 sample declares it from Microsoft's Windows 2000 documentation
  because the Windows 2000 DDK headers omit the declaration. The
  driver owns the thread and assigns all of its affinities. In msi4nt,
  `MSI4NT_CALLER_AFFINITY` is the only build that calls
  `KeRevertToUserAffinityThread` (record 01, section 11).

  On 9x, `PsCreateSystemThread` receives NULL object attributes. The new
  thread initializes and stores a notification event as its join target
  before signaling *started*. `SmJoin` waits indefinitely for that exit
  event. `SmThreadEnd` builds the two x86 call frames and jumps to the
  imported kernel address of `KeSetEvent`, with the imported address of
  `PsTerminateSystemThread` as its return address. When the exit event
  becomes signaled, the thread has already left the sample image and
  will terminate in the kernel.
- *The claim thread.* `MsgIrqIsaClaim` and `MsgIrqIsaRelease` end in the
  PnP manager's resource arbitration, and nothing documented says that
  arbitration finishes while a PnP or power request for some device is
  being held. So no thread that such a request waits for ever makes
  those two calls. The driver has one more system thread, the claim
  thread, created in `DriverEntry` by the rule above (a failure there
  fails `DriverEntry` after `MsgIrqUninitialize`) and joined in
  `DriverUnload`. It owns one record in the driver's own storage: the
  function, claim or release, the options, the answer. A worker that
  needs a claim or a release fills the record under the driver's lock,
  wakes the claim thread, and waits for the first of two events: the
  record's *done*, or the device's *system-waits* event, which every
  close of admission by a PnP or power request sets (not a cancel, a
  cleanup or the deadline: those wait for the answer). On *done* it
  takes the answer and the record is free. On *system-waits* it
  **leaves the call to the claim thread**: under the driver's lock, if
  the answer is there after all it takes it; otherwise the record is
  marked as left, the residency latch is set, and the worker goes on
  without the answer. A run that left its claim connects nothing and
  ends; a run that left its release has ended its connection before.
  The claim thread, when a call that was left returns, finishes the
  matter itself: a claim that was granted is released at once, a
  `CLAIM_KEPT` sets the latch (it is set), and the record is free
  again. *What a call that was left can reach* is all the driver's own
  and outlives the call. The record is static storage of the image,
  which the latch keeps loaded. The connection parameters in it hold
  the function's bus, device and function numbers and nothing else: no
  PDO, no configuration access, no routine and no context, so nothing
  of a device object, of a device extension or of the bus interface.
  The options hold values and one pointer, the driver object, which
  lives as long as the image. The result is written into the record.
  No pointer into a worker's stack, a run's buffer or a device
  extension is ever put there, and the answer is *copied* out to the
  worker under the driver's lock. The claim asks for the ISA pool only,
  so no `RegistryPath` is passed; if a later claim chose the upper
  pool, the string would be a copy the driver made in `DriverEntry`
  (the buffer `DriverEntry` receives is not valid after it returns),
  owned by the driver and freed in `DriverUnload` after the claim
  thread is joined. The record is given up for reuse only when the
  original call and the release that may follow a left claim have both
  returned. A new call resets the *done* event and the record under the
  driver's lock before it is published; the claim thread publishes an
  answer, and sets *done*, once per call, under the same lock and only
  while the record still says that a worker waits, so nothing of an
  old call is published or signalled after the record is reused. While
  the record is not free no run is admitted (the run token). The latch
  is the price: after a removal, a stop or a sleep
  that met a claim or a release in progress, the image stays until
  the restart, because `DriverUnload` could not wait for that call
  either.
- *The state lock* covers every read and every change of the PnP state
  and its prior, the two power facts, the run slot with the request,
  its file object, its parameters, its start time and its end reason,
  the list of held power IRPs, the order to the thread to end, and the
  marks on the file objects. The removal flag is *set* under it, once;
  it is *read* under it wherever a decision is made that the lock
  already covers, and without it in the section, by the rule given
  there.
- *Admission* of a ping request is one step under the cancel spin lock
  and, inside it, the state lock: the request's own `Cancel` flag is
  clear; its file object is one this driver opened and has not cleaned
  up; the state is *started*, the hardware power D0 with no transition
  pending, the slot free, the removal flag clear, the back-end known,
  and, read under the driver's lock inside this step, nothing
  quarantined, the run token free and the claim thread's record free.
  If all hold, in the same step: the token is taken, the slot is
  reserved for the request and its file object, the checked parameters
  and the start time are recorded, the end reason is cleared, the
  *asked-to-end*, the *system-waits* and the *finished* event are
  reset, the request is marked pending and its cancel routine set. Two
  requests therefore cannot both find the slot or the token free, a
  cancellation cannot fall between the check and the routine, and a
  request that was cancelled before it arrived is refused as
  cancelled. The thread is woken after the locks are let go.
- *To close admission* is one step under the state lock: the change
  that closes it (the PnP state, a power transition pending, the
  removal flag, a file object's mark) and, if the slot is reserved
  (for a cleanup: reserved through that file object), the request to
  end: the first reason is kept, the asked-to-end event set, and, when
  the closer is a PnP or power request, the system-waits event too.
  Query-stop, query-remove, stop, surprise removal, remove, a device
  IRP for Dx, a start on a started device, a cleanup and the cancel
  routine all do exactly this.
- *To wait for the run* is to wait for the **finished** event. There is
  one event, and it comes late: the worker sets it, frees the slot and
  gives the token back, in one step under the state lock (the token,
  being the driver's, under the driver's lock taken inside it, as
  admission took it), after its
  last access to the device, to configuration space, to msi4nt and to
  the run's own data (the connection ended, the release made or left,
  the Enable bits read, the result formed) and after the cancel
  barrier below. What follows that step touches only the request
  itself (`IoCompleteRequest`) and then its hold on the remove lock;
  the thread itself outlives both, since P8 joins the thread. Nothing
  is signalled when "the connection has ended": a power IRP, an unmap
  or a new run that waited would overtake the reads that follow it.
- *The section* brackets the two things that must not begin after a
  removal and that the state lock cannot bracket: an access to the
  registers (BAR0), by the interrupt routine, by the worker or by a
  start; and the driver's own request for a device power IRP
  (`PoRequestPowerIrp`, in the completion routines of W3 and W3q, which
  may run at `DISPATCH_LEVEL`). *Enter* is an interlocked increment of
  the device's counter followed by a read of the removal flag; the
  access or the request is made only if the flag read clear; *leave*
  is an interlocked decrement. The removal flag is published by an
  interlocked exchange (under the state lock, by P7 or P8), and the
  *rundown* that follows it, outside every lock and at
  `PASSIVE_LEVEL`, reads the counter until it is zero (a section is a
  few register accesses or one call that does not wait, and contains
  no wait itself). The interlocked operations are totally ordered and
  each is a full memory barrier, so for any section and the removal
  exactly one of two things holds. Either the section's increment
  comes before the flag's publication: then the rundown, which reads
  the counter after the publication, sees it above zero until that
  section's decrement, and waits for the section. Or the increment
  comes after the publication: then the section's read of the flag,
  made after its own increment, sees it set, and the section does
  nothing. In both cases, once the rundown has returned, **no register
  access and no request for a power IRP is in progress and none can
  begin**: this, not a check before each access, is what "may not
  touch the device" means below. Since 2026-11-22 a register access
  is admitted only in D0 as well, a condition kept apart from the
  removal: a second word, *asleep*, is set under the state lock with
  the hardware power before the driver passes a Dx IRP down (W1, and
  the keep mode's own pass of it), the sections are then run down the
  same way, and only then does the IRP go down; it is cleared when a
  D0 IRP comes back up successfully (W2) or a start has succeeded
  below. The driver's request for a power IRP is refused after a
  removal only: it touches no register, and it is what brings the
  function back to D0. (Until then a section checked the removal flag
  alone, and a run whose kept wait ended without a D0 masked the
  causes, BAR0 accesses, on a function out of D0.) One access is made outside a section,
  by the worker alone, with the routine's gate shut: the mask of the
  removal teardown, under the conditions given there. *Storage:* the
  flag and the counter are two `LONG` words of the device extension,
  which is non-paged, each at its natural alignment (the interlocked
  routines need no more on x86 and amd64), declared `volatile` and
  read through that declaration every time, so that the rundown's loop
  reads the word again at each turn and no read is carried over from
  before an interlocked operation. The rundown protects the accesses
  and the requests; the lifetime of what the routine is passed is
  protected by the disconnect, and that of the extension by the join.
- *The send section* brackets every call by which the driver hands a
  request to the lower drivers: `IoCallDriver` and `PoCallDriver` in
  every dispatch routine and in the thread, and the request for the
  bus interface. It has its own counter and its own flag, *closed*,
  two words stored and read like the section's, and the same two
  orders: *enter* is an interlocked increment followed by a read of
  the flag; refused, the request is completed here (L, Lp) and never
  sent; admitted, the call is made and the *leave*, an interlocked
  decrement, comes **after the call has returned**. P8, and only P8,
  publishes *closed* (a surprise removal still passes requests down)
  and runs the counter down before it joins the thread and before the
  remove goes down. The check of the removal flag in a power cell is a
  decision; this is the order: a dispatch routine that decided to send
  and was held up before its call either has entered, and P8 waits
  until its call has returned, or has not, and its enter is refused.
  When the rundown has returned no call into the lower drivers is in
  progress and none can begin, so the remove is the last request this
  driver sends. That is the rundown of *sending*. The rundown of
  *completion* is the remove lock's, and stays after the remove has
  gone down, where the lower drivers finish what they hold.
- *The cancel barrier.* The cancel routine does all of its work (it
  closes admission with the reason "cancel", which reads the device
  extension and takes the state lock) while it still holds the cancel
  spin lock, and letting that lock go is the last thing it does with
  the request or the device. The worker, before the finishing step,
  takes the cancel routine off the request; if it was already taken
  (the routine has been called, or is being), the worker acquires and
  releases the cancel spin lock once, which cannot succeed before the
  routine has let it go. The request is completed after that, never
  with a lock held.
- *The remove lock* is acquired at the entry of every dispatch routine
  and released once per request: for a request completed in the
  dispatch routine, after the completion; for one passed down, in its
  completion routine; for a held device power IRP that the thread
  completes itself, by the thread after the completion; for a held
  system power IRP, in the callback that completes it; for a run, by
  the worker after it has completed the request.
  `IRP_MN_REMOVE_DEVICE` is the exception: its acquisition is released
  by `IoReleaseRemoveLockAndWait`, after the IRP has gone down (cell
  P8).
- *Configuration space on NT.* The start asks for the bus driver's
  `BUS_INTERFACE_STANDARD` through `IRP_MN_QUERY_INTERFACE` in its own
  dispatch context and fails if the lower drivers do not provide it.
  The driver gives back the interface wherever it gives back the
  mapping. The sample and its msi4nt callbacks use the interface's
  `GetBusData` and `SetBusData` directly. These routines can be called at
  `DISPATCH_LEVEL` and cannot wait for a request. Section 5.2 records the
  interface on 2000 SP4, XP SP3 and XP x64 SP2.
- *Configuration space on 9x.* `SmConfig9x` sends `IRP_MN_READ_CONFIG`
  or `IRP_MN_WRITE_CONFIG` directly to the PCI PDO at `PASSIVE_LEVEL`.
  It leaves the send section after `IoCallDriver` returns and waits for
  completion if the dispatch returned `STATUS_PENDING`. The start skips
  `IRP_MN_QUERY_INTERFACE` and the bus number and address property
  queries. INFO leaves the location unknown.

**What a waiter waits for.** Five PnP cells wait for the run (P1r, P2,
P4, P5, P7); P8 runs the send section down and joins the thread; a
held device power IRP waits for the thread's turn. These waits have
no time limit. For progress, each operation the thread can be inside
before the finished event or before its exit must return independently
of the request that waits.

| The thread is inside | What the return depends on |
|---|---|
| register access in a section, the final mask write and readback on removal, a stall | a bounded operation with no request wait |
| one of the run's own waits (the back-end's rest, a delivery, the window, the claim thread's answer) | at most 10 ms a turn, and each turn looks at asked-to-end; the wait for the claim thread ends on system-waits |
| a calibration against PIT channel 2 | 20 ms of port reads under the driver's calibration lock, which only a run takes and one run exists |
| NT `GetBusData` and `SetBusData` (the sample's reads and writes and msi4nt's) | direct calls into the bus driver, documented for `DISPATCH_LEVEL`. They cannot wait |
| 9x PCI configuration IRP (including the INTx enable check, Bus Master read, removal mask prechecks and final capability reads) | `IoCallDriver` must return and a pending IRP must complete. The send section tracks dispatch only. Returning pending lets that section drain, but the thread still waits for completion. |
| `IoConnectInterrupt`, `IoDisconnectInterrupt`, the HAL's vector query (the fallback, and inside msi4nt's connect and disconnect) | **the contract of the routines**: they are documented for any driver thread at `PASSIVE_LEVEL`, with no condition on the PnP state or on a request in progress, and they take a vector and an interrupt object, no device object, no stack and no request; a driver with no PnP part calls them. What they wait for is in the kernel and the HAL: the interrupt object's lock, the processors the vector is connected on, and, for the disconnect, the routine leaving, which here never waits. This holds for the HALs in the range (the APIC-mode HALs of 2000, XP and XP x64, and the PIC-mode HALs for the fallback), which are the supported environment |
| msi4nt's own lock | held only by another msi4nt call of this driver: by the run token there is none while a run's worker calls msi4nt, the claim thread included (a worker that left a claim makes no further call into msi4nt in that run; one that left a release has made its last) |
| msi4nt's published state and its history's copy (registry services at each connect and disconnect) | never: `msgsmpl.sys` is built with `MSI4NT_NO_PUBLISH`, which compiles both out, so no registry service is on the worker's path. (The published state is the test driver's, the demo's and the guide's example's to show; the MSI4NT Monitor does not list this driver.) |
| `IoCompleteRequest` for the run's request | completes a request that was never passed down |
| NT lower-driver dispatch: `PoCallDriver` for a held Dx IRP (after `PoSetPowerState`) and calls the send section brackets during P8 rundown and join | **the supported stack's contract**: the call returns when the lower drivers' dispatch routines return, and a WDM dispatch routine returns, with the request completed or pending, without waiting for a later PnP request to its own stack. The stack this driver supports is the PCI driver's device object with, at most, filter drivers that keep that rule; a lower driver whose dispatch routine, or anything that routine calls back or completes before it returns, waits for the remove is outside it: this design excludes such a stack |
| the claim and the release | never: the claim thread makes them, and nobody that a request waits for waits for the claim thread |

On NT, the interrupt routines and lower-driver dispatch rows depend
on the contracts stated in the table. The lifecycle runs of step 5
can reveal a violation on a particular stack. R7 checks under the
state lock before beginning a claim or connection. The finishing
steps can still read configuration space while a request waits for
the run.

**9x lifetime limit.** Stop, removal and power transitions have no
guest coverage on 9x. The stock 98 SE and ME runs exercised start
and INTx delivery. There is no established guarantee that the 9x PCI
PDO returns from dispatch and completes a configuration IRP while a
PnP or power request waits for the worker. If it needs that request
to proceed first, the two waits can deadlock. In P8, dispatch can
hold up the send section drain, and an already pending IRP can hold
up the run wait and keep the remove from reaching the thread join.
The lack of an MSI connection on 9x leaves this dependency in the
sample's own INTx path. The exit-event join and unload are also
unverified in the 9x guests.

**States and events.** "n/r" marks a pair Windows does not produce; the
cell is what the driver does all the same, and the driver does not
rely on the pair's absence. The reasons, by the PnP manager's
documented order of requests: a query-stop and a stop come only to a
started device, and a stop only after its query; between a query and
its stop, remove or cancel no other state-changing request comes;
after a surprise removal only the remove comes; after the remove
nothing. A start is not among them: Windows sends
`IRP_MN_START_DEVICE` to a device that is already started (record 05,
section 2.4), and P1r is that case's action, not a precaution. Cells
are defined below the table. Power events do not depend on the PnP
state; they depend on the removal flag, which the two columns on the
right have set.

| Event | added | started | stop pending | stopped | remove pending | surprise-removed | removed |
|---|---|---|---|---|---|---|---|
| `START_DEVICE` | P1 | P1r | P1r (n/r) | P1 | P1r (n/r) | P1x (n/r) | L |
| `QUERY_STOP_DEVICE` | P0 (n/r) | P2 | P0 (n/r) | P0 (n/r) | P0 (n/r) | P0 (n/r) | L |
| `CANCEL_STOP_DEVICE` | P3n | P3n | P3 | P3n | P3n | P3n | L |
| `STOP_DEVICE` | P0 (n/r) | P4 (n/r without the query) | P4 | P0 (n/r) | P0 (n/r) | P0 (n/r) | L |
| `QUERY_REMOVE_DEVICE` | P5 | P5 | P0 (n/r) | P5 | P0 (n/r) | P0 (n/r) | L |
| `CANCEL_REMOVE_DEVICE` | P6n | P6n | P6n | P6n | P6 | P6n | L |
| `SURPRISE_REMOVAL` | P7 | P7 | P7 | P7 | P7 | P7 (n/r) | L |
| `REMOVE_DEVICE` | P8 | P8 | P8 | P8 | P8 | P8 | L (n/r) |
| `DEVICE_USAGE_NOTIFICATION` | P9 | P9 | P9 | P9 | P9 | P9 | L |
| any other PnP request | P0 | P0 | P0 | P0 | P0 | P0 | L |
| device set-power, D1 to D3 | W1 | W1 | W1 | W1 | W1 | Lp | Lp |
| device set-power, D0 | W2 | W2 | W2 | W2 | W2 | Lp | Lp |
| system set-power | W3 | W3 | W3 | W3 | W3 | Lp | Lp |
| system query-power | W3q | W3q | W3q | W3q | W3q | Lp | Lp |
| any other power request | W4 | W4 | W4 | W4 | W4 | Lp | Lp |
| create | R1 | R1 | R1 | R1 | R1x | R1x | L |
| cleanup | R2 | R2 | R2 | R2 | R2 | R2 | Lc |
| close | R3 | R3 | R3 | R3 | R3 | R3 | Lc |
| control: INFO | R4 | R4 | R4 | R4 | R4 | R4x | L |
| control: PING | R5x | R5 | R5x | R5x | R5x | R5x | L |
| the run's cancel routine | R6 (in P1r) | R6 | R6 | R6 | R6 | R6 | R6 |
| the run's worker reaches its end | R7 (in P1r) | R7 | R7 | R7 | R7 | R7 | R7 |
| any other request | R8 | R8 | R8 | R8 | R8 | R8 | L |

A run is admitted only when *started*; in every other column the run's
two rows are a run that is ending while the event that closed admission
waits for it (under *added* that event is P1r, which makes the state
*added* before it waits). `DriverUnload` is a
driver's event, not a device's: cell U1.

**The cells: PnP.** Every PnP request is passed to the lower drivers
unless its cell says it is completed here.

- **L**: the remove lock refuses (a remove is waiting, or done), or
  the send section does (P8 has closed it): the
  request is completed with `STATUS_DELETE_PENDING` and nothing else
  happens. **Lp**, a power request, when the remove lock or the send
  section refuses or the removal flag is set: `PoStartNextPowerIrp`, then completed with
  `STATUS_DELETE_PENDING`, then the remove lock released if it was
  acquired; never passed down. **Lc**, cleanup and close: completed
  with success, since neither may fail.
- **P0**: passed down, with the completion routine that releases the
  remove lock; no state changes. A query answered this way is answered
  with success.
- **P1** start: passed down first and waited for; if the lower drivers
  failed it, completed with their status, nothing changed. Then, one
  start or INFO at a time. On NT, the sample gets the bus interface
  before reading the resources, location properties and function ID.
  On 9x, it reads the resources and gets the function ID from a PCI
  configuration IRP. It then maps BAR0, asks msi4nt once for the
  function's capabilities (INFO reports that answer) and takes the
  device over in sections. It verifies that the engines are at rest
  within a second, masks the causes and reads them back quiet. Any failure gives the
  mapping and the interface back, forgets the back-end and leaves the
  state *added* (also from *stopped*): a start that fails leaves
  nothing behind. On success, under the state lock: *started*,
  hardware power D0; then `PoSetPowerState` reports D0. May touch the
  device: the take-over, in sections.
- **P1r**, a start on a device that is started or has a query pending:
  admission closed (the state becomes *added*), the run waited for,
  the mapping and the interface given back; **only then** is the
  request passed down, as P1 passes it. The lower drivers may change
  the device or its resources when they see the start, so nothing of
  the old start is in use when they do. If they fail it, the restart
  has failed: the request is completed with their status and the state
  stays *added*, with nothing mapped; the device that was running is
  not kept running.
- **P1x**: completed with `STATUS_NO_SUCH_DEVICE` without being passed
  down; nothing is mapped.
- **P2** query-stop: admission closed (*stop pending*, prior
  *started*, reason "stop"); the run waited for; success, passed down.
  Never refused: a run is ended, not defended. The ending run masks
  and makes its ordinary disconnect, in D0. **P2s** (built
  2026-11-22; it changes "never refused" for this one case; decided:
  owner, 2026-11-22: "Refuse it, as built (Recommended)", to the question "MSI4NT finding 3 changes a decided rule (record 02: stop/remove queries are 'never refused'). In the sample, a stop or remove query arriving while the connection is kept asleep: what should happen?"; the option read: "The query is refused while asleep (Device Manager says the device can't be stopped now); after wake everything works."): a query-stop that comes while a run keeps its connection
  across a sleep (section 6.2) is refused with `STATUS_UNSUCCESSFUL`,
  not passed down, nothing changed: that connection can be ended in
  order only in D0, and the run cannot get back to D0 while the query
  waits behind it. Decided under the state lock the run marks the
  connection kept under, so a query either is refused or has closed
  admission before the run could keep it. Windows cancels the query;
  the cancel finds no pending state (P3n).
- **P3** cancel-stop: passed down and waited for; the state is the
  saved prior again; completed with success. Nothing is connected or
  re-armed, since no connection outlives a run. **P3n**: the same
  without a state change: a cancel-stop restores only *stop pending*.
- **P4** stop: admission closed (*stopped*, reason "stop"); the run
  waited for; the mapping and the interface given back; passed down.
  No register is written: outside a run the causes are masked.
- **P5** query-remove: admission closed (*remove pending*, the prior
  state saved: *added*, *started* or *stopped*; reason "stop"); the run
  waited for; success, passed down. From here creates are refused
  (R1x). **P6** cancel-remove: passed down and waited for; the state is
  the saved prior again; completed with success. **P6n**: the same
  without a state change (a cancel-remove also comes to a device that
  saw no query): it restores only *remove pending*. **P5s** (built
  2026-11-22; decided with P2s, by the same answer): a query-remove while a run keeps
  its connection across a sleep, refused as P2s is (P6n follows).
- **P7** surprise removal: admission closed (*surprise-removed*, the
  removal flag set, reason "removal"): from this step every power
  request is Lp, W1 holds no more, and the thread completes the Dx
  IRPs already held instead of passing them down (W1). Then the
  sections are waited out, after which the routine and the worker make
  no register access and the driver asks for no device power IRP; the
  run is waited for (it ends by the removal teardown); the mapping and
  the interface are given back; the request is passed down. The thread
  stays: it ends at P8. In *surprise-removed* already: the same steps,
  which find nothing to do.
- **P8** remove: admission closed (*removed*, the removal flag set if
  it was not, reason "removal") and, in the same step under the state
  lock, the thread told to end and the send section closed; the
  sections and the send section waited out; then **the thread is
  joined**. Before it ends, the thread finishes the run it
  has (by the removal teardown, down to the completed request) and
  completes every device power IRP still held as Lp; one whose passing
  down it had decided before the flag was set has gone down before it
  ends. When the thread has ended there is no run and no held device
  power IRP, and nothing of the driver can begin a request of its own
  or hand one down: the thread is gone, the sections and the send
  section refuse, no call into the lower drivers is in progress, and
  every dispatch routine answers L or Lp. What can still be
  outstanding is what has gone down already: requests passed down,
  power IRPs below, and system power
  IRPs kept by W3 or W3q with the device IRPs asked for on their
  behalf. Each holds the remove lock, and each is completed by a
  routine that needs neither the thread nor a decision: a kept system
  IRP belongs to its callback (W3), which runs when the device IRP
  completes, and that IRP is completed below or, if it reaches this
  driver now, as Lp. Then the mapping and the interface are given back
  and the device's name deleted. Then **the IRP is passed down
  first**, so that a lower driver which holds requests until it sees
  the remove can complete them, and only then
  `IoReleaseRemoveLockAndWait`, which releases this request's own
  acquisition and waits for every other. Then the device is detached
  and the device object deleted; the lower drivers' status is
  returned.
- **P9**: completed with `STATUS_UNSUCCESSFUL`, not passed down: a
  test device carries no paging, hibernation or dump file, and so no
  later notification changes the power flags the stack was built
  with.

**The cells: power**, for Windows 2000 and XP: every power IRP that is
passed down is passed with `PoCallDriver`, and `PoStartNextPowerIrp` is
called exactly once for each one received, by whoever owns the IRP
last. The owners: the dispatch routine at Lp; the completion routine
of an IRP passed down; **the device's thread** for a held Dx IRP that
it completes itself (after the removal flag is set, or told to end);
the callback for a held system IRP; the completion routine of W3 or
W3q where it keeps nothing. No dispatch routine, completion routine or
callback of the power path waits for anything: they run at up to
`DISPATCH_LEVEL`. The device object takes `DO_POWER_PAGABLE` from the
device object it attached to, at `AddDevice`, and so never has it set
above a driver that has it clear, which these systems forbid; P9 means
no usage notification changes it later. Whichever way it is, the power
path is the same, because nothing in it waits: a power IRP may arrive
at `PASSIVE_LEVEL` or at `DISPATCH_LEVEL`. The driver, as the power
policy owner, tells the power manager the device's state with
`PoSetPowerState`: D0 after a successful start and in the completion
of a D0 IRP that succeeded, and the lower state by the thread just
before it passes a Dx IRP down.

**After a removal no power IRP is passed down.** Each power cell
begins, after the remove lock, with a read of the removal flag under
the state lock; set, the cell is Lp. The flag is the rule, not the
column: a request that reads it clear has arrived before the removal
and is treated as such, and whether it still goes down is the send
section's to say: it goes down before the remove does, or not at all.
The device has been declared absent at P7 and its mapping given
back; nothing the driver could add to a power IRP after that is true
of the device.

- **W1** a device IRP out of D0, in one step under the state lock: if
  the removal flag is set, Lp. Otherwise admission closed (a
  transition pending, reason "power", system-waits) and the IRP marked
  pending and put on the list of held IRPs. Then the thread is woken
  and the dispatch routine returns pending; it does not wait. The
  thread takes its work in a fixed order: first a reserved run,
  carried out to its finishing step and its completed request (asked
  to end, it is short); then the oldest held IRP. For that IRP it
  decides under the state lock: if the removal flag is set, or the
  thread has been told to end, the IRP is the thread's to complete:
  `PoStartNextPowerIrp`, `STATUS_DELETE_PENDING`, `IoCompleteRequest`,
  the remove lock released, in that order and once. Otherwise the
  hardware power becomes not D0 and the transition is no longer
  pending; then, the lock let go, `PoSetPowerState` reports the new
  state and the IRP is passed down with the completion routine of W4.
  The run has by then masked, disconnected and made its last read of
  configuration space while the function was in D0, because the same
  thread did that first. If the lower drivers fail the IRP the
  hardware power stays not D0 until a D0 IRP succeeds. May touch the
  device: nothing here.
- **W2** a device IRP for D0: passed down; in the completion routine,
  on success and with the removal flag clear, the hardware power
  becomes D0 under the state lock and `PoSetPowerState` reports D0;
  with the flag set nothing is recorded and nothing reported; then as
  W4. Nothing is re-armed: no connection was kept. The registers are
  not touched: the next run brings the back-end to rest before it
  connects.
- **W3** a system set-power IRP: marked pending and passed down. In
  its completion routine: if the lower drivers failed it,
  `PoStartNextPowerIrp`, the remove lock released, completion goes on.
  Otherwise the routine enters a section. If the section refuses (the
  removal has won), **no device IRP is asked for**: the section is
  left, `PoStartNextPowerIrp`, the remove lock released, and
  completion goes on with the lower drivers' status; the system IRP
  was answered below, and this driver has no device left to add to
  the answer. If the section admits, the driver, as the device's
  power policy owner, calls `PoRequestPowerIrp` for the PDO (D0 for
  the working state, D3 for any other) with a callback, inside the
  section, so that P7 and P8 go on only when the call has been made
  or will not be; it then keeps the system IRP (more processing
  required). If that call fails, the system IRP gets the failure's
  status, `PoStartNextPowerIrp`, the lock released, and completion
  goes on. The requested device IRP belongs to the power manager: it
  comes down the stack as W1 or W2, or as Lp when the removal has
  been published meanwhile, a request of its own with its own hold on
  the remove lock. **The kept system IRP belongs to the callback**,
  from the successful `PoRequestPowerIrp` until it is completed, and to
  nobody else: not to the thread, which may have ended, and not to P8.
  The callback, when the device IRP has completed, gives the system
  IRP **the device IRP's status** (after a removal that is
  `STATUS_DELETE_PENDING`, the answer the device IRP got), then
  `PoStartNextPowerIrp`, `IoCompleteRequest`, the lock released. It
  starts nothing.
- **W3q** a system query-power IRP: the same delegation with a device
  *query*, the same section and the same ownership. Marked pending and
  passed down; on success, in a section, `PoRequestPowerIrp` for a
  device query-power (D0 for the working state, D3 for any other);
  the system query is kept and the callback completes it with the
  device query's status; the failures and the refused section as in
  W3. The device query the driver asked for comes down the stack as
  W4 and is never refused here while the removal flag is clear: a run
  does not stand in the way of a transition, it is ended by it.
- **W4**: passed down with a completion routine that calls
  `PoStartNextPowerIrp` and releases the remove lock.

**The cells: requests.**

- **R1** create: refused without the load-driver privilege; otherwise
  the file object is marked as this driver's, open. **R1x**: refused
  (`STATUS_DELETE_PENDING` while a remove is pending, so that an
  answered query-remove is not followed by a new handle;
  `STATUS_NO_SUCH_DEVICE` after a surprise removal).
- **R2** cleanup: admission closed for that file object (its mark
  becomes "cleaned up", and a run reserved through it is asked to end,
  reason "cancel"). A run that came through another file object is not
  touched; with the slot free only the mark changes. A ping request
  still in its dispatch routine for this file object is refused at
  admission, whichever of the two takes the lock first. Completed with
  success; waits for nothing.
- **R3** close: nothing is kept for a handle, so nothing is undone;
  completed with success. A remove that Windows held back for the
  last handle comes afterwards as its own event.
- **R4** INFO: answered from what the start recorded (the resources,
  the capabilities), the states above and the latch; reads no register
  and no configuration space and calls nothing in msi4nt beyond the
  mode. It waits its turn against a start (one start or INFO at a
  time), and a wait is allowed only at `PASSIVE_LEVEL`, where the
  programs' calls arrive: an INFO request that arrives above
  `PASSIVE_LEVEL` is refused with `STATUS_INVALID_DEVICE_REQUEST`
  before any wait. (PING's admission waits for nothing and has no such
  rule.) **R4x**: refused, `STATUS_NO_SUCH_DEVICE`.
- **R5** PING: the buffer sizes and the parameters are checked
  (`MsgRuleCheckPing`) and admission is tried (above). Admitted: the
  thread is woken and the call returns pending. Not admitted, **R5x**
  and every other refusal: the request is completed with the first
  of: cancelled
  already (`STATUS_CANCELLED`); a file object not open
  (`STATUS_FILE_CLOSED`); gone (`STATUS_NO_SUCH_DEVICE`); not started,
  or a stop or remove pending (`STATUS_DEVICE_NOT_READY`); no back-end
  for the device (`STATUS_NOT_SUPPORTED`); a quarantine earlier in
  this boot (`STATUS_UNSUCCESSFUL`, and INFO reports the latch); not
  D0, or a transition pending (`STATUS_DEVICE_POWERED_OFF`); the slot
  reserved, the run token taken or the claim thread at work
  (`STATUS_DEVICE_BUSY`).
- **R6** the cancel routine: closes admission with the reason
  "cancel", inside the cancel barrier. It completes nothing.
- **R7** the worker (the device's thread at work on the run: the
  system process, `PASSIVE_LEVEL`), the run's one owner: it alone
  calls msi4nt for the connection, asks the claim thread for the
  claim and the release, connects and disconnects the fallback's
  interrupt object, and completes the request. In order: the back-end
  at rest and masked (sections); the claim (with `/isa`); the connect,
  or the fallback after Interrupt Disable is cleared and read back;
  bound to the target processor; the first calibration; the gate
  opened and the cause unmasked; the trials; the mask; the window of
  100 ms; the gate shut; the second calibration; unbound; the
  connection ended (below); the claim released; the Enable bits read;
  the cancel barrier; the finishing step; the request completed (as
  cancelled if that was the first reason, otherwise with the result,
  which names the reason and says of a claim or a release whether it
  was answered or left); the remove lock. Asked to end, it sends no
  further trigger and goes on from "the mask". Its polling waits
  watch the asked-to-end event. A pending 9x configuration IRP waits
  for its own completion event, as described above. The worker checks
  under the state lock before beginning a claim or a connection. A run
  asked to end before those steps continues from "unbound" with nothing
  to disconnect.
- **R8** any other request: passed down, with the completion routine
  that releases the remove lock.
- **U1** `DriverUnload`: called only when every device has been
  removed, which by P8 means that no device thread, request or
  callback is left, and by R7 that no connection is; and only while
  the residency latch is clear, since the latch makes `DriverUnload`
  NULL, which also means that the claim thread was never left alone
  in a call and its record is free. It tells the claim thread to end
  and joins it (the thread is idle, so the join waits for nothing but
  the thread's own last steps), then calls `MsgIrqUninitialize`, the
  last call into msi4nt, which gives back the local APIC page's
  mapping. That call's refusal (`IN_USE`) cannot arise under the
  latch's rule; an unload routine could do nothing about it.

**Where the connection ends** (the worker, in R7, always; the gate is
shut and the thread unbound):

1. *The ordinary end*, tried when the removal flag is clear: the causes
   are masked in a section and read back quiet (the back-end
   reads its status, or its mask, and all ones is not quiet). Quiet:
   `MsgIrqDisconnect(Info, 0)`, once more after `CONFIG_ACCESS`. The
   function is in D0 and mapped: a held Dx IRP is passed down by this
   same thread only after the run, and an unmap waits for the finished
   event.
2. *The removal end*, when step 1 did not end it and the removal flag
   is set (before the run's end, or while step 1 ran: the section then
   refused the mask, or the disconnect could not confirm). The mask is
   allowed, outside a section, only if all of this holds: the
   function's vendor and device ID, read three times 10 ms apart
   through the bus interface, each read complete, each
   equal to the ID the start recorded (so not all ones, and not another
   device); the command register read, with Memory Space Enable set;
   the mapping still there (an unmap waits for the finished event);
   and the hardware power D0, which is the recorded fact and not the
   closed admission: a transition may be pending, but the IRP that
   would take the function out of D0 is one this same thread resolves
   only after the run. If any of these does not hold, nothing is
   written. Then the causes are masked and read back, and if
   they read quiet the function is disconnected with
   `MSGIRQ_DISCONNECT_ABSENT_OK`. In every other case nothing is
   written: `MSGIRQ_DISCONNECT_ABSENT_ONLY`, which only reads.
3. *Still not ended*: Bus Master Enable cleared through configuration
   space, `MSGIRQ_DISCONNECT_QUARANTINE`, the residency latch and the
   driver-wide refusal of further runs. This is the connection's final
   teardown whatever the reason (also at a cancel, a stop or a power
   transition), because no later moment owns the connection.

A connect that returned a live connection with `CONFIG_ACCESS` is ended
the same way before the run reports. The fallback's interrupt object is
disconnected with `IoDisconnectInterrupt` after the same masking rule
(step 1's mask, or step 2's under its conditions; otherwise unmasked,
which the shut gate and the removal make harmless to this driver).

**Limits and times.**

- A run's parameters (`msgrule.h`): 1 to 10000000 triggers (0 asks for
  1000), 10 to 10000 ms for a delivery (0 asks for 1000), 1 to 2048
  messages wanted (0 asks for 1). Until 2026-11-22 the driver took 1 to
  100000 triggers; the programs' own `/n` still does, and only
  `msgsoak`'s `/sn` asks for more (section 6.5).
- Ten minutes is an elapsed deadline that starts at admission. Every
  wait of the run up to the gate's shutting (for the back-end's rest,
  for a delivery, after a loss, the window) is the smallest of its own
  remainder, the deadline's remainder and one poll interval of 10 ms.
  At the deadline the trials stop with the reason "time" and the run
  goes on from "the mask". The steps after it are never cut short: the
  end of the connection, the release and the reads take what they
  take.
- Times are differences of readings of the 64-bit interrupt time; no
  sum of a reading and a length is formed.
- After a removal is reported, register access stops when the sections
  have run out: a few register accesses. The run then *ends* after
  the step it is in, and "What a waiter waits for", above, is the
  whole list of what that step can be: a wait ends within 10 ms; a
  calibration lasts 20 ms; a connect or a disconnect in progress is a
  call into msi4nt that is not interrupted; a claim or a release in
  progress is left to the claim thread. Then comes the removal end
  (three reads 10 ms apart, one disconnect, at worst the quarantine).
  The waiting request waits that long, without a time limit of its
  own.

### 5.2 Runs

**2026-11-16 and 17, in QEMU under TCG**, with the samples as this
tree builds them. Steps 1, 2 and 5 of the plan were run, and one run
each of steps 3 and 4. The driver as built writes no trace, so
everything below is what the programs printed, what the configuration
manager said of the device node (`msginst -l`) and what the service
control manager said of the two services (stopped: the image is
unloaded; running: it is loaded). Two paragraphs say otherwise of
themselves, "Where the time went" and "The `e1000e` back-end": their
runs of 17 November used a build with the driver's opt-in trace
(`MSGSMPL_TRACE`: a line for each PnP, power and file request, each
step of a run and each routine entry without a cause, stamped with the
interrupt time, written to a debug console of the emulator) and, for
the `e1000e`, the emulator's own trace of its device model. The
build this tree makes was then run once more on each system ("The
tree's build once more", below). The traced build is not the ordinary
one: each line goes to an emulated port a byte at a time, above every
interrupt and under one lock for both processors, so a time measured
with the trace compiled in is that build's time and is not offered as
the ordinary build's; and a line's time is taken before the line is
written, so the file's order across the two processors need not be
the order of the times.

| Guest | Machine | HAL | The `edu`'s own line, as reported |
|---|---|---|---|
| XP SP3 | `q35`, 2 CPUs | `halmacpi.dll` 5.1.2600.5512 | vector 183h, IRQL 7, level, shared |
| 2000 SP4 | `pc`, 2 CPUs | `halmacpi.dll` 5.00.2195.6691 | vector 81h, IRQL 7, level, shared |
| XP x64 SP2 | `q35`, 2 CPUs | `hal.dll` 5.2.3790.3959 | vector 1B2h, IRQL 11, level, shared |

The `edu` is at 0:5.0 on each. The installer is `msginst.exe`, the
amd64 build on XP x64 (the x86 one fails there inside WOW64, error
E0000235h). XP x64 asked its own question about the unsigned driver
at the install ("Security Alert - Driver Installation") and was
answered Yes; no test signing was used. The events of the lifecycle
runs were made by a helper program that is not in the tree: it ends a
process after a given time, disables and enables a device as Device
Manager does (`DIF_PROPERTYCHANGE`), reads a service's state and asks
for standby. Removal is `msginst -r` (Device Manager's Uninstall), and
`msginst -s` brings the device back.

**The bus interface.** On all three systems, and on the PIC-mode 2000
guest below, the start succeeded (device node without a problem code,
INFO answered), which it cannot without the interface (section 5.1,
"Configuration space"): the PCI driver of 2000 SP4, XP SP3 and XP x64
SP2 gives `BUS_INTERFACE_STANDARD`, and every run below read and wrote
configuration space through it.

**`msginfo`**, the same on the three systems: `RESULT USABLE`, mode
fake IRQ, the HAL named from its version resource (table above), the
functions listed with their capabilities (XP and XP x64: 8 functions,
3 with MSI or MSI-X; 2000 on `pc`: 7 and 2; the `edu` with MSI at 40h,
one message, 64-bit). In order: four runs, the third from a copy of
the program and its driver in a second folder, the fourth from the
first folder again, each ending with the service `msginfod` stopped;
two copies started together from the two folders, both `USABLE`, the
service stopped after; `/remove` from the folder the service does not
point at refused, with both paths printed, and the service left;
`/remove` from the other folder removed it (the service control
manager then knows no `msginfod`); a run after that created it again;
`/remove` again, and a second `/remove` said there is no service to
remove. No run found a driver left loaded.

**`msgping`**, 1000 triggers unless said, each run on processor 0:

| Run | XP SP3 | 2000 SP4 | XP x64 SP2 |
|---|---|---|---|
| `/own` | connect OK, vector 183h, data 0083h; 1000 of 1000, lost 0, duplicate 0, late 0; disconnect OK, Enable bits clear; `PASS` | the same on vector 81h, data 0081h; `PASS` | the same on vector 1B2h, data 00B2h; `PASS` |
| `/isa` | claim OK (IRQ 3), vector 1B2h, IRQL 10, data 00B2h; 1000 of 1000; disconnect OK, release OK; `PASS` | IRQ 3, vector 51h, IRQL 4, data 0051h; `PASS` | IRQ 3, vector 1A2h, IRQL 10, data 00A2h; `PASS` |
| neither | connect `NO_VECTORS` (the line is shared), INTx fallback, 1000 of 1000, affinity both processors; `FALLBACK PASS` | the same | the same |
| `/nofallback` | `NO_VECTORS`, no run; `FAIL` | the same | the same |
| `/own /n:200`, `/isa /n:200` | `PASS`, `PASS` | `PASS`, `PASS` | `PASS`, `PASS` |
| `/attach` | "attach mode is reserved; unsupported in this release", exit code 2, no device opened | the same | the same |

In every run the routine's entries equalled the deliveries, none
without the device's cause, and none came in the 100 ms after the
mask. Latencies of the first three runs, in microseconds (minimum,
average, maximum), recorded as section 5 asks and saying nothing about
a machine: XP 64.8 / 84.8 / 497.7, 64.0 / 99.1 / 804.7 and 64.1 / 93.9
/ 841.8; XP x64 1.1 / 1.6 / 133.6, 1.1 / 1.4 / 121.3 and 1.8 / 2.1 /
126.7; 2000 none for the `/own` run (its two calibrations read
30075444478 and 28037121043 counts a second, and the program reports
no latency when they disagree), then 7.0 / 10.6 / 109.0 and 7.0 / 10.3
/ 59.8. Over all the runs of these two days the program printed
"latency not measured" for two reasons and no other: deliveries taken
on the other processor, in fallback runs, whose line has both
processors (36 runs on XP, 47 on 2000, 66 on XP x64); and
calibrations that disagreed (158 runs on the 2000 guest, 6 on XP x64,
none on XP).

**The lifecycle runs** (step 5). Three ways of meeting a run were
used, because a tool that disables or removes a device reaches the
driver only one to nine seconds after it is started, so that a delay
cannot aim at a phase: an event after a run that had finished; an
event during a run of 100000 triggers; and short runs (50 triggers)
started one after another in the background while the event was made,
which then lands wherever it lands. What the run printed says where:
"ended early: a stop was asked" with the number sent (0: before the
first trigger; 50 of 50: in the window after the mask), "claim not
waited for" (the stop came while the claim was in the claim thread's
hands) and "release not waited for".

| Leg | XP SP3 | 2000 SP4 | XP x64 SP2 |
|---|---|---|---|
| The program ended 1.5 s into a run of 100000 (`/own`, `/isa`, neither), then a run of 50 | the process gone 32, 31 and 16 ms after; the next runs `PASS`, `PASS`, `FALLBACK PASS` | gone 32, 15 and 16 ms after; the same | not reached: there the run of 100000 was over within the 1.5 s |
| Disable, and remove, after a run that had finished (`/own`, `/isa`, neither; 6 of each per option, 8 on XP x64), then enable or rescan and a run of 50 | every time: the device node disabled (problem 22) or gone, the device back, the run passing; the service as the last row says | the same | the same |
| Disable, and remove, during a run of 100000, `/own` | 5 and 4: the run "ended early: a stop was asked" with as many delivered as sent (24741 to 47061) and none lost, disconnect OK, Enable bits clear; back, and the next run passes | 4 and 4, the same (38755 to 67698) | 5 and 7, the same |
| the same, neither option (the fallback's own interrupt object) | 2 and 2: ended on the stop, nothing lost; back, `FALLBACK PASS` | 2 and 2, the same | 5 and 3, the same |
| the same, `/isa` | 3 and 3: ended on the stop, disconnect OK, **"release not waited for"**; the service still running, and INFO from then on: "it stays loaded until the restart"; the next `/isa` run claims IRQ 3 again and passes | 3 and 3, the same | not reached (the run is over too soon); the loop legs reach it |
| Short runs in a loop, `/own`: 8 disables and 8 removals | 5 met a run, all in the window (50 sent) | 11 met a run: 3 before the first trigger, 8 in the window | 11, all in the window |
| the same, neither option | 8 met a run: 1 before the first trigger, 7 in the window | 11: 1 and 10 | 8, all in the window |
| the same, `/isa` | 14 met a run: **11 during the claim** ("claim not waited for", nothing connected, the run ended), 3 at the release | 15: 10 during the claim, 5 at the release | 14: 10 and 4 |
| after each of those 144 loop legs | the device back and a run of 50 passing, every time; with `/isa` the next claim got IRQ 3 again, so the claim thread had finished and released what was left to it | the same | the same |
| Unload | the service stopped after every disable and every removal up to the first claim or release that was left; running after every one from then on, in that boot | the same | the same (and stopped through all 32 `/own` and fallback loop legs, which ran before any `/isa` leg in that boot) |

Counted over every leg of the three guests in which the device was
found disabled or gone afterwards (463), the service was stopped
exactly when no claim or release had been left earlier in that boot,
and running otherwise. No leg hung, no guest crashed, no run reported
a lost, duplicate or late delivery, no disconnect returned anything
but OK, and no quarantine arose: the removal end and the quarantine of "Where the
connection ends" were not reached. Every event that met a run ended
it with the reason "stop", which is what a query-remove gives, with
the program's handle still open. (The traced legs of 17 November show
the request itself: `IRP_MN_QUERY_REMOVE_DEVICE`, and the remove after
it.)

**Where the time went.** In the timed legs on XP and on 2000 (a run of
100000 started, the tool two seconds later) the tool took 4 to 17 s
to return, against 1.4 to 2.4 s for the same tool on a device with no
run; on XP x64 it returned in under a second and a half either way.
The number of triggers the run had sent grew with the run's whole
duration, so by the counts the request reached the driver at the end
of that time. The driver's trace (17 November) has the times:

| | XP SP3 | 2000 SP4 |
|---|---|---|
| From the tool's start to the query-remove at the driver, no run | 1.6 s | 1.25 s |
| the same, two seconds into a run of 100000 (three legs each) | 6.3, 5.0, 4.8 s | 11.2, 10.2, 11.7 s |
| The query-remove held by the driver: admission closed, the trials ended, the disconnect, the request completed, the waiter released | one clock tick at most (16 ms) | within one tick |
| The program's cleanup and close | in the tick the query was answered | the same |
| The remove after the query | 140 ms (31 ms with no run) | 110 to 125 ms (within a tick with no run) |

In these six traced legs the long interval comes **before the
query-remove reaches this driver**: the first request the trace has
from the PnP manager, the query for the removal relations, is in the
same tick as the query-remove, and the driver's handling of the query
(the wait that section 5.1 designs, a request waiting for the run)
ends within a tick. Where the time before that goes (the tool, the
configuration manager, the PnP manager, the guest's scheduling) the
driver's trace cannot say, and the times are the traced build's.

*What it is not.* Builds of the driver that differ in one thing each
were put through the same legs on XP (two disables and a removal each;
the tool on a device with no run: 1.7 to 2.4 s):

| The run's thread | Triggers a second | The tool, in seconds |
|---|---|---|
| as built | 3400 to 4800 | 4.1 to 9.1 (nine legs) |
| at the lowest priority there is (`KeSetBasePriorityThread`) | 3000 to 3500 | 4.5, 4.3, 5.3 |
| a busy stall of 2 ms before each trigger and no wait: as busy, as bound and at the same priority as built | about 300 | 1.8, 1.7, 2.6 |
| a sleep of 2 ms before each trigger | about 60 | 1.8 to 2.9 (six legs) |
| not bound to the target processor | 4100 to 5100 | 16.5, 19.6, 22.1, and the run reached its 100000 before the request arrived |

In the third and the fourth row the program's handle is open and its
control request pending exactly as in the first, and the tool is as
fast as on an idle device: an open handle and a pending request do
not by themselves explain the delay. Windows documents no such hold
either: the
PnP manager sends the query and, on 2000 and later, fails it
afterwards if a handle is still open; here the handle was closed in
the tick the query was answered, and every disable and removal went
through. The third row's thread is as busy on its processor as the
first's, and the second's gives way to every other thread: the
thread's priority alone, or its hold on a processor alone, does not
explain it either. In these rows, three to nine legs each on one
guest, the tool's time goes with the rate of the trials; some of the
builds carried the trace. (Unbound, the thread and the routine load
both processors.)

*What the trials slow.* With runs of 100000 following one another in
the background, a helper timed 600 million multiply-and-adds, which
never enter the kernel, then 20000 opens and closes of a registry key,
then a disable; and the same with nothing running, before and after:

| Milliseconds | XP SP3 | 2000 SP4 | XP x64 SP2 |
|---|---|---|---|
| the arithmetic, nothing running | 1000 to 1063 | 906 to 953 | 829 to 953 |
| the arithmetic, runs in progress | 1063 to 1125 | 985 to 1094 | 875 to 953 |
| the registry opens, nothing running | 1109 to 1297 | 1454 to 1703 | 141 to 157 |
| the registry opens, runs in progress | 2344, 3062, 3390 and once 17187 | 10437 to 22484 | 156 to 203 |
| the disable, nothing running | 1657, 1656 | 1469, 1406 | 718, 672 |
| the disable, runs in progress | 4062, 4250 | 9078, 6875 | 828, 719 |

What was measured is one workload of each kind, a few samples each.
The arithmetic loop took up to a tenth longer with runs in progress.
The registry opens took two to three times as long on XP (once
fourteen times), seven to fourteen times on 2000, and up to a third
longer on XP x64, whose runs made some eighty times as many triggers
a second (a run of 100000 lasts 0.3 s there, 25 s on XP); the disable
followed the registry opens on each system. So the slowdown is not
the design's wait (a tick, above), and it does not go with the
interrupt load as the guest counts it. The reading offered, an
inference and not a result: on the two x86 guests under this
emulator, the trials' traffic (a register write, a message, an
interrupt through the HAL and the routine's two register accesses
for each trial) slows some kernel-mode work on the other virtual
processor. **The mechanism is unresolved.** Nothing here isolates a
cause inside the emulator, rules out a part played by the guest's own
scheduling or locking, or shows that kernel-mode work in general is
affected: two kinds of it were timed. It would take the emulator's
own instrumentation, and these runs have only the guest's side.
Whether a machine shows any of it is the board phase's to say. The
load is the sample's all the same: the trials do not wait (section
5), and a run that paused between its trials did not show it, as the
third and fourth rows of the table before say.

**The eject, and no surprise removal.** On the 2000 guest (`pc`
machine) the `edu` was unplugged through the emulator's monitor 1.5 s
into a `/own` run of 100000: the emulator reported the device deleted
0.2 s later, the run had "ended early: a stop was asked" with 8557
sent and delivered, disconnect OK, and the device node was then not
present, also after a rescan. That is the system's own eject (a
query-remove, a remove, then the slot's eject), not a surprise
removal. On the `q35` guests the emulator refused the unplug ("Bus
'pcie.0' does not support hotplugging"). No `IRP_MN_SURPRISE_REMOVAL`
was produced on any system, so cell P7, the removal flag met by a run
in progress, and the removal end are **not shown**.

**Standby.** XP SP3 and XP x64 SP2 offer none on these guests (the
power capabilities report no S1, S2 or S3; XP x64 reports S4 and has
no hibernation file). 2000 SP4 on `pc` offers S3. Three legs there,
the driver loaded: standby asked with no run in progress; asked 1.5 s
after a `/own` run of 100000 was started; and the same after a `/isa`
run. Each time the emulator showed the machine suspended when it was
looked at (25 s later in the two legs with a run). That is all these
legs show: **the system entered standby after standby was asked for
while a run had been started.** What the two runs printed is not
known, and there was no trace of the power requests, so it is not
shown that a run was still in progress when the device's power
request arrived (it may have ended first), nor that the request cell
W1 holds was held and let go behind a run. The overlap, and the power
cells W1 to W3q with a run in progress, are **unverified**. Nothing
after the sleep is shown either, because this guest does not resume:
on the wake event it starts from cold (design record 05, section 3,
found the same of this machine). A run after a resume, the D0 cell
(W2) after a sleep, and a sleep on XP or XP x64 are **not shown** by
these guests as they were configured; section 5.3 ("The sleep and the
wake") has a hibernation on each of XP and XP x64 with other settings.

**The `e1000e` back-end** (step 3): QEMU's `e1000e` at 0:7.0
(8086:10D3; the query found MSI 1, MSI-X 5; the connection is MSI),
on XP SP3 with the driver installed on it alone, on 2000 SP4 and XP
x64 SP2 beside the `edu` (`msgping /d:1`).

*The first runs* (16 November, XP): the start, the bus interface and
INFO as with the `edu`; a run ended by ending the program (gone 16 ms
after), and a removal and rescan with the service stopped in between.
Every trigger was delivered and none lost, but the routine was entered
some more times without the device's cause (`/own`: 1018 entries for
1000 triggers; `/isa`: 1019; `/own /n:200`: 210; runs of 50: 51, and
50 followed by 53), which the pass rule then counted as duplicates:
`RESULT FAIL`. On the INTx fallback the same device gave 1000 of 1000
with no such entry.

*What the extra entries are* (17 November): messages the device model
sends, one routine entry for each. The emulator's trace of the model's
interrupt events (`-trace "e1000e_irq_*"`) was written beside the runs,
and the driver's own trace (below) in one batch. On the msi4nt path:

| Batch | Triggers | Routine entries | of them without a cause | MSI messages the model logged |
|---|---|---|---|---|
| XP SP3, first traced batch | 5700 | 5722 | 22 | 5722 |
| XP SP3, second | 11000 | 11077 | 77 | 11079 |
| XP SP3, third (with the driver's trace) | 11000 | 11024 | 24 | 11024 |
| 2000 SP4 | 11000 | 11035 | 35 | 11035 |
| XP x64 SP2 | 11000 | 11001 | 1 | 11001 |

The model logs a message in two places: when a cause is set and no
throttle interval is running (it then starts one), and when an
interval ends with an enabled cause pending. A trigger that falls
inside an interval is held to its end, which is one message. But a
trigger that was sent at once is sent **again** at the end of the
interval it started if the routine has not read ICR by then: in the
first batch the trace has that pair, the two sends one after the other
with no read of ICR between them, 22 times, for 22 entries without a
cause; in the second 79 times for 77; in the other three as many
times as there were such entries (24, 35 and 1). The interval is the 82574's interrupt throttling (ITR),
which the model keeps at 128 microseconds or more whatever a guest
writes. At each of the 24 entries without a cause in the third batch
the driver's trace has ICR read as zero: the first entry had taken the
cause.

What that establishes, and how. The evidence is the comparison of the
emulator's trace, its sends and its reads of ICR in the order of the
emulator's own clock, with the routine's entries: in four of the five
batches every entry without a cause is matched, in number, by a
repeated send with no read of ICR between the two, and the sends
equal the entries. In those batches the model's repeats account for
the entries beyond the triggers, and nothing in them suggests an
entry that msi4nt added. It is the trace that says so; the driver's
counts could not (section 5, "What is counted"), and the equality of
two totals alone would not exclude a lost message made up for by an
added entry. The second XP batch is short of that account by two: the
model logged 11,079 sends and the routine was entered 11,077 times,
79 repeats against 77 entries without a cause. Two messages have no
entry of their own. That fits two repeats arriving while their first
message was still pending at the processor, where two requests for
one vector are one interrupt; these traces do not show the
processor's side, so for that batch this is the likely reading and
not a finding. Only the traced batches of this table are covered:
a run without the emulator's trace beside it has no such account,
which is why its result is qualified. The back-end's order of
acknowledging has no part in the repeats: nothing the routine does
after its read recalls a message that has gone. The fallback has the
same throttle and showed no extra entry; a line that is asserted
twice is asserted. Whether an 82574 on a board repeats a message in
the same way is not shown by an emulator, and the qualification of
section 5 covers the real device with the emulated one.

*The rule* is section 5's ("What is counted"): on a device that may
repeat a message an entry without a cause is reported apart, is not
counted as a duplicate, and leaves the run **qualified**. The batches
of the table were run on each of the three systems with the build of
that day, whose rule let such a run pass and which printed `RESULT
PASS` for each of `/own`, `/isa`, `/own /n:200`, `/isa /n:200`, `/own
/n:50`, `/isa /n:50` and `/own /n:3000`, each with its second run
(which asks for all the device's messages and is granted one), and
`FALLBACK PASS` for the run with neither option. By the rule as it
now stands every one of those runs that had an entry without a cause
is `QUALIFIED`: its delivery checks passed, and what resolves the
other check for these batches is the trace comparison above, not the
program. (The runs with the present build are in section 5.3.)
Latency on the msi4nt path over a batch, smallest minimum / mean of
the averages / largest maximum, in microseconds: XP (third batch) 83
/ 577 / 3401; 2000 20 / 135 / 772; XP x64 15 / 628 / 14324. These
figures include the throttle's delay as well as the path's and do not
separate them: about half the triggers (5378 of 11079 messages in the
second XP batch) wait for the end of an interval, so the averages are
no measure of the path.

**The PIC-mode HAL** (step 4), 2000 SP4 on `q35` with the "Standard
PC" HAL (`hal.dll`), one CPU: `msginfo` gives mode none and `RESULT
NONE`; the driver starts (the bus interface is given there too);
`/own` and no option: connect `HAL_UNSUPPORTED`, INTx fallback, 1000
of 1000, `FALLBACK PASS`; `/isa`: claim `HAL_UNSUPPORTED`, the same
fallback; `/nofallback`: no run, `FAIL`. The clean-refusal row of
section 4 on that HAL.

**The tree's build once more** (17 November, after the changes these
runs led to; no trace). On each of the three systems, with the `edu`:
`/own`, `/isa` and the two runs of 200 `PASS`, no option `FALLBACK
PASS`, `/nofallback` no run; then a disable and a removal two seconds
into a `/own` run of 100000, a disable into a run with neither option
and one into a `/isa` run, each followed by a run of 50. On XP and on
2000 each of the four runs "ended early: a stop was asked" with as
many delivered as sent (23923 to 40710 on XP, 50635 to 77445 on 2000),
the disconnect OK where there was one, the Enable bits clear, the
service stopped afterwards and the next run passing; the `/isa` leg
with "release not waited for", the service running after it and the
next `/isa` run passing. On XP x64 the runs of 100000 were over before
the tool arrived, and passed. On XP the `e1000e` runs of the table
above once more, with that day's rule: every one printed `PASS`, the
fallback `FALLBACK PASS`, with between none and eleven entries
without a cause reported in a run (qualified, by the rule as it now
stands, wherever there was one).

**Not run, or not shown.**

- By these guests alone: a surprise removal, a stop (P2, P4) as
  distinct from a remove, and a start on a started device (P1r). The
  test-only filter of section 5.3 (a test tool, not kept in the tree)
  made Windows send all three; what
  that showed, and what it cannot (a device that has really gone, the
  quarantine, a start in place that succeeds), is there.
- The Dx and system power cells (W1 to W3q) with a run in progress:
  standby was entered after a run had been started, and no more is
  known (the standby paragraph); section 5.3 has two hibernations
  that met a run, without a trace of the requests.
- An event at the connect, at a calibration or at the disconnect
  itself was not told apart from its neighbours: the program reports
  the number sent and what was waited for, not the step.
- `MSGIRQ_STATUS_CLAIM_KEPT`, a quarantine, and the refusal of runs
  after one.
- XP SP3 and 2000 on the uniprocessor HALs, the MPS HALs, and any
  accelerator but TCG.
- The claim thread's own time: how long a claim that was left stayed
  in the PnP manager was not measured; the next run's claim, a few
  seconds later, found it finished each time. (What a claim and its
  release cost a run that nothing interrupts was measured later: the
  last paragraph of this section.)
- What inside the emulator makes a run slow the other processor's
  kernel-mode work on the x86 guests ("Where the time went"), and
  whether a machine does the same.
- An 82574 on a board: whether it repeats a message as the emulator's
  model does.

**What the runs say about the two contracts** of "What a waiter waits
for". Neither was seen broken: in the legs with a run in progress the
PnP request that waited for the run returned, every time, and the
tool that made it returned 0.27 to 0.70 s after the run's program had
ended (the timed legs), with a disconnect (msi4nt's, or the fallback's
`IoDisconnectInterrupt`) made inside that wait. As the section says,
that proves nothing beyond these systems and this stack, which was the
PCI driver's device object with no filter. The claim is the part the
runs bear on: in 31 of the 48 `/isa` loop legs the stop arrived while
the claim was still outstanding; the worker left the claim, the
query-remove was answered, and the next run's claim, seconds later,
found the earlier one finished. That much was observed. Why the
claims were outstanding was not: how long a claim takes on an idle
system was not measured, and nothing recorded what an outstanding
claim was waiting for. **As a hypothesis**, that share fits a claim
that does not return while the PnP manager is busy with the device's
removal; if that is so, a worker that waited for its claim there
would have been waited for by the request the claim was waiting
behind. The runs are consistent with the design's reason for the
claim thread and do not establish it. A plainer reading is at least
as good. On the idle XP guest (17 November, four runs of each) a
`/own` run of 50 triggers took 0.50 to 0.56 s from the program's
start to its end and a `/isa` run 1.08 to 1.19 s, so a claim and its
release together cost about 0.6 s of a run of 1.1 s: an event that
lands at random in a loop of such runs meets a claim or a release
more often than not, whatever the PnP manager is doing.

### 5.3 A filter for the removal and stop paths (a test tool, not kept in the tree)

Section 5.2 leaves three things of section 5.1 unshown because its
guests gave no way to make Windows send them: a surprise removal (P7,
the removal flag met by a run in progress), a stop as distinct from a
remove (P2, P4), and a start that follows a stop. This section is the
record of a rig for them and of what was read with it. The rig's
filter driver was a **test tool used for the runs below** (2026-11-17)
and **is not kept in the tree** (owner, 2026-11-17): the repository
holds its results, here, and not its source. It was never a sample and
was in no release. It is described closely enough for the runs to be
read, and for such a tool to be written again by whoever needs one.

**What it was.** `msgflt.sys`, an upper filter driver for the sample
device (some 250 lines of C), with an INF of its own (`msgsmplf.inf`:
`msgsmpl.sys` as the function driver, as in `msgsmpl.inf`, and
`msgflt` in the device's `UpperFilters`) and a console program,
`msgfltc.exe`, built for x86 and amd64 with the samples' toolchains.
The samples' build and `msgsmpl.inf` knew nothing of it. The sample
driver in these runs was the tree's ordinary build, unchanged and
untraced.

**What it did.** An upper filter's device object is the top of the
device's stack, so every request for the device reaches it first,
those opened through the sample's name `\\.\MSGSMPL<n>` too. The filter
passed everything down untouched, with two exceptions:

- one private control request (`IOCTL_MSGFLT_REPORT`, a code outside
  the samples' own, with one value: a `MSGFLT_REPORT_*` selector of
  the filter's own, for "failed", "rebalance" or both; it was not a
  `PNP_DEVICE_STATE` bit mask). The filter turned the selector into
  the `PNP_DEVICE_STATE` bits by the names the driver kit's headers
  give them, remembered the bits, called `IoInvalidateDeviceState` for
  the device's PDO and completed the request. `msgfltc fail`,
  `msgfltc rebalance` and `msgfltc both` sent it, through a handle
  that needed the load-driver privilege like every other handle to the
  device, and closed the handle at once;
- `IRP_MN_QUERY_PNP_DEVICE_STATE`, which Windows sends in answer to
  that call: the filter set the remembered bits in the request's
  answer, with success, before it passed the request down, and
  forgot them. The answer was given once.

It read and wrote nothing of the device: no register, no
configuration space, no resource.

**The documented outcomes**, from Microsoft's driver documentation
(`IoInvalidateDeviceState`: "the PnP manager sends an
IRP_MN_QUERY_PNP_DEVICE_STATE request to the device stack";
`IRP_MN_QUERY_PNP_DEVICE_STATE`: handled from the top of the stack
down, each driver changing only its own bits; "Handling an
IRP_MN_SURPRISE_REMOVAL Request", with its table of the
`PNP_DEVICE_STATE` bits):

| Reported | Documented | So the driver should see |
|---|---|---|
| `PNP_DEVICE_FAILED` ("the device is present but not functioning properly") | one of the listed reasons for `IRP_MN_SURPRISE_REMOVAL` on Windows 2000 and later; "after this IRP succeeds and all open handles to the device are closed, the PnP manager sends an IRP_MN_REMOVE_DEVICE" | P7, then P8 once the program's handle is closed |
| `PNP_DEVICE_RESOURCE_REQUIREMENTS_CHANGED` alone ("the resource requirements for the device have changed") | that meaning and no more: the stop before resources are assigned again is what Microsoft attaches to the two bits together (the next row), not to this one, and no page read gives a sequence of requests for this bit alone | nothing is predicted; what was sent is recorded with the runs |
| both | "the device must be stopped before the PnP manager assigns new hardware resources (nonstop rebalance is not supported for the device)" | a stop and a start; whether a query-stop comes first is not said |

The runs record what each system did send ("Runs with the filter",
below: the first row and the third came as documented; for the second,
where nothing is documented to compare with, the sequence observed is
a start with no stop before it, which contradicts no documented
requirement). For that the filter could write a line for each Plug and
Play request it was sent (the minor code, with the time), and for its
own two steps, to an I/O port named at its build (`MSGFLT_PORT`),
where the emulator's debug console took it. Being the top of the
stack it saw each request before the sample did; the lines are the
record of what Windows delivered. Built without the macro it wrote
nothing.

**What such a rig cannot show.**

- *A device that has gone.* The `edu` is still there and still
  answers: its registers read what they hold and configuration space
  reads its real values, not all ones. So the driver's removal flag
  and everything that follows from it in the driver (P7, the run
  ended with the reason "removed", the join at P8, the unload) is
  exercised, but msi4nt's own handling of an absent function is not:
  no read that fails or returns all ones, no `CONFIG_ACCESS` at the
  disconnect, and therefore **no quarantine** and no kept claim.
  Those need a device that really leaves.
- *The bus driver's part.* A removal that the bus reports begins with
  a query for the bus's children; here the bus driver is told nothing
  and reports nothing.
- *New resources.* Whatever stop and start Windows makes, the device
  gets the resources it had: a start with a different line or a
  different memory range is not produced.
- *The stack of section 5.2.* With the filter there is a device
  object above the sample's. Nothing is between the sample and the
  bus driver, so the two contracts of "What a waiter waits for" meet
  the same lower stack; the requests arrive through one more driver.
- *Power.* The filter passed power requests through and made none.

**Runs with the filter** (2026-11-17), in QEMU under TCG on the three
guests of section 5.2, with the sample driver and the programs as the
tree builds them (no trace) and the filter built with its log; the
device installed with `msgsmplf.inf`. A leg is: runs started one after
another in the background (of 100000 triggers, or of 50) until one
does not pass; `msgfltc` between 150 and 2800 ms later; three seconds;
then what the last run printed, the device node's state
(`msginst -l`), the service's state, and a run of 50 with the same
option. A leg with no run is the same without the runs. On the 2000
guest a device that Windows removed as failed comes back only with a
restart of the system, so there each such leg is one boot and its
closing run is made after the restart.

*What Windows sent.* The filter's log, the same on every leg of a
kind on a system (the counts are the legs below):

| Reported | XP SP3 | 2000 SP4 | XP x64 SP2 |
|---|---|---|---|
| `PNP_DEVICE_FAILED` | the query for the state; a query for device relations; `IRP_MN_SURPRISE_REMOVAL` in the tick of the report or the next; `IRP_MN_REMOVE_DEVICE` 30 to 130 ms after it | the same | the same |
| both bits | the query for the state; `IRP_MN_QUERY_STOP_DEVICE`; the queries for the resource requirements and their filtering; two queries for an interface; `IRP_MN_STOP_DEVICE`; `IRP_MN_START_DEVICE` | the same | the same |
| `PNP_DEVICE_RESOURCE_REQUIREMENTS_CHANGED` alone | the query for the state; the queries for the resource requirements and their filtering; two queries for an interface; **`IRP_MN_START_DEVICE` with no stop before it**; then, that start having failed, a query for device relations, `IRP_MN_SURPRISE_REMOVAL` and `IRP_MN_REMOVE_DEVICE` | the same | the same |

The first two rows are the documented outcomes. For the third the
documentation names no sequence (the table above), so there is nothing
it departs from; what was sent is a start to a started device with no
stop before it, cell P1r, which section 5.2 had no way to produce.
What the legs establish about it differs by system, and is four
things, not one:

- *On all three systems* the filter's log shows `IRP_MN_START_DEVICE`
  with no `IRP_MN_STOP_DEVICE` before it and then the removal of the
  device, and the device node afterwards had a problem code (12 on XP
  and XP x64, 10 on 2000); the device came back with a restart of the
  system. That is the sequence of requests and its end, and no more.
- *One leg, on XP, with the driver's trace compiled in* shows what
  became of the start there: the driver gave up its old start
  (admission closed, the run waited for), passed the request down, and
  **the stack below it returned `C0000229`** (`STATUS_FAIL_CHECK`); the
  driver completed the start with that status and kept nothing. The
  trace is the sample's own, so it says that the status came from
  below the sample and not which lower driver returned it; the PCI
  driver is the one below it in this stack and is the likely source,
  and that is an inference. No traced leg was made on 2000 or on XP
  x64: that the start failed there for the same reason, in the same
  place, is not shown; the same requests and a problem code after them
  are.
- *XP's and 2000's legs with a run* (two on XP, one on 2000, below)
  have readable results, and they exercise the teardown half of P1r:
  giving the old start up with a run in progress.
- *XP x64's one leg* is of the batch whose output was mixed (below): it
  establishes the sequence of requests and the problem code, and gives
  no result of a run in progress that can be trusted.

The other half of P1r, starting again on what a new start brings, is
reached on no system: every such start failed. P1r is validated in
part only.

*How the sample behaved: the surprise removal.*

| | XP SP3 | 2000 SP4 | XP x64 SP2 |
|---|---|---|---|
| Legs | 20 | 9, one a boot | 21 |
| no run | 2 | 1 | 3 |
| `/own` | 6: three during the trials (40, 5925 and 15825 sent), two in the window after the mask, one between two runs | 3: two during the trials (1843, 7452), one in the window | 6: two during the trials (46246; 64942 sent and 64941 delivered, the last trigger not yet delivered and none lost), three in the window, one after the window and before the Enable bits were read |
| neither option (the fallback's interrupt object) | 6: three during the trials (3678, 3736, 6345), two in the window, one between two runs | 2: one during the trials (5454), one between two runs | 6: one before the connect, one before the first trigger, one during the trials (40376), two in the window, one after it |
| `/isa` | 6: four during the claim ("claim not waited for", nothing connected), two during the trials (11810, 13467) with "release not waited for" | 3: one during the claim, one during the trials (7498) and one in the window, both with "release not waited for" | 6: four during the claim, one during the trials (45244) with "release not waited for", one between two runs |

In every leg that met a run the run "ended early: the device was
removed", with as many delivered as sent (but for the one trigger in
flight on XP x64), none lost, no duplicate and no late entry; the
disconnect was `OK` wherever a connection had been made; nothing was
quarantined; and the Enable bits were "not known", because the driver
reads nothing after a removal, so that each such run is a `FAIL` by
the rule, as it should be. Afterwards the device node had problem 43
on XP and XP x64 (on 2000 no problem code and no "started" in its
status), and the service was stopped, the image unloaded, after every
removal up to the first claim or release that had been left in that
boot, and running after every one from then on (every `/isa` leg):
the unload rule of section 5.2. On XP and XP x64 a disable and an
enable brought the device back and the closing run passed, 20 of 20
and 21 of 21; on 2000 the device was started again after the restart
and the closing run passed, 9 of 9. No leg hung and no guest crashed.

*The stop and the start* (both bits).

| | XP SP3 | 2000 SP4 | XP x64 SP2 |
|---|---|---|---|
| Legs | 28: 14 with a disable and an enable before the closing run, 14 with nothing between | 15: one in a boot of its own, 14 in one boot with nothing between the start and the closing run | 14, with a disable and an enable before the closing run |
| no run | 4 | 2 | 2 |
| `/own` | 8: four during the trials (2275 to 4923 sent), two in the window, two between two runs | 5: three during the trials (3148, 4421, 7032), two between two runs | 4: one before the first trigger, two during the trials (15148, 18609), one in the window |
| neither option | 8: four during the trials (1715 to 13535), one in the window, two between two runs, and one run asked for while the device was stopped, refused ("the driver made no run", not ready) | 4: two during the trials (4827, 5148), one in the window, one between two runs | 4: two during the trials (559, 18461), one in the window, one between two runs |
| `/isa` | 8: six during the claim, one during the trials (1599) and one in the window with "release not waited for" | 4: two during the claim, two during the trials (1009, 2353) with "release not waited for" | 4: three during the claim, one during the trials (56588) with "release not waited for" |

Every run that the stop met "ended early: a stop was asked", with as
many delivered as sent, the disconnect `OK` and the Enable bits read
and clear. After the start the device node had no problem, the
service was running (a stop unloads nothing), and the closing run
passed every time; in the 14 XP legs with nothing between, that run
is the first use of the device after `IRP_MN_START_DEVICE` on a
stopped device, and it passed 14 of 14. On 2000 it passed 14 of 14 in the same way. On XP x64 the same
sequence was sent 20 more times in a batch whose legs' output was
mixed by a fault of the rig (two copies of the batch at once); only
the filter's log of that batch is used.

**A limit on XP x64.** Each of its 14 closing runs followed a disable
and an enable, so it was made on a device that Windows had removed and
started afresh since the filter's start. They show that the device was
usable after that, and they do **not** show that it was usable at once
after the start the filter caused. XP and 2000 have that stronger
evidence (14 of 14 each, nothing between the start and the run); XP
x64 does not.

*The start on a started device* (the requirements bit alone): on XP
four legs, two with no run (one of them the traced one), one 1 s into
a `/own` run of 100000 and one 1.5 s into a `/isa` run. Both runs
"ended early: a stop was asked", 7392 of 7392 and 5254 of 5254
delivered, disconnect `OK`, Enable bits clear, the `/isa` one with
"release not waited for": the run was ended for the start, in the
order the traced leg shows (the old start given up before the request
goes down). On 2000 two legs: one with no run, and one 1 s into a `/own` run, which ended in the
same way with 8598 of 8598 delivered; the device node then had
problem 10. On XP x64 one leg, of the mixed batch: the same requests and
problem 12, and no result of a run that is used. So three legs met a
run, two on XP and one on 2000, and four had none that counts (two on
XP, one on 2000, and XP x64's). After the failed start the device was
removed in each leg (the filter's log). The service's state afterwards
is recorded less completely than that: it was stopped in the legs with
no run on XP and 2000, and it was running after two legs with a run,
whose boots had a claim or a release left, as the unload rule has it.
This record does not hold which two of the three legs with a run those
were, nor the third one's service state, nor XP x64's; the unload rule
after a failed start in place is therefore shown for the legs with no
run and for two legs with a run, and is not claimed for the rest.

*The `e1000e` with the present rule* (XP SP3, the batch of section
5.2's table, the emulator's trace beside it): 11,000 triggers on the
msi4nt path, every one delivered, none lost; 11,137 entries of the
routine, 137 of them without a cause; the model logged 11,140 sends,
140 of them a send after a send with no read of ICR between. So the
repeats account for the entries without a cause and three sends have
no entry of their own, as two had in the second batch of that table.
Each of the seven runs through msi4nt printed `RESULT QUALIFIED` with
its two lines and ended with exit code 5; the run with neither option
printed `RESULT FALLBACK PASS` (exit code 4), with no entry without a
cause. 2000 and XP x64 were not run again with this build.

**The sleep and the wake.** Section 5.2 could make no guest sleep and wake. Two
changes of the guests' configuration did (17 November; the tree's
build, the filter installed and idle), one attempt each:

- *XP x64 SP2, hibernation.* `powercfg /hibernate on` made the
  hibernation file. With `/own` runs of 100000 following one another,
  hibernation was asked for (`SetSuspendState`): the guest wrote the
  file and powered off, the emulator's process ending with it, and
  the same disk started again resumed, the batch going on where it
  had stopped. The run in progress "ended early: the device left D0"
  with 100000 of 100000 delivered (the request met it in its window
  after the mask), the disconnect `OK` and the Enable bits read and
  clear. After the wake `/own` and `/isa` passed and the run with
  neither option was `FALLBACK PASS`, 1000 of 1000 each.
- *XP SP3, hibernation, with no display adapter* (`-vga none`). With
  the standard VGA adapter this guest reports no S4 and `powercfg`
  answers "System does not support hibernation"; without an adapter
  it reports S3 and S4. The same sequence there: the run in progress
  "ended early: the device left D0" in the middle of its trials,
  28623 of 28623 delivered and none lost, the disconnect `OK`, the
  Enable bits clear; after the wake `/own` and `/isa` passed and the
  run with neither option was `FALLBACK PASS`.
- *XP SP3, standby*, on that same guest: standby was asked for 1.5 s
  into a run and the emulator reported the machine suspended; after
  the wake event it reported it running, but the batch had not gone
  on when the attempt was given up some minutes later, and with no
  display there was nothing to look at. A resume from S3 is **not
  shown**.

What the two hibernations show: a run was in progress when its device
left D0 (the run's own end reason says so), it was ended with nothing
lost and its connection ended with `OK` before the system slept, and
after the wake the driver made runs again on each path: a D0 after a
sleep (W2) followed by new runs.

**A limit on the two hibernations.** They do **not** establish, for
any single power request (W1 to W3q), that it was held, how and when
it was completed, what the driver does when one fails, or what
happens when a removal races one. No trace of the power requests was
taken: an interrupted run, a disconnect that ended with `OK` and
usable runs after the wake are what was seen, and the holding and the
order of the requests are read off the run's report, not observed. It
is one attempt on each of two systems, both successful, so no failure
path of the power cells was entered at all. 2000 was not tried again
(it has no `powercfg`, and its standby starts from cold, section
5.2): on 2000 no sleep with a run in progress and no wake is shown.

**What this section leaves unshown, and where it goes.** Phase 3 is
the samples' functional milestone, and its claims stop at what the
legs above show. The rest is assigned (2026-11-17; roadmap, Phase 3),
and none of it counts as exercised now:

| Not shown | Where it goes | What Phase 3 may say meanwhile |
|---|---|---|
| A device that has really gone: all-ones reads, a configuration access that fails (`CONFIG_ACCESS` at the disconnect), the quarantine, a kept claim | outside Phase 3: roadmap Q16 (the absence proof, with a device that can be removed while connected) and Q14 (the quarantine), with the validation of the teardown that belongs to them. The two need separate evidence: a disconnect whose absence proof is accepted ends with success and quarantines nothing, so a device that disappears does not by itself show the quarantine | the driver's removal flag and what follows from it in the driver, with the device still present and answering |
| A start that succeeds on a started device; a start with other resources than before | Phase 4, as lifecycle work named there | P1r in part: the old start given up, with a run in progress on XP and 2000; the start itself failed every time |
| A cancelled stop (P3) and a cancelled removal (P6) | Phase 4, as lifecycle work named there | nothing: Windows cancelled none, and neither is exercised |
| The power cells one by one (W1 to W3q), with their failure paths and a removal that races a power request | the lifecycle and power validation of Phases 4 and 8 | two hibernations that succeeded (XP x64, XP SP3), with the limit above; nothing on 2000 |
| A resume from standby (S3) | Phase 8, which owns resume | not shown on any system; the attempt on XP that did not go on after the wake event is not a pass |

**A device that has really gone, and the quarantine** (2026-11-21): shown
in QEMU with the test driver, not with the samples' driver, by the removal
and quarantine rows of `test/qemu` ([build and
test](../build-and-test.md), "The rows of Q3, Q15, Q16 and Q14"): the
function taken away by the emulator and found missing by Windows on 2000
SP4, XP SP3 and XP x64 SP2, the absence proof accepted at the surprise
removal and the connection released; a configuration access that fails
(at the removal after the surprise removal) and the quarantine that
follows, its vector held and the driver's image kept; and the quarantine
at a disable. The answers are in [design record 01](01-fake-irq.md),
section 2 (roadmap Q16 and Q14). A kept claim is not among them.

**Phase 4's runs of the cells assigned to it** (2026-11-18;
[build and test](../build-and-test.md), "The lifecycle cells handed
over from Phase 3", which has the tables), in two rounds.

*By the guest itself, with no filter*, three things could be made to
happen. A rebalance asked for by
the test driver brought, on the five installed systems, a start with
no stop before it, then a surprise removal and a remove: once more
the start failed below the driver, and a start that succeeds on a
started device is still obtained nowhere. The test driver's own run
of its stop-query and cancel-stop work passed on the three APIC-mode
systems (the connection given up, taken again, 100 of 100 messages on
it), which tries the library's part of a cancelled stop and not the
PnP manager's, and not this section's driver. And a
hibernation asked for from the batch, on XP and XP x64, and on XP
with the driver's trace through the wake: a system query for S4, a device query for D3, a
system set-power to S4, a device set-power to D3, and after the wake
a system set-power to S0 and a device set-power to D0, with passing
runs after it; that is W3q, W1, W3 and W2 each seen once on an idle
device, with no failure path and no removal race entered, and nothing
on 2000. That round left cells P3 and P6 of this section's driver
exercised by nothing.

*With a test filter of the test tree* (`test/qemu/filter`; owner,
2026-11-18: the phase does not close with those cells stated as not
driven). It is not this section's filter, which stays out of the
tree: it is a **lower** filter, below the sample's driver, so that
the driver has seen each request before the filter does anything
with it, and it is test scaffolding of the unattended runs, in no
release. With the driver built with its trace over it, on nineteen
images and three runs of each row (build and test has every image):

- **P2 and P3**: the filter fails one stop query and Windows sends
  the cancel. The driver's trace has the query (stop pending), then
  the cancel, and the run after it passed, on every image.
- **P5 and P6, twice**: once with the filter failing the removal
  query of a disable, and once with nothing armed and a handle held
  open and idle by `msgping /hold` (below), where no driver refuses
  and Windows itself does. Both times the trace has the query (remove
  pending) and the cancel, the configuration manager answered the
  disable with "vetoed", and the next run passed; with the held
  handle the driver still answered through that handle afterwards.
- **P4, and P1 on a stopped device with other resources**: the
  driver, in the test build of it that these rows install, changes
  its device's memory requirement when the filter's program has asked
  for that (the filter passes the requirements request on unchanged;
  no sample build has that code), Windows stops the device and starts
  it with the range 1 MB lower; the driver gave its mapping back and
  mapped the new range, and `/own`, `/isa` and the fallback ran on it.
  A start with another *interrupt* was obtained on 2000 on the `pc`
  machine only (IRQ 11 to IRQ 10), and the runs after it passed there.
- **W3q failing, and W4 failing below**: a system power query that
  the filter fails, and the device power query the driver sends its
  own device, failed the same way. The system stayed awake, the
  driver was sent a system set-power to S0 and asked for D0, and the
  next run passed. On XP on its ACPI HALs and on XP x64 only: the
  other systems cannot be asked to sleep, or (2000) their display
  driver refuses first.
- **W1 and W2 outside a system transition, and P8 with a set-power
  pending**: a device set-power to D3 and to D0 that the filter
  itself asks for (no run is admitted in D3, runs pass after D0), and
  a removal sent while the filter holds such a D3 below the driver:
  the driver's remove completed once the filter let the request go,
  and the device, found again, ran.

What those runs do **not** show: a run in progress at any of these
requests (the device was idle, or held by an idle handle; this
section's legs above have runs in progress at a stop, a start and a
surprise removal); a start that succeeds on a started device (P1r:
unchanged, it fails below the driver); a set-power that fails; a
removal during a *system's* power transition; a resume from standby;
the `e1000e` back-end; and everything this section lists under "What
such a rig cannot show", which holds for that filter as for this one.

*Built: `msgping /hold:<seconds>`* (proposed here on 2026-11-18 and
built the same day). A cancelled removal
(P6) can be had from Windows without a filter if a handle is open on
the device when a disable is asked for: the PnP manager's query is
then vetoed and it sends the cancel. `msgping` holds its handle only
for a run, which the driver ends at the query, and no command of the
system can open the device (R1 refuses a caller without the enabled
privilege). The option opens the device as always, makes no run,
keeps the handle for the given time (1 to 600 seconds), says whether
the driver still answers through it, prints `RESULT HELD` and exits
with code 3, a code of its own. It touches the program only, not the
driver or the library. What it gave is the second half of "P5 and
P6" above.

Also unshown, as in section 5.2: a stop or a removal aimed at the
connect, a calibration or the disconnect itself. The legs say what
the run had sent and what was not waited for, not the step.

## 6. `msgsoak`: the plan (2026-11-21), a proposal

**Written ahead of its phase** (owner, 2026-11-21): the owner allowed
Phase 8's soak to be designed and built, with the skeleton of
`docs/RESULTS.md`, before Phase 8 is reached. Phase 8 is neither opened
nor closed by it, and its runs here are first readings that show the
program working, not Phase 8's rows. Where section 2.3 leaves a choice,
the choices below are **proposals of 2026-11-21**, to stand until the
owner decides them (the first, the rounds, is decided: owner,
2026-11-21); where this section departs from section 2.3 it says
so and why. The questions it leaves for the owner are at its end.

**What is built.**

- `src/samples/msgsoak/msgsoak.c`: the console program `msgsoak.exe`,
  with `build.cmd`. It talks to the samples' driver `msgsmpl.sys`
  through the control calls of section 5 and adds no driver source.
- `msgsmp2.sys`: `msgsmpl.c` built a second time with
  `MSGSMPL_SECOND`, which changes only its device names
  (`\\.\MSGSMPB<n>`), installed with `src/samples/msgsoak/msgsmp2.inf`
  (service `msgsmp2`) on a second test device. It is the second driver
  of the two-driver leg, with its own copy of the library.
- In `msgsmpl.c`, one addition: the flag `MSGSMPL_PING_SECOND`. With
  it, once a run's connection through msi4nt is made and while the
  causes are still masked, the driver connects the same function a
  second time and reports the status (`SecondStatus` in the answer);
  `IN_USE` is the only right one, any other fails the run (in
  `MsgRuleVerdict`), and a connection made all the same is ended at
  once. Without the flag the driver does what it did.
- In `msgrule.h`: `MsgRuleRound`, the judgement of one round
  (below), and `MsgRuleSoak`, the verdict of a whole soak from its
  counts, both run by the host tests (`test/host/test_samples.c`).
- The import manifest: the platform build (`src/samples/platform/wdm/
  build.cmd`) lists the imports of `msgsmpl.sys` and `msgsmp2.sys`
  and fails an image that imports anything on neither the library's
  list for its build (`test/build/imports-default.txt`) nor the
  driver's own (`src/samples/platform/wdm/imports-glue.txt`), which is
  kept apart so that the library's share stays visible (build and
  test, "Toolchains", the import check).

**The proposals.**

1. *A soak is rounds.* **Decided** (owner, 2026-11-21, asked whether to
   accept the rounds as built, each its own connection of 10000
   triggers with the full accounting, or add one long connection held
   across the soak: "Accept rounds"); the
   rest of this item is the design as built and so decided. A soak is a sequence of runs of the samples'
   driver, here called rounds, one after the other on one device:
   each round is one control call, one connection through msi4nt,
   its triggers one outstanding with the token accounting of section
   2.3, its disconnect and the checks after it, exactly as `msgping`'s
   run (section 5, "What passes"). The program adds the rounds' counts
   up. By default a round has 10000 triggers and the soak lasts 10
   minutes (section 2.3's figure), with 100 ms between rounds;
   `/r:<rounds>` gives a fixed number of rounds instead, which is what
   an unattended row uses, so that its counts are the same at every
   run. The reason: the driver's start, stop, removal and power
   handling (section 5.1) is what was written down, reviewed and run
   in Phases 3 and 4, and a soak inside one control call would need a
   run that lives longer than the driver's limits (100000 triggers, 10
   minutes) or a new kind of run. The consequence: no connection lives
   longer than one round, and every round connects and disconnects, so
   a soak is also a long series of connect and disconnect cycles.
2. *No pacing.* Section 2.3's "configurable rate (default 5 kHz)" is
   replaced: the driver's trial loop runs as fast as one trigger
   outstanding allows, the program prints the rate it reached, and the
   load is set by the round's length and the gap between rounds. A
   pace below the round trip would be a busy wait (a stall) or a wait
   at the clock's granularity on these systems (10 to 15.6 ms), so it
   would add idle time between trials and check nothing that the
   protocol does not already: it never has two triggers outstanding.
3. *The verdict of a round is the pass rule.* `MsgRuleRound` is
   `MsgRuleVerdict` with one more answer, **cut**: a round that the
   device's leaving D0 ended, with nothing lost, duplicated or late,
   its disconnect `OK` and the Enable bits clear, at most one sent
   trial not delivered (the one in flight when the run was asked to
   end, which section 2.3 counts as neither delivered nor lost), and
   the rest of the pass rule held. A cut is accepted only in the round
   in which the program asked for a sleep; any other cut fails. The
   soak's verdict (`MsgRuleSoak`): a failing round, a cycle after
   which the device did not come back, or a load error fails it; then
   **incomplete**, a verdict new to the samples, for a leg that was
   asked for and could not be made (a sleep refused, or asked and
   cutting no round, or a cut round with no passing round after it; a
   cycle the system refused; a load that completed nothing; two
   drivers whose rounds never overlapped; a second connect asked for
   and not made); then qualified (as `msgping`'s, for a device that
   may repeat a message); then pass. Exit codes: 0 pass, 1 fail, 2
   error, 3 incomplete (not a pass), 5 qualified (not a pass), 6 not
   applicable. After the first round that lost a trial the later
   rounds are still made and printed, "for diagnosis" (section 2.3's
   attribution rule; with a new connection a round and MSI disabled
   between rounds, a late message cannot reach a later round, but the
   label is kept).
4. *The INTx fallback is never asked for.* Every round carries
   `MSGSMPL_PING_NO_FALLBACK`. When the first round's connect or claim
   is refused with `HAL_UNSUPPORTED`, the soak stops and prints
   `RESULT NOT APPLICABLE` (exit code 6): the clean-refusal row of
   section 4, where `msgsoak` is recorded as not applicable.
5. *The sleep, and where this departs from section 2.3.* `/s3:<k>` or
   `/s4:<k>` asks, not forces, for standby or hibernation one second
   into round k, which then is runs of 100000 triggers back to back
   until the sleep comes, so that a run is in progress when the
   device's power request comes (the runs that end by themselves
   before it are counted in the round, and must pass); the round is cut
   there, and the next round must pass. (A single run of 100000 was
   the first form; on XP x64 with two processors it ended before the
   device's request came, twice, section 6.1.) `/sn:<triggers>` gives
   the sleep's round runs of another length, up to 10000000 (section
   6.5, 2026-11-22). For hibernation the program
   first reserves the hibernation file itself
   (`CallNtPowerInformation`, `SystemReserveHiberFile`), which also
   serves 2000, which has no `powercfg`; for standby it sets a
   waitable timer that wakes the machine after 30 seconds (and the
   unattended runs can wake a guest from outside). **Section 2.3 says
   "confirm interrupts resume after `MsgIrqReArm`"; this proposal does
   not exercise `MsgIrqReArm`.** The samples' driver never keeps a
   connection through a power transition (section 5, "The connection
   never leaves D0", the design that was built and run): it ends the
   round's connection before the device leaves D0. What the sleep leg
   shows is that a round in progress is ended at the device's power
   request with nothing lost and its connection ended `OK`, and that
   a new connection delivers after the wake. The kept connection and
   its re-arm are the developer guide's example's subject
   (`src/samples/guide`); a soak of them would need a driver that keeps
   a connection through a sleep, which is not added here (the owner's
   question, below).
6. *Cycles.* `/cycle` disables and enables the device between rounds,
   through SetupAPI as Device Manager does (the handle closed first,
   since an open handle vetoes the removal): the driver's removal and
   a new start of its device, the next round going to it again at the
   same location. A cycle the system refuses (vetoed, or a restart
   needed) is incomplete; a device that does not answer again within
   60 seconds fails the soak. A stop and a start without a removal
   (`IRP_MN_STOP_DEVICE`) are not asked for by `msgsoak`: no program
   can have Windows send them to one device; the test filter of the
   unattended runs drives them (build and test, "The test filter"),
   and a soak between its legs is a row for Phase 8, not built here.
7. *Coexistence.* `/load` keeps a disk busy for the whole soak: a
   thread writes 1 MB in 64 KB blocks to a file beside the program,
   unbuffered and written through, reads it back and compares, over
   and over; the count of blocks and of errors is printed. The disk
   controller's interrupt is a legacy INTx line, so the check is that
   it kept working while msi4nt borrowed another line (section 2.3,
   "Coexistence"); the clock tick runs throughout as well. A load
   with an error fails the soak; one that completed nothing is
   incomplete. The keyboard and a second network adapter in INTx
   mode, which section 2.3 names beside the timer, are not driven.
8. *Two drivers, and where this departs from section 2.3.* `/two`
   runs the rounds on `\\.\MSGSMPL<n>` and `\\.\MSGSMPB0` at once, one
   thread each, with the second connect on the first round of each,
   and requires that their rounds overlapped in time. **Section 2.3
   asks for two drivers "built with different `MSI4NT_VERSION`s": that
   cannot be built now.** The header has one version, 1, and the owner
   decided on 2026-11-17 that `MSI4NT_VERSION` stays 1; the two
   images carry two independent copies of the same version, and the
   program prints that ("two copies of one version"). The second
   connect on the same device is made by the copy that holds the
   connection, where the library answers `IN_USE` because the copy
   holds a live connection on the function; a second connect from the
   other driver's copy is not made, since that driver has no access to
   a function it does not own, so the answer from the function's MSI
   Enable bit (the other half of `IN_USE`, [API](../../using/api.md),
   the status table) is not exercised by it. Each driver connects with
   the source given (`/own`, `/isa`, or the line as reported); `/b:own`,
   `/b:isa` or `/b:line` gives the second driver another one, for a
   machine where the two devices share a line, on which `/own` is a
   false assertion for one of them (added 2026-11-21 after the first
   readings, section 6.1).
9. *Two processors (roadmap Q2).* Every round prints its vector, the
   LAPIC ID its message is addressed to, the processor its triggers
   came from and the deliveries taken on another one, and the soak
   says whether vector, LAPIC ID and processor were the same in every
   round. A vector that the HAL moved during a round would show as a
   loss in it. A soak of minutes in an emulator answers nothing about
   Q2's rebalancing; it shows only that nothing moved in the time it
   ran.

**What is not built.** Different library versions
(proposal 8); stop and start cycles from the program (proposal 6); the
keyboard and a second network adapter as coexistence devices (proposal
7); a pace (proposal 2).

**The owner's questions** (each a choice; the first option is what is
built):

- (a) the rounds: decided (owner, 2026-11-21: "Accept rounds"), proposal
  1 above; no long connection is added.
- (b) the re-arm: (1) accept that the sleep leg shows a run ended at
  the power request and a new connection after the wake, with
  `MsgIrqReArm` left to the guide's example; (2) add a driver mode
  that keeps the connection through the sleep and calls
  `MsgIrqReArm` after D0, so that section 2.3's wording holds; (3)
  run the guide's example across a sleep as the re-arm leg of Phase 8.
  **Decided** (owner, 2026-11-21: "Add a keep-connection mode"): (2),
  the sample driver gains a mode that keeps its connection across the
  sleep and calls `MsgIrqReArm` on wake, and the soak's sleep leg runs
  both modes. Built as section 6.2 designs it.
- (c) the versions: (1) accept two copies of one version until a
  second version exists, recording the leg as that; (2) add a test
  hook to the header that changes the version a test build reports;
  (3) build the second driver against an older state of the header.
- (d) the pace: (1) accept no pace, the rate reported; (2) add a pace
  to the driver's trial loop.
- (e) the verdict `INCOMPLETE` and exit code 3: (1) accept; (2)
  report an incomplete leg as a failure.
- (f) standby, which no guest here resumes from (section 6.1): (1)
  leave the resume from standby to the board (roadmap Phase 9) and
  record every QEMU row's S3 cell with what the guest did; (2) look
  further into XP's resume in the emulator (the firmware's resume path,
  another display setting) before Phase 8 closes; (3) let Phase 8's
  resume leg be hibernation alone where standby cannot be had, with the
  reason in the row.
  **Decided** (owner, 2026-11-21: "Hibernation alone is enough", asked
  what counts for the soak's resume leg): hibernation is the resume
  leg, and standby is not required for the first release. A resume
  from standby is still shown on no system (section 6.1).

### 6.1 First readings in QEMU (2026-11-21)

To show that the program works, not to close Phase 8 (whose rows are
in `docs/RESULTS.md`, empty of results until Phase 8 runs). Every
reading here is a QEMU reading.

All with QEMU 11.1.2 under TCG, on a host that was running other
guests at the same time, so the rates and latencies below say nothing
about a real machine. The images are those of the unattended runs
(build and test, "The `msgsoak` rows"): XP SP3 on `halmacpi.dll`
(`q35`), 2000 SP4 on `halmacpi.dll` (`pc`) and XP x64 SP2 (`q35`), each
prepared from its base with the samples as built here; `msgsoak.exe`,
`msgsmpl.sys` and `msgsmp2.sys` as built here for x86 and amd64.

**The short soaks** (`guest/M4NSOAK.TXT`, on the `pc` machine
`M4NSOAKP.TXT`): five rounds of 10000 with the second connect, four of
5000 with a disable and an enable of the device between them, three of
10000 with the disk load, three of 10000 on the two drivers at once.

| Image, processors | Second connect | Cycles | Load | Two drivers | Runs |
|---|---|---|---|---|---|
| XP `halmacpi`, 1 | `IN_USE`; 50000 of 50000, `PASS` | 3 of 3 back; 20000 of 20000, `PASS` | 1834 to 8177 blocks compared, 0 errors; `PASS` | 30000 of 30000 on each (vectors 183h and 173h), `IN_USE` on each, overlapping 3.7 to 25.2 s; `PASS` | 3 with every soak `PASS`; the expected file made from one, matched by the next |
| XP `halmacpi`, 2 | as on 1 | as on 1 | 1104 to 2055 blocks | as on 1, 7.5 to 18.7 s | 3 with every soak `PASS`; expected file and a match |
| XP x64, 2 | as on XP (vector 171h) | as on XP | 387 to 615 blocks | 161h and 171h, 0.5 to 0.7 s | 3 with every soak `PASS`; expected file and a match |
| 2000 `halmacpi`, 1 | as on XP (vector 81h) | as on XP | `PASS` | after two forms that failed (below), `/own /b:isa`: 81h and the claimed IRQ 3 at 51h, 30000 of 30000 on each, `IN_USE` on each, overlapping 13 s; `PASS` | 2 with every soak `PASS` in the final form; expected file and a match |
| 2000 `halmacpi`, 2 | as on 1 | as on 1 | as on 1 | as on 1 | 2 with every soak `PASS` in the final form; expected file and a match |

In every round of these runs, on one processor and on two, the
message was addressed to LAPIC ID 0 and taken on processor 0, the run's
own, and no delivery came on another processor; the vector of each
device was the same in every round. The rates reached were some 1000 to
10000 triggers a second on XP and 2000 and 24000 to 45000 on XP x64
with two processors, which runs its guest processors on host threads of
their own; the latencies printed (min some 50 to 100 microseconds on XP,
2 on XP x64; max up to a quarter of a second) are the emulator's and the
loaded host's.

**What the first forms of the rows met, and what was changed.**

- *The driver of the prepared disk.* In the first runs the samples'
  driver loaded at the start, the build the image was prepared with,
  stayed in memory after the staged one was installed on one instance,
  and on 2000 also after an installation by the hardware ID, which had
  put the driver on the second edu too: the old driver refused the
  second-connect flag (error 87) and answered with the old size, and
  `msgsoak` stopped on it (`RESULT ERROR`). The lists now move the
  second edu to `msgsmp2.sys` first and disable and enable the first
  device; a rig matter, not one of the program or the library.
- *Two devices on one line.* On the `pc` machine 2000 gave the second
  edu the first one's interrupt (IRQ 11, vector 81h), at 0:6.0 and at
  0:7.0. With `/own` for both, the second driver's connect was refused
  `NO_VECTORS` in every round while the first held the line: the
  library refusing a borrowed line that is already connected, as it
  must; the leg failed (`RESULT FAIL`). With `/isa` for both, the one
  ISA interrupt free there (IRQ 3) went to one driver and the other's
  claim was refused `NO_VECTORS`; failed as well. `/b` was added so
  that the second driver can have its own source.
- *The overlap.* In the first form the two drivers' overlap counted a
  round with no connection; it counts only rounds that had one now.

**Hibernation** (`guest/M4NSOAK4.TXT`: three rounds, hibernation asked
for one second into the second). On XP `halmacpi` with no display
adapter, 2000 `halmacpi` (`pc`, its Cirrus adapter) and XP x64 with two
processors: the program reserved the hibernation file itself (status
0), `SetSuspendState` returned TRUE after the wake, the round in
progress was ended at the device's power request with nothing lost
(on XP 8821 to 39641 trials before it, on 2000 7969 to 95979, on XP x64
9142 and 13361 after one or two runs of 100000), its disconnect `OK`
and the Enable bits clear, and the round after the wake passed; four
runs on XP and on 2000, all `PASS`, and two on XP x64 in the final form,
both `PASS`, each row's expected file made from one run and matched by
the next. The emulator's process ended at each hibernation and the same
disk, started again, resumed. **This is the first hibernation recorded
on 2000 in this project** (Phase 4 had none: 2000 has no `powercfg`,
and the program reserves the file through the power API instead). On
XP x64 the first two runs, with one run of 100000 in the sleep's round,
ended that run before the device's request came, and `msgsoak` said so
and ended `RESULT INCOMPLETE`; the sleep's round has run on until the
sleep comes since. The systems reported their sleeping states as: XP
with no display adapter S3 and S4; 2000 S3 and S4; XP x64 S4 only.

**Standby: not shown.** `msgsoak /own /r:3 /n:10000 /s3:2`, with the
samples' driver built with its trace and the debug console at 403h, and
`s3wake = 60`:

- 2000 `halmacpi` (`pc`, Cirrus): the system reported S3, and
  `SetSuspendState` returned FALSE with no error code; the trace has no
  power request at all, so the system refused before the device was
  asked (Phase 4 read the display driver's refusal on the same image,
  build and test, "The test filter"; no dialog was on the screen at the
  end of this run). The round ran its 100000 and passed; `RESULT
  INCOMPLETE`. Twice.
- XP x64 (standard VGA): the system reported no S3; refused at once, no
  power request; `RESULT INCOMPLETE`.
- XP `halmacpi` with a Cirrus adapter: no sleeping state reported at
  all; refused; `RESULT INCOMPLETE`.
- XP `halmacpi` with no display adapter, twice: the system entered
  standby. The trace of the second attempt has, in the round in progress, the system query
  and the device query (S3, D3), the system and device set-powers, the
  run ended with the reason "the device left D0" after 28766 trials
  with nothing lost and its connection ended `OK`; the emulator then
  reported the guest suspended, and within the 60 seconds after which
  the script would have woken it, running again (the program's 30-second
  wake timer, or another wake event: which one is not established). No
  set-power to S0 or to D0 reached the driver, and the batch did not go
  on, in the seven and the ten minutes the two attempts were given
  before they were ended. With no display there was nothing to look
  at. This is the same as the attempt of Phase 3 (section 5.3, "XP
  SP3, standby"). **A resume from standby is shown on no system**; the
  standby rows were taken out of `images.ini`, since they did not run
  cleanly.

**Ten minutes on two processors** (`guest/M4NSOAKL.TXT`: `msgsoak /own
/m:10 /load`, section 2.3's length, run without an expected file since
the number of rounds in ten minutes differs from run to run): one run on each image.

| Image, processors | Rounds | Triggers sent and delivered | Lost, duplicated, late | Disk load | Target |
|---|---|---|---|---|---|
| XP `halmacpi`, 2 | 109 | 1090000 | 0, 0, 0 | 70366 blocks compared, 0 errors | vector 183h, LAPIC ID 0, processor 0 in every round, no delivery on processor 1 |
| 2000 `halmacpi` (`pc`), 2 | 108 | 1080000 | 0, 0, 0 | 35217 blocks, 0 errors | vector 81h, the same |
| XP x64, 2 | 1688 | 16880000 | 0, 0, 0 | 289477 blocks, 0 errors | vector 171h, the same |

Each ended `RESULT PASS`. The rows are `xp-halmacpi-soak-long`,
`w2k-halmacpi-soak-long` and `xpx64-hal-soak-long`.

**What these readings are not.** They are not Phase 8's rows: one
HAL per system (the ACPI Multiprocessor HAL, and XP x64's one), short
soaks but for the ten-minute ones, and each run's count small. Q2 is not
answered: nothing moved in the minutes the two-processor runs lasted,
and the HAL's rebalancing was never seen to happen. The two drivers
carried two copies of one library version (proposal 8). No standby was
resumed from, and `MsgIrqReArm` was exercised by none of these runs
(proposal 5).

### 6.2 The keep-connection mode: the design as built (2026-11-21)

The owner's answer to question (b) of section 6 ("Add a keep-connection
mode") is entered there; this section is the design of that mode as it
is built, written before its code. It changes proposal 5 of section 6
for the rounds that ask for it, and leaves the drop mode (the round cut
at the device's power request, section 6, proposal 5) as it is: the
sleep leg runs both.

**The flag.** `MSGSMPL_PING_KEEP` (`0x8`) in a run's flags
(`src/samples/common/msgsmpl.h`). Without it the driver does what
section 5.1 says ("The connection never leaves D0"). With it, a run on
the msi4nt path keeps its connection when the device leaves D0 in the
middle of its trials, re-arms it with `MsgIrqReArm` after the device is
back in D0, and goes on with its trials on the same connection. The
flag changes nothing in a run on the INTx fallback, or where the
device's power request comes before the first trial or after the last
(the connect, the quiet window, the disconnect): there the run ends as
in the drop mode and says so (below, "Verdicts").

**What the contract says, and what the driver does with it.** The
documented contract ([integration](../../using/integration.md), "WDM
drivers"; [API](../../using/api.md), `MsgIrqReArm` and "Rules for
clients") is enough to write the driver, with two gaps, each read in
the one way the rest of the contract allows and named here for the
owner. **Both are entered** (owner, 2026-11-22: "Add both", to the
question "MSI4NT documents. Two gaps were found while writing a driver from the documents alone: (1) the integration table has no row for a WDM driver leaving D0 (mask the device's causes, keep the connection, call nothing of msi4nt); (2) the API does not say what Info holds after a re-arm (vector, IRQL and data as at connect; address as just written). Add both?"): the row for a set-power out
of D0 is in the WDM table of integration, and the sentence on `Info`
after a re-arm is in the API's `MsgIrqReArm` row, each in the words
proposed below. Nothing in the header changed for either: both state
what it did already.

- *Leaving D0.* The WDM table has a row for the set-power to D0 and
  none for a set-power out of D0. The re-arm is made "with the
  device's causes **still** masked" (integration), the API says that a
  re-arm runs with the causes masked, and the KMDF table's
  `EvtDeviceD0Exit` row says "mask the device's causes" and keeps the
  connection (the guide's example, `src/samples/guide/msgguide.c`, does
  the same in its power dispatch). The driver therefore masks the
  device's causes, reads them back quiet, and keeps the connection,
  before it lets the device IRP out of D0 go down. Missing from the
  WDM table until 2026-11-22, and entered there in these words: *"set-power out of
  D0 (D1 to D3), before passing it down | mask the device's causes and
  keep the connection: nothing of msi4nt is called, and MSI stays
  enabled through the sleep with the causes masked; the re-arm at D0
  repairs what the bus or the firmware reset meanwhile."*
- *What the client may read after the re-arm.* The API says the
  re-arm rewrites the registers "against the cached vector and the
  LAPIC ID read again". It does not say whether the connection's
  `MSGIRQ_MESSAGE_INFO` follows: the header writes the new
  `MessageAddress` into `Info` on success and leaves `Vector`,
  `MessageData` and `Irql` as they were. The driver reports all four
  as `Info` gives them after the re-arm and the capability as read
  back from the function, and the verdict requires the vector and the
  data unchanged and the function holding what `Info` says. The
  wording, entered in the API's `MsgIrqReArm` row on 2026-11-22: *"On `OK`, `Info` is
  current: `Vector`, `Irql` and `MessageData` are those of the connect,
  never changed by a re-arm, and `MessageAddress` is the address just
  written (the LAPIC ID read again)."*

The device IRP out of D0, in the keep mode (cell W1 of section 5.1 as
the run sees it): the IRP is held as in W1, and the run is asked to
end with the reason "power". The run, which is the device's thread,
sees the request **between two trials**: a trial in flight when the
request comes is waited for, to its delivery or its timeout, as if no
request had come (the IRP stays held meanwhile; in the drop mode that
trial is cut). Then, between trials, the run:

1. masks the device's causes and reads them back quiet; a device that
   does not read quiet ends the run as in the drop mode;
2. takes the held IRP itself, in one step under the state lock, as the
   thread does in W1 (the hardware power becomes not D0, the
   transition no longer pending), marks the connection as kept across
   the sleep, and sets the run's reason back to none, so that any
   later request (a cancel, a removal) is seen;
3. reports the new state and passes the IRP down, as W1;
4. waits, with no time limit, for the device's IRP for D0 or for a
   system request behind the run (a removal). A cancel of the call
   (the program ended) does not end the wait: the run disconnects
   only in D0.

The device IRP for D0 while a connection is kept (W2 in the keep mode):
the dispatch routine marks it pending and passes it down with its own
completion routine, and returns pending. The completion routine, at
`DISPATCH_LEVEL`: on success and with the removal flag clear, the
hardware power becomes D0 under the state lock, the IRP is kept for the
run (more processing required) and the run is woken; on a failure, or
once the run no longer waits, it does what W2 does. This is the
contract's order (integration: "in the completion routine ... return
`STATUS_MORE_PROCESSING_REQUIRED` and queue a work item"): the run is
the passive continuation, and needs no work item because it is a
thread of the driver's own.

In D0 again, the run, with the causes still masked:

1. reads the function's MSI capability and command register as the
   wake left them (Message Control, the address, the data, the
   command register), before anything is written: what the bus driver
   and the firmware did across the sleep, reported, not judged;
2. calls `MsgIrqReArm(Info)`, and once more if the first does not
   return `OK`;
3. reads `Info` (vector, address, data) and the capability back;
4. on `OK`, unmasks the causes; then, either way, reports D0 and
   completes the IRP (`PoStartNextPowerIrp`, the completion, the remove
   lock released), as the contract's work item does;
5. on `OK` goes on with the next trial, the token after the last one,
   on the same connection; otherwise ends the run with the new reason
   `MSGSMPL_END_REARM` ("the re-arm after the wake failed"), and the
   connection ends at the run's one place, as at every end
   (section 5.1, "Where the connection ends").

A removal while the connection is kept and the device is out of D0
ends the wait; the run ends its connection as section 5.1's removal
end does, which outside D0 is the read-only absence proof and, if it
does not hold, the quarantine (the connection's MSI is not proven off).
This path is designed, not run.

Revised 2026-11-22 (the sections' D0 condition is built; the refusal
is built and was decided the same day: section 5.1, P2s). The run takes the held IRP in step 2 only
while the device is *started*: a stop or removal query that closed
admission before it waits behind the run, and its request to end is
not cleared; the run then ends in D0, as in the drop mode, and the
thread passes the IRP down after it. While the connection is kept, a
stop or removal query is refused (section 5.1, P2s and P5s), so it no
longer ends the wait. What still ends it without a D0 IRP is a
removal, a stop without its query, a start on the started device, or
a second Dx IRP: the function is then still out of D0, the sections
stay shut, and the run's end touches no register: the removal's rules
above, or, with no removal, the quarantine (step 3 of "Where the
connection ends", section 5.1; configuration space only).

**A round across the sleep, and how it is counted.** In the keep mode
the run's trials go on through the sleep: a run of *n* triggers that
the sleep crossed sends and must deliver all *n*. The run reports, at
the device's first sleep, the trials sent and delivered so far (equal:
the trial in flight was waited for) and, for the run, the number of
sleeps it kept its connection across, the re-arm's status, the vector,
address and data after it, and the capability as read at the wake and
after the re-arm. Every trial before the sleep, none at the cut, and
every trial after the re-arm are counted by the same token accounting
(section 2.3): a message lost after the wake is a loss, a second entry
for a token a duplicate, an entry with the device's cause pending and
no trial outstanding (the sleep included) late, and an entry without
a cause on the device's own vector, on a device that sends one message
a trigger, a duplicate.

**The verdicts** (`msgrule.h`, with host tests in
`test/host/test_samples.c`):

- `MsgRuleRound` gains the answer **kept**
  (`MSGRULE_ROUND_KEPT`): a run asked to keep its connection that
  crossed at least one sleep, and passes the whole pass rule
  (`MsgRuleVerdict`: every trigger sent and delivered, nothing lost,
  duplicated or late, the disconnect `OK` and the Enable bits clear),
  with the re-arm `OK`, the vector and the data after it those of the
  connect, the function holding the address and data `Info` reports
  with MSI Enable set, and the trials before the sleep all delivered.
  Anything else in such a run fails it. A run asked to keep that no
  sleep crossed is judged as any run. A run asked to keep that the
  device's power request ended anyway (before its first trial or after
  its last) is judged **cut**, as in the drop mode; the soak then does
  not count the keep leg as made.
- `MSGRULE_SOAK` gains two counts: the sleeps asked for with the
  connection kept, and the rounds kept across a sleep that was asked
  for. `MsgRuleSoak`: a kept round with no sleep asked for, or more
  kept than asked, fails (a counting error, as for a cut); a sleep
  asked for in the keep mode that kept no round (it was refused, cut
  the round, or came between runs) leaves the soak **incomplete**. In
  the drop mode nothing changes.

**`msgsoak`.** A new option `/keep`, only with `/s3` or `/s4`: the
sleep's round asks every run for `MSGSMPL_PING_KEEP`. The round is, as
in the drop mode, runs of 100000 back to back until the sleep comes; the
run in progress at the device's power request is kept across it and
runs to its end after the re-arm, and the round is judged on that run
(the runs that ended by themselves before it are counted in the round,
and must pass). The round prints the trials before and after the sleep,
the capability at the wake, the re-arm's status, and `Info` and the
capability after it. Without `/keep`, `/s4` is the drop mode, as
before. **The sleep leg runs both modes** as two soaks: the
`-soak-s4` rows (drop, `guest/M4NSOAK4.TXT`, unchanged) and the new
`-soak-s4k` rows (keep, `guest/M4NSOAKK.TXT`: three rounds, hibernation
asked for in the second with `/keep`), on the same systems and settings
as the `-soak-s4` rows (XP `halmacpi` with no display adapter and one
processor, 2000 `halmacpi` on the `pc` machine with one, XP x64 with
two), each with `wakes = 1`.

### 6.3 The keep-connection mode in QEMU (2026-11-21)

QEMU readings, all of them, as section 6.1's (QEMU 11.1.2 under TCG, on
a host running other guests at the same time), and like them not Phase
8's rows. The rows are those of section 6.2, on the systems and settings
where the `-soak-s4` rows were read in section 6.1: XP SP3 on
`halmacpi.dll` (`q35`, no display adapter, one processor), 2000 SP4 on
`halmacpi.dll` (`pc`, its Cirrus adapter, one processor) and XP x64
SP2 (`q35`, two processors), each the prepared image of section 6.1 as
the read-only backing of the run's overlay, with `msgsoak.exe` and
`msgsmpl.sys` as built at the commit that added the mode.

**The keep mode** (`msgsoak /own /r:3 /n:10000 /s4:2 /keep`, the
`-soak-s4k` rows): three runs on each system, the first making the
expected file and the next two matching it; every run `RESULT PASS`
and exit code 0. In each the guest hibernated once (the emulator's
process ended, and the same disk, started again, resumed), and the run
in progress kept its connection across the hibernation:

| System, processors | Trials of the run before the sleep, in the three runs | After the re-arm | At the wake, before the re-arm | After the re-arm (`Info`, and the function read back) |
|---|---|---|---|---|
| XP `halmacpi`, 1 | 24307, 17231, 20219 (the first run of the round) | the rest of the 100000, every one delivered | MSI control 0080h (Enable clear), address 0, data 0; command 0507h | re-arm `OK`; vector 183h, address FEE00000h, data 0083h, as at the connect; the function: control 0081h, the same address and data |
| 2000 `halmacpi`, 1 | 17156, 33403, 28858 (the first run) | the same | MSI control 0080h, address 0, data 0; command 0107h | re-arm `OK`; vector 81h, FEE00000h, data 0081h, as at the connect; the function the same, Enable set |
| XP x64, 2 | 91860, 36527, 80189 (the third run of the round, after two of 100000 passed) | the same | MSI control 0080h, address 0, data 0; command 0507h | re-arm `OK`; vector 171h, FEE00000h, data 0071h, as at the connect; the function the same, Enable set |

In every run: the round across the sleep sent and delivered 100000 of
100000, lost 0, duplicated 0, late 0, no entry without a cause; its
disconnect `OK` and the Enable bits clear after it; LAPIC ID 0,
processor 0, and no delivery on another processor; round 3, a new
connection after the wake, 10000 of 10000; the vector the same in every
round.

What the readings show:

- **The re-arm restores delivery on the same connection** on the three
  systems: the vector and the data after it are those of the connect,
  `Info` reports what the function holds, and no trial was lost or
  duplicated across the hibernation.
- **The function's MSI capability is reset across the hibernation.**
  At the wake, before the re-arm, MSI Enable was clear and the address
  and data were 0 on the three systems: the emulator's device starts
  anew when the disk is started again, and neither Windows nor its bus
  driver restores the capability (none of them knows it). This is the
  case the re-arm is for ([API](../../using/api.md), `MsgIrqReArm`:
  "a capability that reset").
- **The command register at the wake differs between the systems.**
  XP and XP x64 had restored it with Interrupt Disable set (0507h:
  I/O, memory, Bus Master Enable, SERR# and Interrupt Disable); 2000 had
  restored it with Interrupt Disable **clear** (0107h). That is the
  case the API names ("a command register the bus driver restored from
  its cache (Interrupt Disable clear)"), seen here on 2000: between
  the D0 IRP's completion below the driver and the re-arm, the
  function could have asserted INTx had a cause been pending; the
  causes were masked from before the device left D0 (section 6.2), so
  none was, and the re-arm set the bit again.
- The library's own part needed no change: no finding against the
  header's re-arm path.

**The drop mode, read again** with the same builds (the `-soak-s4`
rows, `guest/M4NSOAK4.TXT`, unchanged): one run each on XP, 2000 and
XP x64, each matching its expected file of section 6.1, `RESULT PASS`;
and the short soaks of section 6.1 (`guest/M4NSOAK.TXT`, on the `pc`
machine `M4NSOAKP.TXT`), one run each on XP `halmacpi` with one
processor and two, 2000 `halmacpi` with one and two, and XP x64 with
two, each matching its expected file. The new flag changes nothing in a
run without it.

**Not shown by these readings:** a removal while a connection is kept
out of D0 (designed in section 6.2, not run); a sleep with a run on the
INTx fallback or with an ISA claim; two processors on XP or 2000 (the
`-soak-s4` rows have one there); standby (section 6, question (f):
hibernation is the resume leg); the guide's example across a sleep.

**On Server 2003 x64 SP1** (2026-11-22; then outside the stated range, read
for roadmap Phase 2b: [build and test](../build-and-test.md), "Windows
Server 2003 x64"), the `-soak-s4k` row on two processors, the same
programs: of six runs, three kept the connection across the
hibernation and passed, as on XP x64 (50936, 95530 and 18861 trials
before the sleep), and three ended `RESULT INCOMPLETE` with nothing
lost: once the sleep's round ran three runs of 100000 and the last
ended before the device left D0 (the case section 6.1's first
readings on XP x64 had with one run), and twice the run in progress
was ended at the device's power request ("ended early: the device left
D0") and the round counted as cut, not kept. Why the connection was
not kept in those two runs is not established; the library delivered
every message in all six. The drop mode (`-soak-s4`) passed in its
three runs there.

### 6.4 Roadmap Phase 8's runs (2026-11-22)

The rows of roadmap Phase 8 ([build and
test](../build-and-test.md), "Phase 8's rows"), whose cells are in
[`docs/RESULTS.md`](../../RESULTS.md). **QEMU readings**, all of them
(QEMU 11.1.2 under TCG for 2000, XP and XP x64, QEMU 11.1.0 for NT
4.0), on a host running other guests, and on several of them twelve
spinning host processes, at the same time. Every row with an expected
file was run until one run had made the file and two more had matched
it, or, for a row whose file was made in section 6.1 or 6.3, twice
more; a ten-minute row was run once and judged by its verdict and exit
code. Each run's line (row, run, result, verdicts, exit codes) was kept
in the work's run log.

*Installed APIC-mode systems, the short soaks* (`<image>-soak`: five
rounds with the second connect, four with a disable and enable between
them, three with the disk load, three on two drivers at once): XP
installed on `halaacpi.dll` (one processor), on `halmps.dll` (one and
two), on `halapic.dll` (one); 2000 installed on `halmps.dll` (one and
two); XP x64 with one processor: every soak `RESULT PASS`, exit code 0,
in every run; the second connect `IN_USE` in every first round; three
cycles asked, none refused, the device back each time; the disk load
with no error; the two drivers' rounds overlapping, the second device on
a line of its own (XP on `halmps.dll`: vectors 172h and 162h). 2000
installed on `halaacpi.dll`, on its claimed ISA interrupt (the `edu`'s
own line is held by another driver on that installation; its first run
with `/own` gave `NO_VECTORS` in every round of every soak, the refusal
the library owes a held line, and the rows were moved to `/isa`): the
three soaks pass, the message on vector 51h. 2000 installed on
`halapic.dll`: the three soaks of one driver pass; the two-driver leg
is not run there, a second `edu` at 0:6.0 and at 0:7.0 being given
vector 82h, a line another driver holds, on which `/own` was refused
(`NO_VECTORS`) in every round while the first driver's 30000 of 30000
passed.

*Hibernation* (`-soak-s4`, the round's connection ended at the
device's power request; `-soak-s4k`, the connection kept and re-armed):
on XP and 2000 installed on `halaacpi.dll` (one processor), on XP's and
2000's `halmacpi.dll` with two processors as well (owner, 2026-11-22:
"Add 2-processor hibernation rows on XP and 2000", to "What further
reading do you want?"; three runs each,
the first making the file), and on XP x64 with one processor: every run
`RESULT PASS`, exit code 0, the guest hibernating once and the round
after the wake passing, with one exception: one run of
`xpx64-hal-1-soak-s4` ended `RESULT INCOMPLETE` (exit code 3), its
sleep's round having run its 100000 triggers and ended before the
device left D0, the program's known behaviour when the sleep comes
between runs (section 6, proposal 5); a further run matched. On the
systems without ACPI (`halmps.dll`, `halapic.dll`) the first runs never
ended: 2000 wrote its hibernation file and stood at "It is now safe to
turn off your computer" with both processors turning at one instruction
with interrupts disabled, and the emulator's process stayed, so the
script's wake never came. With the script's new key `halted` (build
and test, "Phase 8's rows") that state is taken as the power-off and
the disk started again, and **the systems resumed from their
hibernation files**: XP and 2000 installed on `halmps.dll`, with one
processor and with two, drop and keep, and on `halapic.dll` (one
processor), drop and keep, three runs each, every one `RESULT PASS`
and exit code 0, the round after the wake passing. XP on `halmps.dll` with a display adapter
reported no S4 and `SetSuspendState` returned FALSE (`RESULT
INCOMPLETE`): its rows keep no adapter, as XP's `halmacpi` rows do.

*Ten minutes* (`-soak-long`, `/m:10 /load`, one run each): XP
installed on `halmps.dll` with two processors, `RESULT PASS`, exit code
0; every ten-minute row in the final run (below).

*Removal with a set-power pending* (the `-fpw` rows of Phase 4, build
and test, "The test filter", run again with this phase's builds): on
thirteen images, one for each HAL of XP and of 2000 (2000's
`halaacpi.dll` and `halapic.dll` rows are the switched images, the only
ones with such a row) and XP x64, two runs, each matching its expected file of
Phase 4: the device removed while the filter holds a set-power to D3
below the driver, found again and its run passing (on the PIC-mode
images over the INTx fallback, as there); the run asked for while the
filter holds the device in D3 ends `RESULT ERROR`, as in Phase 4.

*PIC-mode systems* (XP and 2000 each installed on `hal.dll` and on
`halacpi.dll`): `msgsoak` refused at the first round's connect
(`HAL_UNSUPPORTED`), `RESULT NOT APPLICABLE`, exit code 6, in each of
three runs on each, the clean-refusal row of section 4.

*NT 4.0* (the legacy sample driver started and left running; section
2.3's legs that NT 4.0 has): the cell `msgsoak` (five rounds with the
second connect, three with the disk load) on `halapic.dll` (Setup's,
`pc` and `q35`), the switched `halmps.dll` system with two processors,
and the installation whose Setup chose `halmps.dll`, with one and two
processors on `pc` and with two on `q35`: both soaks `RESULT PASS` in
each of three runs on each, the second connect `IN_USE`, vector `B2h`,
processor 0 in every round, the disk load with no error. `msgsoak.exe`
is the x86 build, unchanged; NT 4.0 has no cycle, no sleep and one
driver. The ten-minute cell `msgsoakl` is read in the final run
(below). A two-processor start that
stopped before the batch (the STOP of design record 01, section 7.9)
is a failure of the run and was repeated.

*The keep mode's incomplete runs, and the retried hibernation.* Server
2003 x64's `-soak-s4k` row ended `RESULT INCOMPLETE` in three of six
runs before this phase, with nothing lost (the paragraph after section
6.3's readings), and in this phase XP x64's two-processor row did so
once in two runs. A row with the samples' driver's traced build
(`ws2003x64-hal-soak-s4kt`, its debug console; six runs on Server 2003
x64) gave four runs kept and passed and two not kept, and the trace
places the device's power requests: in every run the system's query
for S4 and the device's query for D3, then, a roughly constant time
later (tens of seconds under TCG), the set-power for S4 and the
device's for D3, at whatever point of the sleep round's runs of 100000
it falls. In the four kept runs the D3 came during a run's trials, and
the run kept its connection, re-armed it and delivered the rest. In
the two others it came after the run's last trial, in its tail (the
masked quiet window, the disconnect and the last reads): once the run
then ended with the device's leaving D0 as its reason ("ended early:
the device left D0", 100000 of 100000 delivered, the round counted as
cut), and once it ended as complete and the next run's request was
refused while the D3 was pending, so that the round "ended before the
device left D0". The earlier case on Server 2003 x64, in which the
sleep's round ran three runs and the last ended before the device left
D0, is the same gap between runs. XP x64's incomplete run has the first
form. **The cause is the program's design, not the library**: the keep
mode acts only inside a run's trial loop, and section 6.2's rule counts
a keep run that the power request ends before its first trial or after
its last as a cut, so a hibernation that comes in a run's tail or
between two runs keeps nothing and the soak is incomplete. The tail is
about an eighth of each run's time under TCG; how often it is hit
depends on the system's timing. No message was lost in any of these
runs.

The change (owner, 2026-11-22: "Soak retries the sleep (Recommended)",
the answer to "MSI4NT soak, keep-connection across hibernation on Server
2003 x64: sometimes the hibernation lands just after a run's trials or
between runs, so the sleep counts as 'not kept' and the soak says
INCOMPLETE (nothing lost). Any fix changes a rule you decided.
Which?", the option read "msgsoak asks for another hibernation (up
to 3) when a keep sleep missed the trials with nothing lost; only
sleeps that crossed trials count. Driver and per-run rule unchanged;
closes both windows."; section 6.2's rule stands as written beside it):
with `/keep`, when the sleep's round's last run after a hibernation is
neither kept nor failed (a pass, or a cut, with nothing lost), the
hibernation missed the run's trials: that run is counted with the runs
before it, and `msgsoak` asks for the hibernation again in the same
round and goes on with its runs of 100000, up to three hibernations in
all (`MSGRULE_SLEEP_TRIES`). The soak counts such a hibernation as
`Missed` (`MSGRULE_SOAK`), and `MsgRuleSoak` takes only the
hibernations that crossed a run's trials: every keep hibernation is
kept or missed, and a keep soak passes only with a kept round; three
misses leave it incomplete as before. The driver and the per-run rule
(`MsgRuleRound`, `MsgRuleKept`) are unchanged, and the earlier rule of
section 6.2 stands for the drop mode. `msgsoak` prints with `/keep` one
line more, "sleep: N hibernation(s) asked in round K, M of them missing
the run's trials with nothing lost", whose two counts `expect` leaves
open (`m4nqemu.py`, `soak_open`), and the keep rows have `wakes = 3`.
The host tests check the new counts (`test/host/test_samples.c`).
Read again on this (each row's file made anew, as its output has the
new line, then two runs compared with it): Server 2003 x64 and XP x64
with two processors, XP and 2000 installed on `halapic.dll`, every run
`RESULT PASS`, none needing a second hibernation in these runs; the
other keep rows' files took the line, its counts open, and each matched
in the final run (below). XP x64 with one processor matched once
and once ended `RESULT FAIL`, the case that follows.

*A keep run whose hibernation came before its first trial.* In that
run the round's run kept its connection across the sleep, re-armed it
and delivered 100000 of 100000 ("before it sent 0; after the re-arm
sent 100000"), and the round was judged FAIL. `msgsoak` now names the
check a failing round failed (`MsgRuleRoundWhy`; the round's line
ends "FAIL (the check)", host tests for the names), and the same row
with the traced driver (`xpx64-hal-1-soak-s4kt`) showed it at its
first run: "FAIL (bus master)", the trace placing the system's set-power
for S4 and the device's for D3 after the run had started and before its
first trial. The driver read the command register's Bus Master bit
before the trials only while the run had no reason to end
(`SmMayBegin`); the D3 held for the run had already given it one, so
the bit was left unread (`BusMaster` 2), and the pass rule
(`MsgRuleVerdict`), which needs it set, failed a run that passed every other check. **The
sample's defect, not the library's**, present since the driver's
rewrite of section 5.1, and the drop mode's cut before the first trial
had it too (the cut rule needs the bit as well). The fix (2026-11-22):
the driver reads the bit whatever the run's reason, unless the device
was removed: a device power request that came before the first trial is
held until the run hands it on, so the function is still in D0 there.
Read again on the fix in the final run (below).

*The final run* (2026-11-22, on the builds after roadmap Phase 14 and
the review fixes were merged, with the two changes above; the decision
to hold it until then is in the roadmap's Phase 8 row). One run of
every row of the phase with an expected file: `msginfo` and `msgping`
on the sixteen images of `docs/RESULTS.md` (twenty rows with their
processor counts), the short soaks, the hibernation in both modes, the
removal with a set-power pending (fourteen images, Server 2003 x64's
among them) and NT 4.0's cells (`msgsmpl`, `msgsmplh`, `msgsoak`, and
Standard PC's `msgsmplp`); one run of each ten-minute row (ten) and of
NT 4.0's ten-minute cell on four of its systems. **Every compared run
matched its file, and every ten-minute run ended `RESULT PASS`, but
one**: XP x64's keep row with two processors ended `RESULT INCOMPLETE`
(3), nothing lost, its three hibernations each having missed the run's
trials. On that system a run of 100000 takes about a second (ten
passed before the first hibernation came), so the time outside the
trial loop (the calibration, the connect, the quiet window, the
disconnect and the reads) is a large share of each run, and three
misses in a row can happen; three more runs of the row passed and
matched, two of them after one missed hibernation each, the retry
seen working. The traced keep row of XP x64 with one processor, run
eight times on the fixed driver: every run kept and passed, four of
them with the hibernation before the run's first trial ("before it
sent 0"), the case that had failed on Bus Master.

*Two processors (roadmap Q2).* On every two-processor row the message
went to LAPIC ID 0 and was handled on processor 0 in every round, with
no delivery on another processor and the vector unchanged: nothing
moved in the minutes the soaks ran, which is all such a soak can say of
Q2 (section 6, proposal 9).

**Not shown by these runs:** the two-driver leg on 2000 installed on
`halaacpi.dll` and on `halapic.dll` (above; on `halapic.dll` read
afterwards, section 6.5); a second library version
(question (c): two copies of one version); standby; any board.

### 6.5 Two of Phase 8's three cells fixed (2026-11-22)

Phase 8's final run left three cells of
[`docs/RESULTS.md`](../../RESULTS.md) short of green (section 6.4; the
roadmap's Phase 8 row). The owner chose to fix two of them (owner,
2026-11-22: "Fix (1) and (2)"; the question and the options are in the
roadmap's Phase 8 row): (1) XP x64's keep row with two processors, whose
hibernations can miss the run's trials, and (2) the two-driver leg on
2000 installed on `halapic.dll`, not run because the second device was
given a line another driver holds. The third, `msgping /own` on 2000
installed on `halaacpi.dll`, stays as Phase 4 recorded and accepted it.
**QEMU readings**, all of them (QEMU 11.1.2 under TCG), on a host
running other guests at the same time, on the builds of section 6.4's
final run with the one change below.

*(1) XP x64's keep row with two processors: longer runs in the sleep's
round.* On that system a run of 100000 takes under a second, and the
time outside a run's trial loop (the calibration, the connect, the quiet
window, the disconnect, the reads, the program's own turn between two
runs) is a large share of it; the device's power request comes a few
seconds after the hibernation is asked for, at whatever point of the
runs of 100000 it falls, so three hibernations in a row can miss the
trials (section 6.4). The change takes the gaps out of the way rather
than making them rarer: **the sleep's round has runs of 5000000
triggers**, one run lasting some 30 s there, many times the interval
between the hibernation asked (a second into the round) and the device's
power request (a few seconds), so that request comes while the round's
first run is in its trials or before its first trial, both of which the
keep mode keeps (section 6.4, "A keep run whose hibernation came before
its first trial"). Only a power request later than the whole first run
could still miss, and the retried hibernation would then ask again. How
it is made:

- `msgsoak /sn:<triggers>` (1 to 10000000, only with `/s3` or `/s4`)
  gives the runs of the sleep's round that length in place of 100000;
  the soak's line then ends ", its runs of N triggers". Nothing else
  of the program changes: the retried hibernation of section 6.4 is
  still there, and so are the rules (`MsgRuleRound`, `MsgRuleKept`,
  `MsgRuleSoak`).
- The samples' driver takes runs of up to 10000000 triggers
  (`MSGRULE_RUN_COUNT_MAX` in `msgrule.h`, which `MsgRuleCheckPing`
  checks); `msgping`'s and `msgsoak`'s own `/n` stay at 1 to 100000
  (`MSGRULE_COUNT_MAX`). A run is still bounded by its ten minutes
  (`MSGRULE_RUN_LIMIT_MS`), which 5000000 triggers on XP x64 are far
  below. The host tests check the new limit (`test/host/test_samples.c`).
- The row `xpx64-hal-soak-s4k` runs `guest/M4NSOAKX.TXT`, the commands
  of `M4NSOAKK.TXT` with `/sn:5000000`; its expected file was made anew
  from the first run. The other keep rows keep `M4NSOAKK.TXT`: no other
  row missed three times.

Read: six runs of `xpx64-hal-soak-s4k` with two processors, the first
making its expected file anew and the five after it matching it, each
`RESULT PASS`, exit code 0. In every run the hibernation came during the
first run of 5000000, after 379509 to 493166 of its triggers (no run of
the round before it, "0 runs of 5000000 passed while the sleep was
coming"), one hibernation asked and none missing the trials, the
connection kept and re-armed with the connect's vector and data, all
5000000 delivered, and the round after the wake passing.

*(2) 2000 installed on `halapic.dll`: the two drivers on a line each.*
On that machine (`q35` with no ACPI) the firmware's MP table routes
every PCI function of the root bus to IRQ 10 or IRQ 11, by its slot:
the first `edu`, at 0:5.0, has one of them, and the adapter the system
was installed with, placed by the emulator at 0:2.0, holds the other,
which is the line a second `edu` at 0:6.0 or at 0:7.0 is given (section
6.4). With three functions that have a driver and two lines, one of
the two devices would share a line, which `/own` refuses. **The adapter
is moved out of the way**: the row `w2k-halapic-inst-soak2` runs on a
base of its own, `w2ki-halapic-nicbr`, the same installed disk on the
same machine with everything the same but the adapter, which sits
behind a PCI bridge at 0:8.0 (`-device
pci-bridge,id=m4nbr,bus=pcie.0,addr=0x8,chassis_nr=1 -device
rtl8139,bus=m4nbr,addr=0x1`). The firmware's MP table names no line
below a bridge; Windows finds the adapter there as new hardware and
leaves it without a driver (Device Manager's problem 1, "not
configured", its Found New Hardware question unanswered on the screen),
so it holds no line, and the old adapter at 0:2.0 is no longer present.
**This is not the machine of the installation**, as the start of 2000
on `halaacpi.dll` without its adapter is not (build and test, "2000 on
`halaacpi.dll` without the adapter"): the adapter, connected to nothing
in both, has a driver in one and none in the other. The row runs the
short soaks of `guest/M4NSOAK.TXT` with the second `edu` at 0:6.0, as
the other installed images do, the two drivers at once among them.

Read: four runs of `w2k-halapic-inst-soak2`, the first making its
expected file and the three after it matching it. Each soak `RESULT
PASS`, exit code 0: the second connect `IN_USE`, three cycles asked and
the device back each time, the disk load with no error, and the two
drivers' rounds overlapping for 6.9 to 8.2 s, the first device on
vector 82h and the second on vector 72h, each `/own` connect made in
every round. The other rows of that installation
(`-soak` with one driver, `-soak-s4`, `-soak-s4k`, `-soak-long`) stay on
the machine of the installation.

*The rows run again on this build.* The driver's new limit changes
nothing for a run of 100000 or fewer; as a check, one run each of XP
x64's `xpx64-hal-soak` and `xpx64-hal-soak-s4` with two processors and
2000 installed on `halapic.dll`'s `w2k-halapic-inst-soak` and
`w2k-halapic-inst-soak-s4k`, on the build of these changes, each
matching its expected file.

With these readings the XP x64 cell and the two-driver cell of 2000 on
`halapic.dll` are green in [`docs/RESULTS.md`](../../RESULTS.md), the
second with the qualification above; the one cell short of green is
`msgping /own` on 2000 installed on `halaacpi.dll`, the exception
Phase 4 accepted. Whether Phase 8 closes is the owner's to say.

### 6.6 NT 3.5, 3.51 and 3.1 on the PIC-mode path (2026-11-22)

**Decided: soaked** (owner, 2026-11-22: "Soak them also", to the
question "When Phase 8 closes, I'll ask how to state NT 4.0, and
whether NT 3.x needs a soak before the first release or ships as 'works,
not soaked'.", said after being told that NT 3.5, 3.51 and 3.1 on the
PIC-mode path, roadmap Phase 14, pass `msgping` but have no `msgsoak`,
sleep or multiprocessor run, and are recorded as "not Phase 8 rows").
The three systems are soaked as NT 4.0's cells were (section 6.4): the
legacy sample driver started and left running, then section 2.3's legs
that these systems have. The cells are NT 4.0's own command lists:
`msgsoak` (five rounds of 10000 with the second connect, then three of
10000 with the disk load) and `msgsoakl` (ten minutes of rounds of 10000
with the disk load). Not asked for, as on NT 4.0: the cycles (the legacy
driver has no Plug and Play), the sleep legs (none of the three has
hibernation or standby), two drivers (the legacy driver is built once,
and the machine has one `edu`) and two processors (the PIC-mode path
refuses more than one, and the Standard PC HAL runs one). `msgsoak`
never asks for the INTx fallback (section 6): every round is on the
message path, as `msgping /own /nofallback` is, which matters here
because the fallback fails on NT 3.5 and 3.1 (design record 11, section
10).

**What the program needed.** The x86 `msgsoak.exe` does not load on NT
3.x: it imports `setupapi.dll` (the cycle) and `CreateWaitableTimerA`
and `SetWaitableTimer` (the standby's wake), none of which NT 3.x has
(read from its import table). The build `MSGSOAK_NT3` leaves those two
out and refuses `/cycle`, `/s3`, `/s4` and `/keep`; everything else is
the same source. It is built by `src\samples\platform\nt-legacy\build.cmd`
twice: for NT 3.5 and 3.51 with Visual C++ 6.0's run-time library, as the
x86 `msgping.exe` that runs there (`out\samples\nt35`), and for NT 3.1
marked 3.10 and linked with the NT 3.1 SDK's libraries, as NT 3.1's
`msgping.exe` (`out\samples\nt31`). The first runs (one on each system)
then showed a fault of the program's own: every `/load` leg printed its
first line and nothing more, and NT 3.5's Dr. Watson log named an access
violation in `kernel32.dll` inside `CreateThread`, writing the new
thread's id through a NULL pointer, which the program passed because it
reads no id. Every thread of the program is now started with an id to
write (`StartThread`), in every build; nothing else changed. The runner
is `test/qemu/m4nnt3.py` with the soak cells ([build and
test](../build-and-test.md), "Phase 14's runs on NT 3.5 and 3.51").

**The runs** (QEMU readings: QEMU 11.1.0 under TCG, machine `pc`,
`-cpu pentium`, one processor, 64 MB, QEMU's `edu`, each run one start
of a fresh overlay of the installed system, its base's SHA-256 the same
after each run as before; an emulation only, on a host running other
guests at the same time). Three runs of `msgsoak` on each system and one
of `msgsoakl`, on the builds of this section over the tree with Phase
8's last changes (the samples' driver's longer runs, section 6.5):

| System | `msgsoak`: second connect | `msgsoak`: disk load | `msgsoakl` (ten minutes, disk load) |
|---|---|---|---|
| NT 3.5 (807) | `RESULT PASS` in each of three runs: 50000 of 50000, `IN_USE` | `RESULT PASS` in each of three: 30000 of 30000, the load 194, 181 and 159 writes and reads compared, no error | `RESULT PASS`: 1194 rounds, 11,940,000 of 11,940,000, the load 75994 with no error |
| NT 3.1 (511) | `RESULT PASS` in each of three: 50000 of 50000, `IN_USE` | `RESULT PASS` in each of three: 30000 of 30000, the load 13 in each, no error | `RESULT PASS`: 1904 rounds, 19,040,000 of 19,040,000, the load 16675 with no error |
| NT 3.51 (1057) | a loss in each of three runs (below), `RESULT ERROR` (2) | not run: the driver makes no run after the quarantine, `RESULT ERROR` (2), 0 rounds | a loss at the 962nd trigger, `RESULT ERROR` (2) |

On NT 3.5 and NT 3.1 nothing was lost, duplicated or late, no entry
came without the device's cause, the message went to LAPIC ID 0 with
vector `3Ah` in every round, and every disconnect was `OK`. NT 3.5's
command processor left every exit code at 0 (design record 11, section
10); the verdict lines are what was read there. The same series run
once before, on the builds before Phase 8's last changes, read the same
on every system (NT 3.5 and NT 3.1 passing every run and both ten-minute
cells, 11,790,000 and 18,220,000 triggers; NT 3.51 losing one message in
every run, numbers below).

**NT 3.51: every loss, by run.** Each loss is one message: the round
sent n, delivered n - 1, the connection quarantined at its disconnect
(`CONFIG_ACCESS, QUARANTINED`), as design record 11, section 10,
documents. The driver then refuses every run until the restart
("the driver made no run"), so a run's soak stops at its first loss and
one loss is the most a run can show; the cell's second leg (the disk
load) found the driver quarantined in all three runs and made no round.

| Run | Leg | The loss | Before it, delivered |
|---|---|---|---|
| `msgsoak` 1 | second connect | round 1, the 3,510th trigger | 3,509 |
| `msgsoak` 2 | second connect | round 3, its 1,584th (the 21,584th of the run) | 21,583 |
| `msgsoak` 3 | second connect | round 2, its 9,990th (the 19,990th of the run) | 19,989 |
| `msgsoakl` | ten minutes, disk load | round 1, the 962nd | 961 |

Three more runs of the load leg alone (`msgsoak /own /r:3 /n:10000
/load`, a scratch list, not a cell) lost one each, at the 3,129th, the
412th and the 1,247th trigger, the load going on with no error. The
earlier series: the cell's runs at the 1,256th, the 15,372nd and the
5,761st, the ten-minute cell at the 94th, the load leg alone at the
1,603rd, the 48th and the 1,608th, and the first run of the cell, before
the thread fix, at the 2,744th. So **every NT 3.51 soak lost a message,
fifteen of fifteen, and with the disk busy it came sooner**: within 48
to 3,129 triggers in the eight runs with the load, against 1,256 to
21,584 in the seven without. That is the documented limit (owner,
2026-11-22: "Allow it, document the loss"; design record 11, section
10), seen more often under load than the runs of 20000 triggers showed.

**How the verdict rule reads such a run.** `msgsoak`'s criterion
(section 2.3, "Pass"; `MsgRuleSoak`) has no allowance for a loss: a
round with a lost trial fails, which fails the soak. On NT 3.51 the run
does not even end `RESULT FAIL`: after the quarantine the next round's
call is refused, the program records an error and the soak ends
`RESULT ERROR` (exit code 2), which the program gives before the
counts' verdict. So by the rule as written every NT 3.51 soak fails, and
no NT 3.51 cell can be written `pass`. Nothing in the rule was changed.

**For the owner (proposals, not built).** How NT 3.51's soak cells are
stated:

1. *As read, no change* (recommended): the cells say what happened, one
   loss and the quarantine in every run, `RESULT ERROR`, under the
   documented limit; the rule stays strict and NT 3.51 is the one system
   whose soak does not pass, which is what the limit means for a client.
2. *The verdict names the loss*: when the only error of a run is the
   refusal that follows a quarantine after a lost trial, `msgsoak` ends
   `RESULT FAIL` (1), not `RESULT ERROR` (2), so the exit code says
   "lost" and not "the rig failed"; a change to the program's verdict
   order only, with a host test, no change to what passes.
3. *An allowance for the documented limit*: a switch (say `/limit351`)
   under which one lost trial followed by the quarantine ends the soak
   with a verdict of its own (`RESULT LIMIT`), neither pass nor fail.
   That writes the owner's decision into the rule and would want its own
   host tests; it lets no further rounds run, since the quarantine holds
   until the restart.

**Decided: NT 3.51 kept, the limit stated plainly, the verdict names the
loss** (owner, 2026-11-22: "Keep, state it plainly (Recommended)", to the question "msi4nt on NT 3.51: a device's interrupts stop (until restart) after one lost message, which came within 48-3,129 messages under disk load. NT 3.5 and 3.1 are clean. What should the release say about NT 3.51?"; the option read: "NT 3.51 stays supported with the limit documented in strong terms: interrupts can stop within minutes under load. The soak verdict is changed to RESULT FAIL so the results say a message was lost."; the other options were "Keep, as read" (the soak cells stay `RESULT ERROR`), "Mark NT 3.51 unsupported" and "Investigate first" (hold the release to find the cause)). Before it the owner asked "what is the repercussion
of this?" of the three options above; it was answered, and the decision
did not need more. The earlier decision, "Allow it, document the loss"
(above, and design record 11, section 10), stands beside it: this one
says how strongly the limit is stated and what the soak's verdict says.
What was done (2026-11-22):

- *The verdict* (option 2 above): `MsgRuleSoak` takes the soak's error
  (`Error`) and whether that error was the driver's refusal of the run
  that followed a round which lost a trial and whose connection was
  quarantined at its disconnect (`RefusedAfterLoss`). An error gives
  `MSGRULE_SOAK_ERROR`, before every other verdict, except that refusal
  after a failed round, which is the loss and gives `MSGRULE_SOAK_FAIL`,
  before an incomplete leg; `RefusedAfterLoss` with no error is a
  counting error (FAIL). `msgsoak` sets it only when the round before
  the refused one failed with a lost trial and `QUARANTINED`; it prints
  the round that lost, its counts and the refused round (`loss:` lines),
  and under `RESULT FAIL` that a message was lost and the device's
  interrupts stay stopped until the restart; exit code 1. Nothing that
  passed before passes or fails differently. A run that finds the
  driver already quarantined by an earlier run of the same boot has
  lost nothing of its own and still ends `RESULT ERROR` (2), with the
  driver's line "a connection was quarantined in this boot". Host tests
  (`test/host/test_samples.c`, `TestSoak`) hold the ordering; each of
  four mutations of the rule (no FAIL for the refusal; FAIL without a
  failed round; a failure judged before the error; every error FAIL)
  fails them (4, 1, 1 and 6 of 482 checks).
- *The documents*: the user documents state the limit in plain terms
  ([integration](../../using/integration.md), "NT 3.5, 3.51 and 3.1 on
  the Standard PC HAL"; [API](../../using/api.md), `MSI4NT_PIC_MODE`;
  the developer guide's systems table; `README.md`): on NT 3.51 a lost
  message stops the device's interrupts until the restart, within 48 to
  3,840 messages with the disk busy in QEMU, minutes or less on a busy
  device; NT 3.5 and 3.1 do not show it.

**The reading with the new verdict** (2026-11-22, QEMU reading: QEMU
11.1.0 under TCG, machine `pc`, `-cpu pentium`, one processor, 64 MB,
QEMU's `edu`; each run one start of a fresh overlay of the installed NT
3.51 system, the base's SHA-256 the same after the runs as before; an
emulation only, on a host running other guests). `msgsoak.exe` of the
`MSGSOAK_NT3` build with the change, `m4nnt3.py run nt351 msgsoak` and
`... msgsoakl`, once each, at the same time:

| Cell | Leg | What was read |
|---|---|---|
| `msgsoak` | `/own /r:5 /n:10000 /second` | round 1 sent 334, delivered 333, lost 1, the second connect `IN_USE`, disconnect `CONFIG_ACCESS, QUARANTINED`; round 2 refused ("the driver made no run"); `loss: round 1 lost 1 message (sent 334, delivered 333) and its connection was quarantined`, `loss: the driver refused round 2: no run until the restart, so the soak stopped there`; **`RESULT FAIL`**, "a message was lost; its connection was quarantined, and the device's interrupts stay stopped until the restart", exit code 1 |
| `msgsoak` | `/own /r:3 /n:10000 /load` | the driver already quarantined by the leg before ("a connection was quarantined in this boot"), no round: `RESULT ERROR`, exit code 2 (nothing of its own lost; see above) |
| `msgsoakl` | `/own /m:10 /load` | round 1 sent 3,840, delivered 3,839, lost 1, `QUARANTINED`; round 2 refused; the `loss:` lines; the load 292 writes and reads compared, no error; **`RESULT FAIL`**, the same two lines, exit code 1 |

Both are losses of one message, as before: seventeen soaks of NT 3.51,
seventeen losses. These two widen the earlier spans: with the disk busy
48 to 3,840 triggers (nine runs), without it 334 to 21,584 (eight runs).

**Not shown:** two drivers, two processors, any sleep, the cycles (none
of which these systems or the legacy driver have); a soak of NT 3.51 past
its first loss in a boot; any board.

**The cause found and fixed** (owner, 2026-11-22: "Can you try to fix
that then?", said after being told that a code review of the header
found a likely cause of this loss: on the PIC-mode path the local APIC's
EOI is written only from the trampoline, so a message the HAL dismisses
without calling it stays in service, holds every later message of its
vector, and makes the teardown quarantine the connection; [design record
11](11-pic-mode.md), section 14, has the detail). Read in the HALs and on
the emulator (2026-11-22): NT 3.51's Standard PC HAL gives a PCI line
that is connected level-sensitive a handling of its own, in which an
interrupt deferred behind a higher IRQL is not dispatched again (the
line, still asserted, is expected to interrupt again once unmasked);
the library connected the line's interrupt object with the line's mode,
level, so a message deferred that way was dropped with its vector left
in service, which is the review's case. NT 3.5's and NT 3.1's HALs
dispatch every deferred line again on its vector. The fix: a connection
on the PIC-mode path is connected `Latched` (record 11, section 14).
**Read with the fix** (2026-11-22, QEMU readings, as above): NT 3.51
`msgsoak` three runs, each `RESULT PASS` (0), 50,000 of 50,000 with the
second connect and 30,000 of 30,000 with the disk load; `msgsoakl` once,
**`RESULT PASS`** (0), 1,143 rounds, 11,430,000 of 11,430,000 with the
disk load; NT 3.5 and NT 3.1 one `msgsoak` each, `RESULT PASS` as
before. Seventeen NT 3.51 soaks lost a message before the fix and four
lost none after it. Not covered: a line that the client itself connected
level-sensitive earlier in the same boot (its own INTx connection) keeps
the HAL's level handling until the restart, and a message can still be
lost on it: read once in the `msgping` cell, whose INTx fallback runs
before `/own /nofallback /n:20000` (one lost at the 1,419th trigger,
`QUARANTINED`). The rows above stay as read, and the decisions of this
section stand as written.
**The documents changed and the recovery built** (owner, 2026-11-22: "Update docs; build recovery (Recommended)", to the question "msi4nt NT 3.51: the fix (connect 'edge-triggered' on the PIC-mode path) removed the loss: 4 of 4 soaks clean in QEMU, 11.4 million messages. One case remains: if the client driver itself connected the same line as level-triggered earlier in the same boot (e.g. its own INTx fallback), NT 3.51's hardware layer keeps its level handling until restart and a message can still be lost (seen once). What next?"; the option read: docs say the loss is fixed, with the one remaining condition stated plainly (connect through msi4nt before ever connecting the line yourself, or restart); also build the timer recovery already proposed in design record 11 to cover that case, then squash; the other options were "Update docs only, then squash" and "Keep the strong limit"): that case is covered by a recovery on the library's thread,
which ends a message the HAL dropped by running the trampoline for it
([design record 11](11-pic-mode.md), section 15), and the user
documents say that in QEMU every message is delivered, with the
remaining condition stated. **Read with it** (2026-11-22, QEMU readings,
as above): the `msgping` cell (its INTx fallback first) seven runs, each
`/own /nofallback /n:20000` 20,000 of 20,000 `RESULT PASS`, every
disconnect `OK`, the test image `msgsmplr.sys` counting 3, 4, 1 and 3
recoveries in its four runs; NT 3.51 `msgsoak` `RESULT PASS` in both
legs and `msgsoakl` `RESULT PASS` (0), 10,100,000 of 10,100,000 with the disk load; NT 3.5 and NT 3.1 `msgsoak` `RESULT PASS`
as before.

## 7. Optional WDM sample services (2026-11-27)

The x86 WDM samples no longer make a missing NT-only routine fatal to
device creation, including on 98 FE, 98 SE and ME and on NT without the
helper. This lets the shared platform driver and the test driver reach
their existing INTx paths. The guide and Monitor retain their existing
behaviour after an MSI connect refusal; neither has an INTx delivery
implementation. The native routines are still used when present. The shared substitutes are in
`src/samples/common/svcfallback.h`:

- The remove-lock family is selected as a whole. Without it, a sample-owned
  counter, spin lock and notification event reject new acquisitions once
  removal begins and drain the outstanding requests before deletion.
- Work-item allocation, queuing and freeing are selected as a whole.
  The substitute uses `ExQueueWorkItem` and holds a device object reference
  from each queue until after its callback returns. It permits the callback
  to free or requeue the item without the thunk accessing it afterward.
- Missing processor enumeration returns processor 0 only. Missing affinity
  support skips binding; a bind/revert pair is used only when both resolve.
- `msgsmpl` reads its own end-reason flag under its state lock when
  `KeReadStateEvent` is unavailable; the flag is set before the end event.
- A missing privilege check admits the open (9x has no privilege model).
  A missing HAL PCI reader returns zero bytes, making the diagnostic scan
  unavailable rather than inventing configuration data. This does not
  replace the PnP samples' configuration access through the device stack.
- A missing version query reports an unknown version, skipping NT-specific
  diagnostic probes. Without local-time conversion the Monitor log uses UTC.
  The bench driver's missing exchange-add uses a compare/exchange loop.

The queue and object-reference imports are exported by 98 FE, 98 SE and ME
in the WDM export matrix. Host tests exercise missing and partially present
remove services, draining and post-removal rejection, queued work ownership,
and the scalar substitutes.

On 2026-11-28 in QEMU, the shared WDM platform driver started on stock
98 SE and ME. Both guests used `msp9x.inf` for the edu device. On both,
`msgping` reported mode `none` and route `INTx fallback`, delivered
1,000 of 1,000 interrupts and printed `RESULT FALLBACK PASS`.
The 9x thread, configuration and lifetime limits are described in
[section 5.1](#51-the-drivers-lifecycle).
[Guest readings](../../RESULTS.md#windows-98-se-and-me-intx-fallback)

## 8. NT 3.1 under WDMHOST

On 2026-11-28 in QEMU, WDMHOST loaded the WDM sample on NT 3.1
Standard PC and started the edu device. The first runs failed to
open `MSGSMPL0` with Win32 error 5. The Administrator token lacked
`SeLoadDriverPrivilege`, and `AdjustTokenPrivileges` reported
`ERROR_NOT_ALL_ASSIGNED` (1300).

The WDM sample uses the resolved `PsGetVersion` to identify NT 3.10
and accepts an enabled `SeSecurityPrivilege` on that version. The
console helper first attempts to enable `SeLoadDriverPrivilege` and
tries `SeSecurityPrivilege` after failure on NT 3.1. The host tests
check the open gate with both privileges and with neither on NT 3.1,
3.5, 3.51, 4.0 and 2000.

With the device open, timer calibration reached STOP `0x0000000D`
(`MUTEX_LEVEL_NUMBER_VIOLATION`). The WDM sample had initialized the
lock for PIT channel 2 as a level-zero `KMUTEX`. Each calibration
acquires the lock once and never nests it. A
synchronization event starts signalled, is consumed by the wait and
is set after restoring the PIT gate and the original IRQL. The WDM
sample no longer imports either mutex routine.

With both fixes, plain `msgping` passed on ISA IRQ 3 and `msgping /own`
passed on the device's line, each with 1,000 of 1,000 delivered.
[Sample regression on NT](../../RESULTS.md#9x-compatible-sample-regression-on-nt)
[Regression results](../../RESULTS.md#regressions-after-the-nt-31-sample-fixes)

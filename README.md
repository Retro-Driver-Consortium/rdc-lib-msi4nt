# msi4nt

*Message-signaled interrupts (MSI and MSI-X) for Windows 2000 and XP
drivers, and for NT 4.0 and NT 3.x under [rdc-winwdm](https://github.com/Retro-Driver-Consortium/rdc-winwdm) or through the classic build, with an API
shaped like Vista's `IoConnectInterruptEx`.*

**msi4nt is not a driver you install. It is meant to be adopted by other
NT drivers, from Windows NT 3.1 to XP.**

- It is a single C header that a device driver compiles into itself.
- It lets that driver's own device use MSI or MSI-X on Windows NT 3.1,
  3.5, 3.51 and 4.0 (under rdc-winwdm or through the classic build), 2000, XP (x86 and x64) and
  Server 2003 x64.
- Windows before Vista has no MSI support; without msi4nt such a device
  falls back to its legacy INTx line, if it has one.

The default x86 WDM image loads on 98, 98 SE and ME, where the driver
uses its line interrupt, and on NT, where routine lookup comes from
MSI4HLPR.SYS or the driver's own lookup. The classic image serves NT 3.1
to 4.0 without rdc-winwdm. The
[route results](docs/RESULTS.md#automatic-isa-claim-and-msgping-route-overrides)
list the tested guests and HALs. The remaining helper and compatibility
checks are in [design record 16](docs/contributing/design/16-default-image-and-helper.md).
MSI is enabled only when the driver asks through msi4nt's connect.

## How it works

Before Vista, `MsgIrqConnect` tries the device's own INTx vector first
when Windows marks the line device-exclusive or your driver asserts
that it is private. PCI lines are usually marked shared. For a shared
or missing line, or after a safe refusal of the own line, msi4nt uses
the driver's existing ISA claim or looks for a free IRQ. It tries 10,
11, 5, 7, 6, 3 and 4, reserves a candidate with Windows and listens
for activity before using it.

msi4nt connects the ISR to the chosen vector and programs the device
to send its MSI directly to the local APIC. The physical IRQ stays
idle during delivery. On an APIC-mode HAL, the HAL dispatches the ISR
and issues the EOI. If no route is available, your driver can use INTx
on a fallback status.

```
  your driver.sys (msi4nt.h compiled in)
     |
     |  1. claim a free ISA IRQ, e.g. IRQ 10
     |     (reported to Windows as the driver's own)
     v
  the HAL gives IRQ 10 an APIC vector  -->  your ISR is connected to it
     |
     |  2. program the device's MSI capability:
     |     address = the local APIC, data = that vector
     v
  device ---- MSI write ----> local APIC ---> HAL dispatches the
                              (the ISA line     vector ---> your ISR
                               stays idle)      and EOI
```

## Screenshots

All four are real runs. The first three show MSI4NT Monitor
([the demo](docs/using/msi4nt-monitor.md)) with a USB 3 (xHCI) controller
whose MSI-X goes through msi4nt; the last is a sample program's console.

![MSI4NT Monitor on Windows XP SP3](docs/images/mon-xp.png)

Windows XP SP3 (x86), "ACPI Multiprocessor PC" HAL, `PinPrivate` set to 1.

![MSI4NT Monitor on Windows 2000 SP4](docs/images/mon-2k.png)

Windows 2000 SP4, "MPS Multiprocessor PC" HAL, one processor,
`PinPrivate` set to 1.

![MSI4NT Monitor on Windows XP x64](docs/images/mon-xp64.png)

Windows XP x64 SP2, built for amd64 from this repository, two processors,
`PinPrivate` set to 1.

![msgping on Windows XP SP3](docs/images/ping-xp.png)

Windows XP SP3: the `msgping /own` sample raises 1000 messages through
msi4nt and counts 1000 delivered.

## Using msi4nt

1. Include `msi4nt.h` after your kit's headers. Define
   `MSI4NT_IMPLEMENTATION` in exactly one `.c` file before including it.
2. In `DriverEntry`, call `MsgIrqInitializeForDriver` with your driver
   object, then use `MsgIrqConnect` for each device. Automatic ISA claims
   and their release can wait for resource arbitration. On a PnP or power
   request path that cannot wait for arbitration, use `MSGIRQ_CONNECT_FLAG_NO_ISA`
   or use a claim made and released outside that request's wait chain. The
   [developer guide](docs/using/developer-guide.md) gives the full
   connection, stop and unload sequence; call `MsgIrqUninitialize`
   before the driver's image goes.
3. Ship MSI4HLPR.SYS (or pass your own lookup in `MSGIRQ_HOST.Resolve`).

### In short

A driver for Windows 2000 and later, in three parts. `MyTakeInterrupt` stands for your own code: it reads and acknowledges the device's interrupt status, queues your DPC, and returns FALSE when the device had nothing.

Include the header and initialize:

<!-- sample: test/guide/readme-example.c readme-start -->
```c
#include <ntddk.h>
#define MSI4NT_IMPLEMENTATION               /* in one .c file of the driver only */
#include "msi4nt.h"

typedef struct _MY_DEVICE {
    PDEVICE_OBJECT Pdo;
    ULONG Bus, Dev, Func;                   /* from IoGetDeviceProperty */
    MSGIRQ_LINE_RESOURCE Line;              /* the translated interrupt resource */
    PMSGIRQ_MESSAGE_INFO Info;              /* the MSI connection, or NULL */
    PKINTERRUPT LineObject;                 /* the INTx connection, or NULL */
} MY_DEVICE;

static PDRIVER_OBJECT MyDriver;

NTSTATUS NTAPI DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    UNREFERENCED_PARAMETER(RegistryPath);
    MyDriver = DriverObject;
    (VOID)MsgIrqInitializeForDriver(NULL, DriverObject);
    /* your dispatch routines; DriverUnload calls MsgIrqUninitialize() last */
    return STATUS_SUCCESS;
}
```

Connect at the start of the device, and use the interrupt line (INTx) when MSI is not available:

<!-- sample: test/guide/readme-example.c readme-connect -->
```c
static BOOLEAN __stdcall MyMessageIsr(PKINTERRUPT Interrupt, PVOID Context, ULONG MessageID)
{
    UNREFERENCED_PARAMETER(Interrupt);
    UNREFERENCED_PARAMETER(MessageID);
    return MyTakeInterrupt((MY_DEVICE *)Context);
}

static BOOLEAN NTAPI MyLineIsr(PKINTERRUPT Interrupt, PVOID Context)
{
    UNREFERENCED_PARAMETER(Interrupt);
    return MyTakeInterrupt((MY_DEVICE *)Context);
}

static VOID MyParams(MY_DEVICE *x, MSGIRQ_CONNECT_PARAMS *p)
{
    RtlZeroMemory(p, sizeof(*p));
    p->Version = MSGIRQ_CONNECT_MESSAGE_BASED;
    p->MessageBased.PhysicalDeviceObject = x->Pdo;
    p->MessageBased.Bus = x->Bus;
    p->MessageBased.Dev = x->Dev;
    p->MessageBased.Func = x->Func;
    p->MessageBased.LineInterrupt = x->Line;
    p->MessageBased.MessageType = MSGIRQ_MESSAGE_ANY;
    p->MessageBased.MessagesWanted = 1;
    p->MessageBased.MessageServiceRoutine = MyMessageIsr;
    p->MessageBased.ServiceContext = x;
}

/* IRP_MN_START_DEVICE, after the lower drivers, the device's causes masked */
static NTSTATUS MyConnect(MY_DEVICE *x)
{
    MSGIRQ_CONNECT_PARAMS p;
    ULONG status;

    MyParams(x, &p);
    status = MsgIrqConnect(&p, &x->Info);   /* may wait until Windows grants a free IRQ */
    if (status == MSGIRQ_STATUS_OK)
        return STATUS_SUCCESS;              /* now unmask the causes */
    if (status == MSGIRQ_STATUS_CLAIM_KEPT)
        MyDriver->DriverUnload = NULL;      /* stay loaded until the restart */
    if (status == MSGIRQ_STATUS_CLAIM_KEPT || status == MSGIRQ_STATUS_CONFIG_ACCESS ||
        status == MSGIRQ_STATUS_IN_USE || status == MSGIRQ_STATUS_BRAKED || x->Line.Vector == 0)
        return STATUS_DEVICE_CONFIGURATION_ERROR;       /* no INTx: call MyDisconnect */
    return IoConnectInterrupt(&x->LineObject, MyLineIsr, x, NULL, x->Line.Vector, x->Line.Irql, x->Line.Irql,
                              x->Line.Mode, (BOOLEAN)(x->Line.ShareDisposition == CmResourceShareShared),
                              x->Line.Affinity, FALSE);
}
```

Disconnect when the device stops or is removed:

<!-- sample: test/guide/readme-example.c readme-disconnect -->
```c
/* The causes masked, your DPC finished. Flags: 0 at a stop,
   MSGIRQ_DISCONNECT_ABSENT_OK when the device is removed. */
static VOID MyDisconnect(MY_DEVICE *x, ULONG Flags)
{
    MSGIRQ_CONNECT_PARAMS p;

    if (x->Info != NULL && MsgIrqDisconnect(x->Info, Flags) != MSGIRQ_STATUS_OK) {
        /* MSI is not proven off: msi4nt keeps the vector until the restart */
        (VOID)MsgIrqDisconnect(x->Info, MSGIRQ_DISCONNECT_QUARANTINE);
        MyDriver->DriverUnload = NULL;
    } else if (x->Info != NULL) {
        MyParams(x, &p);
        if (MsgIrqIsaRelease(&p) == MSGIRQ_STATUS_CLAIM_KEPT)
            MyDriver->DriverUnload = NULL;  /* the free IRQ could not be given back */
    }
    x->Info = NULL;
    if (x->LineObject != NULL)
        IoDisconnectInterrupt(x->LineObject);
    x->LineObject = NULL;
}
```

The [developer guide](docs/using/developer-guide.md) has the complete driver. It also finds `Line` and the PCI location, masks the device, stops its bus mastering before a quarantine, and handles power changes, a stop that Windows cancels and a device pulled out. If MSI ran before an INTx connection, clear Interrupt Disable in the PCI command register first.

### Compilers

| Compiler, version used | For | WDM driver | Classic NT driver |
|---|---|---|---|
| Visual C++ 6.0 (12.00.8804), Windows 2000 DDK | x86 | yes | yes |
| WDK 7.1 (15.00.30729.207) | x64 | yes | |
| Open Watcom 2.0 (build of 2026-11-01), its own DDK headers | x86 | yes | yes |
| MinGW-w64 (GCC 13), its own DDK headers | x86 | yes | yes |
| MinGW-w64 (GCC 13), its own DDK headers | x64 | yes | |

"Yes" means that the header compiles as C and C++ without warnings in every supported configuration, and that the sample driver built with it passed in QEMU. With MinGW-w64 it compiles as C89 to C17 and as C++11 to C++23.

With GCC, walk the start resources through a `PCM_PARTIAL_RESOURCE_LIST` pointer: the usual loop over `List[0].PartialResourceList.PartialDescriptors[i]` ends after the first entry, and the driver does not find its memory or interrupt. The [developer guide](docs/using/developer-guide.md#other-compilers) has the loop and the build options.

### Choosing the interrupt route

Set `MessageBased.Flags` to change the pre-Vista route:

| Flags | Route |
|---|---|
| 0 | Device-exclusive own line first, then the driver's ISA claim or an automatic claim |
| `MSGIRQ_CONNECT_FLAG_PIN_PRIVATE` | The driver asserts its line is private. Try it first, with ISA fallback |
| `MSGIRQ_CONNECT_FLAG_PIN_PRIVATE \| MSGIRQ_CONNECT_FLAG_NO_ISA` | Try the asserted private line only |
| `MSGIRQ_CONNECT_FLAG_ISA_LINE` | Use the driver's claim or claim automatically. Skip the own line |
| `MSGIRQ_CONNECT_FLAG_NO_ISA` | Use only a device-exclusive own line. Skip even an existing ISA claim |

Combining `ISA_LINE` with `PIN_PRIVATE` or `NO_ISA` returns
`MSGIRQ_STATUS_INVALID_PARAMETER`. To choose a preferred IRQ or ordered
list, call `MsgIrqIsaClaim` with `MSGIRQ_ISA_FLAG_OVERRIDE` and
`Candidates` before connecting. The library releases an automatic claim
when the connection safely ends or a failed connect leaves no live
connection. Your driver releases claims it made itself. A claim that
must be kept for safety remains reserved for the boot. See
[integration](docs/using/integration.md#choosing-the-interrupt-route).

### Where it runs

| Windows | What happens |
|---|---|
| 98, 98 SE and ME, with or without rdc-winwdm | loads, no MSI (the line interrupt) |
| 2000, XP and later | MSI, with the helper or your own lookup |
| Windows 95 with rdc-winwdm | the same WDM image under rdc-winwdm: loads, no MSI (the line interrupt) |
| NT 3.1 to 4.0 under rdc-winwdm | the same WDM image under rdc-winwdm with the helper endpoint (below) |
| NT 3.1, 3.5, 3.51 and 4.0 without rdc-winwdm | build your classic NT driver with that system's kit and msi4nt.h makes the classic image by itself, with no helper |

The WDM image cannot run on NT 3.1 to 4.0 without rdc-winwdm: those systems have no Plug and Play manager.

MSI still needs a supported HAL and local APIC. The PIC-mode HALs of
2000 and XP are refused; NT 3.1 to 4.0 can use the Standard PC path
with one processor and the library's HAL/local-APIC checks. Vista and
later forward to Windows' own API; validation there remains owed.
The amd64 image imports its lookup directly and needs no helper.

## Shipping MSI4HLPR.SYS

MSI4HLPR.SYS is a small x86 kernel driver that supplies NT's
`MmGetSystemRoutineAddress` through a named device. Windows 98 and ME
export no `MmGetSystemRoutineAddress`, so an image that also loads
there cannot import it. The library asks the helper only after its NT
test passes; 98 and ME keep using the line interrupt, including with
rdc-winwdm's WDM 1.20 supplement.

The source and INF fragment are in `src/helper`. Build it from the
repository root with `src\helper\build.cmd`. It runs natively on
2000 and later. Copy the fragment's NT-only CopyFiles and AddService
entries into your driver's INF (replace
`YourInstall` with your install section):

```ini
[YourInstall.NT]
CopyFiles=Msi4Hlpr.Files

[Msi4Hlpr.Files]
msi4hlpr.sys

[YourInstall.NT.Services]
AddService=msi4hlpr,0,Msi4Hlpr.Service

[Msi4Hlpr.Service]
DisplayName="msi4nt routine lookup helper"
ServiceType=1
StartType=1
ErrorControl=1
ServiceBinary=%12%\msi4hlpr.sys

[DestinationDirs]
Msi4Hlpr.Files=12

[SourceDisksFiles]
msi4hlpr.sys=1
```

The service is `msi4hlpr`, a kernel driver with system start. Include
the fragment's SourceDisksNames entry in your package as well. Reboot
so the system-start service is available before PnP drivers start. Keep these
entries in the `.NT` sections: do not install this service on 98/ME.
An INF serving amd64 needs a separate `.NTamd64` section without it.

Without a lookup on NT the driver still works, but MSI is reported
unsupported; the state and history say "no routine lookup"
(`InitReason` 8). The driver can use its line interrupt.

You can supply `MSGIRQ_HOST.Resolve` instead, as rdc-usb-windows's
`rdcuxhci.sys` does with its own helper. This avoids shipping
MSI4HLPR.SYS. The [API](docs/using/api.md#routine-lookup-and-the-helper)
defines the contract.

A host may also state the platform in `MSGIRQ_HOST.Platform`, an optional
trailing field: `MSGIRQ_PLATFORM_NT` or `MSGIRQ_PLATFORM_VMM`, each an exact
magic value. With an NT answer the library asks the WDM version only on NT.
Any other value, a stray one included, counts as unknown and takes the
original detection path.

The rdc-winwdm build tested on NT 3.1 supplied the helper's protocol
itself. A host that lacks the endpoint can load MSI4HLPR.SYS as a
hosted image. The protocol and guest coverage are in
[design record 16](docs/contributing/design/16-default-image-and-helper.md).

## Building the samples and tests

- Build the lookup helper in `src/helper` as well as the samples and tests.
- The build scripts use Visual C++ 6.0 and the Windows 2000 DDK; WDK 7.1 for amd64;
  the NT 4.0 DDK (`NT4DDK_ROOT`) for the classic sample driver. Your own
  driver can use any compiler of the table under [Compilers](#compilers).
- The kits are not in the repository. The scripts look under `tools\` or
  where `MSVC6_ROOT`, `DDK_ROOT` and `WDK71_ROOT` point
  ([build and test](docs/contributing/build-and-test.md), "Toolchains").

From the repository's root:

| Command | Builds |
|---|---|
| `src\samples\demo\build.cmd [x86\|amd64\|all]` | The demo driver and MSI4NT Monitor into `out\demo\`, and runs their host tests |
| `src\samples\guide\build.cmd` | The developer guide's example driver, x86 and amd64 |
| `src\samples\msginfo\build.cmd`, `msgping\build.cmd`, `msgsoak\build.cmd` | The sample programs and their driver into `out\samples\<arch>\` |
| `src\samples\platform\nt-legacy\build.cmd` | The classic driver, one image for NT 3.1 to 4.0, into `out\samples\classic\` |
| `test\host\run.cmd` | Runs the library's host tests. [Release checks](releases/README.md) require Python 3.7 or later, Git with `git archive --mtime` support, a `.git` checkout and the local `v1.1.2` tag |
| `test\build\run.cmd` | Compiles the library in every supported configuration and checks each image's imports |

## What has been tested

- **With the project's test driver:** XP SP3 (x86) and 2000 SP4 on
  the ACPI multiprocessor and uniprocessor APIC HALs, XP SP3 on the MPS
  multiprocessor HAL, XP x64 SP2 and Server 2003 x64 SP1. On the
  "Standard PC" HAL of 2000 and XP, and the "ACPI PC" HAL of 2000, the
  library refuses, as it should. On 2026-11-28 in QEMU, `msgtest` passed
  all nine `IsaAuto` checks on IRQ 3 on XP SP3 x86 (`halmacpi.dll`, one
  CPU, MSI4HLPR running) and XP x64 SP2 (one CPU).
- **With the sample programs:** 2000 SP4 and XP SP3 on each of their
  APIC-mode HALs, XP x64 SP2 and Server 2003 x64 SP1. These cover long
  soaks, a second connect, disable and enable cycles, disk load, two
  drivers at once, two processors, and hibernation with the connection
  either ended or kept. On stock 98 SE and ME in QEMU on 2026-11-28, the
  sample started and `msgping` reported mode `none` and `INTx fallback`,
  delivered 1,000 of 1,000 interrupts and printed `RESULT FALLBACK PASS`.
- **NT 4.0 SP1 and NT 3.x:** NT 4.0 SP1 on `halapic.dll` and
  `halmps.dll` (one and two processors) and on its Standard PC HAL; NT
  3.1, 3.5 and 3.51 on their Standard PC HAL. All pass `msgping /own` and
  the soak with the classic sample. The WDM sample under rdc-winwdm also
  passed plain `msgping` over ISA on NT 3.1, 3.51 and 4.0 SP1.
  `msgping /own` passed on NT 3.1 and 4.0 SP1 under rdc-winwdm.
  [Sample regression on NT](docs/RESULTS.md#9x-compatible-sample-regression-on-nt)
- **Real hardware:** one laptop with XP (x86) whose built-in USB 3
  controller has no interrupt line: ten messages raised through the demo
  on a claimed ISA interrupt, ten received.
- **Sleep:** delivery after hibernation (S4) works on 2000 SP4,
  XP SP3, XP x64 SP2 and Server 2003 x64 SP1. Resume from standby (S3) has
  not been shown on any guest.
- **Not tested yet:** the device's own line on real hardware; Vista and
  later; a second real machine or device.

Each result is in [`docs/RESULTS.md`](docs/RESULTS.md).

## Known limits

- One message per device before Vista: the single MSI vector, or MSI-X
  table entry 0.
- Shared PCI lines normally use the ISA claim. Use the own line when
  Windows marks it device-exclusive or when your driver can assert that
  the line is private. The default scan can run out of suitable IRQs.
- The [route results](docs/RESULTS.md#automatic-isa-claim-and-msgping-route-overrides)
  list the QEMU rows where plain `msgping` passed over ISA.
  Same-boot reclaim passed on classic NT 3.1, 3.5 and 3.51 Standard PC and
  on classic NT 4.0 SP1 `halapic.dll`.
- The default x86 WDM image refuses MSI on Windows 98 and ME. The
  stock 98 SE and ME runs exercised the driver's INTx fallback. Guest
  checks with rdc-winwdm's WDM 1.20 opt-in remain open.
  [Guest coverage](docs/contributing/design/16-default-image-and-helper.md#10-guest-readings)
- Before Vista, a PIC-mode HAL on 2000 and XP and a local APIC in x2APIC
  mode are refused (`HAL_UNSUPPORTED`). Your driver then uses INTx, which
  msi4nt does not connect for you.
- Attach mode (for a miniport whose port driver owns the interrupt) is not
  supported in this release; its flag and its two calls return
  `UNSUPPORTED`.
- On NT 3.51 and on NT 4.0's Standard PC HAL (`hal.dll`):
  - if your driver connected the device's line itself, level-triggered,
    earlier in the same boot, the HAL can drop an occasional message;
  - msi4nt notices and delivers it late, within about 30 ms (1 to 4 per
    22,000 messages in testing);
  - connect through msi4nt before you ever connect the line yourself, or
    restart in between, and it does not happen
    ([integration](docs/using/integration.md)).
- msi4nt does not sign or install anything; both are up to your driver.
- The demo is 32-bit only, is not a USB driver, and does not come back
  from standby.

## The sample programs

The samples in `src/samples` are what the tests run. Each prints a final
`RESULT` line and sets its exit code to match (see
[`docs/RESULTS.md`](docs/RESULTS.md)).

- **`msginfo`**
  - Shows the HAL, the mode msi4nt reports, and every PCI function's MSI
    and MSI-X capability. Raises no interrupt.
  - Needs administrator rights and `msginfod.sys` beside it.
  - Exit 0: a path is usable; 1: none is; 2: it could not tell.
- **`msgping [/own | /isa] [/noisa] [/irq:N[,N...]] [/nofallback] [/n:<triggers>] [/t:<ms>]
  [/w:<messages>] [/d:<device 0-7>]`**
  - Connects a test device's MSI through msi4nt, raises 1000 interrupts,
    counts them and disconnects (`msgsmpl.sys` on the device).
  - No flags: try an acceptable own line, then ISA. `/own`: assert
    the line is private and try it first. `/own /noisa`: try only
    that line. `/noisa`: skip ISA without asserting privacy.
    `/isa`: use ISA only. `/irq:N[,N...]`: supply an ordered list
    of ISA candidates from IRQs 3, 4, 5, 6, 7, 10 and 11. `/noisa` cannot be combined with `/isa` or `/irq:`.
    The program prints the route taken.
    `/hold:<seconds>`: hold the device open and idle.
  - Results: `PASS` (0), `FALLBACK PASS` (4), `QUALIFIED` (5), `FAIL` (1),
    `ERROR` (2), `HELD` (3).
- **`msgsoak [/own | /isa] [/n:] [/r: | /m:] [/g:] [/t:] [/d:] [/second]
  [/cycle] [/load] [/s3:<round> | /s4:<round> [/keep] [/sn:]]
  [/two [/b:own | /b:isa | /b:line]]`**
  - Runs many rounds back to back, optionally with a second connect,
    disable and enable cycles, disk load, hibernation or standby, and two
    drivers at once.
  - Results: `PASS` (0), `FAIL` (1), `ERROR` (2), `INCOMPLETE` (3),
    `QUALIFIED` (5), `NOT APPLICABLE` (6). Only `PASS` is a pass.
  - The NT 3.x build has no cycle, sleep or keep options.

Publication of snapshots and history is enabled on NT 3.1 to 4.0 too,
both class 4 under any eligible WDM layer and the classic build; opt out
through the API's advanced options (owner, 2026-11-27;
[API](docs/using/api.md#the-published-state)). Guest publication readings
on NT 3.1, 3.5, 3.51 and 4.0 remain owed under rdc-winwdm and with the
classic build alone; the monitor reads the same keys there once verified.

## Reporting a problem

Open an issue in this repository and include:

- the Windows version, service pack and HAL (Device Manager > Computer);
- the machine or board, and the device;
- the text MSI4NT Monitor saves (`M4NMON /save <file>`, which works
  without the demo driver);
- the status each msi4nt call returned in your driver.

## Documentation

- [Getting started](docs/using/getting-started.md) and the
  [developer guide](docs/using/developer-guide.md)
- [API](docs/using/api.md), [integration](docs/using/integration.md),
  [MSI4NT Monitor](docs/using/msi4nt-monitor.md)
- For working on msi4nt itself: [`docs/`](docs/README.md) and the
  [roadmap](docs/contributing/roadmap.md)
- Every specification the project relies on:
  [`docs/references/README.md`](docs/references/README.md)

## Status

Version 1.1.2 (2026-12-31).

## Credits

- **Yeo Kheng Meng** ([@yeokm1](https://github.com/yeokm1)): author and initial concept

## License

- **Code** (the header, samples, tests, scripts, INFs and every other
  non-Markdown file): [MPL-2.0](LICENSE). Your own driver that includes
  the header can be under any licence.
- **Documentation** (every Markdown file, this README included):
  [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/); see
  [LICENSE-docs.md](LICENSE-docs.md).

If you use anything from msi4nt in your work, please credit this
repository.

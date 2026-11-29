# msi4nt shared NT helper

`MSI4HLPR.SYS` is an x86, non-PnP kernel driver for Windows 2000 and
later. It creates `\Device\Msi4Hlpr` and answers only the internal query
protocol defined by `MSI4HLPR_*` in `../include/msi4nt.h`. Create and close
requests succeed. There is no symbolic link or user-mode control protocol.
The query checks the input length, structure size, reserved field, magic
and version, and the output capacity before returning the system's own
`MmGetSystemRoutineAddress` address. All dispatch code and buffers are
nonpaged; dispatch can run at PASSIVE_LEVEL or DISPATCH_LEVEL without waits
or per-client state. Unload is allowed: clients keep only the system
routine address, never an address in this helper.

Windows 98 and ME export no `MmGetSystemRoutineAddress`. A default WDM
image that also loads there cannot import it. No documented, safe way
exists for that one image to reach it on NT without a helper. The helper
imports it on NT and gives the address to the library. The amd64 library
imports it directly and needs no helper.

Build with `src\helper\build.cmd` from the repository root, using Visual
C++ 6.0 and the Windows 2000 DDK. Set `MSVC6_ROOT` and `DDK_ROOT` to your
installed kits. Defaults are under `<repo>\tools`, falling back to
`D:\OneDrive\git-projects\msi4nt\tools` if that directory is missing.
Output is `out\helper\x86\msi4hlpr.sys`. The build checks its imports
exactly against `imports-helper.txt`.

For an x86 client's INF, merge the fragment `msi4hlpr.inf`. Copy its
`Msi4Hlpr.Files` and `Msi4Hlpr.Service` sections and merge these lines:

```ini
[ClientInstall.NT]
CopyFiles=Client.Files,Msi4Hlpr.Files
[ClientInstall.NT.Services]
AddService=Client,2,Client.Service
AddService=msi4hlpr,0,Msi4Hlpr.Service
[DestinationDirs]
Msi4Hlpr.Files=12
[SourceDisksFiles]
msi4hlpr.sys=1
```

Use the client's real section names. Keep the helper's copy and service
references in .NT sections, which 98 and ME ignore. An INF also serving
amd64 must use a separate .NTamd64 install section without the helper.
The service is a kernel driver, system start (1), normal error control (1),
so it is available before PnP drivers start after reboot. The fragment's
comment also gives a standalone install command.

A driver with its own helper can instead pass a `MSGIRQ_HOST` to
`MsgIrqInitialize`: set `Size`, `HostContext` and `Resolve`. The callback
has the `MSGIRQ_RESOLVE_ROUTINE` signature and returns a system routine
address for a Unicode name, or NULL. On the default build, zero the table
first; `Allocate` and `Free` may remain NULL. Obtain the lookup address
from the driver's own helper before initializing the library, and keep
that callback usable for the library's lifetime.

Without the helper or a supplied resolver on NT, the library still loads
and reports MSI unsupported (`MSGIRQ_MODE_NONE`). Its published state's
`InitReason` is 8, "no routine lookup". The client can use INTx fallback.

Under rdc-winwdm on NT 3.1 to 4.0, the tested WDMHOST.SYS build answers
the helper protocol on `\Device\Msi4Hlpr` (rdc-winwdm record 0046).
A host that lacks the endpoint can load this helper as a hosted image
under WDMHOST.SYS. Its imports are held to names supplied by that host and by
Windows 2000; no native load on NT before 2000 is claimed.
The readings are in
[the automatic ISA claim results](../../docs/RESULTS.md#automatic-isa-claim-and-msgping-route-overrides).

Documentation is licensed under CC BY 4.0; see `LICENSE-docs.md` at the
repository root. Non-Markdown files are MPL-2.0.

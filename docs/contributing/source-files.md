# Source files

The repository layout. What exists so far: `docs/`, `src/include/`,
`src/samples/msgtest/`, `src/samples/demo/`, `src/samples/guide/`,
`src/samples/common/`, `src/samples/msginfo/`, `src/samples/msgping/`,
`src/samples/msgsoak/`, `src/samples/platform/wdm/`, `docs/RESULTS.md`,
`test/host/`, `test/build/`, `test/guide/`, `test/release/`, `releases/`
(including the packages of the released versions), `AGENTS.md`, `CLAUDE.md`, `README.md`,
`LICENSE`, `LICENSE-docs.md` and `.gitignore`. The rest
is the planned layout, created as each roadmap phase starts. Build output
goes to `out/`, which is not tracked.

The x86 WDM header now carries class 4 and the PIC-mode path in both
default and hosted builds (`MSI4NT_NO_PIC_MODE` leaves the latter out);
[design record 14](design/14-one-wdm-image.md) owns the one-image change.
Class 4 serves NT 3.1 to 4.0 under a WDM layer answering the 2000-style
names (rdc-winwdm's `WDMHOST.SYS` with its record 0045), with WDM 1.10,
version major 3 or 4, all three NT-family names resolving and the arrival
look guarding binding ([12](design/12-hosted-older-nt.md), section 3.1).
The PIC path requires class 4, `KeQueryActiveProcessors() == 1h` and the
library's HAL/local-APIC reads. WDMHOST needs record 0045, sections
3.1, 3.2 and 3.7 (no release yet); a missing processor-number name is
refused, while a no-op binding is correct on one processor. The legacy
build works without a WDM layer; import lists remain unchanged. MSI
only when the driver asks through msi4nt's connect; no registry switch.

All of the project's own source code lives under `src/`. Test scripts,
documentation and third-party content stay at the root.

```
msi4nt/
  src/
    include/msi4nt.h      # the whole library: declarations, and the code under MSI4NT_IMPLEMENTATION
    samples/msgtest/        # the Phase 2 test driver for the edu device (default and hosted builds), its bench build msgbench.sys (build-and-test.md, "The bench kit"), its builds with the legs of the library's thread msgtesta.sys and msgtestb.sys (build-and-test.md, "The library's thread in a virtual machine"), its hosted build with the roll-back leg and the EOI leg of roadmap Q3 msgtestq.sys (build-and-test.md, "The -q3 rows"), its INFs, msginst.exe and build.cmd
    samples/demo/           # MSI4NT Monitor, the demo, x86 and amd64 (docs/using/msi4nt-monitor.md)
    samples/guide/          # the developer guide's example driver (docs/using/developer-guide.md), its test build for the edu device and build.cmd
    samples/common/         # what the samples share: the contract between driver and programs (msgsmpl.h), the decisions that need no system (msgrule.h), the device back-ends (msgbe.h: edu, e1000e), msgcap.h, msgprog.h
    samples/msginfo/        # msginfo.exe and its own driver msginfod.sys (no PnP part, no hardware; loaded for one run and unloaded): the path, the HAL, the PCI functions' MSI capabilities; build.cmd
    samples/msgping/        # msgping.exe: asks msgsmpl.sys for one run (connect, self-trigger, count, latency, disconnect) and prints it; build.cmd
    samples/msgsoak/        # msgsoak.exe: rounds of msgsmpl.sys's runs with their counts added up, cycles, a sleep, a disk load, two drivers (design record 02, section 6); msgsmp2.inf for msgsmp2.sys, the samples' driver built a second time; build.cmd
    samples/platform/       # msgsmpl.c: the samples' driver, one source for the WDM build and, with MSGSMPL_LEGACY_NT, the legacy NT build (design record 02, section 3)
    samples/platform/wdm/   # WDM sample build.cmd, msgsmpl.inf for NT, msp9x.inf for 9x edu, resolve.h, imports-x86.txt, imports-glue.txt and imports-glue-amd64.txt (design record 02, section 5.1)
    samples/platform/nt-legacy/ # the legacy NT build of msgsmpl.sys, for NT 4.0 (design record 01, section 7.7): its build.cmd (the NT 4.0 DDK alone) and imports-glue.txt; and for Phase 14 (design record 11) the NT 4.0 PIC-mode image, the NT 3.5x and NT 3.1 images with imports-glue35.txt and imports-glue31.txt, msgping.exe for NT 3.1, and msgsoak.exe for NT 3.x (the MSGSOAK_NT3 build; design record 02, section 6.6) (test/qemu/m4nnt3.py and guest-nt3/ run them: Phase 14's NT 3.x runner)
    samples/platform/kmdf/      # the msgsmpl.sys glue for KMDF (not written)
    samples/install/        # sample driver INF (2000/XP/Vista+) and legacy NT setup
  releases/                 # one write-once directory per released version (releases/README.md)
  test/host/                # host tests of the header's pure core (test_core.c), of whole calls (test_calls.c with calls.cmd, needs the 2000 DDK) and of the samples' msgrule.h (test_samples.c); run.cmd runs both after check-header.ps1, which holds the header's version and date lines (MSI4NT_VERSION_*, MSI4NT_DATE) equal to its comment and not older than its last commit. run.cmd also runs the release checks when Python 3.7 or later, Git with git archive --mtime support, a .git checkout and the local v1.1.2 tag are available
  test/build/               # the library compiled in every supported configuration, each image's imports checked against its list and searched for a name it must not hold (run.cmd, noname.c); with run.cmd nt4, the NT 4.0 load probe's images (the control, the legacy build from the NT 4.0 DDK and from the Windows 2000 DDK, and the two name probes, the control with one reference to KeSetSystemAffinityThread or KeQueryActiveProcessors), the binding probe's, the program that starts them in a guest (and reads the binding probe's device) and the one that prints the guest's System log, each image's imports checked exactly against its manifest (probe.c, bind.c, m4nload.c, m4nevt.c; design record 01, section 7)
  test/guide/               # checks that the guides' quoted code is the samples' (run by src/samples/guide/build.cmd)
  test/release/             # verifies the tagged package and ZIP checksum, and tests ZIP rejection and timezone-independent rebuilds (run by test/host/run.cmd)

  test/qemu/                # the unattended runs of the samples on each HAL's image: m4nqemu.py (prepares an image, runs it headless, compares; with apictrace, counts the EOI writes in the emulator's trace of the local APIC), images.ini (the bases and the images), guest/ (the batch files a guest runs, and the command lists and installation files of the rows that run something else), filter/ (test scaffolding, in no release: the test filter m4nflt.sys, its program, and the test builds of the two function drivers its rows install, for the lifecycle rows and the removal rows), expected/ (one expected-output file for each image and processor count), selftest.py (the script's own checks, no guest needed); and NT 4.0's load probe: m4nprobe.py (makes an NT 4.0 variant image, runs one probe cell on it, compares), m4nfat.py (reads and writes files on a FAT16 disk image), nt4.ini (the base, the variants and the cells), guest-nt4/ (the two batch files an NT 4.0 guest runs), expected/nt4-* (design record 01, sections 7.3 and 7.4); and Phase 14's runs on NT 3.51, 3.5 and 3.1: m4nnt3.py (one run on an overlay of an installed system, printed, nothing compared; with the soak cells msgsoak and msgsoakl, NT 4.0's command lists of guest-nt4) and guest-nt3/ (its batch file; design record 11, section 10)
  tools/                    # git-ignored: the third-party toolchains and DDKs (build and test, "Toolchains")
  third_party/<name>/       # allowed third-party content, each with its own LICENSE
  docs/                     # see docs/README.md; docs/RESULTS.md (the platform x sample matrix of Phase 8: a skeleton, written ahead, no result in it)
  AGENTS.md  CLAUDE.md  LICENSE  LICENSE-docs.md  README.md  CONTRIBUTING.md  NOTICE
```

| Directory | Roadmap phase | Design record |
|---|---|---|
| `src/include/` | 1 (contract), 2 (implementation), 5 (legacy NT, an attempt), 10 (Vista+ validation) | [API](../using/api.md), [01](design/01-fake-irq.md) |
| `src/samples/` | 3, 5, 8, 11 | [02](design/02-sample-drivers.md) |
| `test/qemu/` | 4 | [build and test](build-and-test.md) |
| `releases/` | 9 (the first release), then every release | [`releases/README.md`](../../releases/README.md) |

The sample drivers' INF and the legacy setup are samples too: the library
itself installs nothing ([integration](../using/integration.md)).

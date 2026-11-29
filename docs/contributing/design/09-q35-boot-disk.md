# 09 - A boot disk for the `q35` guests: a proposal on roadmap Q4

Status: **decided** (2026-11-21; section 6 holds the owner's
decision). It was written as a proposal for the owner, and what
follows is the proposal as written: Nothing in this record
is decided, and roadmap Q4 is open as it stands in the
[roadmap](../roadmap.md). It belongs to roadmap Phases 2 and 4 (2000, XP
and XP x64) and, for the NT 4.0 guest, to Phase 5's attempt. The record
gathers what bears on the question, lists the answers the owner can
give, and makes one recommendation, marked as such in section 4. When
the owner decides, the answer goes to
[build and test](../build-and-test.md), "Virtual machines", which owns
the subject, and this record is marked with what was decided.

## 1. The question

As the roadmap puts it (Q4):

> QEMU `q35`: how do 2000 and XP get a boot disk when the ICH9 controller
> is AHCI only? Owner (2026-11-01): any route per guest is acceptable -
> an added legacy IDE or SCSI controller, or an AHCI driver at Setup. The
> same question for the NT 4.0 guest is part of Phase 5's attempt and
> blocks nothing else (it named the NT 3.5x guests too until they were
> dropped, 2026-11-17).

Two things are already the owner's and are not reopened here: the
machine is `q35` (owner, 2026-11-01), and any route per guest is
acceptable (owner, 2026-11-01). What is open is which route is recorded
as the answer, and whether the question may leave the roadmap's table.

## 2. The facts

Each fact names where it can be checked. "The rig" is `test/qemu`
([build and test](../build-and-test.md), "The unattended runs
(`test/qemu`)").

1. **The rig already uses one route for every `q35` guest: an added
   PIIX3 IDE controller.** For a machine whose name begins `q35` or
   `pc-q35`, `test/qemu/m4nqemu.py` adds `-device
   piix3-ide,id=pide,bus=pcie.0,addr=0x1e` and puts the boot disk on it
   as `ide-hd`, unit 0 of the first channel, first in the boot order,
   with the geometry `lcyls=1024,lheads=255,lsecs=63`; the folder the
   guest takes its programs from is a second `ide-hd` on the second
   channel, the small result disk is unit 1 of the first, and `-boot
   strict=on` keeps the firmware to that order. On the `pc` machine the
   same disks go on the machine's own IDE controller (`-drive if=ide`).
   Check: the block of `m4nqemu.py` that begins `if
   machine.startswith('q35')`.
2. **Every `q35` base was installed, moved or prepared with that
   controller.** `test/qemu/images.ini` holds 18 bases, 11 of them on
   `q35` (XP SP3, 2000 SP4 on the Standard PC and ACPI PC HALs, XP x64
   SP2, and seven systems installed on a HAL chosen at Setup), and 166
   images, 122 of them on `q35`. The bases of 2000 also carry `-global
   ide-device.win2k-install-hack=on`. Check: `images.ini`, the `[base
   ...]` sections and each image's `base` and `machine` keys.
3. **The guests see both controllers.** In the 27 expected files that
   hold `msginfo`'s listing of a `q35` guest, on 2000 SP4, XP SP3 and
   XP x64 SP2 alike, the listing has `00:1e.0 8086:7010 class 010180`
   (the added IDE controller) and `00:1f.2 8086:2922 class 010601`
   (the ICH9's AHCI controller, which stays in the machine with no
   disk on it and has an MSI capability). Check: `grep "8086:7010\|8086:2922"
   test/qemu/expected/*`. The eight listings of a `pc` guest have the
   machine's own `00:01.1 8086:7010`.
4. **Every result recorded on `q35` was got this way.** The rows of
   Phases 2, 2b, 3 and 4 on `q35` (MSI delivery on XP's four APIC-mode
   HALs and on XP x64, on 2000's `halmps.dll` and `halapic.dll`, the
   refusals on the PIC-mode HALs, the lifecycle, removal and soak
   rows) all ran from a disk on the added controller. Check:
   [build and test](../build-and-test.md), the table of images under
   "The unattended runs (`test/qemu`)" and the sections after it.
   Phase 4 is closed (owner, 2026-11-21; [roadmap](../roadmap.md)).
5. **The document that owns the subject still calls the routes
   untried.** [Build and test](../build-and-test.md), "Virtual
   machines", "Storage on `q35`", reads: "Candidates, none yet
   verified: a legacy IDE or SCSI controller added as a PCI device
   alongside the ICH9, with a driver the guest already has; an AHCI
   driver supplied at Setup (XP, perhaps 2000)." For the added IDE
   controller that sentence is behind the rig (facts 1 to 4).
6. **The other two routes were not tried.** No document, script or
   expected file in the tree records a guest started from the ICH9's
   AHCI controller with a driver supplied at Setup, or from an added
   SCSI controller. Check: `grep -ri ahci docs test` finds only Q4
   itself, the passage of fact 5 and the AHCI function in the listings
   of fact 3;
   `grep -ri scsi test/qemu` finds nothing of a guest's disk.
7. **An AHCI driver at Setup needs a file from outside the systems'
   own media.** The same passage states that 2000 ships no AHCI driver
   and that XP needs one supplied at Setup. Such a driver would be a
   third party's binary, kept outside the tree as the images are
   ([legal and provenance](../legal-provenance.md)); the rig's bases
   are otherwise made from the systems' own media and service packs
   only (`M4NPREP.BAT` takes HALs and kernels from the system's own
   driver cache). Which driver serves each of 2000, XP and XP x64 on
   the emulator's ICH9 was not looked into and is not established
   here. Each such base is a new installation.
8. **The added controller takes no PCI interrupt line.** `msginfo`
   lists it with no capability, and a PIIX3 IDE function of class
   `010180` is in compatibility mode, on ISA interrupts 14 and 15. So
   it is on none of the IOAPIC inputs 16 to 23 that the test devices'
   lines reach, and does not bear on which pin the `edu` gets (roadmap
   Q11, [design record 10](10-private-pin.md)). It does occupy the two
   ISA interrupts a board with an IDE controller also has occupied,
   which the claim of [design record 05](05-extra-interrupt.md) reads
   as taken.
9. **One known oddity of the `q35` guests is not the controller's.**
   The Standard PC HAL on `q35` loses the device's INTx after the
   first start because the firmware's routing table names a router at
   0:1.0 that this machine does not have; the added controller is at
   0:30.0 and is not part of that. Check:
   [build and test](../build-and-test.md), "Why the Standard PC HAL
   on `q35` loses it".
10. **NT 4.0 has not been started on `q35` in this tree.** The NT 4.0
    Workstation medium with Service Pack 1 names "IDE CD-ROM (ATAPI
    1.2)/PCI IDE Controller" in its mass-storage list, "the driver a
    guest with an added IDE controller would boot from (roadmap Q4,
    not tried)" ([HAL matrix](../../msi-info/nt-hal-matrix.md), "NT
    3.x and 4.0"). The plan of Phase 5's attempt installs NT 4.0 on
    the `pc` machine first and goes to `q35`, with the added IDE
    controller of the 2000 and XP guests, only if `pc` installs
    ([design record 01](01-fake-irq.md), section 7, step 1, and
    section 7.2). The roadmap leaves this part with Phase 5's attempt,
    where it blocks nothing else (owner, 2026-11-16 and 2026-11-17).
11. **The emulator at hand has the devices of every route.** Read on
    the host on 2026-11-21 without starting a machine (`-device help`,
    QEMU 11.1.0): `piix3-ide`, `piix4-ide`, `ich9-ahci`, `lsi53c810`,
    `lsi53c895a` and `am53c974` are all offered. The recorded runs
    name QEMU 11.1.2 ([build and test](../build-and-test.md), "The
    installed images").

What is **not** established: that any of 2000, XP or XP x64 installs
or starts from the ICH9's AHCI controller in this emulator; that an
added SCSI controller works with a driver each system ships; that
NT 4.0 starts on `q35` at all.

## 3. The options

The three are mutually exclusive. Under each, the NT 4.0 guest's part
stays with Phase 5's attempt, as the owner has already put it; the
options differ in what happens to the part for 2000, XP and XP x64.

### Option A: record the added IDE controller as the answer

The route the rig uses is the answer for 2000, XP and XP x64: an added
PIIX3 IDE controller at 0:30.0, the guest's disk on it, with the
driver each system ships.

- In the tree: the passage of fact 5 in
  [build and test](../build-and-test.md) is rewritten to say what is
  built, with the command line's devices and why the geometry and the
  2000 installation switch are there; Q4's part for 2000, XP and XP
  x64 leaves the roadmap's table, and the NT 4.0 part stays in Phase
  5's row or as a narrowed Q4, as the owner prefers.
- Nothing is run and nothing is rebuilt: every recorded row stands.
- What it leaves: no guest has run with the machine's own AHCI
  controller holding the disk. The library never touches the disk
  controller, so no result of the library depends on it; the
  difference from a real ICH9 board is one more PCI function in the
  guest and a disk path no test measures.
- Q4 stops being a condition of the first release for 2000, XP and
  XP x64.

### Option B: option A, and one cross-check from the AHCI controller

As option A, and in addition one image is made the other way: XP SP3
(the system the passage names as able to take an AHCI driver at
Setup) installed on the ICH9's AHCI controller with a driver supplied
at Setup and no added controller, and the usual rows run on it once.

- It would show that the added controller changes nothing the samples
  see: the same vectors, the same passes.
- Cost: a driver from a third party to choose, obtain and keep outside
  the tree (fact 7); a new installation, which the owner makes or
  allows (a product key is the owner's); new rows and expected files;
  an outcome that may be "does not install in this emulator", which
  would have to be recorded and would not change option A's answer.
- Q4 stays open, and a condition of the first release, until that run
  is made or given up.

### Option C: leave Q4 as it is until Phase 5's attempt reaches `q35`

Nothing is recorded now. Q4 keeps its row and its phases (2, 4 and 5)
and is closed in one piece when the NT 4.0 guest has been tried on
`q35` or the attempt has ended.

- No document changes now; fact 5's passage stays behind the rig.
- Q4 stays among the questions that block the first release for its
  2000 and XP part (the roadmap, "Open questions": those whose phase
  is 1 to 9, apart from Phase 5's), although the work it asks about
  for 2000, XP and XP x64 is done and Phase 4 is closed.

## 4. Recommendation (not a decision)

**This is the preparer's recommendation, for the owner to accept,
change or reject: option A.**

The reasons, each from section 2: the owner's condition of 2026-11-01
("any route per guest is acceptable") is met by the route in use
(fact 1); every `q35` result of the closed phases was got with it
(facts 2 to 4), so recording it adds no risk and removes a stale
statement (fact 5); the library does not touch a disk controller, and
the added one takes no PCI interrupt line (fact 8), so a cross-check
from AHCI (option B) would test the emulator and a third party's
driver more than msi4nt, at the cost of a new installation and a
binary from outside (fact 7); and option C keeps a finished matter on
the list of what blocks the first release.

If the owner chooses option A, one small thing remains the owner's to
say: whether the NT 4.0 part stays in the table as a narrowed Q4 or
moves into Phase 5's row.

## 5. What was done to prepare this

Reading only: the roadmap, [build and test](../build-and-test.md),
[design record 01](01-fake-irq.md) sections 7 and 7.2, the
[HAL matrix](../../msi-info/nt-hal-matrix.md), `test/qemu/m4nqemu.py`,
`test/qemu/images.ini` and the expected files; and the emulator's
`-version`, `-machine help` and `-device help` on the host. No guest
was started, no image was made or changed, and nothing outside this
record and the design index was written.

## 6. The owner's decision

Option A (owner, 2026-11-21: "Record the added IDE controller", to the
question how 2000 and XP get a boot disk on the `q35` machine). The NT
4.0 part (owner, 2026-11-21: "Move it into Phase 5's row", to the
question where the NT 4.0 boot-disk question lives once option A is
recorded): Q4 is closed for 2000, XP and XP x64, and a boot disk for the
NT 4.0 guest on `q35` is an item of Phase 5. The text of
[build and test](../build-and-test.md), "Virtual machines", was
brought into line with this on 2026-11-22.

# 10 - Proving a pin private: a proposal on roadmap Q11

**Route update (owner, 2026-11-28).** The privacy test below still
governs borrowing the own line. A shared or missing line or a safe
own-line refusal now leads to an existing or automatic ISA claim
unless the driver sets `NO_ISA`. `ISA_LINE` skips the own line.
See [record 05](05-extra-interrupt.md), section 2.1.

Status: **decided** (2026-11-21; section 7 holds the owner's
decision). It was written as a proposal for the owner, and what
follows is the proposal as written: Nothing in this record
is decided, and roadmap Q11 is open as it stands in the
[roadmap](../roadmap.md). It belongs to roadmap Phase 2. The record
gathers what bears on the question, goes through each way a driver
might prove its pin private, lists the answers the owner can give, and
makes its recommendations, marked as such in section 5. When the owner
decides, the answer goes to [design record 01](01-fake-irq.md),
sections 2 and 2a, which own the subject, and this record is marked
with what was decided.

## 1. The question

As the roadmap puts it (Q11):

> Shared INTx pins: on 2000/XP ACPI HALs and on QEMU `q35` several
> devices commonly share one IOAPIC pin and vector, and the resource
> says `CmResourceShareShared`. An exclusive connect there can stop a
> later driver on the same pin from starting, and a shared device's
> level interrupt would re-fire forever against the trampoline. Today
> only `CmResourceShareDeviceExclusive` or the client's
> `MSGIRQ_CONNECT_FLAG_PIN_PRIVATE` assertion is accepted, and a PnP PCI
> line on 2000/XP is normally marked shared. Is there a reliable way for
> a driver to prove that its pin is in fact private, so that the
> assertion is not needed? Connecting with the resource's own share
> disposition is **not** a candidate [...]. Attach mode, which has no
> exclusive connect, depends on the same private-pin answer. The QEMU
> recipe (slot placement per device type, a pinned machine version, the
> guest's actual GSI and vector routing) is settled with it.

It has two parts, taken separately below: **the proof** (sections 2 to
4, recommendation 5.1) and **the QEMU recipe** (section 2, facts 14 to
16; recommendation 5.2).

Already the owner's, and not reopened here: the IRQ borrowed is the
device's own INTx line (owner, 2026-11-01); the extra interrupt in the
device's requirements is dropped (owner, 2026-11-10); for xHCI98,
choosing the borrowed line is the user's assertion that the
controller's IRQ is not shared (owner, 2026-11-10); the IOAPIC inputs
16 to 23 are rejected as a pool for claims (owner, 2026-11-11); attach
mode is reserved and unsupported in the first release (owner,
2026-11-16).

## 2. The facts

Each fact names where it can be checked.

*The rule as built.*

1. The library accepts a line when its `ShareDisposition` is
   `CmResourceShareDeviceExclusive` or the client passes
   `MSGIRQ_CONNECT_FLAG_PIN_PRIVATE`, and refuses every other value
   with `MSGIRQ_STATUS_NO_VECTORS` before anything is written. Check:
   `MsgIrqpPinAccepted` in `src/include/msi4nt.h` and its call in the
   connect; the host test's five checks of it in
   `test/host/test_core.c`; [design record 01](01-fake-irq.md),
   section 2, step 3.
2. The flag is documented everywhere as an assertion of the client's
   or the user's, from a setting that is off by default:
   [API](../../using/api.md) (the flag and "Only a private pin is
   borrowed"), [integration](../../using/integration.md) ("The line's
   pin" and the xHCI98 table), the
   [developer guide](../../using/developer-guide.md),
   [MSI4NT Monitor](../../using/msi4nt-monitor.md) ("PinPrivate", 0 as
   the INF writes it), and `msgping /own` among the samples
   ([design record 02](02-sample-drivers.md)).

*What the systems report, as measured.*

3. **No run has ever reported a PCI line as exclusive.** The test
   driver offers the line as the system reported it and records which
   branch it met: 61 expected files hold `MT: pin-shared-refused
   PASS` and none holds a `pin-exclusive` line, across 2000 SP4, XP
   SP3 and XP x64 SP2, on `q35` and on `pc`, on ACPI and MPS HALs.
   Check: `grep -l pin-shared-refused test/qemu/expected/*` and `grep
   -l pin-exclusive test/qemu/expected/*`. So the first half of the
   rule (fact 1) has admitted nothing so far, and a WDM client gets
   MSI on this path only with the flag, as record 01 says. This is an
   emulator's reading; no real machine's is recorded.
4. **A line reported shared may be private or not, and the report is
   the same.** On `q35` the `edu` at 0:5.0 had its vector to itself
   (`183h` on XP's ACPI HALs) and a second `edu` at 0:6.0 got another
   (`173h`; on XP x64 `171h` and `161h`); on the `pc` machine 2000
   gave the second `edu` the first one's interrupt (IRQ 11, vector
   `81h`) at 0:6.0 and at 0:7.0 alike. Check:
   [build and test](../build-and-test.md), "The `msgsoak` rows",
   "The second edu's line on the `pc` machine".

*What the exclusive connect proves.*

5. `IoConnectInterrupt` with `ShareVector = FALSE` fails when another
   interrupt object is on the vector, and keeps later ones off it.
   **It was seen to refuse a really shared line**: 2000 installed on
   `halaacpi.dll` on the `pc` machine with a network adapter refused
   the connect on the `edu`'s own line in every run (the library's
   trace `IoConnectInterrupt c000000d`, the connect `NO_VECTORS`, the
   client's INTx fallback passing), and the same installed system
   connected and passed 1000 of 1000 in seven starts once the adapter
   was out of the machine. Check:
   [build and test](../build-and-test.md), "A start without the
   adapter" and "2000 on `halaacpi.dll` without the adapter". The
   adapter's own interrupt was not read in those runs.
6. That refusal exists only because the adapter's driver was
   connected first. The exclusive connect "proves only that no
   interrupt object holds the vector now, not that the pin is
   physically private" ([design record 01](01-fake-irq.md), section
   2, "The pin may be shared"). The two cases it misses are a driver
   that starts later (it fails to start) and a device on the pin that
   has no driver or no connected one (if it asserts the level line,
   the trampoline is entered without end).

*What the system knows about the wiring.*

7. **The PnP manager's arbiter does not know what is wired to an
   input.** On `q35` every input 16 to 23 is the target of a routing
   entry and devices without a driver sat on several; exclusive
   claims of those inputs were granted all the same on 2000, and on
   XP all but the one a started device held. Check:
   [design record 05](05-extra-interrupt.md), section 5, "The arbiter
   does not know what is wired to an input"; the owner rejected those
   inputs for claims on that ground (owner, 2026-11-11).
8. **Asking the arbiter for an exclusive line does not give one.** An
   exclusive interrupt descriptor added to the device's requirements
   got the same GSI again beside the shared one; a request that
   excluded it left the device unstarted or took the fallback
   alternative; on 2000 with link devices the arbiter moved the link
   and gave both descriptors the new IRQ, and for a pinless device
   2000 failed altogether. Check:
   [design record 05](05-extra-interrupt.md), section 1 (dropped;
   owner, 2026-11-10). A PCI device's interrupts are bound to that
   device's routing, whatever disposition is asked for.
9. **The wiring is in the firmware's tables, and on an ACPI system
   the library cannot read them.** Which slot pin reaches which input
   is `_PRT` in the DSDT (fixed inputs or link devices), which needs
   an AML reader the library does not have
   ([design record 05](05-extra-interrupt.md), section 5); on an MPS
   HAL it is the MP table, and on a PIC-mode system `$PIR`, which was
   found untrue for `q35`
   ([build and test](../build-and-test.md), "Why the Standard PC HAL
   on `q35` loses it"). A table says which slots share an input, not
   which slots hold a card; that needs a scan of every function's
   configuration space as well, and a device plugged in later (a
   card bus, a dock, a hot-plug port) changes the answer after it was
   given.
10. **What the registry and the arbiter do show is other devices'
    assigned interrupts.** The picker of
    [design record 05](05-extra-interrupt.md), section 2.3, reads
    devices' recorded configurations for IRQs 0 to 15; xHCI98, as a client, "refuses first
    (Code 10, logged) when it sees another device assigned the same
    IRQ" before it passes the flag
    ([integration](../../using/integration.md), the xHCI98 table).
    Such a check can say "shared" with certainty and can never say
    "private": it does not see a device with no driver and no
    recorded configuration, a device that is not a PnP one, or a
    later arrival.

*What limits a wrong assertion's damage.*

11. Nothing on the borrowed line does. The stray-entry brake exists
    only for a claimed ISA interrupt, and is designed for edges: once
    tripped the trampoline returns at once and writes nothing
    ([design record 05](05-extra-interrupt.md), section 2.7). On a
    level-sensitive PCI line that a foreign device holds asserted,
    returning at once does not end the storm, because the library may
    not silence a device that is not the client's
    ([implementation invariants](../implementation-invariants.md):
    nothing is written outside the client's own device); record 05
    says of the level-triggered inputs that "the brake does not
    survive a source that saturates the processor".
12. A client whose line is shared, or not known to be private, has a
    built alternative that needs no assertion: the claimed ISA
    interrupt of [design record 05](05-extra-interrupt.md)
    (then a separate build option), which is xHCI98's
    default strategy (owner, 2026-11-10; section 8 of that record);
    and the INTx fallback, which every sample and the guide's example
    take after `NO_VECTORS`.
13. Attach mode needs the pin private in fact, more strictly than
    connect mode, since it has no exclusive connect
    ([design record 01](01-fake-irq.md), section 2a). It is reserved
    and unsupported in the first release (owner, 2026-11-16), its
    open parts are roadmap Q12, and its phase is 13.

*The QEMU recipe as it stands.*

14. **Slot placement is fixed by the rig.** The `edu` is at 0:5.0 on
    every machine (on `q35`, on the root bus or, for the removal
    rows, behind a root port at 0:5.0); the second `edu` of the soak
    rows is at 0:6.0. Check: `edu_place` in `test/qemu/m4nqemu.py`
    and its checks in `test/qemu/selftest.py`; the `args` of the
    `-soak` images in `test/qemu/images.ini`.
15. **The routing is read from the guest and held in the expected
    files.** Each run's interrupt, vector and IRQL are in the output
    that is compared (`183h` and gate `83h` on XP's ACPI HALs, and so
    on; [design record 01](01-fake-irq.md), section 2, step 1), so a
    routing that moved would fail the comparison, not pass unseen.
16. **No machine version is pinned.** `images.ini` names `q35` and
    `pc`; [build and test](../build-and-test.md), "Virtual machines",
    says the names are in one place per base "so that a versioned
    type (`pc-q35-<version>`) can be pinned there", that the runs
    were made with one emulator build and the plain names, "and no
    versioned type is pinned yet". On the emulator at hand (QEMU
    11.1.0, read on the host on 2026-11-21 with `-machine help`, no
    machine started) `q35` is an alias of `pc-q35-11.1`; 19 versioned
    `q35` types are offered, the older ones marked deprecated. The
    recorded runs name QEMU 11.1.2. `m4nqemu.py` already treats a
    name beginning `pc-q35` as a `q35` machine; some checks of
    `selftest.py` compare a machine key with the plain name `q35`.

What is **not** established: what a real machine with an ACPI HAL
reports for a line that is private (only the emulator's reports are
recorded); whether any HAL of the range ever reports a PCI line
`CmResourceShareDeviceExclusive`; and whether a storm from a false
assertion leaves a uniprocessor system usable (no row provokes one on
a borrowed line).

## 3. The candidate proofs, one by one

| Candidate | What it would show | Why it is not a proof |
|---|---|---|
| The resource's disposition | exclusive, if the system ever said so | it has not said so in any run (fact 3); shared is reported for private and shared lines alike (fact 4) |
| The exclusive connect succeeding | no interrupt object on the vector now | not a later driver, not a device with no driver (fact 6) |
| An exclusive request to the arbiter | - | the arbiter gives the same input again or fails the device, and on 2000 can bring the system down (fact 8) |
| A scan of other devices' assigned interrupts (registry, arbiter) | another started or recorded device on the same interrupt: a certain "shared" | it cannot say "private": devices with no driver, non-PnP devices and later arrivals are unseen (facts 7, 10) |
| The firmware's routing tables with a scan of configuration space | which present functions are wired to the input | `_PRT` needs an AML reader; `$PIR` was found untrue; a later arrival changes it; the library would read far outside its own device (fact 9) |
| A listen on the line before arming, as record 05 does on an ISA input | a neighbour that fires during the listen | a quiet neighbour passes it; on a level line a neighbour that does fire storms the listen itself (fact 11) |

None of the six is reliable in the question's sense. One of them, the
scan of assigned interrupts, is a reliable *veto*: it can only add
refusals.

## 4. The options

The three are mutually exclusive.

### Option A: answer "no" and keep the rule as built

Q11 is closed with the answer that no reliable proof is known: the
assertion stays the only way to borrow a line the system marks shared,
permanently, as the refusal on PIC-mode HALs was made permanent when
Q5 was closed.

- In the tree: [design record 01](01-fake-irq.md), sections 2 and 2a,
  lose "until roadmap Q11 finds a way" and state the rule as final,
  with section 3's table as the reason; the user documents' mentions
  of Q11 go the same way; Q11 leaves the roadmap's table. No code
  changes; every recorded row stands.
- A client with a shared line keeps its two routes: the user's
  assertion, or record 05's claim (fact 12).
- Attach mode, when it is taken up, starts from "exclusive disposition
  or nothing", which on the evidence so far (fact 3) admits no PnP PCI
  line; that becomes part of roadmap Q12, in Phase 13, and blocks
  nothing now (fact 13).
- A wrong assertion keeps both effects record 01 states (a later
  driver does not start; a foreign level interrupt storms), with
  nothing in the library to limit them (fact 11). The documents
  already say so.
- Q11 stops being a condition of the first release.

### Option B: answer "no", and add the veto to the library

As option A for the proof. In addition the library itself, when the
flag is passed, looks for another device assigned the same interrupt
and refuses the connect if it sees one: the check xHCI98 makes as a
client (fact 10), moved into the header so that every client has it.

- The flag is still required, and still an assertion: the veto proves
  nothing private (section 3).
- Cost: new code on the connect path before the first release, with
  its own design (which records are read, on which builds; the hosted
  build takes its routines from the client, and the import set of
  [design record 03](03-hosted-builds.md) is fixed), host tests and
  rows on each HAL. It reads the system's records of other devices,
  which the borrowed-line path does not do today; it writes nothing
  outside the client's device.
- A misreading would refuse a line that is in fact private; the client
  then falls back, as after any `NO_VECTORS`.
- Q11 stays open, and a condition of the first release, until the
  veto is designed, built and run, unless the owner says it may
  follow the release. Added after a release, it only makes refusals
  more frequent, which a client's fallback already handles.

### Option C: keep the question open as research, outside the first release

The rule stays as built. Q11 stays in the table, but as no condition
of the first release (as Q12 and Q13 are), and a later phase looks for
a proof from the firmware's routing: the MP table on the MPS HALs
first, then whether `_PRT` can be read without an AML reader on the
ACPI HALs.

- No document changes now beyond the roadmap's sentence on what
  blocks.
- The work is large and its outcome uncertain (fact 9), and even a
  complete reading of the tables is defeated by a device that arrives
  later; whatever it finds would at most widen what is accepted
  without the flag on some HALs.
- Attach mode keeps waiting on the same answer.

## 5. Recommendations (not decisions)

### 5.1 The proof

**This is the preparer's recommendation, for the owner to accept,
change or reject: option A.**

The reasons, each from section 2: the systems of the range give no
report from which privacy follows (facts 3, 4), the kernel's own
check covers only what is connected at that moment (facts 5, 6), the
arbiter neither knows the wiring nor grants an exclusive line when
asked (facts 7, 8), and the firmware's tables are out of the
library's reach on the ACPI HALs and wrong on one machine tried
(fact 9). The design already treats the borrowed line as the route
for a line the user knows to be private and has a second route for
every other line (fact 12), and the one real client keeps its own
veto (fact 10). Option B's veto is worth having for clients that are
not xHCI98, but it is new code on the connect path and not a proof,
and it can follow a release without breaking any client; option C
spends a phase on a result that a later arrival still defeats.

If the owner prefers option B's veto, the recommendation is to decide
at the same time whether it may follow the first release.

### 5.2 The QEMU recipe

The roadmap settles the recipe with the question. Two parts of it are
as built and need only recording (facts 14, 15): the slots are fixed
by the rig, and the routing is read from the guest and compared at
every run. One part is a choice:

- **R1: pin the versioned machine types** in `images.ini`
  (`pc-q35-11.1` for `q35`, and the matching `pc-i440fx` type for
  `pc`), as [build and test](../build-and-test.md) already intends.
  The machine then stays the same on a later emulator for as long as
  that emulator keeps the type. The checks of `selftest.py` that
  compare with the plain name change with it, and one run per base
  confirms that no expected file moves.
- **R2: keep the plain names**, and rely on the expected files to
  show a routing that moved when the emulator is replaced (fact 15).
  Nothing changes now; the sentence in build and test that promises
  a pinned version is rewritten to say so.

**The preparer's recommendation, for the owner to accept, change or
reject: R1**, made when the rig is next run in full, since it is what
the owning document already says the scripts do ("the scripts fix the
slot numbers and the machine version"), it costs one key per base,
and it turns a change of emulator from a possible change of every
vector into no change. It was not tried here: no guest was started.

## 6. What was done to prepare this

Reading only: the roadmap; [design record 01](01-fake-irq.md),
sections 2, 2a and 3; [design record 02](02-sample-drivers.md);
[design record 05](05-extra-interrupt.md), sections 1, 2.3, 2.7, 5
and 8; [build and test](../build-and-test.md); the user documents;
`MsgIrqpPinAccepted` and its callers in `src/include/msi4nt.h`; the
samples' uses of the flag; `test/host/test_core.c`;
`test/qemu/m4nqemu.py`, `images.ini`, `selftest.py` and the expected
files; and the emulator's `-version` and `-machine help` on the host.
The host tests and the rig's self-test were run unchanged. No guest
was started, no code was changed, and nothing outside this record,
record 09 and the design index was written.

## 7. The owner's decisions

The proof: option A (owner, 2026-11-21: "Answer 'no', keep the rule as
built", to the question whether a driver can reliably prove its pin
private). The QEMU recipe: R1 (owner, 2026-11-21: "Pin versioned
machine types", to the question which machine names the rig uses),
applied when the rig is next run in full; not yet done. The design
index's status wording "or a proposal for the owner" is kept (owner,
2026-11-21: "Keep it").

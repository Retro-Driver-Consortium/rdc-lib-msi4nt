# 08 - The event history: what each copy of the library did, in order

**Route update (owner, 2026-11-28).** A connect on the fake-IRQ path
can select a private line or a claimed IRQ, including one claimed
automatically. The route IDs describe the vector used, including on
an automatic claim. The claim and release event IDs below describe
the explicit calls. See [record 05](05-extra-interrupt.md), sections 2.1 and 2.4.

Status: designed (2026-11-12; reviewed and revised). Owner, 2026-11-13:
the library keeps, inside each driver image, a small fixed history of
recent events that it fills at any IRQL, gives the client a function to
read it, and publishes the same history in the volatile key of record 07
so that MSI4NT Monitor shows it for every driver that uses the library,
with no code in the driver. The record and the published header are
in section 3 and section 5.

Record 07 publishes the **present state** of each function. It does not
say what happened: which IRQs a claim passed over and why, that a
connect was refused and on which check, that the brake tripped, that
the client's routine answered "not mine". This record adds that, as an
ordered list of events per copy (one image's library).

## 1. What a driver writer must see

For each copy, the recent events in order, each with its sequence
number and a time: the copy's start (the mode and the HAL judgement);
each claim and its result, with the reason for every IRQ not taken and
where a claim stopped, the upper pool's end and budget; each connect
with its vector, IRQL, message type, route and which agreement checks
it passed; each refusal with its status and detail; each disconnect,
quarantine and re-arm with the connection's counts; a claim kept for
the boot and why; the brake tripping; the client's routine answering
"not mine" and the entries the library answered without calling it; a
registry write that failed. And how many events were lost to overflow.

## 2. The ring

One ring per copy in the library's global block (`MsgIrqpG`):
`MSI4NT_HISTORY_EVENTS` records (default 64; a power of two from 16 to
256, checked at compile time), each 32 bytes, plus a few counters.
Nothing is allocated; the block is zero at load, so the ring is empty
and readable before `MsgIrqInitialize` (nothing notes an event before
it, section 3). Cost: 2 KB at the default, and as much again for the
registry copy's staging buffer (section 5) in a build that publishes.

`MSI4NT_NO_HISTORY` (a new build macro) compiles the history out: no
ring, no `History` value, `MsgIrqReadHistory` returns
`MSGIRQ_STATUS_UNSUPPORTED`. The legacy build (`MSI4NT_CLASSIC_NT`) keeps
the ring and the read function and has no event time stamps (section 3,
"Time"). Its former publication exclusion is superseded (owner,
2026-11-27): it publishes on NT 3.1 to 4.0 unless `MSI4NT_NO_PUBLISH`,
as does class 4 under any eligible WDM layer (record 07, section 8).
Guest publication readings on all four systems remain owed for both routes.

**What a call captures.** The history needs each call's detail (record
07's `DetailKind` and `Detail`), the claim's digest and the publication
lock in every build that has the history, not only in one that
publishes. So the call's facts, its detail and `PubLock` are kept
whenever the history or the publication is built; only the snapshot
table, the staging buffer and the registry writes need the publication.

**Writing at any IRQL.** A note takes the ring for the length of one
32-byte copy:

1. `KeRaiseIrql(HIGH_LEVEL)` (on x86 the HAL's `KfRaiseIrql`, already on
   every import list; on amd64 inline). From here nothing on this
   processor runs until the note is done, so a note can never interrupt
   a note on the same processor.
2. Take the ring's own spin flag: a `LONG` set to 1 by an atomic
   exchange (`xchg`, which locks by itself and which a 386 has, so the
   legacy build is safe on any processor NT runs on; `cmpxchg` would need
   a 486; on amd64 the intrinsic; no import), spinning on a plain read
   while it is 1, with nothing else held. Nothing done under the flag
   waits for anything, calls the client, takes a lock or touches pageable
   memory.
3. Read the time (section 3), take the next sequence number, write the
   record at the next position (below), count the change.
4. Release the flag (a locked exchange) and `KeLowerIrql`.

A note is therefore legal wherever the library runs: at `PASSIVE_LEVEL`
in the API, and at DIRQL in the trampolines with the interrupt object's
lock held (raising to `HIGH_LEVEL` from DIRQL is permitted, and the flag's
holder never waits for an interrupt object's lock). Writers are
serialized, so no note is ever dropped: the header's `Dropped` is always 0 here.

**How long the flag is held.** A note: one 32-byte record. The client's
read: one record per acquisition. The registry staging: the whole ring,
2 KB at the default and 8 KB at the largest size (256); that is the
longest a processor spins at `HIGH_LEVEL` waiting for the flag, and it
happens only at a calm point (section 5), at most twice per calm point,
plus the commit, a pass over the staged positions. That bounds the work
done under the flag; the time a processor waits for it is not bounded by
any fairness (the exchange is not a queue), but the holders are this
few and this short (section 3, "How many at interrupt time"), and the cap
of 256 keeps the longest hold to an 8 KB copy.

Rejected: a lock-free ring (a reserve, then a per-slot claim). It drops
a note that collides with one on another processor and leaves a reader
unable to tell a note in progress from one that will never complete;
the cost it saves, one IRQL raise per event, does not matter at these
rates.

**Positions and sequence numbers.** The ring is filled by position, not
by sequence number: a new record goes into slot `Written mod size`, and
`Written` (positions filled since the copy started; the size divides
2^32, so it wraps cleanly) goes up by one. When the ring is full the
record there is overwritten, counted in `Overwritten` (saturating), and
its number kept as `LastOverwritten`. Every record, and every fold
(below), takes the next sequence number, 1 after 0xFFFFFFFF (0 means no
event). So the ring always holds the newest positions, in order, and
sequence numbers rise along them, with gaps where a fold took a number
from a record that already had one. Sequence comparisons are modular
and hold while two numbers are less than 2^31 apart. Folds alone could
leave an old record far behind the newest number (each fold takes a
number but no position), so **a fold is made only while every record
held is less than 2^30 numbers behind the newest** (the oldest held
record's number is checked); past that each repeat is a new record, which
moves the ring on, until the old records are pushed out. So no record
held is more than 2^30 plus the ring's size behind `Newest`, and every
one compares correctly with any `After` within 2^31 - 2^30 - 256 of
`Newest`: a client that reads at least once every 2^29 events (at the
rates of section 3, never a limit in practice) is never misled. An
`After` older than that may be compared wrongly (the read then returns
too few or too many records), which the record states rather than
detects.

**Folding.** A re-arm or a refusal the same as the
newest record, while that record is still the newest, is folded into
it. "The same": `Kind`, `Location`, the status (`Arg0` bits 0-15) and
`Arg1`; for a refusal also `Arg2` and `Arg3`. A re-arm's `Arg2` and
`Arg3` are its counts, which change between re-arms, so they are not
compared: the fold takes the latest. The record is rewritten in place
with its repeat count (`Arg0` bits 16-31, the number of further
repeats, saturating at 65535) one higher, the time of this repeat, the
latest counts, and a **new** sequence number (the next; its old number
is simply absent). So `Newest` moves on a fold, a reader that polls
`Newest` alone sees the repeat, and a client that re-arms after every
interrupt, or retries a refused connect in a loop, does not push the
history out of the ring. The ring's change count (below) moves on a
fold too, so the registry copy knows it is due.

**Reading.** A read takes the flag the same way for each record: it
copies one position into a local record under the flag, releases it,
checks that the ring still held that position (one overwritten
meanwhile is skipped, and counted), and only then stores the record into
the caller's buffer, at the caller's own IRQL. So the caller's buffer
is never touched at `HIGH_LEVEL` and may be pageable at `PASSIVE_LEVEL`.
The registry's staging (section 5) takes the flag once for the whole
ring, into the staging buffer in the global block, which is non-paged.

## 3. The record

32 bytes, little-endian, the same layout on x86 and amd64. Public as `MSGIRQ_EVENT`:

| Offset | Field | Meaning |
|---|---|---|
| 0 | `Sequence` | 1 for the copy's first event, then the next number for each event and each fold; 1 after 0xFFFFFFFF; 0 no event |
| 4 | `TimeLow`, 8 `TimeHigh` | the time of the event, or of its latest fold, in the unit of the history (below) |
| 12 | `Kind` (16 bits) | bits 0-7 the kind (the table below); bit 15 `MSGIRQ_EVENT_COPY`: the copy's own event, which names no function (INIT, a call refused before it named a valid function, a history write that failed); bits 8-14 0 |
| 14 | `Location` (16 bits) | the PCI function as `bus << 8 | dev << 3 | func` (every value is a function, 255:31.7 included); 0 with `MSGIRQ_EVENT_COPY` |
| 16 | `Arg[4]` | as the kind says |

**Time.** NT: the interrupt time, 100 ns units since the system started,
from `KeQueryInterruptTime` (documented as callable at any IRQL, its
resolution the clock tick; on x86 an import of `ntoskrnl.exe`, exported
by 2000 and later; on amd64 an inline read the kit's header supplies, no
import). The library does no arithmetic on it: the two halves are
stored as they come (no 64-bit multiply or divide, so no compiler
helper). A hosted x86 build resolves the routine through
`MSGIRQ_HOST.Resolve` at `MsgIrqInitialize`, as an optional routine
(without it there are no time stamps); the host's answer must be the
kernel's routine, callable at any IRQL. The legacy build has no time
stamps: whether NT 3.5x and 3.1 export the routine was not established
when this was decided (both were dropped on 2026-11-17 and taken up
again by roadmap Phase 14 on 2026-11-22; the question has not been
asked again),
and that build imports only what its list allows. The sequence number
orders events whatever the time says. The units, as the history's
`TimeUnit` says them: 0 no time stamps (every time
0); `0xFFFFFFFF` processor cycles at a rate not known (the reader
calibrates from the header's `Now`; msi4nt does not write it); any
other value nanoseconds per unit (NT: 100).

**Kinds.** 1-63 are one table (5-8, 10, 14 and 16 are the ones msi4nt writes
beyond the common kinds), 64-127 are reserved and not written, 128-191 are
msi4nt's own (128 so far), 192-255 reserved. `status` is an `MSGIRQ_STATUS_*`. Kinds only ever get new
numbers; an existing kind's arguments are never redefined (a later
version may give an unused argument or unused bits a meaning).

| Kind | Name | When | `Arg0` | `Arg1` | `Arg2` | `Arg3` |
|---|---|---|---|---|---|---|
| 1 | INIT | `MsgIrqInitialize`, once (copy) | `MsgIrqGetMode()` | the HAL judgement (record 07 section 6) | `MSI4NT_VERSION` | build bits (record 07's `Build`) |
| 2 | CONNECT | a connect that leaves a connection (`OK`, or `CONFIG_ACCESS` with `Info` live) | status | message 0's vector, as `Info` gives it | `Irql | Type << 8 | Source << 16 | Checks << 24` (`Type` and `Source` as record 07 section 3) | `MessageData & 0xFFFF | destination << 16` (the message address's LAPIC ID) |
| 3 | DISCONNECT | a disconnect of a connection | status | with `OK`: 0 ended, 1 quarantined, 2 ended with the function absent (`ABSENT_OK`); with another status (`CONFIG_ACCESS`) the connection stays live and this is 0 | the connection's `Calls` | its `NotMine` |
| 4 | REARM | a re-arm (folded, section 2) | `status | repeats << 16` | `MessageData & 0xFFFF | destination << 16` | `Calls` | `NotMine` |
| 5 | CLAIM | an ISA claim that reached the pools | status | `Irq | Members << 16 | From << 24` (`Irq` the IRQ or upper input, 0 none; `From` 1 an ISA IRQ of its own, 2 an upper input, 3 joined, 0 none) | `PoolsScanned | Sources << 8 | Flags << 16` (`Flags` the caller's `MSGIRQ_ISA_FLAG_*`) | the FADT's SCI (`0xFFFFFFFF` none read) |
| 6 | CLAIM_WHY | right after each CLAIM | the 16 per-IRQ reasons (`MSGIRQ_ISA_*`), IRQ k in byte k of `Arg[0..3]` read as 16 bytes | | | |
| 7 | CLAIM_HIGH | after CLAIM_WHY when the upper pool was scanned | `HighEnd` | `HighLastInput` | `HighDetail` | `Budget | Spent << 8 | New << 16` |
| 8 | RELEASE | an ISA release that gave the claim up (`OK`) or failed to (`CLAIM_KEPT`, its withdrawal refused in this call) | status | the IRQ or input | members left (`OK`) or members (`CLAIM_KEPT`) | 0 |
| 9 | REFUSED | any call that changed nothing (folded) | `status | repeats << 16` | the call (below) | detail kind (below) | detail |
| 10 | KEPT | a claim kept for the boot | the IRQ or input | 1 a quarantine of a connection on it; 2 its withdrawal failed at the claim; 3 its withdrawal failed at a release | the `NTSTATUS` of the failed withdrawal (0 for 1) | the claim's members |
| 11 | BRAKE | the brake trips (DIRQL), one record per trip | the IRQ or input | the claim's entries (messages delivered) | its unclaimed entries | the threshold |
| 12 | STRAY | the client's routine returned FALSE, when the connection's `NotMine` becomes a power of two (DIRQL) | `Calls` | `NotMine` | the IDT vector | 0 |
| 13 | SWALLOWED | an entry the library answered without calling the client, when the connection's count of those becomes a power of two (DIRQL) | the count | the IDT vector | 1 quarantined, 2 braked, 3 no live connection on the vector (not written by msi4nt) | 0 |
| 14 | PUBFAIL | a registry write of record 07 or of this record failed | the `NTSTATUS` | 1 a snapshot (the function's event), 2 the history (the copy's) | 0 | 0 |
| 15 | CLIENT | (who connected; msi4nt version 1 does not write it: `Location` names the function and the copy key the image, and a second record per connect halves what the ring keeps) | `vendor | device << 16` | the routine's address (low 32 bits) | the context (low 32 bits) | `type wanted | messages wanted << 8` |
| 16 | CLAIM_STOP | after CLAIM_WHY, when a claim stopped at an ISA IRQ or upper input whose report the PnP manager refused for a reason other than a conflict (the claim then returns `NO_MEMORY` or `UNSUPPORTED`, and an ISA candidate's reason byte stays "not tried"); not for an owner object that could not be made, before any report | the IRQ or input | detail kind (1) | the report's `NTSTATUS` | 0 |
| 128 | ABSENT_ONLY | a disconnect with `MSGIRQ_DISCONNECT_ABSENT_ONLY` (record 01, section 2), after its DISCONNECT (msi4nt's own range) | status | 0 proven absent, released; 1 the function answered; 2 a read failed; 3 the proof did not hold (1-3: nothing written, the connection stays) | the last first dword (vendor and device ID) a read returned; 0 when none succeeded | 0 |
| 129 | UNINIT | `MsgIrqUninitialize` ended the copy (record 01, section 10; copy; msi4nt's own range). A reader that does not know the kind shows it as "event 129" (section 6) | the mode the copy had (`MsgIrqGetMode()` before the call) | 1 the local APIC page's mapping was released, 0 there was none | 0 | 0 |

**The calls** (REFUSED `Arg1`, shared): 1 connect, 2 disconnect, 3
re-arm, 4 ISA claim, 5 ISA release, 6 `MsgIrqQuery`, 7 `MsgIrqIsaQuery`,
8 `MsgIrqReadHistory`, 9 initialize, 10 arm, 11 disarm, 12
`MsgIrqUninitialize` (msi4nt writes it; the number is taken in the
shared table, and a reader that does not know it says "Call").

**Detail kinds** (REFUSED `Arg2`, shared; 0-4 are record 07's
`DetailKind` with the same meanings): 0 none; 1 an `NTSTATUS`; 2 a
configuration access failed (the offset); 3 a mapping failed (the
physical address's low 32 bits); 4 a HAL reason (record 07 section 6);
5 the caller's IRQL (a call refused above its level); 6 the version
given; 7 which parameter check (each system's own numbers; msi4nt
writes none in version 1); 8 which step (likewise).

**Two new HAL reasons** (record 07 section 6, appended; they also reach
the snapshot's detail): 5, the IDT gate of the line's vector does not
lead to the interrupt object just connected (x86); 6, the claim's line
is no longer what the HAL gives (record 05 section 2.4). Until now both
refusals returned `HAL_UNSUPPORTED` with no detail. 9 came with 1.1.2
(record 07 section 6).

**The agreement checks** (CONNECT's `Checks`, bits): 0 the IDT gate was
confirmed to lead to the object (x86; also set when a shared claim's
gate leads to a member's object); 1 the claim's line was translated
again and agreed (record 05 section 2.4); 2 the vector and IRQL are an
APIC-mode HAL's. A connect that fails a check is a REFUSED with HAL
reason 4, 5 or 6.

**Which event each call notes.** A call refused before the library is
initialized notes nothing (the copy has no identity yet). A call refused
for its IRQL or a missing or invalid argument before it names a valid
function notes a REFUSED of the copy (detail kind 5 with the IRQL when
that was the reason). Otherwise: a connect notes CONNECT or REFUSED; a
disconnect DISCONNECT, plus KEPT for a quarantine on a claim; a re-arm
REARM (any status: a failed re-arm changes the state, record 07 section
4); a claim that reached the pools CLAIM, CLAIM_WHY, CLAIM_STOP when it
stopped on a refused report, CLAIM_HIGH when the upper pool was scanned,
and KEPT for a fresh `CLAIM_KEPT`; a claim refused before the pools
REFUSED; a release RELEASE, and KEPT when its withdrawal failed in this
call, or REFUSED (`IN_USE`, no claim, a claim kept already);
`MsgIrqQuery` and `MsgIrqIsaQuery` only a REFUSED, never their successes
(they are polled); `MsgIrqUninitialize` UNINIT when it ended the copy, a
REFUSED of the copy when it did not (`IN_USE`, or its IRQL), and nothing
on a copy that is not initialised.

**The facts are captured before anything is freed**, during the call,
into fields of the global block under `PubLock` (cleared when the call
takes it): the agreement checks as each passes, the claim's pool of
origin, caller flags and `HighNew` before the upper pool's scratch is
freed, the IRQ of a released claim before the claim is freed, the
`NTSTATUS` of any withdrawal that failed (one place: the claim's report
routine), where a claim stopped, and whether a disconnect ended with
the function absent. The events are noted from these facts and record
07's (section 4 there), under the library's lock, before the call ends.

**How many at interrupt time.** BRAKE once per claim (exactly one entry
wins the compare-exchange that sets the brake, and only that one notes
it). STRAY and SWALLOWED at counts 1, 2, 4, 8, ... of counts kept for the
history alone, which saturate at 0xFFFFFFFF (record 07's `Stray` keeps
wrapping as it does): at most 32 of each per connection for its whole
life. A shared claim's members answer "not
mine" routinely; the powers of two keep that to a handful per member
(on a claim of the largest cap, 16 members, still up to 16 x 32 STRAY
records over the claim's life, more than the default ring holds: the
ring's older records are overwritten and counted). So a storm
cannot flood the ring from the interrupt path; the passive calls are
the client's own rate, with folding for the two that clients repeat.

**The trampolines.** `MSGIRQP_TRAMP` gains the connection's location,
IDT vector, a `Swallowed` count and the history's own count of "not
mine" answers (`Entries` and `Stray`, record 07 section 7, are
unchanged: the swallowed entries are counted apart, so `Calls` still
counts the client's calls only). `MsgIrqpBrakeCount`
(Part A) returns whether this entry tripped the brake.

**At unload.** The library cannot see an unload; it sees
`MsgIrqUninitialize` when the client calls it (record 01, section 10),
which notes UNINIT and copies the history out for the last time. The
last events a client's teardown causes (its disconnect, its
release, a KEPT when a withdrawal fails then) are noted and copied out
by those calls themselves; a claim that stays kept when the driver
unloads without calling the library again has its KEPT event from the
call that kept it, and nothing more is noted. A history that ends
without UNINIT is that of a copy still loaded, of a client that does not
make the call, or of an image that keeps something for the boot.

## 4. The client's read

```c
typedef struct _MSGIRQ_EVENT {
    ULONG Sequence;
    ULONG TimeLow;
    ULONG TimeHigh;
    USHORT Kind;
    USHORT Location;
    ULONG Arg[4];
} MSGIRQ_EVENT;                         /* 32 bytes */

typedef struct _MSGIRQ_HISTORY {
    ULONG Size;                         /* sizeof(MSGIRQ_HISTORY) */
    ULONG Capacity;                     /* the ring's records */
    ULONG Newest;                       /* the newest event's Sequence; 0: none yet */
    ULONG Count;                        /* records copied */
    ULONG Skipped;                      /* records after After the ring overwrote (at most) */
    ULONG TimeUnit;                     /* section 3 */
    ULONG Overwritten;                  /* records the ring overwrote since the copy started */
    ULONG Written;                      /* positions filled since the copy started */
} MSGIRQ_HISTORY;                       /* 32 bytes */

ULONG MsgIrqReadHistory(ULONG After, MSGIRQ_EVENT *Events, ULONG MaxEvents,
                        MSGIRQ_HISTORY *History);
```

Copies the records whose `Sequence` follows `After` (0: every record the
ring holds), oldest first, at most `MaxEvents` of them (the oldest that
fit, so a caller that passes the last copied `Sequence` as `After` next
time misses none the ring still holds). `Skipped` is how many records
with a number after `After` the ring overwrote before this read (plus
any overwritten while it ran): the ring keeps the number of the last
record it overwrote (`L`), and `Skipped` is 0 when `After` is at or
after `L`, else the smaller of `L - After` (less one when the numbers
wrapped past 0, which no record has) and `Overwritten`, plus one for
each record overwritten while the read ran, saturating. That is exact
unless a fold took a number among them (a fold leaves a number with no
record), and never too small. The registry's `Lost` (section 5) is
exact. `Overwritten` (saturating) and `Written` are the ring's totals
since the copy started.

`Events` may be NULL with `MaxEvents` 0 (a poll of `Newest`). Any IRQL;
`Events` and `History` must be non-paged memory when it is called above
`APC_LEVEL` (they are written at the caller's IRQL, never at
`HIGH_LEVEL`). At `PASSIVE_LEVEL` it is also a calm point (section 5)
that never waits. Returns `OK`, `INVALID_PARAMETER` (a NULL or short
`History`, `Events` NULL with `MaxEvents` not 0), `UNSUPPORTED`
(`MSI4NT_NO_HISTORY`). It works before `MsgIrqInitialize` (an empty
ring) and in every build.

## 5. The history in the registry

**Where.** One `REG_BINARY` value `History` in the copy's key of record
07, `\Registry\Machine\HARDWARE\msi4nt-state\<copy>`, beside its
functions' keys: volatile, created by the library, never deleted or read
back. Written whole by one `ZwSetValueKey`, so a reader sees one
complete copy.

**What.** A 56-byte header, then the newest `Count` records, oldest
first. The first 48 bytes come first; `LoadTime` follows:

| Offset | Field | Meaning |
|---|---|---|
| 0 | `Size` | bytes the whole value needs (never a bound for a reader's copy, section 6) |
| 4 | `Version` | 1; only appended to; a reader refuses a higher version whose meaning changed (none planned) |
| 8 | `HeaderSize` | 56 in version 1; the records start here |
| 12 | `RecordSize` | 32 in version 1; a reader reads the fields it knows of each record and steps by this |
| 16 | `Capacity` | the ring's records |
| 20 | `Count` | records in this value |
| 24 | `Newest` | the newest event's `Sequence` |
| 28 | `Lost` | records the ring overwrote before any value written had them, since the copy started (saturating) |
| 32 | `Dropped` | notes the writer dropped (always 0 in msi4nt, section 2) |
| 36 | `TimeUnit` | section 3 |
| 40 | `NowLow`, 44 `NowHigh` | the time when this value was staged |
| 48 | `LoadTimeLow`, 52 `LoadTimeHigh` | record 07's `LoadTime` of the copy (0 when not known) |

**Exact loss.** Each slot carries a mark: *new* (no value written has
had the record; set when a record is written there), *staged* (in the
value being written) or *done*. A *new* record overwritten is counted in
`Lost` (saturating) at that moment; a *staged* one overwritten is
counted as pending. Staging copies the held records, marks the *new*
ones *staged* and clears the pending count; the header says `Lost` as it
stands. When the write's outcome is known: written, the *staged* records
are *done*, the pending ones were in the value and are not lost, and the
change count is taken from the staging; not written, the *staged*
records are *new* again and the pending ones are added to `Lost`.
Nothing is counted twice, nothing in a written value is counted, and
there is no limit on how long writes may fail. Records noted while a
value is being written are *new*, and stay due. A fold rewrites a
record without changing its mark: a record already in a written value is
not "lost" for a newer repeat count. One staging is in flight at a time
(`PubLock`).

**When: the calm points.** The registry can be written only at
`PASSIVE_LEVEL`, so events noted at DIRQL reach it at the copy's next
calm point:

- `MsgIrqInitialize` (its INIT event; this creates the copy's key, so a
  copy that never connects is visible too);
- `MsgIrqUninitialize`, when the copy is initialised and the call is
  made at `PASSIVE_LEVEL` (its UNINIT or its REFUSED): a successful
  one is the copy's last, after which nothing more is published until a
  new start; a refused one leaves publishing as it was;
- the five calls of record 07 (connect, disconnect, re-arm, claim,
  release), each after its own snapshot write, still under `PubLock`.
  Re-arm is the library's power transition: a client re-arms at its
  return to D0 (record 01); a client that disconnects at D3 makes that a
  calm point too;
- the two queries, `MsgIrqQuery` and `MsgIrqIsaQuery` (the state
  queries), `MsgIrqReadHistory` at `PASSIVE_LEVEL`, and any call refused
  at `PASSIVE_LEVEL` before it named a function (after its REFUSED is
  noted; a call that already holds `PubLock` copies out at its own end
  instead). These **never
  wait** for `PubLock`: they take it only when it is free (a zero
  timeout), after `MsgIrqpG.Lock` is released. A query may be called
  from a client's configuration routine while a call of the same copy
  holds `PubLock`, and waiting there would deadlock; and `PubLock` is
  never taken while `MsgIrqpG.Lock` is held.

At each, the ring is staged at `HIGH_LEVEL` under its flag when it
changed since the last value written (its change count, which notes and
folds both move), then the value is written at `PASSIVE_LEVEL` with no
spin lock held, and the staging committed as above. If events arrived
during the write, a second round follows at once (at most two per calm
point). Publication is best effort: an event noted after a calm point's
last staging, or while another call held `PubLock` when a query tried
it, waits for the next calm point. Its result never changes the call's;
a failure notes PUBFAIL, which reaches the registry with the next write
that succeeds. A build or system that does not publish (record 07
section 8: `MSI4NT_NO_PUBLISH`, a hosted build without
the registry routines, 98/ME) keeps the ring and the read, and writes no
`History`.

**What can arrive late or be lost.**

- An event noted at DIRQL (BRAKE, STRAY, SWALLOWED) is in the registry
  only after the copy's next calm point. A driver that connects and then
  makes no further call shows them only in memory (the client's read, a
  debugger) until its next re-arm, query, disconnect or release.
- More than `MSI4NT_HISTORY_EVENTS` events between two written values:
  the oldest are overwritten; the registry's `Lost` counts them.
- A write that fails: the previous `History` value stays; PUBFAIL is
  noted.
- A hang, a bugcheck, a shutdown: the key is volatile, so nothing
  survives the next start, and a record noted during shutdown is never
  seen by a monitor; events after the last calm point were never in the
  registry. The ring is in the image's memory, which a kernel debugger
  or a crash dump can read (`MsgIrqpG`).
- An image unloaded without the library's teardown, or reloaded at the
  same address: as record 07 section 9 says for snapshots. A reload's
  INIT writes a new `History` under the same `<copy>` key (its sequence
  starts at 1 again) while function keys the new load has not touched
  still hold the old load's snapshots; the `LoadTime` in both tells them
  apart (section 6).

**No work item, no DPC.** A deferred copy at DIRQL would need a DPC
(the only deferral DIRQL can queue) and then a work item (the registry
needs `PASSIVE_LEVEL`). The library's thread of its own (record 01,
section 11) is not the answer either: it runs the image's code and is
stopped only by `MsgIrqUninitialize` (record 01, section 10), which the
client must call before its image goes, whereas a DPC or work item
queued shortly before the client's `DriverUnload` can run after the
image is unmapped and bugcheck. `IoQueueWorkItem` holds a device object
to stop that, but the library has none of its own (a claim's owner
object is deleted at release), `ExQueueWorkItem` holds nothing, and
waiting for queued DPCs (`KeFlushQueuedDpcs`) exists only from XP. So
the library defers nothing. A client that wants the registry current
sooner calls `MsgIrqReadHistory` (or a query) from its own passive
code, its timer's work item or its own report; that is its choice and
its unload's business.

## 6. Old and new, and the reader

- **An older reader** (MSI4NT Monitor of record 07) enumerates the copy
  keys' subkeys and ignores their values: it does not see `History`, and
  a copy key with no function keys shows nothing.
- **A newer reader and an older library**: no `History` value. The
  reader says "no history (the driver's msi4nt is older, or is built
  without it)".
- **A newer reader and a later history**: reads `HeaderSize` and
  `RecordSize` and steps by them; shows a kind it does not know as
  "event N" with its four arguments in hexadecimal; refuses a value
  whose `Version` it does not know as having another meaning (none
  planned), or whose `HeaderSize` (at least 48), `RecordSize` (at least
  32) and `Count` do not fit in the bytes it received, with a line saying
  so and nothing else from it. `Size` never bounds a reader's copy: it is
  the bytes the whole value needs (for msi4nt's registry value, its
  length), and a
  reader bounds what it copies by the bytes it received, checked without
  a sum or product that could wrap. A 48-byte header (one without
  `LoadTime`) has no load identity.
- **Matching a snapshot.** The reader lists a function's events with its
  snapshot only when the history's `LoadTime` equals the snapshot's
  (both not 0). Otherwise it lists the copy's last events on their own,
  saying that they belong to another load than that snapshot (or that
  the load is not known). A copy with a history and no snapshot (one that
  has only started) is shown on its own too, and the reader says that
  this is normal. A reader that shows a bounded number of copies says how
  many histories it left out, and a "Copy all" that runs out of room says
  how many lines it left out.
- **A fold** changes a record already in the registry; the reader shows
  the repeat count it finds.
- The reader shows the copy's events in sequence order, the time as
  seconds before the value was written (its `Now`; not the age at the read),
  when `TimeUnit` is known, the
  function as `bus:dev.func`, and `Lost` when it is not 0; "Copy all"
  includes the whole history of each copy. MSI4NT Monitor reads and words each kind
  (`src/samples/demo/common/msilog.h`).

## 7. Platforms and builds

- 2000, XP, 2003 x86 and XP / 2003 x64: everything above.
- Vista and later (native forwarding): the ring and the registry as
  above; CONNECT has `Type` 0, `Source` 4 and no checks.
- 98 / ME (a hosted image): the ring and the read; nothing published;
  every connect is a REFUSED.
- Legacy (NT 3.1 to 4.0): the ring and the read; no event time stamps;
  publication enabled unless `MSI4NT_NO_PUBLISH` (owner, 2026-11-27).
  Class 4 under an eligible WDM layer publishes too. This replaces the
  earlier legacy exclusion; guest publication readings remain owed.
- Imports: the default x86 build adds `ntoskrnl.exe!KeQueryInterruptTime`
  (integration.md, "Imports"; `test/build/imports-default.txt`); amd64,
  hosted and legacy builds add none for the history (the legacy
  build's publication adds `KeQuerySystemTime`, `ZwCreateKey` and
  `ZwSetValueKey`, record 07, section 8). No 64-bit arithmetic: the import
  check of every configuration is the proof.
- `test/build` gains a configuration with `MSI4NT_NO_HISTORY`.

## 8. Tests

- **Host (Part A).** The ring as pure functions over a ring structure
  and a time the test gives: notes up to and past the size (wrap), the
  sequence crossing 0xFFFFFFFF (the newest records kept in order, 0
  skipped), `Overwritten` and `LastOverwritten`, `Skipped` for `After`
  before, inside and past the ring; folding (identical re-arms with
  changing counts fold, refusals fold only when all arguments match, the
  repeat count saturates, a fold takes a new number and moves the change
  count, a record no longer the newest is not folded into); staging and
  commit (`Lost` exact over a run of writes, two failed writes in a row
  counting nothing twice, events during a write staying due); the
  header's layout; `MsgIrqpBrakeCount` reporting the tripping entry
  exactly once; the structure sizes and offsets (`MSGIRQ_EVENT` 32,
  `MSGIRQ_HISTORY` 32, the header 56).
- **The reader's parser** (`msilog.h`, host test): a version 1 value; a
  value with a larger `HeaderSize` and `RecordSize` (fields appended); a
  48-byte header; a higher `Version`; a `Count` that does not fit; a
  short value.
- **Part B (in a guest, the test driver `msgtest`).** The history as the
  client reads it and as the registry shows it after: claim, connect,
  deliveries, a refused claim, a brake trip, disconnect, unload and
  reload, a restart; on 2000 SP4 and XP SP3 with ACPI APIC HALs and on XP
  x64.

## 9. Documents to change on adoption

`docs/using/api.md` (the function, the structures, the kinds),
`integration.md` (cost, `MSI4NT_NO_HISTORY`, `MSI4NT_HISTORY_EVENTS`,
the import), record 07 (the `History` value beside the snapshots, the
calm points beyond the five calls, HAL reasons 5 and 6),
`implementation-invariants.md` and AGENTS.md (the registry rule names the
history), record 03 (the optional `KeQueryInterruptTime` of a hosted
build), `docs/using/msi4nt-monitor.md` (the history page), the design
index.

## 10. What stays fixed

The record (section 3); the
published header's first 48 bytes (section 5; msi4nt appends `LoadTime`
at 48, which `HeaderSize` announces); `TimeUnit` (0 none, 0xFFFFFFFF
cycles, else nanoseconds per unit); `Kind` bits 0-7 the kind and bit 15
the copy's own event; kinds 1-63 one table (1 INIT, 2 CONNECT, 3
DISCONNECT, 4 REARM, 9 REFUSED, 11 BRAKE, 12 STRAY, 13 SWALLOWED, 15
CLIENT with the shapes above; BRAKE one record per trip, with
`Location` the function whose entry tripped it; CLIENT, where written,
comes before the CONNECT or REFUSED it belongs to, so a repeated
refusal folds only when the CLIENT before it is the same too; 5-8, 10,
14, 16 msi4nt's), 64-127 reserved, 128-191 msi4nt's, 192-255 reserved; the
REFUSED calls 1-11 and detail kinds 0-8; folding of REARM and REFUSED as
section 2 says; a fold takes a new sequence number.

**Added 2026-11-17** (record 01, section 11). INIT's HAL judgement may
be 7, the library's thread not created, which is no judgement of the
HAL; that INIT is followed by a REFUSED event of the copy for the call
`MsgIrqInitialize` with status 15 (`MSGIRQ_STATUS_NO_THREAD`) and the
creation's `NTSTATUS` as its detail (kind 1). The build bits gain bit 4,
`MSI4NT_CALLER_AFFINITY`. No record's shape changes.

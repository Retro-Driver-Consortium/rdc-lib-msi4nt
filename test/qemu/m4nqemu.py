# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
"""m4nqemu.py - boots one guest image headless in QEMU, has it run msginfo and
msgping unattended, and compares what they wrote with the image's
expected-output file.

  m4nqemu.py list                      the images of images.ini
  m4nqemu.py prep <image>              make the prepared image from its base
  m4nqemu.py run <image> <cpus>        one unattended run, on a throwaway overlay
  m4nqemu.py expect <image> <cpus>     write the expected file from that run's
                                       result (work/<image>-<cpus>/result.txt)

Options (after the verb's arguments): --port N (the QMP port on 127.0.0.1),
--inplace (run on the prepared image itself, not on an overlay, and compare
nothing; prep uses it for its second boot), --nocompare (run on an overlay
and compare nothing: the run an expected file is made from), --timeout S,
--refusal (expect: for an image whose INTx fallback is not compared).

No image, emulator or path is in the tree. A local file, named by the
environment variable M4N_LOCAL, says where they are:

  [local]
  qemu    = <qemu-system-x86_64 executable>
  bios    = <directory for -L>            (optional)
  dllpath = <directory added to PATH>     (optional)
  images  = <directory of the prepared images, <image>.qcow2>
  work    = <directory for overlays, logs and results>
  out     = <the build output, default <tree>/out>
  port    = <QMP port, default 48871>
  [bases]
  <base>  = <the installed base image, qcow2, never written to>

One run is one invocation of the guest's batch. The host gives each launch
a token; the batch takes a lock named by it, so a second invocation in the
same launch does nothing but say so ("M4N again"), and it frames its output
with "M4N start <token> <id>" and "M4N done <token> <id>". The run counts
only if exactly one start and one done of this launch's token are there,
with the same id, in that order, each of exactly those four fields, and
nothing at all after the done marker: no output, no "M4N again", no
"M4N from". A reset of the machine that the emulator reports at any time
of the launch, up to the last reading of the output, is final: the launch
ends with exit code 2 whatever the output holds or comes to hold.

The comparison is by command block. A block is a "== <command>" line, the
command's output, and "rc=<exit code>". The expected file must hold the
same blocks in the same order, and each block the same lines in the same
order: every line of the output must match its line of the expected file,
where "*" in an expected line stands for any text (the fields that vary:
the latencies and the clock rate, and for some images the interrupt
Windows gives the device) and "{n}" for a decimal number. A line too many,
a line too few, an unexpected error message, another verdict or another
exit code is a difference. An expected block may give a run of lines in
alternative forms, between the lines "{{" and "}}" with "||" between the
forms: the output must then be one of the forms as a whole. Only the
refusal files (expect --refusal) have them, for the INTx fallback of an
image whose fallback receives at one start and not at another: a MATCH of
such a file is a check of the refusal and never a pass of the fallback.
A run of lines between "{{?" and "}}" may be there or not, whole: only the
NT 4.0 load probe's files have one (m4nprobe.py), for a record of the
system's log that the system writes at some starts and not at others.

An image may name more in images.ini (the keys are listed there): how its
processors are offered (smp), a list of commands its batch runs in place of
the usual ones (cmds), more files for the guest (stage), more emulator
arguments of its own at a run (args: msgsoak's second test device), how long
a guest suspended by a standby is left before the script wakes it with
system_wakeup (s3wake; each wake is noted in pids.txt), and a debug console
(console) whose lines the emulator keeps in debug.log. Of that log the test
driver's verdict lines ("MT: <check> PASS|FAIL") are added to the run's
output as one more block, made here and compared like the others; its "rc="
is the number of lines that say FAIL. When "console_required" names checks,
each must pass once and no debug-console check may fail, even with
--nocompare. An image with "wakes = n" may power
itself off in the middle of its run up to n times (a hibernation: the
emulator's process ends when the guest has written its memory to the disk):
the script then starts the same disk again, with the same token, and the
run goes on where the guest takes it up; what the guest wrote before is
kept and the output is read as one (an image that writes to the result
disk keeps that disk, with what is on it). A reset is still the launch's final
failure, and so is a power-off the image has no wake left for. A system
with no ACPI cannot power the machine off: after its hibernation it shows
"It is now safe to turn off your computer" with every processor turning at
one instruction with interrupts disabled, and the emulator's process stays.
An image with "halted = <seconds>" and a wake left takes that state, read
from the processors' registers while the batch is open and held for that
many seconds, as the power-off (noted in pids.txt).

An image with "edu = port" (q35 only) has the edu device behind a PCI
Express root port with a hot-plug slot, in place of the device on the root
bus. With "unplug = <command>" as well, the script asks the emulator once
for device_del of that device when the guest's output first holds the line
"== <command>" (the batch has begun that command), and adds one block of
its own after the guest's: the emulator's answer, and whether it reported
the device deleted by the end of the run ("rc=" 0 when it was asked and
accepted, else 1).

An image with "apictrace = yes" (and a debug console) has the test driver's
EOI leg in its run (design record 01, section 2). The script switches three
of the emulator's trace events of the local APIC on (trace-event-set-state:
apic_deliver_irq, apic_local_deliver, apic_register_write) when the debug
console's log first holds the leg's line "MT: eoi leg: begin" and off again
at "MT: eoi leg: end"; the emulator writes them to trace.log (-D). After
the run it adds one block of its own: of the deliveries of the message's
vector in that trace, how many there are; and of the intervals between
one such delivery and the next in which, and in the one before which, the
trace has no other interrupt (no other delivery, no local one, no write of
the interrupt command register), how many EOI writes each holds. Only the
leg's own messages are counted, the first as many deliveries of the vector
as it sent: the switch off follows the second mark by the host's polling,
and on a loaded host it has come after the leg's next messages (its hundred
after the mark) had reached the trace; a delivery of the vector during the
leg beyond its messages would have entered the driver's routine twice, which
the driver's own verdict on its routine entries catches. The deliveries
after the counted ones are named in apictrace.txt. The block
says "1" only when every such interval holds exactly one, and its "rc=" is
0 only then, with every delivery there and at least half the intervals of
that kind; the counts themselves are in apictrace.txt beside the trace.
The image is run with one processor, so that every EOI write in the trace
is that processor's.

Exit code: 0 the output matched the expected file; 1 it did not; 2 anything
else: the run did not start or did not end, its framing was not one clean
run, the expected file is missing, unreadable or holds nothing to compare,
or any other failure of the rig. The guest this script started is ended on
every path: from the moment its process exists, an error or an interruption
anywhere, the script's own first writes and the connection to the emulator
included, ends that process before the script goes on. A launch's capture
is written whatever ends the launch, one that ends while the emulator is
still being started included (the process that could not be started, the
control port that did not answer): that capture holds the reason and the
emulator's own output. The screens saved during a launch carry the
launch's token in their names. How an image is made, and what a run
does, is in docs/contributing/build-and-test.md, "The unattended runs
(test/qemu)".
"""
import configparser
import json
import os
import random
import re
import shlex
import shutil
import socket
import struct
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
TREE = os.path.dirname(os.path.dirname(HERE))

# The keys of a US QWERTY keyboard and what a US Dvorak layout makes of them,
# position for position; a guest whose layout is Dvorak is typed to by position.
QWERTY = "-=qwertyuiop[]asdfghjkl;'zxcvbnm,./"
DVORAK = "[]',.pyfgcrl/=aoeuidhtns-;qjkxbmwvz"
QCODE = {'-': 'minus', '=': 'equal', '[': 'bracket_left', ']': 'bracket_right',
         ';': 'semicolon', "'": 'apostrophe', ',': 'comma', '.': 'dot',
         '/': 'slash', '\\': 'backslash', ' ': 'spc'}
SHIFT = {':': ';', '_': '-', '"': "'", '?': '/', '+': '='}



class Fail(Exception):
    """An operational failure: the run's exit code is 2."""


def die(msg):
    raise Fail(msg)


def config():
    img = configparser.ConfigParser(interpolation=None)
    img.read(os.path.join(HERE, 'images.ini'))
    path = os.environ.get('M4N_LOCAL')
    if not path or not os.path.isfile(path):
        die('set M4N_LOCAL to the local file (see the top of this script)')
    loc = configparser.ConfigParser(interpolation=None)
    loc.read(path)
    return img, loc


class Qmp:
    def __init__(self, port):
        last = None
        for _ in range(60):
            try:
                self.s = socket.create_connection(('127.0.0.1', port), timeout=30)
                break
            except OSError as e:
                last = e
                time.sleep(0.5)
        else:
            raise last
        self.f = self.s.makefile('rwb')
        self.events = []    # the names of the events the emulator reported
        self.deleted = []   # the devices of its DEVICE_DELETED events
        self.f.readline()
        self.cmd('qmp_capabilities')

    def cmd(self, name, args=None):
        o = {'execute': name}
        if args is not None:
            o['arguments'] = args
        self.f.write((json.dumps(o) + '\r\n').encode())
        self.f.flush()
        while True:
            line = self.f.readline()
            if not line:
                return None
            r = json.loads(line)
            if 'event' in r:
                self.events.append(r['event'])
                if r['event'] == 'DEVICE_DELETED':
                    self.deleted.append(r.get('data', {}).get('device'))
                continue
            return r

    def keys(self, *codes):
        self.cmd('send-key', {'keys': [{'type': 'qcode', 'data': c} for c in codes]})
        time.sleep(0.25)

    def char(self, c, layout):
        shift = False
        if c in SHIFT:
            c, shift = SHIFT[c], True
        if layout == 'dvorak' and c in DVORAK:
            c = QWERTY[DVORAK.index(c)]
        code = QCODE.get(c, c)
        if shift:
            self.keys('shift', code)
        else:
            self.keys(code)

    def text(self, s, layout):
        for c in s:
            self.char(c, layout)


def port_free(port):
    s = socket.socket()
    try:
        s.bind(('127.0.0.1', port))
    except OSError:
        return False
    finally:
        s.close()
    return True


def read(path):
    try:
        with open(path, 'rb') as f:
            return f.read().decode('latin-1').replace('\r', '')
    except OSError:
        return ''


def fat_make(path):
    """A 16 MB disk image with one FAT16 partition that holds the empty file
    M4NDISK.TAG: the disk a guest without a serial port writes its output to."""
    total, start, spc, rsv, nfat, spf, nroot = 32768, 63, 4, 1, 2, 32, 512
    size = total - start
    mbr = bytearray(512)
    mbr[446:462] = struct.pack('<BBBBBBBBII', 0, 1, 1, 0, 6, 15, 63, 31, start, size)
    mbr[510:512] = b'\x55\xaa'
    bs = bytearray(512)
    bs[0:3] = b'\xeb\x3c\x90'
    bs[3:11] = b'M4N     '
    struct.pack_into('<HBHBHHBHHHII', bs, 11, 512, spc, rsv, nfat, nroot, size, 0xf8,
                     spf, 63, 16, start, 0)
    struct.pack_into('<BBBI11s8s', bs, 36, 0x80, 0, 0x29, 0x4d344e31, b'M4NRESULT  ', b'FAT16   ')
    bs[510:512] = b'\x55\xaa'
    fat = bytearray(spf * 512)
    fat[0:4] = b'\xf8\xff\xff\xff'
    root = bytearray(nroot * 32)
    root[0:11] = b'M4NDISK TAG'
    root[11] = 0x20
    with open(path, 'wb') as f:
        f.write(mbr)
        f.write(bytes((start - 1) * 512))
        f.write(bs + fat + fat + root)
        f.write(bytes((total - start - rsv - nfat * spf - nroot // 16) * 512))


def fat_read(path, name):
    """The contents of a root-directory file of fat_make's image, '' when it is
    not there (or the guest is in the middle of writing it)."""
    try:
        with open(path, 'rb') as f:
            d = f.read()
        start = struct.unpack_from('<I', d, 454)[0] * 512
        bps, spc, rsv, nfat, nroot = struct.unpack_from('<HBHBH', d, start + 11)
        spf = struct.unpack_from('<H', d, start + 22)[0]
        fat = start + rsv * bps
        root = fat + nfat * spf * bps
        data = root + nroot * 32
        for i in range(nroot):
            e = d[root + i * 32:root + i * 32 + 32]
            if e[0:11] == name:
                clu, size = struct.unpack_from('<H', e, 26)[0], struct.unpack_from('<I', e, 28)[0]
                out = b''
                while 2 <= clu < 0xfff0 and len(out) < size:
                    out += d[data + (clu - 2) * spc * bps:data + (clu - 1) * spc * bps]
                    clu = struct.unpack_from('<H', d, fat + clu * 2)[0]
                return out[:size].decode('latin-1').replace('\r', '')
    except (OSError, struct.error, IndexError):
        pass
    return ''


def smp_arg(s, cpus):
    """The -smp argument of an image's start: the count alone, which this
    emulator lays out as the cores of one socket, or with "smp = sockets" a
    socket for each processor. The firmware's MP table, the only list of
    processors an MPS HAL has, names one processor entry per socket."""
    how = s.get('smp', 'cores')
    if how == 'sockets' and cpus > 1:
        return '%d,sockets=%d,cores=1,threads=1' % (cpus, cpus)
    if how not in ('cores', 'sockets'):
        die('smp = %s: "cores" (the default) or "sockets"' % how)
    return str(cpus)


def console_port(s):
    """The I/O port of the image's debug console, None when it has none."""
    c = s.get('console')
    if c is None:
        return None
    if not re.fullmatch(r'[0-9a-fA-F]{1,4}', c) or not (0x80 <= int(c, 16) < 0x100
                                                        or 0x400 <= int(c, 16) < 0x500):
        die('console = %s: a port in hexadecimal, 80 to FF or 400 to 4FF' % c)
    return int(c, 16)


# "edu = port": the edu device behind a PCI Express root port whose slot is
# hot-plug capable (QEMU's pcie-root-port, which has one by default), in the
# place the device has on the root bus otherwise. The device's id is the one
# device_del names.
EDU_ID = 'm4nedu'
EDU_PORT = ['-device', 'pcie-root-port,id=m4nport,bus=pcie.0,addr=0x5,chassis=1,slot=1',
            '-device', 'edu,id=%s,bus=m4nport,addr=0x0' % EDU_ID]


def edu_place(s, machine):
    """The edu device's arguments for an image's run on a q35 machine."""
    edu = s.get('edu', 'bus')
    if edu == 'port':
        return list(EDU_PORT)
    if edu != 'bus':
        die('edu = %s: "bus" (the default) or "port"' % edu)
    return ['-device', 'edu,bus=pcie.0,addr=0x5']


def unplug_block(cmd, answer, deleted):
    """The host's block of an image with "unplug": what the emulator said
    to device_del of the edu device, and whether it reported it deleted."""
    return ['== (host) device_del of the edu device, asked when the batch began "%s"' % cmd,
            'qmp: device_del %s' % answer,
            'qmp: DEVICE_DELETED %s' % ('reported' if deleted else 'not reported'),
            'rc=%d' % (0 if answer == 'accepted' else 1)]


APIC_EVENTS = ('apic_deliver_irq', 'apic_local_deliver', 'apic_register_write')
EOI_MARK = re.compile(r'MT: eoi leg: begin vector ([0-9a-fA-F]{2}) messages (\d+)')


def apic_events(trace, vector):
    """The trace's events in their order, as letters: V a delivery of the
    message's vector, O another interrupt (another delivery, a local one,
    a write of the interrupt command register), E an EOI write."""
    ev = []
    for l in trace.split('\n'):
        d = re.search(r'apic_deliver_irq\b.*\bvector[ =:]+(0x[0-9a-fA-F]+|\d+)', l)
        if d:
            ev.append('V' if int(d.group(1), 0) == vector else 'O')
            continue
        if 'apic_local_deliver' in l:
            ev.append('O')
            continue
        w = re.search(r'apic_register_write\b.*\bregister[ =:]+(0x[0-9a-fA-F]+|\d+)', l)
        if w:
            reg = int(w.group(1), 0)
            if reg == 0x0b:
                ev.append('E')
            elif reg == 0x30:
                ev.append('O')
    return ev


def apic_count(ev):
    """(deliveries of the vector, intervals between two of them, those with
    no other interrupt in them or in the one before, and of those how many
    hold each number of EOI writes, as a dictionary)."""
    at = [i for i, e in enumerate(ev) if e == 'V']
    quiet = 0
    eois = {}
    prev = 1
    for a, b in zip(at, at[1:]):
        seg = ev[a + 1:b]
        other = seg.count('O')
        if other == 0 and prev == 0:
            quiet += 1
            n = seg.count('E')
            eois[n] = eois.get(n, 0) + 1
        prev = other
    return len(at), max(len(at) - 1, 0), quiet, eois


def apic_block(trace, dbg):
    """The host's block of an image with "apictrace", and the counts behind
    it as a text for apictrace.txt."""
    out = ["== (host) the emulator's trace of the local APIC between the EOI leg's marks"]
    mark = EOI_MARK.search(dbg)
    if not mark:
        return out + ["no mark of the EOI leg in the debug console's log", 'rc=1'], 'no mark\n'
    vector, want = int(mark.group(1), 16), int(mark.group(2))
    ev = apic_events(trace, vector)
    at = [i for i, e in enumerate(ev) if e == 'V']
    later = max(len(at) - want, 0)
    if later:
        ev = ev[:at[want]]                      # the leg's messages only, as the docstring at the top says
    got, intervals, quiet, eois = apic_count(ev)
    detail = ('vector %02xh: %d deliveries (%d messages sent), %d intervals, %d with no other interrupt in them '
              'or in the one before; EOI writes in those: %s%s\n'
              % (vector, got, want, intervals, quiet,
                 ', '.join('%d in %d' % (n, c) for n, c in sorted(eois.items())) or 'none',
                 '; %d more deliveries of the vector after the leg\'s last message, before the trace was switched off, '
                 'not counted' % later if later else ''))
    enough = quiet * 2 >= intervals and intervals > 0
    one = list(eois) == [1]
    out.append("deliveries of the message's vector: " + ('every message' if got == want else '%d of %d' % (got, want)))
    out.append('intervals between two of them with no other interrupt in them or in the one before: '
               + ('at least half' if enough else '%d of %d' % (quiet, intervals)))
    out.append('EOI writes in each of those intervals: '
               + ('1' if one else ', '.join('%d in %d' % (n, c) for n, c in sorted(eois.items())) or 'none'))
    return out + ['rc=%d' % (0 if got == want and enough and one else 1)], detail


VERDICT = re.compile(r'(MT: \S.*? (?:PASS|FAIL))(?: [0-9a-fA-F]{8})?')


def console_block(text, port):
    """The block made from a debug console's log: the test driver's verdict
    lines in their order, without the detail word that follows a verdict,
    and as "rc=" the number of them that say FAIL. Every other line of the
    log (the library's trace among them) stays in the log, uncompared."""
    out = ["== (host) debug console %Xh: the test driver's verdict lines" % port]
    fails = 0
    for l in text.split('\n'):
        v = VERDICT.fullmatch(l.strip())
        if v:
            out.append(v.group(1))
            fails += v.group(1).endswith('FAIL')
    return out + ['rc=%d' % fails]


class Guest:
    """One QEMU process: started here, stopped here, by its own handle."""

    def __init__(self, img, loc, image, cpus, disk, xfer, wdir, port, prep, token, before=''):
        s = img[image]
        b = img['base ' + s['base']]
        m = b if prep else s
        machine = m.get('machine', b.get('machine', 'q35'))
        acpi = m.get('acpi', b.get('acpi', 'on'))
        self.layout = b.get('keys', 'qwerty')
        self.out = s.get('out', 'COM1') if not prep else b.get('prepout', 'COM1')
        self.wdir = wdir
        self.serial = os.path.join(wdir, 'serial.log')
        self.par = os.path.join(wdir, 'parallel.log')
        self.rdisk = os.path.join(wdir, 'result.img')
        self.dbg = os.path.join(wdir, 'debug.log')
        self.token = token      # the launch's: in the names of what it leaves
        self.before = before    # what the guest wrote before it powered itself off
        self.stopped = False
        self.reset = False      # set once, never cleared: restarted()
        self.q = None
        self.unplugged = None   # the answer to device_del (image key unplug)
        # the emulator's trace of the local APIC (image key apictrace):
        # 0 not yet switched on, 1 on, 2 off again
        self.trace = None
        self.tracing = 0
        if not prep and s.get('apictrace', 'no') != 'no':
            if s['apictrace'] != 'yes':
                die('apictrace = %s: "yes", or no such key' % s['apictrace'])
            if console_port(s) is None:
                die('apictrace: the image needs a debug console (console), whose log has the marks')
            self.trace = os.path.join(wdir, 'trace.log')
            if not before and os.path.exists(self.trace):
                os.remove(self.trace)
        # the debug console's log is one file for the launch: a guest that
        # is started again after its power-off writes on at its end
        for p in (self.serial, self.par) + (() if before else (self.dbg,)):
            if os.path.exists(p):
                os.remove(p)
        qemu = loc['local']['qemu']
        a = [qemu, '-name', 'm4n-%s-%d' % (image, cpus),
             '-machine', machine + ('' if acpi == 'on' else ',acpi=off'),
             '-accel', m.get('accel', 'tcg,thread=multi' if cpus > 1 else 'tcg'),
             '-cpu', m.get('cpu', b.get('cpu', 'pentium3')), '-smp', smp_arg(s, cpus),
             '-m', b.get('mem', '512'), '-vga', m.get('vga', b.get('vga', 'std')),
             '-qmp', 'tcp:127.0.0.1:%d,server=on,wait=off' % port,
             '-rtc', 'base=localtime', '-nic', 'none', '-display', 'none']
        if s.get('ports', '') == 'none' and (not prep or self.out.lower() == 'disk'):
            a += ['-serial', 'none', '-parallel', 'none']
        else:
            a += ['-serial', 'file:' + self.serial, '-parallel', 'file:' + self.par]
        if loc['local'].get('bios'):
            a += ['-L', loc['local']['bios']]
        if machine.startswith('q35') or machine.startswith('pc-q35'):
            a += ['-drive', 'if=none,id=hd0,format=qcow2,file=' + disk,
                  '-device', 'piix3-ide,id=pide,bus=pcie.0,addr=0x1e',
                  '-device', 'ide-hd,drive=hd0,bus=pide.0,unit=0,bootindex=0,'
                             'lcyls=1024,lheads=255,lsecs=63',
                  '-drive', 'if=none,id=xf0,format=raw,snapshot=on,file=fat:16:' + xfer,
                  '-device', 'ide-hd,drive=xf0,bus=pide.1', '-boot', 'strict=on']
            a += edu_place({} if prep else s, machine)
        else:
            if not prep and s.get('edu', 'bus') != 'bus':
                die('edu = %s: on a q35 machine only' % s['edu'])
            a += ['-drive', 'if=ide,index=0,format=qcow2,file=' + disk,
                  '-drive', 'if=ide,index=1,format=raw,snapshot=on,file=fat:16:' + xfer,
                  '-device', 'edu,addr=0x5']
        if self.out.lower() == 'disk':
            # a guest started again after its power-off keeps its result
            # disk: what it wrote before is on it, and it writes on
            if not before:
                fat_make(self.rdisk)
            if '-boot' in a:
                a += ['-drive', 'if=none,id=rd0,format=raw,file=' + self.rdisk,
                      '-device', 'ide-hd,drive=rd0,bus=pide.0,unit=1']
            else:
                a += ['-drive', 'if=ide,index=3,format=raw,file=' + self.rdisk]
        if console_port(s) is not None and not prep:
            a += ['-chardev', 'file,id=dbg,path=' + self.dbg + (',append=on' if before else ''),
                  '-device', 'isa-debugcon,iobase=0x%x,chardev=dbg' % console_port(s)]
        if self.trace:
            a += ['-D', self.trace]
        a += shlex.split(b.get('args', ''))
        if not prep:
            # more of the image's own (a second test device, for the rows
            # with two drivers); never at a preparation, which is the base's
            a += shlex.split(s.get('args', ''))
        env = dict(os.environ)
        if loc['local'].get('dllpath'):
            env['PATH'] = loc['local']['dllpath'] + os.pathsep + env['PATH']
        with open(os.path.join(wdir, 'cmdline.txt'), 'w') as f:
            f.write(' '.join(a) + '\n')
        self.log = open(os.path.join(wdir, 'qemu.out'), 'wb')
        try:
            self.p = subprocess.Popen(a, stdout=self.log, stderr=subprocess.STDOUT,
                                      stdin=subprocess.DEVNULL, env=env, cwd=wdir)
        except BaseException as e:
            self.log.close()
            self.keep("the emulator's process could not be started: %s: %s" % (type(e).__name__, e))
            raise
        # From here the process exists and the caller has no object yet to
        # end it by: nothing below may leave it running, whatever fails and
        # whatever interrupts (BaseException: an interruption too).
        try:
            self.note('started pid %d qmp %d: %s, %d cpu(s)%s, launch %s' % (
                self.p.pid, port, image, cpus, ', prep' if prep else '', token))
            self.q = Qmp(port)
        except BaseException as e:
            self.stop('not started: %s' % type(e).__name__)
            self.keep('the emulator was started and ended again before the launch had it: %s: %s'
                      % (type(e).__name__, e))
            if isinstance(e, Exception):
                die('QEMU did not start (%s: %s): %s' % (
                    type(e).__name__, e, read(os.path.join(wdir, 'qemu.out'))[-400:]))
            raise

    def keep(self, why):
        """The capture of a launch that ends in here, where no caller has
        the object yet to keep it by: the reason, what the guest wrote (as
        a rule nothing) and the emulator's own output. Nothing in here may
        raise an error of its own."""
        try:
            keep_capture(self, self.wdir, self.token, None,
                         "(%s)\n(the emulator's own output:)\n%s"
                         % (why, read(os.path.join(self.wdir, 'qemu.out'))[-4000:]))
        except Exception:
            pass

    def note(self, text):
        line = time.strftime('%Y-%m-%dT%H:%M:%S ') + text + '\n'
        for d in (self.wdir, os.path.dirname(self.wdir)):
            with open(os.path.join(d, 'pids.txt'), 'a') as f:
                f.write(line)

    def text(self):
        if self.out.lower() == 'disk':
            return fat_read(self.rdisk, b'RESULT  TXT')
        return self.before + read(self.par if self.out.upper() == 'LPT1' else self.serial)

    def shot(self, kind='screen', n=None):
        """Saves the guest's screen, for whoever looks into a run afterwards:
        <kind>-<the launch's token>.png, or with a number after it, so that
        no later launch writes over it."""
        name = '%s-%s%s.png' % (kind, self.token, '' if n is None else '-%02d' % n)
        self.q.cmd('screendump', {'filename': os.path.join(self.wdir, name),
                                  'format': 'png'})
        return name

    def trace_step(self):
        """Switches the trace events on at the EOI leg's first mark in the
        debug console's log, and off at its second (image key apictrace)."""
        if not self.trace or self.tracing == 2:
            return
        text = read(self.dbg)
        if self.tracing == 0 and 'MT: eoi leg: begin' in text:
            for e in APIC_EVENTS:
                self.q.cmd('trace-event-set-state', {'name': e, 'enable': True})
            self.tracing = 1
            self.note('the trace of the local APIC switched on')
        if self.tracing == 1 and 'MT: eoi leg: end' in text:
            for e in APIC_EVENTS:
                self.q.cmd('trace-event-set-state', {'name': e, 'enable': False})
            self.tracing = 2
            self.note('the trace of the local APIC switched off')

    def unplug(self):
        """device_del of the edu device, once (image key unplug); the
        emulator's answer is kept for the run's host block."""
        if self.unplugged is not None:
            return
        try:
            r = self.q.cmd('device_del', {'id': EDU_ID})
        except (OSError, ValueError) as e:
            r = {'error': {'desc': 'the control connection failed: %s' % e}}
        if r is None:
            self.unplugged = 'not answered'
        elif 'error' in r:
            self.unplugged = 'refused: %s' % r['error'].get('desc', '?')
        else:
            self.unplugged = 'accepted'
        self.note('device_del %s: %s' % (EDU_ID, self.unplugged))

    def restarted(self):
        """True when the emulator has reported a reset of the machine since
        this object connected: the guest restarted itself. Once true it
        stays true for the launch, whatever is asked or arrives later."""
        if not self.reset:
            try:
                self.q.cmd('query-status')
            except (OSError, ValueError):
                pass    # the emulator is gone: what it reported until then counts
            self.reset = 'RESET' in self.q.events
            if self.unplugged is not None and EDU_ID in getattr(self.q, 'deleted', ()) and \
                    not getattr(self, 'deleted_noted', False):
                # when the emulator reported the unplug done, for whoever
                # reads the launch's notes beside the guest's output
                self.deleted_noted = True
                self.note('DEVICE_DELETED %s reported' % EDU_ID)
        return self.reset

    def stop(self, why, powerdown=False):
        """Ends the process this object started, and only that one. Safe to
        call twice, after any error, and before the control connection
        exists: nothing in here may raise, and the process is gone when it
        returns, an interruption of the polite way included."""
        if self.stopped:
            return
        self.stopped = True
        pid = self.p.pid
        try:
            if self.q is not None:
                if powerdown and self.p.poll() is None:
                    self.q.cmd('system_powerdown')
                    try:
                        self.p.wait(150)
                    except subprocess.TimeoutExpired:
                        pass
                if self.p.poll() is None:
                    self.q.cmd('quit')
                    self.p.wait(30)
        except Exception:
            pass
        finally:
            try:
                if self.p.poll() is None:
                    self.p.kill()
                self.p.wait(30)
            except Exception:
                pass
            try:
                self.log.close()
                self.note('stopped pid %d: %s' % (pid, why))
            except Exception:
                pass


def new_token():
    return '%08x' % random.getrandbits(32)


def keep_capture(g, wdir, token, text, more=''):
    """Writes a launch's capture, under the time and the launch's token.
    text is what the launch read last; None when an error ended the launch
    before that, and the output is then read here, and the file's name
    says so. more is written after it."""
    name = 'capture-%s-%s%s.txt' % (time.strftime('%Y%m%d-%H%M%S'), token,
                                    '' if text is not None else '-error')
    if text is None:
        try:
            text = g.text()
        except Exception as e:
            text = '(the output could not be read: %s)\n' % e
    with open(os.path.join(wdir, name), 'w') as f:
        f.write(text + more)
    return name


def stage(img, loc, image, wdir, prep, token='none'):
    s = img[image]
    x = os.path.join(wdir, 'xfer')
    if os.path.isdir(x):
        shutil.rmtree(x)
    os.makedirs(x)
    g = os.path.join(HERE, 'guest')
    for n in os.listdir(g):
        # the guest's command processor wants CR LF line ends
        with open(os.path.join(x, n), 'w', newline='\r\n') as f:
            f.write(read(os.path.join(g, n)))
    arch = img['base ' + s['base']].get('arch', 'x86')
    out = loc['local'].get('out', os.path.join(TREE, 'out'))
    # msgsmpl.inf installs the helper as well on x86
    for n in ('msginfo.exe', 'msginfod.sys', 'msgping.exe', 'msgsmpl.sys', 'msgsmpl.inf') + (
            ('msi4hlpr.sys',) if arch == 'x86' else ()):
        shutil.copy(os.path.join(out, 'samples', arch, n), x)
    shutil.copy(os.path.join(out, 'msgtest', arch, 'msginst.exe'), x)
    for item in s.get('stage', '').split():
        # out:<group>/<file> is <out>/<group>/<arch>/<file>, and
        # out:<group>/<dir>/<file> <out>/<group>/<dir>/<file> whatever the
        # architecture (the NT 4.0 images of configs/nt4); src:<path> a file
        # under src; "=<name>" gives the name the guest sees it under
        src, _, name = item.partition('=')
        kind, _, rel = src.partition(':')
        part = rel.split('/')
        if kind == 'out' and len(part) == 2 and all(part):
            path = os.path.join(out, part[0], arch, part[1])
        elif kind == 'out' and len(part) == 3 and all(part):
            path = os.path.join(out, *part)
        elif kind == 'src' and rel:
            path = os.path.join(TREE, 'src', *part)
        else:
            die('stage = ... %s: out:<group>/<file>, out:<group>/<dir>/<file> or src:<path>, '
                'with =<name> or without' % item)
        if not os.path.isfile(path):
            die('stage: no file ' + path)
        shutil.copy(path, os.path.join(x, name or part[-1]))
    if s.get('cmds') and not prep:
        # the commands the batch runs in place of its usual ones, one a line
        c = os.path.join(g, s['cmds'])
        cmds = [l for l in read(c).split('\n') if l.strip() and not l.startswith('#')]
        if not cmds:
            die('cmds: no command in ' + c)
        with open(os.path.join(x, 'M4NCMDS.TXT'), 'w', newline='\r\n') as f:
            f.write(''.join(l + '\n' for l in cmds))
    with open(os.path.join(x, 'M4NOUT.BAT'), 'w', newline='\r\n') as f:
        o = s.get('out', 'COM1') if not prep else img['base ' + s['base']].get('prepout', 'COM1')
        f.write('set TOKEN=%s\n' % token)
        if o.lower() == 'disk':
            f.write('set O=\nfor %%d in (D E F G H) do if exist %%d:\\M4NDISK.TAG '
                    'set O=%%d:\\RESULT.TXT\n')
        else:
            f.write('set O=%s\n' % o)
    if prep:
        with open(os.path.join(x, 'P.BAT'), 'w', newline='\r\n') as f:
            if img['base ' + s['base']].get('logon'):
                # a base that stops at its logon box: from the next start on
                # the system logs on by itself, and every logon sets that
                # again from the copy on C:\ (guest/M4NLOGON.REG)
                f.write('@copy /y %~dp0M4NLOGON.REG C:\\M4NLOGON.REG > nul\n'
                        '@regedit /s C:\\M4NLOGON.REG\n')
            f.write('@call %%~dp0M4NPREP.BAT %s %s %s %s\n' % (
                s.get('hal', '-'), s.get('halsrc', s.get('hal', '-')),
                s.get('kernel', '-'), s.get('kernelsrc', s.get('kernel', '-'))))
    return x


def qemu_img(loc):
    q = loc['local'].get('qemu_img')
    if q:
        return q
    d, n = os.path.split(loc['local']['qemu'])
    return os.path.join(d, 'qemu-img' + os.path.splitext(n)[1])


def overlay(loc, base, disk):
    env = dict(os.environ)
    if loc['local'].get('dllpath'):
        env['PATH'] = loc['local']['dllpath'] + os.pathsep + env['PATH']
    r = subprocess.run([qemu_img(loc), 'create', '-q', '-f', 'qcow2', '-b', base,
                        '-F', 'qcow2', disk], env=env)
    if r.returncode:
        die('qemu-img could not make ' + disk)


RESTART = 'the guest restarted itself during the run'
ID = re.compile(r'\d+-\d+')


def frame(text, token):
    """One launch's output, framed. Returns (state, body, again): state is
    'none' (no start yet), 'open' (started, not done), 'done', or a sentence
    that says why the output is not one clean run; body is the lines between
    the two markers; again is the lines of invocations the lock refused.

    The contract: a marker is "M4N start|done|again <token> <id>", exactly
    four fields, the token this launch's, the id two numbers with a hyphen;
    one start, then one done of the same id, and after the done marker
    nothing: no output, no "M4N again", no "M4N from". Before it an
    invocation the lock refused may say so ("M4N again", an id of its own,
    once), and each invocation may have one "M4N from" line, which follows
    its marker. Any other line that begins with "M4N" is refused."""
    lines = [l.rstrip() for l in text.split('\n') if l.strip()]
    start = done = None
    body, again = [], []
    ids, told = set(), set()
    for l in lines:
        if done is not None:
            return 'output after the done marker: ' + l, [], again
        f = l.split()
        if f[0] != 'M4N':
            if start is not None:
                body.append(l)
            continue    # before the start: what the system itself sent to the port
        kind = f[1] if len(f) > 1 else ''
        if kind == 'guard:':
            return 'the guest reports that its lock does not hold: ' + l, [], again
        if kind == 'from':
            # when and how an invocation was started: not compared, but it
            # must be an invocation of this launch that is already there
            if len(f) < 3 or f[2] not in ids or f[2] in told:
                return 'a "from" line that belongs to no invocation of this launch: ' + l, [], again
            told.add(f[2])
            continue
        if kind not in ('start', 'done', 'again'):
            return 'a line of the batch that is no marker: ' + l, [], again
        if len(f) != 4:
            return 'a marker that has not exactly its four fields: ' + l, [], again
        if f[2] != token:
            return 'a marker that is not of this launch: ' + l, [], again
        if not ID.fullmatch(f[3]):
            return 'a marker whose id is not one: ' + l, [], again
        if kind == 'done':
            if start is None or f[3] != start:
                return 'a done marker that does not close the one start: ' + l, [], again
            done = f[3]
            continue
        if f[3] in ids:
            return 'an invocation id used twice: ' + l, [], again
        ids.add(f[3])
        if kind == 'again':
            again.append(l)
        elif start is not None:
            return 'the batch started twice', [], again
        else:
            start = f[3]
    if start is None:
        return 'none', [], again
    return ('done' if done else 'open'), body, again


def whole_lines(text):
    """The text up to its last line end: what is read while the guest is
    still writing may end in the middle of a line."""
    return text[:text.rfind('\n') + 1]


HALTED = 'halted'


def cpu_spin(regs):
    """From the monitor's "info registers -a": a tuple of every processor's
    EIP when every one has interrupts disabled (EFLAGS.IF clear), else
    None. Two equal tuples some seconds apart are a machine that stands
    still with interrupts off, which no running system is."""
    cpus = re.findall(r'EIP=([0-9a-fA-F]+) EFL=([0-9a-fA-F]+)', regs or '')
    if not cpus or any(int(f, 16) & 0x200 for _, f in cpus):
        return None
    return tuple(e.lower() for e, _ in cpus)


def wait_run(g, token, secs, yes=None, esc_every=12, poll=2, unplug=None,
             s3wake=None, halted=None):
    """Waits for the launch's one run to end. Returns frame()'s state, or
    RESTART: a reset is looked for before anything the output says is
    taken, so a completed frame beside a reset is a reset. With unplug (a
    command of the batch), device_del is asked for once, when the output
    first holds the line "== <command>". With s3wake, a guest the emulator
    reports suspended (a standby: S3) for that many seconds is woken
    (system_wakeup), and each wake is noted. With halted, a guest whose
    processors stand at one instruction with interrupts disabled for that
    many seconds while the batch is open (a hibernation on a system that
    cannot power off) ends the wait with HALTED, noted."""
    end = time.time() + secs
    last, quiet = len(g.text()), time.time()
    nxt = time.time() + esc_every
    shot = time.time() + 60
    state = 'none'
    answers = 0
    since = None
    spin, spun, look = None, None, time.time()
    while time.time() < end:
        if g.restarted():
            # a run is one start of the system: after a restart the batch
            # would be a second invocation, and nothing of it is taken
            return RESTART
        if getattr(g, 'trace', None):
            g.trace_step()
        if s3wake is not None:
            st = (g.q.cmd('query-status') or {}).get('return', {}).get('status')
            if st != 'suspended':
                since = None
            elif since is None:
                since = time.time()
                g.note('the guest is suspended (standby)')
            elif time.time() - since >= s3wake:
                g.note('the guest was suspended for %d s: system_wakeup' % s3wake)
                g.q.cmd('system_wakeup')
                since = None
        state = frame(whole_lines(g.text()), token)[0]
        if unplug and g.unplugged is None and state in ('open', 'done') and \
                ('== ' + unplug) in frame(whole_lines(g.text()), token)[1]:
            g.unplug()
        if state not in ('none', 'open', 'done'):
            # not one clean run; read once more, for a file caught while
            # the guest was writing it. The last capture decides in any case.
            time.sleep(poll)
            again = frame(whole_lines(g.text()), token)[0]
            if again in ('none', 'open'):
                state = again
        if state not in ('none', 'open') or g.p.poll() is not None:
            return RESTART if g.restarted() else state
        if halted and state == 'open' and time.time() >= look:
            look = time.time() + 10
            now_spin = cpu_spin((g.q.cmd('human-monitor-command',
                                         {'command-line': 'info registers -a'}) or {}).get('return'))
            if now_spin is None or now_spin != spin:
                spin, spun = now_spin, (time.time() if now_spin else None)
            elif time.time() - spun >= halted:
                g.note('every processor stood at %s with interrupts disabled for %d s: '
                       'taken as the power-off' % (' '.join(spin), time.time() - spun))
                return RESTART if g.restarted() else HALTED
        time.sleep(poll)
        now = len(g.text())
        if now != last:
            last, quiet = now, time.time()
        if time.time() >= shot:
            g.shot()
            shot = time.time() + 60
        if state == 'none' and time.time() >= nxt:
            # Esc closes a wizard that stands before the batch; once the
            # batch has started it could cancel the driver's installation,
            # so the output is read again at the last moment before the key
            if frame(whole_lines(g.text()), token)[0] == 'none':
                g.q.keys('esc')
            nxt = time.time() + esc_every
        if state == 'open' and yes and time.time() - quiet > 15:
            # the question may be behind a Found New Hardware wizard: the
            # answer first, and when nothing comes of it, Esc for the wizard
            answers += 1
            g.shot('answer', answers)       # what the answer was given to
            g.q.keys('alt', QWERTY[DVORAK.index(yes)] if g.layout == 'dvorak' else yes)
            time.sleep(8)
            if len(g.text()) == now:
                g.q.keys('esc')
            quiet = time.time()
    return RESTART if g.restarted() else state


def outcome(reset, waited, text, token):
    """The launch's final (state, body, again), from the last capture. A
    reset seen at any time of the launch is final and cannot be undone by
    what the capture holds: a frame that completed before, beside or after
    it counts for nothing."""
    if reset or waited == RESTART:
        return RESTART, [], []
    state, body, again = frame(text, token)
    if state in ('none', 'open') and waited not in ('none', 'open', 'done'):
        state = waited      # what ended the wait says more than the capture
    return state, body, again


def is_block(b):
    return len(b) >= 2 and b[-1].startswith('rc=') and sum(1 for l in b if l.startswith('rc=')) == 1


def blocks(lines):
    """Splits lines into command blocks; None when they are not blocks: a
    line before the first "== ", or a block that does not end in its one
    "rc=" line."""
    out = []
    for l in lines:
        if l.startswith('== '):
            out.append([l])
        elif not out:
            return None
        else:
            out[-1].append(l)
    for b in out:
        if not is_block(b):
            return None
    return out or None


def forms(block):
    """The forms an expected block allows: the block itself, or, where it
    holds "{{" form "||" form ... "}}", one block for each form, and where
    it holds "{{?" lines "}}", one block with the lines and one without
    them (a run of lines the output may or may not hold). None when the
    brackets are not in order, a group has fewer than two forms or an
    empty one, an optional run is empty or has "||", or a form is not a
    block."""
    out, alts, optional = [[]], None, False
    for l in block:
        if l in ('{{', '{{?'):
            if alts is not None:
                return None
            alts, optional = [[]], l == '{{?'
        elif l == '||':
            if alts is None or optional:
                return None
            alts.append([])
        elif l == '}}':
            if optional and alts is not None and len(alts) == 1 and alts[0]:
                alts.append([])
            elif alts is None or optional or len(alts) < 2 or not all(alts):
                return None
            out = [v + a for v in out for a in alts]
            alts = None
        elif alts is not None:
            alts[-1].append(l)
        else:
            out = [v + [l] for v in out]
    if alts is not None or not all(is_block(v) for v in out):
        return None
    return out


def expected_blocks(lines):
    """An expected file's lines as a list of blocks, each block the list of
    its forms; None when they are not that."""
    out = []
    for l in lines:
        if l.startswith('== '):
            out.append([l])
        elif not out:
            return None
        else:
            out[-1].append(l)
    out = [forms(b) for b in out]
    if not out or None in out:
        return None
    return out


def matches(pattern, line):
    """"*" in the pattern is any text, "{n}" a decimal number; everything
    else is itself."""
    rx = ''.join('.*' if t == '*' else r'\d+' if t == '{n}' else re.escape(t)
                 for t in re.split(r'(\*|\{n\})', pattern))
    return re.fullmatch(rx, line) is not None


def block_diff(h, w):
    """None when the block h is the expected form w; else (the number of
    lines that matched before the difference, a sentence naming it)."""
    for k, (a, b) in enumerate(zip(h, w), 1):
        if not matches(b, a):
            return k - 1, '%s, line %d: "%s", expected "%s"' % (h[0], k, a, b)
    if len(h) != len(w):
        x = h[len(w)] if len(h) > len(w) else w[len(h)]
        return min(len(h), len(w)), '%s: %d line(s), expected %d; first: "%s"' % (h[0], len(h), len(w), x)
    return None


def compare(have, want):
    """None when the run's blocks are the expected blocks (each one of its
    expected block's forms), else a sentence naming the first difference."""
    for n, (h, ws) in enumerate(zip(have, want), 1):
        if h[0] != ws[0][0]:
            return 'command %d is "%s", expected "%s"' % (n, h[0], ws[0][0])
        diffs = [block_diff(h, w) for w in ws]
        if None in diffs:
            continue
        if len(ws) == 1:
            return diffs[0][1]
        return ('%s is none of the %d forms the expected file allows; the nearest: %s'
                % (h[0], len(ws), max(diffs, key=lambda d: d[0])[1]))
    if len(have) != len(want):
        return '%d command(s), expected %d' % (len(have), len(want))
    return None


def load_expected(path):
    """The expected file's blocks, each with its forms. A file that is not
    there, cannot be read or holds nothing to compare is a failure of the
    rig, never a match."""
    try:
        with open(path, 'rb') as f:
            text = f.read().decode('latin-1').replace('\r', '')
    except OSError as e:
        die('the expected file cannot be read: %s' % e)
    lines = [l.rstrip() for l in text.split('\n') if l.strip() and not l.startswith('#')]
    if not lines:
        die('the expected file holds no line to compare: ' + path)
    b = expected_blocks(lines)
    if b is None:
        die('the expected file is not a list of command blocks ("== ..." to "rc=..."): ' + path)
    return b


# What a refusal file allows of an INTx fallback block from its route on:
# the two whole forms seen on the q35 Standard PC images, and nothing
# between them. Counts, verdict and exit code go together or not at all.
FALLBACK_REST = [
    "run 1: bus master 1; in 100 ms masked, before the disconnect: the device's cause 0, other entries 0",
    'run 1: disconnect not called, release not called, enable after clear (MSI found, MSI-X absent)']
FALLBACK_PREFIX = ['run 1: route INTx fallback', 'run 1: vector *']
FALLBACK_FORMS = [
    FALLBACK_PREFIX + ['run 1: sent 1000, delivered 1000, lost 0, duplicate 0, late 0',
     "run 1: routine entries 1000, with the device's cause 1000, without 0",
     'run 1: latency *'] + FALLBACK_REST + ['RESULT FALLBACK PASS', 'rc=4'],
    FALLBACK_PREFIX + ['run 1: sent 1, delivered 0, lost 1, duplicate 0, late 0',
     "run 1: routine entries 0, with the device's cause 0, without 0",
     'run 1: latency not measured (clock {n} and {n} counts/s)'] + FALLBACK_REST + ['RESULT FAIL', 'rc=1']]


def expected_path(image, cpus):
    return os.path.join(HERE, 'expected', '%s-%dcpu.txt' % (image, cpus))


def soak_open(l):
    """One line of msgsoak's output with what varies from run to run in any
    soak left open: its latencies and rates, the two drivers' overlap, the
    disk load's count (design record 02, section 6), and with /keep how
    many hibernations it took to cross a run's trials (section 6.4)."""
    l = re.sub(r'^((?:MSGSMP[LB] )?(?:latency|rate): ).*', r'\1*', l)
    l = re.sub(r'^(pair: the two drivers\' rounds overlapped for )\d+( ms)$', r'\1{n}\2', l)
    l = re.sub(r'^(sleep: )\d+( hibernation\(s\) asked in round \d+, )\d+( of them missing the run\'s trials )',
               r'\1{n}\2{n}\3', l)
    return re.sub(r'^(load: )\d+( writes and reads of 64 KB compared, )', r'\1{n}\2', l)


def do_expect(img, loc, image, cpus, refusal):
    """Writes the expected file from the result of the image's last run:
    the run's lines as they are, with "*" where a field varies."""
    if image not in img:
        die('no image ' + image)
    s = img[image]
    b = img['base ' + s['base']]
    res = os.path.join(loc['local']['work'], '%s-%d' % (image, cpus), 'result.txt')
    if not os.path.isfile(res):
        die('no result ' + res)
    lines = [l for l in read(res).split('\n') if l.strip()]
    bl = blocks(lines)
    if bl is None:
        die('the result is not a list of command blocks: ' + res)
    pic = any('mode none' in l for l in lines)
    out = []
    for blk in bl:
        fallback = any('path INTx fallback' in l for l in blk)
        # msgsoak (design record 02, section 6): its latencies, rates, the
        # two drivers' overlap and the disk load's count vary from run to
        # run, and so do the counts of the round a sleep cut; with /keep
        # (section 6.2) the round's run spans the sleep and its own counts
        # are kept, and only where the sleep fell in it is left open
        soak = blk[0].startswith('== msgsoak')
        cut = ([w[4:] for w in blk[0].split() if w[:4] in ('/s3:', '/s4:')] or [None])[0] if soak else None
        kept = soak and '/keep' in blk[0].split()
        for l in blk:
            if soak:
                l = soak_open(l)
                if cut:
                    k = re.escape(cut)
                    l = re.sub(r'^(round ' + k + r': )\d+( runs of \d+ passed while the sleep was coming: '
                               r'sent )\d+(, delivered )\d+', r'\1{n}\2{n}\3{n}', l)
                    if not kept:
                        l = re.sub(r'^(round ' + k + r': sent )\d+(, delivered )\d+', r'\1{n}\2{n}', l)
                    l = re.sub(r'^(round ' + k + r': the connection kept across \d+ sleeps?: before it sent )\d+'
                               r'(, delivered )\d+(; after the re-arm sent )\d+(, delivered )\d+$',
                               r'\1{n}\2{n}\3{n}\4{n}', l)
                    l = re.sub(r'^(total: \d+ rounds, sent )\d+(, delivered )\d+', r'\1{n}\2{n}', l)
            # the binding probe (record 01, section 7.4): the number of waits
            # its thread took to arrive may vary from run to run
            l = re.sub(r'^((?:again: )?bit \d+: status 00000000, on processor \d+ after )\d+( waits, )',
                       r'\1{n}\2', l)
            if l.startswith('run 1: latency '):
                l = 'run 1: latency *'
            elif pic or refusal:
                l = re.sub(r'^line: vector \w+, IRQL \d+,', 'line: vector *, IRQL *,', l)
                l = re.sub(r'^run 1: vector \w+, IRQL \d+,', 'run 1: vector *, IRQL *,', l)
            if refusal and fallback and l.startswith('run 1: sent '):
                # Check the route and vector, then keep the counts and
                # verdict as two alternatives below that common prefix.
                prefix = len(FALLBACK_PREFIX)
                rest = blk[blk.index(l) - prefix:]
                if not any(block_diff(rest, w) is None for w in FALLBACK_FORMS):
                    die('%s: the fallback of "%s" is none of the forms a refusal file allows '
                        '(1000 of 1000 with FALLBACK PASS and 4, or the first trigger lost with '
                        'FAIL and 1)' % (res, blk[0]))
                out += ['{{'] + FALLBACK_FORMS[0][prefix:] + ['||'] + FALLBACK_FORMS[1][prefix:] + ['}}']
                break
            out.append(l)
    hal = ([l[5:] for l in lines if l.startswith('HAL: ')] or ['?'])[0]
    head_cmds = []
    if 'cmds' in s:
        head_cmds = ['# Its batch runs the commands of guest/%s in place of the usual seven.' % s['cmds']]
    if s.get('edu') == 'port':
        head_cmds += ['# The edu device sits behind a PCI Express root port with a hot-plug slot.']
    if 'unplug' in s:
        head_cmds += ['# The block "(host) device_del" is made by the script: the emulator\'s answer to device_del of',
                      '# the edu device, asked when the batch began the command it names, and whether the',
                      '# emulator reported the device deleted by the end of the run.']
    if 'console' in s:
        head_cmds += ["# The last block is made by the script from the debug console's log: the test driver's",
                      '# verdict lines, and as "rc=" the number of them that say FAIL.']
    if 'hal' in s:
        how = ('started with /HAL=%s%s in boot.ini, the file%s expanded from the cabinet of the '
               "system's own driver cache" % (s['hal'], (' /KERNEL=' + s['kernel']) if 'kernel' in s else '',
                                              's' if 'kernel' in s else ''))
    else:
        how = 'the HAL the base system was installed on'
    mach = s.get('machine', b.get('machine', 'q35'))
    if s.get('acpi', b.get('acpi', 'on')) == 'off':
        mach += ', no ACPI tables'
    each = ', each a socket of its own' if cpus > 1 and s.get('smp') == 'sockets' else ''
    head = ['# SPDX-License-Identifier: MPL-2.0',
            '# %s-%dcpu: %s, %s,' % (image, cpus, b.get('system', s['base']), hal),
            '# %s.' % how,
            '# Machine %s, %d processor%s%s. The output of m4nqemu.py run %s %d must be these command'
            % (mach, cpus, '' if cpus == 1 else 's', each, image, cpus),
            '# blocks, line for line; "*" stands for any text%s; "rc=" is the exit code of the block\'s'
            % (', "{n}" for a number' if refusal or any('{n}' in l for l in out) else ''),
            '# command. Made by m4nqemu.py expect from one run.']
    head += head_cmds
    if pic or refusal:
        head += ['# The interrupt Windows gives the device is not compared: on this HAL it changes from',
                 '# one start to the next.']
    if refusal:
        head += ['# The refusal only: on this machine the INTx fallback receives at one start and not at',
                 '# another (docs/contributing/build-and-test.md). From its route on, a fallback block',
                 '# must be one of the two forms between "{{" and "}}" as a whole: 1000 of 1000 with',
                 '# FALLBACK PASS and exit code 4, or the first trigger lost with FAIL and exit code 1.',
                 '# No other pairing of counts, verdict and exit code matches. A MATCH of this file is a',
                 '# check of the refusal; it is never a pass of the fallback.']
    path = expected_path(image, cpus)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'w', newline='\r\n') as f:
        f.write('\n'.join(head + out) + '\n')
    print('M4N expect %s-%dcpu: %d blocks, %d lines' % (image, cpus, len(bl), len(out)))
    return 0


def do_run(img, loc, image, cpus, port, inplace, timeout, nocompare=False):
    if image not in img:
        die('no image ' + image)
    s = img[image]
    if str(cpus) not in s.get('cpus', '1').split() and not inplace:
        die('%s is not run with %d processor(s)' % (image, cpus))
    # an image may run on the prepared image of another ("prepared = <image>")
    on = s.get('prepared', image)
    prepared = os.path.join(loc['local']['images'], on + '.qcow2')
    if not os.path.isfile(prepared):
        die('no prepared image %s (m4nqemu.py prep %s)' % (prepared, on))
    name = '%s-%dcpu' % (image, cpus)
    want = None
    required = s.get('console_required', '').split()
    if required and console_port(s) is None:
        die('console_required: the image needs a debug console')
    if not inplace and not nocompare and not required:
        if not os.path.isfile(expected_path(image, cpus)):
            die('no expected file ' + expected_path(image, cpus))
        want = load_expected(expected_path(image, cpus))
    wdir = os.path.join(loc['local']['work'], '%s-%d' % (image, cpus))
    os.makedirs(wdir, exist_ok=True)
    if not port_free(port):
        die('port %d is in use' % port)
    token = new_token()
    xfer = stage(img, loc, image, wdir, False, token)
    if inplace:
        disk = prepared
    else:
        disk = os.path.join(wdir, 'disk.qcow2')
        if os.path.exists(disk):
            os.remove(disk)
        overlay(loc, prepared, disk)
    res = os.path.join(wdir, 'result.txt')
    if os.path.exists(res):
        os.remove(res)
    wakes = int(s.get('wakes', '0'))
    g = text = None
    before = ''
    try:
        while True:
            g = Guest(img, loc, image, cpus, disk, xfer, wdir, port, False, token, before=before)
            try:
                state = wait_run(g, token, timeout, yes=s.get('yes'),
                                 unplug=s.get('unplug'),
                                 s3wake=int(s['s3wake']) if s.get('s3wake') else None,
                                 halted=int(s['halted']) if s.get('halted') and wakes else None)
            except OSError:
                # The control connection broke. A guest that powers itself
                # off can look so, when its process ends in the middle of a
                # question to it: for an image with a wake left, and only
                # when the process is then gone, it is taken as the
                # power-off; anything else is the error it was.
                if not wakes:
                    raise
                for _ in range(20):
                    if g.p.poll() is not None:
                        break
                    time.sleep(1)
                else:
                    raise
                state = frame(whole_lines(g.text()), token)[0]
            off = state == HALTED
            if off:
                state = 'open'
            if not wakes or state != 'open' or (g.p.poll() is None and not off) or g.restarted():
                break
            # The guest powered itself off in the middle of its run (or, with
            # "halted", stands still where a system with no ACPI ends its
            # hibernation), and the image has a wake left: the same disk is
            # started again, and what was written until now stays in front of
            # what comes.
            wakes -= 1
            before = g.text()
            g.stop('the guest stood still after its hibernation; the same disk is started again' if off else
                   'the guest powered itself off in its run; the same disk is started again')
            keep_capture(g, wdir, token, before)
        if state != 'done' and g.p.poll() is None:
            g.shot()
        time.sleep(5)
        if inplace:
            time.sleep(40)
        last = g.text()
        # the last thing asked of the emulator: a reset up to this capture
        # (and the events up to it, a DEVICE_DELETED among them)
        reset = g.restarted()
        if s.get('s3wake'):
            power_events = [e for e in g.q.events if e in ('SUSPEND', 'WAKEUP')]
            g.note('standby events: ' + ', '.join(power_events))
        g.stop('run ended' if state == 'done' and not reset else
               'no clean end: ' + (RESTART if reset else state),
               powerdown=inplace and s.get('poweroff', 'no') == 'yes')
        text = last
    finally:
        # on every path, an error's and an interruption's too: the guest is
        # ended first, and the launch's capture is kept whatever became of it
        if g is not None:
            try:
                g.stop('ended by an error')
            finally:
                keep_capture(g, wdir, token, text)
    state, body, again = outcome(reset, state, text, token)
    if state != 'done':
        why = {'none': 'the batch did not start', 'open': 'the batch did not end'}.get(state, state)
        die('%s: no clean run within %d s: %s (see %s)' % (name, timeout, why, wdir))
    if s.get('unplug'):
        body = body + unplug_block(s['unplug'], g.unplugged or 'not asked: the batch never began that command',
                                   EDU_ID in g.q.deleted)
    verdicts = []
    if console_port(s) is not None:
        verdicts = console_block(read(g.dbg), console_port(s))
        body = body + verdicts
    if getattr(g, 'trace', None):
        block, detail = apic_block(read(g.trace), read(g.dbg))
        body = body + block
        with open(os.path.join(wdir, 'apictrace.txt'), 'w') as f:
            f.write(detail)
    with open(res, 'w') as f:
        f.write('\n'.join(body) + '\n')
    note = ' (%d more invocation(s) of the batch refused by its lock)' % len(again) if again else ''
    have = blocks(body)
    if required:
        missing = [check for check in required if verdicts.count('MT: %s PASS' % check) != 1]
        if not have or any(block[-1] != 'rc=0' for block in have) or missing:
            print('M4N %s: required checks failed (missing or repeated: %s). Result in %s%s' %
                  (name, ', '.join(missing) or 'none', res, note))
            return 1
        print('M4N %s: PASS (%d required checks). Result in %s%s' % (name, len(required), res, note))
        return 0
    if inplace or nocompare:
        print('M4N %s: ended, nothing compared; result in %s%s' % (name, res, note))
        return 0 if have else 1
    if have is None:
        print('M4N %s: DIFFERS: the output is not a list of command blocks%s' % (name, note))
        return 1
    diff = compare(have, want)
    if diff is None:
        alt = [h[-1] for h, ws in zip(have, want) if len(ws) > 1]
        if alt:
            # a refusal file: say what the fallback did, and that it is not judged
            note = ('; THE REFUSAL ONLY, no pass of the INTx fallback, whose %d blocks ended %s'
                    % (len(alt), ', '.join(alt))) + note
        print('M4N %s: MATCH (%d blocks, %d lines)%s' % (name, len(want), sum(len(b) for b in have), note))
        return 0
    print('M4N %s: DIFFERS: %s%s' % (name, diff, note))
    return 1


def do_prep(img, loc, image, port, timeout):
    if image not in img:
        die('no image ' + image)
    s = img[image]
    if 'prepared' in s:
        die('%s runs on the prepared image of %s: prepare that one' % (image, s['prepared']))
    b = img['base ' + s['base']]
    if b.get('logon', 'ret') != 'ret':
        die('logon = %s: "ret" (one Enter at the logon box), or no such key' % b['logon'])
    if b.get('prepout', 'disk') != 'disk':
        die('prepout = %s: "disk" (the result disk), or no such key (COM1)' % b['prepout'])
    base = loc['bases'].get(s['base'])
    if not base or not os.path.isfile(base):
        die('no base image for "%s" in the local file' % s['base'])
    os.makedirs(loc['local']['images'], exist_ok=True)
    prepared = os.path.join(loc['local']['images'], image + '.qcow2')
    if os.path.exists(prepared):
        die(prepared + ' exists: remove it to make it again')
    wdir = os.path.join(loc['local']['work'], image + '-prep')
    os.makedirs(wdir, exist_ok=True)
    if not port_free(port):
        die('port %d is in use' % port)
    xfer = stage(img, loc, image, wdir, True)
    overlay(loc, base, prepared)
    token = new_token()
    g = text = None
    ok = False
    try:
        g = Guest(img, loc, image, int(b.get('prepcpus', '1')), prepared, xfer, wdir, port, True, token)
        end = time.time() + int(b.get('bootwait', '200'))
        while time.time() < end:
            time.sleep(10)
            g.q.keys('esc')
        if b.get('logon'):
            # the base stops at its logon box, the account's name in it and
            # its password blank: one Enter, and time for the desktop
            g.q.keys('ret')
            for _ in range(int(b.get('logonwait', '120')) // 10):
                time.sleep(10)
                g.q.keys('esc')
        for letter in 'ededed':
            if 'M4N prep start' in g.text():
                ok = True
                break
            g.q.keys('esc')
            time.sleep(1)
            g.q.keys('meta_l', QWERTY[DVORAK.index('r')] if g.layout == 'dvorak' else 'r')
            time.sleep(3)
            g.q.text(letter + ':\\p', g.layout)
            time.sleep(1)
            g.q.keys('ret')
            for _ in range(15):
                if 'M4N prep start' in g.text():
                    ok = True
                    break
                time.sleep(2)
            if ok:
                break
            g.q.keys('esc')
            g.q.keys('esc')
        for _ in range(150 if ok else 0):
            if 'M4N prep done' in g.text() or 'M4N prep FAILED' in g.text():
                break
            time.sleep(2)
        last = g.text()
        if not ok:
            g.shot()
        time.sleep(45)
        g.stop('prep', powerdown=b.get('poweroff', 'no') == 'yes')
        text = last
    finally:
        # as in a run: the guest ended first, and what the batch wrote kept
        # beside the image whatever ended the preparation
        if g is not None:
            try:
                g.stop('ended by an error')
            finally:
                if text is None:
                    try:
                        text = g.text() + '\n(the preparation was ended by an error of the script)\n'
                    except Exception:
                        text = '(the preparation was ended by an error of the script)\n'
                at = text.find('M4N prep start')
                with open(os.path.join(loc['local']['images'], image + '.prep.txt'), 'w') as f:
                    f.write(text[at:] if at >= 0 else '')
    if 'M4N prep done' not in text or 'M4N prep FAILED' in text:
        die('prep %s: %s' % (image, 'the batch did not start' if not ok else
                             'the batch reported a failure or did not end (see the .prep.txt)'))
    settle = int(s.get('settle', '0'))
    # The image's own starts in prep are made with the most processors it is
    # run with, so that no later run is the first to show the system a
    # processor (it would find a device, and ask for a restart).
    most = max(int(c) for c in s.get('cpus', '1').split())
    if settle:
        # A HAL of another family finds the machine's devices again at its
        # first start and wants a restart before the keyboard answers: that
        # start is left alone for a while and ended here.
        g = None
        try:
            g = Guest(img, loc, image, most, prepared, xfer, wdir, port, False, new_token())
            end = time.time() + settle
            while time.time() < end and g.p.poll() is None:
                time.sleep(5)
            g.shot('settle')
            g.stop('settle', powerdown=s.get('poweroff', 'no') == 'yes')
        finally:
            if g is not None:
                g.stop('ended by an error')
    print('M4N prep %s: first boot done; second boot (the new start entry, in place)' % image)
    return do_run(img, loc, image, most, port, True, timeout)


def run_main():
    a = sys.argv[1:]
    opt = {'--port': None, '--timeout': '1500'}
    inplace = '--inplace' in a
    refusal = '--refusal' in a
    nocompare = '--nocompare' in a
    a = [x for x in a if x not in ('--inplace', '--refusal', '--nocompare')]
    for k in list(opt):
        if k in a:
            i = a.index(k)
            opt[k] = a[i + 1]
            del a[i:i + 2]
    if not a:
        die('no verb (see the top of this script)')
    img, loc = config()
    port = int(opt['--port'] or loc['local'].get('port', '48871'))
    if a[0] == 'list' and len(a) == 1:
        for n in img.sections():
            if not n.startswith('base '):
                print('%-14s base %-8s cpus %s' % (n, img[n]['base'], img[n].get('cpus', '1')))
        return 0
    if a[0] == 'expect' and len(a) == 3:
        return do_expect(img, loc, a[1], int(a[2]), refusal)
    if a[0] == 'prep' and len(a) == 2:
        return do_prep(img, loc, a[1], port, int(opt['--timeout']))
    if a[0] == 'run' and len(a) == 3:
        return do_run(img, loc, a[1], int(a[2]), port, inplace, int(opt['--timeout']), nocompare)
    die('unknown verb or wrong arguments (see the top of this script)')


def main():
    # Everything that is not a comparison's verdict ends with 2.
    try:
        return run_main()
    except Fail as e:
        print('m4nqemu: ' + str(e))
    except KeyboardInterrupt:
        print('m4nqemu: interrupted')
    except BaseException as e:  # noqa: any failure of the rig
        if isinstance(e, SystemExit):
            raise
        print('m4nqemu: %s: %s' % (type(e).__name__, e))
    return 2


if __name__ == '__main__':
    sys.exit(main())

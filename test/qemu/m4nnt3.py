# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
"""m4nnt3.py - the PIC-mode path's runs on NT 3.51, NT 3.5 and NT 3.1
(roadmap Phase 14; design record 11, sections 10 and 11): one start of a
fresh overlay of an installed system, the legacy sample driver loaded and
msgping run five ways, the guest's output printed.

  m4nnt3.py run <system> [<cell>]     one run (system: nt351, nt35, nt31;
                                      cell: the driver image's name,
                                      msgsmpl by default, msgsmple the test
                                      build of record 11, section 13,
                                      msgsmplr that of section 15, whose
                                      recoveries are counted from QEMU's
                                      debug console on port E9h; or a
                                      soak cell, msgsoak or msgsoakl,
                                      or reclaim for same-boot IRQ reuse)

Options (after the verb's arguments): --port N (the QMP port on
127.0.0.1), --timeout S (900; 5400 for a soak cell), --bootwait S (150;
180 for nt31), --tag T (added to the name of the run's work directory, so
that runs of one cell can go at once).

A soak cell (roadmap Phase 8's soak on Phase 14's systems; design record
02, section 6.6) runs, in place of the control image and msgping's steps,
the msgsoak command lines of NT 4.0's cell of the same name
(guest-nt4/MSGSOAK.TXT and MSGSOAKL.TXT, read by m4nprobe.soak_list)
against msgsmpl.sys, with the NT 3.x build of msgsoak.exe (MSGSOAK_NT3):
out/samples/classic/msgsoak.exe on all three systems. The host writes the
lines into M4NSOAK.BAT (soak_batch), each
command's exit code read by a chain of if errorlevel, as M4N3RUN.BAT reads
its own. The reclaim cell loads msgsmpl.sys and runs M4NRCLM.BAT.
Both pings must pass and release the same IRQ in that boot.

The local file is m4nqemu.py's (M4N_LOCAL): qemu and work from [local],
out (the build output, default <tree>/out), and the installed system's raw
disk from [bases] under the system's name (nt351, nt35, nt31). The disk is
only ever the read-only backing file of the run's qcow2 overlay; its
SHA-256 is compared before and after the run, and the overlay and the
transfer disk are deleted after it. Nothing of a system is in the tree.

A run: QEMU's pc machine, -cpu pentium (its local APIC left enabled by
the firmware in virtual-wire mode), one processor, 64 MB, QEMU's edu at
0:5.0, a transfer disk (m4nqemu.fat_make's) on the primary slave with
guest-nt3/M4N3RUN.BAT, M4NOUT.BAT and the images, COM1 to a file. The
script waits out the start, logs on (Ctrl+Alt+Del, Alt+U, the
administrator's name; a blank password), opens a command prompt from
Program Manager (File, Run, cmd) and types "d:\\m4n3run d:", then reads
COM1 until the batch's done marker of this launch's token. The keys are
sent blind, after fixed waits: the screens saved under the run's work
directory show what happened. Nothing is compared with an expected file:
the output is printed and kept as serial.log. The guest this script
started is ended on every path, by its own process handle.

The images: for nt351 and nt35, out/samples/classic/<cell>.sys
(src/samples/platform/nt-legacy/build.cmd), out/samples/classic/msgping.exe
and out/configs/nt4/m4nload.exe, m4nevt.exe and m4nctl.sys (run.cmd nt4);
for nt31, out/samples/classic/<cell>.sys and msgping.exe, and m4nload31.exe
and m4nevt31.exe in place of the two programs (NT 3.1 runs no program
marked 4.00). m4nctl.sys, the load probe's control image, is aligned to
20h, which NT 3.1 refuses (error 193): on nt31 its block records that.

Exit code: 0 the done marker came and any reclaim check passed,
1 the reclaim check failed, 2 the run did not finish cleanly.
"""
import hashlib
import os
import subprocess
import sys
import time

sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import m4nqemu as m  # noqa: E402
import m4nfat  # noqa: E402
import m4nprobe  # noqa: E402

SYSTEMS = {'nt351': ('classic', False, 150), 'nt35': ('classic', False, 150), 'nt31': ('classic', True, 180)}
SOAK = ('msgsoak', 'msgsoakl')
# test images whose PIC-mode recovery writes a byte to port E9h per stranded
# message it ends (design record 11, section 15): the run gets QEMU's debug
# console on that port, into debugcon.log, and counts them
NOTE = ('msgsmplr',)
# the exit codes read back, as M4N3RUN.BAT reads them (no set /a or for /l)
LEVELS = (0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 127, 255)


def soak_batch(lines):
    """M4NSOAK.BAT for NT 3.x's command processor: for each msgsoak command
    line its echo to COM1, the command with its output in out.txt, its exit
    code read by a chain of if errorlevel and written after the output,
    and the output copied to COM1: a block as M4N3RUN.BAT writes one. %O%
    is the caller's, and the current directory c:\\m4n."""
    b = []
    for c in lines:
        b += ['echo == %s >> %%O%%' % c, 'c:\\m4n\\%s > c:\\m4n\\out.txt 2>&1' % c, 'set RC=none']
        b += ['if errorlevel %d set RC=%d' % (n, n) for n in LEVELS]
        b += ['echo rc=%RC% >> c:\\m4n\\out.txt', 'type c:\\m4n\\out.txt >> %O%']
    return ''.join(l + '\r\n' for l in b).encode('ascii')


def sha(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for blk in iter(lambda: f.read(1 << 20), b''):
            h.update(blk)
    return h.hexdigest()


def opt(args, name, default):
    if name in args:
        return int(args[args.index(name) + 1])
    return default


def run(loc, system, cell, port, timeout, bootwait, tag=''):
    sub, nt31, wait = SYSTEMS[system]
    bootwait = bootwait or wait
    soak = cell in SOAK
    reclaim = cell == 'reclaim'
    timeout = timeout or (5400 if soak else 900)
    base = loc['bases'][system]
    out = loc['local'].get('out', os.path.join(m.TREE, 'out'))
    wdir = os.path.join(loc['local']['work'], 'nt3-%s-%s%s' % (system, cell, '-' + tag if tag else ''))
    os.makedirs(wdir, exist_ok=True)
    log = open(os.path.join(wdir, 'run.txt'), 'a')

    def note(t):
        line = '%s %s' % (time.strftime('%H:%M:%S'), t)
        print(line, flush=True)
        log.write(line + '\n')
        log.flush()

    before = sha(base)
    note('base %s sha256 %s' % (base, before))
    disk = os.path.join(wdir, 'disk.qcow2')
    xfer = os.path.join(wdir, 'xfer.img')
    serial = os.path.join(wdir, 'serial.log')
    note_log = os.path.join(wdir, 'debugcon.log')
    for f in (disk, xfer, serial, note_log):
        if os.path.exists(f):
            os.remove(f)
    qimg = os.path.join(os.path.dirname(loc['local']['qemu']), 'qemu-img.exe')
    subprocess.check_call([qimg, 'create', '-q', '-f', 'qcow2', '-F', 'raw', '-b', base, disk])
    m.fat_make(xfer)
    nt4 = os.path.join(out, 'configs', 'nt4')
    image = 'msgsmpl' if soak or reclaim else cell
    files = [(os.path.join(nt4, 'm4nload31.exe' if nt31 else 'm4nload.exe'), 'M4NLOAD.EXE'),
             (os.path.join(nt4, 'm4nevt31.exe' if nt31 else 'm4nevt.exe'), 'M4NEVT.EXE'),
             (os.path.join(out, 'samples', sub, image + '.sys'), image.upper() + '.SYS')]
    if soak:
        files.append((os.path.join(out, 'samples', sub, 'msgsoak.exe'), 'MSGSOAK.EXE'))
    else:
        files += [(os.path.join(nt4, 'm4nctl.sys'), 'M4NCTL.SYS'),
                  (os.path.join(out, 'samples', 'classic', 'msgping.exe'), 'MSGPING.EXE')]
    token = '%x' % int(time.time())
    v = m4nfat.Fat16(xfer, write=True)
    try:
        v.write('M4N3RUN.BAT', open(os.path.join(HERE, 'guest-nt3', 'M4N3RUN.BAT'), 'rb').read())
        v.write('M4NOUT.BAT', ('set TOKEN=%s\r\nset CELL=%s\r\nset SOAK=%d\r\nset RECLAIM=%d\r\n'
                               % (token, image, soak, reclaim)).encode('ascii'))
        if soak:
            v.write('M4NSOAK.BAT', soak_batch(m4nprobe.soak_list(cell)))
        if reclaim:
            with open(os.path.join(HERE, 'guest-nt3', 'M4NRCLM.BAT'), 'r', encoding='ascii') as f:
                v.write('M4NRCLM.BAT', f.read().replace('\n', '\r\n').encode('ascii'))
        for p, f in files:
            if not os.path.isfile(p):
                m.die('no file %s (run.cmd nt4, src\\samples\\platform\\nt-legacy\\build.cmd, '
                      'src\\samples\\msgping\\build.cmd x86)' % p)
            data = open(p, 'rb').read()
            v.write(f, data)
            note('xfer %s %d bytes sha256 %s' % (f, len(data), hashlib.sha256(data).hexdigest()))
    finally:
        v.close()
    cmd = [loc['local']['qemu'], '-name', 'm4n-nt3-%s-%s%s' % (system, cell, '-' + tag if tag else ''),'-machine', 'pc', '-accel', 'tcg',
           '-cpu', 'pentium', '-m', '64', '-vga', 'std', '-nic', 'none', '-display', 'none',
           '-rtc', 'base=localtime', '-qmp', 'tcp:127.0.0.1:%d,server=on,wait=off' % port,
           '-serial', 'file:' + serial, '-parallel', 'none',
           '-drive', 'if=ide,index=0,format=qcow2,file=' + disk,
           '-drive', 'if=ide,index=1,format=raw,file=' + xfer, '-boot', 'c',
           '-device', 'edu,addr=05.0', '-action', 'reboot=shutdown', '-no-shutdown']
    if cell in NOTE:
        cmd += ['-debugcon', 'file:' + note_log]
    open(os.path.join(wdir, 'cmdline.txt'), 'w').write(' '.join(cmd) + '\n')
    qlog = open(os.path.join(wdir, 'qemu.out'), 'wb')
    p = subprocess.Popen(cmd, stdout=qlog, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL, cwd=wdir)
    note('started pid %d token %s' % (p.pid, token))
    done = False
    n = [0]
    try:
        q = m.Qmp(port)

        def shot(kind):
            n[0] += 1
            q.cmd('screendump', {'filename': os.path.join(wdir, 's%03d-%s.png' % (n[0], kind)),
                                 'format': 'png'})

        t0 = time.time()
        time.sleep(bootwait)
        shot('boot')
        q.keys('ctrl', 'alt', 'delete')
        time.sleep(6)
        q.keys('alt', 'u')
        time.sleep(1)
        q.text('administrator', 'qwerty')
        shot('logon')
        q.keys('ret')
        time.sleep(60)
        shot('desktop')
        q.keys('alt', 'f')
        time.sleep(2)
        q.keys('r')
        time.sleep(4)
        q.text('cmd', 'qwerty')
        q.keys('ret')
        time.sleep(8)
        shot('cmd')
        q.text('d:\\m4n3run d:', 'qwerty')
        q.keys('ret')
        last = time.time()
        while time.time() - t0 < timeout and p.poll() is None:
            time.sleep(15)
            text = open(serial, 'rb').read().decode('ascii', 'replace') if os.path.exists(serial) else ''
            if ('M4N done %s' % token) in text:
                done = True
                break
            if time.time() - last > 60:
                shot('wait')
                last = time.time()
        shot('end')
        with open(os.path.join(wdir, 'monitor.txt'), 'w') as f:
            for c in ('info status', 'info lapic', 'info pic'):
                r = q.cmd('human-monitor-command', {'command-line': c})
                f.write('== %s\n%s\n' % (c, (r or {}).get('return', '')))
    finally:
        if p.poll() is None:
            p.kill()
        p.wait()
        note('qemu pid %d ended; done marker %s' % (p.pid, 'read' if done else 'NOT read'))
        after = sha(base)
        note('base unchanged' if after == before else 'BASE CHANGED')
        for f in (disk, xfer):
            if os.path.exists(f):
                os.remove(f)
        if after != before:
            done = False
    text = ''
    if os.path.exists(serial):
        text = open(serial, 'rb').read().decode('ascii', 'replace')
        print(text)
    if reclaim and done and text.splitlines().count('M4NRCLM PASS') != 1:
        note('same-boot reclaim did not pass')
        return 1
    if cell in NOTE:
        n_rec = open(note_log, 'rb').read().count(b'R') if os.path.exists(note_log) else 0
        note('recoveries noted on the debug port: %d' % n_rec)
    return 0 if done else 2


def main():
    args = sys.argv[1:]
    if len(args) < 2 or args[0] != 'run' or args[1] not in SYSTEMS:
        print(__doc__)
        return 2
    cell = args[2] if len(args) > 2 and not args[2].startswith('--') else 'msgsmpl'
    try:
        _, loc = m.config()
        return run(loc, args[1], cell, opt(args, '--port', int(loc['local'].get('port', '48871'))),
                   opt(args, '--timeout', 0), opt(args, '--bootwait', 0),
                   args[args.index('--tag') + 1] if '--tag' in args else '')
    except m.Fail as e:
        print('m4nnt3: %s' % e)
        return 2


if __name__ == '__main__':
    sys.exit(main())

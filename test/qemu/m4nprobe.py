# SPDX-License-Identifier: MPL-2.0
"""m4nprobe.py - the NT 4.0 load probe's cells (design record 01, section
7.2): makes a variant image of an installed NT 4.0 system for one HAL,
starts one probe image in it with m4nload from a fresh overlay, and
compares what the guest wrote with the cell's expected file.

  m4nprobe.py list                       the variants and cells of nt4.ini
  m4nprobe.py prep <variant>             make the variant image from the base
  m4nprobe.py run <variant> <cell>       one run, on a throwaway overlay
  m4nprobe.py expect <variant> <cell>    write the expected file from that
                                         run's result

Options (after the verb's arguments): --port N (the QMP port on 127.0.0.1),
--nocompare (run and compare nothing: the run an expected file is made
from), --timeout S.

The local file is m4nqemu.py's (M4N_LOCAL): qemu, images, work and port
from [local], the installed NT 4.0 disk from [bases] under the base's name
in nt4.ini (a raw image, never written to: a variant is a qcow2 image with
it as its backing file), and from [local] nt4media, a directory holding the
HAL, kernel and original files a variant takes, and, when set, [local]
accel, the emulator's -accel in place of its default (tcg, and
tcg,thread=multi with more than one processor), copied from the system's own install
medium (nothing of the medium is in the tree).

A variant (nt4.ini) is the base with files written into its system
partition and nothing else changed: M4N4AUTO.BAT in the Startup folder of
All Users, and for a HAL the base was not installed on, that HAL as
system32\\hal.dll and, where named, a kernel as system32\\ntoskrnl.exe,
and the medium's own copies of the images Setup modified for a
uniprocessor system (original), each read back and compared after the
write. NT 4.0 chooses its HAL and kernel at Setup and has no start option
that names other files, so the files themselves are replaced: a switched
installation, not one whose Setup chose that HAL (build and test, "NT
4.0's load probe"). The variant is then started once in place, logged on
and shut down from its Start menu; a STOP screen at that start fails prep.

A run is one start of a fresh overlay of the variant: a transfer disk
(m4nqemu.fat_make's, with M4N4RUN.BAT, M4NOUT.BAT, m4nload.exe, m4nevt.exe
and the cell's image written onto it) on the second IDE position, COM1 to
a file. The script waits out the start, logs on (Ctrl+Alt+Del, then Enter:
the base keeps the account's name and has a blank password), and reads
COM1 until the batch's done marker, framed and compared as m4nqemu.py
frames and compares (one start and one done marker of the launch's token,
nothing after; command blocks, "*" any text, "{n}" a number). expect
leaves open, between "{{?" and "}}", the System log's "Application Popup"
record (event 26) of the system's message box in m4nevt's block, which
the system writes before m4nevt reads the log at some starts and not at
others. When the
batch stands still for 90 seconds, the screen is saved (box-<n>) and Enter
is sent, for a message box of the system's own that holds the start up;
the number of those answers is one more block. The guest
this script started is ended on every path, by its own process handle.

Exit code: 0 the output matched; 1 it did not; 2 anything else.
"""
import configparser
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

TREE = m.TREE
STARTUP = r'WINNT\Profiles\All Users\Start Menu\Programs\Startup\M4N4AUTO.BAT'


def config():
    ini = configparser.ConfigParser(interpolation=None)
    ini.read(os.path.join(HERE, 'nt4.ini'))
    path = os.environ.get('M4N_LOCAL')
    if not path or not os.path.isfile(path):
        m.die('set M4N_LOCAL to the local file (see the top of m4nqemu.py)')
    loc = configparser.ConfigParser(interpolation=None)
    loc.read(path)
    return ini, loc


def sha(b):
    return hashlib.sha256(b).hexdigest()


def variant(ini, name):
    if name not in ini or name.startswith('base ') or name == 'cells':
        m.die('no variant ' + name)
    return ini[name], ini['base ' + ini[name]['base']]


def cells(ini):
    return ini['cells']['order'].split()


def crlf(path):
    return m.read(path).replace('\n', '\r\n').encode('latin-1')


def blue(g, wdir):
    """True when the guest's screen is mostly the blue of a STOP screen."""
    p = os.path.join(wdir, 'blue.ppm')
    g.q.cmd('screendump', {'filename': p})
    d = open(p, 'rb').read()
    px = d.split(b'\n', 3)[3]
    n = len(px) // 3
    seen = blues = 0
    for i in range(0, n * 3, 3 * 97):
        seen += 1
        blues += px[i] < 60 and px[i + 1] < 60 and px[i + 2] > 120
    return blues * 2 > seen


def do_prep(ini, loc, name):
    s, b = variant(ini, name)
    base = loc['bases'].get(s['base'])
    if not base or not os.path.isfile(base):
        m.die('no base image for "%s" in the local file' % s['base'])
    os.makedirs(loc['local']['images'], exist_ok=True)
    out = os.path.join(loc['local']['images'], name + '.qcow2')
    if os.path.exists(out):
        m.die(out + ' exists: remove it to make it again')
    wdir = os.path.join(loc['local']['work'], name + '-prep')
    os.makedirs(wdir, exist_ok=True)
    before = sha(open(base, 'rb').read())
    raw = os.path.join(wdir, 'variant.raw')
    if os.path.exists(raw):
        os.remove(raw)
    qi = m.qemu_img(loc)
    r = subprocess.run([qi, 'convert', '-q', '-f', 'raw', '-O', 'raw', base, raw])
    if r.returncode:
        m.die('qemu-img could not copy the base')
    writes = [(STARTUP, crlf(os.path.join(HERE, 'guest-nt4', 'M4N4AUTO.BAT')))]
    media = loc['local'].get('nt4media', '')
    pairs = [(s[k], t) for k, t in (('hal', r'WINNT\system32\hal.dll'),
                                     ('kernel', r'WINNT\system32\ntoskrnl.exe')) if k in s]
    # the medium's own copies of the images Setup modified for a
    # uniprocessor system (their lock prefixes taken out), which the
    # multiprocessor kernel refuses (STOP c0000249, UP/MP image mismatch)
    pairs += [(f, 'WINNT\\system32\\' + f.lower()) for f in s.get('original', '').split()]
    for f, target in pairs:
        src = os.path.join(media, f)
        if not os.path.isfile(src):
            m.die('no file %s in nt4media' % f)
        writes.append((target, open(src, 'rb').read()))
    log = ['variant %s of base %s (sha256 %s)' % (name, s['base'], before)]
    v = m4nfat.Fat16(raw, write=True)
    try:
        for target, data in writes:
            old = None
            try:
                old = v.read(target)
            except m4nfat.FatError:
                pass
            v.write(target, data)
            back = v.read(target)
            if back != data:
                m.die('%s reads back other than written' % target)
            log.append('%s: %s -> %s (%d bytes)' % (target, sha(old) if old is not None else 'none',
                                                   sha(back), len(back)))
        for f in (r'WINNT\system32\hal.dll', r'WINNT\system32\ntoskrnl.exe', 'BOOT.INI'):
            log.append('now %s: sha256 %s' % (f, sha(v.read(f))))
    finally:
        v.close()
    r = subprocess.run([qi, 'convert', '-q', '-f', 'raw', '-O', 'qcow2', '-B', base, '-F', 'raw',
                        raw, out])
    if r.returncode:
        m.die('qemu-img could not make ' + out)
    os.remove(raw)
    after = sha(open(base, 'rb').read())
    if after != before:
        m.die('the base changed: %s, was %s' % (after, before))
    log.append('base unchanged (sha256 %s)' % after)
    # The variant's first logon is made here, in place, and the system shut
    # down by its own menu: a run is then never the first logon of the
    # account (at the first one, made on a run's overlay, the Startup
    # folder's batch did not run), and the variant's file system is left
    # clean. No transfer disk: M4N4AUTO.BAT finds none and does nothing.
    xfer = os.path.join(wdir, 'empty.img')
    m.fat_make(xfer)
    port = int(loc['local'].get('port', '48871'))
    if not m.port_free(port):
        m.die('port %d is in use' % port)
    g = None
    try:
        g = Guest(loc, s, b, int(s.get('cpus', '1')), out, xfer, wdir, port, 'prep')
        time.sleep(int(b.get('bootwait', '120')))
        g.shot('prep-boot')
        g.q.keys('ctrl', 'alt', 'delete')
        time.sleep(8)
        g.q.keys('ret')
        time.sleep(120)
        g.shot('prep-logon')
        if blue(g, wdir):
            m.die('the variant stopped at its first start: a STOP screen (see %s)' % wdir)
        g.q.keys('ret')             # the Welcome box
        time.sleep(5)
        g.q.keys('ctrl', 'esc')
        time.sleep(3)
        g.q.keys('u')               # Shut Down...
        time.sleep(5)
        g.q.keys('ret')             # "Shut down the computer?"
        time.sleep(90)
        g.shot('prep-shutdown')
        reset = 'RESET' in g.q.events
    finally:
        if g is not None:
            g.stop('prep ended')
    if reset:
        m.die('the variant restarted itself at its first start (see %s)' % wdir)
    log.append('first start and logon made in place, the system shut down from its menu '
               '(screens in %s)' % wdir)
    with open(os.path.join(loc['local']['images'], name + '.prep.txt'), 'w') as f:
        f.write('\n'.join(log) + '\n')
    print('\n'.join(log))
    return 0


def soak_cells(ini):
    """The cells that run msgsoak.exe against the legacy sample driver
    (roadmap Phase 8): each is a command list of guest-nt4, and its image
    is msgsmpl.sys."""
    return ini['cells'].get('soak', '').split()


def soak_list(cell):
    """The msgsoak command lines of a soak cell: the lines of
    guest-nt4/<CELL>.TXT that are neither empty nor comments."""
    path = os.path.join(HERE, 'guest-nt4', cell.upper() + '.TXT')
    return [l.strip() for l in m.read(path).split('\n') if l.strip() and not l.startswith('#')]


def transfer(loc, wdir, cell, token, read=False, keep=False, soak=False):
    d = os.path.join(wdir, 'xfer.img')
    m.fat_make(d)
    out = loc['local'].get('out', os.path.join(TREE, 'out'))
    nt4 = os.path.join(out, 'configs', 'nt4')
    files = [(os.path.join(nt4, f), f) for f in ('m4nload.exe', 'm4nevt.exe')]
    image = 'msgsmpl' if soak else cell
    if soak:
        # the classic sample driver and its 4.00 console
        files += [(os.path.join(out, 'samples', 'classic', 'msgsmpl.sys'), 'msgsmpl.sys'),
                  (os.path.join(out, 'samples', 'classic', 'msgsoak4.exe'), 'msgsoak.exe')]
    elif keep:
        # the legacy sample driver (design record 01, section 7.7) and the
        # classic build's 3.10 msgping.exe
        files += [(os.path.join(out, 'samples', 'classic', cell + '.sys'), cell + '.sys'),
                  (os.path.join(out, 'samples', 'classic', 'msgping.exe'), 'msgping.exe')]
    else:
        files.append((os.path.join(nt4, cell + '.sys'), cell + '.sys'))
    v = m4nfat.Fat16(d, write=True)
    try:
        v.write('M4N4RUN.BAT', crlf(os.path.join(HERE, 'guest-nt4', 'M4N4RUN.BAT')))
        v.write('M4NOUT.BAT', ('set TOKEN=%s\r\nset CELL=%s\r\nset LOADARG=%s\r\n'
                               % (token, image, 'soak' if soak else 'keep' if keep else 'read' if read else 'none')
                               ).encode('ascii'))
        if soak:
            # M4N4RUN.BAT calls M4NSOAK.BAT: for each command line its echo,
            # the command, and a call back for its exit code and output
            v.write('M4NSOAK.BAT', ''.join(
                'echo == %s >> COM1\r\nc:\\m4n\\%s > c:\\m4n\\t.txt 2>&1\r\ncall %%1\\M4N4RUN.BAT %%1 rcout\r\n'
                % (c, c) for c in soak_list(cell)).encode('ascii'))
        for p, f in files:
            if not os.path.isfile(p):
                m.die('no file %s (test\\build\\run.cmd nt4; for msgsmpl, src\\samples\\platform\\nt-legacy\\build.cmd '
                      'and src\\samples\\msgping\\build.cmd x86)' % p)
            v.write(f.upper(), open(p, 'rb').read())
    finally:
        v.close()
    return d


class Guest:
    """One QEMU process, started and ended here by its own handle."""

    def __init__(self, loc, s, b, cpus, disk, xfer, wdir, port, token, edu=False):
        self.wdir, self.token = wdir, token
        self.serial = os.path.join(wdir, 'serial.log')
        if os.path.exists(self.serial):
            os.remove(self.serial)
        smp = str(cpus)
        if cpus > 1 and s.get('smp') == 'sockets':
            smp = '%d,sockets=%d,cores=1,threads=1' % (cpus, cpus)
        machine = s.get('machine', b.get('machine', 'pc'))
        a = [loc['local']['qemu'], '-name', 'm4n-%s' % os.path.basename(wdir),
             '-machine', machine,
             '-accel', loc['local'].get('accel', 'tcg,thread=multi' if cpus > 1 else 'tcg'),
             '-cpu', s.get('cpu', b.get('cpu', 'pentium')), '-smp', smp, '-m', b.get('mem', '64'),
             '-vga', b.get('vga', 'std'), '-nic', 'none', '-display', 'none',
             '-rtc', 'base=localtime', '-qmp', 'tcp:127.0.0.1:%d,server=on,wait=off' % port,
             '-serial', 'file:' + self.serial, '-parallel', 'none']
        if machine.startswith('q35') or machine.startswith('pc-q35'):
            # the q35 guests' route (roadmap Q4, design record 09): an added
            # PIIX3 IDE controller at 0:30.0 holds both disks, as m4nqemu.py
            # gives the 2000 and XP guests; the ICH9's AHCI stays unused
            a += ['-drive', 'if=none,id=hd0,format=qcow2,file=' + disk,
                  '-device', 'piix3-ide,id=pide,bus=pcie.0,addr=0x1e',
                  '-device', 'ide-hd,drive=hd0,bus=pide.0,unit=0,bootindex=0',
                  '-drive', 'if=none,id=xf0,format=raw,file=' + xfer,
                  '-device', 'ide-hd,drive=xf0,bus=pide.1', '-boot', 'strict=on']
        else:
            a += ['-drive', 'if=ide,index=0,format=qcow2,file=' + disk,
                  '-drive', 'if=ide,index=1,format=raw,file=' + xfer, '-boot', 'c']
        if edu:
            # the test device of the legacy sample driver's cell (design
            # record 01, section 7.7), at 0:5.0 as on the 2000 and XP rows
            a += ['-device', 'edu,addr=05.0']
        if loc['local'].get('bios'):
            a += ['-L', loc['local']['bios']]
        with open(os.path.join(wdir, 'cmdline.txt'), 'w') as f:
            f.write(' '.join(a) + '\n')
        self.log = open(os.path.join(wdir, 'qemu.out'), 'wb')
        self.p = subprocess.Popen(a, stdout=self.log, stderr=subprocess.STDOUT,
                                  stdin=subprocess.DEVNULL, cwd=wdir)
        self.stopped = False
        self.q = None
        self.note('started pid %d qmp %d, %d cpu(s), launch %s' % (self.p.pid, port, cpus, token))
        try:
            self.q = m.Qmp(port)
        except BaseException:
            self.stop('not started')
            raise

    def note(self, text):
        with open(os.path.join(self.wdir, 'pids.txt'), 'a') as f:
            f.write(time.strftime('%Y-%m-%dT%H:%M:%S ') + text + '\n')

    def text(self):
        return m.read(self.serial)

    def shot(self, kind):
        self.q.cmd('screendump', {'filename': os.path.join(self.wdir, '%s-%s.png' % (kind, self.token)),
                                  'format': 'png'})

    def stop(self, why):
        if self.stopped:
            return
        self.stopped = True
        pid = self.p.pid
        try:
            if self.q is not None and self.p.poll() is None:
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
            self.log.close()
            self.note('stopped pid %d (%s): %s' % (
                pid, 'gone' if self.p.poll() is not None else 'STILL RUNNING', why))


def expected_path(name, cell):
    return os.path.join(HERE, 'expected', 'nt4-%s-%s.txt' % (name, cell))


def do_run(ini, loc, name, cell, port, timeout, nocompare):
    s, b = variant(ini, name)
    if cell not in cells(ini):
        m.die('no cell ' + cell)
    img = os.path.join(loc['local']['images'], name + '.qcow2')
    if not os.path.isfile(img):
        m.die('no variant image %s (m4nprobe.py prep %s)' % (img, name))
    want = None if nocompare else m.load_expected(expected_path(name, cell))
    wdir = os.path.join(loc['local']['work'], 'nt4-%s-%s' % (name, cell))
    os.makedirs(wdir, exist_ok=True)
    if not m.port_free(port):
        m.die('port %d is in use' % port)
    token = m.new_token()
    soak = cell in soak_cells(ini)
    xfer = transfer(loc, wdir, cell, token, cell in ini['cells'].get('read', '').split(),
                    cell in ini['cells'].get('keep', '').split(), soak)
    disk = os.path.join(wdir, 'disk.qcow2')
    if os.path.exists(disk):
        os.remove(disk)
    m.overlay(loc, img, disk)
    cpus = int(s.get('cpus', '1'))
    g = None
    text = ''
    state = 'none'
    try:
        g = Guest(loc, s, b, cpus, disk, xfer, wdir, port, token,
                  soak or cell in ini['cells'].get('keep', '').split())
        time.sleep(int(b.get('bootwait', '120')))
        g.shot('boot')
        tries = boxes = 0
        end = time.time() + timeout
        last, quiet = len(g.text()), time.time()
        while time.time() < end:
            state = m.frame(m.whole_lines(g.text()), token)[0]
            if state not in ('none', 'open') or g.p.poll() is not None:
                break
            if state == 'none' and tries < 3 and (tries == 0 or time.time() > nxt):
                # the logon: the dialog keeps the account's name, the password is blank
                g.q.keys('ctrl', 'alt', 'delete')
                time.sleep(8)
                g.q.keys('ret')
                tries += 1
                nxt = time.time() + 90
            now = len(g.text())
            if now != last:
                last, quiet = now, time.time()
            if state == 'open' and time.time() - quiet > (900 if soak else 90) and boxes < 4:
                # The batch has stood still: a start the system answers with
                # a message box of its own (a driver's missing entry point)
                # waits for its OK. The screen is kept, then Enter is sent.
                boxes += 1
                g.shot('box-%d' % boxes)
                g.q.keys('ret')
                quiet = time.time()
            time.sleep(3)
        time.sleep(3)
        text = g.text()
        g.shot('end')
        reset = 'RESET' in g.q.events
    finally:
        if g is not None:
            g.stop('run ended')
            with open(os.path.join(wdir, 'capture-%s.txt' % token), 'w') as f:
                f.write(text or g.text())
    if reset:
        m.die('%s %s: the guest restarted itself' % (name, cell))
    state, body, again = m.frame(text, token)
    if state != 'done':
        m.die('%s %s: no clean run: %s (see %s)' % (name, cell, state, wdir))
    # how many times the batch stood still and a message box was answered
    # (its screens are box-<n>-<token>.png), compared as one more block
    body = body + ['== (host) message boxes answered with Enter', 'rc=%d' % boxes]
    res = os.path.join(wdir, 'result.txt')
    with open(res, 'w') as f:
        f.write('\n'.join(body) + '\n')
    have = m.blocks(body)
    if nocompare:
        print('M4N nt4 %s %s: ended, nothing compared; result in %s' % (name, cell, res))
        print('\n'.join(body))
        return 0 if have else 1
    if have is None:
        print('M4N nt4 %s %s: DIFFERS: the output is not a list of command blocks' % (name, cell))
        return 1
    diff = m.compare(have, want)
    if diff is None:
        print('M4N nt4 %s %s: MATCH (%d blocks)' % (name, cell, len(want)))
        return 0
    print('M4N nt4 %s %s: DIFFERS: %s' % (name, cell, diff))
    print('\n'.join(body))
    return 1


def popup_open(lines):
    """The System log's "Application Popup" record of the system's message
    box (event 26, its line and the indented lines under it) in m4nevt's
    block, between "{{?" and "}}": the system writes it at some starts
    before m4nevt reads the log and at others not, so the comparison leaves
    it open, whole. Every other line is kept as it is."""
    out, inside, evt = [], False, False
    for l in lines:
        if l.startswith('== '):
            evt = l == '== m4nevt'
        record = evt and l.startswith('m4nevt: ') and not l.startswith('m4nevt:  ')
        if inside and (not l.startswith('m4nevt:  ') or record):
            out.append('}}')
            inside = False
        if record and l.startswith('m4nevt: Application Popup 26 '):
            out.append('{{?')
            inside = True
        out.append(l)
    return out


def do_expect(ini, loc, name, cell):
    s, b = variant(ini, name)
    res = os.path.join(loc['local']['work'], 'nt4-%s-%s' % (name, cell), 'result.txt')
    if not os.path.isfile(res):
        m.die('no result ' + res)
    # the binding probe (record 01, section 7.4): the number of waits its
    # thread took to arrive may vary from run to run; the rest is compared
    lines = [m.re.sub(r'^((?:again: )?bit \d+: status 00000000, on processor \d+ after )\d+( waits, )',
                      r'\1{n}\2', l)
             for l in m.read(res).split('\n') if l.strip()]
    if m.blocks(lines) is None:
        m.die('the result is not a list of command blocks: ' + res)
    lines = popup_open(lines)
    # msgping's latencies and clock rate (the legacy sample driver's cell,
    # design record 01, section 7.7), left open as m4nqemu.py leaves them
    lines = [m.re.sub(r'^(run \d+: latency ).*', r'\1*', l) for l in lines]
    # msgsoak's latencies, rates and load count (the soak cells), left open
    # as m4nqemu.py leaves them
    if cell in soak_cells(ini):
        lines = [m.soak_open(l) for l in lines]
    if 'hal' in s:
        how = ['# a switched installation: %s as system32\\hal.dll%s written over the installed'
               % (s['hal'], (' and %s as system32\\ntoskrnl.exe,' % s['kernel']) if 'kernel' in s else ''),
               '# files from the install medium%s;' % (
                   (', and the medium\'s own %s' % ', '.join(s['original'].split()))
                   if 'original' in s else '')]
    else:
        how = ['# the HAL and kernel its Setup installed;']
    head = ['# SPDX-License-Identifier: MPL-2.0',
            '# nt4-%s-%s: %s,' % (name, cell, b.get('system', s['base']))] + how + [
            '# machine %s, %s processor(s)%s. The output of m4nprobe.py run %s %s must be these'
            % (s.get('machine', b.get('machine', 'pc')), s.get('cpus', '1'),
               (', each a socket of its own' if s.get('smp') == 'sockets' else '')
               + (', -cpu %s' % s['cpu'] if 'cpu' in s else ''), name, cell),
            '# command blocks, line for line; "rc=" is the exit code of the block\'s command.',
            '# Made by m4nprobe.py expect from one run.']
    path = expected_path(name, cell)
    with open(path, 'w', newline='\r\n') as f:
        f.write('\n'.join(head + lines) + '\n')
    print('M4N expect nt4-%s-%s: %d lines' % (name, cell, len(lines)))
    return 0


def run_main():
    a = sys.argv[1:]
    opt = {'--port': None, '--timeout': '900'}
    nocompare = '--nocompare' in a
    a = [x for x in a if x != '--nocompare']
    for k in list(opt):
        if k in a:
            i = a.index(k)
            opt[k] = a[i + 1]
            del a[i:i + 2]
    if not a:
        m.die('no verb (see the top of this script)')
    ini, loc = config()
    port = int(opt['--port'] or loc['local'].get('port', '48871'))
    if a[0] == 'list' and len(a) == 1:
        for n in ini.sections():
            if not n.startswith('base ') and n != 'cells':
                print('%-10s base %-6s cpus %s' % (n, ini[n]['base'], ini[n].get('cpus', '1')))
        print('cells: ' + ' '.join(cells(ini)))
        return 0
    if a[0] == 'prep' and len(a) == 2:
        return do_prep(ini, loc, a[1])
    if a[0] == 'run' and len(a) == 3:
        return do_run(ini, loc, a[1], a[2], port, int(opt['--timeout']), nocompare)
    if a[0] == 'expect' and len(a) == 3:
        return do_expect(ini, loc, a[1], a[2])
    m.die('unknown verb or wrong arguments (see the top of this script)')


def main():
    try:
        return run_main()
    except m.Fail as e:
        print('m4nprobe: ' + str(e))
    except m4nfat.FatError as e:
        print('m4nprobe: ' + str(e))
    except KeyboardInterrupt:
        print('m4nprobe: interrupted')
    return 2


if __name__ == '__main__':
    sys.exit(main())

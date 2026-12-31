# SPDX-License-Identifier: MPL-2.0
"""selftest.py - checks of m4nqemu.py that need no guest: the framing of
one run, a reset of the guest as the launch's final failure, the comparison
by command block and by a block's alternative forms, the refusal of an
expected file that holds nothing, exit code 2 for a failure of the rig, and
what an error or an interruption leaves: no emulator running from the
moment its process exists, the launch's capture kept, the saved screens
named by the launch. The launches here are made with a stand-in for the
emulator and for its process, in a temporary directory.

  python selftest.py        exit code 0 when every check holds, else 1
"""
import configparser
import os
import shutil
import sys
import tempfile

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import m4nqemu as m  # noqa: E402
import m4ns3  # noqa: E402

OK = True


def check(name, cond):
    global OK
    OK = OK and bool(cond)
    print(('ok   ' if cond else 'FAIL ') + name)


def bad(state):
    return state not in ('done', 'open', 'none')


def refused(path):
    try:
        m.load_expected(path)
    except m.Fail:
        return True
    return False


# ---- the framing of one run

T = ("junk\nM4N start tok 1-2\nM4N from 1-2 x\n== a\nline 5\nrc=0\n== b\nRESULT PASS\nrc=0\n"
     "M4N again tok 9-9\nM4N from 9-9 y\nM4N done tok 1-2\n")
st, body, again = m.frame(T, 'tok')
check('one clean run is framed, the refused invocation counted', st == 'done' and len(body) == 6 and len(again) == 1)
check('output after the done marker is refused', bad(m.frame(T + "x\n", 'tok')[0]))
check('"M4N again" after the done marker is refused', bad(m.frame(T + "M4N again tok 8-8\n", 'tok')[0]))
check('"M4N from" after the done marker is refused', bad(m.frame(T + "M4N from 1-2 z\n", 'tok')[0]))
check('a second done marker is refused', bad(m.frame(T + "M4N done tok 1-2\n", 'tok')[0]))
check('a done marker of another id is refused', bad(m.frame(T.replace('M4N done tok 1-2', 'M4N done tok 3-3'), 'tok')[0]))
check('a second start is refused', bad(m.frame(T + "M4N start tok 4-4\n", 'tok')[0]))
check('a second start before the done marker is refused',
      bad(m.frame(T.replace('M4N again tok 9-9\nM4N from 9-9 y', 'M4N start tok 9-9'), 'tok')[0]))
check('a marker of another launch is refused', bad(m.frame("M4N start zzz 1-1\n", 'tok')[0]))
check('a lock that does not hold is refused', bad(m.frame("M4N guard: x\n", 'tok')[0]))
check('no start marker: not started', m.frame("junk\n", 'tok')[0] == 'none')
check('a start with no done: not ended', m.frame("M4N start tok 1-2\n== a\n", 'tok')[0] == 'open')
for name, old, new in (
        ('a start marker with a field too many', 'M4N start tok 1-2', 'M4N start tok 1-2 more'),
        ('a done marker with a field too many', 'M4N done tok 1-2', 'M4N done tok 1-2 more'),
        ('an again marker with a field too many', 'M4N again tok 9-9', 'M4N again tok 9-9 more'),
        ('a start marker with a field too few', 'M4N start tok 1-2', 'M4N start tok'),
        ('a marker whose id is not two numbers', 'M4N again tok 9-9', 'M4N again tok nine'),
        ('an id used by two invocations', 'M4N again tok 9-9', 'M4N again tok 1-2'),
        ('a "from" line of an invocation that is not there', 'M4N from 9-9 y', 'M4N from 7-7 y'),
        ('a second "from" line of one invocation', 'M4N from 9-9 y', 'M4N from 1-2 y'),
        ('a line of the batch that is no marker', 'M4N again tok 9-9\nM4N from 9-9 y', 'M4N other tok 9-9'),
        ('a line of the batch in a command\'s output', 'line 5', 'M4N line 5')):
    check(name + ' is refused', old in T and bad(m.frame(T.replace(old, new, 1), 'tok')[0]))
check('a line cut short by a reading in the middle of it is not taken',
      m.frame(m.whole_lines("M4N start tok 1-2\n== a\nrc=0\nM4N done tok 1-"), 'tok')[0] == 'open')

# ---- a reset is the launch's final failure

check('no reset: the capture decides', m.outcome(False, 'done', T, 'tok')[0] == 'done')
check('a reset beside a completed frame is a reset', m.outcome(True, 'done', T, 'tok')[0] == m.RESTART)
check('a reset that ended the wait stays one when the frame completes later',
      m.outcome(False, m.RESTART, T, 'tok')[0] == m.RESTART)
check('a wait that ended on a framing error is not mended by an open capture',
      bad(m.outcome(False, 'the batch started twice', "M4N start tok 1-2\n", 'tok')[0]))


class Step:
    """What the stand-in emulator shows at one moment."""

    def __init__(self, text, reset=False, error=None, off=False):
        self.text, self.reset, self.error, self.off = text, reset, error, off


class FakeGuest:
    """Stands for m.Guest: the output and the reset reports of a script of
    steps. Each question about a reset answers from the current step and
    moves to the next; the last step stays."""
    steps = []
    token = ''
    made = []
    later = []      # the steps of the guests made after the first, in turn

    def __init__(self, *a, **k):
        if FakeGuest.made and FakeGuest.later:
            self.steps = FakeGuest.later.pop(0)
        self.before = k.get('before', '')
        self.dbg = os.path.join(a[6], 'debug.log') if len(a) > 6 else ''
        self.n = 0
        self.reset = False
        self.stops = []
        self.shots = []
        self.layout = 'qwerty'
        self.p = self
        self.q = self
        FakeGuest.made.append(self)

    def poll(self):
        return 0 if self.steps[self.n].off else None

    def keys(self, *codes):
        pass

    def text(self):
        return self.before + self.steps[self.n].text.replace('tok', FakeGuest.token)

    def restarted(self):
        step = self.steps[self.n]
        self.n = min(self.n + 1, len(self.steps) - 1)
        if step.error:
            # once: the question that broke; the object's own later
            # questions fail quietly, as the real one's do
            err, step.error = step.error, None
            raise err
        self.reset = self.reset or step.reset
        return self.reset

    def shot(self, kind='screen', n=None):
        self.shots.append(kind)

    def stop(self, why, powerdown=False):
        self.stops.append(why)


def fake_stage(img, loc, image, wdir, prep, token='none'):
    FakeGuest.token = token
    return wdir


D = tempfile.mkdtemp()
os.makedirs(os.path.join(D, 'img'))
open(os.path.join(D, 'img', 'xp-halmacpi.qcow2'), 'w').close()
with open(os.path.join(D, 'local.ini'), 'w') as o:
    o.write('[local]\nqemu = none\nimages = %s\nwork = %s\n[bases]\n'
            % (os.path.join(D, 'img'), os.path.join(D, 'work')))
real = (m.Guest, m.stage, m.overlay, m.port_free, m.time.sleep)


def launch(steps, *more, image='xp-halmacpi', cpus='1', later=()):
    """One launch of "run xp-halmacpi 1" (or of another image) with the
    stand-in; its exit code. later: the steps of the guests started after
    the first in the same launch."""
    FakeGuest.steps, FakeGuest.made, FakeGuest.later = steps, [], list(later)
    m.Guest, m.stage, m.overlay, m.port_free = FakeGuest, fake_stage, lambda *a: None, lambda p: True
    m.time.sleep = lambda s: None
    os.environ['M4N_LOCAL'] = os.path.join(D, 'local.ini')
    sys.argv = ['m4nqemu.py', 'run', image, cpus, '--timeout', '30'] + list(more)
    try:
        return m.main()
    finally:
        m.Guest, m.stage, m.overlay, m.port_free, m.time.sleep = real
        os.environ.pop('M4N_LOCAL', None)


OPEN = "M4N start tok 1-2\nM4N from 1-2 x\n== a\n"
check('a launch whose one run ends clean: exit code 0', launch([Step(T)], '--nocompare') == 0)
check('the guest of that launch was ended', FakeGuest.made and FakeGuest.made[0].stops)
check('a reset with the completed frame already there: exit code 2',
      launch([Step(T, True)], '--nocompare') == 2)
check('completion first, a reset before the last capture: exit code 2',
      launch([Step(T), Step(T, True)], '--nocompare') == 2)
check('a reset first, the completed frame arriving after it: exit code 2',
      launch([Step(OPEN, True), Step(T)], '--nocompare') == 2)
check('a reset first, reported no more afterwards, the frame completed: exit code 2',
      launch([Step(OPEN, True), Step(T, False), Step(T, False)], '--nocompare') == 2)
check('a reset and no output at all: exit code 2', launch([Step('', True)], '--nocompare') == 2)
check('output after the done marker: exit code 2', launch([Step(T + "x\n")], '--nocompare') == 2)
check('"M4N again" after the done marker: exit code 2',
      launch([Step(T + "M4N again tok 8-8\n")], '--nocompare') == 2)
check('a marker with a field too many: exit code 2',
      launch([Step(T.replace('M4N done tok 1-2', 'M4N done tok 1-2 more'))], '--nocompare') == 2)
check('a run that does not end: exit code 2', launch([Step(OPEN)], '--nocompare') == 2)

# ---- no Esc once the batch has started


class LateStart(FakeGuest):
    """The batch's start marker arrives between the reading at the top of
    the wait's loop and the moment an Esc is due."""

    def __init__(self, after):
        FakeGuest.__init__(self)
        self.reads, self.after, self.sent = 0, after, []

    def text(self):
        self.reads += 1
        return OPEN if self.reads > self.after else ''

    def restarted(self):
        return False

    def keys(self, *codes):
        self.sent.append(codes)


m.time.sleep = lambda s: None
lg = LateStart(3)
m.wait_run(lg, 'tok', 0.2, esc_every=0)
check('the batch starts just before an Esc is due: no key is sent', lg.reads > 3 and lg.sent == [])
lg = LateStart(10 ** 9)
m.wait_run(lg, 'tok', 0.2, esc_every=0)
check('the batch has not started: Esc is sent', ('esc',) in lg.sent)
m.time.sleep = real[4]

# ---- what a launch leaves when an error ends it

WORK = os.path.join(D, 'work', 'xp-halmacpi-1')


def captures(end):
    return [n for n in os.listdir(WORK) if n.startswith('capture-') and n.endswith(end)]


before = len(captures('.txt'))
rc = launch([Step(OPEN, error=RuntimeError('the stand-in fails'))], '--nocompare')
kept = [n for n in captures('-error.txt') if FakeGuest.token in n]
check('an error in the middle of a launch: exit code 2', rc == 2)
check('the guest of that launch was ended', FakeGuest.made and FakeGuest.made[0].stops)
check('its capture is kept, under the launch\'s token, and holds what was written until then',
      len(kept) == 1 and len(captures('.txt')) == before + 1
      and ('M4N start %s 1-2' % FakeGuest.token) in open(os.path.join(WORK, kept[0])).read())
FakeGuest.steps = [Step(OPEN, error=KeyboardInterrupt())]
before = len(captures('.txt'))
check('an interruption in the middle of a launch: exit code 2, the guest ended, the capture kept',
      launch(FakeGuest.steps, '--nocompare') == 2 and FakeGuest.made[0].stops
      and len(captures('.txt')) == before + 1)

# ---- the emulator's process, from the moment it exists


class FakeProc:
    """Stands for the emulator's process: alive until it is killed."""
    made = []

    def __init__(self, *a, **k):
        self.pid = 4242
        self.dead = False
        FakeProc.made.append(self)

    def poll(self):
        return 0 if self.dead else None

    def wait(self, timeout=None):
        if not self.dead:
            raise m.subprocess.TimeoutExpired('emulator', timeout)
        return 0

    def kill(self):
        self.dead = True


class FakeQmp:
    def __init__(self, port):
        self.events = []
        self.sent = []

    def cmd(self, name, args=None):
        self.sent.append((name, args))
        return {}


IMG = configparser.ConfigParser(interpolation=None)
IMG.read_string('[base b]\nmachine = pc\n[x]\nbase = b\n')
LOC = configparser.ConfigParser(interpolation=None)
LOC.read_string('[local]\nqemu = none\n')
GD = os.path.join(D, 'g', 'x-1')
os.makedirs(GD)


def construct(token, note=None, qmp=FakeQmp):
    """m.Guest's constructor with a stand-in process; returns (what it
    raised or the object, the process)."""
    FakeProc.made = []
    keep = (m.subprocess.Popen, m.Qmp, m.Guest.note)
    m.subprocess.Popen, m.Qmp = FakeProc, qmp
    if note:
        m.Guest.note = note
    try:
        return m.Guest(IMG, LOC, 'x', 1, 'disk', GD, GD, 1, False, token), FakeProc.made[0]
    except BaseException as x:     # noqa: the checks look at what it was
        return x, FakeProc.made[0]
    finally:
        m.subprocess.Popen, m.Qmp, m.Guest.note = keep


def raiser(x):
    def f(*a, **k):
        raise x
    return f


first = []


def note_fails_once(self, text):
    # the first write after the process exists fails; the later ones do not
    if not first:
        first.append(text)
        raise OSError('the list of processes cannot be written')


r, p = construct('aaaaaaaa', note=note_fails_once)
check('the first write after the process exists fails: the process is ended, exit code 2\'s error',
      isinstance(r, m.Fail) and p.dead)
r, p = construct('aaaaaaaa', qmp=raiser(OSError('no connection')))
check('no connection to the emulator: the process is ended', isinstance(r, m.Fail) and p.dead)
r, p = construct('aaaaaaaa', qmp=raiser(KeyboardInterrupt()))
check('an interruption while connecting: the process is ended, the interruption goes on',
      isinstance(r, KeyboardInterrupt) and p.dead)
r, p = construct('aaaaaaaa', note=raiser(KeyboardInterrupt()))
check('an interruption in the first write: the process is ended', isinstance(r, KeyboardInterrupt) and p.dead)


def kept_in(token, word):
    """The -error captures of a launch's token in the guest's directory
    that hold the word."""
    out = []
    for n in os.listdir(GD):
        if n.startswith('capture-') and n.endswith('-%s-error.txt' % token):
            with open(os.path.join(GD, n)) as o:
                if word in o.read():
                    out.append(n)
    return out


with open(os.path.join(GD, 'serial.log'), 'w') as o:
    o.write('written before\n')
r, p = construct('cccccccc', qmp=raiser(OSError('no connection')))
check('no connection to the emulator: the launch that ended in its start leaves a capture with the reason',
      isinstance(r, m.Fail) and p.dead and len(kept_in('cccccccc', 'no connection')) == 1)
r, p = construct('dddddddd', qmp=raiser(KeyboardInterrupt()))
check('an interruption while connecting leaves a capture too',
      isinstance(r, KeyboardInterrupt) and p.dead and len(kept_in('dddddddd', 'KeyboardInterrupt')) == 1)
keep_popen = m.subprocess.Popen
m.subprocess.Popen = raiser(OSError('no such emulator'))
try:
    m.Guest(IMG, LOC, 'x', 1, 'disk', GD, GD, 1, False, 'eeeeeeee')
    r = None
except BaseException as x:     # noqa: the check looks at what it was
    r = x
finally:
    m.subprocess.Popen = keep_popen
check('a process that cannot be started: the error goes on, and the launch leaves a capture with the reason',
      isinstance(r, OSError) and len(kept_in('eeeeeeee', 'no such emulator')) == 1)
keep_kc = m.keep_capture
m.keep_capture = raiser(OSError('the capture cannot be written'))
r, p = construct('ffffffff', qmp=raiser(OSError('no connection')))
m.keep_capture = keep_kc
check('a capture that cannot be written there changes nothing: the process is ended, the first error reported',
      isinstance(r, m.Fail) and 'no connection' in str(r) and p.dead)
g1, p1 = construct('aaaaaaaa')
g2, p2 = construct('bbbbbbbb')
check('a guest that starts is left running until it is stopped', isinstance(g1, m.Guest) and not p1.dead)
names = [g1.shot(), g1.shot('answer', 1), g2.shot(), g2.shot('answer', 1)]
check('the screens of two launches have the launch\'s token in their names, and no name twice',
      len(set(names)) == 4 and all('aaaaaaaa' in n for n in names[:2])
      and all('bbbbbbbb' in n for n in names[2:])
      and [a['filename'] for c, a in g1.q.sent if c == 'screendump'] == [os.path.join(GD, n) for n in names[:2]])
g1.stop('test')
g2.stop('test')
check('stop ends the process, and may be called again', p1.dead and p2.dead and g1.stop('again') is None)

# ---- the comparison

h = m.blocks(body)
w = m.expected_blocks(['== a', 'line *', 'rc=0', '== b', 'RESULT PASS', 'rc=0'])


def e(*lines):
    return m.expected_blocks(list(lines))


check('equal blocks match, "*" standing for a field', m.compare(h, w) is None)
check('another verdict differs', m.compare(h, e('== a', 'line *', 'rc=0', '== b', 'RESULT FAIL', 'rc=0')))
check('another exit code differs', m.compare(h, e('== a', 'line *', 'rc=1', '== b', 'RESULT PASS', 'rc=0')))
check('an unexpected line differs', m.compare(m.blocks(['== a', 'line 5', 'error: x', 'rc=0']), e('== a', 'line *', 'rc=0')))
check('a missing line differs', m.compare(m.blocks(['== a', 'rc=0']), e('== a', 'line *', 'rc=0')))
check('a missing command differs', m.compare(h, w[:1]))
check('a command too many differs', m.compare(h + h, w))
check('another command differs', m.compare(m.blocks(['== c', 'rc=0']), e('== a', 'rc=0')))
check('a command header twice is no list of blocks', m.blocks(['== a', '== a', 'x', 'rc=0']) is None)
check('a line before the first command is no list of blocks', m.blocks(['x', '== a', 'rc=0']) is None)
check('a block without its exit code is no list of blocks', m.blocks(['== a', 'b']) is None)
check('a block with two exit codes is no list of blocks', m.blocks(['== a', 'rc=0', 'rc=0']) is None)
check('"{n}" stands for a number', m.matches('clock {n} and {n} counts/s', 'clock 12 and 345 counts/s'))
check('"{n}" stands for nothing else', not m.matches('sent {n}', 'sent many') and not m.matches('sent {n}', 'sent '))

# ---- a block's alternative forms (the refusal files)

A = ['== p', 'head'] + ['{{'] + m.FALLBACK_FORMS[0] + ['||'] + m.FALLBACK_FORMS[1] + ['}}']
wa = m.expected_blocks(A)
ROUTE = ['run 1: route INTx fallback', 'run 1: vector 3ah, IRQL 17, affinity 00000001, run on processor 0']
PASS = ['== p', 'head'] + ROUTE + ['run 1: sent 1000, delivered 1000, lost 0, duplicate 0, late 0',
        "run 1: routine entries 1000, with the device's cause 1000, without 0",
        'run 1: latency min 0.9 avg 1.4 max 219.4 us (clock 2994643693 counts/s)'] + m.FALLBACK_REST + [
        'RESULT FALLBACK PASS', 'rc=4']
LOST = ['== p', 'head'] + ROUTE + ['run 1: sent 1, delivered 0, lost 1, duplicate 0, late 0',
        "run 1: routine entries 0, with the device's cause 0, without 0",
        'run 1: latency not measured (clock 2991826865 and 2994818145 counts/s)'] + m.FALLBACK_REST + [
        'RESULT FAIL', 'rc=1']


def swap(lines, old, new):
    return m.blocks([new if l == old else l for l in lines])


check('a block with two forms is two blocks', wa is not None and len(wa) == 1 and len(wa[0]) == 2)
check('the fallback that took every trigger is one form', m.compare(m.blocks(PASS), wa) is None)
check('the fallback that lost the first trigger is the other', m.compare(m.blocks(LOST), wa) is None)
check('a fallback verdict requires the INTx route', m.compare(swap(PASS, ROUTE[0], 'run 1: route own line'), wa))
check('the passing counts with the verdict FAIL are no form', m.compare(swap(PASS, 'RESULT FALLBACK PASS', 'RESULT FAIL'), wa))
check('the passing counts with exit code 1 are no form', m.compare(swap(PASS, 'rc=4', 'rc=1'), wa))
check('the lost trigger with the verdict FALLBACK PASS is no form', m.compare(swap(LOST, 'RESULT FAIL', 'RESULT FALLBACK PASS'), wa))
check('the lost trigger with exit code 4 is no form', m.compare(swap(LOST, 'rc=1', 'rc=4'), wa))
check('the lost trigger with exit code 0 is no form', m.compare(swap(LOST, 'rc=1', 'rc=0'), wa))
check('the verdict PASS is no form', m.compare(swap(PASS, 'RESULT FALLBACK PASS', 'RESULT PASS'), wa))
check('other counts are no form', m.compare(swap(
    LOST, 'run 1: sent 1, delivered 0, lost 1, duplicate 0, late 0',
    'run 1: sent 1000, delivered 999, lost 1, duplicate 0, late 0'), wa))
check('a line before the forms still has to match', m.compare(swap(PASS, 'head', 'tail'), wa))
for name, lines in (('a group that is not closed', ['== a', '{{', 'x', '||', 'rc=0']),
                    ('a group of one form', ['== a', '{{', 'rc=0', '}}']),
                    ('a group with an empty form', ['== a', '{{', 'rc=0', '||', '}}']),
                    ('a group inside a group', ['== a', '{{', '{{', 'rc=0', '||', 'rc=1', '}}', '}}']),
                    ('a form that is no block', ['== a', '{{', 'rc=0', '||', 'x', '}}'])):
    check(name + ' is no expected block', m.expected_blocks(lines) is None)

# ---- a run of lines that may be there or not (the NT 4.0 load probe's
# ---- System log record of the system's message box)

O = m.expected_blocks(['== e', 'a', '{{?', 'p', 'q', '}}', 'b', 'rc=0'])
check('an optional run is two forms, with it and without it',
      O is not None and len(O[0]) == 2 and m.compare(m.blocks(['== e', 'a', 'p', 'q', 'b', 'rc=0']), O) is None
      and m.compare(m.blocks(['== e', 'a', 'b', 'rc=0']), O) is None)
check('an optional run is whole: part of it differs', m.compare(m.blocks(['== e', 'a', 'p', 'b', 'rc=0']), O))
check('an optional run is in its place: after the next line it differs',
      m.compare(m.blocks(['== e', 'a', 'b', 'p', 'q', 'rc=0']), O))
check('an optional run still needs the lines around it', m.compare(m.blocks(['== e', 'a', 'p', 'q', 'rc=0']), O))
for name, lines in (('an empty optional run', ['== a', '{{?', '}}', 'rc=0']),
                    ('an optional run with two forms', ['== a', '{{?', 'x', '||', 'y', '}}', 'rc=0']),
                    ('an optional run not closed', ['== a', '{{?', 'x', 'rc=0']),
                    ('an optional run inside a group', ['== a', '{{', '{{?', 'x', '}}', 'rc=0', '||', 'rc=1', '}}'])):
    check(name + ' is no expected block', m.expected_blocks(lines) is None)

import m4nprobe  # noqa: E402
EVT = ['== m4nload x', 'm4nload: start: error 127', 'rc=1', '== m4nevt',
       'm4nevt: EventLog 6005 type 4 category 0', 'm4nevt:   text: The Event log service was started.',
       'm4nevt: Application Popup 26 type 4 category 0', 'm4nevt:   text: Application popup: box',
       'm4nevt:   string 1: box', 'm4nevt: Service Control Manager 7000 type 1 category 0',
       'm4nevt:   string 2: %%127', 'rc=0']
PO = m4nprobe.popup_open(EVT)
check("m4nprobe's expect leaves the Application Popup record open, whole, and nothing else",
      PO == EVT[:6] + ['{{?'] + EVT[6:9] + ['}}'] + EVT[9:])
POW = m.expected_blocks(PO)
NOPOP = EVT[:6] + EVT[9:]
check('nt4 m4nevt: the run with the record and the run without it both match',
      m.compare(m.blocks(EVT), POW) is None and m.compare(m.blocks(NOPOP), POW) is None)
check('nt4 m4nevt: a missing 7000 record still differs, with or without the popup',
      m.compare(m.blocks(EVT[:9] + ['rc=0']), POW) and m.compare(m.blocks(EVT[:6] + ['rc=0']), POW))
check('nt4 m4nevt: another popup text still differs',
      m.compare(m.blocks([l.replace('popup: box', 'popup: other') for l in EVT]), POW))
check('nt4: a popup line outside m4nevt is not left open',
      m4nprobe.popup_open(['== x', 'm4nevt: Application Popup 26 type 4 category 0', 'rc=0'])
      == ['== x', 'm4nevt: Application Popup 26 type 4 category 0', 'rc=0'])
HPM = m.load_expected(m4nprobe.expected_path('halmps', 'm4nprb'))
# the probe is the legacy build as it is since 2026-11-22: it starts, the
# system shows no box, and no record is left open (the open record's own
# checks are the made-up ones above)
check("nt4-halmps-m4nprb: the expected file has its four blocks, each in one form",
      len(HPM) == 4 and all(len(b) == 1 for b in HPM))

for image in ('w2k-hal-q35', 'xp-hal-q35'):
    blk = m.load_expected(m.expected_path(image, 1))
    two = [b for b in blk if len(b) > 1]
    with open(m.expected_path(image, 1)) as o:
        text = o.read()
    check('%s: the three fallback blocks have the two forms and no free field for counts, verdict or exit code'
          % image, len(two) == 3 and all(len(b) == 2 for b in two) and 'RESULT *' not in text
          and 'rc=*' not in text and 'sent *' not in text and 'entries *' not in text)

# ---- how an image's processors are offered, its command list, its files
# ---- and its debug console

check('one processor is offered as the count alone, whatever the image says',
      m.smp_arg({}, 1) == '1' and m.smp_arg({'smp': 'sockets'}, 1) == '1')
check('two processors are the count alone unless the image asks for sockets',
      m.smp_arg({}, 2) == '2' and m.smp_arg({'smp': 'cores'}, 2) == '2')
check('smp = sockets: a socket for each processor',
      m.smp_arg({'smp': 'sockets'}, 2) == '2,sockets=2,cores=1,threads=1')
try:
    m.smp_arg({'smp': 'threads'}, 2)
    check('another value of smp is refused', False)
except m.Fail:
    check('another value of smp is refused', True)
real_ini = configparser.ConfigParser(interpolation=None)
real_ini.read(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'images.ini'))
# the rows added for the lifecycle cells: the test filter's (-fsm, -fmt,
# -fpw), and the lifecycle and hibernation rows of the installed images
FILTER = sorted(n for n in real_ini.sections() if n.endswith(('-fsm', '-fmt', '-fpw')))
# the filter's third round: the test driver's set-power to D0 (-fd0) and a
# removal query while the samples' driver keeps its connection asleep (-fkq),
# on the three multiprocessor ACPI images
ROUND3 = sorted(n for n in real_ini.sections() if n.endswith(('-fd0', '-fkq')))
# the rows of the roadmap's questions Q3, Q15, Q16 and Q14: -irq on every
# APIC-mode image, XP x64 and Server 2003 x64; the removal rows -gone, -glate and -dark
# (behind a PCI Express port) and -eject and -ejlate (on the i440FX root
# bus), which have the test filter too; -quar and -qdev
PORTED = sorted(n for n in real_ini.sections() if n.endswith(('-gone', '-glate', '-dark')))
REMOVAL = sorted(PORTED + [n for n in real_ini.sections() if n.endswith(('-eject', '-ejlate'))])
QROWS = sorted(n for n in real_ini.sections() if n.endswith(('-irq', '-quar', '-qdev'))) + REMOVAL
# the rows of the binding probe (design record 01, section 7.4), on 2000 and XP
BIND = sorted(n for n in real_ini.sections() if n.endswith('-bind'))
# the rows of the legacy build's thread legs (design record 01, section 7.5)
LEGACY = sorted(n for n in real_ini.sections() if n.endswith('-legacy'))
# the rows of roadmap Phase 8 beside the first msgsoak rows (which are the
# ACPI Multiprocessor HAL's and XP x64's with two processors, and Server 2003
# x64's as XP x64's): the soaks on the other images
SOAK1 = ('xp-halmacpi', 'w2k-halmacpi', 'xpx64-hal', 'ws2003x64-hal')
PHASE8 = sorted(n for n in real_ini.sections()
                if n.endswith(('-soak', '-soak-s4', '-soak-s4k', '-soak-long'))
                and real_ini[n].get('prepared') not in SOAK1)
# the two readings of Q3 that close Phase 2 (design record 01, section 2)
Q3ROWS = sorted(n for n in real_ini.sections() if n.endswith('-q3'))
# Phase 8's two drivers on 2000 installed on halapic.dll, its adapter moved
# behind a PCI bridge (design record 02, section 6.5)
SOAK2 = ['w2k-halapic-inst-soak2']
LATER = FILTER + QROWS + BIND + LEGACY + PHASE8 + Q3ROWS + SOAK2 + sorted(n for n in real_ini.sections()
                                                         if '-inst-' in n and n.endswith(('-life', '-rebal', '-s4')))
SOCKETS = ['w2k-halmps-inst', 'w2k-halmps-inst-high', 'xp-halmps', 'xp-halmps-high',
           'xp-halmps-inst', 'xp-halmps-inst-high']
check("images.ini: the halmps images of XP, switched and installed, and the installed one of 2000 "
      "offer sockets, with their -high rows, and no other image does",
      sorted(n for n in real_ini.sections() if 'smp' in real_ini[n] and n not in LATER) == SOCKETS
      and all(real_ini[n]['smp'] == 'sockets' for n in SOCKETS))
check("images.ini: a row added on another's prepared image offers its processors as that image does",
      all(real_ini[n].get('smp') == real_ini[real_ini[n]['prepared']].get('smp') for n in LATER))
INST = sorted(n for n in real_ini.sections() if not n.startswith('base ')
              and real_ini[n]['base'].startswith(('xpi-', 'w2ki-')))
check("images.ini: an image on an installed base names no HAL to switch to: its preparation changes no start entry",
      len([n for n in INST if n not in LATER]) == 22
      and not any(k in real_ini[n] for n in INST for k in ('hal', 'halsrc', 'kernel', 'kernelsrc'))
      and all('-inst' in n for n in INST)
      and not any('-inst' in n for n in real_ini.sections() if n not in INST))
GUEST = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'guest')


def list_of(n):
    with open(os.path.join(GUEST, real_ini[n]['cmds'])) as o:
        return o.read()


check("images.ini: the test filter's rows are three for each of twenty images, each on the prepared image of "
      "its row with that row's machine keys, a command list and a debug console",
      len(FILTER) == 60 and all(
          real_ini[n]['prepared'] == n[:-4] and 'cmds' in real_ini[n] and 'console' in real_ini[n]
          and all(real_ini[n].get(k) == real_ini[n[:-4]].get(k)
                  for k in ('base', 'hal', 'halsrc', 'kernel', 'kernelsrc', 'acpi', 'machine', 'out', 'ports'))
          for n in FILTER))
COHORT = ['xp-halmacpi', 'xp-halaacpi', 'xp-halmps', 'xp-halapic', 'xp-hal', 'xp-halacpi',
          'w2k-halmacpi', 'w2k-halaacpi', 'w2k-halmps', 'w2k-halapic', 'w2k-hal', 'w2k-halacpi', 'xpx64-hal',
          'ws2003x64-hal',
          'xp-halaacpi-inst', 'xp-halmps-inst', 'xp-halapic-inst', 'xp-hal-inst', 'xp-halacpi-inst',
          'w2k-halmps-inst']
check("images.ini: the test filter's rows are those of the twenty images they were run on, and the two "
      "uniprocessor installations of 2000 and the diagnostic starts have neither a filter row nor a lifecycle row",
      sorted(set(real_ini[n]['prepared'] for n in FILTER)) == sorted(COHORT)
      and not any(real_ini[n]['prepared'].startswith(('w2k-halaacpi-inst', 'w2k-halapic-inst'))
                  for n in LATER if n not in QROWS + PHASE8 + Q3ROWS + SOAK2))
check('images.ini: the test filter is staged by its own rows and the removal rows and by no other, and only '
      'their lists name its program',
      all('out:m4nflt/m4nflt.sys' in real_ini[n]['stage'].split() and 'out:m4nflt/m4nfltc.exe' in real_ini[n]['stage'].split()
          and 'm4nfltc ' in list_of(n) for n in FILTER + REMOVAL + ROUND3)
      and not any('m4nflt.sys' in real_ini[n].get('stage', '') or 'm4nfltc' in real_ini[n].get('stage', '')
                  or ('cmds' in real_ini[n] and 'm4nfltc' in list_of(n))
                  for n in real_ini.sections() if n not in FILTER + REMOVAL + ROUND3))
check("images.ini: the filter's third round is -fd0 (the test driver, its debug console at E9h) and -fkq (the "
      "samples' driver, its trace at 403h) on XP and 2000 on halmacpi.dll and XP x64, each on its prepared image "
      "with that image's machine keys and two processors",
      ROUND3 == sorted(i + k for i in ('xp-halmacpi', 'w2k-halmacpi', 'xpx64-hal') for k in ('-fd0', '-fkq'))
      and all(real_ini[n]['prepared'] == n[:n.rfind('-')] and real_ini[n]['cpus'] == '2'
              and real_ini[n]['cmds'] == {'-fd0': 'M4NFD0.TXT', '-fkq': 'M4NFKQ.TXT'}[n[n.rfind('-'):]]
              and real_ini[n]['console'] == {'-fd0': 'e9', '-fkq': '403'}[n[n.rfind('-'):]]
              and all(real_ini[n].get(k) == real_ini[real_ini[n]['prepared']].get(k)
                      for k in ('base', 'hal', 'halsrc', 'kernel', 'kernelsrc', 'acpi', 'machine', 'ports', 'yes'))
              for n in ROUND3))
IRQ = ['xp-halmacpi', 'xp-halaacpi', 'xp-halmps', 'xp-halapic', 'w2k-halmacpi', 'w2k-halaacpi', 'w2k-halmps',
       'w2k-halapic', 'xpx64-hal', 'ws2003x64-hal', 'xp-halaacpi-inst', 'xp-halmps-inst', 'xp-halapic-inst',
       'w2k-halmps-inst',
       'w2k-halaacpi-inst', 'w2k-halapic-inst']
CMDS = {'-irq': 'M4NIRQ.TXT', '-gone': 'M4NGONE.TXT', '-glate': 'M4NGLATE.TXT', '-dark': 'M4NDARK.TXT',
        '-eject': 'M4NEJECT.TXT', '-ejlate': 'M4NEJLAT.TXT', '-quar': 'M4NQUAR.TXT', '-qdev': 'M4NQDEV.TXT'}


def kind(n):
    return n[n.rfind('-'):]


check("images.ini: the rows of Q3, Q15, Q16 and Q14 are each on the prepared image of their row, with that row's "
      "machine keys and its most processors, their command list and a debug console at E9h",
      len(QROWS) == 35 and all(
          real_ini[n]['prepared'] == n[:-len(kind(n))] and real_ini[n]['cmds'] == CMDS[kind(n)]
          and real_ini[n]['console'] == 'e9'
          and real_ini[n]['cpus'] == max(real_ini[n[:-len(kind(n))]]['cpus'].split(), key=int)
          and all(real_ini[n].get(k) == real_ini[real_ini[n]['prepared']].get(k)
                  for k in ('base', 'hal', 'halsrc', 'kernel', 'kernelsrc', 'acpi', 'machine', 'out', 'ports',
                            'smp', 'yes'))
          for n in QROWS))
check("images.ini: the binding probe's rows are XP's and 2000's on their ACPI multiprocessor HAL and installed on "
      "the MPS HAL, each on the prepared image of its row with that row's machine keys and two processors, the "
      "probe's command list and the NT 4.0 build's images staged",
      [n[:-5] for n in BIND] == ['w2k-halmacpi', 'w2k-halmps-inst', 'xp-halmacpi', 'xp-halmps-inst'] and all(
          real_ini[n]['prepared'] == n[:-5] and real_ini[n]['cmds'] == 'M4NBIND.TXT'
          and real_ini[n]['cpus'] == '2' and '2' in real_ini[n[:-5]]['cpus'].split()
          and 'console' not in real_ini[n]
          and real_ini[n]['stage'].split() == ['out:configs/nt4/m4nbind.sys', 'out:configs/nt4/m4nbinq.sys',
                                               'out:configs/nt4/m4nload.exe']
          and all(real_ini[n].get(k) == real_ini[real_ini[n]['prepared']].get(k)
                  for k in ('base', 'hal', 'halsrc', 'kernel', 'kernelsrc', 'acpi', 'machine', 'out', 'ports',
                            'smp', 'yes'))
          for n in BIND))
check("images.ini: the legacy build's thread-leg rows are XP's and 2000's on their ACPI multiprocessor HAL and "
      "installed on the MPS HAL, each on the prepared image of its row with that row's machine keys and one and "
      "two processors, the thread legs' command list, the legacy test driver staged as msgtest.sys, a console",
      [n[:-7] for n in LEGACY] == ['w2k-halmacpi', 'w2k-halmps-inst', 'xp-halmacpi', 'xp-halmps-inst'] and all(
          real_ini[n]['prepared'] == n[:-7] and real_ini[n]['cmds'] == 'M4NHIGH.TXT'
          and real_ini[n]['cpus'].split() == ['1', '2'] and real_ini[n[:-7]]['cpus'].split() == ['1', '2']
          and real_ini[n]['console'] == 'e9'
          and real_ini[n]['stage'].split() == ['out:msgtest/msgtestl.sys=msgtest.sys',
                                               'src:samples/msgtest/msgtest.inf']
          and all(real_ini[n].get(k) == real_ini[real_ini[n]['prepared']].get(k)
                  for k in ('base', 'hal', 'halsrc', 'kernel', 'kernelsrc', 'acpi', 'machine', 'out', 'ports',
                            'smp', 'yes'))
          for n in LEGACY))
check('images.ini: the -irq rows are those of every APIC-mode image, XP x64 and Server 2003 x64, and stage the test driver',
      sorted(real_ini[n]['prepared'] for n in QROWS if n.endswith('-irq')) == sorted(IRQ)
      and all(real_ini[n]['stage'] == 'out:msgtest/msgtest.sys' for n in QROWS if not n in REMOVAL))
check('images.ini: only the removal rows on q35 have the edu device behind a port, the -eject rows are on the '
      'i440FX machine, and only the -gone and -glate rows ask for device_del, when their list begins its M4NUNPL.BAT',
      sorted(n for n in real_ini.sections() if 'edu' in real_ini[n]) == PORTED
      and all(real_ini[n]['edu'] == 'port'
              and real_ini['base ' + real_ini[n]['base']].get('machine', 'q35') == 'q35'
              and real_ini[n].get('machine', 'q35') == 'q35' for n in PORTED)
      and all(real_ini['base ' + real_ini[n]['base']].get('machine') == 'pc'
              and 'm4nfltc cut eject' in list_of(n) for n in REMOVAL if n not in PORTED)
      and not any('cut eject' in list_of(n) for n in PORTED)
      and sorted(n for n in real_ini.sections() if 'unplug' in real_ini[n])
      == [n for n in REMOVAL if n.endswith(('-gone', '-glate'))]
      and all(real_ini[n]['unplug'] in list_of(n).split('\n') and 'M4NUNPL.BAT' in real_ini[n]['unplug']
              for n in REMOVAL if n.endswith(('-gone', '-glate')))
      and all('M4NUNPL.BAT' not in list_of(n) for n in real_ini.sections()
              if 'cmds' in real_ini[n] and not n.endswith(('-gone', '-glate'))))
check("images.ini: the samples' driver with its trace is staged in place of the ordinary one only by the filter's "
      "rows of the samples and by the traced hibernation and standby rows",
      sorted(n for n in real_ini.sections() if 'msgsmplt.sys' in real_ini[n].get('stage', ''))
      == sorted([n for n in FILTER if not n.endswith('-fmt')] + [n for n in ROUND3 if n.endswith('-fkq')]
                + ['xp-halaacpi-inst-s4', 'xp-halacpi-inst-s4', 'ws2003x64-hal-soak-s4kt',
                   'xpx64-hal-1-soak-s4kt', m4ns3.IMAGE])
      and all('out:m4nflt/msgsmplt.sys=msgsmpl.sys' in real_ini[n]['stage'].split()
              for n in real_ini.sections() if 'msgsmplt.sys' in real_ini[n].get('stage', '')))
check("images.ini: the test driver's build with the test requirements is staged in place of the ordinary one by "
      "the filter's rows of the test driver and by no other row",
      sorted(n for n in real_ini.sections() if 'msgtestt.sys' in real_ini[n].get('stage', ''))
      == sorted(n for n in FILTER + ROUND3 if n.endswith(('-fmt', '-fd0')))
      and all('out:m4nflt/msgtestt.sys=msgtest.sys' in real_ini[n]['stage'].split()
              and 'out:msgtest/msgtest.sys' not in real_ini[n]['stage'].split()
              for n in FILTER + ROUND3 if n.endswith(('-fmt', '-fd0'))))
SLEEPS = ('M4NFPW.TXT', 'M4NFPW2.TXT')
check('images.ini: a filter row asks the system to sleep only where its list says the system can be asked, '
      'and an XP image that is asked has no display adapter',
      all(('m4nfltc sleep' in list_of(n)) == (real_ini[n]['cmds'] in SLEEPS) for n in FILTER if n.endswith('-fpw'))
      and all(real_ini[n].get('vga') == 'none' for n in FILTER
              if real_ini[n]['cmds'] == 'M4NFPW.TXT' and not n.startswith(('xpx64', 'ws2003x64')))
      and not any('vga' in real_ini[n] for n in FILTER
                  if real_ini[n]['cmds'] != 'M4NFPW.TXT' or n.startswith(('xpx64', 'ws2003x64'))))
W2KI = ['base w2ki-halaacpi', 'base w2ki-halaacpi-noadapter', 'base w2ki-halaacpi-nonic', 'base w2ki-halapic',
        'base w2ki-halapic-nicbr', 'base w2ki-halmps']
check("images.ini: the bases installed with two processors are prepared with two, and only 2000's stop at a logon box",
      sorted(n for n in real_ini.sections() if 'prepcpus' in real_ini[n]) == ['base w2ki-halmps', 'base ws2003x64', 'base xpi-halmps']
      and sorted(n for n in real_ini.sections() if 'logon' in real_ini[n]) == W2KI
      and all(real_ini[n]['logon'] == 'ret' for n in W2KI))
NIC = sorted(n for n in real_ini.sections() if 'rtl8139' in real_ini[n].get('args', ''))
NICBR = ['-device', 'pci-bridge,id=m4nbr,bus=pcie.0,addr=0x8,chassis_nr=1', '-device', 'rtl8139,bus=m4nbr,addr=0x1']
check("images.ini: the two uniprocessor installations of 2000 have the adapter they were installed with, "
      "one device with no back end (on 2000's halapic.dll, in one base, behind a PCI bridge), and nothing else in "
      "the file names a network device",
      NIC == ['base w2ki-halaacpi', 'base w2ki-halapic', 'base w2ki-halapic-nicbr']
      and all(real_ini[n]['args'].split()[-2:] == ['-device', 'rtl8139'] for n in NIC[:2])
      and real_ini['base w2ki-halapic-nicbr']['args'].split()[-4:] == NICBR
      and all(' '.join(real_ini[n]['args'].split()).count('rtl8139') == 1 for n in NIC)
      and not any(w in real_ini[n].get('args', '') for n in real_ini.sections()
                  for w in ('netdev', '-nic', '-net ', 'hostfwd', 'user', 'tap', 'socket')))
BA = real_ini['base w2ki-halapic-nicbr']
WP = real_ini['base w2ki-halapic']
check("images.ini: the base of 2000 on halapic.dll with its adapter behind a bridge is that installation's machine "
      "with the adapter moved and nothing else changed, and its one image runs the short soaks with a second edu "
      "at 0:6.0 on the installation's prepared image",
      all(BA.get(k) == WP.get(k) for k in set(BA) | set(WP) if k != 'args')
      and BA['args'].split()[:-4] == WP['args'].split()[:-2]
      and sorted(n for n in real_ini.sections() if real_ini[n].get('base') == 'w2ki-halapic-nicbr') == SOAK2
      and real_ini['w2k-halapic-inst-soak2']['prepared'] == 'w2k-halapic-inst'
      and real_ini['w2k-halapic-inst-soak2']['cmds'] == 'M4NSOAK.TXT'
      and real_ini['w2k-halapic-inst-soak2']['args'] == real_ini['xp-halapic-inst-soak']['args']
      and real_ini['w2k-halapic-inst-soak2']['stage'] == real_ini['xp-halapic-inst-soak']['stage']
      and real_ini['w2k-halapic-inst-soak2']['cpus'] == '1')
check('the edu device on the root bus by default, behind a hot-plug root port with "edu = port"',
      m.edu_place({}, 'q35') == ['-device', 'edu,bus=pcie.0,addr=0x5']
      and m.edu_place({'edu': 'port'}, 'q35')[1].startswith('pcie-root-port,id=m4nport,bus=pcie.0,addr=0x5')
      and m.edu_place({'edu': 'port'}, 'q35')[3] == 'edu,id=%s,bus=m4nport,addr=0x0' % m.EDU_ID)
try:
    m.edu_place({'edu': 'x'}, 'q35')
    check('another value of edu is refused', False)
except m.Fail:
    check('another value of edu is refused', True)
check('the unplug block: the answer, the event, and rc=0 only when device_del was accepted',
      m.unplug_block('c', 'accepted', True) == ['== (host) device_del of the edu device, asked when the batch '
                                                 'began "c"', 'qmp: device_del accepted',
                                                 'qmp: DEVICE_DELETED reported', 'rc=0']
      and m.unplug_block('c', 'refused: x', False)[2:] == ['qmp: DEVICE_DELETED not reported', 'rc=1']
      and m.is_block(m.unplug_block('c', 'not asked', False)))


class UnplugGuest(LateStart):
    """A guest whose batch has begun the unplug command: device_del is
    asked once, whatever the wait reads after that."""

    def __init__(self, text):
        LateStart.__init__(self, 0)
        self.unplugged = None
        self.asked = 0
        self.t = text

    def text(self):
        return self.t

    def unplug(self):
        self.asked += 1
        self.unplugged = 'accepted'


m.time.sleep = lambda s: None
ug = UnplugGuest(OPEN + '== cmd /c u\n')
m.wait_run(ug, 'tok', 0.2, unplug='cmd /c u')
ug2 = UnplugGuest(OPEN + '== cmd /c u 1\n')
m.wait_run(ug2, 'tok', 0.2, unplug='cmd /c u')
m.time.sleep = real[4]
check('device_del is asked once when the batch has begun the unplug command, and not for another line',
      ug.asked == 1 and ug2.asked == 0)
NA = real_ini['base w2ki-halaacpi-noadapter']
WA = real_ini['base w2ki-halaacpi']
check("images.ini: the base of 2000 on halaacpi.dll without the adapter is that installation's machine with the "
      "adapter left out and nothing else changed, and the images on it are prepared by the script, with a settle start",
      all(NA.get(k) == WA.get(k) for k in set(NA) | set(WA) if k != 'args')
      and NA['args'].split() == WA['args'].split()[:-2]
      and sorted(n for n in real_ini.sections() if real_ini[n].get('base') == 'w2ki-halaacpi-noadapter')
      == ['w2k-halaacpi-inst-noadapter', 'w2k-halaacpi-inst-noadapter-own', 'w2k-halaacpi-inst-noadapter-q3']
      and real_ini['w2k-halaacpi-inst-noadapter'].get('settle')
      and real_ini['w2k-halaacpi-inst-noadapter-own']['prepared'] == 'w2k-halaacpi-inst-noadapter')
check('no console: no port', m.console_port({}) is None)
check('console = e9 is port E9h', m.console_port({'console': 'e9'}) == 0xe9)
for c in ('3f8', 'x', '10000', ''):
    try:
        m.console_port({'console': c})
        check('console = "%s" is refused' % c, False)
    except m.Fail:
        check('console = "%s" is refused' % c, True)
LOG = ('msi4nt: trace PASS 00000001\nMT: target: connect 0, the caller on processor 0\n'
       'MT: target-run PASS 03e80002\r\nMT: one FAIL 00000007\nMT: RESULT FAIL\nMT: RESULT PASSED\n')
cb = m.console_block(LOG, 0xe9)
check("the console's block: the verdict lines in order, the detail word left out, nothing else",
      cb[1:-1] == ['MT: target-run PASS', 'MT: one FAIL', 'MT: RESULT FAIL'] and cb[0].startswith('== '))
check("the console's block ends in the number of FAIL lines", cb[-1] == 'rc=2')
check("the console's block is a block, an empty log's too",
      m.is_block(cb) and m.console_block('', 0xe9)[-1] == 'rc=0' and m.is_block(m.console_block('', 0xe9)))

# ---- the EOI leg's host block (image key apictrace)
AP_DBG = 'MT: eoi leg: begin vector b2 messages 4\nMT: eoi leg: end, delivered 4\n'
AP_V = 'apic_deliver_irq dest 0 dest_mode 0 delivery_mode 0 vector 178 trigger_mode 0\n'
AP_OT = 'apic_deliver_irq dest 0 dest_mode 0 delivery_mode 0 vector 209 trigger_mode 0\n'
AP_E = 'apic_register_write register 0x0b = 0x0\n'
AP_TPR = 'apic_register_write register 0x08 = 0x41\n'
AP_ICR = 'apic_register_write register 0x30 = 0x4041\n'
AP_LOC = 'apic_local_deliver vector 0 delivery mode 0\n'
ab, det = m.apic_block(AP_V + AP_TPR + AP_E + AP_V + AP_E + AP_TPR + AP_V + AP_E + AP_V + AP_E, AP_DBG)
check("the trace's block: four deliveries, three intervals, two judged (the first has none before it), one EOI each",
      m.is_block(ab) and ab[-1] == 'rc=0' and ab[1].endswith('every message') and ab[3].endswith(': 1')
      and '2 with no other' in det and '1 in 2' in det)
ab, det = m.apic_block(AP_V + AP_E + AP_V + AP_E + AP_E + AP_V + AP_E + AP_V + AP_E, AP_DBG)
check("the trace's block: a second EOI write in a judged interval fails it and is named",
      ab[-1] == 'rc=1' and '2 in 1' in ab[3] and m.is_block(ab))
ab, det = m.apic_block(AP_V + AP_E + AP_V + AP_V + AP_E + AP_V + AP_E, AP_DBG)
check("the trace's block: a judged interval with no EOI write fails it", ab[-1] == 'rc=1' and '0 in 1' in ab[3])
for other in (AP_OT + AP_E, AP_LOC + AP_E, AP_ICR + AP_E):
    ab, det = m.apic_block(AP_V + AP_E + AP_V + AP_E + other + AP_V + AP_E + AP_E + (AP_V + AP_E) * 6, AP_DBG.replace('messages 4', 'messages 9'))
    check("the trace's block: an interval with another interrupt, and the one after it, are not judged (%s)"
          % other.split()[0], ab[-1] == 'rc=0' and '5 with no other' in det and '1 in 5' in det)
ab, det = m.apic_block(AP_V + AP_E + AP_V + AP_E + AP_V + AP_E, AP_DBG)
check("the trace's block: a delivery too few fails it", ab[-1] == 'rc=1' and ab[1].endswith('3 of 4'))
ab, det = m.apic_block((AP_V + AP_E) * 4 + AP_V + AP_E + AP_E + AP_V + AP_E, AP_DBG)
check("the trace's block: deliveries after the leg's last message (a late switch off) are not counted, and are named",
      ab[-1] == 'rc=0' and ab[1].endswith('every message') and '3 intervals' in det and '2 more deliveries' in det)
ab, det = m.apic_block(AP_V + AP_E + AP_OT + AP_V + AP_E + AP_OT + AP_V + AP_E + AP_OT + AP_V + AP_E, AP_DBG)
check("the trace's block: fewer than half the intervals judged fails it", ab[-1] == 'rc=1' and ab[2].endswith('0 of 3'))
check("the trace's block: no mark in the console's log fails it, as a block",
      m.apic_block(AP_V + AP_E, 'nothing')[0][-1] == 'rc=1' and m.is_block(m.apic_block(AP_V + AP_E, 'nothing')[0]))
check("the trace's events: hexadecimal and decimal vectors, the EOI register alone of the writes",
      m.apic_events('apic_deliver_irq vector 0xb2\n' + AP_V + AP_TPR + AP_E + AP_ICR + AP_LOC, 0xb2) == ['V', 'V', 'E', 'O', 'O'])

S = tempfile.mkdtemp()
for sub, names in (('samples', ('msginfo.exe', 'msginfod.sys', 'msgping.exe', 'msgsmpl.sys', 'msgsmpl.inf', 'msi4hlpr.sys')),
                   ('msgtest', ('msginst.exe', 'msgtesta.sys'))):
    os.makedirs(os.path.join(S, 'out', sub, 'x86'))
    for n in names:
        with open(os.path.join(S, 'out', sub, 'x86', n), 'w') as o:
            o.write(n)
simg = configparser.ConfigParser(interpolation=None)
simg.read_string('[base b]\n[base l]\nlogon = ret\n[stops]\nbase = l\n[base o]\nlogon = yes\n[other]\nbase = o\n'
                 '[base d]\nprepout = disk\n[todisk]\nbase = d\nports = none\nout = disk\n'
                 '[base c]\nprepout = COM2\n[tocom2]\nbase = c\n[noports]\nbase = b\nports = none\nout = disk\n'
                 '[plain]\nbase = b\n[listed]\nbase = b\ncmds = M4NHIGH.TXT\n'
                 'stage = out:msgtest/msgtesta.sys=msgtest.sys src:samples/msgtest/msgtest.inf\n'
                 '[nolist]\nbase = b\ncmds = NOSUCH.TXT\n[badstage]\nbase = b\nstage = msgtesta.sys\n'
                 '[nofile]\nbase = b\nstage = out:msgtest/nosuch.sys\n')
sloc = configparser.ConfigParser(interpolation=None)
sloc.read_string('[local]\nout = %s\n' % os.path.join(S, 'out'))
x = m.stage(simg, sloc, 'plain', os.path.join(S, 'w1'), False, 'tok')
check('an image without a list gets none: the batch runs its usual commands',
      not os.path.exists(os.path.join(x, 'M4NCMDS.TXT')) and os.path.isfile(os.path.join(x, 'M4NRUN.BAT')))
x = m.stage(simg, sloc, 'listed', os.path.join(S, 'w2'), False, 'tok')
with open(os.path.join(x, 'M4NCMDS.TXT'), 'rb') as o:
    listed = o.read().decode('latin-1')
check("an image's list is staged: its commands, one a line with CR LF, no comment line",
      listed.count('\r\n') == 3 and '#' not in listed and listed.startswith('msginst c:\\m4n\\msgtest.inf "PCI')
      and listed.replace('\r\n', '').count('\n') == 0)
with open(os.path.join(x, 'msgtest.sys')) as o:
    check('a staged file is there under the name the image gives it',
          o.read() == 'msgtesta.sys' and os.path.isfile(os.path.join(x, 'msgtest.inf')))
os.makedirs(os.path.join(S, 'out', 'configs', 'nt4'))
with open(os.path.join(S, 'out', 'configs', 'nt4', 'm4nbind.sys'), 'w') as o:
    o.write('nt4 m4nbind.sys')
simg.read_string('[nt4dir]\nbase = b\nstage = out:configs/nt4/m4nbind.sys\n'
                 '[emptypart]\nbase = b\nstage = out:configs//m4nbind.sys\n')
x = m.stage(simg, sloc, 'nt4dir', os.path.join(S, 'w2n'), False, 'tok')
with open(os.path.join(x, 'm4nbind.sys')) as o:
    check('out:<group>/<dir>/<file> stages that file whatever the architecture', o.read() == 'nt4 m4nbind.sys')
try:
    m.stage(simg, sloc, 'emptypart', os.path.join(S, 'w2e'), False, 'tok')
    check('a stage path with an empty part is refused', False)
except m.Fail:
    check('a stage path with an empty part is refused', True)
x = m.stage(simg, sloc, 'listed', os.path.join(S, 'w3'), True)
check('a preparation stages no list', not os.path.exists(os.path.join(x, 'M4NCMDS.TXT')))
with open(os.path.join(x, 'P.BAT'), 'rb') as o:
    pbat = o.read().decode('latin-1')
check("a preparation's command is the batch with the image's four names, and nothing before it",
      pbat == '@call %~dp0M4NPREP.BAT - - - -\r\n')
x = m.stage(simg, sloc, 'stops', os.path.join(S, 'w3l'), True)
with open(os.path.join(x, 'P.BAT'), 'rb') as o:
    pbat = o.read().decode('latin-1')
check('for a base that stops at its logon box the automatic logon is set first, then the same batch',
      pbat == '@copy /y %~dp0M4NLOGON.REG C:\\M4NLOGON.REG > nul\r\n@regedit /s C:\\M4NLOGON.REG\r\n'
                 '@call %~dp0M4NPREP.BAT - - - -\r\n'
      and os.path.isfile(os.path.join(x, 'M4NLOGON.REG')))
try:
    m.do_prep(simg, sloc, 'other', 1, 1)
    check('another value of logon is refused', False)
except m.Fail as err:
    check('another value of logon is refused', 'logon' in str(err))
with open(os.path.join(x, 'M4NOUT.BAT'), 'rb') as o:
    check("a preparation's batch reports to COM1", b'set O=COM1\r\n' in o.read())
x = m.stage(simg, sloc, 'noports', os.path.join(S, 'w3n'), True)
with open(os.path.join(x, 'M4NOUT.BAT'), 'rb') as o:
    check("to COM1 also for an image that is run without ports, when its base does not say otherwise",
          b'set O=COM1\r\n' in o.read())
x = m.stage(simg, sloc, 'todisk', os.path.join(S, 'w3d'), True)
with open(os.path.join(x, 'M4NOUT.BAT'), 'rb') as o:
    check("prepout = disk: the preparation's batch reports to the result disk",
          b'M4NDISK.TAG' in o.read())
try:
    m.do_prep(simg, sloc, 'tocom2', 1, 1)
    check('another value of prepout is refused', False)
except m.Fail as err:
    check('another value of prepout is refused', 'prepout' in str(err))
with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'guest', 'M4NPREP.BAT')) as o:
    pb = o.read()
check("the preparation's batch names COM1 once, as the default of what M4NOUT.BAT names, and reports nowhere else",
      pb.count('COM1\n') == 1 and 'set O=COM1\nif exist %~dp0M4NOUT.BAT call %~dp0M4NOUT.BAT\n' in pb
      and pb.count('>> %O%\n') == 16 and '> COM' not in pb)
check("images.ini: one base's preparation reports to the disk, the one installed with no serial port",
      [n for n in real_ini.sections() if 'prepout' in real_ini[n]] == ['base xpi-halacpi'])
for bad_image, what in (('nolist', 'a list that is not there'), ('badstage', 'a staged file of no known kind'),
                        ('nofile', 'a staged file that is not there')):
    try:
        m.stage(simg, sloc, bad_image, os.path.join(S, 'w4'), False, 'tok')
        check(what + ' is refused', False)
    except m.Fail:
        check(what + ' is refused', True)
with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'guest', 'M4NRUN.BAT')) as o:
    bat = o.read()
check('the batch runs its usual seven commands unless the transfer drive holds a list',
      bat.count('call :r ') == 8 and bat.index('if exist %~dp0M4NCMDS.TXT goto list') < bat.index('call :r msginst')
      and bat.index('goto end') < bat.index(':list') < bat.index('do call :r %%c') < bat.index('echo M4N done'))
shutil.rmtree(S, ignore_errors=True)
simg.read_string('[onother]\nbase = b\nprepared = plain\n')
try:
    m.do_prep(simg, sloc, 'onother', 1, 1)
    check('an image that runs on another prepared image is not prepared itself', False)
except m.Fail:
    check('an image that runs on another prepared image is not prepared itself', True)

# ---- a guest that powers itself off in its run and is started again

HALF = "M4N start tok 1-2\nM4N from 1-2 x\n== a\nline 5\nrc=0\n== b\n"
REST = "RESULT PASS\nrc=0\nM4N done tok 1-2\n"
W = dict(image='xp-halmacpi-s4', cpus='2')
check('images.ini: the image used here has one wake', real_ini['xp-halmacpi-s4'].get('wakes') == '1')
check('a power-off in the run of an image with a wake: started again on the same disk, the run goes on, exit code 0',
      launch([Step(HALF, off=True)], '--nocompare', later=[[Step(REST)]], **W) == 0 and len(FakeGuest.made) == 2
      and FakeGuest.made[0].stops and 'powered itself off' in FakeGuest.made[0].stops[0])
with open(os.path.join(D, 'work', 'xp-halmacpi-s4-2', 'result.txt')) as o:
    check('the output before the power-off and after it is read as one run', o.read().split() == (
        '== a line 5 rc=0 == b RESULT PASS rc=0 == (host) debug console 403h: the test driver\'s verdict lines rc=0'
    ).split())
check('a power-off that breaks the control connection in the middle of a question is the power-off all the same',
      launch([Step(HALF, error=ConnectionResetError('gone'), off=True)], '--nocompare', later=[[Step(REST)]], **W) == 0
      and len(FakeGuest.made) == 2)
check('a broken control connection with the emulator still there is an error: exit code 2',
      launch([Step(HALF, error=ConnectionResetError('gone'))], '--nocompare', later=[[Step(REST)]], **W) == 2
      and len(FakeGuest.made) == 1)
check('a broken control connection on an image with no wake is an error: exit code 2',
      launch([Step(HALF, error=ConnectionResetError('gone'), off=True)], '--nocompare', later=[[Step(REST)]]) == 2
      and len(FakeGuest.made) == 1)
check('a second power-off, with no wake left: exit code 2',
      launch([Step(HALF, off=True)], '--nocompare', later=[[Step(HALF + 'RESULT PASS\n', off=True)]], **W) == 2
      and len(FakeGuest.made) == 2)
check('a reset after the wake is still the launch\'s final failure: exit code 2',
      launch([Step(HALF, off=True)], '--nocompare', later=[[Step(REST, True)]], **W) == 2)
check('a reset beside the power-off is a reset, and nothing is started again: exit code 2',
      launch([Step(HALF, True, off=True)], '--nocompare', later=[[Step(REST)]], **W) == 2 and len(FakeGuest.made) == 1)
check('a power-off in the run of an image with no wake: exit code 2, nothing started again',
      launch([Step(HALF, off=True)], '--nocompare', later=[[Step(REST)]]) == 2 and len(FakeGuest.made) == 1)
check('a power-off before the batch started is not a hibernation: exit code 2',
      launch([Step('junk\n', off=True)], '--nocompare', later=[[Step(REST)]], **W) == 2 and len(FakeGuest.made) == 1)

# an image that writes to the result disk: the disk is made at the launch's
# first start and kept, with what is on it, when the guest is started again
DIMG = configparser.ConfigParser(interpolation=None)
DIMG.read_string('[base b]\n[d]\nbase = b\nout = disk\n')
disks = []
keep3 = (m.subprocess.Popen, m.Qmp, m.fat_make)
m.subprocess.Popen, m.Qmp, m.fat_make = FakeProc, FakeQmp, disks.append
try:
    m.Guest(DIMG, LOC, 'd', 1, 'disk', GD, GD, 1, False, 'tokd')
    first = len(disks)
    m.Guest(DIMG, LOC, 'd', 1, 'disk', GD, GD, 1, False, 'tokd', before='M4N start tokd 1-2\n')
finally:
    m.subprocess.Popen, m.Qmp, m.fat_make = keep3
with open(os.path.join(GD, 'cmdline.txt')) as o:
    check('a guest started again after its power-off keeps its result disk: none is made over it, and it is attached',
          first == 1 and len(disks) == 1 and 'result.img' in o.read())
check('images.ini: the hibernation row of the installed system without a serial port writes to the result disk',
      real_ini['xp-halacpi-inst-s4'].get('out') == 'disk' and real_ini['xp-halacpi-inst-s4'].get('wakes') == '1')

# an image's own emulator arguments (msgsoak's second test device): after
# the base's at a run, never at a preparation
AIMG = configparser.ConfigParser(interpolation=None)
AIMG.read_string('[base b]\nargs = -global x.y=1\n[a]\nbase = b\nargs = -device edu,addr=0x6\n')
keep4 = (m.subprocess.Popen, m.Qmp)
m.subprocess.Popen, m.Qmp = FakeProc, FakeQmp
try:
    m.Guest(AIMG, LOC, 'a', 1, 'disk', GD, GD, 1, False, 'toka')
    with open(os.path.join(GD, 'cmdline.txt')) as o:
        run_line = o.read().split()
    m.Guest(AIMG, LOC, 'a', 1, 'disk', GD, GD, 1, True, 'tokp')
    with open(os.path.join(GD, 'cmdline.txt')) as o:
        prep_line = o.read().split()
finally:
    m.subprocess.Popen, m.Qmp = keep4
check("an image's own args come after the base's at a run, and not at a preparation",
      run_line[-4:] == ['-global', 'x.y=1', '-device', 'edu,addr=0x6']
      and 'edu,addr=0x6' not in prep_line and prep_line[-2:] == ['-global', 'x.y=1'])

# expect on msgsoak's output: what varies is left open, the rest is kept
SD = tempfile.mkdtemp()
SIMG = configparser.ConfigParser(interpolation=None)
SIMG.read_string('[base b]\n[s]\nbase = b\ncmds = M4NSOAK4.TXT\n')
SLOC = configparser.ConfigParser(interpolation=None)
SLOC.read_string('[local]\nqemu = none\nwork = %s\n' % SD.replace('\\', '/'))
os.makedirs(os.path.join(SD, 's-1'))
SOAK = ['== msgsoak /own /r:3 /n:10000 /s4:2',
        'round 1: sent 10000, delivered 10000, lost 0, duplicate 0, late 0, without a cause 0',
        'round 2: 2 runs of 100000 passed while the sleep was coming: sent 200000, delivered 200000, without a cause 0',
        'round 2: sent 9142, delivered 9142, lost 0, duplicate 0, late 0, without a cause 0',
        'round 3: sent 10000, delivered 10000, lost 0, duplicate 0, late 0, without a cause 0',
        'total: 3 rounds, sent 229142, delivered 229142, lost 0, duplicate 0, late 0, without a cause 0',
        'latency: min 1.8 avg 4.0 max 53513.2 us, over 2 of 3 rounds', 'rate: 65111 triggers/s while the rounds ran',
        'MSGSMPB latency: not measured in any round', "pair: the two drivers' rounds overlapped for 547 ms",
        'load: 499 writes and reads of 64 KB compared, 0 errors', 'RESULT PASS', 'rc=0']
with open(os.path.join(SD, 's-1', 'result.txt'), 'w') as o:
    o.write('\n'.join(SOAK) + '\n')
keep5 = m.expected_path
m.expected_path = lambda image, cpus: os.path.join(SD, '%s-%dcpu.txt' % (image, cpus))
try:
    m.do_expect(SIMG, SLOC, 's', 1, False)
    sw = m.load_expected(m.expected_path('s', 1))
finally:
    m.expected_path = keep5
flat = [l for b in sw for f in b for l in f]
check("expect leaves msgsoak's latency, rate, overlap, load count and the cut round's counts open, and keeps the rest",
      'round 2: {n} runs of 100000 passed while the sleep was coming: sent {n}, delivered {n}, without a cause 0' in flat
      and 'round 2: sent {n}, delivered {n}, lost 0, duplicate 0, late 0, without a cause 0' in flat
      and 'round 1: sent 10000, delivered 10000, lost 0, duplicate 0, late 0, without a cause 0' in flat
      and 'round 3: sent 10000, delivered 10000, lost 0, duplicate 0, late 0, without a cause 0' in flat
      and 'total: 3 rounds, sent {n}, delivered {n}, lost 0, duplicate 0, late 0, without a cause 0' in flat
      and 'latency: *' in flat and 'rate: *' in flat and 'MSGSMPB latency: *' in flat
      and "pair: the two drivers' rounds overlapped for {n} ms" in flat
      and 'load: {n} writes and reads of 64 KB compared, 0 errors' in flat and 'RESULT PASS' in flat)
SOAK2 = list(SOAK)
SOAK2[3] = 'round 2: sent 9142, delivered 9141, lost 1, duplicate 0, late 0, without a cause 0'
check('a lost trial in the cut round still differs', m.compare(m.blocks(SOAK2), sw) is not None)
SIMG.read_string('[k]\nbase = b\ncmds = M4NBIND.TXT\n')
os.makedirs(os.path.join(SD, 'k-2'))
BINDOUT = ['== cmd /c c:\\m4n\\M4NBIND.BAT m4nbind', 'NUMBER_OF_PROCESSORS 2', 'm4nload: read: ok',
           'KeNumberProcessors 2', 'bit 0: status 00000000, on processor 0 after 0 waits, local APIC id 0',
           'bit 1: status 00000000, on processor 1 after 3 waits, local APIC id 1',
           'bit 2 (past the count): status c000000d',
           'bit 3: status 00000000, NOT on it: processor 0 after 16 waits, local APIC id 0',
           'again: bit 0: status 00000000, on processor 0 after 2 waits, local APIC id 0', 'rc=0']
with open(os.path.join(SD, 'k-2', 'result.txt'), 'w') as o:
    o.write('\n'.join(BINDOUT) + '\n')
m.expected_path = lambda image, cpus: os.path.join(SD, '%s-%dcpu.txt' % (image, cpus))
try:
    m.do_expect(SIMG, SLOC, 'k', 2, False)
    kw = m.load_expected(m.expected_path('k', 2))
finally:
    m.expected_path = keep5
flat = [l for b in kw for f in b for l in f]
check("expect leaves open the binding probe's number of waits where its thread arrived, and nothing else",
      'bit 0: status 00000000, on processor 0 after {n} waits, local APIC id 0' in flat
      and 'bit 1: status 00000000, on processor 1 after {n} waits, local APIC id 1' in flat
      and 'bit 2 (past the count): status c000000d' in flat
      and 'bit 3: status 00000000, NOT on it: processor 0 after 16 waits, local APIC id 0' in flat
      and 'again: bit 0: status 00000000, on processor 0 after {n} waits, local APIC id 0' in flat
      and 'KeNumberProcessors 2' in flat)
BINDOUT[5] = BINDOUT[5].replace('local APIC id 1', 'local APIC id 0')
check("the binding probe's APIC id still differs", m.compare(m.blocks(BINDOUT), kw) is not None)
# with /keep (design record 02, section 6.2) the round across the sleep is
# one run of 100000 whose counts are kept; only where the sleep fell in it
# is left open
os.makedirs(os.path.join(SD, 'k-1'))
KIMG = configparser.ConfigParser(interpolation=None)
KIMG.read_string('[base b]\n[k]\nbase = b\ncmds = M4NSOAKK.TXT\n')
KEEP = ['== msgsoak /own /r:3 /n:10000 /s4:2 /keep',
        'round 2: 1 runs of 100000 passed while the sleep was coming: sent 100000, delivered 100000, without a cause 0',
        'round 2: sent 100000, delivered 100000, lost 0, duplicate 0, late 0, without a cause 0',
        'round 2: the connection kept across 1 sleep: before it sent 31337, delivered 31337; '
        'after the re-arm sent 68663, delivered 68663',
        'round 2: at the wake, before the re-arm: MSI control 0080h, address 00000000h, data 0000h; command 0007h',
        "round 2: re-arm OK; after it vector 183h, address fee00000h, data 4183h (the connect's vector and data)",
        'round 2: the function after the re-arm: MSI control 0081h, address fee00000h, data 4183h '
        '(as the library reports)',
        'round 2: vector 183h, LAPIC ID 0, processor 0, other processor 0; disconnect OK; '
        'KEPT across the sleep and re-armed, nothing lost',
        'total: 3 rounds, sent 220000, delivered 220000, lost 0, duplicate 0, late 0, without a cause 0',
        'RESULT PASS', 'rc=0']
with open(os.path.join(SD, 'k-1', 'result.txt'), 'w') as o:
    o.write('\n'.join(KEEP) + '\n')
m.expected_path = lambda image, cpus: os.path.join(SD, '%s-%dcpu.txt' % (image, cpus))
try:
    m.do_expect(KIMG, SLOC, 'k', 1, False)
    kw = m.load_expected(m.expected_path('k', 1))
finally:
    m.expected_path = keep5
flat = [l for b in kw for f in b for l in f]
check("expect on a kept round keeps its counts, the re-arm and the function's state, and leaves open where the "
      "sleep fell",
      'round 2: sent 100000, delivered 100000, lost 0, duplicate 0, late 0, without a cause 0' in flat
      and 'round 2: the connection kept across 1 sleep: before it sent {n}, delivered {n}; '
          'after the re-arm sent {n}, delivered {n}' in flat
      and 'round 2: at the wake, before the re-arm: MSI control 0080h, address 00000000h, data 0000h; '
          'command 0007h' in flat
      and "round 2: re-arm OK; after it vector 183h, address fee00000h, data 4183h (the connect's vector and data)"
          in flat
      and 'total: 3 rounds, sent {n}, delivered {n}, lost 0, duplicate 0, late 0, without a cause 0' in flat)
KEEP2 = list(KEEP)
KEEP2[2] = 'round 2: sent 100000, delivered 99999, lost 1, duplicate 0, late 0, without a cause 0'
check('a lost trial in the kept round differs', m.compare(m.blocks(KEEP2), kw) is not None)
KEEP3 = list(KEEP)
KEEP3[5] = "round 2: re-arm OK; after it vector 173h, address fee00000h, data 4173h (NOT the connect's vector and data)"
check('another vector after the re-arm differs', m.compare(m.blocks(KEEP3), kw) is not None)
# XP x64's keep row with two processors has longer runs in the sleep's round
# (design record 02, section 6.5)
KEEPX = {'xpx64-hal-soak-s4k': 'M4NSOAKX.TXT'}
check("images.ini: XP x64's keep row with two processors, and no other row, runs the keep soak with the sleep's "
      "round in runs of 5000000",
      sorted(n for n in real_ini.sections() if real_ini[n].get('cmds') == 'M4NSOAKX.TXT') == ['xpx64-hal-soak-s4k']
      and [l for l in list_of('xpx64-hal-soak-s4k').splitlines() if not l.startswith('#')]
      == [l for l in list_of('xpx64-hal-soak-s4').splitlines() if not l.startswith('#')][:1]
      + ['msgsoak /own /r:3 /n:10000 /s4:2 /keep /sn:5000000'])
check('images.ini: each hibernation row of the drop mode has its row of the keep mode, on the same settings '
      'but for its three wakes (a keep hibernation that missed the run\'s trials is asked for again, up to three)',
      all(n + 'k' in real_ini and real_ini[n + 'k'].get('cmds') == KEEPX.get(
          n + 'k', {'M4NSOAK4.TXT': 'M4NSOAKK.TXT', 'M4NSOAI4.TXT': 'M4NSOAIK.TXT'}[real_ini[n]['cmds']])
          and real_ini[n].get('wakes') == '1' and real_ini[n + 'k'].get('wakes') == '3'
          and all(real_ini[n].get(key) == real_ini[n + 'k'].get(key)
                  for key in ('base', 'prepared', 'cpus', 'vga', 'halted', 'stage', 'args', 'machine', 'yes'))
          for n in real_ini.sections() if n.endswith('-soak-s4'))
      and len([n for n in real_ini.sections() if n.endswith('-soak-s4')]) == 11)
APIC8 = ['w2k-halaacpi-inst', 'w2k-halapic-inst', 'w2k-halmps-inst', 'xp-halaacpi-inst', 'xp-halapic-inst',
         'xp-halmps-inst']
PIC8 = ['w2k-hal', 'w2k-halacpi', 'xp-hal-inst', 'xp-halacpi-inst']
check("images.ini: Phase 8's rows are the four soaks of each installed APIC-mode image, three of XP x64 with one "
      "processor and the refused soak of each PIC-mode image, each on the prepared image of its row with that "
      "row's machine keys",
      PHASE8 == sorted([i + s for i in APIC8 for s in ('-soak', '-soak-s4', '-soak-s4k', '-soak-long')]
                       + ['xpx64-hal-1' + s for s in ('-soak', '-soak-s4', '-soak-s4k')] + [i + '-soak' for i in PIC8])
      and all(real_ini[n].get(k) == real_ini[real_ini[n]['prepared']].get(k)
              for n in PHASE8 for k in ('base', 'hal', 'acpi', 'machine', 'out', 'ports', 'smp', 'yes'))
      and all(real_ini[i + '-soak']['cmds'] == 'M4NSOAKN.TXT' and 'args' not in real_ini[i + '-soak'] for i in PIC8)
      and all(real_ini[i + '-soak']['cmds'] in ('M4NSOAK.TXT', 'M4NSOAKP.TXT') and 'edu' in real_ini[i + '-soak']['args']
              for i in APIC8 + ['xpx64-hal-1'] if i not in ('w2k-halaacpi-inst', 'w2k-halapic-inst'))
      and real_ini['w2k-halapic-inst-soak']['cmds'] == 'M4NSOAK3.TXT' and 'args' not in real_ini['w2k-halapic-inst-soak']
      and [real_ini['w2k-halaacpi-inst' + s].get('cmds') for s in ('-soak', '-soak-s4', '-soak-s4k', '-soak-long')]
      == ['M4NSOAI.TXT', 'M4NSOAI4.TXT', 'M4NSOAIK.TXT', 'M4NSOAIL.TXT'] and 'args' not in real_ini['w2k-halaacpi-inst-soak']
      and all(real_ini[n]['cmds'] in ('M4NSOAKL.TXT', 'M4NSOAIL.TXT') for n in PHASE8 if n.endswith('-long'))
      and all(real_ini[n].get('wakes') == ('3' if n.endswith('-s4k') else '1')
              for n in PHASE8 if n.endswith(('-s4', '-s4k'))))
SPIN0 = ('EAX=00000000 EBX=00000000\nEIP=8048d8f9 EFL=00000046 [---Z-P-] CPL=0 II=0 A20=1 SMM=0 HLT=0\n'
         'EIP=8048fd29 EFL=00000046 [---Z-P-] CPL=0 II=0 A20=1 SMM=0 HLT=0\n')
check('halted: every processor with interrupts disabled gives its EIPs', m.cpu_spin(SPIN0) == ('8048d8f9', '8048fd29'))
check('halted: one processor with interrupts enabled is no stand-still',
      m.cpu_spin(SPIN0.replace('EIP=8048fd29 EFL=00000046', 'EIP=8048fd29 EFL=00000246')) is None)
check('halted: no registers, no stand-still', m.cpu_spin('') is None and m.cpu_spin(None) is None)
check("images.ini: the hibernation rows of the HALs with no ACPI (halmps, halapic) take the stand-still as the power-off, "
      "and no other row does",
      all((real_ini[n].get('halted') == '30') == (('-halmps-' in n or '-halapic-' in n) and n.endswith(('-s4', '-s4k')))
          for n in real_ini.sections() if not n.startswith('base ')))
check("images.ini: the hibernation rows of the two ACPI Multiprocessor HALs are run with one processor and with two",
      all(real_ini[n]['cpus'] == '1 2' for n in ('xp-halmacpi-soak-s4', 'xp-halmacpi-soak-s4k',
                                                 'w2k-halmacpi-soak-s4', 'w2k-halmacpi-soak-s4k')))
check("soak_open leaves msgsoak's latency, rate, overlap, load count and keep tries open and nothing else",
      [m.soak_open(l) for l in ('latency: min 1.0 avg 2.0 max 3.0 us, over 3 of 3 rounds',
                                "sleep: 2 hibernation(s) asked in round 2, 1 of them missing the run's trials "
                                'with nothing lost',
                                'MSGSMPB rate: 1234 triggers/s while the rounds ran',
                                "pair: the two drivers' rounds overlapped for 1234 ms",
                                'load: 77 writes and reads of 64 KB compared, 0 errors',
                                'round 1: sent 10000, delivered 10000, lost 0, duplicate 0, late 0, without a cause 0',
                                'RESULT PASS')]
      == ['latency: *',
          "sleep: {n} hibernation(s) asked in round 2, {n} of them missing the run's trials with nothing lost",
          'MSGSMPB rate: *', "pair: the two drivers' rounds overlapped for {n} ms",
          'load: {n} writes and reads of 64 KB compared, 0 errors',
          'round 1: sent 10000, delivered 10000, lost 0, duplicate 0, late 0, without a cause 0', 'RESULT PASS'])
nt4_ini = configparser.ConfigParser(interpolation=None)
nt4_ini.read(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'nt4.ini'))
check("nt4.ini: the soak cells are cells, each with its list of msgsoak command lines and nothing else in it",
      m4nprobe.soak_cells(nt4_ini) == ['msgsoak', 'msgsoakl']
      and all(c in m4nprobe.cells(nt4_ini) for c in m4nprobe.soak_cells(nt4_ini))
      and all(m4nprobe.soak_list(c) and all(l.startswith('msgsoak /own ') for l in m4nprobe.soak_list(c))
              for c in m4nprobe.soak_cells(nt4_ini))
      and not any('/cycle' in l or '/s4' in l or '/s3' in l or '/two' in l
                  for c in m4nprobe.soak_cells(nt4_ini) for l in m4nprobe.soak_list(c)))
import m4nnt3  # noqa: E402
check("m4nnt3: its soak cells are NT 4.0's, whose lines ask for nothing the NT 3.x build of msgsoak refuses",
      list(m4nnt3.SOAK) == m4nprobe.soak_cells(nt4_ini)
      and not any(w in l for c in m4nnt3.SOAK for l in m4nprobe.soak_list(c)
                  for w in ('/cycle', '/s3', '/s4', '/keep', '/two')))
B3 = m4nnt3.soak_batch(['msgsoak /own /r:2', 'msgsoak /own /m:1 /load']).decode('ascii')
B3L = B3.split('\r\n')
check("m4nnt3: the soak batch is a block for each line, in order, its exit code read by NT 3.x's if errorlevel",
      B3.endswith('\r\n') and '\n' not in B3.replace('\r\n', '')
      and [l for l in B3L if l.startswith('echo == ')]
      == ['echo == msgsoak /own /r:2 >> %O%', 'echo == msgsoak /own /m:1 /load >> %O%']
      and B3L.count('c:\\m4n\\msgsoak /own /r:2 > c:\\m4n\\out.txt 2>&1') == 1
      and B3L.count('set RC=none') == 2 and B3L.count('type c:\\m4n\\out.txt >> %O%') == 2
      and all(B3L.count('if errorlevel %d set RC=%d' % (n, n)) == 2 for n in m4nnt3.LEVELS)
      and B3L.index('if errorlevel 255 set RC=255') < B3L.index('echo rc=%RC% >> c:\\m4n\\out.txt'))
check("m4nnt3: the soak batch uses nothing NT 3.x's command processor lacks (call :label, set /a, for /l)",
      not any(w in B3.lower() for w in ('call :', 'set /a', 'for /l', '%errorlevel%')))
shutil.rmtree(SD, ignore_errors=True)

# ---- the standby comparison

S3_RESULT = '''== call M4NHLPR.BAT
rc=0
== msginst
rc=0
== msginfo
HAL: halmacpi.dll
Processors: 00000003
RESULT USABLE
rc=0
== msgsoak
round 2: the connection kept across 1 sleep: before it sent 11, delivered 11; after the re-arm sent 9, delivered 9
round 2: re-arm OK; after it vector 183h, address fee00000h, data 0083h (the connect's vector and data)
round 2: the function after the re-arm: MSI control 0081h, address fee00000h, data 0083h (as the library reports)
round 2: vector 183h, LAPIC ID 0, processor 0, other processor 0; disconnect OK; KEPT
sleep: the system reports S1 no, S2 no, S3 yes, S4 yes
sleep: 1 hibernation(s) asked in round 2, 0 of them missing the run's trials with nothing lost
RESULT PASS
rc=0
== (host) debug console 403h: the test driver's verdict lines
rc=0
'''
S3_NOTES = 'time standby events: SUSPEND, WAKEUP\n'


def s3_pass(result, notes):
    try:
        m4ns3.compare(result, notes)
    except m.Fail:
        return False
    return True


check('S3: complete deliveries across a single guarded re-arm pass', s3_pass(S3_RESULT, S3_NOTES))
check('S3: guest success alone is insufficient without wake evidence',
      not s3_pass(S3_RESULT, S3_NOTES.replace(', WAKEUP', '')))
S3_RETRY = S3_RESULT.replace('1 hibernation(s) asked in round 2, 0', '2 hibernation(s) asked in round 2, 1')
S3_TWO_PAIRS = S3_NOTES.replace('SUSPEND, WAKEUP', 'SUSPEND, WAKEUP, SUSPEND, WAKEUP')
check('S3: a missed sleep followed by a kept sleep passes with both pairs', s3_pass(S3_RETRY, S3_TWO_PAIRS))
check('S3: an extra pair without a reported retry is refused', not s3_pass(S3_RESULT, S3_TWO_PAIRS))
check('S3: the events for a retry must also be ordered',
      not s3_pass(S3_RETRY, S3_TWO_PAIRS.replace('WAKEUP, SUSPEND', 'SUSPEND, WAKEUP')))
check('S3: zero deliveries after re-arm are refused',
      not s3_pass(S3_RESULT.replace('sent 9, delivered 9', 'sent 0, delivered 0'), S3_NOTES))
check('S3: a changed vector is refused',
      not s3_pass(S3_RESULT.replace('after it vector 183h', 'after it vector 182h'), S3_NOTES))

# ---- an expected file that holds nothing

d = tempfile.mkdtemp()
f = os.path.join(d, 'e.txt')
for name, content in (('of comments only', '# only comments\n\n'), ('that is empty', ''),
                      ('with no command block', 'hello\n')):
    with open(f, 'w') as o:
        o.write(content)
    check('an expected file %s is refused' % name, refused(f))
os.remove(f)
check('an expected file that is not there is refused', refused(f))
os.mkdir(f)
check('an expected file that cannot be read is refused', refused(f))
os.rmdir(f)
os.rmdir(d)

os.environ.pop('M4N_LOCAL', None)
sys.argv = ['m4nqemu.py', 'run', 'no-such-image', '1']
check('a failure of the rig ends with exit code 2', m.main() == 2)

shutil.rmtree(D, ignore_errors=True)
print('selftest: every check holds' if OK else 'selftest: SOME CHECKS FAILED')
sys.exit(0 if OK else 1)

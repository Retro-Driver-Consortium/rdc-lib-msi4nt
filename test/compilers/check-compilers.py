# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
"""check-compilers.py - msi4nt.h with every compiler.

For each toolchain: every configuration of test/build/run.cmd compiled as C
and as C++ and linked, its imports held to test/build's lists and its image
checked (headers, relocations, checksum, sections, signature); the refusals;
the binary layout (layout.c) and the routines with inline assembly
(primitives.c, run by primload.c) compared with Visual C++; the host tests.
With MinGW-w64 also the standards: the header in every configuration and
the examples as C89, C99, C11, C17, C++11, C++17, C++20 and C++23, with
-Wall -Wextra and every warning an error.

  check-compilers.py [--tools vc6,watcom,mingw,mingw-rtd,wdk64,mingw64]
                     [--tree DIR] [--out DIR] [--jobs N] [--what LIST]

--tree names another tree whose src folder is built, for trying a change to
the header or the sample; the tests are always this tree's.
--what: any of configs,standards,refusals,sample,example,layout,primitives,host
(default: all).
sample builds the sample driver, WDM and on x86 classic, and starts nothing;
example builds the README's example and compares the README with it.
Every line that is not "ok" is a difference; the exit code is their count,
at most 100. Kits by environment variable: MSVC6_ROOT, DDK_ROOT, WDK71_ROOT, WATCOM_ROOT;
MINGW_PREFIX is put before the MinGW-w64 commands (default "wsl -e", empty
where they are on the path). What a kit's own headers and libraries need to
be usable is said where it is done (prepare, compile). A classic driver with
the NT 4.0 DDK is test/build/run.cmd's (nt4).
Needs Python 3 with pefile.
"""
import argparse, collections, concurrent.futures, os, re, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, '..', '..'))
E = os.environ
def kit(name, sub):
    return E.get(name) or os.path.join(ROOT, 'tools', sub)
VC6, DDK = kit('MSVC6_ROOT', 'MSVC600'), kit('DDK_ROOT', 'ntddk')
WDK, WAT = kit('WDK71_ROOT', 'WinDDK71'), kit('WATCOM_ROOT', 'watcom')
MINGW = E.get('MINGW_PREFIX', 'wsl -e').split()

HOSTED = 'MSI4NT_LOADS_ON_9X MSI4NT_NO_NATIVE'
C = 'MSI4NT_CLASSIC_NT'
TRACE = 'MSI4NT_TRACE(a)=(void)DbgPrint a'
# name, macros, import list; x86 WDM, then x86 classic
X86 = [
    ('default', '', 'default'),
    ('nopic', 'MSI4NT_NO_PIC_MODE', 'default'),
    ('nonative', 'MSI4NT_NO_NATIVE', 'default'),
    ('nopublish', 'MSI4NT_NO_PUBLISH', 'default'),
    ('nohistory', 'MSI4NT_NO_HISTORY', 'default'),
    ('history4', 'MSI4NT_HISTORY_EVENTS=256', 'default'),
    ('picwdm', 'MSI4NT_PIC_MODE', 'default'),
    ('caller', 'MSI4NT_CALLER_AFFINITY', 'caller'),
    ('trace', 'TRACE', 'default'),
    ('hosted', HOSTED, 'hosted'),
    ('hostedw', HOSTED + ' CONFIGS_WDM_H', 'hosted'),
    ('hostednopic', HOSTED + ' MSI4NT_NO_PIC_MODE', 'hosted'),
    ('hostedcaller', HOSTED + ' MSI4NT_CALLER_AFFINITY', 'hosted'),
    ('hostedold', 'MSI4NT_HOSTED MSI4NT_NO_NATIVE', 'hosted'),
    ('testhook', 'MSI4NT_TEST_BUILD MSI4NT_TEST_THREAD_STATUS=0xC000009AL', 'default'),
    ('testbound', 'MSI4NT_TEST_BUILD MSI4NT_TEST_TARGET_HIGHEST=1 MSI4NT_TEST_DRAIN_REJECT=1', 'default'),
    ('testidt', 'MSI4NT_TEST_BUILD MSI4NT_TEST_IDT_REJECT=1', 'default'),
    ('classic', C, 'classic'),
    ('classicnopub', C + ' MSI4NT_NO_PUBLISH', 'classic-nopub'),
    ('classicnohist', C + ' MSI4NT_NO_HISTORY', 'classic'),
    ('classicnopic', C + ' MSI4NT_NO_PIC_MODE', 'classic'),
    ('classicen', C + ' MSI4NT_PIC_ENABLE', 'classic'),
    ('classicnote', C + ' MSI4NT_TEST_BUILD MSI4NT_TEST_PIC_NOTE_PORT=0xE9', 'classic'),
    ('classicoff', C + ' MSI4NT_PIC_ENABLE MSI4NT_TEST_BUILD MSI4NT_TEST_PIC_SOFTOFF=1', 'classic'),
    ('classicold', 'MSI4NT_LEGACY_NT MSI4NT_NT35 MSI4NT_NT31 MSI4NT_PIC_MODE', 'classic'),
    ('classictrace', C + ' TRACE', 'classic'),
]
AMD64 = [(n, d, {'default': 'default-amd64', 'caller': 'caller-amd64'}.get(l, l)) for n, d, l in X86
         if n in ('default', 'nonative', 'nopublish', 'nohistory', 'history4', 'caller', 'trace',
                  'hosted', 'hostedw', 'hostedcaller', 'hostedold', 'testhook', 'testbound')]
# macros, a part of the header's own message
REFUSE86 = [
    ('MSI4NT_NT35', 'MSI4NT_NT35 is for the classic build'),
    ('MSI4NT_PIC_ENABLE', 'MSI4NT_PIC_ENABLE is for the classic PIC-mode path only'),
    ('MSI4NT_NO_PIC_MODE MSI4NT_PIC_MODE', 'contradict each other'),
    ('MSI4NT_PIC_MODE MSI4NT_CALLER_AFFINITY', 'MSI4NT_PIC_MODE in a WDM build is for x86'),
    (C + ' MSI4NT_CALLER_AFFINITY', 'whose image must load on NT 4.0'),
    ('MSI4NT_NT4_DDK', 'MSI4NT_NT4_DDK is for'),
    (C + ' MSI4NT_TEST_PIC_NOTE_PORT=0xE9', 'MSI4NT_TEST_PIC_NOTE_PORT is for test builds'),
    ('MSI4NT_TEST_THREAD_STATUS=0xC000009AL', 'MSI4NT_TEST_THREAD_STATUS is for test builds'),
]
REFUSE64 = [(C, 'MSI4NT_CLASSIC_NT is for x86'),
            ('MSI4NT_PIC_MODE', 'MSI4NT_PIC_MODE in a WDM build is for x86')]

def unix(p):
    """A path as the MinGW-w64 commands see it."""
    p = os.path.abspath(p).replace('\\', '/')
    if MINGW[:1] == ['wsl'] and p[1:2] == ':':
        return '/mnt/%s%s' % (p[0].lower(), p[2:])
    return p

def run(argv, env=None, cwd=None):
    e = dict(E)
    e['MSYS_NO_PATHCONV'] = '1'
    if env:
        e.update(env)
    p = subprocess.run(argv, capture_output=True, env=e, stdin=subprocess.DEVNULL, cwd=cwd)
    return p.returncode, (p.stdout + p.stderr).decode('utf-8', 'replace').replace('\r', '')

def must(argv, env=None):
    c, text = run(argv, env)
    if c:
        raise SystemExit('%s: %s' % (' '.join(argv[:4]), text))
    return text

class Tool:
    amd64 = False
    rtd = ''
    entry = 'DriverEntry@8'
    def prepare(self, out):
        pass
    def defines(self, d):
        return [x if x != 'TRACE' else TRACE for x in d.split()]

class Microsoft(Tool):
    """Visual C++ 6.0 (x86) or the compilers of WDK 7.1 (amd64)."""
    def __init__(self, amd64=False):
        self.amd64 = amd64
        if amd64:
            self.name, self.entry = 'wdk64', 'DriverEntry'
            b = os.path.join(WDK, 'bin', 'x86', 'amd64')
            path = [b, os.path.join(WDK, 'bin', 'x86')]
            self.cf = ('/nologo /c /W3 /O2 /Gy /GF /Zl /GS- /D_AMD64_=1 /DAMD64 /D_WIN64 /D_WIN32_WINNT=0x0502 '
                       '/DWINVER=0x0502 /DNTDDI_VERSION=0x05020100 /DNDEBUG').split()
            self.inc = [os.path.join(WDK, 'inc', x) for x in ('ddk', 'api', 'crt')]
            self.libs = [os.path.join(WDK, 'lib', 'wnet', 'amd64', x) for x in ('ntoskrnl.lib', 'hal.lib')]
            self.lib = [os.path.join(WDK, 'lib', 'wnet', 'amd64'), os.path.join(WDK, 'lib', 'crt', 'amd64')]
        else:
            self.name = 'vc6'
            b = os.path.join(VC6, 'VC98', 'Bin')
            path = [b, os.path.join(VC6, 'Common', 'MSDev98', 'Bin')]
            self.cf = ('/nologo /c /W3 /Gz /O2 /Oy- /Gy /GF /Zl /D_X86_=1 /Di386=1 /DSTD_CALL /DCONDITION_HANDLING=1 '
                       '/DNT_UP=0 /DNT_INST=0 /DWIN32=100 /D_NT1X_=100 /DWINNT=1 /DWIN32_LEAN_AND_MEAN=1 /DDEVL=1 '
                       '/DFPO=0 /DNDEBUG').split()
            self.inc = [os.path.join(DDK, 'inc', 'ddk'), os.path.join(DDK, 'inc'), os.path.join(VC6, 'VC98', 'Include')]
            self.libs = [os.path.join(DDK, 'libfre', 'i386', x) for x in ('ntoskrnl.lib', 'hal.lib')]
            self.lib = [os.path.join(VC6, 'VC98', 'Lib')]
        self.cl, self.ld = os.path.join(b, 'cl.exe'), os.path.join(b, 'link.exe')
        self.env = {'PATH': os.pathsep.join(path + [E.get('PATH', '')]), 'LIB': os.pathsep.join(self.lib), 'INCLUDE': ''}
    def compile(self, src, obj, defs, cpp=False, inc=()):
        f = list(self.cf)
        if not self.amd64:
            f.append('/D_WIN32_WINNT=0x0500')
        return run([self.cl] + f + ['/D' + d for d in self.defines(defs)] + (['/TP'] if cpp else []) +
                   ['/I' + i for i in list(inc) + self.inc] + ['/Fo' + obj, src], self.env)
    def link(self, obj, out, classic=False):
        if self.amd64:
            v = ['/subsystem:native,5.02', '/machine:amd64']
        elif classic:
            v = ['/subsystem:native,3.10', '/osversion:3.10', '/version:3.10', '/align:0x200']
        else:
            v = ['/subsystem:native,5.00']
        return run([self.ld, '/nologo', '/driver'] + v + ['/entry:' + self.entry, '/base:0x10000', '/nodefaultlib',
                   '/release', '/incremental:no', '/opt:noref', '/out:' + out, obj] + self.libs, self.env)
    def program(self, src, out, defs, inc, kernel):
        """A console program, with the kit's kernel headers or without."""
        f = self.cf if kernel else [x for x in self.cf if x.startswith('/n') or x in ('/W3', '/GS-', '/D_AMD64_=1')]
        f = [x for x in f if x not in ('/c', '/Zl', '/Gz')]
        extra = ['/MD', '/DWIN32'] if self.amd64 and not kernel else []
        use = self.inc if kernel or not self.amd64 else [os.path.join(WDK, 'inc', x) for x in ('api', 'crt')]
        if not self.amd64 and not kernel:
            use = self.inc[2:]
        o = out + '.obj'
        r = run([self.cl] + f + extra + ['/D' + d for d in defs.split()] + ['/c'] + ['/I' + i for i in list(inc) + use] +
                ['/Fo' + o, src], self.env)
        if r[0]:
            return r
        l = ['msvcrt.lib', 'kernel32.lib'] if self.amd64 else ['libc.lib', 'kernel32.lib']
        q = run([self.ld, '/nologo', '/subsystem:console' + (',5.02' if self.amd64 else ',4.00'), '/out:' + out, o] + l, self.env)
        return q[0], r[1] + q[1]

class Watcom(Tool):
    name = 'watcom'
    def __init__(self):
        self.bin = os.path.join(WAT, 'binnt64')
        self.env = {'WATCOM': WAT, 'PATH': self.bin + os.pathsep + E.get('PATH', ''), 'INCLUDE': '', 'WCC386': '',
                    'LIB': '', 'WPP386': ''}
        self.inc = [os.path.join(WAT, 'h', 'nt', 'ddk'), os.path.join(WAT, 'h', 'nt'), os.path.join(WAT, 'h')]
        self.cf = '-zq -bt=nt -s -zl -ox -ei -zp8 -w3 -d_X86_=1 -d_WIN32_WINNT=0x0500 -dNDEBUG -dPOOL_TAGGING=1'.split()
        self.cpu = '-3s'
        self.out = None
    def prepare(self, out):
        """Two things a command line cannot say: a macro with parameters,
        and wdm.h as C++ (it names a structure IO_CSQ by a wrong tag)."""
        self.out = out
        with open(os.path.join(out, 'trace.h'), 'w') as f:
            f.write('#define MSI4NT_TRACE(a) (void)DbgPrint a\n')
        with open(os.path.join(out, 'nt3.lbc'), 'w') as f:     # what the kit's libraries leave out
            for d, n in (('hal.dll', 'KeRaiseIrql@8'), ('hal.dll', 'KeLowerIrql@4'), ('ntoskrnl.exe', 'ObDereferenceObject@4'),
                         ('ntoskrnl.exe', 'IoCompleteRequest@8'), ('ntoskrnl.exe', 'KeNumberProcessors')):
                f.write("++'_%s'.'%s'..'%s'\n" % (n, d, n.split('@')[0]))
        must([os.path.join(self.bin, 'wlib.exe'), '-q', '-b', '-n', os.path.join(out, 'nt3.lib'), '@' + os.path.join(out, 'nt3.lbc')], self.env)
        os.makedirs(os.path.join(out, 'cpp'), exist_ok=True)
        with open(os.path.join(self.inc[0], 'wdm.h')) as f:
            text = f.read()
        with open(os.path.join(out, 'cpp', 'wdm.h'), 'w') as f:
            f.write(re.sub(r'struct IO_CSQ(\s)', r'struct _IO_CSQ\1', text))
    def cc(self, src, obj, defs, cpp, inc, flags):
        if 'TRACE' in defs.split():
            flags = flags + ['-fi=' + os.path.join(self.out, 'trace.h')]
            defs = defs.replace('TRACE', '')
        if cpp:         # 583: the kit repeats a typedef; 628: its UNREFERENCED_PARAMETER
            flags, inc = flags + ['-wcd=583', '-wcd=628'], [os.path.join(self.out, 'cpp')] + inc
        return run([os.path.join(self.bin, 'wpp386.exe' if cpp else 'wcc386.exe')] + flags +
                   ['-d' + d for d in defs.split()] + ['-i=' + i for i in inc] + ['-fo=' + obj, src], self.env,
                   self.out)        # it leaves its .err files where it runs
    def compile(self, src, obj, defs, cpp=False, inc=()):
        return self.cc(src, obj, defs, cpp, list(inc) + self.inc, self.cf + [self.cpu])
    def link(self, obj, out, classic=False):
        lib = os.path.join(WAT, 'lib386', 'nt', 'ddk')
        v = '3.10' if classic else '5.00'
        r = run([os.path.join(self.bin, 'wlink.exe'), 'option', 'quiet', 'format', 'windows', 'nt', 'runtime', 'native=' + v,
                 'option', 'nodefaultlibs,noextension,nostdcall,start=\'_DriverEntry@8\',offset=0x10000,objalign=0x1000,osversion=' + v +
                 ',checksum', 'name', out, 'file', obj,
                 'library', os.path.join(self.out, 'nt3.lib') + ',' + os.path.join(lib, 'ntoskrnl.lib') + ',' + os.path.join(lib, 'hal.lib') + ',' + os.path.join(WAT, 'lib386', 'nt', 'clib3s.lib')], self.env)
        return r
    def program(self, src, out, defs, inc, kernel):
        f = [x for x in self.cf if x not in ('-zl',)]
        o = out + '.obj'
        r = self.cc(src, o, defs, False, list(inc) + (self.inc if kernel else self.inc[1:]), f + [self.cpu])
        if r[0]:
            return r
        l = os.path.join(WAT, 'lib386')
        q = run([os.path.join(self.bin, 'wlink.exe'), 'option', 'quiet', 'format', 'windows', 'nt', 'runtime', 'console', 'name', out,
                 'file', o, 'libpath', l, 'libpath', os.path.join(l, 'nt'), 'library', 'kernel32.lib,user32.lib'], self.env)
        return q[0], r[1] + q[1]

class Mingw(Tool):
    def __init__(self, amd64=False, rtd=''):
        self.amd64, self.rtd = amd64, rtd
        self.name = 'mingw64' if amd64 else 'mingw-rtd' if rtd else 'mingw'
        self.triple = 'x86_64-w64-mingw32' if amd64 else 'i686-w64-mingw32'
        if amd64:
            self.entry = 'DriverEntry'
        self.cf = ('-O2 -ffreestanding -fno-builtin -fno-strict-aliasing '
                   '-fno-stack-protector -Wall -DNDEBUG').split()
        self.cf += ['-D_WIN32_WINNT=0x0502', '-DNTDDI_VERSION=0x05020100'] if amd64 else \
                   ['-D_WIN32_WINNT=0x0500', '-march=i486', '-fno-asynchronous-unwind-tables'] + ([rtd] if rtd else [])
        # wdm.h asks for NTDDI_WINVISTA, which no header defines: without
        # it the kit's headers do not compile for a system before Vista
        self.cf.append('-DNTDDI_WINVISTA=0x06000000')
        self.sys = ['-isystem', '/usr/%s/include/ddk' % self.triple]
    def prepare(self, out):
        self.out = out
        r = self.gcc(['-c'] + self.cf + ['-fno-tree-loop-distribute-patterns', unix(os.path.join(HERE, 'gccmem.c')), '-o',
                                         unix(os.path.join(out, 'gccmem.o'))])
        if r[0]:
            raise SystemExit(r[1])
    def gcc(self, args):
        return run(MINGW + [self.triple + '-gcc'] + args)
    def compile(self, src, obj, defs, cpp=False, inc=(), more=()):
        c = ['-D__INTRINSIC_DEFINED_InterlockedBitTestAnd' + x for x in ('Set', 'Reset')]   # the kit defines them twice
        return self.gcc(['-c'] + self.cf + list(more) + (c if cpp else []) + ['-D' + d for d in self.defines(defs)] + (['-x', 'c++'] if cpp else ['-x', 'c']) +
                        ['-I' + unix(i) for i in inc] + self.sys + [unix(src), '-o', unix(obj)])
    def libraries(self, obj):
        """With -mrtd GCC writes a stdcall name without its @n, which the
        kit's libraries do not have: import libraries for this object."""
        text = must(MINGW + [self.triple + '-nm', '-u', unix(obj)])
        names = {'hal.dll': set(), 'ntoskrnl.exe': set()}
        for n in re.findall(r'U (?:__imp_|(?=_\w))(\S+)', text):
            plain = n.lstrip('@_').split('@')[0]
            if plain in ('memset', 'memcpy'):
                continue
            names['hal.dll' if plain in HAL else 'ntoskrnl.exe'].add(n if n.startswith('@') else plain)
        libs = []
        for dll, l in sorted(names.items()):
            if l:
                b = '%s.%s' % (obj, dll)
                with open(b + '.def', 'w') as f:
                    f.write('LIBRARY %s\nEXPORTS\n%s\n' % (dll, '\n'.join('  ' + x for x in sorted(l))))
                must(MINGW + [self.triple + '-dlltool', '-k', '-d', unix(b + '.def'), '-l', unix(b + '.a')])
                libs.append(unix(b + '.a'))
        return libs
    def link(self, obj, out, classic=False):
        v = '3.10' if classic else '5.02' if self.amd64 else '5.00'
        major, minor = v.split('.')
        u = '' if self.amd64 else '_'
        if classic:     # NT 3.1's loader clears no uninitialized section
            must(MINGW + [self.triple + '-objcopy', '--rename-section', '.bss=.data,alloc,load,contents,data', unix(obj)])
        r = self.gcc(['-shared', '-nostdlib', '-s'] + ['-Wl,' + x for x in (
            '--entry,%s%s' % (u, self.entry), '--image-base,0x10000', '--file-alignment,0x200', '--section-alignment,0x1000',
            '--disable-dynamicbase', '--no-insert-timestamp', '--exclude-all-symbols', '--subsystem,native:' + v,
            '--major-os-version,' + major, '--minor-os-version,' + minor,
            '--major-image-version,' + major, '--minor-image-version,' + minor)] +
            ['-o', unix(out), unix(obj), unix(os.path.join(self.out, 'gccmem.o'))] +
            (self.libraries(obj) if self.rtd else ['-lntoskrnl', '-lhal']) + ['-lgcc'])
        if 'cannot find entry' in r[1]:
            return 1, r[1] + 'error: no entry point'
        if r[0] == 0:
            finish(out)
        return r
    def program(self, src, out, defs, inc, kernel):
        f = ['-O2', '-Wall', '-fno-strict-aliasing'] + ([x for x in self.cf if x.startswith('-D')] if kernel else [])
        return self.gcc(f + ['-D' + d for d in defs.split()] + ['-I' + unix(i) for i in inc] +
                        (self.sys if kernel else []) + [unix(src), '-o', unix(out)])

HAL = set('''KeGetCurrentIrql KeRaiseIrql KeLowerIrql KfRaiseIrql KfLowerIrql KfAcquireSpinLock KfReleaseSpinLock
    KeAcquireSpinLock KeReleaseSpinLock KeStallExecutionProcessor KeQueryPerformanceCounter HalGetInterruptVector
    READ_PORT_UCHAR WRITE_PORT_UCHAR READ_PORT_ULONG WRITE_PORT_ULONG HalTranslateBusAddress HalGetBusData HalGetBusDataByOffset HalSetBusDataByOffset HalAssignSlotResources'''.split())

STANDARDS = ('gnu89', 'gnu99', 'gnu11', 'gnu17', 'gnu++11', 'gnu++17', 'gnu++20', 'gnu++23')
# the examples a driver author reads, their macros, their own folder, x86 only
EXAMPLES = [
    ('readme-example', 'test/guide/readme-example.c', 'MSI4NT_NO_PUBLISH', '', False),
    ('msgguide', 'src/samples/guide/msgguide.c', '', 'src/samples/guide', False),
    ('msgsmpl', 'src/samples/platform/msgsmpl.c', '', 'src/samples/platform/wdm', False),
    ('msgsmpl classic', 'src/samples/platform/msgsmpl.c', 'MSGSMPL_CLASSIC_NT', '', True),
]

def finish(path):
    """What ld leaves out of a driver: no DLL flag, the checksum."""
    import pefile
    p = pefile.PE(path)
    p.OPTIONAL_HEADER.DllCharacteristics = 0
    p.FILE_HEADER.Characteristics &= ~0x2000
    data = p.write()
    p.close()
    p = pefile.PE(data=bytes(data))
    p.OPTIONAL_HEADER.CheckSum = p.generate_checksum()
    data = p.write()
    p.close()
    with open(path, 'wb') as f:
        f.write(data)

def manifest(name):
    return names(os.path.join(ROOT, 'test', 'build', 'imports-%s.txt' % name))

def names(path):
    with open(path) as f:
        l = [x.strip() for x in f if '!' in x and not x.startswith(';')]
    return set(x.split('!')[0].lower() + '!' + x.split('!')[1] for x in l)

FREE = 'ntoskrnl.exe!ExFreePool'
def image(path, imports=None, exact=False, classic=False, amd64=False, extra=(), gnu=False):
    """The faults of an image as text, and one line that describes it."""
    import pefile
    bad = []
    p = pefile.PE(path)
    p.parse_data_directories()
    got = set()
    for d in getattr(p, 'DIRECTORY_ENTRY_IMPORT', []):
        for i in d.imports:
            got.add(d.dll.decode().lower() + '!' + (i.name.decode() if i.name else '#%d' % i.ordinal))
    if imports is not None:
        want = (manifest(imports) if isinstance(imports, str) else imports) | set(extra)
        if gnu and FREE + 'WithTag' in want:    # its ExFreePool is the routine of that name
            want = want - {FREE + 'WithTag'} | {FREE}
        bad += ['imports ' + x + ', not on the list' for x in sorted(got - want)]
        if exact:
            bad += ['lacks the import ' + x for x in sorted(want - set(extra) - got)]
    o, f = p.OPTIONAL_HEADER, p.FILE_HEADER
    if f.Machine != (0x8664 if amd64 else 0x14C): bad.append('machine %04x' % f.Machine)
    if o.Subsystem != 1: bad.append('subsystem %d, not native' % o.Subsystem)
    if o.CheckSum != p.generate_checksum(): bad.append('checksum %08x, should be %08x' % (o.CheckSum, p.generate_checksum()))
    if f.Characteristics & 1 or (not amd64 and o.DATA_DIRECTORY[5].Size == 0): bad.append('no base relocations')
    if amd64 and o.DATA_DIRECTORY[3].Size < 12 * 50: bad.append('no unwind table')
    if o.DllCharacteristics & 0x40: bad.append('dynamic base')
    if not f.Characteristics & 2: bad.append('not marked executable')
    if p.get_overlay_data_start_offset() is not None and p.get_overlay_data_start_offset() & 3: bad.append('odd tail')
    if not any(s.Characteristics & 0x20000000 and s.VirtualAddress <= o.AddressOfEntryPoint <
               s.VirtualAddress + s.Misc_VirtualSize for s in p.sections): bad.append('entry point outside the code')
    v = (3, 10) if classic else (5, 2) if amd64 else (5, 0)
    if (o.MajorSubsystemVersion, o.MinorSubsystemVersion) != v:
        bad.append('subsystem version %d.%d' % (o.MajorSubsystemVersion, o.MinorSubsystemVersion))
    end = 0
    for s in p.sections:
        if s.VirtualAddress < end: bad.append('sections overlap')
        end = s.VirtualAddress + max(s.Misc_VirtualSize, s.SizeOfRawData)
        if classic and s.Misc_VirtualSize > s.SizeOfRawData:
            bad.append('uninitialized data in %s (NT 3.1)' % s.Name.rstrip(b'\0').decode())
        if s.Characteristics & 0x02000000 and s.Name.rstrip(b'\0') not in (b'INIT', b'.reloc'):
            bad.append('discardable section %s' % s.Name.rstrip(b'\0').decode())
    with open(path, 'rb') as h:
        data = h.read()
    if not re.search(rb'msi4nt [0-9]+ \(c\) 2026 Yeo Kheng Meng', data): bad.append('no signature')
    if not amd64 and re.search(rb'\x64(\xA1|\x8B[\x05\x0D\x15\x1D\x25\x2D\x35\x3D])\x18\0\0\0', data):
        bad.append('reads FS:[18h], which in the kernel is not the processor control region')
    if o.FileAlignment and len(data) < p.sections[-1].PointerToRawData + p.sections[-1].SizeOfRawData: bad.append('cut short')
    line = '%d bytes, %d imports, %s, align %x' % (len(data), len(got), ' '.join(
        s.Name.rstrip(b'\0').decode() for s in p.sections), o.SectionAlignment)
    p.close()
    return bad, line

def quotes(name):
    """Every block of the README after a "sample:" line is that file's region."""
    with open(os.path.join(ROOT, name), encoding='utf-8') as f:
        text = f.read()
    blocks = re.findall(r'<!-- sample: (\S+) (\S+) -->\n```c\n(.*?)```', text, re.S)
    for path, region, block in blocks:
        with open(os.path.join(ROOT, path)) as f:
            source = f.read()
        m = re.findall(r'/\* guide-begin %s \*/\n(.*?)/\* guide-end %s \*/' % (region, region), source, re.S)
        if m != [block]:
            return False, '%s is not the text of %s' % (region, path)
    return len(blocks) == 3, '%d blocks as in their file' % len(blocks)

TOOLS = collections.OrderedDict((t.name, t) for t in (
    Microsoft(), Watcom(), Mingw(), Mingw(rtd='-mrtd'), Microsoft(True), Mingw(True)))
# how many checks primload makes: fewer means a routine the build should have is not there
CHECKS86 = {'default': 39, 'nopic': 32, 'classic': 41, 'classicen': 42, 'hosted': 39, 'caller': 22}
CHECKS64 = 14
WARN = re.compile(r'warning', re.I)

def main():
    a = argparse.ArgumentParser()
    a.add_argument('--tools', default=','.join(TOOLS))
    a.add_argument('--tree', default=ROOT)
    a.add_argument('--out', default=os.path.join(ROOT, 'out', 'compilers'))
    a.add_argument('--jobs', type=int, default=4)
    groups = 'configs,standards,refusals,sample,example,layout,primitives,host'
    a.add_argument('--what', default=groups)
    a = a.parse_args()
    a.tree, a.out = os.path.abspath(a.tree), os.path.abspath(a.out)
    what, inc = a.what.split(','), [os.path.join(a.tree, 'src', 'include')]
    if set(what) - set(groups.split(',')) or set(a.tools.split(',')) - set(TOOLS):
        raise SystemExit('--what: %s; --tools: %s' % (groups, ','.join(TOOLS)))
    common = os.path.join(a.tree, 'src', 'samples', 'common')
    bad = []
    def say(tool, name, text, ok):
        print('%-9s %-22s %s%s' % (tool, name, 'ok   ' if ok else 'DIFF ', text), flush=True)
        if not ok:
            bad.append((tool, name))
    def first(text, n=3):
        l = [x.strip() for x in text.split('\n') if re.search(r'error|warning|undefined|unresolved', x, re.I)]
        k = collections.Counter(re.sub(r'^.*?(?=(fatal )?(error|warning|undefined|unresolved))', '', x, flags=re.I) for x in l)
        return '%d line(s): ' % len(l) + ' | '.join(l[:n]) if l else text.strip()[:200]
    def folder(t):
        d = os.path.join(a.out, t.name)
        os.makedirs(d, exist_ok=True)
        return d
    def config(t, cfg, cpp):
        name, defs, imports = cfg
        n = name + ('_cpp' if cpp else '')
        o, s = os.path.join(folder(t), n + '.obj'), os.path.join(folder(t), n + '.sys')
        classic = imports.startswith('classic')
        src = os.path.join(ROOT, 'test', 'build', 'configs.c')
        r = t.compile(src, o, defs + ' CONFIGS_DECLARATIONS_ONLY', cpp, inc)
        if r[0]:
            return t, n, 'declarations do not compile: ' + first(r[1]), False
        warn = len(WARN.findall(r[1]))
        r = t.compile(src, o, defs, cpp, inc)
        if r[0]:
            return t, n, 'does not compile: ' + first(r[1]), False
        warn += len(WARN.findall(r[1]))
        text = first(r[1]) if warn else ''
        r = t.link(o, s, classic)
        if r[0] or not os.path.exists(s):
            return t, n, 'does not link: ' + first(r[1]), False
        b, line = image(s, imports, name in ('default', 'classic', 'classicnopub', 'caller'), classic, t.amd64,
                        ('ntoskrnl.exe!DbgPrint',) if 'TRACE' in defs else (), isinstance(t, Mingw))
        if warn:
            b.append('%d warnings: %s' % (warn, text))
        return t, n, '; '.join(b) if b else line, not b
    def standard(t, name, src, defs, own, k):
        """One source in every language standard, every warning an error.
        The examples share headers whose functions none uses all of: that
        one warning is off for them."""
        o, bad = os.path.join(folder(t), 'std%d.obj' % k), []
        for s in STANDARDS:
            more = ['-std=' + s, '-Wextra', '-Werror'] + (['-Wno-unused-function'] if own is not None else [])
            c, text = t.compile(os.path.join(a.tree if src.startswith('src/') else ROOT, src), o, defs, '++' in s,
                                inc + ([common, os.path.join(a.tree, own)] if own else [common] if own is not None else []), more)
            if c or WARN.search(text):
                bad.append('%s: %s' % (s, first(text)))
        return t, 'standards ' + name, '; '.join(bad) if bad else '%s without a warning' % ', '.join(STANDARDS), not bad
    def sample(t, classic):
        n = 'classic' if classic else 'wdm'
        o, s = os.path.join(folder(t), 'sample-%s.obj' % n), os.path.join(folder(t), 'sample-%s.sys' % n)
        r = t.compile(os.path.join(a.tree, 'src', 'samples', 'platform', 'msgsmpl.c'), o,
                      'MSGSMPL_CLASSIC_NT' if classic else '', False, inc + [common])
        text = ' (%d warnings)' % len(WARN.findall(r[1])) if WARN.search(r[1]) else ''
        if r[0]:
            return t, 'sample ' + n, 'does not compile: ' + first(r[1]), False
        if 'incompatible' in r[1]:
            return t, 'sample ' + n, 'a routine of another calling convention: ' + first(r[1]), False
        r = t.link(o, s, classic)
        if r[0]:
            return t, 'sample ' + n, 'does not link: ' + first(r[1]), False
        lists = ('imports-classic', 'nt-legacy/imports-glue-classic') if classic else \
                ('imports-default-amd64', 'wdm/imports-glue-amd64') if t.amd64 else ('imports-default', 'wdm/imports-x86')
        allowed = manifest(lists[0][8:]) | names(os.path.join(ROOT, 'src', 'samples', 'platform', lists[1] + '.txt'))
        b, line = image(s, allowed, False, classic, t.amd64, (), isinstance(t, Mingw))
        return t, 'sample ' + n, ('; '.join(b) if b else line) + text, not b
    def example(t, cpp):
        n = 'example' + ('_cpp' if cpp else '')
        o, s = os.path.join(folder(t), n + '.obj'), os.path.join(folder(t), n + '.sys')
        r = t.compile(os.path.join(ROOT, 'test', 'guide', 'readme-example.c'), o, 'MSI4NT_NO_PUBLISH', cpp, inc)
        text = ' (%d warnings)' % len(WARN.findall(r[1])) if WARN.search(r[1]) else ''
        if r[0] == 0:
            r = t.link(o, s)
        if r[0]:
            return t, n, 'does not build: ' + first(r[1]), False
        b, line = image(s, 'default-amd64' if t.amd64 else 'default', False, False, t.amd64, (), isinstance(t, Mingw))
        return t, n, ('; '.join(b) if b else line) + text, not b
    def refusal(t, r, k):
        o = os.path.join(folder(t), 'refuse%d.obj' % k)
        c, text = t.compile(os.path.join(ROOT, 'test', 'build', 'configs.c'), o, r[0], False, inc)
        ok = c != 0 and r[1] in text
        return t, 'refusal %s' % r[0][:60], 'by its own message' if ok else 'not refused by the message: ' + first(text), ok
    tools = [TOOLS[x] for x in a.tools.split(',')]
    for t in tools:
        t.prepare(folder(t))
    with concurrent.futures.ThreadPoolExecutor(a.jobs) as pool:
        jobs = []
        for t in tools:
            if 'configs' in what:
                for cfg in (AMD64 if t.amd64 else X86):
                    jobs += [pool.submit(config, t, cfg, False), pool.submit(config, t, cfg, True)]
            if 'standards' in what and isinstance(t, Mingw):
                l = [(n + (' declarations' if d else ''), os.path.join('test', 'build', 'configs.c'), m + d, None)
                     for n, m, i in (AMD64 if t.amd64 else X86) for d in ('', ' CONFIGS_DECLARATIONS_ONLY')]
                l += [(n, s, m, own) for n, s, m, own, x86 in EXAMPLES if not (x86 and t.amd64)]
                jobs += [pool.submit(standard, t, *x, k) for k, x in enumerate(l)]
            if 'sample' in what:
                jobs += [pool.submit(sample, t, k) for k in ((False,) if t.amd64 else (False, True))]
            if 'example' in what:
                jobs += [pool.submit(example, t, k) for k in (False, True)]
            if 'refusals' in what:
                jobs += [pool.submit(refusal, t, r, k) for k, r in enumerate(REFUSE64 if t.amd64 else REFUSE86)]
        for j in jobs:
            t, n, text, ok = j.result()
            say(t.name, n, text, ok)
    if 'example' in what:
        ok, text = quotes('README.md')
        say('README', 'example', text, ok)
    if 'layout' in what:
        model = {}
        for ms in [TOOLS['wdk64' if x else 'vc6'] for x in sorted(set(t.amd64 for t in tools))]:
            exe = os.path.join(folder(ms), 'layout.exe')
            c, text = ms.program(os.path.join(HERE, 'layout.c'), exe, '', inc, True)
            if c == 0:
                c, text = run([exe])
            if c:
                raise SystemExit('layout, %s: %s' % (ms.name, text))
            model[ms.amd64] = (ms.name, text)
        for t in tools:
            exe = os.path.join(folder(t), 'layout.exe')
            r = t.program(os.path.join(HERE, 'layout.c'), exe, '', inc, True)
            if r[0]:
                say(t.name, 'layout', 'does not build: ' + first(r[1]), False)
                continue
            c, text = run([exe])
            lines = text.split()
            m = model[t.amd64]
            d = [y for x, y in zip(m[1].split('\n'), text.split('\n')) if x != y]
            ok = c == 0 and m[1] == text
            say(t.name, 'layout', '%d values as %s' % (text.count('\n'), m[0]) if ok else
                'not as %s: %s' % (m[0], '; '.join(d[:8])), ok)
    if 'primitives' in what:
        for t in tools:
            ms = TOOLS['wdk64' if t.amd64 else 'vc6']
            loader = os.path.join(folder(ms), 'primload.exe')
            hdr = [HERE]
            r = ms.program(os.path.join(HERE, 'primload.c'), loader, '', hdr, False)
            if r[0]:
                say(ms.name, 'primload', 'does not build: ' + first(r[1]), False)
                continue
            for cfg in ('default', 'nopic', 'classic', 'classicen', 'hosted', 'caller'):
                k = [x for x in (AMD64 if t.amd64 else X86) if x[0] == cfg]
                if not k:
                    continue
                for cpp in (False, True):
                    n = 'prim_' + cfg + ('_cpp' if cpp else '')
                    o, s = os.path.join(folder(t), n + '.obj'), os.path.join(folder(t), n + '.sys')
                    r = t.compile(os.path.join(HERE, 'primitives.c'), o, k[0][1], cpp, inc + [HERE])
                    if r[0]:
                        say(t.name, n, 'does not compile: ' + first(r[1]), False)
                        continue
                    r = t.link(o, s, cfg.startswith('classic'))
                    if r[0]:
                        say(t.name, n, 'does not link: ' + first(r[1]), False)
                        continue
                    c, text = run([loader, s])
                    ok = c == 0 and text == 'primload: %d checks, 0 failed\n' % (CHECKS64 if t.amd64 else CHECKS86[cfg])
                    say(t.name, n, text.strip().replace('\n', '; ') or 'ended with %08x' % (c & 0xFFFFFFFF), ok)
    if 'host' in what:
        for t in tools:
            for src, i in (('test_core', inc), ('test_samples', [common])):
                exe = os.path.join(folder(t), src + '.exe')
                r = t.program(os.path.join(ROOT, 'test', 'host', src + '.c'), exe, '', i, False)
                if r[0]:
                    say(t.name, src, 'does not build: ' + first(r[1]), False)
                    continue
                c, text = run([exe])
                w = len(WARN.findall(r[1]))
                say(t.name, src, text.strip().split('\n')[-1][:160] + (' (%d warnings)' % w if w else ''), c == 0)
    print('check-compilers: %d differences' % len(bad))
    return min(len(bad), 100)

if __name__ == '__main__':
    sys.exit(main())

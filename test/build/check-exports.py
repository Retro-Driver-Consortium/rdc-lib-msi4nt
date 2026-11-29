# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
"""Check a module!name manifest against each labelled kernel/HAL pair."""
import pathlib
import struct
import sys


def exports(path):
    """Read a PE file as data; export RVAs may name code or data."""
    data = path.read_bytes()

    def u16(at):
        return struct.unpack_from('<H', data, at)[0]

    def u32(at):
        return struct.unpack_from('<I', data, at)[0]

    if data[:2] != b'MZ':
        raise ValueError('missing MZ signature')
    nt = u32(0x3c)
    if data[nt:nt + 4] != b'PE\0\0':
        raise ValueError('missing PE signature')
    opt = nt + 24
    magic = u16(opt)
    if magic not in (0x10b, 0x20b):
        raise ValueError('unsupported optional header')
    directory = opt + (96 if magic == 0x10b else 112)
    table = opt + u16(nt + 20)
    sections = []
    for i in range(u16(nt + 6)):
        at = table + i * 40
        sections.append((u32(at + 12), u32(at + 16), u32(at + 20)))

    def offset(rva, size=1):
        if rva < u32(opt + 60) and rva + size <= len(data):
            return rva
        for va, raw_size, raw in sections:
            if va <= rva and rva - va + size <= raw_size:
                at = raw + rva - va
                if at + size <= len(data):
                    return at
        raise ValueError('RVA outside file data')

    rva, span = u32(directory), u32(directory + 4)
    if not rva or span < 40:
        return set()
    exp = offset(rva, 40)
    count, names = u32(exp + 20), u32(exp + 24)
    funcs = offset(u32(exp + 28), count * 4)
    strings = offset(u32(exp + 32), names * 4)
    ords = offset(u32(exp + 36), names * 2)
    result = set()
    for i in range(names):
        ordinal = u16(ords + i * 2)
        if ordinal >= count or not u32(funcs + ordinal * 4):
            continue
        at = offset(u32(strings + i * 4))
        end = data.index(b'\0', at)
        result.add(data[at:end].decode('ascii'))
    return result


def main(argv):
    if len(argv) < 3:
        print('Usage: check-exports.py <list> <label>=<dir> [...]', file=sys.stderr)
        return 2
    manifest = []
    for line in pathlib.Path(argv[1]).read_text(encoding='ascii').splitlines():
        line = line.strip()
        if line and not line.startswith(';'):
            module, name = line.split('!', 1)
            manifest.append((module.lower(), name, line))
    missing = False
    for arg in argv[2:]:
        label, directory = arg.split('=', 1)
        files = {p.name.lower(): p for p in pathlib.Path(directory).iterdir() if p.is_file()}
        modules = {}
        for module in {m for m, _, _ in manifest}:
            modules[module] = exports(files[module])
        for module, name, line in manifest:
            present = name in modules[module]
            print('{} {} {}'.format(label, line, 'present' if present else 'MISSING'))
            missing |= not present
    return int(missing)


if __name__ == '__main__':
    try:
        sys.exit(main(sys.argv))
    except (OSError, ValueError, KeyError, struct.error) as error:
        print('check-exports.py: {}'.format(error), file=sys.stderr)
        sys.exit(2)

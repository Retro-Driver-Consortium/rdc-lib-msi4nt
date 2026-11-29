# SPDX-License-Identifier: MPL-2.0
"""m4nfat.py - reads and writes files on the FAT16 partition of a raw disk
image, for m4nprobe.py: the NT 4.0 guest's system disk (whose files a
variant image replaces) and the small transfer disk m4nqemu.fat_make makes.
Written from the FAT specification (Microsoft's "FAT: General Overview of
On-Disk Format"). Only what the probe needs: FAT16, the first partition of
the master boot record, long names read for lookup and never written, new
files created with an 8.3 name in a directory that exists.

  python m4nfat.py get <disk.img> <path> <host file>   copy a file out
"""
import struct
import sys
import time


class FatError(Exception):
    pass


def _short(name):
    """The 11-byte directory form of an 8.3 name; None when it is not one."""
    base, _, ext = name.upper().partition('.')
    ok = set('ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-~!#$%&@^')
    if not base or len(base) > 8 or len(ext) > 3 or not set(base + ext) <= ok:
        return None
    return (base.ljust(8) + ext.ljust(3)).encode('ascii')


class Fat16:
    def __init__(self, path, write=False):
        self.f = open(path, 'r+b' if write else 'rb')
        mbr = self._at(0, 512)
        if mbr[510:512] != b'\x55\xaa':
            raise FatError('no boot record')
        self.part = struct.unpack_from('<I', mbr, 454)[0] * 512
        bs = self._at(self.part, 512)
        (self.bps, self.spc, rsv, self.nfat, self.nroot, tot16, _media,
         self.spf) = struct.unpack_from('<HBHBHHBH', bs, 11)
        tot = tot16 or struct.unpack_from('<I', bs, 32)[0]
        if self.bps != 512 or self.spf == 0:
            raise FatError('not a FAT16 volume this script reads')
        self.fat = self.part + rsv * self.bps
        self.root = self.fat + self.nfat * self.spf * self.bps
        self.data = self.root + self.nroot * 32
        self.csize = self.spc * self.bps
        self.nclu = (tot - rsv - self.nfat * self.spf - self.nroot * 32 // self.bps) // self.spc
        if not 4085 <= self.nclu < 65525:
            raise FatError('not a FAT16 volume (%d clusters)' % self.nclu)
        self.table = bytearray(self._at(self.fat, self.spf * self.bps))

    def close(self):
        self.f.close()

    def _at(self, off, n):
        self.f.seek(off)
        return self.f.read(n)

    def _put(self, off, b):
        if 'w' not in self.f.mode and '+' not in self.f.mode:
            raise FatError('opened for reading only')
        self.f.seek(off)
        self.f.write(b)

    def _next(self, c):
        return struct.unpack_from('<H', self.table, c * 2)[0]

    def _set(self, c, v):
        struct.pack_into('<H', self.table, c * 2, v)

    def _chain(self, c):
        out = []
        while 2 <= c < 0xfff0:
            if c in out or len(out) > self.nclu:
                raise FatError('a cluster chain that loops')
            out.append(c)
            c = self._next(c)
        return out

    def _flush(self):
        for i in range(self.nfat):
            self._put(self.fat + i * self.spf * self.bps, bytes(self.table))
        self.f.flush()

    def _coff(self, c):
        return self.data + (c - 2) * self.csize

    def _dir_slots(self, clu):
        """(offset, 32 bytes) of every slot of a directory; clu 0 is the root."""
        if clu == 0:
            raw = self._at(self.root, self.nroot * 32)
            return [(self.root + i * 32, raw[i * 32:i * 32 + 32]) for i in range(self.nroot)]
        out = []
        for c in self._chain(clu):
            raw = self._at(self._coff(c), self.csize)
            out += [(self._coff(c) + i * 32, raw[i * 32:i * 32 + 32]) for i in range(self.csize // 32)]
        return out

    def _entries(self, clu):
        """(long or short name, offset, entry) of a directory's live entries."""
        out, lfn = [], {}
        for off, e in self._dir_slots(clu):
            if e[0] == 0:
                break
            if e[0] == 0xe5:
                lfn = {}
                continue
            if e[11] == 0x0f:
                part = (e[1:11] + e[14:26] + e[28:32]).decode('utf-16-le', 'replace')
                lfn[e[0] & 0x1f] = part.split('\x00')[0]
                continue
            short = e[0:8].decode('latin-1').rstrip() + (
                '.' + e[8:11].decode('latin-1').rstrip() if e[8:11].strip() else '')
            name = ''.join(lfn[k] for k in sorted(lfn)) if lfn else short
            out.append((name, short, off, e))
            lfn = {}
        return out

    def _find(self, clu, name):
        for n, short, off, e in self._entries(clu):
            if name.upper() in (n.upper(), short.upper()):
                return off, e
        return None

    def _walk(self, path):
        """(directory cluster, offset of the entry, entry) of a path; the
        entry is None when the last part is not there."""
        parts = [p for p in path.replace('/', '\\').split('\\') if p]
        clu = 0
        for p in parts[:-1]:
            hit = self._find(clu, p)
            if hit is None or not hit[1][11] & 0x10:
                raise FatError('no directory %s in %s' % (p, path))
            clu = struct.unpack_from('<H', hit[1], 26)[0]
        hit = self._find(clu, parts[-1])
        return (clu,) + (hit if hit else (None, None))

    def read(self, path):
        _, _, e = self._walk(path)
        if e is None:
            raise FatError('no file ' + path)
        size = struct.unpack_from('<I', e, 28)[0]
        out = b''.join(self._at(self._coff(c), self.csize)
                       for c in self._chain(struct.unpack_from('<H', e, 26)[0]))
        return out[:size]

    def _alloc(self, n):
        free = [c for c in range(2, self.nclu + 2) if self._next(c) == 0][:n]
        if len(free) < n:
            raise FatError('the volume is full')
        for a, b in zip(free, free[1:] + [0xffff]):
            self._set(a, b)
        return free

    def write(self, path, data):
        """Writes the file, replacing one of that name or making it; its
        clusters are new ones, the old chain freed."""
        clu, off, e = self._walk(path)
        if e is not None and e[11] & 0x18:
            raise FatError('not a file: ' + path)
        if e is None:
            name = path.replace('/', '\\').split('\\')[-1]
            sn = _short(name)
            if sn is None:
                raise FatError('a new file needs an 8.3 name: ' + name)
            off = self._free_slot(clu)
            e = bytearray(32)
            e[0:11] = sn
        else:
            e = bytearray(e)
            for c in self._chain(struct.unpack_from('<H', e, 26)[0]):
                self._set(c, 0)
        n = (len(data) + self.csize - 1) // self.csize
        chain = self._alloc(n) if n else []
        for i, c in enumerate(chain):
            self._put(self._coff(c), data[i * self.csize:(i + 1) * self.csize].ljust(self.csize, b'\0'))
        t = time.localtime()
        e[11] = 0x20
        struct.pack_into('<HH', e, 22, (t.tm_hour << 11) | (t.tm_min << 5) | (t.tm_sec // 2),
                         ((t.tm_year - 1980) << 9) | (t.tm_mon << 5) | t.tm_mday)
        struct.pack_into('<H', e, 26, chain[0] if chain else 0)
        struct.pack_into('<I', e, 28, len(data))
        self._put(off, bytes(e))
        self._flush()

    def _free_slot(self, clu):
        for off, e in self._dir_slots(clu):
            if e[0] in (0, 0xe5):
                return off
        if clu == 0:
            raise FatError('the root directory is full')
        c = self._alloc(1)[0]
        self._set(self._chain(clu)[-1], c)
        self._put(self._coff(c), bytes(self.csize))
        self._flush()
        return self._coff(c)


def main():
    a = sys.argv[1:]
    if len(a) == 4 and a[0] == 'get':
        v = Fat16(a[1])
        try:
            data = v.read(a[2])
        finally:
            v.close()
        with open(a[3], 'wb') as f:
            f.write(data)
        return 0
    print(__doc__)
    return 2


if __name__ == '__main__':
    sys.exit(main())

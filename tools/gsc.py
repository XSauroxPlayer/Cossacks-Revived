"""Lists the files of a GSC archive (Cossacks: ALL.GSC, patch0N.gs1).

Format (FUN_0040244b): "GSCfmt" + 4 bytes, int32 count at 10, then count entries of 0x51 bytes from 14:
4 bytes (hash), name (64 bytes, zero padded), int32 -(1 + offset from the end of the directory), int32 size,
int32 0, 1 byte (1 for texts). The data follows the directory.
Usage: python tools/gsc.py <archive> [filter]
       python tools/gsc.py --without <name,name,...> <archive> <new archive>   (fnmatch patterns, any case)
       python tools/gsc.py --pick <name,name,...> <archive> <new archive> [archive to compare,...]
           a new archive with the files of <archive> matching the patterns (raw: texts stay encoded), only those
           that differ from the compared archives (the first of them holding the file decides)"""
import fnmatch
import struct
import sys


def entries(path):
    d = open(path, 'rb').read()
    n = struct.unpack_from('<I', d, 10)[0]
    for i in range(n):
        e = d[14 + i * 0x51: 14 + (i + 1) * 0x51]
        name = e[4:68].split(b'\0')[0].decode('latin-1')
        yield name, e[:4].hex(), struct.unpack_from('<iiiB', e, 68)


def name_hash(name):
    """the game's lookup key (0x4036b0): the name in capitals, zero padded to 64 bytes, as 16 big-endian dwords, added"""
    return sum(struct.unpack('>16I', name.upper().encode('latin-1').ljust(64, b'\0'))) & 0xffffffff


def entry(old, name):
    """a copy of the directory entry old for a file called name"""
    return struct.pack('<I', name_hash(name)) + name.encode('latin-1').ljust(64, b'\0') + old[68:]


def read(path):
    """{upper name: (entry bytes, data bytes)} in archive order"""
    d = open(path, 'rb').read()
    n = struct.unpack_from('<I', d, 10)[0]
    start = 14 + n * 0x51
    out = {}
    for i in range(n):
        e = d[14 + i * 0x51: 14 + (i + 1) * 0x51]
        name = e[4:68].split(b'\0')[0].decode('latin-1').upper()
        off, size = struct.unpack_from('<ii', e, 68)
        out[name] = (e, d[start - off - 1: start - off - 1 + size])
    return out


def write(dst, files, header):
    out = bytearray(header[:10] + struct.pack('<I', len(files)))
    pos = 0
    for e, data in files:
        out += e[:68] + struct.pack('<ii', -(pos + 1), len(data)) + e[76:]
        pos += len(data)
    for e, data in files:
        out += data
    open(dst, 'wb').write(out)


def edit(path, name, change):
    """change(text bytes) -> text bytes for the file <name> of the archive <path>, rewritten in place (XOR texts too)"""
    files = read(path)
    e, data = files[name.upper()]
    key = 0x78 if e[80] == 1 else 0
    new = change(bytes(b ^ key for b in data))
    files[name.upper()] = (e, bytes(b ^ key for b in new))
    write(path, list(files.values()), open(path, 'rb').read(10))


def pick(src, dst, patterns, compare):
    files = read(src)
    others = [read(c) for c in compare]
    chosen = []
    for name, (e, data) in files.items():
        if not any(fnmatch.fnmatchcase(name.lower(), p.lower()) for p in patterns):
            continue
        old = next((o[name][1] for o in others if name in o), None)
        if old is not None and old == data:
            continue
        chosen.append((e, data))
    write(dst, chosen, open(src, 'rb').read(10))
    print(f'{dst}: {len(chosen)} files')


def without(src, dst, patterns):
    d = open(src, 'rb').read()
    n = struct.unpack_from('<I', d, 10)[0]
    keep = []
    for i in range(n):
        e = d[14 + i * 0x51: 14 + (i + 1) * 0x51]
        name = e[4:68].split(b'\0')[0].decode('latin-1').lower()
        if not any(fnmatch.fnmatchcase(name, p.lower()) for p in patterns):
            keep.append(e)
    k = n - len(keep)
    out = bytearray(d[:10] + struct.pack('<I', len(keep)))
    for e in keep:
        off = struct.unpack_from('<i', e, 68)[0] - k * 0x51   # the data stays where it is
        out += e[:68] + struct.pack('<i', off) + e[72:]
    out += d[14 + n * 0x51:]
    open(dst, 'wb').write(out)
    print(f'{dst}: {len(keep)} of {n} files')


if __name__ == '__main__':
    if sys.argv[1] == '--pick':
        pick(sys.argv[3], sys.argv[4], sys.argv[2].split(','), sys.argv[5].split(',') if len(sys.argv) > 5 else [])
        sys.exit()
    if sys.argv[1] == '--without':
        without(sys.argv[3], sys.argv[4], sys.argv[2].split(','))
        sys.exit()
    flt = sys.argv[2].lower() if len(sys.argv) > 2 else ''
    for name, h, rest in entries(sys.argv[1]):
        if flt in name.lower():
            print(name, h, rest)

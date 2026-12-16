"""Finds code that uses an address as an immediate/displacement (4 bytes little endian) in decomp/dmcr.exe.
Usage: python tools/refs.py <hex VA> | --str "text" (finds the string, then its users)"""
import sys, struct, pefile
from pathlib import Path
pe = pefile.PE(str(Path(__file__).resolve().parent.parent / 'decomp' / 'dmcr.exe'))
base = pe.OPTIONAL_HEADER.ImageBase
img = pe.get_memory_mapped_image()
if sys.argv[1] == '--str':
    s = sys.argv[2].encode()
    targets = []
    i = img.find(s)
    while i >= 0:
        targets.append(base + i); i = img.find(s, i + 1)
else:
    targets = [int(a, 16) for a in sys.argv[1:]]
text = pe.sections[0]
lo, hi = text.VirtualAddress, text.VirtualAddress + text.Misc_VirtualSize
for t in targets:
    pat = struct.pack('<I', t)
    print(f'{t:#x}:', ' '.join(f'{base + j:#x}' for j in range(lo, hi) if img[j:j + 4] == pat) or '-')

# Builds SonicHeroes.pak from assets/pak/ (PC Settings logo and title, button icons) or Launcher.pak
# from assets/launcher/ (launcher art), shipped next to the exe. Only our own drawings go here, never game data.
# Format (read by runtime/src/custom_assets.cpp): "SHPK", u32 version 1, u32 count, then per file:
# u16 name length, name (UTF-8, '/' separators), u32 size, bytes XOR-ed with a xorshift32 keystream
# seeded from the name (FNV-1a | 1). All little-endian.
# Usage: python tools/make_pak.py <output.pak> [source dir, default assets/pak]
#   Launcher.pak: python tools/make_pak.py Launcher.pak assets/launcher
import os
import struct
import sys

out = sys.argv[1]
root = sys.argv[2] if len(sys.argv) > 2 else os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'assets', 'pak')


def crypt(name, data):
    x = 2166136261
    for c in name.encode('utf-8'):
        x = ((x ^ c) * 16777619) & 0xFFFFFFFF
    x |= 1
    res = bytearray(data)
    for i in range(len(res)):
        x ^= (x << 13) & 0xFFFFFFFF
        x ^= x >> 17
        x ^= (x << 5) & 0xFFFFFFFF
        res[i] ^= x & 0xFF
    return bytes(res)


files = []
for dirpath, _, names in os.walk(root):
    for n in sorted(names):
        if not n.lower().endswith(('.png', '.jpg', '.jpeg', '.ttf', '.otf')):
            continue
        path = os.path.join(dirpath, n)
        rel = os.path.relpath(path, root).replace(os.sep, '/')
        files.append((rel, open(path, 'rb').read()))
files.sort()
blob = bytearray(b'SHPK' + struct.pack('<II', 1, len(files)))
for name, data in files:
    nb = name.encode('utf-8')
    blob += struct.pack('<H', len(nb)) + nb + struct.pack('<I', len(data)) + crypt(name, data)
open(out, 'wb').write(blob)
print(f'{out}: {len(files)} archivos, {len(blob)} bytes')

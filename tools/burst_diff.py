# Compares two burst capture runs (SH_BURST_DIR/f<frame>.raw), e.g. ubershader vs specific pipelines:
#   python tools/burst_diff.py <dirA> <dirB> [--every N] [--window K] [--out diff_dir]
# Frame numbers drift between runs (load times), so each sampled frame of A is matched with the most
# similar frame of B within +-K frames. Reports mean abs difference and % of pixels off by > 2.
import os
import struct
import sys

import numpy as np
from PIL import Image


def load(path):
    with open(path, 'rb') as f:
        magic, w, h, stride, bgra, _ = struct.unpack('<6I', f.read(24))
        assert magic == 0x52464853, path
        data = f.read()
    im = Image.frombuffer('RGBA', (w, h), data, 'raw', 'BGRA' if bgra else 'RGBA', stride, 1)
    return np.asarray(im.convert('RGB'), dtype=np.int16)


def frames(d):
    out = {}
    for n in os.listdir(d):
        if n.startswith('f') and n.endswith('.raw'):
            out[int(n[1:-4])] = os.path.join(d, n)
    return out


def main():
    a_dir, b_dir = sys.argv[1], sys.argv[2]
    args = sys.argv[3:]
    every = int(args[args.index('--every') + 1]) if '--every' in args else 30
    window = int(args[args.index('--window') + 1]) if '--window' in args else 20
    out = args[args.index('--out') + 1] if '--out' in args else None
    fa, fb = frames(a_dir), frames(b_dir)
    keys_b = sorted(fb)
    cache = {}

    def get_b(k):
        if k not in cache:
            cache[k] = load(fb[k])
        return cache[k]

    worst = []
    for k in sorted(fa)[::every]:
        a = load(fa[k])
        best = None
        for kb in keys_b:
            if abs(kb - k) > window:
                continue
            b = get_b(kb)
            if b.shape != a.shape:
                continue
            d = np.abs(a - b)
            score = float(d.mean())
            if best is None or score < best[0]:
                best = (score, kb, d)
        if best is None:
            print(f'f{k}: sin pareja')
            continue
        score, kb, d = best
        off = float((d.max(axis=2) > 2).mean() * 100.0)
        print(f'f{k} ~ f{kb}: media {score:.3f}, pixeles >2: {off:.2f} %, max {int(d.max())}')
        worst.append((score, k, kb, d))
        for c in list(cache):
            if c < k - window:
                del cache[c]
    if not worst:
        return
    worst.sort(reverse=True)
    print('peores:', ', '.join(f'f{k}~f{kb} {s:.3f}' for s, k, kb, _ in worst[:5]))
    if out:
        os.makedirs(out, exist_ok=True)
        for s, k, kb, d in worst[:5]:
            m = np.clip(d.max(axis=2) * 16, 0, 255).astype(np.uint8)
            Image.fromarray(m).save(os.path.join(out, f'diff_f{k}_f{kb}.png'))


if __name__ == '__main__':
    main()

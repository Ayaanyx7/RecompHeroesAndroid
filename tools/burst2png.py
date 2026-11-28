# Converts burst captures (SH_BURST_DIR/f<frame>.raw) to PNG and reports frame timing.
#   python tools/burst2png.py <dir> [--sheet out.png] [--every N] [--png]
# Prints gaps: frames whose capture interval exceeds 1.5x the median (hitches) and skipped frame numbers.
import os
import struct
import sys

from PIL import Image


def load(path):
    with open(path, 'rb') as f:
        magic, w, h, stride, bgra, micros = struct.unpack('<6I', f.read(24))
        assert magic == 0x52464853, path
        data = f.read()
    im = Image.frombuffer('RGBA', (w, h), data, 'raw', 'BGRA' if bgra else 'RGBA', stride, 1)
    return im.convert('RGB'), micros


def main():
    d = sys.argv[1]
    args = sys.argv[2:]
    sheet = args[args.index('--sheet') + 1] if '--sheet' in args else None
    every = int(args[args.index('--every') + 1]) if '--every' in args else 1
    png = '--png' in args
    files = sorted(n for n in os.listdir(d) if n.endswith('.raw'))
    frames = []
    for n in files:
        with open(os.path.join(d, n), 'rb') as f:
            _, w, h, _, _, micros = struct.unpack('<6I', f.read(24))
        frames.append((int(n[1:-4]), micros, n))
    if not frames:
        print('no frames')
        return
    deltas = [(b[1] - a[1]) / (b[0] - a[0]) for a, b in zip(frames, frames[1:]) if b[0] > a[0]]
    med = sorted(deltas)[len(deltas) // 2] if deltas else 0
    print(f'{len(frames)} frames {frames[0][0]}..{frames[-1][0]}, median {med / 1000:.2f} ms/frame')
    for a, b in zip(frames, frames[1:]):
        if b[0] - a[0] > 1 and b[0] - a[0] != every:
            print(f'  missing {a[0] + 1}..{b[0] - 1}')
        dt = (b[1] - a[1]) / max(1, b[0] - a[0])
        if med and dt > med * 1.5:
            print(f'  hitch at frame {b[0]}: {dt / 1000:.1f} ms/frame')
    if png:
        for _, _, n in frames:
            load(os.path.join(d, n))[0].save(os.path.join(d, n[:-4] + '.png'))
    if sheet:
        sel = frames[::max(1, len(frames) // 48)][:48]
        thumbs = [load(os.path.join(d, n))[0] for _, _, n in sel]
        tw = 320
        th = int(thumbs[0].height * tw / thumbs[0].width)
        cols = 6
        out = Image.new('RGB', (cols * tw, ((len(thumbs) + cols - 1) // cols) * (th + 14)), (20, 20, 20))
        from PIL import ImageDraw
        dr = ImageDraw.Draw(out)
        for i, (im, (fr, _, _)) in enumerate(zip(thumbs, sel)):
            x, y = (i % cols) * tw, (i // cols) * (th + 14)
            out.paste(im.resize((tw, th)), (x, y))
            dr.text((x + 2, y + th), f'f{fr}', fill=(255, 255, 0))
        out.save(sheet)
        print('sheet', sheet)


main()

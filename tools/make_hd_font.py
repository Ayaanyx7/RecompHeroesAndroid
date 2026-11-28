# make_hd_font.py <pack_dir> <out_png>
#
# Collects the HD glyph cells of the texture pack's dialog glyph atlases into one PNG, so the game
# can rebuild in HD the atlases the pack lacks (the pack was made from the English game; texts in
# other languages fill the atlas with other letters, in another order).
#
# The game draws each dialog's letters into a 512x512 C8 atlas (palette 6cdbb1c20b948e8b), one
# letter per 24x24 cell, left-aligned, 21x21 cells; the pack has 4x versions (96x96 cells).
# Reads only the player's own installed pack; writes a file for the player's custom/ folder
# (never shipped). Runtime side: runtime/src/hd_text.cpp.
# Accented letters are saved by the game itself as it builds them: custom/hd_font_accents.png.
import glob
import os
import sys

from PIL import Image, ImageChops, ImageStat

CW, CH, COLS, ROWS = 24, 24, 21, 21
S = 4


def main():
    pack, out = sys.argv[1], sys.argv[2]
    files = sorted(glob.glob(os.path.join(pack, '**', 'tex1_512x512_*_6cdbb1c20b948e8b_9.*'), recursive=True))
    cells, smalls = [], []
    for f in files:
        try:
            im = Image.open(f).convert('RGBA')
        except Exception as e:  # unreadable file: skip it
            print('skip', f, e)
            continue
        if im.size != (512 * S, 512 * S):
            continue
        for r in range(ROWS):
            for c in range(COLS):
                cell = im.crop((c * CW * S, r * CH * S, (c + 1) * CW * S, (r + 1) * CH * S))
                if cell.getchannel('A').getextrema()[1] < 128:
                    continue
                small = cell.resize((CW, CH), Image.BOX)
                if any(ImageStat.Stat(ImageChops.difference(small, o)).mean[3] < 4 and
                       max(ImageStat.Stat(ImageChops.difference(small, o)).mean[:3]) < 6 for o in smalls):
                    continue
                cells.append(cell)
                smalls.append(small)
    if not cells:
        sys.exit('no glyph atlases found in ' + pack)
    rows = (len(cells) + COLS - 1) // COLS
    sheet = Image.new('RGBA', (COLS * CW * S, rows * CH * S))
    for i, cell in enumerate(cells):
        sheet.paste(cell, ((i % COLS) * CW * S, (i // COLS) * CH * S))
    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
    sheet.save(out)
    print(len(files), 'atlases,', len(cells), 'glyphs ->', out)


main()

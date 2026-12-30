# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
"""Builds Elden Ring's title logo with "PREPARE TO CO-OP EDITION" under it: src/er/title_logo.bin, which src/er/title.cpp lays
into the game's texture file as the game reads it.

The logo is the cell MENU_Title_EldenRing_01 (2532 x 1532) of the texture SB_Title_01 in menu/hi and menu/low 01_common.tpf:
4096 x 2048, BC7, one level. It is one picture, at 0, 60 in the one and at 0, 0 in the other. The title screen draws it at half its size on 1920 x 1080. The
line stands under the wordmark, as wide as it, where the ring behind it is dimmed a little; its letters are Cinzel's (SIL Open
Font License), close to the wordmark's, and their surface is the wordmark's own cracked gold.

usage: build_title_er.py <hi 01_common.tpf> <low 01_common.tpf> <Cinzel.ttf, the variable font> [--preview PNG] [--logo PNG]
(the game's files, unpacked). The file: "PTCT", u32 version 2, u32 the file's textures, u32 blocks, u64[2] the hash of the
game's blocks under ours in each of the two, u16 x, y (hi), y (low), wide, high, 0 of the patch in blocks; then per row of it a bit for each block that is ours (wide / 8 bytes, rounded up); then the blocks,
16 bytes each. --logo writes the whole cell with its transparency (for pictures). Needs numpy and Pillow.
"""
import argparse
import io
import os
import struct
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path[:0] = [os.path.join(ROOT, 'tools'), os.path.join(ROOT, 'tools', 'item_icons')]
sys.dont_write_bytecode = True
from bc3patch import fnv1a64_words  # noqa: E402
from pack import encode  # noqa: E402

NAME, WIDE, HIGH = 'SB_Title_01', 4096, 2048
CELL, LOWER = (0, 60, 2532, 1592), 60      # the low set has it 60 higher
TEXT = 'PREPARE TO CO-OP EDITION'
MIDDLE, TOP = 1243, 985     # of the line in the cell: the ring's axis; the capitals' upper edge
CAP, WEIGHT, GAP, WORD = 74, 600, 37.5, 58
EDGE = 24                   # around the letters: where the ring is dimmed
SS = 4                      # the letters are drawn this much larger


def texture(path):
    """(number of textures, the DDS)"""
    b = open(path, 'rb').read()
    assert b[:4] == b'TPF\0'
    n = struct.unpack_from('<i', b, 8)[0]
    for i in range(n):
        off, size, _, _, _, _, name = struct.unpack_from('<iiBBBBi', b, 16 + 20 * i)
        if b[name:name + 2 * len(NAME) + 2] == (NAME + '\0').encode('utf-16le'):
            d = b[off:off + size]
            assert struct.unpack_from('<II', d, 12) == (HIGH, WIDE) and d[84:88] == b'DX10' and len(d) == 148 + WIDE * HIGH
            return n, d
    raise SystemExit(f'{path} holds no {NAME}')


def resized(a, w, h):
    return np.asarray(Image.fromarray(a.astype(np.float32)).resize((w, h), Image.BICUBIC))


def surface(cell):
    """The wordmark's gold, with all that is not gold filled in from around it."""
    band = cell[470:900]
    c = band[..., :3]
    m = (band[..., 3] > 250) & (c.sum(2) > 330) & (c[..., 0] > c[..., 2] + 38) & (c[..., 0] > 150)
    m = np.asarray(Image.fromarray((m * 255).astype(np.uint8)).filter(ImageFilter.MinFilter(7))).astype(float) / 255

    def fill(c, w, depth):
        if not depth or min(c.shape[:2]) < 4:
            return c / np.maximum(w[..., None], 1e-6)
        h2, w2 = c.shape[0] // 2, c.shape[1] // 2
        cc = c[:h2 * 2, :w2 * 2].reshape(h2, 2, w2, 2, 3).sum((1, 3))
        ww = w[:h2 * 2, :w2 * 2].reshape(h2, 2, w2, 2).sum((1, 3))
        s = np.maximum(ww, 1)
        low = fill(cc / s[..., None], ww / s, depth - 1)
        up = np.stack([resized(low[..., k], c.shape[1], c.shape[0]) for k in range(3)], -1)
        return c + (1 - w[..., None]) * up
    return np.clip(fill(c * m[..., None], m, 7), 0, 255)


def letters(font):
    def at(size):
        f = ImageFont.truetype(font, size)
        f.set_variation_by_axes([WEIGHT])
        return f
    b = at(1000).getbbox('E')
    f = at(int(1000 * CAP * SS / (b[3] - b[1])))
    x, places = 0, []
    for ch in TEXT:
        if ch == ' ':
            x += WORD * SS
            continue
        b = f.getbbox(ch)
        places.append((x - b[0], ch))
        x += b[2] - b[0] + GAP * SS
    im = Image.new('L', (int(x - GAP * SS) + 2 * EDGE * SS, (CAP + 2 * EDGE) * SS))
    draw = ImageDraw.Draw(im)
    for px, ch in places:
        draw.text((px + EDGE * SS, EDGE * SS - f.getbbox('E')[1]), ch, font=f, fill=255)
    return np.asarray(im.resize((im.width // SS, im.height // SS), Image.BOX)).astype(float) / 255


def with_line(cell, font):
    m = letters(font)
    h, w = m.shape
    gold = surface(cell)
    x, y, gx = round(MIDDLE - w / 2), TOP - EDGE, (gold.shape[1] - w) // 2
    out = cell.copy()
    r = out[y:y + h, x:x + w]
    near = np.asarray(Image.fromarray((m * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(9))).astype(float) / 255
    under = r[..., 3:] / 255 * (1 - 0.75 * np.clip(near * 2.2, 0, 1))[..., None]
    k = m[..., None]
    a = k + under * (1 - k)
    ours = (gold[150:150 + h, gx:gx + w] * k + r[..., :3] * under * (1 - k)) / np.maximum(a, 1e-6)
    r[..., :3] = np.where(a > 0, ours, r[..., :3])
    r[..., 3:] = a * 255
    return np.clip(np.rint(out), 0, 255).astype(np.uint8)


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument('hi')
    ap.add_argument('low')
    ap.add_argument('font')
    ap.add_argument('--preview')
    ap.add_argument('--logo')
    a = ap.parse_args()
    (count, dds), (low_count, low) = texture(a.hi), texture(a.low)
    old, other = (np.asarray(Image.open(io.BytesIO(d)).convert('RGBA')) for d in (dds, low))
    new = old.copy()
    x0, y0, x1, y1 = CELL
    apart = np.abs(old[y0:y1, x0:x1].astype(int) - other[y0 - LOWER:y1 - LOWER, x0:x1])
    assert count == low_count and apart.mean() < 1, 'the two sets show different pictures'
    new[y0:y1, x0:x1] = with_line(old[y0:y1, x0:x1].astype(float), a.font)
    if a.logo:
        Image.fromarray(new[y0:y1, x0:x1], 'RGBA').save(a.logo)
    changed = (np.abs(new.astype(int) - old).max(2) > 1).reshape(HIGH // 4, 4, WIDE // 4, 4).any((1, 3))
    ys, xs = np.where(changed)
    bx, by, bw, bh = xs.min(), ys.min(), xs.max() + 1 - xs.min(), ys.max() + 1 - ys.min()
    mine = changed[by:by + bh, bx:bx + bw]
    game, game_low = (np.frombuffer(d[148:], np.uint8).reshape(HIGH // 4, WIDE // 4, 16) for d in (dds, low))
    rows = by, by - LOWER // 4
    under = [fnv1a64_words(g[y:y + bh, bx:bx + bw].tobytes()) for g, y in zip((game, game_low), rows)]
    coded = np.frombuffer(encode(new[by * 4:(by + bh) * 4, bx * 4:(bx + bw) * 4]), np.uint8).reshape(bh, bw, 16)
    out = os.path.join(ROOT, 'src', 'er', 'title_logo.bin')
    with open(out, 'wb') as f:
        f.write(b'PTCT' + struct.pack('<IIIQQ6H', 2, count, int(mine.sum()), *under, bx, *rows, bw, bh, 0))
        f.write(np.packbits(mine, axis=1, bitorder='little').tobytes())
        f.write(coded[mine].tobytes())
    print(f'{out}: {os.path.getsize(out)} bytes, {int(mine.sum())} of {bw} x {bh} blocks at {bx}, {by}')
    if a.preview:
        p = game.copy()
        p[by:by + bh, bx:bx + bw][mine] = coded[mine]
        Image.open(io.BytesIO(dds[:148] + p.tobytes())).convert('RGBA').crop(CELL).save(a.preview)


if __name__ == '__main__':
    main()

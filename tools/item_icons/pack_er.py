# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
"""Packs assets/icons/er/*.png (render_all.sh with GAME=er) into src/er/item_icons.bin, the resource Elden Ring's co-op items have their pictures from
(src/er/coop/itempics.cpp).

Elden Ring asks for an item's pictures by name: the small one MENU_ItemIcon_NNNNN (160 x 160, a cell of the menus' sheets),
the large one MENU_Knowledge_NNNNN (a texture of its own). A name that is in no sheet and no file is looked for among the
textures the game has loaded, so ours are handed to the game's own loader as they would lie in a file of its own: one TPF for
each item, with both. Nothing of the game's pictures is replaced or stored. The numbers are itemrows.h's.

usage: pack_er.py [--check PNG]
The file: "PTCE", u32 version 1, u32 count, then per item {u32 number, u32 offset, u32 size}, then the TPFs (each at a
multiple of 16).
"""
import argparse
import os
import struct
import sys

import numpy as np
from PIL import Image

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from pack import CELL, ROOT, SIZE, encode  # noqa: E402
from bc7patch import decode  # noqa: E402

ICONS = [('hearth_bell', 9900), ('pilgrims_lantern', 9901), ('baleful_eye_orb', 9902), ('vesper_crystal', 9903), ('ominous_tome', 9904),
         ('death_knell', 9909), ('crimson_blossom', 9910), ('vigil_soapstone', 9911)]


def dds(size, blocks):
    """A BC7 texture (DXGI 98) with one level, with the header the game's own have."""
    assert len(blocks) == size * size
    pixel = struct.pack('<II4sIIIII', 32, 4, b'DX10', 0, 0, 0, 0, 0)
    head = struct.pack('<4sIIIIIII44x', b'DDS ', 124, 0x00081007, size, size, len(blocks), 1, 1)
    return head + pixel + struct.pack('<IIIII', 0x1000, 0, 0, 0, 0) + struct.pack('<IIIII', 98, 3, 0, 1, 0) + blocks


def tpf(textures):
    """[(name, dds)] as a TPF for the PC, names in UTF-16."""
    names, data = b'', b''
    first_name = 16 + 20 * len(textures)
    names = [n.encode('utf-16le') + b'\0\0' for n, _ in textures]
    at = first_name + sum(map(len, names))
    entries, name_at = b'', first_name
    for (_, d), n in zip(textures, names):
        entries += struct.pack('<IIBBBBII', at + len(data), len(d), 0x66, 0, 1, 0, name_at, 0)
        name_at += len(n)
        data += d
    return b'TPF\0' + struct.pack('<IIBBBB', len(data), len(textures), 0, 3, 1, 0) + entries + b''.join(names) + data


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument('--check', help='a picture of all, as the game gets them')
    a = ap.parse_args()
    files, sheet = [], []
    for name, icon in ICONS:
        png = Image.open(os.path.join(ROOT, 'assets', 'icons', 'er', name + '.png')).convert('RGBA')
        assert png.size == (SIZE, SIZE), (name, png.size)
        small = png.convert('RGBa').resize((CELL, CELL), Image.LANCZOS).convert('RGBA')
        made = []
        for kind, art in (('ItemIcon', small), ('Knowledge', png)):
            art = np.asarray(art)
            size = art.shape[0]
            blocks = encode(art)
            back = decode(blocks, size, size)
            shown = [p[..., :3] * (p[..., 3:] / 255.0) for p in (art.astype(float), back.astype(float))]
            mse = ((shown[0] - shown[1]) ** 2).mean()
            print('%-16s %d %-9s %4d px  %.1f dB' % (name, icon, kind, size, 10 * np.log10(65025 / max(mse, 1e-9))))
            made.append(('MENU_%s_%05d' % (kind, icon), dds(size, blocks)))
            sheet.append(Image.fromarray(back.astype(np.uint8), 'RGBA'))
        files.append((icon, tpf(made)))
    at = 12 + 12 * len(files)
    head, body = b'PTCE' + struct.pack('<II', 1, len(files)), b''
    for icon, f in files:
        gap = -(at + len(body)) % 16
        body += b'\0' * gap
        head += struct.pack('<III', icon, at + len(body), len(f))
        body += f
    out = os.path.join(ROOT, 'src', 'er', 'item_icons.bin')
    with open(out, 'wb') as f:
        f.write(head + body)
    print('wrote %s, %d bytes' % (os.path.relpath(out, ROOT), len(head + body)))
    if a.check:
        s = Image.new('RGB', (len(ICONS) * 170, 340), (38, 36, 34))
        for i, im in enumerate(sheet):
            t = im.resize((160, 160), Image.LANCZOS)
            s.paste(t, (i // 2 * 170, i % 2 * 170), t)
        s.save(a.check)


if __name__ == '__main__':
    main()

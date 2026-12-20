#!/usr/bin/env python3
"""Make a texture-pack replacement for LARECOMP_TEXPACK (fase2 item 7) from a PNG.

Usage: python3 tools/texpack_convert.py <hash> <image.png> <pack-dir>
Writes <pack-dir>/<hash>.rgba: u32 width, u32 height, RGBA8 rows. The hash is
the one the game logs as [texpack] hash=... on first upload of the texture.
Needs Pillow (pip install pillow). Packs stay local: textures derived from the
game are not distributed with this repository.
"""
import pathlib
import struct
import sys

from PIL import Image


def main() -> int:
    if len(sys.argv) != 4:
        print(__doc__)
        return 2
    hash_, png, pack = sys.argv[1].lower(), pathlib.Path(sys.argv[2]), pathlib.Path(sys.argv[3])
    img = Image.open(png).convert("RGBA")
    w, h = img.size
    if not (16 <= w <= 4096 and 16 <= h <= 4096):
        print(f"{png}: {w}x{h} out of range (16..4096)")
        return 1
    pack.mkdir(parents=True, exist_ok=True)
    out = pack / f"{hash_}.rgba"
    out.write_bytes(struct.pack("<II", w, h) + img.tobytes())
    print(f"{out}: {w}x{h} RGBA8, {out.stat().st_size / 1048576:.1f} MB")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

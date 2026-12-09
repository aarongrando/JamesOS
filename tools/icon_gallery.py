#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Render every control picture in its states on the host (tools/icon_gallery.c), as the HD pictures and as the
pixel pictures (BR_PIXEL_ICONS), and write PNG sheets with each pair one above the other. No hardware is touched.

    python3 tools/icon_gallery.py OUTDIR [--scale 3] [--rows 4] [--reuse-dsp] [--only pixel|hd]

Sheets: OUTDIR/icons-NN.png (HD above, pixel below, the name under the pair), or one look alone with --only."""
import argparse, struct, subprocess, sys, zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tests'))
from run_anim_marks import FLAGS          # the host build flags of the animation marks test

TILE_W, TILE_H, PIC = 64, 78, 64

def build(look, out, reuse):
    out.mkdir(parents=True, exist_ok=True)
    with (out / 'compile.log').open('w') as log:
        if not reuse:
            subprocess.run(['sh', 'tools/build_braids_host.sh'], cwd=ROOT, stdout=log, stderr=subprocess.STDOUT, check=True)
        objects = sorted((ROOT / 'build/host/braids').glob('*.o')) + sorted((ROOT / 'build/host/plaits_reference').glob('*.o'))
        flags = FLAGS + ['-DFM1_DEVELOPMENT_DIAGNOSTICS=1', '-DBR_PIXEL_ICONS=' + ('1' if look == 'pixel' else '0')]
        planner = out / 'planner.o'
        subprocess.run(['cc', *flags, '-c', 'firmware/src/audio_fixed8_plan_unit.c', '-o', str(planner)], cwd=ROOT,
                       stdout=log, stderr=subprocess.STDOUT, check=True)
        binary = out / ('icon_gallery_' + look)
        r = subprocess.run(['c++', '-x', 'c', *flags, 'tools/icon_gallery.c', '-x', 'none', str(planner), *map(str, objects),
                            '-o', str(binary)], cwd=ROOT, stdout=log, stderr=subprocess.STDOUT)
    if r.returncode:
        sys.exit((out / 'compile.log').read_text()[-4000:])
    ppm = out / (look + '.ppm')
    subprocess.run([str(binary), str(ppm)], cwd=ROOT, check=True)
    d = ppm.read_bytes()
    parts = d.split(b'\n', 3)
    w, h = map(int, parts[1].split())
    return w, h, parts[3]

def png(path, w, h, rgb):
    raw = b''.join(b'\x00' + rgb[y * w * 3:(y + 1) * w * 3] for y in range(h))
    def ch(t, d): return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d))
    path.write_bytes(b'\x89PNG\r\n\x1a\n' + ch(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0)) +
                     ch(b'IDAT', zlib.compress(raw, 6)) + ch(b'IEND', b''))

def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('outdir')
    ap.add_argument('--scale', type=int, default=3)
    ap.add_argument('--rows', type=int, default=4, help='rows of pictures per sheet')
    ap.add_argument('--reuse-dsp', action='store_true')
    ap.add_argument('--only', choices=('pixel', 'hd'))
    a = ap.parse_args()
    out = Path(a.outdir); out.mkdir(parents=True, exist_ok=True)
    looks = [a.only] if a.only else ['hd', 'pixel']
    pics = {}
    for i, look in enumerate(looks):
        w, h, pics[look] = build(look, ROOT / 'build/icon-gallery', a.reuse_dsp or i > 0)
    cols, rows = w // TILE_W, h // TILE_H
    cell_h = PIC * len(looks) + (TILE_H - PIC) + 6
    def row(look, y): return pics[look][y * w * 3:(y + 1) * w * 3]
    sheet = 0
    for r0 in range(0, rows, a.rows):
        nr = min(a.rows, rows - r0)
        lines = []
        for r in range(r0, r0 + nr):
            for look in looks:
                lines += [row(look, r * TILE_H + y) for y in range(PIC)]
            lines += [row(looks[-1], r * TILE_H + y) for y in range(PIC, TILE_H)]
            lines += [bytes(w * 3)] * 6
        s = a.scale
        big = bytearray()
        for line in lines:
            wide = b''.join(line[i:i + 3] * s for i in range(0, len(line), 3))
            big += wide * s
        sheet += 1
        png(out / ('icons-%02d.png' % sheet), w * s, len(lines) * s, bytes(big))
    print(sheet, 'sheets,', cols, 'x', a.rows, 'pictures each, cell', TILE_W, 'x', cell_h)

if __name__ == '__main__':
    main()

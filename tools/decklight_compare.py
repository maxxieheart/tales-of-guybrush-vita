"""Deck after the opening: the real game's shots (tests/oracle/decklight.txt: 'DL <frame> <time since the
opening ended> <camera> x y z', shot_<frame-1>.bmp) against the port's scan frames (render_shot
--scan 3 TOMI_SCAN_CAMPOS=1 TOMI_SCAN_SAVE=..., the opening ends at port frame 3873).
Pairs: the port frame within 0.25 s with the nearest camera position. Prints the brightness ratio
per pair and the median per cell of a 8 x 4 grid; saves side-by-side sheets.

  python tools/decklight_compare.py real.txt real_dir port_scan.txt port_dir out_dir
"""
import os
import re
import statistics
import sys

from PIL import Image, ImageStat


def main():
    real_txt, real_dir, port_txt, port_dir, out = sys.argv[1:6]
    os.makedirs(out, exist_ok=True)
    rx = re.compile(r'^SCAN frame (\d+) .*?camera (\S+) at (-?[\d.]+) (-?[\d.]+) (-?[\d.]+)')
    port = []
    for line in open(port_txt, encoding='utf-8', errors='replace'):
        m = rx.match(line)
        if m:
            f = int(m.group(1))
            port.append((f, (f - 3873) / 30.0, tuple(float(m.group(k)) for k in (3, 4, 5))))
    lum = lambda c: 0.299 * c[0] + 0.587 * c[1] + 0.114 * c[2]
    GX, GY = 8, 4
    cells = [[[] for _ in range(GX)] for _ in range(GY)]
    pairs = []
    for line in open(real_txt, encoding='utf-8', errors='replace'):
        p = line.split()
        if len(p) < 7 or p[0] != 'DL':
            continue
        rf, t, pos = int(p[1]), float(p[2]), tuple(float(v) for v in p[4:7])
        cands = [x for x in port if abs(x[1] - t) <= 0.25]
        if not cands:
            continue
        f, pt, pp = min(cands, key=lambda x: sum((a - b) ** 2 for a, b in zip(x[2], pos)))
        rimg, pimg = os.path.join(real_dir, 'shot_%d.bmp' % (rf - 1)), os.path.join(port_dir, 'scan_%05d.png' % f)
        if not (os.path.exists(rimg) and os.path.exists(pimg)):
            continue
        r = Image.open(rimg).convert('RGB')
        q = Image.open(pimg).convert('RGB').resize(r.size)
        w, h = r.size
        r, q = r.crop((0, int(h * 0.125), w, int(h * 0.875))), q.crop((0, int(h * 0.125), w, int(h * 0.875)))
        rm, qm = ImageStat.Stat(r).mean, ImageStat.Stat(q).mean
        cw, ch = r.size[0] / GX, r.size[1] / GY
        for gy in range(GY):
            for gx in range(GX):
                b = (int(gx * cw), int(gy * ch), int((gx + 1) * cw), int((gy + 1) * ch))
                a, c = lum(ImageStat.Stat(r.crop(b)).mean), lum(ImageStat.Stat(q.crop(b)).mean)
                if a > 3 and c > 3:
                    cells[gy][gx].append(a / c)
        cam_d = max(abs(a - b) for a, b in zip(pos, pp))
        print('t %.2f real %d port %d (cam off %.3f): real rgb (%.0f %.0f %.0f) port (%.0f %.0f %.0f) real/port %.2f' % (
            t, rf, f, cam_d, rm[0], rm[1], rm[2], qm[0], qm[1], qm[2], lum(rm) / max(1e-3, lum(qm))))
        pairs.append((rimg, pimg))
    print('median real/port per cell:')
    for gy in range(GY):
        print(' '.join('%4.2f' % statistics.median(cells[gy][gx]) if cells[gy][gx] else ' -- ' for gx in range(GX)))
    for s in range(0, len(pairs), 4):
        sheet = Image.new('RGB', (768, 4 * 288))
        for i, (a, b) in enumerate(pairs[s:s + 4]):
            sheet.paste(Image.open(a).convert('RGB').resize((384, 288)), (0, i * 288))
            sheet.paste(Image.open(b).convert('RGB').resize((384, 288)), (384, i * 288))
        sheet.save(os.path.join(out, 'sheet_%02d.png' % (s // 4)))


if __name__ == '__main__':
    main()

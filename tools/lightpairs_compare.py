"""Pairs the real game's shots with the port's frames by camera, and compares their colours.

Real: tests/oracle/lightpairs.txt (oracle_run output lines 'LP <frame> <op> <camera> x y z', the
shots copied as shot_<frame-1>.bmp). Port: render_shot --scan 3 with TOMI_SCAN_CAMPOS=1 and
TOMI_SCAN_SAVE=<dir> (its 'SCAN frame N ...: camera <name> at x y z, ...' lines, scan_<N>.png).
The port's opening clock is (N - 335.1) / 30. A pair: the same camera agent, its position within
`tol`, the opening clocks within 3 s (the real game's shots drift by run), the nearest in time.

For each pair: mean colour of the whole frame and of a 4 x 4 grid, real and port, and the port's
brightness relative to the real one; a side-by-side sheet of the pairs (sheet_<n>.png).

  python -I tools/lightpairs_compare.py real.txt real_dir port_scan.txt port_dir out_dir [tol=0.05]
"""
import os
import re
import sys

from PIL import Image, ImageStat


def main():
    real_txt, real_dir, port_txt, port_dir, out_dir = sys.argv[1:6]
    tol = float(sys.argv[6]) if len(sys.argv) > 6 else 0.05
    os.makedirs(out_dir, exist_ok=True)
    port = []
    rx = re.compile(r'^SCAN frame (\d+) .*?camera (\S+) at (-?[\d.]+) (-?[\d.]+) (-?[\d.]+)')
    for line in open(port_txt, encoding='utf-8', errors='replace'):
        m = rx.match(line)
        if m:
            f = int(m.group(1))
            port.append((f, (f - 335.1) / 30, m.group(2), tuple(float(m.group(k)) for k in (3, 4, 5))))
    pairs = []
    for line in open(real_txt, encoding='utf-8', errors='replace'):
        p = line.split()
        if len(p) < 7 or p[0] != 'LP':
            continue
        rf, op, cam = int(p[1]), float(p[2]), p[3]
        pos = tuple(float(v) for v in p[4:7])
        best = None
        for f, pop, pcam, ppos in port:
            if pcam.lower() != cam.lower() or abs(pop - op) > 3:
                continue
            if max(abs(a - b) for a, b in zip(pos, ppos)) > tol:
                continue
            if best is None or abs(pop - op) < abs(best[1] - op):
                best = (f, pop)
        rimg = os.path.join(real_dir, 'shot_%d.bmp' % (rf - 1))
        if best and os.path.exists(rimg):
            pimg = os.path.join(port_dir, 'scan_%05d.png' % best[0])
            if os.path.exists(pimg):
                pairs.append((rf, op, cam, best[0], best[1], rimg, pimg))
    print('%d pairs of %d real shots' % (len(pairs), sum(1 for l in open(real_txt) if l.startswith('LP'))))
    rows = []
    for rf, op, cam, pf, pop, rimg, pimg in pairs:
        r = Image.open(rimg).convert('RGB')
        q = Image.open(pimg).convert('RGB').resize(r.size)
        # the picture area (the port draws letterbox bars like the real one; keep the middle band)
        w, h = r.size
        box = (0, int(h * 0.125), w, int(h * 0.875))
        r, q = r.crop(box), q.crop(box)
        rm, qm = ImageStat.Stat(r).mean, ImageStat.Stat(q).mean
        lum = lambda c: 0.299 * c[0] + 0.587 * c[1] + 0.114 * c[2]
        ratio = lum(qm) / max(1e-3, lum(rm))
        grid = []
        cw, ch = r.size[0] // 4, r.size[1] // 4
        for gy in range(4):
            for gx in range(4):
                b = (gx * cw, gy * ch, (gx + 1) * cw, (gy + 1) * ch)
                a, c = ImageStat.Stat(r.crop(b)).mean, ImageStat.Stat(q.crop(b)).mean
                grid.append(lum(c) - lum(a))
        rows.append((rf, op, cam, pf, pop, rm, qm, ratio, grid, rimg, pimg))
        print('real %d (%.2f s) / port %d (%.2f s) %s: real rgb (%.0f %.0f %.0f) port (%.0f %.0f %.0f) brightness x%.2f; '
              'tiles (port - real) min %.0f max %.0f' % (rf, op, pf, pop, cam, rm[0], rm[1], rm[2], qm[0], qm[1], qm[2], ratio,
                                                         min(grid), max(grid)))
    # sheets: 4 pairs a sheet, real left, port right
    for s in range(0, len(rows), 4):
        sheet = Image.new('RGB', (768, 4 * 288))
        for i, row in enumerate(rows[s:s + 4]):
            sheet.paste(Image.open(row[9]).convert('RGB').resize((384, 288)), (0, i * 288))
            sheet.paste(Image.open(row[10]).convert('RGB').resize((384, 288)), (384, i * 288))
        sheet.save(os.path.join(out_dir, 'sheet_%02d.png' % (s // 4)))


if __name__ == '__main__':
    main()

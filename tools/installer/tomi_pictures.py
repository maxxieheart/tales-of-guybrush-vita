"""The Vita's bubble and LiveArea for Tales of Monkey Island, made from the player's own PC game (never in git):

    python tools/installer/tomi_pictures.py <a chapter's Pack folder> <out: sce_sys> [<the chapter: 1 - 5, default 1>]

  sce_sys/icon0.png                        128 x 128: the bubble - the chapter screen's picture in its gold frame
                                           (ui_chapterscreen_art10<n>: chapter 1's ship) on a deep sea blue
  sce_sys/livearea/contents/bg.png         840 x 500: the "Tales of Monkey Island" title card (ui_titlecards_monkeylogo)
                                           and the chapter's picture over a Caribbean night sky and sea
  sce_sys/livearea/contents/startup.png    280 x 158, the start button: the chapter's title (ui_chapterscreen_title10<n>)
  sce_sys/livearea/contents/template.xml

The pictures are the game's own textures (4_MonkeyIsland10<n>_pc_tx.ttarch: a .d3dtx is the game's header and a DDS,
which Pillow reads); the sky and the sea are drawn here. One app holds all the chapters, so its pictures are one
chapter's: the installer takes chapter 1's when it is there. The Vita wants PNGs of 256 colours.
"""
import io
import math
import os
import sys

from PIL import Image, ImageDraw, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
if getattr(sys, "frozen", False):
    sys.path.insert(0, os.path.join(sys._MEIPASS, "formats"))
else:
    sys.path.insert(0, os.path.join(os.path.dirname(HERE), "formats"))
import ttarch  # noqa: E402

CHAPTER = 1                                      # (whose archive and pictures: set by make_all)


def texture(pack, name):
    """a .d3dtx of the chapter's texture archive as an RGBA picture"""
    arch = ttarch.TTArch(os.path.join(pack, "4_MonkeyIsland10%d_pc_tx.ttarch" % CHAPTER))
    try:
        b = arch.get(name + ".d3dtx")
    finally:
        arch.f.close()
    i = b.find(b"DDS ")
    if i < 0:
        raise ValueError("%s: no DDS picture inside" % name)
    im = Image.open(io.BytesIO(b[i:]))
    im.load()
    return im.convert("RGBA")


def gradient(w, h, stops):
    """a vertical gradient: stops = [(0..1, (r, g, b)), ...]"""
    im = Image.new("RGB", (w, h))
    px = im.load()
    for y in range(h):
        t = y / max(1, h - 1)
        for (t0, c0), (t1, c1) in zip(stops, stops[1:]):
            if t0 <= t <= t1:
                u = (t - t0) / max(1e-6, t1 - t0)
                c = tuple(int(c0[k] + (c1[k] - c0[k]) * u) for k in range(3))
                break
        for x in range(w):
            px[x, y] = c
    return im


def night_sea(w, h, horizon):
    """the Caribbean at night: an indigo sky warming to teal at the horizon, a moon and its path on the sea"""
    sky = gradient(w, horizon, [(0, (8, 14, 40)), (0.65, (22, 52, 92)), (1, (52, 128, 140))])
    sea = gradient(w, h - horizon, [(0, (14, 70, 92)), (1, (4, 18, 34))])
    im = Image.new("RGB", (w, h))
    im.paste(sky, (0, 0))
    im.paste(sea, (0, horizon))
    d = ImageDraw.Draw(im, "RGBA")
    for i in range(70):                                   # (stars)
        x = int((math.sin(i * 12.9898) * 0.5 + 0.5) * w)
        y = int((math.sin(i * 78.233) * 0.5 + 0.5) * horizon * 0.8)
        r = 1 if i % 5 else 2
        d.ellipse((x - r, y - r, x + r, y + r), fill=(240, 236, 210, 90 + (i * 37) % 120))
    mx, my, mr = int(w * 0.78), int(horizon * 0.34), int(h * 0.075)
    glow = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    ImageDraw.Draw(glow).ellipse((mx - mr * 3, my - mr * 3, mx + mr * 3, my + mr * 3), fill=(250, 230, 170, 60))
    im.paste(glow.filter(ImageFilter.GaussianBlur(mr)), (0, 0), glow.filter(ImageFilter.GaussianBlur(mr)))
    d.ellipse((mx - mr, my - mr, mx + mr, my + mr), fill=(252, 240, 200, 255))
    for k in range(18):                                   # (the moon's path on the water)
        y = horizon + 4 + k * (h - horizon) / 18.0
        half = mr * (0.4 + 1.6 * k / 18.0)
        d.line((mx - half, y, mx + half, y), fill=(250, 232, 170, max(20, 150 - k * 7)), width=2)
    return im


def fit(im, box_w, box_h):
    im = im.copy()
    im.thumbnail((box_w, box_h), Image.LANCZOS)
    return im


def crop_alpha(im):
    bb = im.getchannel("A").point(lambda v: 255 if v > 8 else 0).getbbox()
    return im.crop(bb) if bb else im


def save256(im, path):
    """256 colours (median cut, dithered), as the Vita wants"""
    os.makedirs(os.path.dirname(path), exist_ok=True)
    im.convert("RGB").quantize(256, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.FLOYDSTEINBERG).save(path)


def icon(pack, out):
    ship = crop_alpha(texture(pack, "ui_chapterscreen_art10%d" % CHAPTER))
    bg = gradient(128, 128, [(0, (20, 70, 104)), (1, (6, 22, 44))]).convert("RGBA")
    s = fit(ship, 122, 122)
    bg.alpha_composite(s, ((128 - s.width) // 2, (128 - s.height) // 2))
    save256(bg, os.path.join(out, "icon0.png"))


def livearea_background(pack, out):
    W, H, horizon = 840, 500, 330
    bg = night_sea(W, H, horizon).convert("RGBA")
    logo = crop_alpha(texture(pack, "ui_titlecards_monkeylogo"))
    ship = crop_alpha(texture(pack, "ui_chapterscreen_art10%d" % CHAPTER))
    shadow = Image.new("RGBA", bg.size, (0, 0, 0, 0))
    lg = fit(logo, 470, 330)
    pos = (40, 60)
    sh = Image.new("RGBA", lg.size, (0, 0, 0, 0))
    sh.putalpha(lg.getchannel("A").point(lambda v: v * 0.7))
    shadow.alpha_composite(sh, (pos[0] + 6, pos[1] + 8))
    bg.alpha_composite(shadow.filter(ImageFilter.GaussianBlur(6)))
    bg.alpha_composite(lg, pos)
    sp = fit(ship, 300, 300)
    bg.alpha_composite(sp, (W - sp.width - 50, H - sp.height - 70))
    save256(bg, os.path.join(out, "livearea", "contents", "bg.png"))


def startup(pack, out):
    W, H = 280, 158
    bg = gradient(W, H, [(0, (30, 86, 110)), (1, (8, 28, 50))]).convert("RGBA")
    title = crop_alpha(texture(pack, "ui_chapterscreen_title10%d" % CHAPTER))
    t = fit(title, 250, 130)
    sh = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    a = Image.new("RGBA", t.size, (0, 0, 0, 0))
    a.putalpha(t.getchannel("A"))
    sh.alpha_composite(a, ((W - t.width) // 2 + 2, (H - t.height) // 2 + 3))
    bg.alpha_composite(sh.filter(ImageFilter.GaussianBlur(3)))
    bg.alpha_composite(t, ((W - t.width) // 2, (H - t.height) // 2))
    save256(bg, os.path.join(out, "livearea", "contents", "startup.png"))


def template(out):
    path = os.path.join(out, "livearea", "contents", "template.xml")
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", newline="\n") as f:
        f.write('<?xml version="1.0" encoding="utf-8"?>\n'
                '<livearea style="a1" format-ver="01.00" content-rev="1">\n'
                '  <livearea-background>\n    <image>bg.png</image>\n  </livearea-background>\n'
                '  <gate>\n    <startup-image>startup.png</startup-image>\n  </gate>\n'
                '</livearea>\n')


def make_all(pack, out, chapter=1):
    global CHAPTER
    CHAPTER = chapter
    icon(pack, out)
    livearea_background(pack, out)
    startup(pack, out)
    template(out)


if __name__ == "__main__":
    if len(sys.argv) not in (3, 4):
        raise SystemExit(__doc__)
    make_all(sys.argv[1], sys.argv[2], int(sys.argv[3]) if len(sys.argv) == 4 else 1)
    print("made", sys.argv[2])

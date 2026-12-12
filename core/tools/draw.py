#!/usr/bin/env python3
"""Drawing the panels and their parts (PIL, supersampled). Our own art: no photos, no logos; legends in DejaVu Sans Bold (free),
squeezed to the 100M's condensed look."""
import math, os
from PIL import Image, ImageDraw, ImageFont, ImageFilter

FONT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "fonts", "LiberationSans-Bold.ttf")   # OFL; close to the 100M's legends
PANEL = (86, 88, 94)          # the anodised grey of the photos
PANEL_EDGE = (70, 72, 77)
CASE = (24, 25, 29)           # the bottom row: the 191J's near-black plate
INK = (236, 236, 230)         # white legends
DARK = (26, 26, 28)
SS = 4                        # supersampling

_fonts = {}
def font(px):
    px = max(6, int(px))
    if px not in _fonts:
        _fonts[px] = ImageFont.truetype(FONT, px)
    return _fonts[px]

# The panel's waveform symbols, as polylines in a box of x -1..1, y -1 (top)..1 (copied from the photos' shapes)
def _sine(a, b, y0, y1, n=14):
    return [(a + (b - a) * i / n, y0 + (y1 - y0) * 0.5 * (1 - math.cos(math.pi * i / n))) for i in range(n + 1)]
GLYPHS = {
    "tri": [[(-0.9, 0.15), (-0.45, -0.85), (0.45, 0.85), (0.9, -0.15)]],                       # VCO triangle
    "saw": [[(-0.8, 0.1), (-0.8, -0.85), (0.8, 0.85), (0.8, -0.1)]],                           # VCO saw: falling
    "pls": [[(-0.75, 0.5), (-0.75, -0.5), (0.0, -0.5), (0.0, 0.5), (0.75, 0.5), (0.75, -0.5)],  # pulse, in its box
            [(-1.05, -0.9), (1.05, -0.9), (1.05, 0.9), (-1.05, 0.9), (-1.05, -0.9)]],
    "sin": [[(-1.0, 0.0)] + _sine(-0.9, -0.5, 0.0, -0.8, 6) + _sine(-0.5, 0.5, -0.8, 0.8) + _sine(0.5, 0.9, 0.8, 0.0, 6)],
    "zz": [[(-1.0, 0.0), (-0.5, -0.85), (0.5, 0.85), (1.0, 0.0)]],                             # LFO triangle
    "sq": [[(-1.0, 0.55), (-0.65, 0.55), (-0.65, -0.55), (0.0, -0.55), (0.0, 0.55), (0.65, 0.55), (0.65, -0.55), (1.0, -0.55)]],
    "up": [[(-0.9, 0.7), (0.5, -0.8), (0.5, 0.7), (0.9, 0.3)]],
    "dn": [[(-0.9, 0.3), (-0.5, 0.7), (-0.5, -0.8), (0.9, 0.7)]],
    "env": [[(-0.9, 0.8), (-0.35, -0.8), (0.1, 0.05), (0.5, 0.05), (0.9, 0.8)]],
    "inv": [[(-0.9, -0.8), (-0.35, 0.8), (0.1, -0.05), (0.5, -0.05), (0.9, -0.8)]],
    "lfoa": [[(-1.3, 0.0), (1.3, 0.0)], [(-0.95, 0.0), (-0.45, -0.85), (0.45, 0.85), (0.95, 0.0)]],
    "lfob": [[(-1.3, 0.0), (1.3, 0.0)], [(-0.95, 0.0), (-0.45, 0.85), (0.45, -0.85), (0.95, 0.0)]],
}

def glyph(img, code, cx, cy, size_px, colour=INK):
    d = ImageDraw.Draw(img)
    for pts in GLYPHS[code]:
        d.line([(cx + x * size_px * 1.05, cy + y * size_px * 0.72) for x, y in pts], fill=colour + (255,), width=max(1, int(size_px * 0.17)), joint="curve")

def route(img, pts, w, head=True):
    """A printed signal path (px), with an arrowhead at its end."""
    d = ImageDraw.Draw(img)
    d.line(pts, fill=INK + (255,), width=max(1, int(w)), joint="curve")
    if head:
        (x0, y0), (x1, y1) = pts[-2], pts[-1]
        a = math.atan2(y1 - y0, x1 - x0)
        n, m = w * 4.2, w * 1.9
        d.polygon([(x1, y1), (x1 - n * math.cos(a) + m * math.sin(a), y1 - n * math.sin(a) - m * math.cos(a)),
                   (x1 - n * math.cos(a) - m * math.sin(a), y1 - n * math.sin(a) + m * math.cos(a))], fill=INK + (255,))

def frame(img, x0, y0, x1, y1, w, r):
    ImageDraw.Draw(img).rounded_rectangle((x0, y0, x1, y1), radius=r, outline=INK + (255,), width=max(1, int(w)))

def width(s, size_px, squeeze=0.80):
    return max(font(size_px * 1.25).getlength(l) for l in s.split("\n")) * squeeze

def tag(img, s, cx, cy, size_px, align="c"):
    """Boxed legend: the panel's mark for a source wired in behind it."""
    w = width(s, size_px) + size_px * 0.8
    h = size_px * (1.12 * (s.count("\n") + 1) + 0.55)
    if align == "l":
        cx += w / 2
    d = ImageDraw.Draw(img)
    d.rectangle((cx - w / 2, cy - h / 2, cx + w / 2, cy + h / 2), outline=INK + (255,), width=max(1, int(size_px * 0.14)))
    text(img, s, cx, cy, size_px)

def text(img, s, cx, cy, size_px, colour=INK, align="c", squeeze=0.80):
    """Text centred on (cx, cy) in img pixels; several lines for '\\n'."""
    if s.startswith("@"):
        glyph(img, s[1:], cx + (size_px * 1.4 if align == "l" else -size_px * 1.4 if align == "r" else 0), cy, size_px, colour)
        return
    if s.startswith("#"):
        tag(img, s[1:], cx, cy, size_px * 0.95, align)
        return
    lines = s.split("\n")
    f = font(size_px * 1.25)
    lh = size_px * 1.12
    for n, line in enumerate(lines):
        if not line:
            continue
        w = int(f.getlength(line)) + 8
        h = int(size_px * 1.6) + 4
        t = Image.new("RGBA", (w, h), (0, 0, 0, 0))
        ImageDraw.Draw(t).text((4, 0), line, font=f, fill=colour + (255,))
        t = t.resize((max(1, int(w * squeeze)), h), Image.LANCZOS)
        y = cy - lh * (len(lines) - 1) / 2 + n * lh - h * 0.42
        x = cx - t.width / 2 if align == "c" else (cx if align == "l" else cx - t.width)
        img.alpha_composite(t, (int(x), int(y)))

def pill(img, s, cx, cy, size_px):
    f = font(size_px * 1.25)
    w = f.getlength(s) * 0.8 + size_px * 2.4
    h = size_px * 2.0
    d = ImageDraw.Draw(img)
    d.rounded_rectangle((cx - w / 2, cy - h / 2, cx + w / 2, cy + h / 2), radius=h / 2, fill=(232, 232, 226, 255))
    text(img, s, cx, cy, size_px, colour=(60, 62, 66))

def line(img, x0, y0, x1, y1, w):
    ImageDraw.Draw(img).line((x0, y0, x1, y1), fill=INK + (255,), width=max(1, int(w)))

def jack_socket(img, cx, cy, r, big=False):
    """A mini-jack: chrome nut ring, dark hole."""
    d = ImageDraw.Draw(img)
    ro = r * (1.35 if big else 1.0)
    for i in range(int(ro), 0, -1):
        t = i / ro
        if t > 0.62:
            k = 150 + int(80 * math.cos((t - 0.62) * 5))
            c = (k, k, k - 6)
        elif t > 0.48:
            c = (60, 60, 62)
        else:
            c = (12, 12, 13)
        d.ellipse((cx - i, cy - i, cx + i, cy + i), fill=c + (255,))
    d.ellipse((cx - ro, cy - ro, cx + ro, cy + ro), outline=(30, 30, 32, 255), width=max(1, SS))

def slot(img, cx, y0, y1, wpx, ticks=11, scale="10", tick_w=None, ink_size=None, slot=True):
    d = ImageDraw.Draw(img)
    if slot:
        d.rounded_rectangle((cx - wpx / 2, y0, cx + wpx / 2, y1), radius=wpx / 2, fill=(14, 14, 15, 255))
    tw = tick_w or wpx * 3.2
    for i in range(ticks):
        y = y0 + wpx + (y1 - y0 - 2 * wpx) * i / (ticks - 1)
        lw = SS * (1.2 if i in (0, ticks // 2, ticks - 1) else 0.8)
        g = wpx * 0.75
        d.line((cx - g - tw, y, cx - g, y), fill=INK + (255,), width=int(lw))
        d.line((cx + g, y, cx + g + tw, y), fill=INK + (255,), width=int(lw))
    s = ink_size or wpx * 1.4
    labels = {"": ("", "", ""), "10": ("10", "5", "0"), "min50": ("MIN", "", "50%"), "long": ("LONG", "", "SHORT"), "pm12": ("+12", "0", "-12")}[scale]
    for lab, frac in zip(labels, (0, 0.5, 1)):
        if lab:
            y = y0 + wpx + (y1 - y0 - 2 * wpx) * frac
            text(img, lab, cx + wpx * 0.75 + tw + s * 0.7 + len(lab) * s * 0.25, y, s)

def knob_scale(img, cx, cy, r, marks, size_px):
    d = ImageDraw.Draw(img)
    n = 11 if not marks or len(marks) <= 3 else len(marks)
    span = 120 if marks and len(marks) == 5 else 270          # the five-position switches turn 30 degrees a step
    for i in range(n):
        a = math.radians(-90 - span / 2 + span * i / (n - 1))
        r0, r1 = r + size_px * 0.35, r + size_px * 1.0     # ticks just outside the skirt (absolute, any knob size)
        x0, y0 = cx + math.cos(a) * r0, cy + math.sin(a) * r0
        x1, y1 = cx + math.cos(a) * r1, cy + math.sin(a) * r1
        d.line((x0, y0, x1, y1), fill=INK + (255,), width=int(SS * 1.1))
    if marks:
        for i, m in enumerate(marks):
            a = math.radians(-90 - span / 2 + span * i / (len(marks) - 1))
            rt = r + size_px * (2.1 if m.startswith("@") else 1.75 + 0.25 * max(0, len(m) - 2))
            text(img, m, cx + math.cos(a) * rt, cy + math.sin(a) * rt, size_px)

def led(img, cx, cy, r, colour, on=False):
    d = ImageDraw.Draw(img)
    c = colour if on else tuple(int(v * 0.35) for v in colour)
    d.ellipse((cx - r * 1.3, cy - r * 1.3, cx + r * 1.3, cy + r * 1.3), fill=(30, 30, 32, 255))
    d.ellipse((cx - r, cy - r, cx + r, cy + r), fill=c + (255,))
    d.ellipse((cx - r * 0.45, cy - r * 0.6, cx - r * 0.05, cy - r * 0.2), fill=(255, 255, 255, 110 if on else 50))

def screw(img, cx, cy, r):
    d = ImageDraw.Draw(img)
    d.ellipse((cx - r, cy - r, cx + r, cy + r), fill=(120, 120, 124, 255), outline=(40, 40, 42, 255), width=SS)
    d.line((cx - r * 0.6, cy, cx + r * 0.6, cy), fill=(40, 40, 42, 255), width=SS * 2)
    d.line((cx, cy - r * 0.6, cx, cy + r * 0.6), fill=(40, 40, 42, 255), width=SS * 2)

# ---- moving parts (one frame each, final size) -----------------------------------------------------------------------------
def print_mask(card):
    """What is printed on a card a pack drew whole, as a mask: on a dark panel what is light; on a light one, what differs from its own shade."""
    g = card.convert("L")
    hist, seen = g.histogram(), 0
    for shade in range(256):            # the median: the panel's shade, whatever is printed on it
        seen += hist[shade]
        if seen * 2 >= g.width * g.height:
            break
    return g.point(lambda v: 255 if v > 110 else 0) if shade < 128 else g.point(lambda v: 255 if abs(v - shade) > 45 else 0)

def slider_cap(w, h):
    """The light grey 100M slider cap, seen from the front (w x h px)."""
    im = Image.new("RGBA", (w * SS, h * SS), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    W_, H_ = w * SS, h * SS
    d.polygon([(0, H_ * 0.35), (W_ * 0.18, 0), (W_ * 0.82, 0), (W_, H_ * 0.35), (W_, H_ * 0.65), (W_ * 0.82, H_), (W_ * 0.18, H_), (0, H_ * 0.65)],
              fill=(206, 206, 200, 255), outline=(90, 90, 88, 255))
    d.rectangle((W_ * 0.18, H_ * 0.44, W_ * 0.82, H_ * 0.56), fill=(70, 70, 72, 255))
    d.polygon([(W_ * 0.18, 2), (W_ * 0.82, 2), (W_ * 0.9, H_ * 0.3), (W_ * 0.1, H_ * 0.3)], fill=(232, 232, 226, 255))
    return im.resize((w, h), Image.LANCZOS)

def knob_frame(dpx, angle_deg, ss=SS):
    """The black knurled 100M knob with a red pointer, rotated to angle (0 = straight up)."""
    D = dpx * ss
    im = Image.new("RGBA", (D, D), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    m = D / 2
    for i in range(int(m), 0, -1):          # skirt with a soft rim light
        t = i / m
        k = int(22 + 30 * (1 - t) ** 0.5) if t < 0.86 else int(38 + 40 * math.sin((t - 0.86) * 20))
        d.ellipse((m - i, m - i, m + i, m + i), fill=(k, k, k + 3, 255))
    teeth = 40
    for n in range(teeth):                   # knurling
        a = 2 * math.pi * n / teeth
        x0, y0 = m + math.cos(a) * m * 0.80, m + math.sin(a) * m * 0.80
        x1, y1 = m + math.cos(a) * m * 0.97, m + math.sin(a) * m * 0.97
        d.line((x0, y0, x1, y1), fill=(70, 70, 74, 255), width=max(1, ss))
    d.ellipse((m - m * 0.74, m - m * 0.74, m + m * 0.74, m + m * 0.74), fill=(28, 28, 31, 255))
    a = math.radians(angle_deg - 90)
    w = max(2, m * 0.11)
    x0, y0 = m + math.cos(a) * m * 0.18, m + math.sin(a) * m * 0.18
    x1, y1 = m + math.cos(a) * m * 0.66, m + math.sin(a) * m * 0.66
    d.line((x0, y0, x1, y1), fill=(232, 40, 30, 255), width=int(w))
    return im.resize((dpx, dpx), Image.LANCZOS)

def switch_frame(w, h, pos, n, orient="v"):
    """A black slide switch lever in a slot; pos 0 = top (or left)."""
    im = Image.new("RGBA", (w * SS, h * SS), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    W_, H_ = w * SS, h * SS
    d.rectangle((0, 0, W_ - 1, H_ - 1), fill=(10, 10, 11, 255))
    if orient == "v":
        lh = H_ / max(2, n) * 1.15
        y = (H_ - lh) * (pos / max(1, n - 1))
        d.rectangle((W_ * 0.08, y, W_ * 0.92, y + lh), fill=(36, 36, 38, 255), outline=(70, 70, 74, 255), width=SS)
        for k in range(4):
            yy = y + lh * (0.25 + 0.17 * k)
            d.line((W_ * 0.2, yy, W_ * 0.8, yy), fill=(60, 60, 64, 255), width=SS)
    else:
        lw = W_ / max(2, n) * 1.15
        x = (W_ - lw) * (pos / max(1, n - 1))
        d.rectangle((x, H_ * 0.08, x + lw, H_ * 0.92), fill=(36, 36, 38, 255), outline=(70, 70, 74, 255), width=SS)
    return im.resize((w, h), Image.LANCZOS)

def button_frame(dpx, colour, down):
    D = dpx * SS
    im = Image.new("RGBA", (D, D), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    m = D / 2
    d.ellipse((0, 0, D - 1, D - 1), fill=(30, 30, 32, 255))
    k = 0.75 if down else 1.0
    c = tuple(int(v * k) for v in colour)
    r = m * (0.80 if down else 0.84)
    d.ellipse((m - r, m - r, m + r, m + r), fill=c + (255,))
    d.ellipse((m - r * 0.5, m - r * 0.6, m, m - r * 0.15), fill=(255, 255, 255, 70 if not down else 30))
    return im.resize((dpx, dpx), Image.LANCZOS)

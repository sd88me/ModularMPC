#!/usr/bin/env python3
"""Draws a pack's cards without Blender, in the plugin's own studio look (or the pack's card_art), to see what you are making.
    python3 sdk/tools/preview_cards.py <pack folder> [card ...]      -> <pack>/build/sdk/cards/<card>.png and cards.png (all, side by side)
Needs Pillow and the pack's build/modules.txt (sdk/tools/modcheck.py writes it). The plugin's final art is the same layout rendered
by the maintainers (Blender), so positions and print are exactly what you see here; the knobs, switches, faders, LEDs and buttons, which are
rendered parts, show as outlines at their real size (and the jacks are drawn); only the finish differs."""
import os, sys

HERE = os.path.dirname(os.path.abspath(__file__))
CORE = os.path.join(os.path.dirname(os.path.dirname(HERE)), "core", "tools")

def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    pack = os.path.abspath(sys.argv[1])
    os.environ["PACK"] = pack
    if not os.path.exists(os.path.join(pack, "build", "modules.txt")):
        sys.exit("run sdk/tools/modcheck.py on the pack first (it writes build/modules.txt)")
    sys.path[:0] = [CORE, os.path.join(pack, "tools")]
    import draw, make_skin as M            # noqa: E402 (they read PACK)
    from cards import CARDS                # noqa: E402
    from PIL import Image, ImageDraw       # noqa: E402
    draw.SS = 2
    out = os.path.join(pack, "build", "sdk", "cards")
    os.makedirs(out, exist_ok=True)
    ims = []
    for t in (sys.argv[2:] or list(CARDS)):
        units, items = CARDS[t]
        own = getattr(M.PACK, "card_art", None)                    # a pack that draws its own cards
        got = own(t, items, units, M.PX) if own else None
        im = (got if got is not None else M.panel_art(t, items, units=units)).convert("RGB")
        d = ImageDraw.Draw(im)
        k = M.PX                                                   # px per mm
        ink, red = (150, 150, 160), (210, 60, 60)
        for i in items:
            if i["kind"] == "knob":
                r = i["d"] / 2 * k
                d.ellipse((i["x"] * k - r, i["y"] * k - r, i["x"] * k + r, i["y"] * k + r), outline=ink, width=2)
                d.line((i["x"] * k, i["y"] * k, i["x"] * k, i["y"] * k - r), fill=ink, width=2)
            elif i["kind"] == "switch":
                n = len(i["values"])
                hw, hh = 3.5 * k, (2.2 + 2.2 * n) * k / 2 if i.get("orient", "v") == "v" else 3.5 * k
                if i.get("orient", "v") != "v":
                    hw, hh = (2.2 + 2.2 * n) * k / 2, 3.5 * k
                d.rounded_rectangle((i["x"] * k - hw, i["y"] * k - hh, i["x"] * k + hw, i["y"] * k + hh), 4, outline=ink, width=2)
            elif i["kind"] == "slider":
                d.rounded_rectangle((i["x"] * k - 2, i["y0"] * k, i["x"] * k + 2, i["y1"] * k), 2, outline=ink, width=2)
            elif i["kind"] == "led":
                r = 2.2 * k
                d.ellipse((i["x"] * k - r, i["y"] * k - r, i["x"] * k + r, i["y"] * k + r), outline=red, width=2)
            elif i["kind"] == "button":
                r = 4.0 * k
                d.ellipse((i["x"] * k - r, i["y"] * k - r, i["x"] * k + r, i["y"] * k + r), outline=red, width=2)
        im.save(os.path.join(out, t.replace(" ", "_") + ".png"))
        ims.append(im)
        print("wrote", os.path.join(out, t.replace(" ", "_") + ".png"))
    w = sum(i.width for i in ims) + 20 * (len(ims) + 1)
    sheet = Image.new("RGB", (w, max(i.height for i in ims) + 40), (30, 29, 30))
    x = 20
    for i in ims:
        sheet.paste(i, (x, 20))
        x += i.width + 20
    sheet.save(os.path.join(out, "cards.png"))
    print("wrote", os.path.join(out, "cards.png"))

if __name__ == "__main__":
    main()

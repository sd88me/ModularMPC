#!/usr/bin/env python3
"""A rack plugin's skin (run in a pack's folder): panel art for every module, film strips, TUI.json / Q-Links.json, and src/layout.h + src/params.h for the plugin.
    python3 ../core/tools/make_skin.py    (needs build/modules.txt, from core/tools/dump_modules.cpp)

The RACK tab shows a window of the rack: 8 half-unit columns above a fixed bottom row (after the 191J's). The rack is a row of
24 slots, each as wide as its module (tools/cards.py: half a unit to four units); `scroll` is the slot at the left edge. A card
starts at a column and covers the ones after it (and may run off the right edge). Every card's art, jacks and controls exist at
every column, shown by IndexedEnabling on the column's view parameter (v<k>_module: Empty, the types, Covered). The plugin keeps
the view parameters in step with the per-slot parameters. Q-Links: 16 parameters (q01..q16) that the plugin points at the
module section last tapped; numbered badges (XYPad pucks, placed by the plugin) show which control each one turns."""
import json, math, os, sys
import hashlib
from PIL import Image, ImageChops, ImageDraw, ImageFilter

CORE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.environ.get("PACK", os.getcwd()))      # the pack's folder: its cards, its build/, skins/ and src/
sys.path[:0] = [CORE, os.path.join(ROOT, "tools")]
import draw
import brandmark
import modules_page
import settings_page
import actions_menu
import uikit
import pack as PACK
from cards import CARDS, STRIP, PX as CARD_PX, UNIT_PX, CARD_H_PX, STRIP_H_PX
from pack import SINGLES, shown_name

CATEGORIES = ("oscillators", "filters", "amplifiers", "envelopes", "modulators", "utilities", "sequencers", "effects")
# The combined rack's fixed bounds: its parameter table is the same whatever is installed. Wide cards (3 units and up) start
# only on whole-unit columns there, so the skin carries them at half the columns.
RACK = dict(places=64, nctl=32, njack=48, nlamp=16, whole_wide=True, paged=True)
# paged: the picker is one set of widgets with family and type filters and pages (pk_view picks the page shown, pk_pick the
# choice, applied to the column in ui_open); else a page of every module per column.
PK_VIEWS = 64                                 # pages the parameter table allows for
# A family plugin has a place per module of its own and its own bounds (pack.py PROFILE). RACK_PROFILE=1 builds the pack as
# installed into the combined rack instead (core/tests); INSTALLED=id,id,... installs only those.
RACKED = os.environ.get("RACK_PROFILE") == "1"
PROFILE = RACK if RACKED or PACK.PROFILE == "rack" else PACK.PROFILE
PAGED = PROFILE.get("paged", False)
THEME = getattr(PACK, "THEME", None)                            # None: the 100M's materials; "studio": studio.py
if THEME:
    import studio
    for _k, _v in getattr(PACK, "THEME_PALETTE", {}).items():   # a family plugin's own colours and face over the studio theme's
        setattr(studio, _k, _v)
brand = getattr(PACK, "brand", lambda t: getattr(PACK, "SERIES", PACK.NAME))        # the name printed on a module's card
GEN = os.path.abspath(os.environ["GEN"]) if os.environ.get("GEN") else ROOT       # where skins/ and src/*.h are written

_mods = {}
def module_info(t):
    if not _mods:
        for m in read_modules(os.environ.get("MODULES_TXT") or os.path.join(ROOT, "build", "modules.txt")):
            _mods[m["type"]] = m
    return _mods.get(t, {})

def descr(t):
    return module_info(t).get("descr", "")

def studio_card(t):
    """The type colour of a module whose card is the studio theme's (its pack's CARD_STYLE = "studio"), else None."""
    style = getattr(PACK, "card_style", lambda t: getattr(PACK, "CARD_STYLE", None))
    cats = module_info(t).get("categories")
    if not cats or style(t) != "studio":
        return None
    import studio
    return studio.TYPE[cats[0]]
PAGE_W, PAGE_H = 1280, 628
PX = CARD_PX                            # px per mm (4.6)
UNIT, CARD_H = UNIT_PX, CARD_H_PX       # 320 x 562
STRIP_Y, STRIP_H = CARD_H, STRIP_H_PX   # the bottom row: 66 px
COLW = UNIT // 2                        # a column: half a unit
COLS, SLOTS = PAGE_W // COLW, 24
NBANK, NQ = 4, 16                       # Q-Link banks per module, Q-Links
BAR_X, BAR_W, BAR_Y, BAR_H = 358, 19, STRIP_Y + 7, 50       # the rack bar: one cell per slot
CELL_PNG = 64                           # the Live III draws no Image narrower than 64 px
PR_ROWS = 8
PR_BUTTONS = ("pr_prev", "pr_next", "pr_load", "pr_del", "pr_save", "pr_fav")
KB_CHARS = "1234567890QWERTYUIOPASDFGHJKLZXCVBNM"     # as PresetUi::kChars; then SPACE DEL SHIFT CANCEL SAVE
COLOURS = [(214, 40, 40), (240, 200, 30), (40, 110, 220), (40, 170, 70)]
NC, NDIR = len(COLOURS), 32
POOL, HELD = 128, 24
NTAG = getattr(PACK, "TAGS", 24)         # cables that get a number (a pack may carry more: each costs 4 widgets and 6 parameters)
CHUNKS = 8                              # a colour's beads, shown 16 at a time as the cables need them
BOX = 96                                # jack film strip frame (143 frames: 13728 px)
FR_SINGLE = 1
FR_PLAIN = FR_SINGLE + NC * NDIR
FR_STACK = FR_PLAIN + NC
FR_STACKP = FR_STACK + NC
FR_HOVER = FR_STACKP + NC
FR_SEL = FR_HOVER + 1
FR_CAN = FR_SEL + NC                # a free jack the selected or held one can be patched to: a dashed ring
NFR = FR_CAN + NC
HIT_R = 22.0

def halves(t):
    return int(round(CARDS[t][0] * 2))

OUT = os.path.join(GEN, "skins")
NCTL, NJACK, NLAMP = PROFILE["nctl"], PROFILE["njack"], PROFILE["nlamp"]
WHOLE_WIDE = PROFILE["whole_wide"]

def menus(places):
    """(the slot parameters' choices, the view parameters'): Empty, the places, Missing; and on screen Gap and Covered."""
    slot = ["Empty"] + [t or "-%d" % (n + 1) for n, t in enumerate(places)] + ["Missing"]
    return slot, slot + (["Gap"] if WHOLE_WIDE else []) + ["Covered"]

def read_modules(path):
    mods, cur = [], None
    for line in open(path):
        k, _, rest = line.rstrip("\n").partition(" ")
        if k == "MODULE":
            cur = {"type": rest, "jacks": [], "controls": [], "lamps": []}
            mods.append(cur)
        elif k == "I":
            cur["id"], cats, cur["descr"] = rest.split("|")
            cur["categories"] = cats.split(",")
            assert all(c in CATEGORIES for c in cur["categories"]), (cur["type"], cats)
        elif k == "J":
            n, o = rest.split("|")
            cur["jacks"].append((n, int(o)))
        elif k == "L":
            cur["lamps"].append(rest)
        elif k == "C":
            n, steps, v = rest.split("|")
            cur["controls"].append((n, int(steps), float(v)))
    return mods

# ---- parameters ------------------------------------------------------------------------------------------------------------
def param_table():
    P = []   # (id, kind, extra)
    def add(i, kind, extra=None):
        P.append((i, kind, extra))
    add("status", "int", (0, 1023, 0)); add("patching", "choice", ["Both", "Drag", "Tap"]); add("cables", "choice", ["Tails", "Full"])
    add("map", "bool", 0); add("scroll", "choice", ["Slot %d" % (c + 1) for c in range(SLOTS)]); add("prev", "bool", 0); add("next", "bool", 0)
    add("tcx", "float", 0); add("tcy", "float", 0); add("drag_x", "float", 0); add("drag_y", "float", 0)
    add("drag_col", "choice", ["Off", "Red", "Yellow", "Blue", "Green"]); add("clear", "bool", 0); add("quality", "choice", ["Eco", "HQ"])
    for c in range(NC * CHUNKS): add("pv%02d" % c, "bool", 0)
    for c in range(NC): add("hv%d" % c, "bool", 0)
    add("out_level", "float", 0); add("limit", "bool", 0)
    add("focus_req", "int", (0, COLS * NBANK, 0))
    for i in range(NQ): add("bv%02d" % i, "bool", 0)
    add("cnv", "bool", 0)
    for i in range(NQ): add("bg%02dx" % i, "puck", 0); add("bg%02dy" % i, "puck", 0)
    for i in range(4): add("cn%dx" % i, "puck", 0); add("cn%dy" % i, "puck", 0)
    for i in range(NQ): add("q%02d" % (i + 1), "float", 0)
    return P

def preset_params():   # the SETTINGS tab's presets and naming keyboard (src/preset_ui.h)
    P = [("kb_open", "bool", 0), ("kb_name", "int", (0, 1023, 0)), ("pr_sel", "int", (0, PR_ROWS, 0)), ("pr_info", "int", (0, 1023, 0))]
    P += [("pr_row%d" % r, "int", (0, 1023, 0)) for r in range(PR_ROWS)]
    P += [(n, "bool", 0) for n in PR_BUTTONS]
    P += [("kb_k%02d" % k, "bool", 0) for k in range(len(KB_CHARS) + 5)]
    P += [("qnums", "bool", 1)]        # the SETTINGS tab: Q-Link numbers on the controls
    return P

def full_params(types):
    P = param_table()
    menu, view = menus(types)
    for s in range(SLOTS):
        P.append(("w%02d" % s, "frame", (len(types) + 2) * 2))
    for s in range(SLOTS):
        P.append(("s%02d_module" % s, "choice", menu))
        for c in range(NCTL):
            P.append(("s%02d_c%02d" % (s, c + 1), "float", 0))
    for k in range(COLS):
        P.append(("v%d_module" % k, "choice", view))
        for c in range(NCTL):
            P.append(("v%d_c%02d" % (k, c + 1), "float", 0))
        for j in range(NJACK):
            P.append(("v%d_j%02d" % (k, j + 1), "frame", NFR))
        for n in range(NLAMP):
            P.append(("v%d_l%d" % (k, n + 1), "frame", 2))
    for j in range(sum(1 for i in STRIP if i["kind"] == "jack")):
        P.append(("x_j%02d" % (j + 1), "frame", NFR))
    for c in range(NC):
        for i in range(POOL):
            P.append(("p%d_%03dx" % (c, i), "puck", 0)); P.append(("p%d_%03dy" % (c, i), "puck", 0))
    for c in range(NC):
        for i in range(HELD):
            P.append(("h%d_%02dx" % (c, i), "puck", 0)); P.append(("h%d_%02dy" % (c, i), "puck", 0))
    P.append(("ui_open", "int", (0, COLS, 0)))   # the module picker: 0 closed, k + 1 open for column k (MPC's MenuOverlay is empty for VST2)
    P.append(("pview", "bool", 0))   # set by the plugin: cables drawn in full (CABLES, MAP, or one in the hand), over the controls
    P += preset_params()
    if PAGED:                    # (after the preset page's: not saved in presets)
        P += [("pk_view", "int", (0, PK_VIEWS - 1, 0)), ("pk_pick", "int", (0, len(types) + 1, 0))]
        P += modules_page.parameters()
        P += actions_menu.parameters()
        P.append(("pr_src", "int", (0, 1, 0)))       # the SETTINGS preset list: your own (0) or the factory presets (1)
    P.append(("locked", "bool", 0))              # set by the plugin: the cable views are on, the controls under them are not
    for n in range(NTAG):                        # the number tags on a cable's two ends: where, and whether shown
        for e in "ab":
            P += [("tg%02d%sx" % (n, e), "puck", 0), ("tg%02d%sy" % (n, e), "puck", 0), ("tv%02d%s" % (n, e), "bool", 0)]
    # New parameters go here, after everything else: a saved project holds values by index, so nothing before them may move.
    P += [("clear_mods", "bool", 0), ("cable_col", "choice", ["In turn", "Random", "By function"]), ("clear_arm", "bool", 0)]
    # the Modules page's full list of a module's controls, inputs or outputs (core/tools/modules_page.py)
    P += [("md_list", "int", (0, 3, 0)), ("md_b_more", "bool", 0), ("md_l_page", "int", (0, 1023, 0))] + [("md_l%d" % i, "int", (0, 1023, 0)) for i in range(20)] + [("md_l_many", "bool", 0)]
    if PAGED:      # bypass: the Actions menu's switch and row name, and each column's "BYPASSED"
        P += [("act_bypass", "bool", 0), ("act_t_bypass", "int", (0, 1023, 0))] + [("v%d_byp" % k, "bool", 0) for k in range(COLS)]
        P += actions_menu.random_parameters()
        P += modules_page.late_parameters()
    return P

# ---- art ----------------------------------------------------------------------------------------------------------------------
def mm(v):
    return v * PX * draw.SS

def screws(units, t=None):
    if t and studio_card(t):
        return studio.screws(units, int(units * UNIT), CARD_H, PX)
    w, h = units * UNIT / PX, CARD_H / PX
    return [(4.2 if units < 1 else 5.0, 5.2), (w - (4.2 if units < 1 else 5.0), 5.2), (3.4, h - 3.3), (w - 3.4, h - 3.3)]

def crowded(i, near):
    """A fader whose scale numbers would run under the cap of the fader to its right: the group shares the right-hand one's."""
    return i["scale"] == "10" and any(j["kind"] == "slider" and 0 < j["x"] - i["x"] < 11.2 and j["y0"] < i["y1"] and j["y1"] > i["y0"] for j in near)

def panel_art(t, items, ink=False, units=1, near=None):
    colour = studio_card(t)
    if colour:
        return studio.card(items, units, shown_name(t), brand(t), descr(t), colour, ink, int(units * UNIT), CARD_H, PX)
    if THEME and t == "STRIP":                  # the bottom row's legends in the theme's face
        with studio.type_face():
            return _panel_art(t, items, ink, units, near)
    return _panel_art(t, items, ink, units, near)

def _panel_art(t, items, ink, units, near):
    """The card as flat art; ink=True: only what is printed on it (transparent elsewhere, at 2x), as Blender's texture."""
    S = draw.SS
    strip = t == "STRIP"
    W, H = int(units * UNIT), STRIP_H if strip else CARD_H
    near = items if near is None else near
    im = Image.new("RGBA", (W * S, H * S), (0, 0, 0, 0) if ink else (draw.CASE if strip else draw.PANEL) + (255,))
    d = ImageDraw.Draw(im)
    if not ink:
        d.rectangle((0, 0, im.width - 1, im.height - 1), outline=draw.PANEL_EDGE + (255,), width=S * 2)
        for x, y in (screws(units) if t != "" and not strip else []):
            draw.screw(im, mm(x), mm(y), mm(1.8 if y < 20 else 1.6))
    wmm = W / PX
    if strip:
        pass
    elif t and units < 1:      # a half-width card: its name alone
        draw.text(im, t, mm(wmm / 2), mm(6.0), mm(4.0), squeeze=0.86)
    elif t:
        draw.text(im, brand(t), mm(11), mm(6.2), mm(3.0), align="l", squeeze=0.80)
        draw.text(im, shown_name(t), mm(36), mm(5.8), mm(5.0), align="l", squeeze=0.86)
        if units > 1:      # what the module is, after its number (a one-unit card's name already says it)
            draw.text(im, descr(t), mm(36) + draw.width(shown_name(t), mm(5.0), 0.86) + mm(5), mm(6.2), mm(3.0), align="l")
    if t != "" and not strip:
        draw.line(im, mm(4), mm(10.6), mm(wmm - 4), mm(10.6), mm(0.55))
    for i in items:
        k = i["kind"]
        if k == "line" and i["x0"] < wmm - 1:
            draw.line(im, mm(i["x0"]), mm(i["y0"]), mm(i["x1"]), mm(i["y1"]), mm(0.45))
        elif k == "route":
            draw.route(im, [(mm(x), mm(y)) for x, y in i["pts"]], mm(0.34), i["head"])
        elif k == "frame":
            draw.frame(im, mm(i["x0"]), mm(i["y0"]), mm(i["x1"]), mm(i["y1"]), mm(0.34), mm(1.4))
        elif k == "tag":
            draw.tag(im, i["text"], mm(i["x"]), mm(i["y"]), mm(i["size"]))
        elif k == "text":
            (draw.pill if i["pill"] else draw.text)(im, i["text"], mm(i["x"]), mm(i["y"]), mm(i["size"]))
    for i in items:
        k = i["kind"]
        x, y = i.get("x"), i.get("y")
        lab = i.get("label")
        if k == "jack":
            if not ink:
                draw.jack_socket(im, mm(x), mm(y), mm(2.9), i["big"])
            if lab:
                dx, dy = {"above": (0, -6.2), "below": (0, 6.4), "left": (-7.5, 0), "right": (6.5, 0)}[i["lpos"]]
                n = lab.count("\n")
                draw.text(im, lab, mm(x + dx), mm(y + dy - (n * 1.2 if i["lpos"] == "above" else 0)), mm(2.2))
        elif k == "slider" and i.get("horizontal"):
            if not ink:
                d.rounded_rectangle((mm(i["x0"]), mm(i["y"] - 0.7), mm(i["x1"]), mm(i["y"] + 0.7)), radius=mm(0.7), fill=(14, 14, 15, 255))
            for n in range(11):
                xx = i["x0"] + 3.0 + (i["x1"] - i["x0"] - 6.0) * n / 10
                draw.line(im, mm(xx), mm(i["y"] - 4.1), mm(xx), mm(i["y"] - (2.8 if n % 5 == 0 else 3.3)), mm(0.3))
        elif k == "slider":
            draw.slot(im, mm(x), mm(i["y0"]), mm(i["y1"]), mm(3.0), scale="" if crowded(i, near) else i["scale"], tick_w=mm(1.4), ink_size=mm(1.7), slot=not ink)
            if lab:
                draw.text(im, lab, mm(x), mm(i["y0"] - 3.4 - lab.count("\n") * 1.2), mm(2.2))
        elif k == "knob":
            draw.knob_scale(im, mm(x), mm(y), mm(i["d"] / 2), i["marks"], mm(1.9))
            if lab:
                top = i["marks"] and (len(i["marks"]) % 2 == 1 or len(i["marks"]) > 5)         # a mark at the top: the label goes above it
                draw.text(im, lab, mm(x), mm(y - i["d"] / 2 - (1.9 * 1.75 + 3.3 if top else 3.6) - lab.count("\n") * 1.2), mm(2.2))
        elif k == "switch":
            n = len(i["values"])
            if i.get("ud"):          # the two positions named above and below
                h = 4.6 * n + 2
                draw.text(im, i["labels"][0], mm(x), mm(y - h / 2 - 2.0), mm(1.9))
                draw.text(im, i["labels"][-1], mm(x), mm(y + h / 2 + 2.0), mm(1.9))
            elif i["orient"] == "v":
                h = 4.6 * n + 2
                for p, s in enumerate(i["labels"]):
                    yy = y - h / 2 + 1 + (h - 2) * (p + 0.5) / n
                    draw.text(im, s, mm(x + 4.4), mm(yy), mm(1.9), align="l")
                    ImageDraw.Draw(im).ellipse((mm(x - 4.2) - S * 2, mm(yy) - S * 2, mm(x - 4.2) + S * 2, mm(yy) + S * 2), fill=draw.INK + (255,))
                if i.get("label"):
                    draw.text(im, i["label"], mm(x), mm(y - h / 2 - 3.5 - i["label"].count("\n") * 1.2), mm(2.2))
            else:
                w = 5.2 * n + 3
                for p, s in enumerate(i["labels"]):
                    off = w / 2 + 1.6 + len(s) * 0.75
                    xx = x - off if p == 0 else x + off
                    draw.text(im, s, mm(xx), mm(y), mm(2.0))
                if i.get("label"):
                    draw.text(im, i["label"], mm(x), mm(y - 5.5), mm(2.2))
        elif k == "button":
            if lab:
                draw.text(im, lab, mm(x), mm(y - 6.5), mm(2.2))
        elif k == "led":
            if not ink:
                draw.led(im, mm(x), mm(y), mm(1.4), i["colour"])
    if t == "":   # an empty position: a blank plate
        d.rounded_rectangle((mm(wmm / 2 - 19), mm(1.9), mm(wmm / 2 + 19), mm(7.3)), radius=mm(0.8), fill=(24, 24, 26, 255))
        draw.text(im, "+ ADD A MODULE", mm(wmm / 2), mm(4.6), mm(2.4), colour=(215, 215, 210))
    if ink:
        return im.resize((W * 2, H * 2), Image.LANCZOS)
    return im.resize((W, H), Image.LANCZOS).convert("RGB")

def edged(im):
    """A card's art with its edge picked out: a black seam round the plate (two cards side by side leave a 4 px gap), then a lit
    chamfer on the top and left and a shaded one on the bottom and right."""
    im = im.convert("RGBA")
    o = Image.new("RGBA", im.size, (0, 0, 0, 0))
    d = ImageDraw.Draw(o)
    w, h = im.size
    for n in (2, 3):
        a = 120 if n == 2 else 55
        d.line((n, n, w - 1 - n, n), fill=(255, 255, 255, a))
        d.line((n, n, n, h - 1 - n), fill=(255, 255, 255, a))
        d.line((n, h - 1 - n, w - 1 - n, h - 1 - n), fill=(0, 0, 0, a))
        d.line((w - 1 - n, n, w - 1 - n, h - 1 - n), fill=(0, 0, 0, a))
    d.rectangle((0, 0, w - 1, h - 1), outline=(6, 6, 7, 255), width=2)
    im.alpha_composite(o)
    return im.convert("RGB")

# ---- Blender: the printed layer and the geometry for tools/blender/centum.py (2x the skin's size) ----------------------------
RENDER = os.path.join(ROOT, "build", "skin", "render")

def switch_size(n, orient):
    return (5.0 * PX, (4.6 * n + 2) * PX) if orient == "v" else ((5.2 * n + 3) * PX, 5.0 * PX)

def blender_job(mods):
    d = os.path.join(ROOT, "build", "skin")
    os.makedirs(d, exist_ok=True)
    job = {"theme": THEME, "px_mm": PX * 2, "panels": [], "cap": [int(9.0 * PX * 2), int(5.6 * PX * 2)],
           "knob_px": int(round(22 * PX * 2 / 0.92)), "knob_angles": [-135 + 270 * f / 63 for f in range(64)],
           "lever": [int(4.0 * PX * 2), int(5.0 * PX * 2)], "button_px": int(7 * PX * 2)}
    for t in [m["type"] for m in mods] + ["blank", "blank1", "blank2"]:   # three wirings for the empty case, so neighbours differ
        empty = t.startswith("blank")
        if not empty and getattr(PACK, "card_style", lambda t: getattr(PACK, "CARD_STYLE", None))(t) == "moog":
            continue                    # (drawn whole by its pack: nothing to render)
        units, items = (1, []) if empty else CARDS[t]
        colour = None if empty else studio_card(t)
        w2 = int(units * UNIT * 2)
        if colour:
            ink = studio.card(items, units, shown_name(t), brand(t), descr(t), colour, True, int(units * UNIT), CARD_H, PX, printed=True)
        else:
            ink = panel_art("" if empty else t, items, ink=True, units=units)
        name = "ink_%s.png" % t.lower().replace("-", "").replace(" ", "")
        ink.save(os.path.join(d, name))
        p = {"type": t, "ink": name, "w": w2, "h": CARD_H * 2, "jacks": [], "slots": [], "switches": [], "leds": [], "wells": [],
             "screws": [[x * PX * 2, y * PX * 2] for x, y in ([] if empty else screws(units, t))]}
        if colour:
            p["look"], p["screw_r"] = "studio", studio.SCREW_R * PX * 2
        for i in items:
            k = i["kind"]
            if k == "jack":
                p["jacks"].append([i["x"] * PX * 2, i["y"] * PX * 2, 1 if i["big"] else 0])
            elif k == "slider":
                p["slots"].append([i["x"] * PX * 2, i["y0"] * PX * 2, i["y1"] * PX * 2, 3.0 * PX * 2])
            elif k == "switch":
                w, h = switch_size(len(i["values"]), i["orient"])
                p["switches"].append([i["x"] * PX * 2, i["y"] * PX * 2, w * 2, h * 2])
            elif k == "led":
                p["leds"].append([i["x"] * PX * 2, i["y"] * PX * 2] + list(i["colour"]))
            elif k == "button":
                p["wells"].append([i["x"] * PX * 2, i["y"] * PX * 2, 7.8 * PX * 2])
        job["panels"].append(p)
    # the bottom row
    panel_art("STRIP", STRIP, ink=True, units=PAGE_W / UNIT).save(os.path.join(d, "ink_strip.png"))
    p = {"type": "strip", "ink": "ink_strip.png", "w": PAGE_W * 2, "h": STRIP_H * 2, "jacks": [], "slots": [], "switches": [], "leds": [], "wells": [], "screws": []}
    for i in STRIP:
        if i["kind"] == "jack" and i["name"] != "MONO":
            p["jacks"].append([i["x"] * PX * 2, i["y"] * PX * 2, 0])
        elif i["kind"] == "slider":
            p["switches"].append([(i["x0"] + i["x1"]) * PX, i["y"] * PX * 2, (i["x1"] - i["x0"]) * PX * 2, 1.6 * PX * 2])
        elif i["kind"] == "led":
            p["leds"].append([i["x"] * PX * 2, i["y"] * PX * 2] + list(i["colour"]))
    p["switches"].append([(BAR_X + SLOTS * BAR_W / 2) * 2, (BAR_Y - STRIP_Y + BAR_H / 2) * 2, (SLOTS * BAR_W + 6) * 2, (BAR_H + 4) * 2])
    if not getattr(PACK, "UI_KIT", False):
        p["leds"].append([CABLES_LAMP[0] * 2, CABLES_LAMP[1] * 2, 220, 30, 30])
    job["panels"].append(p)
    ui_job(job, d, len(picker_menu([m["type"] for m in mods])))
    json.dump(job, open(os.path.join(d, "layout.json"), "w"), indent=1)
    print("blender job written:", len(job["panels"]), "panels")

def rendered(name):
    f = os.path.join(RENDER, name)
    return Image.open(f).convert("RGBA") if os.path.exists(f) else None

def unhaze(im, floor=16, feather=5):
    """A part rendered over the shadow catcher: the faint veil the catcher leaves over the whole frame (it showed as a square round
    the knobs) is taken off the alpha, and what is left fades out before the frame's edge."""
    r, g, b, a = im.convert("RGBA").split()
    a = a.point(lambda v: 0 if v <= floor else int((v - floor) * 255 / (255 - floor)))
    w, h = im.size
    ramp = Image.new("L", (w, h), 0)
    d = ImageDraw.Draw(ramp)
    for n in range(feather + 1):
        d.rectangle((n, n, w - 1 - n, h - 1 - n), fill=int(255 * n / feather))
    soft = ImageChops.multiply(a, ramp)
    a = Image.composite(a, soft, a.point(lambda v: 255 if v > 170 else 0))      # (the part itself is left alone)
    return Image.merge("RGBA", (r, g, b, a))

def lamp_strip(colour):
    """A lit lamp over the rendered dark lens: two frames, nothing and lit (the dome, its hot spot and the glow on the panel)."""
    S, ss = CELL_PNG, 4
    glow = Image.new("L", (S * ss, S * ss), 0)
    m = S * ss / 2
    ImageDraw.Draw(glow).ellipse((m - 9 * ss, m - 9 * ss, m + 9 * ss, m + 9 * ss), fill=150)
    glow = glow.filter(ImageFilter.GaussianBlur(6 * ss))
    hot = tuple(min(255, int(c * 1.15) + 25) for c in colour)
    lit = Image.new("RGBA", (S * ss, S * ss), hot + (0,))
    lit.putalpha(glow)
    d = ImageDraw.Draw(lit)
    r = 1.45 * PX * ss
    for n in range(int(r), 0, -1):
        t = 1 - n / r
        d.ellipse((m - n, m - n, m + n, m + n), fill=tuple(min(255, int(c * (0.9 + 0.35 * t) + 150 * t ** 2)) for c in colour) + (255,))
    d.ellipse((m - r * 0.55, m - r * 0.6, m - r * 0.05, m - r * 0.15), fill=(255, 255, 255, 210))
    strip = Image.new("RGBA", (S, S * 2), (0, 0, 0, 0))
    strip.alpha_composite(lit.resize((S, S), Image.LANCZOS), (0, S))
    return strip

DIM_A = 170                        # Patch Mode's dimming

def dim_mask(t, units):
    """A card's Patch Mode cover: dark, with a hole at each jack and the printing that names it (so they read as the only live
    things): the jack's own label, and any text printed just above or below it."""
    w = int(units * UNIT)
    ss = 2
    im = Image.new("L", (w * ss, CARD_H * ss), DIM_A)
    d = ImageDraw.Draw(im)
    items = CARDS[t][1]
    jacks = [i for i in items if i["kind"] == "jack"]
    def hole(cx, cy, tw, th):
        d.rounded_rectangle(((cx - tw / 2) * PX * ss, (cy - th / 2) * PX * ss, (cx + tw / 2) * PX * ss, (cy + th / 2) * PX * ss), 2 * ss, fill=0)
    for i in jacks:
        x, y = i["x"] * PX * ss, i["y"] * PX * ss
        r = (4.2 if i.get("big") else 3.4) * PX * 1.4 * ss
        d.ellipse((x - r, y - r, x + r, y + r), fill=0)
        if i.get("label"):
            size = 2.4
            hole(i["x"], i["y"] + (6.2 if i.get("lpos") == "below" else -6.2), len(str(i["label"])) * size * 0.62 + 2.0, size * 1.5)
    for i in items:
        if i["kind"] != "text" or i.get("pill"):
            continue
        near = [j for j in jacks if abs(j["x"] - i["x"]) < 9.0 and 0 < abs(j["y"] - i["y"]) < 10.5]
        if near:
            size = i.get("size", 2.6)
            tw = len(str(i["text"])) * size * 0.62 + 2.0
            cx = i["x"] + (tw / 2 - 1.0 if i.get("align") == "l" else -tw / 2 + 1.0 if i.get("align") == "r" else 0)
            hole(cx, i["y"], tw, size * 1.5)
    im = im.filter(ImageFilter.GaussianBlur(1.5 * ss)).resize((w, CARD_H), Image.LANCZOS)
    out = Image.new("RGBA", (w, CARD_H), (0, 0, 0, 0))
    out.putalpha(im)
    return out

# ---- jack film strip (plug with tail per colour and direction, plain, stacked, hover, selected) ------------------------------
def plug(d, cx, cy, dia, colour, ss=4):
    r = dia / 2
    for i in range(int(r * ss), 0, -1):
        t = i / (r * ss)
        k = 0.55 + 0.45 * (1 - t) ** 0.6
        d.ellipse((cx - i, cy - i, cx + i, cy + i), fill=tuple(min(255, int(v * k + 18 * (1 - t))) for v in colour) + (255,))
    d.ellipse((cx - r * ss, cy - r * ss, cx + r * ss, cy + r * ss), outline=(0, 0, 0, 200), width=ss)
    ri = r * 0.45 * ss
    d.ellipse((cx - ri, cy - ri, cx + ri, cy + ri), outline=tuple(int(v * 0.45) for v in colour) + (255,), width=ss)

def tail(d, m, angle, dia, colour, ss=4):
    reach = BOX / 2 - 5
    ux, uy = math.cos(angle), math.sin(angle)
    droop = 4.0 * (1 - max(0.0, -uy) * 0.5)
    c = (m + ux * reach * 0.62 * ss, m + uy * reach * 0.62 * ss)
    e = (m + ux * reach * ss, min(m + (BOX / 2 - 3) * ss, m + (uy * reach + droop) * ss))
    pts = [((1 - t) ** 2 * m + 2 * t * (1 - t) * c[0] + t * t * e[0], (1 - t) ** 2 * m + 2 * t * (1 - t) * c[1] + t * t * e[1])
           for t in (i / 24 for i in range(25))]
    w = dia * 0.30
    for col, k in ((tuple(int(v * 0.45) for v in colour), 1.0), (colour, 0.6), (tuple(min(255, v + 60) for v in colour), 0.18)):
        rr = w * k * ss / 2
        d.line(pts, fill=col + (255,), width=max(1, int(2 * rr)), joint="curve")
        d.ellipse((e[0] - rr, e[1] - rr, e[0] + rr, e[1] + rr), fill=col + (255,))

def plug_render(name):
    im = rendered(name + ".png")
    if im is None:
        return None
    im = unhaze(im.resize((BOX, BOX), Image.LANCZOS), 18, 3)
    fade = Image.new("L", (BOX * 2, BOX * 2), 0)       # the lead fades out towards the frame's edge
    d = ImageDraw.Draw(fade)
    for n in range(BOX - 1, 0, -1):
        d.ellipse((BOX - n, BOX - n, BOX + n, BOX + n), fill=int(255 * min(1.0, max(0.0, (BOX - 1 - n) / 16))))
    im.putalpha(ImageChops.multiply(im.split()[-1], fade.resize((BOX, BOX), Image.LANCZOS)))
    return im

def jack_strip(dia):
    ss = 4
    strip = Image.new("RGBA", (BOX, BOX * NFR), (0, 0, 0, 0))
    def put(index, fn):
        im = Image.new("RGBA", (BOX * ss, BOX * ss), (0, 0, 0, 0))
        fn(ImageDraw.Draw(im), BOX * ss / 2)
        strip.alpha_composite(im.resize((BOX, BOX), Image.LANCZOS), (0, BOX * index))
    def real(name, index):          # the Blender render of this frame, where there is one
        im = plug_render(name)
        if im is not None:
            strip.paste(im, (0, BOX * index))
    for c, col in enumerate(COLOURS):
        for k in range(NDIR):
            put(FR_SINGLE + c * NDIR + k, lambda d, m, a=2 * math.pi * k / NDIR, col=col: (tail(d, m, a, dia, col), plug(d, m, m, dia, col)))
            real("plug%d_%02d" % (c, k), FR_SINGLE + c * NDIR + k)
        put(FR_PLAIN + c, lambda d, m, col=col: plug(d, m, m, dia, col))
        real("plug%d_plain" % c, FR_PLAIN + c)
        def stack(d, m, col=col, with_tail=True):
            if with_tail:
                tail(d, m, math.pi / 2, dia, col)
            plug(d, m + dia * 0.12 * ss, m + dia * 0.12 * ss, dia, (60, 60, 64))
            plug(d, m - dia * 0.05 * ss, m - dia * 0.05 * ss, dia * 0.9, col)
        put(FR_STACK + c, stack)
        put(FR_STACKP + c, lambda d, m, col=col: stack(d, m, col, False))
        real("plug%d_stack" % c, FR_STACK + c)
        real("plug%d_stackp" % c, FR_STACKP + c)
    def ring(colour):
        def fn(d, m):
            r = dia * 0.66 * ss
            d.ellipse((m - r, m - r, m + r, m + r), outline=colour, width=3 * ss)
        return fn
    put(FR_HOVER, ring((255, 220, 40, 255)))
    for c, col in enumerate(COLOURS):                      # the picked jack and the jacks it can go to wear the new cable's colour
        put(FR_SEL + c, lambda d, m, col=col: ring(tuple(min(255, int(v * 1.1) + 20) for v in col[:3]) + (255,))(d, m))
    def dashed(d, m, colour=(255, 255, 255, 235), n=12):
        r = dia * 0.66 * ss
        for k in range(n):
            a0 = 360.0 * k / n
            d.arc((m - r, m - r, m + r, m + r), a0, a0 + 360.0 / n * 0.55, fill=colour, width=int(2.5 * ss))
    for c, col in enumerate(COLOURS):                      # the ring wears the colour of the cable being made
        put(FR_CAN + c, lambda d, m, col=col: dashed(d, m, tuple(min(255, int(v * 1.1) + 20) for v in col[:3]) + (240,)))
    return strip

def dot(dia, colour):
    ss = 4
    im = Image.new("RGBA", (int(dia * ss) + 4, int(dia * ss) + 4), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    m = im.width / 2
    for i in range(int(dia * ss / 2), 0, -1):
        t = i / (dia * ss / 2)
        d.ellipse((m - i, m - i, m + i, m + i), fill=tuple(int(v * (0.5 + 0.5 * (1 - t) ** 0.5)) for v in colour) + (255,))
    return im.resize((int(dia) + 1, int(dia) + 1), Image.LANCZOS)

def cord(dia, colour):
    """One link of a full cable: a flat disc, so that links closer than their width run together into a solid cord."""
    ss = 8
    im = Image.new("RGBA", (dia * ss, dia * ss), (0, 0, 0, 0))
    ImageDraw.Draw(im).ellipse((ss // 2, ss // 2, dia * ss - ss // 2, dia * ss - ss // 2), fill=tuple(int(v * 0.92) for v in colour) + (255,))
    return im.resize((dia, dia), Image.LANCZOS)

def tag_img(n):
    """A cable's number, worn by both its ends."""
    w, h, ss = 20, 16, 4
    im = Image.new("RGBA", (w * ss, h * ss), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.rounded_rectangle((ss, ss, (w - 1) * ss, (h - 1) * ss), 7 * ss, fill=(238, 238, 232, 255), outline=(8, 8, 9, 255), width=ss * 3 // 2)
    f = draw.font(13 * ss)
    s = str(n)
    box = d.textbbox((0, 0), s, font=f)
    d.text(((w * ss - (box[2] - box[0])) / 2 - box[0], (h * ss - (box[3] - box[1])) / 2 - box[1]), s, font=f, fill=(12, 12, 14, 255))
    return im.resize((w, h), Image.LANCZOS)

def button_img(text, w, h, on):
    from PIL import ImageFont
    im = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.rounded_rectangle((1, 1, w - 2, h - 2), 6, fill=(230, 120, 30, 255) if on else (58, 58, 62, 255), outline=(200, 200, 200, 255))
    size = int(h * 0.42)
    while size > 8 and d.textlength(text, font=draw.font(size)) > w - 10:
        size -= 1
    f = draw.font(size)
    tw = d.textlength(text, font=f)
    d.text(((w - tw) / 2, (h - size * 1.2) / 2), text, font=f, fill=(0, 0, 0, 255) if on else (230, 230, 230, 255))
    return im

# ---- TUI.json helpers (as spike/tools/make_spike.py; key order matters) --------------------------------------------------------
from compose_skin import B_, entry, bg, component, act, image, xypad, button, label
import compose_skin
import stamps

DEFS = {}
def strip_def(strip, w, h, frames, orient="Vertical"):
    key = "ctl_" + os.path.splitext(strip)[0]
    if key not in DEFS:
        DEFS[key] = component([entry("strip", "Knob", {"version": 3, "knobType": "FilmStrip", "filmStrip": strip, "numFrames": frames,
                                                         "invert": False, "dragOrientation": orient, "handleName": "Data"}, B_(0, 0, w, h))],
                              actions=[act("Mouse Down", "Q-Link"), act("Double Click", "Show Overlay", extra="knob overlay")])
    return key
def control(key_def, handle, b, ind):
    e = entry(handle, key_def, {"version": 1, "handleName": "Data"}, b, ind, focus="Yes")
    e["handle remapping"]["map"] = [{"key": "Data", "value": handle}]
    return e

def save(im, name):
    im.save(os.path.join(OUT, name), optimize=True)
    return name

# ---- the interface in the synth's own materials: cream push caps (after the 191J's POWER button), printed plates, lamps --------
UI_CAPS = [("nav", 44, 52), ("cables", 80, 38), ("wide", 200, 62), ("third", 150, 62), ("small", 112, 62), ("key", 100, 84),
           ("keyspace", 330, 84), ("keyshift", 220, 84), ("keyend", 320, 84), ("keydel", 100, 84), ("x", 60, 40), ("sub", 133, 46)]
UI_TILE = ("tile", 280, getattr(PACK, "PICK_TILE_H", 108))     # (a pack with many modules: lower tiles, five rows)
AMBER, GREEN, RED = (255, 160, 30), (40, 200, 60), (220, 30, 30)
CABLES_LAMP = (1221, 11)              # in the bottom row
CABLES_W = 80
CABLES_X = CABLES_LAMP[0] - CABLES_W // 2
SET = dict(rows=8, rx=668, rw=578, ry=148, rh=44, by=520)
PICK_COLS, PICK_GAP = 4, 10

PG_COLS, PG_ROWS, PG_TOP = 4, 3, 164           # the paged picker: tiles under the title and two rows of filters

def paged_geom():
    pw = PG_COLS * UI_TILE[1] + (PG_COLS + 1) * PICK_GAP + 24
    ph = PG_TOP + PG_ROWS * (UI_TILE[2] + PICK_GAP) + 62
    return pw, ph, (PAGE_W - pw) // 2, max(2, (CARD_H - ph) // 2)

def picker_geom(n_opts):
    rows = (n_opts + PICK_COLS - 1) // PICK_COLS
    tw, th = UI_TILE[1], UI_TILE[2]
    pw, ph = PICK_COLS * tw + (PICK_COLS + 1) * PICK_GAP + 24, rows * th + (rows + 1) * PICK_GAP + 76
    return pw, ph, (PAGE_W - pw) // 2, max(2, (CARD_H - ph) // 2)

def ui_panels(n_opts):
    """{name: (w, h, texts [(kind, text, x, y, size, align)], lamps [(x, y, colour)], windows [(x, y, w, h)], screws)} in skin px"""
    corner = lambda w, h: [(20, 20), (w - 20, 20), (20, h - 20), (w - 20, h - 20)]
    s = dict(texts=[("brand", PACK.NAME, 52, 30, 17, "l"), ("title", "SETTINGS", 170, 28, 30, "l"), ("rule", "", 36, 56, PAGE_W - 36, "")],
             lamps=[], windows=[], screws=corner(PAGE_W, PAGE_H))
    T = s["texts"]
    T += [("pill", "PATCH MODE", 308, 92, 17, "c"), ("text", "EVERY CABLE IN FULL, PANELS DIMMED, JACKS LIT", 308, 218, 13, "c"),
          ("pill", "PATCHING", 308, 270, 17, "c"), ("text", "DRAG A PLUG, TAP TWO JACKS, OR BOTH", 308, 394, 13, "c"),
          ("pill", "CASE", 160, 446, 17, "c"), ("text", "PULLS EVERY CABLE OUT", 160, 570, 13, "c"),
          ("pill", "Q-LINKS", 460, 446, 17, "c"), ("text", "NUMBERS ON THE CONTROLS", 460, 570, 13, "c"),
          ("pill", "PRESETS", 940, 90, 17, "c"), ("vline", "", 616, 74, 600, "")]
    s["lamps"] += [(308, 128, RED), (460, 476, RED)] + [(x, 306, GREEN) for x in (133, 308, 483)]
    s["windows"].append((SET["rx"], 108, SET["rw"], 30))
    for r in range(SET["rows"]):
        y = SET["ry"] + r * SET["rh"]
        s["windows"].append((SET["rx"], y, SET["rw"], 36))
        s["lamps"].append((646, y + 18, AMBER))
    k = dict(texts=[("brand", PACK.NAME, 52, 30, 17, "l"), ("title", "NAME THE PRESET", 170, 28, 28, "l"), ("rule", "", 36, 56, PAGE_W - 36, "")],
             lamps=[], windows=[(40, 70, PAGE_W - 80, 60)], screws=corner(PAGE_W, PAGE_H))
    pw, ph, _, _ = paged_geom() if PAGED else picker_geom(n_opts)
    p = dict(texts=[("brand", PACK.NAME, 44, 28, 15, "l"), ("title", "CHOOSE A MODULE", 148, 27, 22, "l"), ("rule", "", 32, 50, pw - 100, "")],
             lamps=[], windows=[], screws=corner(pw, ph))
    return {"ui_settings": (PAGE_W, PAGE_H, s), "ui_keyboard": (PAGE_W, PAGE_H, k), "ui_picker": (pw, ph, p)}

def ui_ink(w, h, d, ink=True):
    S = draw.SS
    im = Image.new("RGBA", (w * S, h * S), (0, 0, 0, 0) if ink else draw.PANEL + (255,))
    for kind, text, x, y, size, align in d["texts"]:
        if kind == "rule":
            draw.line(im, x * S, y * S, size * S, y * S, 2.5 * S)
        elif kind == "vline":
            draw.line(im, x * S, y * S, x * S, size * S, 2.0 * S)
        elif kind == "pill":
            draw.pill(im, text, x * S, y * S, size * S)
        else:
            draw.text(im, text, x * S, y * S, size * S, align=align or "c", squeeze=0.86 if kind != "text" else 0.9)
    if not ink:
        dd = ImageDraw.Draw(im)
        for x, y, ww, hh in d["windows"]:
            dd.rounded_rectangle((x * S, y * S, (x + ww) * S, (y + hh) * S), 5 * S, fill=(12, 12, 14, 255))
        for x, y, _ in d["lamps"]:
            draw.led(im, x * S, y * S, 6 * S, (90, 70, 50))
    return im.resize((w * 2, h * 2) if ink else (w, h), Image.LANCZOS)

def ui_job(job, d, n_opts):
    for name, (w, h, spec) in ui_panels(n_opts).items():
        ui_ink(w, h, spec).save(os.path.join(d, "ink_%s.png" % name))
        job["panels"].append({"type": name, "ink": "ink_%s.png" % name, "w": w * 2, "h": h * 2, "jacks": [], "slots": [], "wells": [],
                              "switches": [[(x + ww / 2) * 2, (y + hh / 2) * 2, ww * 2, hh * 2] for x, y, ww, hh in spec["windows"]],
                              "leds": [[x * 2, y * 2] + list(c) for x, y, c in spec["lamps"]], "screws": [[x * 2, y * 2] for x, y in spec["screws"]]})
    job["ui"] = [{"name": n, "w": w * 2, "h": h * 2} for n, w, h in UI_CAPS + [UI_TILE]]

def ui_panel(name, n_opts):
    w, h, spec = ui_panels(n_opts)[name]
    if getattr(PACK, "UI_KIT", False) and name in ("ui_keyboard", "ui_picker"):
        return settings_page.panel(name, w, h, PACK.NAME)
    if THEME:
        return studio.page(w, h, spec, PACK.NAME)
    r = rendered("bg_%s.png" % name)
    return r.resize((w, h), Image.LANCZOS).convert("RGB") if r is not None else ui_ink(w, h, spec, ink=False).convert("RGB")

def cap_image(kind, text="", down=False, red=False, size=None, classic=False):
    """A push cap with its legend: the theme's, else (or classic) the Blender render (centum.py ui), else drawn."""
    w, h = next((w, h) for n, w, h in UI_CAPS + [UI_TILE] if n == kind)
    if getattr(PACK, "UI_KIT", False) and not classic and kind in uikit.KEY_KINDS:
        return uikit.cap(kind, w, h, text, down, red, size)
    if THEME and not classic:
        return studio.cap(kind, w, h, text, down, red, size)
    r = rendered("ui_%s_%s.png" % (kind, "down" if down else "up"))
    if r is not None:
        im = unhaze(r.resize((w, h), Image.LANCZOS), 18, 3)
    else:
        im = Image.new("RGBA", (w, h), (0, 0, 0, 0))
        ImageDraw.Draw(im).rounded_rectangle((3, 3, w - 4, h - 4), 6, fill=((120, 122, 128, 255) if down else (96, 98, 106, 255)) if kind == "tile"
                                             else ((196, 190, 168, 255) if down else (226, 221, 200, 255)), outline=(20, 20, 20, 255), width=2)
    if red:
        tint = Image.new("RGBA", im.size, (200, 40, 30, 255))
        shade = ImageChops.multiply(im.convert("RGB"), tint.convert("RGB")).convert("RGBA")
        face = Image.new("L", im.size, 0)
        ImageDraw.Draw(face).rounded_rectangle((7, 7, w - 8, h - 8), 5, fill=235)
        shade.putalpha(im.split()[-1])
        im.paste(shade, (0, 0), ImageChops.multiply(face, im.split()[-1]))
    if text:
        S = 4
        t = Image.new("RGBA", (w * S, h * S), (0, 0, 0, 0))
        size = size or (30 if kind.startswith("key") and len(text) == 1 else min(21, int(h * 0.40)))
        while size > 9 and ImageDraw.Draw(t).textlength(text, font=draw.font(int(size * S * 1.12))) * 0.9 > (w - 24) * S:
            size -= 1
        draw.text(t, text, w * S / 2, (h / 2 + (2 if down else 0)) * S, size * S * 1.12, squeeze=0.9,
                  colour=(236, 236, 230) if (red or kind == "tile") else (28, 27, 24))
        im.alpha_composite(t.resize((w, h), Image.LANCZOS))
    return im

def cap_files(key, kind, text, red=False, size=None, classic=False):
    return (save(cap_image(kind, text, True, red, size, classic), "ui_%s_down.png" % key), save(cap_image(kind, text, False, red, size, classic), "ui_%s_up.png" % key))

# ---- the module picker (drawn: MPC's MenuOverlay shows no items for a VST2 parameter, NOTES 2026-09-24) ----------------------------
def picker_menu(types):
    """The picker's tiles: Empty, then a tile per module; a single version shares its dual's tile if both are there."""
    return ["Empty"] + [t for t in types if shown_name(t) == t or shown_name(t) not in types]

PICKER_STORE = {}

def slug(t):
    return "".join(c if c.isalnum() else "_" for c in t.lower())

def paged_picker(types, P, files, subs, plates, mods):
    """The combined rack's picker: filters (all, a family, a type) and pages, all static: pk_view is the page shown (0: closed;
    the plugin opens it with ui_open), set by the filter, arrow and close buttons; a module's button sets pk_pick. Its widgets
    come from compose_skin.picker (as on the device); here its images, for every module and filter, and the store's part."""
    info = {m["type"]: m for m in mods}
    families = list(dict.fromkeys(brand(m["type"]) for m in mods))
    labels = ["ALL"] + families + [c.upper() for c in CATEGORIES]
    pw, ph, px0, py0 = paged_geom()
    panel = ui_panel("ui_picker", 0).convert("RGBA")
    ImageDraw.Draw(panel).rectangle((0, 0, pw - 1, ph - 1), outline=(6, 6, 7, 255), width=4)
    pfile = save(panel.convert("RGB"), "picker.png")
    clear = save(Image.new("RGBA", (8, 8), (255, 255, 255, 3)), "clear.png")
    sw, sh = next((w, h) for n, w, h in UI_CAPS if n == "sub")
    def chip(name, on):
        im = cap_image("sub", name, on, not THEME and on, 13)
        if THEME and name.lower() in studio.TYPE and not getattr(PACK, "UI_KIT", False):
            ImageDraw.Draw(im).rectangle((14, sh - 9, sw - 15, sh - 7), fill=studio.TYPE[name.lower()] + (255,))
        return save(im, "ui_chip_%s_%s.png" % (slug(name), "on" if on else "off"))
    chips = {name: (chip(name, True), chip(name, False)) for name in labels}
    arrows = {k: cap_files("pk_" + k, "sub", t, size=18) for k, t in (("prev", "< PREV"), ("next", "NEXT >"))}
    xon, xoff = cap_files("pick_x", "x", "X", red=True)
    less, more = (cap_files("pk_" + k, "sub", t, size=22) for k, t in (("less", "<"), ("more", ">")))     # the series chips' arrows
    S = {"views": PK_VIEWS, "categories": list(CATEGORIES), "singles": list(SINGLES),
         "handles": {"pk_view": P["pk_view"], "pk_pick": P["pk_pick"]},
         "geom": dict(pw=pw, ph=ph, px0=px0, py0=py0, sw=sw, sh=sh, tw=UI_TILE[1], th=UI_TILE[2], cols=PG_COLS, rows=PG_ROWS, top=PG_TOP, gap=PICK_GAP),
         "images": {"panel": pfile, "clear": clear, "chip": chips, "prev": arrows["prev"], "next": arrows["next"], "x": (xon, xoff), "less": less, "more": more,
                    "tile": files, "plate": plates, "sub": subs},
         "modules": {t: dict(family=brand(t), categories=info[t]["categories"], shown=shown_name(t), id=info[t]["id"], **page_info(t, info[t])) for t in info}}
    PICKER_STORE.clear()
    PICKER_STORE.update(S)
    return compose_skin.picker(types, S)

def picker_layer(types, P, units, lamp, mods=()):
    opts = ["Empty"] + types                          # a button's id is its place among the view parameter's choices
    nview = len(menus(types)[1])
    menu = picker_menu([t for t in types if t])       # one tile each
    pw, ph, px0, py0 = picker_geom(len(menu))
    panel = ui_panel("ui_picker", len(menu)).convert("RGBA")
    ImageDraw.Draw(panel).rectangle((0, 0, pw - 1, ph - 1), outline=(6, 6, 7, 255), width=4)
    pfile = save(panel.convert("RGB"), "picker.png")
    tw, th = UI_TILE[1], UI_TILE[2]
    sw, sh = next((w, h) for n, w, h in UI_CAPS if n == "sub")
    def size_of(t):
        u = units[t]
        return "HALF UNIT" if u == 0.5 else "%s UNIT%s" % ("%g" % u if u != 1.5 else "1 1/2", "S" if u > 1 else "")
    # In a themed (combined) rack a module's tile wears its family's looks (pack.py picker_style): "100m", the family plugin's own
    # tile and buttons; a function, the family's own drawing; None (and the Empty tile), the theme's.
    style = lambda name: getattr(PACK, "picker_style", lambda t: None)(name) if THEME else None
    def tile(name, on, dual):
        s = style(name)
        if s == "100m" or not THEME:
            return tile_art(name, on, dual)
        if callable(s):
            m = next(m for m in mods if m["type"] == name)
            return s((tw, th), name, descr(name), size_of(name), studio.TYPE[m["categories"][0]], on)
        with studio.type_face():
            im = tile_art(name, on, dual)
        m = next((m for m in mods if m["type"] == name), None)
        if m:                                             # the type colour along the top, as on a studio card
            ImageDraw.Draw(im).rectangle((10, 3, tw - 11, 8), fill=studio.TYPE[m["categories"][0]] + (255,))
        return im
    def tile_art(name, on, dual):
        classic = style(name) == "100m"
        im = cap_image("tile", down=on, classic=classic)
        S = 3
        t = Image.new("RGBA", (im.width * S, im.height * S), (0, 0, 0, 0))
        ink = (255, 255, 255) if THEME and not classic else (255, 190, 80) if on else (236, 236, 230)
        if dual:
            draw.text(t, name, 18 * S, 31 * S, 32 * S, align="l", colour=ink)
            x = 18 + draw.width(name, 32, 0.86) + 12
            d = descr(name).replace("DUAL ", "")
            size = 15
            while size > 10 and draw.width(d, size, 0.86) > im.width - x - 16:
                size -= 1
            draw.text(t, d, x * S, 33 * S, size * S, align="l", colour=ink)
        else:
            draw.text(t, name.upper(), 20 * S, 40 * S, 34 * S, align="l", colour=ink)
            draw.text(t, (descr(name) if name in units else "NOTHING IN THIS SLOT"), 20 * S, 78 * S, 17 * S, align="l", colour=ink)
            if name in units:
                u = size_of(name)
                draw.text(t, u, (im.width - 20 - draw.width(u, 14, 0.86)) * S, 34 * S, 14 * S, align="l", colour=ink)
        im.alpha_composite(t.resize(im.size, Image.LANCZOS))
        if classic:                                       # a lamp in the module type's colour, in the panel's manner
            kinds = {m["type"]: m["categories"][0] for m in mods}
            if name in kinds:
                big = Image.new("RGBA", (96, 96), (0, 0, 0, 0))
                draw.led(big, 48, 48, 22, studio.TYPE[kinds[name]], on=True)
                im.alpha_composite(big.resize((28, 28), Image.LANCZOS), (im.width - 31, 0))
        return im
    files, subs, plates = {}, {}, {}
    if PAGED:                  # every module's own tile, and a plate for each pair (any set may hold either or both)
        for name in ["Empty"] + [t for t in types if t]:
            files[name] = (save(tile(name, True, False), "pick_%s_on.png" % slug(name)), save(tile(name, False, False), "pick_%s_off.png" % slug(name)))
            if name in SINGLES and name + "S" in opts:
                plates[name] = save(tile(name, False, True), "pick_%s_plate.png" % slug(name))
                for kind, t in (("DUAL", name), ("SINGLE", name + "S")):
                    label_ = "%s  %s" % (kind, "%gU" % units[t] if units[t] != 1.5 else "1.5U")
                    subs[t] = cap_files("sub_%s" % t, "sub", label_, size=15, classic=style(name) == "100m")
        return paged_picker(types, P, files, subs, plates, mods)
    for n, name in enumerate(menu):
        if name in SINGLES and name + "S" in opts:
            files[name] = save(tile(name, False, True), "pick_%d_plate.png" % n)
            for kind, t in (("DUAL", name), ("SINGLE", name + "S")):
                label_ = "%s  %s" % (kind, "%gU" % units[t] if units[t] != 1.5 else "1.5U")
                subs[t] = cap_files("sub_%s" % t, "sub", label_, size=15, classic=style(name) == "100m")
        else:
            files[name] = (save(tile(name, True, False), "pick_%d_on.png" % n), save(tile(name, False, False), "pick_%d_off.png" % n))
    xon, xoff = cap_files("pick_x", "x", "X", red=True)
    def tiles(name, x, y, ind, opts, key, handle, group, offset):
        """A module's tile (one button, or a plate with DUAL and SINGLE buttons); a button's value is its place + offset."""
        out = []
        if name in SINGLES and name + "S" in opts:
            out.append(image("pick %s %s" % (key, name), files[name], B_(x, y, tw, th), ind=ind))
            for m, t in enumerate((name, name + "S")):
                on, off = subs[t]
                out.append(button("pick %s %s" % (key, t), on, off, handle, B_(x + 6 + m * (sw + 2), y + th - sh - 6, sw, sh),
                                  opts.index(t) + offset, group, ind=ind))
        else:
            on, off = files[name]
            out.append(button("pick %s %s" % (key, name), on, off, handle, B_(x, y, tw, th), opts.index(name) + offset, group, ind=ind))
        return out
    out = []
    for k in range(COLS):
        ind = ["IndexedEnabling/%d/%d/%s" % (k + 1, COLS + 1, P["ui_open"])]
        out.append(image("picker %d" % k, pfile, B_(px0, py0, pw, ph), ind=ind))
        for n, name in enumerate(menu):
            x = px0 + 12 + PICK_GAP + (n % PICK_COLS) * (tw + PICK_GAP)
            y = py0 + 64 + PICK_GAP + (n // PICK_COLS) * (th + PICK_GAP)
            out += tiles(name, x, y, ind, opts, "%d" % k, P["v%d_module" % k], nview, 0)
        out.append(button("pick close %d" % k, xon, xoff, P["ui_open"], B_(px0 + pw - 104, py0 + 9, 60, 40), 0, COLS + 1, ind=ind))
    return out

# ---- Q-Link banks: a card's sections (its pills), or the whole card if everything fits on the 16 Q-Links ------------------------
GLYPH_NAMES = {"tri": "TRI", "saw": "SAW", "pls": "PULSE", "sin": "SINE", "zz": "TRI", "sq": "SQUARE", "up": "RAMP UP", "dn": "RAMP DN"}

def ctl_x(i):
    return i["x"]

def banks(t, names):
    """[(title, x0, x1 (mm), [16 control indices, -1 for a Q-Link left idle])] in the card's order of sections."""
    if not names:
        return []
    units, items = CARDS[t]
    w = units * UNIT / PX
    layout = PACK.qlink_layout()[t]
    spans = PACK.section_spans(t, w)
    if spans:
        pass
    elif len(layout) == 1:
        spans = [(0, w)]
    else:
        spans = [p["span"] for p in sorted((i for i in items if i["kind"] == "text" and i.get("span")), key=lambda i: i["span"][0])]
    assert len(spans) == len(layout), (t, "sections", len(spans), len(layout))
    out = []
    for (title, quads), (x0, x1) in zip(layout, spans):
        ids = []
        for q in quads:
            assert len(q) <= 4, (t, q)
            ids += [names.index(n) for n in q] + [-1] * (4 - len(q))
        while ids and ids[-1] < 0:
            ids.pop()
        out.append((title, x0, x1, ids))
    return out

BADGE_W, BADGE_H = 4.8, 3.9             # mm (22 x 18 px)

def footprint(i):
    """The room a physical part takes, mm: ("circle", x, y, r) or ("rect", x0, y0, x1, y1)."""
    k = i["kind"]
    if k == "jack": return ("circle", i["x"], i["y"], 4.2 if i["big"] else 3.4)
    if k == "knob": return ("circle", i["x"], i["y"], i["d"] / 2)
    if k == "slider": return ("rect", i["x"] - 4.45, i["y0"] + 0.3, i["x"] + 4.45, i["y1"] - 0.3)
    if k == "switch":
        w, h = (v / PX for v in switch_size(len(i["values"]), i["orient"]))
        return ("rect", i["x"] - w / 2, i["y"] - h / 2, i["x"] + w / 2, i["y"] + h / 2)
    if k == "led": return ("circle", i["x"], i["y"], 1.9)
    if k == "button": return ("circle", i["x"], i["y"], 3.9)
    return None

def candidates(i):
    x = i["x"]
    if i["kind"] == "slider":
        y0, y1 = i["y0"], i["y1"]
        return [(x - 3.4, y1 + 2.6), (x + 3.4, y1 + 2.6), (x, y1 + 2.8), (x - 3.4, y0 - 2.4), (x + 3.4, y0 - 2.4)]
    y = i["y"]
    if i["kind"] == "knob":
        r = i["d"] / 2
        q = 0.74 * (r + 4.0)
        return [(x, y + r + 2.2), (x + q, y + q), (x - q, y + q), (x + r + 3.0, y), (x - r - 3.0, y), (x - q, y - q), (x + q, y - q)]
    if i["kind"] == "button":
        return [(x - 6.5, y), (x + 6.5, y), (x, y + 6.2), (x, y - 6.2)]
    w, h = (v / PX for v in switch_size(len(i["values"]), i["orient"]))
    if i["orient"] == "h":
        return [(x, y + h / 2 + 2.3), (x, y - h / 2 - 2.3)]
    return [(x - w / 2 - 4.8, y), (x - w / 2 - 4.8, y + h / 2 - 2), (x, y + h / 2 + 2.3), (x, y - h / 2 - 2.3), (x + w / 2 + 3.2, y + h / 2 - 1),
            (x - w / 2 - 4.8, y - h / 2 + 2)]

def badge_places(t, cover=None):
    """{control name: where its Q-Link number goes (mm)}: the first place round the control that is clear of print, parts and the
    other numbers (else the least crowded)."""
    units, items = CARDS[t]
    K = PX * 2
    own = getattr(PACK, "card_art", None)
    drawn = own(t, items, units, PX) if own else None
    if drawn is not None:            # a pack that draws its cards whole
        taken = draw.print_mask(drawn.convert("L").resize((drawn.width * 2, drawn.height * 2)))
    else:
        taken = panel_art(t, items, ink=True, units=units).split()[-1].point(lambda v: 255 if v > 90 else 0)
    d = ImageDraw.Draw(taken)
    for i in items:
        f = footprint(i)
        if f and f[0] == "circle": d.ellipse(((f[1] - f[3]) * K, (f[2] - f[3]) * K, (f[1] + f[3]) * K, (f[2] + f[3]) * K), fill=255)
        elif f: d.rectangle(tuple(v * K for v in f[1:]), fill=255)
    for sx, sy in screws(units, t):
        d.ellipse(((sx - 2.1) * K, (sy - 2.1) * K, (sx + 2.1) * K, (sy + 2.1) * K), fill=255)
    if cover:                             # (a number under a moving part cannot be read: those pixels count several times)
        taken = ImageChops.lighter(taken, cover)
        d = ImageDraw.Draw(taken)
    out, wmm, hmm = {}, units * UNIT / PX, CARD_H / PX
    for i in items:
        if i["kind"] not in ("slider", "knob", "switch", "button"):
            continue
        best = None
        spots = candidates(i)
        spots += [(x + dx, y + dy) for dx, dy in ((0, 1.1), (0, 2.2), (-1.2, 1.1), (1.2, 1.1), (0, -1.1), (-1.8, 0), (1.8, 0), (0, 3.3)) for x, y in spots]
        for x, y in spots:
            if not (BADGE_W / 2 < x < wmm - BADGE_W / 2 and 11.0 < y < hmm - BADGE_H / 2):
                continue
            box = [int((x - BADGE_W / 2) * K), int((y - BADGE_H / 2) * K), int((x + BADGE_W / 2) * K), int((y + BADGE_H / 2) * K)]
            n = taken.crop(box).histogram()[255] + (4 * cover.crop(box).histogram()[255] if cover else 0)
            if best is None or n < best[0]:
                best = (n, x, y, box)
            if n == 0:
                break
        out[i["name"]] = (best[1], best[2], best[0])
        d.rectangle(best[3], fill=255)
    return out

def step_labels(i, steps):
    if steps <= 1:
        return ""
    if i["kind"] == "switch":
        out = []
        for v in range(steps):
            s = i["labels"][i["values"].index(v)]
            out.append(GLYPH_NAMES.get(s[1:], s) if s.startswith("@") else s.lstrip("#").replace("\n", " "))
        return "|".join(out)
    if i.get("marks") and len(i["marks"]) == steps and None not in i["marks"]:
        return "|".join(GLYPH_NAMES.get(m[1:], m) if m.startswith("@") else m for m in i["marks"])
    first = i["first"] if "first" in i else -(steps // 2) if i["name"] == "TRANSPOSE" else 0
    return "|".join(("+%d" % v if v > 0 and first < 0 else str(v)) for v in range(first, first + steps))

def qlink(i):
    """The Q-Link for the plugin's i-th (badge i + 1). The 4 x 4 grid is numbered from the bottom row up, and its banks with
    RowTopDown are the rows from the top (A = Q-Links 13-16): so badges 1-4 are bank A / the top row, 5-8 bank B, and so on."""
    return 13 - 4 * (i // 4) + i % 4

def qname(n, t=""):
    n = PACK.short_control(n, t)
    for a, b in (("INTENSITY", "INT"), ("BAND WIDTH", "WIDTH"), ("GATE DELAY", "G.DLY"), ("FREQUENCY", "FREQ"), ("OUTPUT", "OUT"), ("STANDARD", "STD")):
        if len(n) > 15:
            n = n.replace(a, b)
    return n[:15]

def badge_img(n, colour):
    im = Image.new("RGBA", (22 * 4, 18 * 4), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.rounded_rectangle((2, 2, 22 * 4 - 3, 18 * 4 - 3), 18, fill=colour + (255,), outline=(10, 10, 10, 255), width=5)
    f = draw.font(52)
    s = str(n)
    d.text(((22 * 4 - d.textlength(s, font=f)) / 2, 6), s, font=f, fill=(10, 10, 10, 255))
    return im.resize((22, 18), Image.LANCZOS)

# ---- the SETTINGS tab: the settings on the left, the presets on the right, the naming keyboard over both ------------------------
def keyboard_keys():
    """[(key number, caption, cap kind, x, y)]"""
    n, kw, kh, gap, y0 = len(KB_CHARS), 100, 84, 10, 152
    rows = (("1234567890", ("DEL", n + 1, "keydel")), ("QWERTYUIOP", None), ("ASDFGHJKL", None), ("ZXCVBNM", ("SPACE", n, "keyspace")))
    out = []
    for r, (chars, extra) in enumerate(rows):
        y = y0 + r * (kh + gap)
        x = (PAGE_W - 11 * (kw + gap) + gap) // 2 + r * 24
        for c in chars:
            out.append((KB_CHARS.index(c), c, "key", x, y))
            x += kw + gap
        if extra:
            out.append((extra[1], extra[0], extra[2], x, y))
    y = y0 + 4 * (kh + gap)
    out += [(n + 2, "SHIFT", "keyshift", 40, y), (n + 3, "CANCEL", "keyend", 480, y), (n + 4, "SAVE", "keyend", PAGE_W - 360, y)]
    return out

def settings_tab(P, lamp, n_opts):
    # the two states: settings usable, or the keyboard over everything
    hide = ["IndexedEnabling/0/2/" + P["kb_open"]]
    show = ["IndexedEnabling/1/2/" + P["kb_open"]]
    if getattr(PACK, "UI_KIT", False):               # the plugins' own look (core/tools/settings_page.py)
        out = settings_page.tab(P, save, PACK.NAME, hide)
    else:
        out = [image("settings", save(ui_panel("ui_settings", n_opts), "settings.png"), B_(0, 0, PAGE_W, PAGE_H))]
        def lit(x, y, colour, ind, handle=None):
            b = B_(x - CELL_PNG / 2, y - CELL_PNG / 2, CELL_PNG, CELL_PNG)
            if handle:
                return image("lamp", lamp(colour), b, handle, 2, ind=ind)
            return image("lamp", save(lamp_strip(colour).crop((0, CELL_PNG, CELL_PNG, 2 * CELL_PNG)), "lit_%02x%02x%02x.png" % colour), b, ind=ind)
        on, off = cap_files("set_cables", "wide", "PATCH")         # (the old MAP view is Patch Mode now)
        out.append(button("set cables", on, off, P["cables"], B_(308 - 100, 144, 200, 62), 1, 1, ind=hide))
        out.append(lit(308, 128, RED, hide, P["cables"]))
        for n, (text, x) in enumerate((("BOTH", 133), ("DRAG", 308), ("TAP", 483))):
            on, off = cap_files("set_" + text.lower(), "third", text)
            out.append(button("set patching %d" % n, on, off, P["patching"], B_(x - 75, 322, 150, 62), n, 3, ind=hide))
            out.append(lit(x, 306, GREEN, hide + ["IndexedEnabling/%d/3/%s" % (n, P["patching"])]))
        on, off = cap_files("set_clear", "wide", "CLEAR", red=True)
        out.append(button("set clear", on, off, "ResetOnGestureEnd/" + P["clear"], B_(60, 490, 200, 62), 1, 1, "Hold", ind=hide))
        on, off = cap_files("set_qnums", "wide", "NUMBERS")
        out.append(button("set qnums", on, off, P["qnums"], B_(360, 490, 200, 62), 1, 1, ind=hide))
        out.append(lit(460, 476, RED, hide, P["qnums"]))
        out.append(label(P["pr_info"], B_(SET["rx"] + 14, 110, SET["rw"] - 28, 26), 17.0, ind=hide))
        clear = save(Image.new("RGBA", (SET["rw"], 36), (255, 255, 255, 3)), "pr_row_off.png")
        pick = save(Image.new("RGBA", (SET["rw"], 36), studio.ACCENT + (110,) if THEME else (240, 150, 40, 55)), "pr_row_on.png")
        for r in range(SET["rows"]):
            y = SET["ry"] + r * SET["rh"]
            out.append(label(P["pr_row%d" % r], B_(SET["rx"] + 14, y + 4, SET["rw"] - 28, 28), 20.0, "ffecece6", ind=hide))
            out.append(button("pr row %d" % r, pick, clear, P["pr_sel"], B_(SET["rx"], y, SET["rw"], 36), r + 1, SET["rows"] + 1, ind=hide))
            out.append(lit(646, y + 18, AMBER, hide + ["IndexedEnabling/%d/%d/%s" % (r + 1, SET["rows"] + 1, P["pr_sel"])]))
        for n, (text, key) in enumerate((("< PAGE", "pr_prev"), ("PAGE >", "pr_next"), ("LOAD", "pr_load"), ("SAVE", "pr_save"), ("DELETE", "pr_del"))):
            on, off = cap_files(key, "small", text, red=key == "pr_del")
            out.append(button(key, on, off, "ResetOnGestureEnd/" + P[key], B_(646 + n * 121, SET["by"], 112, 62), 1, 1, "Hold", ind=hide))
    # the keyboard
    out.append(image("keyboard", save(ui_panel("ui_keyboard", n_opts), "keyboard.png"), B_(0, 0, PAGE_W, PAGE_H), ind=show))
    out.append(label(P["kb_name"], B_(62, 80, PAGE_W - 124, 42), 30.0, ind=show))
    for k, cap, kind, x, y in keyboard_keys():
        on, off = cap_files("kb%d" % k, kind, cap, red=cap == "CANCEL")
        w, h = next((w, h) for nm, w, h in UI_CAPS if nm == kind)
        out.append(button("key %d" % k, on, off, "ResetOnGestureEnd/" + P["kb_k%02d" % k], B_(x, y, w, h), 1, 1, "Hold", ind=show))
    return out

# ---- the store: what the plugin needs to put its skin together for another set of modules (compose_skin.py) -----------------------
def page_info(t, m):
    """What the Modules page shows of a module: its full name and sentence, width, and the names of its controls, inputs and outputs."""
    import fullnames
    own = " ".join(w if w in ("VCO", "VCF", "VCA", "LFO", "CV", "EQ", "HPF", "LPF", "FM", "MIDI", "ADSR", "PWM") else w.lower() for w in m.get("descr", t).split())
    name, sentence = fullnames.FULL.get(m["id"], (own[:1].upper() + own[1:], ""))
    return dict(name=name, sentence=sentence, units=CARDS[t][0], controls=[c[0] for c in m["controls"]],
                inputs=[j[0] for j in m["jacks"] if not j[1]], outputs=[j[0] for j in m["jacks"] if j[1]])

def write_store(tui, txt, kids, layers, frags, picker, params, P, types, mine, view_menu, cell_frames, focus_lost, thumbs, groups):
    """Writes store/ (store.json, cells/) beside skins/, composes TUI.json for the full set from it, checks it equals the one
    built directly (txt), and returns the composed text."""
    d = os.path.join(GEN, "store")
    os.makedirs(os.path.join(d, "cells"), exist_ok=True)
    for f in os.listdir(os.path.join(d, "cells")):      # (a module that has left the build leaves its cell behind)
        os.remove(os.path.join(d, "cells", f))
    picker_w = {id(w) for w in picker}
    out, seen = [], set()
    for w in kids:                       # the module layers' widgets give way to a marker per layer and column
        if id(w) in picker_w:
            if "picker" not in seen:
                seen.add("picker")
                out.append(compose_skin.marker("picker"))
            continue
        out.append(w)
    # markers go where each layer's column k had its modules: after that column's fixed widgets (blank, missing, gap)
    final = []
    pos = {}                             # id(widget) -> (layer, column)
    for t, per_layer in frags.items():
        for n, per in per_layer.items():
            for k, (_, ws) in per.items():
                for w in ws:
                    pos[id(w)] = (n, k)
    placed = set()
    for w in out:
        if id(w) in pos:
            key = "%s%d" % pos[id(w)]
            if key not in placed:
                placed.add(key)
                final.append(compose_skin.marker(key))
            continue
        final.append(w)
    # a layer and column with no module widgets (a column past a wide card's reach) still needs its marker: after the last of
    # that layer's column's fixed widgets, or at the layer's start
    for n, l in layers.items():
        for k in range(COLS):
            key = "%s%d" % (n, k)
            if key in placed:
                continue
            before = None
            for kk in range(k - 1, -1, -1):
                if "%s%d" % (n, kk) in placed:
                    before = compose_skin.marker("%s%d" % (n, kk))
                    break
            ids = {id(x) for x in l}
            if before:
                at = final.index(before) + 1
            else:
                at = next((i for i, w in enumerate(final) if id(w) in ids), None)
            if at is None:     # none of the layer's widgets are there (no module of this build has any): before what is drawn next
                mine_at = next(g for g, group in enumerate(groups) if group is l)
                later = {id(x) for group in groups[mine_at + 1:] for x in group}
                at = next((i for i, w in enumerate(final) if id(w) in later), len(final))
            final.insert(at, compose_skin.marker(key))
            placed.add(key)
    template = json.loads(json.dumps(tui))
    template["pageData"]["tabs"][0]["componentDefinition"]["componentsData"] = final
    for r in template["pageData"]["replacementStrings"]:
        if r["value"] == menus(types)[0]: r["value"] = "@@SLOTMENU"
        elif r["value"] == view_menu: r["value"] = "@@VIEWMENU"
    knob_text = ('{"version":2,"version":1,%s,"overlayType":"Knob With Header","scaleType":"Linear",'
                 '"polarityType":"Unipolar","showMinusSign":true,"handleName":"Data"}' % focus_lost.replace(": ", ":").replace(", ", ","))
    menu_text = '{"version":1,"version":1,%s,"withNumbers":false,"handleName":"Data"}' % focus_lost.replace(": ", ":").replace(", ", ",")
    ttxt = compose_skin.dumps(template).replace('"__KNOB__"', knob_text).replace('"__MENU__"', menu_text)
    nview = len(view_menu)
    store_frags = {}
    for t, per_layer in frags.items():
        store_frags[t] = {}
        for n in compose_skin.LAYERS:
            col = []
            for k in range(COLS):
                ti, ws = per_layer.get(n, {}).get(k, (0, []))
                text = ",".join(compose_skin.dumps(w) for w in ws)
                tag = '"IndexedEnabling/%d/%d/' % (ti + 1, nview)
                text = text.replace(tag, '"IndexedEnabling/%s/%d/' % (compose_skin.TI, nview))
                col.append(text)
            store_frags[t][n] = col
    cells = {}
    for name, im in cell_frames.items():
        key = slug(name) if name not in ("", "?") else {"": "_empty", "?": "_missing"}[name]
        open(os.path.join(d, "cells", key + ".rgba"), "wb").write(im.tobytes())
        cells[name] = key
    S = {"version": 1, "places": len(types), "cols": COLS, "whole_wide": WHOLE_WIDE, "order": [m["type"] for m in mine],
         "modules": {m["type"]: {"id": m["id"]} for m in mine}, "template": ttxt, "frags": store_frags, "picker": PICKER_STORE,
         "cell": [CELL_PNG, BAR_H], "cells": cells}
    if PAGED:      # what packs need: where they go in the lists, the Modules page's card pictures, and which build they must be made for
        S["rank"] = {m["type"]: PACK.rank(m["type"]) for m in mine}
        S["screen"] = stamps.screen([(i, kind) for i, kind, _ in params])     # (not the choices: they name the modules)
        S["thumbs"] = thumbs
        open(os.path.join(d, "screen.txt"), "w").write(S["screen"])
        mark = compose_skin.marker("thumbs")
        for tab in template["pageData"]["tabs"]:
            kids_ = tab.get("componentDefinition", {}).get("componentsData")
            at = [i for i, w in enumerate(kids_ or []) if '"md_thumb_' in compose_skin.dumps(w)]
            if at:
                assert at == list(range(at[0], at[0] + len(mine))), "the card pictures are not together"
                kids_[at[0]:at[-1] + 1] = [mark]
                S["template"] = compose_skin.dumps(template).replace('"__KNOB__"', knob_text).replace('"__MENU__"', menu_text)
                break
        else:
            raise AssertionError("no card pictures on the Modules page")
    json.dump(S, open(os.path.join(d, "store.json"), "w"), separators=(",", ":"))
    S["dir"] = d
    composed = compose_skin.compose(S, types)
    a, b = json.loads(composed), json.loads(txt)
    if a != b:
        open(os.path.join(d, "composed.json"), "w").write(composed)
        open(os.path.join(d, "built.json"), "w").write(txt)
        raise SystemExit("the composed skin differs from the built one (store/composed.json, store/built.json)")
    print("store: %d modules, composed skin equals the built one" % len(mine))
    return composed

# ---- build ----------------------------------------------------------------------------------------------------------------------
def main():
    mods = read_modules(os.environ.get("MODULES_TXT") or os.path.join(ROOT, "build", "modules.txt"))      # (make_pack.py gives its own)
    strip_mod = mods.pop()
    assert strip_mod["type"] == "STRIP"
    if len(sys.argv) > 1 and sys.argv[1] == "blender":
        blender_job(mods)
        return
    if RACKED:
        want = os.environ.get("INSTALLED")
        mine = [m for m in mods if not want or m["id"] in want.split(",")]
    else:
        mine = mods
    if PAGED:      # the lists' order (pack.py rank): a module from a pack goes where the plugin had it before it was a pack
        mine = sorted(mine, key=lambda m: PACK.rank(m["type"]))
    nplaces = PROFILE["places"] or len(mine)
    assert len(mine) <= nplaces, "too many modules for the rack"
    for m in mine:
        assert len(m["controls"]) <= NCTL and len(m["jacks"]) <= NJACK and len(m["lamps"]) <= NLAMP, (m["type"], "is over the profile's bounds")
    places = mine + [None] * (nplaces - len(mine))
    types = [m["type"] if m else "" for m in places]
    installed = [t for t in types if t]
    slot_menu, view_menu = menus(types)
    V_MISSING, V_GAP = len(types) + 1, len(types) + 2 if WHOLE_WIDE else -1
    os.makedirs(OUT, exist_ok=True)
    os.makedirs(os.path.join(GEN, "src"), exist_ok=True)
    for f in os.listdir(OUT):
        os.remove(os.path.join(OUT, f))
    params = full_params(types)
    pid = {p[0]: n for n, p in enumerate(params)}
    P = {k: "Parameter %d" % v for k, v in pid.items()}
    print(len(params), "parameters")

    # art
    arts = {}
    def art(t, units, flat):
        own = getattr(PACK, "card_art", None)              # a pack that draws its own cards (SYS-55: tools/moog_look.py)
        got = own(t, CARDS[t][1], units, PX) if own and t in CARDS else None
        if got is not None:
            return got
        r = rendered("bg_%s.png" % t.lower().replace("-", "").replace(" ", ""))   # the Blender render (tools/blender/centum.py), else flat art
        return r.resize((int(units * UNIT), CARD_H), Image.LANCZOS).convert("RGB") if r is not None else flat()
    for m in mine:
        t = m["type"]
        card_im = art(t, CARDS[t][0], lambda t=t: panel_art(t, CARDS[t][1], units=CARDS[t][0]))
        card_im = brandmark.stamp(card_im, brand(t), PX)          # the SD88ME badge and the family's sigil
        arts[t] = save(edged(card_im), "card_%s.png" % t.lower().replace("-", "").replace(" ", ""))
    def empty(n):
        own_blank = getattr(PACK, "blank_art", None)        # a pack's own empty slot (SYS-55: a blank panel)
        got = own_blank(n, int(UNIT), CARD_H) if own_blank else None
        if got is not None:
            return got
        im = art(n, 1, lambda: panel_art("", [], units=1))
        return studio.blank(im) if THEME else im
    blanks = [save(empty(n), "card_%s.png" % n) for n in ("blank", "blank1", "blank2")]
    own_strip = getattr(PACK, "strip_art", None)            # a pack that draws its bottom row itself (SYS-55)
    r = own_strip(STRIP, PAGE_W, STRIP_H, PX, dict(
        bar=(BAR_X - 3, BAR_Y - STRIP_Y - 2, BAR_X + SLOTS * BAR_W + 3, BAR_Y - STRIP_Y + BAR_H + 2), lamp=CABLES_LAMP,
        nav=((BAR_X - 50, 7, 44, 52), (BAR_X + SLOTS * BAR_W + 6, 7, 44, 52)))) if own_strip else None
    r = r if r is not None else rendered("bg_strip.png")
    strip_art = save(r.resize((PAGE_W, STRIP_H), Image.LANCZOS).convert("RGB") if r is not None else panel_art("STRIP", STRIP, units=PAGE_W / UNIT), "strip.png")
    print("panels:", "rendered" if rendered("bg_%s.png" % mine[0]["type"].lower().replace("-", "").replace(" ", "")) is not None else "flat")
    jstrip = save(jack_strip(6.6 * PX), "jack.png")

    strips = {}
    def own_cap(t, w, h):
        """(a pack's fader cap for module t, or None; what tells its strip from another's): tools/pack.py slider_cap(t, w, h)."""
        f = getattr(PACK, "slider_cap", None)
        cap = f(t, w, h) if f else None
        return (cap.convert("RGBA"), "_" + hashlib.sha256(cap.convert("RGBA").tobytes()).hexdigest()[:6]) if cap is not None else (None, "")

    def slider_strip(t, track_px):
        own, mark = own_cap(t, int(5.6 * PX), int(4.0 * PX))
        key = ("s", track_px, mark)
        if key not in strips:
            r = rendered("cap.png")
            if own is not None:
                cap = own
                cw, ch = cap.size
            elif r is not None:   # rendered at 2x with a margin for its shadow
                cap = unhaze(r.resize((r.width // 2, r.height // 2), Image.LANCZOS))
                cw, ch = cap.size
            else:
                cw, ch = int(5.6 * PX), int(4.0 * PX)
                cap = draw.slider_cap(cw, ch)
            fh = track_px + ch
            im = Image.new("RGBA", (cw, fh * 64), (0, 0, 0, 0))
            for f in range(64):
                im.alpha_composite(cap, (0, f * fh + int(track_px * (1 - f / 63))))
            strips[key] = (save(im, "slider_%d%s.png" % (track_px, mark)), cw, fh, 64)
        return strips[key]
    def knob_strip(dmm, span=270):
        key = ("k", dmm, span)
        if key not in strips:
            dpx = int(round(dmm * PX * 0.92))
            frames = [rendered("knob_%02d.png" % f) for f in range(64)]
            if all(fr is not None for fr in frames):   # rendered for a 20 mm knob at 2x: scale to this one
                dpx = int(round(frames[0].width / 2 * dmm / 22.0))   # (the frame includes a margin for the shadow: same scale)
                frames = [unhaze(fr.resize((dpx, dpx), Image.LANCZOS)) for fr in frames]
                frames = [frames[int(round((135 - span / 2 + span * f / 63) / 270 * 63))] for f in range(64)]
            else:
                frames = [draw.knob_frame(dpx, -span / 2 + span * f / 63) for f in range(64)]
            im = Image.new("RGBA", (dpx, dpx * 64), (0, 0, 0, 0))
            for f in range(64):
                im.alpha_composite(frames[f], (0, f * dpx))
            strips[key] = (save(im, "knob_%d_%d.png" % (dpx, span)), dpx, dpx, 64)
        return strips[key]
    def switch_strip(values, orient):
        n = len(values)
        key = ("w", tuple(values), orient)
        if key not in strips:
            w, h = (int(v) for v in switch_size(n, orient))
            im = Image.new("RGBA", (w, h * n), (0, 0, 0, 0))
            lev = rendered("lever.png")
            if lev is not None:
                lev = unhaze(lev.resize((lev.width // 2, lev.height // 2), Image.LANCZOS))
                if orient == "h":
                    lev = lev.rotate(90, expand=True)
            for f in range(n):              # frame f = engine value f: the lever at the position that value sits at
                pos = values.index(f)
                if lev is None:
                    im.alpha_composite(draw.switch_frame(w, h, pos, n, orient), (0, f * h))
                    continue
                fr = Image.new("RGBA", (w, h), (0, 0, 0, 0))
                if orient == "v":
                    cy = (h - h / max(2, n) * 1.15) * pos / max(1, n - 1) + h / max(2, n) * 0.575
                    fr.alpha_composite(lev, (int(w / 2 - lev.width / 2), int(cy - lev.height / 2)))
                else:
                    cx = (w - w / max(2, n) * 1.15) * pos / max(1, n - 1) + w / max(2, n) * 0.575
                    fr.alpha_composite(lev, (int(cx - lev.width / 2), int(h / 2 - lev.height / 2)))
                im.alpha_composite(fr, (0, f * h))
            strips[key] = (save(im, "switch_%s_%s.png" % (orient, "".join(map(str, values)))), w, h, n)
        return strips[key]
    btn_imgs = {}
    def momentary(colour):
        key = tuple(colour)
        if key not in btn_imgs:
            dpx = int(7 * PX)
            on, off = rendered("button_on.png"), rendered("button_off.png")
            if on is not None and off is not None:
                dpx = on.width // 2
                on, off = unhaze(on.resize((dpx, dpx), Image.LANCZOS)), unhaze(off.resize((dpx, dpx), Image.LANCZOS))
            else:
                on, off = draw.button_frame(dpx, colour, True), draw.button_frame(dpx, colour, False)
            btn_imgs[key] = (save(on, "btn_%02x%02x%02x_on.png" % key), save(off, "btn_%02x%02x%02x_off.png" % key), dpx)
        return btn_imgs[key]

    def studio_strip(kind, colour, *a, t=None):
        """The studio cards' moving parts, drawn per type colour: the same frame sizes and places as the rendered ones."""
        own, mark = own_cap(t, int(5.6 * PX) + 8, int(4.0 * PX) + 4) if kind == "slider" else (None, "")
        key = ("studio", kind, colour, mark) + tuple(tuple(v) if isinstance(v, list) else v for v in a)
        if key not in strips:
            tag = "%02x%02x%02x" % colour
            def part(name, scale):        # a Blender render of a studio part (rendered at 2x), at scale times the skin's size
                r = rendered(name + ".png")
                if r is None:
                    return None
                return unhaze(r.resize((max(1, int(round(r.width * scale / 2))), max(1, int(round(r.height * scale / 2)))), Image.LANCZOS))
            if kind == "slider":
                track, = a
                cw, ch = int(5.6 * PX) + 8, int(4.0 * PX) + 4
                cap = own if own is not None else part("st_cap", 0.66)
                fr = [studio.slider(cw, track, ch, f, colour, cap) for f in range(64)]
                name = "st_slider_%d_%s%s.png" % (track, tag, mark)
            elif kind == "knob":
                dmm, span, centred = a
                size = int(round(dmm * PX * 0.92))
                shots = [rendered("st_knob_%02d.png" % f) for f in range(64)]
                real = span == 270 and all(shots)
                if real:
                    shots = [unhaze(q) for q in shots]
                fr = [studio.knob(size, -span / 2 + span * f / 63, span, colour, centred, shots[f] if real else None) for f in range(64)]
                name = "st_knob_%d_%d_%d_%s.png" % (size, span, centred, tag)
            else:
                values, orient = a
                w, h = (int(v) for v in switch_size(len(values), orient))
                lever = part("st_lever", 1.0)
                fr = [studio.switch(w, h, values.index(f), len(values), colour, lever) for f in range(len(values))]
                name = "st_switch_%s_%s.png" % ("".join(map(str, values)), tag)
            im = Image.new("RGBA", (fr[0].width, fr[0].height * len(fr)), (0, 0, 0, 0))
            for n, f in enumerate(fr):
                im.alpha_composite(f, (0, n * f.height))
            strips[key] = (save(im, name), fr[0].width, fr[0].height, len(fr))
        return strips[key]
    def studio_held(colour):
        key = ("studio held", colour)
        if key not in strips:
            dpx = int(7 * PX)
            s = Image.new("RGBA", (dpx, dpx * 21), (0, 0, 0, 0))
            up, down = rendered("st_btn_up.png"), rendered("st_btn_down.png")
            up, down = (unhaze(up), unhaze(down)) if up is not None and down is not None else (None, None)
            for n in range(21):
                s.alpha_composite(studio.key(dpx, colour, n > 0, down if n else up), (0, n * dpx))
            strips[key] = (save(s, "st_held_%02x%02x%02x.png" % colour), dpx)
        return strips[key]
    held_strips = {}
    def held(colour):
        key = tuple(colour)
        if key not in held_strips:
            on, off, dpx = momentary(colour)
            a, b = Image.open(os.path.join(OUT, on)).convert("RGBA"), Image.open(os.path.join(OUT, off)).convert("RGBA")
            s = Image.new("RGBA", (dpx, dpx * 21), (0, 0, 0, 0))
            for n in range(21):
                s.alpha_composite(b if n == 0 else a, (0, n * dpx))
            held_strips[key] = (save(s, "held_%02x%02x%02x.png" % key), dpx)
        return held_strips[key]

    def moving_part(t, i):
        """((strip file, w, h, frames), (x, y) of its widget on the card): a control's moving part."""
        colour = studio_card(t)
        x, y = i["x"] * PX, i.get("y", 0) * PX
        own = getattr(PACK, "moving_frames", None)        # a pack that draws its own (SYS-55): (key, [frames]), centred on the item
        got = own(t, i, PX) if own else None
        if got:
            key, frames = got
            if ("own", key) not in strips:
                fw, fh = frames[0].size
                im = Image.new("RGBA", (fw, fh * len(frames)), (0, 0, 0, 0))
                for n, fr in enumerate(frames):
                    im.alpha_composite(fr, (0, n * fh))
                strips[("own", key)] = (save(im, "mv_%s.png" % key), fw, fh, len(frames))
            f, w, fh, n = strips[("own", key)]
            return (f, w, fh, n), (x - w / 2, y - fh / 2)
        if i["kind"] == "slider":
            tp = int(round((i["y1"] - i["y0"] - 6.0) * PX))      # the cap runs from the "0" tick to the "10" tick
            f, w, fh, n = studio_strip("slider", colour, tp, t=t) if colour else slider_strip(t, tp)
            return (f, w, fh, n), (x - w / 2, (i["y0"] + 3.0) * PX - (fh - tp) / 2)
        if i["kind"] == "knob":
            span = 120 if i["marks"] and len(i["marks"]) == 5 else 270
            centred = bool(i["marks"] and len(i["marks"]) == 3)
            f, w, fh, n = studio_strip("knob", colour, i["d"], span, centred) if colour else knob_strip(i["d"], span)
        elif i["kind"] == "switch":
            f, w, fh, n = studio_strip("switch", colour, i["values"], i["orient"]) if colour else switch_strip(i["values"], i["orient"])
        else:
            f, w = studio_held(colour) if colour else held(i["colour"])
            fh, n = w, 21
        return (f, w, fh, n), (x - w / 2, y - fh / 2)

    covers = {}
    def moving_cover(t, units, controls, knobs):
        """A mask (at the print's 2x) of everything the card's moving parts and plugs ever cover."""
        mask = Image.new("L", (int(units * UNIT) * 2, CARD_H * 2), 0)
        for name, _, _ in controls:
            (f, w, fh, n), (x, y) = moving_part(t, knobs[name])
            if (f, w, fh, n) not in covers:
                strip = Image.open(os.path.join(OUT, f)).convert("RGBA").split()[-1]
                union = Image.new("L", (w, fh), 0)
                for q in range(n):
                    union = ImageChops.lighter(union, strip.crop((0, q * fh, w, (q + 1) * fh)))
                covers[(f, w, fh, n)] = union.point(lambda v: 255 if v > 70 else 0).resize((w * 2, fh * 2))
            c = covers[(f, w, fh, n)]
            mask.paste(255, (int(round(x * 2)), int(round(y * 2))), c)
        return mask

    # widgets
    menu_ind = lambda k, t: ["IndexedEnabling/%d/%d/%s" % (t, len(view_menu), P["v%d_module" % k])]
    clear_img = save(Image.new("RGBA", (8, 8), (255, 255, 255, 3)), "clear.png")
    art_layer, jack_layer, ctl_layer, plates, focus_layer, lamp_layer, dim_layer = [], [], [], [], [], [], []
    layers = dict(art=art_layer, lamp=lamp_layer, jack=jack_layer, ctl=ctl_layer, focus=focus_layer, dim=dim_layer)   # (compose_skin.LAYERS)
    patch_ind = ["IndexedEnabling/1/2/" + P["cables"]]          # Patch Mode: the panels dimmed but for their jacks and jack labels
    dim_col = save(Image.new("RGBA", (COLW, CARD_H), (0, 0, 0, DIM_A)), "dim.png")
    dims = {}
    frags = {}                    # module type -> layer -> column -> (its place, its widgets)
    lamps = {}
    def lamp(colour):
        key = tuple(colour)
        if key not in lamps:
            lamps[key] = save(lamp_strip(colour), "lamp_%02x%02x%02x.png" % key)
        return lamps[key]
    layout, badges = {}, {}
    missing = Image.new("RGB", (COLW, CARD_H), (46, 46, 50))      # a module a patch holds that is not installed
    dm = ImageDraw.Draw(missing)
    dm.rectangle((0, 0, COLW - 1, CARD_H - 1), outline=(6, 6, 7), width=2)
    for yy in range(70, CARD_H - 40, 26):
        dm.line((8, yy, 8, yy + 12), fill=(200, 140, 40), width=3)
        dm.line((COLW - 9, yy, COLW - 9, yy + 12), fill=(200, 140, 40), width=3)
    label_ = Image.new("RGBA", (CARD_H * 3, COLW * 3), (0, 0, 0, 0))
    draw.text(label_, "MISSING MODULE", label_.width / 2, label_.height / 2, 66, colour=(240, 190, 90))
    turned = label_.rotate(90, expand=True).resize((COLW, CARD_H), Image.LANCZOS)
    missing.paste(turned, (0, 0), turned)
    missing = save(studio.missing(COLW, CARD_H) if THEME else missing, "card_missing.png")
    gap = save(empty("blank").crop((0, 0, COLW, CARD_H)), "card_gap.png") if WHOLE_WIDE else None
    for k in range(COLS):
        x0 = k * COLW
        art_layer.append(image("blank %d" % k, blanks[(0, 1, 2, 1)[(k // 2) % 4]], B_(x0, 0, UNIT, CARD_H), ind=menu_ind(k, 0)))
        art_layer.append(image("missing %d" % k, missing, B_(x0, 0, COLW, CARD_H), ind=menu_ind(k, V_MISSING)))
        for v in (0, V_MISSING) + ((V_GAP,) if WHOLE_WIDE else ()):
            dim_layer.append(image("dim %d %d" % (k, v), dim_col, B_(x0, 0, COLW, CARD_H), ind=menu_ind(k, v) + patch_ind))
        if WHOLE_WIDE:
            art_layer.append(image("gap %d" % k, gap, B_(x0, 0, COLW, CARD_H), ind=menu_ind(k, V_GAP)))
        for ti, m in enumerate(places):
            if m is None or (WHOLE_WIDE and halves(m["type"]) >= 6 and k % 2):
                continue
            t = m["type"]
            starts = {n: len(l) for n, l in layers.items()}
            units = CARDS[t][0]
            ind = menu_ind(k, ti + 1)
            art_layer.append(image("card %d %s" % (k, t), arts[t], B_(x0, 0, units * UNIT, CARD_H), ind=ind))
            if t not in dims:
                dims[t] = save(dim_mask(t, units), "dim_%s.png" % t.lower().replace("-", "").replace(" ", ""))
            dim_layer.append(image("dim %d %s" % (k, t), dims[t], B_(x0, 0, units * UNIT, CARD_H), ind=ind + patch_ind))
            items = {i["name"]: i for i in CARDS[t][1] if i["kind"] == "jack"}       # a jack and a control may share a name (132)
            knobs = {i["name"]: i for i in CARDS[t][1] if i["kind"] in ("slider", "knob", "switch", "button")}
            jl = []
            for jn, (name, out) in enumerate(m["jacks"]):
                i = items[name]
                px, py = i["x"] * PX, i["y"] * PX
                jl.append((round(px, 1), round(py, 1)))
                if x0 + px - HIT_R < PAGE_W:         # (past the right edge a card is cut off: no widgets there)
                    jack_layer.append(image("jack %d %s %d" % (k, t, jn), jstrip, B_(x0 + px - BOX / 2, py - BOX / 2, BOX, BOX),
                                            P["v%d_j%02d" % (k, jn + 1)], NFR, ind=ind))
            leds = {i["name"]: i for i in CARDS[t][1] if i["kind"] == "led"}
            for ln, name in enumerate(m["lamps"]):
                i = leds[name]
                if x0 + i["x"] * PX < PAGE_W:
                    lamp_layer.append(image("lamp %d %s %d" % (k, t, ln), lamp(i["colour"]),
                                            B_(x0 + i["x"] * PX - CELL_PNG / 2, i["y"] * PX - CELL_PNG / 2, CELL_PNG, CELL_PNG),
                                            P["v%d_l%d" % (k, ln + 1)], 2, ind=ind))
            if t not in badges:
                badges[t] = badge_places(t, moving_cover(t, units, m["controls"], knobs))
            cl = []
            for cn, (name, steps, default) in enumerate(m["controls"]):
                i = knobs[name]
                h = P["v%d_c%02d" % (k, cn + 1)]
                cl.append((i["kind"], steps, badges[t][name][:2], step_labels(i, steps), qname(name, t)))
                if x0 + i["x"] * PX >= PAGE_W:
                    continue
                (f, w, fh, n), (wx, wy) = moving_part(t, i)
                box = B_(x0 + wx, wy, w, fh)
                if i["kind"] == "button":
                    ctl_layer.append(entry("btn %d %s %d" % (k, t, cn), "Knob",
                                           {"version": 3, "knobType": "FilmStrip", "filmStrip": f, "numFrames": n, "invert": False,
                                            "dragOrientation": "AbsoluteRotaryKnob", "handleName": "ResetOnGestureEnd/" + h}, box, ind))
                else:
                    o = "Horizontal" if i["kind"] == "switch" and i["orient"] != "v" else "Vertical"
                    ctl_layer.append(control(strip_def(f, w, fh, n, o), h, box, ind))
            bk = banks(t, [c[0] for c in m["controls"]])
            for b, (title, bx0, bx1, ids) in enumerate(bk):          # tap a section's heading: the Q-Links take it
                xa, xb = x0 + bx0 * PX, x0 + bx1 * PX
                shared = [o for o in bk if o[1] == bx0]
                if len(shared) > 1:          # banks sharing a heading (two channels of one section): a row each
                    ya, yb = (46, 70) if title == shared[0][0] else (70, 94)
                else:
                    ya, yb = 46, 94
                if xa < PAGE_W:
                    focus_layer.append(button("focus %d %s %d" % (k, t, b), clear_img, clear_img, P["focus_req"],
                                              B_(xa + 6, ya, min(xb, PAGE_W) - xa - 12, yb - ya), k * NBANK + b + 1, COLS * NBANK + 1, ind=ind))
            layout[t] = {"jacks": jl, "controls": cl, "halves": halves(t), "banks": bk}
            for n, l in layers.items():
                frags.setdefault(t, {}).setdefault(n, {})[k] = (ti, l[starts[n]:])
        # the number plate: a clear button that opens the module picker for this column
        plates.append(button("plate %d" % k, clear_img, clear_img, P["ui_open"], B_(x0 + 4, 1, COLW - 8, 9.5 * PX), k + 1, COLS + 1))

    # Q-Link badges and the corners of the section they are on: XYPad pucks the plugin places (under the touch pad)
    badge_layer = []
    for i in range(NQ):
        col = ((255, 196, 40), (120, 220, 90), (90, 200, 255), (255, 140, 200))[i // 4]
        badge_layer.append(xypad("badge %d" % i, P["bg%02dx" % i], P["bg%02dy" % i], save(badge_img(i + 1, col), "badge_%d.png" % (i + 1)),
                                 B_(0, 0, PAGE_W, PAGE_H), ind=["IndexedEnabling/1/2/" + P["bv%02d" % i]]))
    for n in range(4):
        c = Image.new("RGBA", (26, 26), (0, 0, 0, 0))
        dc = ImageDraw.Draw(c)
        xx, yy = (2, 2) if n == 0 else (23, 2) if n == 1 else (2, 23) if n == 2 else (23, 23)
        dc.line((xx, 13, xx, yy, 13, yy), fill=(255, 160, 30, 255), width=4)
        badge_layer.append(xypad("corner %d" % n, P["cn%dx" % n], P["cn%dy" % n], save(c, "corner_%d.png" % n), B_(0, 0, PAGE_W, PAGE_H),
                                 ind=["IndexedEnabling/1/2/" + P["cnv"]]))

    # the bottom row: art, jacks (under the touch pad), then its fader, buttons and rack bar (always on top)
    bottom_art = [image("bottom row", strip_art, B_(0, STRIP_Y, PAGE_W, STRIP_H))]
    sitems = {i["name"]: i for i in STRIP if "name" in i}
    strip_layout = []
    for jn, (name, out) in enumerate(strip_mod["jacks"]):
        i = sitems[name]
        px, py = i["x"] * PX, i["y"] * PX
        strip_layout.append((round(px, 1), round(py, 1)))
        jack_layer.append(image("strip jack %d" % jn, jstrip, B_(px - BOX / 2, STRIP_Y + py - BOX / 2, BOX, BOX), P["x_j%02d" % (jn + 1)], NFR))
    bottom = []
    lv = sitems["LEVEL"]                                  # the output level: a fader along the row
    r = rendered("st_cap.png") if THEME else None
    r = r if r is not None else rendered("cap.png")
    cap = unhaze(r.resize((r.width // 2, r.height // 2), Image.LANCZOS)) if r is not None else draw.slider_cap(int(9 * PX), int(5.6 * PX))
    cap = cap.rotate(90, expand=True)
    cap = cap.resize((int(cap.width * 0.82), int(cap.height * 0.82)), Image.LANCZOS)
    track = int(round((lv["x1"] - lv["x0"] - 6.0) * PX))
    fw, fh = track + cap.width, cap.height
    hs = Image.new("RGBA", (fw, fh * 64), (0, 0, 0, 0))
    for f in range(64):
        hs.alpha_composite(cap, (int(track * f / 63), f * fh))
    save(hs, "fader_out.png")
    bottom.append(control(strip_def("fader_out.png", fw, fh, 64, "Horizontal"), P["out_level"],
                          B_((lv["x0"] + 3.0) * PX - cap.width / 2, STRIP_Y + lv["y"] * PX - fh / 2, fw, fh), []))
    # the rack bar: a cell per slot (frame = 2 * module + on screen); tap one to bring it to the left edge
    cells = Image.new("RGBA", (CELL_PNG, BAR_H * (len(types) + 2) * 2), (0, 0, 0, 0))
    cell_frames = {}
    short = PACK.SHORT
    for ti, name in enumerate([""] + types + ["?"]):
        for on in (0, 1):
            c = Image.new("RGBA", (CELL_PNG * 4, BAR_H * 4), (0, 0, 0, 0))
            dc = ImageDraw.Draw(c)
            xa = (CELL_PNG - BAR_W) / 2 * 4
            fill = ((112, 114, 124) if name else (82, 84, 94)) if on else ((72, 74, 82) if name else (50, 52, 60))
            dc.rectangle((xa + 3, 8, xa + BAR_W * 4 - 4, BAR_H * 4 - 9), fill=fill + (255,))
            if on:
                for yy in (0, BAR_H * 4 - 6):
                    dc.rectangle((xa, yy, xa + BAR_W * 4 - 1, yy + 5), fill=(240, 150, 40, 255))
            if name:
                label_ = short.get(name, name)
                v = Image.new("RGBA", (BAR_H * 4, BAR_W * 4), (0, 0, 0, 0))   # written bottom to top
                draw.text(v, label_, v.width / 2, v.height / 2, 44)
                c.alpha_composite(v.rotate(90, expand=True), (int(xa), 0))
            c = c.resize((CELL_PNG, BAR_H), Image.LANCZOS)
            if THEME:
                kind = next((m["categories"][0] for m in mine if m["type"] == name), None)
                c = studio.cell(CELL_PNG, BAR_H, BAR_W, short.get(name, name), on, kind)
            cells.paste(c, (0, BAR_H * (ti * 2 + on)))
            cell_frames.setdefault(name, Image.new("RGBA", (CELL_PNG, BAR_H * 2), (0, 0, 0, 0))).paste(c, (0, BAR_H * on))
    save(cells, "cells.png")
    for sl in range(SLOTS):
        x = BAR_X + sl * BAR_W
        bottom.append(image("cell %d" % sl, "cells.png", B_(x - (CELL_PNG - BAR_W) / 2, BAR_Y, CELL_PNG, BAR_H), P["w%02d" % sl], (len(types) + 2) * 2))
    bypass_layer = actions_menu.bypass_widgets(P, save, COLW, COLS) if PAGED else []
    bottom_top = []      # over the cables: see-through tap areas only
    for sl in range(SLOTS):
        bottom_top.append(button("jump %d" % sl, clear_img, clear_img, P["scroll"], B_(BAR_X + sl * BAR_W, BAR_Y, BAR_W, BAR_H), sl, SLOTS))
    for text, key, x in (("<", "prev", BAR_X - 50), (">", "next", BAR_X + SLOTS * BAR_W + 6)):
        on, off = cap_files("nav_" + key, "nav", text, size=24)
        bottom.append(image(key + " cap", off, B_(x, STRIP_Y + 7, 44, 52)))
        bottom_top.append(button(key, on, clear_img, "ResetOnGestureEnd/" + P[key], B_(x, STRIP_Y + 7, 44, 52), 1, 1, "Hold"))
    if getattr(PACK, "UI_KIT", False):       # ACTIONS: a menu with Patch mode, Undo and Redo (core/tools/actions_menu.py); no lamp
        on, off = cap_files("actions", "cables", "ACTIONS", size=13)
        bottom.append(image("actions cap", off, B_(CABLES_X, STRIP_Y + 14, CABLES_W, 38)))
        bottom_top.append(button("actions", on, clear_img, P["act_open"], B_(CABLES_X, STRIP_Y + 14, CABLES_W, 38), 1, 1))
        bottom_top += actions_menu.probe_widgets(P, save)
        bottom_top += actions_menu.widgets(P, save, CABLES_X + CABLES_W, STRIP_Y, control, strip_def)
    else:
        on, off = cap_files("cables", "cables", "PATCH", size=14)
        bottom.append(image("cables cap", off, B_(CABLES_X, STRIP_Y + 22, CABLES_W, 38)))
        bottom.append(image("cables lamp", lamp(RED), B_(CABLES_LAMP[0] - CELL_PNG / 2, STRIP_Y + CABLES_LAMP[1] - CELL_PNG / 2, CELL_PNG, CELL_PNG), P["cables"], 2))
        bottom_top.append(button("cables", on, clear_img, P["cables"], B_(CABLES_X, STRIP_Y + 22, CABLES_W, 38), 1, 1))

    def pictured(m):
        """A module's card with its knobs, faders and switches on it, each at its default: the Modules page's picture (a card a pack
        drew whole has none of them printed)."""
        t = m["type"]
        card_im = Image.open(os.path.join(OUT, arts[t])).convert("RGBA")
        items = {i["name"]: i for i in CARDS[t][1] if i["kind"] in ("slider", "knob", "switch", "button")}
        for name, steps, default in m["controls"]:
            (f, w, fh, n), (wx, wy) = moving_part(t, items[name])
            v = default / (steps - 1) if steps > 1 else default
            at = 0 if items[name]["kind"] == "button" else int(round(min(max(v, 0), 1) * (n - 1)))
            part = Image.open(os.path.join(OUT, f)).convert("RGBA").crop((0, at * fh, w, (at + 1) * fh))
            layer = Image.new("RGBA", card_im.size, (0, 0, 0, 0))
            layer.paste(part, (int(round(wx)), int(round(wy))))
            card_im.alpha_composite(layer)
        return card_im

    # the SETTINGS tab
    settings = settings_tab(P, lamp, len(picker_menu(installed)))
    modules_tab = None
    thumbs = {}
    if PAGED:      # the combined rack's MODULES tab (core/tools/modules_page.py; the plugin side is core/src/modules_ui.h)
        fams = [(f, modules_page.family_colour(f)) for f in modules_page.SERIES_COLOURS]
        pictures = {m["type"]: pictured(m) for m in mine}
        modules_tab = modules_page.tab(P, save, [m["type"] for m in mine], pictures.get, fams)
        thumbs = {t: compose_skin.dumps(modules_page.thumb_widget(P, save, t, im, compose_skin.TI)) for t, im in pictures.items()}

    # cables
    cable_layer = []
    beads = [save(cord(11, col), "cord_%d.png" % c) for c, col in enumerate(COLOURS)]
    for c in range(NC):
        for i in range(POOL):
            cable_layer.append(xypad("chain %d %d" % (c, i), P["p%d_%03dx" % (c, i)], P["p%d_%03dy" % (c, i)], beads[c], B_(0, 0, PAGE_W, PAGE_H),
                                     ind=["IndexedEnabling/1/2/" + P["pv%02d" % (c * CHUNKS + i // (POOL // CHUNKS))]]))
    held_layer = []
    for c in range(NC):
        for i in range(HELD):
            held_layer.append(xypad("held %d %d" % (c, i), P["h%d_%02dx" % (c, i)], P["h%d_%02dy" % (c, i)], beads[c], B_(0, 0, PAGE_W, PAGE_H),
                                    ind=["IndexedEnabling/1/2/" + P["hv%d" % c]]))
    for c, col in enumerate(COLOURS):
        big = Image.new("RGBA", (36 * 4, 36 * 4), (0, 0, 0, 0))
        plug(ImageDraw.Draw(big), 72, 72, 30, col)
        held_layer.append(xypad("drag plug %d" % c, P["drag_x"], P["drag_y"], save(big.resize((40, 40), Image.LANCZOS), "drag_%d.png" % c),
                                B_(0, 0, PAGE_W, PAGE_H), ind=["IndexedEnabling/%d/5/%s" % (c + 1, P["drag_col"])]))
    for side, xx in (("l", 0), ("r", PAGE_W - CELL_PNG)):   # the sides that turn the case, shown while a plug is held
        ez = Image.new("RGBA", (CELL_PNG, CARD_H), (0, 0, 0, 0))
        ex = 0 if side == "l" else CELL_PNG - 30
        ImageDraw.Draw(ez).rectangle((ex, 0, ex + 29, CARD_H), fill=(255, 210, 60, 60))
        de = ImageDraw.Draw(ez)
        for yy in (CARD_H * 0.35, CARD_H * 0.5, CARD_H * 0.65):
            kx = 8 if side == "l" else -8
            de.polygon([(ex + 15 + kx, yy - 12), (ex + 15 - kx, yy), (ex + 15 + kx, yy + 12)], fill=(255, 220, 80, 210))
        f = save(ez, "edge_%s.png" % side)
        for c in range(NC):
            held_layer.append(image("edge %s %d" % (side, c), f, B_(xx, 0, CELL_PNG, CARD_H), ind=["IndexedEnabling/%d/5/%s" % (c + 1, P["drag_col"])]))
    save(Image.new("RGBA", (6, 6), (255, 255, 255, 3)), "touch_puck.png")
    touch = [xypad("touch", "ResetOnGestureEnd/" + P["tcx"], "ResetOnGestureEnd/" + P["tcy"], "touch_puck.png", B_(0, 0, PAGE_W, PAGE_H))]

    # cable numbers: a copy under the touch pad (tails), and one over the full cables (under their touch pad)
    tag_layer, tag_top = [], []
    for n in range(NTAG):
        f = save(tag_img(n + 1), "tag_%02d.png" % (n + 1))
        for e in "ab":
            key = "%02d%s" % (n, e)
            shown = "IndexedEnabling/1/2/" + P["tv" + key]
            tag_layer.append(xypad("tag " + key, P["tg%sx" % key], P["tg%sy" % key], f, B_(0, 0, PAGE_W, PAGE_H), ind=[shown]))
            tag_top.append(xypad("tag top " + key, P["tg%sx" % key], P["tg%sy" % key], f, B_(0, 0, PAGE_W, PAGE_H), ind=[shown, "IndexedEnabling/1/2/" + P["pview"]]))
    banner = Image.new("RGBA", (440, 22), (0, 0, 0, 0))
    ImageDraw.Draw(banner).rounded_rectangle((0, 0, 439, 21), 10, fill=(20, 20, 22, 235), outline=(255, 170, 40, 255), width=2)
    note = Image.new("RGBA", (440 * 4, 22 * 4), (0, 0, 0, 0))
    draw.text(note, "PATCH MODE: CONTROLS LOCKED. TAP BARE PANEL TO PLAY", 220 * 4, 11 * 4, 12 * 4, colour=(255, 200, 110), squeeze=0.88)
    banner.alpha_composite(note.resize((440, 22), Image.LANCZOS))
    lock_layer = [image("locked", save(banner, "locked.png"), B_((PAGE_W - 440) // 2, CARD_H - 24, 440, 22), ind=["IndexedEnabling/1/2/" + P["locked"]])]

    picker = picker_layer(types, P, {t: CARDS[t][0] for t in installed}, lamp, mine)
    # full cables go over the controls (with their own touch pad above them); otherwise the controls sit on top of the touch pad
    touch_top = [xypad("touch top", "ResetOnGestureEnd/" + P["tcx"], "ResetOnGestureEnd/" + P["tcy"], "touch_puck.png", B_(0, 0, PAGE_W, PAGE_H),
                       ind=["IndexedEnabling/1/2/%s" % P["pview"]])]
    # (the clear buttons above the cables show their caps' pressed state only while held or on)
    groups = [art_layer, bottom_art, lamp_layer, badge_layer, jack_layer, tag_layer, touch, ctl_layer, dim_layer, bypass_layer, bottom, cable_layer, tag_top, held_layer, lock_layer, touch_top, plates, focus_layer, bottom_top, picker]      # in drawing order (write_store puts an empty layer's markers by it)
    kids = [w for g in groups for w in g]
    replacements = [{"key": P[p[0]], "value": p[2]} for p in params if p[1] == "choice"]
    replacements += [{"key": P[p[0]], "value": ["Off", "On"]} for p in params if p[1] == "bool"]
    DEFS["knob overlay"] = component([entry("overlay", "KnobOverlay", "__KNOB__", "0 0 1280 800", focus="Yes")])
    tabs = [{"version": 1, "tabName": n, "fnKeyIndex": i, "fnKeySubIndex": 0,
             "componentDefinition": component(w, background=bg("ff141414")), "qlinkBoundsData": []} for i, (n, w) in enumerate((("RACK", kids), ("SETTINGS", settings)) + ((("MODULES", modules_tab),) if modules_tab else ()))]
    tui = {"pageData": {"version": 1, "componentDefinitions": {"version": 2, "importFiles": [],
                                                                 "localComponentDefinitions": [{"key": kk, "value": v} for kk, v in DEFS.items()]},
                        "replacementStrings": replacements, "info": {"version": 1, "type": "CompleteDescription"}, "tabs": tabs}}
    txt = json.dumps(tui, indent=1)
    focus_lost = '"actions": [{"version": 1, "onAction": "Focus Lost", "handler": "Focus Lost", "handleName": "Focus Lost", "additionalData": ""}]'
    txt = txt.replace('"__KNOB__"', '{"version": 2, "version": 1, %s, "overlayType": "Knob With Header", "scaleType": "Linear", '
                      '"polarityType": "Unipolar", "showMinusSign": true, "handleName": "Data"}' % focus_lost)
    txt = txt.replace('"__MENU__"', '{"version": 1, "version": 1, %s, "withNumbers": false, "handleName": "Data"}' % focus_lost)
    if PAGED:      # the combined rack: its TUI.json is put together from the store, as the plugin does on the device
        txt = write_store(tui, txt, kids, layers, frags, picker, params, P, types, mine, view_menu, cell_frames, focus_lost, thumbs, groups)
    open(os.path.join(OUT, "TUI.json"), "w").write(txt)
    # Q-Links: the sixteen on both tabs; the plugin points them at the section in focus
    qmap = [{"Tab": n + 1, "SubTab": 1, "Bank Direction": "RowTopDown",
             "Q-Links": {"Q-Link %d" % qlink(i): pid["q%02d" % (i + 1)] for i in range(NQ)}} for n in range(len(tabs))]
    json.dump({"version": 4, "info": {"version": 1, "type": "CompleteDescription"}, "Screen Mode Q-Links": {"version": 4, "map": qmap},
               "Program Mode Q-Links": {"Q-Link %d" % (i + 1): -1 for i in range(16)}}, open(os.path.join(OUT, "Q-Links.json"), "w"), indent=1)

    # src/params.h and src/layout.h
    h = ["// generated by tools/make_skin.py: the parameter table (order = the plugin's parameter indices)", "#pragma once", "namespace prm {",
         "enum Kind { kInt, kChoice, kBool, kFloat, kFrame, kPuck };", "struct Def { const char *id; Kind kind; int count; };",
         "constexpr int kNum = %d;" % len(params), "constexpr Def kDefs[kNum] = {"]
    kinds = {"int": "kInt", "choice": "kChoice", "bool": "kBool", "float": "kFloat", "frame": "kFrame", "puck": "kPuck"}
    for i, kind, extra in params:
        cnt = len(extra) if kind == "choice" else (extra if kind == "frame" else (extra[1] + 1 if kind == "int" else 0))
        h.append('  {"%s", %s, %d},' % (i, kinds[kind], cnt))
    h.append("};")
    for name in ("status", "patching", "cables", "map", "scroll", "prev", "next", "tcx", "tcy", "drag_x", "drag_y", "drag_col", "clear", "quality",
                 "pv00", "hv0", "out_level", "limit", "focus_req", "bv00", "cnv", "bg00x", "cn0x", "q01", "w00", "s00_module", "v0_module", "x_j01",
                 "p0_000x", "h0_00x", "ui_open", "pview", "kb_open", "kb_name", "pr_sel", "pr_src", "pr_info", "pr_row0", "pr_prev", "kb_k00", "qnums", "pk_view", "pk_pick", "locked", "tg00ax",
                 "md_sel", "md_show", "md_fam", "md_type", "md_b_prev", "md_t_allow", "md_name0", "md_meta0", "md_state0", "md_tcol0", "md_fname0", "md_fcnt0",
                 "md_fcol0", "md_tcnt0", "md_bar", "md_thumb", "md_pending",
                 "clear_mods", "cable_col", "clear_arm", "md_list", "md_b_more", "md_l_page", "md_l0", "md_l_many", "act_open", "act_b_undo", "act_b_redo", "act_undo_ok", "act_redo_ok", "probe_open", "probe_t1", "probe_t2", "probe_t3", "probe_t4", "act_t_cpu", "act_bypass", "act_t_bypass", "v0_byp", "rnd_amt", "rnd_b_patch", "rnd_b_module", "rnd_tune",
                 "md_ftab", "md_b_fprev", "md_b_fnext", "md_t_fpage", "md_l_fmany", "md_fdot0", "md_fname5", "md_fcnt5", "md_fcol5"):
        h.append("constexpr int k_%s = %d;" % (name, pid.get(name, -1)))
    h += ["constexpr int kSlotStride = %d, kViewStride = %d;" % (pid["s01_module"] - pid["s00_module"], pid["v1_module"] - pid["v0_module"]),
          "constexpr int kViewJackOffset = %d, kViewLampOffset = %d, kViewLamps = %d;" % (pid["v0_j01"] - pid["v0_module"], pid["v0_l1"] - pid["v0_module"], NLAMP), "} // namespace prm", ""]
    open(os.path.join(GEN, "src", "params.h"), "w").write("\n".join(h))
    L = ["// generated by tools/make_skin.py: each card's width, where its jacks are (px from its top left), what its controls are and its",
         "// Q-Link banks. The last entry is the bottom row (jacks from its own top left).", "#pragma once", "#include <cstring>", "#include <vector>", "namespace lay {",
         "constexpr int kSlots = %d, kCols = %d, kControls = %d, kJacks = %d, kTypes = %d, kStrip = %d, kBanks = %d, kQ = %d;"
         % (SLOTS, COLS, NCTL, NJACK, len(types), len(types), NBANK, NQ),
         "constexpr int kMissing = %d, kGap = %d, kCovered = %d;       // choices of a view's module parameter" % (V_MISSING, V_GAP, len(view_menu) - 1),
         "constexpr bool kWholeWide = %s;                          // cards of 3 units and up start on whole-unit columns" % ("true" if WHOLE_WIDE else "false"),
         "constexpr float kColW = %d.f, kCardH = %d.f, kStripY = %d.f, kPageW = %d.f, kPageH = %d.f, kHitR = %.1ff;" % (COLW, CARD_H, STRIP_Y, PAGE_W, PAGE_H, HIT_R),
         "constexpr int kColours = %d, kDirs = %d, kPool = %d, kHeld = %d, kStripJacks = %d, kChunks = %d, kTags = %d;" % (NC, NDIR, POOL, HELD, len(strip_layout), CHUNKS, NTAG),
         "constexpr int kMdRows = %d, kMdFam = %d, kMdType = %d, kMdShow = %d;       // the MODULES page (ModularMPC): rows, family rows, type rows, quick filters" % (
             modules_page.ROWS if PAGED else 0, modules_page.NFAM if PAGED else 0, modules_page.NTYPE if PAGED else 0, modules_page.NSHOW if PAGED else 0),
         "constexpr int kFrSingle = %d, kFrPlain = %d, kFrStack = %d, kFrStackPlain = %d, kFrHover = %d, kFrSel = %d, kFrCan = %d, kFrames = %d;"
         % (FR_SINGLE, FR_PLAIN, FR_STACK, FR_STACKP, FR_HOVER, FR_SEL, FR_CAN, NFR),
         "enum CtlKind { kSlider, kKnob, kSwitch, kButton };",
         "struct Pt { float x, y; };",
         "struct Ctl { CtlKind kind; Pt badge; const char *name, *steps; };",
         "struct Bank { const char *title; float x0, x1; int n; int ctl[kQ]; };",
         "struct Type { const char *name, *id; int halves; int numJacks; Pt jacks[kJacks]; int numControls; Ctl controls[kControls]; int numBanks; Bank banks[kBanks]; };",
         "// every module this plugin has (the store's order); the places are filled from these by install()",
         "constexpr int kCatalogSize = %d;" % len(mine),
         "constexpr Type kCatalog[kCatalogSize + 1] = {"]
    kmap = {"slider": "kSlider", "knob": "kKnob", "switch": "kSwitch", "button": "kButton"}
    cstr = lambda v: '"%s"' % v.replace("\\", "\\\\").replace('"', '\\"').replace("\n", " ")
    for m in mine:
        t = m["type"]
        l = layout[t]
        ctls = ", ".join("{%s, {%.1ff, %.1ff}, %s, %s}" % (kmap[c[0]], c[2][0] * PX, c[2][1] * PX, cstr(c[4]), cstr(c[3])) for c in l["controls"])
        bk = ", ".join("{%s, %.1ff, %.1ff, %d, {%s}}" % (cstr(b[0]), b[1] * PX, b[2] * PX, len(b[3]), ", ".join(map(str, b[3]))) for b in l["banks"])
        L.append('  {%s, %s, %d, %d, {%s}, %d, {%s}, %d, {%s}},' % (cstr(t), cstr(m["id"]), l["halves"], len(l["jacks"]), ", ".join("{%.1ff, %.1ff}" % p for p in l["jacks"]),
                                                          len(l["controls"]), ctls, len(l["banks"]), bk))
    L.append('  {"STRIP", "strip", 0, %d, {%s}, 0, {}, 0, {}},' % (len(strip_layout), ", ".join("{%.1ff, %.1ff}" % p for p in strip_layout)))
    L += ["};", "",
          "// The places, then (kStrip) the bottom row: which module is in each place. By default every module in the catalog's",
          "// order; install() puts a set (by id, in order) in them, as the plugin's rackset.txt names it. Changes nothing on screen",
          "// by itself: the skin (TUI.json) must hold the same set in the same order (core/src/skin_compose.h).",
          "inline Type kType[kTypes + 1] = {};",
          "// modules added by packs while the plugin runs (core/src/pack_modules.h); never destroyed",
          "inline std::vector<Type> &extras() { static std::vector<Type> &v = *new std::vector<Type>(); return v; }",
          "inline int kInstalled = 0, kGeneration = 0;      // modules in places; bumped by every install()",
          "// An id nobody has (a pack taken away or refused) keeps its place, empty: the skin's places must not shift. Over kTypes is left out.",
          "inline int install(const char *const *ids, int n)",
          "{",
          "\tint p = 0;",
          "\tfor (int i = 0; i < n && p < kTypes; ++i)",
          "\t{",
          "\t\tconst Type *found = nullptr;",
          "\t\tfor (int c = 0; c < kCatalogSize && !found; ++c)",
          "\t\t\tif (std::strcmp(ids[i], kCatalog[c].id) == 0) found = &kCatalog[c];",
          "\t\tfor (size_t c = 0; c < extras().size() && !found; ++c)",
          "\t\t\tif (std::strcmp(ids[i], extras()[c].id) == 0) found = &extras()[c];",
          "\t\tkType[p++] = found ? *found : Type{\"\", \"\", 2, 0, {}, 0, {}, 0, {}};",
          "\t}",
          "\tkInstalled = p;",
          "\tfor (int q = p; q < kTypes; ++q) kType[q] = Type{\"\", \"\", 2, 0, {}, 0, {}, 0, {}};",
          "\tkType[kTypes] = kCatalog[kCatalogSize];",
          "\t++kGeneration;",
          "\treturn p;",
          "}",
          "inline int installAll()",
          "{",
          "\tconst char *ids[kCatalogSize > 0 ? kCatalogSize : 1];",
          "\tfor (int c = 0; c < kCatalogSize; ++c) ids[c] = kCatalog[c].id;",
          "\treturn install(ids, kCatalogSize);",
          "}",
          "inline const int kDefaultInstalled = installAll();",
          "} // namespace lay", ""]
    open(os.path.join(GEN, "src", "layout.h"), "w").write("\n".join(L))
    if PAGED:      # the same numbers as data, for a module pack to carry (core/tools/make_pack.py)
        data = {m["type"]: {"halves": layout[m["type"]]["halves"], "jacks": [[round(x, 1), round(y, 1)] for x, y in layout[m["type"]]["jacks"]],
                            "controls": [[["slider", "knob", "switch", "button"].index(c[0]), round(c[2][0] * PX, 1), round(c[2][1] * PX, 1), c[4], c[3]]
                                         for c in layout[m["type"]]["controls"]],
                            "banks": [[b[0], round(b[1] * PX, 1), round(b[2] * PX, 1), list(b[3])] for b in layout[m["type"]]["banks"]]} for m in mine}
        json.dump(data, open(os.path.join(GEN, "store", "layout.json"), "w"), separators=(",", ":"))
    bad = [(t, n, v[2]) for t, p in badges.items() for n, v in p.items() if v[2] > 40]
    print("Q-Link numbers without clear room:", bad if bad else "none")
    print("skins/:", len(os.listdir(OUT)), "files,", len(kids), "+", len(settings), "widgets; TUI.json %.1f MB" % (len(txt) / 1e6))

if __name__ == "__main__":
    main()

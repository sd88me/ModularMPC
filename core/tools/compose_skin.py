#!/usr/bin/env python3
"""Put a combined rack's skin together for a set of installed modules, from the pieces make_skin.py stores (store/store.json):
the template TUI.json with markers, each module's widgets per screen column, the picker's images and the rack bar's cells.
The plugin does the same on the device (core/src/skin_compose.h); this is the reference it is tested against.
    python3 compose_skin.py <store dir> <out dir> [id ...]      (no ids: every module in the store, in its order)

Also the TUI.json helpers make_skin.py builds every widget with (key order matters to MPC)."""
import json, os, sys

# ---- TUI.json helpers ---------------------------------------------------------------------------------------------------------
def B_(x, y, w, h):
    return "%d %d %d %d" % (round(x), round(y), round(w), round(h))
def entry(name, typ, data, b, ind=None, focus="No"):
    bd = {"version": 2 if ind else 1, "acceptsHWFocus": focus, "showWhenDataModelInvalid": "Show", "whenVisible": "Always",
          "boundsType": "Absolute", "bounds": b}
    if ind:
        bd["additionalInvalidatingHandles"] = ind
    return {"version": 2, "componentData": {"version": 1, "name": name, "type": typ, "data": data},
            "handle remapping": {"version": 1, "map": []}, "bounds": bd}
def bg(colour="0"):
    return {"version": 1, "focussed": {"version": 1, "colour": colour, "image": ""}, "unfocussed": {"version": 1, "colour": colour, "image": ""}}
def component(children, actions=None, background=None):
    return {"version": 2, "actions": actions or [], "backgroundData": background or bg(), "ignoreMousePresses": False,
            "disableCoarseDataWheel": False, "componentsData": children}
def act(on, handler, handle="Data", extra=""):
    return {"version": 1, "onAction": on, "handler": handler, "handleName": handle, "additionalData": extra}
def image(name, file, b, handle=None, frames=None, ind=None):
    data = ({"version": 2, "imageType": "FilmStrip", "colour": "0", "image": file, "numFrames": frames, "handleName": handle} if handle
            else {"version": 2, "imageType": "Regular", "colour": "0", "image": file})
    return entry(name, "Image", data, b, ind)
def xypad(name, hx, hy, puck, b, ind=None):
    return entry(name, "XYPad", {"version": 1, "xPositionHandle": hx, "yPositionHandle": hy, "image": puck}, b, ind)
def button(name, on, off, handle, b, bid=1, n=1, gesture="Instant", ind=None):
    return entry(name, "Button", {"version": 2, "onImage": on, "offImage": off, "buttonId": bid, "numButtonsInGroup": n,
                                  "handleName": handle, "gestureBehaviour": gesture}, b, ind)
def label(handle, b, h=13.0, colour="ffffd84a", ind=None, just="horizontallyLeft", weight="SemiBold"):
    style = {"version": 1, "font": {"version": 1, "name": "Titillium Web", "style": weight, "height": h}, "colour": colour,
             "justification": just + " verticallyCentred", "case": "Original"}
    return entry("status", "Label", {"version": 1, "textStyle": style, "type": "Value", "handleName": handle}, b, ind)

def dumps(o):
    return json.dumps(o, separators=(",", ":"))

LAYERS = ("art", "lamp", "jack", "ctl", "focus", "dim")     # the layers that hold modules' widgets, per screen column
TI = "{TI}"                                        # a module's place + 1, in its widgets

def marker(name):
    return {"@@": name}

# ---- the picker -----------------------------------------------------------------------------------------------------------------
def picker_menu(types, shown):
    """Empty, then a tile per module; a single version shares its dual's tile if both are installed."""
    return ["Empty"] + [t for t in types if shown[t] == t or shown[t] not in types]

def picker(types, S):
    """The paged picker's widgets for the places `types` ("" for a free place): filters (all, each family, each type), pages of
    tiles, arrows, close. S: the store's picker part."""
    g, im, P = S["geom"], S["images"], S["handles"]
    mods = S["modules"]
    installed = [t for t in types if t]
    shown = {t: mods[t]["shown"] for t in installed}
    opts = ["Empty"] + types
    menu = picker_menu(installed, shown)
    families = list(dict.fromkeys(mods[t]["family"] for t in installed))
    row1 = [("ALL", menu)] + [(f, [t for t in menu if t != "Empty" and mods[t]["family"] == f]) for f in families]
    row2 = [(c.upper(), [t for t in menu if t != "Empty" and c in mods[t]["categories"]]) for c in S["categories"]]
    row2 = [f for f in row2 if f[1]]
    per = g["cols"] * g["rows"]
    pages, first = [], {}
    for name, items in row1 + row2:
        n = (len(items) + per - 1) // per
        first[name] = len(pages)
        pages += [(name, items[i * per:(i + 1) * per], i, n) for i in range(n)]
    nv = S["views"]
    assert len(pages) < nv, "too many picker pages"
    pw, ph, px0, py0, sw, sh, tw, th = (g[k] for k in ("pw", "ph", "px0", "py0", "sw", "sh", "tw", "th"))
    group = len(types) + 2
    def tiles(name, x, y, ind, key):
        if name in S["singles"] and name + "S" in opts:
            out = [image("pick %s %s" % (key, name), im["plate"][name], B_(x, y, tw, th), ind=ind)]
            for m, t in enumerate((name, name + "S")):
                on, off = im["sub"][t]
                out.append(button("pick %s %s" % (key, t), on, off, P["pk_pick"], B_(x + 6 + m * (sw + 2), y + th - sh - 6, sw, sh),
                                  opts.index(t) + 1, group, ind=ind))
            return out
        on, off = im["tile"][name]
        return [button("pick %s %s" % (key, name), on, off, P["pk_pick"], B_(x, y, tw, th), opts.index(name) + 1, group, ind=ind)]
    # the series chips: all of them if they fit the row; else ALL, then a run of them between < and >, which go to the next run's first series
    slots = (pw - 40 + 4) // (sw + 4)
    run = len(families) if len(row1) <= slots else slots - 3
    def chips_of(r, name):
        """[(chip name, the filter it sets)] of row r on a page of filter `name`."""
        row = (row1, row2)[r]
        if r or run == len(families):
            return [(other, other) for other, _ in row]
        at = families.index(name) // run * run if name in families else 0
        return ([("ALL", "ALL")] + ([("<", families[at - run])] if at else []) + [(f, f) for f in families[at:at + run]]
                + ([(">", families[at + run])] if at + run < len(families) else []))
    out = []
    for v, (name, items, i, n) in enumerate(pages):
        ind = ["IndexedEnabling/%d/%d/%s" % (v + 1, nv, P["pk_view"])]      # page v is value v + 1
        out.append(image("picker page %d" % v, im["panel"], B_(px0, py0, pw, ph), ind=ind))
        for r in range(2):
            x = px0 + 20
            for other, to in chips_of(r, name):
                box = B_(x, py0 + 58 + r * (sh + 6), sw, sh)
                picture = im["less"][1] if other == "<" else im["more"][1] if other == ">" else im["chip"][other][0 if other == name else 1]
                out.append(image("chip %d %s" % (v, other), picture, box, ind=ind))
                out.append(button("filter %d %s" % (v, other), im["clear"], im["clear"], P["pk_view"], box, first[to] + 1, nv, ind=ind))
                x += sw + 4
        for m, t in enumerate(items):
            x = px0 + 12 + g["gap"] + (m % g["cols"]) * (tw + g["gap"])
            y = py0 + g["top"] + (m // g["cols"]) * (th + g["gap"])
            out += tiles(t, x, y, ind, "page %d" % v)
        yb = py0 + ph - 54
        if i:
            out.append(button("pk prev %d" % v, im["prev"][0], im["prev"][1], P["pk_view"], B_(px0 + 20, yb, sw, sh), v, nv, ind=ind))
        if i < n - 1:
            out.append(button("pk next %d" % v, im["next"][0], im["next"][1], P["pk_view"], B_(px0 + pw - 20 - sw, yb, sw, sh), v + 2, nv, ind=ind))
        out.append(button("pick close %d" % v, im["x"][0], im["x"][1], P["pk_view"], B_(px0 + pw - 104, py0 + 9, 60, 40), 0, nv, ind=ind))
    return out

# ---- putting it together ------------------------------------------------------------------------------------------------------
def menus(types, whole_wide):
    slot = ["Empty"] + [t or "-%d" % (n + 1) for n, t in enumerate(types)] + ["Missing"]
    return slot, slot + (["Gap"] if whole_wide else []) + ["Covered"]

def places(S, ids=None):
    """The places' module types for a set of ids (in the order given; all of the store's when None), padded with ""."""
    by_id = {m["id"]: t for t, m in S["modules"].items()}
    types = [m for m in S["order"]] if ids is None else [by_id[i] for i in ids]
    assert len(types) <= S["places"], "more modules than places"
    return types + [""] * (S["places"] - len(types))

def put(txt, key, pieces):
    """The marker `key` in a list in txt, replaced by the pieces (JSON texts), with the commas right however many there are."""
    m = dumps(marker(key))
    if m + "," in txt:
        return txt.replace(m + ",", "".join(p + "," for p in pieces), 1)
    assert "," + m in txt or m in txt, ("no marker", key)
    if "," + m in txt:
        return txt.replace("," + m, "".join("," + p for p in pieces), 1)
    return txt.replace(m, ",".join(pieces), 1)

def compose(S, types):
    """(TUI.json text, [the rack bar's cell frames by place: module type or ""]) for the places `types`."""
    txt = S["template"]
    for layer in LAYERS:
        for k in range(S["cols"]):
            pieces = []
            for ti, t in enumerate(types):
                if t:
                    piece = S["frags"][t][layer][k]
                    if piece:
                        pieces.append(piece.replace(TI, str(ti + 1)))
            txt = put(txt, "%s%d" % (layer, k), pieces)
    if "thumbs" in S:      # the Modules page's card pictures: one for every module there is, picked by its position in the list
        txt = put(txt, "thumbs", [S["thumbs"][t].replace(TI, str(k + 1)) for k, t in enumerate(S["order"])])
    txt = put(txt, "picker", [dumps(w) for w in picker(types, S["picker"])])
    slot, view = menus(types, S["whole_wide"])
    txt = txt.replace('"@@SLOTMENU"', dumps(slot)).replace('"@@VIEWMENU"', dumps(view))
    return txt

def cells(S, types, out_png):
    """The rack bar's film strip: two frames (off screen, on screen) each for empty, the places, missing; from the store's raw
    RGBA frames (cells/<file>.rgba, w x 2h)."""
    from PIL import Image
    w, h = S["cell"]
    strip = Image.new("RGBA", (w, h * (len(types) + 2) * 2), (0, 0, 0, 0))
    for n, name in enumerate([""] + types + ["?"]):
        raw = open(os.path.join(S["dir"], "cells", S["cells"][name] + ".rgba"), "rb").read()
        strip.paste(Image.frombytes("RGBA", (w, 2 * h), raw), (0, h * 2 * n))
    strip.save(out_png, optimize=True)

def load(store_dir):
    S = json.load(open(os.path.join(store_dir, "store.json")))
    S["dir"] = store_dir
    return S

def write(S, types, skin_dir):
    txt = compose(S, types)
    open(os.path.join(skin_dir, "TUI.json"), "w").write(txt)
    cells(S, types, os.path.join(skin_dir, "cells.png"))
    open(os.path.join(skin_dir, "..", "rackset.txt"), "w").write("".join(S["modules"][t]["id"] + "\n" for t in types if t))
    return txt

if __name__ == "__main__":
    S = load(sys.argv[1])
    types = places(S, sys.argv[3:] or None)
    write(S, types, sys.argv[2])
    print("composed:", sum(1 for t in types if t), "modules")

"""The ACTIONS button in the bottom row (it replaces PATCH, which needed a lamp) and the small menu it opens: Patch mode, Undo, Redo,
Bypass (of the module that has the Q-Links: the row is named by the plugin), Randomise (an amount, the whole patch or the module that has the
Q-Links, tuning left alone or not: core/src/randomise.h) and the CPU line.
A pack opts in with UI_KIT (the combined rack). The plugin side is rack_plugin.h (undoTaps_, redoTaps_, actionsTick): the menu is open while
act_open is 1; Undo and Redo are greyed (a covering picture) while act_undo_ok / act_redo_ok are 0; Patch mode is the cables parameter."""
from PIL import Image, ImageDraw

import studio
from compose_skin import B_, image, button, label
from uikit import SS, rr, tx, hair, fin, hexcol, lh

W, ROW_H, PAD, FOOT = 300, 58, 8, 40
RND_H = 212                                        # the Randomise section: its heading and amount, the slider, two buttons, the tuning switch
ROWS = ("Patch mode", "Undo", "Redo", "")          # the last is Bypass: its name is a label the plugin writes

def parameters():
    return [("act_open", "bool", 0), ("act_b_undo", "bool", 0), ("act_b_redo", "bool", 0), ("act_undo_ok", "bool", 0), ("act_redo_ok", "bool", 0),
            ("probe_open", "bool", 0), ("probe_t1", "int", (0, 1023, 0)), ("probe_t2", "int", (0, 1023, 0)), ("probe_t3", "int", (0, 1023, 0)), ("probe_t4", "int", (0, 1023, 0)), ("act_t_cpu", "int", (0, 1023, 0))]

def random_parameters():          # (appended to the table after everything else: make_skin.full_params)
    return [("rnd_amt", "float", 0.25), ("rnd_b_patch", "bool", 0), ("rnd_b_module", "bool", 0), ("rnd_tune", "bool", 0)]

def _amount_strip(w, h, frames=64):
    """The amount's slider: a track filled up to a round knob, which is drawn big enough to take with a finger."""
    im = Image.new("RGBA", (w, h * frames), (0, 0, 0, 0))
    for f in range(frames):
        fr = Image.new("RGBA", (w * SS, h * SS), (255, 255, 255, 3))
        d = ImageDraw.Draw(fr)
        x0, x1, cy = 16, w - 16, h / 2
        x = x0 + (x1 - x0) * f / (frames - 1)
        rr(d, (x0 - 4, cy - 4, x1 + 4, cy + 4), 4, fill=studio.WELL, line=studio.LINE)
        rr(d, (x0 - 4, cy - 4, x + 4, cy + 4), 4, fill=studio.ACCENT)
        d.ellipse(((x - 14) * SS, (cy - 14) * SS, (x + 14) * SS, (cy + 14) * SS), fill=(236, 236, 240))
        im.alpha_composite(fin(fr, w, h), (0, f * h))
    return im

def random_widgets(P, save, x, y, show, control, strip_def):
    """The section's widgets, its top at y. The menu stays open: the buttons are there to be pressed again and again."""
    from uikit import button_images, toggle_images
    out = [label(P["rnd_amt"], B_(x + W - 124, y + 6, 100, 32), lh(22), hexcol(studio.TEXT), ind=show, just="horizontallyRight")]
    w, h = W - 24, 44
    out.append(control(strip_def(save(_amount_strip(w, h), "rnd_amount.png"), w, h, 64, "Horizontal"), P["rnd_amt"], B_(x + 12, y + 40, w, h), show))
    bw, bh = (W - 48 - 10) // 2, 54
    for i, (key, text) in enumerate((("rnd_b_patch", "Patch"), ("rnd_b_module", "Module"))):
        on, off, _ = button_images(bw, bh, "primary", text)
        out.append(button("randomise " + text.lower(), save(on, key + "_on.png"), save(off, key + ".png"), "ResetOnGestureEnd/" + P[key],
                          B_(x + 24 + i * (bw + 10), y + 92, bw, bh), 1, 1, "Hold", ind=show))
    tw = W - 16
    on, off = toggle_images(tw, 54, tw - 50, 27)
    out.append(button("randomise tuning", save(on, "rnd_tune_on.png"), save(off, "rnd_tune.png"), P["rnd_tune"], B_(x + 8, y + 152, tw, 54), 1, 1, ind=show))
    return out

def _panel(h):
    im = Image.new("RGBA", (W * SS, h * SS), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    rr(d, (1, 1, W - 1, h - 1), 10, fill=studio.PANEL + (255,), line=studio.LINE)
    for i in range(1, len(ROWS) + 1):
        hair(d, 20, PAD + i * ROW_H, W - 20)
    for i, t in enumerate(ROWS):
        tx(d, 24, PAD + i * ROW_H + ROW_H / 2, t, "SemiBold", 22)
    y = PAD + len(ROWS) * ROW_H
    tx(d, 24, y + 22, "Randomise", "SemiBold", 22)
    tx(d, 24, y + 152 + 27, "Include tuning", "SemiBold", 20)
    hair(d, 20, y + RND_H, W - 20)
    return fin(im, W, h)

def _row(kind, w, h, on=False, pressed=False):
    """A row's picture: Patch mode shows its switch; Undo and Redo are plain (a pressed one is tinted); clear touch area elsewhere."""
    im = Image.new("RGBA", (w * SS, h * SS), (255, 255, 255, 3))
    d = ImageDraw.Draw(im)
    if pressed:
        rr(d, (4, 3, w - 4, h - 3), 10, fill=studio.RAISED + (255,))
        tx(d, 20, h / 2, kind, "SemiBold", 22)
    if kind in ("Patch mode", "Bypass"):
        cx, cy = w - 50, h / 2
        rr(d, (cx - 32, cy - 17, cx + 32, cy + 17), 17, fill=studio.ACCENT if on else studio.RAISED)
        kx = cx + 15 if on else cx - 15
        d.ellipse(((kx - 12) * SS, (cy - 12) * SS, (kx + 12) * SS, (cy + 12) * SS), fill=(255, 255, 255) if on else (170, 169, 175))
    return fin(im, w, h)

def _off(w, h):
    im = Image.new("RGBA", (w * SS, h * SS), (0, 0, 0, 0))
    rr(ImageDraw.Draw(im), (4, 2, w - 4, h - 2), 8, fill=studio.PANEL + (215,))
    return fin(im, w, h)

def widgets(P, save, right, bottom_y, control, strip_def):
    """The menu's widgets, shown while act_open is 1: a see-through catcher over the page (a tap outside closes), the panel, the rows."""
    h = PAD * 2 + len(ROWS) * ROW_H + RND_H + FOOT
    x, y = right - W, bottom_y - 10 - h
    show = ["IndexedEnabling/1/2/" + P["act_open"]]
    out = [button("actions catcher", save(Image.new("RGBA", (8, 8), (255, 255, 255, 3)), "act_catch.png"), save(Image.new("RGBA", (8, 8), (255, 255, 255, 3)), "act_catch.png"),
                  P["act_open"], B_(0, 0, 1280, 628), 0, 2, ind=show),
           image("actions panel", save(_panel(h), "act_panel.png"), B_(x, y, W, h), ind=show)]
    rw = W - 16
    for i, name in enumerate(ROWS):
        ry = y + PAD + i * ROW_H
        box = B_(x + 8, ry, rw, ROW_H)
        if i == 3:
            on, off = _row("Bypass", rw, ROW_H, True), _row("Bypass", rw, ROW_H, False)
            out.append(button("actions bypass", save(on, "act_patch_on.png"), save(off, "act_patch_off.png"), P["act_bypass"], box, 1, 1, ind=show))
            out.append(label(P["act_t_bypass"], B_(x + 24, ry + (ROW_H - 36) // 2, W - 130, 36), lh(22), hexcol(studio.TEXT), ind=show))
        elif i == 0:
            on, off = _row(name, rw, ROW_H, True), _row(name, rw, ROW_H, False)
            out.append(button("actions patch mode", save(on, "act_patch_on.png"), save(off, "act_patch_off.png"), P["cables"], box, 1, 1, ind=show))
        else:
            key = "act_b_undo" if i == 1 else "act_b_redo"
            out.append(button("actions " + name.lower(), save(_row(name, rw, ROW_H, pressed=True), "act_%s_on.png" % name.lower()),
                              save(_row(name, rw, ROW_H), "act_row.png"), "ResetOnGestureEnd/" + P[key], box, 1, 1, "Hold", ind=show))
            ok = P["act_undo_ok" if i == 1 else "act_redo_ok"]
            out.append(image("actions %s off" % name.lower(), save(_off(rw, ROW_H), "act_dim.png"), box, ind=show + ["IndexedEnabling/0/2/" + ok]))
    ry = y + PAD + len(ROWS) * ROW_H
    out += random_widgets(P, save, x, ry, show, control, strip_def)
    out.append(label(P["act_t_cpu"], B_(x + 24, ry + RND_H, W - 48, FOOT), lh(16), hexcol(studio.MUTED), ind=show, weight="Regular"))
    return out


def bypass_widgets(P, save, col_w, cols):
    """"BYPASSED" across a column whose module is not run (v<k>_byp, set by the plugin)."""
    w, h = col_w - 16, 30
    im = Image.new("RGBA", (w * SS, h * SS), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    rr(d, (1, 1, w - 1, h - 1), 8, fill=studio.PANEL + (240,), line=studio.ACCENT)
    tx(d, w / 2, h / 2, "BYPASSED", "SemiBold", 17, anchor="c")
    f = save(fin(im, w, h), "bypassed.png")
    return [image("bypassed %d" % k, f, B_(k * col_w + 8, 150, w, h), ind=["IndexedEnabling/1/2/" + P["v%d_byp" % k]]) for k in range(cols)]


PROBE = (450, 8, 380, 66)

def probe_widgets(P, save):
    """The signal probe: a small panel at the top while a jack is picked, with its name and voltage (the plugin writes both lines)."""
    x, y, w, h = PROBE
    show = ["IndexedEnabling/1/2/" + P["probe_open"]]
    im = Image.new("RGBA", (w * SS, h * SS), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    rr(d, (1, 1, w - 1, h - 1), 12, fill=studio.PANEL + (245,), line=studio.ACCENT)
    mid = x + 196
    return [image("probe panel", save(fin(im, w, h), "probe_panel.png"), B_(x, y, w, h), ind=show),
            label(P["probe_t1"], B_(x + 16, y + 6, 170, 24), lh(16), hexcol(studio.MUTED), ind=show, weight="Regular"),
            label(P["probe_t2"], B_(x + 16, y + 28, 170, 32), lh(24), hexcol(studio.TEXT), ind=show),
            label(P["probe_t3"], B_(mid, y + 6, x + w - mid - 16, 34), lh(26), hexcol(studio.TEXT), just="horizontallyRight", ind=show),
            label(P["probe_t4"], B_(mid, y + 38, x + w - mid - 16, 22), lh(15), hexcol((214, 214, 218)), just="horizontallyRight", ind=show, weight="Regular")]

"""The MODULES tab of the combined rack (ModularMPC): browse the modules, see what each is, queue installs and removals, and re-skin.
Design: option C of the 2026-12-07 mock-ups (list and detail pane, a filter panel, Apply and re-skin at the top).

    parameters()          the page's parameters, in table order (appended after the picker's)
    tab(P, ctx)           the tab's widgets
    The plugin side is core/src/modules_ui.h; every id here is an md_* parameter it reads or writes.

Dynamic text is a label on an int parameter whose display string the plugin supplies (as the preset list); state is a film strip on an int
parameter (frame = value); a button sets an int, or is a momentary bool the plugin counts."""
import os
from PIL import Image, ImageDraw, ImageFont

import studio
from compose_skin import B_, image, button, label
from uikit import lh, font, rr as _rr, tx as _tx, hair as _hair, fin as _fin, dim as _dim, chip_images, row_images, button_images, strip, colour_strip, hexcol

ROWS = 7                       # modules per page
NFAM = 9                       # series rows (All + eight a page)
NFAM0 = 5                      # as many of them have their parameters where the page's first build put them; the rest are appended
NTYPE = 9                      # type rows (All + the eight types)
SHOW = ("All", "Installed", "Available", "In rack", "Queued")
NSHOW = len(SHOW)
STATES = 4                     # a row's dot: none, installed, to install, to remove
BAR_FRAMES = 65                # the allowance bar: 0 .. 64 types
MAXMODS = 64                   # the thumbnails' parameter range (module order index + 1)
TYPES = ("oscillators", "filters", "amplifiers", "envelopes", "modulators", "utilities", "sequencers", "effects")
BUTTONS = ("prev", "next", "act", "apply", "clear")          # momentary
TEXTS = ("allow", "note", "apply_txt", "act_txt", "page", "title", "title2", "sub", "text0", "text1", "text2", "text3", "ctl", "in", "out", "rack", "cost", "state")
from uikit import SS

# ---- geometry (px of the 1280 x 628 page): sizes follow the touch rule, 44 px targets and bigger; label heights go through lh() ----------
HEAD_H = 66
FILTER = (32, 80, 236, 524)
LIST = (280, 80, 440, 524)
DETAIL = (732, 80, 516, 524)
ROW = dict(x=292, y=136, w=416, h=54, pitch=58)
APPLY = (860, 10, 388, 46)
CLEARQ = (716, 12, 132, 42)
BAR = (190, 48, 256, 12)
PREV = (296, 552, 96, 44)
NEXT = (608, 552, 96, 44)
THUMB = (752, 100, 180, 262)
ACT = (1068, 546, 160, 50)
VAL_Y, VAL_PITCH = 392, 32                     # the detail pane's rows (Controls ... Size)

FAMILY_COLOURS = {"SYS-100M": (214, 40, 40), "900 Series": (236, 96, 40), "BASICS": (160, 160, 166)}
SERIES_COLOURS = ("SYS-100M", "BASICS", "900 Series", "")   # the colour dots' frames 1.. (modules_ui.h seriesColour); "": any other

def family_colour(name):
    return FAMILY_COLOURS.get(name, (150, 150, 156))

def parameters():
    P = [("md_sel", "int", (0, ROWS, 0)), ("md_show", "int", (0, NSHOW - 1, 0)), ("md_fam", "int", (0, NFAM, 0)), ("md_type", "int", (0, NTYPE - 1, 0))]
    P += [("md_b_" + b, "bool", 0) for b in BUTTONS]
    P += [("md_t_" + t, "int", (0, 1023, 0)) for t in TEXTS]
    P += [("md_name%d" % r, "int", (0, 1023, 0)) for r in range(ROWS)]
    P += [("md_meta%d" % r, "int", (0, 1023, 0)) for r in range(ROWS)]
    P += [("md_state%d" % r, "int", (0, STATES - 1, 0)) for r in range(ROWS)]
    P += [("md_tcol%d" % r, "int", (0, len(TYPES), 0)) for r in range(ROWS)]
    P += [("md_fname%d" % r, "int", (0, 1023, 0)) for r in range(NFAM0)]
    P += [("md_fcnt%d" % r, "int", (0, 1023, 0)) for r in range(NFAM0)]
    P += [("md_fcol%d" % r, "int", (0, 8, 0)) for r in range(NFAM0)]
    P += [("md_tcnt%d" % r, "int", (0, 1023, 0)) for r in range(NTYPE)]
    P += [("md_bar", "int", (0, BAR_FRAMES - 1, 0)), ("md_thumb", "int", (0, MAXMODS, 0)), ("md_pending", "int", (0, 1, 0))]
    return P

def late_parameters():
    """The filter panel's tabs and the series list's pages: added after the table's first build, so at its end (make_skin.full_params)."""
    P = [("md_ftab", "int", (0, 1, 0)), ("md_b_fprev", "bool", 0), ("md_b_fnext", "bool", 0), ("md_t_fpage", "int", (0, 1023, 0)), ("md_l_fmany", "int", (0, 1, 0)),
         ("md_fdot0", "int", (0, 1, 0)), ("md_fdot1", "int", (0, 1, 0))]
    P += [("md_fname%d" % r, "int", (0, 1023, 0)) for r in range(NFAM0, NFAM)]
    P += [("md_fcnt%d" % r, "int", (0, 1023, 0)) for r in range(NFAM0, NFAM)]
    P += [("md_fcol%d" % r, "int", (0, 8, 0)) for r in range(NFAM0, NFAM)]
    return P

# ---- the layout of the list's quick filters and the filter panel (shared by the background and the widgets) --------------------------------
def show_chips():
    """[(label, x, y, w, h)]: the quick filters as chips in a row at the top of the list card."""
    out, x = [], LIST[0] + 10
    f = font("SemiBold", 17)
    for k in SHOW:
        cw = int(f.getlength(k) / SS) + 22
        out.append((k, x, LIST[1] + 10, cw, 40))
        x += cw + 4
    return out

ROW_H = 44                                     # a row of either filter list
TABS = ("Series", "Type")
def tab_chips():
    return [(FILTER[0] + 10 + i * 110, FILTER[1] + 10, 106, 44) for i in range(len(TABS))]
def filter_rows(n):
    y = FILTER[1] + 64
    return [(FILTER[0] + 10, y + r * ROW_H, FILTER[2] - 20, ROW_H) for r in range(n)]
FPREV = (FILTER[0] + 10, FILTER[1] + FILTER[3] - 54, 72, 44)
FNEXT = (FILTER[0] + FILTER[2] - 82, FILTER[1] + FILTER[3] - 54, 72, 44)

def type_list():
    """The Type tab's words and colour squares (they never change), on a ground of their own, over the series rows' place."""
    rows = filter_rows(NTYPE)
    x0, y0, w, h = rows[0][0], rows[0][1], rows[0][2], NTYPE * ROW_H
    im = Image.new("RGB", (w * SS, h * SS), studio.PANEL)
    d = ImageDraw.Draw(im)
    for r, name in enumerate(("All types",) + tuple(t.capitalize() for t in TYPES)):
        cy = r * ROW_H + ROW_H / 2
        if r:
            d.rounded_rectangle((14 * SS, (cy - 5) * SS, 24 * SS, (cy + 5) * SS), 2 * SS, fill=studio.TYPE[name.lower()])
        _tx(d, 38 if r else 16, cy, name, "Regular", 18, studio.TEXT)
    return _fin(im.convert("RGBA"), w, h).convert("RGB"), (x0, y0, w, h)

# ---- drawing --------------------------------------------------------------------------------------------------------------------------
def background(w=1280, h=628):
    """The page: title, hairlines, the three cards and the printed words that never change."""
    im = Image.new("RGB", (w * SS, h * SS), studio.BG)
    d = ImageDraw.Draw(im)
    d.rounded_rectangle((32 * SS, 22 * SS, 36 * SS, 46 * SS), 2 * SS, fill=studio.ACCENT)
    _tx(d, 48, 34, "Modules", "SemiBold", 26)
    _hair(d, 32, HEAD_H, 1248)
    for box in (FILTER, LIST, DETAIL):
        _rr(d, (box[0], box[1], box[0] + box[2], box[1] + box[3]), 10, fill=studio.PANEL, line=studio.LINE)
    # the detail card's printed labels
    dx = DETAIL[0] + 20
    _hair(d, dx, VAL_Y - 22, DETAIL[0] + DETAIL[2] - 20)
    for i, k in enumerate(("Controls", "Inputs", "Outputs", "In your rack", "Size")):
        _tx(d, dx, VAL_Y + i * VAL_PITCH, k, "SemiBold", 17, studio.MUTED)
        if i < 3:      # these three open the full list
            _tx(d, DETAIL[0] + DETAIL[2] - 24, VAL_Y + i * VAL_PITCH - 2, "\u203a", "SemiBold", 22, studio.ACCENT, "r")
    _hair(d, dx, VAL_Y + 5 * VAL_PITCH - 8, DETAIL[0] + DETAIL[2] - 20)
    return _fin(im, w, h)

def state_strip():
    """A row's state dot: nothing, installed (green), to install (accent ring with a plus), to remove (grey ring with a dash)."""
    def one(d, f, w, h):
        c = (w - 18, h / 2)             # (a picture of the kind the Live III draws is 64 px wide at least: the dot sits at its right)
        if f == 1:
            d.ellipse(((c[0] - 4) * SS, (c[1] - 4) * SS, (c[0] + 4) * SS, (c[1] + 4) * SS), fill=(79, 195, 107))
        elif f in (2, 3):
            col = studio.ACCENT if f == 2 else studio.MUTED
            d.ellipse(((c[0] - 7) * SS, (c[1] - 7) * SS, (c[0] + 7) * SS, (c[1] + 7) * SS), outline=col, width=2 * SS)
            d.line(((c[0] - 3.5) * SS, c[1] * SS, (c[0] + 3.5) * SS, c[1] * SS), fill=col, width=2 * SS)
            if f == 2:
                d.line((c[0] * SS, (c[1] - 3.5) * SS, c[0] * SS, (c[1] + 3.5) * SS), fill=col, width=2 * SS)
    return strip(range(STATES), 64, 24, one)

def pip_strip(palette, h, sq=16):
    """Frame 0 empty, then a rounded square per colour at the left of a 64 px wide frame (the Live III draws nothing narrower)."""
    def one(d, f, w, h):
        if f:
            d.rounded_rectangle((2 * SS, 2 * SS, (sq + 2) * SS, (h - 2) * SS), 3 * SS, fill=palette[f - 1])
    return strip(range(len(palette) + 1), 64, h, one)

def bar_strip(w, h):
    def one(d, n, w, h):
        _rr(d, (0, 0, w, h), h / 2, fill=studio.WELL)
        if n:
            _rr(d, (0, 0, max(h, int(w * n / (BAR_FRAMES - 1))), h), h / 2, fill=studio.ACCENT)
    return strip(range(BAR_FRAMES), w, h, one)

def thumb(card_png, box):
    """A card's picture fitted in `box` (w, h), its own proportions, on a transparent ground."""
    bw, bh = box
    im = Image.open(card_png).convert("RGBA")
    k = min(bw / im.width, bh / im.height)
    im = im.resize((max(1, int(im.width * k)), max(1, int(im.height * k))), Image.LANCZOS)
    out = Image.new("RGBA", (bw, bh), (0, 0, 0, 0))
    out.alpha_composite(im, ((bw - im.width) // 2, (bh - im.height) // 2))
    return out

def thumb_widget(P, save, t, card_png, ti):
    """A module's card picture on the detail pane, shown when md_thumb is `ti` (its position in the list + 1)."""
    slug = "".join(c for c in t.lower() if c.isalnum())
    f = save(thumb(card_png, THUMB[2:]), "md_thumb_%s.png" % slug)
    return image("thumb %s" % t, f, B_(*THUMB), ind=["IndexedEnabling/%s/%d/%s" % (ti, MAXMODS + 1, P["md_thumb"])])

def touch(name, save, handle, box):
    """A clear button over a labelled one: a label bound to a value takes the touch from what lies under it, so the touch goes on top."""
    f = save(Image.new("RGBA", box[2:], (255, 255, 255, 3)), "md_touch_%dx%d.png" % box[2:])
    return button(name, f, f, "ResetOnGestureEnd/" + handle, B_(*box), 1, 1, "Hold")

# ---- the full list: a module's controls, inputs or outputs, over the detail pane (the action row stays under it) ----------------------------
SHEET = (DETAIL[0], DETAIL[1], DETAIL[2], 458)
LINES, LINE_Y, LINE_H = 10, SHEET[1] + 70, 33

def full_list(P, save):
    x, y, w, h = SHEET
    closed = ["IndexedEnabling/0/4/" + P["md_list"]]
    clear = save(Image.new("RGBA", (8, 8), (255, 255, 255, 3)), "md_clear8.png")
    out = [button("list open %d" % (i + 1), clear, clear, P["md_list"], B_(DETAIL[0] + 12, VAL_Y + i * VAL_PITCH - 16, DETAIL[2] - 24, VAL_PITCH),
                  i + 1, 4, ind=closed) for i in range(3)]
    sheet = Image.new("RGBA", (w * SS, h * SS), (0, 0, 0, 0))
    _rr(ImageDraw.Draw(sheet), (0, 0, w, h), 10, fill=studio.PANEL, line=studio.LINE)
    # one set of widgets for each of the three lists shown, since a widget can only be tied to one value
    for kind, name in enumerate(("Controls", "Inputs", "Outputs"), 1):
        on_kind = ["IndexedEnabling/%d/4/%s" % (kind, P["md_list"])]
        out.append(image("list sheet %d" % kind, save(sheet.resize((w, h), Image.LANCZOS), "md_sheet.png"), B_(x, y, w, h), ind=on_kind))
        for n, text in enumerate(("Controls", "Inputs", "Outputs")):
            on, off = chip_images(118, 40, text)
            out.append(button("list %d chip %d" % (kind, n), save(on, "md_lchip_%d_on.png" % n), save(off, "md_lchip_%d_off.png" % n), P["md_list"],
                              B_(x + 16 + n * 126, y + 14, 118, 40), n + 1, 4, ind=on_kind))
        gi = button_images(96, 40, "ghost", "Close")
        out.append(button("list %d close" % kind, save(gi[0], "md_lclose_on.png"), save(gi[1], "md_lclose.png"), P["md_list"],
                          B_(x + w - 112, y + 14, 96, 40), 0, 4, ind=on_kind))
        for i in range(2 * LINES):
            out.append(label(P["md_l%d" % i], B_(x + 20 + (i // LINES) * (w // 2), LINE_Y + (i % LINES) * LINE_H, w // 2 - 30, 30), lh(19),
                             hexcol((226, 226, 230)), ind=on_kind, weight="Regular"))
        more = button_images(110, 40, "ghost", "More")
        out.append(button("list %d more" % kind, save(more[0], "md_lmore_on.png"), save(more[1], "md_lmore.png"), "ResetOnGestureEnd/" + P["md_b_more"],
                          B_(x + w - 126, y + h - 50, 110, 40), 1, 1, "Hold",
                          ind=on_kind + ["IndexedEnabling/1/2/" + P["md_l_many"]]))     # only a list longer than a page has it
        out.append(label(P["md_l_page"], B_(x + w - 240, y + h - 50, 100, 40), lh(18), hexcol(studio.MUTED), ind=on_kind, just="horizontallyRight", weight="Regular"))
    return out

# ---- the tab ------------------------------------------------------------------------------------------------------------------------
def tab(P, save, order, card_file, families, ind=None):
    """The tab's widgets. P: parameter name -> handle; save(img, name) -> file name; order: the store's module types in order;
    card_file(t) -> a path to the module's card picture; families: [(name, colour)] to give the family rows their squares."""
    out = [image("modules", save(background().convert("RGB"), "modules.png"), B_(0, 0, 1280, 628))]
    txt, text2 = hexcol(studio.TEXT), hexcol(studio.MUTED)
    soft = hexcol((214, 214, 218))
    # header
    out.append(label(P["md_t_allow"], B_(190, 8, 300, 34), lh(20), txt))
    out.append(image("allowance bar", save(bar_strip(BAR[2], BAR[3]), "md_bar.png"), B_(*BAR), P["md_bar"], BAR_FRAMES))
    out.append(label(P["md_t_note"], B_(440, 12, 264, 36), lh(18), hexcol(studio.ACCENT), just="horizontallyRight"))
    gi = button_images(CLEARQ[2], CLEARQ[3], "ghost", "Clear queue")
    out.append(button("md clear", save(gi[0], "md_ghost_clear_on.png"), save(gi[1], "md_ghost_clear.png"), "ResetOnGestureEnd/" + P["md_b_clear"],
                      B_(*CLEARQ), 1, 1, "Hold"))
    pi = button_images(APPLY[2], APPLY[3], "primary")
    out.append(button("md apply", save(pi[0], "md_apply_on.png"), save(pi[1], "md_apply.png"), "ResetOnGestureEnd/" + P["md_b_apply"], B_(*APPLY), 1, 1, "Hold"))
    out.append(image("apply disabled", save(pi[2], "md_apply_off.png"), B_(*APPLY), ind=["IndexedEnabling/0/2/" + P["md_pending"]]))
    out.append(label(P["md_t_apply_txt"], B_(*APPLY), lh(20), hexcol((255, 255, 255)), just="horizontallyCentred"))
    out.append(touch("md apply touch", save, P["md_b_apply"], APPLY))
    # the list's quick filters
    for n, (k, x, y, w, h) in enumerate(show_chips()):
        on, off = chip_images(w, h, k)
        out.append(image("show %s off" % k, save(off, "md_chip_%d_off.png" % n), B_(x, y, w, h)))
        out.append(button("show %d" % n, save(on, "md_chip_%d_on.png" % n), save(Image.new("RGBA", (w, h), (255, 255, 255, 3)), "md_chip_touch.png"),
                          P["md_show"], B_(x, y, w, h), n, NSHOW))
    # the filter panel: two tabs, Series and Type; both filters work together, and a dot on a tab says its filter is on
    on_tab = [["IndexedEnabling/%d/2/%s" % (i, P["md_ftab"])] for i in range(2)]
    for i, (x, y, w, h) in enumerate(tab_chips()):
        on, off = chip_images(w, h, TABS[i])
        out.append(image("filter tab %d off" % i, save(off, "md_tab_%d_off.png" % i), B_(x, y, w, h)))
        out.append(button("filter tab %d" % i, save(on, "md_tab_%d_on.png" % i), save(Image.new("RGBA", (w, h), (255, 255, 255, 3)), "md_tab_touch.png"),
                          P["md_ftab"], B_(x, y, w, h), i, 2))
        dot = Image.new("RGBA", (64 * SS, 12 * SS), (0, 0, 0, 0))
        ImageDraw.Draw(dot).ellipse((52 * SS, 2 * SS, 60 * SS, 10 * SS), fill=studio.ACCENT)
        out.append(image("filter dot %d" % i, save(dot.resize((64, 12), Image.LANCZOS), "md_fdot.png"), B_(x + w - 66, y + 4, 64, 12),
                         ind=["IndexedEnabling/1/2/" + P["md_fdot%d" % i]]))
    fcol = [c for _, c in families]
    pal8 = fcol + [studio.MUTED] * (8 - len(fcol))
    for n, (x, y, w, h) in enumerate(filter_rows(NFAM)):
        on, off = row_images(w, h)
        out.append(image("family colour %d" % n, save(pip_strip(pal8, 16), "md_fcol.png"), B_(x + 12, y + (h - 16) // 2, 64, 16), P["md_fcol%d" % n], 9, ind=on_tab[0]))
        out.append(label(P["md_fname%d" % n], B_(x + 38, y, w - 90, h), lh(20), soft, ind=on_tab[0]))
        out.append(label(P["md_fcnt%d" % n], B_(x + w - 56, y, 46, h), lh(17), text2, just="horizontallyRight", weight="Regular", ind=on_tab[0]))
        # (the button goes last, on top: a label bound to a value takes the touch from whatever lies under it)
        out.append(button("family %d" % n, save(on, "md_frow_on.png"), save(off, "md_frow_off.png"), P["md_fam"], B_(x, y, w, h), n, NFAM + 1, ind=on_tab[0]))
    many = on_tab[0] + ["IndexedEnabling/1/2/" + P["md_l_fmany"]]      # only a list longer than a page has these
    for key, box, text in (("fprev", FPREV, "Prev"), ("fnext", FNEXT, "Next")):
        gp = button_images(box[2], box[3], "ghost", text)
        out.append(button("md " + key, save(gp[0], "md_%s_on.png" % key), save(gp[1], "md_%s.png" % key), "ResetOnGestureEnd/" + P["md_b_" + key], B_(*box), 1, 1, "Hold", ind=many))
    out.append(label(P["md_t_fpage"], B_(FPREV[0] + FPREV[2], FPREV[1], FNEXT[0] - FPREV[0] - FPREV[2], FPREV[3]), lh(17), text2, just="horizontallyCentred", weight="Regular", ind=many))
    types_im, box = type_list()
    out.append(image("type list", save(types_im, "md_types.png"), B_(*box), ind=on_tab[1]))
    for n, (x, y, w, h) in enumerate(filter_rows(NTYPE)):
        on, off = row_images(w, h)
        out.append(label(P["md_tcnt%d" % n], B_(x + w - 56, y, 46, h), lh(17), text2, just="horizontallyRight", weight="Regular", ind=on_tab[1]))
        out.append(button("type %d" % n, save(on, "md_trow_on.png"), save(off, "md_trow_off.png"), P["md_type"], B_(x, y, w, h), n, NTYPE, ind=on_tab[1]))
    # the list
    lon, loff = row_images(ROW["w"], ROW["h"])
    pal = [studio.TYPE[t] for t in TYPES]
    for r in range(ROWS):
        y = ROW["y"] + r * ROW["pitch"]
        out.append(image("type colour %d" % r, save(pip_strip(pal, 28), "md_tcol.png"), B_(ROW["x"] + 10, y + 13, 64, 28), P["md_tcol%d" % r], len(pal) + 1))
        out.append(label(P["md_name%d" % r], B_(ROW["x"] + 42, y + 1, ROW["w"] - 84, 31), lh(22), txt))
        out.append(label(P["md_meta%d" % r], B_(ROW["x"] + 42, y + 31, ROW["w"] - 84, 22), lh(16), text2, weight="Regular"))
        out.append(image("state %d" % r, save(state_strip(), "md_state.png"), B_(ROW["x"] + ROW["w"] - 70, y + 15, 64, 24), P["md_state%d" % r], STATES))
        out.append(button("module row %d" % r, save(lon, "md_row_on.png"), save(loff, "md_row_off.png"), P["md_sel"], B_(ROW["x"], y, ROW["w"], ROW["h"]),
                          r + 1, ROWS + 1))
    for key, box, text in (("prev", PREV, "Prev"), ("next", NEXT, "Next")):
        gp = button_images(box[2], box[3], "ghost", text)
        out.append(button("md " + key, save(gp[0], "md_%s_on.png" % key), save(gp[1], "md_%s.png" % key), "ResetOnGestureEnd/" + P["md_b_" + key], B_(*box), 1, 1, "Hold"))
    out.append(label(P["md_t_page"], B_(PREV[0] + 90, PREV[1], NEXT[0] - PREV[0] - 100, PREV[3]), lh(18), text2, just="horizontallyCentred", weight="Regular"))
    # the detail pane
    for k, t in enumerate(order):
        out.append(thumb_widget(P, save, t, card_file(t), k + 1))
    tx = THUMB[0] + THUMB[2] + 18
    tw = DETAIL[0] + DETAIL[2] - 20 - tx
    out.append(label(P["md_t_title"], B_(tx, 96, tw, 34), lh(23), txt))
    out.append(label(P["md_t_title2"], B_(tx, 128, tw, 34), lh(23), txt))
    out.append(label(P["md_t_sub"], B_(tx, 166, tw, 28), lh(17), text2, weight="Regular"))
    for i in range(4):
        out.append(label(P["md_t_text%d" % i], B_(tx, 200 + i * 30, tw, 30), lh(18), soft, weight="Regular"))
    vx = DETAIL[0] + 148
    for i, key in enumerate(("ctl", "in", "out", "rack", "cost")):
        out.append(label(P["md_t_" + key], B_(vx, VAL_Y + i * VAL_PITCH - 15, DETAIL[0] + DETAIL[2] - (44 if i < 3 else 20) - vx, 30), lh(18), soft, weight="Regular"))
    out.append(label(P["md_t_state"], B_(DETAIL[0] + 20, ACT[1], 300, ACT[3]), lh(20), soft))
    ai = button_images(ACT[2], ACT[3], "ghost")
    out.append(button("md act", save(ai[0], "md_act_on.png"), save(ai[1], "md_act.png"), "ResetOnGestureEnd/" + P["md_b_act"], B_(*ACT), 1, 1, "Hold"))
    out.append(label(P["md_t_act_txt"], B_(*ACT), lh(20), txt, just="horizontallyCentred"))
    out.append(touch("md act touch", save, P["md_b_act"], ACT))
    out += full_list(P, save)
    return [w for w in out if w]

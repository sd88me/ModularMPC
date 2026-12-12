"""What makes the skin ModularMPC's (core/tools/make_skin.py imports this and cards.py): each pack's names and Q-Link layouts,
in the combined rack's profile."""
from cardlib import UNIT_PX
from packs import cards_of, pack_of, ranks

NAME = "ModularMPC"                     # on the plugin's own pages; a card carries its pack's name
UNIT = UNIT_PX
PROFILE = "rack"                        # core/tools/make_skin.py RACK
TAGS = 48                                # cable numbers shown (the family plugins keep 24)
UI_KIT = True                           # the plugins' own pages in the shared look (core/tools/uikit.py)
THEME = "studio"                        # core/tools/studio.py; the cards keep their packs' styles
_PACKS = pack_of()
_OF = {}
for _p, _c in zip(_PACKS, cards_of()):  # (a name two packs share is the first pack's)
    for _t in _c.CARDS:
        _OF.setdefault(_t, _p)
SINGLES = tuple(s for p in _PACKS for s in p.SINGLES)
SHORT = {k: v for p in _PACKS for k, v in p.SHORT.items()}

_RANKS = ranks()

def rank(t):
    return _RANKS.get(t, 100000)

def picker_style(t):
    """A module's picker tile wears its series' looks (its pack.py PICKER_TILE)."""
    return getattr(_OF[t], "PICKER_TILE", None) if t in _OF else None

def card_style(t):
    return getattr(_OF[t], "CARD_STYLE", None) if t in _OF else None

def card_art(t, items, units, px):
    """A series that draws its own cards (the 900 Series)."""
    f = getattr(_OF[t], "card_art", None) if t in _OF else None
    return f(t, items, units, px) if f else None

def moving_frames(t, i, px):
    f = getattr(_OF[t], "moving_frames", None) if t in _OF else None
    return f(t, i, px) if f else None

def slider_cap(t, w, h):
    f = getattr(_OF[t], "slider_cap", None) if t in _OF else None
    return f(t, w, h) if f else None

def brand(t):
    return getattr(_OF[t], "SERIES", _OF[t].NAME) if t in _OF else NAME

def shown_name(t):
    return _OF[t].shown_name(t) if t in _OF else t

def short_control(n, t):
    return _OF[t].short_control(n, t) if t in _OF else n

def section_spans(t, w):
    return _OF[t].section_spans(t, w)

def qlink_layout():
    out = {}
    for p in _PACKS:
        for t, v in p.qlink_layout().items():
            out.setdefault(t, v)
    return out

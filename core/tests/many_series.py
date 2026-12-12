#!/usr/bin/env python3
"""A store whose modules are shared out over ten made-up series, "S1" .. "S10", more than the Modules page and the picker hold at once:
    python3 core/tests/many_series.py <store.json> (rewritten in place)"""
import json, sys

S = json.load(open(sys.argv[1]))
mods, chips = S["picker"]["modules"], S["picker"]["images"]["chip"]
spare = next(iter(chips.values()))
for i, t in enumerate(S["order"]):
    mods[t]["family"] = "S%d" % (i % 10 + 1)
for i in range(10):
    chips["S%d" % (i + 1)] = spare
json.dump(S, open(sys.argv[1], "w"), separators=(",", ":"))

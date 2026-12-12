#!/bin/sh
# C++ composer (core/src/skin_compose.h) against core/tools/compose_skin.py: TUI.json and rackset.txt byte for byte, cells.png pixel for pixel.
#   core/tests/compose_check.sh <store dir>
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
STORE="${1:-$HERE/../../modular/store}"
W="$(mktemp -d)"
trap 'rm -rf "$W"' EXIT
g++ -std=c++17 -O2 -Wall -I "$HERE/../src" "$HERE/compose_test.cpp" -o "$W/compose_test"
run() { # name ids...
	n="$1"; shift
	mkdir -p "$W/py_$n/skin" "$W/cc_$n/skin"
	python3 "$HERE/../tools/compose_skin.py" "$STORE" "$W/py_$n/skin" "$@" > /dev/null
	"$W/compose_test" "$STORE" "$W/cc_$n/skin" "$@" > /dev/null
	cmp "$W/py_$n/skin/TUI.json" "$W/cc_$n/skin/TUI.json"
	cmp "$W/py_$n/skin/../rackset.txt" "$W/cc_$n/skin/../rackset.txt"
	python3 - "$W/py_$n/skin/cells.png" "$W/cc_$n/skin/cells.png" <<'P'
import sys
from PIL import Image
a, b = (Image.open(p).convert("RGBA") for p in sys.argv[1:3])
assert a.size == b.size and a.tobytes() == b.tobytes(), "cells.png differs"
P
	echo "ok: $n"
}
run all
run few sysm100.110 sysm100.140 basics.vco sys55.921
run one sysm100.110
# more series than the picker's row holds: its chips come in runs (core/tests/many_series.py)
cp -r "$STORE" "$W/many" && python3 "$HERE/many_series.py" "$W/many/store.json"
STORE="$W/many"
run "ten series"

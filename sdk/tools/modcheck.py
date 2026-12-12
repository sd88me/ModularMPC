#!/usr/bin/env python3
"""modcheck: everything that decides whether a pack of modules will behave in ModularMPC, without a device.

    python3 sdk/tools/modcheck.py <pack folder> [--update-lock] [--budget PERCENT] [--skip-run]
    python3 sdk/tools/modcheck.py --add addSysm100 --entries cm/entries.h sys-100m        (a pack without a pack.json: its registry function)

What it does, in order (each is a rule of sdk/docs/CONTRACT.md):
  1. pack.json: the manifest (series, author, licence, third-party code).
  2. builds sdk/tools/conform.cpp against the pack's registry and runs it: names, limits, finite and bounded outputs, determinism,
     reset, sample rates, lamps, CPU, denormals (CONTRACT 1, 3, 4).
  3. names against the catalogue (the plugin's store and the packs of packs/registry.json): ids and types may not repeat another pack's (CONTRACT 2).
  4. the cards (tools/cards.py) against the engine's jacks, controls and lamps, then geometry: spacing, edges, the Q-Link strip (CONTRACT 5).
     A pack that copies a hardware panel says "geometry": "faithful" in pack.json: tight spacing is then a warning.
  5. the Q-Link layout (tools/pack.py): names exist, rows of four, controls missing from it listed.
  6. modules.lock: ids, jack and control order and switch sizes are append-only (CONTRACT 2). --update-lock records the current state;
     commit it with the pack, and from then on the check refuses a change that would break a saved patch.
Exit status 0: nothing failed (warnings are for the reviewer to read)."""
import argparse, importlib.util, json, math, os, re, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
CORE = os.path.join(REPO, "core")

ALLOWED_LICENCES = {"AGPL-3.0-only", "AGPL-3.0-or-later", "GPL-3.0-only", "GPL-3.0-or-later", "LGPL-3.0-only", "LGPL-3.0-or-later",
                    "LGPL-2.1-or-later", "MIT", "BSD-2-Clause", "BSD-3-Clause", "ISC", "Apache-2.0", "MPL-2.0", "Zlib", "CC0-1.0"}
BRANDS = ("moog", "roland", "korg", "buchla", "oberheim", "sequential", "yamaha", "doepfer", "make noise", "mutable", "intellijel", "verbos", "vcv", "akai",
          "arturia", "behringer", "sherman", "serge", "emu ", "ensoniq", "casio", "nord ")

fails, warns = 0, 0

def fail(msg):
    global fails
    fails += 1
    print("FAIL", msg)

def warn(msg):
    global warns
    warns += 1
    print("WARN", msg)

def ok(msg):
    print("ok  ", msg)

# ---- 1. manifest ------------------------------------------------------------------------------------------------------------------
def manifest(pack, args):
    path = os.path.join(pack, "pack.json")
    m = {}
    if os.path.exists(path):
        try:
            m = json.load(open(path))
        except ValueError as e:
            fail("pack.json is not valid JSON: %s" % e)
            return {}
    if args.add:
        m["add"] = args.add
    if args.entries:
        m["entries"] = args.entries
    for k in ("pack", "series", "add", "entries", "author", "licence"):
        if not m.get(k) and not (k in ("pack", "series", "author", "licence") and args.add):
            fail("pack.json lacks '%s'" % k)
    if m.get("licence") and m["licence"] not in ALLOWED_LICENCES:
        fail("licence '%s' is not one this AGPL-3.0 project can take (allowed: %s)" % (m["licence"], ", ".join(sorted(ALLOWED_LICENCES))))
    for t in m.get("third_party", []):
        for k in ("name", "licence", "url"):
            if not t.get(k):
                fail("third_party entry %s lacks '%s'" % (t.get("name", "?"), k))
        if t.get("licence") and t["licence"] not in ALLOWED_LICENCES:
            fail("third-party code '%s' is under '%s', which this project cannot take" % (t.get("name"), t["licence"]))
    if m.get("pack") and not re.fullmatch(r"[a-z0-9][a-z0-9-]*", m["pack"]):
        fail("pack name '%s' must be lowercase letters, digits and hyphens" % m["pack"])
    if m.get("series") and any(b in m["series"].lower() + " " for b in BRANDS):
        warn("series name '%s' looks like a trade name: no trademarks in names (CONTRACT 6)" % m["series"])
    if not fails:
        ok("manifest: %s by %s, %s" % (m.get("series", "?"), m.get("author", "?"), m.get("licence", "?")))
    return m

# ---- 2. build and run conform -------------------------------------------------------------------------------------------------------
def build_conform(pack, m, out):
    os.makedirs(out, exist_ok=True)
    exe = os.path.join(out, "conform")
    cmd = ["g++", "-std=c++17", "-O2", "-Wall", "-Wextra", "-I", os.path.join(CORE, "src"), "-I", os.path.join(CORE, "src", "cm"),
           "-I", os.path.join(pack, "src"), "-DPACK_ADD=%s" % m["add"], '-DPACK_ENTRIES="%s"' % m["entries"],
           os.path.join(HERE, "conform.cpp"), "-o", exe]
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode:
        fail("the pack does not compile against the core:\n" + "\n".join(r.stderr.splitlines()[:25]))
        return None
    if r.stderr.strip():
        warn("compiler warnings (-Wall -Wextra):\n" + "\n".join(r.stderr.splitlines()[:12]))
    ok("compiles against the core (-Wall -Wextra)")
    return exe

def parse_dump(text):
    mods, cur = {}, None
    for line in text.splitlines():
        k, _, rest = line.partition(" ")
        if k == "MODULE":
            cur = rest
            mods[cur] = {"id": "", "cats": "", "desc": "", "J": [], "C": [], "L": [], "W": None}
        elif k == "I":
            f = (rest.split("|", 2) + ["", ""])[:3]       # (the lock keeps the id only)
            mods[cur]["id"], mods[cur]["cats"], mods[cur]["desc"] = f
        elif k == "J":
            n, d = rest.split("|")
            mods[cur]["J"].append((n, int(d)))
        elif k == "C":
            f = (rest.split("|") + ["0"])[:3]             # (the lock keeps name and steps)
            n, s, v = f[0], f[1], f[2] if len(f) > 2 else "0"
            mods[cur]["C"].append((n, int(s), float(v)))
        elif k == "L":
            mods[cur]["L"].append(rest)
        elif k == "W":
            mods[cur]["W"] = float(rest)
    return mods

# ---- 3. catalogue clashes ------------------------------------------------------------------------------------------------------------
def catalogue():
    """type -> id of every module there is: the plugin's own (its store) and every pack in packs/registry.json that is in this repository
    (read from the pack's entries.h, which is append only: ids and types never change)."""
    path = os.path.join(REPO, "modular", "store", "store.json")
    if not os.path.exists(path):
        return None
    found = {t: v["id"] for t, v in json.load(open(path))["modules"].items()}
    reg = os.path.join(REPO, "packs", "registry.json")
    if os.path.exists(reg):
        for e in json.load(open(reg))["packs"]:
            f = os.path.join(REPO, e.get("path", ""), "src", "cm", "entries.h")
            if e.get("source") == "this" and os.path.exists(f):
                for i, t in re.findall(r'\{"([a-z0-9_\-]+\.[a-z0-9_\-]+)",\s*"([^"]+)"', open(f).read()):
                    found.setdefault(t, i)
    return found

def check_catalogue(pack, mods):
    store = catalogue()
    if store is None:
        warn("modular/store/store.json not found: names not compared with the catalogue")
        return
    ids = {v: t for t, v in store.items()}
    # the pack's own entries are in the catalogue when it is already part of ModularMPC: those are the same modules, not clashes
    bad = 0
    for t, d in mods.items():
        if d["id"] in ids and ids[d["id"]] != t:
            fail("id %s is already the catalogue's %s" % (d["id"], ids[d["id"]])); bad += 1
        if t in store and store[t] != d["id"]:
            fail("type '%s' is already in the catalogue as %s" % (t, store[t])); bad += 1
    if not bad:
        ok("ids and type names do not clash with the catalogue (%d modules)" % len(store))

# ---- 4. cards ------------------------------------------------------------------------------------------------------------------------
def load_py(path, name):
    spec = importlib.util.spec_from_file_location(name, path)
    mod = importlib.util.module_from_spec(spec)
    sys.modules[name] = mod
    spec.loader.exec_module(mod)
    return mod

RADIUS = dict(jack=6.0, led=2.5, button=4.5)  # mm each part takes (a jack's nut, an LED's bezel, a push button)

def footprint(i):
    k = i["kind"]
    if k == "knob":
        return (i["x"], i["y"], i["d"] / 2 + 1.0)
    if k == "jack":
        return (i["x"], i["y"], RADIUS["jack"])
    if k == "led":
        return (i["x"], i["y"], RADIUS["led"])
    if k == "button":
        return (i["x"], i["y"], RADIUS["button"])
    if k == "switch":
        n = len(i["values"])
        return (i["x"], i["y"], 4.0 + 1.2 * n)
    if k == "slider":
        return (i["x"], (i["y0"] + i["y1"]) / 2, 5.0)
    return None

def label(i):
    return "%s %s" % (i["kind"], i.get("name", i.get("text", "")))

def check_cards(pack, mods, cardlib, faithful=False):
    sys.path[:0] = [os.path.join(pack, "tools"), os.path.join(CORE, "tools")]
    try:
        cards = load_py(os.path.join(pack, "tools", "cards.py"), "pack_cards")
    except Exception as e:                      # noqa: BLE001 (any failure to load is a finding)
        fail("tools/cards.py does not load: %r" % e)
        return None, None
    CARDS = cards.CARDS
    for t in CARDS:
        if t not in mods:
            fail("card '%s' has no module of that type in the registry" % t)
    dump = os.path.join(pack, "build", "sdk", "modules.txt")
    before = fails
    import io, contextlib
    buf = io.StringIO()
    with contextlib.redirect_stdout(buf):
        bad = cards.check(CARDS, dump)
    for line in buf.getvalue().splitlines():
        if line.startswith("cards check:"):
            continue
        fail("cards: " + line)
    if not bad:
        ok("every card matches its module: jacks, controls and lamps by name")
    U, H, TOPJ = cardlib.U, cardlib.H, cardlib.TOPJ
    for t, (units, items) in CARDS.items():
        w = units * U
        if units not in (0.5, 1, 1.5, 2, 2.5, 3, 4):
            warn("%s: width %s units is unusual (0.5 steps: half units are 34.8 mm)" % (t, units))
        parts = [(i, footprint(i)) for i in items if footprint(i)]
        controls = [i for i, _ in parts if i["kind"] != "jack" and i["kind"] != "led"]
        tight = warn if faithful else fail      # a recreation of a hardware panel keeps the original's spacing: the reviewer looks
        for a in range(len(parts)):
            ia, fa = parts[a]
            if fa[0] < 3.5 or fa[0] > w - 3.5 or fa[1] > H - 3.5:
                tight("%s: %s is too near the card's edge (centre 3.5 mm or more in)" % (t, label(ia)))
            if 11 < fa[1] < 20:
                tight("%s: %s sits in the Q-Link strip (11-20 mm from the top: that is the touch area of the header)" % (t, label(ia)))
            for b in range(a + 1, len(parts)):
                ib, fb = parts[b]
                d = math.hypot(fa[0] - fb[0], fa[1] - fb[1])
                if ia["kind"] == "jack" and ib["kind"] == "jack" and d < 15 - 1e-6:
                    tight("%s: jacks %s and %s are %.1f mm apart (15 mm or more)" % (t, ia["name"], ib["name"], d))
                elif d < fa[2] + fb[2] - 1e-6 and not (ia["kind"] == "led" or ib["kind"] == "led"):
                    tight("%s: %s and %s overlap (%.1f mm apart, need %.1f)" % (t, label(ia), label(ib), d, fa[2] + fb[2]))
                elif d < fa[2] + fb[2] - 1e-6:
                    warn("%s: %s and %s touch" % (t, label(ia), label(ib)))
        for i in items:
            if i["kind"] == "knob" and i["d"] < 10:
                fail("%s: knob %s is %.0f mm (10 mm or more: a finger)" % (t, i["name"], i["d"]))
            if i["kind"] == "text" and i["size"] < 1.7:
                fail("%s: text '%s' is %.1f mm high (1.7 mm or more)" % (t, i["text"], i["size"]))
        if not any(i["kind"] == "text" and i.get("pill") for i in items):
            warn("%s: no header (the pill title from head())" % t)
    if fails == before:
        ok("card geometry: spacing, edges, Q-Link strip, sizes")
    return cards, CARDS

def check_print(pack, outdir, faithful=False):
    """core/tools/audit.py: the printed art against itself and against the parts' room (needs Pillow). Parts on parts and print near the edge
    fail (the edge only warns for a "faithful" pack); print touching print or a part is a warning (the shipped cards have a few: a title against a screw)."""
    try:
        import PIL                                               # noqa: F401
    except ImportError:
        warn("Pillow is not installed: the print-clash audit was skipped (pip install pillow)")
        return
    env = dict(os.environ, PACK=pack)
    r = subprocess.run([sys.executable, os.path.join(CORE, "tools", "audit.py"), outdir], capture_output=True, text=True, env=env)
    if r.returncode:
        warn("the print audit did not run: " + (r.stderr.strip().splitlines() or ["?"])[-1])
        return
    before = fails
    for line in r.stdout.splitlines():
        m = re.match(r"(\S+)\s+#\d+\s+(INK|PART|PARTS|EDGE)\s+(.*)", line)
        if not m:
            continue
        (fail if m.group(2) == "PARTS" or (m.group(2) == "EDGE" and not faithful) else warn)("print: %s %s %s (picture: %s)" % (m.group(1), m.group(2), m.group(3).strip(), os.path.join(outdir, "audit_%s.png" % m.group(1))))
    if fails == before:
        ok("print audit: no parts on parts, nothing off the edge")

# ---- 5. Q-Links ----------------------------------------------------------------------------------------------------------------------
def check_qlinks(pack, mods, CARDS):
    try:
        pk = load_py(os.path.join(pack, "tools", "pack.py"), "pack_pack")
    except Exception as e:                      # noqa: BLE001
        fail("tools/pack.py does not load: %r" % e)
        return
    layout = pk.qlink_layout()
    before = fails
    for t in CARDS:
        names = [c[0] for c in mods.get(t, {"C": []})["C"]]
        if t not in layout:
            if names:
                fail("tools/pack.py: qlink_layout() has no entry for %s (it has controls)" % t)
            continue
        used = []
        for title, rows in layout[t]:
            inside = []
            if len(rows) > 4:
                fail("%s: section '%s' has %d rows of Q-Links (4 at most: 16 Q-Links)" % (t, title, len(rows)))
            for r in rows:
                if len(r) > 4:
                    fail("%s: a Q-Link row has %d controls (4 at most)" % (t, len(r)))
                for n in r:
                    if n not in names:
                        fail("%s: Q-Link control '%s' is not a control of the module" % (t, n))
                    used.append(n)
                    inside.append(n)
            if len(set(inside)) != len(inside):
                fail("%s: a control is on two Q-Links of section '%s'" % (t, title))
        left = [n for n in names if n not in used]
        if left:
            warn("%s: no Q-Link for %s (touchscreen only)" % (t, ", ".join(left)))
    for t in layout:
        if t not in CARDS:
            fail("tools/pack.py: qlink_layout() names %s, which has no card" % t)
    if fails == before:
        ok("Q-Link layouts: names exist, rows of four")

# ---- 6. the lock ---------------------------------------------------------------------------------------------------------------------
def lock_text(mods, CARDS=None):
    out = ["# modules.lock: written by sdk/tools/modcheck.py --update-lock. Order matters: saved patches hold jack and control numbers.",
           "# Never edit by hand. A change that breaks a saved patch fails the check; appending (new modules, jacks, controls at the end) is allowed."]
    for t, d in mods.items():
        out.append("MODULE %s" % t)
        out.append("I %s" % d["id"])
        if CARDS and t in CARDS:
            out.append("W %g" % CARDS[t][0])          # the card's width in units: a saved patch holds it in half units
        out += ["J %s|%d" % j for j in d["J"]]
        out += ["C %s|%d" % (c[0], c[1]) for c in d["C"]]
        out += ["L %s" % l for l in d["L"]]
    return "\n".join(out) + "\n"

def check_lock(pack, mods, update, CARDS=None):
    path = os.path.join(pack, "modules.lock")
    if update:
        open(path, "w").write(lock_text(mods, CARDS))
        ok("modules.lock written (%d modules): commit it with the pack" % len(mods))
        return
    if not os.path.exists(path):
        warn("no modules.lock: run with --update-lock and commit the file (it protects saved patches)")
        return
    old = parse_dump(open(path).read())
    before = fails
    for t, o in old.items():
        n = mods.get(t)
        if n is None:
            fail("module '%s' (%s) is gone: saved patches hold it. Keep it, and mark it superseded in its description." % (t, o["id"]))
            continue
        if n["id"] != o["id"]:
            fail("%s: id changed from %s to %s" % (t, o["id"], n["id"]))
        if o["W"] is not None and CARDS and t in CARDS and CARDS[t][0] != o["W"]:
            fail("%s: the card's width changed from %g to %g units: saved patches hold it in half units. Make a new module id for a new width." % (t, o["W"], CARDS[t][0]))
        for kind, label_ in (("J", "jack"), ("L", "lamp")):
            ov, nv = o[kind], n[kind]
            if nv[:len(ov)] != ov:
                fail("%s: %ss changed or reordered (was %s; now %s). Append new ones at the end." % (t, label_, [x if isinstance(x, str) else x[0] for x in ov], [x if isinstance(x, str) else x[0] for x in nv]))
        ov, nv = [(c[0], c[1]) for c in o["C"]], [(c[0], c[1]) for c in n["C"]]
        if nv[:len(ov)] != ov:
            fail("%s: controls changed, reordered or resized (was %s; now %s). Append new ones at the end." % (t, ov, nv))
    new = [t for t in mods if t not in old]
    grown = [t for t in mods if t in old and (len(mods[t]["J"]) > len(old[t]["J"]) or len(mods[t]["C"]) > len(old[t]["C"]) or len(mods[t]["L"]) > len(old[t]["L"]))]
    if fails == before:
        ok("modules.lock: nothing a saved patch holds has changed")
    if new or grown:
        warn("modules.lock is behind the pack (new: %s; grown: %s): run --update-lock and commit" % (", ".join(new) or "-", ", ".join(grown) or "-"))

# ---- main ----------------------------------------------------------------------------------------------------------------------------
def main():
    global fails, warns
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("pack")
    ap.add_argument("--add")
    ap.add_argument("--entries")
    ap.add_argument("--update-lock", action="store_true")
    ap.add_argument("--budget", type=float, default=5.0, help="CPU a module may take, percent of one core at the PC's speed (default 5)")
    ap.add_argument("--faithful", action="store_true", help="the cards copy a hardware panel: spacing findings are warnings (or pack.json \"geometry\": \"faithful\")")
    ap.add_argument("--skip-run", action="store_true", help="skip the behaviour tests (conform's run): the static checks only")
    args = ap.parse_args()
    pack = os.path.abspath(args.pack)
    m = manifest(pack, args)
    if fails or not m.get("add"):
        sys.exit(1)
    out = os.path.join(pack, "build", "sdk")
    exe = build_conform(pack, m, out)
    if not exe:
        sys.exit(1)
    dump = subprocess.run([exe, "--dump"], capture_output=True, text=True)
    open(os.path.join(out, "modules.txt"), "w").write(dump.stdout)
    open(os.path.join(pack, "build", "modules.txt"), "w").write(dump.stdout)     # (where the card renderer reads it)
    mods = parse_dump(dump.stdout)
    print("%d module type(s): %s" % (len(mods), ", ".join(mods)))
    if not args.skip_run:
        r = subprocess.run([exe, "--budget", str(args.budget)], capture_output=True, text=True)
        lines = r.stdout.splitlines()
        for line in lines[:-1]:
            if line.startswith("FAIL"):
                fails += 1
                print(line)
            elif line.startswith("WARN"):
                warns += 1
                print(line)
            elif line.startswith("NOTE"):
                print(line)
        print(lines[-1] if lines else "conform printed nothing")
        if r.returncode == 0:
            ok("behaviour: conform passed")
    check_catalogue(pack, mods)
    sys.path.insert(0, os.path.join(CORE, "tools"))
    import cardlib
    cards, CARDS = check_cards(pack, mods, cardlib, m.get("geometry") == "faithful" or args.faithful)
    if CARDS:
        check_qlinks(pack, mods, CARDS)
        check_print(pack, os.path.join(out, "audit"), m.get("geometry") == "faithful" or args.faithful)
    check_lock(pack, mods, args.update_lock, CARDS)
    print("\nmodcheck: %d failure(s), %d warning(s)" % (fails, warns))
    sys.exit(1 if fails else 0)

if __name__ == "__main__":
    main()

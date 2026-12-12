#!/usr/bin/env python3
"""Builds a module pack for ModularMPC from a series folder (pack.json, src/cm/entries.h, tools/cards.py, tools/pack.py: see sdk/).
    python3 core/tools/make_pack.py <series folder> <out folder> [--types A,B] [--default] [--native] [--native-gcc]
<out folder> then holds:
    folder/          what goes over the plugin folder: Packs/, Plugin Skins/, Store/cells/
    <pack>.mpk       the same as one file, for the Modules page's download (core/src/pack_download.h)
    <pack>.json      its catalog entry (size, SHA-256, modules)
The skin is built once with the pack's modules added to ModularMPC's, and their parts are lifted out; the code is compiled into one library
per processor against the module headers (the ABI stamp). Needs modular/build.sh run first (or modular/build.sh prepare).
--default: installed without the user asking (the series the plugin ships with). --native also builds for this computer (the tests;
--native-gcc with g++ instead of zig, for tests that load packs into a g++ program; --native-in-mpk puts that library in the .mpk, for the
download test). See docs/PACKS.md and sdk/docs/PACKS.md."""
import glob, hashlib, json, os, re, shutil, subprocess, sys

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
CORE, MOD = os.path.join(REPO, "core"), os.path.join(REPO, "modular")
STAGE = os.path.join(MOD, "build", "stage", "pack", "src")     # Rack's headers and shim, for packs of Rack modules (stage.sh)
TMP = os.environ.get("PACK_TMP", "/var/tmp")
sys.path.insert(0, os.path.join(CORE, "tools"))
import stamps

def blocks(path):
    out = []
    for line in open(path):
        if line.startswith("MODULE "):
            out.append([line])
        elif out:
            out[-1].append(line)
    return out

def field(block, kind):
    return [l[2:].rstrip("\n") for l in block if l.startswith(kind + " ")]

def pngs(v, found):
    if isinstance(v, dict):
        for x in v.values(): pngs(x, found)
    elif isinstance(v, list):
        for x in v: pngs(x, found)
    elif isinstance(v, str):
        found.update(re.findall(r"[A-Za-z0-9_\-]+\.png", v))

def zig():
    path = os.environ.get("ZIG") or shutil.which("zig")
    if path:
        return [path]
    sdk = os.environ.get("SDK", os.path.expanduser("~/mpc-plugin-builder-sdk-next"))
    py = os.path.join(sdk, ".sdk-tools", "zigenv", "bin", "python")
    return [py, "-m", "ziglang"] if os.path.exists(py) else [sys.executable, "-m", "ziglang"]

def rack_sources(meta, pack, work):
    """A pack of Rack modules (pack.json "wraps" and "fundamental"): the upstream sources stripped of their panels, then Rack's shim."""
    wraps = [w for pattern in meta.get("wraps", []) for w in sorted(glob.glob(os.path.join(pack, pattern)))]
    if not wraps:
        return [], []
    if not os.path.isdir(STAGE):
        sys.exit("packs of Rack modules need modular/build.sh prepare first")
    rc = os.path.join(CORE, "rack-compat")
    up = os.path.join(rc, "build", "Fundamental", "src")
    for name in meta.get("fundamental", []):
        subprocess.run([sys.executable, "-I", os.path.join(rc, "strip.py"), name, os.path.join(up, name + ".cpp"), os.path.join(up, "gen_%s.cpp" % name)], check=True)
    shim = sorted(glob.glob(os.path.join(STAGE, "rk_rack_*.cpp"))) + [os.path.join(STAGE, "rk_shim.cpp"), os.path.join(STAGE, "rk_stubs.cpp")]
    rack = os.path.join(rc, "build", "Rack")
    for n, f in enumerate(meta.get("rack_sources", [])):     # more of Rack that a module needs (LightInfo, pffft for an FFT)
        one = os.path.join(work, "rack_%d.cpp" % n)
        path = os.path.normpath(os.path.join(rack, f))
        if not path.startswith(rack + os.sep):
            sys.exit("pack.json: rack_sources must be inside Rack: %s" % f)
        if os.path.join(STAGE, "rk_rack_%s" % os.path.basename(f)) in shim:     # the plugin's own stage has it already (twice does not link)
            continue
        open(one, "w").write(('extern "C" {\n#include "%s"\n}\n' if f.endswith(".c") else '#include "%s"\n') % path)
        shim.append(one)
    return wraps + shim, ["-I", STAGE, "-w"]

def main():
    argv, flags_given, types_given = sys.argv[1:], set(), None
    rest = []
    i = 0
    while i < len(argv):
        if argv[i] == "--types":
            types_given = argv[i + 1].split(",")
            i += 1
        elif argv[i].startswith("--"):
            flags_given.add(argv[i])
        else:
            rest.append(argv[i])
        i += 1
    if len(rest) != 2 or flags_given - {"--default", "--native", "--native-gcc", "--native-in-mpk"}:
        sys.exit(__doc__)
    pack, out = os.path.abspath(rest[0]), os.path.abspath(rest[1])
    meta = json.load(open(os.path.join(pack, "pack.json")))
    pid = meta["pack"]
    if not re.fullmatch(r"[a-z0-9][a-z0-9\-]{0,39}", pid):
        sys.exit("pack.json: \"pack\" must be lowercase letters, digits and -")
    abi = stamps.write_abi()
    work = os.path.join(TMP, "modularmpc-pack-%s-%d" % (pid, os.getpid()))
    shutil.rmtree(work, ignore_errors=True)
    os.makedirs(os.path.join(work, "src"))
    os.makedirs(os.path.join(work, "dump", "cm"))
    entries = os.path.join(pack, "src", meta["entries"])
    sources, extra_flags = rack_sources(meta, pack, work)

    # what the pack holds: its registry, listed by the plugin's own dumper
    open(os.path.join(work, "dump", "cm", "all.h"), "w").write('''#pragma once
#include "%s"
namespace cm {
inline const std::vector<Entry> &registry()
{
	static const std::vector<Entry> &r = *new std::vector<Entry>([] { std::vector<Entry> v; %s(v); return v; }());
	return r;
}
} // namespace cm
#include "factory.h"
''' % (entries, meta["add"]))
    dumper = os.path.join(work, "dump_modules")
    host = ["g++", "-std=c++17", "-O1", "-D_USE_MATH_DEFINES", "-ffunction-sections", "-I", os.path.join(work, "dump"), "-I", os.path.join(CORE, "src", "cm"), "-I", os.path.join(pack, "src")]
    subprocess.run(host + extra_flags + [os.path.join(CORE, "tools", "dump_modules.cpp")] + sources + ["-Wl,--gc-sections", "-o", dumper, "-ldl"], check=True)
    listing_text = subprocess.run([dumper], check=True, capture_output=True, text=True).stdout
    open(os.path.join(work, "own.txt"), "w").write(listing_text)
    base = blocks(os.path.join(MOD, "build", "modules.txt"))
    builtin = {b[0] for b in base}
    mine = [b for b in blocks(os.path.join(work, "own.txt"))[:-1] if b[0] not in builtin]    # (the last is the bottom row)
    if types_given:
        mine = [b for b in mine if b[0][7:-1] in types_given]
    if not mine:
        sys.exit("no module in %s that the plugin does not have already" % pack)
    types = [b[0][7:-1] for b in mine]
    ids = {b[0][7:-1]: field(b, "I")[0].split("|")[0] for b in mine}
    def defaults(b):     # each control's starting place as the parameter holds it (0..1)
        out = []
        for line in field(b, "C"):
            _, steps, value = line.split("|")
            out.append(float(value) / (int(steps) - 1) if int(steps) > 1 else float(value))
        return out
    start = {b[0][7:-1]: defaults(b) for b in mine}

    # the skin with the pack's modules added, and their parts lifted out of it
    listing = os.path.join(work, "modules.txt")
    open(listing, "w").write("".join("".join(b) for b in base[:-1] + mine + base[-1:]))
    rel = os.path.relpath(pack, REPO)
    env = dict(os.environ, PACK=MOD, GEN=work, MODULES_TXT=listing, EXTRA_PACKS="" if rel in ("sys-100m", "sys-55", "basics") else rel)
    r = subprocess.run([sys.executable, os.path.join(CORE, "tools", "make_skin.py")], cwd=MOD, env=env, capture_output=True, text=True)
    if r.returncode:
        sys.exit("the skin could not be built:\n" + r.stderr[-3000:])
    if open(os.path.join(work, "src", "params.h")).read() != open(os.path.join(MOD, "src", "params.h")).read():
        sys.exit("the pack would change the plugin's parameters: not built")
    S = json.load(open(os.path.join(work, "store", "store.json")))
    B = json.load(open(os.path.join(MOD, "store", "store.json")))
    if S["screen"] != B["screen"]:
        sys.exit("the plugin's store is older than the skin tools: run modular/build.sh")
    layouts = json.load(open(os.path.join(work, "store", "layout.json")))

    def definitions(store):
        text = store["template"]
        at = text.index('"localComponentDefinitions":[') + len('"localComponentDefinitions":')
        return {d["key"]: d for d in json.JSONDecoder().raw_decode(text, at)[0]}
    have, all_defs = definitions(B), definitions(S)

    folder = os.path.join(out, "folder")
    shutil.rmtree(out, ignore_errors=True)
    for d in ("Packs", "Plugin Skins", os.path.join("Store", "cells")):
        os.makedirs(os.path.join(folder, d))
    used, catalog = set(), []
    for t in types:
        mid = ids[t]
        info = S["picker"]["modules"][t]
        images = {k: {t: S["picker"]["images"][k][t]} for k in ("tile", "sub", "plate") if t in S["picker"]["images"].get(k, {})}
        fam = info["family"]
        if fam not in B["picker"]["images"]["chip"]:
            images["chip"] = {fam: S["picker"]["images"]["chip"][fam]}
        entry = {"type": t, "id": mid, "pack": pid, "author": meta.get("author"), "licence": meta.get("licence"), "screen": S["screen"],
                 "rank": S["rank"][t], "default": "--default" in flags_given, "thumb": S["thumbs"][t], "frags": S["frags"][t],
                 "info": info, "cell": S["cells"][t], "images": images, "layout": layouts[t], "defaults": start[t]}
        # a control of a size no built-in module has needs its definition too
        wanted = set(re.findall(r'"type":"(ctl_[A-Za-z0-9_]+)"', json.dumps(entry["frags"], separators=(",", ":")).replace('\\"', '"')))
        entry["definitions"] = [all_defs[k] for k in sorted(wanted) if k not in have]
        json.dump(entry, open(os.path.join(folder, "Packs", mid + ".module.json"), "w"), separators=(",", ":"))
        shutil.copy(os.path.join(work, "store", "cells", S["cells"][t] + ".rgba"), os.path.join(folder, "Store", "cells"))
        pngs([entry["frags"], entry["images"], entry["definitions"], entry["thumb"]], used)
        used.add("card_%s.png" % "".join(c for c in t.lower() if c.isalnum()))
        catalog.append(dict({k: info[k] for k in ("family", "name", "sentence", "categories", "units", "controls", "inputs", "outputs")},
                            id=mid, type=t, rank=S["rank"][t]))
    copied = 0
    for f in sorted(used):
        src, plugins_own = os.path.join(work, "skins", f), os.path.join(MOD, "skins", f)
        if not os.path.exists(src):
            continue
        if os.path.exists(plugins_own):
            if open(plugins_own, "rb").read() != open(src, "rb").read():
                sys.exit("the pack's picture %s differs from the plugin's of the same name: not built" % f)
            continue
        shutil.copy(src, os.path.join(folder, "Plugin Skins", f))
        copied += 1

    # the code
    cpp = os.path.join(work, "pack.cpp")
    open(cpp, "w").write('''#include <cstring>
#include "pack_export.h"
#include "%s"
static void fill(std::vector<cm::Entry> &r)
{
	std::vector<cm::Entry> all;
	%s(all);
	for (const cm::Entry &e : all)
		for (const char *id : {%s})
			if (!std::strcmp(e.id, id)) r.push_back(e);
}
MPK_PACK(fill)
''' % (entries, "cm::" + meta["add"], ", ".join('"%s"' % ids[t] for t in types)))
    flags = ["-std=c++17", "-O3", "-fPIC", "-shared", "-fvisibility=hidden", "-fvisibility-inlines-hidden", "-D_USE_MATH_DEFINES",
             "-I", os.path.join(CORE, "src", "cm"), "-I", os.path.join(pack, "src")] + extra_flags + [cpp] + sources
    targets = [("arm64", ["-target", "aarch64-linux-gnu.2.31", "-mcpu=cortex_a55"]), ("arm32", ["-target", "arm-linux-gnueabihf.2.31", "-mcpu=cortex_a17"])]
    if "--native" in flags_given:
        targets.append(("native", []))
    env = dict(os.environ, TMPDIR=TMP)
    for arch, target in targets:
        if arch == "arm32" and sources:     # LLVM cannot build Rack's vector rounding for 32-bit ARM when it vectorises it
            target = target + ["-fno-vectorize", "-fno-slp-vectorize"]
        subprocess.run(zig() + ["c++"] + target + ["-s"] + flags + ["-o", os.path.join(folder, "Packs", "%s-%s.so" % (pid, arch))], check=True, env=env)
    if "--native-gcc" in flags_given:
        subprocess.run(["g++"] + flags + ["-o", os.path.join(folder, "Packs", pid + "-native.so")], check=True)

    # one file for the download, and the catalog's entry
    files = sorted(os.path.relpath(os.path.join(d, f), folder).replace(os.sep, "/") for d, _, fs in os.walk(folder) for f in fs
                   if "--native-in-mpk" in flags_given or not f.endswith("-native.so"))
    data = [open(os.path.join(folder, f), "rb").read() for f in files]
    mpk = b"MPK1\n" + "".join("%s\t%d\n" % (f, len(d)) for f, d in zip(files, data)).encode() + b"\n" + b"".join(data)
    open(os.path.join(out, pid + ".mpk"), "wb").write(mpk)
    json.dump({"pack": pid, "series": meta["series"], "author": meta.get("author"), "licence": meta.get("licence"), "file": pid + ".mpk",
               "size": len(mpk), "sha256": hashlib.sha256(mpk).hexdigest(), "abi": abi, "screen": S["screen"], "modules": catalog},
              open(os.path.join(out, pid + ".json"), "w"), separators=(",", ":"))
    shutil.rmtree(work, ignore_errors=True)
    print("pack %s (%d modules, series %s): %d pictures, %d KB -> %s" % (pid, len(types), meta["series"], copied, len(mpk) // 1024, out))

if __name__ == "__main__":
    try:
        main()
    finally:   # (the work folders of a build that failed are not left behind)
        for d in glob.glob(os.path.join(TMP, "modularmpc-pack-*-%d" % os.getpid())):
            shutil.rmtree(d, ignore_errors=True)

# Packs: how modules reach the plugin

ModularMPC itself holds BASICS, MIDI-CV and CV EXP. Every other series is a **pack**: a library of modules and the screen parts to draw them,
in the plugin's `Packs/` folder. SYS-100M and the 900 Series are packs that ship with the plugin; BASICS EXTRA and your pack are packs that the
Modules page **downloads**. All of them are the same kind of thing, built the same way, so the shipped ones are the test of the road yours takes.

(The design notes, measurements and history are in `docs/PACKS.md` at the top of the repository; this page is for people writing packs.)

## 1. What a pack is

| File | In the plugin folder | What it is |
| --- | --- | --- |
| `<pack>-arm64.so`, `-arm32.so` | `Packs/` | The modules' code, one library per processor. The plugin loads the one for its own processor. |
| `<module id>.module.json` | `Packs/` | One per module: its card's layout (where the jacks and knobs are, the Q-Link banks), the entries the Modules page and the skin composer read, and which build of the screen it was made for. |
| pictures | `Plugin Skins/` | The card and its picker tile, its filmstrips and the Modules page picture. Only those the plugin does not already have. |
| `<key>.rgba` | `Store/cells/` | The module's cell in the rack bar. |
| `<pack>.files` | `Packs/` | Written by a download: what the pack put there (so an update can replace exactly that). |

Modules in a pack are **ordinary `cm::Module` objects**, built against the same headers as the plugin and called by the rack as it calls its own.
There is no translation layer, so a pack's module costs what a built-in one costs (CONTRACT section 3; `PERFORMANCE.md`). That is VCV Rack's design, and
it has Rack's price: a pack must be built against *exactly* the headers and the compiler of the plugin it runs in.

## 2. The two stamps: why a pack is refused

| Stamp | What it covers | Where it is checked |
| --- | --- | --- |
| **ABI stamp** | a hash of the module headers (`core/src/cm/module.h`, `registry.h`, `output.h`, `midicv.h`, `midipoly.h`, `cvout.h`, `pack_abi.h`), the compiler's version and its standard library | compiled into the pack's library (`mpk_pack()` returns it); the plugin compares it with its own before using a single module |
| **Screen stamp** | a hash of the skin tools (`core/tools/make_skin.py` and the files it uses) and the plugin's parameter table | in every `.module.json`; the plugin compares it with `Store/screen.txt` |

A pack that does not match is **left out**. The Modules page lists it as "Pack not loaded" with the reason, the plugin's log (`modularmpc.log`) has
the detail, and where the catalog has a matching build the page offers to download it. So a change to those headers or tools means every pack is built
again; that is what the project's CI does, and why the compiler is pinned (`modular/ZIG_VERSION`).

A pack can also not change the plugin's **parameter table** (`make_pack.py` stops if it would): a saved project holds parameters by number.

## 3. Building a pack

```sh
modular/build.sh prepare                      # once: what the builder needs of the plugin (no SDK needed)
python3 core/tools/make_pack.py my-pack out   # out/folder (the overlay), out/my-pack.mpk (the download), out/my-pack.json (its catalog entry)
```

Add `--native` for a library for this computer (the tests), `--default` for modules installed without the user asking (series that ship with the
plugin). `pack.json` is the pack's passport:

```json
{ "pack": "my-pack", "series": "MY SERIES", "add": "addMyPack", "entries": "cm/entries.h",
  "author": "...", "licence": "AGPL-3.0-only", "third_party": [] }
```

A pack of **open-source VCV Rack modules** adds `"wraps": ["rack/*.cpp"]`, `"fundamental": ["LFO", ...]` (the upstream files to take, without their panel code)
and, if the module needs more of Rack, `"rack_sources": ["src/engine/LightInfo.cpp"]`. `basics-extra/` is the worked example. Hosted modules need the
stand-in layer in `core/rack-compat/`; their random numbers are seeded once, the same way every run.

`make_pack.py` builds the whole skin once with your modules added to the plugin's, lifts their parts out, builds the library for both processors, writes
the `.mpk` and the catalog entry (size and SHA-256). It refuses a pack that:
- would change the plugin's parameters, or whose picture has the name of one of the plugin's but different content;
- has a module with the id or type name of one the plugin already has (the plugin's wins, unless it is a replacement with the same jacks and controls).

## 4. What the plugin checks before it uses a pack

Nothing a pack's files hold can make the plugin start badly; this is tested with 259 damaged `.module.json` files, 150 scribbled ones, 100,000 opening brackets,
15 broken or hostile libraries, and the address and undefined-behaviour checkers on (`modular/tests/pack_files_test.cpp`, `tests/packs/`).

- **A library** is checked for shape before it is loaded (a download cut short can kill the process inside the system's loader), loaded once and never unloaded.
  A mark file is left while it loads: a pack that took the process down while loading is skipped from then on (`<pack>.so.failed`; delete it to try again).
- **Each module** is made, prepared and run for 64 samples, then thrown away; counts of jacks (48), controls (32) and lamps (16), names, internal wiring and bypass routes are checked.
  A replacement for a built-in module must have the same jacks and controls in the same order (patches hold their numbers).
- **Each `.module.json`** is checked field by field against what the Modules page and the composer will read; a bad one is left out and the rest still work.
- **At most 64 module types** are installed at once, however many packs there are.

**What no check can stop:** a pack's code runs inside MPC. One that crashes or hangs while playing takes MPC down. This is why **a pack is only ever built from
source by the project** (section 6), never taken as a binary from its author.

## 5. Downloads

The Modules page lists what the catalog offers that is not in the folder ("Not downloaded", with the size). **Download** fetches the pack and queues its modules
for **Apply and re-skin**, as for any install; then the user re-adds the plugin on its track.

- **Where from.** `https://open-mpc.github.io/ModularMPC/packs/<abi stamp>-<screen stamp>/catalog.json`: a catalog per plugin build, so what is offered is what will load.
  `catalog.url` in the plugin folder (one line) points somewhere else: another site, or `file://` for trying a pack before it is published.
- **When.** Once, when the Modules page is first used in a session. Nothing is sent but the request (no identifier, no list of what is installed).
- **How.** The MPC's own `libcurl` (it checks certificates), HTTPS only (unless `catalog.url` is there). A pack is one file with its size and SHA-256 in the catalog:
  anything else is thrown away.
- **What a pack file may do.** Write libraries and `.module.json` files named for itself, pictures into `Plugin Skins/`, cells into `Store/cells/`; nothing else,
  no path with a `.` or a `/` in a name, nothing that would change a file that is not its own. Everything is written beside its place (`.new`) and renamed in, the
  libraries before the module files so a half-written pack is never loaded (`modular/tests/unpack_test.cpp`).
- **Update.** A pack built for a newer plugin is downloaded again the same way. A library already loaded in MPC stays loaded until MPC restarts, so a changed pack
  takes effect after a restart of MPC.

## 6. Contribution: how your pack gets in

Like the VCV Library: you give the project a repository and a commit; **the project builds it**.

1. Write the pack; `python3 sdk/tools/modcheck.py my-pack` passes; `perf.py` shows the cost is fair (`PERFORMANCE.md`); the cards look right.
2. Open a pull request that adds an entry to `packs/registry.json`:
   `{"pack": "my-pack", "repo": "https://github.com/you/my-pack", "commit": "<the full 40-character hash>", "path": "."}`.
3. CI (`.github/workflows/packs.yml`) fetches that commit, runs `modcheck`, builds the pack with the pinned compiler and the plugin's headers, and keeps the result as an
   artifact. It has read access only and no secrets, because it runs your code.
4. A maintainer reads the source (a pack runs inside MPC), listens to it, tries it on a device, and merges. **That publishes it**: CI builds the pack again for the released plugin and
   adds it to the site's catalog with its SHA-256, a few minutes later. From then on every user's Modules page offers it. Each plugin release builds every pack again.
5. A fix is a new pull request with a new commit. The pack's `modules.lock` (CONTRACT section 2) is what keeps a fix from breaking saved patches.

**Licences.** The project is AGPL-3.0-only. Your pack's code may be anything in CONTRACT section 6's list; third-party code is listed in `pack.json`.
**Art.** Panels are your own drawing; VCV's panel graphics are non-commercial or no-derivatives and cannot be used. The plugin draws a studio-style card from your layout.

## 7. If you change the plugin itself

Change a module header or a skin tool and every pack needs a rebuild: run `modular/build.sh test` (it rebuilds and tests the shipped packs, the download and the
damaged-file tests). `tests/stale_check.sh` finds generated files that have gone stale. Add parameters only at the end (`core/tools/make_skin.py`, "New parameters go here").

# ModularMPC: plan and handoff (updated 2026-12-09, after beta 3)

Start here to resume ModularMPC work. SYS-100M's own state and history: [`sys-100m/docs/HANDOFF.md`](../sys-100m/docs/HANDOFF.md).

## Next release (planned 2026-12-12; nothing of it built yet)
Needs a **plugin rebuild**. Owner's items, then ours:
1. **Out of beta: 1.0.0** (agreed): version, README, website, `release.sh` (zip name, INSTALL.txt), release notes.
2. **Modules page and picker: room for more series.** The page shows "All" and four series, and there are now exactly four (SYS-100M, BASICS, 900 Series, 200 SERIES): a fifth would be reachable
   only under All (`NFAM`, `kFam`). Agreed: the left panel gets two tabs, Series and Type, each the full height with Prev / Next when it does not fit, both filters
   working together; the picker's series chips page the same way. New parameters go last.
3. **Randomise** (user request; design agreed 2026-12-12). In the Actions menu: Amount (0 to 100 %), two buttons, **Randomise patch** and **Randomise module** (the one with the Q-Links), "Include tuning" (off), Undo.
   How VCV does it (read in the source): Rack's own Randomize (`Module::onRandomize`, `ParamQuantity::randomize`) gives every bounded parameter a new uniform value, a switch any of its positions;
   no amount; one undo step; a parameter opts out with `randomizeEnabled = false` (Fundamental does so for most CV-amount knobs, push buttons and a few modes). stoermelder STRIP does the same
   for a row of modules with an include / exclude list and a trigger input. VCV Router's AMNT knob is the model for an amount. No Rack module was found that has both.
   Ours: a knob or fader gets a uniform value from [now - amount, now + amount] cut to its range, so 100 % is Rack's rule and small amounts wander without drifting to the middle (a blend
   `now + amount * (random - now)` would pull everything to the centre when pressed often). A switch is drawn again with a probability of `amount`. Never touched: push buttons, the bottom
   row's LEVEL, MIDI and CV port set-up (MIDI-CV, KEYS, CV EXP, CV OUT), RUN / START. Tuning (FREQ, PITCH, RANGE, TRANSPOSE, STANDARD OSC ... of oscillators, not filters or LFOs) only with the
   switch on. A pack's module needs its own way to opt a control out (`randomizeEnabled`'s equivalent: `Control` is in an ABI header, fine in this release). Write it ourselves: no code taken.
4. **Download address** (done on master, `core/src/pack_download.h`): beta 2 and 3 ask for `/modularmpc/`, the site is `/ModularMPC/`, so their downloads fail until people update.
5. **Polyphonic cables into mono audio inputs**: find every module that hears only voice 1 (a `conform` check), then `readSum` where it is audio.
6. From the contributor test: say on the Modules page why a pack is refused; Q-Link numbers on light panels; knobs in the module pictures; a slider-cap hook; guide sections on polyphony, own panels, own repo.
   (Those in the skin tools change the screen stamp: do them in this release, CI then rebuilds the community packs.)
**State of branch `release-1.0` (local, not pushed), 2026-12-12:**
- Item 5 (polyphonic cables) done and tested: mono output of all 38 modules is bit-identical; `conform` prints a NOTE; contract and guide updated. Also fixed: the 914 ran 25 times slower in silence.
- Item 3 (Randomise) done and tested on the PC: `core/src/randomise.h` (rule, `core/tests/randomise_test.cpp`), marks in the modules (`tuningControls`, `keepControls`, `keepAllControls`; hosted VCV modules use
  `randomizeEnabled`), `randomise()` and undo in `rack_plugin.h`, the menu section in `actions_menu.py`, plugin test `modular/tests/randomise_menu_test.cpp`; both tests are in `modular/build.sh test`, which passes.
  Menu checked in the offline preview; SDK contract (7), guide, manual, features page and README updated. On the Live III (dev build `1.0.0-dev`, 2026-12-12) the menu, Patch, Module and Undo work, and the rebuilt downloaded packs load. **Still to do:** the owner's own try.
- Fixed on the way: the BASICS EXTRA pack did not link since `80ab044` (`LightInfo.cpp` compiled twice); `make_pack.py` now skips a Rack file the plugin's stage has already.
- Item 2 (room for more series) done and tested on the PC: the Modules page's Series / Type tabs with Prev / Next (`md_ftab`, `md_fname5`.. appended), the picker's series chips in runs from eight series up
  (both composers; `core/tests/many_series.py` makes a ten-series store for `compose_check.sh` and `modules_page_test ... series`). On the Live III (2026-12-12) the tabs, both filters together and the dots work with four series; the picker with four is unchanged by design and was not opened there.
- Item 6 (contributor test) done, tested on the PC and seen on the Live III by the owner (2026-12-12): a pack that does not load has its own "Pack not loaded" row with the reason (`cm::Packs::refused`; `modules_page_test ... refused`, and a
  library refused whole is now closed so a download over it takes without a restart); filters that match nothing say so; Q-Link numbers on light cards (`draw.print_mask`); the page's module pictures carry
  their knobs, faders and switches; a pack's `slider_cap` hook; `preview_cards.py` draws `card_art`; guide sections on polyphony, own panels and own repo (its registry recipe was run with the 200 SERIES repo).
  The screen stamp changed again, so CI must rebuild the community packs at release. The 200 SERIES can drop its Q-Link workaround (`card_art` in its `tools/pack.py`) once that release is out.
- Item 1 (1.0.0) prepared (2026-12-12): plugin.json, READMEs, website text, `release.sh` (no "beta"; it now makes the catalog's `-mpc-sdk.zip` too), `docs/RELEASE_NOTES_1.0.0.md`. **Nothing is released.**
- **MPC's picture cache** (Live III, 2026-12-12/13): one ModularMPC with 48 types holds 1044 MB in `/var/volatile/tmp/filmstrips` (a 3.9 GB RAM disk). Removing the plugin frees 222 MB; re-adding reuses the rest, so it does not grow. Restarting MPC
  (`systemctl restart acvs`) leaves the files behind: after a day of installs the disk was full and the Modules page's chips drew blank; a power cycle empties it. So a development-device problem. Not measured: Apply and re-skin.
- **1.0.0 installed on the Live III** (2026-12-13; the release zip's files with the two downloaded packs rebuilt): loads, the Modules page shows all 48 types and every pack, factory presets got their library path. Sound and the owner's own try: still to do.
- **To release, in order** (each outward step needs the owner's OK): (screenshots of the Actions menu and Modules page retaken 2026-12-13) merge `release-1.0` into `master` and push; tag `v1.0.0` and publish the GitHub release
  with both zips and `SHA256SUMS`; let CI rebuild the community packs; then `docs/site/publish.sh` (its download link 404s until the release exists); after the owner's try, add 1.0.0 to `tested.json`.
- A change of ABI stamp makes downloaded packs (BASICS EXTRA, 200 SERIES) unusable until rebuilt: for a device test build them with `core/tools/build_registry.py` and lay their `folder/` over the plugin's.

Done 2026-12-12: the 200 SERIES, first community pack, merged and live; merging a registry change publishes it (`.github/workflows/publish.yml`, `docs/PACKS.md`).
CABLES: the scroll glitch is confirmed gone on the Gen2 (Live III); Gen1 not checked.

## The plan: done and still to come (2026-12-09)

### Done
**Beta 1, public since 2026-12-08** (owner cleared publication)
- The combined plugin: 43 modules in three series, patching on the touchscreen, Modules page, factory and user presets, cable colour modes
  with a key, Clear cables / modules.
- SDK (template, checker, card preview, render to WAV).
- Source `open-mpc/modularmpc`; release `v0.9.0-beta.1` (zip with arm32 and arm64); website https://open-mpc.github.io/ModularMPC/ (the
  `gh-pages` branch, `docs/site/publish.sh`); ModularMPC listed on the sd88me site under Open MPC; announcement drafts in `docs/LAUNCH.md`.

**Since beta 1, on `master`, not released.** (The Live III has the build of 2026-12-09 morning: before everything below the first line. Nothing from the second half of that day is installed in MPC.)
- Clear modules takes a second tap. Modules page: Controls / Inputs / Outputs open a full list; Prev no longer reads "Next" (a beta 1 bug). MIDI-CV reference switch clear of the card edge.
- Code review (2026-12-09), no change to sound or screen (all 43 modules bit-identical): the 914 and 907 filter banks and the 131 mixer 4 to 10 times cheaper; MIDI sink list; no stale cables during a
  load (possible clicks); start-up skin check skipped when nothing changed (50 ms a load); favourites not cut short on a full disk.
- **SYS-55 series renamed the 900 Series** (2026-12-09, user's request): cards, Modules page, factory preset names ("900 Series Bass - ..."), website, READMEs. SYS-55 is now the name of
  the self-contained plugin of the 900 Series (the System 55 was Moog's full cabinet of the modules, preconfigured). Ids (`sys55.*`), uid and folder names are unchanged; an update over beta 1
  removes the old-named factory presets. The standalone plugins were rebuilt and pass their tests, **not installed anywhere**.
- **Packs, finished** (2026-12-09): [`PACKS.md`](PACKS.md) (design and results), [`../sdk/docs/PACKS.md`](../sdk/docs/PACKS.md) (for authors). Packs the Rack way (zero cost, ABI and screen stamps),
  **SYS-100M and the 900 Series ship as packs** (the composed screen is identical to the former all-in-one build), BASICS EXTRA (VCV Fundamental LFO, mixer, noise) is download only,
  **downloads from the Modules page** (catalog per plugin build, SHA-256, libcurl, safe unpacker), contribution by `packs/registry.json` built by CI from source. Proven offline and on the
  Live III's processor outside MPC (the whole download, arm64, stamps agree); **not yet inside MPC**.
- **The six engine items** (2026-12-09): (1) NaN and infinity guard on every patched output, the module is started again once and logged; (2) `saveData()` / `loadData()` kept in projects and presets;
  (3) version stamps; (4) Rack's signal passing measured and **not adopted** (`tests/rack-signal/`); (5) CPU of the module with the Q-Links and a Bypass switch in the Actions menu (with a BYPASSED mark on the
  column), saved with the patch; (6) BASICS EXTRA. Parameters appended only (`act_bypass`, `act_t_bypass`, `v0..v7_byp`).
- **SDK**: `PERFORMANCE.md` (what makes a module cheap, the measured numbers, how to prove a change did not alter the sound), `PACKS.md`, `DEVICE.md`, contract sections 7-10, `perf.py`.

### Released and published (2026-12-09)
- **Beta 2 and beta 3** (`v0.9.0-beta.2`, `v0.9.0-beta.3`; beta 3 is the stable "latest", plugin.json 0.9.1): packs, downloads, Bypass, CPU per module, 900 Series rename. Beta 2 checked on the Live III by the owner
  (download, Bypass, CPU line). Beta 3 fixes the CPU line (a tick the scheduler interrupted read as ~600 %: ticks over 20 us are capped, a module's share is capped at the plugin's) and the 905 (it read only voice 0
  of a polyphonic cable; now `readSum`). Beta 3 is installed on the Live III; **its two fixes are not yet confirmed by the owner**.
- Pack catalog and site are on `gh-pages` (`docs/site/publish.sh` now also copies `dist/packs/`; each publish replaces older `packs/<abi>-<screen>/` folders: keep the previous ones when the stamps change).
- **OpenMPC catalog**: entry `catalog/plugins/modularmpc.json` merged (PR #1464 in `open-mpc/mpc-vst-plugins`). The release carries the SDK zip (`*-mpc-sdk.zip`) and the catalog converts it; the catalog version is the plugin.json one
  (must differ per release). Listed tier. Beta 1 is reported as a failing release (no SDK zip): draft or delete it if the issue bothers anyone.
- CI (`packs.yml`) passes on GitHub (first run 2026-12-09 after fixing the workflow file, LightInfo link, a `zig` on PATH, cairosvg); the community-pack step has not run with a real entry.

### Still to come, in order
1. **Owner confirms beta 3 on the Live III** (CPU line, 905 with a polyphonic source), then add `tested.json` to this repo (version 0.9.1, device MPC Live III, firmware: ask which) so the catalog marks it Verified.
2. **CI**: try a community entry (the SDK template from a fork) in `packs/registry.json`.
3. Other 900 Series modules also read only voice 0 of a polyphonic cable (905 was fixed): decide which should sum.
4. New screen recordings for the demo GIFs (they show the old SYS-M100 and SYS-55 names).
5. 32-bit build: runs on the Force (MPC OS 3.10.1.12), 2026-12-09.
6. A device-side module search; Force and other MPC models; more than four series rows on the Modules page; "Download" downloads a whole pack (reword to "Download series", or split big packs).
7. A signed catalog if the ecosystem grows. Parked: pedalrack licence work.

### Things to know
- **New parameters go last** in `full_params` (`core/tools/make_skin.py`), or saved projects scramble. Check against the released tag.
- Public text says "needs MPC OS 3.10.1 or later, tested on MPC Live III". Device testing was on a 3.11 preview.
- Install over the plugin folder on the device, never replace it; user presets live in MPC's own preset folder. Install from a
  `release.sh` zip, not the build folder (test runs write this computer's paths into the build's presets).
- The series' own plugins (`sys-100m`, `sys-55`, `basics`) are not rebuilt since beta 1 and are not shipped.

## Naming and website pass (user's requests, 2026-12-07)
- **SYS-M100 is now SYS-100M** in every name a person sees (plugin name, panels, store, docs, site). The folder is now `sys-100m/` (was `sysm-100/`; `.so` and the
  plugin.json file names follow). Left alone on purpose: the ids `sysm100.*` (saved patches hold them) and uid `CnM1`. The SYS-100M panels were re-rendered (`sys-100m/render.sh panels`)
  because the series name is printed on every card. On the Live III the old plugin folder (`... - SYS-M100`) stays beside the new one until it is removed.
- **"Family" is now "series"** in docs, the website, the SDK (`pack.json` key `series`) and on screen ("All series", the SERIES list header). Internal names
  still say family (`m.family`, `md_fam*`, `kFam`, the `family` key in `store.json`): renaming those changes the skin's parameter table for no visible gain.
- **Module descriptions** (`core/tools/fullnames.py`) now say what circuit each module models ("Models the System-100M 110: a complete voice..."), at most
  124 characters because the device's Modules page wraps them to four lines of 31. MIDI-CV, CV EXP and the BASICS modules say what they are instead.
- **Sentence case** names on the device's Modules page (`sentenceCase` in `core/src/modules_ui.h`: first word capitalised, acronyms kept) and on the website.
- **Website:** header order Features, Modules, Manual, Build; landing page is a hero over the feature sections; card pictures are the real cards with their parts
  (`docs/site/tools/make_cards.py`: renders each module alone through the PC build and `core/tools/preview_skin.py`; cards in `docs/site/cards/`); module pages list
  controls, inputs and outputs in sentence case, two columns; captions are brighter; the scrolling section shows the three ways to scroll (arrows, swipe on bare
  panel, drag a cable to the screen edge).
- **Still to do (device):** the Modules page's detail pane shows counts and a few names ("Controls 17: pw, wave, range, pitch...") and cuts the rest. It needs a
  scrollable, sentence-case list in two columns like the website's. Also not yet checked on the device: the renamed series, "All series", the Sentence case rows.

## Module SDK (2026-12-07)
`sdk/`: template pack (ATTEN, LFO), `tools/modcheck.py` (manifest, `conform.cpp` behaviour tests, catalogue clashes, cards vs engine and geometry, print audit,
Q-Links, `modules.lock` append-only lock incl. card width), `tools/preview_cards.py`, `tools/new_pack.sh`, docs (GUIDE, CONTRACT, SUBMITTING), PR template, website page
`docs/site/pages/sdk.html`. Verified offline: passes the template and all 21 SYS-100M modules (`--faithful`: spacing findings are warnings), `tests/selftest.py` catches 19 planted defects.
Calibrated on SYS-100M: name limit 24, ids may have `-`, CPU fail 5 % of a core on the PC (heaviest shipped 3.4 %).
Finding from the print audit: SYS-100M's MIDI-CV card has the REFERENCE switch's 'C4' label touching the card's right edge (sys-100m/tools/cards.py; fix = move the switch left or shorten the labels, then re-render panels).
Not done: audio render of a module to a file (to hear offline), community pack catalogue/downloads, CI for `sdk/tests/selftest.py`, SYS-55 and BASICS through modcheck (BASICS uses Hosted modules: needs the Rack fetch).

## Where it stands (2026-12-07, head `2bcc591`)

Three plugins ship and build from one core: SYS-100M (`sys-100m/`), SYS-55 (`sys-55/`) and **ModularMPC** (`modular/`, manufacturer and
author **OpenMPC**, folder `OpenMPC - VST - ModularMPC`, a community plugin system). **BASICS is a pack only**, no standalone plugin (user,
2026-12-07): `basics/` stays as the source of the open-source-modules pack ModularMPC compiles in; its standalone folder was moved on the
Live III to `/nvme/basics-old/`. Tests: `./build.sh test` in each (engine, plugin, and for ModularMPC the install, Modules page and undo
tests); **rebuild and test all of them after a UI or core change**, and commit the regenerated `*/src/layout.h`, `params.h`,
`modular/store/store.json` with it (a repo check for stale files is still a to-do).

On the Live III (all installed 2026-12-07): SYS-100M (`sd88me - VST - SYS-100M`), SYS-55, ModularMPC. MPC was restarted after the
rename and the BASICS move. The old `sd88me - VST - ModularMPC` is in `/nvme/modularmpc-old/`; older builds in `/nvme/sysm100-old/`.
After an install, remove and re-add the plugin on its track.

Built 2026-12-07 (PC-tested; ModularMPC's new pages reached the device but the last round, `2bcc591`, is not yet seen there):
- **MODULES tab** (ModularMPC only; user chose layout C): `core/tools/modules_page.py` (skin), `core/src/modules_ui.h` (logic),
  `core/src/module_manager.h` (installed set, queue, 64-type allowance, apply), `core/src/skin_compose.h` (the C++ skin composer, byte for
  byte equal to `compose_skin.py`: `core/tests/compose_check.sh`). List of modules ("110 - VCO, VCF and VCA": model, then the full name with
  common abbreviations so it fits 31 characters), a filter panel (Series, Type), quick filters (All, Installed, Available, In rack,
  Queued), a detail pane with the card picture, Install / Remove / Keep / Cancel, a queue and **Apply and re-skin** at the top; after
  apply the user re-adds the plugin. For now it installs and removes from the 43 modules in the plugin's own store; downloads, search and
  the Manual button are not built. Full names and sentences: `core/tools/fullnames.py` (also for the website).
- **Shared UI kit** (`core/tools/uikit.py`, opt-in by `UI_KIT = True` in a pack; only ModularMPC): SETTINGS (`settings_page.py`:
  Patching, Q-Link numbers, Case, presets), the naming keyboard, the module picker's frame and chips, and the page buttons. Module tiles in
  the picker keep each series' look. SYS-55's own theme for these pages is **parked** (user); SYS-100M keeps its rendered look.
- **ACTIONS menu** (`core/tools/actions_menu.py`): the bottom-row button (no lamp) opens Patch mode, Undo, Redo; tapping outside closes it.
  Undo and redo of cable changes in `rack_plugin.h` (`remember`, `stepHistory`; 50 deep, not saved, reset when modules change);
  `modular/tests/undo_test.cpp`. The Patch Mode row is out of SETTINGS (Patching stays there).
- Sizes: the Live III draws a label's text at about **0.78 of the height asked** (use `uikit.lh()`), draws no picture narrower than 64 px,
  and the SDK passes a label at most **31 characters**. The host writes saved or default values back over a plugin's pushes after load, so
  the Modules page re-asserts its state each tick (`assertValue`).
- Earlier the same day: SYS-55 readability floor and wider cards; REFERENCE (C2 / C4) on the keyboards; cable numbers centred; no tails;
  Patch Mode rings in the new cable's colour (see "Done 2026-12-06 / 07" in the git log and `core/SIGNALS.md`).

Known, not ours: tapping a knob can raise MPC's own large value overlay (no close control); find what triggers it before deciding.
Device notes: the Live III's remote server is on port 6720 (`ssh -L 6721:127.0.0.1:6720`, JSON-RPC `tools/call`: `screenshot`, `tap`,
`press_button` with `name`); `tools/screenshot.sh` of mpc-vst-plugins fails on the aarch64 Live III.

## Remaining plan, in order

**Decisions (user, 2026-12-07, after the first review round):** (1) picker tiles keep each series' look; (2) Patching (Drag / Tap / Both) stays in
SETTINGS; (3) module updates are manual when downloads exist, and a pack counts against the 64 as its modules; (4) Modules-page search and downloads
come before anything else there, and **the manual stays out of the plugin** (it is on the website); (5) SYS-55's own look for these pages stays
parked; (6) the website is reviewed from a preview once it has screenshots. Review-round changes made the same day: ACTIONS centred in the bottom
row, probe panel split (module, patch point, voltage, range), Star renamed Fav, 48 cable numbers in ModularMPC (series plugins keep 24), MIDI-CV
starts with 0 V at C4 in the combined rack (`PACK_PITCH_C4`; the series plugins keep C2), MIDI-CV card art re-rendered with its REFERENCE switch.

**Build policy (user, 2026-12-07):** while iterating, build and test only ModularMPC (`modular/build.sh test`). SYS-100M and SYS-55 are rebuilt
at a final point, with `tests/stale_check.sh`, before any release or review of them: shared `core/` changes since the last full rebuild are
untested there (last full rebuild: commit `a1be1e4`).

1. **Device check of the last round** (`2bcc591`): ACTIONS menu size and no lamp, SETTINGS and MODULES sizes, the Modules page's selection,
   bar, card preview and chips, label fonts (Titillium Web Regular / SemiBold may not exist on MPC), load time and memory with the new tab.
   Then fix what is off.
2. **Rack features** (below). Done in ModularMPC (series plugins get the kit and these once ModularMPC has them): undo and redo, the signal probe
   (`probe_open`, `probe_t1/t2`; a picked jack's name and live voltage, min and max), the CPU readout (a line in the Actions menu), starred
   presets (Star button; `favourites.txt` beside the presets; `core/tests/preset_fav_test.cpp`). Still to do: picker context (recent,
   favourites, counts, search), preset search, empty-state starter patches, cable tidy-up (needs jack tags). Not yet on the device: the review
   checklist is `docs/REVIEW.md`.
2a. **Two more SETTINGS items (user, 2026-12-07; planned, not built).** Both live in the left-hand RACK card of the SETTINGS tab
   (`core/tools/settings_page.py`; the plugin side is `core/src/rack_plugin.h`).
   - **Clear modules, beside the existing Clear (cables).** The Case row today has one Hold button, "Clear", that pulls every cable out. It becomes two
     Hold buttons side by side (130 x 46 px each fit the card): **Clear cables** (as now) and **Clear modules** (every module out of the rack, the
     places left empty; the cables go with them because their jacks are gone). New momentary param `clear_mods` like `clear` (ResetOnGestureEnd,
     "Hold"). Do the removal through the same bulk path as a preset load (`bulk_`, one `syncAll`, paced pushes): a burst of ~1,800 parameter pushes
     deadlocked MPC on the Live III (NOTES 2026-12-07). It is not undoable (adding or removing a module starts the undo history afresh), so: Hold
     only, a message afterwards ("Rack cleared. Load a preset to get it back"), and it does not touch saved presets. Caption: "Pulls every cable out,
     or empties the rack". Test: a plugin_test that fills a rack, clears modules, and checks every place is empty, no cables, the bottom row intact.
   - **Cable colours: a segmented setting beside Patching**, three choices: **In turn** (today), **Random**, **By function**. The skin has 4 cable
     colours with a pool of 128 beads each (`kColours`, `kPool`), so neither new mode needs new widgets: *Random* picks one of the same four
     colours with a seeded generator and stores it in the cable's colour field (a saved cable already holds `a,b,colour`, so patches reload as
     they were); *By function* colours a cable by what its output jack carries, which needs the **jack-kind tags** of `core/SIGNALS.md` (item 4
     below; four kinds fit four colours, for example audio, CV, gate and trigger, pitch and other: to settle with the user). The mode sets the
     colour of *new* cables only; an optional "recolour cables now" action is a later question. Each end keeps the cable's number. A small legend
     for By function goes under the segment (or in the Actions menu). Test: colour-assignment unit test per mode (deterministic for a seed; a cable
     moved to another jack keeps or takes the function colour as decided), then the device. Docs when built: the patching chapter and the website
     Features page (ring and cable colours).
   **Decided (user, 2026-12-07, "yes ok" to my suggestions):** the four function groups are **audio, CV, gate/trigger, and pitch/other**, and **changing the
   mode recolours the cables already in the rack** (so the colour of a cable is derived from the mode and, for By function, from its output jack's kind; for Random
   it is re-rolled once at the switch and then stored). Still open: the colour of each group, and the legend's place.
3. **Modules page next steps:** search (the naming keyboard), the Manual button, downloads (catalog JSON, hash, resume), packs and a starter
   pack banner, the real CV/thumbnail cost per module.
4. **Signals follow-ups** (`core/SIGNALS.md`): REFERENCE named on tiles and manuals; series presets set it; jack-kind tags and tinted rings.
5. **Repo check for stale generated files** (rebuild all, fail if layout / params / store change).
6. **Website** (`docs/site/build_site.py`, committed `4cd71bc`; output `docs/site/out`, not committed): first pass built (home, filterable module
   listing, a page per module, features and manual outlines). To do: the manual chapters with labelled pictures, features screenshots and
   demo GIFs (hybrid: scripted offline plus device captures or the user's recordings), the user's review of the look. No browser on this machine:
   previews are sent as self-contained HTML.
7. **SYS-55 engine**: sourced values in `sys-55/docs/circuit.md`; open: 921 schematic pages, AUX outs and clamp level, 905 tank, filter-bank Q.
8. **CV OUT testing: postponed by the user.** First measurement below. Then pitch calibration.
9. **Second series**, then the **checks before any public step** (all wait for Akai's 3.11 and SDK): catalog hosting, names and the "MPC"
   trademark, Gen1 memory, the history rewrite for one old commit with a device address, knob-cap source, per-pack licence check.

## UI and rack features (user's request 2026-12-07; ideas mine, all wanted: "plan all of those ideas for ModularMPC and the system plugins")

**Scope.** "Plugins" = ModularMPC and the series plugins (SYS-100M, SYS-55, BASICS). Each takes what fits; the series plugins keep their
fixed module lists, so the MODULES tab is ModularMPC only. SYS-55's own palette and look for these pages is **parked**; until it
is taken up SYS-55 keeps its present pages (the mock-up of a black / orange SYS-55 SETTINGS and picker is in the session notes only).

**UI kit** (shared by all four plugins, each in its palette; mock-ups approved in outline 2026-12-07, "same across the whole
plugin"): cards with hairline borders and rounded corners instead of the heavy rule; a header with a short accent tick, the title
and the plugin's name; two text levels (SemiBold name, Regular grey detail, sentence case); toggles, segmented controls, outlined
and primary buttons; the accent colour only for what is active; rows 48 px, tap targets at least 44 px, the whole row tappable.
Applies to SETTINGS, the naming keyboard, the module picker and (ModularMPC) MODULES. Needs: Titillium Web Regular and SemiBold
in `core/tools/fonts` (SIL OFL; fetched 2026-12-07 from the Google Fonts repository, licence file still to add), kit functions in
`core/tools/studio.py` driven by `THEME_PALETTE`, preview with `preview_skin.py`. The skin's widget budget is the limit: rows and
controls are reused, not added.

**Modules page: layout options** (drawn 2026-12-07, none chosen yet; all share the header, the allowance strip and the queue):
- **A. Three columns** (series and kind filters, list, allowance and queue panel): the densest; best for a catalog of 60+.
- **B. Card grid with thumbnails and a basket bar:** a small drawing of each card (heading colour, knob and jack dots), search, series
  and kind chips; browsing is visual; shows about 16 modules a page; no room for descriptions.
- **C. List with a detail pane:** compact list on the left; the right shows the selected module's card preview, controls, inputs,
  outputs, how many are in the rack, skin cost, a manual blurb and Install / Remove; the allowance sits in a strip on top.
  Reads best for choosing; one tap more per module.
- **D. Shelves** (store front): a starter-pack banner, then rows by use (Installed, Oscillators, New and updated) with "See all";
  good for discovery and packs, weak for finding a known module (so it needs search).
- Likely best: C's list and detail with B's thumbnail in the pane and a search box, and D's pack banner on top when packs exist.
  The user decides.

**Rack features** (each for ModularMPC and the series plugins unless noted):
1. **Signal probe.** In Patch Mode, tapping a jack or a cable number shows, in the header, the cable's source and destination, its
   live voltage and a small scope trace. Needs: a lock-free tap of the jack's last block (max/min and a decimated trace) in
   `core`, read by the UI thread; header widgets (a handful, reused for every probe); test = a known oscillator output reads its
   voltage and shape. Moderate work; the most useful of the set.
2. **Undo and redo for patching.** Two buttons in the header or bottom row; a history of cable changes (add, remove, move) kept in
   the plugin (not saved with the project); a limit of 50 steps. Cheap: the cable list is a plain list (`cables_`); every change
   already goes through `connect` / `lift` / `release`, so history is recorded there. Test in `plugin_test`.
3. **Preset list that scales:** search and series filter, a star for favourites (stored beside the presets, never in factory
   files), a "recent" group, split Save (overwrite or save as new). Builds on the existing preset page (`core/src/preset_ui.h`).
4. **Picker with context:** a Recent and Favourites row above the grid, a card thumbnail and jack / control counts for the selected
   tile, a badge for how many of that module the rack holds, search (ModularMPC, 60+ modules). The thumbnails come from the card
   images the build already writes; the same thumbnails serve the Modules page and the website.
5. **CPU readout:** a rack CPU meter in the header and a flame on a module that costs a lot (a per-module timing in `core`,
   averaged, never on the audio thread's critical path beyond two clock reads per module). Needs a calibration against the
   host's own meter on the Live III and the Force.
6. **Empty states with a first step:** an empty rack offers "Add a module" and three starter patches (a basic voice, FM, a sequenced
   bass), built from presets; empty Modules lists say why and what to do.
7. **Touch sizing:** part of the UI kit (above): 44 px minimum, 48 px rows, the whole row a target.
8. **Cable tidy-up:** colour cables by signal type (audio, CV, gate) as an option (now also planned as a SETTINGS choice: see 2a), and fade the cables not touching the module being
   handled. Needs the jack-kind tags from `core/SIGNALS.md` ("Showing what a jack is"); the cable colours today cycle by number.

**Order:** UI kit and the Modules page first (they set the look and the manager's UI), then 2 (cheap), 1, 4, 3, 6, 8, 5. The series
plugins get the kit and 1 to 6 once ModularMPC has them (same `core`); 8 waits for the jack tags.

## The MODULES tab (asked for 2026-12-07; layout C chosen and built, see "Where it stands"; the design below is the original proposal)

A third tab beside RACK and SETTINGS: browse, install, remove, and see what is left of the allowance.

**Allowance.** At most 64 installed module types (device finding: load and tab-switch time grow with widget count). A meter
across the top: `37 of 64 module types installed - 27 free`, a bar, and a second line for the skin's size in the RAM disk
(`/var/volatile/tmp/filmstrips`; MPC's memory climbed 400 MB to 1 GB at 100 types) so the user sees both limits. Installing past 64
is refused with the reason and a suggestion to remove one. Counted by type, not by instance: five VCOs in a rack cost one.

**Layout** (1280 x 628, like the preset page):
- Left (about 300 px): filters. SERIES (All, SYS-100M, SYS-55, BASICS, ...), KIND (oscillators, filters, amplifiers, envelopes,
  modulators, utilities, sequencers, effects, keyboard), STATE (All, Installed, Available, Update), and a search/keyboard button
  (reuse the naming keyboard).
- Centre: the list, rows of about 46 px with a series colour square (as the picker tiles), the name and one-line description, the
  width in units, the size, a lamp (INSTALLED, UPDATE, IN USE), and one button: INSTALL / REMOVE / UPDATE. Paged with the arrow
  buttons (as presets). A tap on a row opens its detail strip: a thumbnail of the card, jacks and controls, manual text, files.
- Right (about 260 px): the allowance meter, then queue and status: what is downloading (bytes, progress), what will be applied,
  and one APPLY button. Banner: "Re-add ModularMPC on its track to see the new modules" with the reason (MPC reads skins when the
  plugin is added).
- Packs: a row can be a pack (a series, or "Essentials: KEYS, VCO, VCF, ADSR, VCA, OUT"), with INSTALL ALL and a count that
  says how many of its modules are free to add against the allowance.

**Behaviour.**
- Browse needs the network only for the catalog (a small JSON, cached; the last copy works offline). Install downloads art and
  layout only (panel PNGs, card layout, metadata, sha256 per file); DSP of every released series is in the plugin, so installing is
  a skin rebuild. A module of a new series needs a plugin update first: its row says so and offers no button.
- A queue, then APPLY: several changes cost one skin rebuild and one re-add. APPLY is disabled while a download runs.
- Removing a module that is in the current rack or a saved patch is allowed; the card becomes a "missing module" blank offering
  to install it again (already built). IN USE shows on the row for the current rack.
- Offline install from a zip on a drive (FROM DRIVE button), same files and hashes.
- Failure rules: a download writes `x.new`, checks the hash, then renames; the old skin stays until the new one is complete;
  TUI.json is renamed last; an interrupted apply leaves the old rack working.
- Network: HTTPS through the system `libcurl.so.4` with `/etc/ssl/certs/ca-certificates.crt` (device-verified 2026-12-05, as the
  OpenMPC Plugin Manager does); worker thread, never the audio thread; resume on failure.

**Build order for the tab.**
1. C++ composer + install/remove with a local folder as the "catalog" (no network), allowance counted and enforced. Test offline
   (`install_test`), then on the device.
2. The tab itself: filters, list, detail strip, meter, queue/APPLY, banner; same widget pattern as the preset page; watch the
   widget budget (the tab adds rows, not types). Preview offline with `preview_skin.py`.
3. Catalog JSON schema, test catalog on a local web server, download + hash + resume (reuse the Plugin Manager's approach).
4. Public catalog hosting after 3.11; signed or hashed catalog; update checks.

Open for the user: whether UPDATE should be automatic or manual; whether packs count against the allowance as their modules (yes
in this design); whether the tab also lists series plugins' own modules (SYS-100M and SYS-55 are fixed lists, so no).

## The website (asked for 2026-12-07; first pass built, see the remaining plan; the plan below is the original proposal)

Three parts, one static site, generated from data the repo already has so it cannot drift from the plugins:
- **Modules listing:** every module of every series: card picture, name, series, kind, width, one-line description, jacks and
  controls, the sound examples where we have them, whether it is in a series plugin, in ModularMPC's store, or both. Filters like
  the MODULES tab's. Generated from the module registry (ids, series, kinds, descriptions in one place, see `core/README.md`)
  and the catalog JSON the store will use, so the site and the store list the same thing.
- **Manual:** one page per series (SYS-100M, SYS-55, BASICS, ModularMPC itself) plus the shared parts: the rack and scrolling,
  Patch Mode and cable numbers, the bottom row, Q-Links and their badges, presets, the SETTINGS and MODULES tabs, signal levels
  (`core/SIGNALS.md`), CV OUT. Module pages come from each series' README / `docs/circuit.md` (what is modelled, sourced values,
  what is not) so manual text is written once. Every control and jack gets a labelled picture.
- **Features page:** the headline features with a screenshot each: mixed series in one rack, Patch Mode with numbered cables and
  coloured rings, the module store and allowance, 64 types, polyphonic cables, presets, the series looks.

**Screenshots without the device** (device screenshots stay sparing): the offline skin preview (`core/tools/preview_skin.py`,
plugin test screen dumps) renders any rack to a PNG, and the cards are files already (`build/.../Plugin Skins/card_*.png`,
`dim_*.png` for Patch Mode). A script builds a fixed set of named racks (one per manual page and feature) and writes the images,
so they are regenerated with each release. A few real device photos or screenshots (the user's call) for the features page.

**Build:** a small static generator in `docs/site/` (Python, templates, no framework) that reads the registry, READMEs and the
catalog and writes plain HTML; the site's own look follows the plugins' (near-black, crimson, Titillium Web). Same rules as the
plugins: no trademarks or logos in names (product names only to say what a series is modelled on, in text), no reference photos,
no stock skins or fonts that are not OFL; each series has its own sigil from `~/sd88me-assets` (that repo is the public website, so
names pushed there are public). Keep the repo device-generic: no addresses.

**Demo GIFs** (user: a hybrid, 2026-12-07). No `ffmpeg` on this machine; PIL writes the GIFs. (1) Scripted demos built offline for most
features: a plugin test drives the real parameters step by step, `preview_skin.py` renders each state, PIL adds a tap highlight and
assembles the GIF (regenerated each release). (2) Real captures for what needs the real feel (dragging a plug, the Modules page on
the device): the Live III's remote server can tap and drag and return screenshots (saved to files straight from `curl`, about 1-2
frames a second), or the user records the screen and the clip is cropped and converted. Device runs use a scratch project and need the
user's OK each time.

**Hosting and timing:** private until Akai's 3.11 and its SDK are public, like the repo and the catalog. Then either a section of the
existing SD88ME site (`~/sd88me-assets` is its asset repo) or a project page; decide with the user. The catalog JSON and the site
can be served from the same place.

Build order: (1) the registry export (one JSON of modules); (2) the generator with the modules listing; (3) the screenshot script;
(4) the manual pages, series by series, starting with SYS-100M (most documented); (5) the features page; (6) review with the user,
then wait for 3.11.

## CV OUT (built 2026-12-06, PC-tested only)

`core/src/cm/cvout.h` (module), `core/src/cv_port.h` (sender), `core/tests/cv_test.cpp`, manual in
[`basics/README.md`](../basics/README.md). Four inputs; per channel PORT (off, 1-8) and MODE (CV 0-5 V, GATE, BIP = +2.5 V).
Sent from the plugin's worker thread (every 4 ms, on change) to MPC's `Private` rawmidi output as `BF 2n hi BF 2n+1 lo`
(14 bit; format and slot 0 from mpc-vst-plugins `docs/CV_OUTPUTS.md`). Nothing is opened until a port is chosen; released ports
and a closing plugin send 0 V. Tests catch the bytes with `MMPC_CV_SINK=<file>`.

- **Read on the Live III (read only, 2026-12-06):** `Private` is on card 0 (`III`); MPC's two write handles on `midiC0D0` have
  O_APPEND set (fdinfo flags `02406001`), so a second writer opening in append mode should be let in.
- **Not verified:** that our open succeeds on the device; anything at a jack. We have never written to the port, and it also
  carries MPC's panel traffic.
- **First measurement:** project saved, monitors down, nothing sensitive on the CV jacks. Add CV OUT, PORT 1, MODE BIP, nothing
  patched: expect about 2.5 V on one jack. Check the plugin's log (`cv: open: hw:...`), that pads, lights and screen behave, then
  walk PORT 2-8 for the slot-to-jack map; CV mode with a KEYS or ADSR source for range and linearity; GATE for timing.
  Never share a port with a CV track.
- **Afterwards:** record results (and the O_APPEND finding) in mpc-vst-plugins `docs/CV_OUTPUTS.md` and `docs/NOTES.md` by PR;
  not done yet. Then pitch calibration (1 V/oct into 0-5 V is about five octaves; the series' 0 V notes differ).

## Looks

- ModularMPC: the "studio" theme (`core/tools/studio.py`): near-black, crimson, Titillium Web, a colour per module type; each
  series' cards and picker tiles keep their series' look.
- BASICS: studio cards rendered in Blender (charcoal, small black screws), no SD88ME mark.
- SYS-100M: its rendered 100M look; the heading carries the sand mark and its sigil.
- SYS-55: the 900-series look drawn in 2D (`sys-55/tools/moog_look.py`; pack hooks `card_art`, `moving_frames`, `strip_art`,
  `blank_art`, `PICKER_TILE`, `THEME_PALETTE`, `PICK_TILE_H` in `core/tools/make_skin.py`).
- All: bottom row with the long LEVEL fader and PATCH; SETTINGS has PATCH MODE, PATCHING, CASE (clear), Q-LINKS NUMBERS.

## What it is

A repo of circuit-modelled modular synth series for MPC OS devices (local folder `~/ModularMPC`, private GitHub
`open-mpc/modularmpc`):

- **Series plugins:** each series is its own plugin and release, complete and fixed. The first is SYS-100M (`sys-100m/`, after the
  Roland System 100M: 21 module types, presets, manual in its README).
- **ModularMPC:** one plugin whose rack mixes modules from every series, with an in-plugin store (like VCV Rack's library) to install
  and remove modules.

Name: the project and the combined plugin are **ModularMPC** (user's choice 2026-12-05; working title before: MPC-Rack).
Note: "MPC" is Akai's trademark; revisit before publishing.

## Rules (from the user; keep applying)

- Public since 2026-12-08 (owner cleared publication). Nothing private goes into a commit: no device addresses, serials, keys or personal details.
- No trademarks or logos in plugin names or panel art (hence "SYS-100M" and code names per series). Product names only to say what
  is modelled, in docs.
- Never commit Akai's stock skins, the Steinberg SDK, licensed fonts (OFL is fine) or reference photos (`sys-100m/docs/ref`,
  `sys-100m/spike/skins`).
- Keep the repo device-generic: no device addresses or serials (history was rewritten on 2026-12-08 to take one out).

## Device results that shape the design (MPC Live III, 2026-12-05)

From `tests/widget-scale/` (details and table in its README):

| Finding | Consequence |
| --- | --- |
| Load and tab-switch time grow with the skin's widget count: 64 types (11k widgets) a few seconds slower to load, 1-2 s tab switch; 100 types (17k) about twice that | **At most 64 installed module types** (user's decision) |
| Changing what a screen column shows (enabling a different card) is snappy | Many types in the skin are fine at run time; only load and tab switch cost |
| Q-Links bound straight to a 66-step choice parameter did nothing; through plain 0-1 parameters (as SYS-100M's q01-q16) they work | Q-Links always drive float parameters |
| A plugin can download over HTTPS through the system `libcurl.so.4` (CA bundle `/etc/ssl/certs/ca-certificates.crt`), as the OpenMPC Plugin Manager does | In-plugin store is possible |
| A plugin can rewrite its own `Plugin Skins/` (files by `.new` + rename, TUI.json last); after remove and re-add MPC shows the new skin, **even images overwritten under the same name**; no restart | Install = rebuild the skin, then re-add |
| MPC decodes skin images into a RAM disk (`/var/volatile/tmp/filmstrips`, 3.9 GB, emptied only by a reboot or with MPC stopped); the 100-type load added 197 MB there; MPC's memory 402 MB -> ~1 GB | Watch skin image size; Gen1 devices have far less memory (not measured) |

Found 2026-12-07 on the Live III while testing ModularMPC (remote driver; full detail in the git log):

| Finding | Consequence |
| --- | --- |
| A label bound to a parameter takes the touch from anything under it; a button needs to be the **last** widget over its area (a clear picture, alpha 3, as its touch area) | Row buttons are drawn after their labels and strips; a labelled button gets a clear touch button on top (`modules_page.touch`) |
| MPC deadlocked inside itself (main thread waiting on a future, an audio thread on a mutex; no stack of ours) when a preset load pushed about 1,800 parameter notifications from the worker thread in a burst | Every worker-thread push is paced (`pace()`, 2,000 a second, burst 32); a load places all slots, then syncs the screen once (`bulk_`); the host is asked to re-read names from the worker, not the audio thread. After it: Stress A (24 modules, 24 cables) and Stress B (12 dense cards, 48 cables) load, audio never stops |
| Each add of ModularMPC to a track decodes about 180 MB of skin images into the RAM disk `/var/volatile/tmp/filmstrips` (3.9 GB), freed only with MPC stopped; a day of installs and re-adds filled it to 93 % and froze the device | During development: `systemctl stop acvs; rm /var/volatile/tmp/filmstrips/*; systemctl start acvs` every few installs. For users: the Modules page's Apply should say a re-skin uses memory until the next restart (to do) |
| With Stress B loaded: RACK tab appears 1.2 s after the tap, SETTINGS and MODULES 0.5 s; CPU line 20 % (B) and 28 % (A, 24 modules idle); taps on lists reach the plugin in 0 to 3 ms | The tab-switch cost is the rack's widget count, as the widget-scale test said |
| Diagnostics now in the plugin: `modularmpc.log` has a 5 s heartbeat (pushes, name reads, audio blocks) when something happened, tap latencies for list taps, and, if audio stops for 10 s, `modularmpc-stacks.txt` with every thread's stack | Read them first when the device misbehaves |


Decision: **option 1** of the layout ideas: wide cards (3 and 4 units) start only on whole-unit columns (cuts their copies);
half, 1.5 and 2-unit cards anywhere. Grid-snapped panels and a focus view were declined for now.

## The design

- **Rack set:** up to 64 installed module types, chosen by the user from the catalog. The skin carries only these.
- **Store page** in the plugin (built like SYS-100M's preset page: rows, paging, filter buttons, lamps): browse by series and type
  (oscillators, filters, amplifiers, envelopes, modulators, utilities, sequencers, effects), install or remove modules or packs.
  Installing downloads art and layout, rebuilds the skin, and asks the user to re-add the plugin. Offline install from a zip on a
  drive too.
- **Downloads carry art and layout only** (panel PNGs, card layout, metadata). The DSP of every released series is compiled into
  ModularMPC; a new series' DSP means an ModularMPC update. Downloaded DSP libraries (VCV style: `dlopen` per pack) are a possible later
  step; they need a stable core ABI, builds per CPU, and signed/hashed downloads.
- **Fixed parameter table:** the same parameters whatever is installed. Module selectors sized for the maximum (menu = Empty + 64
  places + Covered), generic per-column controls sized for the largest card in any series (choose the bound now). Saved projects
  and automation stay valid across installs.
- **Stable module IDs** (`sysm100.110`, ...) in patches and presets, not menu positions. The plugin maps installed IDs to its 64
  places. A patch needing a missing module shows a "missing module" blank card offering to install it.
- **Catalog hosting** must be public (the repo is private): a public catalog site or release assets, after the 3.11 release.
- Series plugins (SYS-100M ...) stay as they are: fixed type lists, exact panels, under the widget budget.

## Plan

1. **Split SYS-100M into a core and a pack**, with no visible change to SYS-100M.
   - `core/`: rack (`rack.h`, cables, keyboard bus, oversampling), module base (`module.h`, `parts.h`), the plugin shell
     (patching, scrolling, Q-Links, presets, state), the skin builder (`make_skin.py` minus the module data), Blender renders,
     preview/audit tools.
   - `packs/sysm100/` (or keep `sys-100m/`): module headers, `cards.py`, Q-Link layouts, factory presets, renders' inputs.
   - Done when `./build.sh test` in `sys-100m/` still passes and the built plugin is byte-for-byte the same skin.
2. **Fixed IDs and parameter table in the core.** Module registry with ID, series, type, width, description (one place, feeding
   the picker filters, Q-Links and docs). State format with IDs (keep loading SYS-100M's existing saves: map old menu indices to
   IDs). "Missing module" card. Option 1 placement rule.
3. **ModularMPC plugin from local packs.** Builds from the core with every pack's DSP; a rack-set file in its folder; the plugin
   rebuilds its skin from per-module fragments (card widgets with placeholders for column and place, plus images). The skin
   generator must therefore run on the device, in C++ (or from pre-made per-module JSON fragments merged by the plugin). Test
   with SYS-100M's modules only.
4. **Store page and downloads.** Catalog JSON (modules, packs, files, sha256), download with resume and hash check (reuse the Plugin
   Manager's approach), install / remove, re-add prompt. A small test catalog first.
5. **Second series** (a code-named pack after another maker's modular), so racks can mix.

## Done so far

- Steps 1 and 2: `core/` + packs ([`core/README.md`](../core/README.md)); module registry with ids, saves by id (older SYS-100M
  saves map over), Missing module, the 64-place rack profile.
- VCV support (user's decision): polyphonic cables, 1x rate for self-anti-aliasing modules, `MidiPoly`, `cm/hosted.h` +
  `core/rack-compat/`, the BASICS pack.
- Step 3 parts 1 and 2: [`modular/`](../modular/README.md) with both packs compiled in, paged picker with series and type filters,
  both factory banks. About 4,300 widgets, TUI.json 3.4 MB.

## VCV Rack modules as packs (tested 2026-12-05)

Question from the user: build our own ecosystem, or use VCV Rack's? Proposed answer: **our own core, plus a shim so open-source
Rack modules can be packs**. Rack itself cannot be the host: MPC skins cannot draw its panels, and its library ships no ARM
Linux builds. [`tests/rack-shim/`](../tests/rack-shim/README.md) built Fundamental's VCO, VCF, ADSR and VCA-1 unchanged (DSP)
with a ~40-line shim and ran them in SYS-100M's rack on the Live III and the Force: CPU about the same as our models (16.9 % vs
18.2 % of an A76 for 4 voices; 83 % vs 66 % of the Force's A17).

- Panels are ours to draw: Fundamental's panel design is CC BY-NC-ND (no derivatives), so cards cannot be rendered from its
  SVGs. Other packs need a per-pack check. No "VCV" in names.
- Each pack still needs: a card layout (control and jack positions can be read from its widget code), descriptions, Q-Links.
- Core questions it raises (settle in plan step 2): polyphonic cables; per-module sample rate (these could run at 48 kHz).
- Licences: Rack and Fundamental code GPL-3; an ModularMPC with them stays AGPL-3 / GPL-3 compatible and must ship source.
- Decided: it is part of the plan (above).

Open questions for the user: catalog hosting; whether ModularMPC is also built for Gen1 (memory); which series comes second; the
history rewrite for the old device address.

## Open questions for the user

Catalog hosting; whether ModularMPC is also built for Gen1 (memory); which series comes second; the history rewrite that removes
an old device address from one old commit; the name ("MPC" is Akai's mark). Commit `053c9f2` carries a wrong co-author model name
(left as is).

## Where things are

| Path | What |
| --- | --- |
| `core/`, `sys-100m/`, `basics/`, `sys-55/`, `modular/` | core and the four plugins; each plugin has `build.sh test`, `render.sh` (SYS-55's cards need none) and a README |
| `core/SIGNALS.md` | how series' cables agree (volts, pitch, gates, where 0 V is) |
| `tests/rack-shim/` | VCV Fundamental modules in SYS-100M's rack: CPU benchmark |
| `tests/widget-scale/` | the scale and install tests (targets commit `262e32a`; test plugin uid `S1Lb`, safe to overwrite) |
| `docs/HANDOFF.md` | this file |

## Working notes

- Build: `cd <plugin> && ./build.sh test` (BASICS and ModularMPC output under `build/stage/pack/build/`). Together they can pass
  10 minutes: run one at a time or in the background. Run the VCV pack's source fetch first on a new checkout
  (`core/rack-compat/fetch.sh`).
- Preview without a device: `./build/plugin_test <so> build/rack.txt` writes screen dumps (`.2` the other end of the rack,
  `.3` BASICS' CV OUT); then `PACK=$PWD python3 ../core/tools/preview_skin.py build/rack.txt build/rack.png 0`.
- `render.sh` needs a first build (for `build/modules.txt`). `render.sh parts` needs 48 samples: a low count overwrites the good
  parts. SYS-100M's skin should stay identical after theme work (`diff -rq` its `skins/`).
- Install: SDK at `~/mpc-plugin-builder-sdk-next`;
  `python3 $SDK/tools/mpc_remote.py <device> --drive 1 --yes update "<plugin folder>" ...`, then remove and re-add on the track.
  The device's address is in the agent's local notes, not here. On 2026-12-06 the Live III refused the SSH key (publickey only,
  no password login) until the user sorted it on the device; the cause is unknown.
- Device shell is BusyBox (no `head -N`). `/tmp` on the PC is a small tmpfs: don't copy build trees there.
- The SDK's `host_sim test` reports state round-trip failures for screen parameters (known, all three).

# Your first module, start to finish

About an hour for a simple one. You need a C++17 compiler (`g++`), Python 3 with Pillow (`pip install pillow`), and this repository. **No MPC is needed** to write,
check and preview a module. Read [CONTRACT.md](CONTRACT.md) once; this guide points at its sections as they matter.

## 0. What a module is

Three small things, plus one line that lists it:

| Part | File | What it is |
| --- | --- | --- |
| **Engine** | `src/cm/<name>.h` | A C++ class: its jacks (volts in and out), its controls (knobs and switches, 0 to 1), and `tick()`, one sample of its circuit. |
| **Card** | `tools/cards.py` | Its face: where each jack, knob, switch, lamp and label sits, in millimetres. |
| **Q-Links** | `tools/pack.py` | Which controls the MPC's 16 Q-Link knobs take when the card is touched. |
| **Entry** | `src/cm/entries.h` | One line: id, name, categories, description, and how to make it. |

A group of modules is a **pack** (a series): `pack.json` says who made it and under what licence.

## 1. Start a pack

```sh
sdk/tools/new_pack.sh my-pack "MY SERIES" "Your name"     # a folder ./my-pack/ with two working modules
python3 sdk/tools/modcheck.py my-pack --update-lock        # builds, checks, writes modules.lock
python3 sdk/tools/preview_cards.py my-pack                 # my-pack/build/sdk/cards/cards.png
python3 sdk/tools/render_module.py my-pack my.filter out.wav --in SIG=saw:110 --set CUTOFF=0.4   # hear it: a WAV, 4 s
```

The script makes the folder at the top of this repository. For a pack you mean to publish, move it to a folder of its own from the start (see "Your pack in its own repository") and give the tools its path.

`my-pack/` now holds the ATTEN and LFO example modules under your series' name. Keep them as models while you write your own, then delete them (their lines in `entries.h`, `cards.py`, `pack.py`, and `modules.lock`).

## 2. Write the engine

Open `src/cm/atten.h`: it is 40 lines and shows the whole shape. The API (from `core/src/cm/module.h`):

```cpp
class MyModule : public Module {
public:
    enum { kIn, kOut };          // jack numbers: saved patches hold them, so the order is for ever
    enum { cGain };              // control numbers, same rule
    MyModule() {
        addIn("IN");  addOut("OUT");          // jacks, in this order
        addControl("GAIN", 1.0);              // continuous 0..1, with its default
        addControl("SHAPE", 0, 3);            // a switch: 3 positions (0, 1, 2), default 0
        addLamps({"ACTIVE"});                 // optional panel lamps
    }
    const char *type() const override { return "MYMOD"; }   // the name on the panel
    int oversample() const override { return 0; }           // 2 circuit models, 1 self-anti-aliased, 0 no say
    void prepare(double fs) override { /* sample rate in; reset every state here */ }
    void tick(const Bus &bus) override {
        const double x = jacks[kIn].read(0);                // 0 = what an unpatched input reads
        jacks[kOut].out = x * (c(cGain) - 0.5) * 2;         // c(i) = control i's value
    }
    unsigned lamps() const override { return 0; }           // bit i = lamp i lit
};
```

Things to know (each is in CONTRACT.md):
- **Volts**: audio about ±5 V, pitch 1 V/oct, gates above 1.5 V are high (section 1). Clamp outputs to ±15 V.
- **Unpatched inputs** read their normal: `read(normal)`. A module should work with no cables.
- **`tick()` is hot**: it runs 96 000 times a second for every module. No allocation, locks or logging (section 3).
- **`prepare(fs)` resets everything**, including phases and filter memories. The check proves it.
- **Time-based modules** (LFO, envelopes, delays, filters): compute coefficients from `fs` in `prepare()`, not from constants. Look at `lfo.h`.
- **Polyphony**: a cable carries up to 16 voices, and a mono module that reads audio the obvious way hears only the first. Read the next section before you write an input.
- **Randomise** moves every knob and switch. Mark an oscillator's pitch and range with `tuningControls`, and what must stay put (a run switch, an output's level) with `keepControls`: CONTRACT 7.
- **Noise**: take randomness from a seeded generator initialised in `seed()`/`prepare()`, never `rand()`, so two loads of a patch sound alike.
- **The keyboard bus** (`bus.cv`, `bus.gate`, `bus.trig`) is the case's keyboard connection; most modules ignore it.

### Polyphonic cables

A player with chords sends several voices down one cable. Decide for every input which of three kinds it is:

| Your input | Read it with | What it gets |
| --- | --- | --- |
| Audio into a mono module (mixer, filter, delay, reverb) | `jacks[k].readSum(normal)` | every voice added together |
| Control voltage into a mono module (cutoff CV, gate, pitch) | `jacks[k].read(normal)` | the first voice |
| Any input of a polyphonic module | `jacks[k].readVoice(v, normal)` | voice `v` (a mono cable feeds them all) |

A polyphonic module takes its voice count from the cable it follows (`netChannels()`), sets `channels` on each output and writes each voice with `setVoltage(v, x)`: `atten.h` is the whole shape. `modcheck` sends a signal on the second voice and lists the inputs that did not answer it, so read that list: a mixer channel or an audio input named there is a bug.

## 3. Register it

In `src/cm/entries.h`, add the header and one entry (the id is permanent: `<series>.<module>`):

```cpp
{"my-series.mymod", "MYMOD", "filters", "A ONE-LINE DESCRIPTION", []() -> std::unique_ptr<Module> { return std::make_unique<MyModule>(); }},
```

Categories: `oscillators filters amplifiers envelopes modulators utilities sequencers effects` (one or more, comma separated). The description is for the picker: 31 characters at most.

## 4. Draw the card

In `tools/cards.py`, `CARDS["MYMOD"] = (width in units, [items])`. Positions are millimetres from the top left; half a unit is 34.8 mm, a card is 122.2 mm high.

| Item | Call | Notes |
| --- | --- | --- |
| Header | `head("MYMOD", units)` | always first |
| Jacks | `jacks(y, ("OUT", x), ...)`, `out=True` for the output plate | name = the engine's; the usual rows are `TOPJ + 2` for outputs and `BOTJ` for inputs, but place them where the module reads best |
| Knob | `K(name, x, y, d, label, marks=[...])` | `d` = diameter in mm; `marks` the printed scale |
| Fader | `S(name, x, y0, y1, label)` | `y0` top, `y1` bottom |
| Switch | `W_(name, x, y, values, labels, label=...)` | `values` the positions, `labels` their words |
| Button | `B(name, x, y, label)` | momentary |
| Lamp | `L(name, x, y)` | name = the engine's lamp |
| Print | `T(text, x, y, size)`, `R(x0,y0,x1,y1)` line, `F(...)` box, `A(...)` arrow | `size` in mm |

The rules for placing things (spacing, the strip under the header, sizes) are section 5 of the contract; the check enforces them. Draw, then look:

```sh
python3 sdk/tools/preview_cards.py my-pack          # outlines show the knobs, switches, faders and lamps at their real size
```

Q-Links: in `tools/pack.py`, `qlink_layout()` gives each module its rows of up to four controls, the ones a hand wants first at the front.

### Panels of your own

A pack that does nothing gets the studio look. To draw your own, add any of these to `tools/pack.py` (with `CARD_STYLE = "own"`); each is optional, and `px` is pixels per millimetre:

| Function | Returns | Draws |
| --- | --- | --- |
| `card_art(t, items, units, px)` | a picture `units` half units wide and a card high, or `None` | the whole face: panel, print, scales and the fixed parts (screws, jack plates). Not the parts that move |
| `moving_frames(t, i, px)` | `(key, [frames])` or `None` | a knob (64 frames, lowest first), a switch (frame n = value n) or a button, centred on the item. `key` names the strip: items with the same key share it |
| `slider_cap(t, w, h)` | a picture, or `None` | the cap of a fader, about `w` x `h` pixels |
| `PICKER_TILE(size, name, descr, units, colour, on)` | a picture | the module's tile in the picker |

`None` leaves that part to the studio look. The Modules page picture is your card with its parts at their defaults, made for you. The Q-Link numbers go where the card is clear of print: on a light panel that is where it matches the panel's own shade, so keep the bare panel even. `sys-55/tools/moog_look.py` is a worked example. `preview_cards.py` draws your `card_art`.

If you render your art in Blender or another program, commit the pictures to your repository and load them with a path taken from `__file__`: the project's build has only Python and Pillow.

## 5. Check it

```sh
python3 sdk/tools/modcheck.py my-pack
```

Every line is `ok`, `WARN` (read it, it may be fine), or `FAIL` (fix it). What it runs:

1. **manifest**: `pack.json` complete, licence one we can take, third-party code listed.
2. **behaviour** (`conform`): your registry built against the real core, then every module put through: names and limits; one second unpatched, patched with ±5 V and with ±12 V; every control at its ends and every switch position; 44.1, 96 and 192 kHz; two identical modules give identical signals; `prepare()` resets; lamps; CPU; denormals.
3. **catalogue**: ids and type names do not repeat any in the plugin.
4. **cards**: every jack, control and lamp on the card, by the engine's name; spacing, edges, the touch strip; the print-clash audit.
5. **Q-Links**: the names exist; rows of four.
6. **lock**: nothing a saved patch holds has changed since `modules.lock`.

Run `--update-lock` after you add modules or append jacks and controls; commit `modules.lock`. Run `python3 sdk/tests/selftest.py` if you change the tools (it plants 19 defects and requires each to be caught).

If your card copies a hardware panel, add `"geometry": "faithful"` to `pack.json` and spacing findings become warnings.

## 6. Make it cheap, give it a bypass and saved data if it needs them

```sh
python3 sdk/tools/perf.py my-pack cost                     # ns a tick, % of a core at 96 kHz (PERFORMANCE.md: the device, and what makes a module cheap)
python3 sdk/tools/perf.py my-pack save before.txt          # a checksum of every output sample, before you change the code
python3 sdk/tools/perf.py my-pack check before.txt         # after: "identical", or the modules whose sound changed
```

- A module that changes a signal in place says where the signal goes when it is bypassed: `through("IN", "OUT");` in the constructor (CONTRACT section 7).
- A module that keeps more than its knobs (a sequence) overrides `saveData()` and `loadData()` (CONTRACT section 8).

## 7. Build it as a pack and try it

```sh
modular/build.sh prepare                                    # once
python3 core/tools/make_pack.py my-pack out                 # out/folder goes over a plugin folder; out/my-pack.mpk is the download
```

Copy `out/folder/` over a copy of the plugin folder (PC test: `modular/tests/pack_module_test.sh` does exactly this with the example LFO) and the module appears on the
Modules page. `PACKS.md` explains what is checked and why a pack can be refused.

## 8. Your pack in its own repository

Keep your pack in a repository of its own, outside this one: the project's build fetches it, at one exact commit, into a temporary folder somewhere else. So **no path in your pack may point outside it** (`../../core/...` works on your computer and fails there). `modcheck.py`, `preview_cards.py` and `make_pack.py` all take a folder anywhere:

```sh
python3 sdk/tools/modcheck.py ~/my-pack
```

To run the project's own build of your commit before you publish it, list it in a copy of the registry and tell git to read that address from your folder:

```sh
printf '{"format":1,"packs":[{"pack":"my-pack","repo":"https://github.com/you/my-pack","commit":"%s","path":"."}]}' \
    "$(git -C ~/my-pack rev-parse HEAD)" > /tmp/my-registry.json
GIT_CONFIG_COUNT=1 GIT_CONFIG_KEY_0="url.file://$HOME/my-pack.insteadOf" GIT_CONFIG_VALUE_0=https://github.com/you/my-pack \
    REGISTRY=/tmp/my-registry.json python3 core/tools/build_registry.py /tmp/my-registry-out
```

## 9. Listen, and submit

The checks prove a module is safe and consistent, not that it sounds right. Say in the pull request how you judged the sound (a recording from `render_module.py`, a comparison with the circuit, a description). The project builds your pack from your repository (see [SUBMITTING.md](SUBMITTING.md)) and a maintainer tries it on a device.

## Hosting an open-source VCV Rack module

If the module already exists as open-source Rack code, you do not rewrite its DSP: see `basics-extra/` (its `rack/*.cpp` are ten lines each: the module's own parameter, input and output numbers mapped to your names with `Hosted`; its `pack.json` lists the upstream files) and `core/rack-compat/`. The card, Q-Links and entry are written as above, and the code's licence goes in `third_party`. Panels from VCV are non-commercial or no-derivatives: draw your own. A module that needs a live display or a file browser does not fit.

## Hearing a module without an MPC

`render_module.py` runs your module's code, the same code the plugin runs, and writes what it outputs as a mono 48 kHz WAV (10 V is full scale).

    python3 sdk/tools/render_module.py my-pack my.filter out.wav --seconds 4 --in SIG=saw:110 --in "CUTOFF CV=const:2" --set RES=0.7

An input you do not name is unplugged and reads its normal. Sources: `saw:HZ`, `sine:HZ`, `square:HZ`, `noise`, `gate:SECONDS` (high for the first half of each period),
`const:VOLTS`, `note:MIDI` (1 V per octave, 0 V at C4). `--out-jack NAME` picks the output (the first by default). It prints the peak voltage and says so when the result is
silent. Use it to check a change by ear and to put a sound next to a pull request; it is not a substitute for the checker.

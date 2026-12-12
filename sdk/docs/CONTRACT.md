# The module contract

What every module must do so that **any mix of modules from any contributors behaves the same way in the rack**: patches load as
they were saved, nothing blows up a speaker, cables mean the same voltages, and a full rack still runs. Each section says what the
rule is, why, and which check enforces it (`sdk/tools/modcheck.py`, which runs `conform.cpp`). A rule marked *review* is for a person.

Numbers that come from the code say where. Where a number is a policy of ours and not a limit of the plugin, it says "policy".

## 1. Signals: one electrical standard

Modules in the rack are wired by cables that carry **volts** (as doubles). Everything depends on every module agreeing what a volt means.

| Signal | Standard | Where it comes from |
| --- | --- | --- |
| Audio | about ±5 V peak (`OUTPUT`: 10 V is full scale, so 5 V is half of it; a soft limiter starts at 8 V) | `core/src/cm/output.h` |
| Pitch CV | 1 V per octave | `core/src/cm/module.h` |
| 0 V pitch | C4 in ModularMPC (KEYS and MIDI-CV have a REFERENCE switch: C2 or C4; ModularMPC starts at C4, as open-source Rack modules do) | `PACK_PITCH_C4` in `modular/src/pack.h` |
| Gate | a gate is **high above about 1.5 V**; use a hysteresis (rise at 1.5, fall at 0.7) when you detect edges. Keyboards send +13.6 V / −0.96 V | `kGate`, `kGateLow` in `module.h`; threshold: policy |
| Trigger | a pulse, 2 ms or longer, high above 1.5 V. The 180's TRIG is +15 V | `kTrig` |
| Unipolar CV (envelopes, LFO UNI) | 0 to +10 V | policy |
| Bipolar CV (LFO, attenuverter) | ±5 V | policy |

Rules:
- **Outputs stay inside ±15 V** (clamp; hardware modules rarely exceed it). `conform` fails a module whose output passes 30 V with ±5 V audio patched to every input, or 100 V with ±12 V. *(conform: "within ±30 V", "no blow-up past 100 V")*
- **Never output NaN or infinity**, whatever the inputs and control positions are. *(conform: "finite")* The rack is the safety net, not the plan: it puts 0 on the cable in place of
  either (so one module's mistake cannot silence everything after it), notes the module, starts it again once (`prepare()`, then your saved data back) and logs it
  ("slot 3: 110 sent a bad value"). A module that does it again is silenced on its cables for good; it does not crash the rack.
- An unpatched input reads its **normal**: `jack.read(normal)` returns `normal` when nothing is plugged in. Use it, so a module works with no cables. (`readVoice` is the polyphonic version.)
- A control is 0 to 1 (continuous) or a **position** 0 to steps−1 (a switch); map it to your range inside the module. Do not read a control more than once per tick into different decisions, and do not write to controls from `tick()`.

## 2. Identity and saved state: append only, for ever

A patch saved today must load the same in ten years. The saved state holds:
- the module's **id** (`series.module`) per place, and its **width in half units**;
- every knob and switch by **control order** (control 1, 2, 3 ... of that module);
- every cable by **jack order** (jack 1, 2, 3 ... of that module).

So, once a module is released:
- **Its id never changes** and never disappears. A retired module stays (say so in its description: "SUPERSEDED BY ...").
- **Jacks, controls and lamps are never reordered, removed, renamed to mean something else, or resized** (a switch's step count). **New ones go at the end.**
- **A card's width never changes.** A different width is a different module: new id.
- **A change that alters how a released module sounds** (not a bug fix) is a new id, so old patches keep their sound. *(review; policy)*
- A default value may change (new patches only), but say so in the pull request.

`modcheck --update-lock` writes `modules.lock` (ids, widths, jacks, controls, lamps in order); commit it with the pack. From then on the check **fails** if
anything above changes, and warns when the pack has grown and the lock is behind. *(modcheck: "modules.lock")*

Ids and names:
- **Id**: `<series>.<module>`, lowercase letters, digits, `_` and `-`, exactly one dot, at most 40 characters; unique across *all* packs.
- **Type** (the name on the panel and in the rack bar): unique across all packs (the catalogue, `modular/store/store.json`, is checked). A module two packs share keeps the first pack's.
- Jack and control names: unique within the module, 1 to 24 printable ASCII characters, no `|`. Keep them short and say what it is: `FREQ CV`, not `INPUT 3`.
- Categories: one or more of `oscillators filters amplifiers envelopes modulators utilities sequencers effects`. Description: 1 to 31 characters, capitals by convention (the picker line).

## 3. Real time and cost

`tick()` runs once per sample, on the audio thread, at the host rate times `oversample()` (96 kHz when it says 2), for **every** module in the rack.
- **No heap allocation, locks, file or network access, logging or system calls in `tick()`.** Allocate in the constructor or `prepare()`. *(review)*
- **`prepare(fs)` resets everything** (phases, filter states, noise seeds, lamps) and takes the sample rate. A module that was used and then prepared again must equal a new one. *(conform: "prepare() resets everything")*
- **`prepare()` resets signal state, not saved data** (section 8): after it a module equals a new one with the same data.
- **Same inputs, same output**: two modules built alike, seeded alike (`seed(n)` is called with a different number per place), fed alike give the same signal. No `rand()`, no clocks, no statics that change. *(conform: "give the same signal")*
- **Work at any sample rate** (44.1 to 192 kHz). Derive times and coefficients from `fs`. *(conform)*
- **Cost**: measure it with `sdk/tools/perf.py` (`PERFORMANCE.md`: on the device, the numbers to expect, and how to make a module cheaper without changing its sound). Measured on the PC by `conform`, per module with every input patched: **fails over 5 % of a core**, warns over 1 %. For scale: a rack of 24 small modules measured 28 % of the Live III's CPU; SYS-100M's heaviest circuit models take 3.4 % on the PC. If you must be heavier, say why in the pull request (maintainers re-measure on the device). *(conform: "CPU")*
- **Denormals**: filters and feedback paths must not slow to a crawl on very small numbers. Silence after a burst must not cost more than ten times the burst per tick. Flush tiny states to zero or add a 1e-18 offset. *(conform: "silence after a burst")*
- **Oversampling**: `oversample()` returns 2 for circuit models that need the headroom, 1 for modules that anti-alias themselves, 0 for no say (the rack decides).

## 4. Polyphony

A cable carries up to **16 voices** (`Jack::kVoices`). A module that is polyphonic:
- reads each voice with `readVoice(v)`, and makes as many voices as its inputs carry (`netChannels()`), at least 1;
- sets its outputs' `channels` to that number and writes voice `v` with `setVoltage(v, x)`;
- treats a mono cable as the same value on every voice.

A mono module (one output voice) must choose for **each input**:

| The input takes | Read it with | What a chord does |
|---|---|---|
| audio (a filter, VCA, mixer, effect) | `readSum()` | every note is heard, mixed |
| a pitch, control, gate or clock voltage | `read()` | the first voice is used (added up, pitches would be nonsense) |

`read()` on an audio input is the easy mistake: it works with a single note and **silently drops every other note of a chord**. It has been made here more than once.
A module that only passes or scales signals (an attenuator, a switch, a gate) is best made polyphonic: the ATTEN in the template is. With a mono cable `readSum()` is `read()`.
*(conform checks every voice is finite and bounded, and prints a NOTE with the inputs that hear only voice 1: make sure none of them is audio.)*

## 5. The card

A card is the module's face: a Python layout in **millimetres** from the card's top left, in `tools/cards.py`, drawn by the plugin's art code and shown on the MPC's screen.
- **Width** in half units (`0.5, 1, 1.5, ...`; a half unit is 34.8 mm). Height is fixed (122.2 mm).
- **Every jack, control and lamp of the engine appears on the card, by exactly the engine's name, and nothing else is a jack or control.** *(modcheck: "cards check")*
- **Layout rules** (touch and legibility on a 7-inch screen; the numbers are ours, found by use on the Live III): *(modcheck: card geometry)*
  - **jack placement is yours to choose.** The usual layout is outputs on a plate along the top (`TOPJ`) and inputs along the bottom (`BOTJ`), so cables run the same way on most cards, and it is a good default for a new design. Group jacks with their controls, in sections, or in a hardware panel's own order if that reads better. Nothing checks it; a reviewer only asks that signal flow is easy to follow and outputs are told apart from inputs (the output plate, labels or colour);
  - **jack centres 15 mm or more apart**; no part's footprint overlaps another's;
  - **nothing but the header between 11 and 20 mm from the top**: that strip is the touch area that gives the card its Q-Links;
  - every part's centre at least 3.5 mm inside the card;
  - knobs 10 mm or more across (13 mm or more for the main controls: *review*); printed text 1.7 mm or more high (2.2 mm for anything a hand needs to read);
  - a header from `head()`.
- A card that **copies a hardware panel** keeps the original's spacing: set `"geometry": "faithful"` in `pack.json` and the spacing findings become warnings for the reviewer. (The SYS-100M cards are the example: `modcheck sys-100m --faithful` passes with warnings only.) A new design does not get this.
- **Capacity per card**: 32 controls, 48 jacks, 16 lamps (`core/tools/make_skin.py`, RACK). More than that does not fit in the plugin's parameter table. *(conform: limits)*
- **Print clashes** (`core/tools/audit.py`, run by modcheck): parts on parts and anything off the edge fail; print touching print is a warning. The shipped cards have a few (a title against a screw).
- **Q-Links** (`tools/pack.py`, `qlink_layout()`): the 16 Q-Links of the MPC follow the module being touched: up to 4 rows of 4 controls per section. The controls a hand reaches for first go in the first row. A control with no Q-Link works on the touchscreen only (modcheck lists them). *(modcheck: Q-Links)*

## 6. Names, art and licences

- **No trademarks or logos** in series, module or control names, on a card, or in a description: not a maker's name, not a model name that is the maker's. A function name is fine (`VCO`, `ATTEN`). Some existing modules carry model numbers, and the repository's README says those names still need a trademark check: a new pack should name what the module *does*, not borrow a model number. *(modcheck warns on known brands; review)*
- **No copies of a manufacturer's panel art, photographs or manual text**, no stock skins of the MPC, no Steinberg SDK files. Describe, do not copy. *(review)*
- **Licence**: this project is AGPL-3.0-only. A pack declares its licence in `pack.json` and **every piece of third-party code** it includes under `third_party` (name, licence, url). Accepted licences: AGPL-3.0, GPL-3.0, LGPL, MIT, BSD-2/3, ISC, Apache-2.0, MPL-2.0, Zlib, CC0. **Not**: GPL-2.0-only, anything non-commercial, anything without a licence. *(modcheck: manifest)*
- **Open-source VCV Rack modules** can be hosted (`core/src/cm/hosted.h`, as BASICS does for VCV Fundamental): the module's code unchanged, a thin wrapper naming its parameters, inputs and outputs, a card of your own. Its licence goes in `third_party`. Lights and state kept outside parameters are not hosted.
- **Fonts and images** you add must be redistributable, with their licence beside them.

## 7. Bypass and Randomise

A module can be **bypassed** from the Actions menu (the one with the Q-Links): the rack does not run it, so it costs nothing, and the screen marks it "BYPASSED".
What a bypassed module does to the signals is yours to say, once, in the constructor:

```cpp
through("SIGNAL IN", "SIGNAL OUT");     // this input is copied to this output (every voice); every other output is silent
```

Say it for a module whose job is to change a signal in place (a filter, an amplifier, an effect): bypassed, it passes the signal on. Leave it out for a generator or a
sequencer: bypassed, it is silent. Names must be the engine's jack names; a route to a jack that is not there is refused. The bypass is saved with the patch.

**Randomise** (the same menu) gives the knobs and switches of the patch, or of one module, new places. It moves **every control except push buttons** unless you say otherwise,
by name, in the constructor after the controls are added:

```cpp
tuningControls({"RANGE", "PITCH"});  // an oscillator's pitch and range: moved only if the user ticks "Include tuning"
keepControls({"RUN", "VOLUME"});     // never moved: a run switch, an output's level, a test tone, a port's set-up
keepAllControls();                   // none of them (a module that is all set-up, such as a keyboard)
```

Only oscillators have tuning: a filter's cutoff or an LFO's rate is an ordinary control. A hosted VCV module keeps what its author marked with `randomizeEnabled = false`;
name its tuning with `->tuned({"FREQ"})` on the new `Hosted` (`basics/rack/vco.cpp`).

## 8. Saved data: what a module keeps that is not a knob

A sequence, a sample's name, a table: override two functions and the project and the presets will carry it (the rack's own state, like the cables, by the module's slot):

```cpp
std::string saveData() const override;           // any bytes, at most 64 KB; "" for nothing
void loadData(const std::string &) override;     // "" means a patch that saved nothing: go back to the start
```

- Both run **off the audio thread**. `saveData()` can run while `tick()` does, so keep what it reads in fixed-size members (no vector that `tick()` resizes).
- Version your own format (a first byte) and accept older ones: the data outlives the code (section 2).
- `prepare()` does not clear it. A data format that holds anything personal or large is a reason to say so in the pull request.
- Not saved by the module's `controls`: those are by control order as always.

## 9. What a module can say about itself

The rack asks the module, not the type system, what else it is (`dynamic_cast` fails across libraries, and a pack is one):

| Override | For |
| --- | --- |
| `audioSink()` | a module whose signal reaches the plugin's output (the OUTPUT module and the 131 mixer): returns the `AudioSink` base |
| `midiSink()` | a module that plays from MIDI (keyboards): returns the `MidiSink` base |
| `midiCv()`, `midiExp()`, `strip()`, `cvOut()` | the case's keyboard, its expander, the bottom row, the CV outputs: the core's own modules |

A module that is none of these overrides nothing.

## 10. Where a pack goes

A pack is a **library** the plugin loads, built by the project from your source against the plugin's headers (`PACKS.md`): modules in a pack cost what built-in ones cost,
download from the Modules page, and are refused cleanly if they were built for another version. Contribute by a registry entry (`SUBMITTING.md`); the project's CI builds
the pack. Module code is no longer compiled into the plugin, so a new module reaches users **without a plugin release**.

At most **64 module types** are installed at once (the device finding behind that is in `DEVICE.md`); a pack of many modules is welcome but each type counts.

## What the tools cannot judge

Whether it **sounds** right, whether it behaves like what it models, whether the panel is understandable, and whether the name and art are your own. A reviewer does those; so does a device test (a module that passes every check can still be a bad filter).

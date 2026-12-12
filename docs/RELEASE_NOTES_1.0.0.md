# ModularMPC 1.0.0

The first release out of beta. Needs **MPC OS 3.10.1 or later**; tested on an **MPC Live III**. Save your project before you update.

## New since beta 3
- **Randomise**, in the Actions menu: move the knobs and switches of the whole patch, or of the module you last touched, by as much as you set. Cables and the output level stay as they are, oscillator tuning too unless you include it, and Undo takes a press back.
- **Room for more series.** The Modules page filters on two tabs, Series and Type, that work together and page when they do not fit. The module picker's series chips page from eight series up.
- **Audio inputs hear every voice of a polyphonic cable.** A chord through a filter, amplifier, mixer or effect of the 900 Series or SYS-100M no longer loses all but its first note. Control, pitch and gate inputs still take the first voice.
- **A pack that cannot be used says why**, on the Modules page, and can be downloaded again from there.
- Q-Link numbers find room on light panels, and the Modules page's pictures show each module's knobs, faders and switches.

## Fixed
- **Downloads failed in beta 2 and beta 3**: they asked for the website at an old address. Update to get downloads back.
- The 914 filter bank took far more processor time in silence than with a signal.

## Updating from a beta
- Copy the new folder over the old one; do not delete the old one first. Your presets and projects load as before.
- **Download your downloaded packs again** (BASICS EXTRA, community packs): the ones a beta downloaded do not load in 1.0.0. The Modules page lists them as *Pack not loaded*, with a Download button.

## For module authors
- A module can keep a control out of Randomise, or mark it as tuning. A pack may draw its own fader cap.
- The guide has new sections on polyphony, panels of your own and keeping a pack in your own repository. The checker names inputs that hear only the first voice.

AGPL-3.0-only. Third-party code and the parts that are not under the AGPL are listed in `NOTICE.md`. The source for this build is the repository at the tag `v1.0.0`.

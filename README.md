# ModularMPC

Modular synthesizer plugins for Akai MPC OS standalone devices. Patch real cables on the touchscreen between 43 modules from three series, in one
rack, and download more from the Modules page. It is a community project: anyone can write a module with the [SDK](sdk/README.md).

**Status: 1.0.0** (the combined plugin). Needs MPC OS 3.10.1 or later; tested on an MPC Live III only.
[Download](https://github.com/open-mpc/modularmpc/releases/tag/v1.0.0) · [Website and manual](https://open-mpc.github.io/ModularMPC/) · [Release notes](docs/RELEASE_NOTES_1.0.0.md)

> Not affiliated with or endorsed by Akai, Roland, VCV or the makers of the original hardware ([`NOTICE.md`](NOTICE.md)).

Website sources: [`docs/site/`](docs/site) (`python3 docs/site/build_site.py`). Launch posts (drafts): [`docs/LAUNCH.md`](docs/LAUNCH.md).

Shared by every series: [`core/`](core/README.md).

## The combined plugin
[`modular/`](modular/README.md): **ModularMPC**, one rack for every series' modules, with a filtered module picker.

## Module SDK
[`sdk/`](sdk/README.md): write modules for the rack, check them against the module contract (signals, saved state, cost, cards, licences) and
send them as a pull request. A template pack, a checker, a card preview, a cost and bit-exactness tool, and the rules in [`sdk/docs/CONTRACT.md`](sdk/docs/CONTRACT.md); how packs work and are published ([`sdk/docs/PACKS.md`](sdk/docs/PACKS.md)),
how to make a module cheap ([`sdk/docs/PERFORMANCE.md`](sdk/docs/PERFORMANCE.md)) and what the device taught us ([`sdk/docs/DEVICE.md`](sdk/docs/DEVICE.md)).

## Series

| Folder | Plugin | Modelled on | State |
| --- | --- | --- | --- |
| [`sys-100m/`](sys-100m/README.md) | SYS-100M | the Roland System 100M (circuit by circuit) | 21 module types; tried on an MPC Live III; manual and screenshots in its README |
| [`sys-55/`](sys-55/README.md) | 900 Series (as its own plugin: SYS-55) | the Moog 900 series modules; the System 55 was Moog's full cabinet of them, preconfigured | 16 module types; engine and host tests on the PC, panels rendered; in ModularMPC |
| [`basics/`](basics/README.md) | BASICS | open-source modules (VCV Fundamental code), polyphonic | 6 module types; PC-tested, an earlier build is on an MPC Live III awaiting a verdict |
| [`basics-extra/`](basics-extra) | BASICS (a downloadable pack) | three more of VCV Fundamental's modules: LFO, mixer, noise | 3 module types; PC-tested (audio against the originals); not in the plugin folder: downloaded |

## Plan

- Plan and handoff: [`docs/HANDOFF.md`](docs/HANDOFF.md).
- A device test of how big a combined skin can get: [`tests/widget-scale/`](tests/widget-scale/README.md).
- A test of open-source VCV Rack modules running in SYS-100M's rack: [`tests/rack-shim/`](tests/rack-shim/README.md).
- Done: the shared parts (rack, cables, keyboard bus, presets, skin builder) are a common core; each series keeps its own folder
  and plugin; the combined plugin has every series' modules, with a picker filtered by series and type.
- Done: installing and removing modules on the Modules page (Apply and re-skin), factory presets, the SDK.
- Done: modules as packs (SYS-100M and the 900 Series ship as packs), downloads from the Modules page, a contribution route built by CI from source ([`packs/registry.json`](packs/registry.json)), bypass and a CPU figure per module,
  a guard against bad values, modules that save their own data.
- Next: see the plan in [`docs/HANDOFF.md`](docs/HANDOFF.md).

## Licence

AGPL-3.0-only (see [`LICENSE`](LICENSE)); third-party code, fonts and what is not under the AGPL: [`NOTICE.md`](NOTICE.md).

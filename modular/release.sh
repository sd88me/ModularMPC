#!/bin/sh
# The release zips: the ModularMPC plugin folder, the licence and notices, and the install steps.
#   ./build.sh test && ./release.sh 1.0.0       -> ../dist/ModularMPC-<version>.zip and ...-mpc-sdk.zip (+ SHA256SUMS)
# ModularMPC ships with BASICS built in and SYS-100M and the 900 Series as packs in its Packs folder (the same packs the Modules page can
# download: ../dist/packs/ gets their catalog for the site). The series' own plugins (sys-100m, sys-55, basics) are older builds that have not been rebuilt since
# the shared core changed (tests/stale_check.sh), so they are left out until they are.
set -e
cd "$(dirname "$0")"
VER=${1:?usage: release.sh <version>, for example 1.0.0}
SRC="build/stage/pack/build/OpenMPC - VST - ModularMPC"
[ -d "$SRC" ] || { echo "no build at $SRC: run ./build.sh test first" >&2; exit 1; }
[ -f "$SRC/VST/modularmpc-arm64.so" ] || { echo "no arm64 build in $SRC/VST" >&2; exit 1; }
for p in sys-100m sys-55; do [ -f "$SRC/Packs/$p-arm64.so" ] && [ -f "$SRC/Packs/$p-arm32.so" ] || { echo "no $p pack in $SRC/Packs: run ./build.sh test first" >&2; exit 1; }; done
[ -f "$SRC/skin.set" ] || { echo "no skin.set in $SRC: run ./build.sh test first" >&2; exit 1; }
DIST=../dist
NAME=ModularMPC-$VER
W=$(mktemp -d "${TMPDIR:-/var/tmp}/modularmpc-release.XXXXXX")
trap 'rm -rf "$W"' EXIT
mkdir -p "$W/$NAME/VST2 Plugins" "$DIST"
cp -r "$SRC" "$W/$NAME/VST2 Plugins/"
rm -f "$W/$NAME/VST2 Plugins/"*/modularmpc.log "$W/$NAME/VST2 Plugins/"*/modularmpc-stacks.txt
# what the tests leave in the folder: this computer's libraries, marks, a test catalog address, the checked-skin note (it holds paths and times)
rm -f "$W/$NAME/VST2 Plugins/"*/Packs/*-native.so "$W/$NAME/VST2 Plugins/"*/Packs/*.failed "$W/$NAME/VST2 Plugins/"*/catalog.url "$W/$NAME/VST2 Plugins/"*/skin.checked "$W/$NAME/VST2 Plugins/"*/rackset.txt "$W/$NAME/VST2 Plugins/"*/Packs/catalog.json
# Nothing of the build computer goes out. The test runs load the plugin from this folder, which writes its own path into the presets: put the
# placeholder back, or MPC will not load them on anyone else's device (the plugin fills it in on first load). Rack's asserts hold the source
# path: overwrite it, same length. Then refuse to pack anything that still names this computer.
python3 -I - "$W/$NAME/VST2 Plugins" "$(cd .. && pwd)" "$HOME" <<'PY'
import os, re, sys
top, repo, home = sys.argv[1], sys.argv[2].encode(), sys.argv[3].encode()
left = []
for d, _, files in os.walk(top):
    for f in files:
        p = os.path.join(d, f)
        b = open(p, "rb").read()
        n = b
        if f.endswith(".xpl"):
            n = re.sub(rb'(\n\s*version="[^"]*" file=)"[^"]*"', rb'\1"@LIBRARY@"', n)
            if b'file="@LIBRARY@"' not in n:
                left.append(p + " (no placeholder)")
        elif f.endswith(".so"):
            n = n.replace(repo, b"/usr/src/".ljust(len(repo), b"_"))
        if home + b"/" in n:
            left.append(p)
        if n != b:
            open(p, "wb").write(n)
if left:
    sys.exit("release: build-computer paths left in:\n  " + "\n  ".join(left[:10]))
PY
cp ../LICENSE ../NOTICE.md "$W/$NAME/"
cat > "$W/$NAME/INSTALL.txt" <<T
ModularMPC $VER
A modular synthesizer plugin for Akai MPC OS standalone devices.

NEEDS: MPC OS 3.10.1 or later, with Preferences > Enhancements (Beta) > Enable Enhancements and External Plugin Support turned on.
TESTED ON: MPC Live III. Other models are not tested yet.

INSTALL
1. Save your MPC project before you install or update.
2. Put the folder "OpenMPC - VST - ModularMPC" (inside "VST2 Plugins" in this zip) into the "VST2 Plugins" folder of the MPC's own drive,
   the folder MPC OS 3.10.1 scans for plugins. On a Live III that is /nvme/VST2 Plugins. Keep the folder as it is: its name, plugin.json, VST,
   Plugin Skins, Presets and Store belong together.
   It holds BASICS and the keyboard modules in the plugin, and SYS-100M and the 900 Series as packs in its Packs folder.
   Updating? Copy the new folder over the old one; do not delete the old one first, so your downloaded packs stay.
3. Restart the MPC.
4. On a track, choose ModularMPC as the instrument. The first time it opens with a small synth already patched: hold a pad.

IF YOU ADD OR REMOVE MODULES on the Modules page, press "Apply and re-skin", then remove ModularMPC from the track and add it again.
MORE MODULES: the Modules page offers packs you can download (it asks the project's website once, when you first use the page, and sends
nothing about you). A downloaded pack is checked against a published size and SHA-256 before it is used. Packs are programs that run inside
the MPC, so they are built by the project from reviewed source only.

REMOVE: delete the folder and restart the MPC.

LICENCE: AGPL-3.0-only (LICENSE). Third-party code and what is not under the AGPL: NOTICE.md. Source: https://github.com/open-mpc/modularmpc, at the tag v$VER.
T
(cd "$W" && python3 -m zipfile -c "$NAME.zip" "$NAME")
mv "$W/$NAME.zip" "$DIST/"
# the SDK-format zip the OpenMPC catalog converts: the same files, with the plugin folder as the only thing at the top
mv "$W/$NAME/INSTALL.txt" "$W/$NAME/LICENSE" "$W/$NAME/NOTICE.md" "$W/$NAME/VST2 Plugins/OpenMPC - VST - ModularMPC/"
(cd "$W/$NAME/VST2 Plugins" && python3 -m zipfile -c "$W/$NAME-mpc-sdk.zip" "OpenMPC - VST - ModularMPC")
mv "$W/$NAME-mpc-sdk.zip" "$DIST/"
(cd "$DIST" && sha256sum "$NAME.zip" "$NAME-mpc-sdk.zip" > SHA256SUMS && cat SHA256SUMS && wc -c "$NAME.zip" "$NAME-mpc-sdk.zip")

# the catalog for the site: every pack of this build (the plugin asks for the one of its own build, <abi>-<screen>/catalog.json)
rm -rf "$DIST/packs"
python3 ../core/tools/make_catalog.py "$DIST/packs" build/packs/sys-100m build/packs/sys-55 build/packs/basics-extra

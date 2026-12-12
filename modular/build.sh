#!/bin/sh
# ModularMPC: BASICS built in, SYS-100M and the 900 Series as module packs (native + arm32 + arm64 into build/stage/pack/build/OpenMPC - VST - ModularMPC/).
# ./build.sh test also runs the host test. The panels are the packs' own renders (their ./render.sh), copied.
set -e
cd "$(dirname "$0")"
SDK=${SDK:-$HOME/mpc-plugin-builder-sdk-next}
EXTRA="sys-100m basics sys-55" WRAPS="../basics/rack/*.cpp"
. ../core/tools/stage.sh
# the compiler's version is part of what a pack must match (the ABI stamp): the same one builds the plugin and every pack
[ "$(zig version 2>/dev/null)" = "$(cat ZIG_VERSION)" ] || echo "note: zig is not $(cat ZIG_VERSION): packs built here will not match the plugin of the release" >&2
g++ -std=c++17 -O1 -ffunction-sections -I src $CORE/tools/dump_modules.cpp build/librk.a -Wl,--gc-sections -o build/dump_modules
./build/dump_modules > build/modules.txt
python3 $CORE/tools/stamps.py > /dev/null
PYTHONPATH=$CORE/tools python3 tools/cards.py --check build/modules.txt
mkdir -p build/skin/render
for p in sys-100m basics sys-55; do # their cards and the moving parts; not their bottom rows or interface pages (ModularMPC has its own)
	[ -d ../$p/build/skin/render ] && for f in ../$p/build/skin/render/*; do
		case $(basename $f) in bg_ui_* | bg_strip.png) ;; *) cp -u $f build/skin/render/ ;; esac
	done
done
python3 $CORE/tools/make_skin.py
# "prepare": what core/tools/make_pack.py needs of the plugin, without the SDK (the packs' CI builds)
[ "$1" = "prepare" ] && exit 0
cp src/params.h src/layout.h $S/src/
cp -r skins $S/skins
python3 "$SDK/tools/build.py" $S --define _USE_MATH_DEFINES > build/sdk.log 2>&1 || { grep -m20 -E "error|Error" build/sdk.log; exit 1; }
tail -4 build/sdk.log
OUT="$S/build/OpenMPC - VST - ModularMPC"
rm -rf "$OUT/Store" && cp -r store "$OUT/Store"     # what the plugin puts its skin together from, for another set of modules
# the series that ship with the plugin, as module packs; the skin is then composed with them, as the plugin itself would
rm -rf "$OUT/Packs" "$OUT/skin.set" "$OUT/skin.checked" "$OUT/rackset.txt"
for p in sys-100m sys-55; do
	python3 $CORE/tools/make_pack.py ../$p build/packs/$p --default --native
	cp -r build/packs/$p/folder/. "$OUT/"
done
g++ -std=c++17 -O1 -I "$SDK/framework" -I src -I $CORE/src $CORE/tools/compose_set.cpp -o build/compose_set -ldl
./build/compose_set "$OUT"
# the pack that is only downloaded (not part of the plugin's folder)
python3 $CORE/tools/make_pack.py ../basics-extra build/packs/basics-extra --native
g++ -std=c++17 -O1 -DCM_ALL_SERIES -I "$SDK/framework" -I src -I $CORE/src -I tools $CORE/tools/gen_presets.cpp build/librk.a -ffunction-sections -Wl,--gc-sections -o build/gen_presets -ldl
SO=$(ls $S/build/native/*.so)
rm -rf "$OUT/Presets" && ./build/gen_presets $SO "$OUT/Presets" "$OUT" > build/gen_presets.log || { grep -v xpl build/gen_presets.log; exit 1; }
tail -1 build/gen_presets.log
if [ "$1" = "test" ]; then
	folder() { rm -rf $1 && mkdir -p $1 && cp -r "$OUT/Store" "$OUT/Packs" "$OUT/Plugin Skins" "$OUT/skin.set" $1/ && echo "file:///nowhere/" > $1/catalog.url; } # a copy of the plugin folder (its downloads: none, no network)
	export MPC_PLUGIN_FOLDER="$PWD/build/ptest"; folder build/ptest
	g++ -std=c++17 -O1 -I "$SDK/framework" -I src -I $CORE/src tests/plugin_test.cpp -o build/plugin_test -ldl
	mkdir -p build/dumps
	./build/plugin_test $SO "$OUT/Presets" build/dumps
	unset MPC_PLUGIN_FOLDER
	# a smaller set: its skin put together from the store, then the plugin with it
	I=build/itest; folder $I; rm $I/skin.set
	# the store with the packs in it, for the composer's and the module manager's own tests
	W=build/wholestore; rm -rf $W && cp -r "$OUT/Store" $W && ./build/compose_set "$OUT" --merged $W
	# (by the plugin's own composer, core/src/skin_compose.h, which core/tests/compose_check.sh holds to the Python one)
	sh $CORE/tests/compose_check.sh $W | tail -3
	g++ -std=c++17 -O2 -I $CORE/src $CORE/tests/compose_test.cpp -o build/compose_test
	./build/compose_test $I/Store "$I/Plugin Skins" basics.keys basics.vco basics.vcf sysm100.110 sysm100.140s | tail -1
	g++ -std=c++17 -O1 -I $CORE/src $CORE/tests/manager_test.cpp -o build/manager_test && ./build/manager_test "$PWD/$W" > build/manager_test.log || { grep -v ^PASS build/manager_test.log; exit 1; }
	tail -1 build/manager_test.log
	g++ -std=c++17 -O1 -I "$SDK/framework" -I src -I $CORE/src tests/install_test.cpp -o build/install_test -ldl
	./build/install_test $SO $I build/dumps/installed.txt > build/install_test.log || { grep -v ^PASS build/install_test.log; exit 1; }
	tail -1 build/install_test.log
	# the MODULES page: its filters, queue and apply, on a copy of the folder (apply rewrites its skin and rackset.txt)
	M=build/mtest; folder $M
	g++ -std=c++17 -O1 -I "$SDK/framework" -I src -I $CORE/src tests/modules_page_test.cpp -o build/modules_page_test -ldl
	./build/modules_page_test $SO $PWD/$M > build/modules_page_test.log || { grep -v ^PASS build/modules_page_test.log; exit 1; }
	tail -1 build/modules_page_test.log
	# more series than the page's list holds: its pages
	folder $M && cp -r "$W/." $M/Store/ && python3 $CORE/tests/many_series.py $M/Store/store.json
	./build/modules_page_test $SO $PWD/$M series > build/series_page_test.log || { grep -v ^PASS build/series_page_test.log; exit 1; }
	tail -1 build/series_page_test.log
	# a pack that does not load: listed with why; and filters that match nothing
	folder $M && mkdir -p $M/Packs && head -c 100 $SO > $M/Packs/broken-native.so
	./build/modules_page_test $SO $PWD/$M refused > build/refused_page_test.log || { grep -v ^PASS build/refused_page_test.log; exit 1; }
	tail -1 build/refused_page_test.log
	# undo and redo of cable changes (the ACTIONS menu's buttons)
	folder $M
	g++ -std=c++17 -O1 -I "$SDK/framework" -I src -I $CORE/src tests/undo_test.cpp -o build/undo_test -ldl
	./build/undo_test $SO $PWD/$M > build/undo_test.log || { grep -v ^PASS build/undo_test.log; exit 1; }
	tail -1 build/undo_test.log
	# Randomise: the rule, then the menu's buttons on the plugin
	g++ -std=c++17 -O2 -I $CORE/src $CORE/tests/randomise_test.cpp -o build/randomise_test && ./build/randomise_test > build/randomise_test.log || { grep -v ^PASS build/randomise_test.log; exit 1; }
	folder $M
	g++ -std=c++17 -O1 -I "$SDK/framework" -I src -I $CORE/src tests/randomise_menu_test.cpp -o build/randomise_menu_test -ldl
	./build/randomise_menu_test $SO $PWD/$M > build/randomise_menu_test.log || { grep -v ^PASS build/randomise_menu_test.log; exit 1; }
	tail -1 build/randomise_menu_test.log
	# starred presets
	g++ -std=c++17 -O1 -I $CORE/src $CORE/tests/preset_fav_test.cpp -o build/preset_fav_test && ./build/preset_fav_test > build/preset_fav_test.log || { grep -v ^PASS build/preset_fav_test.log; exit 1; }
	tail -1 build/preset_fav_test.log
	# the factory presets in the list
	g++ -std=c++17 -O1 -I $CORE/src $CORE/tests/preset_factory_test.cpp -o build/preset_factory_test && ./build/preset_factory_test > build/preset_factory_test.log || { grep -v ^PASS build/preset_factory_test.log; exit 1; }
	tail -1 build/preset_factory_test.log
	# the rack's guards: bad values, bypass, the meter
	g++ -std=c++17 -O1 -I $CORE/src/cm $CORE/tests/guard_test.cpp -o build/guard_test && ./build/guard_test > build/guard_test.log || { grep -v ^PASS build/guard_test.log; exit 1; }
	tail -1 build/guard_test.log
	# the signal probe
	folder $M
	g++ -std=c++17 -O1 -I "$SDK/framework" -I src -I $CORE/src tests/probe_test.cpp -o build/probe_test -ldl
	./build/probe_test $SO $PWD/$M > build/probe_test.log || { grep -v ^PASS build/probe_test.log; exit 1; }
	tail -1 build/probe_test.log
	# a new module from a pack, damaged pack files; downloads through the Modules page, and what a pack file may not do
	for t in pack_module_test download_test; do
		sh tests/$t.sh > build/$t.log 2>&1 || { grep -E "FAIL|rror" build/$t.log; exit 1; }
		tail -1 build/$t.log
	done
fi

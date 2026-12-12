// The MODULES page through the plugin: filters and pages, the selected module's detail, the queue and the allowance, and apply writing
// the skin and rackset.txt. Drives the parameters the page's widgets drive and reads the texts its labels show.
//   ./build/modules_page_test <plugin .so> <folder with Store/ and Plugin Skins/> [series|refused]
// With `series` the folder's store has ten series (core/tests/many_series.py): the series list's pages and the two tabs.
#include <dlfcn.h>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "mpc_vst2_abi.h"
#include "layout.h"
#include "params.h"
#include "places.h"

static int fails = 0;
static void check(const char *what, bool ok, const std::string &got = "")
{
	std::printf("%s %-62s %s\n", ok ? "PASS" : "FAIL", what, got.c_str());
	fails += !ok;
}
static void sleepMs(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
static VstIntPtr host(AEffect *, VstInt32 op, VstInt32, VstIntPtr, void *, float) { return op == audioMasterVersion ? 2400 : 0; }
static AEffect *e;
static int idx(const char *id)
{
	for (int i = 0; i < prm::kNum; ++i)
		if (!std::strcmp(prm::kDefs[i].id, id)) return i;
	std::printf("no parameter %s\n", id);
	std::exit(1);
}
static std::string text(const std::string &id)
{
	char b[256] = {};
	e->dispatcher(e, effGetParamDisplay, idx(id.c_str()), 0, b, 0);
	return b;
}
static int num(const char *id) { return int(std::lround(e->getParameter(e, idx(id)) * float(prm::kDefs[idx(id)].count - 1))); }
static void setInt(const char *id, int v) { e->setParameter(e, idx(id), float(v) / float(prm::kDefs[idx(id)].count - 1)); sleepMs(150); }
static void tap(const char *id) { e->setParameter(e, idx(id), 1.f); sleepMs(60); e->setParameter(e, idx(id), 0.f); sleepMs(400); }
static bool has(const std::string &s, const char *x) { return s.find(x) != std::string::npos; }

int main(int argc, char **argv)
{
	if (argc < 3) return 2;
	usePlaces(argv[2]);
	setenv("MPC_PLUGIN_FOLDER", argv[2], 1);
	void *h = dlopen(argv[1], RTLD_NOW);
	if (!h) { std::printf("dlopen: %s\n", dlerror()); return 1; }
	e = reinterpret_cast<AEffect *(*)(audioMasterCallback)>(dlsym(h, "VSTPluginMain"))(host);
	e->dispatcher(e, effOpen, 0, 0, nullptr, 0);
	e->dispatcher(e, effSetSampleRate, 0, 0, nullptr, 48000.f);
	e->dispatcher(e, effMainsChanged, 0, 1, nullptr, 0);
	sleepMs(600);

	if (argc > 3 && !std::strcmp(argv[3], "series")) {
		auto rows = [&] { std::string s; for (int i = 0; i < 9; ++i) s += text("md_fname" + std::to_string(i)) + ","; return s; };
		check("ten series: All and the first eight", rows() == "All series,S1,S2,S3,S4,S5,S6,S7,S8,", rows());
		check("the list says it has pages", num("md_l_fmany") == 1 && text("md_t_fpage") == "1 / 2", text("md_t_fpage"));
		check("no filter, no dot; All is lit", num("md_fdot0") == 0 && num("md_fdot1") == 0 && num("md_fam") == 0);
		tap("md_b_fnext");
		check("Next: the other two, the filter unchanged", rows() == "All series,S9,S10,,,,,,," && text("md_t_fpage") == "2 / 2" && has(text("md_t_allow"), "types") && num("md_fam") == 0, rows());
		check("a later row has its count and colour", text("md_fcnt2") != "" && num("md_fcol2") == 4 && text("md_fcnt3") == "", text("md_fcnt2"));
		const std::string all = text("md_t_page");
		setInt("md_fam", 2); sleepMs(500);
		check("its second row filters by S10", num("md_fam") == 2 && num("md_fdot0") == 1 && text("md_t_page") != all && has(text("md_meta0"), "S10 /"), text("md_meta0"));
		tap("md_b_fprev");
		check("Prev: the first page, no row lit, the filter stays", text("md_t_fpage") == "1 / 2" && num("md_fam") == 9 && has(text("md_meta0"), "S10 /"), std::to_string(num("md_fam")));
		check("row 8 too", (setInt("md_fam", 8), sleepMs(500), has(text("md_meta0"), "S8 /")), text("md_meta0"));
		setInt("md_ftab", 1); sleepMs(300);
		setInt("md_type", 1); sleepMs(500);
		check("both filters work together, each tab with its dot", num("md_fdot0") == 1 && num("md_fdot1") == 1 && has(text("md_meta0") + "S8 /", "S8 /"), text("md_meta0"));
		setInt("md_type", 0); sleepMs(300);
		setInt("md_ftab", 0); sleepMs(300);
		setInt("md_fam", 0); sleepMs(500);
		check("All series again", num("md_fdot0") == 0 && text("md_t_page") == all, text("md_t_page"));
		e->dispatcher(e, effMainsChanged, 0, 0, nullptr, 0);
		e->dispatcher(e, effClose, 0, 0, nullptr, 0);
		dlclose(h);
		std::printf("%s\n", fails ? "FAILED" : "PASSED");
		return fails ? 1 : 0;
	}
	if (argc > 3 && !std::strcmp(argv[3], "refused")) { // the folder holds a cut-off pack library: Packs/broken-native.so
		check("the note says a pack did not load", text("md_t_note") == "1 pack not loaded", text("md_t_note"));
		check("it has the first row", text("md_name0") == "broken" && text("md_meta0") == "Pack not loaded", text("md_name0") + " | " + text("md_meta0"));
		setInt("md_sel", 1); sleepMs(300);
		check("selected: it says why", text("md_t_title") == "broken" && text("md_t_state") == "Not loaded" && has(text("md_t_text0") + " " + text("md_t_text1"), "cut off"), text("md_t_text0") + " " + text("md_t_text1"));
		check("nothing to download, so no action", text("md_t_act_txt") == "", text("md_t_act_txt"));
		tap("md_b_act");
		check("and the button queues nothing", num("md_pending") == 0);
		setInt("md_fam", 2); sleepMs(500);
		check("a series filter hides it", text("md_name0") != "broken", text("md_name0"));
		for (int ty = 1; ty <= 9 && text("md_name0") != ""; ++ty) { setInt("md_type", ty); sleepMs(400); }
		check("filters that match nothing say so", text("md_name0") == "" && text("md_t_title") == "Nothing matches" && text("md_t_act_txt") == "" && text("md_t_state") == "", text("md_t_title"));
		tap("md_b_act");
		check("and there is nothing to act on", num("md_pending") == 0);
		e->dispatcher(e, effMainsChanged, 0, 0, nullptr, 0);
		e->dispatcher(e, effClose, 0, 0, nullptr, 0);
		dlclose(h);
		std::printf("%s\n", fails ? "FAILED" : "PASSED");
		return fails ? 1 : 0;
	}
	check("the page's parameters exist", prm::k_md_sel >= 0 && lay::kMdRows == 7);
	check("the allowance: all 43 types installed", has(text("md_t_allow"), "43 of 64 types"), text("md_t_allow"));
	check("the bar follows", num("md_bar") == 43);
	check("rows use the common abbreviations; a long one is cut at 31", text("md_name0") == "110 - VCO, VCF and VCA" && text("md_t_title") == "110 - VCO, VCF and VCA" && text("md_name1") == "112 - Dual VCO" && text("md_name6") == "140 - Dual envelope...", text("md_name0"));
	check("its meta line: series, type, width", text("md_meta0") == "SYS-100M / Oscillators / 3 u", text("md_meta0"));
	check("the first module is selected and described", num("md_sel") == 1 && has(text("md_t_title"), "110 - VCO") && has(text("md_t_text1"), "complete voice"), text("md_t_title"));
	setInt("md_list", 1); sleepMs(500);
	check("the full list of controls opens, sentence case with acronyms kept", text("md_l0") == "PW" && text("md_l1") == "Wave" && text("md_l16") != "" && text("md_l17") == "", text("md_l0") + " | " + text("md_l1"));
	setInt("md_list", 2); sleepMs(500);
	check("inputs", text("md_l0") == "Ext PW mod" && text("md_l_page") == "", text("md_l0"));
	setInt("md_list", 0); sleepMs(500);
	check("closed: the lines empty", text("md_l0") == "", text("md_l0"));
	check("its action is Remove", text("md_t_act_txt") == "Remove", text("md_t_act_txt"));
	check("the series list: All, then each series with a count", text("md_fname0") == "All series" && text("md_fname1") == "SYS-100M" && text("md_fcnt1") == "21" && text("md_fname2") == "BASICS" && text("md_fname3") == "900 Series", text("md_fname1") + " " + text("md_fcnt1"));
	check("the type counts", text("md_tcnt0") == "43" && text("md_tcnt2") == "9", text("md_tcnt2"));

	// filters: family, then type
	setInt("md_fam", 2);
	check("series BASICS: its first module", has(text("md_name0"), "KEYS - Poly MIDI to CV"), text("md_name0"));
	check("and a page of six", text("md_t_page") == "1 / 1" && text("md_name5") != "" && text("md_name6") == "", text("md_t_page"));
	setInt("md_fam", 0);
	setInt("md_type", 2);
	check("type Filters: nine modules, two pages", text("md_t_page") == "1 / 2", text("md_t_page"));
	setInt("md_type", 0);
	check("pages: 43 modules, 7 a page: 7 pages", text("md_t_page") == "1 / 7", text("md_t_page"));
	tap("md_b_next");
	check("next page", text("md_t_page") == "2 / 7", text("md_t_page"));
	tap("md_b_prev");
	check("previous page", text("md_t_page") == "1 / 7");

	// the queue: remove one, install none (all are in), then the count and apply
	setInt("md_sel", 2);
	check("tapping a row selects it", has(text("md_t_title"), "112 - Dual VCO"), text("md_t_title"));
	tap("md_b_act");
	check("Remove queues it: the row shows it, one change waiting", num("md_state1") == 3 && has(text("md_t_note"), "1 change"), text("md_t_note"));
	check("the allowance counts it", has(text("md_t_allow"), "42 of 64") && num("md_pending") == 1, text("md_t_allow"));
	check("the action becomes Keep", text("md_t_act_txt") == "Keep");
	tap("md_b_act");
	check("Keep cancels", num("md_state1") == 1 && num("md_pending") == 0);
	tap("md_b_act");
	setInt("md_show", 4);
	check("Show: Queued lists just that", has(text("md_name0"), "112 - Dual VCO") && text("md_name1") == "", text("md_name0"));
	setInt("md_show", 0);
	tap("md_b_clear");
	check("Clear empties the queue", num("md_pending") == 0 && num("md_state1") == 1);
	tap("md_b_act");
	tap("md_b_apply");
	sleepMs(300);
	check("Apply: the page says to re-add", has(text("md_t_note"), "Re-add"), text("md_t_note"));
	check("and 42 are installed", has(text("md_t_allow"), "42 of 64"), text("md_t_allow"));
	setInt("md_show", 2);
	check("Show: Available lists the removed one", has(text("md_name0"), "112 - Dual VCO") && text("md_t_act_txt") == "Install", text("md_name0"));
	e->dispatcher(e, effMainsChanged, 0, 0, nullptr, 0);
	e->dispatcher(e, effClose, 0, 0, nullptr, 0);
	dlclose(h);
	std::printf("%s\n", fails ? "FAILED" : "PASSED");
	return fails ? 1 : 0;
}

// Randomise, as the ACTIONS menu's buttons do it: the patch or one module, the amount, tuning left alone, undo and redo.
//   ./build/randomise_menu_test <plugin .so> <plugin folder>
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
static void check(const char *what, bool ok) { std::printf("%s %s\n", ok ? "PASS" : "FAIL", what); fails += !ok; }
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
static int slotParam(int s, int c) { return prm::k_s00_module + s * prm::kSlotStride + 1 + c; }
static std::string chunk()
{
	void *p = nullptr;
	const VstIntPtr n = e->dispatcher(e, effGetChunk, 0, 0, &p, 0);
	const std::string s(static_cast<const char *>(p), size_t(n));
	const size_t at = s.find("modmpc1;");
	return at == std::string::npos ? "?" : s.substr(at);
}
static int typeIndex(const char *n) { for (int t = 0; t < lay::kTypes; ++t) if (!std::strcmp(lay::kType[t].name, n)) return t; return -1; }
static float val(const char *id) { return e->getParameter(e, idx(id)); }
static void tapButton(const char *id) { e->setParameter(e, idx(id), 1.f); sleepMs(30); e->setParameter(e, idx(id), 0.f); sleepMs(600); }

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
	sleepMs(500);
	// three modules to look at: KEYS (all its controls are kept), VCO (FREQ is tuning, FM and PW CV are kept), ADSR (PUSH is a button)
	const int types[3] = {typeIndex("KEYS"), typeIndex("VCO"), typeIndex("ADSR")};
	const char *places[3] = {"s00_module", "s01_module", "s02_module"};
	for (int s = 0; s < 3; ++s)
		e->setParameter(e, idx(places[s]), float(types[s] + 1) / float(prm::kDefs[idx(places[s])].count - 1));
	sleepMs(800);
	using Values = std::vector<std::vector<float>>; // [slot][control]
	auto values = [&] {
		Values v(3);
		for (int s = 0; s < 3; ++s)
			for (int c = 0; c < lay::kType[types[s]].numControls; ++c) v[size_t(s)].push_back(e->getParameter(e, slotParam(s, c)));
		return v;
	};
	auto control = [&](int s, const char *name) {
		const lay::Type &t = lay::kType[types[s]];
		for (int c = 0; c < t.numControls; ++c) if (!std::strcmp(t.controls[c].name, name)) return c;
		std::printf("no control %s\n", name);
		std::exit(1);
	};
	auto same = [&](const Values &a, const Values &b, int s, const char *name) { const int c = control(s, name); return a[size_t(s)][size_t(c)] == b[size_t(s)][size_t(c)]; };
	auto changed = [](const Values &a, const Values &b, int s) { int n = 0; for (size_t c = 0; c < a[size_t(s)].size(); ++c) n += a[size_t(s)][c] != b[size_t(s)][c]; return n; };
	auto amount = [&](float a) { e->setParameter(e, idx("rnd_amt"), a); sleepMs(50); };

	e->setParameter(e, idx("act_open"), 1.f);
	sleepMs(200);
	const Values v0 = values();
	const std::string c0 = chunk();
	const float level = val("out_level");
	check("the amount starts at 25 %", std::fabs(val("rnd_amt") - 0.25f) < 0.001f);
	amount(0.f);
	tapButton("rnd_b_patch");
	check("0 %: nothing moves, nothing to undo", values() == v0 && val("act_undo_ok") == 0.f);

	amount(1.f);
	tapButton("rnd_b_patch");
	const Values v1 = values();
	check("patch: the oscillator and the envelope move", changed(v0, v1, 1) >= 1 && changed(v0, v1, 2) >= 4);
	check("patch: the keyboard stays as it was", changed(v0, v1, 0) == 0);
	check("patch: the kept controls too", same(v0, v1, 1, "FM") && same(v0, v1, 1, "PW CV") && same(v0, v1, 2, "PUSH"));
	check("patch: tuning stays", same(v0, v1, 1, "FREQ"));
	check("patch: the output level stays", val("out_level") == level);
	check("the menu stays open, Undo is there", val("act_open") > 0.5f && val("act_undo_ok") == 1.f);
	const std::string c1 = chunk();
	tapButton("act_b_undo");
	check("Undo: every control back", values() == v0 && chunk() == c0);
	check("and the menu still open", val("act_open") > 0.5f && val("act_redo_ok") == 1.f);
	tapButton("act_b_redo");
	check("Redo: the same places again", values() == v1 && chunk() == c1);
	tapButton("act_b_undo");

	e->setParameter(e, idx("rnd_tune"), 1.f);
	sleepMs(100);
	bool tuned = false;
	for (int i = 0; i < 3 && !tuned; ++i) { tapButton("rnd_b_patch"); tuned = !same(v0, values(), 1, "FREQ"); }
	check("with Include tuning, FREQ moves", tuned);
	for (int i = 0; i < 3 && val("act_undo_ok") == 1.f; ++i) tapButton("act_b_undo");
	check("and undone", values() == v0);
	e->setParameter(e, idx("rnd_tune"), 0.f);

	amount(0.1f);
	tapButton("rnd_b_patch");
	const Values v2 = values();
	bool near = true;
	for (int c = 0; c < 4; ++c) near = near && std::fabs(v2[2][size_t(c)] - v0[2][size_t(c)]) <= 0.1001f; // ADSR's sliders
	check("10 %: the sliders stay close", near && v2 != v0);
	tapButton("act_b_undo");

	// the module with the Q-Links: the column asked for takes them
	amount(1.f);
	e->setParameter(e, idx("focus_req"), float(2 * lay::kBanks + 1) / float(prm::kDefs[idx("focus_req")].count - 1)); // column 3: the ADSR
	sleepMs(300);
	tapButton("rnd_b_module");
	const Values v3 = values();
	check("module: only the one with the Q-Links moves", changed(v0, v3, 2) >= 4 && changed(v0, v3, 0) == 0 && changed(v0, v3, 1) == 0);
	bool linked = true;
	for (int i = 0; i < 4; ++i) linked = linked && std::fabs(val(("q0" + std::to_string(i + 1)).c_str()) - v3[2][size_t(i)]) < 0.001f;
	check("and its Q-Links follow", linked);
	tapButton("act_b_undo");
	check("Undo: back", values() == v0);

	e->dispatcher(e, effMainsChanged, 0, 0, nullptr, 0);
	e->dispatcher(e, effClose, 0, 0, nullptr, 0);
	dlclose(h);
	std::printf("%s\n", fails ? "FAILED" : "PASSED");
	return fails ? 1 : 0;
}

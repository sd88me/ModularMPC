// The rack plugin shared by every module family. A family (a "pack") is a folder with src/pack.h (its identity and first patch),
// src/cm/all.h (its modules), tools/pack.py and tools/cards.py (its panels); its plugin's one source includes pack.h and this.
//
// The rack is a row of 24 slots, each as wide as its module (half a unit to four units); a slot's real parameters are
// s<nn>_module and s<nn>_c01... The RACK tab shows 8 half-unit columns from the slot `scroll` on, above the fixed bottom row
// (output and keyboard bus: engine slot 24). The skin's controls and jacks are bound to "view" parameters (v<k>_*) that the
// plugin keeps in step with what is on screen. Cables live in the extra state. Patching: a full-page XYPad under the controls is
// the touch pad (drag a plug, or tap two jacks; hold a plug at a side to scroll), as proven in Patch Lab (sys-100m/spike/).
// Q-Links: q01..q16 follow the module section last tapped; numbered badges (pucks placed from here) show which is which.
#pragma once
#include "mpc_plugin.h"
#include "mpc_resources.h"

#ifndef PACK_PITCH_C4
#define PACK_PITCH_C4 0   // a pack that carries several families sets 1 in its pack.h: its keyboard modules start with 0 V at C4
#endif
#include "cm/all.h"
#include "cm/cvout.h"
#include "cm/rack.h"
#include "cv_port.h"
#include "layout.h"
#include "params.h"
#include "randomise.h"
#include "preset_ui.h"
#include "pack_modules.h"
#include "modules_ui.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <dirent.h>
#include <execinfo.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// ---- a freeze diagnostic: every thread's stack, written when the audio has stopped (see RackPlugin::dumpStacks) ----------------------------
namespace stackdump {
inline int fd = -1;
inline void handler(int)
{
	if (fd < 0) return;
	void *frames[40];
	const int n = ::backtrace(frames, 40);
	char head[48];
	const int len = std::snprintf(head, sizeof head, "--- thread %ld\n", long(::syscall(SYS_gettid)));
	if (len > 0) { const ssize_t r = ::write(fd, head, size_t(len)); (void)r; }
	::backtrace_symbols_fd(frames, n, fd);
}
} // namespace stackdump

namespace {

constexpr int NJ = lay::kJacks, NS = lay::kSlots, NV = lay::kCols, NC = lay::kControls;
constexpr int kColCovered = -1, kColEnd = -2, kColMissing = -3, kColGap = -4; // a column without a card of its own
constexpr int kStripSlot = NS, kAll = NS + 1; // the bottom row sits in the engine's rack after the 24 slots
constexpr float kEdge = 30.f;                 // a plug held this close to a side scrolls the rack
constexpr int kEdgeMs = 600;
constexpr float kDragStart = 12.f;
constexpr float kSwipeStart = 60.f, kSwipeStep = 150.f; // a drag along bare panel turns the rack: a module, then one more per step

constexpr int kPaceHz = 2000, kPaceBurst = 32, kHeldMs = 66;

thread_local int t_pushing = -1;
long long nowMs()
{
	using namespace std::chrono;
	return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

int slotModuleParam(int s) { return prm::k_s00_module + s * prm::kSlotStride; }
int slotControlParam(int s, int c) { return slotModuleParam(s) + 1 + c; }
int viewModuleParam(int k) { return prm::k_v0_module + k * prm::kViewStride; }
int viewControlParam(int k, int c) { return viewModuleParam(k) + 1 + c; }
int viewJackParam(int k, int j) { return viewModuleParam(k) + prm::kViewJackOffset + j; }

struct Cable { int a, b, colour, num = 0; }; // global jacks: slot * NJ + jack; num: the number on both ends (0: none yet)
float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

// per module type: jack directions and control steps / defaults, from the engine
struct TypeInfo {
	std::string name;
	std::vector<bool> isOut;
	std::vector<std::string> jackNames;
	std::vector<int> steps;
	std::vector<double> defaults;
};
const std::vector<TypeInfo> &typeInfo() // (made again after an install: lay::kGeneration)
{
	static std::vector<TypeInfo> &t = *new std::vector<TypeInfo>(); // never destroyed (see cm/all.h)
	static int gen = -1;
	if (gen == lay::kGeneration) return t;
	gen = lay::kGeneration;
	t = [] {
		std::vector<TypeInfo> v;
		for (int p = 0; p <= lay::kTypes; ++p) { // the places, then (index kStrip) the bottom row
			TypeInfo ti;
			ti.name = lay::kType[p].name;
			if (auto m = cm::makeById(lay::kType[p].id)) {
				for (auto &j : m->jacks) {
					ti.isOut.push_back(j.isOutput);
					ti.jackNames.push_back(j.name);
				}
				for (auto &c : m->controls) {
					ti.steps.push_back(c.steps);
					double def = c.value;
#if PACK_PITCH_C4
					if (std::strcmp(c.name, "REFERENCE") == 0) def = 1;   // the combined rack: every keyboard puts 0 V at C4 (the Rack and Eurorack habit)
#endif
					ti.defaults.push_back(def);
				}
			}
			v.push_back(ti);
		}
		return v;
	}();
	return t;
}

// The set of modules this copy of the plugin carries: rackset.txt in its folder (one id a line, in the skin's order; written with
// the skin when modules are installed or removed), else skin.set (the default set, skin::refresh). With neither, every built-in module.
inline void loadRackset(const std::string &folder)
{
	std::vector<std::string> ids;
	if (!skin::readIds(folder + "/rackset.txt", ids) && !skin::readIds(folder + "/skin.set", ids)) {
		if (lay::kInstalled != lay::kCatalogSize) lay::installAll();
		return;
	}
	std::vector<const char *> p;
	for (const std::string &s : ids) p.push_back(s.c_str());
	lay::install(p.data(), int(p.size()));
}

// The packs and the catalog of layouts are shared by every instance in the process.
inline std::mutex &packsMutex()
{
	static std::mutex &m = *new std::mutex();
	return m;
}
inline void loadAllPacks(const std::string &folder) // packsMutex held; again after a download, for what is new
{
	cm::loadPacks(folder, [](const std::string &id) -> std::unique_ptr<cm::Module> {
		for (const cm::Entry &e : cm::registry())
			if (id == e.id) return e.make();
		return nullptr;
	});
	cm::loadPackLayouts(folder);
}

class RackPlugin : public mpc::Plugin {
public:
	RackPlugin() : mpc::Plugin(makeInfo())
	{
		{
			std::lock_guard<std::mutex> l(packsMutex());
			loadAllPacks(mpc::detail::computePluginFolder());
			if (skin::refresh(mpc::detail::computePluginFolder())) cm::packs().log.push_back("skin rewritten to match the installed modules");
			loadRackset(mpc::detail::computePluginFolder());
		}
		for (int i = 0; i < prm::kNum; ++i) {
			const prm::Def &d = prm::kDefs[i];
			mpc::Param p;
			switch (d.kind) {
			case prm::kInt: p = mpc::intParam(d.id, d.id, 0, d.count - 1, 0); break;
			case prm::kChoice: p = mpc::choiceParam(d.id, d.id, choices(i), 0); break;
			case prm::kBool: p = mpc::boolParam(d.id, d.id, i == prm::k_qnums); break; // (the Q-Link numbers start on)
			case prm::kFrame: p = mpc::intParam(d.id, d.id, 0, d.count - 1, 0); break;
			default: p = mpc::floatParam(d.id, d.id, 0.f, 1.f, 0.f, "", 3); break;
			}
			if (i == prm::k_out_level) p = mpc::floatParam(d.id, "Output Level", 0.f, 1.f, 0.9f, "", 3);
			if (prm::k_rnd_amt >= 0 && i == prm::k_rnd_amt) p = mpc::floatParam(d.id, "Randomise Amount", 0.f, 1.f, 0.25f, "", 3);
			if (i >= prm::k_q01 && i < prm::k_q01 + lay::kQ)
				p = mpc::floatParam(d.id, ("Q-Link " + std::to_string(i - prm::k_q01 + 1)).c_str(), 0.f, 1.f, 0.f, "", 3);
			const bool slotControl = i > prm::k_s00_module && i < prm::k_v0_module && (i - prm::k_s00_module) % prm::kSlotStride != 0;
			p.automatable = slotControl || i == prm::k_out_level;
			addParam(p);
		}
		pushed_.assign(size_t(prm::kNum), -1.f);
		want_.assign(size_t(prm::kNum), 0.f);
		dirty_ = std::vector<std::atomic<uint8_t>>(size_t(prm::kNum));
		rack_.resize(kAll);
		types_.assign(kAll, 0);
		slotId_.assign(NS, {});
		pendingIds_.assign(NS, {});
		missingHalves_.assign(NS, 2);
		pendingHalves_.assign(NS, 2);
		slotData_.assign(NS, {});
		pendingData_.assign(NS, {});
		logPath_ = mpc::detail::computePluginFolder() + std::string("/") + pack::kLog;
		log_ = std::fopen(logPath_.c_str(), "w");
		t0_ = nowMs();
		for (const std::string &line : cm::packs().log) logf("%s", line.c_str());
		defaultPatch();
		initPresets();
		worker_ = std::thread(&RackPlugin::workerMain, this);
	}

	~RackPlugin() override
	{
		quit_.store(true);
		if (worker_.joinable())
			worker_.join();
		if (log_)
			std::fclose(log_);
	}

	// ---- host side --------------------------------------------------------------------------------------------------------
	void parameterChanged(int index, float) override
	{
		if (t_pushing == index || index < 0 || index >= prm::kNum)
			return;
		if (index == prm::k_status) { // nothing writes it but a state being loaded (it is the first parameter in one):
			if (std::fabs(values_[size_t(index)]->load() - pushed_[size_t(index)]) > 1e-6f) // (not a host echoing our own)
				loadingSince_.store(nowMs()); // hold off until the whole state is in (loadExtraState, its last part)
			return;
		}
		if (index == prm::k_prev || index == prm::k_next) { // counted here: a tap can be over before the worker looks
			if (getBool(index)) (index == prm::k_prev ? prevTaps_ : nextTaps_).fetch_add(1);
			return;
		}
		if (index >= prm::k_pr_prev && index < prm::k_pr_prev + kTaps) { // the preset buttons and keys: counted, like the arrows
			if (getBool(index)) taps_[index - prm::k_pr_prev].fetch_add(1);
			return;
		}
		if (prm::k_md_b_prev >= 0 && index >= prm::k_md_b_prev && index < prm::k_md_b_prev + cm::ModulesUi::kButtons) { // the MODULES page's buttons: counted
			if (getBool(index)) mdTaps_[index - prm::k_md_b_prev].fetch_add(1);
			return;
		}
		if (prm::k_act_b_undo >= 0 && (index == prm::k_act_b_undo || index == prm::k_act_b_redo)) { // the ACTIONS menu's Undo and Redo: counted
			if (getBool(index)) (index == prm::k_act_b_undo ? undoTaps_ : redoTaps_).fetch_add(1);
			return;
		}
		if (prm::k_rnd_b_patch >= 0 && (index == prm::k_rnd_b_patch || index == prm::k_rnd_b_module)) { // Randomise: counted
			if (getBool(index)) (index == prm::k_rnd_b_patch ? rndPatchTaps_ : rndModuleTaps_).fetch_add(1);
			return;
		}
		if (index == prm::k_clear) { // counted too: the button lets go the moment it is touched
			if (getBool(index)) clearTaps_.fetch_add(1);
			return;
		}
		if (prm::k_md_b_fprev >= 0 && (index == prm::k_md_b_fprev || index == prm::k_md_b_fnext)) { // the series list's arrows: counted
			if (getBool(index)) mdFamTaps_.fetch_add(index == prm::k_md_b_fnext ? 1 : -1);
			return;
		}
		if (prm::k_md_b_more >= 0 && index == prm::k_md_b_more) { // the full list's "More": counted, like the page's other buttons
			if (getBool(index)) mdMore_.fetch_add(1);
			return;
		}
		if (prm::k_clear_mods >= 0 && index == prm::k_clear_mods) { // like Clear: counted, the button lets go at once
			if (getBool(index)) clearModsTaps_.fetch_add(1);
			return;
		}
		if (index == prm::k_tcx || index == prm::k_tcy) {
			touchSeq_.fetch_add(1);
			return;
		}
		if (isListTap(index)) tapAt_[size_t(index - prm::k_pr_sel)].store(nowMs()); // (for the log: how long until the worker acts on it)
		dirty_[size_t(index)].store(1);
		anyDirty_.store(true);
	}
	bool isListTap(int i) const { return i == prm::k_pr_sel || (prm::k_md_sel >= 0 && (i == prm::k_md_sel || i == prm::k_md_show || i == prm::k_md_fam || i == prm::k_md_type)); }

	bool formatValue(int index, float plain, std::string &out) override
	{
		if (prm::k_rnd_amt >= 0 && index == prm::k_rnd_amt) { out = std::to_string(int(std::lround(plain * 100))) + " %"; return true; }
		if (index >= prm::k_q01 && index < prm::k_q01 + lay::kQ) {
			const int t = qType_[index - prm::k_q01].load(), c = qCtl_[index - prm::k_q01].load();
			if (t <= 0 || c < 0) { out = "-"; return true; }
			const lay::Ctl &ctl = lay::kType[t - 1].controls[c];
			const int steps = typeInfo()[size_t(t - 1)].steps[size_t(c)];
			if (steps > 1) {
				std::string all = ctl.steps;
				int v = int(engineValue(steps, plain));
				size_t at = 0;
				while (v-- > 0 && at != std::string::npos) { at = all.find('|', at); if (at != std::string::npos) ++at; }
				out = at == std::string::npos ? "?" : all.substr(at, all.find('|', at) - at);
			} else {
				char b[16];
				std::snprintf(b, sizeof b, "%.1f", double(plain) * 10);
				out = b;
			}
			return true;
		}
		if (index == prm::k_kb_name || index == prm::k_pr_info || (index >= prm::k_pr_row0 && index < prm::k_pr_row0 + cm::PresetUi::kRows)) {
			out = presets_.text(index == prm::k_kb_name ? cm::PresetUi::kName : index == prm::k_pr_info ? cm::PresetUi::kInfo : index - prm::k_pr_row0);
			return true;
		}
		if (prm::k_md_sel >= 0 && formatModules(index, out)) return true;
		if (prm::k_probe_open >= 0 && formatProbe(index, out)) return true;
		if (index == prm::k_status) {
			std::lock_guard<std::mutex> l(statusMu_);
			out = status_;
			return true;
		}
		return false;
	}

	void saveExtraState(std::vector<uint8_t> &out) override
	{
		std::lock_guard<std::mutex> l(patchMu_);
		std::string s = std::string(pack::kState) + "f" + std::to_string(focusSlot_) + "," + std::to_string(focusBank_) + ";";
		s += "i1;"; // modules by id (their parameter is only a place in this plugin's menu)
		for (int sl = 0; sl < NS; ++sl) {
			const std::string &id = havePending_ && haveIds_ ? pendingIds_[size_t(sl)] : slotId_[size_t(sl)];
			const int w = havePending_ && haveIds_ ? pendingHalves_[size_t(sl)] : halves(sl);
			if (!id.empty()) s += "m" + std::to_string(sl) + "=" + id + ":" + std::to_string(w) + ";";
		}
		for (const Cable &c : havePending_ ? pending_ : cables_)
			s += std::to_string(c.a) + "," + std::to_string(c.b) + "," + std::to_string(c.colour) + ";";
		// bypassed slots and the modules' own data (a build without these skips the records)
		for (int sl = 0; sl < NS; ++sl) {
			const bool off = havePending_ ? (pendingBypass_ >> sl & 1) : (bypass_ >> sl & 1);
			if (off) s += "b" + std::to_string(sl) + ";";
			std::string data = havePending_ ? pendingData_[size_t(sl)] : slotData_[size_t(sl)];
			if (!havePending_)
				if (cm::Module *m = rack_.get(sl)) data = m->saveData();
			if (!data.empty() && data.size() <= kMaxData) s += "d" + std::to_string(sl) + "=" + toHex(data) + ";";
		}
		out.assign(s.begin(), s.end());
	}

	void loadExtraState(const uint8_t *data, size_t size) override
	{
		std::string s(reinterpret_cast<const char *>(data), size);
		if (s.compare(0, std::strlen(pack::kState), pack::kState) != 0)
			return;
		std::vector<Cable> v;
		std::vector<std::string> ids(NS);
		std::vector<int> widths(NS, 2);
		std::vector<std::string> data_(NS);
		uint32_t off = 0;
		bool byId = false;
		size_t at = std::strlen(pack::kState);
		while (at < s.size()) {
			const size_t end = s.find(';', at);
			if (end == std::string::npos) break;
			Cable c{};
			int fs = 0, fb = 0, sl = 0, w = 0;
			char id[64] = {};
			if (s.compare(at, 3, "i1;") == 0) {
				byId = true;
			} else if (s[at] == 'b') {
				if (std::sscanf(s.c_str() + at, "b%d;", &sl) == 1 && sl >= 0 && sl < NS) off |= 1u << sl;
			} else if (s[at] == 'd') {
				const size_t eq = s.find('=', at);
				if (std::sscanf(s.c_str() + at, "d%d=", &sl) == 1 && sl >= 0 && sl < NS && eq < end && end - eq - 1 <= 2 * kMaxData)
					data_[size_t(sl)] = fromHex(s.substr(eq + 1, end - eq - 1));
			} else if (std::sscanf(s.c_str() + at, "m%d=%63[^:;]:%d;", &sl, id, &w) == 3) {
				if (sl >= 0 && sl < NS) { ids[size_t(sl)] = id; widths[size_t(sl)] = w; }
			} else if (std::sscanf(s.c_str() + at, "f%d,%d", &fs, &fb) == 2) {
				if (fs >= -1 && fs < NS && fb >= 0 && fb < lay::kBanks) { loadFocus_.store(fs); loadBank_.store(fb); }
			} else if (std::sscanf(s.c_str() + at, "%d,%d,%d", &c.a, &c.b, &c.colour) == 3 && c.a >= 0 && c.a < kAll * NJ && c.b >= 0 &&
			    c.b < kAll * NJ && c.colour >= 0 && c.colour < lay::kColours)
				v.push_back(c);
			at = end + 1;
		}
		{
			std::lock_guard<std::mutex> l(patchMu_);
			pending_ = v; // put in once every slot has its module (a module change pulls the slot's cables)
			pendingIds_ = ids;
			pendingHalves_ = widths;
			pendingBypass_ = off;
			pendingData_ = data_;
			haveIds_ = byId;
			havePending_ = true;
		}
		// the slots are rebuilt as a whole (resync); what the screen and the Q-Links held is rebuilt from them, never applied
		for (int i = prm::k_s00_module; i < prm::k_v0_module; ++i) dirty_[size_t(i)].store(0);
		for (int i = prm::k_v0_module; i < prm::k_v0_module + NV * prm::kViewStride; ++i) dirty_[size_t(i)].store(0);
		for (int i = 0; i < lay::kQ; ++i) dirty_[size_t(prm::k_q01 + i)].store(0);
		for (int i : {int(prm::k_ui_open), int(prm::k_focus_req), int(prm::k_clear), int(prm::k_pk_view), int(prm::k_pk_pick), int(prm::k_act_bypass)})
			if (i >= 0) dirty_[size_t(i)].store(0);
		for (int i = prm::k_kb_open; i < prm::k_kb_k00 + cm::PresetUi::kKeys; ++i) dirty_[size_t(i)].store(0);
		for (int i = 0; i < kTaps; ++i) taps_[i].store(0);
		closeKeyboard_.store(true);
		std::fill(pushed_.begin(), pushed_.end(), -1.f);
		resync_.store(true);
		anyDirty_.store(true);
		loadingSince_.store(0);
	}

	void prepare(double sampleRate, int) override
	{
		std::lock_guard<std::mutex> l(rackMu_);
		sr_ = sampleRate;
		rack_.prepare(sampleRate);
	}

	// The signal probe (a picked jack's voltage): while one is picked, run in 16-sample steps and note the jack's voltage after each.
	void runBlock(float *l, float *r, int n)
	{
		const int j = probe_.load(std::memory_order_relaxed);
		if (j < 0) { rack_.process(l, r, n); return; }
		if (probeReset_.exchange(false, std::memory_order_relaxed)) { probeMin_ = 1e9f; probeMax_ = -1e9f; }
		const cm::Module *m = rack_.get(j / NJ);
		const int idx = j % NJ;
		for (int at = 0; at < n; at += 16) {
			const int k = std::min(16, n - at);
			rack_.process(l + at, r + at, k);
			if (m && idx < int(m->jacks.size())) {
				const cm::Jack &jk = m->jacks[size_t(idx)];
				const float v = float(jk.isOutput ? jk.out : jk.readVoice(0));
				probeLast_.store(v, std::memory_order_relaxed);
				if (v < probeMin_.load(std::memory_order_relaxed)) probeMin_.store(v, std::memory_order_relaxed);
				if (v > probeMax_.load(std::memory_order_relaxed)) probeMax_.store(v, std::memory_order_relaxed);
			}
		}
	}

	void process(mpc::ProcessContext &ctx) override
	{
		const auto t0 = std::chrono::steady_clock::now();
		processBlock(ctx);
		busyNs_.fetch_add(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count(), std::memory_order_relaxed);
		frames_.fetch_add(ctx.numFrames, std::memory_order_relaxed);
	}
	void processBlock(mpc::ProcessContext &ctx)
	{
		float *l = ctx.outputs[0], *r = ctx.numOutputs > 1 ? ctx.outputs[1] : ctx.outputs[0];
		std::unique_lock<std::mutex> lock(rackMu_, std::try_to_lock);
		if (!lock.owns_lock()) { // the patch is being changed: a moment of silence
			std::memset(l, 0, sizeof(float) * size_t(ctx.numFrames));
			if (r != l) std::memset(r, 0, sizeof(float) * size_t(ctx.numFrames));
			return;
		}
		int at = 0;
		for (int e = 0; e <= ctx.numMidiEvents; ++e) {
			const int until = e < ctx.numMidiEvents ? std::clamp(ctx.midi[e].sampleOffset, at, ctx.numFrames) : ctx.numFrames;
			if (until > at)
				runBlock(l + at, r + at, until - at);
			at = until;
			if (e < ctx.numMidiEvents)
				midi(ctx.midi[e]);
		}
		blocks_.fetch_add(1, std::memory_order_relaxed);
		for (int s = 0; s < NS; ++s) { // the panel lamps, for the worker
			const cm::Module *m = rack_.get(s);
			lamps_[s].store(m ? m->lamps() : 0u, std::memory_order_relaxed);
		}
		// (names changed: the worker thread asks the host to read them again, never this one: a host callback from the audio thread can wait
		// on the host's message thread, which may be waiting on the audio thread)
	}

private:
	static constexpr size_t kMaxData = 65536;
	static std::string toHex(const std::string &d)
	{
		static const char *h = "0123456789abcdef";
		std::string o;
		o.reserve(d.size() * 2);
		for (const char c : d) { o += h[uint8_t(c) >> 4]; o += h[uint8_t(c) & 15]; }
		return o;
	}
	static std::string fromHex(const std::string &t) // "" if it is not hex
	{
		auto v = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; };
		std::string o;
		for (size_t i = 0; i + 1 < t.size(); i += 2) {
			const int a = v(t[i]), b = v(t[i + 1]);
			if (a < 0 || b < 0) return {};
			o += char(a << 4 | b);
		}
		return o;
	}
	static mpc::PluginInfo makeInfo()
	{
		mpc::PluginInfo info;
		info.name = pack::kName;
		info.vendor = pack::kVendor;
		info.uniqueId = MPC_FOURCC(pack::kUid[0], pack::kUid[1], pack::kUid[2], pack::kUid[3]);
		info.version = 1;
		info.isInstrument = true;
		info.numInputs = 0;
		info.numOutputs = 2;
		return info;
	}
	static std::vector<std::string> choices(int i)
	{
		const std::string id = prm::kDefs[i].id;
		if (id == "patching") return {"Both", "Drag", "Tap"};
		if (id == "cables") return {"Tails", "Full"};
		if (id == "scroll") { std::vector<std::string> v; for (int c = 0; c < NS; ++c) v.push_back("Slot " + std::to_string(c + 1)); return v; }
		if (id == "drag_col") return {"Off", "Red", "Yellow", "Blue", "Green"};
		if (id == "quality") return {"Eco", "HQ"};
		if (id == "cable_col") return {"In turn", "Random", "By function"};
		std::vector<std::string> v = {"Empty"};
		for (int p = 0; p < lay::kTypes; ++p) v.push_back(lay::kType[p].name[0] ? std::string(lay::kType[p].name) : "-" + std::to_string(p + 1));
		v.push_back("Missing");                      // a module the patch holds that is not installed
		if (id[0] == 'v') {
			if (lay::kWholeWide) v.push_back("Gap");   // a column left free before a wide card
			v.push_back("Covered");                    // a view position under a wider card
		}
		return v;
	}

	void midi(const mpc::MidiEvent &e)
	{
		const int st = e.data[0] & 0xF0;
		for (cm::MidiSink *k : rack_.midiSinks()) {
			if (st == 0x90) k->noteOn(e.data[1], e.data[2]);
			else if (st == 0x80) k->noteOff(e.data[1]);
			else if (st == 0xE0) k->pitchBend(((e.data[2] << 7 | e.data[1]) - 8192) / 8192.0);
			else if (st == 0xB0 && e.data[1] == 1) k->modWheel(e.data[2] / 127.0);
			else if (st == 0xB0 && (e.data[1] == 123 || e.data[1] == 120)) k->allOff();
		}
	}

	// ---- logging, status, telling the host ----------------------------------------------------------------------------------
	void logf(const char *fmt, ...)
	{
		if (!log_) return;
		char buf[512];
		va_list ap;
		va_start(ap, fmt);
		std::vsnprintf(buf, sizeof buf, fmt, ap);
		va_end(ap);
		std::fprintf(log_, "%8lld %s\n", nowMs() - t0_, buf);
		if (++logLines_ > 100000) { std::fclose(log_); log_ = nullptr; }
	}
	void setStatus(const std::string &s)
	{
		std::lock_guard<std::mutex> l(statusMu_);
		if (s != status_) { status_ = s; statusDirty_ = true; }
	}
	// The worker thread's notifications to the host are spread out: a burst of a thousand (a preset loading) deadlocked MPC itself
	// (device, 2026-12-07: its main thread waiting on a future, an audio thread on a mutex, nothing of ours in any stack).
	void pace()
	{
		if (std::this_thread::get_id() != workerId_) return;
		for (;;) {
			const long long t = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
			paceTokens_ = std::min(float(kPaceBurst), paceTokens_ + float(t - paceAt_) * float(kPaceHz) / 1e6f);
			paceAt_ = t;
			if (paceTokens_ >= 1.f) { paceTokens_ -= 1.f; return; }
			std::this_thread::sleep_for(std::chrono::microseconds(200));
		}
	}
	void pushValue(int i, float plain)
	{
		const float n = param(i).toNormalised(plain);
		if (pushed_[size_t(i)] == n) return;
		pushed_[size_t(i)] = n;
		values_[size_t(i)]->store(n, std::memory_order_relaxed);
		pace();
		t_pushing = i;
		notifyHostParameterChanged(i);
		t_pushing = -1;
		++pushes_;
	}
	void setQuiet(int i, float plain) // before the host is attached (the constructor)
	{
		values_[size_t(i)]->store(param(i).toNormalised(plain), std::memory_order_relaxed);
	}

	// ---- the patch ----------------------------------------------------------------------------------------------------------
	int typeOf(int slot) const { return types_[size_t(slot)]; } // 0 = empty, else index + 1
	bool missing(int slot) const { return slot != kStripSlot && typeOf(slot) == lay::kMissing; } // (the bottom row has the same number)
	const lay::Type *card(int slot) const { const int t = typeOf(slot); return t && !missing(slot) ? &lay::kType[t - 1] : nullptr; }
	const TypeInfo *info(int slot) const { const int t = typeOf(slot); return t && !missing(slot) ? &typeInfo()[size_t(t - 1)] : nullptr; }
	static int placeOf(const std::string &id) // 0: not installed
	{
		for (int p = 0; p < lay::kTypes; ++p)
			if (!id.empty() && id == lay::kType[p].id) return p + 1;
		return 0;
	}
	bool jackExists(int g) const { const TypeInfo *ti = info(g / NJ); return ti && g % NJ < int(ti->isOut.size()); }
	bool isOutput(int g) const { return jackExists(g) && info(g / NJ)->isOut[size_t(g % NJ)]; }
	int halves(int slot) const
	{
		if (missing(slot)) return missingHalves_[size_t(slot)];
		const lay::Type *c = card(slot);
		return c ? c->halves : 2; // an empty slot: one unit
	}
	bool wide(int slot) const { return lay::kWholeWide && !missing(slot) && halves(slot) >= 6; }
	int halfFrom(int slot) const // columns from the screen's left edge to the slot, gaps before wide cards included
	{
		int x = 0;
		if (slot < first_) {
			for (int s = slot; s < first_; ++s) x -= halves(s);
			return x;
		}
		for (int s = first_;; ++s) {
			if (s < NS && wide(s) && x % 2) ++x;
			if (s >= slot) return x;
			x += halves(s);
		}
	}
	float slotX(int slot) const { return float(halfFrom(slot)) * lay::kColW; } // on screen: may be off either side
	bool onScreen(int slot) const { const float x = slotX(slot); return x < lay::kPageW && x + float(halves(slot)) * lay::kColW > 0.f; }
	float jx(int g) const
	{
		const int s = g / NJ;
		return (s == kStripSlot ? 0.f : slotX(s)) + card(s)->jacks[g % NJ].x;
	}
	float jy(int g) const { return (g / NJ == kStripSlot ? lay::kStripY : 0.f) + card(g / NJ)->jacks[g % NJ].y; }
	bool shown(int g) const { return jackExists(g) && jx(g) >= 0.f && jx(g) <= lay::kPageW; }
	std::string jackName(int g) const
	{
		if (!jackExists(g)) return "-";
		const std::string where = shown(g) ? "" : jx(g) < 0.f ? " (to the left)" : " (to the right)";
		return (g / NJ == kStripSlot ? std::string("ROW") : info(g / NJ)->name) + " " + info(g / NJ)->jackNames[size_t(g % NJ)] + where;
	}

	// which slot starts in each column (or kCol...: under a wider card, past the rack's end, a missing module's, a gap)
	void layColumns()
	{
		int k = 0;
		for (int s = first_; s < NS && k < NV; ++s) {
			if (wide(s) && k % 2) colSlot_[k++] = kColGap;
			if (k >= NV) break;
			colSlot_[k++] = s;
			for (int w = halves(s) - 1; w > 0 && k < NV; --w) colSlot_[k++] = missing(s) ? kColMissing : kColCovered;
		}
		while (k < NV) { colSlot_[k++] = kColEnd; if (k < NV) colSlot_[k++] = kColCovered; }
	}
	int columnOf(int slot) const { for (int k = 0; k < NV; ++k) if (colSlot_[k] == slot) return k; return -1; }
	int lastUsed() const { for (int s = NS - 1; s >= 0; --s) if (typeOf(s)) return s; return -1; }

	void rebuildRack()
	{
		std::vector<cm::Cable> v;
		{
			std::lock_guard<std::mutex> l(patchMu_);
			for (const Cable &c : cables_)
				if (jackExists(c.a) && jackExists(c.b))
					v.push_back({{c.a / NJ, c.a % NJ}, {c.b / NJ, c.b % NJ}});
		}
		std::lock_guard<std::mutex> l(rackMu_);
		rack_.setCables(v);
	}

	// engine control from a 0..1 parameter value
	static double engineValue(int steps, float v) { return steps > 1 ? std::round(double(v) * (steps - 1)) : double(v); }
	static float paramValue(int steps, double e) { return steps > 1 ? float(e / (steps - 1)) : float(e); }

	bool isButton(int s, int c) const { const lay::Type *t = info(s) ? card(s) : nullptr; return t && t->controls[c].kind == lay::kButton; }
	void applyControl(int s, int c, float v)
	{
		const TypeInfo *ti = info(s);
		if (!ti || c >= int(ti->steps.size())) return;
		cm::Module *m = rack_.get(s); // (a held button's strip gives any value above 0 while the finger is on it)
		if (m) m->controls[size_t(c)].value = isButton(s, c) ? (v > 0.001f ? 1.0 : 0.0) : engineValue(ti->steps[size_t(c)], v); // a double: read by the audio thread as it is
	}

	// put a module type (0 = empty) into slot s; fromUser: give it its default settings (else keep the slot's parameter values)
	void setSlotModule(int s, int type, bool fromUser, const std::string &absent = {}, int absentHalves = 2)
	{
		if (type == lay::kMissing && absent.empty()) type = missing(s) ? lay::kMissing : 0;     // (only a loaded patch brings one)
		else if (type > 0 && type <= lay::kTypes && !lay::kType[type - 1].id[0]) type = 0;       // an empty place
		else if (type < 0 || type > lay::kMissing) type = 0;
		const bool same = type == typeOf(s) && (absent.empty() || absent == slotId_[size_t(s)]);
		if (same) {
			pushValue(slotModuleParam(s), float(type));
			return;
		}
		std::unique_ptr<cm::Module> m;
		if (type > 0 && type != lay::kMissing) {
			m = cm::makeById(lay::kType[type - 1].id);
			m->prepare(rack_.rate());
			m->seed(0x9E3779B9u + uint32_t(s) * 7919u); // (modules with noise: not the same in two slots)
		}
		{
			std::lock_guard<std::mutex> l(patchMu_);
			int removed = 0;
			for (size_t i = cables_.size(); i-- > 0;)
				if (cables_[i].a / NJ == s || cables_[i].b / NJ == s) { cables_.erase(cables_.begin() + long(i)); ++removed; }
			if (removed) { logf("slot %d: %d cables pulled", s, removed); forgetHistory(); }
			sel_ = -1;
			far_.clear();
		}
		std::unique_ptr<cm::Module> old;
		{
			std::lock_guard<std::mutex> l(rackMu_);
			types_[size_t(s)] = type;
			old = rack_.setModule(s, std::move(m));
		}
		old.reset();
		{
			std::lock_guard<std::mutex> l(patchMu_);
			slotId_[size_t(s)] = type == lay::kMissing ? absent : type ? std::string(lay::kType[type - 1].id) : std::string();
			bypass_ &= ~(1u << s);
			slotData_[size_t(s)].clear();
			faultReset_ &= ~(1ull << s);
			missingHalves_[size_t(s)] = std::clamp(absentHalves, 1, NV);
		}
		pushValue(slotModuleParam(s), float(type));
		if (info(s)) {
			const TypeInfo &ti = typeInfo()[size_t(type - 1)];
			for (int c = 0; c < int(ti.steps.size()); ++c) {
				if (fromUser) pushValue(slotControlParam(s, c), paramValue(ti.steps[size_t(c)], ti.defaults[size_t(c)]));
				applyControl(s, c, get(slotControlParam(s, c)));
			}
		}
		logf("slot %d: %s%s", s + 1, type == lay::kMissing ? "missing " : "", type ? slotId_[size_t(s)].c_str() : "empty");
		if (bulk_) return;   // (a load: the rack, the focus and the screen are done once, after the last slot)
		rebuildRack();
		if (fromUser && type) setFocus(s, 0);
		else if (s == focusSlot_) setFocus(s, 0);
		syncAll();
	}

	void numberCables() // patchMu_ held (or before the worker starts): each cable without a number takes the lowest free one
	{
		for (Cable &c : cables_) {
			if (c.num) continue;
			for (int n = 1; !c.num; ++n) {
				bool taken = false;
				for (const Cable &o : cables_) taken = taken || o.num == n;
				if (!taken) c.num = n;
			}
		}
	}
	void tidyMono() // patchMu_ held: the bottom row's MONO jack is no longer on the panel; its cable moves to L while R is free
	{
		const int base = kStripSlot * NJ, l = base + cm::OutputModule::kInL, r = base + cm::OutputModule::kInR, m = base + cm::OutputModule::kInMono;
		for (const Cable &c : cables_)
			if (c.a == r || c.b == r) return;
		for (Cable &c : cables_) {
			if (c.a == m) c.a = l;
			if (c.b == m) c.b = l;
		}
	}
	void defaultPatch() // the pack's first patch (pack.h)
	{
		const pack::Patch p = pack::firstPatch();
		auto place = [&](int s, const char *name) {
			int t = 0;
			for (size_t i = 0; i < typeInfo().size(); ++i)
				if (typeInfo()[i].name == name) t = int(i) + 1;
			if (!t) { // not installed: a Missing card that keeps the module's id (if this plugin has it at all)
				for (int c = 0; s != kStripSlot && c < lay::kCatalogSize; ++c)
					if (!std::strcmp(lay::kCatalog[c].name, name)) {
						setQuiet(slotModuleParam(s), float(lay::kMissing));
						types_[size_t(s)] = lay::kMissing;
						slotId_[size_t(s)] = lay::kCatalog[c].id;
						missingHalves_[size_t(s)] = lay::kCatalog[c].halves;
					}
				return;
			}
			auto m = cm::makeById(lay::kType[t - 1].id);
			m->prepare(rack_.rate());
			const TypeInfo &ti = typeInfo()[size_t(t - 1)];
			if (s != kStripSlot) {
				setQuiet(slotModuleParam(s), float(t));
				for (int c = 0; c < int(ti.steps.size()); ++c)
					setQuiet(slotControlParam(s, c), paramValue(ti.steps[size_t(c)], ti.defaults[size_t(c)]));
			}
			types_[size_t(s)] = t;
			if (s != kStripSlot) slotId_[size_t(s)] = lay::kType[t - 1].id;
			rack_.setModule(s, std::move(m));
		};
		for (size_t s = 0; s < p.rack.size(); ++s)
			place(int(s), p.rack[s]);
		place(kStripSlot, "STRIP");
		for (const pack::Set &x : p.set) {
			cm::Module *m = rack_.get(x.slot);
			if (!m) continue;
			const int c = m->control(x.control);
			setQuiet(slotControlParam(x.slot, c), paramValue(m->controls[size_t(c)].steps, x.value));
		}
		for (int s = 0; s < int(p.rack.size()); ++s)
			for (int c = 0; info(s) && c < int(info(s)->steps.size()); ++c)
				applyControl(s, c, get(slotControlParam(s, c)));
		applyControl(kStripSlot, 0, get(prm::k_out_level));
		auto jack = [&](int s, const char *name) {
			const int slot = s < 0 ? kStripSlot : s;
			return rack_.get(slot) ? slot * NJ + rack_.get(slot)->jack(name) : -1;
		};
		cables_.clear();
		forgetHistory();
		int colour = 0;
		for (const pack::Wire &w : p.cables)
			if (jack(w.a, w.ja) >= 0 && jack(w.b, w.jb) >= 0)
				cables_.push_back({jack(w.a, w.ja), jack(w.b, w.jb), colour++ % lay::kColours});
		tidyMono();
		numberCables();
		nextColour_ = colour % lay::kColours;
		focusSlot_ = p.focusSlot;
		focusBank_ = p.focusBank;
		layColumns();
		rebuildRack();
	}

	// ---- what is on screen ------------------------------------------------------------------------------------------------
	void syncView(int k)
	{
		const int s = colSlot_[k];
		if (s == kColCovered || s == kColGap) { // under a wider card, or left free: no controls
			if (prm::k_v0_byp >= 0) pushValue(prm::k_v0_byp + k, 0.f);
			pushValue(viewModuleParam(k), float(s == kColGap ? lay::kGap : lay::kCovered));
			return;
		}
		const bool absent = s == kColMissing || (s >= 0 && missing(s));
		pushValue(viewModuleParam(k), float(absent ? lay::kMissing : s < 0 ? 0 : typeOf(s)));
		if (prm::k_v0_byp >= 0) pushValue(prm::k_v0_byp + k, s >= 0 && !absent && (bypass_ >> s & 1) ? 1.f : 0.f);
		for (int c = 0; c < NC; ++c)
			pushValue(viewControlParam(k, c), s < 0 || absent ? 0.f : get(slotControlParam(s, c)));
	}
	void syncAll() // the columns, the rack bar, the badges, and (soon) jacks and cables
	{
		layColumns();
		for (int i = 0; i < lay::kColours * lay::kChunks; ++i) pushValue(prm::k_pv00 + i, 0.f);
		for (int k = 0; k < NV; ++k) syncView(k);
		for (int s = 0; s < NS; ++s) pushValue(prm::k_w00 + s, float(typeOf(s) * 2 + (onScreen(s) ? 1 : 0)));
		updateBadges();
		framesDirty_ = chainsDirty_ = heldDirty_ = true;
	}
	void scrollTo(int s)
	{
		first_ = std::clamp(s, 0, NS - 1);
		pushValue(prm::k_scroll, float(first_));
		syncAll();
		logf("scroll to slot %d", first_ + 1);
	}
	void step(int by)
	{
		if (by > 0 && first_ > lastUsed()) return; // nothing further along but empty case
		scrollTo(first_ + by);
	}

	// ---- Q-Links ------------------------------------------------------------------------------------------------------------
	const lay::Bank *bank() const
	{
		if (focusSlot_ < 0 || !info(focusSlot_)) return nullptr;
		const lay::Type &t = *card(focusSlot_);
		return focusBank_ < t.numBanks ? &t.banks[focusBank_] : nullptr;
	}
	void setFocus(int s, int b)
	{
		focusSlot_ = s;
		focusBank_ = b;
		const lay::Bank *bk = bank();
		for (int i = 0; i < lay::kQ; ++i) {
			const bool used = bk && i < bk->n && bk->ctl[i] >= 0;
			const int t = used ? typeOf(s) : 0, c = used ? bk->ctl[i] : -1;
			qType_[i].store(t);
			qCtl_[i].store(c);
			const std::string name = used ? std::string(lay::kType[t - 1].controls[c].name) : "Q-Link " + std::to_string(i + 1);
			const_cast<mpc::Param &>(param(prm::k_q01 + i)).name = name; // (15 characters at most: no reallocation)
			pushed_[size_t(prm::k_q01 + i)] = -1.f;
			pushValue(prm::k_q01 + i, used ? get(slotControlParam(s, c)) : 0.f);
		}
		namesDirty_.store(true);
		if (bk) logf("q-links: slot %d %s", s + 1, bk->title);
		updateBadges();
	}
	void place(int puck, float px, float py)
	{
		float vx, vy;
		toValue(px, py, vx, vy);
		pushValue(puck, vx);
		pushValue(puck + 1, vy);
	}
	void updateBadges()
	{
		const lay::Bank *bk = bank();
		const float x = bk ? slotX(focusSlot_) : 0.f;
		const bool here = bk && x + bk->x1 > 20.f && x + bk->x0 < lay::kPageW - 20.f;
		for (int i = 0; i < lay::kQ; ++i) {
			bool on = getBool(prm::k_qnums) && here && i < bk->n && bk->ctl[i] >= 0;
			if (on) {
				const lay::Pt &p = card(focusSlot_)->controls[bk->ctl[i]].badge;
				on = x + p.x > 4.f && x + p.x < lay::kPageW - 4.f;
				if (on) place(prm::k_bg00x + 2 * i, x + p.x, p.y);
			}
			pushValue(prm::k_bv00 + i, on ? 1.f : 0.f);
		}
		if (here) {
			const float x0 = clampf(x + bk->x0 + 14.f, 14.f, lay::kPageW - 14.f), x1 = clampf(x + bk->x1 - 14.f, 14.f, lay::kPageW - 14.f);
			const float y0 = 62.f, y1 = lay::kCardH - 14.f;
			for (int n = 0; n < 4; ++n) place(prm::k_cn0x + 2 * n, n & 1 ? x1 : x0, n & 2 ? y1 : y0);
		}
		pushValue(prm::k_cnv, here ? 1.f : 0.f);
	}
	// a slot's control moved: its parameter, the engine, the screen and the Q-Link on it (but not the one it came from)
	void setControl(int s, int c, float v, int from)
	{
		const TypeInfo *ti = info(s);
		if (!ti || c >= int(ti->steps.size())) return;
		const int steps = ti->steps[size_t(c)];
		const bool held = isButton(s, c);
		const float snapped = held ? (v > 0.001f ? 1.f : 0.f) : steps > 1 ? paramValue(steps, engineValue(steps, v)) : v;
		applyControl(s, c, v);
		const int k = columnOf(s);
		if (from != slotControlParam(s, c)) pushValue(slotControlParam(s, c), snapped); // also tells the host (automation)
		if (k >= 0) {
			const int vp = viewControlParam(k, c);
			if (vp != from) pushValue(vp, snapped);
			else if (snapped != v && !held) { pushed_[size_t(vp)] = -1.f; pushValue(vp, snapped); } // stepped: snap to its detent
		}
		const lay::Bank *bk = s == focusSlot_ ? bank() : nullptr;
		for (int i = 0; bk && i < bk->n; ++i)
			if (bk->ctl[i] == c && prm::k_q01 + i != from) pushValue(prm::k_q01 + i, snapped); // (a Q-Link keeps its own travel)
	}

	// ---- gestures (as Patch Lab) -------------------------------------------------------------------------------------------
	struct Gesture {
		bool active = false, lifted = false, pickedUp = false;
		float x = 0, y = 0, downX = 0, downY = 0;
		long long downMs = 0, edgeSince = 0;
		int startJack = -1, fixedJack = -1, colour = 0, hover = -1, moves = 0, num = 0;
		bool swiping = false;
		float swipeX = 0;
	};
	int nearestJack(float px, float py, float r) const
	{
		int best = -1;
		float bd = r * r;
		for (int s = 0; s < kAll; ++s) {
			const TypeInfo *ti = info(s);
			if (!ti || (s != kStripSlot && !onScreen(s))) continue;
			for (int j = 0; j < int(ti->isOut.size()); ++j) {
				const int g = s * NJ + j;
				if (!shown(g)) continue;
				const float dx = jx(g) - px, dy = jy(g) - py, d = dx * dx + dy * dy;
				if (d < bd) { bd = d; best = g; }
			}
		}
		return best;
	}
	static void toPixel(float x, float y, float &px, float &py) { px = x * lay::kPageW; py = (1.f - y) * lay::kPageH; }
	static void toValue(float px, float py, float &x, float &y)
	{
		x = std::clamp(px / lay::kPageW, 0.f, 1.f);
		y = 1.f - std::clamp(py / lay::kPageH, 0.f, 1.f);
	}
	// What a cable carries, from the name of a jack: 0 audio, 1 CV, 2 gate or trigger, 3 pitch and keyboard. (A name is all a module gives.)
	static int jackFunction(const std::string &name)
	{
		std::vector<std::string> t;
		for (size_t i = 0; i < name.size();) {
			const size_t e = name.find(' ', i);
			t.push_back(name.substr(i, e == std::string::npos ? std::string::npos : e - i));
			if (e == std::string::npos) break;
			i = e + 1;
		}
		auto has = [&](std::initializer_list<const char *> w) {
			for (const std::string &x : t)
				for (const char *k : w)
					if (x == k || (x.size() > 3 && x.compare(0, 4, "ENV-") == 0 && std::string(k) == "ENV-")) return true;
			return false;
		};
		if (has({"GATE", "TRIG", "TRIGGER", "CLOCK", "START", "STOP", "SHIFT", "RUN", "RETRIG", "RESET", "SWITCH-ON"}) || name == "END PULSE OUT") return 2;
		if (has({"V/OCT", "PITCH", "KYBD", "VELOCITY", "BEND"}) || name == "CV") return 3;
		if (has({"CV", "MOD", "ENV", "ENV-", "LFO", "CONTROL", "STEP", "S&H", "LAG", "RATE", "TEMPO"})) return 1;
		return 0;
	}
	int colourByFunction(int j) const // (colours: 0 red, 1 yellow, 2 blue, 3 green, as the held cable's names go)
	{
		static const int byFunction[4] = {2, 3, 0, 1}; // audio blue, CV green, gate red, pitch yellow
		return jackExists(j) ? byFunction[jackFunction(info(j / NJ)->jackNames[size_t(j % NJ)])] : nextColour_;
	}
	int colourMode() const { return prm::k_cable_col >= 0 ? getInt(prm::k_cable_col) : 0; }
	// The colour the next cable will have if it starts at jack j (-1: none yet): the setting's choice.
	int previewColour(int j) const
	{
		const int mode = colourMode();
		if (mode == 2 && j >= 0) return colourByFunction(j);
		if (mode == 1) return randNext_;
		return nextColour_;
	}
	int pickColour(int j)
	{
		const int c = previewColour(j);
		if (colourMode() == 1) {
			colourSeed_ = colourSeed_ * 1664525u + 1013904223u;
			randNext_ = int((colourSeed_ >> 16) % uint32_t(lay::kColours));
		} else if (colourMode() == 0) {
			nextColour_ = (nextColour_ + 1) % lay::kColours;
		}
		return c;
	}
	bool allowed(int a, int b) const { return a != b && !(isOutput(a) && isOutput(b)); } // output to output is refused

	void begin(float px, float py)
	{
		g_ = Gesture{};
		g_.active = true;
		g_.x = g_.downX = px;
		g_.y = g_.downY = py;
		g_.downMs = nowMs();
		g_.startJack = nearestJack(px, py, lay::kHitR);
	}
	void lift()
	{
		const int j = g_.startJack;
		std::lock_guard<std::mutex> l(patchMu_);
		int last = -1;
		for (int c = int(cables_.size()) - 1; c >= 0; --c)
			if (cables_[size_t(c)].a == j || cables_[size_t(c)].b == j) { last = c; break; }
		if (last >= 0) {
			const Cable c = cables_[size_t(last)];
			remember();
			cables_.erase(cables_.begin() + last);
			g_.fixedJack = c.a == j ? c.b : c.a;
			g_.colour = c.colour;
			g_.num = c.num; // (a cable moved keeps its number)
			g_.pickedUp = true;
			cablesDirty_.store(true);
		} else {
			g_.fixedJack = j;
			g_.colour = pickColour(j);
		}
		g_.lifted = true;
		sel_ = -1;
		far_.clear();
	}
	void dragTo(float px, float py)
	{
		float qx = px, qy = py;
		g_.hover = nearestJack(qx, qy, lay::kHitR * 1.3f);
		if (g_.hover >= 0 && g_.lifted && !allowed(g_.fixedJack, g_.hover)) g_.hover = -1;
		if (g_.hover >= 0) { qx = jx(g_.hover); qy = jy(g_.hover); }
		if (g_.lifted) {
			float vx, vy;
			toValue(qx, qy, vx, vy);
			pushValue(prm::k_drag_x, vx);
			pushValue(prm::k_drag_y, vy);
			pushValue(prm::k_drag_col, float(g_.colour + 1));
			plugX_ = qx;
			plugY_ = qy;
			framesDirty_ = heldDirty_ = true;
		}
		edgeTick();
	}
	void edgeTick() // a plug held at a side: the rack scrolls, a module at a time
	{
		if (!g_.active || !(g_.lifted || sel_ >= 0)) return;
		const bool atEdge = g_.hover < 0 && g_.y < lay::kCardH && (g_.x < kEdge || g_.x > lay::kPageW - kEdge);
		if (!atEdge) { g_.edgeSince = 0; return; }
		const long long now = nowMs();
		if (!g_.edgeSince) g_.edgeSince = now;
		else if (now - g_.edgeSince >= kEdgeMs) {
			g_.edgeSince = now;
			step(g_.x < kEdge ? -1 : 1);
		}
	}
	void move(float px, float py)
	{
		g_.x = px;
		g_.y = py;
		++g_.moves;
		const float dx = px - g_.downX, dy = py - g_.downY;
		if (!g_.lifted && getInt(prm::k_patching) != 2 && g_.startJack >= 0 && dx * dx + dy * dy > kDragStart * kDragStart) lift();
		if (g_.lifted || sel_ >= 0) dragTo(px, py);
		else if (g_.startJack < 0 && g_.downY < lay::kCardH) swipe(dx, dy);
	}
	void swipe(float dx, float dy) // a drag along bare panel: the rack follows the finger, a module at a time
	{
		const bool first = !g_.swiping;
		if (first ? std::fabs(dx) < kSwipeStart || std::fabs(dx) < 1.5f * std::fabs(dy) : std::fabs(g_.x - g_.swipeX) < kSwipeStep) return;
		const int by = (first ? dx : g_.x - g_.swipeX) < 0.f ? 1 : -1; // (dragged left: further along the rack)
		g_.swiping = true;
		g_.swipeX = g_.x;
		step(by);
	}
	// ---- undo and redo (the ACTIONS menu): the cables as they were before each change, and the controls a Randomise moved; 50 deep, not saved ----
	struct Moved { int slot, ctl; float value; std::string id; }; // a control, where it was, and the module it was on
	struct Hist { std::vector<Cable> cables; int nextColour; std::vector<Moved> controls; };
	static bool sameCables(std::vector<Cable> a, std::vector<Cable> b)
	{
		auto key = [](const Cable &x, const Cable &y) { return x.a != y.a ? x.a < y.a : x.b < y.b; };
		std::sort(a.begin(), a.end(), key);
		std::sort(b.begin(), b.end(), key);
		if (a.size() != b.size()) return false;
		for (size_t i = 0; i < a.size(); ++i)
			if (a[i].a != b[i].a || a[i].b != b[i].b || a[i].colour != b[i].colour || a[i].num != b[i].num) return false;
		return true;
	}
	void remember() // patchMu_ held: before a change to the cables
	{
		undo_.push_back({cables_, nextColour_, {}});
		if (undo_.size() > 50) undo_.erase(undo_.begin());
		redo_.clear();
	}
	void forgetHistory() { undo_.clear(); redo_.clear(); } // patchMu_ held: the rack changed under the cables
	bool stepHistory(bool undo) // true: it put controls back (a Randomise), not cables
	{
		std::vector<Moved> put;
		{
		std::lock_guard<std::mutex> l(patchMu_);
		auto &from = undo ? undo_ : redo_;
		auto &to = undo ? redo_ : undo_;
		if (from.empty()) return false;
		put = from.back().controls;
		std::vector<Moved> now = put;
		for (Moved &m : now) m.value = get(slotControlParam(m.slot, m.ctl));
		to.push_back({cables_, nextColour_, now});
		cables_ = from.back().cables;
		nextColour_ = from.back().nextColour;
		from.pop_back();
		sel_ = -1;
		far_.clear();
		cablesDirty_.store(true);
		logf("%s", undo ? "undo" : "redo");
		}
		for (const Moved &m : put)
			if (slotId_[size_t(m.slot)] == m.id) setControl(m.slot, m.ctl, m.value, -1);
		return !put.empty();
	}
	// New places for the controls of the whole patch, or of one slot (randomise.h says how far). Left alone: push buttons, what a module marks (cm::Control::random),
	// tuning unless it is included, and the bottom row's LEVEL. One step of the history.
	void randomise(int only)
	{
		const double amount = get(prm::k_rnd_amt);
		const bool tuning = getBool(prm::k_rnd_tune);
		std::vector<Moved> moved;
		for (int s = 0; s < NS; ++s) {
			const TypeInfo *ti = only < 0 || s == only ? info(s) : nullptr;
			const cm::Module *m = ti ? rack_.get(s) : nullptr;
			if (!m) continue;
			for (int c = 0; c < int(ti->steps.size()) && c < int(m->controls.size()); ++c) {
				const cm::Control::Random mark = m->controls[size_t(c)].random;
				if (isButton(s, c) || mark == cm::Control::kKeep || (mark == cm::Control::kTuning && !tuning)) continue;
				const float now = get(slotControlParam(s, c)), next = float(cm::randomised(now, amount, ti->steps[size_t(c)], rng_));
				if (next == now) continue;
				moved.push_back({s, c, now, slotId_[size_t(s)]});
				setControl(s, c, next, -1);
			}
		}
		logf("randomise %s: %d controls, %d %%", only < 0 ? "patch" : "module", int(moved.size()), int(std::lround(amount * 100)));
		if (moved.empty()) return;
		std::lock_guard<std::mutex> l(patchMu_);
		remember();
		undo_.back().controls = std::move(moved);
	}
	void connect(int a, int b, int colour, int num = 0, bool record = true) // patchMu_ held
	{
		if (record) remember();
		cables_.push_back({a, b, colour, num});
		numberCables();
		cablesDirty_.store(true);
		logf("cable %s -> %s", jackName(a).c_str(), jackName(b).c_str());
	}
	void tap(int j)
	{
		std::lock_guard<std::mutex> l(patchMu_);
		far_.clear();
		if (j < 0) { sel_ = -1; return; }
		if (sel_ < 0) {
			sel_ = j;
			for (const Cable &c : cables_)
				if (c.a == j || c.b == j) far_.push_back(c.a == j ? c.b : c.a);
			return;
		}
		if (sel_ == j) { sel_ = -1; return; }
		if (allowed(sel_, j)) {
			connect(sel_, j, pickColour(isOutput(sel_) ? sel_ : j));
		}
		sel_ = -1;
	}
	void release()
	{
		if (g_.lifted) {
			std::lock_guard<std::mutex> l(patchMu_);
			if (g_.hover >= 0) connect(g_.fixedJack, g_.hover, g_.colour, g_.num, !g_.pickedUp); // (a cable moved: the lift already remembered)
			if (g_.pickedUp && !undo_.empty() && sameCables(undo_.back().cables, cables_)) undo_.pop_back(); // put back where it was: no change
			pushValue(prm::k_drag_col, 0.f);
		} else {
			const float dx = g_.x - g_.downX, dy = g_.y - g_.downY;
			const bool still = !g_.swiping && dx * dx + dy * dy <= kDragStart * kDragStart;
			if (still && g_.startJack < 0 && sel_ < 0 && g_.downY < lay::kCardH && cableView()) leaveCableView();
			else if (still && getInt(prm::k_patching) != 1) tap(g_.startJack);
		}
		g_ = Gesture{};
		framesDirty_ = heldDirty_ = true;
	}
	void onTouch()
	{
		const float rx = get(prm::k_tcx), ry = get(prm::k_tcy);
		if (rx == 0.f && ry == 0.f) { if (g_.active) release(); return; }
		if (rx == 0.f || ry == 0.f) return;
		float px, py;
		toPixel(rx, ry, px, py);
		if (g_.active) {
			const float dx = px - g_.x, dy = py - g_.y;
			const float jump = g_.startJack < 0 && !g_.lifted && sel_ < 0 ? 600.f : 220.f; // (a quick swipe travels further between reports)
			if (dx * dx + dy * dy > jump * jump) { release(); begin(px, py); }
			else move(px, py);
		} else begin(px, py);
	}

	// ---- jack frames and cables (as Patch Lab) -------------------------------------------------------------------------
	static int dirIndex(float dx, float dy)
	{
		if (dx == 0.f && dy == 0.f) return lay::kDirs / 4;
		const int k = int(std::lround(std::atan2(dy, dx) / (2.f * 3.14159265f / float(lay::kDirs))));
		return ((k % lay::kDirs) + lay::kDirs) % lay::kDirs;
	}
	int dirTo(int j, int o) const { return dirIndex(jx(o) - jx(j), jy(o) - jy(j)); }
	void updateFrames()
	{
		std::vector<int> frame(size_t(kAll * NJ), 0), count(size_t(kAll * NJ), 0);
		{
			std::lock_guard<std::mutex> l(patchMu_);
			for (size_t n = 0; n < cables_.size(); ++n) {
				const Cable &c = cables_[n];
				if (!jackExists(c.a) || !jackExists(c.b)) continue;
				const bool plain = true; // no tails: a plug and its number (a cable is drawn in full between its ends)
				for (int e = 0; e < 2; ++e) {
					const int j = e ? c.b : c.a, o = e ? c.a : c.b;
					if (++count[size_t(j)] == 1) frame[size_t(j)] = plain ? lay::kFrPlain + c.colour : lay::kFrSingle + c.colour * lay::kDirs + dirTo(j, o);
					else frame[size_t(j)] = (plain ? lay::kFrStackPlain : lay::kFrStack) + c.colour;
				}
			}
			if (g_.lifted && g_.fixedJack >= 0) {
				const int j = g_.fixedJack;
				frame[size_t(j)] = (++count[size_t(j)] == 1 ? lay::kFrPlain : lay::kFrStackPlain) + g_.colour;
				if (g_.hover >= 0) frame[size_t(g_.hover)] = count[size_t(g_.hover)] ? lay::kFrStackPlain + g_.colour : lay::kFrHover;
			}
			for (int o : far_) frame[size_t(o)] = lay::kFrHover;
			// patching from a jack: every free jack of the other direction shows where the cable can go
			const int from = sel_ >= 0 ? sel_ : g_.lifted ? g_.fixedJack : -1;
			const int ringColour = g_.lifted ? g_.colour : previewColour(sel_); // the colour the new cable will have
			if (from >= 0 && jackExists(from)) {
				const bool out = isOutput(from);
				for (int j = 0; j < kAll * NJ; ++j)
					if (frame[size_t(j)] == 0 && jackExists(j) && isOutput(j) != out) frame[size_t(j)] = lay::kFrCan + ringColour;
			}
			if (sel_ >= 0) frame[size_t(sel_)] = lay::kFrSel + ringColour;
		}
		for (int k = 0; k < NV; ++k) {
			if (colSlot_[k] == kColCovered) continue;
			for (int j = 0; j < NJ; ++j)
				pushValue(viewJackParam(k, j), colSlot_[k] < 0 ? 0.f : float(frame[size_t(colSlot_[k] * NJ + j)]));
		}
		for (int j = 0; j < lay::kStripJacks; ++j)
			pushValue(prm::k_x_j01 + j, float(frame[size_t(kStripSlot * NJ + j)]));
	}

	// each cable's number on both its plugs (an end off screen: none), centred on the plug
	void updateTags()
	{
		std::vector<float> px(2 * lay::kTags, -1.f), py(2 * lay::kTags, -1.f);
		{
			std::lock_guard<std::mutex> l(patchMu_);
			std::vector<int> on(size_t(kAll * NJ), 0);
			for (const Cable &c : cables_) {
				if (c.num < 1 || c.num > lay::kTags || !jackExists(c.a) || !jackExists(c.b)) continue;
				for (int e = 0; e < 2; ++e) {
					const int j = e ? c.b : c.a, o = e ? c.a : c.b;
					if (!shown(j)) continue;
					const int stack = on[size_t(j)]++; // the first on the plug's centre; further cables on the jack round it
					const float away = std::atan2(jy(j) - jy(o), jx(j) - jx(o)) + (stack % 2 ? 1.f : -1.f) * float((stack + 1) / 2) * 1.15f;
					const float r = stack ? 16.f : 0.f;
					const size_t i = size_t(2 * (c.num - 1) + e);
					px[i] = clampf(jx(j) + r * std::cos(away), 11.f, lay::kPageW - 11.f);
					py[i] = clampf(jy(j) + r * std::sin(away), 9.f, lay::kPageH - 9.f);
				}
			}
		}
		for (int i = 0; i < 2 * lay::kTags; ++i) {
			const int base = prm::k_tg00ax + 3 * i;
			const bool here = px[size_t(i)] >= 0.f;
			float vx = want_[size_t(base)], vy = want_[size_t(base + 1)];
			// the pad keeps the whole 20 x 16 px tag inside the page, so its centre travels over the page less one tag: measured on the
			// device 2026-12-06 (about 10 px in at the left and right edges); undo that so the number sits on the plug's centre
			if (here) toValue((px[size_t(i)] - 10.f) * lay::kPageW / (lay::kPageW - 20.f), (py[size_t(i)] - 8.f) * lay::kPageH / (lay::kPageH - 16.f), vx, vy);
			want_[size_t(base)] = vx;
			want_[size_t(base + 1)] = vy;
			want_[size_t(base + 2)] = here ? 1.f : 0.f;
		}
		tagging_ = true;
	}

	struct Curve {
		static constexpr int kSeg = 32;
		float x0, y0, cx, cy, x1, y1, at[kSeg + 1];
		Curve(float ax, float ay, float bx, float by) : x0(ax), y0(ay), x1(bx), y1(by)
		{
			const float d = std::hypot(bx - ax, by - ay);
			cx = (ax + bx) * 0.5f;
			cy = (ay + by) * 0.5f + 0.28f * d + 24.f;
			const bool aRow = ay > lay::kStripY, bRow = by > lay::kStripY;
			if (aRow && bRow) { // from jack to jack along the row: a loop up over it
				cy = std::min(ay, by) - (0.3f * d + 40.f);
			} else if (aRow || bRow) { // into the row from above, clear of what is in it
				const float rx = aRow ? ax : bx, ox = aRow ? bx : ax, oy = aRow ? by : ay;
				cx = rx + (ox - rx) * 0.12f;
				cy = std::min(lay::kStripY - 20.f, std::max(oy + 40.f, lay::kStripY - 110.f));
			}
			at[0] = 0.f;
			float lx = ax, ly = ay;
			for (int i = 1; i <= kSeg; ++i) {
				float x, y;
				point(float(i) / kSeg, x, y);
				at[i] = at[i - 1] + std::hypot(x - lx, y - ly);
				lx = x; ly = y;
			}
		}
		void point(float t, float &x, float &y) const
		{
			const float u = 1.f - t;
			x = u * u * x0 + 2 * u * t * cx + t * t * x1;
			y = std::fmin(lay::kPageH - 5.f, u * u * y0 + 2 * u * t * cy + t * t * y1);
		}
		float length() const { return at[kSeg]; }
		void along(float s, float &x, float &y) const
		{
			int i = 1;
			while (i < kSeg && at[i] < s) ++i;
			const float seg = at[i] - at[i - 1];
			point((float(i - 1) + (seg > 0.f ? std::clamp((s - at[i - 1]) / seg, 0.f, 1.f) : 0.f)) / kSeg, x, y);
		}
	};
	bool curveFor(int a, int b, std::vector<Curve> &out) const
	{
		const bool sa = shown(a), sb = shown(b);
		if (!sa && !sb) return false;
		const int j = sa ? a : b, o = sa ? b : a;
		if (sa && sb) out.emplace_back(jx(j), jy(j), jx(o), jy(o));
		else out.emplace_back(jx(j), jy(j), jx(o) < 0.f ? 6.f : lay::kPageW - 6.f, std::fmin(lay::kCardH - 40.f, jy(j) + 90.f));
		return true;
	}
	void setPuck(int base, int colour, int count, int i, float px, float py, bool now)
	{
		float vx, vy;
		toValue(px, py, vx, vy);
		const int ix = base + 2 * (colour * count + i);
		if (now) { pushValue(ix, vx); pushValue(ix + 1, vy); }
		else { want_[size_t(ix)] = vx; want_[size_t(ix + 1)] = vy; }
	}
	bool cableView() const { return getInt(prm::k_cables) == 1 || getBool(prm::k_map); } // Patch Mode
	void leaveCableView()
	{
		pushValue(prm::k_cables, 0.f);
		pushValue(prm::k_map, 0.f);
		chainsDirty_ = framesDirty_ = true;
	}
	void updatePatchView() // full cables on screen: the skin puts them over the controls
	{
		pushValue(prm::k_locked, cableView() ? 1.f : 0.f);
		pushValue(prm::k_pview, getInt(prm::k_cables) == 1 || getBool(prm::k_map) || g_.lifted ? 1.f : 0.f);
	}
	void layoutChains()
	{
		updatePatchView();
		const bool on = getInt(prm::k_cables) == 1 || getBool(prm::k_map);
		std::lock_guard<std::mutex> l(patchMu_);
		chained_.assign(cables_.size(), false);
		for (int col = 0; col < lay::kColours; ++col) {
			std::vector<Curve> curves;
			float total = 0.f;
			for (int c = int(cables_.size()) - 1; on && c >= 0; --c) {
				const Cable &k = cables_[size_t(c)];
				if (k.colour != col || !jackExists(k.a) || !jackExists(k.b) || !curveFor(k.a, k.b, curves)) continue;
				const float len = curves.back().length();
				total += len;
				chained_[size_t(c)] = true;
			}
			// beads in proportion to length, no more than needed: what is not needed is neither shown nor moved (a screenful of
			// moves is heard as a glitch on the device)
			constexpr int per = lay::kPool / lay::kChunks;
			int want = 0;
			for (const Curve &cv : curves) want += std::max(2, int(cv.length() / 5.5f) + 2);
			const float scale = want > lay::kPool ? float(lay::kPool) / float(want) : 1.f;
			int used = 0;
			float lx = 0.f, ly = 0.f;
			for (const Curve &cv : curves) {
				const int cnt = std::min(lay::kPool - used, std::max(2, int(float(std::max(2, int(cv.length() / 5.5f) + 2)) * scale)));
				for (int i = 0; i < cnt; ++i) {
					cv.along(cv.length() * float(i) / float(std::max(1, cnt - 1)), lx, ly);
					setPuck(prm::k_p0_000x, col, lay::kPool, used + i, lx, ly, false);
				}
				used += std::max(0, cnt);
			}
			chunks_[col] = (used + per - 1) / per;
			for (int i = used; i < chunks_[col] * per; ++i) setPuck(prm::k_p0_000x, col, lay::kPool, i, lx, ly, false);
			for (int i = chunks_[col]; i < lay::kChunks; ++i) pushValue(prm::k_pv00 + col * lay::kChunks + i, 0.f);
		}
		pumping_ = true;
	}
	void pump(long long now)
	{
		budget_ = std::min(float(kPaceBurst), budget_ + float(now - lastPump_) * kPaceHz / 1000.f);
		lastPump_ = now;
		while (!tell_.empty() && budget_ >= 1.f) {
			const int i = tell_.back();
			tell_.pop_back();
			pushed_[size_t(i)] = -1.f;
			pushValue(i, get(i));
			budget_ -= 1.f;
		}
		if (tagging_) { // (place, then show: each tag's parameters are in that order)
			for (int i = prm::k_tg00ax; i < prm::k_tg00ax + 6 * lay::kTags; ++i) {
				if (pushed_[size_t(i)] == param(i).toNormalised(want_[size_t(i)])) continue;
				if (budget_ < 1.f) return;
				pushValue(i, want_[size_t(i)]);
				budget_ -= 1.f;
			}
			tagging_ = false;
		}
		if (!pumping_) return;
		for (int col = 0; col < lay::kColours; ++col) {
			if (!chunks_[col]) continue;
			const int from = prm::k_p0_000x + 2 * col * lay::kPool;
			for (int i = from; i < from + 2 * chunks_[col] * (lay::kPool / lay::kChunks); ++i) {
				if (pushed_[size_t(i)] == param(i).toNormalised(want_[size_t(i)])) continue;
				if (budget_ < 1.f) return;
				pushValue(i, want_[size_t(i)]);
				budget_ -= 1.f;
			}
			for (int i = 0; i < chunks_[col]; ++i) pushValue(prm::k_pv00 + col * lay::kChunks + i, 1.f);
		}
		pumping_ = false;
	}
	void updateHeld()
	{
		updatePatchView();
		int col = -1;
		if (g_.lifted && g_.fixedJack >= 0) {
			const int j = g_.fixedJack;
			const bool here = shown(j);
			const float x0 = here ? jx(j) : jx(j) < 0.f ? 6.f : lay::kPageW - 6.f;
			const float y0 = here ? jy(j) : std::fmin(lay::kCardH - 40.f, jy(j) + 90.f);
			const Curve cv(x0, y0, plugX_, plugY_);
			col = g_.colour;
			for (int i = 0; i < lay::kHeld; ++i) {
				float x, y;
				cv.along(cv.length() * float(i) / float(lay::kHeld - 1), x, y);
				setPuck(prm::k_h0_00x, col, lay::kHeld, i, x, y, true);
			}
		}
		for (int c = 0; c < lay::kColours; ++c) pushValue(prm::k_hv0 + c, c == col ? 1.f : 0.f);
	}

	void closePicker()
	{
		pushValue(prm::k_ui_open, 0.f);
		if (prm::k_pk_view >= 0) pushValue(prm::k_pk_view, 0.f);
	}

	// ---- parameters that changed (host, skin) -----------------------------------------------------------------------------
	void handleDirty()
	{
		const long long now = nowMs();
		for (int d = 0; d < 2; ++d) { // the arrows (MPC may deliver a touch twice, a moment apart)
			if (!(d ? nextTaps_ : prevTaps_).exchange(0) || now - lastStep_[d] < 200) continue;
			lastStep_[d] = now;
			step(d ? 1 : -1);
		}
		if (undoTaps_.exchange(0) && !stepHistory(true)) closeActions(); // (after a Randomise the menu stays, to try again)
		if (redoTaps_.exchange(0) && !stepHistory(false)) closeActions();
		if (rndPatchTaps_.exchange(0)) randomise(-1);
		if (rndModuleTaps_.exchange(0) && info(focusSlot_)) randomise(focusSlot_);
		if (clearTaps_.exchange(0)) {
			std::lock_guard<std::mutex> l(patchMu_);
			if (!cables_.empty()) remember();
			cables_.clear();
			sel_ = -1;
			far_.clear();
			cablesDirty_.store(true);
			logf("clear");
		}
		// Clear modules cannot be undone, so it takes two taps: the first shows "tap again" for kClearArmMs, the second empties the rack
		bool clearModules = false;
		if (clearModsTaps_.exchange(0)) {
			clearModules = clearArmedAt_ != 0 && nowMs() - clearArmedAt_ < kClearArmMs;
			clearArmedAt_ = clearModules ? 0 : nowMs();
			if (prm::k_clear_arm >= 0) pushValue(prm::k_clear_arm, clearModules ? 0.f : 1.f);
		} else if (clearArmedAt_ && nowMs() - clearArmedAt_ >= kClearArmMs) {
			clearArmedAt_ = 0;
			if (prm::k_clear_arm >= 0) pushValue(prm::k_clear_arm, 0.f);
		}
		if (clearModules) { // every module out of the rack (their cables go with them)
			int n = 0;
			for (int sl = 0; sl < NS; ++sl)
				if (typeOf(sl) != 0) { setSlotModule(sl, 0, false); ++n; }
			{
				std::lock_guard<std::mutex> l(patchMu_);
				cables_.clear();
				forgetHistory();
				cablesDirty_.store(true);
			}
			logf("clear modules: %d removed", n);
		}
		if (releaseAt_ && blocks_.load() - releaseAt_ >= 40) { // a loaded patch's held buttons (a sequencer left running) have been seen
			releaseAt_ = 0;                                    // by the engine: let go
			for (int sl = 0; sl < NS; ++sl)
				if (const TypeInfo *ti = info(sl))
					for (int c = 0; c < int(ti->steps.size()); ++c)
						if (isButton(sl, c) && get(slotControlParam(sl, c)) > 0.f) {
							setControl(sl, c, 0.f, -1);
							pushValue(slotControlParam(sl, c), 0.f);
						}
		}
		const long long loading = loadingSince_.load();
		if (loading && now - loading < 2000) { // a state is coming in
			if (anyDirty_.load() && now - lastHeldLog_ > 500) { lastHeldLog_ = now; logf("taps held: a state came in %lld ms ago", now - loading); }
			return;
		}
		if (!anyDirty_.exchange(false)) return;
		for (int i = 0; i < prm::kNum; ++i) {
			if (!dirty_[size_t(i)].exchange(0)) continue;
			pushed_[size_t(i)] = values_[size_t(i)]->load();
			if (isListTap(i)) logf("tap %s = %d: acted on after %lld ms", prm::kDefs[i].id, getInt(i), now - tapAt_[size_t(i - prm::k_pr_sel)].load());
			if (prm::k_act_bypass >= 0 && i == prm::k_act_bypass) { // (only from the open menu: not a host putting a saved value back)
				if (getBool(prm::k_act_open) && info(focusSlot_)) setBypass(focusSlot_, getBool(i));
			} else if (prm::k_pk_view >= 0 && i == prm::k_pk_view) { // the paged picker: a filter or arrow, or 0 from its X
				if (getInt(i)) pickerPage_ = getInt(i);
				else pushValue(prm::k_ui_open, 0.f);
			} else if (prm::k_pk_pick >= 0 && i == prm::k_pk_pick) { // a module chosen in it, for the column it was opened on
				const int v = getInt(i), k = getInt(prm::k_ui_open) - 1;
				if (v > 0) {
					if (k >= 0 && k < NV && colSlot_[k] >= 0) setSlotModule(colSlot_[k], v - 1, true);
					pushValue(i, 0.f);
					closePicker();
				}
			} else if (i == prm::k_ui_open) {   // a covered column's plate opens the picker of the card over it
				int k = getInt(i) - 1;
				if (k >= 0 && k < NV && (colSlot_[k] == kColCovered || colSlot_[k] == kColMissing)) {
					while (k > 0 && colSlot_[k] < 0) --k;
					pushValue(i, float(k + 1));
				}
				if (prm::k_pk_view >= 0) pushValue(prm::k_pk_view, getInt(prm::k_ui_open) ? float(pickerPage_) : 0.f);
			} else if (i == prm::k_scroll) {
				if (getInt(i) != first_) scrollTo(getInt(i));
			} else if (i == prm::k_pr_sel) {
				presets_.pickRow(getInt(i) - 1);
			} else if (prm::k_pr_src >= 0 && i == prm::k_pr_src) {
				presets_.setSource(getInt(i));   // your own presets or the factory ones
			} else if (prm::k_md_sel >= 0 && i == prm::k_md_sel) {
				modules_.pickRow(getInt(i));
			} else if (prm::k_md_sel >= 0 && i == prm::k_md_show) {
				modules_.setShow(getInt(i));
			} else if (prm::k_md_sel >= 0 && i == prm::k_md_fam) {
				modules_.setFamily(getInt(i));
			} else if (prm::k_md_sel >= 0 && i == prm::k_md_type) {
				modules_.setType(getInt(i));
			} else if (prm::k_md_sel >= 0 && prm::k_md_list >= 0 && i == prm::k_md_list) {
				modules_.setList(getInt(i));
			} else if (i == prm::k_focus_req) {
				const int v = getInt(i) - 1;
				if (v >= 0 && v / lay::kBanks < NV && colSlot_[v / lay::kBanks] >= 0) setFocus(colSlot_[v / lay::kBanks], v % lay::kBanks);
				if (v >= 0) pushValue(i, 0.f);
			} else if (i == prm::k_qnums) {
				updateBadges();
			} else if (i == prm::k_cables || i == prm::k_map) {
				closeActions();
				if (i == prm::k_map && getBool(prm::k_map)) { // the old MAP view (a save from before Patch Mode): Patch Mode now
					pushValue(prm::k_map, 0.f);
					pushValue(prm::k_cables, 1.f);
				}
				chainsDirty_ = framesDirty_ = true;
			} else if (i == prm::k_out_level) {
				applyControl(kStripSlot, 0, get(i));
			} else if (i >= prm::k_q01 && i < prm::k_q01 + lay::kQ) {
				const lay::Bank *bk = bank();
				if (bk && i - prm::k_q01 < bk->n && bk->ctl[i - prm::k_q01] >= 0) setControl(focusSlot_, bk->ctl[i - prm::k_q01], get(i), i);
			} else if (i >= prm::k_s00_module && i < prm::k_v0_module) {
				const int s = (i - prm::k_s00_module) / prm::kSlotStride, c = (i - prm::k_s00_module) % prm::kSlotStride - 1;
				if (c < 0) setSlotModule(s, getInt(i), false);
				else setControl(s, c, get(i), i);
			} else if (i >= prm::k_v0_module && i < prm::k_v0_module + NV * prm::kViewStride) {
				const int k = (i - prm::k_v0_module) / prm::kViewStride, o = (i - prm::k_v0_module) % prm::kViewStride;
				const int s = colSlot_[k];
				if (o == 0) {
					if (s >= 0 && getInt(i) <= lay::kTypes) setSlotModule(s, getInt(i), true);   // (Missing, Gap, Covered are the screen's)
					else syncView(k);
					closePicker();   // the picker closes once a module is chosen
				}
				else if (o <= NC && s >= 0) setControl(s, o - 1, get(i), i);
			}
		}
		if (resync_.exchange(false)) { // after a load: the modules and their settings, then the cables, then the screen
			std::vector<std::string> ids, data;
			std::vector<int> widths;
			uint32_t off = 0;
			bool byId, have;
			{
				std::lock_guard<std::mutex> l(patchMu_);
				have = havePending_;
				off = pendingBypass_;
				data = pendingData_;
				ids = pendingIds_;
				widths = pendingHalves_;
				byId = havePending_ && haveIds_;
				if (havePending_) { cables_.clear(); forgetHistory(); } // (the old ones must not hang on to the new modules)
			}
			bulk_ = true;
			for (int s = 0; s < NS; ++s) {
				std::string id = byId ? ids[size_t(s)] : std::string();
				int w = byId ? widths[size_t(s)] : 2;
				if (!byId) { // a save from before ids: its parameter is a place in the old menu
					const int v = getInt(slotModuleParam(s));
					if (v >= 1 && v <= int(sizeof(pack::kLegacy) / sizeof(pack::kLegacy[0]))) id = pack::kLegacy[v - 1];
				}
				const int place = placeOf(id);
				if (id.empty()) setSlotModule(s, 0, false);
				else if (place) setSlotModule(s, place, false);
				else setSlotModule(s, lay::kMissing, false, id, w);
				if (const TypeInfo *ti = info(s))
					for (int c = 0; c < int(ti->steps.size()); ++c) applyControl(s, c, get(slotControlParam(s, c)));
			}
			bulk_ = false;
			if (have) { // each module's own data and bypass (a module the same as before keeps its object, so it is told even when nothing was saved)
				std::lock_guard<std::mutex> l(rackMu_);
				for (int s = 0; s < NS; ++s) {
					cm::Module *m = rack_.get(s);
					if (m) m->loadData(data[size_t(s)]);
					rack_.setBypass(s, m && (off >> s & 1));
				}
			}
			{
				std::lock_guard<std::mutex> l(patchMu_);
				if (have) {
					bypass_ = off;
					for (int s = 0; s < NS; ++s) slotData_[size_t(s)] = rack_.get(s) ? std::string() : data[size_t(s)];
				}
				if (havePending_) {
					cables_.clear();
					for (const Cable &c : pending_) // a missing module's cables are kept for when it is installed
						if ((jackExists(c.a) || missing(c.a / NJ)) && (jackExists(c.b) || missing(c.b / NJ))) cables_.push_back(c);
					havePending_ = false;
					tidyMono();
					numberCables();
					nextColour_ = int(cables_.size()) % lay::kColours;
					sel_ = -1;
					far_.clear();
				}
			}
			rebuildRack();
			releaseAt_ = std::max(1u, blocks_.load());
			chainsDirty_ = framesDirty_ = true;
			if (tellHost_.exchange(false)) { // loaded from the plugin's own page: the host has not seen these values
				tell_.clear();
				for (int i = prm::k_s00_module; i < prm::k_v0_module; ++i) tell_.push_back(i);
				for (int i : {int(prm::k_scroll), int(prm::k_out_level)}) tell_.push_back(i);
			}
			applyControl(kStripSlot, 0, get(prm::k_out_level));
			first_ = std::clamp(getInt(prm::k_scroll), 0, NS - 1);
			syncAll();
			setFocus(loadFocus_.load(), loadBank_.load());
		}
	}

	void initPresets()
	{
		xplkit::Info in;
		const mpc::PluginInfo pi = makeInfo();
		in.name = pi.name;
		in.vendor = pi.vendor;
		in.uid = uint32_t(pi.uniqueId);
		in.version = pi.version;
		in.folder = mpc::detail::computePluginFolder();
		in.library = mpc::detail::libraryPath();
		xplkit::retargetPresets(in.folder, in.library); // a folder copied by hand still has the SDK's placeholder
		presets_.init(in);
		if (prm::k_md_sel >= 0) { // the MODULES page (ModularMPC only)
			modules_.inRack = [this](const std::string &id) {
				int n = 0;
				for (int s = 0; s < lay::kSlots; ++s)
					if (const lay::Type *c = card(s)) n += id == c->id;
				return n;
			};
			modules_.say = [this](const std::string &s) { logf("%s", s.c_str()); };
			modules_.refused = [] { std::lock_guard<std::mutex> l(cm::packs().mu); return cm::packs().refused; };
			modules_.loadNew = [this, folder = in.folder] {
				std::lock_guard<std::mutex> l(packsMutex());
				const size_t before = cm::packs().log.size();
				loadAllPacks(folder);
				for (size_t i = before; i < cm::packs().log.size(); ++i) logf("%s", cm::packs().log[i].c_str());
			};
			modules_.init(in.folder);
		}
		presets_.snapshot = [this] {
			std::vector<xplkit::Value> v;
			for (int i = 0; i < prm::kNum; ++i) {
				const bool ui = i >= prm::k_kb_open && i != prm::k_qnums; // the preset page itself: saved closed
				v.push_back({prm::kDefs[i].id, ui ? 0.f : get(i), ui ? 0.f : values_[size_t(i)]->load()});
			}
			std::vector<uint8_t> extra;
			saveExtraState(extra);
			return xplkit::makeChunk(v, extra);
		};
		presets_.loadFile = [this](const std::string &path) {
			std::vector<std::pair<int, float>> got;
			std::string extra;
			const bool ok = xplkit::parseXpl(path, [&](const std::string &id, float plain) {
				for (int i = prm::k_s00_module; i < prm::k_v0_module; ++i) // the rack; the screen's own settings stay as they are
					if (id == prm::kDefs[i].id) { got.push_back({i, plain}); return; }
				for (int i : {int(prm::k_scroll), int(prm::k_out_level), int(prm::k_quality)})
					if (id == prm::kDefs[i].id) got.push_back({i, plain});
			}, &extra);
			if (!ok || got.empty() || extra.compare(0, std::strlen(pack::kState), pack::kState) != 0) return false;
			for (const auto &g : got) values_[size_t(g.first)]->store(param(g.first).toNormalised(g.second), std::memory_order_relaxed);
			tellHost_.store(true);
			loadExtraState(reinterpret_cast<const uint8_t *>(extra.data()), extra.size());
			return true;
		};
	}

	// the formatted text of the MODULES page's labels (the display string of an int parameter)
	bool formatModules(int index, std::string &out) const
	{
		const int t0 = prm::k_md_t_allow;
		if (index >= t0 && index < t0 + cm::ModulesUi::kTexts) { out = modules_.text(0, index - t0); return true; }
		if (prm::k_md_t_fpage >= 0 && index == prm::k_md_t_fpage) { out = modules_.famPageText(); return true; }
		constexpr int kFam0 = cm::ModulesUi::kFam0, kMore = cm::ModulesUi::kFam - kFam0; // the series rows are in two runs of the table
		if (prm::k_md_fname5 >= 0 && index >= prm::k_md_fname5 && index < prm::k_md_fname5 + kMore) { out = modules_.text(3, kFam0 + index - prm::k_md_fname5); return true; }
		if (prm::k_md_fcnt5 >= 0 && index >= prm::k_md_fcnt5 && index < prm::k_md_fcnt5 + kMore) { out = modules_.text(4, kFam0 + index - prm::k_md_fcnt5); return true; }
		struct G { int first, n, kind; };
		for (const G &g : {G{prm::k_md_name0, cm::ModulesUi::kRows, 1}, G{prm::k_md_meta0, cm::ModulesUi::kRows, 2}, G{prm::k_md_fname0, kFam0, 3},
		                   G{prm::k_md_fcnt0, kFam0, 4}, G{prm::k_md_tcnt0, cm::ModulesUi::kType, 5},
		                   G{prm::k_md_l0, cm::ModulesUi::kList, 6}, G{prm::k_md_l_page, 1, 7}})
			if (index >= g.first && index < g.first + g.n) { out = modules_.text(g.kind, index - g.first); return true; }
		return false;
	}

	static int mdFamColour(int row) { return row < cm::ModulesUi::kFam0 ? prm::k_md_fcol0 + row : prm::k_md_fcol5 + row - cm::ModulesUi::kFam0; }
	void assertValue(int i, float plain) // set it again if the host changed it from what we last pushed
	{
		if (dirty_[size_t(i)].load()) return; // the host has just changed it (a tap): the worker has yet to read that, not to undo it
		const float n = param(i).toNormalised(plain);
		if (std::fabs(values_[size_t(i)]->load() - n) < 1e-4f) return;
		pushed_[size_t(i)] = -1.f;
		pushValue(i, plain);
	}
	// the probe panel: the picked jack, its name, its voltage now and over the last tenth of a second
	void probeTick(long long now)
	{
		const int j = sel_ >= 0 && jackExists(sel_) ? sel_ : -1;
		if (j != probeShown_) { // picked or dropped: start a fresh reading
			probeShown_ = j;
			probe_.store(j);
			probeReset_.store(true);
			pushValue(prm::k_probe_open, j >= 0 ? 1.f : 0.f);
			probeAt_ = 0;
		}
		if (j < 0 || now - probeAt_ < 100) return;
		probeAt_ = now;
		const float last = probeLast_.load(), lo = probeMin_.load(), hi = probeMax_.load();
		probeReset_.store(true);
		char v[40], mm[64];
		const bool any = hi >= lo;
		std::snprintf(v, sizeof v, "%+.2f V", double(last));
		std::snprintf(mm, sizeof mm, "%+.2f to %+.2f", double(any ? lo : last), double(any ? hi : last));
		{
			std::lock_guard<std::mutex> l(probeMu_);
			probeText_[0] = j / NJ == kStripSlot ? std::string("ROW") : info(j / NJ)->name;                          // the module
			probeText_[1] = info(j / NJ)->jackNames[size_t(j % NJ)] + (isOutput(j) ? "  OUT" : "  IN");           // the patch point
			probeText_[2] = v;
			probeText_[3] = mm;
		}
		probeCounter_ = (probeCounter_ + 1) % 1024;
		for (int k : {prm::k_probe_t1, prm::k_probe_t2, prm::k_probe_t3, prm::k_probe_t4}) pushValue(k, float(probeCounter_));
		namesDirty_.store(true);
	}
	bool formatProbe(int index, std::string &out)
	{
		if (index == prm::k_act_t_cpu) { std::lock_guard<std::mutex> l(probeMu_); out = cpuText_.substr(0, 31); return true; }
		if (prm::k_act_t_bypass >= 0 && index == prm::k_act_t_bypass) { std::lock_guard<std::mutex> l(probeMu_); out = bypassText_.substr(0, 31); return true; }
		if (index < prm::k_probe_t1 || index > prm::k_probe_t4) return false;
		std::lock_guard<std::mutex> l(probeMu_);
		out = probeText_[index - prm::k_probe_t1].substr(0, 31);
		return true;
	}
	// the CPU readout (in the Actions menu): the share of the audio time process() takes, read twice a second, and while the menu is open the
	// share of the module that has the Q-Links
	void cpuTick(long long now)
	{
		const bool open = getBool(prm::k_act_open);
		rack_.meter(open);
		if (now - cpuAt_ < 500) return;
		cpuAt_ = now;
		const long long ns = busyNs_.exchange(0), fr = frames_.exchange(0);
		const bool module = open && info(focusSlot_);
		double one = module ? rack_.tickNs(focusSlot_) * rack_.rate() / 1e7 : 0; // per cent of the audio time
		rack_.resetMeter();
		if (fr <= 0 || sr_ <= 0) return;
		const double pct = 100.0 * double(ns) / (1e9 * double(fr) / double(sr_));
		one = std::min(one, std::max(pct, 0.1)); // (a module cannot take more than the plugin does)
		char b[64];
		if (module) std::snprintf(b, sizeof b, "CPU %.0f %%    %s %.1f %%", pct, info(focusSlot_)->name.c_str(), one);
		else std::snprintf(b, sizeof b, "CPU %.0f %%", pct);
		{
			std::lock_guard<std::mutex> l(probeMu_);
			if (cpuText_ == b) return;
			cpuText_ = b;
		}
		cpuCounter_ = (cpuCounter_ + 1) % 1024;
		pushValue(prm::k_act_t_cpu, float(cpuCounter_));
		namesDirty_.store(true);
	}
	void setBypass(int s, bool on)
	{
		if (s < 0 || s >= NS || !info(s)) return;
		{
			std::lock_guard<std::mutex> l(rackMu_);
			rack_.setBypass(s, on);
		}
		{
			std::lock_guard<std::mutex> l(patchMu_);
			bypass_ = on ? bypass_ | 1u << s : bypass_ & ~(1u << s);
		}
		logf("slot %d: bypass %s", s + 1, on ? "on" : "off");
		const int k = columnOf(s);
		if (k >= 0 && prm::k_v0_byp >= 0) pushValue(prm::k_v0_byp + k, on ? 1.f : 0.f);
	}
	// a module that sent infinity or not-a-number: the rack has put 0 on its cables; it is started again once, in case its state is stuck there
	void faultTick()
	{
		const uint64_t f = rack_.takeFaults();
		for (int s = 0; f && s < NS; ++s) {
			if (!(f >> s & 1) || (faultReset_ >> s & 1)) continue;
			faultReset_ |= 1ull << s;
			std::lock_guard<std::mutex> l(rackMu_);
			if (cm::Module *m = rack_.get(s)) {
				const std::string data = m->saveData();
				m->prepare(rack_.rate());
				m->seed(0x9E3779B9u + uint32_t(s) * 7919u);
				m->loadData(data);
				logf("slot %d: %s sent a bad value (silenced, and started again)", s + 1, slotId_[size_t(s)].c_str());
			}
		}
	}
	void closeActions() { if (prm::k_act_open >= 0) pushValue(prm::k_act_open, 0.f); }
	void actionsTick() // the menu's Undo and Redo are greyed when there is nothing to step to
	{
		bool u, r;
		{ std::lock_guard<std::mutex> l(patchMu_); u = !undo_.empty(); r = !redo_.empty(); }
		if (int(u) != undoOk_) { undoOk_ = int(u); pushValue(prm::k_act_undo_ok, u ? 1.f : 0.f); }
		if (int(r) != redoOk_) { redoOk_ = int(r); pushValue(prm::k_act_redo_ok, r ? 1.f : 0.f); }
		if (prm::k_act_bypass < 0) return;
		const bool has = info(focusSlot_) != nullptr;
		assertValue(prm::k_act_bypass, has && (bypass_ >> focusSlot_ & 1) ? 1.f : 0.f);
		const std::string t = has ? "Bypass " + info(focusSlot_)->name : std::string("Bypass");
		bool changed;
		{
			std::lock_guard<std::mutex> l(probeMu_);
			changed = t != bypassText_;
			bypassText_ = t;
		}
		if (changed) {
			bypassCounter_ = (bypassCounter_ + 1) % 1024;
			pushValue(prm::k_act_t_bypass, float(bypassCounter_));
			namesDirty_.store(true);
		}
	}

	void modulesTick(long long now)
	{
		for (int b = 0; b < cm::ModulesUi::kButtons; ++b) {
			if (!mdTaps_[b].exchange(0) || now - mdLastTap_[b] < 150) continue; // (a touch can arrive twice)
			mdLastTap_[b] = now;
			modules_.button(b);
		}
		if (const int by = mdFamTaps_.exchange(0); by && now - mdLastFam_ >= 150) { mdLastFam_ = now; modules_.familyPage(by > 0 ? 1 : -1); }
		if (mdMore_.exchange(0) && now - mdLastMore_ >= 150) { mdLastMore_ = now; modules_.more(); }
		modules_.tick();
		if (prm::k_md_list >= 0) {
			assertValue(prm::k_md_list, float(modules_.listKind()));
			assertValue(prm::k_md_l_many, modules_.text(7).empty() ? 0.f : 1.f);
		}
		if (now - mdRefreshed_ > 1500) { mdRefreshed_ = now; modules_.rackChanged(); } // (the "in my rack" counts)
		// the host writes its saved (or default) values back after the plugin loads, over what was pushed: keep the page's state as ours
		assertValue(prm::k_md_sel, float(modules_.selRow()));
		assertValue(prm::k_md_bar, float(modules_.bar()));
		assertValue(prm::k_md_thumb, float(modules_.thumb()));
		assertValue(prm::k_md_pending, float(modules_.pending()));
		for (int r = 0; r < cm::ModulesUi::kRows; ++r) {
			assertValue(prm::k_md_state0 + r, float(modules_.state(r)));
			assertValue(prm::k_md_tcol0 + r, float(modules_.typeColour(r)));
		}
		for (int f = 0; f < cm::ModulesUi::kFam; ++f) assertValue(mdFamColour(f), float(modules_.famColour(f)));
		assertValue(prm::k_md_fam, float(modules_.famRow()));
		assertValue(prm::k_md_l_fmany, float(modules_.famMany()));
		assertValue(prm::k_md_fdot0, float(modules_.filterOn(0)));
		assertValue(prm::k_md_fdot0 + 1, float(modules_.filterOn(1)));
		if (!modules_.takeChanged()) return;
		// Only the texts that changed are pushed (a row picked changes the detail pane, not the list or the filters), and the host is asked
		// to re-read names only if one did: that re-read walks every parameter of the plugin (3,000 and more), so it is the costly part.
		bool texts = false;
		auto text = [&](int first, int n) {
			for (int i = first; i < first + n; ++i) {
				std::string s;
				formatModules(i, s);
				std::string &shown = mdShown_[i];
				if (s == shown) continue;
				shown = s;
				mdCounter_ = (mdCounter_ + 1) % 1024;
				pushValue(i, float(mdCounter_));
				texts = true;
			}
		};
		text(prm::k_md_t_allow, cm::ModulesUi::kTexts);
		text(prm::k_md_name0, cm::ModulesUi::kRows);
		text(prm::k_md_meta0, cm::ModulesUi::kRows);
		text(prm::k_md_fname0, cm::ModulesUi::kFam0);
		text(prm::k_md_fcnt0, cm::ModulesUi::kFam0);
		text(prm::k_md_fname5, cm::ModulesUi::kFam - cm::ModulesUi::kFam0);
		text(prm::k_md_fcnt5, cm::ModulesUi::kFam - cm::ModulesUi::kFam0);
		text(prm::k_md_t_fpage, 1);
		text(prm::k_md_tcnt0, cm::ModulesUi::kType);
		if (prm::k_md_list >= 0) { text(prm::k_md_l0, cm::ModulesUi::kList); text(prm::k_md_l_page, 1); }
		for (int r = 0; r < cm::ModulesUi::kRows; ++r) {
			pushValue(prm::k_md_state0 + r, float(modules_.state(r)));
			pushValue(prm::k_md_tcol0 + r, float(modules_.typeColour(r)));
		}
		for (int f = 0; f < cm::ModulesUi::kFam; ++f) pushValue(mdFamColour(f), float(modules_.famColour(f)));
		pushValue(prm::k_md_fam, float(modules_.famRow()));
		pushValue(prm::k_md_l_fmany, float(modules_.famMany()));
		pushValue(prm::k_md_fdot0, float(modules_.filterOn(0)));
		pushValue(prm::k_md_fdot0 + 1, float(modules_.filterOn(1)));
		pushValue(prm::k_md_sel, float(modules_.selRow()));
		pushValue(prm::k_md_bar, float(modules_.bar()));
		pushValue(prm::k_md_thumb, float(modules_.thumb()));
		pushValue(prm::k_md_pending, float(modules_.pending()));
		if (texts) namesDirty_.store(true);
	}

	void presetTick(long long now)
	{
		if (closeKeyboard_.exchange(false)) presets_.close();
		for (int i = 0; i < kTaps; ++i) {
			if (!taps_[i].exchange(0) || now - lastTap_[i] < 120) continue; // (a touch can arrive twice)
			lastTap_[i] = now;
			if (i < cm::PresetUi::kButtons) presets_.button(i, now);
			else presets_.key(i - cm::PresetUi::kButtons, now);
		}
		presets_.scan(now);
		presets_.tick(now);
		if (presets_.takeChanged()) {
			presetCounter_ = (presetCounter_ + 1) % 1024;
			for (int r = 0; r < cm::PresetUi::kRows; ++r) pushValue(prm::k_pr_row0 + r, float(presetCounter_));
			pushValue(prm::k_pr_info, float(presetCounter_));
			pushValue(prm::k_kb_name, float(presetCounter_));
			pushValue(prm::k_pr_sel, float(presets_.selectedRow() + 1));
			if (prm::k_pr_src >= 0) pushValue(prm::k_pr_src, float(presets_.source()));
			pushValue(prm::k_kb_open, presets_.keyboardOpen() ? 1.f : 0.f);
			namesDirty_.store(true); // the labels' texts
		}
	}

	// the CV OUT modules' values to the MPC's rear outputs (this thread alone changes the modules, so it may read them)
	void sendCv()
	{
		bool driven[cm::CvPort::kSlots] = {};
		for (int s = 0; s < NS; ++s) {
			const cm::CvOut *m = rack_.get(s) && !rack_.bypassed(s) ? rack_.get(s)->cvOut() : nullptr;
			for (int c = 0; m && c < cm::CvOut::kChannels; ++c) {
				const int p = m->port(c);
				if (p < 0 || p >= cm::CvPort::kSlots || driven[p]) continue; // (the first channel on a port has it)
				driven[p] = true;
				cvPort_.send(p, m->value(c));
			}
		}
		for (int p = 0; p < cm::CvPort::kSlots; ++p)
			if (!driven[p]) cvPort_.release(p);
		if (cvPort_.state() != cvState_) {
			cvState_ = cvPort_.state();
			logf("cv: %s", cvState_.c_str());
		}
	}

	void updateLamps() // the columns' lamps follow the modules (only changes reach the host)
	{
		for (int k = 0; k < NV; ++k) {
			if (colSlot_[k] == kColCovered) continue;
			const unsigned bits = colSlot_[k] < 0 ? 0u : lamps_[colSlot_[k]].load(std::memory_order_relaxed);
			for (int n = 0; n < prm::kViewLamps; ++n)
				pushValue(viewModuleParam(k) + prm::kViewLampOffset + n, float(bits >> n & 1u));
		}
	}

	// Writes <plugin folder>/modularmpc-stacks.txt: each thread of the process, with its state, then (by a signal to each) its stack.
	void dumpStacks()
	{
		const std::string path = mpc::detail::computePluginFolder() + "/modularmpc-stacks.txt";
		const int f = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
		if (f < 0) { logf("could not write %s", path.c_str()); return; }
		void *warm[4];
		::backtrace(warm, 4); // (the first call loads the unwinder: do that here, not in a handler)
		stackdump::fd = f;
		struct sigaction sa {}, old {};
		sa.sa_handler = stackdump::handler;
		sigemptyset(&sa.sa_mask);
		sa.sa_flags = SA_RESTART;
		::sigaction(SIGUSR2, &sa, &old);
		const long self = long(::syscall(SYS_gettid));
		if (DIR *d = ::opendir("/proc/self/task")) {
			while (dirent *e = ::readdir(d)) {
				const long tid = std::atol(e->d_name);
				if (tid <= 0 || tid == self) continue;
				char nm[64] = {}, w[64] = {}, st = '?', line[200];
				std::snprintf(line, sizeof line, "/proc/self/task/%ld/comm", tid);
				if (FILE *g = std::fopen(line, "r")) { if (!std::fgets(nm, 60, g)) nm[0] = 0; std::fclose(g); }
				std::snprintf(line, sizeof line, "/proc/self/task/%ld/wchan", tid);
				if (FILE *g = std::fopen(line, "r")) { if (!std::fgets(w, 60, g)) w[0] = 0; std::fclose(g); }
				for (char *c : {nm, w}) for (size_t i = 0; c[i]; ++i) if (c[i] == '\n') c[i] = 0;
				std::snprintf(line, sizeof line, "/proc/self/task/%ld/stat", tid);
				if (FILE *g = std::fopen(line, "r")) { char buf[400] = {}; if (std::fgets(buf, sizeof buf, g)) { const char *p = std::strrchr(buf, ')'); if (p && p[1] && p[2]) st = p[2]; } std::fclose(g); }
				const int n = std::snprintf(line, sizeof line, "=== tid %ld [%s] state %c wchan %s\n", tid, nm, st, w);
				if (n > 0) { const ssize_t r = ::write(f, line, size_t(n)); (void)r; }
				::syscall(SYS_tgkill, ::getpid(), tid, SIGUSR2);
				std::this_thread::sleep_for(std::chrono::milliseconds(40));
			}
			::closedir(d);
		}
		::sigaction(SIGUSR2, &old, nullptr);
		stackdump::fd = -1;
		::close(f);
		logf("thread stacks written to modularmpc-stacks.txt");
	}

	void workerMain()
	{
		workerId_ = std::this_thread::get_id();
		long long lastStat = nowMs(), lastStatus = 0, lastLed = 0;
		lastPump_ = lastStat;
		bool first = true;
		long long loopEnd = nowMs();
		while (!quit_.load()) {
			std::this_thread::sleep_for(std::chrono::milliseconds(4));
			const long long now = nowMs();
			if (now - loopEnd > 60) logf("slow worker: %lld ms between loops", now - loopEnd);
			if (first) {
				first_ = std::clamp(getInt(prm::k_scroll), 0, NS - 1);
				layColumns();
				syncAll();
				setFocus(focusSlot_, focusBank_);
				first = false;
			}
			const unsigned s = touchSeq_.load();
			if (s != lastSeq_) { lastSeq_ = s; onTouch(); }
			handleDirty();
			sendCv();
			presetTick(now);
			if (prm::k_md_sel >= 0) modulesTick(now);
			if (prm::k_act_open >= 0) { actionsTick(); probeTick(now); cpuTick(now); }
			faultTick();
			edgeTick();
			if (now - lastLed >= 100) {
				lastLed = now;
				updateLamps();
			}
			if (cablesDirty_.exchange(false)) { rebuildRack(); chainsDirty_ = framesDirty_ = true; }
			if (chainsDirty_) { chainsDirty_ = false; layoutChains(); framesDirty_ = true; }
			if (framesDirty_) { framesDirty_ = false; updateFrames(); updateTags(); }
			if (heldDirty_ && now - lastHeld_ >= kHeldMs) { heldDirty_ = false; lastHeld_ = now; updateHeld(); }
			pump(now);
			if (now - lastStat >= 250) {
				lastStat = now;
				std::string st;
				if (now < noticeUntil_) {
					st = notice_;
				} else if (sel_ >= 0) {
					st = "selected " + jackName(sel_);
					for (int o : far_) st += "  >  " + jackName(o);
				} else if (g_.lifted) {
					st = jackName(g_.fixedJack) + "  >  " + (g_.hover >= 0 ? jackName(g_.hover) : std::string("..."));
				} else {
					std::lock_guard<std::mutex> l(patchMu_);
					const lay::Bank *bk = bank();
					if (bk) {
						const std::string m = info(focusSlot_)->name;
						st = "Q-Links: " + m + (m == bk->title ? "" : std::string(" ") + bk->title) + "    ";
					}
					st += std::to_string(cables_.size()) + " cables";
					for (int sl = 0; sl < NS; ++sl)
						if (missing(sl)) { st += "    MISSING " + slotId_[size_t(sl)]; break; }
				}
				setStatus(st);
			}
			if (statusDirty_ && now - lastStatus >= 200) {
				statusDirty_ = false;
				lastStatus = now;
				statusCounter_ = (statusCounter_ + 1) % 1024;
				pushValue(prm::k_status, float(statusCounter_));
			}
			if (namesDirty_.load(std::memory_order_relaxed) && now - lastDisplayMs_ >= 100) { // names changed: the host reads them again, at most ten times a second
				namesDirty_.store(false);
				lastDisplayMs_ = now;
				++displayCalls_;
				requestDisplayUpdate();
			}
			if (now - lastBeat_ >= 5000) { // a heartbeat in the log, only when something happened: what the host was told, and whether audio still runs
				lastBeat_ = now;
				const long long b = blocks_.load(std::memory_order_relaxed);
				if (b != beatBlocks_) stalled_ = 0;
				else if (++stalled_ == 2) dumpStacks(); // the audio has been silent for ten seconds: note where every thread is
				if (pushes_ != beatPushes_ || displayCalls_ != beatCalls_ || b == beatBlocks_)
					logf("5 s: %d pushes, %d name reads, audio blocks %lld%s", pushes_ - beatPushes_, displayCalls_ - beatCalls_, b - beatBlocks_, b == beatBlocks_ ? "  (AUDIO NOT RUNNING)" : "");
				beatPushes_ = pushes_; beatCalls_ = displayCalls_; beatBlocks_ = b;
			}
			if (log_) std::fflush(log_);
			loopEnd = nowMs();
		}
		cvPort_.close(); // the outputs it drove go to 0 V
	}

	cm::Rack rack_;
	cm::CvPort cvPort_;
	std::string cvState_ = "not used";
	std::vector<int> types_;
	std::vector<std::string> slotId_, pendingIds_; // patchMu_ for writing: each slot's module id (kept while it is missing)
	std::vector<int> missingHalves_, pendingHalves_;
	std::vector<std::string> slotData_, pendingData_; // patchMu_: module data kept for a module that is missing; a loaded state's
	uint32_t bypass_ = 0, pendingBypass_ = 0;         // bypassed slots (patchMu_ for writing)
	uint64_t faultReset_ = 0;                         // slots already started again after a bad value (worker)
	std::string bypassText_;                          // probeMu_
	int bypassCounter_ = 0;
	bool haveIds_ = false;
	int pickerPage_ = 1;
	std::mutex rackMu_, patchMu_, statusMu_;
	std::vector<Cable> cables_;
	std::vector<bool> chained_;
	std::vector<float> pushed_, want_;
	std::vector<std::atomic<uint8_t>> dirty_;
	std::atomic<bool> anyDirty_{false}, cablesDirty_{false}, quit_{false};
	std::atomic<unsigned> touchSeq_{0};
	unsigned lastSeq_ = 0;
	Gesture g_;
	int sel_ = -1, nextColour_ = 0, first_ = 0, pushes_ = 0, statusCounter_ = 0, logLines_ = 0;
	int colSlot_[NV] = {}, focusSlot_ = -1, focusBank_ = 0;
	std::atomic<int> qType_[lay::kQ] = {}, qCtl_[lay::kQ] = {}, prevTaps_{0}, nextTaps_{0};
	std::atomic<bool> namesDirty_{false}, resync_{false};
	std::atomic<unsigned> lamps_[NS] = {};
	std::atomic<int> clearTaps_{0}, clearModsTaps_{0}, undoTaps_{0}, redoTaps_{0}, rndPatchTaps_{0}, rndModuleTaps_{0};
	std::mt19937_64 rng_{std::random_device{}() ^ uint64_t(std::chrono::steady_clock::now().time_since_epoch().count())}; // Randomise's: never the same twice
	static constexpr long long kClearArmMs = 4000;
	long long clearArmedAt_ = 0;   // (worker thread) Clear modules was tapped once
	std::thread::id workerId_;
	float paceTokens_ = 0.f;
	long long paceAt_ = 0;
	bool bulk_ = false;   // a whole rack is being placed (a load): the screen is synced once, at the end
	long long lastDisplayMs_ = 0, lastBeat_ = 0, beatBlocks_ = 0;
	int stalled_ = 0;   // (worker thread) when the host was last asked to re-read the names; the log's heartbeat
	int displayCalls_ = 0, beatPushes_ = 0, beatCalls_ = 0;
	std::map<int, std::string> mdShown_;                      // the Modules page text last pushed for each label (worker thread only)
	std::atomic<long long> busyNs_{0}, frames_{0};            // the CPU readout: time spent in process() and frames rendered since last read
	std::string cpuText_;
	long long cpuAt_ = 0;
	int cpuCounter_ = 0;
	std::atomic<int> probe_{-1};                              // the jack being probed (a global jack number), or -1
	std::atomic<float> probeLast_{0.f}, probeMin_{1e9f}, probeMax_{-1e9f};
	std::atomic<bool> probeReset_{false};
	std::mutex probeMu_;
	std::string probeText_[4];
	long long probeAt_ = 0;
	int probeCounter_ = 0, probeShown_ = -2;
	std::vector<Hist> undo_, redo_;                          // patchMu_
	int undoOk_ = -1, redoOk_ = -1;                          // what the menu last showed
	std::atomic<unsigned> blocks_{0};
	unsigned releaseAt_ = 0;
	static constexpr int kTaps = cm::PresetUi::kButtons + cm::PresetUi::kKeys;
	cm::PresetUi presets_;
	std::atomic<unsigned> taps_[kTaps] = {};
	cm::ModulesUi modules_;                                  // the MODULES page (ModularMPC)
	std::atomic<unsigned> mdTaps_[cm::ModulesUi::kButtons] = {};
	long long mdLastTap_[cm::ModulesUi::kButtons] = {}, mdRefreshed_ = 0, mdLastMore_ = 0, mdLastFam_ = 0;
	std::atomic<unsigned> mdMore_{0};
	std::atomic<int> mdFamTaps_{0};
	int mdCounter_ = 0;
	long long lastTap_[kTaps] = {};
	std::atomic<bool> closeKeyboard_{false}, tellHost_{false};
	std::vector<Cable> pending_; // patchMu_: a loaded state's cables, until its modules are in
	bool havePending_ = false;
	std::vector<int> tell_;
	int presetCounter_ = 0;
	std::atomic<long long> loadingSince_{0};
	std::vector<std::atomic<long long>> tapAt_ = std::vector<std::atomic<long long>>(prm::kNum - prm::k_pr_sel); // when each list parameter was last tapped
	long long lastHeldLog_ = 0;
	std::atomic<int> loadFocus_{-1}, loadBank_{0};
	long long lastStep_[2] = {};
	std::vector<int> far_;
	float plugX_ = 0, plugY_ = 0, budget_ = 0;
	bool framesDirty_ = true, chainsDirty_ = true, heldDirty_ = true, pumping_ = false, statusDirty_ = true, tagging_ = false;
	int chunks_[lay::kColours] = {};
	int randNext_ = 2;
	uint32_t colourSeed_ = 0x2545F491u;                       // the Random cable colour (a fixed seed: a rack plays the same each time)
	long long t0_ = 0, lastPump_ = 0, lastHeld_ = 0;
	std::string status_ = pack::kName, logPath_, notice_;
	long long noticeUntil_ = 0;
	FILE *log_ = nullptr;
	std::thread worker_;
	double sr_ = 48000;
};

} // namespace

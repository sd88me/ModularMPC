// Conformance test for a pack's modules: everything about a module the rack relies on that a compiler cannot tell it.
//   conform [--dump] [--budget <percent of a core>]
// Build (sdk/tools/modcheck.py does this): g++ -std=c++17 -O2 -I core/src -I core/src/cm -I <pack>/src -DPACK_ADD=<function>
//        -DPACK_ENTRIES='"cm/entries.h"' sdk/tools/conform.cpp
// --dump prints the modules in the format core/tools/dump_modules.cpp does (what the cards check reads); otherwise the tests run and
// print PASS / WARN / FAIL lines and a summary; the exit status is the number of FAILs (0 = conformant).
// The rules each test enforces are in sdk/docs/CONTRACT.md; the numbers are the constants below.
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "cm/module.h"
#include "cm/registry.h"
#include PACK_ENTRIES

namespace {

// ---- the constants of the contract ------------------------------------------------------------------------------------------------
constexpr int kMaxControls = 32, kMaxJacks = 48, kMaxLamps = 16;  // what a card can hold in ModularMPC (core/tools/make_skin.py RACK)
constexpr size_t kMaxName = 24, kMaxDesc = 31, kMaxId = 40;       // a label, the picker's line (the MPC shows 31 characters), an id
constexpr double kHostRate = 48000;                               // the rack runs at the host's rate times oversample()
constexpr double kTypicalBound = 30, kExtremeBound = 100;         // volts: outputs with +-5 V in; with +-12 V in (finite, no blow-up)
constexpr double kWarnPercent = 1.0, kFailPercent = 5.0;          // CPU of one core per module at the PC's speed (SYS-100M's heaviest circuit model: 3.4)
constexpr double kDenormalRatio = 10;                             // silence after a burst may cost this much more per tick before it fails
const char *kCategories[] = {"oscillators", "filters", "amplifiers", "envelopes", "modulators", "utilities", "sequencers", "effects"};

int fails = 0, warns = 0, passes = 0;
double budgetFail = kFailPercent;

void report(bool ok, const std::string &module, const std::string &what, const std::string &detail = "", bool warnOnly = false)
{
	if (ok) {
		++passes;
		return;
	}
	if (warnOnly) {
		++warns;
		std::printf("WARN %-10s %s %s\n", module.c_str(), what.c_str(), detail.c_str());
	} else {
		++fails;
		std::printf("FAIL %-10s %s %s\n", module.c_str(), what.c_str(), detail.c_str());
	}
}

// A signal for every input: a fixed-seed noise-and-sine mix of a given peak, held by an output jack the inputs are patched to.
struct Source {
	cm::Jack jack;
	unsigned s = 12345;
	double phase = 0, peak = 5;
	Source()
	{
		jack.isOutput = true;
	}
	void tick()
	{
		s = s * 1664525u + 1013904223u;
		const double noise = (double(s >> 8) / double(1 << 24)) * 2 - 1;
		phase += 2 * 3.141592653589793 * 220.0 / (kHostRate * 2);
		jack.out = peak * (0.7 * std::sin(phase) + 0.3 * noise);
		jack.channels = 1;
	}
};

void patchEverything(cm::Module &m, Source &src)
{
	for (cm::Jack &j : m.jacks)
		if (!j.isOutput) {
			j.plugged = true;
			j.net = {&src.jack};
		}
}

struct Run {
	bool finite = true;
	double peak = 0;
	std::vector<double> trace; // the first output of the first output jack, for comparing runs
};

// n ticks; the outputs checked each tick (every voice of every output)
Run runTicks(cm::Module &m, Source *src, int n, bool record = false)
{
	Run r;
	cm::Bus bus;
	for (int i = 0; i < n; ++i) {
		if (src) src->tick();
		bus.cv = 0.4;
		bus.gate = (i / 2400) % 2 ? cm::kGate : cm::kGateLow;
		bus.trig = 0;
		m.tick(bus);
		for (const cm::Jack &j : m.jacks) {
			if (!j.isOutput) continue;
			const int ch = std::max(1, std::min(j.channels, cm::Jack::kVoices));
			for (int c = 0; c < ch; ++c) {
				const double v = j.voltage(c);
				if (!std::isfinite(v)) r.finite = false;
				else r.peak = std::max(r.peak, std::fabs(v));
			}
		}
		if (record)
			for (const cm::Jack &j : m.jacks)
				if (j.isOutput) {
					r.trace.push_back(j.out);
					break;
				}
	}
	return r;
}

std::unique_ptr<cm::Module> fresh(const cm::Entry &e, double fs, unsigned seed = 1)
{
	std::unique_ptr<cm::Module> m = e.make();
	m->seed(seed);
	m->prepare(fs);
	return m;
}

double rateOf(const cm::Module &m)
{
	const int os = m.oversample();
	return kHostRate * (os > 0 ? os : 2); // (0: the rack decides; judged at the circuit models' rate, the most expensive)
}

bool idValid(const std::string &id)
{
	if (id.empty() || id.size() > kMaxId) return false;
	size_t dots = 0;
	for (char c : id) {
		if (c == '.') ++dots;
		else if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-')) return false;
	}
	return dots == 1 && id.front() != '.' && id.back() != '.';
}

bool nameValid(const std::string &n)
{
	if (n.empty() || n.size() > kMaxName) return false;
	for (char c : n)
		if (c == '|' || (unsigned char)c < 32 || (unsigned char)c > 126) return false;
	return true; // (| separates the dump's fields; printable ASCII is what every font of the skin can draw)
}

void dump(const std::vector<cm::Entry> &reg)
{
	for (const cm::Entry &e : reg) {
		auto m = e.make();
		std::printf("MODULE %s\n", m->type());
		std::printf("I %s|%s|%s\n", e.id, e.categories, e.description);
		for (auto &j : m->jacks) std::printf("J %s|%d\n", j.name, int(j.isOutput));
		for (auto &c : m->controls) std::printf("C %s|%d|%g\n", c.name, c.steps, c.value);
		for (const char *l : m->lampNames) std::printf("L %s\n", l);
	}
}

// Which inputs hear only the first voice of a polyphonic cable? Right for a pitch or control voltage into a mono module, wrong for audio: the other notes
// of a chord are lost (use readSum, or readVoice in a polyphonic module). It cannot tell the two apart, so it says what it found: a NOTE, not a warning.
void polyphony(const cm::Entry &e, double fs)
{
	std::string deaf;
	const size_t jacks = e.make()->jacks.size();
	for (size_t ji = 0; ji < jacks; ++ji) {
		bool first = false, second = false;
		for (int setting = 0; setting < 3 && !second; ++setting) { // (controls as they come, then turned up, with and without the other inputs patched: something may be closed)
			auto outputs = [&](int voice) {
				auto m = fresh(e, fs);
				if (setting)
					for (cm::Control &c : m->controls) c.value = c.steps > 0 ? c.value : 0.8;
				Source other;
				if (setting != 2) patchEverything(*m, other);
				if (m->jacks[ji].isOutput) return std::vector<double>();
				Source sig;
				cm::Jack poly;
				poly.isOutput = true;
				poly.channels = 4;
				m->jacks[ji].plugged = true;
				m->jacks[ji].net = {&poly};
				std::vector<double> t;
				cm::Bus bus;
				bus.gate = cm::kGate;
				for (int i = 0; i < 9600; ++i) {
					other.tick();
					sig.tick();
					for (int v = 0; v < 4; ++v) poly.setVoltage(v, v == voice ? sig.jack.out : 0.0);
					m->tick(bus);
					if (i % 7 == 0)
						for (const cm::Jack &j : m->jacks)
							if (j.isOutput)
								for (int v = 0; v < std::min(j.channels, 4); ++v) t.push_back(j.voltage(v));
				}
				return t;
			};
			const std::vector<double> quiet = outputs(-1);
			first = first || outputs(0) != quiet;
			second = outputs(1) != quiet;
		}
		if (first && !second) deaf += (deaf.empty() ? "" : ", ") + std::string(e.make()->jacks[ji].name);
	}
	if (!deaf.empty()) std::printf("NOTE %-10s hears only voice 1 of a polyphonic cable on: %s (right for control voltages; for audio use readSum: CONTRACT 4)\n", e.id, deaf.c_str());
}

void testEntry(const cm::Entry &e, std::set<std::string> &ids, std::set<std::string> &types)
{
	const std::string id = e.id ? e.id : "";
	std::unique_ptr<cm::Module> probe = e.make();
	report(probe != nullptr, id, "make() returns a module");
	if (!probe) return;
	cm::Module &m = *probe;
	const std::string type = m.type();

	// ---- the entry ----------------------------------------------------------------------------------------------------------------
	report(idValid(id), id, "id is <series>.<module>: lowercase letters, digits, _ and -, one dot", "(got '" + id + "')");
	report(ids.insert(id).second, id, "id is unique in the pack");
	report(type == e.type, id, "type() equals the entry's type", "(" + type + " vs " + e.type + ")");
	report(types.insert(type).second, id, "type is unique in the pack", type);
	report(nameValid(type), id, "type name is 1-24 printable ASCII characters, no |", type);
	{
		std::string cats = e.categories ? e.categories : "", one;
		bool any = false, allKnown = true;
		for (size_t i = 0; i <= cats.size(); ++i) {
			if (i == cats.size() || cats[i] == ',') {
				if (!one.empty()) {
					any = true;
					bool known = false;
					for (const char *k : kCategories) known = known || one == k;
					allKnown = allKnown && known;
				}
				one.clear();
			} else if (cats[i] != ' ') {
				one += cats[i];
			}
		}
		report(any && allKnown, id, "categories are from the fixed list (comma separated)", "(got '" + cats + "')");
	}
	const std::string desc = e.description ? e.description : "";
	report(!desc.empty() && desc.size() <= kMaxDesc, id, "description is 1-31 characters", "(" + std::to_string(desc.size()) + ")");

	// ---- the interface ------------------------------------------------------------------------------------------------------------
	report(int(m.controls.size()) <= kMaxControls, id, "at most 32 controls", std::to_string(m.controls.size()));
	report(int(m.jacks.size()) <= kMaxJacks && !m.jacks.empty(), id, "between 1 and 48 jacks", std::to_string(m.jacks.size()));
	report(int(m.lampNames.size()) <= kMaxLamps, id, "at most 16 lamps", std::to_string(m.lampNames.size()));
	{
		std::set<std::string> seen;
		bool uniq = true, valid = true;
		for (auto &j : m.jacks) {
			uniq = uniq && seen.insert(j.name).second;
			valid = valid && nameValid(j.name);
		}
		report(uniq, id, "jack names are unique");
		report(valid, id, "jack names are 1-24 printable ASCII characters, no |");
		seen.clear();
		uniq = valid = true;
		for (auto &c : m.controls) {
			uniq = uniq && seen.insert(c.name).second;
			valid = valid && nameValid(c.name);
		}
		report(uniq, id, "control names are unique");
		report(valid, id, "control names are 1-24 printable ASCII characters, no |");
		bool hasOut = false;
		for (auto &j : m.jacks) hasOut = hasOut || j.isOutput;
		bool hasIn = false;
		for (auto &j : m.jacks) hasIn = hasIn || !j.isOutput;
		report(hasOut || hasIn, id, "has jacks");
	}
	{
		bool ok = true;
		std::string bad;
		for (auto &c : m.controls) {
			if (c.steps == 1 || c.steps < 0 || c.steps > 64) { ok = false; bad = std::string(c.name) + " steps"; }
			else if (c.steps == 0 && !(c.value >= 0 && c.value <= 1)) { ok = false; bad = std::string(c.name) + " default outside 0..1"; }
			else if (c.steps > 0 && !(c.value >= 0 && c.value < c.steps && c.value == std::floor(c.value))) { ok = false; bad = std::string(c.name) + " default is not a position"; }
		}
		report(ok, id, "controls: continuous 0..1 or 2-64 positions, defaults inside", bad);
	}
	{
		bool ok = true;
		for (auto &l : m.links)
			for (int j : l) ok = ok && j >= 0 && j < int(m.jacks.size());
		report(ok, id, "links name existing jacks");
	}
	report(m.oversample() >= 0 && m.oversample() <= 4, id, "oversample() is 0 (no say), 1, 2, 3 or 4");

	// ---- behaviour: nothing wrong comes out, whatever is done ----------------------------------------------------------------------
	const double fs = rateOf(m);
	{
		auto a = fresh(e, fs);
		Run r = runTicks(*a, nullptr, int(fs));
		report(r.finite, id, "one second with nothing patched: every output finite");
		report(r.peak <= kTypicalBound, id, "...and within +-30 V", "(peak " + std::to_string(r.peak) + ")");
	}
	{
		auto a = fresh(e, fs);
		Source src;
		patchEverything(*a, src);
		Run r = runTicks(*a, &src, int(fs));
		report(r.finite, id, "one second with every input patched to +-5 V audio: finite");
		report(r.peak <= kTypicalBound, id, "...and within +-30 V", "(peak " + std::to_string(r.peak) + ")");
	}
	{
		auto a = fresh(e, fs);
		Source src;
		src.peak = 12;
		patchEverything(*a, src);
		Run r = runTicks(*a, &src, int(fs / 2));
		report(r.finite, id, "every input at +-12 V: finite");
		report(r.peak <= kExtremeBound, id, "...and no blow-up past 100 V", "(peak " + std::to_string(r.peak) + ")");
	}
	{
		bool finite = true, bounded = true;
		std::string where;
		auto a = fresh(e, fs);
		Source src;
		patchEverything(*a, src);
		for (size_t ci = 0; ci < a->controls.size(); ++ci) {
			const cm::Control &c0 = a->controls[ci];
			std::vector<double> values;
			if (c0.steps > 0) for (int p = 0; p < c0.steps; ++p) values.push_back(p);
			else values = {0.0, 0.5, 1.0};
			const double keep = c0.value;
			for (double v : values) {
				a->controls[ci].value = v;
				Run r = runTicks(*a, &src, 4800);
				if (!r.finite) { finite = false; where = std::string(c0.name) + "=" + std::to_string(v); }
				if (r.peak > kExtremeBound) { bounded = false; where = std::string(c0.name) + "=" + std::to_string(v); }
			}
			a->controls[ci].value = keep;
		}
		report(finite, id, "every control at its ends and every switch position: finite", where);
		report(bounded, id, "...and bounded", where);
	}
	{ // at other sample rates
		bool ok = true;
		for (double r : {44100.0, 96000.0, 192000.0}) {
			auto a = fresh(e, r);
			Source src;
			patchEverything(*a, src);
			Run run = runTicks(*a, &src, int(r / 4));
			ok = ok && run.finite && run.peak <= kExtremeBound;
		}
		report(ok, id, "prepare() at 44.1, 96 and 192 kHz: finite and bounded");
	}

	// ---- repeatability: a patch must sound the same each time it is loaded -------------------------------------------------------
	{
		auto a = fresh(e, fs), b = fresh(e, fs);
		Source sa, sb;
		patchEverything(*a, sa);
		patchEverything(*b, sb);
		Run ra = runTicks(*a, &sa, 6000, true), rb = runTicks(*b, &sb, 6000, true);
		report(ra.trace == rb.trace, id, "two modules built alike, seeded alike, fed alike give the same signal");
	}
	{
		auto a = fresh(e, fs), b = fresh(e, fs);
		Source sa, sc;
		patchEverything(*a, sa);
		patchEverything(*b, sc);
		runTicks(*a, &sa, 9000); // use it, then prepare() again: it must be as new
		a->seed(1);
		a->prepare(fs);
		Source sa2;
		patchEverything(*a, sa2);
		Run ra = runTicks(*a, &sa2, 6000, true), rb = runTicks(*b, &sc, 6000, true);
		report(ra.trace == rb.trace, id, "prepare() resets everything (a used module equals a new one)");
	}

	polyphony(e, fs);

	// ---- lamps ------------------------------------------------------------------------------------------------------------------
	{
		auto a = fresh(e, fs);
		Source src;
		patchEverything(*a, src);
		bool ok = true;
		for (int i = 0; i < 4800; ++i) {
			src.tick();
			cm::Bus bus;
			a->tick(bus);
			const unsigned l = a->lamps();
			if (a->lampNames.empty() ? l != 0 : (l >> a->lampNames.size()) != 0) ok = false;
		}
		report(ok, id, "lamps() sets only the bits of the lamps it names");
	}

	// ---- cost ------------------------------------------------------------------------------------------------------------------
	{
		auto a = fresh(e, fs);
		Source src;
		patchEverything(*a, src);
		runTicks(*a, &src, 4800); // warm
		const int n = int(fs / 4);
		cm::Bus bus;
		auto t0 = std::chrono::steady_clock::now();
		for (int i = 0; i < n; ++i) {
			src.tick();
			a->tick(bus);
		}
		const double ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count() / n;
		const double pct = ns * fs / 1e9 * 100;
		char buf[96];
		std::snprintf(buf, sizeof buf, "(%.0f ns a tick = %.2f %% of a core at %.0f kHz)", ns, pct, fs / 1000);
		report(pct <= budgetFail, id, "CPU within the budget (default 5 % of a core)", buf);
		report(pct <= kWarnPercent, id, "CPU under 1 % of a core (24 of them fill a rack)", buf, true);

		// denormals: after a loud burst, silence must not be slower than the burst
		auto b = fresh(e, fs);
		Source loud;
		loud.peak = 8;
		patchEverything(*b, loud);
		runTicks(*b, &loud, 9600);
		loud.peak = 0;
		loud.jack.out = 0;
		const int tail = 48000; // the burst's decay and then silence, timed over the last quarter of the tail
		for (int i = 0; i < tail; ++i) { loud.tick(); b->tick(bus); }
		auto s0 = std::chrono::steady_clock::now();
		for (int i = 0; i < tail / 4; ++i) { loud.tick(); b->tick(bus); }
		const double silent = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - s0).count() / (tail / 4);
		std::snprintf(buf, sizeof buf, "(%.0f ns a tick in silence against %.0f ns)", silent, ns);
		report(silent <= std::max(ns, 20.0) * kDenormalRatio, id, "silence after a burst costs no more than 10x (denormals: flush or add a tiny offset)", buf);
	}
}

} // namespace

int main(int argc, char **argv)
{
	bool doDump = false;
	for (int i = 1; i < argc; ++i) {
		if (!std::strcmp(argv[i], "--dump")) doDump = true;
		else if (!std::strcmp(argv[i], "--budget") && i + 1 < argc) budgetFail = std::atof(argv[++i]);
	}
	std::vector<cm::Entry> reg;
	cm::PACK_ADD(reg);
	if (doDump) {
		dump(reg);
		return 0;
	}
	std::set<std::string> ids, types;
	if (reg.empty()) report(false, "(pack)", "the pack lists at least one module");
	for (const cm::Entry &e : reg) testEntry(e, ids, types);
	std::printf("conform: %zu modules, %d checks passed, %d warnings, %d failures\n", reg.size(), passes, warns, fails);
	return fails > 125 ? 125 : fails;
}

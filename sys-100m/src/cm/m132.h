// Module 132: two CV / audio mixers and a voltage processor (Service Notes p.7; docs/circuit.md). Each mixer: four inputs through
// 100k B pots and 100k into IC1 (100k, 22 pF): INV OUT; IC1's second half (100k / 100k) inverts it again: NON INV OUT. Inputs 3 and 4
// are normalled to the fixed +10 V and -10 V, so with nothing plugged their sliders are offsets. Voltage processor: the references
// (IC3 / IC4, trimmed to +-10 V) across the +10 V and -10 V sliders (100k B), buffered: +10V and -10V outputs (0..+10, 0..-10 V).
#pragma once

#include <algorithm>

#include <deque>
#include <string>

#include "module.h"
#include "parts.h"

namespace cm {

class Module132 : public Module {
public:
	enum { kIn1, kIn2, kIn3, kIn4, kInv1, kInv2, kNon1, kNon2, kJacks };
	enum { kPlus10 = 2 * kJacks, kMinus10 };
	enum { cIn1, cIn2, cIn3, cIn4, kControls };
	enum { cPlus10 = 2 * kControls, cMinus10 };
	static int jackB(int j) { return kJacks + j; }
	static int controlB(int c) { return kControls + c; }

	static constexpr double kRef = 10.0;

	// n = 1: the single version: one mixer (its inputs 3 and 4 still offer the +-10 V offsets), no voltage processor
	explicit Module132(int count = 2) : m_n(count)
	{
		for (int mixer = 0; mixer < m_n; ++mixer) {
			const char *m = mixer ? "2" : "1";
			const std::string p = std::string("MIXER ") + m + " ";
			for (const char *n : {"SIG IN 1", "SIG IN 2", "SIG IN 3", "SIG IN 4"})
				addInName(p + n);
			for (const char *n : {"INV OUT 1", "INV OUT 2", "NON INV OUT 1", "NON INV OUT 2"})
				addOutName(p + n);
		}
		if (m_n == 2) {
			addOut("+10V");
			addOut("-10V");
		}
		for (int mixer = 0; mixer < m_n; ++mixer)
			for (const char *n : {"LEVEL 1", "LEVEL 2", "LEVEL 3", "LEVEL 4"})
				addControlName(std::string("MIXER ") + (mixer ? "2" : "1") + " " + n, 0);
		if (m_n == 2) {
			addControl("+10V", 0);
			addControl("-10V", 0);
		}
	}
	const char *type() const override { return m_n == 2 ? "132" : "132S"; }

	void prepare(double fs) override { m_c.prepare(fs); }

	void tick(const Bus &) override
	{
		m_c.tick(controls);
		for (int n = 0; n < m_n; ++n) {
			const int j = n * kJacks, k = n * kControls;
			int voices = 1; // polyphonic: each voice is mixed by itself (it is as often pitch voltages as audio)
			for (int in = 0; in < 4; ++in) voices = std::max(voices, jacks[size_t(j + kIn1 + in)].netChannels());
			for (int o : {kInv1, kInv2, kNon1, kNon2}) jacks[size_t(j + o)].channels = voices;
			for (int v = 0; v < voices; ++v) {
				double i = 0;
				for (int in = 0; in < 4; ++in) {
					const double normal = in == 2 ? kRef : in == 3 ? -kRef : 0.0;
					i += potCurrent(jacks[size_t(j + kIn1 + in)].readVoice(v, normal), m_c.lin(k + cIn1 + in), 100e3, 100e3);
				}
				const double inv = rail(-100e3 * i), non = rail(-inv);
				for (int o : {kInv1, kInv2}) jacks[size_t(j + o)].setVoltage(v, inv);
				for (int o : {kNon1, kNon2}) jacks[size_t(j + o)].setVoltage(v, non);
			}
		}
		if (m_n == 2) {
			jacks[kPlus10].out = kRef * m_c.lin(cPlus10);
			jacks[kMinus10].out = -kRef * m_c.lin(cMinus10);
		}
	}

private:
	static double rail(double v) { return opRail(v); }
	// names built at run time stay alive in the module
	void addInName(const std::string &n) { m_names.push_back(n); addIn(m_names.back().c_str()); }
	void addOutName(const std::string &n) { m_names.push_back(n); addOut(m_names.back().c_str()); }
	void addControlName(const std::string &n, double v) { m_names.push_back(n); addControl(m_names.back().c_str(), v); }
	std::deque<std::string> m_names;
	int m_n;
	Smoothed m_c;
};

} // namespace cm

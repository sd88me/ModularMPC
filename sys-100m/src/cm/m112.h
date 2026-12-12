// Module 112: two VCOs (Service Notes p.3; docs/circuit.md). Each: MOD IN 1 (normalled to the keyboard CV bus), 2, 3; EXT PW MOD
// with its own slider beside MANUAL; VCO OUT 1 / 2; SYNC OUT (the pulse), SYNC IN with WEAK / STRONG.
#pragma once

#include "module.h"
#include "parts.h"
#include "vco110.h"

namespace cm {

class Module112 : public Module {
public:
	enum { kPwIn, kOut1, kOut2, kSyncOut, kSyncIn, kMod1, kMod2, kMod3, kJacks };
	enum { cPwDepth, cManual, cWave, cRange, cSync, cPitch, cMod1, cMod2, cMod3, kControls };
	static int jackB(int j) { return kJacks + j; }
	static int controlB(int c) { return kControls + c; }

	// n = 1: the single version (the first half alone, half the rack space)
	explicit Module112(int count = 2) : m_n(count)
	{
		for (int half = 0; half < m_n; ++half) {
			const Names &n = half ? kB : kA;
			addIn(n.j[0]);
			addOut(n.j[1]);
			addOut(n.j[2]);
			addOut(n.j[3]);
			addIn(n.j[4]);
			addIn(n.j[5]);
			addIn(n.j[6]);
			addIn(n.j[7]);
			addControl(n.c[0], 0);
			addControl(n.c[1], 0);
			addControl(n.c[2], 1, 3); // triangle, saw, pulse
			addControl(n.c[3], 2, 5); // 32' .. 2'
			addControl(n.c[4], 1, 2); // 0 WEAK, 1 STRONG
			addControl(n.c[5], 0.5);
			addControl(n.c[6], 1);
			addControl(n.c[7], 0);
			addControl(n.c[8], 0);
			tuningControls({n.c[3], n.c[5]});
		}
	}
	const char *type() const override { return m_n == 2 ? "112" : "112S"; }

	void prepare(double fs) override
	{
		m_fs = fs;
		m_c.prepare(fs);
		m_edge = std::exp(-1 / (100e3 * 100e-12 * fs)); // C4 100 pF into R30 100k
		for (Osc &o : m_o) {
			o = Osc();
			o.vco.reset();
		}
	}

	void tick(const Bus &bus) override
	{
		m_c.tick(controls);
		for (int n = 0; n < m_n; ++n) {
			Osc &o = m_o[n];
			const int j = n * kJacks, k = n * kControls;
			const double mod = potCurrent(jacks[size_t(j + kMod1)].read(bus.cv), m_c.log(k + cMod1), 100e3, 100e3) +
			                   potCurrent(jacks[size_t(j + kMod2)].read(), m_c.log(k + cMod2), 100e3, 100e3) +
			                   potCurrent(jacks[size_t(j + kMod3)].read(), m_c.log(k + cMod3), 100e3, 100e3);
			const double hz = o.pitch.hz(mod, int(c(k + cRange)), m_c.lin(k + cPitch));
			const double iPw = potCurrent(kPwMax, m_c.lin(k + cManual), 100e3, 220e3) +
			                   potCurrent(jacks[size_t(j + kPwIn)].read(), m_c.lin(k + cPwDepth), 100e3, 220e3);
			const double duty = std::clamp(0.5 - iPw * 47e3 / Vco110::kSawPk, 0.0, 1.0);
			// SYNC IN: only a fast rising edge gets through C4 to Q4's base
			const double x = jacks[size_t(j + kSyncIn)].read();
			o.edge = m_edge * (o.edge + x - o.last);
			double at = -1;
			if (o.armed && o.edge > 0.65) {
				o.armed = false;
				at = (o.last < 2.5 && x >= 2.5) ? (2.5 - o.last) / (x - o.last) : 0.5;
			} else if (o.edge < 0.3)
				o.armed = true;
			o.last = x;
			const Vco110::Waves w = o.vco.tick(hz / m_fs, duty, at, c(k + cSync) > 0.5 ? Vco110::kSyncStrong : Vco110::kSyncWeak);
			const int wave = int(c(k + cWave));
			jacks[size_t(j + kOut1)].out = jacks[size_t(j + kOut2)].out = wave == 0 ? w.tri : wave == 1 ? w.saw : w.pulse;
			jacks[size_t(j + kSyncOut)].out = w.pulse;
		}
	}

private:
	static constexpr double kPwMax = 9.36;
	struct Names {
		const char *j[8], *c[9];
	};
	static constexpr Names kA = {{"A EXT PW MOD", "A VCO OUT 1", "A VCO OUT 2", "A SYNC OUT", "A SYNC IN", "A MOD IN 1", "A MOD IN 2", "A MOD IN 3"},
	                             {"A EXT PW", "A MANUAL PW", "A WAVE", "A RANGE", "A SYNC", "A PITCH", "A MOD 1", "A MOD 2", "A MOD 3"}};
	static constexpr Names kB = {{"B EXT PW MOD", "B VCO OUT 1", "B VCO OUT 2", "B SYNC OUT", "B SYNC IN", "B MOD IN 1", "B MOD IN 2", "B MOD IN 3"},
	                             {"B EXT PW", "B MANUAL PW", "B WAVE", "B RANGE", "B SYNC", "B PITCH", "B MOD 1", "B MOD 2", "B MOD 3"}};
	struct Osc {
		Vco110 vco;
		VcoPitch pitch;
		double edge = 0, last = 0;
		bool armed = true;
	};
	int m_n;
	double m_fs = 96000, m_edge = 0;
	Smoothed m_c;
	Osc m_o[2];
};

} // namespace cm

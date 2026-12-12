// Module 130: two VCAs (Service Notes p.5; docs/circuit.md): the 110's VCA board twice, with three SIG INs, three MOD INs, INITIAL
// GAIN and LINEAR / EXPONENTIAL (10 dB per volt) each. No normals.
#pragma once

#include "module.h"
#include "parts.h"

namespace cm {

class Module130 : public Module {
public:
	enum { kSig1, kSig2, kSig3, kHigh, kLow, kMod1, kMod2, kMod3, kJacks };
	enum { cSig1, cSig2, cSig3, cGain, cCurve, cMod1, cMod2, cMod3, kControls };
	enum { kLinear, kExponential };
	static int jackB(int j) { return kJacks + j; }
	static int controlB(int c) { return kControls + c; }

	// n = 1: the single version (the first half alone, half the rack space)
	explicit Module130(int count = 2) : m_n(count)
	{
		for (int half = 0; half < m_n; ++half) {
			const Names &n = half ? kB : kA;
			addIn(n.j[0]);
			addIn(n.j[1]);
			addIn(n.j[2]);
			addOut(n.j[3]);
			addOut(n.j[4]);
			addIn(n.j[5]);
			addIn(n.j[6]);
			addIn(n.j[7]);
			addControl(n.c[0], 0.9);
			addControl(n.c[1], 0);
			addControl(n.c[2], 0);
			addControl(n.c[3], 0);
			addControl(n.c[4], kLinear, 2);
			addControl(n.c[5], 0.7);
			addControl(n.c[6], 0);
			addControl(n.c[7], 0);
			through(n.j[0], n.j[3]); // (bypassed: the first signal input to both outputs)
			through(n.j[0], n.j[4]);
		}
		addLamps({"A LED G", "A LED R"});
		if (m_n == 2)
			addLamps({"B LED G", "B LED R"});
	}
	const char *type() const override { return m_n == 2 ? "130" : "130S"; }

	unsigned lamps() const override { return m_lamp[0].bits() | (m_n == 2 ? m_lamp[1].bits() << 2 : 0u); }

	void prepare(double fs) override
	{
		for (SignalLamps &l : m_lamp)
			l.prepare(fs);
		m_c.prepare(fs);
		for (VcaBoard &a : m_a)
			a.prepare(fs);
	}

	void tick(const Bus &) override
	{
		m_c.tick(controls);
		for (int n = 0; n < m_n; ++n) {
			const int j = n * kJacks, k = n * kControls;
			double sig = 0, cv = potCurrent(15.0, m_c.lin(k + cGain), 100e3, 150e3);
			for (int i = 0; i < 3; ++i) {
				sig += potCurrent(jacks[size_t(j + kSig1 + i)].readSum(), m_c.log(k + cSig1 + i), 100e3, 180e3);
				cv += potCurrent(jacks[size_t(j + kMod1 + i)].read(), m_c.lin(k + cMod1 + i), 100e3, 100e3);
			}
			const double high = m_a[n].tick(sig, cv, c(k + cCurve) > 0.5);
			jacks[size_t(j + kHigh)].out = high;
			jacks[size_t(j + kLow)].out = high * VcaBoard::kLow;
			m_lamp[n].tick(high);
		}
	}

private:
	struct Names {
		const char *j[8], *c[8];
	};
	static constexpr Names kA = {{"A SIG IN 1", "A SIG IN 2", "A SIG IN 3", "A VCA OUT HIGH", "A VCA OUT LOW", "A MOD IN 1", "A MOD IN 2", "A MOD IN 3"},
	                             {"A SIG 1", "A SIG 2", "A SIG 3", "A INITIAL GAIN", "A CURVE", "A MOD 1", "A MOD 2", "A MOD 3"}};
	static constexpr Names kB = {{"B SIG IN 1", "B SIG IN 2", "B SIG IN 3", "B VCA OUT HIGH", "B VCA OUT LOW", "B MOD IN 1", "B MOD IN 2", "B MOD IN 3"},
	                             {"B SIG 1", "B SIG 2", "B SIG 3", "B INITIAL GAIN", "B CURVE", "B MOD 1", "B MOD 2", "B MOD 3"}};
	int m_n;
	Smoothed m_c;
	VcaBoard m_a[2];
	SignalLamps m_lamp[2];
};

} // namespace cm

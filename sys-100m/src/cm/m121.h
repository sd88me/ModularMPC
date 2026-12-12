// Module 121: two VCFs (Service Notes p.4; docs/circuit.md): the 110's filter board twice, with three SIG INs, a fixed HPF switch
// (off / 1 / 2 / 5 kHz) and three MOD INs (1 normalled to the keyboard CV bus) each.
#pragma once

#include "module.h"
#include "parts.h"

namespace cm {

class Module121 : public Module {
public:
	enum { kSig1, kSig2, kSig3, kOut1, kOut2, kMod1, kMod2, kMod3, kJacks };
	enum { cSig1, cSig2, cSig3, cHpf, cCutoff, cRes, cMod1, cMod2, cMod3, kControls };
	static int jackB(int j) { return kJacks + j; }
	static int controlB(int c) { return kControls + c; }

	// n = 1: the single version (the first half alone, half the rack space)
	explicit Module121(int count = 2) : m_n(count)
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
			addControl(n.c[0], 0.85);
			addControl(n.c[1], 0);
			addControl(n.c[2], 0);
			addControl(n.c[3], 0, 4);
			addControl(n.c[4], 0.7);
			addControl(n.c[5], 0);
			addControl(n.c[6], 0.5);
			addControl(n.c[7], 0);
			addControl(n.c[8], 0);
			through(n.j[0], n.j[3]); // (bypassed: the first signal input to both outputs)
			through(n.j[0], n.j[4]);
		}
		addLamps({"A LED G", "A LED R"});
		if (m_n == 2)
			addLamps({"B LED G", "B LED R"});
	}
	const char *type() const override { return m_n == 2 ? "121" : "121S"; }

	unsigned lamps() const override { return m_lamp[0].bits() | (m_n == 2 ? m_lamp[1].bits() << 2 : 0u); }

	void prepare(double fs) override
	{
		for (SignalLamps &l : m_lamp)
			l.prepare(fs);
		m_c.prepare(fs);
		for (VcfBoard &f : m_f)
			f.prepare(fs);
	}

	void tick(const Bus &bus) override
	{
		m_c.tick(controls);
		for (int n = 0; n < m_n; ++n) {
			const int j = n * kJacks, k = n * kControls;
			double sig = 0;
			for (int i = 0; i < 3; ++i)
				sig += potCurrent(jacks[size_t(j + kSig1 + i)].readSum(), m_c.log(k + cSig1 + i), 100e3, 100e3);
			const double cut = potCurrent(jacks[size_t(j + kMod1)].read(bus.cv), m_c.lin(k + cMod1), 100e3, 100e3) +
			                   potCurrent(jacks[size_t(j + kMod2)].read(), m_c.lin(k + cMod2), 100e3, 100e3) +
			                   potCurrent(jacks[size_t(j + kMod3)].read(), m_c.lin(k + cMod3), 100e3, 100e3) +
			                   potCurrent(15.0, m_c.lin(k + cCutoff), 100e3, 150e3);
			m_f[n].setHpf(int(c(k + cHpf)));
			jacks[size_t(j + kOut1)].out = jacks[size_t(j + kOut2)].out = m_f[n].tick(sig, cut, m_c.lin(k + cRes));
			m_lamp[n].tick(jacks[size_t(j + kOut1)].out);
		}
	}

private:
	struct Names {
		const char *j[8], *c[9];
	};
	static constexpr Names kA = {{"A SIG IN 1", "A SIG IN 2", "A SIG IN 3", "A VCF OUT 1", "A VCF OUT 2", "A MOD IN 1", "A MOD IN 2", "A MOD IN 3"},
	                             {"A SIG 1", "A SIG 2", "A SIG 3", "A HPF", "A CUTOFF", "A RES", "A MOD 1", "A MOD 2", "A MOD 3"}};
	static constexpr Names kB = {{"B SIG IN 1", "B SIG IN 2", "B SIG IN 3", "B VCF OUT 1", "B VCF OUT 2", "B MOD IN 1", "B MOD IN 2", "B MOD IN 3"},
	                             {"B SIG 1", "B SIG 2", "B SIG 3", "B HPF", "B CUTOFF", "B RES", "B MOD 1", "B MOD 2", "B MOD 3"}};
	int m_n;
	Smoothed m_c;
	VcfBoard m_f[2];
	SignalLamps m_lamp[2];
};

} // namespace cm

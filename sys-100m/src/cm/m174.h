// Module 174: four-band parametric equaliser (165/173/174 Service Notes p.6-7; docs/circuit.md). The input summer, then per band a
// state-variable ("biquadratic") filter whose band-pass output is added (BOOST, +12 dB) or subtracted (CUT, -12 dB) by its LEVEL
// slider; FREQUENCY knobs over 20-200 Hz, 100 Hz-1 kHz, 500 Hz-5 kHz, 2-20 kHz; BAND WIDTH sliders (Q 0.5 .. 8: the range is not
// printed, assumed). EQ / BYPASS switch. Unity gain, OUT 1 and OUT 2.
#pragma once

#include "module.h"
#include "parts.h"

namespace cm {

class Module174 : public Module {
public:
	enum { kIn, kOut1, kOut2 };
	enum { cLevel1, cLevel2, cLevel3, cLevel4, cWidth1, cWidth2, cWidth3, cWidth4, cFreq1, cFreq2, cFreq3, cFreq4, cEq };

	Module174()
	{
		addIn("IN");
		addOut("OUT 1");
		addOut("OUT 2");
		for (const char *n : {"LEVEL 1", "LEVEL 2", "LEVEL 3", "LEVEL 4"})
			addControl(n, 0.5);
		for (const char *n : {"BAND WIDTH 1", "BAND WIDTH 2", "BAND WIDTH 3", "BAND WIDTH 4"})
			addControl(n, 0.5);
		for (const char *n : {"FREQUENCY 1", "FREQUENCY 2", "FREQUENCY 3", "FREQUENCY 4"})
			addControl(n, 0.5);
		addControl("EQ", 1, 2); // 0 BYPASS, 1 EQ
		addLamps({"OVER LED", "NORMAL LED"});
		through("IN", "OUT 1");
		through("IN", "OUT 2");
	}
	const char *type() const override { return "174"; }

	void prepare(double fs) override
	{
		m_fs = fs;
		m_lamp.prepare(fs);
		m_c.prepare(fs);
		for (Band &b : m_b)
			b = Band();
	}

	unsigned lamps() const override { const unsigned b = m_lamp.bits(); return (b & 2u ? 1u : 0u) | (b & 1u ? 2u : 0u); } // OVER, NORMAL

	void tick(const Bus &) override
	{
		m_c.tick(controls);
		const double x = jacks[kIn].readSum();
		double y = x;
		if (c(cEq) > 0.5) {
			static constexpr double lo[4] = {20, 100, 500, 2000};
			for (int i = 0; i < 4; ++i) {
				Band &b = m_b[i];
				const double hz = lo[i] * std::pow(10.0, m_c.lin(cFreq1 + i));
				const double q = 0.5 * std::pow(16.0, m_c.lin(cWidth1 + i)); // top of BAND WIDTH: narrowest (assumed)
				if (hz != b.hz || q != b.q) {
					b.hz = hz;
					b.q = q;
					b.g = std::tan(M_PI * std::min(hz, 0.45 * m_fs) / m_fs);
					b.k = 1 / q;
				}
				// TPT state-variable band-pass (unity gain at the centre)
				const double hp = (x - (b.k + b.g) * b.s1 - b.s2) / (1 + b.g * (b.k + b.g));
				const double v1 = b.g * hp, bp = v1 + b.s1;
				b.s1 = bp + v1;
				const double v2 = b.g * bp, lp = v2 + b.s2;
				b.s2 = lp + v2;
				const double band = b.k * bp;
				const double l = 2 * m_c.lin(cLevel1 + i) - 1; // -1 cut .. +1 boost
				y += l >= 0 ? 3.0 * l * band : 0.75 * l * band;
			}
			// cut is applied in the summer's feedback on the hardware; as a parallel subtraction it reaches -12 dB at the centre
		}
		jacks[kOut1].out = jacks[kOut2].out = opRail(y);
		m_lamp.tick(opRail(y));
	}

private:
	SignalLamps m_lamp;
	struct Band {
		double hz = -1, q = -1, g = 0, k = 1, s1 = 0, s2 = 0;
	};
	double m_fs = 96000;
	Smoothed m_c;
	Band m_b[4];
};

} // namespace cm

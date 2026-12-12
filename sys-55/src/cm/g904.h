// 904A / 904B: the voltage-controlled low-pass and high-pass filters (Service Manual fig. 11, 12). docs/circuit.md.
// Four transistor-pair integrators in a ladder, 24 dB per octave, with REGENERATION feeding the output back to the input.
// FIXED CONTROL VOLTAGE (-6 .. +6 V) and three CONTROL INPUTS add, one octave per volt. RANGE picks the integrator capacitors
// (1.2, 0.3, 0.075 uF); the manual's test gives the -3 dB point with no regeneration and 0 V: 60-80, 260-340, 1.0-1.3 kHz.
// A ladder of four equal poles is 3 dB down at 0.435 of the pole frequency, which sets the pole frequency from those.
// 904B: the high-pass, two ranges (see kHpRefHz).
// Regeneration 0..10 -> feedback 0..5.33; the ladder rings by itself from feedback 4 (the manual: threshold between 7 and 8).
// Each stage saturates like a tanh (the transistor pairs; limiting at 10 V); the loop is solved with the previous output (one sample of delay), as Huovilainen's.
#pragma once

#include <algorithm>
#include <cmath>

#include "module.h"

namespace cm {

class G904 : public Module {
public:
	enum { kIn, kCv1, kCv2, kCv3, kOut };
	enum { cRange, cFixed, cRegen };
	static constexpr double kRefHz[3] = {70.0, 300.0, 1150.0}; // 904A: -3 dB points at range 1..3, 0 V, no regeneration
	// 904B: two ranges (functional description): LOW covers 4 Hz .. 20 kHz over the fixed control voltage's 12 octaves, so 0 V is
	// 4 Hz x 2^6 = 256 Hz; HIGH is 1 1/2 octaves above
	static constexpr double kHpRefHz[2] = {256.0, 724.1};

	explicit G904(bool highPass = false) : m_hp(highPass)
	{
		addIn("SIGNAL IN");
		addIn("CONTROL IN 1");
		addIn("CONTROL IN 2");
		addIn("CONTROL IN 3");
		addOut(highPass ? "HIGH PASS OUT" : "LOW PASS OUT");
		addControl("RANGE", highPass ? 0 : 1, highPass ? 2 : 3);
		addControl("FIXED CONTROL VOLTAGE", 0.5);
		addControl("REGENERATION", 0);
		through("SIGNAL IN", highPass ? "HIGH PASS OUT" : "LOW PASS OUT");
	}
	const char *type() const override { return m_hp ? "904B" : "904A"; }
	void prepare(double fs) override
	{
		m_fs = fs;
		for (double &s : m_y) s = 0;
		for (double &s : m_x) s = 0;
		m_last = 0;
	}
	// the pole frequency for a control voltage sum (V), for tests
	// (a low-pass of four equal poles is 3 dB down at 0.435 of the pole frequency; a high-pass at 1 / 0.435 of it)
	static double poleHz(int range, double volts, bool highPass = false)
	{
		return highPass ? kHpRefHz[std::clamp(range, 0, 1)] * 0.435 * std::exp2(volts) : kRefHz[std::clamp(range, 0, 2)] / 0.435 * std::exp2(volts);
	}

	void tick(const Bus &) override
	{
		const double volts = (c(cFixed) - 0.5) * 12.0 + jacks[kCv1].read() + jacks[kCv2].read() + jacks[kCv3].read();
		const double fc = std::min(poleHz(int(c(cRange)), std::clamp(volts, -12.0, 12.0), m_hp), 0.40 * m_fs);
		const double g = 1 - std::exp(-2 * M_PI * fc / m_fs);
		const double k = 4.0 * (c(cRegen) * 10.0) / 7.5; // (the knob is 0 .. 10 on the panel)
		const double in = std::clamp(jacks[kIn].readSum(), -30.0, 30.0) * 0.2; // 5 V = 1 in the ladder
		double y;
		if (!m_hp) {
			const double u = sat(in - k * m_last);
			m_x[0] = u;
			for (int i = 0; i < 4; ++i) {
				m_y[i] += g * (m_x[i] - sat(m_y[i]));
				if (i < 3) m_x[i + 1] = sat(m_y[i]);
			}
			y = m_y[3];
		} else { // the high-pass: the same stages, each taking away what its low-pass keeps
			double s = sat(in - k * m_last);
			for (int i = 0; i < 4; ++i) {
				m_y[i] += g * (s - m_y[i]);
				s = s - m_y[i];
			}
			y = s;
		}
		m_last = y;
		jacks[kOut].out = 5.0 * y;
	}

private:
	// a transistor pair's tanh, scaled so that it limits at +-10 V (2 units of 5 V): gentle for signals of a few volts
	static double sat(double x) { return 2.0 * std::tanh(0.5 * x); }
	bool m_hp;
	double m_fs = 96000, m_y[4] = {}, m_x[4] = {}, m_last = 0;
};

} // namespace cm

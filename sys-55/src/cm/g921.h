// 921: the voltage-controlled oscillator (the 921 driver and the 921B oscillator in one panel). docs/circuit.md.
// Sine, triangle, saw and a pulse of adjustable width, +-5 V; 1 V per octave on two summed FREQ IN jacks; hard sync.
// RANGE steps in octaves (LO, then footages 32' to 1': 32' is C0, 16.35 Hz, with the knob centred and 0 V in), FREQUENCY is
// +-1 octave (the 921B's two-octave fine tuning pot). The functional description: .01 Hz .. 40 kHz with control voltages. Band limiting: 2-point polyBLEP on the saw and the pulse, polyBLAMP on the triangle's corners.
#pragma once

#include <algorithm>
#include <cmath>

#include "module.h"

namespace cm {

class G921 : public Module {
public:
	enum { kFreq1, kFreq2, kPw, kSync, kSine, kTri, kSaw, kPulse };
	enum { cRange, cFreq, cWidth, cWidthCv };
	// LO, 32' .. 1' (the 921's range switch has a 1' step); LO: the 921B's measured 2 .. 13 Hz across the FREQUENCY knob
	static constexpr double kRangeHz[7] = {5.1, 16.3516, 32.7032, 65.4064, 130.813, 261.626, 523.251};

	G921()
	{
		addIn("FREQ IN 1");
		addIn("FREQ IN 2");
		addIn("PW IN");
		addIn("SYNC IN");
		addOut("SINE");
		addOut("TRIANGLE");
		addOut("SAWTOOTH");
		addOut("PULSE");
		addControl("RANGE", 3, 7);
		addControl("FREQUENCY", 0.5);
		addControl("WIDTH", 0.5);
		addControl("WIDTH CV", 0.5);
		tuningControls({"RANGE", "FREQUENCY"});
	}
	const char *type() const override { return "921"; }
	void prepare(double fs) override
	{
		m_fs = fs;
		m_p = 0;
		m_syncHigh = false;
	}

	void tick(const Bus &) override
	{
		const double v = jacks[kFreq1].read() + jacks[kFreq2].read();
		const double f = kRangeHz[std::clamp(int(c(cRange)), 0, 6)] * std::exp2(v + (c(cFreq) - 0.5) * 2.0);
		const double dt = std::clamp(f / m_fs, 0.0, 0.45);
		// the width: its knob 5 .. 95 %, and PW IN at 9 % per volt, scaled by WIDTH CV (its centre is 1)
		const double duty = std::clamp(0.05 + 0.9 * c(cWidth) + jacks[kPw].read() * 0.09 * (c(cWidthCv) * 2.0), 0.03, 0.97);
		const bool sync = jacks[kSync].read() > 1.0;
		if (sync && !m_syncHigh)
			m_p = 0;
		m_syncHigh = sync;
		// the saw falls from +1 to -1 as the phase rises; the pulse is high while the phase is under the duty
		const double saw = 1 - 2 * m_p + blep(m_p, dt);
		const double pulse = (m_p < duty ? 1.0 : -1.0) + blep(m_p, dt) - blep(wrap(m_p - duty), dt);
		double tri = m_p < 0.5 ? 4 * m_p - 1 : 3 - 4 * m_p;
		tri += 8 * dt * blamp(m_p, dt) - 8 * dt * blamp(wrap(m_p - 0.5), dt);
		jacks[kSine].out = 5.0 * std::sin(2 * M_PI * m_p);
		jacks[kTri].out = 5.0 * tri;
		jacks[kSaw].out = 5.0 * saw;
		jacks[kPulse].out = 5.0 * pulse;
		m_p = wrap(m_p + dt);
	}

private:
	static double wrap(double p) { return p - std::floor(p); }
	// two-point polyBLEP: the correction for a step up of 2 at phase 0 (t: the phase relative to the step)
	static double blep(double t, double dt)
	{
		if (t < dt) { t /= dt; return t + t - t * t - 1; }
		if (t > 1 - dt) { t = (t - 1) / dt; return t * t + t + t + 1; }
		return 0;
	}
	// polyBLAMP: the correction shape for a slope change at phase 0 (scaled by the slope change and dt by the caller)
	static double blamp(double t, double dt)
	{
		if (t < dt) { t = t / dt - 1; return -1.0 / 3.0 * t * t * t; }
		if (t > 1 - dt) { t = (t - 1) / dt + 1; return 1.0 / 3.0 * t * t * t; }
		return 0;
	}
	double m_fs = 96000, m_p = 0;
	bool m_syncHigh = false;
};

} // namespace cm

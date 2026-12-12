// 961: the interface (fig. 34; functional description; docs/circuit.md). The original converts between the system's two trigger
// kinds (V-triggers, a voltage; S-triggers, a switch to ground). In the rack every trigger is a voltage, so what is kept is what
// the circuits do to time:
//   AUDIO IN -> TRIG OUT A / B: high while the audio is above the SENSITIVITY threshold (here 20 mV .. 5 V, log), held 5 ms across
//     a wave's zero crossings, so a trigger lasts as long as the sound is above it.
//   two converters, each with an A and a B input: A gives a trigger as long as its input; B gives one of SWITCH-ON TIME
//     (40 ms .. 4 s) whatever the input's length; the output is high while either is.
// Not modelled: the S-trigger to V-trigger converter (nothing in the rack makes S-triggers), the six parallel jacks per column.
#pragma once

#include <algorithm>
#include <cmath>

#include "module.h"

namespace cm {

class G961 : public Module {
public:
	enum { kAudio, kTrigA, kTrigB, kIn1A, kIn1B, kOut1, kIn2A, kIn2B, kOut2 };
	enum { cSens, cTime1, cTime2 };
	static constexpr double kHigh = 5.0, kOn = 2.0;

	G961()
	{
		addIn("AUDIO IN");
		addOut("TRIG OUT A");
		addOut("TRIG OUT B");
		addIn("IN 1A");
		addIn("IN 1B");
		addOut("OUT 1");
		addIn("IN 2A");
		addIn("IN 2B");
		addOut("OUT 2");
		addControl("SENSITIVITY", 0.5);
		addControl("SWITCH-ON TIME 1", 0.4);
		addControl("SWITCH-ON TIME 2", 0.4);
	}
	const char *type() const override { return "961"; }
	void prepare(double fs) override
	{
		m_fs = fs;
		m_hold = 0;
		for (Shot &s : m_shot) s = Shot();
	}
	static double threshold(double knob) { return 5.0 * std::pow(0.004, std::clamp(knob, 0.0, 1.0)); } // 5 V .. 20 mV
	static double switchOn(double knob) { return 0.040 * std::pow(100.0, std::clamp(knob, 0.0, 1.0)); } // 40 ms .. 4 s

	void tick(const Bus &) override
	{
		if (std::fabs(jacks[kAudio].readSum()) > threshold(c(cSens))) m_hold = int(0.005 * m_fs);
		else if (m_hold > 0) --m_hold;
		jacks[kTrigA].out = jacks[kTrigB].out = m_hold > 0 ? kHigh : 0.0;
		for (int n = 0; n < 2; ++n) {
			const int a = n ? kIn2A : kIn1A, b = n ? kIn2B : kIn1B, o = n ? kOut2 : kOut1;
			const bool onB = m_shot[n].tick(jacks[size_t(b)].read() > kOn, switchOn(c(cTime1 + n)) * m_fs);
			jacks[size_t(o)].out = jacks[size_t(a)].read() > kOn || onB ? kHigh : 0.0;
		}
	}

private:
	struct Shot { // a one-shot of a fixed length from a rising edge
		bool high = false;
		double left = 0;
		bool tick(bool in, double samples)
		{
			if (in && !high) left = samples;
			high = in;
			if (left > 0) { left -= 1; return true; }
			return false;
		}
	};
	double m_fs = 96000;
	int m_hold = 0;
	Shot m_shot[2];
};

} // namespace cm

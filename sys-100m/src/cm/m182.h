// Module 182: two-channel, eight-step analog sequencer (Service Notes p.11; brochure; docs/circuit.md).
// - A 4022 counter drives eight step lines; each step's two 50k B pots go through 120k into a summing amplifier per channel
//   (IC9, 82k; RANGE 3V adds 39k across it): 0..10 V or 0..3.2 V.
// - SERIES: Q22 / Q23 put channel 2 onto CH-1 CV OUT for steps 9..16 (CH-2 CV OUT stays channel 2).
// - CH-1 has PORTAMENTO: VR18 1M (A) into C2 1 uF.
// - Clock: an exponential ramp oscillator, TEMPO (50k B) and TEMPO CV IN (120k); 0.14..33 Hz over the slider (spec; the converter's
//   exact law depends on a thermistor network, so it is scaled to the spec). GATE TIME: 10..90 % of the step.
// - SINGLE / STEP / REPEAT; START/STOP and TRIG IN share Q9 (a trigger does what the button does). END PULSE +14 V 10 ms.
#pragma once

#include "module.h"
#include "parts.h"

namespace cm {

class Module182 : public Module {
public:
	enum { kCv1, kCv2, kGate, kEnd, kTrigIn, kTempoCv };
	enum { cStep1 = 0, cStep2 = 8, cSteps = 16, cMode, cSeries, cRange1, cRange2, cTempo, cGateTime, cPorta, cStart };
	enum { kSingle, kStep, kRepeat };

	static constexpr double kHigh = 14.0;            // GATE and END PULSE
	static constexpr double kSlowHz = 0.14, kFastHz = 33.0;

	Module182()
	{
		addOut("CH-1 CV OUT");
		addOut("CH-2 CV OUT");
		addOut("GATE OUT");
		addOut("END PULSE OUT");
		addIn("TRIG IN");
		addIn("TEMPO CV IN");
		static const char *n1[8] = {"CH-1 STEP 1", "CH-1 STEP 2", "CH-1 STEP 3", "CH-1 STEP 4", "CH-1 STEP 5", "CH-1 STEP 6", "CH-1 STEP 7", "CH-1 STEP 8"};
		static const char *n2[8] = {"CH-2 STEP 1", "CH-2 STEP 2", "CH-2 STEP 3", "CH-2 STEP 4", "CH-2 STEP 5", "CH-2 STEP 6", "CH-2 STEP 7", "CH-2 STEP 8"};
		for (const char *n : n1)
			addControl(n, 0.3);
		for (const char *n : n2)
			addControl(n, 0.3);
		addControl("STEP NUMBER", 7, 8);  // 1..8 steps (0..7)
		addControl("MODE", kRepeat, 3);   // SINGLE, STEP, REPEAT
		addControl("SERIES", 0, 2);       // PARALLEL, SERIES
		addControl("CH-1 RANGE", 1, 2);   // 3V, 10V
		addControl("CH-2 RANGE", 1, 2);
		addControl("TEMPO", 0.5);
		addControl("GATE TIME", 0.5);
		addControl("PORTAMENTO", 0);
		addControl("START/STOP", 0, 2);   // a momentary button: 1 while pressed
		keepControls({"START/STOP"});
		addLamps({"STEP 1 LED", "STEP 2 LED", "STEP 3 LED", "STEP 4 LED", "STEP 5 LED", "STEP 6 LED", "STEP 7 LED", "STEP 8 LED"});
	}
	const char *type() const override { return "182"; }

	void prepare(double fs) override
	{
		m_fs = fs;
		m_c.prepare(fs);
		m_phase = 0;
		m_step = 0;
		m_running = false;
		m_trigWas = m_buttonWas = false;
		m_end = 0;
		m_cv1 = 0;
	}

	void tick(const Bus &) override
	{
		m_c.tick(controls);
		const int mode = int(c(cMode)), steps = int(c(cSteps)) + 1, total = c(cSeries) > 0.5 ? 2 * steps : steps;
		// START/STOP and TRIG IN (Q9: a rising edge above about 3 V)
		const bool button = c(cStart) > 0.5, trig = jacks[kTrigIn].read() > 3.0;
		const bool press = (button && !m_buttonWas) || (trig && !m_trigWas);
		m_buttonWas = button;
		m_trigWas = trig;
		bool advance = false;
		if (press) {
			if (mode == kStep)
				advance = true, m_gateLeft = 0.5 * m_fs / hz();
			else if (m_running)
				m_running = false;
			else {
				m_running = true;
				m_phase = 0;
				if (mode == kSingle)
					m_step = 0;
			}
		}
		if (m_running) {
			m_phase += hz() / m_fs;
			if (m_phase >= 1) {
				m_phase -= 1;
				advance = true;
			}
		}
		if (advance) {
			if (++m_step >= total) {
				m_step = 0;
				m_end = int(0.010 * m_fs);
				if (mode == kSingle)
					m_running = false;
			}
		}
		if (m_step >= total)
			m_step = 0;
		// outputs
		const int s = m_step % steps;
		const bool second = m_step >= steps; // series: the second half plays channel 2 on CH-1
		const double v1 = level(cStep1 + s, cRange1), v2 = level(cStep2 + s, cRange2);
		const double target1 = second ? v2 : v1;
		const double p = m_c.log(cPorta);
		const double k = p <= 0.001 ? 1.0 : 1 - std::exp(-1 / ((220 + p * 1e6) * 1e-6 * m_fs));
		m_cv1 += k * (target1 - m_cv1);
		jacks[kCv1].out = m_cv1;
		jacks[kCv2].out = v2;
		const double gateTime = 0.1 + 0.8 * m_c.lin(cGateTime);
		bool gate = m_running && m_phase < gateTime;
		if (mode == kStep && m_gateLeft > 0) {
			gate = true;
			m_gateLeft -= 1;
		}
		jacks[kGate].out = gate ? kHigh : 0;
		jacks[kEnd].out = m_end > 0 ? kHigh : 0;
		if (m_end > 0)
			--m_end;
	}

	int step() const { return m_step; }
	unsigned lamps() const override { return 1u << (m_step % (int(c(cSteps)) + 1)); }
	bool running() const { return m_running; }

private:
	// TEMPO and TEMPO CV IN (10 V of CV = 1.11 x the slider's span: 15 V via 200k against 10 V via 120k)
	double hz() const
	{
		const double oct = std::log2(kFastHz / kSlowHz);
		const double x = m_c.lin(cTempo) + jacks[kTempoCv].read() / 10.0 * (15.0 / 200e3) / (10.0 / 120e3) * (10.0 / 15.0) * 1.0;
		return kSlowHz * std::exp2(std::clamp(x, -1.0, 2.0) * oct);
	}
	// a step pot (50k B) on the active step line, through 120k into IC9: 82k, or 82k || 39k on 3V
	double level(int control, int range) const
	{
		const double a = m_c.lin(control);
		const double i = potCurrent(kLine, a, 50e3, 120e3);
		return opRail(i * (c(range) > 0.5 ? 82e3 : 82e3 * 39e3 / 121e3));
	}
	static constexpr double kLine = 10.0 * 120e3 / 82e3; // the step line's level that gives 10 V at the top of a pot (trimmed)

	double m_fs = 96000, m_phase = 0, m_cv1 = 0, m_gateLeft = 0;
	int m_step = 0, m_end = 0;
	bool m_running = false, m_trigWas = false, m_buttonWas = false;
	Smoothed m_c;
};

} // namespace cm

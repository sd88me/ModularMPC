// 960: the sequential controller (figs. 31-33; functional description; docs/circuit.md). Three rows of eight step pots; the stage
// that is on puts its column's voltages out on the rows (two parallel outputs each). Each row's RANGE gives its pots 2, 4 or 8 V of
// travel (X1, X2, X4); one output per row (the original has two in parallel: stacked plugs do that here). A voltage-controlled clock (1 V/oct; the original reaches .1 Hz .. 1 kHz, a measured one about 400 Hz; here
// five octave-wide ranges of two octaves each across its vernier) steps it while it runs; its output is a rectangle high 90 % of
// the cycle. TIMING lets the third row's voltage add to the clock's control, so each step can have its own length.
// Jacks: SHIFT IN steps once, START IN / STOP IN run and stop it (as does RUN), STEP IN n jumps to stage n, STEP OUT n is high
// while stage n is on (for 90 % of the step when running, as the clock; 20 ms after a manual step), a lamp per stage.
// Not modelled: the per-step NORMAL / SKIP / STOP switches and the ninth position, the manual buttons (the rack has no room for
// so many controls in one module); the original's +3.6 V RTL logic levels (5 V here, so every family's inputs see them).
#pragma once

#include <algorithm>
#include <cmath>

#include "module.h"

namespace cm {

class G960 : public Module {
public:
	static constexpr int kSteps = 8, kRows = 3;
	// jacks
	enum { kAOut, kBOut, kCOut, kStepIn1 = 3, kStepOut1 = 11, kShift = 19, kStart, kStop, kClockCv, kClockOut };
	// controls: the 24 step pots row by row, then these
	enum { cRangeA = 24, cRangeB, cRangeC, cClock, cClockRange, cTiming, cRun };
	static constexpr double kHigh = 5.0, kOn = 2.0;
	static constexpr double kRangeHz[5] = {0.25, 1.0, 4.0, 16.0, 64.0};

	G960()
	{
		for (const char *n : {"A OUT", "B OUT", "C OUT"}) addOut(n);
		for (const char *n : {"STEP IN 1", "STEP IN 2", "STEP IN 3", "STEP IN 4", "STEP IN 5", "STEP IN 6", "STEP IN 7", "STEP IN 8"}) addIn(n);
		for (const char *n : {"STEP OUT 1", "STEP OUT 2", "STEP OUT 3", "STEP OUT 4", "STEP OUT 5", "STEP OUT 6", "STEP OUT 7", "STEP OUT 8"}) addOut(n);
		addIn("SHIFT IN");
		addIn("START IN");
		addIn("STOP IN");
		addIn("CLOCK CV IN");
		addOut("CLOCK OUT");
		for (const char *n : {"A 1", "A 2", "A 3", "A 4", "A 5", "A 6", "A 7", "A 8", "B 1", "B 2", "B 3", "B 4", "B 5", "B 6", "B 7", "B 8",
		                      "C 1", "C 2", "C 3", "C 4", "C 5", "C 6", "C 7", "C 8"})
			addControl(n, 0.5);
		addControl("RANGE A", 0, 3);
		addControl("RANGE B", 0, 3);
		addControl("RANGE C", 0, 3);
		addControl("CLOCK", 0.5);
		addControl("CLOCK RANGE", 2, 5);
		addControl("TIMING", 0, 2);
		addControl("RUN", 0, 2);
		keepControls({"RUN"});
		addLamps({"STEP 1", "STEP 2", "STEP 3", "STEP 4", "STEP 5", "STEP 6", "STEP 7", "STEP 8"});
	}
	const char *type() const override { return "960"; }
	unsigned lamps() const override { return 1u << m_stage; }
	void prepare(double fs) override
	{
		m_fs = fs;
		m_p = 0;
		m_stage = 0;
		m_manual = 0;
		m_lastRun = -1;
		for (bool &b : m_edge) b = false;
	}
	int stage() const { return m_stage; }
	bool running() const { return m_run; }
	double rowVolts(int row, int step) const
	{
		static constexpr double kSpan[3] = {2.0, 4.0, 8.0};
		return c(row * kSteps + step) * kSpan[std::clamp(int(c(cRangeA + row)), 0, 2)];
	}

	void tick(const Bus &) override
	{
		const int run = int(c(cRun));
		if (run != m_lastRun) { m_run = run == 1; m_lastRun = run; if (m_run) m_p = 0; }
		if (rising(0, jacks[kStart].read())) { m_run = true; m_p = 0; }
		if (rising(1, jacks[kStop].read())) m_run = false;
		if (rising(2, jacks[kShift].read())) go((m_stage + 1) % kSteps);
		for (int s = 0; s < kSteps; ++s)
			if (rising(3 + s, jacks[size_t(kStepIn1 + s)].read())) go(s);
		double v = jacks[kClockCv].read() + (c(cClock) - 0.5) * 2.0;
		if (c(cTiming) > 0.5) v += rowVolts(2, m_stage);
		const double f = std::min(1000.0, kRangeHz[std::clamp(int(c(cClockRange)), 0, 4)] * std::exp2(std::clamp(v, -12.0, 12.0)));
		bool clockHigh = false;
		if (m_run) {
			m_p += f / m_fs;
			if (m_p >= 1) { m_p -= std::floor(m_p); m_stage = (m_stage + 1) % kSteps; }
			clockHigh = m_p < 0.9;
		}
		if (m_manual > 0) --m_manual;
		for (int r = 0; r < kRows; ++r)
			jacks[size_t(kAOut + r)].out = rowVolts(r, m_stage);
		const bool gate = clockHigh || m_manual > 0;
		for (int s = 0; s < kSteps; ++s)
			jacks[size_t(kStepOut1 + s)].out = s == m_stage && gate ? kHigh : 0.0;
		jacks[kClockOut].out = clockHigh ? kHigh : 0.0;
	}

private:
	bool rising(int i, double v)
	{
		const bool h = v > kOn, r = h && !m_edge[i];
		m_edge[i] = h;
		return r;
	}
	void go(int s)
	{
		m_stage = s;
		m_p = 0;
		m_manual = int(0.020 * m_fs);
	}
	double m_fs = 96000, m_p = 0;
	int m_stage = 0, m_manual = 0, m_lastRun = -1;
	bool m_run = false, m_edge[3 + kSteps] = {};
};

} // namespace cm

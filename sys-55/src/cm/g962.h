// 962: the sequential switch (fig. 35; functional description; docs/circuit.md). Two or three signal inputs, one at a time to the
// output: a trigger into SHIFT IN moves to the next; the third input takes part only while a plug is in it. TRIG IN n (or the
// stage's button) selects stage n; TRIG OUT n is high while stage n is on; a lamp per stage. It was made to switch positive
// control voltages: a bipolar signal clips below about -1 V (2 V peak to peak passes, as a 962 measured: modularsynthesis.com).
#pragma once

#include <algorithm>
#include <cmath>

#include "module.h"

namespace cm {

class G962 : public Module {
public:
	enum { kIn1, kIn2, kIn3, kOut, kShift, kTrigIn1, kTrigIn2, kTrigIn3, kTrigOut1, kTrigOut2, kTrigOut3 };
	enum { cButton1, cButton2, cButton3 };
	static constexpr double kHigh = 5.0, kOn = 2.0, kFloor = -1.0;

	G962()
	{
		addIn("SIGNAL IN 1");
		addIn("SIGNAL IN 2");
		addIn("SIGNAL IN 3");
		addOut("OUTPUT");
		addIn("SHIFT IN");
		addIn("TRIG IN 1");
		addIn("TRIG IN 2");
		addIn("TRIG IN 3");
		addOut("TRIG OUT 1");
		addOut("TRIG OUT 2");
		addOut("TRIG OUT 3");
		addControl("STAGE 1", 0, 2);
		addControl("STAGE 2", 0, 2);
		addControl("STAGE 3", 0, 2);
		addLamps({"LAMP 1", "LAMP 2", "LAMP 3"});
	}
	const char *type() const override { return "962"; }
	unsigned lamps() const override { return 1u << m_stage; }
	void prepare(double) override
	{
		m_stage = 0;
		for (bool &b : m_edge) b = false;
	}
	int stage() const { return m_stage; }

	void tick(const Bus &) override
	{
		const int n = jacks[kIn3].plugged ? 3 : 2;
		if (rising(0, jacks[kShift].read() > kOn)) m_stage = (m_stage + 1) % n;
		for (int s = 0; s < 3; ++s)
			if (rising(1 + s, jacks[size_t(kTrigIn1 + s)].read() > kOn) | rising(4 + s, c(cButton1 + s) > 0.5)) m_stage = std::min(s, n - 1);
		if (m_stage >= n) m_stage = 0;
		const Jack &in = jacks[size_t(kIn1 + m_stage)]; // polyphonic: the voices of the input that is on
		jacks[kOut].channels = std::max(1, in.netChannels());
		for (int v = 0; v < jacks[kOut].channels; ++v) jacks[kOut].setVoltage(v, std::max(kFloor, in.readVoice(v)));
		for (int s = 0; s < 3; ++s) jacks[size_t(kTrigOut1 + s)].out = s == m_stage ? kHigh : 0.0;
	}

private:
	bool rising(int i, bool h)
	{
		const bool r = h && !m_edge[i];
		m_edge[i] = h;
		return r;
	}
	int m_stage = 0;
	bool m_edge[7] = {};
};

} // namespace cm

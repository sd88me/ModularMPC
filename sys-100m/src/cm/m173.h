// Module 173: four signal gates and 24 multiple jacks (165/173/174 Service Notes p.1, p.5; docs/circuit.md). Each gate: an input
// buffer, a JFET switch with a capacitor on its gate (soft on / off, about 1 ms: assumed), an output buffer. It passes while the
// GATE IN (positive) is above 3.5 V, or while the inverted GATE IN is plugged and below 3.5 V. MULTIPLE JACK: six columns of four
// jacks (a..d), each column wired together.
#pragma once

#include <algorithm>

#include <deque>
#include <string>

#include "module.h"
#include "parts.h"

namespace cm {

class Module173 : public Module {
public:
	enum { kSigIn, kSigOut, kGate, kGateInv, kPerGate };
	static constexpr int kMult0 = 4 * kPerGate; // then 6 columns x 4 rows

	Module173()
	{
		for (int g = 1; g <= 4; ++g) {
			const std::string p = "GATE " + std::to_string(g) + " ";
			name(p + "SIGNAL IN", false);
			name(p + "SIGNAL OUT", true);
			name(p + "GATE IN", false);
			name(p + "INV GATE IN", false);
		}
		for (int col = 1; col <= 6; ++col) {
			std::vector<int> group;
			for (const char *row : {"a", "b", "c", "d"}) {
				group.push_back(int(jacks.size()));
				name("MULT " + std::to_string(col) + row, false);
			}
			links.push_back(group);
		}
		addLamps({"GATE 1 LED", "GATE 2 LED", "GATE 3 LED", "GATE 4 LED"});
	}
	const char *type() const override { return "173"; }

	void prepare(double fs) override
	{
		m_fs = fs;
		m_k = 1 - std::exp(-1 / (0.001 * fs));
		for (Flash &f : m_flash)
			f = Flash();
		for (double &o : m_open)
			o = 0;
	}

	void tick(const Bus &) override
	{
		for (int g = 0; g < 4; ++g) {
			const int j = g * kPerGate;
			const Jack &inv = jacks[size_t(j + kGateInv)];
			const bool pass = jacks[size_t(j + kGate)].read() > 3.5 || (inv.plugged && inv.read() < 3.5);
			m_open[g] += m_k * ((pass ? 1.0 : 0.0) - m_open[g]);
			const Jack &in = jacks[size_t(j + kSigIn)]; // polyphonic: as many voices out as come in
			Jack &o = jacks[size_t(j + kSigOut)];
			o.channels = std::max(1, in.netChannels());
			for (int v = 0; v < o.channels; ++v) o.setVoltage(v, opRail(in.readVoice(v)) * m_open[g]);
			m_flash[g].tick(m_open[g] > 0.5, m_fs);
		}
	}

	bool lamp(int g) const { return m_open[g] > 0.5; }
	unsigned lamps() const override
	{
		unsigned b = 0;
		for (int g = 0; g < 4; ++g)
			b |= (m_flash[g].lit() ? 1u : 0u) << g;
		return b;
	}

private:
	void name(const std::string &n, bool out)
	{
		m_names.push_back(n);
		if (out)
			addOut(m_names.back().c_str());
		else
			addIn(m_names.back().c_str());
	}
	std::deque<std::string> m_names;
	double m_fs = 96000, m_k = 1, m_open[4] = {};
	Flash m_flash[4];
};

} // namespace cm

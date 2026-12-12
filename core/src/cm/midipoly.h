// KEYS: the MPC's MIDI as polyphonic CV: one cable per signal carrying a voice per channel, up to 16. CV 1 V/oct with MIDI
// note 60 = 0 V (the convention of the open-source Rack modules), GATE and VELOCITY 0..10 V, MOD 0..10 V.
#pragma once

#include <algorithm>

#include "midicv.h"

namespace cm {

class MidiPoly : public Module, public MidiSink {
public:
	MidiSink *midiSink() override { return this; }
	enum { kCv, kGate, kVel, kMod };
	enum { cVoices, cBendRange, cReference };

	MidiPoly()
	{
		addOut("CV");
		addOut("GATE");
		addOut("VELOCITY");
		addOut("MOD");
		addControl("VOICES", 5, Jack::kVoices); // 1 .. 16
		addControl("BEND RANGE", 2, 13);        // semitones
		addControl("REFERENCE", 1, 2);          // where 0 V sits: C2 or C4 (default C4, as Rack)
		keepAllControls();
	}
	const char *type() const override { return "KEYS"; }
	int oversample() const override { return 0; }
	void prepare(double fs) override
	{
		m_gapLength = int(0.001 * fs);
		allOff();
	}
	int voices() const { return std::clamp(int(c(cVoices)) + 1, 1, int(Jack::kVoices)); }

	void noteOn(int note, int velocity) override
	{
		if (velocity <= 0) {
			noteOff(note);
			return;
		}
		const int n = voices();
		int pick = -1;
		for (int v = 0; v < n; ++v) // the voice already on this note
			if (m_v[v].note == note && m_v[v].gate)
				pick = v;
		for (int v = 0; pick < 0 && v < n; ++v) { // else the free voice released longest ago
			int best = -1;
			for (int w = 0; w < n; ++w)
				if (!m_v[w].gate && (best < 0 || m_v[w].age < m_v[best].age))
					best = w;
			if (best < 0)
				break;
			pick = best;
		}
		if (pick < 0) { // else the oldest note
			pick = 0;
			for (int v = 1; v < n; ++v)
				if (m_v[v].age < m_v[pick].age)
					pick = v;
		}
		Voice &v = m_v[pick];
		if (v.gate)
			v.gap = m_gapLength; // the gate drops for a moment so envelopes restart
		v.note = note;
		v.velocity = velocity / 127.0;
		v.gate = true;
		v.age = ++m_clock;
	}
	void noteOff(int note) override
	{
		for (Voice &v : m_v)
			if (v.gate && v.note == note) {
				v.gate = false;
				v.age = ++m_clock;
			}
	}
	void pitchBend(double b) override { m_bend = std::clamp(b, -1.0, 1.0); }
	void modWheel(double m) override { m_mod = std::clamp(m, 0.0, 1.0); }
	void allOff() override
	{
		for (Voice &v : m_v)
			v.gate = false;
	}
	void tick(const Bus &) override
	{
		const int n = voices();
		const double bend = m_bend * int(c(cBendRange)) / 12.0;
		jacks[kCv].channels = jacks[kGate].channels = jacks[kVel].channels = n;
		for (int i = 0; i < n; ++i) {
			Voice &v = m_v[i];
			jacks[kCv].setVoltage(i, (v.note - 60) / 12.0 + (int(c(cReference)) == 0 ? 2 : 0) + bend);
			jacks[kGate].setVoltage(i, v.gate && v.gap <= 0 ? 10.0 : 0.0);
			jacks[kVel].setVoltage(i, 10 * v.velocity);
			if (v.gap > 0)
				--v.gap;
		}
		jacks[kMod].out = 10 * m_mod;
	}

private:
	struct Voice {
		int note = 60, gap = 0;
		bool gate = false;
		double velocity = 0;
		long age = 0;
	} m_v[Jack::kVoices];
	double m_bend = 0, m_mod = 0;
	long m_clock = 0;
	int m_gapLength = 48;
};

} // namespace cm

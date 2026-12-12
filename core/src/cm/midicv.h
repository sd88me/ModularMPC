// MIDI-CV and CV EXP: our own modules, in the 100M's manner: the MPC's MIDI as the voltages a 180 / 184 keyboard would give.
// CV 1 V/oct with MIDI note 36 (C2) = 0 V: as the 180 (C2 = 2 V with TRANSPOSE at L, 1 V = 130.8 Hz at 8'), so 8' plays at
// concert pitch. GATE -0.96 / +13.6 V, TRIG +15 V for 2 ms, portamento VR1 2M (A) into 1 uF (Service Notes p.16). MIDI-CV is one voice (CV, GATE) and feeds the case's
// keyboard bus; the CV EXP expander adds voices 2-4 (MONO: the last note on all four; POLY: a note each). Not circuit-modelled.
#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

#include "module.h"

namespace cm {

// What the plugin sends the host's MIDI to.
struct MidiSink {
	virtual ~MidiSink() = default;
	virtual void noteOn(int note, int velocity) = 0;
	virtual void noteOff(int note) = 0;
	virtual void pitchBend(double b) = 0; // -1 .. 1
	virtual void modWheel(double m) = 0;
	virtual void allOff() = 0;
};

class MidiCv : public Module, public MidiSink {
public:
	MidiSink *midiSink() override { return this; }
	MidiCv *midiCv() override { return this; }
	enum { kCv, kGate, kTrig, kVel, kMod, kBend };
	enum { cPorta, cTranspose, cBendRange, cReference };
	bool poly = false; // set by a CV EXP in POLY

	MidiCv()
	{
		addOut("CV");
		addOut("GATE");
		addOut("TRIG");
		addOut("VELOCITY");
		addOut("MOD");
		addOut("BEND");
		addControl("PORTAMENTO", 0);
		addControl("TRANSPOSE", 2, 5); // -2 .. +2 octaves
		addControl("BEND RANGE", 2, 13); // semitones
		addControl("REFERENCE", 0, 2);   // where 0 V sits: C2 (this family) or C4 (the open-source Rack modules)
		keepAllControls();
	}
	const char *type() const override { return "MIDI-CV"; }
	int oversample() const override { return 0; }

	void prepare(double fs) override
	{
		m_fs = fs;
		allOff();
		for (int v = 0; v < 4; ++v) {
			m_note[v] = 60;
			m_cv[v] = volts(60);
		}
	}

	static double volts(int note) { return (note - 36) / 12.0; }

	void noteOn(int note, int velocity) override
	{
		if (velocity <= 0) {
			noteOff(note);
			return;
		}
		release(note);
		const bool legato = !m_held.empty();
		m_held.push_back(note);
		m_velocity = velocity / 127.0;
		if (poly) {
			int pick = -1;
			for (int v = 0; v < 4; ++v) // a free voice, longest released first; else the oldest note
				if (!m_gate[v] && (pick < 0 || m_age[v] < m_age[pick]))
					pick = v;
			if (pick < 0) {
				pick = 0;
				for (int v = 1; v < 4; ++v)
					if (m_age[v] < m_age[pick])
						pick = v;
			}
			start(pick, note);
		} else {
			for (int v = 0; v < 4; ++v)
				start(v, note);
			if (legato)
				return; // a 180 keyboard's TRIG fires for each new key; its GATE stays up
		}
	}

	void noteOff(int note) override
	{
		if (!release(note))
			return;
		if (poly) {
			for (int v = 0; v < 4; ++v)
				if (m_gate[v] && m_note[v] == note) {
					m_gate[v] = false;
					m_age[v] = ++m_clock;
				}
		} else if (m_held.empty()) {
			for (bool &g : m_gate)
				g = false;
		} else {
			for (int v = 0; v < 4; ++v)
				m_note[v] = m_held.back();
		}
	}

	void allOff() override
	{
		m_held.clear();
		for (bool &g : m_gate)
			g = false;
		m_trig = 0;
	}
	void pitchBend(double b) override { m_bend = std::clamp(b, -1.0, 1.0); } // -1 .. 1
	void modWheel(double m) override { m_modw = std::clamp(m, 0.0, 1.0); }

	void tick(const Bus &) override
	{
		const double porta = c(cPorta);
		const double a = porta <= 0 ? 1.0 : 1 - std::exp(-1 / (std::max(1e-4, audioTaper(porta) * 2.0) * m_fs));
		const double shift = (int(c(cTranspose)) - 2) - 2 * int(c(cReference)) + m_bend * int(c(cBendRange)) / 12.0;
		for (int v = 0; v < 4; ++v) {
			m_cv[v] += a * (volts(m_note[v]) - m_cv[v]);
			m_out[v] = m_cv[v] + shift;
			// a retrigger drops the gate for 1 ms so envelopes restart
			m_gateOut[v] = m_gate[v] && m_gap[v] <= 0 ? cm::kGate : cm::kGateLow;
			if (m_gap[v] > 0)
				--m_gap[v];
		}
		jacks[kCv].out = m_out[0];
		jacks[kGate].out = m_gateOut[0];
		jacks[kTrig].out = m_trig > 0 ? cm::kTrig : 0;
		if (m_trig > 0)
			--m_trig;
		jacks[kVel].out = 10 * m_velocity;
		jacks[kMod].out = 10 * m_modw;
		jacks[kBend].out = 5 * m_bend;
	}

	Bus bus() const { return {jacks[kCv].out, jacks[kGate].out, jacks[kTrig].out}; }
	double voiceCv(int v) const { return m_out[v]; } // v 0..3
	double voiceGate(int v) const { return m_gateOut[v]; }

private:
	void start(int v, int note)
	{
		if (m_gate[v] && poly)
			m_gap[v] = int(0.001 * m_fs);
		m_note[v] = note;
		m_gate[v] = true;
		m_age[v] = ++m_clock;
		m_trig = int(0.002 * m_fs);
	}
	bool release(int note)
	{
		for (size_t i = 0; i < m_held.size(); ++i)
			if (m_held[i] == note) {
				m_held.erase(m_held.begin() + long(i));
				return true;
			}
		return false;
	}

	double m_fs = 96000, m_velocity = 0, m_modw = 0, m_bend = 0, m_cv[4] = {};
	double m_out[4] = {}, m_gateOut[4] = {};
	int m_note[4] = {60, 60, 60, 60}, m_gap[4] = {}, m_trig = 0;
	bool m_gate[4] = {};
	long m_age[4] = {}, m_clock = 0;
	std::vector<int> m_held;
};

// CV EXP: voices 2-4 of the case's first MIDI-CV (the rack wires it up); MODE is the keyboard's.
class MidiExp : public Module {
public:
	MidiExp *midiExp() override { return this; }
	enum { kCv2, kGate2, kCv3, kGate3, kCv4, kGate4 };
	enum { cMode };
	MidiCv *keys = nullptr; // set by the rack

	MidiExp()
	{
		for (const char *n : {"CV 2", "GATE 2", "CV 3", "GATE 3", "CV 4", "GATE 4"})
			addOut(n);
		addControl("MODE", 1, 2); // MONO, POLY
		keepAllControls();
	}
	const char *type() const override { return "CV EXP"; }
	int oversample() const override { return 0; }
	void prepare(double) override {}
	void tick(const Bus &) override
	{
		if (keys)
			keys->poly = int(c(cMode)) == 1;
		for (int v = 1; v < 4; ++v) {
			jacks[size_t(2 * v - 2)].out = keys ? keys->voiceCv(v) : 0;
			jacks[size_t(2 * v - 1)].out = keys ? keys->voiceGate(v) : cm::kGateLow;
		}
	}
};

} // namespace cm

// Module 131: output mixer (Service Notes p.6; docs/circuit.md). Four channels: INPUT VOLUME (100k B) into a dual PANPOT (100k C and
// 100k A, wired so the middle is -1.4 dB a side), 100k into the two inverting bus amplifiers IC1A / IC2A (100k); the ganged MASTER
// VOLUME (100k B) into IC1B / IC2B (unity) for RIGHT / LEFT and IC3 (56k from each) for MONO; each output through 2.2k / 1k.
// The tuning oscillator: L1 400 mH with C9 .082 uF (879 Hz), halved by a TC4013 for 440 and 220 Hz, each square through an RC
// filter, into MIXING LEVEL (100k B) and 100k into both buses. It also feeds the plugin's audio output (as OUTPUT).
#pragma once

#include "module.h"
#include "output.h"
#include "parts.h"

namespace cm {

class Module131 : public Module, public AudioSink {
public:
	AudioSink *audioSink() override { return this; }
	enum { kIn1, kIn2, kIn3, kIn4, kRight, kMono, kLeft };
	enum { cVol1, cVol2, cVol3, cVol4, cPan1, cPan2, cPan3, cPan4, cMaster, cOsc, cMixLevel };
	enum { kOscOff, kOsc220, kOsc440, kOsc880 };

	Module131()
	{
		addIn("INPUT 1");
		addIn("INPUT 2");
		addIn("INPUT 3");
		addIn("INPUT 4");
		addOut("RIGHT OUTPUT");
		addOut("MONO OUTPUT");
		addOut("LEFT OUTPUT");
		for (const char *n : {"VOLUME 1", "VOLUME 2", "VOLUME 3", "VOLUME 4"})
			addControl(n, 0.7);
		for (const char *n : {"PANPOT 1", "PANPOT 2", "PANPOT 3", "PANPOT 4"})
			addControl(n, 0.5);
		addControl("MASTER VOLUME", 0.8);
		addControl("STANDARD OSC", kOscOff, 4);
		addControl("MIXING LEVEL", 0);
		keepControls({"MASTER VOLUME", "STANDARD OSC", "MIXING LEVEL"}); // (the output's level and the tuning tone)
	}
	const char *type() const override { return "131"; }

	void prepare(double fs) override
	{
		m_fs = fs;
		m_c.prepare(fs);
		for (Coupling &k : m_ac)
			k.prepare(1.6, fs); // C1 / C4, C2 / C5, C3 / C6 / C7: 10 uF
		m_phase = 0;
		m_lp = 0;
		left = right = limit = 0;
		for (double &a : m_panAt) a = -1;
	}

	void tick(const Bus &) override
	{
		m_c.tick(controls);
		double busR = 0, busL = 0; // currents into IC1A / IC2A
		for (int ch = 0; ch < 4; ++ch) {
			const double v = jacks[size_t(kIn1 + ch)].readSum();
			if (v == 0)
				continue;
			const double vol = m_c.lin(cVol1 + ch);
			// VOLUME's wiper, loaded by the pan pot (100k) and its two 100k summing resistors (about 50k overall)
			const double w = v * vol * 50e3 / (50e3 + vol * (1 - vol) * 100e3);
			const double p = m_c.lin(cPan1 + ch);
			if (p != m_panAt[ch]) { m_panAt[ch] = p; m_panR[ch] = 1 - audioTaper(1 - p); m_panL[ch] = 1 - audioTaper(p); } // (only when it moved)
			const double r = m_panR[ch], l = m_panL[ch]; // C gang (to the right bus), A gang (left)
			busR += potCurrent(w, r, 100e3, 100e3);
			busL += potCurrent(w, l, 100e3, 100e3);
		}
		const int osc = int(c(cOsc));
		if (osc != kOscOff) {
			static constexpr double hz[4] = {0, 219.7, 439.5, 879.0};
			static constexpr double rc[4] = {1, 120e3 * 10e-9, 56e3 * 10e-9, 56e3 * 4.7e-9}; // R56 C14, R55 C13, R54 C12
			m_phase += hz[osc] / m_fs;
			m_phase -= std::floor(m_phase);
			m_lp += (1 - std::exp(-1 / (rc[osc] * m_fs))) * ((m_phase < 0.5 ? 15.0 : 0.0) - m_lp);
			const double v = m_lp * 1e6 / 1.18e6; // R57 180k / R58 1M, Q9 follower
			busR += potCurrent(v, m_c.lin(cMixLevel), 100e3, 100e3);
			busL += potCurrent(v, m_c.lin(cMixLevel), 100e3, 100e3);
		}
		const double a = m_ac[0](-100e3 * busR), b = m_ac[1](-100e3 * busL); // IC1A / IC2A after C2 / C5
		const double m = m_c.lin(cMaster);
		const double load = 50e3; // the master's wipers each drive two 100k inputs
		const double ra = clip(a) * m * load / (load + m * (1 - m) * 100e3), la = clip(b) * m * load / (load + m * (1 - m) * 100e3);
		const double outR = clip(-ra), outL = clip(-la), mono = clip(-0.56 * (ra + la));
		jacks[kRight].out = m_ac[2](outR) / 3.2;
		jacks[kLeft].out = m_ac[3](outL) / 3.2;
		jacks[kMono].out = m_ac[4](mono) / 3.2;
		// to the plugin: the same scale as OUTPUT (5 V = half of full scale)
		right = soft(outR / 10.0);
		left = soft(outL / 10.0);
		limit *= 0.9999;
	}

private:
	static double clip(double v) { return opRail(v); } // the 4558s' swing
	double soft(double x)
	{
		const double a = std::fabs(x);
		if (a <= 0.8)
			return x;
		limit = 1;
		return std::copysign(0.8 + 0.2 * fastTanh((a - 0.8) / 0.2), x);
	}
	double m_fs = 96000, m_phase = 0, m_lp = 0, m_panAt[4] = {-1, -1, -1, -1}, m_panR[4] = {}, m_panL[4] = {};
	Smoothed m_c;
	Coupling m_ac[5];
};

} // namespace cm

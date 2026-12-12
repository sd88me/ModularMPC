// Module 172: phase shifter, audio delay (BBD), LFO and gate delay (Service Notes p.10; docs/circuit.md).
// - PHASE SHIFTER: six first-order all-pass stages (op amp, 22k / 22k, C .01 uF to a JFET as the resistor): 1080 degrees, swept
//   200 Hz..8 kHz (spec) by SHIFT FREQ (100k B via 560k) and EXT CV (MOD INTENSITY 100k B via 100k, normalled to LFO A); mixed with
//   the dry signal (notches); RESONANCE (100k B) feeds the output back. The JFET law is scaled to the spec's range (behavioural).
// - AUDIO DELAY: MN3004 (512 stages: delay = 256 / f_clock) between two 4-pole Sallen-Key low-passes (18k with .0039 / 470p and
//   .0018 / .0012 uF in, .0056 / 330p and .0015 / .0012 uF out: about 6.5 kHz). DELAY TIME (50k B) and EXT CV (normalled to LFO A)
//   move the clock; RESONANCE (50k B) feedback. Range 0.5..7 ms (spec "0..7 ms"; the lower end assumed).
// - LFO: 0.04..10 Hz (FREQ 100k C), triangle on LFO OUT A and inverted on B; its level falls with rate as the spec gives
//   (10 Vpp at 0.04 Hz, 0.4 V at 10 Hz: the integrator's amplitude).
// - GATE DELAY: comparator (THRESHOLD 10k A: +50 mV .. +2 V) into two NE555 monostables, 1.1 (VR + 100) 2.2 uF each:
//   DELAY TIME then GATE TIME, 0.24 ms .. 4.8 s (spec 0.3 ms .. 6 s). GATE OUT 0 / +15 V.
// - EFFECT switches: SIG OUT = the dry input or the effect, per section.
#pragma once

#include <vector>

#include "module.h"
#include "parts.h"

namespace cm {

class Module172 : public Module {
public:
	enum { kPsIn, kPsCv, kPsOut, kDlIn, kDlCv, kDlOut, kLfoA, kLfoB, kGateIn, kGateOut };
	enum { cPsOn, cPsIntensity, cPsFreq, cPsRes, cDlOn, cDlIntensity, cDlTime, cDlRes, cLfoFreq, cThreshold, cGateDelay, cGateTime };

	Module172()
	{
		addIn("PHASE SIG IN");
		addIn("PHASE EXT CV");
		addOut("PHASE SIG OUT");
		addIn("DELAY SIG IN");
		addIn("DELAY EXT CV");
		addOut("DELAY SIG OUT");
		addOut("LFO OUT A");
		addOut("LFO OUT B");
		addIn("GATE IN");
		addOut("GATE OUT");
		addControl("PHASE EFFECT", 1, 2);
		addControl("PHASE MOD INTENSITY", 0.3);
		addControl("SHIFT FREQ", 0.5);
		addControl("PHASE RESONANCE", 0.3);
		addControl("DELAY EFFECT", 1, 2);
		addControl("DELAY MOD INTENSITY", 0.3);
		addControl("DELAY TIME", 0.5);
		addControl("DELAY RESONANCE", 0.3);
		addControl("LFO FREQ", 0.4);
		addControl("THRESHOLD", 0.3);
		addControl("GATE DELAY TIME", 0.3);
		addControl("GATE TIME", 0.3);
		addLamps({"LFO LED", "GATE LED"});
		through("PHASE SIG IN", "PHASE SIG OUT");
		through("DELAY SIG IN", "DELAY SIG OUT");
	}
	const char *type() const override { return "172"; }

	unsigned lamps() const override { return (m_lfo > 0.25 && m_lfo < 0.75 ? 1u : 0u) | (m_flash.lit() ? 2u : 0u); }

	void prepare(double fs) override
	{
		m_fs = fs;
		m_c.prepare(fs);
		for (double &s : m_ap)
			s = 0;
		m_psFb = m_dlFb = 0;
		m_buf.assign(size_t(0.02 * fs) + 8, 0.0);
		m_w = 0;
		m_in[0] = Sk(18e3, 3.9e-9, 470e-12, fs);
		m_in[1] = Sk(18e3, 1.8e-9, 1.2e-9, fs);
		m_out[0] = Sk(18e3, 5.6e-9, 330e-12, fs);
		m_out[1] = Sk(18e3, 1.5e-9, 1.2e-9, fs);
		m_lfo = 0.25;
		m_cmpWas = false;
		m_delayLeft = m_gateLeft = 0;
		m_flash = Flash();
		for (Coupling &k : m_ac)
			k.prepare(3, fs);
	}

	void tick(const Bus &) override
	{
		m_c.tick(controls);

		// ---- LFO: triangle, A and inverted B
		const double lfoHz = 0.04 * std::pow(250.0, m_c.lin(cLfoFreq));
		m_lfo += lfoHz / m_fs;
		m_lfo -= std::floor(m_lfo);
		const double tri = m_lfo < 0.5 ? 4 * m_lfo - 1 : 3 - 4 * m_lfo;
		const double amp = 5.0 * std::pow(lfoHz / 0.04, -std::log(25.0) / std::log(250.0));
		jacks[kLfoA].out = amp * tri;
		jacks[kLfoB].out = -amp * tri;
		const double lfoA = jacks[kLfoA].out;

		// ---- phase shifter
		{
			const double x = jacks[kPsIn].readSum();
			const double cv = jacks[kPsCv].read(lfoA) * m_c.lin(cPsIntensity);
			const double ctl = std::clamp(m_c.lin(cPsFreq) + cv * (1.0 / 100e3) / (15.0 / 560e3), -0.2, 1.2); // 1 V via 100k = 0.373 of the slider's span (15 V via 560k)
			const double hz = 200.0 * std::pow(40.0, ctl);
			const double a = std::tan(M_PI * std::min(hz, 0.45 * m_fs) / m_fs), g = (a - 1) / (a + 1); // first-order all-pass
			double y = x + m_c.lin(cPsRes) * 0.85 * m_psFb;
			for (double &s : m_ap) { // y' = g y + s; s = y - g y'
				const double o = g * y + s;
				s = y - g * o;
				y = o;
			}
			m_psFb = y;
			const double wet = 0.5 * (x + y);
			jacks[kPsOut].out = c(cPsOn) > 0.5 ? m_ac[0](opRail(wet)) : x;
		}

		// ---- audio delay
		{
			const double x = jacks[kDlIn].readSum();
			const double cv = jacks[kDlCv].read(lfoA) * m_c.lin(cDlIntensity);
			const double ctl = std::clamp(m_c.lin(cDlTime) + cv / 10.0, 0.0, 1.0);
			const double ms = 0.5 * std::pow(14.0, ctl); // 0.5 .. 7 ms
			const double in = m_in[1](m_in[0](x + m_c.lin(cDlRes) * 0.85 * m_dlFb));
			m_buf[m_w] = in;
			const double d = ms * 1e-3 * m_fs;
			double r = double(m_w) - d;
			while (r < 0)
				r += double(m_buf.size());
			const size_t i0 = size_t(r), i1 = (i0 + 1) % m_buf.size();
			const double f = r - double(i0);
			const double delayed = m_out[1](m_out[0](m_buf[i0] * (1 - f) + m_buf[i1] * f));
			m_w = (m_w + 1) % m_buf.size();
			m_dlFb = delayed;
			jacks[kDlOut].out = c(cDlOn) > 0.5 ? m_ac[1](opRail(0.5 * (x + delayed))) : x;
		}

		// ---- gate delay
		{
			const double th = 0.05 * std::sqrt(2.0) * std::pow(40.0, m_c.log(cThreshold)); // +50 mV .. +2 V rms (as peak)
			const bool above = jacks[kGateIn].read() > th;
			if (above && !m_cmpWas)
				m_delayLeft = std::max(1.0, mono(cGateDelay));
			m_cmpWas = above;
			if (m_delayLeft > 0 && --m_delayLeft <= 0)
				m_gateLeft = mono(cGateTime);
			if (m_gateLeft > 0)
				--m_gateLeft;
			jacks[kGateOut].out = m_gateLeft > 0 ? 15.0 : 0.0;
			m_flash.tick(m_gateLeft > 0, m_fs);
		}
	}

private:
	// 555 monostable: 1.1 (2M A + 100) 2.2 uF, in samples
	double mono(int control) const { return 1.1 * (audioTaper(c(control)) * 2e6 + 100) * 2.2e-6 * m_fs; }
	// unity-gain Sallen-Key low-pass (R, R, C1 feedback, C2 to ground), solved with the TPT state-variable form
	struct Sk {
		double g = 0, k = 2, s1 = 0, s2 = 0;
		Sk() = default;
		Sk(double r, double c1, double c2, double fs)
		{
			const double w = 1 / (r * std::sqrt(c1 * c2));
			const double q = std::sqrt(c1 * c2) / (2 * c2);
			g = std::tan(std::min(w / 2, 0.45 * M_PI * fs) / fs);
			k = 1 / q;
		}
		double operator()(double x)
		{
			const double hp = (x - (k + g) * s1 - s2) / (1 + g * (g + k));
			const double bp = g * hp + s1;
			s1 = g * hp + bp;
			const double lp = g * bp + s2;
			s2 = g * bp + lp;
			return lp;
		}
	};
	Flash m_flash;
	double m_fs = 96000, m_ap[6] = {}, m_psFb = 0, m_dlFb = 0, m_lfo = 0.25, m_delayLeft = 0, m_gateLeft = 0;
	std::vector<double> m_buf;
	size_t m_w = 0;
	Sk m_in[2], m_out[2];
	bool m_cmpWas = false;
	Smoothed m_c;
	Coupling m_ac[2];
};

} // namespace cm

// 907: the fixed filter bank (fig. 15). docs/circuit.md.
// Ten parallel sections on one input: a low-pass, eight band-pass filters tuned to 250, 350, 500, 700, 1000, 1400, 2000 and
// 2800 Hz (the inductor values on the schematic), and a high-pass, each with a level control, summed to one output.
// The sections are LC filters in the original; here second-order band-passes of the same centres with a width of half an octave
// (Q 2.9). A measured 907 (modularsynthesis.com): a band's gain at its centre is 1.35, inverted; the low-pass section peaks at
// 175 Hz and is 3 dB down at 36 Hz, the high-pass peaks at 6.6 kHz and reaches past 100 kHz. So: the low-pass a resonant
// second-order low-pass at 230 Hz (Q 1.1) after a first-order high-pass at 36 Hz, the high-pass a resonant one at 4.7 kHz.
#pragma once

#include <algorithm>
#include <cmath>
#include <string>

#include "module.h"

namespace cm {

class G907 : public Module {
public:
	enum { kIn, kOut };
	static constexpr int kBands = 8;
	static constexpr double kCentre[kBands] = {250, 350, 500, 700, 1000, 1400, 2000, 2800};

	G907()
	{
		addIn("SIGNAL IN");
		addOut("SIGNAL OUT");
		addControl("LOW PASS", 0.5);
		for (int i = 0; i < kBands; ++i) { m_name[i] = std::to_string(int(kCentre[i])) + " HZ"; addControl(m_name[i].c_str(), 0.5); }
		addControl("HIGH PASS", 0.5);
		through("SIGNAL IN", "SIGNAL OUT");
	}
	const char *type() const override { return "907"; }
	void prepare(double fs) override
	{
		m_k = 1 - std::exp(-1 / (0.004 * fs));
		m_lp = Bq::lowpass(230, 1.1, fs);
		m_lpLow = Bq::highpass1(36, fs);
		m_hp = Bq::highpass(4700, 1.1, fs);
		for (int i = 0; i < kBands; ++i) m_bp[i] = Bq::bandpass(kCentre[i], 2.9, fs);
		for (double &s : m_s) s = -1;
		for (double &a : m_at) a = -1;
	}

	void tick(const Bus &) override
	{
		const double x = jacks[kIn].readSum(); // (audio: every voice of a polyphonic cable)
		double y = 0;
		for (int i = 0; i < 10; ++i) {
			if (m_s[i] < 0) m_s[i] = c(i);
			m_s[i] += m_k * (c(i) - m_s[i]);
			if (m_s[i] != m_at[i]) { m_at[i] = m_s[i]; m_g[i] = audioTaper(m_s[i]); } // (worked out again only when a knob moves)
		}
		y += m_g[0] * m_lp.run(m_lpLow.run(x, 0), 0);
		for (int i = 0; i < kBands; ++i)
			y += m_g[1 + i] * m_bp[i].run(x, 0);
		y += m_g[9] * m_hp.run(x, 0);
		jacks[kOut].out = -kGain * y; // (the bank inverts)
	}

private:
	struct Bq { // a biquad (transposed direct form II)
		double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
		static Bq make(double b0, double b1, double b2, double a0, double a1, double a2)
		{
			Bq q; q.b0 = b0 / a0; q.b1 = b1 / a0; q.b2 = b2 / a0; q.a1 = a1 / a0; q.a2 = a2 / a0; return q;
		}
		static Bq lowpass(double f, double Q, double fs)
		{
			const double w = 2 * M_PI * f / fs, al = std::sin(w) / (2 * Q), co = std::cos(w);
			return make((1 - co) / 2, 1 - co, (1 - co) / 2, 1 + al, -2 * co, 1 - al);
		}
		static Bq highpass(double f, double Q, double fs)
		{
			const double w = 2 * M_PI * f / fs, al = std::sin(w) / (2 * Q), co = std::cos(w);
			return make((1 + co) / 2, -(1 + co), (1 + co) / 2, 1 + al, -2 * co, 1 - al);
		}
		static Bq highpass1(double f, double fs) // first order (bilinear)
		{
			const double k = std::tan(M_PI * f / fs);
			return make(1, -1, 0, 1 + k, k - 1, 0);
		}
		static Bq bandpass(double f, double Q, double fs) // constant 0 dB peak
		{
			const double w = 2 * M_PI * f / fs, al = std::sin(w) / (2 * Q), co = std::cos(w);
			return make(al, 0, -al, 1 + al, -2 * co, 1 - al);
		}
		double run(double x, int)
		{
			const double y = b0 * x + z1;
			z1 = b1 * x - a1 * y + z2;
			z2 = b2 * x - a2 * y;
			return y;
		}
	};
	static constexpr double kGain = 1.35;
	Bq m_lp, m_lpLow, m_hp, m_bp[kBands];
	std::string m_name[kBands];
	double m_k = 0.05, m_s[10] = {}, m_at[10] = {}, m_g[10] = {};
};

} // namespace cm

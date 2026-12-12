// 914: the fixed filter bank, extended range (fig. 20; functional description; docs/circuit.md). Twelve band-passes at 125, 175,
// 250, 350, 500, 700, 1000, 1400, 2000, 2800, 4000 and 5600 Hz, with a low-pass and a high-pass section at the ends, each with a level
// control, summed. "Each passband has an attenuation slope of 12 dB per octave above or below the centre frequency": so each band
// is two second-order band-passes in series (Q 1.4 each). The end sections are shelving in the original; here second-order low-pass
// at 100 Hz and high-pass at 7 kHz (Q 0.9). The bands are unity at their centres (a measured 914 was calibrated to unity).
#pragma once

#include <algorithm>
#include <cmath>
#include <string>

#include "module.h"

namespace cm {

class G914 : public Module {
public:
	enum { kIn, kOut };
	static constexpr int kBands = 12;
	static constexpr double kCentre[kBands] = {125, 175, 250, 350, 500, 700, 1000, 1400, 2000, 2800, 4000, 5600};

	G914()
	{
		addIn("SIGNAL IN");
		addOut("SIGNAL OUT");
		addControl("LOW PASS", 0.5);
		for (int i = 0; i < kBands; ++i) { m_name[i] = std::to_string(int(kCentre[i])) + " HZ"; addControl(m_name[i].c_str(), 0.5); }
		addControl("HIGH PASS", 0.5);
		through("SIGNAL IN", "SIGNAL OUT");
	}
	const char *type() const override { return "914"; }
	void prepare(double fs) override
	{
		m_k = 1 - std::exp(-1 / (0.004 * fs));
		m_lp = Bq::make(fs, 100, 0.9, 0);
		m_hp = Bq::make(fs, 7000, 0.9, 1);
		for (int i = 0; i < kBands; ++i) m_bp[i][0] = m_bp[i][1] = Bq::make(fs, kCentre[i], 1.4, 2);
		for (double &s : m_s) s = -1;
		for (double &a : m_at) a = -1;
	}

	void tick(const Bus &) override
	{
		const double x = jacks[kIn].readSum() + 1e-18; // (audio: every voice of a polyphonic cable; the offset keeps the filters off denormals in silence)
		for (int i = 0; i < kBands + 2; ++i) {
			if (m_s[i] < 0) m_s[i] = c(i);
			m_s[i] += m_k * (c(i) - m_s[i]);
			if (m_s[i] != m_at[i]) { m_at[i] = m_s[i]; m_g[i] = audioTaper(m_s[i]); } // (the knobs settle: the curve is worked out again only when one moves)
		}
		double y = m_g[0] * m_lp.run(x) + m_g[kBands + 1] * m_hp.run(x);
		for (int i = 0; i < kBands; ++i)
			y += m_g[1 + i] * m_bp[i][1].run(m_bp[i][0].run(x));
		jacks[kOut].out = y;
	}

private:
	struct Bq {
		double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
		static Bq make(double fs, double f, double Q, int kind) // 0 low-pass, 1 high-pass, 2 band-pass (0 dB peak)
		{
			const double w = 2 * M_PI * f / fs, al = std::sin(w) / (2 * Q), co = std::cos(w), a0 = 1 + al;
			Bq q;
			if (kind == 0) { q.b0 = (1 - co) / 2; q.b1 = 1 - co; q.b2 = (1 - co) / 2; }
			else if (kind == 1) { q.b0 = (1 + co) / 2; q.b1 = -(1 + co); q.b2 = (1 + co) / 2; }
			else { q.b0 = al; q.b1 = 0; q.b2 = -al; }
			q.b0 /= a0; q.b1 /= a0; q.b2 /= a0; q.a1 = -2 * co / a0; q.a2 = (1 - al) / a0;
			return q;
		}
		double run(double x)
		{
			const double y = b0 * x + z1;
			z1 = b1 * x - a1 * y + z2;
			z2 = b2 * x - a2 * y;
			return y;
		}
	};
	Bq m_lp, m_hp, m_bp[kBands][2];
	std::string m_name[kBands];
	double m_k = 0.05, m_s[kBands + 2] = {}, m_at[kBands + 2] = {}, m_g[kBands + 2] = {}; // m_g: audioTaper(m_s) as of m_at
};

} // namespace cm

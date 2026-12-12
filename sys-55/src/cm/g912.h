// 912: the envelope follower (fig. 19; docs/circuit.md). Two parts. The follower turns a signal's level into a control voltage,
// on a log scale: the manual's table (and a 912 measured to it, modularsynthesis.com) gives, for a sine of 31 mV / 127 mV / 500 mV /
// 1 V / 2 V / 4 V peak to peak, 2.4 / 3.5 / 4.5 / 5.0 / 5.5 / 6.0 V: about 5 V + 0.5 V per doubling of the 1 V level. RESPONSE
// (SHORT, MEDIUM, LONG) sets how fast it falls (assumed: 10, 50, 250 ms). The comparator gives a trigger while CONTROL IN (normalled
// to the follower's output) is above THRESHOLD (0 .. 6 V), with a little hysteresis (0.1 .. 0.3 V measured: 0.15 V here).
#pragma once

#include <algorithm>
#include <cmath>

#include "module.h"

namespace cm {

class G912 : public Module {
public:
	enum { kSig, kEnvOut, kCtlIn, kTrigOut };
	enum { cResponse, cThreshold };
	static constexpr double kHigh = 5.0, kHyst = 0.15;

	G912()
	{
		addIn("SIGNAL IN");
		addOut("ENVELOPE OUT");
		addIn("CONTROL IN");
		addOut("TRIGGER OUT");
		addControl("RESPONSE", 1, 3);
		addControl("THRESHOLD", 0.6);
	}
	const char *type() const override { return "912"; }
	void prepare(double fs) override
	{
		m_fs = fs;
		m_pk = m_out = 0;
		m_on = false;
	}
	// the follower's output for a steady sine of `pp` volts peak to peak
	static double law(double pp) { return pp < 1e-3 ? 0.0 : std::max(0.0, 5.0 + 0.5 * std::log2(pp)); }

	void tick(const Bus &) override
	{
		static constexpr double kFall[3] = {0.010, 0.050, 0.250};
		const double x = std::fabs(jacks[kSig].readSum());
		const double fall = kFall[std::clamp(int(c(cResponse)), 0, 2)];
		// a peak detector (instant rise, falling with the response time), its peak doubled to peak to peak
		m_pk = x > m_pk ? x : m_pk * std::exp(-1.0 / (fall * m_fs));
		const double target = law(2.0 * m_pk);
		m_out += (target - m_out) * (1.0 - std::exp(-1.0 / (0.002 * m_fs))); // (the output's own smoothing)
		jacks[kEnvOut].out = m_out;
		const double v = jacks[kCtlIn].read(m_out), th = c(cThreshold) * 6.0;
		if (v > th + kHyst / 2) m_on = true;
		else if (v < th - kHyst / 2) m_on = false;
		jacks[kTrigOut].out = m_on ? kHigh : 0.0;
	}

private:
	double m_fs = 96000, m_pk = 0, m_out = 0;
	bool m_on = false;
};

} // namespace cm

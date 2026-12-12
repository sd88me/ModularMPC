// 902: the voltage-controlled amplifier (Service Manual fig. 9; docs/circuit.md).
// Differential: the lower SIGNAL INPUT is subtracted from the upper, and the two outputs are differential (the upper inverted), so
// OUTPUT here is in phase with SIGNAL IN 1 and OUTPUT INV is its inverse. The FIXED CONTROL VOLTAGE pot (0 .. 6) and three CONTROL
// INPUTS add. The functional description: gain 2 (6 dB) at 6 V, about 3 at the most the sum reaches (7.5 V); the alignment: at
// 6 V a 0 dB input gives +5 .. +7 dB, at 0 V the output is at least 60 dB down, and -6 V on an input cuts it off completely.
// LINEAR: the gain is the control voltage over 3. EXPONENTIAL: the same gain at 6 V, 12 dB per volt below it (as the UC Santa Cruz EMS
// notes give it; not a maker's document), and above 6 V no more than the linear law (so 3 at 7.5 V); faded to nothing below half a volt.
#pragma once

#include <algorithm>
#include <cmath>

#include "module.h"

namespace cm {

class G902 : public Module {
public:
	enum { kSig1, kSig2, kCv1, kCv2, kCv3, kOut, kOutInv };
	enum { cFixed, cResponse };
	enum { kLinear, kExponential };

	G902()
	{
		addIn("SIGNAL IN 1");
		addIn("SIGNAL IN 2");
		addIn("CONTROL IN 1");
		addIn("CONTROL IN 2");
		addIn("CONTROL IN 3");
		addOut("OUTPUT");
		addOut("OUTPUT INV");
		addControl("FIXED CONTROL VOLTAGE", 0);
		addControl("RESPONSE", kExponential, 2);
		through("SIGNAL IN 1", "OUTPUT");
	}
	const char *type() const override { return "902"; }
	void prepare(double fs) override { m_k = 1 - std::exp(-1 / (0.0008 * fs)); m_gain = 0; }

	static double gainFor(double volts, bool exponential)
	{
		const double v = std::clamp(volts, -6.0, 7.5);
		const double lin = std::max(0.0, v) / 3.0;
		if (!exponential)
			return lin;
		return std::min(lin, 2.0 * std::pow(10.0, (v - 6.0) * 12.0 / 20.0)) * std::clamp(v / 0.5, 0.0, 1.0);
	}

	void tick(const Bus &) override
	{
		const double v = c(cFixed) * 6.0 + jacks[kCv1].read() + jacks[kCv2].read() + jacks[kCv3].read();
		m_gain += m_k * (gainFor(v, c(cResponse) > 0.5) - m_gain); // (a little smoothing: the control path has finite bandwidth)
		const double y = (jacks[kSig1].readSum() - jacks[kSig2].readSum()) * m_gain;
		jacks[kOut].out = y;
		jacks[kOutInv].out = -y;
	}

private:
	double m_k = 0.05, m_gain = 0;
};

} // namespace cm

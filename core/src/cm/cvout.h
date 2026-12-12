// CV OUT: four of the rack's voltages sent to the MPC's rear CV / Gate outputs (core/src/cv_port.h does the sending, from the
// plugin's worker thread). Each channel picks a port (off, or 1-8) and a mode: CV (0..5 V as it is; below 0 is 0), GATE (5 V
// while the input is above 1 V, held long enough to be sent) or BIPOLAR (+2.5 V added, for pitch and bipolar signals).
#pragma once

#include <algorithm>
#include <atomic>

#include "module.h"

namespace cm {

class CvOut : public Module {
public:
	const CvOut *cvOut() const override { return this; }
	static constexpr int kChannels = 4, kPorts = 8;
	static constexpr double kFullScale = 5.0, kGateAbove = 1.0, kGateBelow = 0.8, kGateHold = 0.010; // V, V, V, s
	enum Mode { kCv, kGate, kBipolar };

	CvOut()
	{
		for (int i = 0; i < kChannels; ++i) {
			static const char *in[] = {"IN 1", "IN 2", "IN 3", "IN 4"};
			addIn(in[i]);
		}
		static const char *port[] = {"PORT 1", "PORT 2", "PORT 3", "PORT 4"}, *mode[] = {"MODE 1", "MODE 2", "MODE 3", "MODE 4"};
		for (int i = 0; i < kChannels; ++i)
			addControl(port[i], 0, kPorts + 1);
		for (int i = 0; i < kChannels; ++i)
			addControl(mode[i], kCv, 3);
		keepAllControls();
	}
	const char *type() const override { return "CV OUT"; }
	int oversample() const override { return 0; }
	void prepare(double fs) override
	{
		m_hold = int(kGateHold * fs);
		for (int i = 0; i < kChannels; ++i)
			m_left[i] = 0, m_high[i] = false;
	}
	void tick(const Bus &) override
	{
		for (int i = 0; i < kChannels; ++i) {
			const double v = jacks[size_t(i)].read();
			const int mode = int(c(kChannels + i));
			double out = v;
			if (mode == kGate) {
				if (v > kGateAbove) {
					if (!m_high[i])
						m_left[i] = m_hold;
					m_high[i] = true;
				} else if (v < kGateBelow) {
					m_high[i] = false;
				}
				const bool on = m_high[i] || m_left[i] > 0;
				if (m_left[i] > 0)
					--m_left[i];
				out = on ? kFullScale : 0.0;
			} else if (mode == kBipolar) {
				out = v + kFullScale / 2;
			}
			m_value[i].store(float(std::clamp(out / kFullScale, 0.0, 1.0)), std::memory_order_relaxed);
		}
	}
	// for the sender (another thread)
	int port(int channel) const { return int(c(channel)) - 1; }                    // 0..7, -1: off
	float value(int channel) const { return m_value[channel].load(std::memory_order_relaxed); } // 0..1 of full scale

private:
	std::atomic<float> m_value[kChannels] = {};
	int m_hold = 480, m_left[kChannels] = {};
	bool m_high[kChannels] = {};
};

} // namespace cm

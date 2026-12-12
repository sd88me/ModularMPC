// Module 110: VCO - VCF - VCA (Service Notes p.2; docs/circuit.md). Jacks and controls carry the panel's names.
// Normals: VCO OUT -> VCF SIG IN 1; VCF -> VCA SIG IN 1; the keyboard CV bus -> VCO MOD IN 1 and VCF MOD IN 1;
// VCF MOD IN 2's jack -> VCA MOD IN 1; MANUAL -> EXT PW MOD.
#pragma once

#include <cmath>

#include "module.h"
#include "parts.h"
#include "vco110.h"

namespace cm {

class Module110 : public Module {
public:
	enum { kPwIn, kVcoOut, kVcfIn1, kVcfIn2, kVcaIn1, kVcaIn2, kVcaLow, kVcaHigh, kVcoMod1, kVcoMod2, kVcfMod1, kVcfMod2, kVcaMod1, kVcaMod2 };
	enum {
		cPw, cWave, cRange, cPitch, cVcfIn1, cVcfIn2, cCutoff, cRes, cVcaIn1, cVcaIn2, cGain,
		cVcoMod1, cVcoMod2, cVcfMod1, cVcfMod2, cVcaMod1, cVcaMod2
	};

	static constexpr double kPwMax = 9.36; // the MANUAL source: 10 % duty at the slider's top (VR11)

	Module110()
	{
		addIn("EXT PW MOD");
		addOut("VCO OUT");
		addIn("VCF SIG IN 1");
		addIn("VCF SIG IN 2");
		addIn("VCA SIG IN 1");
		addIn("VCA SIG IN 2");
		addOut("VCA OUT LOW");
		addOut("VCA OUT HIGH");
		addIn("VCO MOD IN 1");
		addIn("VCO MOD IN 2");
		addIn("VCF MOD IN 1");
		addIn("VCF MOD IN 2");
		addIn("VCA MOD IN 1");
		addIn("VCA MOD IN 2");
		addControl("PW", 0);
		addControl("WAVE", 1, 3); // 0 triangle, 1 saw, 2 pulse
		addControl("RANGE", 2, 5); // 32' 16' 8' 4' 2'
		addControl("PITCH", 0.5);
		addControl("VCF SIG 1", 0.85);
		addControl("VCF SIG 2", 0);
		addControl("CUTOFF", 0.7);
		addControl("RES", 0);
		addControl("VCA SIG 1", 0.9);
		addControl("VCA SIG 2", 0);
		addControl("INITIAL GAIN", 0);
		addControl("VCO MOD 1", 1);
		addControl("VCO MOD 2", 0);
		addControl("VCF MOD 1", 0.5);
		addControl("VCF MOD 2", 0);
		addControl("VCA MOD 1", 0);
		addControl("VCA MOD 2", 0);
		tuningControls({"RANGE", "PITCH"});
	}
	const char *type() const override { return "110"; }

	void prepare(double fs) override
	{
		m_fs = fs;
		m_c.prepare(fs);
		m_vco.reset();
		m_pitch.reset();
		m_vcf.prepare(fs);
		m_vca.prepare(fs);
	}

	void tick(const Bus &bus) override
	{
		m_c.tick(controls);

		// ---- VCO
		const double mod = potCurrent(jacks[kVcoMod1].read(bus.cv), m_c.log(cVcoMod1), 100e3, 100e3) +
		                   potCurrent(jacks[kVcoMod2].read(), m_c.log(cVcoMod2), 100e3, 100e3);
		const double hz = m_pitch.hz(mod, int(c(cRange)), m_c.lin(cPitch));
		const double pwV = jacks[kPwIn].read(kPwMax);
		const double duty = std::clamp(0.5 - potCurrent(pwV, m_c.lin(cPw), 100e3, 220e3) * 47e3 / Vco110::kSawPk, 0.0, 1.0);
		const Vco110::Waves w = m_vco.tick(hz / m_fs, duty);
		const int wave = int(c(cWave));
		const double vco = wave == 0 ? w.tri : wave == 1 ? w.saw : w.pulse;
		jacks[kVcoOut].out = vco;

		// ---- VCF
		const double sig = potCurrent(jacks[kVcfIn1].readSum(vco), m_c.log(cVcfIn1), 100e3, 100e3) +
		                   potCurrent(jacks[kVcfIn2].readSum(), m_c.log(cVcfIn2), 100e3, 100e3);
		const double iCut = potCurrent(jacks[kVcfMod1].read(bus.cv), m_c.lin(cVcfMod1), 100e3, 100e3) +
		                    potCurrent(jacks[kVcfMod2].read(), m_c.lin(cVcfMod2), 100e3, 100e3) + potCurrent(15.0, m_c.lin(cCutoff), 100e3, 150e3);
		const double vcf = m_vcf.tick(sig, iCut, m_c.lin(cRes));

		// ---- VCA
		const double isig = potCurrent(jacks[kVcaIn1].readSum(vcf), m_c.log(cVcaIn1), 100e3, 180e3) +
		                    potCurrent(jacks[kVcaIn2].readSum(), m_c.log(cVcaIn2), 100e3, 180e3);
		const double norm1 = jacks[kVcfMod2].read();
		const double icv = potCurrent(jacks[kVcaMod1].read(norm1), m_c.lin(cVcaMod1), 100e3, 100e3) +
		                   potCurrent(jacks[kVcaMod2].read(), m_c.lin(cVcaMod2), 100e3, 100e3) + potCurrent(15.0, m_c.lin(cGain), 100e3, 150e3);
		const double high = m_vca.tick(isig, icv);
		jacks[kVcaHigh].out = high;
		jacks[kVcaLow].out = high * VcaBoard::kLow;
	}

	const Vcf110 &vcf() const { return m_vcf.filter(); }

private:
	double m_fs = 96000;
	Smoothed m_c;
	Vco110 m_vco;
	VcoPitch m_pitch;
	VcfBoard m_vcf;
	VcaBoard m_vca;
};

} // namespace cm

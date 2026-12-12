// An open-source Rack module as one of ours (the shim is in core/rack-compat): its parameters as controls, its inputs and
// outputs as jacks, polyphony carried by the cables. Volts pass straight through. Lights and anything a module keeps outside its
// parameters are not hosted.
#pragma once

#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>
#include <vector>

#include <rack.hpp>

#include "module.h"

namespace cm {

class Hosted : public Module {
public:
	using Names = std::vector<std::pair<int, const char *>>; // the module's own number, our name

	Hosted(rack::engine::Module *m, const char *type, const Names &params, const Names &inputs, const Names &outputs)
	    : m_m(m), m_type(type)
	{
		for (const auto &p : params) {
			rack::engine::ParamQuantity *q = m->paramQuantities[size_t(p.first)];
			const bool stepped = q->snapEnabled || dynamic_cast<rack::engine::SwitchQuantity *>(q);
			const int steps = stepped ? int(std::lround(q->maxValue - q->minValue)) + 1 : 0;
			const float span = q->maxValue - q->minValue;
			addControl(p.second, stepped ? double(std::lround(q->defaultValue - q->minValue)) : double((q->defaultValue - q->minValue) / span), steps);
			if (!q->randomizeEnabled) controls.back().random = Control::kKeep; // (the module's author says so)
			m_params.push_back({p.first, q->minValue, stepped ? 1.f : span});
		}
		for (const auto &p : inputs) {
			addIn(p.second);
			m_in.push_back(p.first);
		}
		for (const auto &p : outputs) {
			addOut(p.second);
			m_out.push_back(p.first);
		}
	}
	std::unique_ptr<Module> tuned(std::initializer_list<const char *> n) { tuningControls(n); return std::unique_ptr<Module>(this); } // (from a new Hosted)
	const char *type() const override { return m_type; }
	int oversample() const override { return 1; }
	void prepare(double fs) override
	{
		m_args.sampleRate = float(fs);
		m_args.sampleTime = float(1 / fs);
		m_args.frame = 0;
		rack::engine::Module::SampleRateChangeEvent e;
		e.sampleRate = m_args.sampleRate;
		e.sampleTime = m_args.sampleTime;
		m_m->onSampleRateChange(e);
	}
	void tick(const Bus &) override
	{
		// Rack's random numbers start empty (it seeds them from the clock when it starts): seeded once here, the same way every run
		if (!rack::random::local().isSeeded()) rack::random::local().seed(0x9E3779B97F4A7C15ull, 0xD1B54A32D192ED03ull);
		for (size_t i = 0; i < m_params.size(); ++i)
			m_m->params[size_t(m_params[i].number)].value = m_params[i].low + float(controls[i].value) * m_params[i].scale;
		for (size_t i = 0; i < m_in.size(); ++i) {
			rack::engine::Port &p = m_m->inputs[size_t(m_in[i])];
			const int n = jacks[i].netChannels();
			p.channels = uint8_t(n);
			for (int c = 0; c < n; ++c)
				p.voltages[c] = float(jacks[i].readVoice(c));
		}
		const size_t first = m_in.size();
		for (size_t i = 0; i < m_out.size(); ++i) {
			rack::engine::Port &p = m_m->outputs[size_t(m_out[i])];
			p.channels = jacks[first + i].plugged ? uint8_t(std::max<int>(p.channels, 1)) : 0;
		}
		m_m->process(m_args);
		++m_args.frame;
		for (size_t i = 0; i < m_out.size(); ++i) {
			const rack::engine::Port &p = m_m->outputs[size_t(m_out[i])];
			Jack &j = jacks[first + i];
			j.channels = std::max<int>(p.channels, 1);
			for (int c = 0; c < j.channels; ++c)
				j.setVoltage(c, p.voltages[c]);
		}
	}

private:
	struct Param {
		int number;
		float low, scale;
	};
	std::unique_ptr<rack::engine::Module> m_m;
	const char *m_type;
	std::vector<Param> m_params;
	std::vector<int> m_in, m_out;
	rack::engine::Module::ProcessArgs m_args{};
};

} // namespace cm

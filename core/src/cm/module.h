// A module in the case: jacks that carry volts, controls 0..1 (or switch positions), and one sample of its circuit per tick().
// Audio is about +-5 V, CV 1 V/oct, gates kGate. The rack runs every module at twice the host rate.
#pragma once

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

namespace cm {

constexpr double kGate = 13.6, kGateLow = -0.96, kTrig = 15.0; // the 180 keyboard's GATE OUT (-0.96 / +13.6 V) and TRIG (+15 V, 2 ms)

struct Jack {
	const char *name = "";
	bool isOutput = false;
	double out = 0;                 // an output jack's voltage
	bool plugged = false;           // any cable here (breaks the jack's normal)
	std::vector<const Jack *> net;  // the outputs on this jack's net (set by the rack)

	// Polyphony: a cable carries up to 16 voices; `out` is the first. A mono module reads and writes only that.
	static constexpr int kVoices = 16;
	int channels = 1;
	double more[kVoices - 1] = {};
	double voltage(int c) const { return channels == 1 || c == 0 ? out : c < channels ? more[c - 1] : 0; } // mono: to every voice
	void setVoltage(int c, double v) { (c ? more[c - 1] : out) = v; }
	int netChannels() const // the most voices of any output on the net (0: none there)
	{
		int n = 0;
		for (const Jack *j : net)
			n = std::max(n, j->channels);
		return plugged ? n : 0;
	}
	double readVoice(int c, double normal = 0) const
	{
		if (!plugged)
			return normal;
		double s = 0;
		for (const Jack *j : net)
			s += j->voltage(c);
		return net.empty() ? 0 : s / double(net.size());
	}
	double readSum(double normal = 0) const // every voice mixed (an audio output's view)
	{
		const int n = netChannels();
		if (n <= 1)
			return read(normal);
		double s = 0;
		for (int c = 0; c < n; ++c)
			s += readVoice(c);
		return s;
	}

	// What an input sees: its normal when nothing is plugged in; else the net, outputs sharing it through their equal
	// 1k output resistors (a net of inputs only is pulled to 0 by their pots).
	double read(double normal = 0) const
	{
		if (!plugged)
			return normal;
		if (net.size() == 1)
			return net[0]->out;
		double s = 0;
		for (const Jack *j : net)
			s += j->out;
		return net.empty() ? 0 : s / double(net.size());
	}
};

struct Control {
	const char *name = "";
	double value = 0;  // sliders / knobs 0..1; switches: position 0..steps-1
	int steps = 0;     // 0 = continuous
	enum Random : unsigned char { kFree, kTuning, kKeep };
	Random random = kFree; // what Randomise may do with it: anything; only if the user includes tuning; nothing
};

// The case's keyboard bus (the 190 / 191J DIN bus).
struct Bus {
	double cv = 0, gate = 0, trig = 0;
};

// What a module can be besides a module (declared in output.h, midicv.h and cvout.h).
struct AudioSink;
struct MidiSink;
class MidiCv;
class MidiExp;
class StripModule;
class CvOut;

class Module {
public:
	virtual ~Module() = default;
	virtual const char *type() const = 0;
	virtual void prepare(double fs) = 0; // fs: the rack's (oversampled) rate
	virtual void tick(const Bus &bus) = 0;

	std::vector<Jack> jacks;
	std::vector<Control> controls;
	std::vector<std::vector<int>> links; // jacks wired together inside the module (multiples)
	std::vector<const char *> lampNames;  // the panel's lamps, in the order of lamps()' bits
	// The rate it wants, times the host's: 2 for circuit models, 1 for modules that anti-alias themselves, 0 for no say.
	virtual int oversample() const { return 2; }
	virtual void seed(unsigned) {}        // modules with noise: a different one in each slot
	virtual unsigned lamps() const { return 0; } // which are lit; short flashes are held long enough to be seen

	// The rack asks a module what else it is. (Not dynamic_cast: it fails for a module from a pack, another library.)
	virtual AudioSink *audioSink() { return nullptr; }
	virtual MidiSink *midiSink() { return nullptr; }
	virtual MidiCv *midiCv() { return nullptr; }
	virtual MidiExp *midiExp() { return nullptr; }
	virtual StripModule *strip() { return nullptr; }
	virtual const CvOut *cvOut() const { return nullptr; }

	// What a module keeps that is not a knob (a sequence, a sample's name): saved with the patch and the presets, at most 64 KB, any bytes.
	// Both are called off the audio thread. saveData() may run while tick() does, so keep what it reads in fixed-size members. loadData("")
	// means a patch with nothing saved: go back to the start.
	virtual std::string saveData() const { return {}; }
	virtual void loadData(const std::string &) {}

	// Bypass: the module is not run; each pair copies an input to an output and every other output is silent.
	std::vector<std::pair<int, int>> bypassRoutes;
	void through(const std::string &in, const std::string &out)
	{
		const int i = jack(in), o = jack(out);
		if (i >= 0 && o >= 0)
			bypassRoutes.push_back({i, o});
	}

	int jack(const std::string &n) const
	{
		for (size_t i = 0; i < jacks.size(); ++i)
			if (n == jacks[i].name)
				return int(i);
		return -1;
	}
	int control(const std::string &n) const
	{
		for (size_t i = 0; i < controls.size(); ++i)
			if (n == controls[i].name)
				return int(i);
		return -1;
	}
	void set(const std::string &n, double v)
	{
		const int i = control(n);
		if (i >= 0)
			controls[size_t(i)].value = v;
	}

protected:
	void addIn(const char *n) { jacks.push_back({n, false, 0, false, {}}); }
	void addOut(const char *n) { jacks.push_back({n, true, 0, false, {}}); }
	void addControl(const char *n, double v, int steps = 0) { controls.push_back({n, v, steps}); }
	// Randomise (the Actions menu) moves every control but push buttons, unless the module says otherwise, by name, after adding them:
	void tuningControls(std::initializer_list<const char *> n) { for (const char *s : n) mark(s, Control::kTuning); } // an oscillator's pitch and range
	void keepControls(std::initializer_list<const char *> n) { for (const char *s : n) mark(s, Control::kKeep); }     // a run switch, a port's set-up, a test tone
	void keepAllControls() { for (Control &k : controls) k.random = Control::kKeep; }
	void mark(const std::string &n, Control::Random r) { const int i = control(n); if (i >= 0) controls[size_t(i)].random = r; }
	void addLamps(std::initializer_list<const char *> n) { lampNames.insert(lampNames.end(), n); }
	double c(int i) const { return controls[size_t(i)].value; }
};

// A lamp's flash, stretched to a length the eye (and the screen) can catch.
struct Flash {
	static constexpr double kSeconds = 0.1;
	int left = 0;
	void tick(bool on, double fs)
	{
		if (on)
			left = int(kSeconds * fs);
		else if (left > 0)
			--left;
	}
	bool lit() const { return left > 0; }
};

// The VCA / VCF / EQ outputs' pair of lamps (130 p.5): green while a changing signal is there (Q9 - Q11: AC coupled through C6 .047 /
// R38 100k, about 0.06 V), red when a peak passes about +9.2 V (Q6 / Q7), which also puts the green out (Q8 / D3).
struct SignalLamps {
	double fs = 96000, k = 0, low = 0;
	Flash green, red;
	void prepare(double rate)
	{
		fs = rate;
		k = 1 - std::exp(-2 * 3.141592653589793 * 34 / rate);
		low = 0;
		green = red = Flash();
	}
	void tick(double v)
	{
		low += k * (v - low);
		green.tick(std::fabs(v - low) > 0.06, fs);
		red.tick(v > 9.2, fs);
	}
	unsigned bits() const { return red.lit() ? 2u : green.lit() ? 1u : 0u; } // bit 0 green, bit 1 red
};

// ---- panel parts -------------------------------------------------------------------------------------------------------------
// Audio ("A") taper: 15 % of the track at mid travel.
inline double audioTaper(double x)
{
	constexpr double k = 3.469;
	return std::expm1(k * std::clamp(x, 0.0, 1.0)) / std::expm1(k);
}
// The same pot wired the other way round (the 110's RESONANCE: the signal is on terminal 1).
inline double reverseAudioTaper(double x) { return 1.0 - audioTaper(1.0 - x); }

// The current a pot (resistance p, wiper at fraction a, driven by v) puts into a virtual ground through r.
inline double potCurrent(double v, double a, double p, double r) { return v * a / (r + a * (1 - a) * p); }

} // namespace cm

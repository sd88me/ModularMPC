// Randomise (the ACTIONS menu): new places for the knobs and switches of a patch or a module. The rule, on its own so that it can be tested.
// VCV Rack's own Randomize gives every parameter a uniform value over its range and a switch any of its positions; at 100 % this does the same.
// Below that a knob goes anywhere within `amount` of where it is (cut to its range), so pressing it often lets a sound wander instead of pulling
// every knob to the middle, as a blend with a random value would; a switch is drawn again with a chance of `amount`.
#pragma once
#include <algorithm>
#include <cmath>
#include <random>

namespace cm {

template <class Rng> double randomised(double now, double amount, int steps, Rng &rng)
{
	std::uniform_real_distribution<double> uniform(0.0, 1.0);
	amount = std::clamp(amount, 0.0, 1.0);
	if (steps > 1) { // a switch: `now` and the result are 0 .. 1, a position / (steps - 1)
		if (uniform(rng) >= amount) return now;
		return double(std::min(steps - 1, int(uniform(rng) * steps))) / (steps - 1);
	}
	const double low = std::max(0.0, now - amount), high = std::min(1.0, now + amount);
	return low + (high - low) * uniform(rng);
}

} // namespace cm

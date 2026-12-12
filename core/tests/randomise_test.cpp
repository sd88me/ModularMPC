// core/src/randomise.h: g++ -std=c++17 -I core/src core/tests/randomise_test.cpp -o /tmp/t && /tmp/t
#include <cstdio>
#include <set>

#include "randomise.h"

static int bad = 0;
static void check(bool ok, const char *what) { std::printf("%s %s\n", ok ? "PASS" : "FAIL", what); bad += !ok; }

int main()
{
	std::mt19937_64 rng(1);
	auto all = [&](double now, double amount, int steps, auto test) { for (int i = 0; i < 200000; ++i) if (!test(cm::randomised(now, amount, steps, rng))) return false; return true; };
	check(all(0.37, 0.0, 0, [](double v) { return v == 0.37; }) && all(1.0 / 3, 0.0, 4, [](double v) { return v == 1.0 / 3; }), "0 % moves nothing");
	check(all(0.5, 0.1, 0, [](double v) { return v >= 0.4 && v <= 0.6; }), "10 % stays within 10 % of the knob");
	check(all(0.02, 0.1, 0, [](double v) { return v >= 0 && v <= 0.12; }) && all(1, 1, 0, [](double v) { return v >= 0 && v <= 1; }), "never past the ends");
	int low = 0, n = 100000;
	for (int i = 0; i < n; ++i) low += cm::randomised(0.9, 1.0, 0, rng) < 0.5;
	check(std::abs(low - n / 2) < 800, "100 % is spread over the whole range, wherever the knob was");
	int count[4] = {};
	for (int i = 0; i < n; ++i) ++count[int(cm::randomised(0, 1.0, 4, rng) * 3 + 0.5)];
	bool even = true;
	for (int c : count) even = even && std::abs(c - n / 4) < 700;
	check(even, "a switch at 100 %: every position as likely");
	int moved = 0;
	for (int i = 0; i < n; ++i) moved += cm::randomised(0, 0.2, 4, rng) != 0;
	check(std::abs(moved - int(n * 0.2 * 0.75)) < 600, "a switch at 20 %: one in five is drawn again");
	// pressed often at a small amount, the knobs do not gather in the middle (the spread stays about that of a uniform one: 1/12)
	double sum = 0, sq = 0;
	for (int k = 0; k < 4000; ++k) {
		double v = std::uniform_real_distribution<double>(0, 1)(rng);
		for (int i = 0; i < 200; ++i) v = cm::randomised(v, 0.2, 0, rng);
		sum += v; sq += v * v;
	}
	const double var = sq / 4000 - sum * sum / 16e6;
	std::printf("     spread after 200 presses at 20 %%: %.4f (uniform: 0.0833)\n", var);
	check(var > 0.06, "many small presses do not pull the knobs to the middle");
	return bad ? 1 : 0;
}

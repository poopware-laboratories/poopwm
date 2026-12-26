#include "poopwm/core/mode.h"

#include "poop_test.h"

#include <stdbool.h>
#include <stddef.h>

// They have to come in this order, and then nothing.
static void assert_order(const struct poop_mode *modes, int count,
	const int *order, int order_count) {
	int previous = -1;
	for (int i = 0; i < order_count; i++) {
		previous = poop_mode_next(modes, count, previous);
		assert_int_equal(previous, order[i]);
	}
	assert_int_equal(poop_mode_next(modes, count, previous), -1);
}

POOP_TEST(mode_next, normal, the_fastest_at_the_preferred_size) {
	static const struct poop_mode modes[] = {
		{1920, 1080, 60000, true},
		{2560, 1440, 200000, false},
		{1920, 1080, 143981, false},
		{1920, 1080, 180003, false},
		{1280, 720, 240000, false},
	};
	assert_int_equal(poop_mode_next(modes, 5, -1), 3);
}

POOP_TEST(mode_next, edge, each_comes_once) {
	static const struct poop_mode modes[] = {
		{1280, 720, 60000, false},
		{1920, 1080, 60000, false},
		{1920, 1080, 60000, true},
		{3840, 2160, 30000, false},
		{1920, 1080, 75000, false},
		{1280, 720, 75000, false},
		{1920, 1080, 60000, false},
	};
	static const int order[] = {4, 2, 1, 6, 3, 5, 0};
	assert_order(modes, 7, order, 7);
}

POOP_TEST(mode_next, edge, without_a_preference_the_first_counts) {
	static const struct poop_mode modes[] = {
		{1280, 1024, 60000, false},
		{1920, 1200, 60000, false},
		{1280, 1024, 75000, false},
	};
	static const int order[] = {2, 0, 1};
	assert_order(modes, 3, order, 3);
}

// A broken monitor may report anything.
POOP_TEST(mode_next, failure, nonsense_has_an_order_too) {
	assert_int_equal(poop_mode_next(NULL, 0, -1), -1);
	static const struct poop_mode modes[] = {
		{0, 0, 0, false},
		{65535, 65535, 60000, false},
		{65535, 65534, 60000, false},
	};
	static const int order[] = {0, 1, 2};
	assert_order(modes, 3, order, 3);
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(mode_next, normal, the_fastest_at_the_preferred_size),
		POOP_CASE(mode_next, edge, each_comes_once),
		POOP_CASE(mode_next, edge, without_a_preference_the_first_counts),
		POOP_CASE(mode_next, failure, nonsense_has_an_order_too),
	};
	return POOP_RUN(cases);
}

#include "poopwm/core/x11_hints.h"

#include "poop_test.h"

#include "poopwm/core/pull.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// What the first number of a property says about the others.
#define HAS_MIN (1U << 4U)
#define HAS_MAX (1U << 5U)
#define HAS_STEPS (1U << 6U)
#define HAS_BASE (1U << 8U)
#define HAS_INPUT (1U << 0U)
#define HAS_ICON (1U << 2U)

enum { HINTS = 9 }; // how many numbers WM_HINTS has

// WM_NORMAL_HINTS, by the places of its numbers.
struct sizes {
	uint32_t flags;
	uint32_t unused[4];
	uint32_t min[2];
	uint32_t max[2];
	uint32_t step[2];
	uint32_t aspects[4];
	uint32_t base[2];
	uint32_t gravity;
};

static struct poop_limits read_sizes(const struct sizes *sizes, size_t count) {
	return poop_x11_limits(&sizes->flags, count);
}

static void expect_limits(struct poop_limits limits, int min_width,
	int min_height, int max_width, int max_height) {
	assert_int_equal(limits.min_width, min_width);
	assert_int_equal(limits.min_height, min_height);
	assert_int_equal(limits.max_width, max_width);
	assert_int_equal(limits.max_height, max_height);
}

enum { ALL = sizeof(struct sizes) / sizeof(uint32_t) };

POOP_TEST(x11_limits, normal, tells_how_small_and_how_large) {
	const struct sizes both = {
		.flags = HAS_MIN | HAS_MAX, .min = {100, 60}, .max = {800, 600}};
	expect_limits(read_sizes(&both, ALL), 100, 60, 800, 600);
	const struct sizes one = {
		.flags = HAS_MIN, .min = {100, 60}, .max = {800, 600}};
	expect_limits(read_sizes(&one, ALL), 100, 60, 0, 0);
}

// Terminals say it like this.
POOP_TEST(x11_limits, edge, the_base_can_stand_for_the_smallest) {
	const struct sizes base = {
		.flags = HAS_BASE | HAS_STEPS, .step = {8, 16}, .base = {20, 30}};
	expect_limits(read_sizes(&base, ALL), 20, 30, 0, 0);
	const struct sizes both = {
		.flags = HAS_BASE | HAS_MIN, .min = {100, 60}, .base = {20, 30}};
	expect_limits(read_sizes(&both, ALL), 100, 60, 0, 0);
}

// Before 1993, there was no base.
POOP_TEST(x11_limits, edge, older_apps_say_less) {
	const struct sizes old = {
		.flags = HAS_BASE | HAS_MAX, .max = {800, 600}, .base = {20, 30}};
	expect_limits(read_sizes(&old, ALL - 3), 0, 0, 800, 600);
}

POOP_TEST(x11_limits, failure, nonsense_counts_as_none) {
	const struct sizes huge = {.flags = HAS_MIN | HAS_MAX,
		.min = {UINT32_MAX, 60},
		.max = {800, INT32_MAX}};
	expect_limits(read_sizes(&huge, ALL), 0, 60, 800, 0);
	const struct sizes crossed = {
		.flags = HAS_MIN | HAS_MAX, .min = {100, 60}, .max = {99, 60}};
	expect_limits(read_sizes(&crossed, ALL), 100, 60, 0, 60);
	const struct sizes both = {
		.flags = HAS_MIN | HAS_MAX, .min = {100, 60}, .max = {800, 600}};
	expect_limits(read_sizes(&both, 8), 100, 60, 0, 0);
	expect_limits(read_sizes(&both, 1), 0, 0, 0, 0);
	expect_limits(poop_x11_limits(NULL, 0), 0, 0, 0, 0);
	expect_limits(read_sizes(&both, 9), 100, 60, 800, 600);
}

POOP_TEST(x11_focus, normal, knows_all_four_ways) {
	const uint32_t yes[HINTS] = {HAS_INPUT, 1};
	const uint32_t no[HINTS] = {HAS_INPUT, 0};
	assert_int_equal(poop_x11_focus(yes, HINTS, false), POOP_X11_FOCUS_GIVEN);
	assert_int_equal(poop_x11_focus(yes, HINTS, true), POOP_X11_FOCUS_TOLD);
	assert_int_equal(poop_x11_focus(no, HINTS, true), POOP_X11_FOCUS_TAKEN);
	assert_int_equal(poop_x11_focus(no, HINTS, false), POOP_X11_FOCUS_NEVER);
}

POOP_TEST(x11_focus, edge, an_app_that_says_nothing_gets_it) {
	const uint32_t other[HINTS] = {HAS_ICON, 0};
	assert_int_equal(poop_x11_focus(other, HINTS, false), POOP_X11_FOCUS_GIVEN);
	assert_int_equal(poop_x11_focus(NULL, 0, false), POOP_X11_FOCUS_GIVEN);
	assert_int_equal(poop_x11_focus(NULL, 0, true), POOP_X11_FOCUS_TOLD);
}

POOP_TEST(x11_focus, failure, half_a_property_says_nothing) {
	const uint32_t no[HINTS] = {HAS_INPUT, 0};
	assert_int_equal(poop_x11_focus(no, 1, false), POOP_X11_FOCUS_GIVEN);
	assert_int_equal(poop_x11_focus(no, 2, false), POOP_X11_FOCUS_NEVER);
}

static bool floats(const char *first, const char *second) {
	const char *const types[] = {first, second};
	return poop_x11_floats(types, second != NULL ? 2 : 1);
}

POOP_TEST(x11_type, normal, dialogs_float_and_windows_do_not) {
	assert_true(floats("_NET_WM_WINDOW_TYPE_DIALOG", NULL));
	assert_true(floats("_NET_WM_WINDOW_TYPE_SPLASH", NULL));
	assert_true(floats("_NET_WM_WINDOW_TYPE_UTILITY", NULL));
	assert_true(floats("_NET_WM_WINDOW_TYPE_TOOLBAR", NULL));
	assert_false(floats("_NET_WM_WINDOW_TYPE_NORMAL", NULL));
}

// Apps list the best one first, for window managers that know it.
POOP_TEST(x11_type, edge, the_first_one_that_we_know_counts) {
	assert_true(floats(
		"_KDE_NET_WM_WINDOW_TYPE_OVERRIDE", "_NET_WM_WINDOW_TYPE_DIALOG"));
	assert_true(
		floats("_NET_WM_WINDOW_TYPE_DIALOG", "_NET_WM_WINDOW_TYPE_NORMAL"));
	assert_false(
		floats("_NET_WM_WINDOW_TYPE_NORMAL", "_NET_WM_WINDOW_TYPE_DIALOG"));
}

POOP_TEST(x11_type, failure, without_a_known_one_it_is_a_window) {
	assert_false(floats("_NET_WM_WINDOW_TYPE_", "_NET_WM_WINDOW_TYPE_DIALOGS"));
	assert_false(floats("", NULL));
	assert_false(poop_x11_floats(NULL, 0));
	assert_true(floats("", "_NET_WM_WINDOW_TYPE_DIALOG"));
}

POOP_TEST(x11_sides, normal, go_around_from_the_upper_left_corner) {
	static const unsigned expected[] = {
		POOP_SIDE_TOP | POOP_SIDE_LEFT,
		POOP_SIDE_TOP,
		POOP_SIDE_TOP | POOP_SIDE_RIGHT,
		POOP_SIDE_RIGHT,
		POOP_SIDE_BOTTOM | POOP_SIDE_RIGHT,
		POOP_SIDE_BOTTOM,
		POOP_SIDE_BOTTOM | POOP_SIDE_LEFT,
		POOP_SIDE_LEFT,
	};
	for (uint32_t i = 0; i < sizeof(expected) / sizeof(expected[0]); i++) {
		unsigned sides = 0;
		assert_true(poop_x11_sides(i, &sides));
		assert_int_equal(sides, expected[i]);
	}
}

POOP_TEST(x11_sides, edge, none_moves_the_window) {
	unsigned sides = 99;
	assert_true(poop_x11_sides(8, &sides));
	assert_int_equal(sides, 0);
}

// 9 and 10 are for the keyboard, and 11 is to stop.
POOP_TEST(x11_sides, failure, refuses_anything_else) {
	static const uint32_t wrong[] = {9, 10, 11, 12, UINT32_MAX};
	for (size_t i = 0; i < sizeof(wrong) / sizeof(wrong[0]); i++) {
		unsigned sides = 99;
		assert_false(poop_x11_sides(wrong[i], &sides));
		assert_int_equal(sides, 99);
	}
	unsigned sides = 0;
	assert_true(poop_x11_sides(3, &sides));
}

POOP_TEST(x11_state, normal, goes_on_and_off) {
	assert_true(poop_x11_state_after(1, false));
	assert_false(poop_x11_state_after(0, true));
	assert_true(poop_x11_state_after(2, false));
	assert_false(poop_x11_state_after(2, true));
}

POOP_TEST(x11_state, edge, can_stay_the_same) {
	assert_true(poop_x11_state_after(1, true));
	assert_false(poop_x11_state_after(0, false));
}

POOP_TEST(x11_state, failure, an_unknown_action_changes_nothing) {
	assert_true(poop_x11_state_after(3, true));
	assert_false(poop_x11_state_after(3, false));
	assert_true(poop_x11_state_after(UINT32_MAX, true));
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(x11_limits, normal, tells_how_small_and_how_large),
		POOP_CASE(x11_limits, edge, the_base_can_stand_for_the_smallest),
		POOP_CASE(x11_limits, edge, older_apps_say_less),
		POOP_CASE(x11_limits, failure, nonsense_counts_as_none),
		POOP_CASE(x11_focus, normal, knows_all_four_ways),
		POOP_CASE(x11_focus, edge, an_app_that_says_nothing_gets_it),
		POOP_CASE(x11_focus, failure, half_a_property_says_nothing),
		POOP_CASE(x11_type, normal, dialogs_float_and_windows_do_not),
		POOP_CASE(x11_type, edge, the_first_one_that_we_know_counts),
		POOP_CASE(x11_type, failure, without_a_known_one_it_is_a_window),
		POOP_CASE(x11_sides, normal, go_around_from_the_upper_left_corner),
		POOP_CASE(x11_sides, edge, none_moves_the_window),
		POOP_CASE(x11_sides, failure, refuses_anything_else),
		POOP_CASE(x11_state, normal, goes_on_and_off),
		POOP_CASE(x11_state, edge, can_stay_the_same),
		POOP_CASE(x11_state, failure, an_unknown_action_changes_nothing),
	};
	return POOP_RUN(cases);
}

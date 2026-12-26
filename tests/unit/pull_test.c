#include "poopwm/core/pull.h"

#include "poop_test.h"

#include "poopwm/core/layout.h"

#include <stddef.h>

enum {
	FAR = 10000,
	TOP_LEFT = POOP_SIDE_TOP | POOP_SIDE_LEFT,
	TOP_RIGHT = POOP_SIDE_TOP | POOP_SIDE_RIGHT,
	BOTTOM_LEFT = POOP_SIDE_BOTTOM | POOP_SIDE_LEFT,
	BOTTOM_RIGHT = POOP_SIDE_BOTTOM | POOP_SIDE_RIGHT,
};

// A twentieth of it is 50 x 40.
static const struct poop_rect monitor = {0, 0, 1000, 800};
static const struct poop_rect window = {300, 200, 200, 100};
static const struct poop_limits no_limits = {0, 0, 0, 0};

static void expect_rect(
	struct poop_rect rect, int x, int y, int width, int height) {
	assert_int_equal(rect.x, x);
	assert_int_equal(rect.y, y);
	assert_int_equal(rect.width, width);
	assert_int_equal(rect.height, height);
}

static struct poop_rect pull(unsigned sides, int x, int y) {
	return poop_pull(window, sides, x, y, &no_limits, &monitor);
}

POOP_TEST(pull_sides, normal, finds_the_closest_corner_or_side) {
	const struct poop_rect place = {100, 50, 300, 90};
	assert_int_equal(poop_pull_sides(place, 110, 60), TOP_LEFT);
	assert_int_equal(poop_pull_sides(place, 250, 55), POOP_SIDE_TOP);
	assert_int_equal(poop_pull_sides(place, 390, 60), TOP_RIGHT);
	assert_int_equal(poop_pull_sides(place, 110, 95), POOP_SIDE_LEFT);
	assert_int_equal(poop_pull_sides(place, 390, 95), POOP_SIDE_RIGHT);
	assert_int_equal(poop_pull_sides(place, 110, 135), BOTTOM_LEFT);
	assert_int_equal(poop_pull_sides(place, 250, 135), POOP_SIDE_BOTTOM);
	assert_int_equal(poop_pull_sides(place, 390, 135), BOTTOM_RIGHT);
}

POOP_TEST(pull_sides, edge, a_corner_has_a_third_of_each_side) {
	const struct poop_rect place = {100, 50, 300, 90};
	assert_int_equal(poop_pull_sides(place, 199, 79), TOP_LEFT);
	assert_int_equal(poop_pull_sides(place, 200, 79), POOP_SIDE_TOP);
	assert_int_equal(poop_pull_sides(place, 199, 80), POOP_SIDE_LEFT);
	assert_int_equal(poop_pull_sides(place, 299, 110), POOP_SIDE_BOTTOM);
	assert_int_equal(poop_pull_sides(place, 300, 109), POOP_SIDE_RIGHT);
	assert_int_equal(poop_pull_sides(place, 300, 110), BOTTOM_RIGHT);
}

POOP_TEST(pull_sides, edge, the_middle_belongs_to_the_closest_side) {
	const struct poop_rect wide = {0, 0, 300, 90};
	assert_int_equal(poop_pull_sides(wide, 150, 35), POOP_SIDE_TOP);
	assert_int_equal(poop_pull_sides(wide, 150, 55), POOP_SIDE_BOTTOM);
	const struct poop_rect tall = {0, 0, 90, 300};
	assert_int_equal(poop_pull_sides(tall, 35, 150), POOP_SIDE_LEFT);
	assert_int_equal(poop_pull_sides(tall, 55, 150), POOP_SIDE_RIGHT);
}

// The app may have drawn a smaller window since then.
POOP_TEST(pull_sides, failure, there_is_always_one) {
	assert_int_equal(poop_pull_sides(window, -FAR, -FAR), TOP_LEFT);
	assert_int_equal(poop_pull_sides(window, FAR, FAR), BOTTOM_RIGHT);
	const struct poop_rect nothing = {5, 5, 0, 0};
	assert_int_not_equal(poop_pull_sides(nothing, 5, 5), 0);
}

// It is 200 pixels wide and 100 high, so a side reaches 30 pixels inwards.
POOP_TEST(drop_side, normal, near_a_side_it_is_that_one) {
	const struct poop_rect place = {1000, 500, 200, 100};
	assert_int_equal(poop_drop_side(place, 1005, 550), POOP_SIDE_LEFT);
	assert_int_equal(poop_drop_side(place, 1195, 550), POOP_SIDE_RIGHT);
	assert_int_equal(poop_drop_side(place, 1100, 505), POOP_SIDE_TOP);
	assert_int_equal(poop_drop_side(place, 1100, 595), POOP_SIDE_BOTTOM);
	assert_int_equal(poop_drop_side(place, 1100, 550), 0);
}

POOP_TEST(drop_side, edge, reaches_as_far_from_all_sides) {
	const struct poop_rect place = {1000, 500, 200, 100};
	assert_int_equal(poop_drop_side(place, 1029, 550), POOP_SIDE_LEFT);
	assert_int_equal(poop_drop_side(place, 1030, 550), 0);
	assert_int_equal(poop_drop_side(place, 1170, 550), POOP_SIDE_RIGHT);
	assert_int_equal(poop_drop_side(place, 1169, 550), 0);
	assert_int_equal(poop_drop_side(place, 1100, 529), POOP_SIDE_TOP);
	assert_int_equal(poop_drop_side(place, 1100, 530), 0);
	assert_int_equal(poop_drop_side(place, 1100, 570), POOP_SIDE_BOTTOM);
	assert_int_equal(poop_drop_side(place, 1100, 569), 0);
}

POOP_TEST(drop_side, edge, a_corner_belongs_to_the_closest_one) {
	const struct poop_rect place = {1000, 500, 200, 100};
	assert_int_equal(poop_drop_side(place, 1010, 505), POOP_SIDE_TOP);
	assert_int_equal(poop_drop_side(place, 1005, 510), POOP_SIDE_LEFT);
	assert_int_equal(poop_drop_side(place, 1190, 595), POOP_SIDE_BOTTOM);
	assert_int_equal(poop_drop_side(place, 1195, 590), POOP_SIDE_RIGHT);
}

POOP_TEST(drop_side, failure, a_point_outside_is_near_a_side) {
	const struct poop_rect place = {1000, 500, 200, 100};
	assert_int_equal(poop_drop_side(place, -FAR, 550), POOP_SIDE_LEFT);
	assert_int_equal(poop_drop_side(place, FAR, 550), POOP_SIDE_RIGHT);
	const struct poop_rect tiny = {0, 0, 1, 1};
	assert_int_equal(poop_drop_side(tiny, 0, 0), 0);
}

POOP_TEST(pull, normal, only_these_sides_move) {
	expect_rect(pull(BOTTOM_RIGHT, 50, 30), 300, 200, 250, 130);
	expect_rect(pull(TOP_LEFT, 50, 30), 350, 230, 150, 70);
	expect_rect(pull(POOP_SIDE_LEFT, -50, 30), 250, 200, 250, 100);
	expect_rect(pull(POOP_SIDE_TOP, 50, -30), 300, 170, 200, 130);
	expect_rect(pull(TOP_RIGHT, -20, 10), 300, 210, 180, 90);
}

POOP_TEST(pull, edge, not_beyond_the_monitor) {
	expect_rect(pull(BOTTOM_RIGHT, FAR, FAR), 300, 200, 700, 600);
	expect_rect(pull(TOP_LEFT, -FAR, -FAR), 0, 0, 500, 300);
	const struct poop_rect right = {1000, 0, 1000, 800};
	const struct poop_rect there = {1300, 200, 200, 100};
	expect_rect(poop_pull(there, TOP_LEFT, -FAR, -FAR, &no_limits, &right),
		1000, 0, 500, 300);
}

// Otherwise, nobody could take hold of it any more.
POOP_TEST(pull, edge, not_smaller_than_a_twentieth_of_it) {
	expect_rect(pull(BOTTOM_RIGHT, -FAR, -FAR), 300, 200, 50, 40);
	expect_rect(pull(TOP_LEFT, FAR, FAR), 450, 260, 50, 40);
}

POOP_TEST(pull, edge, the_app_has_limits_too) {
	const struct poop_limits limits = {120, 60, 260, 140};
	expect_rect(poop_pull(window, BOTTOM_RIGHT, -FAR, -FAR, &limits, &monitor),
		300, 200, 120, 60);
	expect_rect(poop_pull(window, BOTTOM_RIGHT, FAR, FAR, &limits, &monitor),
		300, 200, 260, 140);
	expect_rect(poop_pull(window, TOP_LEFT, FAR, FAR, &limits, &monitor), 380,
		240, 120, 60);
	expect_rect(poop_pull(window, TOP_LEFT, -FAR, -FAR, &limits, &monitor), 240,
		160, 260, 140);
}

POOP_TEST(pull, failure, limits_that_contradict_each_other) {
	const struct poop_limits huge = {FAR, FAR, 0, 0};
	expect_rect(poop_pull(window, BOTTOM_RIGHT, 1, 1, &huge, &monitor), 300,
		200, 700, 600);
	const struct poop_limits tiny = {0, 0, 20, 10};
	expect_rect(
		poop_pull(window, TOP_LEFT, 1, 1, &tiny, &monitor), 480, 290, 20, 10);
	const struct poop_limits crossed = {150, 150, 80, 80};
	expect_rect(poop_pull(window, BOTTOM_RIGHT, 1, 1, &crossed, &monitor), 300,
		200, 80, 80);
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(pull_sides, normal, finds_the_closest_corner_or_side),
		POOP_CASE(pull_sides, edge, a_corner_has_a_third_of_each_side),
		POOP_CASE(pull_sides, edge, the_middle_belongs_to_the_closest_side),
		POOP_CASE(pull_sides, failure, there_is_always_one),
		POOP_CASE(drop_side, normal, near_a_side_it_is_that_one),
		POOP_CASE(drop_side, edge, reaches_as_far_from_all_sides),
		POOP_CASE(drop_side, edge, a_corner_belongs_to_the_closest_one),
		POOP_CASE(drop_side, failure, a_point_outside_is_near_a_side),
		POOP_CASE(pull, normal, only_these_sides_move),
		POOP_CASE(pull, edge, not_beyond_the_monitor),
		POOP_CASE(pull, edge, not_smaller_than_a_twentieth_of_it),
		POOP_CASE(pull, edge, the_app_has_limits_too),
		POOP_CASE(pull, failure, limits_that_contradict_each_other),
	};
	return POOP_RUN(cases);
}

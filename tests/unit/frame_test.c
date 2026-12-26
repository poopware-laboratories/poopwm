#include "poopwm/core/frame.h"

#include "poop_test.h"

#include "poopwm/core/layout.h"

#include <limits.h>
#include <stddef.h>

static void expect(
	const struct poop_rect *rect, int x, int y, int width, int height) {
	assert_int_equal(rect->x, x);
	assert_int_equal(rect->y, y);
	assert_int_equal(rect->width, width);
	assert_int_equal(rect->height, height);
}

static int area_of(const struct poop_rect *rect) {
	assert_true(rect->width >= 0 && rect->height >= 0);
	return rect->width * rect->height;
}

static int area_of_all(const struct poop_frame *frame) {
	int area = area_of(&frame->inside);
	for (size_t i = 0; i < 4; i++)
		area += area_of(&frame->sides[i]);
	return area;
}

POOP_TEST(frame, normal, leaves_the_same_space_on_each_side) {
	const struct poop_rect place = {10, 20, 100, 50};
	struct poop_frame frame = poop_frame_divide(place, 2);
	expect(&frame.inside, 12, 22, 96, 46);
	assert_int_equal(area_of_all(&frame), 100 * 50);
}

POOP_TEST(frame, edge, can_have_no_border) {
	const struct poop_rect place = {-5, 0, 30, 40};
	struct poop_frame frame = poop_frame_divide(place, 0);
	expect(&frame.inside, -5, 0, 30, 40);
	assert_int_equal(area_of_all(&frame), 30 * 40);
}

// A window with a size of zero would choose one by itself.
POOP_TEST(frame, failure, always_leaves_something_for_the_window) {
	const struct poop_rect small = {0, 0, 100, 4};
	struct poop_frame frame = poop_frame_divide(small, 2);
	expect(&frame.inside, 1, 1, 98, 2);
	assert_int_equal(area_of_all(&frame), 400);
	const struct poop_rect tiny = {7, 8, 1, 1};
	frame = poop_frame_divide(tiny, 2);
	expect(&frame.inside, 7, 8, 1, 1);
	assert_int_equal(area_of_all(&frame), 1);
}

POOP_TEST(frame_length, normal, has_a_border_on_each_side) {
	assert_int_equal(poop_frame_length(100, 2), 104);
	const struct poop_rect place = {0, 0, 104, 54};
	struct poop_frame frame = poop_frame_divide(place, 2);
	assert_int_equal(poop_frame_length(frame.inside.width, 2), 104);
	assert_int_equal(poop_frame_length(frame.inside.height, 2), 54);
}

POOP_TEST(frame_length, edge, may_have_none) {
	assert_int_equal(poop_frame_length(100, 0), 100);
	assert_int_equal(poop_frame_length(1, 2), 5);
}

POOP_TEST(frame_length, failure, apps_can_ask_for_anything) {
	assert_int_equal(poop_frame_length(0, 2), 5);
	assert_int_equal(poop_frame_length(-100, 2), 5);
	assert_int_equal(poop_frame_length(INT_MAX, 2), 1000004);
}

POOP_TEST(frame_center, normal, leaves_the_same_space_around_it) {
	const struct poop_rect place = {10, 20, 100, 50};
	const struct poop_rect middle = poop_frame_center(place, 40, 30);
	expect(&middle, 40, 30, 40, 30);
}

POOP_TEST(frame_center, edge, may_fit_in_one_direction_only) {
	const struct poop_rect place = {10, 20, 100, 50};
	const struct poop_rect wide = poop_frame_center(place, 200, 25);
	expect(&wide, 10, 32, 100, 25);
	const struct poop_rect all = poop_frame_center(place, 100, 50);
	expect(&all, 10, 20, 100, 50);
}

POOP_TEST(frame_center, failure, never_leaves_the_place) {
	const struct poop_rect place = {10, 20, 100, 50};
	const struct poop_rect middle = poop_frame_center(place, INT_MAX, INT_MAX);
	expect(&middle, 10, 20, 100, 50);
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(frame, normal, leaves_the_same_space_on_each_side),
		POOP_CASE(frame, edge, can_have_no_border),
		POOP_CASE(frame, failure, always_leaves_something_for_the_window),
		POOP_CASE(frame_length, normal, has_a_border_on_each_side),
		POOP_CASE(frame_length, edge, may_have_none),
		POOP_CASE(frame_length, failure, apps_can_ask_for_anything),
		POOP_CASE(frame_center, normal, leaves_the_same_space_around_it),
		POOP_CASE(frame_center, edge, may_fit_in_one_direction_only),
		POOP_CASE(frame_center, failure, never_leaves_the_place),
	};
	return POOP_RUN(cases);
}

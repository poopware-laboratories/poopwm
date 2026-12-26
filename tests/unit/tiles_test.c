// Tiles that the mouse holds.
#include "poop_test.h"

#include "poopwm/core/desk.h"
#include "poopwm/core/layout.h"
#include "poopwm/core/pull.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
	LEFT_MONITOR = 1,
	RIGHT_MONITOR = 2,
	FIRST = 10, // the left half of the left monitor
	SECOND = 11, // the right half
	THIRD = 12, // all of the right monitor
	DIALOG = 20,
	FAR = 10000,
};

static const struct poop_rect left_place = {0, 0, 200, 100};
static const struct poop_rect right_place = {200, 0, 400, 300};
static const struct poop_limits no_limits = {0, 0, 0, 0};

// The linker routes calloc here, so that a test can run out of memory.
static bool fail_calloc;

// NOLINTBEGIN(bugprone-reserved-identifier): ld --wrap dictates these names
void *__real_calloc(size_t count, size_t size);
void *__wrap_calloc(size_t count, size_t size);
void *__wrap_calloc(size_t count, size_t size) {
	return fail_calloc ? NULL : __real_calloc(count, size);
}
// NOLINTEND(bugprone-reserved-identifier): ld --wrap dictates these names

static struct poop_desk *desk;

// The first one has the focus.
static void set_up(void) {
	fail_calloc = false;
	desk = poop_desk_create();
	assert_non_null(desk);
	assert_true(poop_desk_set_monitor(desk, LEFT_MONITOR, left_place));
	assert_true(poop_desk_set_monitor(desk, RIGHT_MONITOR, right_place));
	assert_true(poop_desk_focus_monitor(desk, RIGHT_MONITOR));
	assert_true(poop_desk_open(desk, THIRD));
	assert_true(poop_desk_focus_monitor(desk, LEFT_MONITOR));
	assert_true(poop_desk_open(desk, FIRST));
	assert_true(poop_desk_open(desk, SECOND));
	assert_true(poop_desk_focus(desk, FIRST));
}

// The mouse takes the first one, and goes there.
static void hold_and_drag(poop_monitor monitor, int x, int y) {
	assert_true(poop_desk_hold(desk, FIRST, 50, 50));
	assert_int_equal(poop_desk_held(desk), FIRST);
	poop_desk_drag(desk, monitor, x, y);
}

static void hold_sides(poop_window window, unsigned sides, int x, int y) {
	assert_true(poop_desk_hold_sides(desk, window, sides, &no_limits, x, y));
	assert_int_equal(poop_desk_held(desk), window);
}

static void expect_rect(
	const struct poop_rect *rect, int x, int y, int width, int height) {
	assert_int_equal(rect->x, x);
	assert_int_equal(rect->y, y);
	assert_int_equal(rect->width, width);
	assert_int_equal(rect->height, height);
}

static void expect(poop_window window, int x, int y, int width, int height) {
	struct poop_rect place = {0, 0, 0, 0};
	assert_true(poop_desk_find(desk, window, &place));
	expect_rect(&place, x, y, width, height);
}

// That the window would go there, and does so when the mouse lets go.
static void expect_drop(int x, int y, int width, int height) {
	struct poop_rect place = {0, 0, 0, 0};
	assert_true(poop_desk_preview(desk, &place));
	expect_rect(&place, x, y, width, height);
	expect(FIRST, 0, 0, 100, 100);
	poop_desk_drop(desk);
	assert_int_equal(poop_desk_held(desk), 0);
	assert_false(poop_desk_preview(desk, &place));
	expect(FIRST, x, y, width, height);
}

static void expect_no_drop(void) {
	struct poop_rect place = {0, 0, 0, 0};
	assert_false(poop_desk_preview(desk, &place));
	poop_desk_drop(desk);
	assert_int_equal(poop_desk_held(desk), 0);
}

POOP_TEST(tile_drop, normal, near_a_side_it_goes_there) {
	set_up();
	hold_and_drag(LEFT_MONITOR, 150, 5);
	expect_drop(0, 0, 200, 50);
	expect(SECOND, 0, 50, 200, 50);
	assert_int_equal(poop_desk_focused(desk), FIRST);
	poop_desk_destroy(desk);
}

POOP_TEST(tile_drop, normal, in_the_middle_they_trade_places) {
	set_up();
	hold_and_drag(LEFT_MONITOR, 150, 50);
	expect_drop(100, 0, 100, 100);
	expect(SECOND, 0, 0, 100, 100);
	assert_int_equal(poop_desk_focused(desk), FIRST);
	poop_desk_destroy(desk);
}

POOP_TEST(tile_drop, edge, near_a_side_on_another_monitor) {
	set_up();
	hold_and_drag(RIGHT_MONITOR, 590, 150);
	expect_drop(400, 0, 200, 300);
	expect(THIRD, 200, 0, 200, 300);
	expect(SECOND, 0, 0, 200, 100);
	assert_int_equal(poop_desk_focused(desk), FIRST);
	poop_desk_destroy(desk);
}

POOP_TEST(tile_drop, edge, in_the_middle_of_another_monitor) {
	set_up();
	hold_and_drag(RIGHT_MONITOR, 400, 150);
	expect_drop(200, 0, 400, 300);
	expect(THIRD, 0, 0, 100, 100);
	expect(SECOND, 100, 0, 100, 100);
	assert_int_equal(poop_desk_focused(desk), FIRST);
	poop_desk_destroy(desk);
}

POOP_TEST(tile_drop, edge, on_an_empty_monitor_it_gets_all_of_it) {
	set_up();
	assert_true(poop_desk_close(desk, THIRD));
	hold_and_drag(RIGHT_MONITOR, 590, 150);
	expect_drop(200, 0, 400, 300);
	expect(SECOND, 0, 0, 200, 100);
	poop_desk_destroy(desk);
}

POOP_TEST(tile_drop, edge, on_itself_nothing_changes) {
	set_up();
	hold_and_drag(LEFT_MONITOR, 150, 50);
	struct poop_rect place = {0, 0, 0, 0};
	assert_true(poop_desk_preview(desk, &place));
	poop_desk_drag(desk, LEFT_MONITOR, 95, 50);
	expect_no_drop();
	expect(FIRST, 0, 0, 100, 100);
	expect(SECOND, 100, 0, 100, 100);
	poop_desk_destroy(desk);
}

// Such as the answer to a dialog, or a window that has opened meanwhile.
POOP_TEST(tile_drop, edge, leaves_the_focus_where_it_is) {
	set_up();
	hold_and_drag(LEFT_MONITOR, 150, 5);
	assert_true(poop_desk_focus(desk, SECOND));
	expect_drop(0, 0, 200, 50);
	assert_int_equal(poop_desk_focused(desk), SECOND);
	assert_true(poop_desk_hold(desk, FIRST, 5, 5));
	poop_desk_drag(desk, RIGHT_MONITOR, 400, 150);
	poop_desk_drop(desk);
	expect(FIRST, 200, 0, 400, 300);
	assert_int_equal(poop_desk_focused(desk), SECOND);
	poop_desk_destroy(desk);
}

POOP_TEST(tile_drop, edge, ends_what_is_fullscreen_there) {
	set_up();
	assert_true(poop_desk_set_fullscreen(desk, THIRD, true));
	hold_and_drag(RIGHT_MONITOR, 590, 150);
	assert_true(poop_desk_is_fullscreen(desk, THIRD));
	expect_drop(400, 0, 200, 300);
	assert_false(poop_desk_is_fullscreen(desk, THIRD));
	assert_true(poop_desk_is_visible(desk, FIRST));
	poop_desk_destroy(desk);
}

POOP_TEST(tile_drop, edge, the_others_may_change_meanwhile) {
	set_up();
	hold_and_drag(LEFT_MONITOR, 150, 50);
	struct poop_rect place = {0, 0, 0, 0};
	assert_true(poop_desk_preview(desk, &place));
	assert_true(poop_desk_close(desk, SECOND));
	assert_false(poop_desk_preview(desk, &place));
	poop_desk_drag(desk, RIGHT_MONITOR, 400, 150);
	assert_true(poop_desk_preview(desk, &place));
	poop_desk_remove_monitor(desk, RIGHT_MONITOR);
	expect_no_drop();
	assert_true(poop_desk_find(desk, FIRST, &place));
	poop_desk_destroy(desk);
}

POOP_TEST(tile_drop, failure, it_may_end_early) {
	struct poop_rect place = {0, 0, 0, 0};
	for (int i = 0; i < 4; i++) {
		set_up();
		hold_and_drag(LEFT_MONITOR, 150, 50);
		assert_true(poop_desk_preview(desk, &place));
		if (i == 0)
			poop_desk_let_go(desk);
		else if (i == 1)
			assert_true(poop_desk_close(desk, FIRST));
		else if (i == 2)
			assert_true(poop_desk_set_fullscreen(desk, FIRST, true));
		else
			assert_true(poop_desk_toggle_floating(desk));
		assert_int_equal(poop_desk_held(desk), 0);
		expect_no_drop();
		if (i == 0)
			expect(FIRST, 0, 0, 100, 100);
		poop_desk_destroy(desk);
	}
}

POOP_TEST(tile_drop, failure, without_memory_it_stays) {
	set_up();
	hold_and_drag(LEFT_MONITOR, 150, 5);
	fail_calloc = true;
	expect_no_drop();
	fail_calloc = false;
	expect(FIRST, 0, 0, 100, 100);
	expect(SECOND, 100, 0, 100, 100);
	assert_int_equal(poop_desk_focused(desk), FIRST);
	hold_and_drag(RIGHT_MONITOR, 590, 150);
	fail_calloc = true;
	poop_desk_drop(desk);
	fail_calloc = false;
	expect(FIRST, 0, 0, 100, 100);
	expect(THIRD, 200, 0, 400, 300);
	hold_and_drag(LEFT_MONITOR, 150, 5);
	expect_drop(0, 0, 200, 50);
	poop_desk_destroy(desk);
}

POOP_TEST(tile_sides, normal, the_border_between_two_follows) {
	set_up();
	assert_int_equal(poop_desk_sides_at(desk, FIRST, 90, 50), POOP_SIDE_RIGHT);
	hold_sides(FIRST, POOP_SIDE_RIGHT, 90, 50);
	poop_desk_drag(desk, LEFT_MONITOR, 120, 90);
	expect(FIRST, 0, 0, 130, 100);
	expect(SECOND, 130, 0, 70, 100);
	poop_desk_drag(desk, LEFT_MONITOR, 90, 50);
	expect(FIRST, 0, 0, 100, 100);
	struct poop_rect place = {0, 0, 0, 0};
	assert_false(poop_desk_preview(desk, &place));
	poop_desk_drag(desk, LEFT_MONITOR, 60, 50);
	poop_desk_drop(desk);
	expect(FIRST, 0, 0, 70, 100);
	expect(SECOND, 70, 0, 130, 100);
	poop_desk_destroy(desk);
}

POOP_TEST(tile_sides, edge, a_corner_moves_two_of_them) {
	set_up();
	assert_true(poop_desk_focus(desk, SECOND));
	assert_true(poop_desk_split(desk, POOP_SPLIT_VERTICAL));
	assert_true(poop_desk_open(desk, DIALOG)); // the lower right quarter
	assert_int_equal(poop_desk_sides_at(desk, DIALOG, 105, 55),
		POOP_SIDE_TOP | POOP_SIDE_LEFT);
	hold_sides(DIALOG, POOP_SIDE_TOP | POOP_SIDE_LEFT, 105, 55);
	poop_desk_drag(desk, LEFT_MONITOR, 85, 65);
	expect(DIALOG, 80, 60, 120, 40);
	expect(SECOND, 80, 0, 120, 60);
	expect(FIRST, 0, 0, 80, 100);
	poop_desk_destroy(desk);
}

POOP_TEST(tile_sides, edge, at_the_side_of_the_monitor_the_opposite_one) {
	set_up();
	assert_int_equal(poop_desk_sides_at(desk, FIRST, 5, 50), POOP_SIDE_RIGHT);
	assert_int_equal(poop_desk_sides_at(desk, SECOND, 195, 95), POOP_SIDE_LEFT);
	// Nothing moves up or down here, so it is the other way.
	assert_int_equal(poop_desk_sides_at(desk, FIRST, 60, 2), POOP_SIDE_RIGHT);
	assert_int_equal(poop_desk_sides_at(desk, FIRST, 40, 98), POOP_SIDE_RIGHT);
	poop_desk_destroy(desk);
}

POOP_TEST(tile_sides, edge, one_that_floats_can_move_all) {
	set_up();
	// From 80 to 120, and from 40 to 60.
	assert_true(poop_desk_open_floating(desk, DIALOG, 0, 40, 20));
	assert_int_equal(poop_desk_sides_at(desk, DIALOG, 82, 41),
		POOP_SIDE_TOP | POOP_SIDE_LEFT);
	assert_int_equal(
		poop_desk_sides_at(desk, DIALOG, 119, 50), POOP_SIDE_RIGHT);
	poop_desk_destroy(desk);
}

POOP_TEST(tile_sides, edge, not_beyond_a_twentieth) {
	set_up();
	hold_sides(FIRST, POOP_SIDE_RIGHT, 90, 50);
	poop_desk_drag(desk, RIGHT_MONITOR, 500, 50);
	expect(FIRST, 0, 0, 190, 100);
	poop_desk_drag(desk, LEFT_MONITOR, 0, 50);
	expect(FIRST, 0, 0, 10, 100);
	poop_desk_drag(desk, LEFT_MONITOR, 91, 50);
	expect(FIRST, 0, 0, 101, 100);
	poop_desk_destroy(desk);
}

POOP_TEST(tile_sides, edge, ends_on_another_monitor) {
	set_up();
	assert_true(poop_desk_focus(desk, SECOND));
	hold_sides(SECOND, POOP_SIDE_LEFT, 105, 50);
	assert_true(poop_desk_move(desk, POOP_DIRECTION_RIGHT, 0));
	assert_int_equal(poop_desk_held(desk), 0);
	assert_true(poop_desk_focus(desk, FIRST));
	assert_true(poop_desk_open(desk, DIALOG));
	hold_sides(FIRST, POOP_SIDE_RIGHT, 90, 50);
	poop_desk_remove_monitor(desk, LEFT_MONITOR);
	assert_int_equal(poop_desk_held(desk), 0);
	poop_desk_destroy(desk);
}

POOP_TEST(tile_sides, failure, one_alone_has_nothing_to_move) {
	set_up();
	assert_int_equal(poop_desk_sides_at(desk, FIRST, 50, 50), POOP_SIDE_RIGHT);
	assert_int_equal(poop_desk_sides_at(desk, THIRD, 400, 150), 0);
	assert_int_equal(poop_desk_sides_at(desk, DIALOG, 50, 50), 0);
	assert_int_equal(poop_desk_sides_at(desk, 0, 50, 50), 0);
	hold_sides(FIRST, POOP_SIDE_RIGHT, 90, 50);
	assert_true(poop_desk_close(desk, SECOND));
	poop_desk_drag(desk, LEFT_MONITOR, 50, 50);
	expect(FIRST, 0, 0, 200, 100);
	poop_desk_destroy(desk);
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(tile_drop, normal, near_a_side_it_goes_there),
		POOP_CASE(tile_drop, normal, in_the_middle_they_trade_places),
		POOP_CASE(tile_drop, edge, near_a_side_on_another_monitor),
		POOP_CASE(tile_drop, edge, in_the_middle_of_another_monitor),
		POOP_CASE(tile_drop, edge, on_an_empty_monitor_it_gets_all_of_it),
		POOP_CASE(tile_drop, edge, on_itself_nothing_changes),
		POOP_CASE(tile_drop, edge, leaves_the_focus_where_it_is),
		POOP_CASE(tile_drop, edge, ends_what_is_fullscreen_there),
		POOP_CASE(tile_drop, edge, the_others_may_change_meanwhile),
		POOP_CASE(tile_drop, failure, it_may_end_early),
		POOP_CASE(tile_drop, failure, without_memory_it_stays),
		POOP_CASE(tile_sides, normal, the_border_between_two_follows),
		POOP_CASE(tile_sides, edge, a_corner_moves_two_of_them),
		POOP_CASE(
			tile_sides, edge, at_the_side_of_the_monitor_the_opposite_one),
		POOP_CASE(tile_sides, edge, one_that_floats_can_move_all),
		POOP_CASE(tile_sides, edge, not_beyond_a_twentieth),
		POOP_CASE(tile_sides, edge, ends_on_another_monitor),
		POOP_CASE(tile_sides, failure, one_alone_has_nothing_to_move),
	};
	return POOP_RUN(cases);
}

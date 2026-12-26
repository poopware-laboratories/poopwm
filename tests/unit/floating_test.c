// Windows that float above the layout of a monitor.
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
	THIRD_MONITOR = 3,
	STEP = 10,
	TILE = 10,
	OTHER_TILE = 11,
	DIALOG = 20,
	SECOND = 21,
	THIRD = 22,
};

static const struct poop_rect left_place = {0, 0, 200, 100};
static const struct poop_rect right_place = {200, 0, 400, 300};

static struct poop_desk *desk;
static int calls_until_failure; // of calloc, or 0 for never

// NOLINTBEGIN(bugprone-reserved-identifier): ld --wrap dictates these names
void *__real_calloc(size_t count, size_t size);
void *__wrap_calloc(size_t count, size_t size);
void *__wrap_calloc(size_t count, size_t size) {
	bool fails = calls_until_failure == 1;
	if (calls_until_failure > 0)
		calls_until_failure--;
	return fails ? NULL : __real_calloc(count, size);
}
// NOLINTEND(bugprone-reserved-identifier): ld --wrap dictates these names

// A tile that has the left monitor for itself.
static void set_up(void) {
	desk = poop_desk_create();
	assert_non_null(desk);
	assert_true(poop_desk_set_monitor(desk, LEFT_MONITOR, left_place));
	assert_true(poop_desk_open(desk, TILE));
}

static void set_up_two_monitors(void) {
	set_up();
	assert_true(poop_desk_set_monitor(desk, RIGHT_MONITOR, right_place));
}

static void open_floating(
	poop_window window, poop_window owner, int width, int height) {
	assert_true(poop_desk_open_floating(desk, window, owner, width, height));
	assert_int_equal(poop_desk_focused(desk), window);
}

static void expect_place(
	poop_window window, int x, int y, int width, int height) {
	struct poop_rect place = {0, 0, 0, 0};
	assert_true(poop_desk_find(desk, window, &place));
	assert_int_equal(place.x, x);
	assert_int_equal(place.y, y);
	assert_int_equal(place.width, width);
	assert_int_equal(place.height, height);
}

// From the lowest to the highest. The last ones may be 0.
static void expect_order(poop_window one, poop_window two, poop_window three) {
	poop_window first = poop_desk_next_floating(desk, 0);
	assert_int_equal(first, one);
	if (one == 0)
		return;
	poop_window second = poop_desk_next_floating(desk, first);
	assert_int_equal(second, two);
	if (two == 0)
		return;
	poop_window third = poop_desk_next_floating(desk, second);
	assert_int_equal(third, three);
	if (three != 0)
		assert_int_equal(poop_desk_next_floating(desk, third), 0);
}

POOP_TEST(floating_open, normal, over_the_middle_of_its_owner) {
	set_up();
	assert_true(poop_desk_open(desk, OTHER_TILE)); // from 100 to 200
	open_floating(DIALOG, OTHER_TILE, 40, 20);
	expect_place(DIALOG, 130, 40, 40, 20);
	expect_place(TILE, 0, 0, 100, 100);
	expect_place(OTHER_TILE, 100, 0, 100, 100);
	open_floating(SECOND, DIALOG, 20, 10);
	expect_place(SECOND, 140, 45, 20, 10);
	poop_desk_destroy(desk);
}

POOP_TEST(floating_open, normal, or_in_the_middle_of_the_monitor) {
	set_up_two_monitors();
	open_floating(DIALOG, 0, 40, 20);
	expect_place(DIALOG, 80, 40, 40, 20);
	assert_true(poop_desk_focus_monitor(desk, RIGHT_MONITOR));
	open_floating(SECOND, THIRD, 40, 20); // nobody knows the owner
	expect_place(SECOND, 380, 140, 40, 20);
	poop_desk_destroy(desk);
}

POOP_TEST(floating_open, edge, where_its_owner_is) {
	set_up_two_monitors();
	assert_true(poop_desk_focus_monitor(desk, RIGHT_MONITOR));
	open_floating(DIALOG, TILE, 40, 20);
	expect_place(DIALOG, 80, 40, 40, 20);
	assert_true(poop_desk_close(desk, DIALOG));
	assert_int_equal(poop_desk_focused(desk), TILE);
	poop_desk_destroy(desk);
}

POOP_TEST(floating_open, edge, never_beyond_the_monitor) {
	set_up();
	open_floating(DIALOG, 0, 1000, 20);
	expect_place(DIALOG, 0, 40, 200, 20);
	open_floating(SECOND, 0, 40, 1000);
	expect_place(SECOND, 80, 0, 40, 100);
	assert_true(poop_desk_open(desk, OTHER_TILE));
	open_floating(THIRD, OTHER_TILE, 140, 20);
	expect_place(THIRD, 60, 40, 140, 20);
	poop_desk_destroy(desk);
}

POOP_TEST(floating_open, edge, it_waits_for_a_monitor) {
	desk = poop_desk_create();
	open_floating(DIALOG, 0, 40, 20);
	struct poop_rect place = {0, 0, 0, 0};
	assert_false(poop_desk_find(desk, DIALOG, &place));
	assert_false(poop_desk_push(desk, POOP_DIRECTION_RIGHT, STEP));
	assert_true(poop_desk_set_monitor(desk, RIGHT_MONITOR, right_place));
	expect_place(DIALOG, 380, 140, 40, 20);
	assert_int_equal(poop_desk_focused(desk), DIALOG);
	poop_desk_destroy(desk);
}

POOP_TEST(floating_open, failure, refuses_what_it_can_not_add) {
	set_up();
	open_floating(DIALOG, 0, 40, 20);
	assert_false(poop_desk_open_floating(desk, 0, 0, 40, 20));
	assert_false(poop_desk_open_floating(desk, TILE, 0, 40, 20));
	assert_false(poop_desk_open_floating(desk, DIALOG, 0, 40, 20));
	assert_false(poop_desk_open(desk, DIALOG));
	calls_until_failure = 1;
	bool has_worked = poop_desk_open_floating(desk, SECOND, 0, 40, 20);
	calls_until_failure = 0;
	assert_false(has_worked);
	assert_int_equal(poop_desk_focused(desk), DIALOG);
	expect_order(DIALOG, 0, 0);
	poop_desk_destroy(desk);
}

POOP_TEST(floating_order, normal, the_focus_is_on_top) {
	set_up();
	open_floating(DIALOG, 0, 40, 20);
	open_floating(SECOND, 0, 40, 20);
	open_floating(THIRD, 0, 40, 20);
	expect_order(DIALOG, SECOND, THIRD);
	assert_true(poop_desk_focus(desk, DIALOG));
	assert_int_equal(poop_desk_focused(desk), DIALOG);
	expect_order(SECOND, THIRD, DIALOG);
	assert_true(poop_desk_focus(desk, TILE)); // is not among them
	expect_order(SECOND, THIRD, DIALOG);
	poop_desk_destroy(desk);
}

// Otherwise, a window would hide the question that it asks.
POOP_TEST(floating_order, edge, but_below_its_own_dialogs) {
	set_up();
	open_floating(DIALOG, 0, 100, 80);
	open_floating(SECOND, DIALOG, 40, 20);
	open_floating(THIRD, SECOND, 20, 10);
	assert_true(poop_desk_focus(desk, DIALOG));
	assert_int_equal(poop_desk_focused(desk), DIALOG);
	expect_order(DIALOG, SECOND, THIRD);
	open_floating(OTHER_TILE, 0, 10, 10);
	assert_true(poop_desk_focus(desk, DIALOG));
	assert_int_equal(poop_desk_next_floating(desk, 0), OTHER_TILE);
	assert_int_equal(poop_desk_next_floating(desk, OTHER_TILE), DIALOG);
	assert_int_equal(poop_desk_next_floating(desk, SECOND), THIRD);
	poop_desk_destroy(desk);
}

// It was on this monitor first, but not any more.
POOP_TEST(floating_order, edge, a_dialog_waits_for_its_owner) {
	set_up_two_monitors();
	open_floating(DIALOG, 0, 20, 20);
	open_floating(SECOND, DIALOG, 20, 20);
	open_floating(THIRD, SECOND, 20, 20);
	assert_true(poop_desk_move(desk, POOP_DIRECTION_RIGHT, 1000));
	assert_true(poop_desk_move(desk, POOP_DIRECTION_RIGHT, STEP));
	expect_order(THIRD, DIALOG, SECOND); // monitor by monitor
	assert_true(poop_desk_open(desk, OTHER_TILE)); // has the focus
	poop_desk_remove_monitor(desk, LEFT_MONITOR);
	expect_order(DIALOG, SECOND, THIRD);
	poop_desk_destroy(desk);
}

POOP_TEST(floating_order, edge, an_orphan_belongs_to_nobody) {
	set_up();
	open_floating(DIALOG, 0, 100, 80);
	open_floating(SECOND, DIALOG, 40, 20);
	assert_true(poop_desk_close(desk, DIALOG));
	open_floating(DIALOG, SECOND, 100, 80);
	expect_order(SECOND, DIALOG, 0);
	assert_true(poop_desk_focus(desk, SECOND));
	expect_order(SECOND, DIALOG, 0);
	assert_true(poop_desk_focus(desk, DIALOG));
	expect_order(SECOND, DIALOG, 0);
	poop_desk_destroy(desk);
}

POOP_TEST(floating_order, failure, only_knows_those_that_float) {
	set_up_two_monitors();
	expect_order(0, 0, 0);
	open_floating(DIALOG, 0, 40, 20);
	assert_int_equal(poop_desk_next_floating(desk, 0), DIALOG);
	assert_int_equal(poop_desk_next_floating(desk, TILE), 0);
	assert_int_equal(poop_desk_next_floating(desk, SECOND), 0);
	assert_true(poop_desk_focus_monitor(desk, RIGHT_MONITOR));
	open_floating(SECOND, 0, 40, 20);
	poop_window first = poop_desk_next_floating(desk, 0);
	poop_window second = poop_desk_next_floating(desk, first);
	assert_int_equal(first + second, DIALOG + SECOND);
	assert_int_equal(poop_desk_next_floating(desk, second), 0);
	open_floating(THIRD, DIALOG, 40, 20);
	assert_int_equal(poop_desk_next_floating(desk, DIALOG), THIRD);
	open_floating(OTHER_TILE, SECOND, 40, 20);
	assert_int_equal(poop_desk_next_floating(desk, SECOND), OTHER_TILE);
	poop_desk_destroy(desk);
}

POOP_TEST(floating_focus, normal, switches_between_both_kinds) {
	set_up();
	open_floating(DIALOG, 0, 40, 20);
	open_floating(SECOND, 0, 40, 20);
	assert_true(poop_desk_focus(desk, DIALOG));
	assert_true(poop_desk_switch_focus(desk));
	assert_int_equal(poop_desk_focused(desk), TILE);
	assert_true(poop_desk_switch_focus(desk));
	assert_int_equal(poop_desk_focused(desk), DIALOG);
	poop_desk_destroy(desk);
}

POOP_TEST(floating_focus, edge, goes_back_to_where_it_was) {
	set_up();
	open_floating(DIALOG, 0, 40, 20);
	open_floating(SECOND, 0, 40, 20);
	open_floating(THIRD, 0, 40, 20);
	assert_true(poop_desk_focus(desk, DIALOG));
	assert_true(poop_desk_focus(desk, THIRD));
	assert_true(poop_desk_close(desk, THIRD));
	assert_int_equal(poop_desk_focused(desk), DIALOG);
	assert_true(poop_desk_focus(desk, TILE));
	assert_true(poop_desk_focus(desk, SECOND));
	assert_true(poop_desk_close(desk, SECOND));
	assert_int_equal(poop_desk_focused(desk), TILE);
	assert_true(poop_desk_close(desk, TILE)); // nothing else is left
	assert_int_equal(poop_desk_focused(desk), DIALOG);
	poop_desk_destroy(desk);
}

POOP_TEST(floating_focus, edge, directions_find_the_closest_one) {
	set_up_two_monitors();
	open_floating(DIALOG, 0, 20, 20); // in the middle
	open_floating(SECOND, 0, 20, 20);
	assert_true(poop_desk_move(desk, POOP_DIRECTION_LEFT, 80));
	open_floating(THIRD, 0, 20, 20);
	assert_true(poop_desk_move(desk, POOP_DIRECTION_LEFT, 30));
	assert_true(poop_desk_move(desk, POOP_DIRECTION_UP, 30));
	assert_true(poop_desk_focus(desk, DIALOG));
	assert_true(poop_desk_focus_direction(desk, POOP_DIRECTION_LEFT));
	assert_int_equal(poop_desk_focused(desk), THIRD);
	assert_true(poop_desk_focus_direction(desk, POOP_DIRECTION_DOWN));
	assert_int_equal(poop_desk_focused(desk), DIALOG);
	assert_true(poop_desk_focus_direction(desk, POOP_DIRECTION_UP));
	assert_int_equal(poop_desk_focused(desk), THIRD);
	assert_true(poop_desk_focus_direction(desk, POOP_DIRECTION_LEFT));
	assert_int_equal(poop_desk_focused(desk), SECOND);
	assert_true(poop_desk_focus_direction(desk, POOP_DIRECTION_RIGHT));
	assert_true(poop_desk_focus_direction(desk, POOP_DIRECTION_RIGHT));
	assert_int_equal(poop_desk_focused(desk), DIALOG);
	assert_true(poop_desk_focus_direction(desk, POOP_DIRECTION_RIGHT));
	assert_int_equal(poop_desk_focused(desk), 0); // on the other monitor
	assert_true(poop_desk_focus_direction(desk, POOP_DIRECTION_LEFT));
	assert_int_equal(poop_desk_focused(desk), TILE);
	poop_desk_destroy(desk);
}

// What counts is the middle, not the side.
POOP_TEST(floating_focus, edge, directions_go_by_the_middle) {
	set_up();
	open_floating(SECOND, 0, 60, 20);
	assert_true(poop_desk_move(desk, POOP_DIRECTION_LEFT, 5));
	assert_true(poop_desk_move(desk, POOP_DIRECTION_UP, 5));
	open_floating(DIALOG, 0, 20, 50);
	expect_place(SECOND, 65, 35, 60, 20);
	expect_place(DIALOG, 90, 25, 20, 50);
	assert_false(poop_desk_focus_direction(desk, POOP_DIRECTION_RIGHT));
	assert_false(poop_desk_focus_direction(desk, POOP_DIRECTION_DOWN));
	assert_true(poop_desk_focus_direction(desk, POOP_DIRECTION_LEFT));
	assert_int_equal(poop_desk_focused(desk), SECOND);
	assert_true(poop_desk_focus_direction(desk, POOP_DIRECTION_DOWN));
	assert_int_equal(poop_desk_focused(desk), DIALOG);
	poop_desk_destroy(desk);
}

POOP_TEST(floating_focus, edge, also_up_and_down) {
	set_up();
	open_floating(SECOND, 0, 20, 60);
	assert_true(poop_desk_move(desk, POOP_DIRECTION_UP, 5));
	open_floating(DIALOG, 0, 20, 20);
	open_floating(THIRD, 0, 20, 20);
	assert_true(poop_desk_move(desk, POOP_DIRECTION_DOWN, 30));
	assert_true(poop_desk_focus_direction(desk, POOP_DIRECTION_UP));
	assert_int_equal(poop_desk_focused(desk), DIALOG);
	assert_true(poop_desk_focus_direction(desk, POOP_DIRECTION_UP));
	assert_int_equal(poop_desk_focused(desk), SECOND);
	assert_true(poop_desk_focus_direction(desk, POOP_DIRECTION_DOWN));
	assert_int_equal(poop_desk_focused(desk), DIALOG);
	assert_true(poop_desk_focus_direction(desk, POOP_DIRECTION_DOWN));
	assert_int_equal(poop_desk_focused(desk), THIRD);
	poop_desk_destroy(desk);
}

POOP_TEST(floating_focus, failure, stays_if_there_is_only_one_kind) {
	set_up();
	assert_false(poop_desk_switch_focus(desk));
	assert_int_equal(poop_desk_focused(desk), TILE);
	open_floating(DIALOG, 0, 40, 20);
	assert_false(poop_desk_focus_direction(desk, POOP_DIRECTION_LEFT));
	assert_int_equal(poop_desk_focused(desk), DIALOG);
	assert_true(poop_desk_close(desk, TILE));
	assert_false(poop_desk_switch_focus(desk));
	assert_int_equal(poop_desk_focused(desk), DIALOG);
	poop_desk_destroy(desk);
}

POOP_TEST(floating_toggle, normal, there_and_back) {
	set_up();
	assert_true(poop_desk_open(desk, OTHER_TILE));
	assert_true(poop_desk_toggle_floating(desk));
	assert_int_equal(poop_desk_focused(desk), OTHER_TILE);
	expect_order(OTHER_TILE, 0, 0);
	assert_true(poop_desk_floats(desk, OTHER_TILE));
	assert_false(poop_desk_floats(desk, TILE));
	assert_false(poop_desk_floats(desk, SECOND)); // nobody knows it
	expect_place(TILE, 0, 0, 200, 100);
	expect_place(OTHER_TILE, 50, 12, 100, 75);
	assert_true(poop_desk_toggle_floating(desk));
	assert_int_equal(poop_desk_focused(desk), OTHER_TILE);
	expect_order(0, 0, 0);
	assert_false(poop_desk_floats(desk, OTHER_TILE));
	expect_place(TILE, 0, 0, 100, 100);
	expect_place(OTHER_TILE, 100, 0, 100, 100);
	poop_desk_destroy(desk);
}

POOP_TEST(floating_toggle, edge, a_dialog_can_become_a_tile) {
	set_up_two_monitors();
	open_floating(DIALOG, 0, 40, 20);
	open_floating(SECOND, 0, 40, 20);
	assert_true(poop_desk_focus(desk, DIALOG));
	assert_true(poop_desk_toggle_floating(desk));
	assert_int_equal(poop_desk_focused(desk), DIALOG);
	expect_place(DIALOG, 100, 0, 100, 100);
	expect_order(SECOND, 0, 0);
	poop_desk_destroy(desk);
}

POOP_TEST(floating_toggle, failure, changes_nothing_if_it_can_not) {
	desk = poop_desk_create();
	assert_false(poop_desk_toggle_floating(desk));
	assert_true(poop_desk_open(desk, TILE));
	assert_false(poop_desk_toggle_floating(desk)); // no monitor
	assert_true(poop_desk_set_monitor(desk, LEFT_MONITOR, left_place));
	calls_until_failure = 1;
	bool has_worked = poop_desk_toggle_floating(desk);
	calls_until_failure = 0;
	assert_false(has_worked);
	expect_place(TILE, 0, 0, 200, 100);
	open_floating(DIALOG, 0, 40, 20);
	calls_until_failure = 1;
	has_worked = poop_desk_toggle_floating(desk);
	calls_until_failure = 0;
	assert_false(has_worked);
	expect_place(DIALOG, 80, 40, 40, 20);
	expect_order(DIALOG, 0, 0);
	poop_desk_destroy(desk);
}

POOP_TEST(floating_move, normal, by_so_many_pixels) {
	set_up();
	open_floating(DIALOG, 0, 40, 20);
	assert_true(poop_desk_move(desk, POOP_DIRECTION_LEFT, STEP));
	expect_place(DIALOG, 70, 40, 40, 20);
	assert_true(poop_desk_move(desk, POOP_DIRECTION_UP, STEP));
	expect_place(DIALOG, 70, 30, 40, 20);
	assert_true(poop_desk_move(desk, POOP_DIRECTION_RIGHT, 2 * STEP));
	expect_place(DIALOG, 90, 30, 40, 20);
	assert_true(poop_desk_move(desk, POOP_DIRECTION_DOWN, 2 * STEP));
	expect_place(DIALOG, 90, 50, 40, 20);
	expect_place(TILE, 0, 0, 200, 100);
	poop_desk_destroy(desk);
}

POOP_TEST(floating_move, edge, first_to_the_side_then_to_the_next_monitor) {
	set_up_two_monitors();
	open_floating(DIALOG, 0, 40, 20);
	assert_true(poop_desk_move(desk, POOP_DIRECTION_RIGHT, 1000));
	expect_place(DIALOG, 160, 40, 40, 20);
	assert_true(poop_desk_move(desk, POOP_DIRECTION_RIGHT, STEP));
	expect_place(DIALOG, 200, 40, 40, 20);
	assert_int_equal(poop_desk_focused(desk), DIALOG);
	assert_true(poop_desk_open(desk, OTHER_TILE)); // the focus went along
	assert_int_equal(poop_desk_focused(desk), OTHER_TILE);
	expect_place(OTHER_TILE, 200, 0, 400, 300);
	assert_true(poop_desk_focus(desk, DIALOG));
	assert_true(poop_desk_move(desk, POOP_DIRECTION_LEFT, STEP));
	expect_place(DIALOG, 160, 40, 40, 20);
	poop_desk_destroy(desk);
}

// It was only cut because the first monitor is that small.
POOP_TEST(floating_move, edge, a_larger_monitor_shows_all_of_it) {
	set_up_two_monitors();
	open_floating(DIALOG, 0, 300, 200);
	expect_place(DIALOG, 0, 0, 200, 100);
	assert_true(poop_desk_move(desk, POOP_DIRECTION_RIGHT, STEP));
	expect_place(DIALOG, 200, 0, 300, 200);
	assert_true(poop_desk_focus(desk, TILE));
	open_floating(OTHER_TILE, 0, 300, 20);
	assert_true(poop_desk_move(desk, POOP_DIRECTION_DOWN, STEP));
	assert_true(poop_desk_push(desk, POOP_DIRECTION_DOWN, STEP));
	expect_place(OTHER_TILE, 0, 50, 200, 30);
	assert_true(poop_desk_move(desk, POOP_DIRECTION_RIGHT, STEP));
	expect_place(OTHER_TILE, 200, 50, 300, 30);
	assert_true(poop_desk_focus(desk, TILE));
	open_floating(SECOND, 0, 40, 20);
	assert_true(poop_desk_move(desk, POOP_DIRECTION_DOWN, 1000));
	open_floating(THIRD, SECOND, 200, 40); // a part would be below the monitor
	expect_place(THIRD, 0, 60, 200, 40);
	assert_true(poop_desk_move(desk, POOP_DIRECTION_RIGHT, STEP));
	expect_place(THIRD, 200, 60, 200, 40);
	poop_desk_destroy(desk);
}

// It is where the user has seen it, not where it would be with enough space.
POOP_TEST(floating_move, edge, enters_a_monitor_where_it_was) {
	set_up();
	const struct poop_rect below = {0, 100, 400, 200};
	assert_true(poop_desk_set_monitor(desk, RIGHT_MONITOR, below));
	assert_true(poop_desk_open(desk, OTHER_TILE));
	open_floating(DIALOG, OTHER_TILE, 140, 100);
	expect_place(DIALOG, 60, 0, 140, 100);
	assert_true(poop_desk_move(desk, POOP_DIRECTION_DOWN, STEP));
	expect_place(DIALOG, 60, 100, 140, 100);
	poop_desk_destroy(desk);
}

POOP_TEST(floating_move, failure, not_into_the_void) {
	set_up_two_monitors();
	open_floating(DIALOG, 0, 40, 20);
	assert_true(poop_desk_move(desk, POOP_DIRECTION_LEFT, 1000));
	assert_false(poop_desk_move(desk, POOP_DIRECTION_LEFT, STEP));
	expect_place(DIALOG, 0, 40, 40, 20);
	assert_true(poop_desk_move(desk, POOP_DIRECTION_UP, 1000));
	assert_false(poop_desk_move(desk, POOP_DIRECTION_UP, STEP));
	expect_place(DIALOG, 0, 0, 40, 20);
	poop_desk_destroy(desk);
}

POOP_TEST(floating_size, normal, keys_push_the_right_and_the_lower_border) {
	set_up();
	open_floating(DIALOG, 0, 40, 20);
	assert_true(poop_desk_push(desk, POOP_DIRECTION_RIGHT, STEP));
	expect_place(DIALOG, 80, 40, 50, 20);
	assert_true(poop_desk_push(desk, POOP_DIRECTION_DOWN, STEP));
	expect_place(DIALOG, 80, 40, 50, 30);
	assert_true(poop_desk_push(desk, POOP_DIRECTION_LEFT, 2 * STEP));
	expect_place(DIALOG, 80, 40, 30, 30);
	assert_true(poop_desk_push(desk, POOP_DIRECTION_UP, 2 * STEP));
	expect_place(DIALOG, 80, 40, 30, 10);
	poop_desk_destroy(desk);
}

POOP_TEST(floating_size, normal, an_app_can_choose_another_one) {
	set_up();
	open_floating(DIALOG, 0, 40, 20);
	assert_true(poop_desk_resize(desk, DIALOG, 0, 60, 50));
	expect_place(DIALOG, 80, 40, 60, 50);
	assert_true(poop_desk_resize(desk, DIALOG, 0, 150, 80));
	expect_place(DIALOG, 50, 20, 150, 80);
	poop_desk_destroy(desk);
}

// The app does not know that it was moved to stay on the monitor.
POOP_TEST(floating_size, edge, it_changes_where_the_user_sees_it) {
	set_up();
	assert_true(poop_desk_open(desk, OTHER_TILE));
	open_floating(DIALOG, OTHER_TILE, 140, 20);
	expect_place(DIALOG, 60, 40, 140, 20);
	assert_true(poop_desk_resize(desk, DIALOG, 0, 40, 20));
	expect_place(DIALOG, 60, 40, 40, 20);
	open_floating(SECOND, OTHER_TILE, 140, 20);
	assert_true(poop_desk_push(desk, POOP_DIRECTION_LEFT, STEP));
	expect_place(SECOND, 60, 40, 130, 20);
	assert_true(poop_desk_move(desk, POOP_DIRECTION_DOWN, 1000));
	open_floating(THIRD, SECOND, 20, 60);
	expect_place(THIRD, 115, 40, 20, 60);
	assert_true(poop_desk_push(desk, POOP_DIRECTION_UP, STEP));
	expect_place(THIRD, 115, 40, 20, 50);
	poop_desk_destroy(desk);
}

// Because the user has pulled them.
POOP_TEST(floating_size, edge, other_sides_can_move_instead) {
	set_up();
	open_floating(DIALOG, 0, 40, 20);
	unsigned sides = POOP_SIDE_LEFT | POOP_SIDE_TOP;
	assert_true(poop_desk_resize(desk, DIALOG, sides, 60, 30));
	expect_place(DIALOG, 60, 30, 60, 30);
	assert_true(poop_desk_resize(desk, DIALOG, POOP_SIDE_LEFT, 40, 20));
	expect_place(DIALOG, 80, 30, 40, 20);
	assert_true(poop_desk_resize(desk, DIALOG, POOP_SIDE_RIGHT, 50, 20));
	expect_place(DIALOG, 80, 30, 50, 20);
	assert_true(poop_desk_resize(desk, DIALOG, sides, 150, 60));
	expect_place(DIALOG, 0, 0, 150, 60); // there is no more space
	poop_desk_destroy(desk);
}

// An app says it with each picture, also if we can't show all of it.
POOP_TEST(floating_size, edge, the_same_one_changes_nothing) {
	set_up();
	open_floating(DIALOG, 0, 300, 20);
	expect_place(DIALOG, 0, 40, 200, 20);
	assert_true(poop_desk_resize(desk, DIALOG, 0, 300, 20));
	const struct poop_rect larger = {0, 0, 400, 100};
	assert_true(poop_desk_set_monitor(desk, LEFT_MONITOR, larger));
	expect_place(DIALOG, 50, 40, 300, 20);
	poop_desk_destroy(desk);
}

POOP_TEST(floating_size, edge, it_has_limits) {
	set_up();
	open_floating(DIALOG, 0, 40, 20);
	assert_true(poop_desk_push(desk, POOP_DIRECTION_RIGHT, 1000));
	assert_false(poop_desk_push(desk, POOP_DIRECTION_RIGHT, STEP));
	expect_place(DIALOG, 0, 40, 200, 20);
	assert_true(poop_desk_push(desk, POOP_DIRECTION_LEFT, 1000));
	assert_false(poop_desk_push(desk, POOP_DIRECTION_LEFT, STEP));
	expect_place(DIALOG, 0, 40, 10, 20);
	assert_true(poop_desk_push(desk, POOP_DIRECTION_DOWN, 1000));
	assert_false(poop_desk_push(desk, POOP_DIRECTION_DOWN, STEP));
	expect_place(DIALOG, 0, 0, 10, 100);
	assert_true(poop_desk_push(desk, POOP_DIRECTION_UP, 1000));
	assert_false(poop_desk_push(desk, POOP_DIRECTION_UP, STEP));
	expect_place(DIALOG, 0, 0, 10, 5);
	poop_desk_destroy(desk);
}

POOP_TEST(floating_size, failure, tiles_have_none_of_their_own) {
	set_up();
	open_floating(DIALOG, 0, 40, 20);
	assert_false(poop_desk_resize(desk, TILE, 0, 60, 50));
	assert_false(poop_desk_resize(desk, SECOND, 0, 60, 50));
	expect_place(TILE, 0, 0, 200, 100);
	assert_false(poop_desk_split(desk, POOP_SPLIT_VERTICAL));
	assert_true(poop_desk_open(desk, OTHER_TILE)); // so this is beside it
	expect_place(OTHER_TILE, 100, 0, 100, 100);
	poop_desk_destroy(desk);
}

POOP_TEST(floating_monitors, normal, stays_at_the_same_spot) {
	set_up();
	open_floating(DIALOG, 0, 40, 20);
	open_floating(SECOND, 0, 40, 20);
	assert_true(poop_desk_move(desk, POOP_DIRECTION_LEFT, 50));
	const struct poop_rect larger = {100, 50, 400, 200};
	assert_true(poop_desk_set_monitor(desk, LEFT_MONITOR, larger));
	expect_place(DIALOG, 280, 140, 40, 20);
	expect_place(SECOND, 180, 140, 40, 20);
	poop_desk_destroy(desk);
}

POOP_TEST(floating_monitors, edge, moves_when_its_own_goes) {
	set_up_two_monitors();
	open_floating(DIALOG, TILE, 40, 20);
	assert_true(poop_desk_focus_monitor(desk, RIGHT_MONITOR));
	assert_true(poop_desk_open(desk, OTHER_TILE));
	open_floating(SECOND, 0, 40, 20);
	assert_true(poop_desk_focus(desk, OTHER_TILE));
	poop_desk_remove_monitor(desk, LEFT_MONITOR);
	assert_int_equal(poop_desk_focused(desk), OTHER_TILE);
	expect_place(DIALOG, 380, 140, 40, 20);
	expect_order(SECOND, DIALOG, 0);
	poop_desk_destroy(desk);
}

POOP_TEST(floating_monitors, edge, takes_the_focus_along) {
	set_up_two_monitors();
	assert_true(poop_desk_focus_monitor(desk, RIGHT_MONITOR));
	assert_true(poop_desk_open(desk, OTHER_TILE));
	open_floating(SECOND, 0, 40, 20);
	open_floating(DIALOG, TILE, 40, 20);
	assert_true(poop_desk_focus(desk, SECOND));
	assert_true(poop_desk_focus_monitor(desk, LEFT_MONITOR));
	assert_int_equal(poop_desk_focused(desk), DIALOG);
	poop_desk_remove_monitor(desk, LEFT_MONITOR);
	assert_int_equal(poop_desk_focused(desk), DIALOG);
	poop_desk_remove_monitor(desk, RIGHT_MONITOR);
	assert_true(poop_desk_set_monitor(desk, LEFT_MONITOR, left_place));
	assert_int_equal(poop_desk_focused(desk), DIALOG);
	expect_place(DIALOG, 80, 40, 40, 20);
	poop_desk_destroy(desk);
}

POOP_TEST(floating_monitors, edge, the_focus_may_be_on_a_third_one) {
	set_up_two_monitors();
	open_floating(DIALOG, 0, 40, 20);
	const struct poop_rect third = {5000, 0, 100, 100};
	assert_true(poop_desk_set_monitor(desk, THIRD_MONITOR, third));
	assert_true(poop_desk_focus_monitor(desk, RIGHT_MONITOR));
	assert_true(poop_desk_open(desk, OTHER_TILE));
	assert_true(poop_desk_focus_monitor(desk, THIRD_MONITOR));
	open_floating(SECOND, 0, 40, 20);
	poop_desk_remove_monitor(desk, LEFT_MONITOR);
	assert_int_equal(poop_desk_focused(desk), SECOND);
	expect_place(DIALOG, 380, 140, 40, 20);
	poop_desk_destroy(desk);
}

POOP_TEST(floating_monitors, failure, a_shortage_loses_no_window) {
	set_up_two_monitors();
	assert_true(poop_desk_open(desk, OTHER_TILE));
	open_floating(DIALOG, 0, 40, 20);
	assert_true(poop_desk_focus_monitor(desk, RIGHT_MONITOR));
	assert_true(poop_desk_open(desk, SECOND));
	assert_true(poop_desk_split(desk, POOP_SPLIT_VERTICAL));
	calls_until_failure = 1;
	poop_desk_remove_monitor(desk, LEFT_MONITOR);
	calls_until_failure = 0;
	assert_false(poop_desk_focus(desk, DIALOG)); // it waits
	assert_int_equal(poop_desk_next_floating(desk, 0), DIALOG);
	open_floating(THIRD, DIALOG, 40, 20); // where the user can see it
	expect_place(THIRD, 380, 140, 40, 20);
	assert_true(poop_desk_set_monitor(desk, RIGHT_MONITOR, right_place));
	assert_true(poop_desk_focus(desk, DIALOG));
	expect_place(DIALOG, 380, 140, 40, 20);
	expect_order(DIALOG, THIRD, 0);
	poop_desk_destroy(desk);
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(floating_open, normal, over_the_middle_of_its_owner),
		POOP_CASE(floating_open, normal, or_in_the_middle_of_the_monitor),
		POOP_CASE(floating_open, edge, where_its_owner_is),
		POOP_CASE(floating_open, edge, never_beyond_the_monitor),
		POOP_CASE(floating_open, edge, it_waits_for_a_monitor),
		POOP_CASE(floating_open, failure, refuses_what_it_can_not_add),
		POOP_CASE(floating_order, normal, the_focus_is_on_top),
		POOP_CASE(floating_order, edge, but_below_its_own_dialogs),
		POOP_CASE(floating_order, edge, a_dialog_waits_for_its_owner),
		POOP_CASE(floating_order, edge, an_orphan_belongs_to_nobody),
		POOP_CASE(floating_order, failure, only_knows_those_that_float),
		POOP_CASE(floating_focus, normal, switches_between_both_kinds),
		POOP_CASE(floating_focus, edge, goes_back_to_where_it_was),
		POOP_CASE(floating_focus, edge, directions_find_the_closest_one),
		POOP_CASE(floating_focus, edge, directions_go_by_the_middle),
		POOP_CASE(floating_focus, edge, also_up_and_down),
		POOP_CASE(floating_focus, failure, stays_if_there_is_only_one_kind),
		POOP_CASE(floating_toggle, normal, there_and_back),
		POOP_CASE(floating_toggle, edge, a_dialog_can_become_a_tile),
		POOP_CASE(floating_toggle, failure, changes_nothing_if_it_can_not),
		POOP_CASE(floating_move, normal, by_so_many_pixels),
		POOP_CASE(
			floating_move, edge, first_to_the_side_then_to_the_next_monitor),
		POOP_CASE(floating_move, edge, a_larger_monitor_shows_all_of_it),
		POOP_CASE(floating_move, edge, enters_a_monitor_where_it_was),
		POOP_CASE(floating_move, failure, not_into_the_void),
		POOP_CASE(
			floating_size, normal, keys_push_the_right_and_the_lower_border),
		POOP_CASE(floating_size, normal, an_app_can_choose_another_one),
		POOP_CASE(floating_size, edge, it_changes_where_the_user_sees_it),
		POOP_CASE(floating_size, edge, other_sides_can_move_instead),
		POOP_CASE(floating_size, edge, the_same_one_changes_nothing),
		POOP_CASE(floating_size, edge, it_has_limits),
		POOP_CASE(floating_size, failure, tiles_have_none_of_their_own),
		POOP_CASE(floating_monitors, normal, stays_at_the_same_spot),
		POOP_CASE(floating_monitors, edge, moves_when_its_own_goes),
		POOP_CASE(floating_monitors, edge, takes_the_focus_along),
		POOP_CASE(floating_monitors, edge, the_focus_may_be_on_a_third_one),
		POOP_CASE(floating_monitors, failure, a_shortage_loses_no_window),
	};
	return POOP_RUN(cases);
}

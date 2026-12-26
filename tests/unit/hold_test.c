// Windows that follow the mouse.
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
	FAR = 10000,
	TILE = 10,
	OTHER_TILE = 11,
	DIALOG = 20,
	SECOND = 21,
	BOTTOM_RIGHT = POOP_SIDE_BOTTOM | POOP_SIDE_RIGHT,
};

static const struct poop_rect left_place = {0, 0, 200, 100};
static const struct poop_rect right_place = {200, 0, 400, 300};
static const struct poop_limits no_limits = {0, 0, 0, 0};

static struct poop_desk *desk;

// A tile that has the left monitor for itself, and another monitor.
static void set_up(void) {
	desk = poop_desk_create();
	assert_non_null(desk);
	assert_true(poop_desk_set_monitor(desk, LEFT_MONITOR, left_place));
	assert_true(poop_desk_set_monitor(desk, RIGHT_MONITOR, right_place));
	assert_true(poop_desk_focus_monitor(desk, LEFT_MONITOR));
	assert_true(poop_desk_open(desk, TILE));
}

// The same with a dialog in the middle, from 80 to 120 and from 40 to 60.
static void set_up_dialog(void) {
	set_up();
	assert_true(poop_desk_open_floating(desk, DIALOG, 0, 40, 20));
}

static void hold(int x, int y) {
	assert_true(poop_desk_hold(desk, DIALOG, x, y));
	assert_int_equal(poop_desk_held(desk), DIALOG);
}

static void hold_sides(unsigned sides, int x, int y) {
	assert_true(poop_desk_hold_sides(desk, DIALOG, sides, &no_limits, x, y));
	assert_int_equal(poop_desk_held(desk), DIALOG);
}

static void expect_place(int x, int y, int width, int height) {
	struct poop_rect place = {0, 0, 0, 0};
	assert_true(poop_desk_find(desk, DIALOG, &place));
	assert_int_equal(place.x, x);
	assert_int_equal(place.y, y);
	assert_int_equal(place.width, width);
	assert_int_equal(place.height, height);
}

POOP_TEST(hold, normal, the_window_follows_the_mouse) {
	set_up_dialog();
	hold(90, 45);
	expect_place(80, 40, 40, 20);
	poop_desk_drag(desk, LEFT_MONITOR, 100, 50);
	expect_place(90, 45, 40, 20);
	poop_desk_drag(desk, LEFT_MONITOR, 60, 30);
	expect_place(50, 25, 40, 20);
	poop_desk_let_go(desk);
	assert_int_equal(poop_desk_held(desk), 0);
	poop_desk_drag(desk, LEFT_MONITOR, 100, 50);
	expect_place(50, 25, 40, 20);
	poop_desk_destroy(desk);
}

// The mouse finds it again at the same spot when it comes back.
POOP_TEST(hold, edge, stops_at_the_side_of_the_monitor) {
	set_up_dialog();
	hold(90, 45);
	poop_desk_drag(desk, LEFT_MONITOR, 0, 0);
	expect_place(0, 0, 40, 20);
	poop_desk_drag(desk, LEFT_MONITOR, 199, 99);
	expect_place(160, 80, 40, 20);
	poop_desk_drag(desk, LEFT_MONITOR, 100, 50);
	expect_place(90, 45, 40, 20);
	poop_desk_destroy(desk);
}

POOP_TEST(hold, edge, jumps_to_the_monitor_of_the_mouse) {
	set_up_dialog();
	hold(90, 45);
	poop_desk_drag(desk, LEFT_MONITOR, 199, 45);
	expect_place(160, 40, 40, 20);
	poop_desk_drag(desk, RIGHT_MONITOR, 200, 45);
	expect_place(200, 40, 40, 20);
	assert_int_equal(poop_desk_focused(desk), DIALOG);
	poop_desk_drag(desk, RIGHT_MONITOR, 400, 250);
	expect_place(390, 245, 40, 20);
	assert_true(poop_desk_open(desk, OTHER_TILE)); // the focus went along
	struct poop_rect place = {0, 0, 0, 0};
	assert_true(poop_desk_find(desk, OTHER_TILE, &place));
	assert_int_equal(place.x, 200);
	assert_int_equal(place.width, 400);
	poop_desk_drag(desk, LEFT_MONITOR, 100, 50);
	expect_place(90, 45, 40, 20);
	poop_desk_destroy(desk);
}

POOP_TEST(hold, edge, a_larger_monitor_shows_all_of_it) {
	set_up();
	assert_true(poop_desk_open_floating(desk, DIALOG, 0, 300, 200));
	expect_place(0, 0, 200, 100);
	hold(150, 50);
	poop_desk_drag(desk, LEFT_MONITOR, 100, 20);
	expect_place(0, 0, 200, 100);
	poop_desk_drag(desk, RIGHT_MONITOR, 400, 100);
	expect_place(250, 50, 300, 200);
	poop_desk_destroy(desk);
}

POOP_TEST(hold, edge, ends_what_is_fullscreen_where_it_goes) {
	set_up_dialog();
	assert_true(poop_desk_focus_monitor(desk, RIGHT_MONITOR));
	assert_true(poop_desk_open(desk, OTHER_TILE));
	assert_true(poop_desk_set_fullscreen(desk, OTHER_TILE, true));
	assert_true(poop_desk_focus(desk, DIALOG));
	hold(90, 45);
	poop_desk_drag(desk, LEFT_MONITOR, 199, 45);
	assert_true(poop_desk_is_fullscreen(desk, OTHER_TILE));
	poop_desk_drag(desk, RIGHT_MONITOR, 300, 45);
	assert_false(poop_desk_is_fullscreen(desk, OTHER_TILE));
	assert_true(poop_desk_is_visible(desk, DIALOG));
	assert_int_equal(poop_desk_focused(desk), DIALOG);
	poop_desk_destroy(desk);
}

// A shortcut has moved it meanwhile, or it is a window behind a dialog.
POOP_TEST(hold, edge, leaves_the_focus_where_it_is) {
	set_up_dialog();
	hold(90, 45);
	assert_true(poop_desk_focus(desk, TILE));
	poop_desk_drag(desk, LEFT_MONITOR, 100, 50);
	assert_int_equal(poop_desk_focused(desk), TILE);
	poop_desk_drag(desk, RIGHT_MONITOR, 300, 45);
	expect_place(290, 40, 40, 20);
	assert_int_equal(poop_desk_focused(desk), TILE);
	assert_int_equal(poop_desk_next_floating(desk, 0), DIALOG);
	poop_desk_destroy(desk);
}

POOP_TEST(hold, edge, goes_on_if_its_monitor_is_unplugged) {
	set_up_dialog();
	hold(90, 45);
	poop_desk_remove_monitor(desk, LEFT_MONITOR);
	assert_int_equal(poop_desk_held(desk), DIALOG);
	poop_desk_drag(desk, RIGHT_MONITOR, 300, 100);
	expect_place(290, 95, 40, 20);
	poop_desk_remove_monitor(desk, RIGHT_MONITOR);
	poop_desk_drag(desk, RIGHT_MONITOR, 400, 100);
	assert_true(poop_desk_set_monitor(desk, RIGHT_MONITOR, right_place));
	expect_place(290, 95, 40, 20);
	poop_desk_destroy(desk);
}

POOP_TEST(hold, edge, ends_with_the_window) {
	set_up_dialog();
	hold(90, 45);
	assert_true(poop_desk_toggle_floating(desk));
	assert_int_equal(poop_desk_held(desk), 0);
	assert_true(poop_desk_toggle_floating(desk));
	assert_int_equal(poop_desk_held(desk), 0);
	hold(100, 50);
	assert_true(poop_desk_set_fullscreen(desk, DIALOG, true));
	assert_int_equal(poop_desk_held(desk), 0);
	assert_true(poop_desk_set_fullscreen(desk, DIALOG, false));
	hold(100, 50);
	assert_true(poop_desk_close(desk, TILE)); // another one
	assert_int_equal(poop_desk_held(desk), DIALOG);
	assert_true(poop_desk_close(desk, DIALOG));
	assert_int_equal(poop_desk_held(desk), 0);
	poop_desk_drag(desk, LEFT_MONITOR, 100, 50);
	poop_desk_destroy(desk);
}

POOP_TEST(hold, failure, only_what_is_on_a_monitor_and_not_fullscreen) {
	set_up_dialog();
	assert_true(poop_desk_hold(desk, TILE, 10, 10));
	poop_desk_let_go(desk);
	assert_false(poop_desk_hold(desk, SECOND, 10, 10));
	assert_false(poop_desk_hold(desk, 0, 10, 10));
	assert_int_equal(poop_desk_held(desk), 0);
	hold(90, 45);
	poop_desk_drag(desk, 3, 100, 50); // no such monitor
	poop_desk_drag(desk, 0, 100, 50);
	expect_place(80, 40, 40, 20);
	assert_true(poop_desk_set_fullscreen(desk, DIALOG, true));
	assert_false(poop_desk_hold(desk, DIALOG, 90, 45));
	assert_true(poop_desk_set_fullscreen(desk, DIALOG, false));
	poop_desk_remove_monitor(desk, LEFT_MONITOR);
	poop_desk_remove_monitor(desk, RIGHT_MONITOR);
	assert_false(poop_desk_hold(desk, DIALOG, 90, 45));
	assert_false(poop_desk_hold(desk, TILE, 10, 10));
	poop_desk_destroy(desk);
}

POOP_TEST(hold_sides, normal, only_these_follow_the_mouse) {
	set_up_dialog();
	hold_sides(BOTTOM_RIGHT, 115, 55);
	poop_desk_drag(desk, LEFT_MONITOR, 125, 60);
	expect_place(80, 40, 50, 25);
	poop_desk_drag(desk, LEFT_MONITOR, 105, 50);
	expect_place(80, 40, 30, 15);
	poop_desk_let_go(desk);
	assert_int_equal(poop_desk_held(desk), 0);
	hold_sides(POOP_SIDE_LEFT, 82, 50);
	poop_desk_drag(desk, LEFT_MONITOR, 72, 90);
	expect_place(70, 40, 40, 15);
	poop_desk_destroy(desk);
}

POOP_TEST(hold_sides, edge, within_all_limits) {
	set_up_dialog();
	const struct poop_limits limits = {30, 15, 60, 30};
	assert_true(
		poop_desk_hold_sides(desk, DIALOG, BOTTOM_RIGHT, &limits, 115, 55));
	poop_desk_drag(desk, LEFT_MONITOR, FAR, FAR);
	expect_place(80, 40, 60, 30);
	poop_desk_drag(desk, LEFT_MONITOR, -FAR, -FAR);
	expect_place(80, 40, 30, 15);
	hold_sides(BOTTOM_RIGHT, 105, 50);
	poop_desk_drag(desk, LEFT_MONITOR, FAR, FAR);
	expect_place(80, 40, 120, 60);
	poop_desk_drag(desk, RIGHT_MONITOR, FAR, FAR); // the mouse went on
	expect_place(80, 40, 120, 60);
	poop_desk_drag(desk, LEFT_MONITOR, -FAR, -FAR);
	expect_place(80, 40, 10, 5);
	poop_desk_destroy(desk);
}

// It is only cut because this monitor is so small.
POOP_TEST(hold_sides, edge, the_other_length_stays_as_the_app_wants_it) {
	set_up();
	assert_true(poop_desk_open_floating(desk, DIALOG, 0, 300, 20));
	expect_place(0, 40, 200, 20);
	hold_sides(POOP_SIDE_BOTTOM, 100, 58);
	poop_desk_drag(desk, LEFT_MONITOR, 100, 68);
	expect_place(0, 40, 200, 30);
	poop_desk_let_go(desk);
	hold(100, 50);
	poop_desk_drag(desk, RIGHT_MONITOR, 300, 50);
	expect_place(200, 40, 300, 30);
	poop_desk_destroy(desk);
}

POOP_TEST(hold_sides, edge, ends_on_another_monitor) {
	set_up_dialog();
	hold_sides(BOTTOM_RIGHT, 115, 55);
	assert_true(poop_desk_move(desk, POOP_DIRECTION_RIGHT, 1000));
	assert_int_equal(poop_desk_held(desk), DIALOG);
	assert_true(poop_desk_move(desk, POOP_DIRECTION_RIGHT, 10));
	assert_int_equal(poop_desk_held(desk), 0);
	poop_desk_drag(desk, RIGHT_MONITOR, 300, 90);
	expect_place(200, 40, 40, 20);
	hold_sides(BOTTOM_RIGHT, 235, 55);
	poop_desk_remove_monitor(desk, RIGHT_MONITOR);
	assert_int_equal(poop_desk_held(desk), 0);
	poop_desk_destroy(desk);
}

POOP_TEST(hold_sides, failure, needs_a_side_that_can_move) {
	set_up_dialog();
	assert_false(poop_desk_hold_sides(desk, DIALOG, 0, &no_limits, 115, 55));
	assert_false(
		poop_desk_hold_sides(desk, TILE, BOTTOM_RIGHT, &no_limits, 115, 55));
	assert_int_equal(poop_desk_held(desk), 0);
	hold_sides(BOTTOM_RIGHT, 115, 55);
	assert_true(poop_desk_focus(desk, TILE));
	assert_true(poop_desk_open(desk, OTHER_TILE));
	assert_false(
		poop_desk_hold_sides(desk, TILE, BOTTOM_RIGHT, &no_limits, 95, 95));
	assert_true(
		poop_desk_hold_sides(desk, TILE, POOP_SIDE_RIGHT, &no_limits, 95, 95));
	poop_desk_destroy(desk);
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(hold, normal, the_window_follows_the_mouse),
		POOP_CASE(hold, edge, stops_at_the_side_of_the_monitor),
		POOP_CASE(hold, edge, jumps_to_the_monitor_of_the_mouse),
		POOP_CASE(hold, edge, a_larger_monitor_shows_all_of_it),
		POOP_CASE(hold, edge, ends_what_is_fullscreen_where_it_goes),
		POOP_CASE(hold, edge, leaves_the_focus_where_it_is),
		POOP_CASE(hold, edge, goes_on_if_its_monitor_is_unplugged),
		POOP_CASE(hold, edge, ends_with_the_window),
		POOP_CASE(hold, failure, only_what_is_on_a_monitor_and_not_fullscreen),
		POOP_CASE(hold_sides, normal, only_these_follow_the_mouse),
		POOP_CASE(hold_sides, edge, within_all_limits),
		POOP_CASE(hold_sides, edge, the_other_length_stays_as_the_app_wants_it),
		POOP_CASE(hold_sides, edge, ends_on_another_monitor),
		POOP_CASE(hold_sides, failure, needs_a_side_that_can_move),
	};
	return POOP_RUN(cases);
}

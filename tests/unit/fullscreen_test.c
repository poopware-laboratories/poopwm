// Windows that cover their monitor.
#include "poop_test.h"

#include "poopwm/core/desk.h"
#include "poopwm/core/layout.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
	LEFT_MONITOR = 1,
	RIGHT_MONITOR = 2,
	STEP = 10,
	FILM = 10, // the left half of the left monitor
	TILE = 11, // the right half
	OTHER_TILE = 12,
	DIALOG = 20,
	SECOND = 21,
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

// Two tiles on the left monitor. The second one has the focus.
static void set_up(void) {
	desk = poop_desk_create();
	assert_non_null(desk);
	assert_true(poop_desk_set_monitor(desk, LEFT_MONITOR, left_place));
	assert_true(poop_desk_set_monitor(desk, RIGHT_MONITOR, right_place));
	assert_true(poop_desk_focus_monitor(desk, LEFT_MONITOR));
	assert_true(poop_desk_open(desk, FILM));
	assert_true(poop_desk_open(desk, TILE));
}

static void cover(poop_window window) {
	assert_true(poop_desk_set_fullscreen(desk, window, true));
	assert_true(poop_desk_is_fullscreen(desk, window));
	assert_true(poop_desk_is_visible(desk, window));
}

static void uncover(poop_window window) {
	assert_true(poop_desk_set_fullscreen(desk, window, false));
	assert_false(poop_desk_is_fullscreen(desk, window));
}

static void set_up_film(void) {
	set_up();
	cover(FILM);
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

static void expect_focus(poop_window window) {
	assert_int_equal(poop_desk_focused(desk), window);
}

POOP_TEST(fullscreen, normal, covers_its_monitor) {
	set_up_film();
	expect_place(FILM, 0, 0, 200, 100);
	assert_false(poop_desk_is_visible(desk, TILE));
	expect_place(TILE, 100, 0, 100, 100); // for later
	expect_focus(FILM);
	poop_desk_destroy(desk);
}

POOP_TEST(fullscreen, normal, goes_back_to_its_place) {
	set_up_film();
	uncover(FILM);
	expect_place(FILM, 0, 0, 100, 100);
	assert_true(poop_desk_is_visible(desk, TILE));
	expect_focus(FILM);
	poop_desk_destroy(desk);
}

POOP_TEST(fullscreen, edge, one_that_floats_keeps_its_size) {
	set_up();
	assert_true(poop_desk_open_floating(desk, DIALOG, 0, 40, 20));
	assert_true(poop_desk_focus(desk, TILE));
	cover(DIALOG);
	expect_place(DIALOG, 0, 0, 200, 100);
	expect_focus(DIALOG);
	assert_false(poop_desk_is_visible(desk, TILE));
	assert_true(poop_desk_floats(desk, DIALOG));
	assert_false(poop_desk_resize(desk, DIALOG, 0, 200, 100));
	uncover(DIALOG);
	expect_place(DIALOG, 80, 40, 40, 20);
	expect_focus(DIALOG);
	poop_desk_destroy(desk);
}

POOP_TEST(fullscreen, edge, there_is_one_on_each_monitor) {
	set_up_film();
	cover(TILE);
	assert_false(poop_desk_is_fullscreen(desk, FILM));
	assert_false(poop_desk_is_visible(desk, FILM));
	expect_focus(TILE);
	assert_true(poop_desk_focus_monitor(desk, RIGHT_MONITOR));
	assert_true(poop_desk_open(desk, OTHER_TILE));
	cover(OTHER_TILE);
	assert_true(poop_desk_is_fullscreen(desk, TILE));
	expect_place(TILE, 0, 0, 200, 100);
	expect_place(OTHER_TILE, 200, 0, 400, 300);
	uncover(TILE);
	assert_true(poop_desk_is_fullscreen(desk, OTHER_TILE));
	poop_desk_destroy(desk);
}

// Nor does it end what another window does.
POOP_TEST(fullscreen, failure, only_works_for_windows_that_are_there) {
	set_up();
	assert_true(poop_desk_is_visible(desk, FILM));
	assert_false(poop_desk_is_visible(desk, OTHER_TILE));
	assert_false(poop_desk_set_fullscreen(desk, OTHER_TILE, true));
	assert_false(poop_desk_set_fullscreen(desk, 0, true));
	assert_false(poop_desk_is_fullscreen(desk, 0));
	expect_place(FILM, 0, 0, 100, 100);
	cover(FILM);
	assert_true(poop_desk_set_fullscreen(desk, TILE, false));
	assert_false(poop_desk_set_fullscreen(desk, OTHER_TILE, false));
	assert_true(poop_desk_is_fullscreen(desk, FILM));
	poop_desk_destroy(desk);
}

POOP_TEST(fullscreen_dialogs, normal, stay_above) {
	set_up_film();
	assert_true(poop_desk_open_floating(desk, DIALOG, FILM, 40, 20));
	assert_true(poop_desk_is_visible(desk, DIALOG));
	expect_place(DIALOG, 80, 40, 40, 20);
	expect_focus(DIALOG);
	assert_true(poop_desk_open_floating(desk, SECOND, DIALOG, 20, 10));
	assert_true(poop_desk_is_visible(desk, SECOND));
	expect_focus(SECOND);
	assert_true(poop_desk_close(desk, SECOND));
	assert_true(poop_desk_close(desk, DIALOG));
	expect_focus(FILM);
	poop_desk_destroy(desk);
}

POOP_TEST(fullscreen_dialogs, edge, keep_the_focus) {
	set_up();
	assert_true(poop_desk_open_floating(desk, DIALOG, FILM, 40, 20));
	cover(FILM);
	expect_focus(DIALOG);
	uncover(FILM);
	expect_focus(DIALOG);
	poop_desk_destroy(desk);
}

POOP_TEST(fullscreen_dialogs, edge, can_be_arranged) {
	set_up_film();
	assert_true(poop_desk_open_floating(desk, DIALOG, FILM, 40, 20));
	assert_true(poop_desk_move(desk, POOP_DIRECTION_RIGHT, STEP));
	expect_place(DIALOG, 90, 40, 40, 20);
	assert_true(poop_desk_push(desk, POOP_DIRECTION_DOWN, STEP));
	expect_place(DIALOG, 90, 40, 40, 30);
	assert_false(poop_desk_toggle_floating(desk)); // it would be covered
	expect_place(FILM, 0, 0, 200, 100);
	poop_desk_destroy(desk);
}

// It belongs to the new one, so it stays visible.
POOP_TEST(fullscreen_dialogs, edge, keep_it_when_their_owner_takes_over) {
	set_up();
	assert_true(poop_desk_open_floating(desk, DIALOG, FILM, 40, 20));
	assert_true(poop_desk_focus(desk, TILE));
	cover(DIALOG);
	expect_focus(DIALOG);
	cover(FILM);
	expect_focus(DIALOG);
	expect_place(DIALOG, 30, 40, 40, 20);
	poop_desk_destroy(desk);
}

POOP_TEST(fullscreen_dialogs, edge, those_of_others_are_covered) {
	set_up();
	assert_true(poop_desk_open_floating(desk, DIALOG, TILE, 40, 20));
	cover(FILM);
	assert_false(poop_desk_is_visible(desk, DIALOG));
	expect_focus(FILM);
	assert_true(poop_desk_open_floating(desk, SECOND, DIALOG, 40, 20));
	assert_false(poop_desk_is_visible(desk, SECOND));
	expect_focus(FILM);
	uncover(FILM);
	assert_true(poop_desk_is_visible(desk, SECOND));
	expect_focus(FILM);
	poop_desk_destroy(desk);
}

// Its owner is not there, and might get there later.
POOP_TEST(fullscreen_dialogs, failure, can_not_belong_in_circles) {
	set_up();
	assert_true(poop_desk_open_floating(desk, DIALOG, SECOND, 40, 20));
	assert_true(poop_desk_open_floating(desk, SECOND, DIALOG, 40, 20));
	cover(FILM);
	assert_false(poop_desk_is_visible(desk, DIALOG));
	assert_false(poop_desk_is_visible(desk, SECOND));
	poop_desk_destroy(desk);
}

POOP_TEST(fullscreen_focus, normal, a_covered_window_ends_it) {
	set_up_film();
	assert_true(poop_desk_focus(desk, TILE));
	expect_focus(TILE);
	assert_false(poop_desk_is_fullscreen(desk, FILM));
	assert_true(poop_desk_is_visible(desk, TILE));
	expect_place(FILM, 0, 0, 100, 100);
	poop_desk_destroy(desk);
}

POOP_TEST(fullscreen_focus, normal, directions_lead_to_other_monitors) {
	set_up();
	cover(FILM);
	assert_true(poop_desk_focus_direction(desk, POOP_DIRECTION_RIGHT));
	expect_focus(0); // the right monitor is empty
	assert_true(poop_desk_focus_direction(desk, POOP_DIRECTION_LEFT));
	expect_focus(FILM); // not the closest one, which is covered
	assert_false(poop_desk_focus_direction(desk, POOP_DIRECTION_LEFT));
	poop_desk_destroy(desk);
}

POOP_TEST(fullscreen_focus, edge, stays_on_another_monitor) {
	set_up();
	assert_true(poop_desk_focus_monitor(desk, RIGHT_MONITOR));
	assert_true(poop_desk_open(desk, OTHER_TILE));
	cover(FILM);
	expect_focus(OTHER_TILE);
	uncover(FILM);
	expect_focus(OTHER_TILE);
	assert_true(poop_desk_focus_monitor(desk, LEFT_MONITOR));
	expect_focus(FILM);
	poop_desk_destroy(desk);
}

POOP_TEST(fullscreen_focus, edge, switches_to_its_dialog_and_back) {
	set_up_film();
	assert_true(poop_desk_open_floating(desk, SECOND, TILE, 40, 20));
	assert_false(poop_desk_switch_focus(desk)); // that one is covered
	assert_true(poop_desk_open_floating(desk, DIALOG, FILM, 40, 20));
	assert_true(poop_desk_switch_focus(desk));
	expect_focus(FILM);
	assert_true(poop_desk_switch_focus(desk));
	expect_focus(DIALOG);
	poop_desk_destroy(desk);
}

POOP_TEST(fullscreen_focus, edge, also_if_it_floats_itself) {
	set_up();
	assert_true(poop_desk_open_floating(desk, SECOND, 0, 60, 40));
	assert_true(poop_desk_open_floating(desk, DIALOG, SECOND, 40, 20));
	cover(SECOND);
	expect_focus(DIALOG);
	assert_true(poop_desk_switch_focus(desk));
	expect_focus(SECOND);
	assert_true(poop_desk_switch_focus(desk));
	expect_focus(DIALOG);
	assert_true(poop_desk_close(desk, DIALOG));
	expect_focus(SECOND);
	assert_false(poop_desk_switch_focus(desk));
	poop_desk_destroy(desk);
}

// The covered window is closer to the dialog than the one that covers it.
POOP_TEST(fullscreen_focus, edge, directions_skip_covered_windows) {
	set_up();
	assert_true(poop_desk_open_floating(desk, SECOND, 0, 40, 20));
	assert_true(poop_desk_open_floating(desk, DIALOG, FILM, 40, 20));
	expect_place(DIALOG, 30, 40, 40, 20);
	cover(FILM);
	expect_focus(DIALOG);
	assert_true(poop_desk_focus_direction(desk, POOP_DIRECTION_RIGHT));
	expect_focus(0); // on the right monitor
	poop_desk_destroy(desk);
}

POOP_TEST(fullscreen_focus, edge, goes_back_when_the_window_closes) {
	set_up();
	assert_true(poop_desk_open_floating(desk, DIALOG, 0, 40, 20));
	cover(FILM);
	expect_focus(FILM);
	assert_true(poop_desk_close(desk, FILM));
	expect_focus(DIALOG);
	assert_true(poop_desk_is_visible(desk, TILE));
	expect_place(TILE, 0, 0, 200, 100);
	poop_desk_destroy(desk);
}

POOP_TEST(fullscreen_focus, failure, never_goes_to_what_is_not_there) {
	set_up_film();
	assert_false(poop_desk_focus(desk, OTHER_TILE));
	assert_true(poop_desk_is_fullscreen(desk, FILM));
	expect_focus(FILM);
	assert_false(poop_desk_switch_focus(desk));
	assert_true(poop_desk_is_fullscreen(desk, FILM));
	poop_desk_destroy(desk);
}

POOP_TEST(fullscreen_others, normal, open_behind_it) {
	set_up_film();
	assert_true(poop_desk_open(desk, OTHER_TILE));
	assert_false(poop_desk_is_visible(desk, OTHER_TILE));
	expect_focus(FILM);
	expect_place(FILM, 0, 0, 200, 100);
	uncover(FILM);
	expect_focus(FILM);
	expect_place(FILM, 0, 0, 50, 100); // they share its place
	expect_place(OTHER_TILE, 50, 0, 50, 100);
	poop_desk_destroy(desk);
}

POOP_TEST(fullscreen_others, edge, each_one_shares_the_same_place) {
	set_up_film();
	assert_true(poop_desk_open(desk, OTHER_TILE));
	assert_true(poop_desk_open(desk, SECOND));
	uncover(FILM);
	expect_place(FILM, 0, 0, 50, 50);
	expect_place(SECOND, 0, 50, 50, 50);
	expect_place(OTHER_TILE, 50, 0, 50, 100);
	poop_desk_destroy(desk);
}

POOP_TEST(fullscreen_others, edge, a_floating_one_opens_behind_it_too) {
	set_up_film();
	assert_true(poop_desk_open_floating(desk, DIALOG, 0, 40, 20));
	assert_false(poop_desk_is_visible(desk, DIALOG));
	expect_focus(FILM);
	uncover(FILM);
	expect_focus(FILM);
	assert_true(poop_desk_switch_focus(desk));
	expect_focus(DIALOG);
	poop_desk_destroy(desk);
}

// The user would not see what happens.
POOP_TEST(fullscreen_others, failure, can_not_be_arranged) {
	set_up_film();
	assert_false(poop_desk_push(desk, POOP_DIRECTION_RIGHT, STEP));
	assert_false(poop_desk_split(desk, POOP_SPLIT_VERTICAL));
	assert_false(poop_desk_toggle_floating(desk));
	expect_focus(FILM);
	uncover(FILM);
	assert_false(poop_desk_floats(desk, FILM));
	expect_place(FILM, 0, 0, 100, 100);
	expect_place(TILE, 100, 0, 100, 100);
	poop_desk_destroy(desk);
}

POOP_TEST(fullscreen_move, normal, to_the_next_monitor) {
	set_up_film();
	assert_true(poop_desk_move(desk, POOP_DIRECTION_RIGHT, STEP));
	assert_true(poop_desk_is_fullscreen(desk, FILM));
	expect_place(FILM, 200, 0, 400, 300);
	expect_focus(FILM);
	assert_true(poop_desk_is_visible(desk, TILE));
	expect_place(TILE, 0, 0, 200, 100);
	poop_desk_destroy(desk);
}

POOP_TEST(fullscreen_move, edge, one_that_floats_goes_there_too) {
	set_up();
	assert_true(poop_desk_open_floating(desk, DIALOG, 0, 40, 20));
	cover(DIALOG);
	assert_true(poop_desk_move(desk, POOP_DIRECTION_RIGHT, STEP));
	expect_place(DIALOG, 200, 0, 400, 300);
	expect_focus(DIALOG);
	uncover(DIALOG);
	expect_place(DIALOG, 380, 140, 40, 20); // in the middle, as before
	poop_desk_destroy(desk);
}

POOP_TEST(fullscreen_move, edge, replaces_the_one_that_is_there) {
	set_up_film();
	assert_true(poop_desk_focus_monitor(desk, RIGHT_MONITOR));
	assert_true(poop_desk_open(desk, OTHER_TILE));
	cover(OTHER_TILE);
	assert_true(poop_desk_move(desk, POOP_DIRECTION_LEFT, STEP));
	assert_true(poop_desk_is_fullscreen(desk, OTHER_TILE));
	assert_false(poop_desk_is_fullscreen(desk, FILM));
	expect_focus(OTHER_TILE);
	assert_false(poop_desk_is_visible(desk, FILM));
	poop_desk_destroy(desk);
}

POOP_TEST(fullscreen_move, edge, a_window_that_comes_ends_it) {
	set_up_film();
	assert_true(poop_desk_focus_monitor(desk, RIGHT_MONITOR));
	assert_true(poop_desk_open(desk, OTHER_TILE));
	assert_true(poop_desk_move(desk, POOP_DIRECTION_LEFT, STEP));
	assert_false(poop_desk_is_fullscreen(desk, FILM));
	assert_true(poop_desk_is_visible(desk, OTHER_TILE));
	expect_focus(OTHER_TILE);
	cover(FILM);
	assert_true(poop_desk_focus_monitor(desk, RIGHT_MONITOR));
	assert_true(poop_desk_open_floating(desk, DIALOG, 0, 400, 20));
	assert_true(poop_desk_move(desk, POOP_DIRECTION_LEFT, STEP));
	assert_false(poop_desk_is_fullscreen(desk, FILM));
	assert_true(poop_desk_is_visible(desk, DIALOG));
	expect_focus(DIALOG);
	poop_desk_destroy(desk);
}

POOP_TEST(fullscreen_move, failure, changes_nothing_if_it_can_not) {
	set_up_film();
	assert_false(poop_desk_move(desk, POOP_DIRECTION_LEFT, STEP));
	assert_false(poop_desk_move(desk, POOP_DIRECTION_DOWN, STEP));
	calls_until_failure = 1;
	bool has_moved = poop_desk_move(desk, POOP_DIRECTION_RIGHT, STEP);
	calls_until_failure = 0;
	assert_false(has_moved);
	assert_true(poop_desk_is_fullscreen(desk, FILM));
	expect_place(FILM, 0, 0, 200, 100);
	expect_focus(FILM);
	poop_desk_destroy(desk);
}

POOP_TEST(fullscreen_monitors, normal, covers_all_of_a_changed_one) {
	set_up_film();
	const struct poop_rect larger = {0, 0, 640, 480};
	assert_true(poop_desk_set_monitor(desk, LEFT_MONITOR, larger));
	expect_place(FILM, 0, 0, 640, 480);
	poop_desk_destroy(desk);
}

// It would cover what the user does there.
POOP_TEST(fullscreen_monitors, edge, ends_when_its_own_goes) {
	set_up_film();
	assert_true(poop_desk_focus_monitor(desk, RIGHT_MONITOR));
	assert_true(poop_desk_open(desk, OTHER_TILE));
	poop_desk_remove_monitor(desk, LEFT_MONITOR);
	assert_false(poop_desk_is_fullscreen(desk, FILM));
	assert_true(poop_desk_is_visible(desk, FILM));
	assert_true(poop_desk_is_visible(desk, OTHER_TILE));
	expect_focus(OTHER_TILE);
	poop_desk_destroy(desk);
}

POOP_TEST(fullscreen_monitors, edge, covers_windows_of_an_unplugged_one) {
	set_up_film();
	assert_true(poop_desk_open_floating(desk, DIALOG, FILM, 40, 20));
	assert_true(poop_desk_focus_monitor(desk, RIGHT_MONITOR));
	assert_true(poop_desk_open(desk, OTHER_TILE));
	poop_desk_remove_monitor(desk, RIGHT_MONITOR);
	assert_true(poop_desk_is_fullscreen(desk, FILM));
	assert_false(poop_desk_is_visible(desk, OTHER_TILE));
	expect_focus(DIALOG);
	assert_true(poop_desk_close(desk, DIALOG));
	expect_focus(FILM);
	uncover(FILM);
	expect_focus(FILM);
	poop_desk_destroy(desk);
}

// Some monitors are gone while they sleep.
POOP_TEST(fullscreen_monitors, edge, waits_for_the_next_one) {
	set_up();
	poop_desk_remove_monitor(desk, RIGHT_MONITOR);
	cover(FILM);
	poop_desk_remove_monitor(desk, LEFT_MONITOR);
	assert_false(poop_desk_is_visible(desk, FILM));
	assert_true(poop_desk_set_monitor(desk, RIGHT_MONITOR, right_place));
	assert_true(poop_desk_is_fullscreen(desk, FILM));
	expect_place(FILM, 200, 0, 400, 300);
	expect_focus(FILM);
	poop_desk_destroy(desk);
}

POOP_TEST(fullscreen_monitors, failure, a_shortage_changes_nothing) {
	set_up_film();
	assert_true(poop_desk_focus_monitor(desk, RIGHT_MONITOR));
	assert_true(poop_desk_open(desk, OTHER_TILE));
	calls_until_failure = 1;
	poop_desk_remove_monitor(desk, LEFT_MONITOR);
	calls_until_failure = 0;
	assert_false(poop_desk_is_visible(desk, FILM)); // it waits
	assert_true(poop_desk_is_fullscreen(desk, FILM));
	expect_focus(OTHER_TILE);
	assert_true(poop_desk_set_monitor(desk, LEFT_MONITOR, left_place));
	assert_true(poop_desk_is_fullscreen(desk, FILM));
	expect_place(FILM, 0, 0, 200, 100);
	poop_desk_destroy(desk);
}

POOP_TEST(fullscreen_takes_focus, normal, from_a_window_that_it_would_cover) {
	set_up();
	assert_true(poop_desk_takes_focus(desk, FILM));
	assert_false(poop_desk_takes_focus(desk, TILE)); // it has the focus
	assert_true(poop_desk_focus(desk, FILM));
	assert_false(poop_desk_takes_focus(desk, FILM));
	assert_true(poop_desk_takes_focus(desk, TILE));
	cover(FILM);
	assert_true(poop_desk_takes_focus(desk, TILE));
	poop_desk_destroy(desk);
}

POOP_TEST(fullscreen_takes_focus, edge, not_from_its_own_dialogs) {
	set_up();
	assert_true(poop_desk_open_floating(desk, DIALOG, FILM, 40, 20));
	assert_true(poop_desk_open_floating(desk, SECOND, DIALOG, 20, 10));
	assert_int_equal(poop_desk_focused(desk), SECOND);
	assert_false(poop_desk_takes_focus(desk, FILM));
	assert_false(poop_desk_takes_focus(desk, DIALOG));
	assert_true(poop_desk_takes_focus(desk, TILE));
	assert_true(poop_desk_focus(desk, FILM));
	assert_true(poop_desk_takes_focus(desk, DIALOG)); // but from its owner
	poop_desk_destroy(desk);
}

POOP_TEST(fullscreen_takes_focus, edge, not_from_another_monitor) {
	set_up();
	assert_true(poop_desk_takes_focus(desk, FILM));
	assert_true(poop_desk_focus_monitor(desk, RIGHT_MONITOR));
	assert_false(poop_desk_takes_focus(desk, FILM));
	assert_true(poop_desk_open(desk, OTHER_TILE));
	assert_false(poop_desk_takes_focus(desk, FILM));
	poop_desk_destroy(desk);
}

POOP_TEST(fullscreen_takes_focus, failure, not_if_it_is_not_there) {
	set_up();
	assert_true(poop_desk_takes_focus(desk, FILM));
	assert_false(poop_desk_takes_focus(desk, OTHER_TILE));
	assert_false(poop_desk_takes_focus(desk, 0));
	assert_true(poop_desk_close(desk, FILM));
	assert_false(poop_desk_takes_focus(desk, FILM));
	poop_desk_destroy(desk);
}

POOP_TEST(fullscreen_covering, normal, the_one_that_covers_it) {
	set_up();
	assert_int_equal(poop_desk_covering(desk, LEFT_MONITOR), 0);
	cover(FILM);
	assert_int_equal(poop_desk_covering(desk, LEFT_MONITOR), FILM);
	assert_int_equal(poop_desk_covering(desk, RIGHT_MONITOR), 0);
	uncover(FILM);
	assert_int_equal(poop_desk_covering(desk, LEFT_MONITOR), 0);
	poop_desk_destroy(desk);
}

POOP_TEST(fullscreen_covering, edge, only_on_the_workspace_that_is_shown) {
	set_up_film();
	assert_true(poop_desk_show_workspace(desk, 2));
	assert_int_equal(poop_desk_covering(desk, LEFT_MONITOR), 0);
	assert_true(poop_desk_show_workspace(desk, 1));
	assert_int_equal(poop_desk_covering(desk, LEFT_MONITOR), FILM);
	poop_desk_destroy(desk);
}

POOP_TEST(fullscreen_covering, failure, none_without_the_monitor) {
	set_up_film();
	assert_int_equal(poop_desk_covering(desk, 3), 0);
	// Zero is no monitor, even while windows wait for one.
	assert_int_equal(poop_desk_covering(desk, 0), 0);
	poop_desk_remove_monitor(desk, RIGHT_MONITOR);
	poop_desk_remove_monitor(desk, LEFT_MONITOR);
	assert_int_equal(poop_desk_covering(desk, LEFT_MONITOR), 0);
	assert_int_equal(poop_desk_covering(desk, 0), 0);
	poop_desk_destroy(desk);
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(fullscreen, normal, covers_its_monitor),
		POOP_CASE(fullscreen, normal, goes_back_to_its_place),
		POOP_CASE(fullscreen, edge, one_that_floats_keeps_its_size),
		POOP_CASE(fullscreen, edge, there_is_one_on_each_monitor),
		POOP_CASE(fullscreen, failure, only_works_for_windows_that_are_there),
		POOP_CASE(fullscreen_dialogs, normal, stay_above),
		POOP_CASE(fullscreen_dialogs, edge, keep_the_focus),
		POOP_CASE(fullscreen_dialogs, edge, can_be_arranged),
		POOP_CASE(
			fullscreen_dialogs, edge, keep_it_when_their_owner_takes_over),
		POOP_CASE(fullscreen_dialogs, edge, those_of_others_are_covered),
		POOP_CASE(fullscreen_dialogs, failure, can_not_belong_in_circles),
		POOP_CASE(fullscreen_focus, normal, a_covered_window_ends_it),
		POOP_CASE(fullscreen_focus, normal, directions_lead_to_other_monitors),
		POOP_CASE(fullscreen_focus, edge, stays_on_another_monitor),
		POOP_CASE(fullscreen_focus, edge, switches_to_its_dialog_and_back),
		POOP_CASE(fullscreen_focus, edge, also_if_it_floats_itself),
		POOP_CASE(fullscreen_focus, edge, directions_skip_covered_windows),
		POOP_CASE(fullscreen_focus, edge, goes_back_when_the_window_closes),
		POOP_CASE(fullscreen_focus, failure, never_goes_to_what_is_not_there),
		POOP_CASE(fullscreen_others, normal, open_behind_it),
		POOP_CASE(fullscreen_others, edge, each_one_shares_the_same_place),
		POOP_CASE(fullscreen_others, edge, a_floating_one_opens_behind_it_too),
		POOP_CASE(fullscreen_others, failure, can_not_be_arranged),
		POOP_CASE(fullscreen_move, normal, to_the_next_monitor),
		POOP_CASE(fullscreen_move, edge, one_that_floats_goes_there_too),
		POOP_CASE(fullscreen_move, edge, replaces_the_one_that_is_there),
		POOP_CASE(fullscreen_move, edge, a_window_that_comes_ends_it),
		POOP_CASE(fullscreen_move, failure, changes_nothing_if_it_can_not),
		POOP_CASE(fullscreen_monitors, normal, covers_all_of_a_changed_one),
		POOP_CASE(fullscreen_monitors, edge, ends_when_its_own_goes),
		POOP_CASE(
			fullscreen_monitors, edge, covers_windows_of_an_unplugged_one),
		POOP_CASE(fullscreen_monitors, edge, waits_for_the_next_one),
		POOP_CASE(fullscreen_monitors, failure, a_shortage_changes_nothing),
		POOP_CASE(
			fullscreen_takes_focus, normal, from_a_window_that_it_would_cover),
		POOP_CASE(fullscreen_takes_focus, edge, not_from_its_own_dialogs),
		POOP_CASE(fullscreen_takes_focus, edge, not_from_another_monitor),
		POOP_CASE(fullscreen_takes_focus, failure, not_if_it_is_not_there),
		POOP_CASE(fullscreen_covering, normal, the_one_that_covers_it),
		POOP_CASE(
			fullscreen_covering, edge, only_on_the_workspace_that_is_shown),
		POOP_CASE(fullscreen_covering, failure, none_without_the_monitor),
	};
	return POOP_RUN(cases);
}

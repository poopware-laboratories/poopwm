// Windows that cover another monitor than their own, and come back.
#include "poop_test.h"

#include "poopwm/core/desk.h"
#include "poopwm/core/layout.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
	LEFT_MONITOR = 1,
	RIGHT_MONITOR = 2,
	FAR_MONITOR = 3, // only in some tests
	FILM = 10, // the left half of the left monitor
	TILE = 11, // the right half
	MAIL = 12, // all of the right monitor
	NEW_TILE = 13,
	DIALOG = 20,
	SECOND = 21,
	MOST_CALLS = 20, // of calloc, for anything here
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

// The film has the focus.
static void set_up(void) {
	desk = poop_desk_create();
	assert_non_null(desk);
	assert_true(poop_desk_set_monitor(desk, LEFT_MONITOR, left_place));
	assert_true(poop_desk_set_monitor(desk, RIGHT_MONITOR, right_place));
	assert_true(poop_desk_focus_monitor(desk, RIGHT_MONITOR));
	assert_true(poop_desk_open(desk, MAIL));
	assert_true(poop_desk_focus_monitor(desk, LEFT_MONITOR));
	assert_true(poop_desk_open(desk, FILM));
	assert_true(poop_desk_open(desk, TILE));
	assert_true(poop_desk_focus(desk, FILM));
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

static void visit(poop_window window) {
	assert_true(poop_desk_cover_monitor(desk, window, RIGHT_MONITOR));
	assert_true(poop_desk_is_fullscreen(desk, window));
	assert_true(poop_desk_is_visible(desk, window));
	assert_int_equal(poop_desk_covering(desk, RIGHT_MONITOR), window);
	expect_place(window, 200, 0, 400, 300);
}

static void go_back(poop_window window) {
	assert_true(poop_desk_set_fullscreen(desk, window, false));
	assert_false(poop_desk_is_fullscreen(desk, window));
}

// As set_up() has left them.
static void expect_all_at_home(void) {
	expect_place(FILM, 0, 0, 100, 100);
	expect_place(TILE, 100, 0, 100, 100);
	expect_place(MAIL, 200, 0, 400, 300);
	assert_false(poop_desk_floats(desk, FILM));
	assert_int_equal(poop_desk_covering(desk, LEFT_MONITOR), 0);
	assert_true(poop_desk_is_visible(desk, FILM));
	assert_true(poop_desk_is_visible(desk, TILE));
}

POOP_TEST(guest, normal, covers_the_monitor_and_comes_back) {
	set_up();
	visit(FILM);
	expect_focus(FILM);
	assert_false(poop_desk_is_visible(desk, MAIL));
	assert_int_equal(poop_desk_covering(desk, LEFT_MONITOR), 0);
	assert_true(poop_desk_is_visible(desk, TILE));
	expect_place(TILE, 0, 0, 200, 100); // nobody else is there now
	go_back(FILM);
	expect_all_at_home();
	assert_int_equal(poop_desk_covering(desk, RIGHT_MONITOR), 0);
	expect_focus(FILM);
	poop_desk_destroy(desk);
}

POOP_TEST(guest, normal, brings_its_dialogs) {
	set_up();
	assert_true(poop_desk_open_floating(desk, DIALOG, FILM, 40, 20));
	expect_place(DIALOG, 30, 40, 40, 20);
	visit(FILM);
	assert_true(poop_desk_is_visible(desk, DIALOG));
	expect_place(DIALOG, 280, 140, 40, 20); // at the same spot there
	expect_focus(DIALOG);
	go_back(FILM);
	expect_all_at_home();
	expect_place(DIALOG, 30, 40, 40, 20);
	expect_focus(DIALOG);
	poop_desk_destroy(desk);
}

POOP_TEST(guest, edge, one_that_floats_gets_its_size_back) {
	set_up();
	assert_true(poop_desk_open_floating(desk, DIALOG, 0, 40, 20));
	assert_true(poop_desk_open_floating(desk, SECOND, DIALOG, 20, 10));
	visit(DIALOG);
	expect_place(SECOND, 390, 145, 20, 10);
	expect_place(FILM, 0, 0, 100, 100);
	// Its own size has nothing to do with this monitor.
	static const struct poop_rect small = {200, 0, 100, 100};
	assert_true(poop_desk_set_monitor(desk, RIGHT_MONITOR, small));
	assert_true(poop_desk_set_monitor(desk, RIGHT_MONITOR, right_place));
	go_back(DIALOG);
	expect_place(DIALOG, 80, 40, 40, 20);
	expect_place(SECOND, 90, 45, 20, 10);
	assert_true(poop_desk_floats(desk, DIALOG));
	expect_all_at_home();
	poop_desk_destroy(desk);
}

// The window beside it knows where it was.
POOP_TEST(guest, edge, finds_its_place_among_others) {
	set_up();
	visit(FILM);
	assert_true(poop_desk_focus(desk, TILE));
	assert_true(poop_desk_open(desk, NEW_TILE));
	expect_place(TILE, 0, 0, 100, 100);
	go_back(FILM);
	expect_place(FILM, 0, 0, 50, 100);
	expect_place(TILE, 50, 0, 50, 100);
	expect_place(NEW_TILE, 100, 0, 100, 100);
	expect_focus(NEW_TILE);
	poop_desk_destroy(desk);
}

POOP_TEST(guest, edge, opens_like_a_new_one_without_neighbors) {
	set_up();
	visit(FILM);
	assert_true(poop_desk_focus(desk, TILE));
	assert_true(poop_desk_open(desk, NEW_TILE));
	assert_true(poop_desk_close(desk, TILE));
	go_back(FILM);
	expect_place(NEW_TILE, 0, 0, 100, 100);
	expect_place(FILM, 100, 0, 100, 100);
	poop_desk_destroy(desk);
}

POOP_TEST(guest, edge, makes_way_for_the_next_one) {
	set_up();
	visit(FILM);
	assert_true(poop_desk_set_fullscreen(desk, MAIL, true));
	assert_false(poop_desk_is_fullscreen(desk, FILM));
	assert_true(poop_desk_is_fullscreen(desk, MAIL));
	expect_all_at_home();
	expect_focus(MAIL);
	visit(FILM);
	assert_false(poop_desk_is_fullscreen(desk, MAIL));
	visit(TILE);
	expect_place(FILM, 0, 0, 200, 100);
	go_back(TILE);
	expect_all_at_home();
	poop_desk_destroy(desk);
}

// It would go home with its owner, but has to be where the user sees it.
POOP_TEST(guest, edge, its_dialog_can_take_over) {
	for (int named = 0; named < 2; named++) {
		set_up();
		visit(FILM);
		assert_true(poop_desk_open_floating(desk, DIALOG, FILM, 40, 20));
		if (named == 1)
			visit(DIALOG);
		else
			assert_true(poop_desk_set_fullscreen(desk, DIALOG, true));
		assert_int_equal(poop_desk_covering(desk, RIGHT_MONITOR), DIALOG);
		expect_place(DIALOG, 200, 0, 400, 300);
		expect_all_at_home();
		expect_focus(DIALOG);
		go_back(DIALOG);
		expect_place(DIALOG, 80, 40, 40, 20); // in the middle, as before
		expect_all_at_home();
		expect_focus(DIALOG);
		poop_desk_destroy(desk);
	}
}

// The dialog comes along, so it can't cover the old monitor any more.
POOP_TEST(guest, edge, can_leave_with_a_fullscreen_dialog) {
	set_up();
	assert_true(poop_desk_open_floating(desk, DIALOG, FILM, 40, 20));
	assert_true(poop_desk_set_fullscreen(desk, DIALOG, true));
	visit(FILM);
	assert_int_equal(poop_desk_covering(desk, LEFT_MONITOR), 0);
	assert_false(poop_desk_is_fullscreen(desk, DIALOG));
	assert_true(poop_desk_is_visible(desk, DIALOG));
	assert_true(poop_desk_is_visible(desk, TILE));
	expect_focus(DIALOG);
	go_back(FILM);
	expect_all_at_home();
	poop_desk_destroy(desk);
}

// It belongs to its window, not to a place.
POOP_TEST(guest, edge, a_dialog_goes_back_to_its_window) {
	set_up();
	assert_true(poop_desk_open_floating(desk, DIALOG, FILM, 40, 20));
	visit(DIALOG);
	assert_true(poop_desk_focus(desk, FILM));
	assert_true(poop_desk_send_to_workspace(desk, 2));
	go_back(DIALOG);
	assert_false(poop_desk_is_visible(desk, DIALOG));
	assert_true(poop_desk_show_workspace(desk, 2));
	assert_true(poop_desk_is_visible(desk, FILM));
	assert_true(poop_desk_is_visible(desk, DIALOG));
	expect_place(DIALOG, 30, 40, 40, 20);
	poop_desk_destroy(desk);
}

// Each covers a monitor. The window goes on to a third one.
POOP_TEST(guest, edge, collects_its_dialog_on_the_way) {
	static const struct poop_rect far_place = {600, 0, 100, 100};
	set_up();
	assert_true(poop_desk_set_monitor(desk, FAR_MONITOR, far_place));
	visit(FILM);
	assert_true(poop_desk_open_floating(desk, DIALOG, FILM, 40, 20));
	assert_true(poop_desk_cover_monitor(desk, DIALOG, LEFT_MONITOR));
	assert_int_equal(poop_desk_covering(desk, LEFT_MONITOR), DIALOG);
	assert_int_equal(poop_desk_covering(desk, RIGHT_MONITOR), FILM);
	assert_true(poop_desk_cover_monitor(desk, FILM, FAR_MONITOR));
	assert_int_equal(poop_desk_covering(desk, FAR_MONITOR), FILM);
	assert_int_equal(poop_desk_covering(desk, LEFT_MONITOR), 0);
	assert_int_equal(poop_desk_covering(desk, RIGHT_MONITOR), 0);
	expect_place(DIALOG, 630, 40, 40, 20);
	expect_focus(DIALOG);
	go_back(FILM);
	expect_all_at_home();
	expect_place(DIALOG, 80, 40, 40, 20);
	expect_focus(DIALOG);
	poop_desk_destroy(desk);
}

// Such as after a click on a link for it.
POOP_TEST(guest, edge, goes_when_a_window_behind_it_gets_the_focus) {
	set_up();
	visit(FILM);
	assert_true(poop_desk_focus(desk, MAIL));
	assert_false(poop_desk_is_fullscreen(desk, FILM));
	expect_all_at_home();
	expect_focus(MAIL);
	poop_desk_destroy(desk);
}

POOP_TEST(guest, edge, its_own_monitor_is_nothing_special) {
	set_up();
	assert_true(poop_desk_cover_monitor(desk, FILM, LEFT_MONITOR));
	expect_place(FILM, 0, 0, 200, 100);
	expect_place(TILE, 100, 0, 100, 100);
	go_back(FILM);
	expect_all_at_home();
	visit(FILM);
	assert_true(poop_desk_cover_monitor(desk, FILM, LEFT_MONITOR));
	expect_place(FILM, 0, 0, 200, 100);
	expect_place(TILE, 100, 0, 100, 100);
	assert_int_equal(poop_desk_covering(desk, RIGHT_MONITOR), 0);
	expect_focus(FILM);
	go_back(FILM);
	expect_all_at_home();
	poop_desk_destroy(desk);
}

// Even if that shows another workspace by now.
POOP_TEST(guest, edge, covers_its_own_monitor_from_its_workspace) {
	set_up();
	visit(FILM);
	assert_true(poop_desk_focus_monitor(desk, LEFT_MONITOR));
	assert_true(poop_desk_show_workspace(desk, 3));
	assert_true(poop_desk_open(desk, NEW_TILE));
	assert_true(poop_desk_focus(desk, FILM));
	assert_true(poop_desk_cover_monitor(desk, FILM, LEFT_MONITOR));
	assert_int_equal(poop_desk_covering(desk, LEFT_MONITOR), FILM);
	expect_place(FILM, 0, 0, 200, 100);
	expect_focus(FILM);
	assert_false(poop_desk_is_visible(desk, NEW_TILE));
	go_back(FILM);
	expect_all_at_home();
	assert_true(poop_desk_show_workspace(desk, 3));
	expect_place(NEW_TILE, 0, 0, 200, 100);
	poop_desk_remove_monitor(desk, LEFT_MONITOR);
	assert_true(poop_desk_find(desk, FILM, &(struct poop_rect){0, 0, 0, 0}));
	poop_desk_destroy(desk);
}

// The user would look for it. But nothing disturbs one who is elsewhere.
POOP_TEST(guest, edge, shows_its_workspace_if_it_has_the_focus) {
	set_up();
	visit(FILM);
	assert_true(poop_desk_focus_monitor(desk, LEFT_MONITOR));
	assert_true(poop_desk_show_workspace(desk, 2));
	assert_true(poop_desk_focus(desk, FILM));
	go_back(FILM);
	expect_all_at_home();
	expect_focus(FILM);

	visit(FILM);
	assert_true(poop_desk_focus_monitor(desk, LEFT_MONITOR));
	assert_true(poop_desk_show_workspace(desk, 2));
	go_back(FILM);
	expect_place(FILM, 0, 0, 100, 100);
	assert_false(poop_desk_is_visible(desk, FILM));
	expect_focus(0);
	poop_desk_destroy(desk);
}

// Whoever moves it means it.
POOP_TEST(guest, edge, stays_where_the_user_takes_it) {
	set_up();
	visit(FILM);
	assert_true(poop_desk_send_to_workspace(desk, 2));
	assert_true(poop_desk_show_workspace(desk, 2));
	expect_focus(FILM);
	assert_true(poop_desk_is_fullscreen(desk, FILM));
	go_back(FILM);
	expect_place(FILM, 200, 0, 400, 300);
	assert_false(poop_desk_floats(desk, FILM));
	expect_place(TILE, 0, 0, 200, 100);
	poop_desk_destroy(desk);

	set_up();
	visit(FILM);
	assert_true(poop_desk_focus(desk, FILM));
	assert_true(poop_desk_move(desk, POOP_DIRECTION_LEFT, 0));
	assert_int_equal(poop_desk_covering(desk, LEFT_MONITOR), FILM);
	go_back(FILM);
	expect_place(TILE, 0, 0, 100, 100);
	expect_place(FILM, 100, 0, 100, 100); // it came from the right
	expect_place(MAIL, 200, 0, 400, 300);
	poop_desk_destroy(desk);
}

POOP_TEST(guest, failure, needs_a_window_and_a_monitor) {
	set_up();
	assert_false(poop_desk_cover_monitor(desk, FILM, 0));
	assert_false(poop_desk_cover_monitor(desk, FILM, 7));
	assert_false(poop_desk_cover_monitor(desk, NEW_TILE, RIGHT_MONITOR));
	assert_false(poop_desk_cover_monitor(desk, 0, RIGHT_MONITOR));
	expect_all_at_home();
	assert_int_equal(poop_desk_covering(desk, RIGHT_MONITOR), 0);
	visit(FILM);
	assert_false(poop_desk_cover_monitor(desk, FILM, 7));
	assert_true(poop_desk_is_fullscreen(desk, FILM));
	assert_true(poop_desk_close(desk, FILM));
	assert_int_equal(poop_desk_covering(desk, RIGHT_MONITOR), 0);
	expect_focus(MAIL);
	poop_desk_destroy(desk);
}

POOP_TEST(guest, failure, goes_home_if_the_monitor_is_unplugged) {
	set_up();
	visit(FILM);
	poop_desk_remove_monitor(desk, RIGHT_MONITOR);
	assert_false(poop_desk_is_fullscreen(desk, FILM));
	assert_true(poop_desk_is_visible(desk, FILM));
	assert_true(poop_desk_is_visible(desk, MAIL));
	assert_false(poop_desk_floats(desk, FILM));
	expect_focus(FILM);
	poop_desk_destroy(desk);
}

// The dialog goes to its window first, on a hidden workspace there. Both have
// to get away from the monitor.
POOP_TEST(guest, failure, a_dialog_leaves_an_unplugged_monitor) {
	set_up();
	assert_true(poop_desk_open_floating(desk, DIALOG, FILM, 40, 20));
	visit(DIALOG);
	assert_true(poop_desk_focus_monitor(desk, RIGHT_MONITOR));
	assert_true(poop_desk_show_workspace(desk, 2));
	assert_true(poop_desk_focus(desk, FILM));
	assert_true(poop_desk_move(desk, POOP_DIRECTION_RIGHT, 0)); // past TILE
	assert_true(poop_desk_move(desk, POOP_DIRECTION_RIGHT, 0));
	assert_true(poop_desk_show_workspace(desk, 1));
	expect_focus(DIALOG);
	poop_desk_remove_monitor(desk, RIGHT_MONITOR);
	assert_true(poop_desk_is_visible(desk, FILM));
	assert_true(poop_desk_is_visible(desk, DIALOG));
	assert_false(poop_desk_is_fullscreen(desk, DIALOG));
	expect_place(FILM, 0, 0, 200, 100);
	expect_focus(DIALOG);
	poop_desk_destroy(desk);
}

POOP_TEST(guest, failure, stays_if_its_own_monitor_is_unplugged) {
	set_up();
	assert_true(poop_desk_open_floating(desk, DIALOG, 0, 40, 20));
	visit(FILM);
	poop_desk_remove_monitor(desk, LEFT_MONITOR);
	assert_true(poop_desk_is_fullscreen(desk, FILM));
	expect_place(FILM, 200, 0, 400, 300);
	go_back(FILM);
	assert_true(poop_desk_is_visible(desk, FILM));
	assert_false(poop_desk_floats(desk, FILM));
	assert_true(poop_desk_is_visible(desk, MAIL));
	poop_desk_destroy(desk);

	set_up();
	assert_true(poop_desk_open_floating(desk, DIALOG, 0, 40, 20));
	visit(DIALOG);
	poop_desk_remove_monitor(desk, LEFT_MONITOR);
	go_back(DIALOG);
	assert_true(poop_desk_floats(desk, DIALOG));
	expect_place(DIALOG, 200, 40, 40, 20); // the closest it can be
	poop_desk_destroy(desk);
}

POOP_TEST(guest, failure, a_shortage_loses_no_window) {
	bool has_worked = false;
	for (int calls = 1; calls < MOST_CALLS && !has_worked; calls++) {
		set_up();
		calls_until_failure = calls;
		has_worked = poop_desk_cover_monitor(desk, FILM, RIGHT_MONITOR);
		calls_until_failure = 0;
		if (!has_worked)
			expect_all_at_home();
		expect_focus(FILM);
		poop_desk_destroy(desk);
	}
	assert_true(has_worked);
	for (int calls = 1; calls < MOST_CALLS; calls++) {
		set_up();
		visit(FILM);
		calls_until_failure = calls;
		assert_true(poop_desk_set_fullscreen(desk, FILM, false));
		calls_until_failure = 0;
		assert_false(poop_desk_is_fullscreen(desk, FILM));
		assert_true(poop_desk_is_visible(desk, FILM));
		assert_true(poop_desk_is_visible(desk, TILE));
		assert_true(poop_desk_is_visible(desk, MAIL));
		expect_focus(FILM);
		poop_desk_destroy(desk);
	}
}

POOP_TEST(guest_takes_focus, normal, from_what_it_would_cover) {
	set_up();
	assert_true(poop_desk_focus(desk, MAIL));
	assert_true(poop_desk_takes_focus_on(desk, FILM, RIGHT_MONITOR));
	assert_false(poop_desk_takes_focus_on(desk, FILM, LEFT_MONITOR));
	assert_false(poop_desk_takes_focus_on(desk, MAIL, RIGHT_MONITOR));
	poop_desk_destroy(desk);
}

POOP_TEST(guest_takes_focus, edge, not_while_the_user_is_elsewhere) {
	set_up();
	assert_true(poop_desk_focus(desk, TILE));
	assert_false(poop_desk_takes_focus_on(desk, FILM, RIGHT_MONITOR));
	assert_true(poop_desk_takes_focus_on(desk, FILM, LEFT_MONITOR));
	assert_false(poop_desk_takes_focus_on(desk, TILE, RIGHT_MONITOR));
	poop_desk_destroy(desk);
}

POOP_TEST(guest_takes_focus, edge, not_from_an_empty_monitor) {
	set_up();
	assert_true(poop_desk_focus(desk, MAIL));
	assert_true(poop_desk_takes_focus_on(desk, FILM, RIGHT_MONITOR));
	assert_true(poop_desk_close(desk, MAIL));
	expect_focus(0);
	assert_false(poop_desk_takes_focus_on(desk, FILM, RIGHT_MONITOR));
	poop_desk_destroy(desk);
}

POOP_TEST(guest_takes_focus, failure, not_without_a_window_or_a_monitor) {
	set_up();
	assert_true(poop_desk_focus(desk, MAIL));
	assert_true(poop_desk_takes_focus_on(desk, FILM, RIGHT_MONITOR));
	assert_false(poop_desk_takes_focus_on(desk, NEW_TILE, RIGHT_MONITOR));
	assert_false(poop_desk_takes_focus_on(desk, FILM, 7));
	assert_false(poop_desk_takes_focus_on(desk, FILM, 0));
	poop_desk_destroy(desk);
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(guest, normal, covers_the_monitor_and_comes_back),
		POOP_CASE(guest, normal, brings_its_dialogs),
		POOP_CASE(guest, edge, one_that_floats_gets_its_size_back),
		POOP_CASE(guest, edge, finds_its_place_among_others),
		POOP_CASE(guest, edge, opens_like_a_new_one_without_neighbors),
		POOP_CASE(guest, edge, makes_way_for_the_next_one),
		POOP_CASE(guest, edge, its_dialog_can_take_over),
		POOP_CASE(guest, edge, can_leave_with_a_fullscreen_dialog),
		POOP_CASE(guest, edge, a_dialog_goes_back_to_its_window),
		POOP_CASE(guest, edge, collects_its_dialog_on_the_way),
		POOP_CASE(guest, edge, goes_when_a_window_behind_it_gets_the_focus),
		POOP_CASE(guest, edge, its_own_monitor_is_nothing_special),
		POOP_CASE(guest, edge, covers_its_own_monitor_from_its_workspace),
		POOP_CASE(guest, edge, shows_its_workspace_if_it_has_the_focus),
		POOP_CASE(guest, edge, stays_where_the_user_takes_it),
		POOP_CASE(guest, failure, needs_a_window_and_a_monitor),
		POOP_CASE(guest, failure, goes_home_if_the_monitor_is_unplugged),
		POOP_CASE(guest, failure, a_dialog_leaves_an_unplugged_monitor),
		POOP_CASE(guest, failure, stays_if_its_own_monitor_is_unplugged),
		POOP_CASE(guest, failure, a_shortage_loses_no_window),
		POOP_CASE(guest_takes_focus, normal, from_what_it_would_cover),
		POOP_CASE(guest_takes_focus, edge, not_while_the_user_is_elsewhere),
		POOP_CASE(guest_takes_focus, edge, not_from_an_empty_monitor),
		POOP_CASE(
			guest_takes_focus, failure, not_without_a_window_or_a_monitor),
	};
	return POOP_RUN(cases);
}

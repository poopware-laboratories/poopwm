// Workspaces, of which each monitor shows one.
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
	MAIL = 10,
	CHAT = 11,
	FILM = 12,
	NOTES = 13,
	DIALOG = 20,
	SECOND = 21,
};

static const struct poop_rect left_place = {0, 0, 200, 100};
static const struct poop_rect right_place = {200, 0, 400, 300};
static const struct poop_limits no_limits = {0, 0, 0, 0};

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

static void open_window(poop_window window) {
	assert_true(poop_desk_open(desk, window));
	assert_int_equal(poop_desk_focused(desk), window);
}

static void focus_monitor(poop_monitor monitor) {
	assert_true(poop_desk_focus_monitor(desk, monitor));
}

static void show(int number) {
	assert_true(poop_desk_show_workspace(desk, number));
}

static void send(int number) {
	assert_true(poop_desk_send_to_workspace(desk, number));
}

// One window on the first workspace of the left monitor, which has the focus.
static void set_up(void) {
	desk = poop_desk_create();
	assert_non_null(desk);
	assert_true(poop_desk_set_monitor(desk, LEFT_MONITOR, left_place));
	assert_true(poop_desk_set_monitor(desk, RIGHT_MONITOR, right_place));
	focus_monitor(LEFT_MONITOR);
	open_window(MAIL);
}

// Another one on the second workspace, which is the one that can be seen.
static void set_up_two(void) {
	set_up();
	show(2);
	open_window(CHAT);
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

static void expect_shown(poop_window window) {
	assert_true(poop_desk_is_visible(desk, window));
}

static void expect_hidden(poop_window window) {
	assert_false(poop_desk_is_visible(desk, window));
}

POOP_TEST(workspace_show, normal, each_has_windows_of_its_own) {
	set_up();
	show(2);
	expect_hidden(MAIL);
	expect_focus(0);
	open_window(CHAT);
	expect_shown(CHAT);
	expect_place(CHAT, 0, 0, 200, 100);
	show(1);
	expect_shown(MAIL);
	expect_hidden(CHAT);
	expect_focus(MAIL);
	expect_place(MAIL, 0, 0, 200, 100);
	poop_desk_destroy(desk);
}

POOP_TEST(workspace_show, normal, each_monitor_has_its_own) {
	set_up();
	focus_monitor(RIGHT_MONITOR);
	open_window(CHAT);
	show(2);
	expect_hidden(CHAT);
	expect_shown(MAIL);
	open_window(FILM);
	focus_monitor(LEFT_MONITOR);
	show(2);
	expect_hidden(MAIL);
	expect_shown(FILM);
	expect_focus(0);
	poop_desk_destroy(desk);
}

POOP_TEST(workspace_show, edge, the_focus_returns_to_the_last_window) {
	set_up();
	open_window(NOTES);
	assert_true(poop_desk_open_floating(desk, DIALOG, 0, 40, 20));
	assert_true(poop_desk_focus(desk, MAIL));
	show(2);
	show(1);
	expect_focus(MAIL);
	assert_true(poop_desk_focus(desk, DIALOG));
	show(2);
	show(1);
	expect_focus(DIALOG);
	poop_desk_destroy(desk);
}

POOP_TEST(workspace_show, edge, the_same_one_stays) {
	set_up_two();
	show(2);
	expect_shown(CHAT);
	expect_focus(CHAT);
	poop_desk_destroy(desk);
}

POOP_TEST(workspace_show, edge, there_are_nine) {
	set_up();
	assert_true(poop_desk_close(desk, MAIL));
	for (int number = 1; number <= POOP_WORKSPACES; number++) {
		show(number);
		expect_focus(0);
		open_window((poop_window)number);
	}
	for (int number = 1; number <= POOP_WORKSPACES; number++) {
		show(number);
		for (int other = 1; other <= POOP_WORKSPACES; other++)
			assert_int_equal(poop_desk_is_visible(desk, (poop_window)other),
				number == other);
	}
	poop_desk_destroy(desk);
}

POOP_TEST(workspace_show, edge, a_film_covers_only_its_own) {
	set_up();
	assert_true(poop_desk_set_fullscreen(desk, MAIL, true));
	show(2);
	open_window(CHAT);
	expect_shown(CHAT);
	assert_true(poop_desk_is_fullscreen(desk, MAIL));
	show(1);
	expect_shown(MAIL);
	assert_true(poop_desk_is_fullscreen(desk, MAIL));
	poop_desk_destroy(desk);
}

POOP_TEST(workspace_show, edge, a_hidden_window_can_become_fullscreen) {
	set_up_two();
	assert_false(poop_desk_takes_focus(desk, MAIL));
	assert_true(poop_desk_set_fullscreen(desk, MAIL, true));
	expect_hidden(MAIL);
	expect_shown(CHAT);
	expect_focus(CHAT);
	poop_desk_destroy(desk);
}

POOP_TEST(workspace_show, edge, a_dialog_opens_where_its_window_is) {
	set_up_two();
	assert_true(poop_desk_open_floating(desk, DIALOG, MAIL, 40, 20));
	expect_hidden(DIALOG);
	expect_focus(CHAT);
	show(1);
	expect_shown(DIALOG);
	expect_focus(DIALOG);
	poop_desk_destroy(desk);
}

POOP_TEST(workspace_show, edge, directions_lead_to_what_is_shown) {
	set_up();
	focus_monitor(RIGHT_MONITOR);
	open_window(CHAT);
	show(2);
	open_window(FILM);
	focus_monitor(LEFT_MONITOR);
	assert_true(poop_desk_focus_direction(desk, POOP_DIRECTION_RIGHT));
	expect_focus(FILM);
	focus_monitor(LEFT_MONITOR);
	assert_true(poop_desk_move(desk, POOP_DIRECTION_RIGHT, 10));
	expect_focus(MAIL);
	expect_shown(MAIL);
	expect_shown(FILM);
	expect_hidden(CHAT);
	poop_desk_destroy(desk);
}

POOP_TEST(workspace_show, failure, there_are_no_others) {
	set_up_two();
	assert_false(poop_desk_show_workspace(desk, 0));
	assert_false(poop_desk_show_workspace(desk, -1));
	assert_false(poop_desk_show_workspace(desk, POOP_WORKSPACES + 1));
	expect_shown(CHAT);
	expect_focus(CHAT);
	poop_desk_destroy(desk);
}

POOP_TEST(workspace_show, failure, without_memory_the_old_one_stays) {
	set_up_two();
	for (int calls = 1; calls <= 2; calls++) {
		calls_until_failure = calls;
		assert_false(poop_desk_show_workspace(desk, 3));
		calls_until_failure = 0;
		expect_shown(CHAT);
		expect_focus(CHAT);
	}
	show(3);
	expect_hidden(CHAT);
	poop_desk_destroy(desk);
}

POOP_TEST(workspace_send, normal, the_window_goes_and_the_user_stays) {
	set_up();
	open_window(CHAT);
	send(2);
	expect_hidden(CHAT);
	expect_shown(MAIL);
	expect_focus(MAIL);
	expect_place(MAIL, 0, 0, 200, 100);
	show(2);
	expect_shown(CHAT);
	expect_focus(CHAT);
	expect_place(CHAT, 0, 0, 200, 100);
	poop_desk_destroy(desk);
}

POOP_TEST(workspace_send, normal, one_that_floats_keeps_its_place) {
	set_up();
	assert_true(poop_desk_open_floating(desk, DIALOG, 0, 40, 20));
	expect_place(DIALOG, 80, 40, 40, 20);
	send(2);
	expect_hidden(DIALOG);
	expect_focus(MAIL);
	show(2);
	expect_focus(DIALOG);
	assert_true(poop_desk_floats(desk, DIALOG));
	expect_place(DIALOG, 80, 40, 40, 20);
	expect_hidden(MAIL);
	poop_desk_destroy(desk);
}

POOP_TEST(workspace_send, edge, it_opens_beside_the_others_there) {
	set_up_two();
	show(1);
	send(2);
	expect_focus(0);
	show(2);
	expect_place(CHAT, 0, 0, 100, 100);
	expect_place(MAIL, 100, 0, 100, 100);
	expect_focus(MAIL);
	poop_desk_destroy(desk);
}

// Nobody could answer a dialog that stays behind.
POOP_TEST(workspace_send, edge, its_dialogs_go_along) {
	set_up();
	open_window(CHAT);
	assert_true(poop_desk_open_floating(desk, DIALOG, MAIL, 40, 20));
	assert_true(poop_desk_open_floating(desk, SECOND, DIALOG, 20, 10));
	expect_focus(SECOND);
	send(2);
	expect_hidden(MAIL);
	expect_hidden(DIALOG);
	expect_hidden(SECOND);
	expect_focus(CHAT);
	expect_place(CHAT, 0, 0, 200, 100);
	show(2);
	expect_focus(SECOND);
	expect_shown(DIALOG);
	expect_place(MAIL, 0, 0, 200, 100);
	assert_int_equal(poop_desk_next_floating(desk, 0), DIALOG);
	assert_int_equal(poop_desk_next_floating(desk, DIALOG), SECOND);
	poop_desk_destroy(desk);
}

POOP_TEST(workspace_send, edge, a_window_elsewhere_stays_there) {
	set_up();
	assert_true(poop_desk_open_floating(desk, DIALOG, MAIL, 40, 20));
	assert_true(poop_desk_hold(desk, DIALOG, 100, 50));
	poop_desk_drag(desk, RIGHT_MONITOR, 300, 50);
	poop_desk_let_go(desk);
	expect_focus(DIALOG);
	send(2);
	expect_hidden(DIALOG);
	expect_shown(MAIL);
	expect_focus(0);
	poop_desk_destroy(desk);
}

POOP_TEST(workspace_send, edge, a_fullscreen_one_stays_so) {
	set_up();
	open_window(FILM);
	assert_true(poop_desk_set_fullscreen(desk, FILM, true));
	expect_hidden(MAIL);
	send(2);
	expect_shown(MAIL);
	expect_focus(MAIL);
	show(2);
	expect_shown(FILM);
	expect_focus(FILM);
	assert_true(poop_desk_is_fullscreen(desk, FILM));
	poop_desk_destroy(desk);
}

POOP_TEST(workspace_send, edge, it_does_not_interrupt_a_film) {
	set_up();
	show(2);
	open_window(FILM);
	assert_true(poop_desk_set_fullscreen(desk, FILM, true));
	show(1);
	send(2);
	show(2);
	expect_shown(FILM);
	expect_focus(FILM);
	expect_hidden(MAIL);
	assert_true(poop_desk_set_fullscreen(desk, FILM, false));
	expect_shown(MAIL);
	poop_desk_destroy(desk);
}

POOP_TEST(workspace_send, failure, there_must_be_a_window_and_a_place) {
	set_up();
	send(2);
	assert_false(poop_desk_send_to_workspace(desk, 3)); // nothing is left here
	show(2);
	assert_false(poop_desk_send_to_workspace(desk, 2));
	assert_false(poop_desk_send_to_workspace(desk, 0));
	assert_false(poop_desk_send_to_workspace(desk, POOP_WORKSPACES + 1));
	expect_shown(MAIL);
	expect_focus(MAIL);
	expect_place(MAIL, 0, 0, 200, 100);
	poop_desk_destroy(desk);
}

POOP_TEST(workspace_send, failure, without_memory_it_stays) {
	set_up();
	open_window(CHAT);
	int calls = 1;
	for (; calls < 10; calls++) {
		calls_until_failure = calls;
		bool is_gone = poop_desk_send_to_workspace(desk, 2);
		calls_until_failure = 0;
		if (is_gone)
			break;
		expect_shown(CHAT);
		expect_focus(CHAT);
		expect_place(CHAT, 100, 0, 100, 100);
	}
	assert_true(calls > 2 && calls < 10);
	expect_hidden(CHAT);
	poop_desk_destroy(desk);
}

POOP_TEST(workspace_focus, normal, a_hidden_window_brings_its_workspace) {
	set_up_two();
	assert_true(poop_desk_focus(desk, MAIL));
	expect_shown(MAIL);
	expect_focus(MAIL);
	expect_hidden(CHAT);
	poop_desk_destroy(desk);
}

POOP_TEST(workspace_focus, edge, only_on_its_own_monitor) {
	set_up();
	focus_monitor(RIGHT_MONITOR);
	open_window(CHAT);
	show(2);
	open_window(FILM);
	focus_monitor(LEFT_MONITOR);
	assert_true(poop_desk_focus(desk, CHAT));
	expect_shown(CHAT);
	expect_focus(CHAT);
	expect_hidden(FILM);
	expect_shown(MAIL);
	poop_desk_destroy(desk);
}

POOP_TEST(workspace_focus, edge, it_does_not_leave_an_empty_one) {
	set_up_two();
	assert_true(poop_desk_close(desk, CHAT));
	expect_focus(0);
	expect_hidden(MAIL);
	assert_true(poop_desk_close(desk, MAIL));
	expect_focus(0);
	show(1);
	expect_focus(0);
	poop_desk_destroy(desk);
}

POOP_TEST(workspace_focus, failure, what_is_gone_brings_nothing) {
	set_up_two();
	assert_true(poop_desk_close(desk, MAIL));
	assert_false(poop_desk_focus(desk, MAIL));
	expect_shown(CHAT);
	expect_focus(CHAT);
	poop_desk_destroy(desk);
}

POOP_TEST(workspace_monitors, normal, a_new_size_counts_for_all) {
	set_up_two();
	const struct poop_rect larger = {0, 0, 400, 200};
	assert_true(poop_desk_set_monitor(desk, LEFT_MONITOR, larger));
	expect_place(CHAT, 0, 0, 400, 200);
	expect_place(MAIL, 0, 0, 400, 200);
	expect_hidden(MAIL);
	poop_desk_destroy(desk);
}

POOP_TEST(workspace_monitors, normal, windows_of_an_unplugged_one_keep_theirs) {
	set_up();
	focus_monitor(RIGHT_MONITOR);
	open_window(CHAT);
	show(2);
	open_window(FILM);
	focus_monitor(LEFT_MONITOR);
	poop_desk_remove_monitor(desk, RIGHT_MONITOR);
	expect_shown(MAIL);
	expect_shown(CHAT);
	expect_hidden(FILM);
	expect_focus(MAIL);
	show(2);
	expect_focus(FILM);
	expect_place(FILM, 0, 0, 200, 100);
	poop_desk_destroy(desk);
}

// The user goes on with what they were doing.
POOP_TEST(workspace_monitors, edge, the_focus_brings_its_workspace_along) {
	set_up();
	show(3);
	open_window(NOTES);
	show(1);
	focus_monitor(RIGHT_MONITOR);
	show(3);
	open_window(CHAT);
	poop_desk_remove_monitor(desk, RIGHT_MONITOR);
	expect_shown(CHAT);
	expect_shown(NOTES);
	expect_focus(CHAT);
	expect_hidden(MAIL);
	show(1);
	expect_focus(MAIL);
	poop_desk_destroy(desk);
}

POOP_TEST(workspace_monitors, edge, a_film_is_not_interrupted) {
	set_up();
	assert_true(poop_desk_set_fullscreen(desk, MAIL, true));
	focus_monitor(RIGHT_MONITOR);
	show(3);
	open_window(CHAT);
	poop_desk_remove_monitor(desk, RIGHT_MONITOR);
	expect_shown(MAIL);
	expect_focus(MAIL);
	expect_hidden(CHAT);
	show(3);
	expect_focus(CHAT);
	poop_desk_destroy(desk);
}

POOP_TEST(workspace_monitors, edge, all_outlive_the_last_one) {
	set_up_two();
	poop_desk_remove_monitor(desk, RIGHT_MONITOR);
	poop_desk_remove_monitor(desk, LEFT_MONITOR);
	expect_hidden(CHAT);
	expect_focus(CHAT);
	assert_false(poop_desk_show_workspace(desk, 1));
	assert_false(poop_desk_send_to_workspace(desk, 1));
	assert_true(poop_desk_set_monitor(desk, RIGHT_MONITOR, right_place));
	expect_shown(CHAT);
	expect_focus(CHAT);
	expect_hidden(MAIL);
	expect_place(MAIL, 200, 0, 400, 300);
	show(1);
	expect_focus(MAIL);
	poop_desk_destroy(desk);
}

POOP_TEST(workspace_monitors, failure, a_shortage_loses_no_window) {
	set_up_two();
	focus_monitor(RIGHT_MONITOR);
	open_window(NOTES);
	open_window(SECOND); // moving several together needs memory
	show(2);
	open_window(FILM);
	calls_until_failure = 1;
	poop_desk_remove_monitor(desk, RIGHT_MONITOR);
	calls_until_failure = 0;
	struct poop_rect place = {0, 0, 0, 0};
	assert_false(poop_desk_find(desk, NOTES, &place));
	assert_false(poop_desk_focus(desk, NOTES));
	expect_shown(FILM);
	expect_focus(FILM);
	assert_true(poop_desk_set_monitor(desk, LEFT_MONITOR, left_place));
	assert_true(poop_desk_focus(desk, NOTES));
	expect_shown(SECOND);
	expect_shown(MAIL);
	assert_true(poop_desk_focus(desk, FILM));
	expect_shown(CHAT);
	poop_desk_destroy(desk);
}

// The dialog is in the middle, from 80 to 120 and from 40 to 60.
static void hold_dialog(void) {
	assert_true(poop_desk_open_floating(desk, DIALOG, 0, 40, 20));
	assert_true(poop_desk_hold(desk, DIALOG, 100, 50));
}

POOP_TEST(workspace_hold, normal, a_window_in_hand_comes_along) {
	set_up();
	hold_dialog();
	show(2);
	expect_shown(DIALOG);
	expect_focus(DIALOG);
	expect_hidden(MAIL);
	expect_place(DIALOG, 80, 40, 40, 20);
	assert_int_equal(poop_desk_held(desk), DIALOG);
	poop_desk_drag(desk, LEFT_MONITOR, 110, 50);
	expect_place(DIALOG, 90, 40, 40, 20);
	poop_desk_drop(desk);
	show(1);
	expect_hidden(DIALOG);
	poop_desk_destroy(desk);
}

POOP_TEST(workspace_hold, edge, a_tile_can_be_dropped_there) {
	set_up_two();
	show(1);
	assert_true(poop_desk_hold(desk, MAIL, 100, 50));
	show(2);
	expect_hidden(MAIL);
	poop_desk_drag(desk, LEFT_MONITOR, 5, 50);
	struct poop_rect place = {0, 0, 0, 0};
	assert_true(poop_desk_preview(desk, &place));
	assert_int_equal(place.x, 0);
	assert_int_equal(place.width, 100);
	poop_desk_drop(desk);
	expect_shown(MAIL);
	expect_focus(MAIL);
	expect_place(MAIL, 0, 0, 100, 100);
	expect_place(CHAT, 100, 0, 100, 100);
	poop_desk_destroy(desk);
}

POOP_TEST(workspace_hold, edge, a_film_does_not_cover_it) {
	set_up_two();
	assert_true(poop_desk_set_fullscreen(desk, CHAT, true));
	show(1);
	hold_dialog();
	show(2);
	expect_shown(DIALOG);
	expect_shown(CHAT);
	assert_false(poop_desk_is_fullscreen(desk, CHAT));
	poop_desk_destroy(desk);
}

POOP_TEST(workspace_hold, edge, a_side_does_not_come_along) {
	set_up();
	assert_true(poop_desk_open_floating(desk, DIALOG, 0, 40, 20));
	assert_true(poop_desk_hold_sides(
		desk, DIALOG, POOP_SIDE_RIGHT, &no_limits, 120, 50));
	show(2);
	assert_int_equal(poop_desk_held(desk), 0);
	expect_hidden(DIALOG);
	poop_desk_destroy(desk);
}

POOP_TEST(workspace_hold, failure, one_that_is_sent_away_is_gone) {
	set_up();
	hold_dialog();
	send(2);
	assert_int_equal(poop_desk_held(desk), 0);
	poop_desk_drag(desk, LEFT_MONITOR, 110, 50);
	expect_hidden(DIALOG);
	expect_place(DIALOG, 80, 40, 40, 20);
	poop_desk_destroy(desk);
}

POOP_TEST(workspace_hold, failure, what_is_hidden_can_not_be_taken) {
	set_up_two();
	assert_false(poop_desk_hold(desk, MAIL, 100, 50));
	assert_int_equal(poop_desk_held(desk), 0);
	assert_true(poop_desk_hold(desk, CHAT, 100, 50));
	poop_desk_destroy(desk);
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(workspace_show, normal, each_has_windows_of_its_own),
		POOP_CASE(workspace_show, normal, each_monitor_has_its_own),
		POOP_CASE(workspace_show, edge, the_focus_returns_to_the_last_window),
		POOP_CASE(workspace_show, edge, the_same_one_stays),
		POOP_CASE(workspace_show, edge, there_are_nine),
		POOP_CASE(workspace_show, edge, a_film_covers_only_its_own),
		POOP_CASE(workspace_show, edge, a_hidden_window_can_become_fullscreen),
		POOP_CASE(workspace_show, edge, a_dialog_opens_where_its_window_is),
		POOP_CASE(workspace_show, edge, directions_lead_to_what_is_shown),
		POOP_CASE(workspace_show, failure, there_are_no_others),
		POOP_CASE(workspace_show, failure, without_memory_the_old_one_stays),
		POOP_CASE(workspace_send, normal, the_window_goes_and_the_user_stays),
		POOP_CASE(workspace_send, normal, one_that_floats_keeps_its_place),
		POOP_CASE(workspace_send, edge, it_opens_beside_the_others_there),
		POOP_CASE(workspace_send, edge, its_dialogs_go_along),
		POOP_CASE(workspace_send, edge, a_window_elsewhere_stays_there),
		POOP_CASE(workspace_send, edge, a_fullscreen_one_stays_so),
		POOP_CASE(workspace_send, edge, it_does_not_interrupt_a_film),
		POOP_CASE(workspace_send, failure, there_must_be_a_window_and_a_place),
		POOP_CASE(workspace_send, failure, without_memory_it_stays),
		POOP_CASE(
			workspace_focus, normal, a_hidden_window_brings_its_workspace),
		POOP_CASE(workspace_focus, edge, only_on_its_own_monitor),
		POOP_CASE(workspace_focus, edge, it_does_not_leave_an_empty_one),
		POOP_CASE(workspace_focus, failure, what_is_gone_brings_nothing),
		POOP_CASE(workspace_monitors, normal, a_new_size_counts_for_all),
		POOP_CASE(workspace_monitors, normal,
			windows_of_an_unplugged_one_keep_theirs),
		POOP_CASE(
			workspace_monitors, edge, the_focus_brings_its_workspace_along),
		POOP_CASE(workspace_monitors, edge, a_film_is_not_interrupted),
		POOP_CASE(workspace_monitors, edge, all_outlive_the_last_one),
		POOP_CASE(workspace_monitors, failure, a_shortage_loses_no_window),
		POOP_CASE(workspace_hold, normal, a_window_in_hand_comes_along),
		POOP_CASE(workspace_hold, edge, a_tile_can_be_dropped_there),
		POOP_CASE(workspace_hold, edge, a_film_does_not_cover_it),
		POOP_CASE(workspace_hold, edge, a_side_does_not_come_along),
		POOP_CASE(workspace_hold, failure, one_that_is_sent_away_is_gone),
		POOP_CASE(workspace_hold, failure, what_is_hidden_can_not_be_taken),
	};
	return POOP_RUN(cases);
}

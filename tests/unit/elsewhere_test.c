// Windows that open on another workspace than the one where the user is.
#include "poop_test.h"

#include "poopwm/core/desk.h"
#include "poopwm/core/layout.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
	LEFT_MONITOR = 1,
	RIGHT_MONITOR = 2,
	MAIL = 10,
	CHAT = 11,
	FILM = 12,
	DIALOG = 20,
	MOST_CALLS = 10, // of calloc, for anything here
};

static const struct poop_rect left_place = {0, 0, 200, 100};
static const struct poop_rect right_place = {200, 0, 400, 300};
static const struct poop_workspace first = {LEFT_MONITOR, 1};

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

static void show(int number) {
	assert_true(poop_desk_show_workspace(desk, number));
}

// The mail is on the first workspace of the left monitor. The user has gone on
// to the chat on the second one.
static void set_up(void) {
	desk = poop_desk_create();
	assert_non_null(desk);
	assert_true(poop_desk_set_monitor(desk, LEFT_MONITOR, left_place));
	assert_true(poop_desk_set_monitor(desk, RIGHT_MONITOR, right_place));
	assert_true(poop_desk_focus_monitor(desk, LEFT_MONITOR));
	assert_true(poop_desk_open(desk, MAIL));
	show(2);
	assert_true(poop_desk_open(desk, CHAT));
}

static void expect_same(struct poop_rect one, struct poop_rect other) {
	assert_int_equal(one.x, other.x);
	assert_int_equal(one.y, other.y);
	assert_int_equal(one.width, other.width);
	assert_int_equal(one.height, other.height);
}

static void expect_place(
	poop_window window, int x, int y, int width, int height) {
	struct poop_rect place = {0, 0, 0, 0};
	assert_true(poop_desk_find(desk, window, &place));
	expect_same(place, (struct poop_rect){x, y, width, height});
}

static void expect_workspace(
	struct poop_workspace workspace, poop_monitor monitor, int number) {
	assert_int_equal(workspace.monitor, monitor);
	assert_int_equal(workspace.number, number);
}

static void expect_user_in_chat(void) {
	assert_int_equal(poop_desk_focused(desk), CHAT);
	expect_workspace(poop_desk_workspace(desk), LEFT_MONITOR, 2);
	assert_true(poop_desk_is_visible(desk, CHAT));
	expect_place(CHAT, 0, 0, 200, 100);
}

POOP_TEST(open_elsewhere, normal, waits_on_its_workspace) {
	set_up();
	expect_same(poop_desk_next_place_on(desk, first),
		(struct poop_rect){100, 0, 100, 100});
	assert_true(poop_desk_open_on(desk, FILM, first));
	expect_user_in_chat();
	assert_false(poop_desk_is_visible(desk, FILM));
	expect_place(FILM, 100, 0, 100, 100);
	show(1);
	assert_true(poop_desk_is_visible(desk, FILM));
	expect_place(MAIL, 0, 0, 100, 100);
	assert_int_equal(poop_desk_focused(desk), FILM); // it is new
	poop_desk_destroy(desk);
}

POOP_TEST(open_elsewhere, edge, another_monitor_shows_it_at_once) {
	set_up();
	show(1);
	assert_true(poop_desk_focus_monitor(desk, RIGHT_MONITOR));
	assert_true(poop_desk_open_on(desk, FILM, first));
	assert_true(poop_desk_is_visible(desk, FILM));
	assert_int_equal(poop_desk_focused(desk), 0);
	expect_workspace(poop_desk_workspace(desk), RIGHT_MONITOR, 1);
	assert_true(poop_desk_focus_monitor(desk, LEFT_MONITOR));
	assert_int_equal(poop_desk_focused(desk), FILM);
	poop_desk_destroy(desk);
}

POOP_TEST(open_elsewhere, edge, is_as_usual_where_the_user_is) {
	set_up();
	struct poop_workspace here = poop_desk_workspace(desk);
	expect_same(
		poop_desk_next_place_on(desk, here), poop_desk_next_place(desk));
	assert_true(poop_desk_open_on(desk, FILM, here));
	assert_int_equal(poop_desk_focused(desk), FILM);
	expect_place(FILM, 100, 0, 100, 100);
	assert_true(poop_desk_open_floating_on(desk, DIALOG, here, 40, 20));
	assert_int_equal(poop_desk_focused(desk), DIALOG);
	poop_desk_destroy(desk);
}

// It has been empty since the user left, or was never shown.
POOP_TEST(open_elsewhere, edge, a_workspace_begins_with_it) {
	set_up();
	static const struct poop_workspace empty = {RIGHT_MONITOR, 5};
	expect_same(poop_desk_next_place_on(desk, empty), right_place);
	assert_true(poop_desk_open_on(desk, FILM, empty));
	expect_user_in_chat();
	assert_false(poop_desk_is_visible(desk, FILM));
	expect_place(FILM, 200, 0, 400, 300);
	struct poop_workspace found = {0, 0};
	assert_true(poop_desk_find_workspace(desk, FILM, &found));
	expect_workspace(found, RIGHT_MONITOR, 5);
	poop_desk_destroy(desk);
}

POOP_TEST(open_elsewhere, edge, stays_behind_a_fullscreen_window) {
	set_up();
	assert_true(poop_desk_set_fullscreen(desk, MAIL, true));
	assert_true(poop_desk_open_on(desk, FILM, first));
	assert_true(poop_desk_open_floating_on(desk, DIALOG, first, 40, 20));
	expect_user_in_chat();
	show(1);
	assert_int_equal(poop_desk_focused(desk), MAIL);
	assert_false(poop_desk_is_visible(desk, FILM));
	assert_false(poop_desk_is_visible(desk, DIALOG));
	poop_desk_destroy(desk);
}

POOP_TEST(open_elsewhere, edge, can_float_there) {
	set_up();
	assert_true(poop_desk_open_floating_on(desk, DIALOG, first, 40, 20));
	expect_user_in_chat();
	assert_false(poop_desk_is_visible(desk, DIALOG));
	expect_place(DIALOG, 80, 40, 40, 20);
	expect_place(MAIL, 0, 0, 200, 100);
	show(1);
	assert_int_equal(poop_desk_focused(desk), DIALOG);
	assert_true(poop_desk_floats(desk, DIALOG));
	poop_desk_destroy(desk);
}

POOP_TEST(open_elsewhere, failure, without_that_place_it_opens_here) {
	static const struct poop_workspace nowhere[] = {
		{7, 1},
		{0, 1},
		{LEFT_MONITOR, 0},
		{LEFT_MONITOR, POOP_WORKSPACES + 1},
	};
	for (size_t i = 0; i < sizeof(nowhere) / sizeof(nowhere[0]); i++) {
		set_up();
		assert_true(poop_desk_open_on(desk, FILM, nowhere[i]));
		assert_int_equal(poop_desk_focused(desk), FILM);
		expect_place(FILM, 100, 0, 100, 100);
		assert_true(
			poop_desk_open_floating_on(desk, DIALOG, nowhere[i], 40, 20));
		assert_int_equal(poop_desk_focused(desk), DIALOG);
		poop_desk_destroy(desk);
	}
	set_up();
	poop_desk_remove_monitor(desk, LEFT_MONITOR);
	expect_same(
		poop_desk_next_place_on(desk, first), poop_desk_next_place(desk));
	assert_true(poop_desk_open_on(desk, FILM, first));
	assert_true(poop_desk_is_visible(desk, FILM));
	assert_int_equal(poop_desk_focused(desk), FILM);
	poop_desk_destroy(desk);
}

POOP_TEST(open_elsewhere, failure, opens_nothing_twice) {
	set_up();
	assert_true(poop_desk_open_on(desk, FILM, first));
	assert_false(poop_desk_open_on(desk, FILM, first));
	assert_false(poop_desk_open_on(desk, CHAT, first));
	assert_false(poop_desk_open_on(desk, 0, first));
	assert_false(poop_desk_open_floating_on(desk, FILM, first, 40, 20));
	assert_false(poop_desk_open_floating_on(desk, 0, first, 40, 20));
	expect_user_in_chat();
	poop_desk_destroy(desk);
}

POOP_TEST(open_elsewhere, failure, a_shortage_changes_nothing) {
	bool has_worked = false;
	for (int calls = 1; calls < MOST_CALLS && !has_worked; calls++) {
		set_up();
		calls_until_failure = calls;
		has_worked = poop_desk_open_on(desk, FILM, first);
		calls_until_failure = 0;
		expect_user_in_chat();
		struct poop_rect place = {0, 0, 0, 0};
		assert_int_equal(poop_desk_find(desk, FILM, &place), has_worked);
		if (!has_worked)
			expect_place(MAIL, 0, 0, 200, 100);
		poop_desk_destroy(desk);
	}
	assert_true(has_worked);
}

POOP_TEST(find_workspace, normal, tells_where_a_window_is) {
	set_up();
	struct poop_workspace found = {0, 0};
	assert_true(poop_desk_find_workspace(desk, MAIL, &found));
	expect_workspace(found, LEFT_MONITOR, 1);
	assert_true(poop_desk_find_workspace(desk, CHAT, &found));
	expect_workspace(found, LEFT_MONITOR, 2);
	poop_desk_destroy(desk);
}

POOP_TEST(find_workspace, edge, follows_the_window) {
	set_up();
	struct poop_workspace found = {0, 0};
	assert_true(poop_desk_move(desk, POOP_DIRECTION_RIGHT, 0));
	assert_true(poop_desk_find_workspace(desk, CHAT, &found));
	expect_workspace(found, RIGHT_MONITOR, 1);
	assert_true(poop_desk_send_to_workspace(desk, 3));
	assert_true(poop_desk_find_workspace(desk, CHAT, &found));
	expect_workspace(found, RIGHT_MONITOR, 3);
	poop_desk_destroy(desk);
}

POOP_TEST(find_workspace, failure, needs_a_window_on_a_monitor) {
	set_up();
	struct poop_workspace found = {0, 0};
	assert_true(poop_desk_find_workspace(desk, CHAT, &found));
	assert_false(poop_desk_find_workspace(desk, FILM, &found));
	assert_false(poop_desk_find_workspace(desk, 0, &found));
	poop_desk_remove_monitor(desk, LEFT_MONITOR);
	poop_desk_remove_monitor(desk, RIGHT_MONITOR);
	assert_false(poop_desk_find_workspace(desk, CHAT, &found));
	assert_int_equal(poop_desk_workspace(desk).monitor, 0);
	poop_desk_destroy(desk);
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(open_elsewhere, normal, waits_on_its_workspace),
		POOP_CASE(open_elsewhere, edge, another_monitor_shows_it_at_once),
		POOP_CASE(open_elsewhere, edge, is_as_usual_where_the_user_is),
		POOP_CASE(open_elsewhere, edge, a_workspace_begins_with_it),
		POOP_CASE(open_elsewhere, edge, stays_behind_a_fullscreen_window),
		POOP_CASE(open_elsewhere, edge, can_float_there),
		POOP_CASE(open_elsewhere, failure, without_that_place_it_opens_here),
		POOP_CASE(open_elsewhere, failure, opens_nothing_twice),
		POOP_CASE(open_elsewhere, failure, a_shortage_changes_nothing),
		POOP_CASE(find_workspace, normal, tells_where_a_window_is),
		POOP_CASE(find_workspace, edge, follows_the_window),
		POOP_CASE(find_workspace, failure, needs_a_window_on_a_monitor),
	};
	return POOP_RUN(cases);
}

#include "poopwm/core/desk.h"

#include "poop_test.h"

#include "poopwm/core/layout.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
	LEFT_MONITOR = 1,
	RIGHT_MONITOR = 2,
	THIRD_MONITOR = 3,
	STEP = 10,
};

static const struct poop_rect left_place = {0, 0, 200, 100};
static const struct poop_rect right_place = {200, 0, 400, 300};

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

static struct poop_desk *create_desk(void) {
	struct poop_desk *desk = poop_desk_create();
	assert_non_null(desk);
	return desk;
}

static struct poop_desk *create_desk_with_monitors(void) {
	struct poop_desk *desk = create_desk();
	assert_true(poop_desk_set_monitor(desk, LEFT_MONITOR, left_place));
	assert_true(poop_desk_set_monitor(desk, RIGHT_MONITOR, right_place));
	return desk;
}

static void open_window(struct poop_desk *desk, poop_window window) {
	assert_true(poop_desk_open(desk, window));
	assert_int_equal(poop_desk_focused(desk), window);
}

static void expect_place(const struct poop_desk *desk, poop_window window,
	int x, int y, int width, int height) {
	struct poop_rect place = {0, 0, 0, 0};
	assert_true(poop_desk_find(desk, window, &place));
	assert_int_equal(place.x, x);
	assert_int_equal(place.y, y);
	assert_int_equal(place.width, width);
	assert_int_equal(place.height, height);
}

static bool is_visible(const struct poop_desk *desk, poop_window window) {
	struct poop_rect place = {0, 0, 0, 0};
	return poop_desk_find(desk, window, &place);
}

POOP_TEST(desk_open, normal, uses_the_monitor_with_the_focus) {
	struct poop_desk *desk = create_desk_with_monitors();
	open_window(desk, 10);
	open_window(desk, 11);
	assert_true(poop_desk_focus_monitor(desk, RIGHT_MONITOR));
	assert_int_equal(poop_desk_focused(desk), 0);
	open_window(desk, 12);
	expect_place(desk, 10, 0, 0, 100, 100);
	expect_place(desk, 11, 100, 0, 100, 100);
	expect_place(desk, 12, 200, 0, 400, 300);
	poop_desk_destroy(desk);
}

POOP_TEST(desk_open, edge, windows_wait_for_a_monitor) {
	struct poop_desk *desk = create_desk();
	open_window(desk, 10);
	open_window(desk, 11);
	assert_false(is_visible(desk, 10));
	assert_true(poop_desk_set_monitor(desk, LEFT_MONITOR, left_place));
	expect_place(desk, 10, 0, 0, 100, 100);
	expect_place(desk, 11, 100, 0, 100, 100);
	assert_int_equal(poop_desk_focused(desk), 11);
	poop_desk_destroy(desk);
}

POOP_TEST(desk_open, failure, refuses_one_that_is_already_there) {
	struct poop_desk *desk = create_desk_with_monitors();
	open_window(desk, 10);
	assert_false(poop_desk_open(desk, 0));
	assert_true(poop_desk_focus_monitor(desk, RIGHT_MONITOR));
	assert_false(poop_desk_open(desk, 10));
	calls_until_failure = 1;
	assert_false(poop_desk_open(desk, 11));
	calls_until_failure = 0;
	assert_false(is_visible(desk, 11));
	expect_place(desk, 10, 0, 0, 200, 100);
	poop_desk_destroy(desk);
}

static void expect_next_place(struct poop_desk *desk, poop_window window) {
	struct poop_rect next = poop_desk_next_place(desk);
	open_window(desk, window);
	expect_place(desk, window, next.x, next.y, next.width, next.height);
}

// So an app can draw its first picture in the right size.
POOP_TEST(desk_next_place, normal, is_where_a_window_opens) {
	struct poop_desk *desk = create_desk_with_monitors();
	for (poop_window window = 10; window < 15; window++)
		expect_next_place(desk, window);
	assert_true(poop_desk_focus_monitor(desk, RIGHT_MONITOR));
	expect_next_place(desk, 20);
	expect_next_place(desk, 21);
	poop_desk_destroy(desk);
}

POOP_TEST(desk_next_place, edge, respects_a_chosen_side) {
	struct poop_desk *desk = create_desk_with_monitors();
	open_window(desk, 10);
	assert_true(poop_desk_split(desk, POOP_SPLIT_VERTICAL));
	struct poop_rect next = poop_desk_next_place(desk);
	assert_int_equal(next.y, 50);
	assert_int_equal(next.width, 200);
	expect_next_place(desk, 11);
	poop_desk_destroy(desk);
}

POOP_TEST(desk_next_place, failure, is_empty_without_a_monitor) {
	struct poop_desk *desk = create_desk();
	struct poop_rect next = poop_desk_next_place(desk);
	assert_int_equal(next.width, 0);
	assert_int_equal(next.height, 0);
	open_window(desk, 10);
	next = poop_desk_next_place(desk);
	assert_int_equal(next.width, 0);
	assert_int_equal(next.height, 0);
	poop_desk_destroy(desk);
}

POOP_TEST(desk_close, normal, the_others_get_the_space) {
	struct poop_desk *desk = create_desk_with_monitors();
	open_window(desk, 10);
	open_window(desk, 11);
	assert_true(poop_desk_close(desk, 11));
	assert_int_equal(poop_desk_focused(desk), 10);
	expect_place(desk, 10, 0, 0, 200, 100);
	assert_false(is_visible(desk, 11));
	poop_desk_destroy(desk);
}

// The user looks there, so the focus must not jump to another monitor.
POOP_TEST(desk_close, edge, the_focus_stays_on_an_empty_monitor) {
	struct poop_desk *desk = create_desk_with_monitors();
	open_window(desk, 10);
	assert_true(poop_desk_focus_monitor(desk, RIGHT_MONITOR));
	open_window(desk, 11);
	assert_true(poop_desk_close(desk, 11));
	assert_int_equal(poop_desk_focused(desk), 0);
	open_window(desk, 12);
	expect_place(desk, 12, 200, 0, 400, 300);
	assert_true(poop_desk_close(desk, 10));
	assert_int_equal(poop_desk_focused(desk), 12);
	poop_desk_destroy(desk);
}

POOP_TEST(desk_close, failure, refuses_a_window_that_is_not_there) {
	struct poop_desk *desk = create_desk_with_monitors();
	assert_false(poop_desk_close(desk, 10));
	open_window(desk, 10);
	assert_false(poop_desk_close(desk, 11));
	assert_true(poop_desk_close(desk, 10));
	assert_false(poop_desk_close(desk, 10));
	poop_desk_destroy(desk);
}

POOP_TEST(desk_focus, normal, goes_to_a_window_on_any_monitor) {
	struct poop_desk *desk = create_desk_with_monitors();
	open_window(desk, 10);
	assert_true(poop_desk_focus_monitor(desk, RIGHT_MONITOR));
	open_window(desk, 11);
	assert_true(poop_desk_focus(desk, 10));
	assert_int_equal(poop_desk_focused(desk), 10);
	open_window(desk, 12);
	expect_place(desk, 12, 100, 0, 100, 100);
	poop_desk_destroy(desk);
}

POOP_TEST(desk_focus, edge, a_monitor_remembers_its_window) {
	struct poop_desk *desk = create_desk_with_monitors();
	open_window(desk, 10);
	open_window(desk, 11);
	assert_true(poop_desk_focus(desk, 10));
	assert_true(poop_desk_focus_monitor(desk, RIGHT_MONITOR));
	assert_int_equal(poop_desk_focused(desk), 0);
	assert_true(poop_desk_focus_monitor(desk, LEFT_MONITOR));
	assert_int_equal(poop_desk_focused(desk), 10);
	poop_desk_destroy(desk);
}

POOP_TEST(desk_focus, failure, refuses_what_is_not_there) {
	struct poop_desk *desk = create_desk_with_monitors();
	open_window(desk, 10);
	assert_false(poop_desk_focus(desk, 11));
	assert_false(poop_desk_focus(desk, 0));
	assert_false(poop_desk_focus_monitor(desk, THIRD_MONITOR));
	assert_false(poop_desk_focus_monitor(desk, 0));
	assert_int_equal(poop_desk_focused(desk), 10);
	poop_desk_destroy(desk);
}

POOP_TEST(desk_focus_direction, normal, crosses_to_the_next_monitor) {
	struct poop_desk *desk = create_desk_with_monitors();
	open_window(desk, 10);
	open_window(desk, 11);
	assert_true(poop_desk_focus_monitor(desk, RIGHT_MONITOR));
	open_window(desk, 12);
	open_window(desk, 13);
	assert_true(poop_desk_focus_direction(desk, POOP_DIRECTION_LEFT));
	assert_int_equal(poop_desk_focused(desk), 12);
	assert_true(poop_desk_focus_direction(desk, POOP_DIRECTION_LEFT));
	assert_int_equal(poop_desk_focused(desk), 11);
	assert_true(poop_desk_focus_direction(desk, POOP_DIRECTION_LEFT));
	assert_int_equal(poop_desk_focused(desk), 10);
	poop_desk_destroy(desk);
}

// The closest one, not the one that had the focus last there.
POOP_TEST(desk_focus_direction, edge, enters_a_monitor_at_its_edge) {
	struct poop_desk *desk = create_desk_with_monitors();
	assert_true(poop_desk_focus_monitor(desk, RIGHT_MONITOR));
	open_window(desk, 12);
	open_window(desk, 13);
	assert_true(poop_desk_focus_monitor(desk, LEFT_MONITOR));
	open_window(desk, 10);
	assert_true(poop_desk_focus_direction(desk, POOP_DIRECTION_RIGHT));
	assert_int_equal(poop_desk_focused(desk), 12);
	poop_desk_destroy(desk);
}

POOP_TEST(desk_focus_direction, edge, goes_to_an_empty_monitor_and_back) {
	struct poop_desk *desk = create_desk_with_monitors();
	open_window(desk, 10);
	assert_true(poop_desk_focus_direction(desk, POOP_DIRECTION_RIGHT));
	assert_int_equal(poop_desk_focused(desk), 0);
	assert_true(poop_desk_focus_direction(desk, POOP_DIRECTION_LEFT));
	assert_int_equal(poop_desk_focused(desk), 10);
	poop_desk_destroy(desk);
}

POOP_TEST(desk_focus_direction, edge, takes_the_closest_monitor) {
	struct poop_desk *desk = create_desk();
	const struct poop_rect far_place = {600, 0, 100, 100};
	assert_true(poop_desk_set_monitor(desk, LEFT_MONITOR, left_place));
	assert_true(poop_desk_set_monitor(desk, THIRD_MONITOR, far_place));
	assert_true(poop_desk_set_monitor(desk, RIGHT_MONITOR, right_place));
	assert_true(poop_desk_focus_direction(desk, POOP_DIRECTION_RIGHT));
	open_window(desk, 10);
	expect_place(desk, 10, 200, 0, 400, 300);
	assert_true(poop_desk_focus_direction(desk, POOP_DIRECTION_RIGHT));
	open_window(desk, 11);
	expect_place(desk, 11, 600, 0, 100, 100);
	poop_desk_destroy(desk);
}

POOP_TEST(desk_focus_direction, failure, stays_where_there_is_nothing) {
	struct poop_desk *desk = create_desk();
	assert_false(poop_desk_focus_direction(desk, POOP_DIRECTION_LEFT));
	poop_desk_destroy(desk);
	desk = create_desk_with_monitors();
	open_window(desk, 10);
	assert_false(poop_desk_focus_direction(desk, POOP_DIRECTION_LEFT));
	assert_false(poop_desk_focus_direction(desk, POOP_DIRECTION_UP));
	assert_false(poop_desk_focus_direction(desk, POOP_DIRECTION_DOWN));
	assert_int_equal(poop_desk_focused(desk), 10);
	poop_desk_destroy(desk);
}

POOP_TEST(desk_move, normal, crosses_to_the_next_monitor) {
	struct poop_desk *desk = create_desk_with_monitors();
	assert_true(poop_desk_focus_monitor(desk, RIGHT_MONITOR));
	open_window(desk, 12);
	assert_true(poop_desk_focus_monitor(desk, LEFT_MONITOR));
	open_window(desk, 10);
	open_window(desk, 11);
	assert_true(poop_desk_move(desk, POOP_DIRECTION_RIGHT, STEP));
	assert_int_equal(poop_desk_focused(desk), 11);
	expect_place(desk, 10, 0, 0, 200, 100);
	// It comes from the left.
	expect_place(desk, 11, 200, 0, 200, 300);
	expect_place(desk, 12, 400, 0, 200, 300);
	poop_desk_destroy(desk);
}

POOP_TEST(desk_move, edge, first_takes_the_side_of_its_monitor) {
	struct poop_desk *desk = create_desk_with_monitors();
	open_window(desk, 10);
	assert_true(poop_desk_split(desk, POOP_SPLIT_VERTICAL));
	open_window(desk, 11);
	expect_place(desk, 11, 0, 50, 200, 50);
	assert_true(poop_desk_move(desk, POOP_DIRECTION_RIGHT, STEP));
	expect_place(desk, 11, 100, 0, 100, 100);
	assert_true(poop_desk_move(desk, POOP_DIRECTION_RIGHT, STEP));
	expect_place(desk, 11, 200, 0, 400, 300);
	assert_true(poop_desk_move(desk, POOP_DIRECTION_LEFT, STEP));
	expect_place(desk, 11, 100, 0, 100, 100);
	poop_desk_destroy(desk);
}

POOP_TEST(desk_move, failure, changes_nothing_if_it_can_not) {
	struct poop_desk *desk = create_desk_with_monitors();
	assert_false(poop_desk_move(desk, POOP_DIRECTION_RIGHT, STEP));
	assert_true(poop_desk_focus_monitor(desk, RIGHT_MONITOR));
	open_window(desk, 11);
	open_window(desk, 12);
	assert_true(poop_desk_focus_monitor(desk, LEFT_MONITOR));
	open_window(desk, 10);
	assert_false(poop_desk_move(desk, POOP_DIRECTION_LEFT, STEP));
	calls_until_failure = 2; // the first one is not essential
	assert_false(poop_desk_move(desk, POOP_DIRECTION_RIGHT, STEP));
	calls_until_failure = 0;
	assert_int_equal(poop_desk_focused(desk), 10);
	expect_place(desk, 10, 0, 0, 200, 100);
	assert_true(poop_desk_focus_monitor(desk, RIGHT_MONITOR));
	assert_int_equal(poop_desk_focused(desk), 12);
	poop_desk_destroy(desk);
}

POOP_TEST(desk_monitors, normal, windows_follow_their_monitor) {
	struct poop_desk *desk = create_desk_with_monitors();
	open_window(desk, 10);
	assert_true(poop_desk_focus_monitor(desk, RIGHT_MONITOR));
	open_window(desk, 11);
	const struct poop_rect larger = {0, 0, 300, 200};
	const struct poop_rect further = {300, 0, 400, 300};
	assert_true(poop_desk_set_monitor(desk, LEFT_MONITOR, larger));
	assert_true(poop_desk_set_monitor(desk, RIGHT_MONITOR, further));
	expect_place(desk, 10, 0, 0, 300, 200);
	expect_place(desk, 11, 300, 0, 400, 300);
	assert_int_equal(poop_desk_focused(desk), 11);
	poop_desk_destroy(desk);
}

POOP_TEST(desk_monitors, edge, windows_of_an_unplugged_one_move) {
	struct poop_desk *desk = create_desk_with_monitors();
	open_window(desk, 10);
	open_window(desk, 11);
	assert_true(poop_desk_focus_monitor(desk, RIGHT_MONITOR));
	open_window(desk, 12);
	assert_true(poop_desk_split(desk, POOP_SPLIT_VERTICAL));
	open_window(desk, 13);
	poop_desk_remove_monitor(desk, RIGHT_MONITOR);
	assert_int_equal(poop_desk_focused(desk), 13);
	// They keep their arrangement.
	expect_place(desk, 12, 133, 0, 67, 50);
	expect_place(desk, 13, 133, 50, 67, 50);
	expect_place(desk, 10, 0, 0, 67, 100);
	expect_place(desk, 11, 67, 0, 66, 100);
	assert_false(poop_desk_focus_monitor(desk, RIGHT_MONITOR));
	poop_desk_destroy(desk);
}

// Some monitors disappear when they are switched off.
POOP_TEST(desk_monitors, edge, windows_outlive_the_last_one) {
	struct poop_desk *desk = create_desk();
	assert_true(poop_desk_set_monitor(desk, LEFT_MONITOR, left_place));
	open_window(desk, 10);
	open_window(desk, 11);
	poop_desk_remove_monitor(desk, LEFT_MONITOR);
	assert_false(is_visible(desk, 10));
	assert_int_equal(poop_desk_focused(desk), 11);
	assert_true(poop_desk_set_monitor(desk, RIGHT_MONITOR, right_place));
	expect_place(desk, 10, 200, 0, 200, 300);
	expect_place(desk, 11, 400, 0, 200, 300);
	assert_int_equal(poop_desk_focused(desk), 11);
	poop_desk_destroy(desk);
}

POOP_TEST(desk_monitors, failure, a_shortage_loses_no_window) {
	struct poop_desk *desk = create_desk();
	assert_true(poop_desk_set_monitor(desk, LEFT_MONITOR, left_place));
	open_window(desk, 10);
	for (int calls = 1; calls <= 2; calls++) {
		calls_until_failure = calls;
		assert_false(poop_desk_set_monitor(desk, RIGHT_MONITOR, right_place));
		calls_until_failure = 0;
		assert_false(poop_desk_focus_monitor(desk, RIGHT_MONITOR));
	}
	assert_true(poop_desk_set_monitor(desk, RIGHT_MONITOR, right_place));
	assert_true(poop_desk_focus_monitor(desk, RIGHT_MONITOR));
	open_window(desk, 11);
	open_window(desk, 12);
	calls_until_failure = 1;
	poop_desk_remove_monitor(desk, RIGHT_MONITOR);
	calls_until_failure = 0;
	assert_false(is_visible(desk, 11));
	assert_false(poop_desk_focus(desk, 11));
	expect_place(desk, 10, 0, 0, 200, 100);
	assert_int_equal(poop_desk_focused(desk), 10);
	assert_true(poop_desk_set_monitor(desk, RIGHT_MONITOR, right_place));
	expect_place(desk, 11, 200, 0, 200, 300);
	expect_place(desk, 12, 400, 0, 200, 300);
	poop_desk_destroy(desk);
}

POOP_TEST(desk_monitors, failure, ignores_one_that_it_does_not_know) {
	struct poop_desk *desk = create_desk_with_monitors();
	open_window(desk, 10);
	poop_desk_remove_monitor(desk, THIRD_MONITOR);
	poop_desk_remove_monitor(desk, 0);
	assert_false(poop_desk_set_monitor(desk, 0, left_place));
	expect_place(desk, 10, 0, 0, 200, 100);
	poop_desk_destroy(desk);
}

POOP_TEST(desk, normal, borders_can_be_pushed) {
	struct poop_desk *desk = create_desk_with_monitors();
	open_window(desk, 10);
	open_window(desk, 11);
	assert_true(poop_desk_push(desk, POOP_DIRECTION_LEFT, 20));
	expect_place(desk, 10, 0, 0, 80, 100);
	expect_place(desk, 11, 80, 0, 120, 100);
	poop_desk_destroy(desk);
}

POOP_TEST(desk, edge, may_go_with_everything_on_it) {
	struct poop_desk *desk = create_desk_with_monitors();
	open_window(desk, 10);
	assert_true(poop_desk_focus_monitor(desk, RIGHT_MONITOR));
	open_window(desk, 11);
	poop_desk_destroy(desk);
	poop_desk_destroy(NULL);
}

POOP_TEST(desk, failure, refuses_to_be_created_without_memory) {
	poop_desk_destroy(create_desk());
	for (int calls = 1; calls <= 3; calls++) {
		calls_until_failure = calls;
		assert_null(poop_desk_create());
		calls_until_failure = 0;
	}
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(desk_open, normal, uses_the_monitor_with_the_focus),
		POOP_CASE(desk_open, edge, windows_wait_for_a_monitor),
		POOP_CASE(desk_open, failure, refuses_one_that_is_already_there),
		POOP_CASE(desk_next_place, normal, is_where_a_window_opens),
		POOP_CASE(desk_next_place, edge, respects_a_chosen_side),
		POOP_CASE(desk_next_place, failure, is_empty_without_a_monitor),
		POOP_CASE(desk_close, normal, the_others_get_the_space),
		POOP_CASE(desk_close, edge, the_focus_stays_on_an_empty_monitor),
		POOP_CASE(desk_close, failure, refuses_a_window_that_is_not_there),
		POOP_CASE(desk_focus, normal, goes_to_a_window_on_any_monitor),
		POOP_CASE(desk_focus, edge, a_monitor_remembers_its_window),
		POOP_CASE(desk_focus, failure, refuses_what_is_not_there),
		POOP_CASE(desk_focus_direction, normal, crosses_to_the_next_monitor),
		POOP_CASE(desk_focus_direction, edge, enters_a_monitor_at_its_edge),
		POOP_CASE(
			desk_focus_direction, edge, goes_to_an_empty_monitor_and_back),
		POOP_CASE(desk_focus_direction, edge, takes_the_closest_monitor),
		POOP_CASE(desk_focus_direction, failure, stays_where_there_is_nothing),
		POOP_CASE(desk_move, normal, crosses_to_the_next_monitor),
		POOP_CASE(desk_move, edge, first_takes_the_side_of_its_monitor),
		POOP_CASE(desk_move, failure, changes_nothing_if_it_can_not),
		POOP_CASE(desk_monitors, normal, windows_follow_their_monitor),
		POOP_CASE(desk_monitors, edge, windows_of_an_unplugged_one_move),
		POOP_CASE(desk_monitors, edge, windows_outlive_the_last_one),
		POOP_CASE(desk_monitors, failure, a_shortage_loses_no_window),
		POOP_CASE(desk_monitors, failure, ignores_one_that_it_does_not_know),
		POOP_CASE(desk, normal, borders_can_be_pushed),
		POOP_CASE(desk, edge, may_go_with_everything_on_it),
		POOP_CASE(desk, failure, refuses_to_be_created_without_memory),
	};
	return POOP_RUN(cases);
}

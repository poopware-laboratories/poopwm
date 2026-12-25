#include "poopwm/core/layout.h"

#include "poop_test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The linker routes calloc here, so that a test can run out of memory.
static bool fail_calloc;

// NOLINTBEGIN(bugprone-reserved-identifier): ld --wrap dictates these names
void *__real_calloc(size_t count, size_t size);
void *__wrap_calloc(size_t count, size_t size);
void *__wrap_calloc(size_t count, size_t size) {
	if (fail_calloc) {
		fail_calloc = false;
		return NULL;
	}
	return __real_calloc(count, size);
}
// NOLINTEND(bugprone-reserved-identifier): ld --wrap dictates these names

static struct poop_rect area(int x, int y, int width, int height) {
	return (struct poop_rect){.x = x, .y = y, .width = width, .height = height};
}

static struct poop_layout *create_layout(void) {
	struct poop_layout *layout = poop_layout_create();
	assert_non_null(layout);
	return layout;
}

static void add(struct poop_layout *layout, poop_window window) {
	assert_true(poop_layout_add(layout, window));
}

static void expect_rects(struct poop_layout *layout, struct poop_rect root,
	const struct poop_window_rect *expected, size_t count) {
	struct poop_window_rect rects[8];
	size_t arranged = poop_layout_arrange(layout, root, rects, 8);
	assert_int_equal(arranged, count);
	for (size_t i = 0; i < count; i++) {
		assert_int_equal(rects[i].window, expected[i].window);
		assert_int_equal(rects[i].rect.x, expected[i].rect.x);
		assert_int_equal(rects[i].rect.y, expected[i].rect.y);
		assert_int_equal(rects[i].rect.width, expected[i].rect.width);
		assert_int_equal(rects[i].rect.height, expected[i].rect.height);
	}
}

static struct poop_rect rect_of(
	struct poop_layout *layout, poop_window window, struct poop_rect root) {
	struct poop_window_rect rects[8];
	size_t count = poop_layout_arrange(layout, root, rects, 8);
	for (size_t i = 0; i < count; i++)
		if (rects[i].window == window)
			return rects[i].rect;
	fail_msg("window %llu is not in the layout", (unsigned long long)window);
	return area(0, 0, 0, 0);
}

POOP_TEST(layout, normal, starts_empty) {
	struct poop_layout *layout = create_layout();
	assert_int_equal(poop_layout_focused(layout), 0);
	assert_int_equal(poop_layout_count(layout), 0);
	struct poop_window_rect rects[1];
	assert_int_equal(
		poop_layout_arrange(layout, area(0, 0, 100, 100), rects, 1), 0);
	poop_layout_destroy(layout);
	poop_layout_destroy(NULL);
}

POOP_TEST(layout, edge, destroy_accepts_null) {
	struct poop_layout *layout = create_layout();
	poop_layout_destroy(layout);
	poop_layout_destroy(NULL);
}

POOP_TEST(layout, failure, refuses_to_be_created_without_memory) {
	struct poop_layout *layout = create_layout();
	poop_layout_destroy(layout);
	fail_calloc = true;
	assert_null(poop_layout_create());
	fail_calloc = false;
}

POOP_TEST(layout_add, normal, the_first_window_fills_the_root) {
	struct poop_layout *layout = create_layout();
	add(layout, 1);
	assert_int_equal(poop_layout_focused(layout), 1);
	assert_int_equal(poop_layout_count(layout), 1);
	expect_rects(layout, area(10, 20, 100, 50),
		(const struct poop_window_rect[]){
			{.window = 1, .rect = {10, 20, 100, 50}}},
		1);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_add, normal, the_second_window_splits_side_by_side) {
	struct poop_layout *layout = create_layout();
	add(layout, 1);
	add(layout, 2);
	assert_int_equal(poop_layout_focused(layout), 2);
	expect_rects(layout, area(0, 0, 100, 100),
		(const struct poop_window_rect[]){
			{.window = 1, .rect = {0, 0, 50, 100}},
			{.window = 2, .rect = {50, 0, 50, 100}}},
		2);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_add, edge, each_window_gets_an_equal_share) {
	struct poop_layout *layout = create_layout();
	add(layout, 1);
	add(layout, 2);
	add(layout, 3);
	assert_int_equal(poop_layout_focused(layout), 3);
	expect_rects(layout, area(0, 0, 300, 100),
		(const struct poop_window_rect[]){
			{.window = 1, .rect = {0, 0, 100, 100}},
			{.window = 2, .rect = {100, 0, 100, 100}},
			{.window = 3, .rect = {200, 0, 100, 100}}},
		3);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_add, edge, none_of_many_windows_gets_lost) {
	enum { COUNT = 100 };
	struct poop_layout *layout = create_layout();
	for (poop_window window = 1; window <= COUNT; window++)
		add(layout, window);
	struct poop_window_rect rects[COUNT];
	assert_int_equal(
		poop_layout_arrange(layout, area(0, 0, 1000, 100), rects, COUNT),
		COUNT);
	for (size_t i = 0; i < COUNT; i++)
		assert_int_equal(rects[i].rect.width, 10);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_add, edge, a_split_puts_the_next_window_below) {
	struct poop_layout *layout = create_layout();
	assert_true(poop_layout_split(layout, POOP_SPLIT_VERTICAL));
	add(layout, 1);
	add(layout, 2);
	expect_rects(layout, area(0, 0, 100, 100),
		(const struct poop_window_rect[]){
			{.window = 1, .rect = {0, 0, 100, 50}},
			{.window = 2, .rect = {0, 50, 100, 50}}},
		2);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_add, edge, a_split_nests_inside_another) {
	struct poop_layout *layout = create_layout();
	add(layout, 1);
	add(layout, 2);
	assert_true(poop_layout_focus(layout, 1));
	assert_true(poop_layout_split(layout, POOP_SPLIT_VERTICAL));
	add(layout, 3);
	expect_rects(layout, area(0, 0, 100, 100),
		(const struct poop_window_rect[]){{.window = 1, .rect = {0, 0, 50, 50}},
			{.window = 3, .rect = {0, 50, 50, 50}},
			{.window = 2, .rect = {50, 0, 50, 100}}},
		3);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_add, failure, refuses_a_window_that_is_already_there) {
	struct poop_layout *layout = create_layout();
	add(layout, 1);
	assert_false(poop_layout_add(layout, 1));
	assert_int_equal(poop_layout_count(layout), 1);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_add, failure, keeps_the_tree_when_memory_runs_out) {
	struct poop_layout *layout = create_layout();
	add(layout, 1);
	fail_calloc = true;
	assert_false(poop_layout_add(layout, 2));
	fail_calloc = false;
	assert_int_equal(poop_layout_count(layout), 1);
	assert_int_equal(poop_layout_focused(layout), 1);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_remove, normal, the_others_get_its_space_and_the_focus) {
	struct poop_layout *layout = create_layout();
	add(layout, 1);
	add(layout, 2);
	add(layout, 3);
	assert_true(poop_layout_focus(layout, 1));
	assert_true(poop_layout_focus(layout, 2));
	assert_true(poop_layout_remove(layout, 2));
	assert_int_equal(poop_layout_count(layout), 2);
	assert_int_equal(poop_layout_focused(layout), 1);
	expect_rects(layout, area(0, 0, 100, 100),
		(const struct poop_window_rect[]){
			{.window = 1, .rect = {0, 0, 50, 100}},
			{.window = 3, .rect = {50, 0, 50, 100}}},
		2);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_remove, edge, keeps_the_focus_of_another_window) {
	struct poop_layout *layout = create_layout();
	add(layout, 1);
	add(layout, 2);
	add(layout, 3);
	assert_true(poop_layout_remove(layout, 1));
	assert_int_equal(poop_layout_focused(layout), 3);
	expect_rects(layout, area(0, 0, 100, 100),
		(const struct poop_window_rect[]){
			{.window = 2, .rect = {0, 0, 50, 100}},
			{.window = 3, .rect = {50, 0, 50, 100}}},
		2);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_remove, edge, focuses_the_previous_window_at_the_end) {
	struct poop_layout *layout = create_layout();
	add(layout, 1);
	add(layout, 2);
	add(layout, 3);
	assert_true(poop_layout_remove(layout, 3));
	assert_int_equal(poop_layout_focused(layout), 2);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_remove, edge, leaves_no_trace_of_a_short_visit) {
	struct poop_layout *layout = create_layout();
	add(layout, 1);
	add(layout, 2);
	assert_int_equal(
		poop_layout_arrange(layout, area(0, 0, 1000, 100), NULL, 0), 2);
	assert_true(poop_layout_focus(layout, 1));
	assert_true(poop_layout_resize(layout, POOP_DIRECTION_RIGHT, 100));
	for (int i = 0; i < 10; i++) {
		add(layout, 3);
		assert_true(poop_layout_remove(layout, 3));
		assert_int_equal(poop_layout_focused(layout), 1);
	}
	expect_rects(layout, area(0, 0, 1000, 100),
		(const struct poop_window_rect[]){
			{.window = 1, .rect = {0, 0, 600, 100}},
			{.window = 2, .rect = {600, 0, 400, 100}}},
		2);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_remove, edge, the_last_window_empties_the_layout) {
	struct poop_layout *layout = create_layout();
	add(layout, 1);
	assert_true(poop_layout_remove(layout, 1));
	assert_int_equal(poop_layout_count(layout), 0);
	assert_int_equal(poop_layout_focused(layout), 0);
	struct poop_window_rect rects[1];
	assert_int_equal(
		poop_layout_arrange(layout, area(0, 0, 100, 100), rects, 1), 0);
	poop_layout_destroy(layout);
}

// The focus stays close, although window 2 had it later than window 1.
POOP_TEST(layout_remove, edge, the_focus_stays_in_the_container) {
	struct poop_layout *layout = create_layout();
	add(layout, 1);
	add(layout, 2);
	assert_true(poop_layout_focus(layout, 1));
	assert_true(poop_layout_split(layout, POOP_SPLIT_VERTICAL));
	add(layout, 3);
	assert_true(poop_layout_focus(layout, 2));
	assert_true(poop_layout_focus(layout, 3));
	assert_true(poop_layout_remove(layout, 3));
	assert_int_equal(poop_layout_count(layout), 2);
	assert_int_equal(poop_layout_focused(layout), 1);
	// The container is gone, so the next window comes beside it again.
	add(layout, 4);
	expect_rects(layout, area(0, 0, 300, 100),
		(const struct poop_window_rect[]){
			{.window = 1, .rect = {0, 0, 100, 100}},
			{.window = 4, .rect = {100, 0, 100, 100}},
			{.window = 2, .rect = {200, 0, 100, 100}}},
		3);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_remove, edge, drops_a_container_without_children) {
	struct poop_layout *layout = create_layout();
	add(layout, 1);
	add(layout, 2);
	assert_true(poop_layout_focus(layout, 1));
	assert_true(poop_layout_split(layout, POOP_SPLIT_VERTICAL));
	assert_true(poop_layout_remove(layout, 1));
	assert_int_equal(poop_layout_count(layout), 1);
	assert_int_equal(poop_layout_focused(layout), 2);
	expect_rects(layout, area(0, 0, 100, 100),
		(const struct poop_window_rect[]){
			{.window = 2, .rect = {0, 0, 100, 100}}},
		1);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_remove, failure, refuses_a_window_that_is_not_there) {
	struct poop_layout *layout = create_layout();
	add(layout, 1);
	assert_false(poop_layout_remove(layout, 99));
	assert_int_equal(poop_layout_count(layout), 1);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_focus, normal, gives_the_focus_to_a_window) {
	struct poop_layout *layout = create_layout();
	add(layout, 1);
	add(layout, 2);
	assert_true(poop_layout_focus(layout, 1));
	assert_int_equal(poop_layout_focused(layout), 1);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_focus, edge, next_and_previous_wrap_around) {
	struct poop_layout *layout = create_layout();
	add(layout, 1);
	add(layout, 2);
	add(layout, 3);
	assert_true(poop_layout_focus(layout, 3));
	assert_true(poop_layout_focus_next(layout, false));
	assert_int_equal(poop_layout_focused(layout), 1);
	assert_true(poop_layout_focus_next(layout, true));
	assert_int_equal(poop_layout_focused(layout), 3);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_focus, failure, refuses_a_window_that_is_not_there) {
	struct poop_layout *layout = create_layout();
	add(layout, 1);
	assert_false(poop_layout_focus(layout, 99));
	assert_int_equal(poop_layout_focused(layout), 1);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_focus, failure, an_empty_layout_has_nothing_to_focus) {
	struct poop_layout *layout = create_layout();
	assert_false(poop_layout_focus_next(layout, false));
	assert_false(poop_layout_focus_next(layout, true));
	assert_int_equal(poop_layout_focused(layout), 0);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_focus_direction, normal, moves_to_the_window_on_the_right) {
	struct poop_layout *layout = create_layout();
	add(layout, 1);
	add(layout, 2);
	expect_rects(layout, area(0, 0, 100, 100),
		(const struct poop_window_rect[]){
			{.window = 1, .rect = {0, 0, 50, 100}},
			{.window = 2, .rect = {50, 0, 50, 100}}},
		2);
	assert_true(poop_layout_focus(layout, 1));
	assert_true(poop_layout_focus_direction(layout, POOP_DIRECTION_RIGHT));
	assert_int_equal(poop_layout_focused(layout), 2);
	assert_false(poop_layout_focus_direction(layout, POOP_DIRECTION_RIGHT));
	assert_int_equal(poop_layout_focused(layout), 2);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_focus_direction, edge, returns_to_where_it_came_from) {
	struct poop_layout *layout = create_layout();
	add(layout, 1);
	add(layout, 2);
	assert_true(poop_layout_focus(layout, 1));
	assert_true(poop_layout_split(layout, POOP_SPLIT_VERTICAL));
	add(layout, 3);
	expect_rects(layout, area(0, 0, 100, 100),
		(const struct poop_window_rect[]){{.window = 1, .rect = {0, 0, 50, 50}},
			{.window = 3, .rect = {0, 50, 50, 50}},
			{.window = 2, .rect = {50, 0, 50, 100}}},
		3);
	static const poop_window sides[] = {1, 3};
	for (size_t i = 0; i < sizeof(sides) / sizeof(sides[0]); i++) {
		assert_true(poop_layout_focus(layout, sides[i]));
		assert_true(poop_layout_focus_direction(layout, POOP_DIRECTION_RIGHT));
		assert_int_equal(poop_layout_focused(layout), 2);
		assert_true(poop_layout_focus_direction(layout, POOP_DIRECTION_LEFT));
		assert_int_equal(poop_layout_focused(layout), sides[i]);
	}
	assert_true(poop_layout_focus_direction(layout, POOP_DIRECTION_UP));
	assert_int_equal(poop_layout_focused(layout), 1);
	assert_false(poop_layout_focus_direction(layout, POOP_DIRECTION_UP));
	assert_true(poop_layout_focus_direction(layout, POOP_DIRECTION_DOWN));
	assert_int_equal(poop_layout_focused(layout), 3);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_focus_direction, edge, knows_windows_that_came_later) {
	struct poop_layout *layout = create_layout();
	add(layout, 1);
	assert_int_equal(
		poop_layout_arrange(layout, area(0, 0, 100, 100), NULL, 0), 1);
	add(layout, 2);
	assert_true(poop_layout_focus_direction(layout, POOP_DIRECTION_LEFT));
	assert_int_equal(poop_layout_focused(layout), 1);
	assert_true(poop_layout_split(layout, POOP_SPLIT_VERTICAL));
	add(layout, 3);
	assert_true(poop_layout_focus_direction(layout, POOP_DIRECTION_UP));
	assert_int_equal(poop_layout_focused(layout), 1);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_focus_direction, failure, needs_an_arrangement) {
	struct poop_layout *layout = create_layout();
	add(layout, 1);
	add(layout, 2);
	assert_false(poop_layout_focus_direction(layout, POOP_DIRECTION_LEFT));
	assert_int_equal(poop_layout_focused(layout), 2);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_split, normal, wraps_the_focused_window) {
	struct poop_layout *layout = create_layout();
	add(layout, 1);
	add(layout, 2);
	assert_true(poop_layout_focus(layout, 1));
	assert_true(poop_layout_split(layout, POOP_SPLIT_VERTICAL));
	add(layout, 3);
	expect_rects(layout, area(0, 0, 100, 100),
		(const struct poop_window_rect[]){{.window = 1, .rect = {0, 0, 50, 50}},
			{.window = 3, .rect = {0, 50, 50, 50}},
			{.window = 2, .rect = {50, 0, 50, 100}}},
		3);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_split, edge, before_the_first_window_sets_the_root) {
	struct poop_layout *layout = create_layout();
	assert_true(poop_layout_split(layout, POOP_SPLIT_VERTICAL));
	add(layout, 1);
	add(layout, 2);
	expect_rects(layout, area(0, 0, 100, 100),
		(const struct poop_window_rect[]){
			{.window = 1, .rect = {0, 0, 100, 50}},
			{.window = 2, .rect = {0, 50, 100, 50}}},
		2);
	poop_layout_destroy(layout);
}

// Or each press of the shortcut would add a container that nobody sees.
POOP_TEST(layout_split, edge, a_window_alone_needs_no_new_container) {
	struct poop_layout *layout = create_layout();
	add(layout, 1);
	fail_calloc = true;
	bool alone = poop_layout_split(layout, POOP_SPLIT_VERTICAL);
	fail_calloc = false;
	assert_true(alone);
	add(layout, 2);
	fail_calloc = true;
	assert_false(poop_layout_split(layout, POOP_SPLIT_HORIZONTAL));
	fail_calloc = false;
	expect_rects(layout, area(0, 0, 100, 100),
		(const struct poop_window_rect[]){
			{.window = 1, .rect = {0, 0, 100, 50}},
			{.window = 2, .rect = {0, 50, 100, 50}}},
		2);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_split, failure, refuses_an_unknown_orientation) {
	struct poop_layout *layout = create_layout();
	add(layout, 1);
	add(layout, 2);
	// The point of this test is a value outside the enum.
	// NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange): see above
	enum poop_split out_of_range = (enum poop_split)99;
	assert_false(poop_layout_split(layout, out_of_range));
	expect_rects(layout, area(0, 0, 100, 100),
		(const struct poop_window_rect[]){
			{.window = 1, .rect = {0, 0, 50, 100}},
			{.window = 2, .rect = {50, 0, 50, 100}}},
		2);
	poop_layout_destroy(layout);
}

// Opens a window after the others were arranged, as a compositor does.
static void open_in(
	struct poop_layout *layout, poop_window window, struct poop_rect root) {
	(void)poop_layout_arrange(layout, root, NULL, 0);
	assert_true(poop_layout_open(layout, window));
	assert_int_equal(poop_layout_focused(layout), window);
}

POOP_TEST(layout_open, normal, halves_the_longer_side) {
	const struct poop_rect root = area(0, 0, 160, 100);
	struct poop_layout *layout = create_layout();
	open_in(layout, 1, root);
	open_in(layout, 2, root); // the first one is wide
	open_in(layout, 3, root); // the second one is tall
	open_in(layout, 4, root); // the third one is wide again
	expect_rects(layout, root,
		(const struct poop_window_rect[]){
			{.window = 1, .rect = {0, 0, 80, 100}},
			{.window = 2, .rect = {80, 0, 80, 50}},
			{.window = 3, .rect = {80, 50, 40, 50}},
			{.window = 4, .rect = {120, 50, 40, 50}}},
		4);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_open, edge, a_split_decides_once) {
	const struct poop_rect root = area(0, 0, 200, 100);
	struct poop_layout *layout = create_layout();
	open_in(layout, 1, root);
	assert_true(poop_layout_split(layout, POOP_SPLIT_VERTICAL));
	open_in(layout, 2, root);
	open_in(layout, 3, root);
	expect_rects(layout, root,
		(const struct poop_window_rect[]){
			{.window = 1, .rect = {0, 0, 200, 50}},
			{.window = 2, .rect = {0, 50, 100, 50}},
			{.window = 3, .rect = {100, 50, 100, 50}}},
		3);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_open, edge, a_split_before_the_first_window_counts) {
	const struct poop_rect root = area(0, 0, 200, 100);
	struct poop_layout *layout = create_layout();
	assert_true(poop_layout_split(layout, POOP_SPLIT_VERTICAL));
	open_in(layout, 1, root);
	open_in(layout, 2, root);
	expect_rects(layout, root,
		(const struct poop_window_rect[]){
			{.window = 1, .rect = {0, 0, 200, 50}},
			{.window = 2, .rect = {0, 50, 200, 50}}},
		2);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_open, edge, a_short_visit_changes_nothing) {
	const struct poop_rect root = area(0, 0, 200, 100);
	struct poop_layout *layout = create_layout();
	open_in(layout, 1, root);
	open_in(layout, 2, root);
	(void)poop_layout_arrange(layout, root, NULL, 0);
	assert_true(poop_layout_resize(layout, POOP_DIRECTION_LEFT, 40));
	open_in(layout, 3, root);
	open_in(layout, 4, root);
	assert_true(poop_layout_remove(layout, 3));
	assert_true(poop_layout_remove(layout, 4));
	assert_int_equal(poop_layout_focused(layout), 2);
	expect_rects(layout, root,
		(const struct poop_window_rect[]){
			{.window = 1, .rect = {0, 0, 60, 100}},
			{.window = 2, .rect = {60, 0, 140, 100}}},
		2);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_open, failure, refuses_a_window_that_is_already_there) {
	const struct poop_rect root = area(0, 0, 200, 100);
	struct poop_layout *layout = create_layout();
	open_in(layout, 1, root);
	assert_false(poop_layout_open(layout, 1));
	assert_false(poop_layout_open(layout, 0));
	assert_int_equal(poop_layout_count(layout), 1);
	poop_layout_destroy(layout);
}

// A window that nobody sees would be worse than one in the wrong place.
POOP_TEST(layout_open, failure, a_shortage_costs_only_the_split) {
	const struct poop_rect root = area(0, 0, 160, 100);
	struct poop_layout *layout = create_layout();
	open_in(layout, 1, root);
	open_in(layout, 2, root);
	(void)poop_layout_arrange(layout, root, NULL, 0);
	fail_calloc = true;
	assert_true(poop_layout_open(layout, 3));
	assert_false(fail_calloc);
	assert_int_equal(poop_layout_count(layout), 3);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_find, normal, tells_where_a_window_is) {
	const struct poop_rect root = area(10, 20, 200, 100);
	struct poop_layout *layout = create_layout();
	open_in(layout, 1, root);
	open_in(layout, 2, root);
	struct poop_rect place = area(0, 0, 0, 0);
	assert_true(poop_layout_find(layout, 2, &place));
	assert_int_equal(place.x, 110);
	assert_int_equal(place.y, 20);
	assert_int_equal(place.width, 100);
	assert_int_equal(place.height, 100);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_find, edge, knows_where_the_next_one_goes) {
	const struct poop_rect root = area(0, 0, 201, 101);
	struct poop_layout *layout = create_layout();
	(void)poop_layout_arrange(layout, root, NULL, 0);
	for (poop_window window = 1; window < 8; window++) {
		if (window == 3)
			assert_true(poop_layout_split(layout, POOP_SPLIT_HORIZONTAL));
		struct poop_rect next = poop_layout_next_place(layout);
		assert_true(next.width > 0 && next.height > 0);
		open_in(layout, window, root);
		struct poop_rect place = area(0, 0, 0, 0);
		assert_true(poop_layout_find(layout, window, &place));
		assert_int_equal(place.x, next.x);
		assert_int_equal(place.y, next.y);
		assert_int_equal(place.width, next.width);
		assert_int_equal(place.height, next.height);
	}
	poop_layout_destroy(layout);
}

POOP_TEST(layout_find, failure, refuses_a_window_that_is_not_there) {
	struct poop_layout *layout = create_layout();
	add(layout, 1);
	struct poop_rect place = area(0, 0, 0, 0);
	assert_true(poop_layout_find(layout, 1, &place));
	assert_false(poop_layout_find(layout, 2, &place));
	assert_false(poop_layout_find(layout, 0, &place));
	poop_layout_destroy(layout);
}

// 1 on the left, and 2 above 3 on the right. 3 has the focus.
static struct poop_layout *create_three(struct poop_rect root) {
	struct poop_layout *layout = create_layout();
	add(layout, 1);
	add(layout, 2);
	assert_true(poop_layout_split(layout, POOP_SPLIT_VERTICAL));
	add(layout, 3);
	(void)poop_layout_arrange(layout, root, NULL, 0);
	return layout;
}

POOP_TEST(layout_move, normal, changes_places_with_the_neighbor) {
	const struct poop_rect root = area(0, 0, 200, 100);
	struct poop_layout *layout = create_three(root);
	assert_true(poop_layout_move(layout, POOP_DIRECTION_UP));
	assert_int_equal(poop_layout_focused(layout), 3);
	assert_true(poop_layout_move(layout, POOP_DIRECTION_LEFT));
	assert_int_equal(poop_layout_focused(layout), 3);
	expect_rects(layout, root,
		(const struct poop_window_rect[]){
			{.window = 3, .rect = {0, 0, 100, 100}},
			{.window = 1, .rect = {100, 0, 100, 50}},
			{.window = 2, .rect = {100, 50, 100, 50}}},
		3);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_move, edge, takes_the_whole_side_at_the_edge) {
	const struct poop_rect root = area(0, 0, 200, 100);
	struct poop_layout *layout = create_three(root);
	assert_true(poop_layout_move(layout, POOP_DIRECTION_DOWN));
	assert_int_equal(poop_layout_focused(layout), 3);
	expect_rects(layout, root,
		(const struct poop_window_rect[]){
			{.window = 1, .rect = {0, 0, 100, 50}},
			{.window = 2, .rect = {100, 0, 100, 50}},
			{.window = 3, .rect = {0, 50, 200, 50}}},
		3);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_move, edge, joins_the_others_at_the_edge) {
	const struct poop_rect root = area(0, 0, 300, 100);
	struct poop_layout *layout = create_three(root);
	assert_true(poop_layout_move(layout, POOP_DIRECTION_RIGHT));
	expect_rects(layout, root,
		(const struct poop_window_rect[]){
			{.window = 1, .rect = {0, 0, 100, 100}},
			{.window = 2, .rect = {100, 0, 100, 100}},
			{.window = 3, .rect = {200, 0, 100, 100}}},
		3);
	poop_layout_destroy(layout);
}

// The one that it left has to get the focus back, not some other one.
POOP_TEST(layout_move, edge, keeps_who_had_the_focus_before) {
	const struct poop_rect root = area(0, 0, 200, 100);
	struct poop_layout *layout = create_three(root);
	assert_true(poop_layout_focus(layout, 1));
	assert_true(poop_layout_focus(layout, 3));
	assert_true(poop_layout_move(layout, POOP_DIRECTION_LEFT));
	assert_true(poop_layout_focus_direction(layout, POOP_DIRECTION_RIGHT));
	assert_int_equal(poop_layout_focused(layout), 1);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_move, failure, refuses_where_it_can_not_go) {
	const struct poop_rect root = area(0, 0, 200, 100);
	struct poop_layout *layout = create_layout();
	assert_false(poop_layout_move(layout, POOP_DIRECTION_LEFT));
	add(layout, 1);
	assert_false(poop_layout_move(layout, POOP_DIRECTION_LEFT));
	(void)poop_layout_arrange(layout, root, NULL, 0);
	assert_false(poop_layout_move(layout, POOP_DIRECTION_LEFT));
	assert_false(poop_layout_move(layout, POOP_DIRECTION_DOWN));
	add(layout, 2);
	(void)poop_layout_arrange(layout, root, NULL, 0);
	assert_false(poop_layout_move(layout, POOP_DIRECTION_RIGHT));
	assert_true(poop_layout_move(layout, POOP_DIRECTION_DOWN));
	(void)poop_layout_arrange(layout, root, NULL, 0);
	assert_false(poop_layout_move(layout, POOP_DIRECTION_DOWN));
	assert_int_equal(poop_layout_count(layout), 2);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_move, failure, keeps_the_tree_when_memory_runs_out) {
	const struct poop_rect root = area(0, 0, 200, 100);
	struct poop_layout *layout = create_three(root);
	fail_calloc = true;
	assert_false(poop_layout_move(layout, POOP_DIRECTION_DOWN));
	assert_false(fail_calloc);
	expect_rects(layout, root,
		(const struct poop_window_rect[]){
			{.window = 1, .rect = {0, 0, 100, 100}},
			{.window = 2, .rect = {100, 0, 100, 50}},
			{.window = 3, .rect = {100, 50, 100, 50}}},
		3);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_enter, normal, takes_the_outer_half_of_that_side) {
	const struct poop_rect root = area(0, 0, 400, 100);
	struct poop_layout *layout = create_three(root);
	assert_true(poop_layout_enter(layout, 4, POOP_DIRECTION_LEFT));
	assert_int_equal(poop_layout_focused(layout), 4);
	assert_true(poop_layout_enter(layout, 5, POOP_DIRECTION_RIGHT));
	assert_int_equal(poop_layout_focused(layout), 5);
	expect_rects(layout, root,
		(const struct poop_window_rect[]){
			{.window = 4, .rect = {0, 0, 100, 100}},
			{.window = 1, .rect = {100, 0, 100, 100}},
			{.window = 2, .rect = {200, 0, 200, 50}},
			{.window = 3, .rect = {200, 50, 100, 50}},
			{.window = 5, .rect = {300, 50, 100, 50}}},
		5);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_enter, edge, may_find_nobody) {
	const struct poop_rect root = area(0, 0, 400, 100);
	struct poop_layout *layout = create_layout();
	(void)poop_layout_arrange(layout, root, NULL, 0);
	assert_true(poop_layout_enter(layout, 1, POOP_DIRECTION_UP));
	expect_rects(layout, root,
		(const struct poop_window_rect[]){{.window = 1, .rect = root}}, 1);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_enter, failure, leaves_the_focus_if_it_can_not) {
	const struct poop_rect root = area(0, 0, 400, 100);
	struct poop_layout *layout = create_three(root);
	assert_true(poop_layout_enter(layout, 4, POOP_DIRECTION_LEFT));
	assert_true(poop_layout_focus(layout, 3));
	assert_false(poop_layout_enter(layout, 4, POOP_DIRECTION_LEFT));
	assert_int_equal(poop_layout_focused(layout), 3);
	assert_int_equal(poop_layout_count(layout), 4);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_focus_side, normal, takes_the_last_one_there) {
	const struct poop_rect root = area(0, 0, 400, 100);
	struct poop_layout *layout = create_three(root);
	assert_true(poop_layout_focus_side(layout, POOP_DIRECTION_LEFT));
	assert_int_equal(poop_layout_focused(layout), 1);
	assert_true(poop_layout_focus_side(layout, POOP_DIRECTION_RIGHT));
	assert_int_equal(poop_layout_focused(layout), 3);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_focus_side, edge, a_window_can_have_several_sides) {
	const struct poop_rect root = area(0, 0, 400, 100);
	struct poop_layout *layout = create_three(root);
	assert_true(poop_layout_focus_side(layout, POOP_DIRECTION_DOWN));
	assert_int_equal(poop_layout_focused(layout), 3);
	assert_true(poop_layout_focus(layout, 1));
	assert_true(poop_layout_focus_side(layout, POOP_DIRECTION_DOWN));
	assert_int_equal(poop_layout_focused(layout), 1);
	assert_true(poop_layout_focus_side(layout, POOP_DIRECTION_UP));
	assert_int_equal(poop_layout_focused(layout), 1);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_focus_side, failure, an_empty_layout_has_no_sides) {
	const struct poop_rect root = area(0, 0, 400, 100);
	struct poop_layout *layout = create_layout();
	assert_false(poop_layout_focus_side(layout, POOP_DIRECTION_LEFT));
	open_in(layout, 1, root);
	assert_true(poop_layout_focus_side(layout, POOP_DIRECTION_LEFT));
	poop_layout_destroy(layout);
}

POOP_TEST(layout_merge, normal, keeps_both_arrangements) {
	const struct poop_rect root = area(0, 0, 400, 100);
	struct poop_layout *layout = create_layout();
	open_in(layout, 4, root);
	struct poop_layout *other = create_three(root);
	assert_true(poop_layout_merge(layout, other));
	assert_int_equal(poop_layout_count(other), 0);
	assert_int_equal(poop_layout_focused(other), 0);
	assert_int_equal(poop_layout_focused(layout), 4);
	expect_rects(layout, root,
		(const struct poop_window_rect[]){
			{.window = 4, .rect = {0, 0, 200, 100}},
			{.window = 1, .rect = {200, 0, 100, 100}},
			{.window = 2, .rect = {300, 0, 100, 50}},
			{.window = 3, .rect = {300, 50, 100, 50}}},
		4);
	poop_layout_destroy(other);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_merge, edge, one_of_them_may_be_empty) {
	const struct poop_rect root = area(0, 0, 400, 100);
	struct poop_layout *layout = create_layout();
	struct poop_layout *other = create_three(root);
	assert_true(poop_layout_merge(layout, other));
	assert_int_equal(poop_layout_focused(layout), 3);
	assert_true(poop_layout_merge(layout, other));
	assert_int_equal(poop_layout_focused(layout), 3);
	expect_rects(layout, root,
		(const struct poop_window_rect[]){
			{.window = 1, .rect = {0, 0, 200, 100}},
			{.window = 2, .rect = {200, 0, 200, 50}},
			{.window = 3, .rect = {200, 50, 200, 50}}},
		3);
	poop_layout_destroy(other);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_merge, failure, a_shortage_changes_nothing) {
	const struct poop_rect root = area(0, 0, 400, 100);
	struct poop_layout *layout = create_layout();
	open_in(layout, 4, root);
	struct poop_layout *other = create_three(root);
	fail_calloc = true;
	bool is_merged = poop_layout_merge(layout, other);
	bool has_failed = !fail_calloc;
	fail_calloc = false; // for the next test, if this one ends here
	assert_false(is_merged);
	assert_true(has_failed);
	assert_int_equal(poop_layout_count(layout), 1);
	assert_int_equal(poop_layout_count(other), 3);
	assert_int_equal(poop_layout_focused(other), 3);
	poop_layout_destroy(other);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_push, normal, moves_the_border_on_that_side) {
	const struct poop_rect root = area(0, 0, 200, 100);
	struct poop_layout *layout = create_three(root);
	assert_true(poop_layout_push(layout, POOP_DIRECTION_LEFT, 10));
	assert_true(poop_layout_push(layout, POOP_DIRECTION_UP, 5));
	expect_rects(layout, root,
		(const struct poop_window_rect[]){
			{.window = 1, .rect = {0, 0, 90, 100}},
			{.window = 2, .rect = {90, 0, 110, 45}},
			{.window = 3, .rect = {90, 45, 110, 55}}},
		3);
	poop_layout_destroy(layout);
}

// So the same key always moves things to the same side.
POOP_TEST(layout_push, edge, takes_the_other_border_at_the_edge) {
	const struct poop_rect root = area(0, 0, 200, 100);
	struct poop_layout *layout = create_three(root);
	assert_true(poop_layout_push(layout, POOP_DIRECTION_RIGHT, 10));
	assert_true(poop_layout_push(layout, POOP_DIRECTION_DOWN, 5));
	expect_rects(layout, root,
		(const struct poop_window_rect[]){
			{.window = 1, .rect = {0, 0, 110, 100}},
			{.window = 2, .rect = {110, 0, 90, 55}},
			{.window = 3, .rect = {110, 55, 90, 45}}},
		3);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_push, edge, does_not_turn_round_at_the_limit) {
	const struct poop_rect root = area(0, 0, 300, 100);
	struct poop_layout *layout = create_layout();
	add(layout, 1);
	add(layout, 2);
	add(layout, 3);
	assert_true(poop_layout_focus(layout, 2));
	(void)poop_layout_arrange(layout, root, NULL, 0);
	assert_true(poop_layout_push(layout, POOP_DIRECTION_RIGHT, 1000));
	assert_int_equal(rect_of(layout, 2, root).x, 100);
	assert_int_equal(rect_of(layout, 2, root).width, 185);
	assert_false(poop_layout_push(layout, POOP_DIRECTION_RIGHT, 10));
	assert_int_equal(rect_of(layout, 2, root).x, 100);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_push, failure, needs_a_neighbor) {
	const struct poop_rect root = area(0, 0, 200, 100);
	struct poop_layout *layout = create_layout();
	assert_false(poop_layout_push(layout, POOP_DIRECTION_LEFT, 10));
	add(layout, 1);
	(void)poop_layout_arrange(layout, root, NULL, 0);
	assert_false(poop_layout_push(layout, POOP_DIRECTION_LEFT, 10));
	add(layout, 2);
	(void)poop_layout_arrange(layout, root, NULL, 0);
	assert_false(poop_layout_push(layout, POOP_DIRECTION_UP, 10));
	assert_true(poop_layout_push(layout, POOP_DIRECTION_LEFT, 10));
	poop_layout_destroy(layout);
}

POOP_TEST(layout_resize, normal, moves_the_boundary) {
	struct poop_layout *layout = create_layout();
	add(layout, 1);
	add(layout, 2);
	expect_rects(layout, area(0, 0, 100, 100),
		(const struct poop_window_rect[]){
			{.window = 1, .rect = {0, 0, 50, 100}},
			{.window = 2, .rect = {50, 0, 50, 100}}},
		2);
	assert_true(poop_layout_focus(layout, 1));
	assert_true(poop_layout_resize(layout, POOP_DIRECTION_RIGHT, 10));
	expect_rects(layout, area(0, 0, 100, 100),
		(const struct poop_window_rect[]){
			{.window = 1, .rect = {0, 0, 60, 100}},
			{.window = 2, .rect = {60, 0, 40, 100}}},
		2);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_resize, edge, stops_at_the_minimum) {
	struct poop_layout *layout = create_layout();
	add(layout, 1);
	add(layout, 2);
	expect_rects(layout, area(0, 0, 100, 100),
		(const struct poop_window_rect[]){
			{.window = 1, .rect = {0, 0, 50, 100}},
			{.window = 2, .rect = {50, 0, 50, 100}}},
		2);
	assert_true(poop_layout_focus(layout, 1));
	for (int i = 0; i < 100; i++)
		if (!poop_layout_resize(layout, POOP_DIRECTION_RIGHT, 10))
			break;
	assert_false(poop_layout_resize(layout, POOP_DIRECTION_RIGHT, 10));
	struct poop_rect left = rect_of(layout, 1, area(0, 0, 100, 100));
	struct poop_rect right = rect_of(layout, 2, area(0, 0, 100, 100));
	assert_true(left.width > 0);
	assert_true(right.width > 0);
	assert_int_equal(left.width + right.width, 100);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_resize, edge, keeps_a_twentieth_of_the_container) {
	struct poop_layout *layout = create_layout();
	add(layout, 1);
	add(layout, 2);
	const struct poop_rect root = area(0, 0, 1000, 100);
	assert_int_equal(rect_of(layout, 2, root).width, 500);
	assert_true(poop_layout_resize(layout, POOP_DIRECTION_LEFT, 5000));
	assert_int_equal(rect_of(layout, 1, root).width, 50);
	assert_true(poop_layout_resize(layout, POOP_DIRECTION_LEFT, -5000));
	assert_int_equal(rect_of(layout, 2, root).width, 50);
	assert_false(poop_layout_resize(layout, POOP_DIRECTION_LEFT, -1));
	poop_layout_destroy(layout);
}

POOP_TEST(layout_resize, edge, works_after_many_windows_were_closed) {
	enum { COUNT = 20 };
	struct poop_layout *layout = create_layout();
	for (poop_window window = 1; window <= COUNT; window++)
		add(layout, window);
	for (poop_window window = 1; window <= COUNT - 2; window++)
		assert_true(poop_layout_remove(layout, window));
	const struct poop_rect root = area(0, 0, 1000, 100);
	assert_int_equal(rect_of(layout, COUNT, root).width, 500);
	assert_true(poop_layout_resize(layout, POOP_DIRECTION_LEFT, 100));
	assert_int_equal(rect_of(layout, COUNT, root).width, 600);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_resize, edge, moves_by_exactly_that_many_pixels) {
	for (int width = 300; width < 400; width++) {
		struct poop_layout *layout = create_layout();
		for (poop_window window = 1; window <= 3; window++)
			add(layout, window);
		assert_true(poop_layout_focus(layout, 2));
		const struct poop_rect root = area(0, 0, width, 100);
		int before = rect_of(layout, 2, root).width;
		int right = rect_of(layout, 3, root).width;
		for (int pixels = 1; pixels < 10; pixels++) {
			assert_true(
				poop_layout_resize(layout, POOP_DIRECTION_RIGHT, pixels));
			before += pixels;
			right -= pixels;
			assert_int_equal(rect_of(layout, 2, root).width, before);
			assert_int_equal(rect_of(layout, 3, root).width, right);
		}
		poop_layout_destroy(layout);
	}
}

POOP_TEST(layout_resize, edge, uses_the_nearest_split) {
	struct poop_layout *layout = create_layout();
	add(layout, 1);
	add(layout, 2);
	assert_true(poop_layout_focus(layout, 1));
	assert_true(poop_layout_split(layout, POOP_SPLIT_VERTICAL));
	add(layout, 3);
	expect_rects(layout, area(0, 0, 100, 100),
		(const struct poop_window_rect[]){{.window = 1, .rect = {0, 0, 50, 50}},
			{.window = 3, .rect = {0, 50, 50, 50}},
			{.window = 2, .rect = {50, 0, 50, 100}}},
		3);
	assert_true(poop_layout_focus(layout, 3));
	assert_true(poop_layout_resize(layout, POOP_DIRECTION_RIGHT, 10));
	struct poop_rect grown = rect_of(layout, 3, area(0, 0, 100, 100));
	assert_int_equal(grown.width, 60);
	assert_true(poop_layout_resize(layout, POOP_DIRECTION_UP, 10));
	grown = rect_of(layout, 3, area(0, 0, 100, 100));
	assert_int_equal(grown.height, 60);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_resize, edge, grows_towards_the_next_window) {
	struct poop_layout *layout = create_layout();
	assert_true(poop_layout_split(layout, POOP_SPLIT_VERTICAL));
	add(layout, 1);
	add(layout, 2);
	expect_rects(layout, area(0, 0, 100, 100),
		(const struct poop_window_rect[]){
			{.window = 1, .rect = {0, 0, 100, 50}},
			{.window = 2, .rect = {0, 50, 100, 50}}},
		2);
	assert_true(poop_layout_focus(layout, 1));
	assert_true(poop_layout_resize(layout, POOP_DIRECTION_DOWN, 10));
	expect_rects(layout, area(0, 0, 100, 100),
		(const struct poop_window_rect[]){
			{.window = 1, .rect = {0, 0, 100, 60}},
			{.window = 2, .rect = {0, 60, 100, 40}}},
		2);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_resize, failure, needs_a_neighbor) {
	struct poop_layout *layout = create_layout();
	add(layout, 1);
	expect_rects(layout, area(0, 0, 100, 100),
		(const struct poop_window_rect[]){
			{.window = 1, .rect = {0, 0, 100, 100}}},
		1);
	assert_false(poop_layout_resize(layout, POOP_DIRECTION_RIGHT, 10));
	assert_false(poop_layout_resize(layout, POOP_DIRECTION_DOWN, 10));
	poop_layout_destroy(layout);
}

POOP_TEST(layout_resize, failure, needs_an_arrangement) {
	struct poop_layout *layout = create_layout();
	add(layout, 1);
	add(layout, 2);
	assert_true(poop_layout_focus(layout, 1));
	assert_false(poop_layout_resize(layout, POOP_DIRECTION_RIGHT, 10));
	poop_layout_destroy(layout);
}

POOP_TEST(layout_arrange, normal, fills_the_root) {
	struct poop_layout *layout = create_layout();
	add(layout, 1);
	add(layout, 2);
	expect_rects(layout, area(10, 20, 100, 50),
		(const struct poop_window_rect[]){
			{.window = 1, .rect = {10, 20, 50, 50}},
			{.window = 2, .rect = {60, 20, 50, 50}}},
		2);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_arrange, edge, spreads_what_is_left_over) {
	struct poop_layout *layout = create_layout();
	add(layout, 1);
	add(layout, 2);
	add(layout, 3);
	expect_rects(layout, area(0, 0, 101, 100),
		(const struct poop_window_rect[]){
			{.window = 1, .rect = {0, 0, 34, 100}},
			{.window = 2, .rect = {34, 0, 33, 100}},
			{.window = 3, .rect = {67, 0, 34, 100}}},
		3);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_arrange, edge, writes_only_what_fits) {
	struct poop_layout *layout = create_layout();
	add(layout, 1);
	add(layout, 2);
	struct poop_window_rect one[1];
	assert_int_equal(
		poop_layout_arrange(layout, area(0, 0, 100, 100), one, 1), 2);
	assert_int_equal(one[0].window, 1);
	assert_int_equal(
		poop_layout_arrange(layout, area(0, 0, 100, 100), NULL, 0), 2);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_arrange, failure, an_empty_layout_arranges_nothing) {
	struct poop_layout *layout = create_layout();
	assert_int_equal(
		poop_layout_arrange(layout, area(0, 0, 100, 100), NULL, 0), 0);
	poop_layout_destroy(layout);
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(layout, normal, starts_empty),
		POOP_CASE(layout, edge, destroy_accepts_null),
		POOP_CASE(layout, failure, refuses_to_be_created_without_memory),
		POOP_CASE(layout_add, normal, the_first_window_fills_the_root),
		POOP_CASE(layout_add, normal, the_second_window_splits_side_by_side),
		POOP_CASE(layout_add, edge, each_window_gets_an_equal_share),
		POOP_CASE(layout_add, edge, none_of_many_windows_gets_lost),
		POOP_CASE(layout_add, edge, a_split_puts_the_next_window_below),
		POOP_CASE(layout_add, edge, a_split_nests_inside_another),
		POOP_CASE(layout_add, failure, refuses_a_window_that_is_already_there),
		POOP_CASE(layout_add, failure, keeps_the_tree_when_memory_runs_out),
		POOP_CASE(
			layout_remove, normal, the_others_get_its_space_and_the_focus),
		POOP_CASE(layout_remove, edge, keeps_the_focus_of_another_window),
		POOP_CASE(layout_remove, edge, focuses_the_previous_window_at_the_end),
		POOP_CASE(layout_remove, edge, leaves_no_trace_of_a_short_visit),
		POOP_CASE(layout_remove, edge, the_last_window_empties_the_layout),
		POOP_CASE(layout_remove, edge, the_focus_stays_in_the_container),
		POOP_CASE(layout_remove, edge, drops_a_container_without_children),
		POOP_CASE(layout_remove, failure, refuses_a_window_that_is_not_there),
		POOP_CASE(layout_focus, normal, gives_the_focus_to_a_window),
		POOP_CASE(layout_focus, edge, next_and_previous_wrap_around),
		POOP_CASE(layout_focus, failure, refuses_a_window_that_is_not_there),
		POOP_CASE(layout_focus, failure, an_empty_layout_has_nothing_to_focus),
		POOP_CASE(
			layout_focus_direction, normal, moves_to_the_window_on_the_right),
		POOP_CASE(layout_focus_direction, edge, returns_to_where_it_came_from),
		POOP_CASE(layout_focus_direction, edge, knows_windows_that_came_later),
		POOP_CASE(layout_focus_direction, failure, needs_an_arrangement),
		POOP_CASE(layout_split, normal, wraps_the_focused_window),
		POOP_CASE(layout_split, edge, before_the_first_window_sets_the_root),
		POOP_CASE(layout_split, edge, a_window_alone_needs_no_new_container),
		POOP_CASE(layout_split, failure, refuses_an_unknown_orientation),
		POOP_CASE(layout_open, normal, halves_the_longer_side),
		POOP_CASE(layout_open, edge, a_split_decides_once),
		POOP_CASE(layout_open, edge, a_split_before_the_first_window_counts),
		POOP_CASE(layout_open, edge, a_short_visit_changes_nothing),
		POOP_CASE(layout_open, failure, refuses_a_window_that_is_already_there),
		POOP_CASE(layout_open, failure, a_shortage_costs_only_the_split),
		POOP_CASE(layout_move, normal, changes_places_with_the_neighbor),
		POOP_CASE(layout_move, edge, takes_the_whole_side_at_the_edge),
		POOP_CASE(layout_move, edge, joins_the_others_at_the_edge),
		POOP_CASE(layout_move, edge, keeps_who_had_the_focus_before),
		POOP_CASE(layout_move, failure, refuses_where_it_can_not_go),
		POOP_CASE(layout_move, failure, keeps_the_tree_when_memory_runs_out),
		POOP_CASE(layout_find, normal, tells_where_a_window_is),
		POOP_CASE(layout_find, edge, knows_where_the_next_one_goes),
		POOP_CASE(layout_find, failure, refuses_a_window_that_is_not_there),
		POOP_CASE(layout_enter, normal, takes_the_outer_half_of_that_side),
		POOP_CASE(layout_enter, edge, may_find_nobody),
		POOP_CASE(layout_enter, failure, leaves_the_focus_if_it_can_not),
		POOP_CASE(layout_focus_side, normal, takes_the_last_one_there),
		POOP_CASE(layout_focus_side, edge, a_window_can_have_several_sides),
		POOP_CASE(layout_focus_side, failure, an_empty_layout_has_no_sides),
		POOP_CASE(layout_merge, normal, keeps_both_arrangements),
		POOP_CASE(layout_merge, edge, one_of_them_may_be_empty),
		POOP_CASE(layout_merge, failure, a_shortage_changes_nothing),
		POOP_CASE(layout_push, normal, moves_the_border_on_that_side),
		POOP_CASE(layout_push, edge, takes_the_other_border_at_the_edge),
		POOP_CASE(layout_push, edge, does_not_turn_round_at_the_limit),
		POOP_CASE(layout_push, failure, needs_a_neighbor),
		POOP_CASE(layout_resize, normal, moves_the_boundary),
		POOP_CASE(layout_resize, edge, stops_at_the_minimum),
		POOP_CASE(layout_resize, edge, keeps_a_twentieth_of_the_container),
		POOP_CASE(layout_resize, edge, works_after_many_windows_were_closed),
		POOP_CASE(layout_resize, edge, moves_by_exactly_that_many_pixels),
		POOP_CASE(layout_resize, edge, uses_the_nearest_split),
		POOP_CASE(layout_resize, edge, grows_towards_the_next_window),
		POOP_CASE(layout_resize, failure, needs_a_neighbor),
		POOP_CASE(layout_resize, failure, needs_an_arrangement),
		POOP_CASE(layout_arrange, normal, fills_the_root),
		POOP_CASE(layout_arrange, edge, spreads_what_is_left_over),
		POOP_CASE(layout_arrange, edge, writes_only_what_fits),
		POOP_CASE(layout_arrange, failure, an_empty_layout_arranges_nothing),
	};
	return POOP_RUN(cases);
}

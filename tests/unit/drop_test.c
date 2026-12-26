// What the layout does when tiles are moved with the mouse.
#include "poop_test.h"

#include "poopwm/core/layout.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { WIDTH = 300, HEIGHT = 100 };

// The linker routes calloc here, so that a test can run out of memory.
static int calls_left = -1; // until it fails once, or -1 for never

// NOLINTBEGIN(bugprone-reserved-identifier): ld --wrap dictates these names
void *__real_calloc(size_t count, size_t size);
void *__wrap_calloc(size_t count, size_t size);
void *__wrap_calloc(size_t count, size_t size) {
	bool fails = calls_left == 0;
	if (calls_left >= 0)
		calls_left--;
	return fails ? NULL : __real_calloc(count, size);
}
// NOLINTEND(bugprone-reserved-identifier): ld --wrap dictates these names

static struct poop_layout *layout;

// Without windows, but with a place.
static struct poop_layout *create_layout(void) {
	struct poop_layout *created = poop_layout_create();
	assert_non_null(created);
	const struct poop_rect root = {0, 0, WIDTH, HEIGHT};
	assert_int_equal(poop_layout_arrange(created, root, NULL, 0), 0);
	return created;
}

// Three windows beside each other, each 100 pixels wide. The last one has the
// focus.
static void set_up(void) {
	calls_left = -1;
	layout = create_layout();
	for (poop_window window = 1; window <= 3; window++)
		assert_true(poop_layout_add(layout, window));
}

static void expect_in(const struct poop_layout *one, poop_window window, int x,
	int y, int width, int height) {
	struct poop_rect place = {0, 0, 0, 0};
	assert_true(poop_layout_find(one, window, &place));
	assert_int_equal(place.x, x);
	assert_int_equal(place.y, y);
	assert_int_equal(place.width, width);
	assert_int_equal(place.height, height);
}

static void expect(poop_window window, int x, int y, int width, int height) {
	expect_in(layout, window, x, y, width, height);
}

static void expect_unchanged(void) {
	assert_int_equal(poop_layout_count(layout), 3);
	assert_int_equal(poop_layout_focused(layout), 3);
	expect(1, 0, 0, 100, HEIGHT);
	expect(2, 100, 0, 100, HEIGHT);
	expect(3, 200, 0, 100, HEIGHT);
}

POOP_TEST(layout_at, normal, finds_the_window_at_a_point) {
	set_up();
	assert_int_equal(poop_layout_at(layout, 50, 50), 1);
	assert_int_equal(poop_layout_at(layout, 150, 0), 2);
	assert_int_equal(poop_layout_at(layout, 299, 99), 3);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_at, edge, each_pixel_belongs_to_one) {
	set_up();
	assert_int_equal(poop_layout_at(layout, 99, 0), 1);
	assert_int_equal(poop_layout_at(layout, 100, 0), 2);
	assert_true(poop_layout_split(layout, POOP_SPLIT_VERTICAL));
	assert_true(poop_layout_add(layout, 4));
	assert_int_equal(poop_layout_at(layout, 200, 49), 3);
	assert_int_equal(poop_layout_at(layout, 200, 50), 4);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_at, failure, there_is_none_outside) {
	set_up();
	assert_int_equal(poop_layout_at(layout, 0, 0), 1);
	assert_int_equal(poop_layout_at(layout, -1, 0), 0);
	assert_int_equal(poop_layout_at(layout, 0, -1), 0);
	assert_int_equal(poop_layout_at(layout, WIDTH, 0), 0);
	assert_int_equal(poop_layout_at(layout, 0, HEIGHT), 0);
	poop_layout_destroy(layout);
	layout = create_layout();
	assert_int_equal(poop_layout_at(layout, 0, 0), 0);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_copy, normal, has_the_same_windows) {
	set_up();
	assert_true(poop_layout_split(layout, POOP_SPLIT_VERTICAL));
	assert_true(poop_layout_add(layout, 4));
	assert_true(poop_layout_focus(layout, 2));
	struct poop_layout *copy = poop_layout_copy(layout);
	assert_non_null(copy);
	assert_int_equal(poop_layout_count(copy), 4);
	assert_int_equal(poop_layout_focused(copy), 2);
	expect_in(copy, 1, 0, 0, 100, HEIGHT);
	expect_in(copy, 2, 100, 0, 100, HEIGHT);
	expect_in(copy, 3, 200, 0, 100, 50);
	expect_in(copy, 4, 200, 50, 100, 50);
	// The one that had the focus before gets it back there, too.
	assert_true(poop_layout_remove(copy, 2));
	assert_int_equal(poop_layout_focused(copy), 4);
	poop_layout_destroy(copy);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_copy, edge, each_goes_its_own_way) {
	set_up();
	struct poop_layout *copy = poop_layout_copy(layout);
	assert_non_null(copy);
	assert_true(poop_layout_remove(copy, 1));
	assert_true(poop_layout_add(copy, 5));
	expect_unchanged();
	poop_layout_destroy(layout);
	expect_in(copy, 2, 0, 0, 100, HEIGHT);
	poop_layout_destroy(copy);
}

POOP_TEST(layout_copy, edge, nothing_can_be_copied) {
	calls_left = -1;
	layout = create_layout();
	struct poop_layout *copy = poop_layout_copy(layout);
	assert_non_null(copy);
	assert_int_equal(poop_layout_count(copy), 0);
	assert_int_equal(poop_layout_focused(copy), 0);
	assert_true(poop_layout_add(copy, 1));
	expect_in(copy, 1, 0, 0, WIDTH, HEIGHT);
	poop_layout_destroy(copy);
	poop_layout_destroy(layout);
}

POOP_TEST(layout_copy, failure, needs_memory_for_all_of_it) {
	set_up();
	assert_true(poop_layout_split(layout, POOP_SPLIT_VERTICAL));
	assert_true(poop_layout_add(layout, 4));
	struct poop_layout *copy = NULL;
	int failures = 0;
	for (; failures < 10 && copy == NULL; failures++) {
		calls_left = failures;
		copy = poop_layout_copy(layout);
	}
	calls_left = -1;
	assert_non_null(copy);
	assert_int_equal(failures, 7); // the layout, a container and 4 windows
	assert_int_equal(poop_layout_count(copy), 4);
	poop_layout_destroy(copy);
	poop_layout_destroy(layout);
}

POOP_TEST(put_beside, normal, takes_half_of_the_other_one) {
	set_up();
	assert_true(poop_layout_put_beside(layout, 3, 1, POOP_DIRECTION_RIGHT));
	assert_int_equal(poop_layout_count(layout), 3);
	expect(1, 0, 0, 75, HEIGHT);
	expect(3, 75, 0, 75, HEIGHT);
	expect(2, 150, 0, 150, HEIGHT);
	poop_layout_destroy(layout);
}

POOP_TEST(put_beside, normal, a_new_one_on_each_side) {
	static const struct {
		enum poop_direction side;
		struct poop_rect new_one;
		struct poop_rect other;
	} cases[] = {
		{POOP_DIRECTION_LEFT, {100, 0, 50, 100}, {150, 0, 50, 100}},
		{POOP_DIRECTION_RIGHT, {150, 0, 50, 100}, {100, 0, 50, 100}},
		{POOP_DIRECTION_UP, {100, 0, 100, 50}, {100, 50, 100, 50}},
		{POOP_DIRECTION_DOWN, {100, 50, 100, 50}, {100, 0, 100, 50}},
	};
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		const struct poop_rect *new_one = &cases[i].new_one;
		const struct poop_rect *other = &cases[i].other;
		set_up();
		assert_true(poop_layout_put_beside(layout, 4, 2, cases[i].side));
		assert_int_equal(poop_layout_focused(layout), 4);
		expect(4, new_one->x, new_one->y, new_one->width, new_one->height);
		expect(2, other->x, other->y, other->width, other->height);
		expect(1, 0, 0, 100, HEIGHT);
		expect(3, 200, 0, 100, HEIGHT);
		assert_true(poop_layout_remove(layout, 4));
		expect(2, 100, 0, 100, HEIGHT);
		poop_layout_destroy(layout);
	}
}

POOP_TEST(put_beside, edge, its_neighbor_gets_its_space_first) {
	calls_left = -1;
	layout = create_layout();
	assert_true(poop_layout_add(layout, 1));
	assert_true(poop_layout_add(layout, 2));
	assert_true(poop_layout_put_beside(layout, 1, 2, POOP_DIRECTION_RIGHT));
	expect(2, 0, 0, 150, HEIGHT);
	expect(1, 150, 0, 150, HEIGHT);
	assert_int_equal(poop_layout_focused(layout), 1);
	assert_true(poop_layout_put_beside(layout, 1, 2, POOP_DIRECTION_UP));
	expect(1, 0, 0, WIDTH, 50);
	expect(2, 0, 50, WIDTH, 50);
	poop_layout_destroy(layout);
}

// Their container is gone afterwards, so that new windows join the others.
POOP_TEST(put_beside, edge, leaves_no_container_behind) {
	set_up();
	assert_true(poop_layout_put_beside(layout, 3, 2, POOP_DIRECTION_DOWN));
	expect(1, 0, 0, 150, HEIGHT);
	expect(2, 150, 0, 150, 50);
	expect(3, 150, 50, 150, 50);
	assert_true(poop_layout_put_beside(layout, 3, 1, POOP_DIRECTION_UP));
	expect(3, 0, 0, 150, 50);
	expect(1, 0, 50, 150, 50);
	expect(2, 150, 0, 150, HEIGHT);
	assert_true(poop_layout_focus(layout, 2));
	assert_true(poop_layout_add(layout, 4));
	expect(2, 100, 0, 100, HEIGHT);
	expect(4, 200, 0, 100, HEIGHT);
	poop_layout_destroy(layout);
}

POOP_TEST(put_beside, failure, needs_another_window) {
	set_up();
	assert_false(poop_layout_put_beside(layout, 3, 3, POOP_DIRECTION_LEFT));
	assert_false(poop_layout_put_beside(layout, 3, 9, POOP_DIRECTION_LEFT));
	assert_false(poop_layout_put_beside(layout, 3, 0, POOP_DIRECTION_LEFT));
	assert_false(poop_layout_put_beside(layout, 0, 1, POOP_DIRECTION_LEFT));
	expect_unchanged();
	assert_true(poop_layout_put_beside(layout, 3, 1, POOP_DIRECTION_LEFT));
	poop_layout_destroy(layout);
}

POOP_TEST(put_beside, failure, without_memory_nothing_changes) {
	set_up();
	int failures = 0;
	for (poop_window window = 3; window <= 4; window++) {
		calls_left = 0;
		while (
			!poop_layout_put_beside(layout, window, 1, POOP_DIRECTION_LEFT)) {
			assert_int_in_range(++failures, 1, 3);
			expect_unchanged();
			calls_left = failures;
		}
		calls_left = -1;
		poop_layout_destroy(layout);
		set_up();
		failures = 0;
	}
	poop_layout_destroy(layout);
}

POOP_TEST(swap, normal, two_windows_trade_places) {
	set_up();
	assert_true(poop_layout_resize(layout, POOP_DIRECTION_LEFT, 40));
	assert_true(poop_layout_swap(layout, 1, layout, 3));
	expect(3, 0, 0, 100, HEIGHT);
	expect(2, 100, 0, 60, HEIGHT);
	expect(1, 160, 0, 140, HEIGHT);
	poop_layout_destroy(layout);
}

POOP_TEST(swap, edge, the_focus_goes_along) {
	set_up();
	assert_true(poop_layout_swap(layout, 3, layout, 1));
	assert_int_equal(poop_layout_focused(layout), 3);
	assert_true(poop_layout_swap(layout, 2, layout, 1));
	assert_int_equal(poop_layout_focused(layout), 3);
	assert_true(poop_layout_remove(layout, 3));
	assert_int_equal(poop_layout_focused(layout), 2);
	poop_layout_destroy(layout);
}

POOP_TEST(swap, edge, also_between_two_layouts) {
	set_up();
	struct poop_layout *other = create_layout();
	assert_true(poop_layout_add(other, 8));
	assert_true(poop_layout_add(other, 9));
	assert_true(poop_layout_swap(layout, 1, other, 9));
	expect(9, 0, 0, 100, HEIGHT);
	expect_in(other, 1, 150, 0, 150, HEIGHT);
	assert_int_equal(poop_layout_focused(layout), 3);
	assert_int_equal(poop_layout_focused(other), 1);
	assert_int_equal(poop_layout_count(layout), 3);
	assert_int_equal(poop_layout_count(other), 2);
	poop_layout_destroy(other);
	poop_layout_destroy(layout);
}

POOP_TEST(swap, failure, needs_two_windows) {
	set_up();
	assert_false(poop_layout_swap(layout, 1, layout, 1));
	assert_false(poop_layout_swap(layout, 1, layout, 9));
	assert_false(poop_layout_swap(layout, 9, layout, 1));
	assert_false(poop_layout_swap(layout, 0, layout, 1));
	assert_false(poop_layout_swap(layout, 1, layout, 0));
	expect_unchanged();
	assert_true(poop_layout_swap(layout, 1, layout, 2));
	poop_layout_destroy(layout);
}

POOP_TEST(set_border, normal, goes_to_a_position) {
	set_up();
	assert_true(poop_layout_has_border(layout, 2, POOP_DIRECTION_RIGHT));
	assert_true(poop_layout_set_border(layout, 2, POOP_DIRECTION_RIGHT, 230));
	expect(1, 0, 0, 100, HEIGHT);
	expect(2, 100, 0, 130, HEIGHT);
	expect(3, 230, 0, 70, HEIGHT);
	assert_true(poop_layout_has_border(layout, 2, POOP_DIRECTION_LEFT));
	assert_true(poop_layout_set_border(layout, 2, POOP_DIRECTION_LEFT, 50));
	expect(1, 0, 0, 50, HEIGHT);
	expect(2, 50, 0, 180, HEIGHT);
	assert_int_equal(poop_layout_focused(layout), 3);
	assert_false(poop_layout_set_border(layout, 2, POOP_DIRECTION_LEFT, 50));
	poop_layout_destroy(layout);
}

POOP_TEST(set_border, edge, a_twentieth_stays_on_both_sides) {
	set_up();
	assert_true(poop_layout_set_border(layout, 2, POOP_DIRECTION_RIGHT, 1000));
	expect(2, 100, 0, 185, HEIGHT);
	expect(3, 285, 0, 15, HEIGHT);
	assert_true(poop_layout_set_border(layout, 2, POOP_DIRECTION_RIGHT, -1000));
	expect(2, 100, 0, 15, HEIGHT);
	expect(3, 115, 0, 185, HEIGHT);
	poop_layout_destroy(layout);
}

POOP_TEST(set_border, edge, others_that_share_it_go_along) {
	set_up();
	assert_true(poop_layout_split(layout, POOP_SPLIT_VERTICAL));
	assert_true(poop_layout_add(layout, 4));
	assert_true(poop_layout_has_border(layout, 4, POOP_DIRECTION_UP));
	assert_true(poop_layout_has_border(layout, 4, POOP_DIRECTION_LEFT));
	assert_true(poop_layout_set_border(layout, 4, POOP_DIRECTION_LEFT, 180));
	expect(2, 100, 0, 80, HEIGHT);
	expect(3, 180, 0, 120, 50);
	expect(4, 180, 50, 120, 50);
	poop_layout_destroy(layout);
}

POOP_TEST(set_border, failure, there_is_none_at_the_edge) {
	set_up();
	assert_true(poop_layout_has_border(layout, 1, POOP_DIRECTION_RIGHT));
	assert_false(poop_layout_has_border(layout, 1, POOP_DIRECTION_LEFT));
	assert_false(poop_layout_has_border(layout, 1, POOP_DIRECTION_UP));
	assert_false(poop_layout_has_border(layout, 3, POOP_DIRECTION_RIGHT));
	assert_false(poop_layout_has_border(layout, 9, POOP_DIRECTION_RIGHT));
	assert_false(poop_layout_has_border(layout, 0, POOP_DIRECTION_RIGHT));
	assert_false(poop_layout_set_border(layout, 1, POOP_DIRECTION_LEFT, 50));
	assert_false(poop_layout_set_border(layout, 9, POOP_DIRECTION_LEFT, 50));
	expect_unchanged();
	poop_layout_destroy(layout);
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(layout_at, normal, finds_the_window_at_a_point),
		POOP_CASE(layout_at, edge, each_pixel_belongs_to_one),
		POOP_CASE(layout_at, failure, there_is_none_outside),
		POOP_CASE(layout_copy, normal, has_the_same_windows),
		POOP_CASE(layout_copy, edge, each_goes_its_own_way),
		POOP_CASE(layout_copy, edge, nothing_can_be_copied),
		POOP_CASE(layout_copy, failure, needs_memory_for_all_of_it),
		POOP_CASE(put_beside, normal, takes_half_of_the_other_one),
		POOP_CASE(put_beside, normal, a_new_one_on_each_side),
		POOP_CASE(put_beside, edge, its_neighbor_gets_its_space_first),
		POOP_CASE(put_beside, edge, leaves_no_container_behind),
		POOP_CASE(put_beside, failure, needs_another_window),
		POOP_CASE(put_beside, failure, without_memory_nothing_changes),
		POOP_CASE(swap, normal, two_windows_trade_places),
		POOP_CASE(swap, edge, the_focus_goes_along),
		POOP_CASE(swap, edge, also_between_two_layouts),
		POOP_CASE(swap, failure, needs_two_windows),
		POOP_CASE(set_border, normal, goes_to_a_position),
		POOP_CASE(set_border, edge, a_twentieth_stays_on_both_sides),
		POOP_CASE(set_border, edge, others_that_share_it_go_along),
		POOP_CASE(set_border, failure, there_is_none_at_the_edge),
	};
	return POOP_RUN(cases);
}

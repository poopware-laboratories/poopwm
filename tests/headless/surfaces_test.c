// Areas of one color, transparency, and when a picture was visible.
#include "app.h"
#include "extras.h"
#include "poop_test.h"
#include "stage.h"

#include <wlr/types/wlr_output.h>

#include <alpha-modifier-v1-client-protocol.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

enum {
	RED = 0xcc2222,
	GREEN = 0x22cc22,
	WIDTH = 196, // of a window that has the monitor for itself
	HEIGHT = 96,
};

static struct poop_stage stage;
static struct wlr_output *monitor;
static struct poop_app app;
static struct poop_app_window window;
static uint32_t empty; // the color behind a window

// NOLINTBEGIN(bugprone-reserved-identifier): ld --wrap dictates these names
void *__real_calloc(size_t count, size_t size);
void *__wrap_calloc(size_t count, size_t size);
void *__wrap_calloc(size_t count, size_t size) {
	return __real_calloc(count, size);
}
// NOLINTEND(bugprone-reserved-identifier): ld --wrap dictates these names

static uint32_t look_at(int x, int y) {
	return poop_stage_color(&stage, monitor, x, y);
}

static void log_in(void) {
	poop_stage_open(&stage);
	monitor = poop_stage_add_monitor(&stage, 200, 100);
	poop_app_start(&app, stage.display);
	poop_app_open(&app, &window, RED);
	assert_int_equal(window.width, WIDTH);
	assert_int_equal(window.height, HEIGHT);
	poop_app_draw(&window, 10, 10);
	empty = look_at(100, 50);
	assert_int_not_equal(empty, RED);
	poop_app_draw(&window, WIDTH, HEIGHT);
	assert_int_equal(look_at(100, 50), RED);
}

static void log_out(void) {
	poop_app_stop(&app);
	poop_stage_close(&stage);
}

// Each part of the color is in the middle of the others, give or take one.
static void assert_is_between(uint32_t color, uint32_t one, uint32_t other) {
	for (unsigned shift = 0; shift < 24; shift += 8) {
		int part = (int)(color >> shift & 0xffU);
		int sum = (int)(one >> shift & 0xffU) + (int)(other >> shift & 0xffU);
		assert_int_in_range(part, sum / 2 - 1, sum / 2 + 1);
	}
}

POOP_TEST(color_area, normal, it_fills_the_window) {
	log_in();
	poop_app_fill(&window, WIDTH, HEIGHT, GREEN, 1);
	assert_int_equal(look_at(2, 2), GREEN);
	assert_int_equal(look_at(100, 50), GREEN);
	assert_int_equal(look_at(197, 97), GREEN);
	log_out();
}

POOP_TEST(color_area, edge, it_can_be_see_through) {
	log_in();
	poop_app_close(&window);
	poop_app_prepare(&app, &window);
	poop_app_fill(&window, WIDTH, HEIGHT, GREEN, 0.5);
	assert_is_between(look_at(100, 50), GREEN, empty);
	poop_app_fill(&window, WIDTH, HEIGHT, GREEN, 0);
	assert_int_equal(look_at(100, 50), empty);
	log_out();
}

// Also if it has been see-through before.
POOP_TEST(color_area, edge, it_can_fade) {
	log_in();
	struct wp_alpha_modifier_surface_v1 *opacity =
		poop_app_watch_opacity(&window);
	poop_app_fill(&window, WIDTH, HEIGHT, GREEN, 1);
	wp_alpha_modifier_surface_v1_set_multiplier(opacity, UINT32_MAX / 2);
	poop_app_fill(&window, WIDTH, HEIGHT, GREEN, 1);
	uint32_t half = look_at(100, 50);
	assert_is_between(half, GREEN, empty);
	poop_app_fill(&window, WIDTH, HEIGHT, GREEN, 0.5);
	assert_is_between(look_at(100, 50), half, empty);
	wp_alpha_modifier_surface_v1_destroy(opacity);
	log_out();
}

POOP_TEST(color_area, failure, without_a_size_it_is_only_a_dot) {
	log_in();
	poop_app_fill(&window, -1, -1, GREEN, 1); // -1 stands for no size
	assert_false(app.is_broken);
	assert_int_equal(look_at(2, 2), GREEN);
	assert_int_equal(look_at(3, 2), empty);
	assert_int_equal(look_at(100, 50), empty);
	log_out();
}

POOP_TEST(transparency, normal, a_window_can_fade) {
	log_in();
	struct wp_alpha_modifier_surface_v1 *opacity =
		poop_app_watch_opacity(&window);
	wp_alpha_modifier_surface_v1_set_multiplier(opacity, UINT32_MAX / 2);
	poop_app_draw(&window, WIDTH, HEIGHT);
	assert_is_between(look_at(100, 50), RED, empty);
	wp_alpha_modifier_surface_v1_set_multiplier(opacity, 0);
	poop_app_draw(&window, WIDTH, HEIGHT);
	assert_int_equal(look_at(100, 50), empty);
	wp_alpha_modifier_surface_v1_destroy(opacity);
	log_out();
}

// Like everything else about a picture.
POOP_TEST(transparency, edge, it_changes_with_the_next_picture) {
	log_in();
	struct wp_alpha_modifier_surface_v1 *opacity =
		poop_app_watch_opacity(&window);
	wp_alpha_modifier_surface_v1_set_multiplier(opacity, 0);
	poop_app_sync(&app);
	assert_int_equal(look_at(100, 50), RED);
	poop_app_draw(&window, WIDTH, HEIGHT);
	assert_int_equal(look_at(100, 50), empty);
	wp_alpha_modifier_surface_v1_destroy(opacity);
	poop_app_draw(&window, WIDTH, HEIGHT);
	assert_int_equal(look_at(100, 50), RED);
	log_out();
}

// The window has the same size all the time, but no longer hides what is there.
POOP_TEST(transparency, edge, what_is_below_appears) {
	log_in();
	poop_app_fill(&window, WIDTH, HEIGHT, GREEN, 0.5);
	assert_is_between(look_at(100, 50), GREEN, empty);
	poop_app_fill(&window, WIDTH, HEIGHT, GREEN, 1);
	assert_int_equal(look_at(100, 50), GREEN);
	poop_app_fill(&window, WIDTH, HEIGHT, GREEN, 0);
	assert_int_equal(look_at(100, 50), empty);
	log_out();
}

POOP_TEST(transparency, failure, asking_twice_ends_only_the_app) {
	log_in();
	struct poop_app other;
	poop_app_start(&other, stage.display);
	struct wp_alpha_modifier_surface_v1 *opacity =
		poop_app_watch_opacity(&window);
	poop_app_sync(&app);
	assert_false(app.is_broken);
	struct wp_alpha_modifier_surface_v1 *again =
		poop_app_watch_opacity(&window);
	poop_app_sync(&app);
	assert_true(app.is_broken);
	poop_app_sync(&other);
	assert_false(other.is_broken);
	wp_alpha_modifier_surface_v1_destroy(again);
	wp_alpha_modifier_surface_v1_destroy(opacity);
	poop_app_stop(&other);
	log_out();
}

static uint64_t read_clock(void) {
	struct timespec now;
	assert_int_equal(clock_gettime(CLOCK_MONOTONIC, &now), 0);
	return (uint64_t)now.tv_sec * 1000000000U + (uint64_t)now.tv_nsec;
}

POOP_TEST(showing, normal, an_app_learns_when_it_was_visible) {
	log_in();
	assert_int_equal(app.extras.clock, CLOCK_MONOTONIC);
	uint64_t before = read_clock();
	struct poop_showing showing;
	poop_app_draw_and_watch(&window, &showing);
	assert_int_equal(showing.shown, 0);
	poop_stage_draw(&stage);
	poop_app_sync(&app);
	assert_int_equal(showing.shown, 1);
	assert_int_equal(showing.discarded, 0);
	assert_uint_in_range(showing.nanoseconds, before, read_clock());
	log_out();
}

POOP_TEST(showing, edge, only_the_newest_picture_counts) {
	log_in();
	struct poop_showing first;
	struct poop_showing second;
	poop_app_draw_and_watch(&window, &first);
	poop_app_draw_and_watch(&window, &second);
	poop_stage_draw(&stage);
	poop_app_sync(&app);
	assert_int_equal(first.shown, 0);
	assert_int_equal(first.discarded, 1);
	assert_int_equal(second.shown, 1);
	assert_int_equal(second.discarded, 0);
	log_out();
}

POOP_TEST(showing, failure, nobody_sees_it_without_a_monitor) {
	log_in();
	wlr_output_destroy(monitor);
	struct poop_showing showing;
	poop_app_draw_and_watch(&window, &showing);
	poop_stage_draw(&stage);
	poop_app_sync(&app);
	assert_int_equal(showing.shown, 0);
	poop_app_hide(&window);
	assert_int_equal(showing.shown, 0);
	assert_int_equal(showing.discarded, 1);
	log_out();
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(color_area, normal, it_fills_the_window),
		POOP_CASE(color_area, edge, it_can_be_see_through),
		POOP_CASE(color_area, edge, it_can_fade),
		POOP_CASE(color_area, failure, without_a_size_it_is_only_a_dot),
		POOP_CASE(transparency, normal, a_window_can_fade),
		POOP_CASE(transparency, edge, it_changes_with_the_next_picture),
		POOP_CASE(transparency, edge, what_is_below_appears),
		POOP_CASE(transparency, failure, asking_twice_ends_only_the_app),
		POOP_CASE(showing, normal, an_app_learns_when_it_was_visible),
		POOP_CASE(showing, edge, only_the_newest_picture_counts),
		POOP_CASE(showing, failure, nobody_sees_it_without_a_monitor),
	};
	return POOP_RUN(cases);
}

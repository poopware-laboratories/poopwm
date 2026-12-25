// Apps that draw in another size than they are shown in, and cursors from the
// theme.
#include "scaling.h"

#include "app.h"
#include "devices.h"
#include "poop_test.h"
#include "stage.h"

#include "poopwm/platform/surfaces.h"

#include <wayland-server-core.h>
#include <wlr/types/wlr_output.h>

#include <cursor-shape-v1-client-protocol.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
	RED = 0xcc2222,
	GREEN = 0x22cc22,
	BLACK = 0,
	ONE_AND_A_HALF = POOP_SCALE_ONE * 3 / 2,
	// How wide the cursors are that wlroots has built in.
	USUAL_WIDTH = 10,
	TEXT_WIDTH = 9,
	HAND_WIDTH = 13,
};

static struct poop_stage stage;
static struct wlr_output *monitor;
static struct poop_app app;
static struct poop_app_window window;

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

static void log_in(void) {
	poop_stage_open(&stage);
	monitor = poop_stage_add_monitor(&stage, 300, 150);
	poop_plug_keyboard(stage.backend, 0);
	poop_plug_mouse(stage.backend, 0);
	poop_app_start(&app, stage.display);
	assert_non_null(app.scaling.viewporter);
	assert_non_null(app.scaling.scales);
	assert_non_null(app.scaling.shapes);
}

static void log_out(void) {
	poop_app_stop(&app);
	poop_stage_close(&stage);
}

static void move_to(int x, int y) {
	poop_move_mouse_home(0);
	poop_move_mouse(0, x, y);
	poop_end_frame(0);
	poop_app_sync(&app);
}

// The border is 3 pixels wide there.
POOP_TEST(scale, normal, the_first_picture_is_sharp) {
	log_in();
	poop_stage_scale_monitor(monitor, 1.5F);
	poop_app_prepare(&app, &window);
	assert_int_equal(window.scaling.scale, ONE_AND_A_HALF);
	assert_int_equal(window.scaling.whole_scale, 2);
	assert_int_equal(window.width, 196);
	assert_int_equal(window.height, 96);
	window.color = RED;
	poop_app_draw_columns(&window, 196, 96, 294, 144);
	assert_int_equal(poop_stage_color(&stage, monitor, 3, 3), RED);
	assert_int_equal(poop_stage_color(&stage, monitor, 4, 3), BLACK);
	assert_int_equal(poop_stage_color(&stage, monitor, 149, 75), RED);
	assert_int_equal(poop_stage_color(&stage, monitor, 150, 75), BLACK);
	assert_int_equal(poop_stage_color(&stage, monitor, 296, 146), BLACK);
	log_out();
}

POOP_TEST(scale, edge, each_monitor_has_its_own) {
	log_in();
	struct wlr_output *second = poop_stage_add_monitor(&stage, 400, 200);
	poop_stage_scale_monitor(second, 2);
	poop_app_open(&app, &window, RED);
	assert_int_equal(window.scaling.scale, POOP_SCALE_ONE);
	poop_press(0, KEY_LEFTMETA);
	poop_press(0, KEY_LEFTSHIFT);
	poop_tap(0, KEY_L);
	poop_release(0, KEY_LEFTSHIFT);
	poop_release(0, KEY_LEFTMETA);
	poop_app_sync(&app);
	assert_int_equal(window.scaling.scale, 2 * POOP_SCALE_ONE);
	assert_int_equal(window.scaling.whole_scale, 2);
	log_out();
}

POOP_TEST(scale, edge, menus_have_it_too) {
	log_in();
	poop_stage_scale_monitor(monitor, 1.5F);
	poop_app_open(&app, &window, RED);
	struct poop_app_window menu;
	poop_app_open_menu(&window, &menu, 10, 10, 20, 20, false);
	assert_int_equal(menu.scaling.first_scale, ONE_AND_A_HALF);
	log_out();
}

// It waits until there is one.
POOP_TEST(scale, failure, there_may_be_no_monitor) {
	log_in();
	wlr_output_destroy(monitor);
	poop_app_open(&app, &window, RED);
	struct poop_app_window menu;
	poop_app_open_menu(&window, &menu, 10, 10, 20, 20, false);
	assert_int_equal(window.scaling.scale, 0);
	assert_int_equal(menu.scaling.scale, 0);
	monitor = poop_stage_add_monitor(&stage, 200, 100);
	poop_stage_scale_monitor(monitor, 2);
	poop_app_sync(&app);
	assert_int_equal(window.scaling.scale, 2 * POOP_SCALE_ONE);
	log_out();
}

POOP_TEST(picture_size, normal, a_small_one_fills_the_window) {
	log_in();
	poop_app_open(&app, &window, GREEN);
	poop_app_draw_columns(&window, 296, 146, 2, 1);
	assert_int_equal(poop_stage_color(&stage, monitor, 20, 75), GREEN);
	assert_int_equal(poop_stage_color(&stage, monitor, 280, 140), BLACK);
	log_out();
}

// For example to scroll without drawing.
POOP_TEST(picture_size, edge, a_part_can_be_enough) {
	log_in();
	poop_app_open(&app, &window, GREEN);
	poop_app_draw_columns(&window, 296, 146, 4, 1);
	poop_app_crop(&window, 1, 0, 1, 1);
	assert_int_equal(poop_stage_color(&stage, monitor, 150, 75), BLACK);
	poop_app_crop(&window, 2, 0, 1, 1);
	assert_int_equal(poop_stage_color(&stage, monitor, 150, 75), GREEN);
	log_out();
}

POOP_TEST(picture_size, failure, a_part_that_is_not_there_ends_only_the_app) {
	log_in();
	struct poop_app other;
	struct poop_app_window neighbor;
	poop_app_start(&other, stage.display);
	poop_app_open(&other, &neighbor, RED);
	poop_app_open(&app, &window, GREEN);
	poop_app_draw_columns(&window, 146, 146, 4, 1);
	assert_false(app.is_broken);
	poop_app_crop(&window, 4, 0, 1, 1);
	assert_true(app.is_broken);
	poop_app_sync(&other);
	assert_false(other.is_broken);
	assert_int_equal(neighbor.width, 296); // it has all the space again
	poop_app_stop(&other);
	log_out();
}

POOP_TEST(picture_size, failure, a_shortage_is_noticed) {
	log_in();
	int shortages = 0;
	bool has_worked = false;
	while (!has_worked && shortages < 100) {
		struct wl_display *display = wl_display_create();
		assert_non_null(display);
		calls_until_failure = shortages + 1;
		bool has_offered = poop_surfaces_offer(
			display, stage.backend, stage.renderer, stage.scene);
		has_worked = calls_until_failure > 0;
		calls_until_failure = 0;
		assert_int_equal(has_offered, has_worked);
		wl_display_destroy(display);
		if (!has_worked)
			shortages++;
	}
	assert_int_in_range(shortages, 4, 99);
	log_out();
}

POOP_TEST(theme_cursor, normal, an_app_chooses_one) {
	log_in();
	poop_app_open(&app, &window, RED);
	move_to(100, 100);
	assert_int_equal(poop_stage_cursor_width(monitor), USUAL_WIDTH);
	poop_app_choose_cursor(&app, WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_TEXT);
	assert_int_equal(poop_stage_cursor_width(monitor), TEXT_WIDTH);
	poop_app_choose_cursor(&app, WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_POINTER);
	assert_int_equal(poop_stage_cursor_width(monitor), HAND_WIDTH);
	log_out();
}

POOP_TEST(theme_cursor, normal, it_replaces_a_picture_and_back) {
	log_in();
	poop_app_open(&app, &window, RED);
	move_to(100, 100);
	poop_app_set_cursor(&app, 30);
	assert_int_equal(poop_stage_cursor_width(monitor), 30);
	poop_app_choose_cursor(&app, WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_TEXT);
	assert_int_equal(poop_stage_cursor_width(monitor), TEXT_WIDTH);
	poop_app_set_cursor(&app, 20);
	assert_int_equal(poop_stage_cursor_width(monitor), 20);
	log_out();
}

POOP_TEST(theme_cursor, edge, it_stays_in_the_window) {
	log_in();
	poop_app_open(&app, &window, RED);
	move_to(100, 100);
	poop_app_choose_cursor(&app, WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_TEXT);
	move_to(0, 0); // on the border
	assert_int_equal(poop_stage_cursor_width(monitor), USUAL_WIDTH);
	log_out();
}

POOP_TEST(theme_cursor, edge, the_theme_may_lack_it) {
	log_in();
	poop_app_open(&app, &window, RED);
	move_to(100, 100);
	poop_app_choose_cursor(&app, WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_TEXT);
	assert_int_equal(poop_stage_cursor_width(monitor), TEXT_WIDTH);
	poop_app_choose_cursor(&app, WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_ZOOM_IN);
	assert_int_equal(poop_stage_cursor_width(monitor), USUAL_WIDTH);
	log_out();
}

POOP_TEST(theme_cursor, failure, other_apps_can_not_change_it) {
	log_in();
	struct poop_app other;
	poop_app_start(&other, stage.display);
	poop_app_open(&app, &window, RED);
	move_to(100, 100);
	poop_app_choose_cursor(&app, WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_TEXT);
	poop_app_choose_cursor(&other, WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_POINTER);
	assert_int_equal(poop_stage_cursor_width(monitor), TEXT_WIDTH);
	poop_app_stop(&other);
	log_out();
}

POOP_TEST(theme_cursor, failure, an_unknown_one_ends_only_the_app) {
	log_in();
	struct poop_app other;
	poop_app_start(&other, stage.display);
	poop_app_open(&app, &window, RED);
	move_to(100, 100);
	poop_app_choose_cursor(&app, WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_TEXT);
	assert_int_equal(poop_stage_cursor_width(monitor), TEXT_WIDTH);
	poop_app_choose_cursor(&app, 1000);
	assert_true(app.is_broken);
	poop_app_sync(&other);
	assert_false(other.is_broken);
	poop_stage_draw(&stage);
	assert_int_equal(poop_stage_cursor_width(monitor), USUAL_WIDTH);
	poop_app_stop(&other);
	log_out();
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(scale, normal, the_first_picture_is_sharp),
		POOP_CASE(scale, edge, each_monitor_has_its_own),
		POOP_CASE(scale, edge, menus_have_it_too),
		POOP_CASE(scale, failure, there_may_be_no_monitor),
		POOP_CASE(picture_size, normal, a_small_one_fills_the_window),
		POOP_CASE(picture_size, edge, a_part_can_be_enough),
		POOP_CASE(
			picture_size, failure, a_part_that_is_not_there_ends_only_the_app),
		POOP_CASE(picture_size, failure, a_shortage_is_noticed),
		POOP_CASE(theme_cursor, normal, an_app_chooses_one),
		POOP_CASE(theme_cursor, normal, it_replaces_a_picture_and_back),
		POOP_CASE(theme_cursor, edge, it_stays_in_the_window),
		POOP_CASE(theme_cursor, edge, the_theme_may_lack_it),
		POOP_CASE(theme_cursor, failure, other_apps_can_not_change_it),
		POOP_CASE(theme_cursor, failure, an_unknown_one_ends_only_the_app),
	};
	return POOP_RUN(cases);
}

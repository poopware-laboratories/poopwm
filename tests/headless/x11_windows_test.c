// Windows of X11 apps, as our helper and Xwayland tell about them, next to one
// of a Wayland app.
#include "app.h"
#include "devices.h"
#include "exchange.h"
#include "poop_test.h"
#include "stage.h"
#include "x11.h"

#include <wayland-client-protocol.h>
#include <wlr/types/wlr_output.h>

#include <linux/input-event-codes.h>
#include <poopwm-x11-v1-client-protocol.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <xdg-shell-client-protocol.h>
#include <xwayland-shell-v1-client-protocol.h>

enum {
	RED = 0xcc2222,
	GREEN = 0x22cc22,
	BLUE = 0x2222cc,
	WIDTH = 400, // of the monitor
	HEIGHT = 300,
	SOME_PROCESS = 1234,
};

static struct poop_stage stage;
static struct wlr_output *monitor;
static struct poop_app other; // a Wayland app
static struct poop_app_window red; // of it, if a test opens it
static struct poop_x11 x11;
static struct poop_x11_window green;
static struct poop_x11_window blue;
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
	monitor = poop_stage_add_monitor(&stage, WIDTH, HEIGHT);
	poop_plug_keyboard(stage.backend, 0);
	poop_plug_mouse(stage.backend, 0);
	poop_app_start(&other, stage.display);
	poop_x11_start(&x11, stage.display);
}

static void log_out(void) {
	poop_x11_stop(&x11);
	poop_app_stop(&other);
	poop_stage_close(&stage);
}

static void sync_all(void) {
	poop_app_sync(&other);
	poop_x11_sync(&x11);
}

static uint32_t color_at(int x, int y) {
	return poop_stage_color(&stage, monitor, x, y);
}

// That a window or popup of this color fills this place, but no more.
static void expect_at(uint32_t color, int x, int y, int width, int height) {
	assert_int_equal(color_at(x, y), color);
	assert_int_equal(color_at(x + width - 1, y + height - 1), color);
	assert_int_not_equal(color_at(x - 1, y), color);
	assert_int_not_equal(color_at(x, y - 1), color);
	assert_int_not_equal(color_at(x + width, y + height - 1), color);
	assert_int_not_equal(color_at(x + width - 1, y + height), color);
}

static void expect_place(
	const struct poop_x11_window *window, int x, int y, int width, int height) {
	assert_int_equal(window->x, x);
	assert_int_equal(window->y, y);
	assert_int_equal(window->width, width);
	assert_int_equal(window->height, height);
}

// The keys go to this window of an X11 app, and both sides know.
static void expect_focus(const struct poop_x11_window *window) {
	assert_ptr_equal(x11.focused, window->window);
	assert_ptr_equal(x11.xwayland.focused, window->surface);
}

// The border calls for the user.
static bool is_orange(int x, int y) {
	uint32_t color = color_at(x, y);
	return (color >> 16U & 0xffU) > (color & 0xffU);
}

static void press_at(int x, int y) {
	poop_move_mouse_home(0);
	poop_move_mouse(0, x, y);
	poop_press_button(0);
	poop_end_frame(0);
	sync_all();
}

static void let_go(void) {
	poop_release_button(0);
	poop_end_frame(0);
	sync_all();
}

static void use_shortcut(uint32_t modifier, uint32_t key) {
	poop_press(0, KEY_LEFTMETA);
	if (modifier != 0)
		poop_press(0, modifier);
	poop_tap(0, key);
	if (modifier != 0)
		poop_release(0, modifier);
	poop_release(0, KEY_LEFTMETA);
	sync_all();
}

// A window that floats, in the middle of the monitor.
static void open_floating(struct poop_x11_window *window, uint32_t color) {
	poop_x11_prepare(&x11, window, color);
	poopwm_x11_window_v1_set_floating(window->window, 1);
	poop_x11_ask(window, 100, 60);
	poop_x11_match(window);
	poop_x11_draw(window);
	expect_at(color, 150, 120, 100, 60);
}

// Otherwise its first picture would have a size that nobody wants.
POOP_TEST(x11_window, normal, knows_its_place_before_it_draws) {
	log_in();
	poop_x11_prepare(&x11, &green, GREEN);
	poop_x11_ask(&green, 100, 60);
	assert_int_equal(green.places, 1);
	expect_place(&green, 2, 2, WIDTH - 4, HEIGHT - 4);
	assert_false(green.is_fullscreen);
	poop_x11_match(&green);
	poop_x11_draw(&green);
	expect_at(GREEN, 2, 2, WIDTH - 4, HEIGHT - 4);
	assert_int_equal(green.places, 1);
	poop_x11_close(&green);
	log_out();
}

POOP_TEST(x11_window, normal, shares_the_monitor_with_a_wayland_app) {
	log_in();
	poop_app_open(&other, &red, RED);
	poop_x11_open(&x11, &green, GREEN, 100, 60);
	sync_all();
	expect_place(&green, 202, 2, 196, HEIGHT - 4);
	expect_at(GREEN, 202, 2, 196, HEIGHT - 4);
	assert_int_equal(red.width, 196);
	poop_x11_close(&green);
	sync_all();
	assert_int_equal(red.width, WIDTH - 4);
	assert_int_not_equal(color_at(300, 150), GREEN);
	log_out();
}

POOP_TEST(x11_window, normal, gets_the_keys) {
	log_in();
	poop_app_open(&other, &red, RED);
	poop_x11_open(&x11, &green, GREEN, 100, 60);
	sync_all();
	expect_focus(&green);
	assert_null(other.focused);
	poop_tap(0, KEY_A);
	sync_all();
	assert_string_equal(x11.xwayland.keys, "+30 -30 ");
	press_at(10, 10);
	let_go();
	assert_null(x11.focused);
	assert_ptr_equal(other.focused, red.surface);
	poop_x11_close(&green);
	log_out();
}

POOP_TEST(x11_window, normal, closes_when_the_user_wants) {
	log_in();
	poop_x11_open(&x11, &green, GREEN, 100, 60);
	poop_x11_open(&x11, &blue, BLUE, 100, 60);
	use_shortcut(KEY_LEFTSHIFT, KEY_Q);
	assert_int_equal(blue.close_requests, 1);
	assert_int_equal(green.close_requests, 0);
	expect_at(BLUE, 202, 2, 196, HEIGHT - 4); // it may ask first
	poop_x11_close(&blue);
	expect_focus(&green);
	poop_x11_close(&green);
	log_out();
}

// The helper and Xwayland have connections of their own, so nobody knows which
// one is faster.
POOP_TEST(x11_window, edge, its_picture_can_come_first) {
	log_in();
	poop_x11_prepare(&x11, &green, GREEN);
	poop_x11_ask(&green, 100, 60);
	poop_x11_draw(&green);
	assert_int_not_equal(color_at(200, 150), GREEN);
	assert_null(x11.focused);
	poop_x11_match(&green);
	expect_at(GREEN, 2, 2, WIDTH - 4, HEIGHT - 4);
	expect_focus(&green);
	poop_x11_close(&green);
	log_out();
}

POOP_TEST(x11_window, edge, without_a_picture_it_takes_no_space) {
	log_in();
	poop_app_open(&other, &red, RED);
	poop_x11_prepare(&x11, &green, GREEN);
	poop_x11_ask(&green, 100, 60);
	poop_x11_match(&green);
	sync_all();
	assert_int_equal(green.places, 1);
	assert_int_equal(red.width, WIDTH - 4);
	assert_ptr_equal(other.focused, red.surface);
	poop_x11_forget(&green);
	log_out();
}

// Some X11 apps close their menus and ask for the focus if nobody has it.
POOP_TEST(x11_window, edge, the_focus_moves_without_a_gap) {
	log_in();
	poop_x11_open(&x11, &green, GREEN, 100, 60);
	poop_x11_open(&x11, &blue, BLUE, 100, 60);
	expect_focus(&blue);
	assert_int_equal(x11.focus_changes, 2);
	press_at(10, 10);
	let_go();
	expect_focus(&green);
	assert_int_equal(x11.focus_changes, 3);
	poop_x11_close(&blue);
	poop_x11_close(&green);
	log_out();
}

// It can destroy the picture long before the helper hears of it.
POOP_TEST(x11_window, edge, goes_with_its_picture) {
	log_in();
	poop_app_open(&other, &red, RED);
	poop_x11_open(&x11, &green, GREEN, 100, 60);
	poop_x11_erase(&green);
	sync_all();
	assert_int_equal(red.width, WIDTH - 4);
	assert_ptr_equal(other.focused, red.surface);
	assert_null(x11.focused);
	poop_x11_forget(&green);
	poop_x11_open(&x11, &green, GREEN, 100, 60);
	expect_at(GREEN, 202, 2, 196, HEIGHT - 4);
	poop_x11_close(&green);
	log_out();
}

// Or the helper is faster.
POOP_TEST(x11_window, edge, goes_before_its_picture) {
	log_in();
	poop_x11_open(&x11, &green, GREEN, 100, 60);
	poop_x11_forget(&green);
	assert_int_not_equal(color_at(200, 150), GREEN);
	assert_null(x11.focused);
	poop_x11_draw_as(&green, 100, 60);
	assert_int_not_equal(color_at(200, 150), GREEN);
	poop_x11_erase(&green);
	assert_false(x11.xwayland.is_broken);
	log_out();
}

POOP_TEST(x11_window, edge, an_empty_picture_hides_it) {
	log_in();
	poop_x11_open(&x11, &green, GREEN, 100, 60);
	wl_surface_attach(green.surface, NULL, 0, 0);
	wl_surface_commit(green.surface);
	sync_all();
	assert_int_not_equal(color_at(200, 150), GREEN);
	assert_null(x11.focused);
	poop_x11_draw(&green);
	expect_at(GREEN, 2, 2, WIDTH - 4, HEIGHT - 4);
	expect_focus(&green);
	poop_x11_close(&green);
	log_out();
}

POOP_TEST(x11_window, failure, a_crash_of_xwayland_ends_only_its_windows) {
	log_in();
	poop_app_open(&other, &red, RED);
	poop_x11_open(&x11, &green, GREEN, 100, 60);
	open_floating(&blue, BLUE);
	poop_app_crash(&x11.xwayland);
	sync_all();
	assert_false(x11.helper.is_broken);
	assert_false(other.is_broken);
	assert_int_equal(red.width, WIDTH - 4);
	assert_ptr_equal(other.focused, red.surface);
	// The helper learns about it later, so it still talks about them.
	poopwm_x11_window_v1_resize(green.window, 50, 50);
	poopwm_x11_window_v1_set_fullscreen(green.window, 1);
	poopwm_x11_window_v1_set_owner(blue.window, green.window, 1);
	struct poop_x11_window late;
	poop_x11_prepare(&x11, &late, BLUE);
	poopwm_x11_window_v1_open(late.window, 100, 60);
	poop_app_sync(&x11.helper);
	assert_false(x11.helper.is_broken);
	assert_int_equal(late.places, 0);
	poopwm_x11_window_v1_destroy(late.window);
	poop_x11_close(&green);
	poop_x11_close(&blue);
	log_out();
}

// Without it, nobody could close or place them.
POOP_TEST(x11_window, failure, a_crash_of_the_helper_ends_xwayland) {
	log_in();
	poop_app_open(&other, &red, RED);
	poop_x11_open(&x11, &green, GREEN, 100, 60);
	poop_app_crash(&x11.helper);
	poop_app_sync(&x11.xwayland);
	poop_app_sync(&other);
	assert_true(x11.xwayland.is_broken);
	assert_false(other.is_broken);
	assert_int_equal(red.width, WIDTH - 4);
	assert_ptr_equal(other.focused, red.surface);
	poop_x11_close(&green);
	log_out();
}

static void open_without_size(void) {
	poop_x11_prepare(&x11, &blue, BLUE);
	poopwm_x11_window_v1_open(blue.window, 0, 60);
}

static void open_twice(void) {
	poop_x11_prepare(&x11, &blue, BLUE);
	poopwm_x11_window_v1_open(blue.window, 100, 60);
	poopwm_x11_window_v1_open(blue.window, 100, 60);
}

static void match_before_opening(void) {
	poop_x11_prepare(&x11, &blue, BLUE);
	poopwm_x11_window_v1_set_serial(blue.window, 0, blue.serial);
}

static void match_the_same_picture(void) {
	poop_x11_prepare(&x11, &blue, BLUE);
	poopwm_x11_window_v1_open(blue.window, 100, 60);
	poopwm_x11_window_v1_set_serial(blue.window, 0, green.serial);
}

static void match_nothing(void) {
	poop_x11_prepare(&x11, &blue, BLUE);
	poopwm_x11_window_v1_open(blue.window, 100, 60);
	poopwm_x11_window_v1_set_serial(blue.window, 0, 0);
}

static void own_in_a_circle(void) {
	poop_x11_prepare(&x11, &blue, BLUE);
	poopwm_x11_window_v1_set_owner(blue.window, green.window, 0);
	poopwm_x11_window_v1_set_owner(green.window, blue.window, 0);
}

static void shrink_to_nothing(void) {
	poop_x11_prepare(&x11, &blue, BLUE);
	poopwm_x11_window_v1_resize(green.window, 100, -1);
}

POOP_TEST(x11_window, failure, a_mistake_ends_only_the_helper) {
	static void (*const mistakes[])(void) = {
		open_without_size,
		open_twice,
		match_before_opening,
		match_the_same_picture,
		match_nothing,
		own_in_a_circle,
		shrink_to_nothing,
	};
	for (size_t i = 0; i < sizeof(mistakes) / sizeof(mistakes[0]); i++) {
		log_in();
		poop_app_open(&other, &red, RED);
		poop_x11_open(&x11, &green, GREEN, 100, 60);
		assert_false(x11.helper.is_broken);
		mistakes[i]();
		poop_app_sync(&x11.helper);
		if (!x11.helper.is_broken)
			fail_msg("mistake %zu has worked", i);
		poop_app_sync(&other);
		assert_false(other.is_broken);
		assert_int_equal(red.width, WIDTH - 4);
		poopwm_x11_window_v1_destroy(blue.window);
		poop_x11_close(&green);
		log_out();
	}
}

POOP_TEST(x11_window, failure, a_picture_has_one_serial) {
	log_in();
	poop_x11_open(&x11, &green, GREEN, 100, 60);
	xwayland_surface_v1_set_serial(green.role, 77, 0);
	poop_app_sync(&x11.xwayland);
	assert_true(x11.xwayland.is_broken);
	poop_app_sync(&x11.helper);
	assert_false(x11.helper.is_broken);
	poop_x11_close(&green);
	log_out();
}

// Everything that belongs to a window, so that each part can be missing.
static void open_much(void) {
	poop_x11_prepare(&x11, &green, GREEN);
	poopwm_x11_window_v1_set_process(green.window, SOME_PROCESS);
	poopwm_x11_window_v1_open(green.window, 100, 60);
	poopwm_x11_window_v1_set_serial(green.window, 0, green.serial);
	poop_app_sync(&x11.helper);
	if (x11.xwayland.is_broken || x11.helper.is_broken)
		return;
	poop_x11_draw_as(&green, WIDTH - 4, HEIGHT - 4);
	if (x11.xwayland.is_broken || x11.helper.is_broken)
		return;
	poop_x11_open_popup(&x11, &blue, &green, BLUE, 250, 100, 40, 30);
}

// The other app is on the first workspace, so nothing has to tell it anything.
// wlroots disconnects apps that it has no memory for.
POOP_TEST(x11_window, failure, a_shortage_does_not_disturb_others) {
	bool has_worked = false;
	int calls = 0;
	while (!has_worked && calls < 1000) {
		log_in();
		poop_app_open(&other, &red, RED);
		use_shortcut(0, KEY_2);
		blue = (struct poop_x11_window){0};
		calls_until_failure = ++calls;
		open_much();
		has_worked = calls_until_failure > 0;
		calls_until_failure = 0;
		if (has_worked) {
			expect_at(GREEN, 2, 2, WIDTH - 4, HEIGHT - 4);
			expect_at(BLUE, 250, 100, 40, 30);
		}
		// Either it is there with all that belongs to it, or not at all.
		if (color_at(50, 150) == GREEN) {
			assert_false(x11.helper.is_broken);
			expect_focus(&green);
		} else {
			assert_int_not_equal(color_at(260, 110), GREEN);
		}
		use_shortcut(0, KEY_1);
		assert_false(other.is_broken);
		assert_int_equal(color_at(50, 150), RED);
		assert_ptr_equal(other.focused, red.surface);
		if (blue.popup != NULL)
			poop_x11_forget(&blue);
		if (blue.surface != NULL)
			poop_x11_erase(&blue);
		poop_x11_forget(&green);
		if (green.surface != NULL)
			poop_x11_erase(&green);
		log_out();
	}
	assert_int_in_range(calls, 10, 999);
}

POOP_TEST(x11_size, normal, a_dialog_floats_over_its_window) {
	log_in();
	poop_x11_open(&x11, &green, GREEN, 100, 60);
	poop_x11_prepare(&x11, &blue, BLUE);
	poopwm_x11_window_v1_set_owner(blue.window, green.window, 1);
	poop_x11_ask(&blue, 100, 60);
	expect_place(&blue, 150, 120, 100, 60);
	poop_x11_match(&blue);
	poop_x11_draw(&blue);
	expect_at(BLUE, 150, 120, 100, 60);
	assert_int_equal(blue.places, 1);
	// It has to be answered first.
	press_at(10, 10);
	let_go();
	expect_focus(&blue);
	poopwm_x11_window_v1_set_owner(blue.window, NULL, 0);
	sync_all();
	press_at(10, 10);
	let_go();
	expect_focus(&green);
	poop_x11_close(&blue);
	poop_x11_close(&green);
	log_out();
}

POOP_TEST(x11_size, normal, a_window_of_one_size_floats) {
	log_in();
	poop_x11_prepare(&x11, &green, GREEN);
	poopwm_x11_window_v1_set_limits(green.window, 100, 60, 100, 60);
	poop_x11_ask(&green, 100, 60);
	expect_place(&green, 150, 120, 100, 60);
	poop_x11_match(&green);
	poop_x11_draw(&green);
	expect_at(GREEN, 150, 120, 100, 60);
	poop_x11_close(&green);
	log_out();
}

POOP_TEST(x11_size, normal, a_floating_app_can_change_it) {
	log_in();
	open_floating(&green, GREEN);
	poopwm_x11_window_v1_resize(green.window, 120, 80);
	sync_all();
	assert_int_equal(green.places, 2);
	expect_place(&green, 150, 120, 120, 80);
	poop_x11_draw(&green);
	expect_at(GREEN, 150, 120, 120, 80);
	poop_x11_close(&green);
	log_out();
}

POOP_TEST(x11_size, normal, covers_the_monitor) {
	log_in();
	poop_app_open(&other, &red, RED);
	poop_x11_prepare(&x11, &green, GREEN);
	poopwm_x11_window_v1_set_fullscreen(green.window, 1);
	poop_x11_ask(&green, 100, 60);
	expect_place(&green, 0, 0, WIDTH, HEIGHT);
	assert_true(green.is_fullscreen);
	poop_x11_match(&green);
	poop_x11_draw(&green);
	assert_int_equal(color_at(0, 0), GREEN);
	assert_int_equal(color_at(WIDTH - 1, HEIGHT - 1), GREEN);
	poopwm_x11_window_v1_set_fullscreen(green.window, 0);
	sync_all();
	expect_place(&green, 202, 2, 196, HEIGHT - 4);
	assert_false(green.is_fullscreen);
	poopwm_x11_window_v1_set_fullscreen(green.window, 1);
	sync_all();
	expect_place(&green, 0, 0, WIDTH, HEIGHT);
	assert_true(green.is_fullscreen);
	poop_x11_close(&green);
	log_out();
}

// X11 apps wait for an answer, even if it is no.
POOP_TEST(x11_size, edge, a_tile_stays_as_it_is) {
	log_in();
	poop_x11_open(&x11, &green, GREEN, 100, 60);
	poopwm_x11_window_v1_resize(green.window, 120, 80);
	sync_all();
	assert_int_equal(green.places, 2);
	expect_place(&green, 2, 2, WIDTH - 4, HEIGHT - 4);
	poop_x11_close(&green);
	log_out();
}

POOP_TEST(x11_size, edge, is_never_larger_than_the_monitor) {
	log_in();
	poop_x11_prepare(&x11, &green, GREEN);
	poopwm_x11_window_v1_set_floating(green.window, 1);
	poop_x11_ask(&green, 5000, 60);
	expect_place(&green, 2, 120, WIDTH - 4, 60);
	poop_x11_match(&green);
	poop_x11_draw(&green);
	expect_at(GREEN, 2, 120, WIDTH - 4, 60);
	poop_x11_close(&green);
	log_out();
}

POOP_TEST(x11_size, edge, a_dialog_outlives_its_window) {
	log_in();
	poop_x11_open(&x11, &green, GREEN, 100, 60);
	poop_x11_prepare(&x11, &blue, BLUE);
	poopwm_x11_window_v1_set_owner(blue.window, green.window, 1);
	poop_x11_ask(&blue, 100, 60);
	poop_x11_match(&blue);
	poop_x11_draw(&blue);
	poop_x11_close(&green);
	expect_at(BLUE, 150, 120, 100, 60);
	expect_focus(&blue);
	// It can still ask something itself, such as whether to overwrite a file.
	poop_x11_prepare(&x11, &green, GREEN);
	poopwm_x11_window_v1_set_owner(green.window, blue.window, 1);
	poop_x11_ask(&green, 50, 30);
	poop_x11_match(&green);
	poop_x11_draw(&green);
	expect_at(GREEN, 175, 135, 50, 30);
	expect_focus(&green);
	poop_x11_close(&green);
	poop_x11_close(&blue);
	log_out();
}

// The app was still busy with it when it heard of the new one.
POOP_TEST(x11_size, edge, an_old_picture_does_not_undo_a_new_one) {
	log_in();
	open_floating(&green, GREEN);
	poopwm_x11_window_v1_resize(green.window, 120, 80);
	sync_all();
	poop_x11_draw_as(&green, 100, 60);
	assert_int_equal(green.places, 2);
	expect_place(&green, 150, 120, 120, 80);
	poop_x11_draw(&green);
	expect_at(GREEN, 150, 120, 120, 80);
	poop_x11_close(&green);
	log_out();
}

// It is a tile now, and may not cover what the user is busy with.
POOP_TEST(x11_size, failure, an_app_in_the_background_can_not_cover) {
	log_in();
	poop_x11_open(&x11, &green, GREEN, 100, 60);
	poop_app_open(&other, &red, RED);
	poop_tap(0, KEY_A);
	poopwm_x11_window_v1_set_fullscreen(green.window, 1);
	sync_all();
	assert_false(green.is_fullscreen);
	expect_place(&green, 2, 2, 196, HEIGHT - 4);
	assert_ptr_equal(other.focused, red.surface);
	assert_true(is_orange(100, 0));
	poop_x11_close(&green);
	log_out();
}

POOP_TEST(x11_popup, normal, is_where_the_app_wants_it) {
	log_in();
	poop_app_open(&other, &red, RED);
	poop_x11_open(&x11, &green, GREEN, 100, 60);
	poop_x11_open_popup(&x11, &blue, &green, BLUE, 180, 100, 60, 40);
	expect_at(BLUE, 180, 100, 60, 40); // above both windows
	expect_focus(&green);
	poopwm_x11_popup_v1_place(blue.popup, 250, 120);
	sync_all();
	expect_at(BLUE, 250, 120, 60, 40);
	assert_int_not_equal(color_at(185, 105), BLUE);
	poop_x11_close(&blue);
	assert_int_equal(color_at(260, 130), GREEN);
	poop_x11_close(&green);
	log_out();
}

POOP_TEST(x11_popup, normal, gets_clicks) {
	log_in();
	poop_x11_open(&x11, &green, GREEN, 100, 60);
	poop_x11_open_popup(&x11, &blue, &green, BLUE, 180, 100, 60, 40);
	press_at(190, 105);
	assert_ptr_equal(x11.xwayland.pointed, blue.surface);
	assert_int_equal(x11.xwayland.x, 10);
	assert_int_equal(x11.xwayland.y, 5);
	assert_string_equal(x11.xwayland.clicks, "+272 ");
	let_go();
	expect_focus(&green);
	poop_x11_close(&blue);
	poop_x11_close(&green);
	log_out();
}

POOP_TEST(x11_popup, edge, is_only_there_with_its_window) {
	log_in();
	poop_x11_open(&x11, &green, GREEN, 100, 60);
	poop_x11_open_popup(&x11, &blue, &green, BLUE, 180, 100, 60, 40);
	use_shortcut(0, KEY_2);
	assert_int_not_equal(color_at(190, 105), BLUE);
	use_shortcut(0, KEY_1);
	expect_at(BLUE, 180, 100, 60, 40);
	poop_x11_forget(&green);
	assert_int_not_equal(color_at(190, 105), BLUE);
	poop_x11_forget(&blue);
	poop_x11_erase(&blue);
	poop_x11_erase(&green);
	log_out();
}

// Such as a notification.
POOP_TEST(x11_popup, edge, can_belong_to_nobody) {
	log_in();
	poop_app_open(&other, &red, RED);
	poop_x11_open_popup(&x11, &blue, NULL, BLUE, 180, 100, 60, 40);
	sync_all();
	expect_at(BLUE, 180, 100, 60, 40);
	assert_ptr_equal(other.focused, red.surface);
	assert_int_equal(red.width, WIDTH - 4);
	use_shortcut(0, KEY_2);
	expect_at(BLUE, 180, 100, 60, 40);
	poop_x11_close(&blue);
	assert_int_not_equal(color_at(190, 105), BLUE);
	log_out();
}

POOP_TEST(x11_popup, failure, goes_with_xwayland) {
	log_in();
	poop_x11_open(&x11, &green, GREEN, 100, 60);
	poop_x11_open_popup(&x11, &blue, &green, BLUE, 180, 100, 60, 40);
	expect_at(BLUE, 180, 100, 60, 40);
	struct poop_x11_window lonely;
	poop_x11_open_popup(&x11, &lonely, NULL, RED, 20, 20, 60, 40);
	expect_at(RED, 20, 20, 60, 40);
	poop_app_crash(&x11.xwayland);
	assert_int_not_equal(color_at(190, 105), BLUE);
	assert_int_not_equal(color_at(30, 30), RED);
	poopwm_x11_popup_v1_place(blue.popup, 1, 1);
	poop_app_sync(&x11.helper);
	assert_false(x11.helper.is_broken);
	poop_x11_close(&lonely);
	poop_x11_close(&blue);
	poop_x11_close(&green);
	log_out();
}

// By its own title bar, for example.
POOP_TEST(x11_mouse, normal, an_app_can_let_it_move_its_window) {
	log_in();
	open_floating(&green, GREEN);
	press_at(160, 130);
	poopwm_x11_window_v1_take(green.window, 0);
	sync_all();
	poop_move_mouse(0, 30, 20);
	poop_end_frame(0);
	let_go();
	expect_place(&green, 180, 140, 100, 60);
	expect_at(GREEN, 180, 140, 100, 60);
	poop_x11_close(&green);
	log_out();
}

POOP_TEST(x11_mouse, normal, an_app_can_let_it_resize_its_window) {
	log_in();
	open_floating(&green, GREEN);
	press_at(245, 175);
	poopwm_x11_window_v1_take(
		green.window, XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM_RIGHT);
	sync_all();
	poop_move_mouse(0, 30, 20);
	poop_end_frame(0);
	let_go();
	expect_place(&green, 150, 120, 130, 80);
	poop_x11_draw(&green);
	expect_at(GREEN, 150, 120, 130, 80);
	poop_x11_close(&green);
	log_out();
}

// The user has let go before the app has asked.
POOP_TEST(x11_mouse, edge, only_while_a_button_is_held) {
	log_in();
	open_floating(&green, GREEN);
	press_at(160, 130);
	let_go();
	poopwm_x11_window_v1_take(green.window, 0);
	sync_all();
	poop_move_mouse(0, 30, 20);
	poop_end_frame(0);
	sync_all();
	expect_at(GREEN, 150, 120, 100, 60);
	press_at(160, 130);
	poopwm_x11_window_v1_take(green.window, 0);
	sync_all();
	poop_move_mouse(0, 30, 20);
	poop_end_frame(0);
	let_go();
	expect_at(GREEN, 180, 140, 100, 60);
	poop_x11_close(&green);
	log_out();
}

// All X11 apps look like one to us, but one can't have the mouse of another.
POOP_TEST(x11_mouse, failure, not_from_another_x11_app) {
	log_in();
	poop_x11_open(&x11, &blue, BLUE, 100, 60);
	open_floating(&green, GREEN);
	press_at(10, 10);
	poopwm_x11_window_v1_take(green.window, 0);
	sync_all();
	poop_move_mouse(0, 30, 20);
	poop_end_frame(0);
	let_go();
	expect_at(GREEN, 150, 120, 100, 60);
	press_at(160, 130);
	poopwm_x11_window_v1_take(green.window, 0);
	sync_all();
	poop_move_mouse(0, 30, 20);
	poop_end_frame(0);
	let_go();
	expect_at(GREEN, 180, 140, 100, 60);
	poop_x11_close(&green);
	poop_x11_close(&blue);
	log_out();
}

static void open_for(
	struct poop_x11_window *window, uint32_t color, uint32_t process) {
	poop_x11_prepare(&x11, window, color);
	poopwm_x11_window_v1_set_process(window->window, process);
	poop_x11_ask(window, 100, 60);
	poop_x11_match(window);
	poop_x11_draw(window);
}

POOP_TEST(x11_focus, normal, the_app_in_use_can_move_it) {
	log_in();
	open_for(&green, GREEN, SOME_PROCESS);
	open_for(&blue, BLUE, SOME_PROCESS);
	expect_focus(&blue);
	poop_tap(0, KEY_A);
	poopwm_x11_window_v1_ask_for_focus(green.window);
	sync_all();
	expect_focus(&green);
	assert_false(is_orange(100, 0));
	poop_x11_close(&blue);
	poop_x11_close(&green);
	log_out();
}

POOP_TEST(x11_focus, edge, another_x11_app_only_gets_a_mark) {
	log_in();
	open_for(&green, GREEN, SOME_PROCESS);
	open_for(&blue, BLUE, SOME_PROCESS + 1);
	poop_tap(0, KEY_A);
	poopwm_x11_window_v1_ask_for_focus(green.window);
	sync_all();
	expect_focus(&blue);
	assert_true(is_orange(100, 0));
	press_at(10, 10);
	let_go();
	expect_focus(&green);
	assert_false(is_orange(100, 0));
	poop_x11_close(&blue);
	poop_x11_close(&green);
	log_out();
}

// We can't tell whether it is the same app.
POOP_TEST(x11_focus, failure, without_a_process_it_only_gets_a_mark) {
	log_in();
	poop_x11_open(&x11, &green, GREEN, 100, 60);
	poop_x11_open(&x11, &blue, BLUE, 100, 60);
	poop_tap(0, KEY_A);
	poopwm_x11_window_v1_ask_for_focus(green.window);
	sync_all();
	expect_focus(&blue);
	assert_true(is_orange(100, 0));
	poop_x11_close(&blue);
	poop_x11_close(&green);
	log_out();
}

// What is dragged. Xwayland takes no part in that.

static struct wl_surface *hidden[2]; // of the helper

// A Wayland app on the left, an X11 app on the right, and a menu of that.
static void log_in_for_drags(void) {
	log_in();
	poop_app_open(&other, &red, RED);
	poop_x11_open(&x11, &green, GREEN, 100, 60);
	poop_x11_open_popup(&x11, &blue, &green, BLUE, 300, 100, 50, 50);
	for (int i = 0; i < 2; i++) {
		hidden[i] = wl_compositor_create_surface(x11.helper.compositor);
		assert_non_null(hidden[i]);
	}
	poopwm_x11_window_v1_set_drop_surface(green.window, hidden[0]);
	poopwm_x11_popup_v1_set_drop_surface(blue.popup, hidden[1]);
	sync_all();
}

static void log_out_after_drags(void) {
	poop_x11_close(&blue);
	poop_x11_close(&green);
	for (int i = 0; i < 2; i++)
		if (hidden[i] != NULL)
			wl_surface_destroy(hidden[i]);
	log_out();
}

static void move_by(int x, int y) {
	poop_move_mouse(0, x, y);
	poop_end_frame(0);
	sync_all();
}

// Moves it to 252, 52.
static void drag_over_green(const char *text) {
	press_at(52, 52);
	poop_app_drag(&red, text, other.serial, 0, 0);
	move_by(200, 0);
}

POOP_TEST(x11_drop_surface, normal, the_helper_gets_what_is_for_the_window) {
	log_in_for_drags();
	const struct poop_exchange *helper = &x11.helper.exchange;
	drag_over_green("hello");
	assert_ptr_equal(helper->below, hidden[0]);
	assert_int_equal(helper->x, 50);
	assert_int_equal(helper->y, 50);
	move_by(5, 3);
	assert_int_equal(helper->x, 55);
	assert_int_equal(helper->y, 53);
	assert_null(x11.xwayland.exchange.below);
	let_go();
	assert_string_equal(poop_app_take(&x11.helper, &other), "hello");
	log_out_after_drags();
}

POOP_TEST(x11_drop_surface, edge, a_menu_has_its_own) {
	log_in_for_drags();
	const struct poop_exchange *helper = &x11.helper.exchange;
	drag_over_green("hello");
	move_by(58, 58);
	assert_ptr_equal(helper->below, hidden[1]);
	assert_int_equal(helper->x, 10);
	assert_int_equal(helper->y, 10);
	move_by(-58, -58);
	assert_ptr_equal(helper->below, hidden[0]);
	assert_int_equal(helper->x, 50);
	move_by(-200, 0);
	assert_null(helper->below);
	assert_ptr_equal(other.exchange.below, red.surface);
	let_go();
	log_out_after_drags();
}

// The mouse itself is not for the helper.
POOP_TEST(x11_drop_surface, edge, only_counts_during_a_drag) {
	log_in_for_drags();
	press_at(252, 52);
	assert_ptr_equal(x11.xwayland.pointed, green.surface);
	let_go();
	drag_over_green("hello");
	assert_null(x11.xwayland.pointed);
	assert_ptr_equal(x11.helper.exchange.below, hidden[0]);
	let_go();
	assert_ptr_equal(x11.xwayland.pointed, green.surface);
	assert_null(x11.helper.pointed);
	log_out_after_drags();
}

POOP_TEST(x11_drop_surface, edge, can_be_replaced) {
	log_in_for_drags();
	poopwm_x11_window_v1_set_drop_surface(green.window, hidden[1]);
	sync_all();
	wl_surface_destroy(hidden[0]);
	hidden[0] = NULL;
	sync_all();
	drag_over_green("hello");
	assert_ptr_equal(x11.helper.exchange.below, hidden[1]);
	poopwm_x11_window_v1_set_drop_surface(green.window, NULL);
	sync_all();
	move_by(1, 0);
	assert_null(x11.helper.exchange.below);
	assert_ptr_equal(x11.xwayland.exchange.below, green.surface);
	let_go();
	log_out_after_drags();
}

POOP_TEST(x11_drop_surface, failure, may_go_during_a_drag) {
	log_in_for_drags();
	drag_over_green("hello");
	assert_ptr_equal(x11.helper.exchange.below, hidden[0]);
	wl_surface_destroy(hidden[0]);
	hidden[0] = NULL;
	sync_all();
	assert_null(x11.helper.exchange.below);
	move_by(1, 0);
	assert_null(x11.helper.exchange.below);
	assert_ptr_equal(x11.xwayland.exchange.below, green.surface);
	let_go();
	assert_false(x11.helper.is_broken);
	log_out_after_drags();
}

// And the surface goes after it.
POOP_TEST(x11_drop_surface, failure, the_window_may_go_during_a_drag) {
	log_in_for_drags();
	drag_over_green("hello");
	assert_ptr_equal(x11.helper.exchange.below, hidden[0]);
	poop_x11_close(&blue);
	poop_x11_close(&green);
	sync_all();
	poop_stage_draw(&stage);
	sync_all();
	assert_null(x11.helper.exchange.below);
	for (int i = 0; i < 2; i++)
		wl_surface_destroy(hidden[i]);
	let_go();
	assert_false(x11.helper.is_broken);
	log_out();
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(x11_window, normal, knows_its_place_before_it_draws),
		POOP_CASE(x11_window, normal, shares_the_monitor_with_a_wayland_app),
		POOP_CASE(x11_window, normal, gets_the_keys),
		POOP_CASE(x11_window, normal, closes_when_the_user_wants),
		POOP_CASE(x11_window, edge, its_picture_can_come_first),
		POOP_CASE(x11_window, edge, without_a_picture_it_takes_no_space),
		POOP_CASE(x11_window, edge, the_focus_moves_without_a_gap),
		POOP_CASE(x11_window, edge, goes_with_its_picture),
		POOP_CASE(x11_window, edge, goes_before_its_picture),
		POOP_CASE(x11_window, edge, an_empty_picture_hides_it),
		POOP_CASE(
			x11_window, failure, a_crash_of_xwayland_ends_only_its_windows),
		POOP_CASE(x11_window, failure, a_crash_of_the_helper_ends_xwayland),
		POOP_CASE(x11_window, failure, a_mistake_ends_only_the_helper),
		POOP_CASE(x11_window, failure, a_picture_has_one_serial),
		POOP_CASE(x11_window, failure, a_shortage_does_not_disturb_others),
		POOP_CASE(x11_size, normal, a_dialog_floats_over_its_window),
		POOP_CASE(x11_size, normal, a_window_of_one_size_floats),
		POOP_CASE(x11_size, normal, a_floating_app_can_change_it),
		POOP_CASE(x11_size, normal, covers_the_monitor),
		POOP_CASE(x11_size, edge, a_tile_stays_as_it_is),
		POOP_CASE(x11_size, edge, is_never_larger_than_the_monitor),
		POOP_CASE(x11_size, edge, a_dialog_outlives_its_window),
		POOP_CASE(x11_size, edge, an_old_picture_does_not_undo_a_new_one),
		POOP_CASE(x11_size, failure, an_app_in_the_background_can_not_cover),
		POOP_CASE(x11_popup, normal, is_where_the_app_wants_it),
		POOP_CASE(x11_popup, normal, gets_clicks),
		POOP_CASE(x11_popup, edge, is_only_there_with_its_window),
		POOP_CASE(x11_popup, edge, can_belong_to_nobody),
		POOP_CASE(x11_popup, failure, goes_with_xwayland),
		POOP_CASE(x11_mouse, normal, an_app_can_let_it_move_its_window),
		POOP_CASE(x11_mouse, normal, an_app_can_let_it_resize_its_window),
		POOP_CASE(x11_mouse, edge, only_while_a_button_is_held),
		POOP_CASE(x11_mouse, failure, not_from_another_x11_app),
		POOP_CASE(x11_focus, normal, the_app_in_use_can_move_it),
		POOP_CASE(x11_focus, edge, another_x11_app_only_gets_a_mark),
		POOP_CASE(x11_focus, failure, without_a_process_it_only_gets_a_mark),
		POOP_CASE(
			x11_drop_surface, normal, the_helper_gets_what_is_for_the_window),
		POOP_CASE(x11_drop_surface, edge, a_menu_has_its_own),
		POOP_CASE(x11_drop_surface, edge, only_counts_during_a_drag),
		POOP_CASE(x11_drop_surface, edge, can_be_replaced),
		POOP_CASE(x11_drop_surface, failure, may_go_during_a_drag),
		POOP_CASE(x11_drop_surface, failure, the_window_may_go_during_a_drag),
	};
	return POOP_RUN(cases);
}

// Copy and paste, and drag and drop, between two apps next to each other.
#include "exchange.h"

#include "app.h"
#include "devices.h"
#include "poop_test.h"
#include "stage.h"

#include <wayland-client-protocol.h>
#include <wlr/types/wlr_output.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { RED = 0xcc2222, GREEN = 0x22cc22, BLUE = 0x2222cc, WHITE = 0xffffff };

static struct poop_stage stage;
static struct wlr_output *monitor;
static struct poop_app app;
static struct poop_app other;
static struct poop_app_window left; // of app
static struct poop_app_window right; // of other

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

static void sync_apps(void) {
	poop_app_sync(&app);
	poop_app_sync(&other);
}

static void move_to(int x, int y) {
	poop_move_mouse_home(0);
	poop_move_mouse(0, x, y);
	poop_end_frame(0);
	sync_apps();
}

static void press(void) {
	poop_press_button(0);
	poop_end_frame(0);
	sync_apps();
}

static void release(void) {
	poop_release_button(0);
	poop_end_frame(0);
	sync_apps();
}

static void click_at(int x, int y) {
	move_to(x, y);
	press();
	release();
}

// The focus is on the left one.
static void log_in(void) {
	poop_stage_open(&stage);
	monitor = poop_stage_add_monitor(&stage, 200, 100);
	poop_plug_keyboard(stage.backend, 0);
	poop_plug_mouse(stage.backend, 0);
	poop_app_start(&app, stage.display);
	poop_app_start(&other, stage.display);
	assert_non_null(app.exchange.device);
	assert_non_null(app.exchange.primary_device);
	poop_app_open(&app, &left, RED);
	poop_app_open(&other, &right, GREEN);
	sync_apps();
	poop_app_draw(&left, 96, 96);
	click_at(50, 50);
	assert_ptr_equal(app.focused, left.surface);
}

static void log_out(void) {
	poop_app_stop(&app);
	poop_app_stop(&other);
	poop_stage_close(&stage);
}

POOP_TEST(copy_paste, normal, the_next_app_gets_it) {
	log_in();
	poop_app_copy(&app, "hello", app.serial);
	assert_string_equal(poop_app_paste(&app, &app), "hello");
	click_at(150, 50);
	assert_string_equal(poop_app_paste(&other, &app), "hello");
	assert_int_equal(app.exchange.refusals, 0);
	log_out();
}

POOP_TEST(copy_paste, normal, selected_text_is_separate) {
	log_in();
	poop_app_copy(&app, "copied", app.serial);
	poop_app_select(&app, "selected", app.serial);
	click_at(150, 50);
	assert_string_equal(poop_app_paste_selected(&other, &app), "selected");
	assert_string_equal(poop_app_paste(&other, &app), "copied");
	log_out();
}

// It could be a password.
POOP_TEST(copy_paste, edge, apps_without_the_focus_do_not_know) {
	log_in();
	poop_app_copy(&app, "secret", app.serial);
	poop_app_select(&app, "secret", app.serial);
	sync_apps();
	assert_non_null(app.exchange.clipboard);
	assert_null(other.exchange.clipboard);
	assert_null(other.exchange.primary);
	log_out();
}

POOP_TEST(copy_paste, edge, the_last_one_counts) {
	log_in();
	poop_app_copy(&app, "first", app.serial);
	poop_app_select(&app, "first", app.serial);
	click_at(150, 50);
	poop_app_copy(&other, "second", other.serial);
	poop_app_select(&other, "second", other.serial);
	sync_apps();
	assert_int_equal(app.exchange.refusals, 2);
	click_at(50, 50);
	assert_string_equal(poop_app_paste(&app, &other), "second");
	assert_string_equal(poop_app_paste_selected(&app, &other), "second");
	log_out();
}

// Otherwise, one in the background could replace what the user has copied.
POOP_TEST(copy_paste, failure, it_takes_a_key_or_a_click) {
	log_in();
	poop_app_copy(&app, "hello", app.serial);
	poop_app_select(&app, "hello", app.serial);
	uint32_t never = app.serial + 1000;
	poop_app_copy(&other, "spam", never);
	poop_app_select(&other, "spam", never);
	assert_string_equal(poop_app_paste(&app, &app), "hello");
	assert_string_equal(poop_app_paste_selected(&app, &app), "hello");
	log_out();
}

POOP_TEST(copy_paste, failure, it_goes_with_a_crash) {
	log_in();
	poop_app_copy(&app, "hello", app.serial);
	click_at(150, 50);
	assert_string_equal(poop_app_paste(&other, &app), "hello");
	poop_app_crash(&app);
	poop_app_sync(&other);
	assert_null(other.exchange.clipboard);
	assert_false(other.is_broken);
	log_out();
}

// From the left window, 50 pixels from its corner.
static void start_drag(const char *text, int size) {
	move_to(52, 52);
	press();
	poop_app_drag(&left, text, app.serial, size, BLUE);
}

POOP_TEST(drag_drop, normal, another_app_gets_it) {
	log_in();
	start_drag("hello", 0);
	move_to(60, 52);
	assert_ptr_equal(app.exchange.below, left.surface);
	assert_null(app.pointed);
	move_to(152, 32);
	assert_null(app.exchange.below);
	assert_ptr_equal(other.exchange.below, right.surface);
	assert_int_equal(other.exchange.x, 50);
	assert_int_equal(other.exchange.y, 30);
	assert_null(other.pointed);
	assert_false(other.exchange.is_dropped);
	release();
	assert_string_equal(poop_app_take(&other, &app), "hello");
	assert_int_equal(app.exchange.refusals, 0);
	assert_ptr_equal(other.pointed, right.surface);
	assert_ptr_equal(app.focused, left.surface); // that was not a click
	log_out();
}

POOP_TEST(drag_drop, normal, a_picture_follows_the_cursor) {
	log_in();
	start_drag("hello", 10);
	assert_int_equal(poop_stage_color(&stage, monitor, 55, 55), BLUE);
	move_to(152, 32);
	assert_int_equal(poop_stage_color(&stage, monitor, 55, 55), RED);
	assert_int_equal(poop_stage_color(&stage, monitor, 152, 32), BLUE);
	assert_int_equal(poop_stage_color(&stage, monitor, 161, 41), BLUE);
	assert_int_equal(poop_stage_color(&stage, monitor, 163, 41), GREEN);
	release();
	assert_int_equal(poop_stage_color(&stage, monitor, 152, 32), GREEN);
	log_out();
}

// Such as a tab of a browser that gets a new place. wlroots tells the app how
// the cursor moves, but neither that it has entered nor of the drop.
POOP_TEST(drag_drop, normal, an_app_can_drag_for_itself) {
	log_in();
	start_drag(NULL, 10);
	move_to(152, 32);
	assert_int_equal(other.exchange.motions, 0);
	assert_null(other.pointed);
	assert_int_equal(poop_stage_color(&stage, monitor, 152, 32), BLUE);
	move_to(62, 52);
	assert_int_in_range(app.exchange.motions, 1, 10);
	assert_int_equal(app.exchange.x, 60);
	release();
	assert_ptr_equal(app.pointed, left.surface);
	log_out();
}

POOP_TEST(drag_drop, edge, the_picture_may_go_early) {
	log_in();
	start_drag("hello", 10);
	wl_surface_destroy(app.exchange.picture);
	app.exchange.picture = NULL;
	sync_apps();
	assert_int_equal(poop_stage_color(&stage, monitor, 55, 55), RED);
	move_to(152, 32);
	release();
	assert_string_equal(poop_app_take(&other, &app), "hello");
	log_out();
}

POOP_TEST(drag_drop, edge, nowhere_is_no_target) {
	log_in();
	start_drag("hello", 0);
	move_to(0, 0); // on a border
	assert_null(app.exchange.below);
	release();
	assert_int_equal(app.exchange.refusals, 1);
	assert_false(app.exchange.is_dropped);
	move_to(52, 52);
	assert_ptr_equal(app.pointed, left.surface);
	log_out();
}

// Goes straight there. Then app also hears what the other one thinks of it.
static void move_by(int x, int y) {
	poop_move_mouse(0, x, y);
	poop_end_frame(0);
	sync_apps();
	sync_apps();
}

// So its cursor can show whether it makes sense to let go.
POOP_TEST(drag_drop, edge, the_app_knows_whether_it_is_welcome) {
	log_in();
	start_drag("hello", 0);
	move_by(100, 0);
	assert_ptr_equal(other.exchange.below, right.surface);
	assert_true(app.exchange.is_wanted);
	assert_int_equal(
		app.exchange.action, WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY);
	move_by(0, -52); // to the border above
	assert_null(other.exchange.below);
	assert_false(app.exchange.is_wanted);
	assert_int_equal(
		app.exchange.action, WL_DATA_DEVICE_MANAGER_DND_ACTION_NONE);
	move_by(0, 52);
	assert_true(app.exchange.is_wanted);
	release();
	assert_string_equal(poop_app_take(&other, &app), "hello");
	assert_int_equal(app.exchange.refusals, 0);
	log_out();
}

// It opens while something is dragged, and gets the keys afterwards.
POOP_TEST(drag_drop, edge, a_new_window_does_not_end_it) {
	log_in();
	struct poop_app_window window;
	start_drag("hello", 10);
	poop_app_open(&other, &window, WHITE);
	assert_true(window.is_active);
	assert_null(other.focused);
	move_to(52, 75);
	assert_int_equal(poop_stage_color(&stage, monitor, 55, 77), BLUE);
	move_to(152, 32);
	assert_ptr_equal(other.exchange.below, right.surface);
	poop_press(0, KEY_LEFTSHIFT);
	sync_apps();
	assert_string_equal(other.keys, "");
	release();
	assert_string_equal(poop_app_take(&other, &app), "hello");
	assert_null(app.focused);
	assert_ptr_equal(other.focused, window.surface);
	assert_string_equal(other.keys, "=42 "); // it is held
	log_out();
}

POOP_TEST(drag_drop, edge, shortcuts_still_work) {
	log_in();
	start_drag("hello", 0);
	poop_press(0, KEY_LEFTMETA);
	poop_tap(0, KEY_L);
	poop_release(0, KEY_LEFTMETA);
	sync_apps();
	assert_false(left.is_active);
	assert_true(right.is_active);
	assert_null(other.focused);
	move_to(152, 32);
	release();
	assert_string_equal(poop_app_take(&other, &app), "hello");
	assert_null(app.focused);
	assert_ptr_equal(other.focused, right.surface);
	assert_string_equal(other.keys, "");
	log_out();
}

// The app never saw the release.
POOP_TEST(drag_drop, edge, no_key_gets_stuck) {
	log_in();
	poop_press(0, KEY_LEFTSHIFT);
	sync_apps();
	assert_string_equal(app.keys, "+42 ");
	start_drag("hello", 0);
	poop_release(0, KEY_LEFTSHIFT);
	sync_apps();
	assert_string_equal(app.keys, "+42 ");
	int entries = app.entries;
	release();
	assert_ptr_equal(app.focused, left.surface);
	assert_int_equal(app.entries, entries + 1); // it starts afresh
	assert_string_equal(app.keys, "+42 ");
	log_out();
}

POOP_TEST(drag_drop, edge, other_buttons_do_nothing) {
	log_in();
	start_drag("hello", 0);
	move_to(152, 32);
	poop_press_right_button(0);
	poop_release_right_button(0);
	sync_apps();
	assert_ptr_equal(app.focused, left.surface);
	assert_string_equal(other.clicks, "");
	assert_ptr_equal(other.exchange.below, right.surface);
	release();
	assert_string_equal(poop_app_take(&other, &app), "hello");
	log_out();
}

// Otherwise, an app could take the mouse away at any time.
// What was dropped no longer hangs on the cursor then.
POOP_TEST(drag_drop, edge, another_button_may_stay_down) {
	log_in();
	start_drag("hello", 10);
	move_to(152, 32);
	poop_press_right_button(0);
	release();
	assert_true(other.exchange.is_dropped);
	move_to(52, 52);
	assert_null(app.exchange.below);
	assert_int_equal(poop_stage_color(&stage, monitor, 55, 55), RED);
	assert_string_equal(poop_app_take(&other, &app), "hello");
	poop_release_right_button(0);
	sync_apps();
	assert_int_equal(app.exchange.refusals, 0);
	click_at(152, 32);
	assert_ptr_equal(other.focused, right.surface);
	log_out();
}

POOP_TEST(drag_drop, failure, it_takes_a_held_button) {
	log_in();
	move_to(52, 52);
	poop_app_drag(&left, "hello", app.serial, 10, BLUE);
	assert_int_equal(app.exchange.refusals, 1);
	poop_app_drag(&left, NULL, app.serial, 10, BLUE);
	press();
	poop_app_drag(&left, "hello", app.serial + 1000, 10, BLUE);
	assert_int_equal(app.exchange.refusals, 2);
	assert_int_equal(poop_stage_color(&stage, monitor, 55, 55), RED);
	assert_ptr_equal(app.pointed, left.surface);
	release();
	poop_tap(0, KEY_A);
	sync_apps();
	assert_string_equal(app.keys, "+30 -30 ");
	log_out();
}

static void expect_only_the_other_app(void) {
	poop_app_sync(&other);
	poop_app_draw(&right, 196, 96);
	poop_stage_draw(&stage);
	poop_app_sync(&other);
	assert_null(other.exchange.below);
	assert_ptr_equal(other.pointed, right.surface);
	assert_ptr_equal(other.focused, right.surface);
	assert_int_equal(poop_stage_color(&stage, monitor, 152, 32), GREEN);
	release();
}

POOP_TEST(drag_drop, failure, a_crash_ends_it) {
	log_in();
	start_drag("hello", 10);
	move_to(152, 32);
	assert_ptr_equal(other.exchange.below, right.surface);
	poop_app_crash(&app);
	expect_only_the_other_app();
	log_out();
}

// Nobody else may hear of what an app drags only for itself.
POOP_TEST(drag_drop, failure, a_crash_ends_a_private_one) {
	log_in();
	start_drag(NULL, 10);
	move_to(152, 32);
	poop_app_crash(&app);
	expect_only_the_other_app();
	assert_int_equal(other.exchange.motions, 0);
	log_out();
}

// Otherwise, it would never learn that the button is up.
POOP_TEST(drag_drop, failure, a_menu_ends_it) {
	log_in();
	struct poop_app_window menu;
	start_drag("hello", 10);
	poop_app_open_menu(&left, &menu, 10, 10, 20, 20, true);
	assert_null(app.exchange.below);
	assert_true(menu.is_asked_to_close);
	assert_ptr_equal(app.pointed, left.surface);
	release();
	// The app does not care, but the other one gets the keys.
	click_at(150, 50);
	assert_null(app.focused);
	assert_ptr_equal(other.focused, right.surface);
	assert_ptr_equal(other.pointed, right.surface);
	poop_app_close(&menu);
	log_out();
}

POOP_TEST(drag_drop, failure, unplugging_the_mouse_ends_it) {
	log_in();
	start_drag("hello", 10);
	move_to(152, 32);
	poop_unplug_mouse(0);
	sync_apps();
	assert_null(other.exchange.below);
	assert_null(other.pointed);
	assert_int_equal(poop_stage_color(&stage, monitor, 152, 32), GREEN);
	poop_tap(0, KEY_A);
	sync_apps();
	assert_string_equal(app.keys, "+30 -30 ");
	log_out();
}

POOP_TEST(drag_drop, failure, a_shortage_ends_at_most_the_app) {
	log_in();
	bool has_worked = false;
	int calls = 0;
	while (!has_worked && calls < 1000) {
		struct poop_app unlucky;
		struct poop_app_window window;
		poop_app_start(&unlucky, stage.display);
		poop_app_open(&unlucky, &window, WHITE);
		sync_apps();
		move_to(150, 75);
		poop_press_button(0);
		poop_end_frame(0);
		poop_app_sync(&unlucky);
		calls_until_failure = ++calls;
		poop_app_drag(&window, "hello", unlucky.serial, 10, BLUE);
		has_worked = calls_until_failure > 0;
		calls_until_failure = 0;
		poop_release_button(0);
		poop_end_frame(0);
		poop_app_stop(&unlucky);
		sync_apps();
		assert_null(app.exchange.below);
		assert_null(other.exchange.below);
	}
	assert_int_in_range(calls, 5, 999);
	assert_false(app.is_broken);
	assert_false(other.is_broken);
	click_at(52, 52);
	assert_ptr_equal(app.focused, left.surface);
	log_out();
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(copy_paste, normal, the_next_app_gets_it),
		POOP_CASE(copy_paste, normal, selected_text_is_separate),
		POOP_CASE(copy_paste, edge, apps_without_the_focus_do_not_know),
		POOP_CASE(copy_paste, edge, the_last_one_counts),
		POOP_CASE(copy_paste, failure, it_takes_a_key_or_a_click),
		POOP_CASE(copy_paste, failure, it_goes_with_a_crash),
		POOP_CASE(drag_drop, normal, another_app_gets_it),
		POOP_CASE(drag_drop, normal, a_picture_follows_the_cursor),
		POOP_CASE(drag_drop, normal, an_app_can_drag_for_itself),
		POOP_CASE(drag_drop, edge, the_picture_may_go_early),
		POOP_CASE(drag_drop, edge, nowhere_is_no_target),
		POOP_CASE(drag_drop, edge, the_app_knows_whether_it_is_welcome),
		POOP_CASE(drag_drop, edge, a_new_window_does_not_end_it),
		POOP_CASE(drag_drop, edge, shortcuts_still_work),
		POOP_CASE(drag_drop, edge, no_key_gets_stuck),
		POOP_CASE(drag_drop, edge, other_buttons_do_nothing),
		POOP_CASE(drag_drop, edge, another_button_may_stay_down),
		POOP_CASE(drag_drop, failure, it_takes_a_held_button),
		POOP_CASE(drag_drop, failure, a_crash_ends_it),
		POOP_CASE(drag_drop, failure, a_crash_ends_a_private_one),
		POOP_CASE(drag_drop, failure, a_menu_ends_it),
		POOP_CASE(drag_drop, failure, unplugging_the_mouse_ends_it),
		POOP_CASE(drag_drop, failure, a_shortage_ends_at_most_the_app),
	};
	return POOP_RUN(cases);
}

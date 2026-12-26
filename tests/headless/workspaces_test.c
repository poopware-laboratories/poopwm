// Switches between workspaces, and looks at what the user would see.
#include "app.h"
#include "devices.h"
#include "extras.h"
#include "poop_test.h"
#include "stage.h"

#include "poopwm/core/shortcut.h"
#include "poopwm/platform/windows.h"

#include <wlr/types/wlr_output.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
	RED = 0xcc2222,
	GREEN = 0x22cc22,
	BLUE = 0x2222cc,
};

static struct poop_stage stage;
static struct wlr_output *monitor;
static struct poop_app app;
static struct poop_app other;
static struct poop_app_window red; // of app
static struct poop_app_window green; // of other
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

// The first app has a window that fills the monitor.
static void log_in(void) {
	poop_stage_open(&stage);
	monitor = poop_stage_add_monitor(&stage, 200, 100);
	poop_plug_keyboard(stage.backend, 0);
	poop_plug_mouse(stage.backend, 0);
	poop_app_start(&app, stage.display);
	poop_app_start(&other, stage.display);
	poop_app_open(&app, &red, RED);
	sync_apps();
}

static void log_out(void) {
	poop_app_stop(&other);
	poop_app_stop(&app);
	poop_stage_close(&stage);
}

// Together with Super, and with other keys that are held.
static void use_shortcut(uint32_t key) {
	poop_press(0, KEY_LEFTMETA);
	poop_tap(0, key);
	poop_release(0, KEY_LEFTMETA);
	sync_apps();
}

static void send(uint32_t key) {
	poop_press(0, KEY_LEFTSHIFT);
	use_shortcut(key);
	poop_release(0, KEY_LEFTSHIFT);
	sync_apps();
}

// The same with a window of the other app on the second workspace, which is
// shown.
static void log_in_with_two(void) {
	log_in();
	use_shortcut(KEY_2);
	poop_app_open(&other, &green, GREEN);
	sync_apps();
	assert_ptr_equal(other.focused, green.surface);
}

static uint32_t color_at(int x, int y) {
	return poop_stage_color(&stage, monitor, x, y);
}

static void point_at(int x, int y) {
	poop_move_mouse_home(0);
	poop_move_mouse(0, x, y);
	poop_end_frame(0);
	sync_apps();
}

static void click(int x, int y) {
	point_at(x, y);
	poop_press_button(0);
	poop_end_frame(0);
	poop_release_button(0);
	poop_end_frame(0);
	sync_apps();
}

POOP_TEST(app_workspaces, normal, super_and_a_digit_show_one) {
	log_in_with_two();
	assert_int_equal(color_at(100, 50), GREEN);
	assert_null(app.focused);
	use_shortcut(KEY_1);
	assert_int_equal(color_at(100, 50), RED);
	assert_ptr_equal(app.focused, red.surface);
	assert_null(other.focused);
	use_shortcut(KEY_3);
	assert_int_not_equal(color_at(100, 50), RED);
	assert_int_not_equal(color_at(100, 50), GREEN);
	assert_null(app.focused);
	assert_null(other.focused);
	log_out();
}

POOP_TEST(app_workspaces, normal, with_shift_the_window_goes_there) {
	log_in();
	poop_app_open(&other, &green, GREEN);
	sync_apps();
	assert_int_equal(green.width, 96);
	send(KEY_2);
	assert_int_equal(red.width, 196);
	assert_int_equal(green.width, 196); // it knows before it is shown
	assert_ptr_equal(app.focused, red.surface);
	poop_app_draw(&red, 196, 96);
	poop_app_draw(&green, 196, 96);
	assert_int_equal(color_at(150, 50), RED);
	use_shortcut(KEY_2);
	assert_int_equal(color_at(150, 50), GREEN);
	assert_ptr_equal(other.focused, green.surface);
	log_out();
}

POOP_TEST(app_workspaces, edge, the_other_monitor_stays) {
	log_in();
	struct wlr_output *second = poop_stage_add_monitor(&stage, 120, 80);
	poop_app_open(&other, &green, GREEN);
	sync_apps();
	poop_press(0, KEY_LEFTSHIFT);
	use_shortcut(KEY_L);
	poop_release(0, KEY_LEFTSHIFT);
	poop_app_draw(&green, green.width, green.height);
	assert_int_equal(poop_stage_color(&stage, second, 50, 50), GREEN);
	use_shortcut(KEY_2);
	assert_int_not_equal(poop_stage_color(&stage, second, 50, 50), GREEN);
	assert_int_equal(color_at(100, 50), RED);
	log_out();
}

// So that its picture fits at once when the user comes back.
POOP_TEST(app_workspaces, edge, a_hidden_window_learns_its_new_size) {
	log_in_with_two();
	poop_stage_resize_monitor(monitor, 300, 150);
	sync_apps();
	assert_int_equal(red.width, 296);
	assert_int_equal(red.height, 146);
	log_out();
}

// The mouse did not move, but what is below it did.
POOP_TEST(app_workspaces, edge, the_mouse_is_in_the_one_that_is_shown) {
	log_in_with_two();
	point_at(100, 50);
	assert_ptr_equal(other.pointed, green.surface);
	use_shortcut(KEY_1);
	poop_stage_draw(&stage);
	sync_apps();
	assert_null(other.pointed);
	assert_ptr_equal(app.pointed, red.surface);
	log_out();
}

POOP_TEST(app_workspaces, edge, a_menu_does_not_stay_behind) {
	log_in_with_two();
	struct poop_app_window menu;
	poop_app_open_menu(&green, &menu, 50, 20, 60, 40, false);
	poop_app_draw(&menu, 60, 40);
	sync_apps();
	use_shortcut(KEY_1);
	for (int x = 5; x < 195; x += 10)
		for (int y = 5; y < 95; y += 10)
			assert_int_equal(color_at(x, y), RED);
	poop_app_close(&menu);
	log_out();
}

POOP_TEST(app_workspaces, edge, a_window_in_hand_comes_along) {
	log_in_with_two();
	struct poop_app_window dialog;
	poop_app_open_dialog(&other, &green, &dialog, BLUE, 60, 40);
	sync_apps();
	assert_int_equal(color_at(100, 50), BLUE);
	point_at(100, 50);
	poop_press(0, KEY_LEFTMETA);
	poop_press_button(0);
	poop_end_frame(0);
	poop_tap(0, KEY_1);
	poop_release(0, KEY_LEFTMETA);
	sync_apps();
	assert_int_equal(color_at(100, 50), BLUE);
	assert_int_equal(color_at(10, 50), RED);
	poop_move_mouse(0, 40, 0);
	poop_end_frame(0);
	sync_apps();
	assert_int_equal(color_at(165, 50), BLUE);
	assert_int_equal(color_at(75, 50), RED);
	poop_release_button(0);
	poop_end_frame(0);
	sync_apps();
	assert_ptr_equal(other.focused, dialog.surface);
	log_out();
}

POOP_TEST(app_workspaces, failure, a_hidden_app_may_crash) {
	log_in_with_two();
	poop_app_crash(&app);
	poop_app_sync(&other);
	assert_int_equal(color_at(100, 50), GREEN);
	assert_ptr_equal(other.focused, green.surface);
	poop_press(0, KEY_LEFTMETA);
	poop_tap(0, KEY_1);
	poop_release(0, KEY_LEFTMETA);
	poop_app_sync(&other);
	assert_null(other.focused);
	assert_int_not_equal(color_at(100, 50), GREEN);
	log_out();
}

POOP_TEST(app_workspaces, failure, without_memory_nothing_changes) {
	log_in_with_two();
	for (int calls = 1; calls <= 2; calls++) {
		calls_until_failure = calls;
		assert_true(
			poop_windows_handle(stage.windows, POOP_SHORTCUT_WORKSPACE_3));
		calls_until_failure = 0;
		sync_apps();
		assert_int_equal(color_at(100, 50), GREEN);
		assert_ptr_equal(other.focused, green.surface);
	}
	use_shortcut(KEY_3);
	assert_null(other.focused);
	log_out();
}

// Such as a click on a link, which another app opens.
POOP_TEST(hidden_app, normal, a_click_can_lead_there) {
	log_in_with_two();
	char token[POOP_TOKEN_SIZE];
	click(100, 50);
	poop_app_ask_for_token(&other, other.serial, token);
	poop_app_ask_for_focus(&red, token);
	sync_apps();
	assert_int_equal(color_at(100, 50), RED);
	assert_ptr_equal(app.focused, red.surface);
	assert_null(other.focused);
	log_out();
}

// Whether a border of this color calls for the user.
static bool is_loud(uint32_t color) {
	return color >> 16U > 0xc0 && (color & 0xffU) < 0x40;
}

POOP_TEST(hidden_app, edge, its_new_dialog_waits_there) {
	log_in_with_two();
	struct poop_app_window dialog;
	poop_app_open_dialog(&app, &red, &dialog, BLUE, 60, 40);
	sync_apps();
	assert_int_equal(color_at(100, 50), GREEN);
	assert_ptr_equal(other.focused, green.surface);
	use_shortcut(KEY_1);
	assert_int_equal(color_at(100, 50), BLUE);
	assert_ptr_equal(app.focused, dialog.surface);
	log_out();
}

POOP_TEST(hidden_app, edge, it_covers_only_its_own_workspace) {
	log_in_with_two();
	poop_app_set_fullscreen(&red, true);
	sync_apps();
	assert_true(red.is_fullscreen);
	assert_int_equal(color_at(100, 50), GREEN);
	assert_ptr_equal(other.focused, green.surface);
	use_shortcut(KEY_1);
	poop_app_draw(&red, 200, 100);
	assert_int_equal(color_at(0, 0), RED);
	log_out();
}

// It is marked instead, for when the user comes back.
POOP_TEST(hidden_app, failure, it_can_not_come_uninvited) {
	log_in();
	struct poop_app_window blue;
	poop_app_open(&app, &blue, BLUE);
	use_shortcut(KEY_2);
	poop_app_open(&other, &green, GREEN);
	sync_apps();
	char token[POOP_TOKEN_SIZE];
	poop_app_ask_for_token(&app, 0, token);
	poop_app_ask_for_focus(&red, token);
	sync_apps();
	assert_int_equal(color_at(100, 50), GREEN);
	assert_ptr_equal(other.focused, green.surface);
	use_shortcut(KEY_1);
	assert_ptr_equal(app.focused, blue.surface);
	assert_true(is_loud(color_at(0, 50)));
	assert_false(is_loud(color_at(199, 50)));
	log_out();
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(app_workspaces, normal, super_and_a_digit_show_one),
		POOP_CASE(app_workspaces, normal, with_shift_the_window_goes_there),
		POOP_CASE(app_workspaces, edge, the_other_monitor_stays),
		POOP_CASE(app_workspaces, edge, a_hidden_window_learns_its_new_size),
		POOP_CASE(app_workspaces, edge, the_mouse_is_in_the_one_that_is_shown),
		POOP_CASE(app_workspaces, edge, a_menu_does_not_stay_behind),
		POOP_CASE(app_workspaces, edge, a_window_in_hand_comes_along),
		POOP_CASE(app_workspaces, failure, a_hidden_app_may_crash),
		POOP_CASE(app_workspaces, failure, without_memory_nothing_changes),
		POOP_CASE(hidden_app, normal, a_click_can_lead_there),
		POOP_CASE(hidden_app, edge, its_new_dialog_waits_there),
		POOP_CASE(hidden_app, edge, it_covers_only_its_own_workspace),
		POOP_CASE(hidden_app, failure, it_can_not_come_uninvited),
	};
	return POOP_RUN(cases);
}

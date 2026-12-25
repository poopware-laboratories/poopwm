// Moves a mouse and presses keys, and looks at what real apps get from it.
#include "app.h"
#include "devices.h"
#include "poop_test.h"
#include "stage.h"

#include "poopwm/platform/input.h"

#include <wayland-server-core.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_pointer.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
	RED = 0xcc2222,
	GREEN = 0x22cc22,
	WHITE = 0xffffff, // menus
};

static struct poop_stage stage;
static struct wlr_output *monitor;
static struct poop_app app;
static struct poop_app other;
static struct poop_app_window left; // of app, with 96 x 96 pixels
static struct poop_app_window right; // of other, just as large
static int usual_width; // of the cursor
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

// Two apps with a window each. The right one has the focus.
static void log_in(void) {
	poop_stage_open(&stage);
	monitor = poop_stage_add_monitor(&stage, 200, 100);
	poop_plug_keyboard(stage.backend, 0);
	poop_plug_mouse(stage.backend, 0);
	poop_move_mouse_home(0); // on a border
	poop_app_start(&app, stage.display);
	poop_app_start(&other, stage.display);
	poop_app_open(&app, &left, RED);
	poop_app_open(&other, &right, GREEN);
	sync_apps();
	poop_app_draw(&left, 96, 96);
	usual_width = poop_stage_cursor_width(monitor);
	assert_int_in_range(usual_width, 8, 24);
}

static void log_out(void) {
	poop_app_stop(&other);
	poop_app_stop(&app);
	poop_stage_close(&stage);
}

static void move_to(int x, int y) {
	poop_move_mouse_home(0);
	poop_move_mouse(0, x, y);
	poop_end_frame(0);
	sync_apps();
}

static void press_button(void) {
	poop_press_button(0);
	poop_end_frame(0);
	sync_apps();
}

static void release_button(void) {
	poop_release_button(0);
	poop_end_frame(0);
	sync_apps();
}

static void expect_pointer(const struct poop_app *owner,
	const struct poop_app_window *window, int x, int y) {
	assert_non_null(owner->pointed);
	assert_ptr_equal(owner->pointed, window->surface);
	assert_int_equal(owner->x, x);
	assert_int_equal(owner->y, y);
}

POOP_TEST(app_pointer, normal, it_goes_to_the_app_below_the_cursor) {
	log_in();
	assert_null(app.pointed);
	move_to(12, 22);
	expect_pointer(&app, &left, 10, 20);
	assert_null(other.pointed);
	move_to(22, 32);
	expect_pointer(&app, &left, 20, 30);
	move_to(152, 52);
	expect_pointer(&other, &right, 50, 50);
	assert_null(app.pointed);
	move_to(0, 0);
	assert_null(other.pointed);
	log_out();
}

// Such as that of a virtual machine.
POOP_TEST(app_pointer, edge, some_mice_know_where_they_are) {
	log_in();
	struct wlr_pointer *mouse = poop_mouse(0);
	struct wlr_pointer_motion_absolute_event event = {
		.pointer = mouse, .x = 0.25, .y = 0.5};
	wl_signal_emit_mutable(&mouse->events.motion_absolute, &event);
	sync_apps();
	expect_pointer(&app, &left, 48, 48);
	log_out();
}

POOP_TEST(app_pointer, normal, the_click_that_focuses_also_counts) {
	log_in();
	move_to(50, 50);
	assert_null(app.focused);
	press_button();
	assert_ptr_equal(app.focused, left.surface);
	release_button();
	assert_string_equal(app.clicks, "+272 -272 ");
	assert_string_equal(other.clicks, "");
	log_out();
}

// To select text up to the edge, one does not have to stop exactly there.
POOP_TEST(app_pointer, edge, dragging_out_of_a_window_works) {
	log_in();
	move_to(52, 52);
	press_button();
	poop_move_mouse(0, 100, 10);
	poop_end_frame(0);
	sync_apps();
	expect_pointer(&app, &left, 150, 60);
	assert_null(other.pointed);
	release_button();
	assert_string_equal(app.clicks, "+272 -272 ");
	assert_null(app.pointed);
	expect_pointer(&other, &right, 50, 60);
	assert_string_equal(other.clicks, "");
	log_out();
}

// Windows come, go and move without any help from the mouse.
POOP_TEST(app_pointer, edge, a_window_may_come_to_the_cursor) {
	log_in();
	move_to(152, 52);
	poop_app_close(&right);
	poop_stage_draw(&stage);
	sync_apps();
	assert_null(app.pointed); // it has not drawn that far yet
	poop_app_draw(&left, 196, 96);
	poop_stage_draw(&stage);
	sync_apps();
	expect_pointer(&app, &left, 150, 50);
	log_out();
}

POOP_TEST(app_pointer, edge, the_window_may_move_instead) {
	log_in();
	move_to(152, 52);
	expect_pointer(&other, &right, 50, 50);
	poop_app_close(&left);
	poop_app_draw(&right, 196, 96);
	int frames = other.frames;
	poop_stage_draw(&stage);
	sync_apps();
	expect_pointer(&other, &right, 150, 50);
	assert_true(other.frames > frames); // or the app would wait for more
	frames = other.frames;
	poop_stage_draw(&stage);
	sync_apps();
	assert_int_equal(other.frames, frames); // nothing has changed
	log_out();
}

POOP_TEST(app_pointer, edge, a_later_mouse_finds_the_window) {
	log_in();
	move_to(52, 52);
	poop_unplug_mouse(0);
	sync_apps();
	assert_null(app.pointer);
	poop_plug_mouse(stage.backend, 0);
	sync_apps();
	expect_pointer(&app, &left, 50, 50);
	// Until the app chooses another one.
	assert_int_equal(poop_stage_cursor_width(monitor), usual_width);
	log_out();
}

POOP_TEST(app_pointer, failure, a_crash_does_not_keep_it) {
	log_in();
	move_to(152, 52);
	press_button();
	poop_app_crash(&other);
	poop_app_sync(&app);
	poop_app_draw(&left, 196, 96);
	poop_stage_draw(&stage);
	poop_app_sync(&app);
	expect_pointer(&app, &left, 150, 50);
	poop_release_button(0);
	poop_end_frame(0);
	poop_app_sync(&app);
	assert_string_equal(app.clicks, ""); // it was not pressed there
	log_out();
}

POOP_TEST(app_keys, normal, they_go_to_the_app_with_the_focus) {
	log_in();
	poop_tap(0, KEY_A);
	sync_apps();
	assert_string_equal(other.keys, "+30 -30 ");
	assert_string_equal(app.keys, "");
	// The app itself repeats a key that is held.
	assert_int_equal(other.repetitions, 25);
	poop_input_focus(stage.input, NULL);
	poop_tap(0, KEY_A);
	sync_apps();
	assert_null(other.focused);
	assert_string_equal(other.keys, "+30 -30 ");
	log_out();
}

// H was for us, so the app must not think that somebody holds it.
POOP_TEST(app_keys, edge, those_of_shortcuts_stay_unknown) {
	log_in();
	poop_press(0, KEY_LEFTMETA);
	poop_press(0, KEY_H);
	sync_apps();
	assert_ptr_equal(app.focused, left.surface);
	poop_release(0, KEY_H);
	poop_release(0, KEY_LEFTMETA);
	poop_tap(0, KEY_A);
	sync_apps();
	assert_string_equal(app.keys, "=125 -125 +30 -30 ");
	assert_string_equal(other.keys, "+125 ");
	log_out();
}

POOP_TEST(app_keys, failure, nobody_gets_those_of_a_crashed_app) {
	log_in();
	poop_app_crash(&other);
	poop_app_sync(&app);
	assert_ptr_equal(app.focused, left.surface);
	poop_app_hide(&left);
	poop_tap(0, KEY_A);
	poop_app_sync(&app);
	assert_null(app.focused);
	assert_string_equal(app.keys, "");
	log_out();
}

POOP_TEST(app_cursor, normal, the_app_below_it_decides_how_it_looks) {
	log_in();
	move_to(50, 50);
	assert_int_equal(poop_stage_cursor_width(monitor), usual_width);
	poop_app_set_cursor(&app, 40);
	assert_int_equal(poop_stage_cursor_width(monitor), 40);
	log_out();
}

POOP_TEST(app_cursor, edge, elsewhere_it_looks_as_usual) {
	log_in();
	move_to(50, 50);
	poop_app_set_cursor(&app, 40);
	move_to(0, 0);
	assert_int_equal(poop_stage_cursor_width(monitor), usual_width);
	log_out();
}

// By then, nobody has the pointer any more.
POOP_TEST(app_cursor, edge, it_outlives_the_app) {
	log_in();
	move_to(150, 50);
	poop_app_set_cursor(&other, 40);
	assert_int_equal(poop_stage_cursor_width(monitor), 40);
	poop_app_crash(&other);
	poop_stage_draw(&stage);
	assert_int_equal(poop_stage_cursor_width(monitor), usual_width);
	log_out();
}

POOP_TEST(app_cursor, failure, other_apps_can_not_change_it) {
	log_in();
	move_to(50, 50);
	poop_app_set_cursor(&app, 40);
	move_to(150, 50);
	poop_app_set_cursor(&other, 42);
	assert_int_equal(poop_stage_cursor_width(monitor), 42);
	poop_app_set_cursor(&app, 44);
	assert_int_equal(poop_stage_cursor_width(monitor), 42);
	log_out();
}

POOP_TEST(menus, normal, they_cover_other_windows) {
	log_in();
	struct poop_app_window menu;
	struct poop_app_window submenu;
	poop_app_open_menu(&left, &menu, 80, 10, 40, 40, false);
	assert_int_equal(menu.x, 80);
	assert_int_equal(menu.y, 10);
	assert_int_equal(poop_stage_color(&stage, monitor, 82, 12), WHITE);
	assert_int_equal(poop_stage_color(&stage, monitor, 121, 51), WHITE);
	assert_int_equal(poop_stage_color(&stage, monitor, 81, 12), RED);
	assert_int_equal(poop_stage_color(&stage, monitor, 122, 51), GREEN);
	poop_app_open_menu(&menu, &submenu, 40, 5, 20, 20, false);
	assert_int_equal(poop_stage_color(&stage, monitor, 122, 17), WHITE);
	assert_int_equal(poop_stage_color(&stage, monitor, 122, 16), GREEN);
	poop_app_close(&submenu);
	poop_app_close(&menu);
	assert_int_equal(poop_stage_color(&stage, monitor, 82, 12), RED);
	log_out();
}

POOP_TEST(menus, normal, a_click_elsewhere_closes_them) {
	log_in();
	struct poop_app_window menu;
	move_to(50, 50);
	press_button();
	release_button();
	poop_app_open_menu(&left, &menu, 10, 10, 20, 20, true);
	move_to(20, 20);
	expect_pointer(&app, &menu, 8, 8);
	press_button();
	release_button();
	assert_false(menu.is_asked_to_close);
	assert_string_equal(app.clicks, "+272 -272 +272 -272 ");
	move_to(150, 50);
	press_button();
	assert_true(menu.is_asked_to_close);
	assert_ptr_equal(other.focused, right.surface);
	assert_string_equal(other.clicks, "+272 ");
	log_out();
}

// Even if it covers another one.
POOP_TEST(menus, normal, a_click_on_one_focuses_its_window) {
	log_in();
	struct poop_app_window menu;
	poop_app_open_menu(&left, &menu, 80, 10, 40, 40, false);
	assert_null(app.focused);
	move_to(110, 20);
	press_button();
	assert_ptr_equal(app.focused, left.surface);
	expect_pointer(&app, &menu, 28, 8);
	log_out();
}

POOP_TEST(menus, edge, they_stay_on_the_monitor) {
	log_in();
	struct poop_app_window menu;
	struct poop_app_window submenu;
	poop_app_open_menu(&right, &menu, 80, 80, 40, 40, false);
	assert_int_equal(menu.x, 200 - 102 - 40);
	assert_int_equal(menu.y, 100 - 2 - 40);
	assert_int_equal(poop_stage_color(&stage, monitor, 199, 99), WHITE);
	poop_app_open_menu(&menu, &submenu, 30, 0, 20, 20, false);
	assert_int_equal(submenu.x, 20);
	assert_int_equal(submenu.y, 0);
	poop_app_close(&submenu);
	poop_app_move_menu(&menu, 20, 90);
	assert_int_equal(menu.x, 20);
	assert_int_equal(menu.y, 100 - 2 - 40);
	assert_int_equal(poop_stage_color(&stage, monitor, 122, 99), WHITE);
	log_out();
}

// The keys would still go to the app with the menu.
POOP_TEST(menus, edge, a_shortcut_closes_them) {
	log_in();
	struct poop_app_window menu;
	move_to(50, 50);
	press_button();
	release_button();
	poop_app_open_menu(&left, &menu, 10, 10, 20, 20, true);
	poop_press(0, KEY_LEFTMETA);
	poop_tap(0, KEY_L);
	poop_release(0, KEY_LEFTMETA);
	poop_tap(0, KEY_A);
	sync_apps();
	assert_true(menu.is_asked_to_close);
	assert_ptr_equal(other.focused, right.surface);
	assert_string_equal(other.keys, "=125 -125 +30 -30 ");
	log_out();
}

POOP_TEST(menus, failure, they_go_with_their_window) {
	log_in();
	struct poop_app_window menu;
	struct poop_app_window submenu;
	poop_app_open_menu(&right, &menu, 10, 10, 30, 30, false);
	poop_app_open_menu(&menu, &submenu, 10, 10, 30, 30, false);
	assert_int_equal(poop_stage_color(&stage, monitor, 125, 25), WHITE);
	poop_app_crash(&other);
	poop_app_sync(&app);
	assert_false(app.is_broken);
	poop_app_draw(&left, 196, 96);
	assert_int_equal(poop_stage_color(&stage, monitor, 125, 25), RED);
	log_out();
}

// That is a mistake in the app, and only it may suffer from it.
POOP_TEST(menus, failure, one_may_outlive_its_window) {
	log_in();
	struct poop_app_window menu;
	struct poop_app_window submenu;
	poop_app_open_menu(&right, &menu, 10, 10, 30, 30, false);
	poop_app_forget_menus(&right);
	poop_app_open_menu(&menu, &submenu, 10, 10, 30, 30, false);
	poop_app_move_menu(&menu, 20, 20);
	sync_apps();
	assert_ptr_equal(app.focused, left.surface);
	poop_app_draw(&left, 196, 96);
	assert_int_equal(poop_stage_color(&stage, monitor, 125, 25), RED);
	assert_false(app.is_broken);
	log_out();
}

POOP_TEST(menus, failure, one_may_outlive_a_window_that_was_never_drawn) {
	log_in();
	struct poop_app_window window;
	struct poop_app_window menu;
	struct poop_app_window submenu;
	poop_app_prepare(&other, &window);
	poop_app_open_menu(&window, &menu, 10, 10, 30, 30, false);
	assert_int_equal(menu.configures, 1);
	poop_app_forget_menus(&window);
	poop_app_open_menu(&menu, &submenu, 10, 10, 30, 30, false);
	poop_app_move_menu(&menu, 20, 20);
	assert_ptr_equal(other.focused, right.surface);
	assert_int_equal(poop_stage_color(&stage, monitor, 125, 25), GREEN);
	assert_false(app.is_broken);
	log_out();
}

// The app may have to go, but nobody else.
POOP_TEST(menus, failure, opening_one_without_memory_ends_only_the_app) {
	log_in();
	bool has_worked = false;
	int calls = 0;
	while (!has_worked && calls < 1000) {
		struct poop_app unlucky;
		struct poop_app_window window;
		struct poop_app_window menu;
		poop_app_start(&unlucky, stage.display);
		poop_app_open(&unlucky, &window, GREEN);
		calls_until_failure = ++calls;
		poop_app_open_menu(&window, &menu, 0, 0, 10, 10, false);
		has_worked = calls_until_failure > 0;
		calls_until_failure = 0;
		// Waiting for an answer that never comes would be worse than an end.
		assert_true(unlucky.is_broken || menu.configures > 0);
		poop_app_stop(&unlucky);
	}
	assert_int_in_range(calls, 5, 999);
	sync_apps();
	assert_false(app.is_broken);
	assert_false(other.is_broken);
	assert_true(right.is_active);
	log_out();
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(app_pointer, normal, it_goes_to_the_app_below_the_cursor),
		POOP_CASE(app_pointer, normal, the_click_that_focuses_also_counts),
		POOP_CASE(app_pointer, edge, dragging_out_of_a_window_works),
		POOP_CASE(app_pointer, edge, a_window_may_come_to_the_cursor),
		POOP_CASE(app_pointer, edge, the_window_may_move_instead),
		POOP_CASE(app_pointer, edge, a_later_mouse_finds_the_window),
		POOP_CASE(app_pointer, edge, some_mice_know_where_they_are),
		POOP_CASE(app_pointer, failure, a_crash_does_not_keep_it),
		POOP_CASE(app_keys, normal, they_go_to_the_app_with_the_focus),
		POOP_CASE(app_keys, edge, those_of_shortcuts_stay_unknown),
		POOP_CASE(app_keys, failure, nobody_gets_those_of_a_crashed_app),
		POOP_CASE(app_cursor, normal, the_app_below_it_decides_how_it_looks),
		POOP_CASE(app_cursor, edge, elsewhere_it_looks_as_usual),
		POOP_CASE(app_cursor, edge, it_outlives_the_app),
		POOP_CASE(app_cursor, failure, other_apps_can_not_change_it),
		POOP_CASE(menus, normal, they_cover_other_windows),
		POOP_CASE(menus, normal, a_click_elsewhere_closes_them),
		POOP_CASE(menus, normal, a_click_on_one_focuses_its_window),
		POOP_CASE(menus, edge, they_stay_on_the_monitor),
		POOP_CASE(menus, edge, a_shortcut_closes_them),
		POOP_CASE(menus, failure, they_go_with_their_window),
		POOP_CASE(menus, failure, one_may_outlive_its_window),
		POOP_CASE(
			menus, failure, one_may_outlive_a_window_that_was_never_drawn),
		POOP_CASE(menus, failure, opening_one_without_memory_ends_only_the_app),
	};
	return POOP_RUN(cases);
}

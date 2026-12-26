// A program such as wtype or wlrctl, which types and clicks for the user, and
// two apps with a window each. Its keyboard has a layout of its own, with
// letters that ours lacks.
#include "app.h"
#include "devices.h"
#include "poop_test.h"
#include "stage.h"

#include "poopwm/core/shortcut.h"

#include <wayland-client-protocol.h>
#include <wayland-util.h>
#include <wlr/types/wlr_output.h>

#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/wait.h>
#include <unistd.h>
#include <virtual-keyboard-unstable-v1-client-protocol.h>
#include <wlr-virtual-pointer-unstable-v1-client-protocol.h>

enum {
	RED = 0xcc2222,
	GREEN = 0x22cc22,
	KEY_ACCENT = 1, // on the program's keyboard
	KEY_RETURN = 2,
	SHIFT = 1, // as bits, as everywhere
	LOGO = 64,
};

static const char layout[] =
	"xkb_keymap {"
	"xkb_keycodes \"test\" { minimum = 8; maximum = 255; <A> = 9; <B> = 10; };"
	"xkb_types \"test\" { include \"complete\" };"
	"xkb_compatibility \"test\" { include \"complete\" };"
	"xkb_symbols \"test\" {"
	"key <A> { [ eacute, Eacute ] };"
	"key <B> { [ Return ] };"
	"};"
	"};";

struct program {
	struct poop_app app;
	struct zwp_virtual_keyboard_manager_v1 *manager;
	struct zwp_virtual_keyboard_v1 *keyboard;
	struct zwlr_virtual_pointer_manager_v1 *mice;
	struct zwlr_virtual_pointer_v1 *mouse; // or NULL
};

static struct poop_stage stage;
static struct wlr_output *monitor;
static struct program program;
static struct poop_app app;
static struct poop_app other;
static struct poop_app_window left; // of app
static struct poop_app_window right; // of other, which has the focus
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

static void sync_all(void) {
	poop_app_sync(&program.app);
	poop_app_sync(&app);
	poop_app_sync(&other);
}

static void plug_keyboard(void) {
	program.keyboard = zwp_virtual_keyboard_manager_v1_create_virtual_keyboard(
		program.manager, program.app.seat);
	assert_non_null(program.keyboard);
}

static void unplug_keyboard(void) {
	zwp_virtual_keyboard_v1_destroy(program.keyboard);
	program.keyboard = NULL;
}

// Says that the layout has this size.
static void set_layout_of_size(uint32_t size) {
	FILE *file = tmpfile();
	assert_non_null(file);
	assert_int_equal(fwrite(layout, 1, sizeof(layout), file), sizeof(layout));
	assert_int_equal(fflush(file), 0);
	zwp_virtual_keyboard_v1_keymap(
		program.keyboard, WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1, fileno(file), size);
	poop_app_sync(&program.app);
	(void)fclose(file);
}

static void set_layout(void) { set_layout_of_size(sizeof(layout)); }

static void start_program(void) {
	program = (struct program){0};
	poop_app_start(&program.app, stage.display);
	program.manager = poop_app_bind(
		&program.app, &zwp_virtual_keyboard_manager_v1_interface, 1);
	plug_keyboard();
	set_layout();
	program.mice = poop_app_bind(
		&program.app, &zwlr_virtual_pointer_manager_v1_interface, 2);
}

static void stop_program(void) {
	if (program.keyboard != NULL)
		unplug_keyboard();
	zwp_virtual_keyboard_manager_v1_destroy(program.manager);
	if (program.mouse != NULL)
		zwlr_virtual_pointer_v1_destroy(program.mouse);
	zwlr_virtual_pointer_manager_v1_destroy(program.mice);
	poop_app_stop(&program.app);
}

static void log_in(void) {
	poop_stage_open(&stage);
	monitor = poop_stage_add_monitor(&stage, 200, 100);
	poop_plug_keyboard(stage.backend, 0);
	poop_app_start(&app, stage.display);
	poop_app_start(&other, stage.display);
	poop_app_open(&app, &left, RED);
	poop_app_open(&other, &right, GREEN);
	start_program();
	sync_all();
	assert_ptr_equal(other.focused, right.surface);
}

static void log_out(void) {
	stop_program();
	poop_app_stop(&other);
	poop_app_stop(&app);
	poop_stage_close(&stage);
}

static void send_key(uint32_t key, enum wl_keyboard_key_state state) {
	static uint32_t time;
	zwp_virtual_keyboard_v1_key(program.keyboard, ++time, key, state);
	sync_all();
}

static void press(uint32_t key) {
	send_key(key, WL_KEYBOARD_KEY_STATE_PRESSED);
}

static void release(uint32_t key) {
	send_key(key, WL_KEYBOARD_KEY_STATE_RELEASED);
}

static void tap(uint32_t key) {
	press(key);
	release(key);
}

// Replaces those that the program held before.
static void hold(uint32_t modifiers) {
	zwp_virtual_keyboard_v1_modifiers(program.keyboard, modifiers, 0, 0, 0);
	sync_all();
}

static void tap_real(uint32_t key) {
	poop_tap(0, key);
	sync_all();
}

// NULL is all monitors.
static void plug_mouse(struct wl_output *where) {
	program.mouse =
		zwlr_virtual_pointer_manager_v1_create_virtual_pointer_with_output(
			program.mice, program.app.seat, where);
	assert_non_null(program.mouse);
	sync_all();
}

static void end_frame(void) {
	zwlr_virtual_pointer_v1_frame(program.mouse);
	sync_all();
}

// If all that it can reach were this large.
static void point(uint32_t x, uint32_t y, uint32_t width, uint32_t height) {
	zwlr_virtual_pointer_v1_motion_absolute(
		program.mouse, 0, x, y, width, height);
	end_frame();
}

static void move(int x, int y) {
	zwlr_virtual_pointer_v1_motion(
		program.mouse, 0, wl_fixed_from_int(x), wl_fixed_from_int(y));
	end_frame();
}

static void press_button(void) {
	zwlr_virtual_pointer_v1_button(
		program.mouse, 0, BUTTON_LEFT, WL_POINTER_BUTTON_STATE_PRESSED);
	end_frame();
}

static void release_button(void) {
	zwlr_virtual_pointer_v1_button(
		program.mouse, 0, BUTTON_LEFT, WL_POINTER_BUTTON_STATE_RELEASED);
	end_frame();
}

static void make_dark(void) {
	struct wlr_output_state state;
	wlr_output_state_init(&state);
	wlr_output_state_set_enabled(&state, false);
	assert_true(wlr_output_commit_state(monitor, &state));
	wlr_output_state_finish(&state);
	assert_false(monitor->enabled);
}

POOP_TEST(typing, normal, the_app_with_the_focus_gets_it) {
	log_in();
	tap(KEY_ACCENT);
	hold(SHIFT);
	tap(KEY_ACCENT);
	assert_string_equal(other.typed, "éÉ");
	assert_string_equal(other.keys, "+1 -1 +1 -1 ");
	assert_int_equal(other.repetitions, 25);
	assert_string_equal(app.keys, "");
	log_out();
}

POOP_TEST(typing, normal, the_real_keyboard_keeps_its_layout) {
	log_in();
	tap(KEY_ACCENT);
	tap_real(KEY_A);
	tap(KEY_ACCENT);
	stop_program();
	poop_tap(0, KEY_A);
	poop_app_sync(&other);
	assert_string_equal(other.typed, "éaéa");
	start_program();
	log_out();
}

POOP_TEST(typing, normal, shortcuts_work) {
	log_in();
	hold(LOGO);
	tap(KEY_RETURN);
	hold(0);
	assert_int_equal(stage.unhandled, POOP_SHORTCUT_TERMINAL);
	assert_string_equal(other.keys, "");
	tap(KEY_RETURN);
	assert_string_equal(other.keys, "+2 -2 ");
	log_out();
}

// An app that sees a key go down, but not up, repeats it forever.
POOP_TEST(typing, edge, a_shortcut_may_be_pressed_twice) {
	log_in();
	hold(LOGO);
	press(KEY_RETURN);
	press(KEY_RETURN);
	release(KEY_RETURN);
	hold(0);
	assert_int_equal(stage.unhandled, POOP_SHORTCUT_TERMINAL);
	tap(KEY_RETURN);
	assert_string_equal(other.keys, "+2 -2 ");
	log_out();
}

// The same number is another key on each keyboard.
POOP_TEST(typing, edge, a_shortcut_hides_only_its_own_key) {
	log_in();
	hold(LOGO);
	press(KEY_RETURN);
	assert_int_equal(stage.unhandled, POOP_SHORTCUT_TERMINAL);
	tap_real(KEY_RETURN);
	assert_string_equal(other.keys, "+2 -2 ");
	release(KEY_RETURN);
	assert_string_equal(other.keys, "+2 -2 ");
	log_out();
}

POOP_TEST(typing, edge, each_keyboard_has_its_own_modifiers) {
	log_in();
	poop_press(0, KEY_LEFTSHIFT);
	tap(KEY_ACCENT);
	tap_real(KEY_A);
	poop_release(0, KEY_LEFTSHIFT);
	hold(SHIFT);
	tap_real(KEY_A);
	tap(KEY_ACCENT);
	assert_string_equal(other.typed, "éAaÉ");
	log_out();
}

POOP_TEST(typing, edge, the_next_app_learns_what_is_held) {
	log_in();
	hold(SHIFT);
	press(KEY_ACCENT);
	poop_plug_mouse(stage.backend, 0);
	poop_move_mouse_home(0);
	poop_move_mouse(0, 50, 50);
	poop_press_button(0);
	poop_release_button(0);
	sync_all();
	assert_ptr_equal(app.focused, left.surface);
	release(KEY_ACCENT);
	tap(KEY_ACCENT);
	assert_string_equal(app.keys, "=1 -1 +1 -1 ");
	assert_string_equal(app.typed, "É");
	log_out();
}

// Such as those of a remote control that leaves the layout to the app.
POOP_TEST(typing, edge, keys_may_be_mere_numbers) {
	log_in();
	FILE *file = tmpfile();
	assert_non_null(file);
	zwp_virtual_keyboard_v1_keymap(
		program.keyboard, WL_KEYBOARD_KEYMAP_FORMAT_NO_KEYMAP, fileno(file), 0);
	(void)fclose(file);
	hold(LOGO);
	tap(KEY_ENTER);
	assert_string_equal(other.keys, "+28 -28 ");
	assert_string_equal(other.typed, "");
	assert_int_equal(stage.unhandled, POOP_SHORTCUT_NONE);
	tap_real(KEY_A);
	assert_string_equal(other.typed, "a");
	log_out();
}

POOP_TEST(typing, edge, no_real_keyboard_is_needed) {
	log_in();
	poop_unplug_keyboard(0);
	sync_all();
	assert_non_null(other.keyboard);
	tap(KEY_ACCENT);
	assert_string_equal(other.typed, "é");
	unplug_keyboard();
	sync_all();
	assert_null(other.keyboard);
	plug_keyboard();
	set_layout();
	sync_all();
	assert_non_null(other.keyboard);
	tap(KEY_ACCENT);
	assert_string_equal(other.typed, "éé");
	log_out();
}

POOP_TEST(typing, edge, it_lights_a_dark_monitor) {
	log_in();
	make_dark();
	press(KEY_ACCENT);
	assert_true(monitor->enabled);
	log_out();
}

POOP_TEST(typing, failure, a_crash_lets_go_of_the_keys) {
	log_in();
	hold(SHIFT);
	press(KEY_ACCENT);
	poop_app_crash(&program.app);
	poop_tap(0, KEY_A);
	poop_app_sync(&other);
	assert_string_equal(other.keys, "+1 -1 +30 -30 ");
	assert_string_equal(other.typed, "Éa");
	log_out();
}

POOP_TEST(typing, failure, the_program_may_type_for_itself_and_crash) {
	log_in();
	struct poop_app_window window;
	poop_app_open(&program.app, &window, GREEN);
	press(KEY_ACCENT);
	assert_string_equal(program.app.typed, "é");
	poop_app_crash(&program.app);
	poop_app_sync(&other);
	assert_ptr_equal(other.focused, right.surface);
	poop_tap(0, KEY_A);
	poop_app_sync(&other);
	assert_string_equal(other.keys, "+30 -30 ");
	log_out();
}

POOP_TEST(typing, failure, a_key_without_a_layout_ends_only_the_program) {
	log_in();
	tap(KEY_ACCENT);
	unplug_keyboard();
	plug_keyboard();
	zwp_virtual_keyboard_v1_key(
		program.keyboard, 0, KEY_ACCENT, WL_KEYBOARD_KEY_STATE_PRESSED);
	poop_app_sync(&program.app);
	assert_true(program.app.is_broken);
	poop_tap(0, KEY_A);
	poop_app_sync(&other);
	assert_string_equal(other.typed, "éa");
	log_out();
}

// In a process of its own, because the kernel ends one that reads what a file
// doesn't have.
POOP_TEST(typing, failure, a_wrong_size_ends_only_the_program) {
	if (fork() == 0) {
		(void)signal(SIGBUS, SIG_DFL);
		log_in();
		set_layout_of_size(1024 * 1024);
		poop_app_sync(&other);
		_exit(program.app.is_broken && !other.is_broken ? 0 : 1);
	}
	int status = -1;
	assert_int_not_equal(wait(&status), -1);
	assert_int_equal(status, 0);
}

POOP_TEST(typing, failure, a_shortage_ends_at_most_the_program) {
	log_in();
	int calls = 0;
	bool has_worked = false;
	while (!has_worked && calls < 100) {
		unplug_keyboard();
		calls_until_failure = ++calls;
		plug_keyboard();
		set_layout();
		has_worked = calls_until_failure > 0;
		calls_until_failure = 0;
		poop_app_sync(&other);
		assert_false(other.is_broken);
		if (!has_worked) {
			stop_program();
			start_program();
		}
	}
	assert_int_in_range(calls, 3, 99);
	tap(KEY_ACCENT);
	tap_real(KEY_A);
	assert_string_equal(other.typed, "éa");
	log_out();
}

POOP_TEST(clicking, normal, the_window_below_gets_it) {
	log_in();
	plug_mouse(NULL);
	point(52, 52, 200, 100);
	assert_ptr_equal(app.pointed, left.surface);
	assert_int_equal(app.x, 50);
	assert_int_equal(app.y, 50);
	press_button();
	release_button();
	assert_string_equal(app.clicks, "+272 -272 ");
	assert_ptr_equal(app.focused, left.surface);
	log_out();
}

POOP_TEST(clicking, normal, there_is_only_one_cursor) {
	log_in();
	plug_mouse(NULL);
	poop_plug_mouse(stage.backend, 0);
	poop_move_mouse_home(0);
	poop_move_mouse(0, 52, 52);
	move(100, 0);
	assert_ptr_equal(other.pointed, right.surface);
	assert_int_equal(other.x, 50);
	poop_move_mouse(0, -90, 0);
	sync_all();
	assert_ptr_equal(app.pointed, left.surface);
	assert_int_equal(app.x, 60);
	log_out();
}

// For remote control that shows only one of them.
POOP_TEST(clicking, edge, it_can_stay_on_one_monitor) {
	log_in();
	const struct wlr_output *second = poop_stage_add_monitor(&stage, 60, 40);
	sync_all();
	plug_mouse(program.app.extras.monitors[1]);
	point(30, 20, 60, 40);
	assert_int_not_equal(poop_stage_cursor_width(second), 0);
	assert_null(other.pointed);
	move(-150, 0);
	assert_int_not_equal(poop_stage_cursor_width(second), 0);
	assert_null(other.pointed);
	log_out();
}

POOP_TEST(clicking, edge, that_monitor_may_go) {
	log_in();
	struct wlr_output *second = poop_stage_add_monitor(&stage, 60, 40);
	sync_all();
	plug_mouse(program.app.extras.monitors[1]);
	wlr_output_destroy(second);
	point(152, 52, 200, 100);
	assert_ptr_equal(other.pointed, right.surface);
	assert_int_equal(other.x, 50);
	log_out();
}

POOP_TEST(clicking, edge, no_real_mouse_is_needed) {
	log_in();
	assert_null(other.pointer);
	plug_mouse(NULL);
	point(100, 0, 200, 100);
	assert_non_null(other.pointer);
	assert_int_not_equal(poop_stage_cursor_width(monitor), 0);
	zwlr_virtual_pointer_v1_destroy(program.mouse);
	program.mouse = NULL;
	sync_all();
	assert_null(other.pointer);
	assert_int_equal(poop_stage_cursor_width(monitor), 0);
	log_out();
}

POOP_TEST(clicking, edge, nonsense_does_not_lose_the_cursor) {
	log_in();
	plug_mouse(NULL);
	point(UINT32_MAX, UINT32_MAX, 1, 1);
	move(-40, -40);
	assert_ptr_equal(other.pointed, right.surface);
	point(1, 1, 0, 0);
	assert_ptr_equal(other.pointed, right.surface);
	log_out();
}

POOP_TEST(clicking, edge, it_lights_a_dark_monitor) {
	log_in();
	make_dark();
	plug_mouse(NULL);
	move(1, 1);
	assert_false(monitor->enabled);
	press_button();
	assert_true(monitor->enabled);
	log_out();
}

POOP_TEST(clicking, failure, a_crash_lets_go_of_the_buttons) {
	log_in();
	poop_plug_mouse(stage.backend, 0);
	plug_mouse(NULL);
	point(152, 52, 200, 100);
	press_button();
	poop_app_crash(&program.app);
	poop_app_sync(&other);
	assert_string_equal(other.clicks, "+272 -272 ");
	poop_move_mouse(0, -100, 0);
	poop_app_sync(&app);
	assert_ptr_equal(app.pointed, left.surface);
	log_out();
}

POOP_TEST(clicking, failure, a_shortage_ends_at_most_the_program) {
	log_in();
	int calls = 0;
	bool has_worked = false;
	while (!has_worked && calls < 100) {
		calls_until_failure = ++calls;
		plug_mouse(NULL);
		has_worked = calls_until_failure > 0;
		calls_until_failure = 0;
		poop_app_sync(&other);
		assert_false(other.is_broken);
		if (!has_worked) {
			stop_program();
			start_program();
		}
	}
	assert_int_in_range(calls, 3, 99);
	point(152, 52, 200, 100);
	assert_ptr_equal(other.pointed, right.surface);
	log_out();
}

int main(void) {
	static const struct CMUnitTest cases[] = {
		POOP_CASE(typing, normal, the_app_with_the_focus_gets_it),
		POOP_CASE(typing, normal, the_real_keyboard_keeps_its_layout),
		POOP_CASE(typing, normal, shortcuts_work),
		POOP_CASE(typing, edge, a_shortcut_may_be_pressed_twice),
		POOP_CASE(typing, edge, a_shortcut_hides_only_its_own_key),
		POOP_CASE(typing, edge, each_keyboard_has_its_own_modifiers),
		POOP_CASE(typing, edge, the_next_app_learns_what_is_held),
		POOP_CASE(typing, edge, keys_may_be_mere_numbers),
		POOP_CASE(typing, edge, no_real_keyboard_is_needed),
		POOP_CASE(typing, edge, it_lights_a_dark_monitor),
		POOP_CASE(typing, failure, a_crash_lets_go_of_the_keys),
		POOP_CASE(typing, failure, the_program_may_type_for_itself_and_crash),
		POOP_CASE(
			typing, failure, a_key_without_a_layout_ends_only_the_program),
		POOP_CASE(typing, failure, a_wrong_size_ends_only_the_program),
		POOP_CASE(typing, failure, a_shortage_ends_at_most_the_program),
		POOP_CASE(clicking, normal, the_window_below_gets_it),
		POOP_CASE(clicking, normal, there_is_only_one_cursor),
		POOP_CASE(clicking, edge, it_can_stay_on_one_monitor),
		POOP_CASE(clicking, edge, that_monitor_may_go),
		POOP_CASE(clicking, edge, no_real_mouse_is_needed),
		POOP_CASE(clicking, edge, nonsense_does_not_lose_the_cursor),
		POOP_CASE(clicking, edge, it_lights_a_dark_monitor),
		POOP_CASE(clicking, failure, a_crash_lets_go_of_the_buttons),
		POOP_CASE(clicking, failure, a_shortage_ends_at_most_the_program),
	};
	return POOP_RUN(cases);
}

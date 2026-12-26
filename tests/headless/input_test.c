// Plugs in devices that exist only here, and looks at what apps would get.
#include "poopwm/platform/input.h"

#include "devices.h"
#include "poop_test.h"

#include "poopwm/core/error.h"
#include "poopwm/core/shortcut.h"

#include <wayland-server-core.h>
#include <wayland-server-protocol.h>
#include <wayland-util.h>
#include <wlr/backend.h>
#include <wlr/backend/headless.h>
#include <wlr/render/allocator.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/types/wlr_keyboard.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_pointer.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_seat.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <xkbcommon/xkbcommon.h>

static struct wl_display *display;
static struct wlr_backend *backend; // NULL once a test destroyed it
static struct wlr_renderer *renderer;
static struct wlr_allocator *allocator;
static struct wlr_output_layout *monitors;
static struct wlr_scene *scene; // without anything on it
static struct poop_input *input;
static struct wlr_seat *seat;

static char clicked[256]; // what an app gets, such as "+272 -272 frame "
static struct wlr_seat_pointer_grab pointer_grab;

static char typed[256]; // the keys that an app gets, such as "+30 -30 "
static struct wlr_keyboard_modifiers told; // to an app
static struct wlr_seat_keyboard_grab keyboard_grab;

static int shortcut_count;
static int click_count;
static int click_x; // of the last one
static int click_y;
static enum poop_shortcut last_shortcut;
static enum poop_grip last_grip;
static bool has_window; // that could follow the mouse

static int calls_until_failure; // of calloc, or 0 for never
static bool has_no_layouts;

// NOLINTBEGIN(bugprone-reserved-identifier): ld --wrap dictates these names
void *__real_calloc(size_t count, size_t size);
void *__wrap_calloc(size_t count, size_t size);
void *__wrap_calloc(size_t count, size_t size) {
	bool fails = calls_until_failure == 1;
	if (calls_until_failure > 0)
		calls_until_failure--;
	return fails ? NULL : __real_calloc(count, size);
}

struct xkb_keymap *__real_xkb_keymap_new_from_names(struct xkb_context *context,
	const struct xkb_rule_names *names, enum xkb_keymap_compile_flags flags);
struct xkb_keymap *__wrap_xkb_keymap_new_from_names(struct xkb_context *context,
	const struct xkb_rule_names *names, enum xkb_keymap_compile_flags flags);
struct xkb_keymap *__wrap_xkb_keymap_new_from_names(struct xkb_context *context,
	const struct xkb_rule_names *names, enum xkb_keymap_compile_flags flags) {
	if (has_no_layouts)
		return NULL;
	return __real_xkb_keymap_new_from_names(context, names, flags);
}
// NOLINTEND(bugprone-reserved-identifier): ld --wrap dictates these names

static void note_shortcut(void *data, enum poop_shortcut shortcut) {
	assert_ptr_equal(data, &shortcut_count);
	shortcut_count++;
	last_shortcut = shortcut;
}

static void note_place(void *data, double x, double y) {
	assert_ptr_equal(data, &shortcut_count);
	click_count++;
	click_x = (int)x;
	click_y = (int)y;
}

static bool note_grip(void *data, enum poop_grip grip, double x, double y) {
	assert_ptr_equal(data, &shortcut_count);
	last_grip = grip;
	click_x = (int)x;
	click_y = (int)y;
	return has_window;
}

static enum poop_error create_input(void) {
	const struct poop_input_handler handler = {.shortcut = note_shortcut,
		.click = note_place,
		.grip = note_grip,
		.data = &shortcut_count};
	return poop_input_create(
		&input, display, backend, monitors, scene, &handler);
}

// The stand-in for an app with the focus.
static void note_key(struct wlr_seat_keyboard_grab *grab, uint32_t time,
	uint32_t key, uint32_t state) {
	(void)grab;
	(void)time;
	size_t length = strlen(typed);
	(void)snprintf(typed + length, sizeof(typed) - length, "%c%u ",
		state == WL_KEYBOARD_KEY_STATE_PRESSED ? '+' : '-', (unsigned)key);
}

static void note_modifiers(struct wlr_seat_keyboard_grab *grab,
	const struct wlr_keyboard_modifiers *modifiers) {
	(void)grab;
	told = *modifiers;
}

static void ignore_focus(struct wlr_seat_keyboard_grab *grab) { (void)grab; }

static const struct wlr_keyboard_grab_interface keyboard_grab_interface = {
	.clear_focus = ignore_focus,
	.key = note_key,
	.modifiers = note_modifiers,
};

static void note_click(const char *text) {
	size_t length = strlen(clicked);
	(void)snprintf(clicked + length, sizeof(clicked) - length, "%s ", text);
}

static uint32_t note_button(struct wlr_seat_pointer_grab *grab, uint32_t time,
	uint32_t button, enum wl_pointer_button_state state) {
	(void)grab;
	(void)time;
	char text[16];
	(void)snprintf(text, sizeof(text), "%c%u",
		state == WL_POINTER_BUTTON_STATE_PRESSED ? '+' : '-', (unsigned)button);
	note_click(text);
	return 0;
}

static void note_axis(struct wlr_seat_pointer_grab *grab, uint32_t time,
	enum wl_pointer_axis orientation, double value, int32_t discrete,
	enum wl_pointer_axis_source source,
	enum wl_pointer_axis_relative_direction direction) {
	(void)grab;
	(void)time;
	assert_int_equal(source, WL_POINTER_AXIS_SOURCE_WHEEL);
	assert_int_equal(direction, WL_POINTER_AXIS_RELATIVE_DIRECTION_INVERTED);
	char text[32];
	(void)snprintf(text, sizeof(text), "%c%d/%d",
		orientation == WL_POINTER_AXIS_VERTICAL_SCROLL ? 'v' : 'h', (int)value,
		(int)discrete);
	note_click(text);
}

static void note_frame(struct wlr_seat_pointer_grab *grab) {
	(void)grab;
	note_click("frame");
}

static void ignore_leaving(struct wlr_seat_pointer_grab *grab) { (void)grab; }

static const struct wlr_pointer_grab_interface pointer_grab_interface = {
	.clear_focus = ignore_leaving,
	.button = note_button,
	.axis = note_axis,
	.frame = note_frame,
};

static void start_backend(void) {
	display = wl_display_create();
	assert_non_null(display);
	backend = wlr_headless_backend_create(wl_display_get_event_loop(display));
	assert_non_null(backend);
	renderer = wlr_renderer_autocreate(backend);
	assert_non_null(renderer);
	allocator = wlr_allocator_autocreate(backend, renderer);
	assert_non_null(allocator);
	monitors = wlr_output_layout_create(display);
	assert_non_null(monitors);
	scene = wlr_scene_create();
	assert_non_null(scene);
}

static void stop_backend(void) {
	wlr_scene_node_destroy(&scene->tree.node);
	wlr_output_layout_destroy(monitors);
	wlr_allocator_destroy(allocator);
	wlr_renderer_destroy(renderer);
	if (backend != NULL)
		wlr_backend_destroy(backend);
	wl_display_destroy(display);
}

static void log_in(void) {
	start_backend();
	clicked[0] = '\0';
	typed[0] = '\0';
	told = (struct wlr_keyboard_modifiers){0};
	shortcut_count = 0;
	click_count = 0;
	last_shortcut = POOP_SHORTCUT_NONE;
	enum poop_error error = create_input();
	assert_int_equal(error, POOP_OK);
	assert_non_null(input);
	seat = poop_input_seat(input);
	assert_non_null(seat);
	keyboard_grab.interface = &keyboard_grab_interface;
	wlr_seat_keyboard_start_grab(seat, &keyboard_grab);
	pointer_grab.interface = &pointer_grab_interface;
	wlr_seat_pointer_start_grab(seat, &pointer_grab);
}

static void log_out(void) {
	wlr_seat_keyboard_end_grab(seat);
	wlr_seat_pointer_end_grab(seat);
	poop_input_destroy(input);
	poop_unplug_all();
	stop_backend();
}

// Those that are held, as a set of wlr_keyboard_modifier. Apps have to know.
static uint32_t modifiers(void) {
	struct wlr_keyboard *keyboard = wlr_seat_get_keyboard(seat);
	assert_non_null(keyboard);
	assert_int_equal(told.depressed, keyboard->modifiers.depressed);
	return wlr_keyboard_get_modifiers(keyboard);
}

// What an app would understand if this key was pressed now.
static uint32_t symbol_of(uint32_t code) {
	const struct wlr_keyboard *keyboard = wlr_seat_get_keyboard(seat);
	assert_non_null(keyboard);
	assert_non_null(keyboard->xkb_state);
	return xkb_state_key_get_one_sym(keyboard->xkb_state, code + 8);
}

static void set_layout(const char *layout, const char *options) {
	setenv("XKB_DEFAULT_LAYOUT", layout, 1);
	setenv("XKB_DEFAULT_OPTIONS", options, 1);
}

// To the right of the others.
static struct wlr_output *add_monitor(unsigned width, unsigned height) {
	struct wlr_output *output = wlr_headless_add_output(backend, width, height);
	assert_non_null(output);
	assert_true(wlr_output_init_render(output, allocator, renderer));
	struct wlr_output_state state;
	wlr_output_state_init(&state);
	wlr_output_state_set_enabled(&state, true);
	assert_true(wlr_output_commit_state(output, &state));
	wlr_output_state_finish(&state);
	assert_non_null(wlr_output_layout_add_auto(monitors, output));
	return output;
}

// Our cursor on this monitor. It has a place even while it is on another one.
static const struct wlr_output_cursor *cursor_of(
	const struct wlr_output *output) {
	assert_int_equal(wl_list_length(&output->cursors), 1);
	const struct wlr_output_cursor *cursor =
		wl_container_of(output->cursors.next, cursor, link);
	return cursor;
}

static void expect_cursor(const struct wlr_output *output) {
	assert_true(cursor_of(output)->enabled);
	assert_true(cursor_of(output)->visible);
}

static void expect_cursor_at(const struct wlr_output *output, int x, int y) {
	expect_cursor(output);
	const struct wlr_output_cursor *cursor = cursor_of(output);
	assert_int_equal((int)cursor->x, x);
	assert_int_equal((int)cursor->y, y);
}

static void write_number(FILE *file, uint32_t number) {
	for (int i = 0; i < 4; i++)
		assert_int_not_equal(
			fputc((int)(number >> (8U * (unsigned)i) & 0xffU), file), EOF);
}

static char theme_folder[128];
static char usual_search_path[256];

// Writes a theme with a square cursor in two sizes, see Xcursor(3), and lets
// wlroots find it.
static void write_theme(void) {
	const char *runtime_dir = getenv("XDG_RUNTIME_DIR");
	const char *search_path = getenv("XCURSOR_PATH");
	if (runtime_dir == NULL || search_path == NULL)
		fail_msg("run the tests with tools/dev test");
	(void)snprintf(
		usual_search_path, sizeof(usual_search_path), "%s", search_path);
	(void)snprintf(
		theme_folder, sizeof(theme_folder), "%s/cursors", runtime_dir);
	setenv("XCURSOR_PATH", theme_folder, 1);

	static const uint32_t image_type = 0xfffd0002;
	static const uint32_t sizes[] = {24, 48};
	static const char *const parts[] = {"", "/test", "/test/cursors"};
	char path[256];
	for (int i = 0; i < 3; i++) {
		(void)snprintf(path, sizeof(path), "%s%s", theme_folder, parts[i]);
		assert_int_equal(mkdir(path, 0700), 0);
	}
	(void)snprintf(path, sizeof(path), "%s/test/cursors/default", theme_folder);
	FILE *file = fopen(path, "wb");
	assert_non_null(file);
	assert_true(fputs("Xcur", file) >= 0);
	write_number(file, 16); // size of this header
	write_number(file, 0x10000); // version
	write_number(file, 2); // images
	uint32_t position = 16 + 2 * 12;
	for (int i = 0; i < 2; i++) {
		write_number(file, image_type);
		write_number(file, sizes[i]);
		write_number(file, position);
		position += 36 + sizes[i] * sizes[i] * 4;
	}
	for (int i = 0; i < 2; i++) {
		const uint32_t header[] = {
			36, image_type, sizes[i], 1, sizes[i], sizes[i], 0, 0, 0};
		for (int j = 0; j < 9; j++)
			write_number(file, header[j]);
		for (uint32_t j = 0; j < sizes[i] * sizes[i]; j++)
			write_number(file, UINT32_MAX);
	}
	assert_int_equal(fclose(file), 0);
}

static void remove_theme(void) {
	setenv("XCURSOR_PATH", usual_search_path, 1);
	static const char *const parts[] = {
		"/test/cursors/default", "/test/cursors", "/test", ""};
	for (int i = 0; i < 4; i++) {
		char path[256];
		(void)snprintf(path, sizeof(path), "%s%s", theme_folder, parts[i]);
		assert_int_equal(remove(path), 0);
	}
}

POOP_TEST(input_create, normal, offers_a_seat_without_devices) {
	log_in();
	assert_int_equal(seat->capabilities, 0);
	assert_int_equal(wl_list_length(&seat->clients), 0);
	log_out();
}

// Such as when the parent session ends.
POOP_TEST(input_create, edge, the_backend_may_go_first) {
	log_in();
	poop_plug_keyboard(backend, 0);
	assert_int_equal(seat->capabilities, WL_SEAT_CAPABILITY_KEYBOARD);
	poop_unplug_keyboard(0);
	wlr_backend_destroy(backend);
	backend = NULL;
	log_out();
}

POOP_TEST(input_create, failure, every_allocation_is_checked) {
	start_backend();
	enum poop_error error = POOP_ERR_MEMORY;
	int calls = 0;
	while (error != POOP_OK && calls < 1000) {
		// Any non-NULL value, to see that it gets cleared.
		input = (struct poop_input *)&input;
		calls_until_failure = ++calls;
		error = create_input();
		calls_until_failure = 0;
		if (error != POOP_OK)
			assert_null(input);
	}
	assert_int_equal(error, POOP_OK);
	poop_input_destroy(input);
	poop_input_destroy(NULL);
	stop_backend();
	assert_int_in_range(calls, 5, 999);
}

POOP_TEST(keyboards, normal, apps_get_the_keys) {
	log_in();
	poop_plug_keyboard(backend, 0);
	assert_int_equal(seat->capabilities, WL_SEAT_CAPABILITY_KEYBOARD);
	poop_tap(0, KEY_A);
	assert_string_equal(typed, "+30 -30 ");
	poop_press(0, KEY_LEFTSHIFT);
	assert_int_equal(modifiers(), WLR_MODIFIER_SHIFT);
	assert_int_equal(symbol_of(KEY_A), 'A');
	poop_release(0, KEY_LEFTSHIFT);
	assert_int_equal(modifiers(), 0);
	poop_unplug_keyboard(0);
	assert_int_equal(seat->capabilities, 0);
	log_out();
}

POOP_TEST(keyboards, normal, the_environment_sets_the_layout) {
	set_layout("fr", "");
	log_in();
	poop_plug_keyboard(backend, 0);
	assert_int_equal(symbol_of(KEY_A), 'q');
	log_out();
	set_layout("us", "");
}

POOP_TEST(keyboards, normal, held_keys_repeat) {
	log_in();
	poop_plug_keyboard(backend, 0);
	const struct wlr_keyboard *keyboard = wlr_seat_get_keyboard(seat);
	assert_non_null(keyboard);
	assert_int_in_range(keyboard->repeat_info.rate, 10, 50);
	assert_int_in_range(keyboard->repeat_info.delay, 200, 800);
	log_out();
}

POOP_TEST(keyboards, edge, several_act_as_one) {
	log_in();
	poop_plug_keyboard(backend, 0);
	poop_plug_keyboard(backend, 1);
	poop_press(0, KEY_LEFTSHIFT);
	assert_int_equal(symbol_of(KEY_A), 'A');
	poop_press(1, KEY_A);
	poop_press(0, KEY_A);
	poop_release(1, KEY_A); // the other one still holds it
	assert_string_equal(typed, "+42 +30 ");
	poop_release(0, KEY_A);
	assert_string_equal(typed, "+42 +30 -30 ");
	poop_release(0, KEY_LEFTSHIFT);
	poop_unplug_keyboard(0);
	assert_int_equal(seat->capabilities, WL_SEAT_CAPABILITY_KEYBOARD);
	poop_tap(1, KEY_A);
	assert_string_equal(typed, "+42 +30 -30 -42 +30 -30 ");
	log_out();
}

// Otherwise, every key would be a shortcut from then on.
POOP_TEST(keyboards, edge, an_unplugged_one_lets_go_of_its_keys) {
	log_in();
	poop_plug_keyboard(backend, 0);
	poop_plug_keyboard(backend, 1);
	poop_press(0, KEY_LEFTMETA);
	poop_press(0, KEY_A);
	assert_int_equal(modifiers(), WLR_MODIFIER_LOGO);
	poop_unplug_keyboard(0);
	assert_non_null(strstr(typed, "-125 "));
	assert_non_null(strstr(typed, "-30 "));
	assert_int_equal(modifiers(), 0);
	poop_press(1, KEY_LEFTSHIFT);
	assert_int_equal(modifiers(), WLR_MODIFIER_SHIFT);
	poop_release(1, KEY_LEFTSHIFT);
	poop_press(1, KEY_LEFTMETA);
	assert_int_equal(modifiers(), WLR_MODIFIER_LOGO);
	poop_release(1, KEY_LEFTMETA);
	assert_int_equal(modifiers(), 0);
	log_out();
}

POOP_TEST(keyboards, edge, a_later_one_knows_about_caps_lock) {
	log_in();
	poop_plug_keyboard(backend, 0);
	poop_tap(0, KEY_CAPSLOCK);
	assert_int_equal(symbol_of(KEY_A), 'A');
	assert_int_equal(poop_keyboard_leds(0), WLR_LED_CAPS_LOCK);
	poop_plug_keyboard(backend, 1);
	assert_int_equal(poop_keyboard_leds(1), WLR_LED_CAPS_LOCK);
	poop_tap(1, KEY_LEFTSHIFT);
	assert_int_equal(symbol_of(KEY_A), 'A');
	poop_tap(1, KEY_CAPSLOCK);
	assert_int_equal(symbol_of(KEY_A), 'a');
	assert_int_equal(poop_keyboard_leds(0), 0);
	assert_int_equal(poop_keyboard_leds(1), 0);
	log_out();
}

// A typing error must not lock anyone out.
POOP_TEST(keyboards, failure, an_unknown_layout_is_replaced) {
	set_layout("no-such-layout", "");
	log_in();
	poop_plug_keyboard(backend, 0);
	assert_int_equal(symbol_of(KEY_A), 'a');
	log_out();
	set_layout("us", "");
}

POOP_TEST(keyboards, failure, no_layout_at_all_is_an_error) {
	start_backend();
	input = (struct poop_input *)&input;
	has_no_layouts = true;
	enum poop_error error = create_input();
	has_no_layouts = false;
	assert_int_equal(error, POOP_ERR_KEYMAP);
	assert_null(input);
	stop_backend();
}

POOP_TEST(pointers, normal, the_cursor_follows_the_mouse) {
	log_in();
	const struct wlr_output *monitor = add_monitor(1920, 1080);
	assert_int_equal(wl_list_length(&monitor->cursors), 1);
	assert_false(cursor_of(monitor)->enabled); // nothing moves it yet
	poop_plug_mouse(backend, 0);
	assert_int_equal(seat->capabilities, WL_SEAT_CAPABILITY_POINTER);
	expect_cursor(monitor);
	poop_move_mouse_home(0);
	poop_move_mouse(0, 100, 50);
	expect_cursor_at(monitor, 100, 50);
	poop_move_mouse(0, -30, 20);
	expect_cursor_at(monitor, 70, 70);
	poop_unplug_mouse(0);
	assert_int_equal(seat->capabilities, 0);
	assert_false(cursor_of(monitor)->enabled);
	log_out();
}

POOP_TEST(pointers, normal, apps_get_clicks_and_scrolling) {
	log_in();
	poop_plug_mouse(backend, 0);
	poop_press_button(0);
	poop_end_frame(0);
	poop_release_button(0);
	poop_end_frame(0);
	struct wlr_pointer_axis_event event = {
		.pointer = poop_mouse(0),
		.source = WL_POINTER_AXIS_SOURCE_WHEEL,
		.orientation = WL_POINTER_AXIS_VERTICAL_SCROLL,
		.relative_direction = WL_POINTER_AXIS_RELATIVE_DIRECTION_INVERTED,
		.delta = 15,
		.delta_discrete = 120,
	};
	wl_signal_emit_mutable(&poop_mouse(0)->events.axis, &event);
	poop_end_frame(0);
	assert_string_equal(clicked, "+272 frame -272 frame v15/120 frame ");
	log_out();
}

POOP_TEST(pointers, normal, a_click_tells_where_it_was) {
	log_in();
	(void)add_monitor(1920, 1080);
	poop_plug_mouse(backend, 0);
	poop_move_mouse_home(0);
	poop_move_mouse(0, 100, 50);
	assert_int_equal(click_count, 0);
	poop_press_button(0);
	assert_int_equal(click_count, 1);
	assert_int_equal(click_x, 100);
	assert_int_equal(click_y, 50);
	poop_release_button(0);
	assert_int_equal(click_count, 1);
	log_out();
}

// How large the cursor is with this in the environment.
static int cursor_width(const char *theme, const char *size) {
	setenv("XCURSOR_THEME", theme, 1);
	if (size != NULL)
		setenv("XCURSOR_SIZE", size, 1);
	log_in();
	const struct wlr_output *monitor = add_monitor(1920, 1080);
	poop_plug_mouse(backend, 0);
	unsetenv("XCURSOR_THEME");
	unsetenv("XCURSOR_SIZE");
	expect_cursor(monitor);
	int width = (int)cursor_of(monitor)->width;
	log_out();
	return width;
}

POOP_TEST(pointers, normal, the_environment_sets_the_theme) {
	write_theme();
	int large = cursor_width("test", "48");
	int usual = cursor_width("test", NULL);
	remove_theme();
	assert_int_equal(large, 48);
	assert_int_equal(usual, 24);
}

POOP_TEST(pointers, edge, the_cursor_stays_on_the_monitors) {
	log_in();
	const struct wlr_output *left = add_monitor(1920, 1080);
	const struct wlr_output *right = add_monitor(1280, 720);
	poop_plug_mouse(backend, 0);
	poop_move_mouse_home(0);
	poop_move_mouse(0, 2000, 100);
	expect_cursor_at(right, 80, 100);
	assert_false(cursor_of(left)->visible);
	poop_move_mouse(0, 1000000, 1000000);
	expect_cursor_at(right, 1279, 719);
	poop_move_mouse(0, -1000000, 0);
	expect_cursor_at(left, 0, 719);
	log_out();
}

// Such as that of a virtual machine.
POOP_TEST(pointers, edge, some_know_where_they_are) {
	log_in();
	const struct wlr_output *monitor = add_monitor(1920, 1080);
	poop_plug_mouse(backend, 0);
	struct wlr_pointer_motion_absolute_event event = {
		.pointer = poop_mouse(0), .x = 0.5, .y = 0.25};
	wl_signal_emit_mutable(&poop_mouse(0)->events.motion_absolute, &event);
	expect_cursor_at(monitor, 960, 270);
	log_out();
}

POOP_TEST(pointers, edge, one_of_two_is_enough) {
	log_in();
	const struct wlr_output *monitor = add_monitor(1920, 1080);
	poop_plug_keyboard(backend, 0);
	poop_plug_mouse(backend, 0);
	poop_plug_mouse(backend, 1);
	poop_move_mouse_home(0);
	poop_move_mouse(0, 10, 10);
	poop_move_mouse(1, 5, 5);
	poop_unplug_mouse(0);
	expect_cursor_at(monitor, 15, 15);
	assert_true(
		(seat->capabilities & (uint32_t)WL_SEAT_CAPABILITY_KEYBOARD) != 0);
	assert_true(
		(seat->capabilities & (uint32_t)WL_SEAT_CAPABILITY_POINTER) != 0);
	poop_unplug_mouse(1);
	assert_int_equal(seat->capabilities, WL_SEAT_CAPABILITY_KEYBOARD);
	log_out();
}

POOP_TEST(pointers, edge, monitors_may_come_later) {
	log_in();
	poop_plug_mouse(backend, 0);
	assert_int_equal(seat->capabilities, WL_SEAT_CAPABILITY_POINTER);
	poop_move_mouse(0, 100, 50);
	const struct wlr_output *monitor = add_monitor(1920, 1080);
	expect_cursor(monitor);
	poop_move_mouse_home(0);
	expect_cursor_at(monitor, 0, 0);
	log_out();
}

// Otherwise, an app would go on dragging something.
POOP_TEST(pointers, failure, an_unplugged_one_lets_go_of_its_buttons) {
	log_in();
	poop_plug_mouse(backend, 0);
	poop_press_button(0);
	poop_end_frame(0);
	poop_unplug_mouse(0);
	assert_string_equal(clicked, "+272 frame -272 frame ");
	log_out();
}

POOP_TEST(pointers, failure, nonsense_still_gives_a_cursor) {
	assert_int_in_range(cursor_width("no-such-theme", NULL), 8, 64);
	write_theme();
	int typo = cursor_width("test", "40x");
	int huge = cursor_width("test", "1000000");
	remove_theme();
	assert_int_equal(typo, 24);
	assert_int_equal(huge, 24);
}

// A mouse and a keyboard at the point 100, 50.
static void log_in_to_grip(void) {
	log_in();
	(void)add_monitor(1920, 1080);
	poop_plug_keyboard(backend, 0);
	poop_plug_mouse(backend, 0);
	poop_move_mouse_home(0);
	poop_move_mouse(0, 100, 50);
	last_grip = POOP_GRIP_NONE;
	has_window = true;
}

POOP_TEST(grips, normal, apps_do_not_get_them) {
	log_in_to_grip();
	poop_press(0, KEY_LEFTMETA);
	poop_press_button(0);
	assert_int_equal(last_grip, POOP_GRIP_MOVE);
	assert_int_equal(click_x, 100);
	assert_int_equal(click_y, 50);
	poop_release_button(0);
	poop_press_right_button(0);
	assert_int_equal(last_grip, POOP_GRIP_RESIZE);
	poop_release_right_button(0);
	assert_int_equal(click_count, 0);
	assert_string_equal(clicked, "");
	poop_release(0, KEY_LEFTMETA);
	last_grip = POOP_GRIP_NONE;
	poop_press_button(0);
	poop_release_button(0);
	assert_int_equal(last_grip, POOP_GRIP_NONE);
	assert_int_equal(click_count, 1);
	assert_string_equal(clicked, "+272 -272 ");
	log_out();
}

POOP_TEST(grips, edge, caps_lock_does_not_matter_but_shift_does) {
	log_in_to_grip();
	poop_tap(0, KEY_CAPSLOCK);
	poop_press(0, KEY_LEFTMETA);
	poop_press_button(0);
	poop_release_button(0);
	assert_int_equal(last_grip, POOP_GRIP_MOVE);
	last_grip = POOP_GRIP_NONE;
	poop_press(0, KEY_LEFTSHIFT);
	poop_press_button(0);
	poop_release_button(0);
	assert_int_equal(last_grip, POOP_GRIP_NONE);
	assert_string_equal(clicked, "+272 -272 ");
	log_out();
}

// Such as in a drawing program that is about to get Super, too.
POOP_TEST(grips, edge, not_while_an_app_has_a_button) {
	log_in_to_grip();
	poop_press(0, KEY_LEFTMETA);
	has_window = false;
	poop_press_button(0);
	assert_int_equal(last_grip, POOP_GRIP_MOVE);
	has_window = true;
	last_grip = POOP_GRIP_NONE;
	poop_press_right_button(0);
	poop_release_right_button(0);
	poop_release_button(0);
	assert_string_equal(clicked, "+272 +273 -273 -272 ");
	log_out();
}

POOP_TEST(grips, failure, without_a_window_it_is_a_click) {
	log_in_to_grip();
	has_window = false;
	poop_press(0, KEY_LEFTMETA);
	poop_press_right_button(0);
	assert_int_equal(last_grip, POOP_GRIP_RESIZE);
	assert_int_equal(click_count, 1);
	poop_release_right_button(0);
	assert_string_equal(clicked, "+273 -273 ");
	log_out();
}

POOP_TEST(shortcuts, normal, apps_do_not_get_them) {
	log_in();
	poop_plug_keyboard(backend, 0);
	poop_press(0, KEY_LEFTMETA);
	poop_press(0, KEY_ENTER);
	assert_int_equal(shortcut_count, 1);
	assert_int_equal(last_shortcut, POOP_SHORTCUT_TERMINAL);
	// In this order, nothing says any more that it was a shortcut.
	poop_release(0, KEY_LEFTMETA);
	poop_release(0, KEY_ENTER);
	assert_int_equal(shortcut_count, 1);
	assert_string_equal(typed, "+125 -125 ");
	poop_tap(0, KEY_ENTER);
	assert_string_equal(typed, "+125 -125 +28 -28 ");
	log_out();
}

POOP_TEST(shortcuts, normal, shift_makes_another_one) {
	log_in();
	poop_plug_keyboard(backend, 0);
	poop_press(0, KEY_LEFTMETA);
	poop_tap(0, KEY_H);
	assert_int_equal(last_shortcut, POOP_SHORTCUT_FOCUS_LEFT);
	poop_press(0, KEY_LEFTSHIFT);
	poop_tap(0, KEY_H);
	assert_int_equal(last_shortcut, POOP_SHORTCUT_MOVE_LEFT);
	assert_int_equal(shortcut_count, 2);
	log_out();
}

POOP_TEST(shortcuts, edge, caps_lock_does_not_matter) {
	log_in();
	poop_plug_keyboard(backend, 0);
	poop_tap(0, KEY_CAPSLOCK);
	poop_press(0, KEY_LEFTMETA);
	poop_tap(0, KEY_Q);
	assert_int_equal(last_shortcut, POOP_SHORTCUT_CLOSE);
	log_out();
}

POOP_TEST(shortcuts, edge, two_keyboards_can_share_one) {
	log_in();
	poop_plug_keyboard(backend, 0);
	poop_plug_keyboard(backend, 1);
	poop_press(0, KEY_LEFTMETA);
	poop_tap(1, KEY_ENTER);
	assert_int_equal(last_shortcut, POOP_SHORTCUT_TERMINAL);
	assert_int_equal(shortcut_count, 1);
	log_out();
}

// Q is where it is on the layout. If that has no Latin letters, the next one
// decides.
POOP_TEST(shortcuts, edge, work_with_every_script) {
	set_layout("ru,us", "grp:caps_toggle");
	log_in();
	poop_plug_keyboard(backend, 0);
	poop_press(0, KEY_LEFTMETA);
	poop_tap(0, KEY_Q);
	assert_int_equal(last_shortcut, POOP_SHORTCUT_CLOSE);
	poop_tap(0, KEY_ENTER);
	assert_int_equal(last_shortcut, POOP_SHORTCUT_TERMINAL);
	log_out();

	set_layout("us,fr", "grp:caps_toggle");
	log_in();
	poop_plug_keyboard(backend, 0);
	poop_press(0, KEY_LEFTMETA);
	poop_tap(0, KEY_A);
	assert_int_equal(shortcut_count, 0);
	poop_tap(0, KEY_CAPSLOCK);
	poop_tap(0, KEY_A);
	assert_int_equal(shortcut_count, 1);
	assert_int_equal(last_shortcut, POOP_SHORTCUT_CLOSE);
	log_out();
	set_layout("us", "");
}

// On a French keyboard, the digits need Shift.
static void log_in_french(void) {
	set_layout("fr", "");
	log_in();
	poop_plug_keyboard(backend, 0);
	set_layout("us", ""); // for the next one
}

POOP_TEST(digit_keys, normal, they_choose_a_workspace) {
	log_in();
	poop_plug_keyboard(backend, 0);
	poop_press(0, KEY_LEFTMETA);
	poop_tap(0, KEY_1);
	assert_int_equal(last_shortcut, POOP_SHORTCUT_WORKSPACE_1);
	poop_press(0, KEY_LEFTSHIFT);
	poop_tap(0, KEY_9);
	assert_int_equal(last_shortcut, POOP_SHORTCUT_SEND_9);
	assert_int_equal(shortcut_count, 2);
	log_out();
}

POOP_TEST(digit_keys, edge, also_where_they_need_shift) {
	log_in_french();
	poop_press(0, KEY_LEFTMETA);
	poop_tap(0, KEY_1);
	assert_int_equal(last_shortcut, POOP_SHORTCUT_WORKSPACE_1);
	poop_tap(0, KEY_2); // an accented letter, which is not ASCII
	assert_int_equal(last_shortcut, POOP_SHORTCUT_WORKSPACE_2);
	poop_press(0, KEY_LEFTSHIFT);
	poop_tap(0, KEY_9);
	assert_int_equal(last_shortcut, POOP_SHORTCUT_SEND_9);
	assert_int_equal(shortcut_count, 3);
	log_out();
}

POOP_TEST(digit_keys, failure, the_others_stay_with_the_app) {
	log_in_french();
	poop_press(0, KEY_LEFTMETA);
	poop_tap(0, KEY_1);
	assert_int_equal(shortcut_count, 1);
	poop_tap(0, KEY_0);
	poop_release(0, KEY_LEFTMETA);
	poop_tap(0, KEY_1);
	assert_int_equal(shortcut_count, 1);
	assert_string_equal(typed, "+125 +11 -11 -125 +2 -2 ");
	log_out();
}

POOP_TEST(shortcuts, failure, other_keys_stay_with_the_app) {
	log_in();
	poop_plug_keyboard(backend, 0);
	poop_tap(0, KEY_ENTER);
	poop_press(0, KEY_LEFTMETA);
	poop_tap(0, KEY_A);
	assert_int_equal(shortcut_count, 0);
	assert_string_equal(typed, "+28 -28 +125 +30 -30 ");
	log_out();
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(input_create, normal, offers_a_seat_without_devices),
		POOP_CASE(input_create, edge, the_backend_may_go_first),
		POOP_CASE(input_create, failure, every_allocation_is_checked),
		POOP_CASE(keyboards, normal, apps_get_the_keys),
		POOP_CASE(keyboards, normal, the_environment_sets_the_layout),
		POOP_CASE(keyboards, normal, held_keys_repeat),
		POOP_CASE(keyboards, edge, several_act_as_one),
		POOP_CASE(keyboards, edge, an_unplugged_one_lets_go_of_its_keys),
		POOP_CASE(keyboards, edge, a_later_one_knows_about_caps_lock),
		POOP_CASE(keyboards, failure, an_unknown_layout_is_replaced),
		POOP_CASE(keyboards, failure, no_layout_at_all_is_an_error),
		POOP_CASE(pointers, normal, the_cursor_follows_the_mouse),
		POOP_CASE(pointers, normal, apps_get_clicks_and_scrolling),
		POOP_CASE(pointers, normal, a_click_tells_where_it_was),
		POOP_CASE(pointers, normal, the_environment_sets_the_theme),
		POOP_CASE(pointers, edge, the_cursor_stays_on_the_monitors),
		POOP_CASE(pointers, edge, some_know_where_they_are),
		POOP_CASE(pointers, edge, one_of_two_is_enough),
		POOP_CASE(pointers, edge, monitors_may_come_later),
		POOP_CASE(pointers, failure, an_unplugged_one_lets_go_of_its_buttons),
		POOP_CASE(pointers, failure, nonsense_still_gives_a_cursor),
		POOP_CASE(grips, normal, apps_do_not_get_them),
		POOP_CASE(grips, edge, caps_lock_does_not_matter_but_shift_does),
		POOP_CASE(grips, edge, not_while_an_app_has_a_button),
		POOP_CASE(grips, failure, without_a_window_it_is_a_click),
		POOP_CASE(shortcuts, normal, apps_do_not_get_them),
		POOP_CASE(shortcuts, normal, shift_makes_another_one),
		POOP_CASE(shortcuts, edge, caps_lock_does_not_matter),
		POOP_CASE(shortcuts, edge, two_keyboards_can_share_one),
		POOP_CASE(shortcuts, edge, work_with_every_script),
		POOP_CASE(digit_keys, normal, they_choose_a_workspace),
		POOP_CASE(digit_keys, edge, also_where_they_need_shift),
		POOP_CASE(digit_keys, failure, the_others_stay_with_the_app),
		POOP_CASE(shortcuts, failure, other_keys_stay_with_the_app),
	};
	return POOP_RUN(cases);
}

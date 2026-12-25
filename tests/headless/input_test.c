// Plugs in devices that exist only here, and looks at what apps would get.
#include "poopwm/platform/input.h"

#include "poop_test.h"

#include "poopwm/core/error.h"
#include "poopwm/core/shortcut.h"

#include <wayland-server-core.h>
#include <wayland-server-protocol.h>
#include <wayland-util.h>
#include <wlr/backend.h>
#include <wlr/backend/headless.h>
#include <wlr/interfaces/wlr_keyboard.h>
#include <wlr/types/wlr_input_device.h>
#include <wlr/types/wlr_keyboard.h>
#include <wlr/types/wlr_seat.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <xkbcommon/xkbcommon.h>

// As in linux/input-event-codes.h, which other systems lack. The names are
// those of an American keyboard.
enum {
	KEY_Q = 16,
	KEY_ENTER = 28,
	KEY_A = 30,
	KEY_LEFTSHIFT = 42,
	KEY_CAPSLOCK = 58,
	KEY_LEFTMETA = 125,
};

static struct wl_display *display;
static struct wlr_backend *backend; // NULL once a test destroyed it
static struct poop_input *input;
static struct wlr_seat *seat;

static struct wlr_keyboard keyboards[2];
static bool is_plugged[2];
static uint32_t leds[2];

static char typed[256]; // the keys that an app gets, such as "+30 -30 "
static struct wlr_keyboard_modifiers told; // to an app
static struct wlr_seat_keyboard_grab keyboard_grab;

static int shortcut_count;
static enum poop_shortcut last_shortcut;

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

static void start_backend(void) {
	display = wl_display_create();
	assert_non_null(display);
	backend = wlr_headless_backend_create(wl_display_get_event_loop(display));
	assert_non_null(backend);
}

static void log_in(void) {
	start_backend();
	typed[0] = '\0';
	told = (struct wlr_keyboard_modifiers){0};
	shortcut_count = 0;
	last_shortcut = POOP_SHORTCUT_NONE;
	enum poop_error error = poop_input_create(
		&input, display, backend, note_shortcut, &shortcut_count);
	assert_int_equal(error, POOP_OK);
	assert_non_null(input);
	seat = poop_input_seat(input);
	assert_non_null(seat);
	keyboard_grab.interface = &keyboard_grab_interface;
	wlr_seat_keyboard_start_grab(seat, &keyboard_grab);
}

static void unplug(int which) {
	assert_true(is_plugged[which]);
	is_plugged[which] = false;
	wlr_keyboard_finish(&keyboards[which]);
}

// wlroots checks that nobody listens to a device any more when it goes.
static void log_out(void) {
	wlr_seat_keyboard_end_grab(seat);
	poop_input_destroy(input);
	for (int i = 0; i < 2; i++)
		if (is_plugged[i])
			unplug(i);
	if (backend != NULL)
		wlr_backend_destroy(backend);
	wl_display_destroy(display);
}

static void note_leds(struct wlr_keyboard *keyboard, uint32_t lit) {
	leds[keyboard == &keyboards[1]] = lit;
}

static void plug(int which) {
	static const struct wlr_keyboard_impl impl = {
		.name = "test", .led_update = note_leds};
	leds[which] = 0;
	wlr_keyboard_init(&keyboards[which], &impl, "test");
	is_plugged[which] = true;
	wl_signal_emit_mutable(&backend->events.new_input, &keyboards[which].base);
}

static void send_key(int which, uint32_t code, bool is_down) {
	static uint32_t time;
	enum wl_keyboard_key_state state = WL_KEYBOARD_KEY_STATE_RELEASED;
	if (is_down)
		state = WL_KEYBOARD_KEY_STATE_PRESSED;
	struct wlr_keyboard_key_event event = {
		.time_msec = ++time,
		.keycode = code,
		.update_state = true,
		.state = state,
	};
	wlr_keyboard_notify_key(&keyboards[which], &event);
}

static void press(int which, uint32_t code) { send_key(which, code, true); }

static void release(int which, uint32_t code) { send_key(which, code, false); }

static void tap(int which, uint32_t code) {
	press(which, code);
	release(which, code);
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

POOP_TEST(input_create, normal, offers_a_seat_without_devices) {
	log_in();
	assert_int_equal(seat->capabilities, 0);
	assert_int_equal(wl_list_length(&seat->clients), 0);
	log_out();
}

// Such as when the parent session ends.
POOP_TEST(input_create, edge, the_backend_may_go_first) {
	log_in();
	plug(0);
	assert_int_equal(seat->capabilities, WL_SEAT_CAPABILITY_KEYBOARD);
	unplug(0);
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
		error = poop_input_create(
			&input, display, backend, note_shortcut, &shortcut_count);
		calls_until_failure = 0;
		if (error != POOP_OK)
			assert_null(input);
	}
	assert_int_equal(error, POOP_OK);
	poop_input_destroy(input);
	poop_input_destroy(NULL);
	wlr_backend_destroy(backend);
	wl_display_destroy(display);
	assert_int_in_range(calls, 5, 999);
}

POOP_TEST(keyboards, normal, apps_get_the_keys) {
	log_in();
	plug(0);
	assert_int_equal(seat->capabilities, WL_SEAT_CAPABILITY_KEYBOARD);
	tap(0, KEY_A);
	assert_string_equal(typed, "+30 -30 ");
	press(0, KEY_LEFTSHIFT);
	assert_int_equal(modifiers(), WLR_MODIFIER_SHIFT);
	assert_int_equal(symbol_of(KEY_A), 'A');
	release(0, KEY_LEFTSHIFT);
	assert_int_equal(modifiers(), 0);
	unplug(0);
	assert_int_equal(seat->capabilities, 0);
	log_out();
}

POOP_TEST(keyboards, normal, the_environment_sets_the_layout) {
	set_layout("fr", "");
	log_in();
	plug(0);
	assert_int_equal(symbol_of(KEY_A), 'q');
	log_out();
	set_layout("us", "");
}

POOP_TEST(keyboards, normal, held_keys_repeat) {
	log_in();
	plug(0);
	const struct wlr_keyboard *keyboard = wlr_seat_get_keyboard(seat);
	assert_non_null(keyboard);
	assert_int_in_range(keyboard->repeat_info.rate, 10, 50);
	assert_int_in_range(keyboard->repeat_info.delay, 200, 800);
	log_out();
}

POOP_TEST(keyboards, edge, several_act_as_one) {
	log_in();
	plug(0);
	plug(1);
	press(0, KEY_LEFTSHIFT);
	assert_int_equal(symbol_of(KEY_A), 'A');
	press(1, KEY_A);
	press(0, KEY_A);
	release(1, KEY_A); // the other one still holds it
	assert_string_equal(typed, "+42 +30 ");
	release(0, KEY_A);
	assert_string_equal(typed, "+42 +30 -30 ");
	release(0, KEY_LEFTSHIFT);
	unplug(0);
	assert_int_equal(seat->capabilities, WL_SEAT_CAPABILITY_KEYBOARD);
	tap(1, KEY_A);
	assert_string_equal(typed, "+42 +30 -30 -42 +30 -30 ");
	log_out();
}

// Otherwise, every key would be a shortcut from then on.
POOP_TEST(keyboards, edge, an_unplugged_one_lets_go_of_its_keys) {
	log_in();
	plug(0);
	plug(1);
	press(0, KEY_LEFTMETA);
	press(0, KEY_A);
	assert_int_equal(modifiers(), WLR_MODIFIER_LOGO);
	unplug(0);
	assert_non_null(strstr(typed, "-125 "));
	assert_non_null(strstr(typed, "-30 "));
	assert_int_equal(modifiers(), 0);
	press(1, KEY_LEFTSHIFT);
	assert_int_equal(modifiers(), WLR_MODIFIER_SHIFT);
	release(1, KEY_LEFTSHIFT);
	press(1, KEY_LEFTMETA);
	assert_int_equal(modifiers(), WLR_MODIFIER_LOGO);
	release(1, KEY_LEFTMETA);
	assert_int_equal(modifiers(), 0);
	log_out();
}

POOP_TEST(keyboards, edge, a_later_one_knows_about_caps_lock) {
	log_in();
	plug(0);
	tap(0, KEY_CAPSLOCK);
	assert_int_equal(symbol_of(KEY_A), 'A');
	assert_int_equal(leds[0], WLR_LED_CAPS_LOCK);
	plug(1);
	assert_int_equal(leds[1], WLR_LED_CAPS_LOCK);
	tap(1, KEY_LEFTSHIFT);
	assert_int_equal(symbol_of(KEY_A), 'A');
	tap(1, KEY_CAPSLOCK);
	assert_int_equal(symbol_of(KEY_A), 'a');
	assert_int_equal(leds[0], 0);
	assert_int_equal(leds[1], 0);
	log_out();
}

// A typing error must not lock anyone out.
POOP_TEST(keyboards, failure, an_unknown_layout_is_replaced) {
	set_layout("no-such-layout", "");
	log_in();
	plug(0);
	assert_int_equal(symbol_of(KEY_A), 'a');
	log_out();
	set_layout("us", "");
}

POOP_TEST(keyboards, failure, no_layout_at_all_is_an_error) {
	start_backend();
	input = (struct poop_input *)&input;
	has_no_layouts = true;
	enum poop_error error = poop_input_create(
		&input, display, backend, note_shortcut, &shortcut_count);
	has_no_layouts = false;
	assert_int_equal(error, POOP_ERR_KEYMAP);
	assert_null(input);
	wlr_backend_destroy(backend);
	wl_display_destroy(display);
}

POOP_TEST(shortcuts, normal, apps_do_not_get_them) {
	log_in();
	plug(0);
	press(0, KEY_LEFTMETA);
	press(0, KEY_ENTER);
	assert_int_equal(shortcut_count, 1);
	assert_int_equal(last_shortcut, POOP_SHORTCUT_TERMINAL);
	// In this order, nothing says any more that it was a shortcut.
	release(0, KEY_LEFTMETA);
	release(0, KEY_ENTER);
	assert_int_equal(shortcut_count, 1);
	assert_string_equal(typed, "+125 -125 ");
	tap(0, KEY_ENTER);
	assert_string_equal(typed, "+125 -125 +28 -28 ");
	log_out();
}

POOP_TEST(shortcuts, normal, shift_makes_another_one) {
	log_in();
	plug(0);
	press(0, KEY_LEFTMETA);
	tap(0, KEY_Q);
	assert_int_equal(last_shortcut, POOP_SHORTCUT_CLOSE);
	press(0, KEY_LEFTSHIFT);
	tap(0, KEY_Q);
	assert_int_equal(last_shortcut, POOP_SHORTCUT_QUIT);
	assert_int_equal(shortcut_count, 2);
	log_out();
}

POOP_TEST(shortcuts, edge, caps_lock_does_not_matter) {
	log_in();
	plug(0);
	tap(0, KEY_CAPSLOCK);
	press(0, KEY_LEFTMETA);
	tap(0, KEY_Q);
	assert_int_equal(last_shortcut, POOP_SHORTCUT_CLOSE);
	log_out();
}

POOP_TEST(shortcuts, edge, two_keyboards_can_share_one) {
	log_in();
	plug(0);
	plug(1);
	press(0, KEY_LEFTMETA);
	tap(1, KEY_ENTER);
	assert_int_equal(last_shortcut, POOP_SHORTCUT_TERMINAL);
	assert_int_equal(shortcut_count, 1);
	log_out();
}

// Q is where it is on the layout. If that has no Latin letters, the next one
// decides.
POOP_TEST(shortcuts, edge, work_with_every_script) {
	set_layout("ru,us", "grp:caps_toggle");
	log_in();
	plug(0);
	press(0, KEY_LEFTMETA);
	tap(0, KEY_Q);
	assert_int_equal(last_shortcut, POOP_SHORTCUT_CLOSE);
	tap(0, KEY_ENTER);
	assert_int_equal(last_shortcut, POOP_SHORTCUT_TERMINAL);
	log_out();

	set_layout("us,fr", "grp:caps_toggle");
	log_in();
	plug(0);
	press(0, KEY_LEFTMETA);
	tap(0, KEY_A);
	assert_int_equal(shortcut_count, 0);
	tap(0, KEY_CAPSLOCK);
	tap(0, KEY_A);
	assert_int_equal(shortcut_count, 1);
	assert_int_equal(last_shortcut, POOP_SHORTCUT_CLOSE);
	log_out();
	set_layout("us", "");
}

POOP_TEST(shortcuts, failure, other_keys_stay_with_the_app) {
	log_in();
	plug(0);
	tap(0, KEY_ENTER);
	press(0, KEY_LEFTMETA);
	tap(0, KEY_A);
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
		POOP_CASE(shortcuts, normal, apps_do_not_get_them),
		POOP_CASE(shortcuts, normal, shift_makes_another_one),
		POOP_CASE(shortcuts, edge, caps_lock_does_not_matter),
		POOP_CASE(shortcuts, edge, two_keyboards_can_share_one),
		POOP_CASE(shortcuts, edge, work_with_every_script),
		POOP_CASE(shortcuts, failure, other_keys_stay_with_the_app),
	};
	return POOP_RUN(cases);
}

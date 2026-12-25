#include "devices.h"

#include "poop_test.h"

#include <wayland-server-core.h>
#include <wayland-server-protocol.h>
#include <wlr/backend.h>
#include <wlr/interfaces/wlr_keyboard.h>
#include <wlr/interfaces/wlr_pointer.h>
#include <wlr/types/wlr_input_device.h>
#include <wlr/types/wlr_keyboard.h>
#include <wlr/types/wlr_pointer.h>

#include <stdbool.h>
#include <stdint.h>

static struct wlr_keyboard keyboards[2];
static bool is_plugged[2];
static uint32_t leds[2];

static struct wlr_pointer mice[2];
static bool is_mouse_plugged[2];

static void note_leds(struct wlr_keyboard *keyboard, uint32_t lit) {
	leds[keyboard == &keyboards[1]] = lit;
}

void poop_plug_keyboard(struct wlr_backend *backend, int which) {
	static const struct wlr_keyboard_impl impl = {
		.name = "test", .led_update = note_leds};
	leds[which] = 0;
	wlr_keyboard_init(&keyboards[which], &impl, "test");
	is_plugged[which] = true;
	wl_signal_emit_mutable(&backend->events.new_input, &keyboards[which].base);
}

void poop_unplug_keyboard(int which) {
	assert_true(is_plugged[which]);
	is_plugged[which] = false;
	wlr_keyboard_finish(&keyboards[which]);
}

uint32_t poop_keyboard_leds(int which) { return leds[which]; }

static void send_key(int which, uint32_t key, bool is_down) {
	static uint32_t time;
	enum wl_keyboard_key_state state = WL_KEYBOARD_KEY_STATE_RELEASED;
	if (is_down)
		state = WL_KEYBOARD_KEY_STATE_PRESSED;
	struct wlr_keyboard_key_event event = {
		.time_msec = ++time,
		.keycode = key,
		.update_state = true,
		.state = state,
	};
	wlr_keyboard_notify_key(&keyboards[which], &event);
}

void poop_press(int which, uint32_t key) { send_key(which, key, true); }

void poop_release(int which, uint32_t key) { send_key(which, key, false); }

void poop_tap(int which, uint32_t key) {
	poop_press(which, key);
	poop_release(which, key);
}

void poop_plug_mouse(struct wlr_backend *backend, int which) {
	static const struct wlr_pointer_impl impl = {.name = "test"};
	wlr_pointer_init(&mice[which], &impl, "test");
	is_mouse_plugged[which] = true;
	wl_signal_emit_mutable(&backend->events.new_input, &mice[which].base);
}

void poop_unplug_mouse(int which) {
	assert_true(is_mouse_plugged[which]);
	is_mouse_plugged[which] = false;
	wlr_pointer_finish(&mice[which]);
}

struct wlr_pointer *poop_mouse(int which) { return &mice[which]; }

void poop_move_mouse(int which, double x, double y) {
	struct wlr_pointer_motion_event event = {
		.pointer = &mice[which],
		.delta_x = x,
		.delta_y = y,
		.unaccel_dx = x,
		.unaccel_dy = y,
	};
	wl_signal_emit_mutable(&mice[which].events.motion, &event);
}

void poop_move_mouse_home(int which) {
	poop_move_mouse(which, -1000000, -1000000);
}

static void send_button(
	int which, uint32_t button, enum wl_pointer_button_state state) {
	struct wlr_pointer_button_event event = {
		.pointer = &mice[which], .button = button, .state = state};
	wlr_pointer_notify_button(&mice[which], &event);
}

void poop_press_button(int which) {
	send_button(which, BUTTON_LEFT, WL_POINTER_BUTTON_STATE_PRESSED);
}

void poop_release_button(int which) {
	send_button(which, BUTTON_LEFT, WL_POINTER_BUTTON_STATE_RELEASED);
}

void poop_press_right_button(int which) {
	send_button(which, BUTTON_RIGHT, WL_POINTER_BUTTON_STATE_PRESSED);
}

void poop_release_right_button(int which) {
	send_button(which, BUTTON_RIGHT, WL_POINTER_BUTTON_STATE_RELEASED);
}

void poop_end_frame(int which) {
	wl_signal_emit_mutable(&mice[which].events.frame, &mice[which]);
}

void poop_unplug_all(void) {
	for (int i = 0; i < 2; i++) {
		if (is_plugged[i])
			poop_unplug_keyboard(i);
		if (is_mouse_plugged[i])
			poop_unplug_mouse(i);
	}
}

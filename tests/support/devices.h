// Two keyboards and two mice that exist only here, for tests that run a
// compositor in their own process. Which one is meant is always 0 or 1.
// NOLINTNEXTLINE(llvm-header-guard): it wants the path of the checkout
#ifndef POOP_DEVICES_H
#define POOP_DEVICES_H

#include <stdint.h>

struct wlr_backend;
struct wlr_pointer;

// As in linux/input-event-codes.h, which other systems lack. The names are
// those of an American keyboard.
enum {
	KEY_1 = 2,
	KEY_2 = 3,
	KEY_3 = 4,
	KEY_9 = 10,
	KEY_0 = 11,
	KEY_Q = 16,
	KEY_E = 18,
	KEY_ENTER = 28,
	KEY_LEFTCTRL = 29,
	KEY_A = 30,
	KEY_H = 35,
	KEY_J = 36,
	KEY_K = 37,
	KEY_L = 38,
	KEY_LEFTSHIFT = 42,
	KEY_V = 47,
	KEY_B = 48,
	KEY_LEFTALT = 56,
	KEY_CAPSLOCK = 58,
	KEY_F2 = 60,
	KEY_F3 = 61,
	KEY_F12 = 88,
	KEY_LEFTMETA = 125,
	BUTTON_LEFT = 0x110,
	BUTTON_RIGHT = 0x111,
};

void poop_plug_keyboard(struct wlr_backend *backend, int which);
void poop_unplug_keyboard(int which);

// The lights of a keyboard that are on, as a set of wlr_keyboard_led.
uint32_t poop_keyboard_leds(int which);

void poop_press(int which, uint32_t key);
void poop_release(int which, uint32_t key);

// Presses and releases a key.
void poop_tap(int which, uint32_t key);

void poop_plug_mouse(struct wlr_backend *backend, int which);
void poop_unplug_mouse(int which);

// For events that nothing here sends.
struct wlr_pointer *poop_mouse(int which);

// Moves it by this many pixels.
void poop_move_mouse(int which, double x, double y);

// Moves it to the upper left corner of the first monitor. Where a cursor starts
// is up to wlroots.
void poop_move_mouse_home(int which);

void poop_press_button(int which);
void poop_release_button(int which);
void poop_press_right_button(int which);
void poop_release_right_button(int which);

// What the mouse did so far belongs together.
void poop_end_frame(int which);

// wlroots checks that nobody listens to a device any more when it goes. So call
// this after the compositor has forgotten them, and before the backend goes.
void poop_unplug_all(void);

#endif

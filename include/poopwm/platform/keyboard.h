#ifndef POOPWM_PLATFORM_KEYBOARD_H
#define POOPWM_PLATFORM_KEYBOARD_H

#include "poopwm/core/error.h"

struct poop_input_handler;
struct poop_press;
struct wlr_keyboard;
struct wlr_seat;
struct wlr_surface;

// All keyboards together. The real ones act as one, so Shift on one of them
// also counts for a key on another.
struct poop_keyboards;

// The layout comes from the environment, see xkeyboard-config(7):
// $XKB_DEFAULT_LAYOUT, _VARIANT, _OPTIONS, _MODEL and _RULES. If that makes no
// sense, it is the one of the USA. handler learns about shortcuts, and press
// about each key. On error, *out is NULL.
enum poop_error poop_keyboards_create(struct poop_keyboards **out,
	struct wlr_seat *seat, struct poop_press *press,
	const struct poop_input_handler *handler);

// Uses this keyboard, too, until it is unplugged.
void poop_keyboards_add(
	struct poop_keyboards *keyboards, struct wlr_keyboard *keyboard);

// The same for one that exists only in a program. It keeps its own layout and
// modifiers. Shortcuts work on it as well.
void poop_keyboards_add_program(
	struct poop_keyboards *keyboards, struct wlr_keyboard *keyboard);

// Gives the keys to an app, or to nobody if surface is NULL.
void poop_keyboards_focus(
	struct poop_keyboards *keyboards, struct wlr_surface *surface);

// Call this before the seat is destroyed. NULL is allowed.
void poop_keyboards_destroy(struct poop_keyboards *keyboards);

#endif

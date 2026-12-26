#ifndef POOPWM_CORE_X11_HINTS_H
#define POOPWM_CORE_X11_HINTS_H

#include "poopwm/core/pull.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// What X11 apps say about their windows, as in the ICCCM and the EWMH. A
// property is a list of numbers, and an app can put there what it wants.

// From WM_NORMAL_HINTS: how small and how large the window can be. 0 for no
// limit. Nonsense counts as none.
struct poop_limits poop_x11_limits(const uint32_t *values, size_t count);

// How a window wants to get the keys.
enum poop_x11_focus {
	POOP_X11_FOCUS_NEVER,
	POOP_X11_FOCUS_GIVEN, // we give it to the window
	POOP_X11_FOCUS_TOLD, // we do, and tell the app about it
	POOP_X11_FOCUS_TAKEN, // we only tell the app, and it takes it
};

// From WM_HINTS, and whether WM_PROTOCOLS has WM_TAKE_FOCUS. An app that says
// nothing wants to be given the focus.
enum poop_x11_focus poop_x11_focus(
	const uint32_t *hints, size_t count, bool takes_focus);

// From _NET_WM_WINDOW_TYPE, with the names of the types in it. The first one
// that we know counts. Whether such a window is made for a size of its own.
bool poop_x11_floats(const char *const *types, size_t count);

// From _NET_WM_MOVERESIZE: which sides the mouse shall pull, as a set of
// POOP_SIDE_, or 0 to move the window. False if it is about the keyboard, or
// nonsense.
bool poop_x11_sides(uint32_t direction, unsigned *sides);

// From _NET_WM_STATE, as a message: whether the state is on afterwards. An
// action that we don't know changes nothing.
bool poop_x11_state_after(uint32_t action, bool is_on);

#endif

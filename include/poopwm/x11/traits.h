#ifndef POOPWM_X11_TRAITS_H
#define POOPWM_X11_TRAITS_H

#include "poopwm/core/pull.h"
#include "poopwm/core/x11_hints.h"

#include <stdbool.h>
#include <stdint.h>
#include <xcb/xcb.h>
#include <xcb/xproto.h>

struct poop_atoms;

// What an app says about a window with its properties.
struct poop_traits {
	int width; // now
	int height;
	bool is_visible; // or only there to catch clicks
	uint32_t process; // or 0 if the server doesn't know
	xcb_window_t owner; // WM_TRANSIENT_FOR, or none
	struct poop_limits limits;
	enum poop_x11_focus focus;
	bool floats;
	bool can_close; // it wants to be asked
	bool is_modal;
	bool is_fullscreen; // wants to be
};

// Asks for everything at once, so it waits for the server only once. False if
// the window is gone.
bool poop_traits_read(xcb_connection_t *x11, const struct poop_atoms *atoms,
	xcb_window_t window, struct poop_traits *traits);

// Whether a change of this property changes the traits. The window manager
// itself writes the state while the window is open.
bool poop_traits_depend_on(const struct poop_atoms *atoms, xcb_atom_t property);

#endif

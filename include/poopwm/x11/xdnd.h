#ifndef POOPWM_X11_XDND_H
#define POOPWM_X11_XDND_H

#include "poopwm/x11/atoms.h"

#include <stdint.h>
#include <xcb/xcb.h>
#include <xcb/xproto.h>

// Drag and drop between X11 apps. All toolkits do it with these messages.

enum {
	POOP_XDND_VERSION = 5, // the newest
	POOP_XDND_FEW = 3, // formats that a message has room for
};

// Which version to use with an app that knows this one. 0 if that is too old.
uint32_t poop_xdnd_agree(uint32_t version);

// Sends one from this window to the other one. All of them begin with where
// they come from, and the rest depends on the message.
void poop_xdnd_tell(xcb_connection_t *x11, const struct poop_atoms *atoms,
	xcb_window_t from, xcb_window_t to, enum poop_atom message,
	const uint32_t rest[static 4]);

// Actions are those of wl_data_device_manager, one at a time. X11 apps know
// more, such as links. As others don't, these are copies here.
xcb_atom_t poop_xdnd_name_action(
	const struct poop_atoms *atoms, uint32_t action);
uint32_t poop_xdnd_read_action(const struct poop_atoms *atoms, xcb_atom_t name);

#endif

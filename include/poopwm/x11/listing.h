#ifndef POOPWM_X11_LISTING_H
#define POOPWM_X11_LISTING_H

#include "poopwm/core/x11_formats.h"
#include "poopwm/x11/names.h"

#include <stddef.h>
#include <xcb/xcb.h>
#include <xcb/xproto.h>

// What an X11 app offers, and as which MIME types Wayland apps get it.
struct poop_listing {
	struct poop_names names;
	xcb_atom_t atoms[POOP_MAX_NAMES];
	struct poop_x11_format formats[POOP_MAX_NAMES + 2]; // text has two more
	size_t format_count;
};

// Fills an empty one from the names that the app has listed, up to
// POOP_MAX_NAMES. Waits for the X server, but only once.
void poop_listing_read(struct poop_listing *listing, xcb_connection_t *x11,
	const xcb_atom_t *atoms, size_t count);

// What to ask the app for if somebody wants this MIME type. None if it doesn't
// have that.
xcb_atom_t poop_listing_find(
	const struct poop_listing *listing, const char *type);

// Makes it empty.
void poop_listing_clear(struct poop_listing *listing);

#endif

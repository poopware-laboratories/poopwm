#include "poopwm/x11/listing.h"

#include "poopwm/core/x11_formats.h"
#include "poopwm/x11/names.h"

#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <xcb/xcb.h>
#include <xcb/xproto.h>

void poop_listing_read(struct poop_listing *listing, xcb_connection_t *x11,
	const xcb_atom_t *atoms, size_t count) {
	xcb_get_atom_name_cookie_t cookies[POOP_MAX_NAMES];
	if (count > POOP_MAX_NAMES)
		count = POOP_MAX_NAMES;
	for (size_t i = 0; i < count; i++)
		cookies[i] = xcb_get_atom_name(x11, atoms[i]);
	for (size_t i = 0; i < count; i++) {
		xcb_get_atom_name_reply_t *reply =
			xcb_get_atom_name_reply(x11, cookies[i], NULL);
		if (reply != NULL &&
			poop_names_add(&listing->names, xcb_get_atom_name_name(reply),
				(size_t)xcb_get_atom_name_name_length(reply)))
			listing->atoms[listing->names.count - 1] = atoms[i];
		free(reply);
	}
	listing->format_count =
		poop_x11_format_types(poop_names_view(&listing->names),
			listing->names.count, listing->formats,
			sizeof(listing->formats) / sizeof(listing->formats[0]));
}

xcb_atom_t poop_listing_find(
	const struct poop_listing *listing, const char *type) {
	for (size_t i = 0; i < listing->format_count; i++)
		if (strcmp(listing->formats[i].type, type) == 0)
			return listing->atoms[listing->formats[i].name];
	return XCB_ATOM_NONE;
}

void poop_listing_clear(struct poop_listing *listing) {
	poop_names_clear(&listing->names);
	listing->format_count = 0;
}

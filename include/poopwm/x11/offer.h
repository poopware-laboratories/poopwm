#ifndef POOPWM_X11_OFFER_H
#define POOPWM_X11_OFFER_H

#include "poopwm/x11/names.h"

#include <stddef.h>
#include <stdint.h>
#include <xcb/xcb.h>
#include <xcb/xproto.h>

struct poop_atoms;
struct poop_to_x11;

enum { POOP_MAX_FORMATS = POOP_MAX_NAMES + 1 }; // text has one more name

// What a Wayland app offers to X11 apps.
struct poop_offer {
	struct poop_names types; // MIME
	// Lets the app write it to fd, as this type.
	void (*receive)(void *proxy, const char *type, int fd);
	void *proxy;
};

// The names of all its formats for X11 apps. Returns how many there are, at
// most POOP_MAX_FORMATS.
size_t poop_offer_formats(const struct poop_offer *offer, xcb_connection_t *x11,
	uint32_t formats[static POOP_MAX_FORMATS]);

// Gives an X11 app what it has asked for, or tells it that it gets nothing. The
// latter also if offer is NULL. It is there since then.
void poop_offer_answer(const struct poop_offer *offer, xcb_connection_t *x11,
	const struct poop_atoms *atoms, struct poop_to_x11 *to,
	const xcb_selection_request_event_t *request, xcb_timestamp_t since);

#endif

#ifndef POOPWM_X11_DRAGS_H
#define POOPWM_X11_DRAGS_H

#include <stdint.h>
#include <xcb/xcb.h>
#include <xcb/xproto.h>

struct poop_access;
struct poop_atoms;
struct poop_drops;
struct poopwm_x11_server_v1;

// Lets the user drag things from X11 apps to all others. X11 apps only find
// windows of their X server. So while the cursor is over anything else, there
// is a window of ours that covers everything, and what they do with that one
// happens to whoever is below the cursor. Nobody sees it.
struct poop_x11_drags;

// NULL if drops is NULL, or without memory. Drops have to live longer.
struct poop_x11_drags *poop_x11_drags_create(xcb_connection_t *x11,
	const struct poop_atoms *atoms, const struct poop_access *access,
	struct poopwm_x11_server_v1 *server, const struct poop_drops *drops);

// NULL is allowed, here and below.
void poop_x11_drags_destroy(struct poop_x11_drags *drags);

// While the user holds a button on an X11 window, this is below the cursor. See
// enum poopwm_x11_server_v1_below.
void poop_x11_drags_look(struct poop_x11_drags *drags, uint32_t below);

// For every event from the X server.
void poop_x11_drags_handle(
	struct poop_x11_drags *drags, const xcb_generic_event_t *event);

#endif

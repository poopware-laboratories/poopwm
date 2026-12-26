#ifndef POOPWM_X11_FROM_X11_H
#define POOPWM_X11_FROM_X11_H

#include <xcb/xcb.h>
#include <xcb/xproto.h>

struct poop_atoms;
struct poop_from_x11;
struct wl_event_loop;

// Fetches data from X11 apps, for Wayland apps that paste it. NULL if there is
// no memory.
struct poop_from_x11 *poop_from_x11_create(xcb_connection_t *x11,
	const struct poop_atoms *atoms, struct wl_event_loop *loop);

// Whoever still waits for data gets no more.
void poop_from_x11_destroy(struct poop_from_x11 *from);

// Asks the owner of this selection for this format. Writes to fd what it
// answers, in the background, and then closes fd.
void poop_from_x11_fetch(struct poop_from_x11 *from, xcb_atom_t selection,
	xcb_atom_t format, int fd);

// For every event from the X server.
void poop_from_x11_handle(
	struct poop_from_x11 *from, const xcb_generic_event_t *event);

#endif

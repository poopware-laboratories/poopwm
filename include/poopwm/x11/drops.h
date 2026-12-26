#ifndef POOPWM_X11_DROPS_H
#define POOPWM_X11_DROPS_H

#include <xcb/xcb.h>
#include <xcb/xproto.h>

struct poop_access;
struct poop_atoms;
struct wl_data_device;
struct wl_surface;

// Lets the user drop things from Wayland apps onto X11 windows. To these, they
// come from a window of ours, as XDND wants it.
struct poop_drops;

// A window that things can be dropped onto.
struct poop_drop_site;

// NULL if poopwm doesn't offer what this needs, or without memory.
struct poop_drops *poop_drops_create(xcb_connection_t *x11,
	const struct poop_atoms *atoms, const struct poop_access *access);

// What drags to Wayland apps need, too: the device, and the window from which
// everything comes that is not theirs.
struct wl_data_device *poop_drops_device(const struct poop_drops *drops);
xcb_window_t poop_drops_window(const struct poop_drops *drops);

// All windows have to be removed. NULL is allowed.
void poop_drops_destroy(struct poop_drops *drops);

// NULL if drops is NULL, or without memory.
struct poop_drop_site *poop_drops_add(
	struct poop_drops *drops, xcb_window_t window);

// NULL is allowed.
void poop_drops_remove(struct poop_drop_site *site);

// Where poopwm says what is dragged over the window.
struct wl_surface *poop_drop_site_surface(const struct poop_drop_site *site);

// For every event from the X server. NULL is allowed.
void poop_drops_handle(
	struct poop_drops *drops, const xcb_generic_event_t *event);

#endif

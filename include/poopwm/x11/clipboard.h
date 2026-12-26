#ifndef POOPWM_X11_CLIPBOARD_H
#define POOPWM_X11_CLIPBOARD_H

#include <xcb/xcb.h>

struct ext_data_control_manager_v1;
struct poop_atoms;
struct poop_clipboard;
struct wl_display;
struct wl_event_loop;
struct wl_seat;

// What the clipboard needs besides the X server.
struct poop_clipboard_access {
	struct wl_event_loop *loop;
	struct wl_display *poopwm;
	struct wl_seat *seat;
	struct ext_data_control_manager_v1 *manager;
};

// Connects the clipboard of poopwm with that of the X server, and the same for
// selected text. Waits for poopwm, so that the first app finds what is already
// there. NULL if that fails.
struct poop_clipboard *poop_clipboard_create(xcb_connection_t *x11,
	const struct poop_atoms *atoms, const struct poop_clipboard_access *access);

// What X11 apps have copied is gone then.
void poop_clipboard_destroy(struct poop_clipboard *clipboard);

// For every event from the X server.
void poop_clipboard_handle(
	struct poop_clipboard *clipboard, const xcb_generic_event_t *event);

#endif

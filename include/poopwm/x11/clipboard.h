#ifndef POOPWM_X11_CLIPBOARD_H
#define POOPWM_X11_CLIPBOARD_H

#include <xcb/xcb.h>

struct poop_access;
struct poop_atoms;
struct poop_clipboard;

// Connects the clipboard of poopwm with that of the X server, and the same for
// selected text. Waits for poopwm, so that the first app finds what is already
// there. NULL if that fails.
struct poop_clipboard *poop_clipboard_create(xcb_connection_t *x11,
	const struct poop_atoms *atoms, const struct poop_access *access);

// What X11 apps have copied is gone then.
void poop_clipboard_destroy(struct poop_clipboard *clipboard);

// For every event from the X server.
void poop_clipboard_handle(
	struct poop_clipboard *clipboard, const xcb_generic_event_t *event);

#endif

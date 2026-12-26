#ifndef POOPWM_X11_TO_X11_H
#define POOPWM_X11_TO_X11_H

#include <stdbool.h>
#include <xcb/xcb.h>
#include <xcb/xproto.h>

struct poop_atoms;
struct poop_to_x11;
struct wl_event_loop;

// Hands data to X11 apps that paste it. NULL if there is no memory.
struct poop_to_x11 *poop_to_x11_create(xcb_connection_t *x11,
	const struct poop_atoms *atoms, struct wl_event_loop *loop);

void poop_to_x11_destroy(struct poop_to_x11 *to);

// Tells an app that what it has asked for is there, or that it gets nothing.
void poop_to_x11_answer(xcb_connection_t *x11,
	const xcb_selection_request_event_t *request, bool is_there);

// Reads from fd until its end, in the background, and hands all of it to the
// app that has asked. Closes fd. We have to get the events of the app's window
// about properties, and about its end.
void poop_to_x11_hand_over(struct poop_to_x11 *to,
	const xcb_selection_request_event_t *request, int fd);

// For every event from the X server.
void poop_to_x11_handle(
	struct poop_to_x11 *to, const xcb_generic_event_t *event);

#endif

#ifndef POOPWM_X11_SEND_H
#define POOPWM_X11_SEND_H

#include <stddef.h>
#include <stdint.h>
#include <xcb/xcb.h>
#include <xcb/xproto.h>

// Sends an event to whoever listens to one of the kinds in mask at this window,
// or to its app if mask is 0. The X server always takes 32 bytes. Many events
// are shorter, and get zeros at the end.
void poop_x11_send(xcb_connection_t *x11, xcb_window_t window, uint32_t mask,
	const void *event, size_t size);

#endif

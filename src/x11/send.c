#include "poopwm/x11/send.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <xcb/xcb.h>
#include <xcb/xproto.h>

enum { EVENT_SIZE = 32 };

void poop_x11_send(xcb_connection_t *x11, xcb_window_t window, uint32_t mask,
	const void *event, size_t size) {
	char bytes[EVENT_SIZE] = {0};
	memcpy(bytes, event, size < EVENT_SIZE ? size : EVENT_SIZE);
	xcb_send_event(x11, 0, window, mask, bytes);
}

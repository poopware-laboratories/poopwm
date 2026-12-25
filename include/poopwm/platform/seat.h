#ifndef POOPWM_PLATFORM_SEAT_H
#define POOPWM_PLATFORM_SEAT_H

#include <wayland-server-protocol.h>

#include <stdbool.h>

struct wlr_seat;

// Tells apps whether there is a device of this kind. The others stay.
void poop_seat_offer(
	struct wlr_seat *seat, enum wl_seat_capability capability, bool is_there);

#endif

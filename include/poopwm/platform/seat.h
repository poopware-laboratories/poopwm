#ifndef POOPWM_PLATFORM_SEAT_H
#define POOPWM_PLATFORM_SEAT_H

#include <wayland-server-protocol.h>

#include <stdbool.h>

struct wlr_seat;

// Tells apps whether there is a device of this kind. The others stay.
void poop_seat_offer(
	struct wlr_seat *seat, enum wl_seat_capability capability, bool is_there);

// The modifiers that are held on the keyboard that was used last, as a set of
// those in poopwm/core/shortcut.h. The others don't matter for shortcuts.
unsigned poop_seat_modifiers(struct wlr_seat *seat);

#endif

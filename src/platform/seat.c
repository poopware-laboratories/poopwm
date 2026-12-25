#include "poopwm/platform/seat.h"

#include <wayland-server-protocol.h>
#include <wlr/types/wlr_seat.h>

#include <stdbool.h>
#include <stdint.h>

void poop_seat_offer(
	struct wlr_seat *seat, enum wl_seat_capability capability, bool is_there) {
	uint32_t others = seat->capabilities & ~(uint32_t)capability;
	wlr_seat_set_capabilities(
		seat, is_there ? others | (uint32_t)capability : others);
}

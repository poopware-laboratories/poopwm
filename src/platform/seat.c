#include "poopwm/platform/seat.h"

#include "poopwm/core/shortcut.h"

#include <wayland-server-protocol.h>
#include <wlr/types/wlr_keyboard.h>
#include <wlr/types/wlr_seat.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

void poop_seat_offer(
	struct wlr_seat *seat, enum wl_seat_capability capability, bool is_there) {
	uint32_t others = seat->capabilities & ~(uint32_t)capability;
	wlr_seat_set_capabilities(
		seat, is_there ? others | (uint32_t)capability : others);
}

unsigned poop_seat_modifiers(struct wlr_seat *seat) {
	static const struct {
		uint32_t theirs;
		unsigned ours;
	} names[] = {
		{WLR_MODIFIER_SHIFT, POOP_MODIFIER_SHIFT},
		{WLR_MODIFIER_CTRL, POOP_MODIFIER_CTRL},
		{WLR_MODIFIER_ALT, POOP_MODIFIER_ALT},
		{WLR_MODIFIER_LOGO, POOP_MODIFIER_LOGO},
	};
	struct wlr_keyboard *keyboard = wlr_seat_get_keyboard(seat);
	uint32_t held = keyboard != NULL ? wlr_keyboard_get_modifiers(keyboard) : 0;
	unsigned modifiers = 0;
	for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
		if ((held & names[i].theirs) != 0)
			modifiers |= names[i].ours;
	return modifiers;
}

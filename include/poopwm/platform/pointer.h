#ifndef POOPWM_PLATFORM_POINTER_H
#define POOPWM_PLATFORM_POINTER_H

#include "poopwm/core/error.h"

struct wlr_output_layout;
struct wlr_pointer;
struct wlr_seat;

// All mice, touchpads and the like together. They move the same cursor, which
// is only visible while there is one of them.
struct poop_pointers;

// The cursor moves on the monitors in layout. How it looks comes from the
// environment: $XCURSOR_THEME, and $XCURSOR_SIZE in pixels at scale 1. On
// error, *out is NULL.
enum poop_error poop_pointers_create(struct poop_pointers **out,
	struct wlr_seat *seat, struct wlr_output_layout *layout);

// Uses this one, too, until it is unplugged.
void poop_pointers_add(
	struct poop_pointers *pointers, struct wlr_pointer *pointer);

// Call this before the seat and the layout are destroyed. NULL is allowed.
void poop_pointers_destroy(struct poop_pointers *pointers);

#endif

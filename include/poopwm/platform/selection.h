#ifndef POOPWM_PLATFORM_SELECTION_H
#define POOPWM_PLATFORM_SELECTION_H

#include "poopwm/core/error.h"

struct wl_display;
struct wlr_seat;

// Copy and paste between apps: what the user has copied, and the text that was
// selected last, which the middle button pastes.
struct poop_selections;

// Offers both to apps. The one with the focus learns what there is, and only an
// app that has had the focus or the pointer can replace it. Clipboard managers
// may do both at any time, so poop_sandbox_offer hides their protocols from
// apps in a sandbox. On error, *out is NULL.
enum poop_error poop_selections_create(struct poop_selections **out,
	struct wl_display *display, struct wlr_seat *seat);

// Call this before the seat is destroyed. NULL is allowed.
void poop_selections_destroy(struct poop_selections *selections);

#endif

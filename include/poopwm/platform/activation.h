#ifndef POOPWM_PLATFORM_ACTIVATION_H
#define POOPWM_PLATFORM_ACTIVATION_H

#include "poopwm/core/error.h"

#include <stdbool.h>

struct poop_press;
struct poop_starts;
struct poop_ticket;
struct wl_display;
struct wlr_surface;

// Apps that ask for the focus, for themselves or for an app that they start.
struct poop_activation;

// Gets data, the surface that wants the focus, its ticket if it has one that we
// know, and whether the last press of the user is the reason: a click on a
// link, for example.
typedef void poop_activation_handler(void *data, struct wlr_surface *surface,
	struct poop_ticket *ticket, bool is_wanted);

// Lets apps ask. Their tokens are the texts of tickets. On error, *out is NULL.
enum poop_error poop_activation_create(struct poop_activation **out,
	struct wl_display *display, const struct poop_press *press,
	struct poop_starts *starts, poop_activation_handler *handler, void *data);

// Call this when all apps are disconnected, before the display is destroyed.
// NULL is allowed.
void poop_activation_destroy(struct poop_activation *activation);

#endif

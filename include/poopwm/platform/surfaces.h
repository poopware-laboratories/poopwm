#ifndef POOPWM_PLATFORM_SURFACES_H
#define POOPWM_PLATFORM_SURFACES_H

#include <stdbool.h>

struct wl_display;
struct wlr_renderer;
struct wlr_scene;

// Lets apps draw, in shared memory or on the GPU, into what scene shows. Lasts
// until the display is destroyed. False without memory.
bool poop_surfaces_offer(struct wl_display *display,
	struct wlr_renderer *renderer, struct wlr_scene *scene);

#endif

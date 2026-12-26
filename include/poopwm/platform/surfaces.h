#ifndef POOPWM_PLATFORM_SURFACES_H
#define POOPWM_PLATFORM_SURFACES_H

#include <stdbool.h>

struct wl_display;
struct wlr_backend;
struct wlr_renderer;
struct wlr_scene;
struct wlr_surface;

// Lets apps draw, in shared memory or on the GPU, into what scene shows. Their
// pictures can have any size there, so that they are sharp at every scale. Apps
// can also fill areas with one color without a picture, make something
// transparent, and learn when a monitor of backend has shown it. If renderer
// can convert colors, they can say in which color space a picture is. Lasts
// until the display is destroyed. False without memory.
bool poop_surfaces_offer(struct wl_display *display,
	struct wlr_backend *backend, struct wlr_renderer *renderer,
	struct wlr_scene *scene);

// Tells an app how large to draw something before it is visible. After that,
// scene does.
void poop_surfaces_tell_scale(struct wlr_surface *surface, double scale);

#endif

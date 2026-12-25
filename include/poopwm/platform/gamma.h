#ifndef POOPWM_PLATFORM_GAMMA_H
#define POOPWM_PLATFORM_GAMMA_H

#include <stdbool.h>

struct wl_display;
struct wlr_scene;

// Lets programs such as gammastep change the colors of the monitors that show
// scene, for example to warmer ones at night. Apps in a sandbox don't get to
// see this. Lasts until the display is destroyed. False without memory.
bool poop_gamma_offer(struct wl_display *display, struct wlr_scene *scene);

#endif

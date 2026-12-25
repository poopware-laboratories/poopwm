#ifndef POOPWM_PLATFORM_DECORATIONS_H
#define POOPWM_PLATFORM_DECORATIONS_H

#include <stdbool.h>

struct wl_display;

// Tells apps not to draw a title bar or a border, because we draw the border.
// Lasts until the display is destroyed. False without memory.
bool poop_decorations_offer(struct wl_display *display);

#endif

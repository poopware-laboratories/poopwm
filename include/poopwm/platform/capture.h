#ifndef POOPWM_PLATFORM_CAPTURE_H
#define POOPWM_PLATFORM_CAPTURE_H

#include <stdbool.h>

struct wl_display;

// Lets programs take pictures of a monitor, one at a time for a screenshot or
// one after each change to share the screen. Apps in a sandbox don't get to see
// this. Lasts until the display is destroyed. False without memory.
bool poop_capture_offer(struct wl_display *display);

#endif

#ifndef POOPWM_PLATFORM_SANDBOX_H
#define POOPWM_PLATFORM_SANDBOX_H

#include <stdbool.h>

struct wl_display;

// Lets programs such as Flatpak tell us which apps are in a sandbox. Those see
// only what is harmless, see poop_protocol_is_harmless(), whether it is offered
// before or after this call. Lasts until the display is destroyed. False
// without memory.
bool poop_sandbox_offer(struct wl_display *display);

#endif

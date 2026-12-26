#ifndef POOPWM_PLATFORM_XDG_WINDOWS_H
#define POOPWM_PLATFORM_XDG_WINDOWS_H

#include <stdbool.h>

struct poop_windows;
struct wl_display;
struct wlr_output_layout;

// The windows of Wayland apps, through xdg-shell.
struct poop_xdg_windows;

// Adds each one to windows. NULL without memory.
struct poop_xdg_windows *poop_xdg_windows_create(struct wl_display *display,
	struct poop_windows *windows, struct wlr_output_layout *layout);

// Call this when all apps are disconnected. NULL is allowed.
void poop_xdg_windows_destroy(struct poop_xdg_windows *xdg);

#endif

#ifndef POOPWM_PLATFORM_X11_WINDOWS_H
#define POOPWM_PLATFORM_X11_WINDOWS_H

struct poop_windows;
struct wl_display;

// The windows of X11 apps, which a helper program tells us about, see
// protocols/poopwm-x11-v1.xml. So we never speak X11, and never wait for an X
// server.
struct poop_x11_windows;

// Adds each one to windows. NULL without memory.
struct poop_x11_windows *poop_x11_windows_create(
	struct wl_display *display, struct poop_windows *windows);

// Call this when all apps are disconnected. NULL is allowed.
void poop_x11_windows_destroy(struct poop_x11_windows *x11);

#endif

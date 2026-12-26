#include "poopwm/platform/x11_windows.h"

#include <stddef.h>

struct poop_x11_windows *poop_x11_windows_create(
	struct wl_display *display, struct poop_windows *windows) {
	(void)display;
	(void)windows;
	return NULL;
}

void poop_x11_windows_destroy(struct poop_x11_windows *x11) { (void)x11; }

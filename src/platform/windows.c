#include "poopwm/platform/windows.h"

#include "poopwm/core/error.h"
#include "poopwm/core/shortcut.h"

#include <stdbool.h>
#include <stddef.h>

enum poop_error poop_windows_create(struct poop_windows **out,
	struct wl_display *display, struct wlr_scene *scene,
	struct wlr_output_layout *layout, struct poop_input *input) {
	(void)display;
	(void)scene;
	(void)layout;
	(void)input;
	*out = NULL;
	return POOP_OK;
}

bool poop_windows_handle(
	struct poop_windows *windows, enum poop_shortcut shortcut) {
	(void)windows;
	(void)shortcut;
	return false;
}

void poop_windows_click(struct poop_windows *windows, double x, double y) {
	(void)windows;
	(void)x;
	(void)y;
}

void poop_windows_destroy(struct poop_windows *windows) { (void)windows; }

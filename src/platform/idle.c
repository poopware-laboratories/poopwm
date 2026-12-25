#include "poopwm/platform/idle.h"

#include <stddef.h>

struct poop_idle *poop_idle_create(struct wl_display *display,
	struct wlr_seat *seat, struct wlr_output_layout *layout,
	struct wlr_scene *scene) {
	(void)display;
	(void)seat;
	(void)layout;
	(void)scene;
	return NULL;
}

void poop_idle_watch(struct poop_idle *idle, struct wlr_input_device *device) {
	(void)idle;
	(void)device;
}

void poop_idle_look_again(struct poop_idle *idle) { (void)idle; }

void poop_idle_destroy(struct poop_idle *idle) { (void)idle; }

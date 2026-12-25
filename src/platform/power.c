#include "poopwm/platform/power.h"

#include <wayland-server-core.h>
#include <wlr/types/wlr_output_power_management_v1.h>

#include <stddef.h>
#include <stdlib.h>

struct poop_power {
	struct wlr_output_layout *layout;
};

struct poop_power *poop_power_create(struct wl_display *display,
	struct wlr_output_layout *layout, void (*changed)(void *data), void *data) {
	(void)changed;
	(void)data;
	if (wlr_output_power_manager_v1_create(display) == NULL)
		return NULL;
	struct poop_power *power = calloc(1, sizeof(*power));
	if (power == NULL)
		return NULL;
	power->layout = layout;
	return power;
}

void poop_power_wake(struct poop_power *power) { (void)power; }

void poop_power_destroy(struct poop_power *power) { free(power); }

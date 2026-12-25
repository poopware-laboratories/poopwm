#include "poopwm/platform/gamma.h"

#include <wlr/types/wlr_gamma_control_v1.h>

#include <stdbool.h>
#include <stddef.h>

bool poop_gamma_offer(struct wl_display *display, struct wlr_scene *scene) {
	(void)scene;
	return wlr_gamma_control_manager_v1_create(display) != NULL;
}

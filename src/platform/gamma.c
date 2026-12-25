#include "poopwm/platform/gamma.h"

#include <wlr/types/wlr_gamma_control_v1.h>
#include <wlr/types/wlr_scene.h>

#include <stdbool.h>
#include <stddef.h>

bool poop_gamma_offer(struct wl_display *display, struct wlr_scene *scene) {
	struct wlr_gamma_control_manager_v1 *manager =
		wlr_gamma_control_manager_v1_create(display);
	if (manager == NULL)
		return false;
	// The scene gives them to the monitor with the next frame, and again when
	// it was off.
	wlr_scene_set_gamma_control_manager_v1(scene, manager);
	return true;
}

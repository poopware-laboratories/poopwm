#include "poopwm/platform/sandbox.h"

#include <stdbool.h>

bool poop_sandbox_offer(struct wl_display *display) {
	(void)display;
	return true;
}

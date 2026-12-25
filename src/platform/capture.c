#include "poopwm/platform/capture.h"

#include <stdbool.h>

bool poop_capture_offer(struct wl_display *display) {
	(void)display;
	return true;
}

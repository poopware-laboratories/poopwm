#include "poopwm/platform/reaper.h"

#include <stdbool.h>
#include <stddef.h>
#include <sys/types.h>

bool poop_reaper_enter(void) { return false; }

size_t poop_reaper_children(pid_t *children, size_t max) {
	(void)children;
	(void)max;
	return 0;
}

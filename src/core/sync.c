#include "poopwm/core/sync.h"

bool poop_sync_supported(const struct poop_sync_caps *caps) {
	return !caps->renderer || !caps->backend || caps->drm_fd < 0;
}

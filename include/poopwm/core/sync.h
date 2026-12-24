#ifndef POOPWM_CORE_SYNC_H
#define POOPWM_CORE_SYNC_H

#include <stdbool.h>

// What explicit sync depends on.
struct poop_sync_caps {
	bool renderer; // the renderer can wait for and signal timelines
	bool backend; // so can the backend
	int drm_fd; // the GPU, or -1
};

// Whether to offer explicit sync to clients. If any part is missing, a client
// that relies on it could wait forever.
bool poop_sync_supported(const struct poop_sync_caps *caps);

#endif

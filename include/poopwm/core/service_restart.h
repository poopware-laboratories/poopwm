#ifndef POOPWM_CORE_SERVICE_RESTART_H
#define POOPWM_CORE_SERVICE_RESTART_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The failures of one service so far. Starts as {0}.
struct poop_service_restart {
	int64_t recent[4]; // times of the last failures that still count
	size_t count; // used entries of recent
	bool gave_up;
};

// Records a failure at now_ms, on a clock that never goes back. Returns how
// many ms to wait before the next start: one second, and twice as long after
// each further failure within a minute. The fifth one returns -1, for good.
int poop_service_restart_next(
	struct poop_service_restart *state, int64_t now_ms);

#endif

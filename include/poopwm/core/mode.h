#ifndef POOPWM_CORE_MODE_H
#define POOPWM_CORE_MODE_H

#include <stdbool.h>

// A size and a refresh rate that a monitor offers.
struct poop_mode {
	int width;
	int height;
	int refresh; // in mHz, or 0 if unknown
	bool is_preferred; // by the monitor
};

// Which mode to try after previous, or first if that is -1. Returns its index,
// or -1 if none is left. Those with the size that the monitor prefers come
// first, the fastest at the front: many monitors prefer 60 Hz, but can do more.
// The others follow, the largest at the front, in case that a poor cable
// carries none of these. If the monitor prefers nothing, its first mode counts
// as preferred.
int poop_mode_next(const struct poop_mode *modes, int count, int previous);

#endif

#ifndef POOPWM_CORE_FRAME_H
#define POOPWM_CORE_FRAME_H

#include "poopwm/core/layout.h"

// The border around a window, and what is left for the window itself.
struct poop_frame {
	struct poop_rect sides[4]; // they don't overlap
	struct poop_rect inside;
};

// Divides the place of a window. The border gets thinner if there would be
// nothing left for the window.
struct poop_frame poop_frame_divide(struct poop_rect place, int border);

// The middle of a place, for something of this size. If that is larger, it only
// gets what is there.
struct poop_rect poop_frame_center(
	struct poop_rect place, int width, int height);

// How long a window with its border is, if it is that long without one. Apps
// can ask for any length, so there is an end to it, far beyond all monitors.
int poop_frame_length(int inside, int border);

#endif

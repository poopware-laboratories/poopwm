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

#endif

#ifndef POOPWM_CORE_PULL_H
#define POOPWM_CORE_PULL_H

#include "poopwm/core/layout.h"

// Sides of a window. They can be combined. Their values are those that Wayland
// and wlroots use.
#define POOP_SIDE_TOP 0x1U
#define POOP_SIDE_BOTTOM 0x2U
#define POOP_SIDE_LEFT 0x4U
#define POOP_SIDE_RIGHT 0x8U

// How small and how large an app lets its window be, with the border. 0 where
// it does not care.
struct poop_limits {
	int min_width;
	int min_height;
	int max_width;
	int max_height;
};

// The sides that the user means with a point in a window: those of the closest
// corner. In the middle third between two corners, it is only the side there,
// and in the middle of the window the closest side.
unsigned poop_pull_sides(struct poop_rect place, int x, int y);

// The side of a window that the user means with a point, to put another window
// there. 0 in the middle. A side reaches into the window by 30 % of its shorter
// length.
unsigned poop_drop_side(struct poop_rect place, int x, int y);

// Moves these sides by so many pixels, to the right and down. The others stay.
// The result is within limits, at least a twentieth of outer, and does not
// leave that. If this can't all be, outer matters most, and then the limits.
struct poop_rect poop_pull(struct poop_rect place, unsigned sides, int x, int y,
	const struct poop_limits *limits, const struct poop_rect *outer);

#endif

#include "poopwm/core/frame.h"

#include "poopwm/core/layout.h"

struct poop_frame poop_frame_divide(struct poop_rect place, int border) {
	(void)place;
	(void)border;
	return (struct poop_frame){.inside = {0, 0, 0, 0}};
}

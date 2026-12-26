#include "poopwm/core/pull.h"

#include "poopwm/core/layout.h"

unsigned poop_pull_sides(struct poop_rect place, int x, int y) {
	(void)place;
	(void)x;
	(void)y;
	return 0;
}

struct poop_rect poop_pull(struct poop_rect place, unsigned sides, int x, int y,
	const struct poop_limits *limits, const struct poop_rect *outer) {
	(void)sides;
	(void)x;
	(void)y;
	(void)limits;
	(void)outer;
	return place;
}

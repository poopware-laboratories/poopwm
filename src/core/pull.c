#include "poopwm/core/pull.h"

#include "poopwm/core/layout.h"

#include <stdbool.h>
#include <stddef.h>

// One direction of a window, or of what is around it.
struct span {
	int start;
	int length;
};

static int end_of(struct span span) { return span.start + span.length; }

unsigned poop_pull_sides(struct poop_rect place, int x, int y) {
	int left = x - place.x;
	int right = place.x + place.width - 1 - x;
	int top = y - place.y;
	int bottom = place.y + place.height - 1 - y;
	unsigned sides = 0;
	if (left < place.width / 3)
		sides |= POOP_SIDE_LEFT;
	else if (right < place.width / 3)
		sides |= POOP_SIDE_RIGHT;
	if (top < place.height / 3)
		sides |= POOP_SIDE_TOP;
	else if (bottom < place.height / 3)
		sides |= POOP_SIDE_BOTTOM;
	if (sides != 0)
		return sides;
	int beside = left < right ? left : right;
	int above = top < bottom ? top : bottom;
	if (beside < above)
		return left < right ? POOP_SIDE_LEFT : POOP_SIDE_RIGHT;
	return top < bottom ? POOP_SIDE_TOP : POOP_SIDE_BOTTOM;
}

unsigned poop_drop_side(struct poop_rect place, int x, int y) {
	const struct {
		unsigned side;
		int distance;
	} sides[] = {
		{POOP_SIDE_LEFT, x - place.x},
		{POOP_SIDE_RIGHT, place.x + place.width - 1 - x},
		{POOP_SIDE_TOP, y - place.y},
		{POOP_SIDE_BOTTOM, place.y + place.height - 1 - y},
	};
	int shorter = place.width < place.height ? place.width : place.height;
	int closest = shorter * 3 / 10;
	unsigned side = 0;
	for (size_t i = 0; i < sizeof(sides) / sizeof(sides[0]); i++) {
		if (sides[i].distance >= closest)
			continue;
		closest = sides[i].distance;
		side = sides[i].side;
	}
	return side;
}

// Moves the start or the end by so many pixels. least and most are what the app
// can do, or 0.
static struct span pull_span(struct span span, bool pulls_start, int pixels,
	int least, int most, struct span outer) {
	int length = span.length + (pulls_start ? -pixels : pixels);
	int space =
		pulls_start ? end_of(span) - outer.start : end_of(outer) - span.start;
	if (least < outer.length / 20)
		least = outer.length / 20;
	if (length < least)
		length = least;
	if (most > 0 && length > most)
		length = most;
	if (length > space)
		length = space;
	if (length < 1)
		length = 1;
	if (pulls_start)
		span.start = end_of(span) - length;
	span.length = length;
	return span;
}

struct poop_rect poop_pull(struct poop_rect place, unsigned sides, int x, int y,
	const struct poop_limits *limits, const struct poop_rect *outer) {
	if ((sides & (POOP_SIDE_LEFT | POOP_SIDE_RIGHT)) != 0) {
		struct span span = pull_span((struct span){place.x, place.width},
			(sides & POOP_SIDE_LEFT) != 0, x, limits->min_width,
			limits->max_width, (struct span){outer->x, outer->width});
		place.x = span.start;
		place.width = span.length;
	}
	if ((sides & (POOP_SIDE_TOP | POOP_SIDE_BOTTOM)) != 0) {
		struct span span = pull_span((struct span){place.y, place.height},
			(sides & POOP_SIDE_TOP) != 0, y, limits->min_height,
			limits->max_height, (struct span){outer->y, outer->height});
		place.y = span.start;
		place.height = span.length;
	}
	return place;
}

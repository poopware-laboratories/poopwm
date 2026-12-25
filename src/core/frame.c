#include "poopwm/core/frame.h"

#include "poopwm/core/layout.h"

struct poop_frame poop_frame_divide(struct poop_rect place, int border) {
	int shorter = place.width < place.height ? place.width : place.height;
	int most = shorter > 0 ? (shorter - 1) / 2 : 0;
	if (border > most)
		border = most;
	const struct poop_rect inside = {
		.x = place.x + border,
		.y = place.y + border,
		.width = place.width - 2 * border,
		.height = place.height - 2 * border,
	};
	struct poop_frame frame = {.inside = inside};
	// The upper and the lower one have the corners.
	frame.sides[0] = (struct poop_rect){place.x, place.y, place.width, border};
	frame.sides[1] = (struct poop_rect){
		place.x, inside.y + inside.height, place.width, border};
	frame.sides[2] =
		(struct poop_rect){place.x, inside.y, border, inside.height};
	frame.sides[3] = (struct poop_rect){
		inside.x + inside.width, inside.y, border, inside.height};
	return frame;
}

struct poop_rect poop_frame_center(
	struct poop_rect place, int width, int height) {
	struct poop_rect middle = place;
	if (width < place.width) {
		middle.x += (place.width - width) / 2;
		middle.width = width;
	}
	if (height < place.height) {
		middle.y += (place.height - height) / 2;
		middle.height = height;
	}
	return middle;
}

int poop_frame_length(int inside, int border) {
	static const int end = 1000000;
	if (inside < 1)
		inside = 1;
	return (inside < end ? inside : end) + 2 * border;
}

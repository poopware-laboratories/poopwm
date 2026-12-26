#include "poopwm/core/mode.h"

#include <stdint.h>

static int find_preferred(const struct poop_mode *modes, int count) {
	for (int i = 0; i < count; i++)
		if (modes[i].is_preferred)
			return i;
	return 0;
}

// Whether to try the mode at index one before the mode at index other.
static bool comes_first(const struct poop_mode *modes,
	const struct poop_mode *preferred, int one, int other) {
	const struct poop_mode *a = &modes[one];
	const struct poop_mode *b = &modes[other];
	bool a_fits =
		a->width == preferred->width && a->height == preferred->height;
	bool b_fits =
		b->width == preferred->width && b->height == preferred->height;
	if (a_fits != b_fits)
		return a_fits;
	int64_t a_area = (int64_t)a->width * a->height;
	int64_t b_area = (int64_t)b->width * b->height;
	if (a_area != b_area)
		return a_area > b_area;
	if (a->refresh != b->refresh)
		return a->refresh > b->refresh;
	if (a->is_preferred != b->is_preferred)
		return a->is_preferred;
	return one < other;
}

int poop_mode_next(const struct poop_mode *modes, int count, int previous) {
	if (count == 0)
		return -1;
	const struct poop_mode *preferred = &modes[find_preferred(modes, count)];
	int best = -1;
	for (int i = 0; i < count; i++) {
		if (previous >= 0 && !comes_first(modes, preferred, previous, i))
			continue;
		if (best < 0 || comes_first(modes, preferred, i, best))
			best = i;
	}
	return best;
}

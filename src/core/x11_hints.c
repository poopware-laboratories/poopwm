#include "poopwm/core/x11_hints.h"

#include "poopwm/core/pull.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// The first number of WM_NORMAL_HINTS says which of the others count.
#define HAS_MIN (1U << 4U)
#define HAS_MAX (1U << 5U)
#define HAS_BASE (1U << 8U)
// The same for WM_HINTS.
#define HAS_INPUT (1U << 0U)

enum {
	MOST = 32767, // X11 knows nothing larger
	// Where the pairs of numbers in WM_NORMAL_HINTS begin.
	MIN = 5,
	MAX = 7,
	BASE = 15,
	INPUT = 1, // in WM_HINTS
};

// 0 if it is not there, or makes no sense.
static int read_length(const uint32_t *values, size_t count, size_t index) {
	return index < count && values[index] <= MOST ? (int)values[index] : 0;
}

struct poop_limits poop_x11_limits(const uint32_t *values, size_t count) {
	struct poop_limits limits = {0, 0, 0, 0};
	uint32_t flags = count > 0 ? values[0] : 0;
	size_t min = (flags & HAS_MIN) != 0 ? MIN : BASE;
	// Both numbers of a pair, or none.
	if ((flags & (HAS_MIN | HAS_BASE)) != 0 && min + 1 < count) {
		limits.min_width = read_length(values, count, min);
		limits.min_height = read_length(values, count, min + 1);
	}
	if ((flags & HAS_MAX) != 0 && MAX + 1 < count) {
		limits.max_width = read_length(values, count, MAX);
		limits.max_height = read_length(values, count, MAX + 1);
	}
	if (limits.max_width < limits.min_width)
		limits.max_width = 0;
	if (limits.max_height < limits.min_height)
		limits.max_height = 0;
	return limits;
}

enum poop_x11_focus poop_x11_focus(
	const uint32_t *hints, size_t count, bool takes_focus) {
	bool wants_it =
		count <= INPUT || (hints[0] & HAS_INPUT) == 0 || hints[INPUT] != 0;
	if (wants_it)
		return takes_focus ? POOP_X11_FOCUS_TOLD : POOP_X11_FOCUS_GIVEN;
	return takes_focus ? POOP_X11_FOCUS_TAKEN : POOP_X11_FOCUS_NEVER;
}

bool poop_x11_floats(const char *const *types, size_t count) {
	static const struct {
		const char *name;
		bool floats;
	} known[] = {
		{"_NET_WM_WINDOW_TYPE_NORMAL", false},
		{"_NET_WM_WINDOW_TYPE_DIALOG", true},
		{"_NET_WM_WINDOW_TYPE_SPLASH", true},
		{"_NET_WM_WINDOW_TYPE_TOOLBAR", true},
		{"_NET_WM_WINDOW_TYPE_UTILITY", true},
	};
	for (size_t i = 0; i < count; i++)
		for (size_t j = 0; j < sizeof(known) / sizeof(known[0]); j++)
			if (strcmp(types[i], known[j].name) == 0)
				return known[j].floats;
	return false;
}

bool poop_x11_sides(uint32_t direction, unsigned *sides) {
	static const unsigned known[] = {
		POOP_SIDE_TOP | POOP_SIDE_LEFT,
		POOP_SIDE_TOP,
		POOP_SIDE_TOP | POOP_SIDE_RIGHT,
		POOP_SIDE_RIGHT,
		POOP_SIDE_BOTTOM | POOP_SIDE_RIGHT,
		POOP_SIDE_BOTTOM,
		POOP_SIDE_BOTTOM | POOP_SIDE_LEFT,
		POOP_SIDE_LEFT,
		0, // all of the window
	};
	if (direction >= sizeof(known) / sizeof(known[0]))
		return false;
	*sides = known[direction];
	return true;
}

bool poop_x11_state_after(uint32_t action, bool is_on) {
	enum { REMOVE, ADD, TOGGLE };
	if (action == TOGGLE)
		return !is_on;
	return action == ADD || (action != REMOVE && is_on);
}

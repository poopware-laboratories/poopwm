#include "poopwm/core/x11_hints.h"

#include "poopwm/core/pull.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct poop_limits poop_x11_limits(const uint32_t *values, size_t count) {
	(void)values;
	(void)count;
	return (struct poop_limits){0, 0, 0, 0};
}

enum poop_x11_focus poop_x11_focus(
	const uint32_t *hints, size_t count, bool takes_focus) {
	(void)hints;
	(void)count;
	(void)takes_focus;
	return POOP_X11_FOCUS_NEVER;
}

bool poop_x11_floats(const char *const *types, size_t count) {
	(void)types;
	(void)count;
	return false;
}

bool poop_x11_sides(uint32_t direction, unsigned *sides) {
	(void)direction;
	(void)sides;
	return false;
}

bool poop_x11_state_after(uint32_t action, bool is_on) {
	(void)action;
	(void)is_on;
	return false;
}

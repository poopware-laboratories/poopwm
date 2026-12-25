#include "poopwm/core/layout.h"

#include <stdbool.h>
#include <stddef.h>

struct poop_layout {
	int unused;
};

struct poop_layout *poop_layout_create(void) { return NULL; }

void poop_layout_destroy(struct poop_layout *layout) { (void)layout; }

bool poop_layout_add(struct poop_layout *layout, poop_window window) {
	(void)layout;
	(void)window;
	return false;
}

bool poop_layout_remove(struct poop_layout *layout, poop_window window) {
	(void)layout;
	(void)window;
	return false;
}

poop_window poop_layout_focused(const struct poop_layout *layout) {
	(void)layout;
	return 0;
}

size_t poop_layout_count(const struct poop_layout *layout) {
	(void)layout;
	return 0;
}

bool poop_layout_focus(struct poop_layout *layout, poop_window window) {
	(void)layout;
	(void)window;
	return false;
}

bool poop_layout_focus_next(struct poop_layout *layout, bool previous) {
	(void)layout;
	(void)previous;
	return false;
}

bool poop_layout_focus_direction(
	struct poop_layout *layout, enum poop_direction direction) {
	(void)layout;
	(void)direction;
	return false;
}

bool poop_layout_split(struct poop_layout *layout, enum poop_split split) {
	(void)layout;
	(void)split;
	return false;
}

bool poop_layout_resize(
	struct poop_layout *layout, enum poop_direction direction, int pixels) {
	(void)layout;
	(void)direction;
	(void)pixels;
	return false;
}

size_t poop_layout_arrange(struct poop_layout *layout, struct poop_rect root,
	struct poop_window_rect *out, size_t capacity) {
	(void)layout;
	(void)root;
	(void)out;
	(void)capacity;
	return 0;
}

#include "poopwm/core/desk.h"

#include "poopwm/core/layout.h"

#include <stdbool.h>
#include <stddef.h>

struct poop_desk *poop_desk_create(void) { return NULL; }

void poop_desk_destroy(struct poop_desk *desk) { (void)desk; }

bool poop_desk_set_monitor(
	struct poop_desk *desk, poop_monitor monitor, struct poop_rect place) {
	(void)desk;
	(void)monitor;
	(void)place;
	return false;
}

void poop_desk_remove_monitor(struct poop_desk *desk, poop_monitor monitor) {
	(void)desk;
	(void)monitor;
}

bool poop_desk_open(struct poop_desk *desk, poop_window window) {
	(void)desk;
	(void)window;
	return false;
}

struct poop_rect poop_desk_next_place(const struct poop_desk *desk) {
	(void)desk;
	return (struct poop_rect){0, 0, 0, 0};
}

bool poop_desk_close(struct poop_desk *desk, poop_window window) {
	(void)desk;
	(void)window;
	return false;
}

bool poop_desk_find(
	const struct poop_desk *desk, poop_window window, struct poop_rect *place) {
	(void)desk;
	(void)window;
	(void)place;
	return false;
}

poop_window poop_desk_focused(const struct poop_desk *desk) {
	(void)desk;
	return 0;
}

bool poop_desk_focus(struct poop_desk *desk, poop_window window) {
	(void)desk;
	(void)window;
	return false;
}

bool poop_desk_focus_monitor(struct poop_desk *desk, poop_monitor monitor) {
	(void)desk;
	(void)monitor;
	return false;
}

bool poop_desk_focus_direction(
	struct poop_desk *desk, enum poop_direction direction) {
	(void)desk;
	(void)direction;
	return false;
}

bool poop_desk_move(struct poop_desk *desk, enum poop_direction direction) {
	(void)desk;
	(void)direction;
	return false;
}

bool poop_desk_push(
	struct poop_desk *desk, enum poop_direction direction, int pixels) {
	(void)desk;
	(void)direction;
	(void)pixels;
	return false;
}

bool poop_desk_split(struct poop_desk *desk, enum poop_split split) {
	(void)desk;
	(void)split;
	return false;
}

#include "poopwm/core/desk.h"

#include "poopwm/core/layout.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

// The windows of one monitor.
struct space {
	struct space *next;
	poop_monitor monitor; // 0 while its windows wait for one
	struct poop_rect place;
	struct poop_layout *layout;
};

struct poop_desk {
	struct space *first; // never NULL
	struct space *current; // has the focus, never NULL
};

static struct space *add_space(struct poop_desk *desk) {
	struct space *space = calloc(1, sizeof(*space));
	if (space == NULL)
		return NULL;
	space->layout = poop_layout_create();
	if (space->layout == NULL) {
		free(space);
		return NULL;
	}
	space->next = desk->first;
	desk->first = space;
	return space;
}

static void remove_space(struct poop_desk *desk, struct space *space) {
	struct space **link = &desk->first;
	while (*link != NULL && *link != space)
		link = &(*link)->next;
	*link = space->next;
	poop_layout_destroy(space->layout);
	free(space);
}

// With 0, one whose windows wait.
static struct space *find_space(
	const struct poop_desk *desk, poop_monitor monitor) {
	struct space *space = desk->first;
	while (space != NULL && space->monitor != monitor)
		space = space->next;
	return space;
}

static struct space *space_of(
	const struct poop_desk *desk, poop_window window) {
	struct poop_rect place = {0, 0, 0, 0};
	struct space *space = desk->first;
	while (space != NULL && !poop_layout_find(space->layout, window, &place))
		space = space->next;
	return space;
}

struct poop_desk *poop_desk_create(void) {
	struct poop_desk *desk = calloc(1, sizeof(*desk));
	if (desk == NULL)
		return NULL;
	desk->current = add_space(desk);
	if (desk->current == NULL) {
		free(desk);
		return NULL;
	}
	return desk;
}

void poop_desk_destroy(struct poop_desk *desk) {
	if (desk == NULL)
		return;
	while (desk->first != NULL)
		remove_space(desk, desk->first);
	free(desk);
}

// Gives all windows of space to heir, and the focus if it is there. Without
// memory, the windows stay and wait.
static void hand_over(
	struct poop_desk *desk, struct space *space, struct space *heir) {
	poop_window focused = poop_layout_focused(space->layout);
	bool has_focus = space == desk->current;
	if (has_focus)
		desk->current = heir;
	if (!poop_layout_merge(heir->layout, space->layout))
		return;
	if (has_focus)
		(void)poop_layout_focus(heir->layout, focused);
	remove_space(desk, space);
}

bool poop_desk_set_monitor(
	struct poop_desk *desk, poop_monitor monitor, struct poop_rect place) {
	if (monitor == 0)
		return false;
	struct space *space = find_space(desk, monitor);
	if (space == NULL)
		space = find_space(desk, 0);
	if (space == NULL)
		space = add_space(desk);
	if (space == NULL)
		return false;
	space->monitor = monitor;
	space->place = place;
	(void)poop_layout_arrange(space->layout, place, NULL, 0);
	// Others wait only if memory was short before.
	struct space *next = NULL;
	for (struct space *other = desk->first; other != NULL; other = next) {
		next = other->next;
		if (other->monitor == 0)
			hand_over(desk, other, space);
	}
	return true;
}

static int64_t distance_between(
	const struct poop_rect *one, const struct poop_rect *other) {
	// Between the centers, times two and squared.
	int64_t x = ((int64_t)one->x - other->x) * 2 + one->width - other->width;
	int64_t y = ((int64_t)one->y - other->y) * 2 + one->height - other->height;
	return x * x + y * y;
}

// The closest one to space that has a monitor, or NULL.
static struct space *find_closest(
	const struct poop_desk *desk, const struct space *space) {
	struct space *best = NULL;
	for (struct space *other = desk->first; other != NULL; other = other->next)
		if (other != space && other->monitor != 0 &&
			(best == NULL ||
				distance_between(&space->place, &other->place) <
					distance_between(&space->place, &best->place)))
			best = other;
	return best;
}

void poop_desk_remove_monitor(struct poop_desk *desk, poop_monitor monitor) {
	struct space *space = monitor != 0 ? find_space(desk, monitor) : NULL;
	if (space == NULL)
		return;
	space->monitor = 0;
	struct space *heir = find_closest(desk, space);
	if (heir != NULL)
		hand_over(desk, space, heir);
}

bool poop_desk_open(struct poop_desk *desk, poop_window window) {
	return space_of(desk, window) == NULL &&
		poop_layout_open(desk->current->layout, window);
}

struct poop_rect poop_desk_next_place(const struct poop_desk *desk) {
	if (desk->current->monitor == 0)
		return (struct poop_rect){0, 0, 0, 0};
	return poop_layout_next_place(desk->current->layout);
}

bool poop_desk_open_floating(struct poop_desk *desk, poop_window window,
	poop_window owner, int width, int height) {
	(void)owner;
	(void)width;
	(void)height;
	return poop_desk_open(desk, window);
}

bool poop_desk_close(struct poop_desk *desk, poop_window window) {
	const struct space *space = space_of(desk, window);
	return space != NULL && poop_layout_remove(space->layout, window);
}

bool poop_desk_find(
	const struct poop_desk *desk, poop_window window, struct poop_rect *place) {
	const struct space *space = space_of(desk, window);
	return space != NULL && space->monitor != 0 &&
		poop_layout_find(space->layout, window, place);
}

poop_window poop_desk_focused(const struct poop_desk *desk) {
	return poop_layout_focused(desk->current->layout);
}

bool poop_desk_focus(struct poop_desk *desk, poop_window window) {
	struct space *space = space_of(desk, window);
	if (space == NULL || space->monitor == 0)
		return false;
	desk->current = space;
	return poop_layout_focus(space->layout, window);
}

bool poop_desk_focus_monitor(struct poop_desk *desk, poop_monitor monitor) {
	struct space *space = monitor != 0 ? find_space(desk, monitor) : NULL;
	if (space == NULL)
		return false;
	desk->current = space;
	return true;
}

// How far it is from one monitor to another in that direction. Negative if
// that is not where the other one is.
static int gap_between(const struct poop_rect *from, const struct poop_rect *to,
	enum poop_direction direction) {
	bool same_rows =
		from->y < to->y + to->height && to->y < from->y + from->height;
	bool same_columns =
		from->x < to->x + to->width && to->x < from->x + from->width;
	switch (direction) {
	case POOP_DIRECTION_LEFT:
		return same_rows ? from->x - to->x - to->width : -1;
	case POOP_DIRECTION_RIGHT:
		return same_rows ? to->x - from->x - from->width : -1;
	case POOP_DIRECTION_UP:
		return same_columns ? from->y - to->y - to->height : -1;
	case POOP_DIRECTION_DOWN:
		return same_columns ? to->y - from->y - from->height : -1;
	}
	return -1;
}

// The next one with a monitor in that direction, or NULL.
static struct space *find_beside(
	const struct poop_desk *desk, enum poop_direction direction) {
	const struct space *current = desk->current;
	if (current->monitor == 0)
		return NULL;
	struct space *best = NULL;
	int best_gap = 0;
	for (struct space *space = desk->first; space != NULL;
		space = space->next) {
		if (space == current || space->monitor == 0)
			continue;
		int gap = gap_between(&current->place, &space->place, direction);
		if (gap >= 0 && (best == NULL || gap < best_gap)) {
			best = space;
			best_gap = gap;
		}
	}
	return best;
}

static enum poop_direction opposite_of(enum poop_direction direction) {
	static const enum poop_direction opposite[] = {
		[POOP_DIRECTION_LEFT] = POOP_DIRECTION_RIGHT,
		[POOP_DIRECTION_RIGHT] = POOP_DIRECTION_LEFT,
		[POOP_DIRECTION_UP] = POOP_DIRECTION_DOWN,
		[POOP_DIRECTION_DOWN] = POOP_DIRECTION_UP,
	};
	return opposite[direction];
}

bool poop_desk_focus_direction(
	struct poop_desk *desk, enum poop_direction direction) {
	if (poop_layout_focus_direction(desk->current->layout, direction))
		return true;
	struct space *space = find_beside(desk, direction);
	if (space == NULL)
		return false;
	(void)poop_layout_focus_side(space->layout, opposite_of(direction));
	desk->current = space;
	return true;
}

bool poop_desk_move(
	struct poop_desk *desk, enum poop_direction direction, int pixels) {
	(void)pixels;
	struct poop_layout *from = desk->current->layout;
	if (poop_layout_move(from, direction))
		return true;
	poop_window window = poop_layout_focused(from);
	struct space *space = find_beside(desk, direction);
	if (window == 0 || space == NULL ||
		!poop_layout_enter(space->layout, window, opposite_of(direction)))
		return false;
	(void)poop_layout_remove(from, window);
	desk->current = space;
	return true;
}

bool poop_desk_push(
	struct poop_desk *desk, enum poop_direction direction, int pixels) {
	return poop_layout_push(desk->current->layout, direction, pixels);
}

bool poop_desk_split(struct poop_desk *desk, enum poop_split split) {
	return poop_layout_split(desk->current->layout, split);
}

bool poop_desk_floats(const struct poop_desk *desk, poop_window window) {
	(void)desk;
	(void)window;
	return false;
}

poop_window poop_desk_next_floating(
	const struct poop_desk *desk, poop_window window) {
	(void)desk;
	(void)window;
	return 0;
}

bool poop_desk_toggle_floating(struct poop_desk *desk) {
	(void)desk;
	return false;
}

bool poop_desk_resize(
	struct poop_desk *desk, poop_window window, int width, int height) {
	(void)desk;
	(void)window;
	(void)width;
	(void)height;
	return false;
}

bool poop_desk_switch_focus(struct poop_desk *desk) {
	(void)desk;
	return false;
}

#include "poopwm/core/desk.h"

#include "poopwm/core/layout.h"
#include "poopwm/core/pull.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

// Where a window comes from that covers another monitor.
struct home {
	poop_monitor monitor; // 0 for all other windows
	int number; // of the workspace
	struct poop_layout *before; // with the window, or NULL if it floats
};

// A window that is not in the layout.
struct floating {
	struct floating *next; // the one above it
	poop_window window;
	poop_window owner; // stays below it, or 0
	struct poop_rect wish; // may not fit on the monitor
	uint64_t focus_time;
	struct home home; // only while it is fullscreen
};

// The windows of one workspace.
struct space {
	struct space *next;
	poop_monitor monitor; // 0 while its windows wait for one
	int number; // among those of the monitor
	bool is_shown; // on the monitor, which shows exactly one
	struct poop_rect place; // of the monitor
	struct poop_layout *layout;
	uint64_t focus_time; // of the layout
	struct floating *lowest; // or NULL
	poop_window fullscreen; // covers all of it, or 0
};

// What the mouse holds.
struct hold {
	poop_window window; // one that is not fullscreen, or 0
	unsigned sides; // the only ones that follow, or 0 for all of it
	struct poop_limits limits; // for these sides, if it floats
	struct poop_rect start; // where the window was at first
	int x; // where the mouse was then
	int y;
	poop_monitor monitor; // where the mouse is now
	int now_x;
	int now_y;
};

// The sides of a window, in the order of enum poop_direction.
static const unsigned side_of[] = {
	[POOP_DIRECTION_LEFT] = POOP_SIDE_LEFT,
	[POOP_DIRECTION_RIGHT] = POOP_SIDE_RIGHT,
	[POOP_DIRECTION_UP] = POOP_SIDE_TOP,
	[POOP_DIRECTION_DOWN] = POOP_SIDE_BOTTOM,
};

struct poop_desk {
	struct space *first; // never NULL
	struct space *current; // has the focus, never NULL nor hidden
	uint64_t time; // counts how often the focus has moved
	struct hold hold;
};

static enum poop_direction opposite_of(enum poop_direction direction) {
	static const enum poop_direction opposite[] = {
		[POOP_DIRECTION_LEFT] = POOP_DIRECTION_RIGHT,
		[POOP_DIRECTION_RIGHT] = POOP_DIRECTION_LEFT,
		[POOP_DIRECTION_UP] = POOP_DIRECTION_DOWN,
		[POOP_DIRECTION_DOWN] = POOP_DIRECTION_UP,
	};
	return opposite[direction];
}

static void shift(
	struct poop_rect *place, enum poop_direction direction, int pixels) {
	switch (direction) {
	case POOP_DIRECTION_LEFT:
		place->x -= pixels;
		break;
	case POOP_DIRECTION_RIGHT:
		place->x += pixels;
		break;
	case POOP_DIRECTION_UP:
		place->y -= pixels;
		break;
	case POOP_DIRECTION_DOWN:
		place->y += pixels;
		break;
	}
}

static struct space *add_space(struct poop_desk *desk, int number) {
	struct space *space = calloc(1, sizeof(*space));
	if (space == NULL)
		return NULL;
	space->layout = poop_layout_create();
	if (space->layout == NULL) {
		free(space);
		return NULL;
	}
	space->number = number;
	space->next = desk->first;
	desk->first = space;
	return space;
}

static void free_floating(struct floating *floating) {
	poop_layout_destroy(floating->home.before);
	free(floating);
}

static void remove_space(struct poop_desk *desk, struct space *space) {
	struct space **link = &desk->first;
	while (*link != NULL && *link != space)
		link = &(*link)->next;
	*link = space->next;
	struct floating *next = NULL;
	for (struct floating *each = space->lowest; each != NULL; each = next) {
		next = each->next;
		free_floating(each);
	}
	poop_layout_destroy(space->layout);
	free(space);
}

// The one that this monitor shows, or NULL.
static struct space *find_shown(
	const struct poop_desk *desk, poop_monitor monitor) {
	struct space *space = desk->first;
	while (space != NULL && (space->monitor != monitor || !space->is_shown))
		space = space->next;
	return space;
}

// NULL if this monitor has not needed it so far.
static struct space *find_workspace(
	const struct poop_desk *desk, poop_monitor monitor, int number) {
	struct space *space = desk->first;
	while (
		space != NULL && (space->monitor != monitor || space->number != number))
		space = space->next;
	return space;
}

// One whose windows wait, preferably the one with the focus. NULL if there is
// none.
static struct space *find_waiting(const struct poop_desk *desk) {
	if (desk->current->monitor == 0)
		return desk->current;
	struct space *space = desk->first;
	while (space != NULL && space->monitor != 0)
		space = space->next;
	return space;
}

static struct floating *find_floating(
	const struct space *space, poop_window window) {
	struct floating *each = space->lowest;
	while (each != NULL && each->window != window)
		each = each->next;
	return each;
}

static struct space *space_of(
	const struct poop_desk *desk, poop_window window) {
	struct poop_rect place = {0, 0, 0, 0};
	struct space *space = desk->first;
	while (space != NULL && find_floating(space, window) == NULL &&
		!poop_layout_find(space->layout, window, &place))
		space = space->next;
	return space;
}

// Takes it out of the list, but does not free it.
static void detach(struct space *space, const struct floating *floating) {
	struct floating **link = &space->lowest;
	while (*link != floating)
		link = &(*link)->next;
	*link = floating->next;
}

// Puts it above the others.
static void attach(struct space *space, struct floating *floating) {
	struct floating **link = &space->lowest;
	while (*link != NULL)
		link = &(*link)->next;
	*link = floating;
	floating->next = NULL;
}

// Takes this window out of the list, if it floats, and all that belong to it.
// The result has them in the right order.
static struct space take_family(struct space *space, poop_window window) {
	struct space family = {.lowest = NULL};
	struct floating *head = find_floating(space, window);
	if (head != NULL) {
		detach(space, head);
		attach(&family, head);
	}
	struct floating *next = NULL;
	for (struct floating *each = space->lowest; each != NULL; each = next) {
		next = each->next;
		if (each->owner != window &&
			find_floating(&family, each->owner) == NULL)
			continue;
		detach(space, each);
		attach(&family, each);
	}
	return family;
}

// Puts all of them above the others.
static void attach_all(struct space *space, const struct space *family) {
	struct floating **link = &space->lowest;
	while (*link != NULL)
		link = &(*link)->next;
	*link = family->lowest;
}

// Puts it above the others, and what belongs to it above that. Call this for
// each one that arrives, so that nobody is ever below the owner.
static void bring_to_front(
	struct space *space, const struct floating *floating) {
	const struct space family = take_family(space, floating->window);
	attach_all(space, &family);
}

// Whether it is this owner, or one of its dialogs, or of theirs.
static bool belongs_to(
	const struct space *space, poop_window window, poop_window owner) {
	while (window != owner) {
		const struct floating *floating = find_floating(space, window);
		if (floating == NULL)
			return false;
		window = floating->owner;
	}
	return true;
}

// Whether nothing covers the window. A fullscreen one covers all but its own
// dialogs, and theirs.
static bool is_uncovered(const struct space *space, poop_window window) {
	return space->fullscreen == 0 ||
		belongs_to(space, window, space->fullscreen);
}

// The floating window that had the focus last, or NULL. It is not a covered
// one, nor this one.
static struct floating *last_floating(
	const struct space *space, poop_window except) {
	struct floating *last = NULL;
	for (struct floating *each = space->lowest; each != NULL; each = each->next)
		if (each->window != except && is_uncovered(space, each->window) &&
			(last == NULL || each->focus_time > last->focus_time))
			last = each;
	return last;
}

// Whether the user sees a window of the layout.
static bool shows_layout(const struct space *space) {
	if (space->fullscreen != 0)
		return find_floating(space, space->fullscreen) == NULL;
	return poop_layout_count(space->layout) > 0;
}

// The floating window with the focus. NULL if the layout has it.
static struct floating *focused_floating(const struct space *space) {
	struct floating *last = last_floating(space, 0);
	if (last != NULL && shows_layout(space) &&
		space->focus_time > last->focus_time)
		return NULL;
	return last;
}

// It is never a covered window. If one of the layout is fullscreen, that is
// also the one with the focus there.
static poop_window focused_in(const struct space *space) {
	const struct floating *floating = focused_floating(space);
	return floating != NULL ? floating->window
							: poop_layout_focused(space->layout);
}

static void focus_layout(struct poop_desk *desk, struct space *space) {
	desk->current = space;
	space->focus_time = ++desk->time;
}

static void focus_floating(
	struct poop_desk *desk, struct space *space, struct floating *floating) {
	desk->current = space;
	floating->focus_time = ++desk->time;
	bring_to_front(space, floating);
}

// The mouse holds this window no longer.
static void release(struct poop_desk *desk, poop_window window) {
	if (desk->hold.window == window)
		desk->hold.window = 0;
}

// The window goes to another monitor. Its sides can't follow the mouse there.
static void leave_monitor(struct poop_desk *desk, poop_window window) {
	if (desk->hold.sides != 0)
		release(desk, window);
}

// Gives what floats to another monitor.
static void transfer(struct poop_desk *desk, struct floating *floating,
	struct space *from, struct space *to) {
	if (from == to)
		return;
	detach(from, floating);
	attach(to, floating);
	leave_monitor(desk, floating->window);
}

// Moves one of two lengths so that it is within the other, and shortens it if
// it can't be.
static void fit_length(int *start, int *length, int outer_start, int outer) {
	if (*length > outer)
		*length = outer;
	if (*start > outer_start + outer - *length)
		*start = outer_start + outer - *length;
	if (*start < outer_start)
		*start = outer_start;
}

static struct poop_rect fit(
	struct poop_rect wish, const struct poop_rect *place) {
	fit_length(&wish.x, &wish.width, place->x, place->width);
	fit_length(&wish.y, &wish.height, place->y, place->height);
	return wish;
}

static struct poop_rect center(
	const struct poop_rect *around, int width, int height) {
	return (struct poop_rect){
		.x = around->x + (around->width - width) / 2,
		.y = around->y + (around->height - height) / 2,
		.width = width,
		.height = height,
	};
}

// Where the middle of something goes when what is around it changes. It was at
// start, with this length.
static int follow(
	int start, int length, int from_start, int from, int to_start, int to) {
	// Twice the distance, so that there are no halves.
	int64_t middle = ((int64_t)start - from_start) * 2 + length;
	middle = from > 0 ? middle * to / from : to;
	return to_start + (int)((middle - length) / 2);
}

// Puts what floats at the same spot of another place.
static void move_along(struct floating *floating, const struct poop_rect *from,
	const struct poop_rect *to) {
	struct poop_rect *wish = &floating->wish;
	wish->x =
		follow(wish->x, wish->width, from->x, from->width, to->x, to->width);
	wish->y =
		follow(wish->y, wish->height, from->y, from->height, to->y, to->height);
}

struct poop_desk *poop_desk_create(void) {
	struct poop_desk *desk = calloc(1, sizeof(*desk));
	if (desk == NULL)
		return NULL;
	desk->current = add_space(desk, 1);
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

// Gives the focus to a window in this space.
static void focus_in(
	struct poop_desk *desk, struct space *space, poop_window window) {
	struct floating *floating = find_floating(space, window);
	if (floating != NULL)
		focus_floating(desk, space, floating);
	else if (poop_layout_focus(space->layout, window))
		focus_layout(desk, space);
}

// The same, but the focus stays on its monitor.
static void focus_only_in(
	struct poop_desk *desk, struct space *space, poop_window window) {
	struct space *current = desk->current;
	focus_in(desk, space, window);
	desk->current = current;
}

// Gives the layout the focus that focused_in() expects, after others came.
static void focus_fullscreen_tile(struct space *space) {
	if (space->fullscreen != 0)
		(void)poop_layout_focus(space->layout, space->fullscreen);
}

// The window that covers this space and comes from another monitor, or NULL.
static struct floating *find_guest(const struct space *space) {
	struct floating *guest = find_floating(space, space->fullscreen);
	return guest != NULL && guest->home.monitor != 0 ? guest : NULL;
}

// Whether both have the same windows in the same places inside root. False
// without memory.
static bool are_alike(const struct poop_layout *one, struct poop_layout *other,
	struct poop_rect root) {
	size_t count = poop_layout_count(one);
	if (count != poop_layout_count(other))
		return false;
	if (count == 0)
		return true;
	struct poop_window_rect *each = calloc(count, sizeof(*each));
	if (each == NULL)
		return false;
	(void)poop_layout_arrange(other, root, each, count);
	bool is_alike = true;
	for (size_t i = 0; i < count && is_alike; i++) {
		const struct poop_rect *rect = &each[i].rect;
		struct poop_rect place = {0, 0, 0, 0};
		is_alike = poop_layout_find(one, each[i].window, &place) &&
			place.x == rect->x && place.y == rect->y &&
			place.width == rect->width && place.height == rect->height;
	}
	free(each);
	return is_alike;
}

// Puts a window beside one that was next to it before. False if none of them
// is there any more, or without memory.
static bool rejoin(struct poop_layout *layout, const struct poop_layout *before,
	poop_window window) {
	struct poop_rect place = {0, 0, 0, 0};
	(void)poop_layout_find(before, window, &place);
	for (size_t i = 0; i < sizeof(side_of) / sizeof(side_of[0]); i++) {
		enum poop_direction side = (enum poop_direction)i;
		if (!poop_layout_has_border(before, window, side))
			continue;
		bool is_beside =
			side == POOP_DIRECTION_LEFT || side == POOP_DIRECTION_RIGHT;
		struct poop_rect beyond = place;
		shift(&beyond, side, (is_beside ? place.width : place.height) / 2 + 1);
		poop_window neighbor = poop_layout_at(
			before, beyond.x + beyond.width / 2, beyond.y + beyond.height / 2);
		if (poop_layout_put_beside(layout, window, neighbor, opposite_of(side)))
			return true;
	}
	return false;
}

// Puts a tile back exactly where it was, if the others are still as it has
// left them. Otherwise as close as possible. The layout keeps its focus. False
// without memory.
static bool put_back(
	struct space *space, struct home *home, poop_window window) {
	poop_window focused = poop_layout_focused(space->layout);
	(void)poop_layout_arrange(home->before, space->place, NULL, 0);
	struct poop_layout *others = poop_layout_copy(home->before);
	if (others != NULL)
		(void)poop_layout_remove(others, window);
	bool is_same =
		others != NULL && are_alike(space->layout, others, space->place);
	poop_layout_destroy(others);
	if (is_same) {
		poop_layout_destroy(space->layout);
		space->layout = home->before;
		home->before = NULL;
	} else if (!rejoin(space->layout, home->before, window) &&
		!poop_layout_open(space->layout, window)) {
		return false;
	}
	(void)poop_layout_focus(space->layout, focused);
	return true;
}

// Makes this space the home of a guest. A tile becomes one here. Without
// memory, it floats.
static void adopt(struct space *space, struct floating *guest) {
	bool is_tile = guest->home.before != NULL &&
		poop_layout_open(space->layout, guest->window);
	poop_layout_destroy(guest->home.before);
	guest->home = (struct home){0, 0, NULL};
	if (!is_tile)
		return;
	detach(space, guest);
	free_floating(guest);
}

// Lets a guest that covers nothing any more go back, together with its dialogs.
// If its workspace is gone, or without memory, it stays. The focus does not
// move.
static void send_home(
	struct poop_desk *desk, struct space *from, struct floating *guest) {
	struct home *home = &guest->home;
	bool is_tile = home->before != NULL;
	struct space *old = find_workspace(desk, home->monitor, home->number);
	// A dialog belongs to its window, wherever that is by now.
	struct space *to = space_of(desk, guest->owner);
	if (to == NULL)
		to = old;
	else if (old != NULL)
		move_along(guest, &old->place, &to->place);
	if (to == NULL || (is_tile && !put_back(to, home, guest->window))) {
		adopt(from, guest);
		return;
	}
	struct space family = take_family(from, guest->window);
	for (struct floating *each = family.lowest; each != NULL; each = each->next)
		if (each != guest)
			move_along(each, &from->place, &to->place);
	home->monitor = 0;
	if (is_tile) {
		detach(&family, guest);
		free_floating(guest);
	}
	attach_all(to, &family);
}

// Shows the other windows again. The one with the focus keeps it, unless it
// goes to another monitor.
static void end_fullscreen(struct poop_desk *desk, struct space *space) {
	poop_window focused = focused_in(space);
	struct floating *guest = find_guest(space);
	space->fullscreen = 0;
	if (guest != NULL)
		send_home(desk, space, guest);
	focus_only_in(desk, space, focused);
}

// Another window is about to cover this space.
static void make_way(struct poop_desk *desk, struct space *space) {
	if (find_guest(space) != NULL)
		end_fullscreen(desk, space);
}

// Makes sure that the user sees this window.
static void uncover(
	struct poop_desk *desk, struct space *space, poop_window window) {
	if (!is_uncovered(space, window))
		end_fullscreen(desk, space);
}

// Gives all windows of space to heir, and the focus if it is there. Without
// memory, that is false, and the windows stay and wait. Only what is fullscreen
// on heir stays so.
static bool hand_over(
	struct poop_desk *desk, struct space *space, struct space *heir) {
	make_way(desk, space);
	bool brings_focus = space == desk->current && heir->fullscreen == 0;
	poop_window focused = focused_in(brings_focus ? space : heir);
	if (space == desk->current)
		desk->current = heir;
	poop_window held = desk->hold.window;
	bool has_held = space_of(desk, held) == space;
	if (!poop_layout_merge(heir->layout, space->layout))
		return false;
	if (has_held)
		leave_monitor(desk, held);
	while (space->lowest != NULL) {
		struct floating *floating = space->lowest;
		move_along(floating, &space->place, &heir->place);
		transfer(desk, floating, space, heir);
		bring_to_front(heir, floating);
	}
	focus_only_in(desk, heir, focused);
	remove_space(desk, space);
	return true;
}

// Puts its upper left corner there on this monitor, or as close as possible.
static void carry(struct poop_desk *desk, struct floating *floating,
	struct space *to, int x, int y) {
	struct space *from = space_of(desk, floating->window);
	bool has_focus = poop_desk_focused(desk) == floating->window;
	struct poop_rect *wish = &floating->wish;
	const struct poop_rect place =
		fit((struct poop_rect){x, y, wish->width, wish->height}, &to->place);
	// Its size stays, even if only a part fits here.
	wish->x = place.x;
	wish->y = place.y;
	if (from == to)
		return;
	transfer(desk, floating, from, to);
	uncover(desk, to, floating->window);
	if (has_focus)
		focus_floating(desk, to, floating);
	else
		bring_to_front(to, floating);
}

// Shows it on its monitor instead of another one. What the mouse moves comes
// along, but a side that it has pulled stays.
static void show(struct poop_desk *desk, struct space *space) {
	struct space *before = find_shown(desk, space->monitor);
	if (before == space)
		return;
	poop_window held = desk->hold.window;
	struct floating *floating = find_floating(before, held);
	if (desk->hold.sides != 0 && space_of(desk, held) == before)
		release(desk, held);
	else if (floating != NULL)
		carry(desk, floating, space, floating->wish.x, floating->wish.y);
	before->is_shown = false;
	space->is_shown = true;
	if (desk->current == before)
		desk->current = space;
}

static void set_place(struct space *space, struct poop_rect place) {
	// The size of a guest is for its own monitor.
	const struct floating *guest = find_guest(space);
	for (struct floating *each = space->lowest; each != NULL; each = each->next)
		if (each != guest)
			move_along(each, &space->place, &place);
	space->place = place;
	(void)poop_layout_arrange(space->layout, place, NULL, 0);
}

// Gives windows that wait to a monitor, on the workspace with the same number.
// If they have the focus, it shows that.
static void settle(
	struct poop_desk *desk, struct space *space, poop_monitor monitor) {
	bool has_focus = space == desk->current;
	struct space *shown = find_shown(desk, monitor);
	struct space *heir = find_workspace(desk, monitor, space->number);
	if (heir == NULL) {
		if (space_of(desk, desk->hold.window) == space)
			leave_monitor(desk, desk->hold.window);
		space->monitor = monitor;
		set_place(space, shown->place);
		heir = space;
	} else if (!hand_over(desk, space, heir)) {
		heir = shown;
	}
	if (!has_focus)
		return;
	desk->current = shown;
	if (shown->fullscreen == 0)
		show(desk, heir);
}

static void settle_all(struct poop_desk *desk, poop_monitor monitor) {
	struct space *next = NULL;
	for (struct space *space = desk->first; space != NULL; space = next) {
		next = space->next;
		if (space->monitor == 0)
			settle(desk, space, monitor);
	}
}

bool poop_desk_set_monitor(
	struct poop_desk *desk, poop_monitor monitor, struct poop_rect place) {
	if (monitor == 0)
		return false;
	struct space *shown = find_shown(desk, monitor);
	if (shown == NULL)
		shown = find_waiting(desk);
	if (shown == NULL)
		shown = add_space(desk, 1);
	if (shown == NULL)
		return false;
	shown->monitor = monitor;
	shown->is_shown = true;
	for (struct space *space = desk->first; space != NULL; space = space->next)
		if (space->monitor == monitor)
			set_place(space, place);
	settle_all(desk, monitor);
	return true;
}

static int64_t distance_between(
	const struct poop_rect *one, const struct poop_rect *other) {
	// Between the centers, times two and squared.
	int64_t x = ((int64_t)one->x - other->x) * 2 + one->width - other->width;
	int64_t y = ((int64_t)one->y - other->y) * 2 + one->height - other->height;
	return x * x + y * y;
}

// The closest one to space that another monitor shows, or NULL.
static struct space *find_closest(
	const struct poop_desk *desk, const struct space *space) {
	struct space *best = NULL;
	for (struct space *other = desk->first; other != NULL; other = other->next)
		if (other != space && other->is_shown &&
			(best == NULL ||
				distance_between(&space->place, &other->place) <
					distance_between(&space->place, &best->place)))
			best = other;
	return best;
}

void poop_desk_remove_monitor(struct poop_desk *desk, poop_monitor monitor) {
	// This may show another workspace.
	for (struct space *space = desk->first; space != NULL; space = space->next)
		if (space->monitor == monitor && find_guest(space) != NULL)
			(void)poop_desk_set_fullscreen(desk, space->fullscreen, false);
	const struct space *shown = find_shown(desk, monitor);
	if (shown == NULL)
		return;
	const struct space *closest = find_closest(desk, shown);
	for (struct space *space = desk->first; space != NULL; space = space->next)
		if (space->monitor == monitor) {
			space->monitor = 0;
			space->is_shown = false;
		}
	if (closest != NULL)
		settle_all(desk, closest->monitor);
}

static bool open_tile(
	struct poop_desk *desk, struct space *space, poop_window window) {
	if (space_of(desk, window) != NULL ||
		!poop_layout_open(space->layout, window))
		return false;
	focus_fullscreen_tile(space);
	if (is_uncovered(space, window))
		focus_only_in(desk, space, window);
	return true;
}

bool poop_desk_open(struct poop_desk *desk, poop_window window) {
	return open_tile(desk, desk->current, window);
}

// NULL if there is no such workspace, or without memory.
static struct space *open_workspace(
	struct poop_desk *desk, struct poop_workspace where) {
	if (where.monitor == 0 || where.number < 1 ||
		where.number > POOP_WORKSPACES)
		return NULL;
	struct space *space = find_workspace(desk, where.monitor, where.number);
	const struct space *shown = find_shown(desk, where.monitor);
	if (space != NULL || shown == NULL)
		return space;
	space = add_space(desk, where.number);
	if (space == NULL)
		return NULL;
	space->monitor = where.monitor;
	set_place(space, shown->place);
	return space;
}

bool poop_desk_open_on(
	struct poop_desk *desk, poop_window window, struct poop_workspace where) {
	struct space *space = open_workspace(desk, where);
	return open_tile(desk, space != NULL ? space : desk->current, window);
}

static bool open_floating(struct poop_desk *desk, struct space *space,
	poop_window window, poop_window owner, const struct poop_rect *around,
	int width, int height) {
	if (window == 0 || space_of(desk, window) != NULL)
		return false;
	struct floating *floating = calloc(1, sizeof(*floating));
	if (floating == NULL)
		return false;
	floating->window = window;
	floating->owner = owner;
	floating->wish = center(around, width, height);
	attach(space, floating);
	if (is_uncovered(space, window))
		focus_only_in(desk, space, window);
	return true;
}

bool poop_desk_open_floating(struct poop_desk *desk, poop_window window,
	poop_window owner, int width, int height) {
	struct poop_rect around = desk->current->place;
	struct space *space = space_of(desk, owner);
	// So that nobody can belong to themselves in the end.
	if (space == NULL)
		owner = 0;
	if (space == NULL || !poop_desk_find(desk, owner, &around))
		space = desk->current;
	if (!open_floating(desk, space, window, owner, &around, width, height))
		return false;
	if (space->is_shown && is_uncovered(space, window))
		desk->current = space;
	return true;
}

bool poop_desk_open_floating_on(struct poop_desk *desk, poop_window window,
	struct poop_workspace where, int width, int height) {
	struct space *space = open_workspace(desk, where);
	if (space == NULL)
		space = desk->current;
	return open_floating(desk, space, window, 0, &space->place, width, height);
}

struct poop_rect poop_desk_next_place(const struct poop_desk *desk) {
	if (desk->current->monitor == 0)
		return (struct poop_rect){0, 0, 0, 0};
	return poop_layout_next_place(desk->current->layout);
}

struct poop_rect poop_desk_next_place_on(
	const struct poop_desk *desk, struct poop_workspace where) {
	const struct space *shown =
		where.monitor != 0 ? find_shown(desk, where.monitor) : NULL;
	if (shown == NULL)
		return poop_desk_next_place(desk);
	const struct space *space =
		find_workspace(desk, where.monitor, where.number);
	return space != NULL ? poop_layout_next_place(space->layout) : shown->place;
}

struct poop_workspace poop_desk_workspace(const struct poop_desk *desk) {
	return (struct poop_workspace){
		desk->current->monitor, desk->current->number};
}

bool poop_desk_find_workspace(const struct poop_desk *desk, poop_window window,
	struct poop_workspace *workspace) {
	const struct space *space = space_of(desk, window);
	if (space == NULL || space->monitor == 0)
		return false;
	*workspace = (struct poop_workspace){space->monitor, space->number};
	return true;
}

// Windows that belong to this one now belong to nobody.
static void disown(const struct poop_desk *desk, poop_window owner) {
	for (const struct space *space = desk->first; space != NULL;
		space = space->next)
		for (struct floating *each = space->lowest; each != NULL;
			each = each->next)
			if (each->owner == owner)
				each->owner = 0;
}

bool poop_desk_close(struct poop_desk *desk, poop_window window) {
	struct space *space = space_of(desk, window);
	if (space == NULL)
		return false;
	disown(desk, window);
	release(desk, window);
	if (space->fullscreen == window)
		space->fullscreen = 0;
	struct floating *floating = find_floating(space, window);
	if (floating == NULL)
		return poop_layout_remove(space->layout, window);
	detach(space, floating);
	free_floating(floating);
	return true;
}

bool poop_desk_find(
	const struct poop_desk *desk, poop_window window, struct poop_rect *place) {
	const struct space *space = space_of(desk, window);
	if (space == NULL || space->monitor == 0)
		return false;
	const struct floating *floating = find_floating(space, window);
	if (space->fullscreen == window)
		*place = space->place;
	else if (floating != NULL)
		*place = fit(floating->wish, &space->place);
	else
		return poop_layout_find(space->layout, window, place);
	return true;
}

bool poop_desk_is_visible(const struct poop_desk *desk, poop_window window) {
	const struct space *space = space_of(desk, window);
	return space != NULL && space->is_shown && is_uncovered(space, window);
}

bool poop_desk_is_fullscreen(const struct poop_desk *desk, poop_window window) {
	const struct space *space = space_of(desk, window);
	return space != NULL && space->fullscreen == window;
}

poop_window poop_desk_covering(
	const struct poop_desk *desk, poop_monitor monitor) {
	// Windows that wait for a monitor have 0 as theirs.
	const struct space *space = monitor != 0 ? find_shown(desk, monitor) : NULL;
	return space != NULL ? space->fullscreen : 0;
}

bool poop_desk_set_fullscreen(
	struct poop_desk *desk, poop_window window, bool is_fullscreen) {
	struct space *space = space_of(desk, window);
	if (space == NULL)
		return false;
	if (is_fullscreen) {
		release(desk, window);
		if (space->fullscreen != window)
			make_way(desk, space);
		// It has left with its owner, but should cover what it was on.
		if (space_of(desk, window) != space)
			return poop_desk_cover_monitor(desk, window, space->monitor);
		poop_window focused = focused_in(space);
		space->fullscreen = window;
		focus_fullscreen_tile(space);
		if (is_uncovered(space, focused))
			focus_only_in(desk, space, focused);
	} else if (space->fullscreen == window) {
		poop_window focused = poop_desk_focused(desk);
		bool has_focus = space == desk->current;
		end_fullscreen(desk, space);
		// The user goes along with a guest.
		if (has_focus && space_of(desk, focused) != space)
			(void)poop_desk_focus(desk, focused);
	}
	return true;
}

// Whether the window would cover the one with the focus in this space.
static bool takes_focus_in(const struct poop_desk *desk, poop_window window,
	const struct space *space) {
	return space == desk->current &&
		!belongs_to(space, focused_in(space), window);
}

bool poop_desk_takes_focus(const struct poop_desk *desk, poop_window window) {
	const struct space *space = space_of(desk, window);
	return space != NULL && takes_focus_in(desk, window, space);
}

// Takes the window out of its layout, but remembers that. NULL without memory.
static struct floating *take_tile(struct space *space, poop_window window) {
	struct floating *guest = calloc(1, sizeof(*guest));
	if (guest == NULL)
		return NULL;
	guest->home.before = poop_layout_copy(space->layout);
	if (guest->home.before == NULL) {
		free(guest);
		return NULL;
	}
	guest->window = window;
	(void)poop_layout_remove(space->layout, window);
	attach(space, guest);
	return guest;
}

// Lets a window that is not fullscreen cover another space. False without
// memory.
static bool visit(struct poop_desk *desk, poop_window window,
	struct space *from, struct space *to) {
	struct floating *guest = find_floating(from, window);
	if (guest == NULL)
		guest = take_tile(from, window);
	if (guest == NULL)
		return false;
	guest->home.monitor = from->monitor;
	guest->home.number = from->number;
	// If it stays there as a floating one.
	if (guest->home.before != NULL)
		guest->wish =
			center(&to->place, to->place.width / 2, to->place.height * 3 / 4);
	const struct space family = take_family(from, window);
	for (struct floating *each = family.lowest; each != NULL;
		each = each->next) {
		release(desk, each->window);
		if (each != guest)
			move_along(each, &from->place, &to->place);
	}
	attach_all(to, &family);
	to->fullscreen = window;
	return true;
}

bool poop_desk_cover_monitor(
	struct poop_desk *desk, poop_window window, poop_monitor monitor) {
	struct space *to = monitor != 0 ? find_shown(desk, monitor) : NULL;
	struct space *from = space_of(desk, window);
	if (to == NULL || from == NULL || from->monitor == 0)
		return false;
	if (from->monitor == monitor)
		return poop_desk_set_fullscreen(desk, window, true);
	poop_window focused = focused_in(desk->current);
	bool has_focus = belongs_to(desk->current, focused, window);
	make_way(desk, to);
	if (from->fullscreen == window)
		end_fullscreen(desk, from);
	// It takes its dialogs along, so none of them can cover what it leaves.
	from = space_of(desk, window);
	if (belongs_to(from, from->fullscreen, window))
		end_fullscreen(desk, from);
	bool has_worked = true;
	if (from->monitor == monitor)
		(void)poop_desk_set_fullscreen(desk, window, true);
	else
		has_worked = visit(desk, window, from, to);
	if (has_focus)
		(void)poop_desk_focus(desk, focused);
	return has_worked;
}

bool poop_desk_takes_focus_on(
	const struct poop_desk *desk, poop_window window, poop_monitor monitor) {
	const struct space *space = monitor != 0 ? find_shown(desk, monitor) : NULL;
	return space != NULL && space_of(desk, window) != NULL &&
		focused_in(space) != 0 && takes_focus_in(desk, window, space);
}

bool poop_desk_floats(const struct poop_desk *desk, poop_window window) {
	const struct space *space = space_of(desk, window);
	return space != NULL && find_floating(space, window) != NULL;
}

poop_window poop_desk_next_floating(
	const struct poop_desk *desk, poop_window window) {
	const struct space *space = desk->first;
	if (window != 0) {
		space = space_of(desk, window);
		const struct floating *floating =
			space != NULL ? find_floating(space, window) : NULL;
		if (floating == NULL)
			return 0;
		if (floating->next != NULL)
			return floating->next->window;
		space = space->next;
	}
	while (space != NULL && space->lowest == NULL)
		space = space->next;
	return space != NULL ? space->lowest->window : 0;
}

bool poop_desk_toggle_floating(struct poop_desk *desk) {
	struct space *space = desk->current;
	poop_window window = focused_in(space);
	if (window == 0 || space->monitor == 0 || space->fullscreen != 0)
		return false;
	struct floating *floating = focused_floating(space);
	if (floating != NULL) {
		if (!poop_layout_open(space->layout, window))
			return false;
		release(desk, window);
		detach(space, floating);
		free(floating);
		focus_layout(desk, space);
		return true;
	}
	floating = calloc(1, sizeof(*floating));
	if (floating == NULL)
		return false;
	const struct poop_rect *place = &space->place;
	floating->window = window;
	floating->wish = center(place, place->width / 2, place->height * 3 / 4);
	release(desk, window);
	(void)poop_layout_remove(space->layout, window);
	attach(space, floating);
	focus_floating(desk, space, floating);
	return true;
}

// The one that floats, unless it is fullscreen. NULL otherwise.
static struct floating *find_free(
	const struct space *space, poop_window window) {
	if (space == NULL || space->fullscreen == window)
		return NULL;
	return find_floating(space, window);
}

bool poop_desk_resize(struct poop_desk *desk, poop_window window,
	unsigned sides, int width, int height) {
	const struct space *space = space_of(desk, window);
	struct floating *floating = find_free(space, window);
	if (floating == NULL)
		return false;
	struct poop_rect *wish = &floating->wish;
	if (wish->width == width && wish->height == height)
		return true;
	*wish = fit(*wish, &space->place);
	if ((sides & POOP_SIDE_LEFT) != 0)
		wish->x += wish->width - width;
	if ((sides & POOP_SIDE_TOP) != 0)
		wish->y += wish->height - height;
	wish->width = width;
	wish->height = height;
	return true;
}

// The sides of a tile that move instead of these: the opposite one if there is
// no other tile beyond one of them. 0 if there is none on both.
static unsigned find_borders(
	const struct poop_layout *layout, poop_window window, unsigned sides) {
	unsigned found = 0;
	for (size_t i = 0; i < sizeof(side_of) / sizeof(side_of[0]); i++) {
		enum poop_direction side = (enum poop_direction)i;
		if ((sides & side_of[side]) == 0)
			continue;
		if (!poop_layout_has_border(layout, window, side))
			side = opposite_of(side);
		if (poop_layout_has_border(layout, window, side))
			found |= side_of[side];
	}
	return found;
}

static bool begin_hold(struct poop_desk *desk, const struct hold *hold) {
	const struct space *space = space_of(desk, hold->window);
	if (space == NULL || !space->is_shown || space->fullscreen == hold->window)
		return false;
	struct poop_rect start = {0, 0, 0, 0};
	const struct floating *floating = find_floating(space, hold->window);
	if (floating != NULL)
		start = fit(floating->wish, &space->place);
	else if (!poop_layout_find(space->layout, hold->window, &start) ||
		find_borders(space->layout, hold->window, hold->sides) != hold->sides)
		return false;
	desk->hold = *hold;
	desk->hold.start = start;
	desk->hold.monitor = space->monitor;
	desk->hold.now_x = hold->x;
	desk->hold.now_y = hold->y;
	return true;
}

bool poop_desk_hold(struct poop_desk *desk, poop_window window, int x, int y) {
	const struct hold hold = {.window = window, .x = x, .y = y};
	return begin_hold(desk, &hold);
}

bool poop_desk_hold_sides(struct poop_desk *desk, poop_window window,
	unsigned sides, const struct poop_limits *limits, int x, int y) {
	const struct hold hold = {
		.window = window, .sides = sides, .limits = *limits, .x = x, .y = y};
	return sides != 0 && begin_hold(desk, &hold);
}

static void pull_held(const struct hold *hold, struct floating *floating,
	const struct poop_rect *outer, int x, int y) {
	const struct poop_rect place =
		poop_pull(hold->start, hold->sides, x, y, &hold->limits, outer);
	struct poop_rect *wish = &floating->wish;
	if ((hold->sides & (POOP_SIDE_LEFT | POOP_SIDE_RIGHT)) != 0) {
		wish->x = place.x;
		wish->width = place.width;
	}
	if ((hold->sides & (POOP_SIDE_TOP | POOP_SIDE_BOTTOM)) != 0) {
		wish->y = place.y;
		wish->height = place.height;
	}
}

// Moves the borders of a tile as far as the mouse has moved.
static void pull_borders(
	const struct hold *hold, struct poop_layout *layout, int x, int y) {
	const struct poop_rect *start = &hold->start;
	const int positions[] = {
		[POOP_DIRECTION_LEFT] = start->x + x,
		[POOP_DIRECTION_RIGHT] = start->x + start->width + x,
		[POOP_DIRECTION_UP] = start->y + y,
		[POOP_DIRECTION_DOWN] = start->y + start->height + y,
	};
	for (size_t i = 0; i < sizeof(side_of) / sizeof(side_of[0]); i++)
		if ((hold->sides & side_of[i]) != 0)
			(void)poop_layout_set_border(
				layout, hold->window, (enum poop_direction)i, positions[i]);
}

void poop_desk_drag(
	struct poop_desk *desk, poop_monitor monitor, int x, int y) {
	struct hold *hold = &desk->hold;
	const struct space *space = space_of(desk, hold->window);
	struct space *to = find_shown(desk, monitor);
	if (space == NULL || space->monitor == 0 || to == NULL)
		return;
	hold->monitor = monitor;
	hold->now_x = x;
	hold->now_y = y;
	x -= hold->x;
	y -= hold->y;
	struct floating *floating = find_floating(space, hold->window);
	if (floating == NULL)
		pull_borders(hold, space->layout, x, y);
	else if (hold->sides != 0)
		pull_held(hold, floating, &space->place, x, y);
	else
		carry(desk, floating, to, hold->start.x + x, hold->start.y + y);
}

unsigned poop_desk_sides_at(
	const struct poop_desk *desk, poop_window window, int x, int y) {
	const struct space *space = space_of(desk, window);
	struct poop_rect place = {0, 0, 0, 0};
	if (space == NULL || !poop_desk_find(desk, window, &place))
		return 0;
	unsigned sides = poop_pull_sides(place, x, y);
	if (find_floating(space, window) != NULL)
		return sides;
	unsigned found = find_borders(space->layout, window, sides);
	if (found != 0)
		return found;
	// Nothing moves that way here, so the user can only mean the other one.
	if ((sides & (POOP_SIDE_LEFT | POOP_SIDE_RIGHT)) != 0)
		sides =
			y < place.y + place.height / 2 ? POOP_SIDE_TOP : POOP_SIDE_BOTTOM;
	else
		sides =
			x < place.x + place.width / 2 ? POOP_SIDE_LEFT : POOP_SIDE_RIGHT;
	return find_borders(space->layout, window, sides);
}

// Where the tile that the mouse holds goes.
struct target {
	struct space *space;
	poop_window window; // the one that is there, or 0 if the monitor is empty
	unsigned side; // of that one, or 0 to trade places
};

static bool find_target(const struct poop_desk *desk, struct target *target) {
	const struct hold *hold = &desk->hold;
	const struct space *from = space_of(desk, hold->window);
	struct space *space = find_shown(desk, hold->monitor);
	if (from == NULL || space == NULL || hold->sides != 0 ||
		find_floating(from, hold->window) != NULL)
		return false;
	const struct poop_layout *layout = space->layout;
	*target = (struct target){.space = space};
	if (poop_layout_count(layout) == 0)
		return true;
	target->window = poop_layout_at(layout, hold->now_x, hold->now_y);
	struct poop_rect place = {0, 0, 0, 0};
	if (target->window == hold->window ||
		!poop_layout_find(layout, target->window, &place))
		return false;
	target->side = poop_drop_side(place, hold->now_x, hold->now_y);
	return true;
}

// Puts a window there that comes from this layout or from another one.
static bool open_at(struct poop_layout *layout, poop_window window,
	const struct target *target) {
	if (target->window == 0)
		return poop_layout_open(layout, window);
	for (size_t i = 0; i < sizeof(side_of) / sizeof(side_of[0]); i++)
		if (target->side == side_of[i])
			return poop_layout_put_beside(
				layout, window, target->window, (enum poop_direction)i);
	return false;
}

bool poop_desk_preview(const struct poop_desk *desk, struct poop_rect *place) {
	struct target target;
	if (!find_target(desk, &target))
		return false;
	const struct poop_layout *layout = target.space->layout;
	if (target.window != 0 && target.side == 0)
		return poop_layout_find(layout, target.window, place);
	// The others move, too, so this tries it out.
	struct poop_layout *copy = poop_layout_copy(layout);
	if (copy == NULL)
		return false;
	poop_window window = desk->hold.window;
	bool is_possible =
		open_at(copy, window, &target) && poop_layout_find(copy, window, place);
	poop_layout_destroy(copy);
	return is_possible;
}

static void drop_at(struct poop_desk *desk, const struct target *target) {
	poop_window window = desk->hold.window;
	const struct space *home = space_of(desk, window);
	// If the user has left its workspace, they take it along to use it.
	poop_window focused = home->is_shown ? poop_desk_focused(desk) : window;
	struct poop_layout *from = home->layout;
	struct poop_layout *to = target->space->layout;
	if (target->window != 0 && target->side == 0) {
		if (!poop_layout_swap(from, window, to, target->window))
			return;
	} else {
		if (!open_at(to, window, target))
			return;
		if (from != to)
			(void)poop_layout_remove(from, window);
	}
	uncover(desk, target->space, window);
	(void)poop_desk_focus(desk, focused);
}

void poop_desk_drop(struct poop_desk *desk) {
	struct target target;
	if (find_target(desk, &target))
		drop_at(desk, &target);
	poop_desk_let_go(desk);
}

void poop_desk_let_go(struct poop_desk *desk) { desk->hold.window = 0; }

poop_window poop_desk_held(const struct poop_desk *desk) {
	return desk->hold.window;
}

poop_window poop_desk_focused(const struct poop_desk *desk) {
	return focused_in(desk->current);
}

bool poop_desk_focus(struct poop_desk *desk, poop_window window) {
	struct space *space = space_of(desk, window);
	if (space == NULL || space->monitor == 0)
		return false;
	show(desk, space);
	uncover(desk, space, window);
	focus_in(desk, space, window);
	return true;
}

// The workspace with this number on the monitor with the focus. NULL without a
// monitor or memory, or if there is no such number.
bool poop_desk_show_workspace(struct poop_desk *desk, int number) {
	struct space *space = open_workspace(
		desk, (struct poop_workspace){desk->current->monitor, number});
	if (space == NULL)
		return false;
	show(desk, space);
	return true;
}

// The window in this space that this one belongs to in the end, or itself.
static poop_window head_of(const struct poop_desk *desk,
	const struct space *space, poop_window window) {
	const struct floating *floating = find_floating(space, window);
	while (floating != NULL && floating->owner != 0 &&
		space_of(desk, floating->owner) == space) {
		window = floating->owner;
		floating = find_floating(space, window);
	}
	return window;
}

bool poop_desk_send_to_workspace(struct poop_desk *desk, int number) {
	struct space *from = desk->current;
	poop_window focused = focused_in(from);
	if (focused == 0)
		return false;
	struct space *to =
		open_workspace(desk, (struct poop_workspace){from->monitor, number});
	if (to == NULL || to == from)
		return false;
	make_way(desk, to);
	if (find_guest(from) != NULL)
		adopt(from, find_guest(from));
	poop_window head = head_of(desk, from, focused);
	if (find_floating(from, head) == NULL) {
		if (!poop_layout_open(to->layout, head))
			return false;
		(void)poop_layout_remove(from->layout, head);
		release(desk, head);
	}
	const struct space family = take_family(from, head);
	for (const struct floating *each = family.lowest; each != NULL;
		each = each->next)
		release(desk, each->window);
	attach_all(to, &family);
	// What is fullscreen here covers all but its dialogs, so it is among them.
	if (from->fullscreen != 0)
		to->fullscreen = from->fullscreen;
	from->fullscreen = 0;
	focus_fullscreen_tile(to);
	if (is_uncovered(to, focused))
		focus_only_in(desk, to, focused);
	return true;
}

bool poop_desk_switch_focus(struct poop_desk *desk) {
	struct space *space = desk->current;
	// A fullscreen window counts as one of the others, even if it floats.
	const struct floating *floating = focused_floating(space);
	if (floating != NULL && floating->window != space->fullscreen) {
		if (space->fullscreen != 0)
			focus_in(desk, space, space->fullscreen);
		else if (shows_layout(space))
			focus_layout(desk, space);
		else
			return false;
		return true;
	}
	struct floating *last = last_floating(space, space->fullscreen);
	if (last == NULL)
		return false;
	focus_floating(desk, space, last);
	return true;
}

bool poop_desk_focus_monitor(struct poop_desk *desk, poop_monitor monitor) {
	struct space *space = find_shown(desk, monitor);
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

// The one that the next monitor in that direction shows, or NULL.
static struct space *find_beside(
	const struct poop_desk *desk, enum poop_direction direction) {
	const struct space *current = desk->current;
	if (current->monitor == 0)
		return NULL;
	struct space *best = NULL;
	int best_gap = 0;
	for (struct space *space = desk->first; space != NULL;
		space = space->next) {
		if (space == current || !space->is_shown)
			continue;
		int gap = gap_between(&current->place, &space->place, direction);
		if (gap >= 0 && (best == NULL || gap < best_gap)) {
			best = space;
			best_gap = gap;
		}
	}
	return best;
}

// Whether other is further in that direction, as seen from the middle of place.
static bool is_beyond(const struct poop_rect *place,
	const struct poop_rect *other, enum poop_direction direction) {
	int x = (other->x - place->x) * 2 + other->width - place->width;
	int y = (other->y - place->y) * 2 + other->height - place->height;
	switch (direction) {
	case POOP_DIRECTION_LEFT:
		return x < 0;
	case POOP_DIRECTION_RIGHT:
		return x > 0;
	case POOP_DIRECTION_UP:
		return y < 0;
	case POOP_DIRECTION_DOWN:
		return y > 0;
	}
	return false;
}

// The closest one to floating in that direction, or NULL. None that is covered.
static struct floating *find_floating_beside(const struct space *space,
	const struct floating *floating, enum poop_direction direction) {
	struct poop_rect from = fit(floating->wish, &space->place);
	struct floating *best = NULL;
	int64_t shortest = 0;
	for (struct floating *each = space->lowest; each != NULL;
		each = each->next) {
		struct poop_rect to = fit(each->wish, &space->place);
		int64_t distance = distance_between(&from, &to);
		if (!is_beyond(&from, &to, direction) ||
			(best != NULL && distance >= shortest) ||
			!is_uncovered(space, each->window))
			continue;
		best = each;
		shortest = distance;
	}
	return best;
}

static bool focus_beside(
	struct poop_desk *desk, enum poop_direction direction) {
	struct space *space = desk->current;
	const struct floating *floating = focused_floating(space);
	if (floating == NULL)
		return space->fullscreen == 0 &&
			poop_layout_focus_direction(space->layout, direction);
	struct floating *beside = find_floating_beside(space, floating, direction);
	if (beside == NULL)
		return false;
	focus_floating(desk, space, beside);
	return true;
}

bool poop_desk_focus_direction(
	struct poop_desk *desk, enum poop_direction direction) {
	if (focus_beside(desk, direction))
		return true;
	struct space *space = find_beside(desk, direction);
	if (space == NULL)
		return false;
	desk->current = space;
	if (space->fullscreen == 0 &&
		poop_layout_focus_side(space->layout, opposite_of(direction)))
		focus_layout(desk, space);
	return true;
}

static bool move_floating(struct poop_desk *desk, struct floating *floating,
	enum poop_direction direction, int pixels) {
	struct space *from = desk->current;
	const struct poop_rect before = fit(floating->wish, &from->place);
	struct poop_rect after = before;
	shift(&after, direction, pixels);
	after = fit(after, &from->place);
	bool has_moved = after.x != before.x || after.y != before.y;
	// It enters the next monitor at the closest side.
	struct space *to = has_moved ? from : find_beside(desk, direction);
	if (to == NULL)
		return false;
	// Its size stays, even if only a part fits here.
	floating->wish.x = after.x;
	floating->wish.y = after.y;
	transfer(desk, floating, from, to);
	uncover(desk, to, floating->window);
	focus_floating(desk, to, floating);
	return true;
}

// Whether the window with the focus is a fullscreen one.
static bool focuses_fullscreen(const struct space *space) {
	return space->fullscreen != 0 && focused_in(space) == space->fullscreen;
}

// A fullscreen window has no place to go but the next monitor.
static bool move_fullscreen(
	struct poop_desk *desk, enum poop_direction direction) {
	struct space *from = desk->current;
	struct space *to = find_beside(desk, direction);
	if (to == NULL)
		return false;
	make_way(desk, to);
	if (find_guest(from) != NULL)
		adopt(from, find_guest(from));
	poop_window window = from->fullscreen;
	struct floating *floating = find_floating(from, window);
	if (floating != NULL) {
		move_along(floating, &from->place, &to->place);
		transfer(desk, floating, from, to);
	} else if (poop_layout_enter(to->layout, window, opposite_of(direction))) {
		(void)poop_layout_remove(from->layout, window);
	} else {
		return false;
	}
	from->fullscreen = 0;
	to->fullscreen = window;
	focus_in(desk, to, window);
	return true;
}

bool poop_desk_move(
	struct poop_desk *desk, enum poop_direction direction, int pixels) {
	if (focuses_fullscreen(desk->current))
		return move_fullscreen(desk, direction);
	struct floating *floating = focused_floating(desk->current);
	if (floating != NULL)
		return move_floating(desk, floating, direction, pixels);
	struct poop_layout *from = desk->current->layout;
	if (poop_layout_move(from, direction))
		return true;
	poop_window window = poop_layout_focused(from);
	struct space *space = find_beside(desk, direction);
	if (window == 0 || space == NULL ||
		!poop_layout_enter(space->layout, window, opposite_of(direction)))
		return false;
	(void)poop_layout_remove(from, window);
	leave_monitor(desk, window);
	uncover(desk, space, window);
	focus_in(desk, space, window);
	return true;
}

// The length after a change by so many pixels.
static int push_length(int length, int pixels, int outer) {
	int least = outer / 20 > 0 ? outer / 20 : 1;
	int result = length + pixels;
	if (result < least)
		result = least;
	return result < outer ? result : outer;
}

static bool push_floating(const struct space *space, struct floating *floating,
	enum poop_direction direction, int pixels) {
	if (space->monitor == 0)
		return false;
	const struct poop_rect *place = &space->place;
	const struct poop_rect before = fit(floating->wish, place);
	struct poop_rect *wish = &floating->wish;
	if (direction == POOP_DIRECTION_LEFT || direction == POOP_DIRECTION_UP)
		pixels = -pixels;
	if (direction == POOP_DIRECTION_LEFT || direction == POOP_DIRECTION_RIGHT) {
		wish->x = before.x;
		wish->width = push_length(before.width, pixels, place->width);
		return wish->width != before.width;
	}
	wish->y = before.y;
	wish->height = push_length(before.height, pixels, place->height);
	return wish->height != before.height;
}

bool poop_desk_push(
	struct poop_desk *desk, enum poop_direction direction, int pixels) {
	const struct space *space = desk->current;
	if (focuses_fullscreen(space))
		return false;
	struct floating *floating = focused_floating(space);
	if (floating != NULL)
		return push_floating(space, floating, direction, pixels);
	return poop_layout_push(space->layout, direction, pixels);
}

bool poop_desk_split(struct poop_desk *desk, enum poop_split split) {
	return desk->current->fullscreen == 0 &&
		focused_floating(desk->current) == NULL &&
		poop_layout_split(desk->current->layout, split);
}

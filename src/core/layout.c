#include "poopwm/core/layout.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

// A resize leaves each side at least this part of the container, a twentieth.
enum { SMALLEST_PART = 20 };

// Rounds to the nearest pixel. A bit more than a half, because the sum of some
// shares is not exact, and a border in the middle of a pixel must not jump.
static const double ROUNDING = 0.5001;

struct poop_node {
	struct poop_node *parent; // NULL for the root
	struct poop_node *first; // NULL for a leaf
	struct poop_node *last;
	struct poop_node *prev;
	struct poop_node *next;
	poop_window window; // 0 for a container
	uint64_t focused_at; // for a leaf: the highest had the focus last
	enum poop_split split; // for a container
	double share; // of the parent, never 0. Those of all its children make 1
	struct poop_rect rect; // always up to date
};

// Only the root can be empty, or have a container as its only child.
struct poop_layout {
	struct poop_node root; // a container
	struct poop_node *focused; // a leaf, or NULL when empty
	uint64_t focus_count;
};

static struct poop_node *first_leaf(const struct poop_node *container) {
	struct poop_node *node = container->first;
	while (node != NULL && node->window == 0)
		node = node->first;
	return node;
}

static struct poop_node *last_leaf(const struct poop_node *container) {
	struct poop_node *node = container->last;
	while (node != NULL && node->window == 0)
		node = node->last;
	return node;
}

// The leaf after node inside container, or NULL.
static struct poop_node *next_leaf(
	const struct poop_node *container, const struct poop_node *node) {
	while (node != container && node->next == NULL)
		node = node->parent;
	if (node == container)
		return NULL;
	return node->next->window != 0 ? node->next : first_leaf(node->next);
}

static struct poop_node *previous_leaf(
	const struct poop_node *container, const struct poop_node *node) {
	while (node != container && node->prev == NULL)
		node = node->parent;
	if (node == container)
		return NULL;
	return node->prev->window != 0 ? node->prev : last_leaf(node->prev);
}

static struct poop_node *find_leaf(
	const struct poop_layout *layout, poop_window window) {
	struct poop_node *leaf = first_leaf(&layout->root);
	while (leaf != NULL && leaf->window != window)
		leaf = next_leaf(&layout->root, leaf);
	return leaf;
}

// The leaf inside container that had the focus last, or NULL if it is empty.
static struct poop_node *last_focused(const struct poop_node *container) {
	struct poop_node *best = first_leaf(container);
	for (struct poop_node *leaf = best; leaf != NULL;
		leaf = next_leaf(container, leaf))
		if (leaf->focused_at > best->focused_at)
			best = leaf;
	return best;
}

static void set_focus(struct poop_layout *layout, struct poop_node *leaf) {
	layout->focused = leaf;
	if (leaf != NULL)
		leaf->focused_at = ++layout->focus_count;
}

// Makes node a child of parent, after a sibling or as the first one.
static void insert(struct poop_node *parent, struct poop_node *sibling,
	struct poop_node *node) {
	node->parent = parent;
	node->prev = sibling;
	node->next = sibling != NULL ? sibling->next : parent->first;
	if (node->prev != NULL)
		node->prev->next = node;
	else
		parent->first = node;
	if (node->next != NULL)
		node->next->prev = node;
	else
		parent->last = node;
}

static void detach(struct poop_node *node) {
	if (node->prev != NULL)
		node->prev->next = node->next;
	else
		node->parent->first = node->next;
	if (node->next != NULL)
		node->next->prev = node->prev;
	else
		node->parent->last = node->prev;
	node->parent = NULL;
	node->prev = NULL;
	node->next = NULL;
}

// Puts node where old is. old is on its own then.
static void replace(struct poop_node *old, struct poop_node *node) {
	node->share = old->share;
	insert(old->parent, old, node);
	detach(old);
}

static int length_along(enum poop_split split, const struct poop_rect *rect) {
	return split == POOP_SPLIT_HORIZONTAL ? rect->width : rect->height;
}

// Gives node this rectangle, and all below it a part of that.
static void place(struct poop_node *node, struct poop_rect rect) {
	node->rect = rect;
	int length = length_along(node->split, &rect);
	int start = 0;
	double shares = 0;
	for (struct poop_node *child = node->first; child != NULL;
		child = child->next) {
		// Rounds the borders and not the sizes, so there are no gaps.
		shares += child->share;
		int end =
			child->next != NULL ? (int)(length * shares + ROUNDING) : length;
		struct poop_rect part = rect;
		if (node->split == POOP_SPLIT_HORIZONTAL) {
			part.x += start;
			part.width = end - start;
		} else {
			part.y += start;
			part.height = end - start;
		}
		place(child, part);
		start = end;
	}
}

// Lets the children fill parent again after one came or went. The others keep
// their proportions.
static void balance(struct poop_node *parent) {
	double sum = 0;
	for (const struct poop_node *child = parent->first; child != NULL;
		child = child->next)
		sum += child->share;
	for (struct poop_node *child = parent->first; child != NULL;
		child = child->next)
		child->share /= sum;
	place(parent, parent->rect);
}

struct poop_layout *poop_layout_create(void) {
	struct poop_layout *layout = calloc(1, sizeof(*layout));
	if (layout == NULL)
		return NULL;
	layout->root.split = POOP_SPLIT_HORIZONTAL;
	return layout;
}

static void destroy_children(struct poop_node *node) {
	struct poop_node *child = node->first;
	while (child != NULL) {
		struct poop_node *next = child->next;
		destroy_children(child);
		free(child);
		child = next;
	}
}

void poop_layout_destroy(struct poop_layout *layout) {
	if (layout == NULL)
		return;
	destroy_children(&layout->root);
	free(layout);
}

bool poop_layout_add(struct poop_layout *layout, poop_window window) {
	if (window == 0 || find_leaf(layout, window) != NULL)
		return false;
	struct poop_node *leaf = calloc(1, sizeof(*leaf));
	if (leaf == NULL)
		return false;
	leaf->window = window;
	struct poop_node *sibling = layout->focused;
	struct poop_node *parent =
		sibling != NULL ? sibling->parent : &layout->root;
	size_t siblings = 0;
	for (const struct poop_node *child = parent->first; child != NULL;
		child = child->next)
		siblings++;
	// As much as they have on average.
	leaf->share = siblings > 0 ? 1.0 / (double)siblings : 1.0;
	insert(parent, sibling, leaf);
	balance(parent);
	set_focus(layout, leaf);
	return true;
}

bool poop_layout_remove(struct poop_layout *layout, poop_window window) {
	struct poop_node *node = find_leaf(layout, window);
	if (node == NULL)
		return false;
	bool had_focus = node == layout->focused;
	struct poop_node *parent = node->parent;
	detach(node);
	free(node);
	while (parent->first == NULL && parent != &layout->root) {
		node = parent;
		parent = node->parent;
		detach(node);
		free(node);
	}
	balance(parent);
	if (had_focus)
		set_focus(layout, last_focused(parent));
	if (parent->first == parent->last && parent != &layout->root) {
		node = parent->first;
		detach(node);
		replace(parent, node);
		free(parent);
	}
	return true;
}

poop_window poop_layout_focused(const struct poop_layout *layout) {
	return layout->focused != NULL ? layout->focused->window : 0;
}

size_t poop_layout_count(const struct poop_layout *layout) {
	size_t count = 0;
	for (const struct poop_node *leaf = first_leaf(&layout->root); leaf != NULL;
		leaf = next_leaf(&layout->root, leaf))
		count++;
	return count;
}

bool poop_layout_focus(struct poop_layout *layout, poop_window window) {
	struct poop_node *leaf = find_leaf(layout, window);
	if (leaf == NULL)
		return false;
	set_focus(layout, leaf);
	return true;
}

bool poop_layout_focus_next(struct poop_layout *layout, bool previous) {
	const struct poop_node *root = &layout->root;
	if (layout->focused == NULL)
		return false;
	struct poop_node *leaf = NULL;
	if (previous) {
		leaf = previous_leaf(root, layout->focused);
		if (leaf == NULL)
			leaf = last_leaf(root);
	} else {
		leaf = next_leaf(root, layout->focused);
		if (leaf == NULL)
			leaf = first_leaf(root);
	}
	set_focus(layout, leaf);
	return true;
}

// Whether to begins where from ends, in that direction.
static bool touches(const struct poop_rect *from, const struct poop_rect *to,
	enum poop_direction direction) {
	bool same_rows =
		from->y < to->y + to->height && to->y < from->y + from->height;
	bool same_columns =
		from->x < to->x + to->width && to->x < from->x + from->width;
	switch (direction) {
	case POOP_DIRECTION_LEFT:
		return same_rows && to->x + to->width == from->x;
	case POOP_DIRECTION_RIGHT:
		return same_rows && from->x + from->width == to->x;
	case POOP_DIRECTION_UP:
		return same_columns && to->y + to->height == from->y;
	case POOP_DIRECTION_DOWN:
		return same_columns && from->y + from->height == to->y;
	}
	return false;
}

bool poop_layout_focus_direction(
	struct poop_layout *layout, enum poop_direction direction) {
	struct poop_node *best = NULL;
	for (struct poop_node *leaf = first_leaf(&layout->root); leaf != NULL;
		leaf = next_leaf(&layout->root, leaf))
		if (touches(&layout->focused->rect, &leaf->rect, direction) &&
			(best == NULL || leaf->focused_at > best->focused_at))
			best = leaf;
	if (best == NULL)
		return false;
	set_focus(layout, best);
	return true;
}

bool poop_layout_split(struct poop_layout *layout, enum poop_split split) {
	if (split != POOP_SPLIT_HORIZONTAL && split != POOP_SPLIT_VERTICAL)
		return false;
	struct poop_node *leaf = layout->focused;
	if (leaf == NULL) {
		layout->root.split = split;
		return true;
	}
	if (leaf->prev == NULL && leaf->next == NULL) {
		leaf->parent->split = split;
		return true;
	}
	struct poop_node *container = calloc(1, sizeof(*container));
	if (container == NULL)
		return false;
	container->split = split;
	container->rect = leaf->rect;
	replace(leaf, container);
	leaf->share = 1;
	insert(container, NULL, leaf);
	return true;
}

// The closest one, from node upwards, with a sibling on that side.
static struct poop_node *find_border(
	struct poop_node *node, enum poop_split split, bool backwards) {
	for (; node != NULL && node->parent != NULL; node = node->parent) {
		const struct poop_node *sibling = backwards ? node->prev : node->next;
		if (node->parent->split == split && sibling != NULL)
			return node;
	}
	return NULL;
}

bool poop_layout_resize(
	struct poop_layout *layout, enum poop_direction direction, int pixels) {
	bool sideways =
		direction == POOP_DIRECTION_LEFT || direction == POOP_DIRECTION_RIGHT;
	bool backwards =
		direction == POOP_DIRECTION_LEFT || direction == POOP_DIRECTION_UP;
	enum poop_split split =
		sideways ? POOP_SPLIT_HORIZONTAL : POOP_SPLIT_VERTICAL;
	struct poop_node *node = find_border(layout->focused, split, backwards);
	if (node == NULL || pixels == 0)
		return false;
	struct poop_node *neighbor = backwards ? node->prev : node->next;
	struct poop_node *parent = node->parent;
	int length = length_along(split, &parent->rect);
	int least = length > SMALLEST_PART ? length / SMALLEST_PART : 1;
	const struct poop_node *smaller = pixels > 0 ? neighbor : node;
	int room = length_along(split, &smaller->rect) - least;
	if (room <= 0)
		return false;
	if (pixels > room)
		pixels = room;
	else if (pixels < -room)
		pixels = -room;
	// Only the border between the two moves, from one whole pixel to another.
	struct poop_node *first = backwards ? neighbor : node;
	struct poop_node *second = first->next;
	int border = second->rect.y - parent->rect.y;
	if (sideways)
		border = second->rect.x - parent->rect.x;
	border += backwards ? -pixels : pixels;
	double before = 0;
	for (const struct poop_node *child = parent->first; child != first;
		child = child->next)
		before += child->share;
	double both = first->share + second->share;
	first->share = (double)border / length - before;
	second->share = both - first->share;
	place(parent, parent->rect);
	return true;
}

size_t poop_layout_arrange(struct poop_layout *layout, struct poop_rect root,
	struct poop_window_rect *out, size_t capacity) {
	place(&layout->root, root);
	size_t count = 0;
	for (const struct poop_node *leaf = first_leaf(&layout->root); leaf != NULL;
		leaf = next_leaf(&layout->root, leaf)) {
		if (count < capacity)
			out[count] = (struct poop_window_rect){
				.window = leaf->window, .rect = leaf->rect};
		count++;
	}
	return count;
}

bool poop_layout_open(struct poop_layout *layout, poop_window window) {
	(void)layout;
	(void)window;
	return false;
}

bool poop_layout_move(
	struct poop_layout *layout, enum poop_direction direction) {
	(void)layout;
	(void)direction;
	return false;
}

bool poop_layout_push(
	struct poop_layout *layout, enum poop_direction direction, int pixels) {
	(void)layout;
	(void)direction;
	(void)pixels;
	return false;
}

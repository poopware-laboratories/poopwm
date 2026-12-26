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
	bool was_chosen; // the split, by the user, for the next window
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

static enum poop_split axis_of(enum poop_direction direction) {
	return direction == POOP_DIRECTION_LEFT || direction == POOP_DIRECTION_RIGHT
		? POOP_SPLIT_HORIZONTAL
		: POOP_SPLIT_VERTICAL;
}

static bool is_backwards(enum poop_direction direction) {
	return direction == POOP_DIRECTION_LEFT || direction == POOP_DIRECTION_UP;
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

// Like insert(), and gives node as much space as the others have on average.
static void insert_fairly(struct poop_node *parent, struct poop_node *sibling,
	struct poop_node *node) {
	size_t others = 0;
	for (const struct poop_node *child = parent->first; child != NULL;
		child = child->next)
		others++;
	node->share = others > 0 ? 1.0 / (double)others : 1.0;
	if (others > 0)
		parent->was_chosen = false;
	insert(parent, sibling, node);
	balance(parent);
}

static void move_children(struct poop_node *from, struct poop_node *to) {
	while (from->first != NULL) {
		struct poop_node *child = from->first;
		detach(child);
		insert(to, to->last, child);
	}
}

// Puts the only child of a container in its place.
static void unwrap(struct poop_node *container) {
	struct poop_node *only = container->first;
	detach(only);
	replace(container, only);
	free(container);
}

// Takes a leaf out of the tree, together with containers that are of no use
// without it. Returns the leaf beside it that had the focus last, or NULL.
static struct poop_node *take_out(
	struct poop_layout *layout, struct poop_node *leaf) {
	struct poop_node *parent = leaf->parent;
	detach(leaf);
	while (parent->first == NULL && parent != &layout->root) {
		struct poop_node *empty = parent;
		parent = empty->parent;
		detach(empty);
		free(empty);
	}
	balance(parent);
	struct poop_node *heir = last_focused(parent);
	if (parent->first == parent->last && parent != &layout->root)
		unwrap(parent);
	return heir;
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

// Copies what is below from into to, which is empty. False without memory, and
// to has a part of it then. The leaf that is wanted is also noted in found.
static bool copy_children(const struct poop_node *from, struct poop_node *to,
	const struct poop_node *wanted, struct poop_node **found) {
	for (const struct poop_node *child = from->first; child != NULL;
		child = child->next) {
		struct poop_node *copy = calloc(1, sizeof(*copy));
		if (copy == NULL)
			return false;
		*copy = *child;
		copy->first = NULL;
		copy->last = NULL;
		insert(to, to->last, copy);
		if (child == wanted)
			*found = copy;
		if (!copy_children(child, copy, wanted, found))
			return false;
	}
	return true;
}

struct poop_layout *poop_layout_copy(const struct poop_layout *layout) {
	struct poop_layout *copy = calloc(1, sizeof(*copy));
	if (copy == NULL)
		return NULL;
	*copy = *layout;
	copy->root.first = NULL;
	copy->root.last = NULL;
	copy->focused = NULL;
	if (copy_children(
			&layout->root, &copy->root, layout->focused, &copy->focused))
		return copy;
	poop_layout_destroy(copy);
	return NULL;
}

bool poop_layout_add(struct poop_layout *layout, poop_window window) {
	if (window == 0 || find_leaf(layout, window) != NULL)
		return false;
	struct poop_node *leaf = calloc(1, sizeof(*leaf));
	if (leaf == NULL)
		return false;
	leaf->window = window;
	struct poop_node *sibling = layout->focused;
	insert_fairly(
		sibling != NULL ? sibling->parent : &layout->root, sibling, leaf);
	set_focus(layout, leaf);
	return true;
}

// Where the next window goes, seen from the focused one.
static enum poop_split next_split(const struct poop_node *focused) {
	if (focused->parent->was_chosen)
		return focused->parent->split;
	if (focused->rect.width >= focused->rect.height)
		return POOP_SPLIT_HORIZONTAL;
	return POOP_SPLIT_VERTICAL;
}

bool poop_layout_open(struct poop_layout *layout, poop_window window) {
	if (window == 0 || find_leaf(layout, window) != NULL)
		return false;
	const struct poop_node *focused = layout->focused;
	if (focused == NULL)
		return poop_layout_add(layout, window);
	// Without memory for a split, it joins the others in the container.
	bool is_new = !focused->parent->was_chosen &&
		poop_layout_split(layout, next_split(focused));
	if (poop_layout_add(layout, window))
		return true;
	if (is_new) {
		focused->parent->was_chosen = false;
		if (focused->parent != &layout->root)
			unwrap(focused->parent);
	}
	return false;
}

struct poop_rect poop_layout_next_place(const struct poop_layout *layout) {
	const struct poop_node *focused = layout->focused;
	if (focused == NULL)
		return layout->root.rect;
	enum poop_split split = next_split(focused);
	struct poop_rect rect = focused->rect;
	int half = (int)(length_along(split, &rect) * 0.5 + ROUNDING);
	if (split == POOP_SPLIT_HORIZONTAL) {
		rect.x += half;
		rect.width -= half;
	} else {
		rect.y += half;
		rect.height -= half;
	}
	return rect;
}

bool poop_layout_enter(
	struct poop_layout *layout, poop_window window, enum poop_direction side) {
	struct poop_node *before = layout->focused;
	(void)poop_layout_focus_side(layout, side);
	if (!poop_layout_open(layout, window)) {
		set_focus(layout, before);
		return false;
	}
	struct poop_node *leaf = layout->focused;
	struct poop_node *parent = leaf->parent;
	if (parent->split == axis_of(side) && is_backwards(side) &&
		leaf->prev != NULL) {
		struct poop_node *sibling = leaf->prev->prev;
		detach(leaf);
		insert(parent, sibling, leaf);
		place(parent, parent->rect);
	}
	return true;
}

bool poop_layout_merge(struct poop_layout *layout, struct poop_layout *other) {
	struct poop_node *root = &other->root;
	struct poop_node *moved = root->first;
	if (moved == NULL)
		return true;
	if (moved == root->last) {
		detach(moved);
	} else {
		moved = calloc(1, sizeof(*moved));
		if (moved == NULL)
			return false;
		moved->split = root->split;
		move_children(root, moved);
	}
	insert_fairly(&layout->root, layout->root.last, moved);
	if (other->focus_count > layout->focus_count)
		layout->focus_count = other->focus_count;
	set_focus(
		layout, layout->focused != NULL ? layout->focused : other->focused);
	other->focused = NULL;
	return true;
}

bool poop_layout_remove(struct poop_layout *layout, poop_window window) {
	struct poop_node *node = find_leaf(layout, window);
	if (node == NULL)
		return false;
	bool had_focus = node == layout->focused;
	struct poop_node *heir = take_out(layout, node);
	free(node);
	if (had_focus)
		set_focus(layout, heir);
	return true;
}

poop_window poop_layout_focused(const struct poop_layout *layout) {
	return layout->focused != NULL ? layout->focused->window : 0;
}

bool poop_layout_find(const struct poop_layout *layout, poop_window window,
	struct poop_rect *place) {
	const struct poop_node *leaf = find_leaf(layout, window);
	if (window == 0 || leaf == NULL)
		return false;
	*place = leaf->rect;
	return true;
}

static bool contains(const struct poop_rect *rect, int x, int y) {
	return x >= rect->x && x < rect->x + rect->width && y >= rect->y &&
		y < rect->y + rect->height;
}

poop_window poop_layout_at(const struct poop_layout *layout, int x, int y) {
	const struct poop_node *leaf = first_leaf(&layout->root);
	while (leaf != NULL && !contains(&leaf->rect, x, y))
		leaf = next_leaf(&layout->root, leaf);
	return leaf != NULL ? leaf->window : 0;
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

// The one beside the focused leaf that had the focus last, or NULL.
static struct poop_node *find_beside(
	const struct poop_layout *layout, enum poop_direction direction) {
	struct poop_node *best = NULL;
	for (struct poop_node *leaf = first_leaf(&layout->root); leaf != NULL;
		leaf = next_leaf(&layout->root, leaf))
		if (touches(&layout->focused->rect, &leaf->rect, direction) &&
			(best == NULL || leaf->focused_at > best->focused_at))
			best = leaf;
	return best;
}

bool poop_layout_focus_direction(
	struct poop_layout *layout, enum poop_direction direction) {
	struct poop_node *best = find_beside(layout, direction);
	if (best == NULL)
		return false;
	set_focus(layout, best);
	return true;
}

// Whether the leaf reaches that side of the layout.
static bool is_at_side(const struct poop_rect *root,
	const struct poop_rect *leaf, enum poop_direction side) {
	switch (side) {
	case POOP_DIRECTION_LEFT:
		return leaf->x == root->x;
	case POOP_DIRECTION_RIGHT:
		return leaf->x + leaf->width == root->x + root->width;
	case POOP_DIRECTION_UP:
		return leaf->y == root->y;
	case POOP_DIRECTION_DOWN:
		return leaf->y + leaf->height == root->y + root->height;
	}
	return false;
}

bool poop_layout_focus_side(
	struct poop_layout *layout, enum poop_direction side) {
	const struct poop_node *root = &layout->root;
	struct poop_node *best = NULL;
	for (struct poop_node *leaf = first_leaf(root); leaf != NULL;
		leaf = next_leaf(root, leaf))
		if (is_at_side(&root->rect, &leaf->rect, side) &&
			(best == NULL || leaf->focused_at > best->focused_at))
			best = leaf;
	if (best == NULL)
		return false;
	set_focus(layout, best);
	return true;
}

// Splits the space of a leaf in that direction. spare is an empty container for
// that, which is freed if the leaf has one for itself.
static void wrap(
	struct poop_node *leaf, enum poop_split split, struct poop_node *spare) {
	if (leaf->prev == NULL && leaf->next == NULL) {
		leaf->parent->split = split;
		free(spare);
		return;
	}
	spare->split = split;
	spare->rect = leaf->rect;
	replace(leaf, spare);
	leaf->share = 1;
	insert(spare, NULL, leaf);
}

bool poop_layout_split(struct poop_layout *layout, enum poop_split split) {
	if (split != POOP_SPLIT_HORIZONTAL && split != POOP_SPLIT_VERTICAL)
		return false;
	struct poop_node *leaf = layout->focused;
	struct poop_node *alone_in = NULL;
	if (leaf == NULL)
		alone_in = &layout->root;
	else if (leaf->prev == NULL && leaf->next == NULL)
		alone_in = leaf->parent;
	if (alone_in != NULL) {
		alone_in->split = split;
		alone_in->was_chosen = true;
		return true;
	}
	struct poop_node *container = calloc(1, sizeof(*container));
	if (container == NULL)
		return false;
	container->was_chosen = true;
	wrap(leaf, split, container);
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

// Moves the border of a leaf on that side, so that it gets larger by so many
// pixels, or smaller.
static bool grow(
	struct poop_node *leaf, enum poop_direction direction, int pixels) {
	bool backwards = is_backwards(direction);
	enum poop_split split = axis_of(direction);
	struct poop_node *node = find_border(leaf, split, backwards);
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
	if (split == POOP_SPLIT_HORIZONTAL)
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

bool poop_layout_resize(
	struct poop_layout *layout, enum poop_direction direction, int pixels) {
	return grow(layout->focused, direction, pixels);
}

bool poop_layout_has_border(const struct poop_layout *layout,
	poop_window window, enum poop_direction side) {
	struct poop_node *leaf = window != 0 ? find_leaf(layout, window) : NULL;
	return find_border(leaf, axis_of(side), is_backwards(side)) != NULL;
}

bool poop_layout_set_border(struct poop_layout *layout, poop_window window,
	enum poop_direction side, int position) {
	if (!poop_layout_has_border(layout, window, side))
		return false;
	struct poop_node *leaf = find_leaf(layout, window);
	const struct poop_rect *rect = &leaf->rect;
	bool is_horizontal = axis_of(side) == POOP_SPLIT_HORIZONTAL;
	int start = is_horizontal ? rect->x : rect->y;
	if (is_backwards(side))
		return grow(leaf, side, start - position);
	return grow(
		leaf, side, position - start - length_along(axis_of(side), rect));
}

bool poop_layout_push(
	struct poop_layout *layout, enum poop_direction direction, int pixels) {
	static const enum poop_direction opposite[] = {
		[POOP_DIRECTION_LEFT] = POOP_DIRECTION_RIGHT,
		[POOP_DIRECTION_RIGHT] = POOP_DIRECTION_LEFT,
		[POOP_DIRECTION_UP] = POOP_DIRECTION_DOWN,
		[POOP_DIRECTION_DOWN] = POOP_DIRECTION_UP,
	};
	enum poop_split split = axis_of(direction);
	if (find_border(layout->focused, split, is_backwards(direction)) == NULL)
		return poop_layout_resize(layout, opposite[direction], -pixels);
	return poop_layout_resize(layout, direction, pixels);
}

// Gives the leaf all of one side of the layout. spare is an empty container for
// the others, which is freed if they don't need it.
static void take_side(struct poop_layout *layout, struct poop_node *leaf,
	enum poop_direction direction, struct poop_node *spare) {
	struct poop_node *root = &layout->root;
	enum poop_split split = axis_of(direction);
	(void)take_out(layout, leaf);
	if (root->split != split && root->first != root->last) {
		spare->split = root->split;
		spare->rect = root->rect;
		spare->share = 1;
		move_children(root, spare);
		insert(root, NULL, spare);
	} else {
		free(spare);
	}
	root->split = split;
	insert_fairly(root, is_backwards(direction) ? NULL : root->last, leaf);
}

bool poop_layout_swap(struct poop_layout *layout, poop_window window,
	struct poop_layout *other_layout, poop_window other) {
	if (window == 0 || other == 0 || window == other)
		return false;
	struct poop_node *leaf = find_leaf(layout, window);
	struct poop_node *other_leaf = find_leaf(other_layout, other);
	if (leaf == NULL || other_leaf == NULL)
		return false;
	leaf->window = other;
	other_leaf->window = window;
	if (layout != other_layout)
		return true;
	uint64_t focused_at = leaf->focused_at;
	leaf->focused_at = other_leaf->focused_at;
	other_leaf->focused_at = focused_at;
	if (layout->focused == leaf)
		layout->focused = other_leaf;
	else if (layout->focused == other_leaf)
		layout->focused = leaf;
	return true;
}

bool poop_layout_put_beside(struct poop_layout *layout, poop_window window,
	poop_window other, enum poop_direction side) {
	if (window == 0 || other == 0 || window == other)
		return false;
	struct poop_node *target = find_leaf(layout, other);
	struct poop_node *leaf = find_leaf(layout, window);
	bool is_new = leaf == NULL;
	struct poop_node *spare = target != NULL ? calloc(1, sizeof(*spare)) : NULL;
	if (spare == NULL)
		return false;
	if (is_new) {
		leaf = calloc(1, sizeof(*leaf));
		if (leaf == NULL) {
			free(spare);
			return false;
		}
		leaf->window = window;
	} else {
		(void)take_out(layout, leaf);
	}
	wrap(target, axis_of(side), spare);
	insert_fairly(target->parent, is_backwards(side) ? NULL : target, leaf);
	set_focus(layout, leaf);
	return true;
}

bool poop_layout_move(
	struct poop_layout *layout, enum poop_direction direction) {
	struct poop_node *leaf = layout->focused;
	if (leaf == NULL)
		return false;
	const struct poop_node *other = find_beside(layout, direction);
	if (other != NULL)
		return poop_layout_swap(layout, leaf->window, layout, other->window);
	enum poop_split across = axis_of(direction) == POOP_SPLIT_HORIZONTAL
		? POOP_SPLIT_VERTICAL
		: POOP_SPLIT_HORIZONTAL;
	if (length_along(across, &leaf->rect) ==
		length_along(across, &layout->root.rect))
		return false; // it has all of that side
	struct poop_node *spare = calloc(1, sizeof(*spare));
	if (spare == NULL)
		return false;
	take_side(layout, leaf, direction, spare);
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

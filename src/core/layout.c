#include "poopwm/core/layout.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>

// No child of a container may shrink below this share of its parent.
static const float MIN_WEIGHT = 0.05f;

struct poop_node {
	struct poop_node *parent;
	struct poop_node *first; // NULL for a leaf
	struct poop_node *last;
	struct poop_node *prev;
	struct poop_node *next;
	enum poop_split split; // for a container
	float weight;
	poop_window window; // 0 for a container
};

struct poop_layout {
	struct poop_node *root; // NULL when empty
	struct poop_node *focused; // a leaf, or NULL
	enum poop_split default_split;
	struct poop_rect arranged;
	bool has_arranged;
};

static struct poop_node *new_leaf(poop_window window) {
	struct poop_node *node = calloc(1, sizeof(*node));
	if (node == NULL)
		return NULL;
	node->window = window;
	node->weight = 1.0f;
	return node;
}

static struct poop_node *new_container(enum poop_split split) {
	struct poop_node *node = calloc(1, sizeof(*node));
	if (node == NULL)
		return NULL;
	node->split = split;
	node->weight = 1.0f;
	return node;
}

// Removes node from its parent, leaving the rest of the tree alone.
static void detach(struct poop_node *node) {
	struct poop_node *parent = node->parent;
	if (node->prev != NULL)
		node->prev->next = node->next;
	else
		parent->first = node->next;
	if (node->next != NULL)
		node->next->prev = node->prev;
	else
		parent->last = node->prev;
	node->parent = NULL;
	node->prev = NULL;
	node->next = NULL;
}

static void insert_after(struct poop_node *sibling, struct poop_node *node) {
	struct poop_node *parent = sibling->parent;
	node->parent = parent;
	node->prev = sibling;
	node->next = sibling->next;
	if (sibling->next != NULL)
		sibling->next->prev = node;
	else
		parent->last = node;
	sibling->next = node;
}

// Puts new_node where old_node was, and leaves old_node on its own.
static void replace_child(struct poop_node *parent, struct poop_node *old_node,
	struct poop_node *new_node) {
	new_node->parent = parent;
	new_node->prev = old_node->prev;
	new_node->next = old_node->next;
	if (old_node->prev != NULL)
		old_node->prev->next = new_node;
	else
		parent->first = new_node;
	if (old_node->next != NULL)
		old_node->next->prev = new_node;
	else
		parent->last = new_node;
	old_node->parent = NULL;
	old_node->prev = NULL;
	old_node->next = NULL;
}

static struct poop_node *first_leaf(struct poop_node *node) {
	while (node != NULL && node->window == 0)
		node = node->first;
	return node;
}

static struct poop_node *last_leaf(struct poop_node *node) {
	while (node != NULL && node->window == 0)
		node = node->last;
	return node;
}

static struct poop_node *next_leaf(struct poop_node *node) {
	while (node != NULL) {
		if (node->next != NULL)
			return first_leaf(node->next);
		node = node->parent;
	}
	return NULL;
}

static struct poop_node *previous_leaf(struct poop_node *node) {
	while (node != NULL) {
		if (node->prev != NULL)
			return last_leaf(node->prev);
		node = node->parent;
	}
	return NULL;
}

static size_t count_leaves(const struct poop_node *node) {
	if (node == NULL)
		return 0;
	if (node->window != 0)
		return 1;
	size_t count = 0;
	for (const struct poop_node *child = node->first; child != NULL;
		child = child->next)
		count += count_leaves(child);
	return count;
}

static struct poop_node *find_leaf(struct poop_node *node, poop_window window) {
	if (node == NULL)
		return NULL;
	if (node->window != 0)
		return node->window == window ? node : NULL;
	for (struct poop_node *child = node->first; child != NULL;
		child = child->next) {
		struct poop_node *found = find_leaf(child, window);
		if (found != NULL)
			return found;
	}
	return NULL;
}

static void destroy_node(struct poop_node *node) {
	if (node == NULL)
		return;
	struct poop_node *child = node->first;
	while (child != NULL) {
		struct poop_node *next = child->next;
		destroy_node(child);
		child = next;
	}
	free(node);
}

struct poop_layout *poop_layout_create(void) {
	struct poop_layout *layout = calloc(1, sizeof(*layout));
	if (layout == NULL)
		return NULL;
	layout->default_split = POOP_SPLIT_HORIZONTAL;
	return layout;
}

void poop_layout_destroy(struct poop_layout *layout) {
	if (layout == NULL)
		return;
	destroy_node(layout->root);
	free(layout);
}

bool poop_layout_add(struct poop_layout *layout, poop_window window) {
	if (window == 0 || find_leaf(layout->root, window) != NULL)
		return false;
	struct poop_node *leaf = new_leaf(window);
	if (leaf == NULL)
		return false;
	if (layout->root == NULL) {
		layout->root = leaf;
		layout->focused = leaf;
		layout->has_arranged = false;
		return true;
	}
	struct poop_node *target = layout->focused;
	if (target == NULL || target->window == 0) {
		free(leaf);
		return false;
	}
	if (target->parent != NULL) {
		// The new window takes half of the focused window's space.
		leaf->weight = target->weight / 2.0f;
		target->weight -= leaf->weight;
		insert_after(target, leaf);
	} else {
		struct poop_node *container = new_container(layout->default_split);
		if (container == NULL) {
			free(leaf);
			return false;
		}
		container->first = target;
		container->last = leaf;
		target->parent = container;
		target->prev = NULL;
		target->next = leaf;
		target->weight = 1.0f;
		leaf->parent = container;
		leaf->prev = target;
		leaf->next = NULL;
		layout->root = container;
	}
	layout->focused = leaf;
	layout->has_arranged = false;
	return true;
}

bool poop_layout_remove(struct poop_layout *layout, poop_window window) {
	struct poop_node *leaf = find_leaf(layout->root, window);
	if (leaf == NULL)
		return false;
	struct poop_node *next = next_leaf(leaf);
	if (next == NULL)
		next = previous_leaf(leaf);
	if (layout->focused == leaf)
		layout->focused = next;
	struct poop_node *parent = leaf->parent;
	if (parent == NULL) {
		layout->root = NULL;
		layout->focused = NULL;
		free(leaf);
		layout->has_arranged = false;
		return true;
	}
	detach(leaf);
	free(leaf);
	while (parent != NULL) {
		struct poop_node *grand = parent->parent;
		if (parent->first == NULL) {
			if (grand == NULL)
				layout->root = NULL;
			else
				detach(parent);
			free(parent);
			parent = grand;
			continue;
		}
		if (parent->first == parent->last) {
			struct poop_node *only = parent->first;
			if (grand == NULL) {
				layout->root = only;
				only->parent = NULL;
				only->prev = NULL;
				only->next = NULL;
			} else {
				replace_child(grand, parent, only);
			}
			only->weight = parent->weight;
			free(parent);
			parent = grand;
			continue;
		}
		break;
	}
	layout->has_arranged = false;
	return true;
}

poop_window poop_layout_focused(const struct poop_layout *layout) {
	return layout->focused != NULL ? layout->focused->window : 0;
}

size_t poop_layout_count(const struct poop_layout *layout) {
	return count_leaves(layout->root);
}

bool poop_layout_focus(struct poop_layout *layout, poop_window window) {
	struct poop_node *leaf = find_leaf(layout->root, window);
	if (leaf == NULL)
		return false;
	layout->focused = leaf;
	return true;
}

bool poop_layout_focus_next(struct poop_layout *layout, bool previous) {
	if (layout->root == NULL)
		return false;
	struct poop_node *leaf =
		previous ? previous_leaf(layout->focused) : next_leaf(layout->focused);
	if (leaf == NULL)
		leaf = previous ? last_leaf(layout->root) : first_leaf(layout->root);
	if (leaf == NULL)
		return false;
	layout->focused = leaf;
	return true;
}

bool poop_layout_split(struct poop_layout *layout, enum poop_split split) {
	if (split != POOP_SPLIT_HORIZONTAL && split != POOP_SPLIT_VERTICAL)
		return false;
	if (layout->focused == NULL) {
		layout->default_split = split;
		return true;
	}
	struct poop_node *leaf = layout->focused;
	struct poop_node *container = new_container(split);
	if (container == NULL)
		return false;
	container->weight = leaf->weight;
	if (leaf->parent == NULL) {
		layout->root = container;
		container->parent = NULL;
	} else {
		replace_child(leaf->parent, leaf, container);
	}
	container->first = leaf;
	container->last = leaf;
	leaf->parent = container;
	leaf->prev = NULL;
	leaf->next = NULL;
	leaf->weight = 1.0f;
	layout->has_arranged = false;
	return true;
}

// The offset and size of child inside parent along its orientation. The last
// child takes the remainder, so the children always fill the parent.
static void child_place(const struct poop_node *parent,
	const struct poop_node *child, int length, int *offset, int *size) {
	float total = 0.0f;
	for (const struct poop_node *each = parent->first; each != NULL;
		each = each->next)
		total += each->weight;
	if (total <= 0.0f)
		total = 1.0f;
	int at = 0;
	for (const struct poop_node *each = parent->first; each != NULL;
		each = each->next) {
		int extent = each->next == NULL
			? length - at
			: (int)((float)length * each->weight / total);
		if (each == child) {
			*offset = at;
			*size = extent;
			return;
		}
		at += extent;
	}
	*offset = 0;
	*size = 0;
}

static void arrange_node(struct poop_node *node, struct poop_rect rect,
	struct poop_window_rect *out, size_t capacity, size_t *index) {
	if (node->window != 0) {
		if (*index < capacity) {
			out[*index].window = node->window;
			out[*index].rect = rect;
		}
		(*index)++;
		return;
	}
	int length =
		node->split == POOP_SPLIT_HORIZONTAL ? rect.width : rect.height;
	for (struct poop_node *child = node->first; child != NULL;
		child = child->next) {
		int offset = 0;
		int size = 0;
		child_place(node, child, length, &offset, &size);
		struct poop_rect child_rect = rect;
		if (node->split == POOP_SPLIT_HORIZONTAL) {
			child_rect.x = rect.x + offset;
			child_rect.width = size;
		} else {
			child_rect.y = rect.y + offset;
			child_rect.height = size;
		}
		arrange_node(child, child_rect, out, capacity, index);
	}
}

size_t poop_layout_arrange(struct poop_layout *layout, struct poop_rect root,
	struct poop_window_rect *out, size_t capacity) {
	layout->arranged = root;
	layout->has_arranged = true;
	size_t index = 0;
	if (layout->root != NULL)
		arrange_node(layout->root, root, out, capacity, &index);
	return index;
}

// The rectangle of a node inside the last arrangement.
static bool node_rect(const struct poop_layout *layout,
	const struct poop_node *node, struct poop_rect *out) {
	if (!layout->has_arranged || node == NULL)
		return false;
	if (node == layout->root) {
		*out = layout->arranged;
		return true;
	}
	if (node->parent == NULL)
		return false;
	struct poop_rect parent;
	if (!node_rect(layout, node->parent, &parent))
		return false;
	int length = parent.height;
	if (node->parent->split == POOP_SPLIT_HORIZONTAL)
		length = parent.width;
	int offset = 0;
	int size = 0;
	child_place(node->parent, node, length, &offset, &size);
	*out = parent;
	if (node->parent->split == POOP_SPLIT_HORIZONTAL) {
		out->x = parent.x + offset;
		out->width = size;
	} else {
		out->y = parent.y + offset;
		out->height = size;
	}
	return true;
}

static int smallest(int first, int second) {
	return first < second ? first : second;
}

static int largest(int first, int second) {
	return first > second ? first : second;
}

static bool overlaps(
	int first_start, int first_end, int second_start, int second_end) {
	return first_start < second_end && second_start < first_end;
}

static int overlap_length(enum poop_direction direction,
	const struct poop_rect *from, const struct poop_rect *to) {
	bool sideways =
		direction == POOP_DIRECTION_LEFT || direction == POOP_DIRECTION_RIGHT;
	int start = 0;
	int end = 0;
	if (sideways) {
		start = largest(from->y, to->y);
		end = smallest(from->y + from->height, to->y + to->height);
	} else {
		start = largest(from->x, to->x);
		end = smallest(from->x + from->width, to->x + to->width);
	}
	return end > start ? end - start : 0;
}

static bool is_in_direction(enum poop_direction direction,
	const struct poop_rect *from, const struct poop_rect *to) {
	switch (direction) {
	case POOP_DIRECTION_LEFT:
		return to->x + to->width <= from->x &&
			overlaps(
				from->y, from->y + from->height, to->y, to->y + to->height);
	case POOP_DIRECTION_RIGHT:
		return to->x >= from->x + from->width &&
			overlaps(
				from->y, from->y + from->height, to->y, to->y + to->height);
	case POOP_DIRECTION_UP:
		return to->y + to->height <= from->y &&
			overlaps(from->x, from->x + from->width, to->x, to->x + to->width);
	case POOP_DIRECTION_DOWN:
		return to->y >= from->y + from->height &&
			overlaps(from->x, from->x + from->width, to->x, to->x + to->width);
	}
	return false;
}

static int distance(enum poop_direction direction, const struct poop_rect *from,
	const struct poop_rect *to) {
	switch (direction) {
	case POOP_DIRECTION_LEFT:
		return from->x - (to->x + to->width);
	case POOP_DIRECTION_RIGHT:
		return to->x - (from->x + from->width);
	case POOP_DIRECTION_UP:
		return from->y - (to->y + to->height);
	case POOP_DIRECTION_DOWN:
		return to->y - (from->y + from->height);
	}
	return 0;
}

static void find_in_direction(const struct poop_layout *layout,
	struct poop_node *node, const struct poop_rect *from,
	enum poop_direction direction, struct poop_node **best, int *best_distance,
	int *best_overlap) {
	if (node->window != 0) {
		if (node == layout->focused)
			return;
		struct poop_rect to;
		if (!node_rect(layout, node, &to) ||
			!is_in_direction(direction, from, &to))
			return;
		int away = distance(direction, from, &to);
		int along = overlap_length(direction, from, &to);
		if (*best == NULL || away < *best_distance ||
			(away == *best_distance && along > *best_overlap)) {
			*best = node;
			*best_distance = away;
			*best_overlap = along;
		}
		return;
	}
	for (struct poop_node *child = node->first; child != NULL;
		child = child->next)
		find_in_direction(
			layout, child, from, direction, best, best_distance, best_overlap);
}

static bool is_direction(enum poop_direction direction) {
	return direction == POOP_DIRECTION_LEFT ||
		direction == POOP_DIRECTION_RIGHT || direction == POOP_DIRECTION_UP ||
		direction == POOP_DIRECTION_DOWN;
}

bool poop_layout_focus_direction(
	struct poop_layout *layout, enum poop_direction direction) {
	if (layout->focused == NULL || !is_direction(direction))
		return false;
	struct poop_rect from;
	if (!node_rect(layout, layout->focused, &from))
		return false;
	struct poop_node *best = NULL;
	int best_distance = 0;
	int best_overlap = 0;
	find_in_direction(layout, layout->root, &from, direction, &best,
		&best_distance, &best_overlap);
	if (best == NULL)
		return false;
	layout->focused = best;
	return true;
}

bool poop_layout_resize(
	struct poop_layout *layout, enum poop_direction direction, int pixels) {
	if (pixels == 0 || !is_direction(direction) || layout->focused == NULL)
		return false;
	enum poop_split wanted =
		direction == POOP_DIRECTION_LEFT || direction == POOP_DIRECTION_RIGHT
		? POOP_SPLIT_HORIZONTAL
		: POOP_SPLIT_VERTICAL;
	bool backwards =
		direction == POOP_DIRECTION_LEFT || direction == POOP_DIRECTION_UP;
	struct poop_node *child = layout->focused;
	for (struct poop_node *parent = child->parent; parent != NULL;
		parent = parent->parent) {
		if (parent->split != wanted) {
			child = parent;
			continue;
		}
		struct poop_node *neighbor = backwards ? child->prev : child->next;
		if (neighbor == NULL) {
			child = parent;
			continue;
		}
		struct poop_rect parent_rect;
		if (!node_rect(layout, parent, &parent_rect))
			return false;
		int length = parent_rect.height;
		if (wanted == POOP_SPLIT_HORIZONTAL)
			length = parent_rect.width;
		if (length <= 0)
			return false;
		float total = 0.0f;
		for (struct poop_node *each = parent->first; each != NULL;
			each = each->next)
			total += each->weight;
		if (total <= 0.0f)
			return false;
		float delta = (float)pixels * total / (float)length;
		if (delta > 0.0f) {
			float room = neighbor->weight - MIN_WEIGHT;
			if (room <= 0.0f)
				return false;
			if (delta > room)
				delta = room;
			neighbor->weight -= delta;
			child->weight += delta;
		} else {
			float room = child->weight - MIN_WEIGHT;
			if (room <= 0.0f)
				return false;
			delta = -delta;
			if (delta > room)
				delta = room;
			child->weight -= delta;
			neighbor->weight += delta;
		}
		return true;
	}
	return false;
}

#ifndef POOPWM_CORE_LAYOUT_H
#define POOPWM_CORE_LAYOUT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// A window in the layout. Zero is no window.
typedef uint64_t poop_window;

// How a container places its children.
enum poop_split {
	POOP_SPLIT_HORIZONTAL, // left to right
	POOP_SPLIT_VERTICAL, // top to bottom
};

// Where focus or a resize goes.
enum poop_direction {
	POOP_DIRECTION_LEFT,
	POOP_DIRECTION_RIGHT,
	POOP_DIRECTION_UP,
	POOP_DIRECTION_DOWN,
};

struct poop_rect {
	int x;
	int y;
	int width;
	int height;
};

struct poop_window_rect {
	poop_window window;
	struct poop_rect rect;
};

// An i3-like tree of windows. A leaf holds one window. A container splits its
// space between its children, horizontally or vertically. The layout owns its
// nodes, not the windows.
struct poop_layout;

// Creates an empty layout. NULL on failure.
struct poop_layout *poop_layout_create(void);

// Frees the layout and its nodes. NULL is allowed.
void poop_layout_destroy(struct poop_layout *layout);

// Adds window next to the focused one, or as the root when the layout is
// empty. The new window gets the focus. A window that is already there is
// refused. False on failure, and the layout is unchanged.
bool poop_layout_add(struct poop_layout *layout, poop_window window);

// Removes window, collapses containers that are left with one child, and gives
// the focus to the next window, or the previous one. False if it is not there.
bool poop_layout_remove(struct poop_layout *layout, poop_window window);

// The focused window, or 0 when the layout is empty.
poop_window poop_layout_focused(const struct poop_layout *layout);

// How many windows the layout holds.
size_t poop_layout_count(const struct poop_layout *layout);

// Gives the focus to window. False if it is not there.
bool poop_layout_focus(struct poop_layout *layout, poop_window window);

// Gives the focus to the next or previous window in tree order, wrapping
// around. False when the layout is empty.
bool poop_layout_focus_next(struct poop_layout *layout, bool previous);

// Gives the focus to the nearest window in that direction, by the rectangles
// of the last arrangement. False if there is none or nothing was arranged.
bool poop_layout_focus_direction(
	struct poop_layout *layout, enum poop_direction direction);

// Wraps the focused window in a container with that orientation, so that the
// next window joins it there. On an empty layout it sets the orientation of
// the first container. False for an unknown orientation.
bool poop_layout_split(struct poop_layout *layout, enum poop_split split);

// Moves pixels of space between the focused window and its neighbor in that
// direction. Positive pixels grow the focused window. False when there is no
// neighbor in that direction or nothing was arranged.
bool poop_layout_resize(
	struct poop_layout *layout, enum poop_direction direction, int pixels);

// Fills out with the rectangle of each window inside root, in tree order, and
// returns how many windows there are. Writes at most capacity entries.
// Remembers root for directional focus and resize.
size_t poop_layout_arrange(struct poop_layout *layout, struct poop_rect root,
	struct poop_window_rect *out, size_t capacity);

#endif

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

// The same windows in the same places, to try something out. NULL without
// memory.
struct poop_layout *poop_layout_copy(const struct poop_layout *layout);

// Frees the layout and its nodes. NULL is allowed.
void poop_layout_destroy(struct poop_layout *layout);

// Adds window after the focused one, in the same container, and gives it the
// focus. It gets as much space as the others there have on average, and they
// keep their proportions. A window that is already there is refused. False on
// failure, and the layout is unchanged.
bool poop_layout_add(struct poop_layout *layout, poop_window window);

// Adds a window like poop_layout_add(), but it takes half of the focused one:
// beside that if it is wide, below it if it is tall. After a
// poop_layout_split(), it goes where that says, once. When it closes, the
// others are as before. If memory is short, it may only join the container.
bool poop_layout_open(struct poop_layout *layout, poop_window window);

// Where poop_layout_open() would put a window now.
struct poop_rect poop_layout_next_place(const struct poop_layout *layout);

// Like poop_layout_open(), for a window that comes from that side: it takes the
// outer half of a window there. False on failure, and the layout is unchanged.
bool poop_layout_enter(
	struct poop_layout *layout, poop_window window, enum poop_direction side);

// Moves all windows of other here, in the arrangement that they have. Together
// they get as much space as the others at the top have on average. The focus
// stays where it is, unless this layout is empty. False without memory, and
// both are unchanged.
bool poop_layout_merge(struct poop_layout *layout, struct poop_layout *other);

// Removes window. The others in its container get its space, in proportion to
// theirs, and the one that had the focus last gets it back. A container that is
// left with one child goes too. False if window is not there.
bool poop_layout_remove(struct poop_layout *layout, poop_window window);

// The focused window, or 0 when the layout is empty.
poop_window poop_layout_focused(const struct poop_layout *layout);

// Where window is. False if it is not there.
bool poop_layout_find(const struct poop_layout *layout, poop_window window,
	struct poop_rect *place);

// The window at this point, or 0.
poop_window poop_layout_at(const struct poop_layout *layout, int x, int y);

// How many windows the layout holds.
size_t poop_layout_count(const struct poop_layout *layout);

// Gives the focus to window. False if it is not there.
bool poop_layout_focus(struct poop_layout *layout, poop_window window);

// Gives the focus to the next or previous window in tree order, wrapping
// around. False when the layout is empty.
bool poop_layout_focus_next(struct poop_layout *layout, bool previous);

// Gives the focus to the window beside the focused one in that direction. Of
// several, it is the one that had the focus last. False if there is none or
// nothing was arranged.
bool poop_layout_focus_direction(
	struct poop_layout *layout, enum poop_direction direction);

// Gives the focus to a window at that side of the layout. Of several, it is the
// one that had the focus last. False when the layout is empty.
bool poop_layout_focus_side(
	struct poop_layout *layout, enum poop_direction side);

// Wraps the focused window in a container with that orientation, so that the
// next window joins it there. If it is alone in its container already, or the
// layout is empty, this turns the container instead. False for an unknown
// orientation or without memory, and the layout is unchanged.
bool poop_layout_split(struct poop_layout *layout, enum poop_split split);

// Moves the focused window in that direction. It changes places with the one
// that would get the focus there. If there is none, it takes all of that side.
// False if it has that already, nothing was arranged, or without memory, and
// the layout is unchanged.
bool poop_layout_move(
	struct poop_layout *layout, enum poop_direction direction);

// Puts window on that side of other, where it takes half of the space and gets
// the focus. It may be new here, or come from another place in this layout.
// False if other is not there or the same, or without memory, and the layout is
// unchanged.
bool poop_layout_put_beside(struct poop_layout *layout, poop_window window,
	poop_window other, enum poop_direction side);

// Lets two windows trade places, also between two layouts. In the same one, the
// focus goes along. False if one is not there, or both are the same.
bool poop_layout_swap(struct poop_layout *layout, poop_window window,
	struct poop_layout *other_layout, poop_window other);

// Whether there is another window beyond that side of this one, so that the
// border between them can move.
bool poop_layout_has_border(const struct poop_layout *layout,
	poop_window window, enum poop_direction side);

// Moves this border there, or as close as poop_layout_resize() could. False if
// there is none, or it is there already.
bool poop_layout_set_border(struct poop_layout *layout, poop_window window,
	enum poop_direction side, int position);

// Moves the border of the focused window in that direction by so many pixels.
// Positive ones make the window larger. Neither side gets smaller than a
// twentieth of the container. False if the border can't move, or nothing was
// arranged.
bool poop_layout_resize(
	struct poop_layout *layout, enum poop_direction direction, int pixels);

// Pushes a border of the focused window in that direction, for a user with four
// keys: the border on that side, or the opposite one if that side is an edge of
// the layout. False as for a resize.
bool poop_layout_push(
	struct poop_layout *layout, enum poop_direction direction, int pixels);

// Fills out with the rectangle of each window inside root, in tree order, and
// returns how many windows there are. They leave no gaps. Writes at most
// capacity entries. Remembers root for directional focus and resize.
size_t poop_layout_arrange(struct poop_layout *layout, struct poop_rect root,
	struct poop_window_rect *out, size_t capacity);

#endif

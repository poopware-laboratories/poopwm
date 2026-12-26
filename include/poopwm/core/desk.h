#ifndef POOPWM_CORE_DESK_H
#define POOPWM_CORE_DESK_H

#include "poopwm/core/layout.h"
#include "poopwm/core/pull.h"

#include <stdbool.h>
#include <stdint.h>

// A monitor, as the caller numbers them. Zero is no monitor.
typedef uint64_t poop_monitor;

// Each monitor has this many workspaces. Their numbers begin with 1.
#define POOP_WORKSPACES 9

// One workspace of one monitor.
struct poop_workspace {
	poop_monitor monitor;
	int number;
};

// Where windows are on all monitors together, and which one has the focus. Each
// monitor shows one of its workspaces, and hides the windows on the others.
// Each of those has a layout of its own. Without any monitor, windows wait for
// the next one.
//
// Some windows float above the layout of their monitor, such as dialogs. They
// have a size of their own, but never leave the monitor.
//
// One window on each workspace can be fullscreen, a tile or one that floats. It
// covers all others there but its own dialogs, and keeps its place among them
// for later. The focus never goes to a covered window, nor to a hidden one.
struct poop_desk;

// Creates a desk without monitors. NULL on failure.
struct poop_desk *poop_desk_create(void);

// NULL is allowed.
void poop_desk_destroy(struct poop_desk *desk);

// Says where a monitor is now. A new one gets the windows that wait. False if
// memory is short. No window goes to that monitor then.
bool poop_desk_set_monitor(
	struct poop_desk *desk, poop_monitor monitor, struct poop_rect place);

// Forgets a monitor. Its windows go to the closest one, to the workspaces with
// the same numbers. If it had the focus, the workspace that it has shown is
// also shown there, unless a window is fullscreen. If there is no other
// monitor, or memory is short, windows wait.
void poop_desk_remove_monitor(struct poop_desk *desk, poop_monitor monitor);

// Adds a window on the monitor with the focus, like poop_layout_open(). It gets
// the focus, unless a fullscreen one covers it.
bool poop_desk_open(struct poop_desk *desk, poop_window window);

// Adds a window that floats in this size over the middle of its owner, or of
// the monitor with the focus if the owner is not on any. When its owner gets
// the focus, it stays above that. It gets the focus as in poop_desk_open(), but
// not if its owner is on a hidden workspace. False for the same reasons.
bool poop_desk_open_floating(struct poop_desk *desk, poop_window window,
	poop_window owner, int width, int height);

// Where poop_desk_open() would put a window now. Without a monitor, that is
// empty.
struct poop_rect poop_desk_next_place(const struct poop_desk *desk);

// The same three for a workspace that the user may have left since. The window
// opens there, but the focus stays where the user is. If its monitor is gone,
// they do what those above do.
bool poop_desk_open_on(
	struct poop_desk *desk, poop_window window, struct poop_workspace where);
bool poop_desk_open_floating_on(struct poop_desk *desk, poop_window window,
	struct poop_workspace where, int width, int height);
struct poop_rect poop_desk_next_place_on(
	const struct poop_desk *desk, struct poop_workspace where);

// The workspace where the user is. Its monitor is 0 if there is none.
struct poop_workspace poop_desk_workspace(const struct poop_desk *desk);

// The workspace where a window is. False if it is not there, or waits for a
// monitor.
bool poop_desk_find_workspace(const struct poop_desk *desk, poop_window window,
	struct poop_workspace *workspace);

// Forgets a window. If one that floats had the focus, that goes back to where
// it was before on this monitor. False if the window is not there.
bool poop_desk_close(struct poop_desk *desk, poop_window window);

// Where a window is, even if a fullscreen one covers it or its workspace is
// hidden. False if it is not there, or waits for a monitor.
bool poop_desk_find(
	const struct poop_desk *desk, poop_window window, struct poop_rect *place);

// Whether it is on a workspace that a monitor shows, and no fullscreen window
// covers it.
bool poop_desk_is_visible(const struct poop_desk *desk, poop_window window);

// Lets a window cover its monitor instead of the one that did before, or no
// longer. If that covers the window with the focus, this one gets it, or its
// dialog that had it later. False if it is not there, or without memory if it
// is a dialog of one from another monitor.
bool poop_desk_set_fullscreen(
	struct poop_desk *desk, poop_window window, bool is_fullscreen);

// Lets a window cover this monitor, on the workspace that is shown there, or on
// its own if that is one of this monitor. Its dialogs come along, and so does
// the focus if one of them has it. When it covers the monitor no longer, it
// goes back to where it was, or a dialog to its window. Meanwhile, the others
// there use its space. If they have changed, it goes next to one that was
// beside it. It stays if its workspace is gone, or if the user has moved it
// since. False if there is no such window or monitor, and nothing changes, or
// without memory, and it is where it goes back to.
bool poop_desk_cover_monitor(
	struct poop_desk *desk, poop_window window, poop_monitor monitor);

bool poop_desk_is_fullscreen(const struct poop_desk *desk, poop_window window);

// The fullscreen window that this monitor shows now. 0 if there is none, or no
// such monitor.
poop_window poop_desk_covering(
	const struct poop_desk *desk, poop_monitor monitor);

// Whether it would take the focus from another window if it became fullscreen,
// because it would cover that.
bool poop_desk_takes_focus(const struct poop_desk *desk, poop_window window);

// The same for poop_desk_cover_monitor().
bool poop_desk_takes_focus_on(
	const struct poop_desk *desk, poop_window window, poop_monitor monitor);

// Whether it is a floating window.
bool poop_desk_floats(const struct poop_desk *desk, poop_window window);

// The floating window above this one, or the lowest one if window is 0. 0 if
// there is none. They come monitor by monitor.
poop_window poop_desk_next_floating(
	const struct poop_desk *desk, poop_window window);

// Lets the focused window float, or puts it back into the layout. False if
// there is none, without a monitor or without memory, or if a window there is
// fullscreen, and nothing has changed.
bool poop_desk_toggle_floating(struct poop_desk *desk);

// Gives a floating window another size. These sides move, as in poop_pull().
// Without any, those are the right and the lower one. The others stay, unless
// the window would leave the monitor. False if it does not float, or is
// fullscreen.
bool poop_desk_resize(struct poop_desk *desk, poop_window window,
	unsigned sides, int width, int height);

// The mouse takes hold of a window at this point, until poop_desk_let_go() or
// poop_desk_drop(). That also ends when the window closes, becomes fullscreen,
// or begins or ends to float. One that floats follows the mouse. A tile stays
// where it is until it is dropped. False if this is not possible now.
bool poop_desk_hold(struct poop_desk *desk, poop_window window, int x, int y);

// The same, but only these sides of the window follow, as in poop_pull(). For a
// tile, these are borders between it and others, and there are no limits. That
// also ends when the window goes to another monitor. False without any side, or
// if one of them can't move.
bool poop_desk_hold_sides(struct poop_desk *desk, poop_window window,
	unsigned sides, const struct poop_limits *limits, int x, int y);

// The mouse is at this point now, on this monitor. A window that follows it
// does not leave that, and ends what is fullscreen there.
void poop_desk_drag(struct poop_desk *desk, poop_monitor monitor, int x, int y);

// The sides that the user means with a point in this window. Those of a tile
// are borders that can move: if there is none on a side, it is the opposite
// one, as in poop_layout_push(). 0 if none can move.
unsigned poop_desk_sides_at(
	const struct poop_desk *desk, poop_window window, int x, int y);

// Where the tile that the mouse holds would go now, for poop_desk_drop(). False
// if it would stay as it is.
bool poop_desk_preview(const struct poop_desk *desk, struct poop_rect *place);

// The mouse lets go of the window here. Near a side of another tile, a tile
// goes there and takes half of the space. In the middle, both trade places. It
// can also have an empty monitor. What is fullscreen there ends. Without
// memory, it stays where it is.
void poop_desk_drop(struct poop_desk *desk);

// The mouse lets go of the window, and a tile stays where it is.
void poop_desk_let_go(struct poop_desk *desk);

// The window that follows the mouse, or 0.
poop_window poop_desk_held(const struct poop_desk *desk);

// The window with the focus. 0 if the monitor with the focus is empty.
poop_window poop_desk_focused(const struct poop_desk *desk);

// Gives the focus to a window, and to its monitor, which shows its workspace.
// If a fullscreen one covers it, that ends. False if it is not there, or waits
// for a monitor.
bool poop_desk_focus(struct poop_desk *desk, poop_window window);

// Gives the focus to a monitor, and to the window there that had it last.
// False if there is no such monitor.
bool poop_desk_focus_monitor(struct poop_desk *desk, poop_monitor monitor);

// Shows this workspace on the monitor with the focus, which goes to the window
// that had it there last. One that floats and that the mouse moves comes along.
// A tile can be dropped there. False without a monitor or memory, or if there
// is no such number, and nothing has changed.
bool poop_desk_show_workspace(struct poop_desk *desk, int number);

// Sends the focused window to this workspace of its monitor, like a new one. If
// it is a dialog, the window that it belongs to goes along, and all dialogs of
// that. The monitor still shows the same workspace, and the focus goes to the
// next window there. One that is fullscreen stays so, and one that is so there
// already still covers the others. False if there is no window, if it is there
// already, or as in poop_desk_show_workspace(), and nothing has changed.
bool poop_desk_send_to_workspace(struct poop_desk *desk, int number);

// Moves the focus from the floating windows of a monitor to the others, or
// back, to the one that had it last. If one is fullscreen, it goes from its
// dialogs to that one, or back. False if there is none.
bool poop_desk_switch_focus(struct poop_desk *desk);

// Moves the focus in that direction, also to the next monitor, even if that is
// empty. From a floating window, it goes to the closest one of those first, and
// from a fullscreen one only to the next monitor.
// False if there is nothing.
bool poop_desk_focus_direction(
	struct poop_desk *desk, enum poop_direction direction);

// Moves the focused window in that direction, like poop_layout_move(), or by so
// many pixels if it floats. If it is at that side already, it goes to the next
// monitor, and no fullscreen one covers it there. One that is fullscreen itself
// stays so. False if there is none, or without memory, and nothing has changed.
bool poop_desk_move(
	struct poop_desk *desk, enum poop_direction direction, int pixels);

// Pushes a border of the focused window, like poop_layout_push(). If it floats,
// that is the right or the lower one. It gets no smaller than a twentieth of
// the monitor, and no larger than that. False if it is fullscreen.
bool poop_desk_push(
	struct poop_desk *desk, enum poop_direction direction, int pixels);

// Chooses where the next window goes, like poop_layout_split(). False if the
// focused window floats, or one there is fullscreen.
bool poop_desk_split(struct poop_desk *desk, enum poop_split split);

#endif

#include "poopwm/platform/windows.h"

#include "poopwm/core/desk.h"
#include "poopwm/core/error.h"
#include "poopwm/core/frame.h"
#include "poopwm/core/layout.h"
#include "poopwm/core/pull.h"
#include "poopwm/core/shortcut.h"
#include "poopwm/core/ticket.h"
#include "poopwm/platform/activation.h"
#include "poopwm/platform/input.h"
#include "poopwm/platform/pointer.h"
#include "poopwm/platform/popup.h"
#include "poopwm/platform/press.h"
#include "poopwm/platform/starts.h"
#include "poopwm/platform/surfaces.h"

#include <wayland-protocols/tearing-control-v1-enum.h>
#include <wayland-server-core.h>
#include <wayland-util.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_tearing_control_v1.h>
#include <wlr/types/wlr_xdg_dialog_v1.h>
#include <wlr/types/wlr_xdg_foreign_registry.h>
#include <wlr/types/wlr_xdg_foreign_v1.h>
#include <wlr/types/wlr_xdg_foreign_v2.h>
#include <wlr/types/wlr_xdg_shell.h>
#include <wlr/util/box.h>
#include <wlr/util/edges.h>
#include <wlr/util/log.h>
#include <wlr/xcursor.h>

#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <sys/types.h>

enum {
	SHELL_VERSION = 6,
	DIALOG_VERSION = 1,
	TEARING_VERSION = 1,
	BORDER = 2,
	AREA_BORDER = 4,
	STEP = 50, // how far one press of a key moves a border or a window
	SIDES = 4,
};

// Red, green, blue and opacity. How bright the border of the focus is differs
// from the other one, from a white and from a black window, by at least 3 to 1.
// So nobody has to tell colors apart.
static const float bright[4] = {0.19F, 0.57F, 1, 1};
static const float dim[4] = {0.23F, 0.25F, 0.30F, 1};
// Asks for the user. It is as bright as the focus, but in the color that is the
// easiest to tell from blue, also for people who see fewer colors.
static const float loud[4] = {0.90F, 0.43F, 0, 1};
// Shows where a tile will go, in the color of the focus. What is below can be
// seen through it, and only its border has to stand out. wlroots wants the
// colors to be multiplied by the opacity.
static const float area_color[4] = {0.076F, 0.228F, 0.4F, 0.4F};
static const float empty[4] = {0.08F, 0.08F, 0.10F, 1};
// Around a fullscreen window that is smaller than the monitor, as for a film.
static const float black[4] = {0, 0, 0, 1};

// A rectangle with a border.
struct area {
	struct wlr_scene_tree *tree;
	struct wlr_scene_rect *sides[SIDES];
	struct wlr_scene_rect *inside;
};

struct poop_windows {
	struct wlr_output_layout *layout;
	struct poop_input *input;
	struct wlr_scene *scene;
	struct wlr_scene_tree *tiles;
	struct wlr_scene_tree *floating; // above all tiles
	struct area area; // above all windows, where the held tile will go
	struct wlr_scene_tree *popups; // above all windows
	struct poop_desk *desk;
	uint64_t last_id; // of a window or a monitor
	struct wl_list windows; // window.link
	struct wl_list monitors; // monitor.link
	struct window *focused; // or NULL
	struct window *held; // by the mouse, or NULL
	struct poop_starts *starts;
	struct poop_activation *activation;
	uint64_t focus_count; // how often it has moved
	struct wlr_tearing_control_manager_v1 *tearing; // goes with the display
	struct wlr_xdg_shell *shell; // NULL before the listeners exist
	struct wl_listener layout_change;
	struct wl_listener new_toplevel;
};

struct monitor {
	struct wl_list link;
	poop_monitor id;
	struct wlr_output *output;
};

struct window {
	struct wl_list link;
	struct poop_windows *windows;
	poop_window id;
	struct wlr_xdg_toplevel *toplevel;
	struct wlr_scene_tree *tree; // everything but the popups
	struct wlr_scene_rect *sides[SIDES];
	struct wlr_scene_rect *background; // where the app draws nothing
	struct wlr_scene_tree *content;
	struct wlr_scene_tree *popups;
	bool wants_attention; // until it has the focus
	uint64_t focused_at; // the focus_count when it got that last, or 0
	bool has_start;
	struct poop_workspace start; // where its app was started, if we know that
	unsigned pulled; // sides that the user moves, until the app has drawn that
	struct poop_rect inside; // of the border, in the layout of all monitors
	struct wl_listener map;
	struct wl_listener unmap;
	struct wl_listener commit;
	struct wl_listener request_maximize;
	struct wl_listener request_fullscreen;
	struct wl_listener request_move;
	struct wl_listener request_resize;
	struct wl_listener new_popup;
	struct wl_listener destroy;
};

static struct window *find_window(
	const struct poop_windows *windows, poop_window id) {
	struct window *window = NULL;
	wl_list_for_each(
		window, &windows->windows, link) if (window->id == id) return window;
	return NULL;
}

static struct monitor *find_monitor(
	const struct poop_windows *windows, const struct wlr_output *output) {
	struct monitor *monitor = NULL;
	wl_list_for_each(monitor, &windows->monitors,
		link) if (monitor->output == output) return monitor;
	return NULL;
}

// The one that the app wants to cover, or NULL if it leaves that to us.
static const struct monitor *named_monitor(const struct window *window) {
	return find_monitor(
		window->windows, window->toplevel->requested.fullscreen_output);
}

// On the monitor that the app names, or else on the one where the window is.
static void cover_monitor(const struct window *window) {
	struct poop_desk *desk = window->windows->desk;
	const struct monitor *named = named_monitor(window);
	if (named == NULL || !poop_desk_cover_monitor(desk, window->id, named->id))
		(void)poop_desk_set_fullscreen(desk, window->id, true);
}

static bool is_fullscreen(const struct window *window) {
	return poop_desk_is_fullscreen(window->windows->desk, window->id);
}

// Moves a length that the app has drawn to the end of its space. Cuts what is
// before that, or takes the rest of the space away.
static void align_to_end(int *place, int *space, int *drawn, int length) {
	int rest = *space - length;
	*place += rest;
	if (rest < 0)
		*drawn -= rest;
	else
		*space = length;
}

// Puts what the app has drawn into its place. Hides what is outside of that,
// such as a shadow, or because it can't get that small. If a fullscreen window
// is smaller than the monitor, it is in the middle. While the user pulls the
// left or the upper side, the picture in the old size stays at the other one.
static void place_content(struct window *window) {
	const struct wlr_box *geometry = &window->toplevel->base->geometry;
	struct poop_rect place = window->inside;
	struct wlr_box box = {geometry->x, geometry->y, place.width, place.height};
	if (is_fullscreen(window)) {
		place = poop_frame_center(place, geometry->width, geometry->height);
	} else {
		if ((window->pulled & POOP_SIDE_LEFT) != 0)
			align_to_end(&place.x, &box.width, &box.x, geometry->width);
		if ((window->pulled & POOP_SIDE_TOP) != 0)
			align_to_end(&place.y, &box.height, &box.y, geometry->height);
	}
	wlr_scene_subsurface_tree_set_clip(&window->content->node, &box);
	wlr_scene_node_set_position(&window->content->node, place.x, place.y);
	wlr_scene_node_set_position(&window->popups->node, place.x, place.y);
}

static void set_size(struct window *window, int width, int height) {
	const struct wlr_xdg_toplevel_configure *scheduled =
		&window->toplevel->scheduled;
	if (scheduled->width != width || scheduled->height != height)
		wlr_xdg_toplevel_set_size(window->toplevel, width, height);
}

static const float *border_color(const struct window *window) {
	if (window == window->windows->focused)
		return bright;
	return window->wants_attention ? loud : dim;
}

static void place_rect(
	struct wlr_scene_rect *rect, const struct poop_rect *place) {
	wlr_scene_node_set_position(&rect->node, place->x, place->y);
	wlr_scene_rect_set_size(rect, place->width, place->height);
}

static void draw(struct window *window, struct poop_rect place) {
	bool has_border = !is_fullscreen(window);
	struct poop_frame frame = poop_frame_divide(place, has_border ? BORDER : 0);
	const struct poop_rect *inside = &frame.inside;
	for (int i = 0; i < SIDES; i++) {
		place_rect(window->sides[i], &frame.sides[i]);
		wlr_scene_rect_set_color(window->sides[i], border_color(window));
	}
	place_rect(window->background, inside);
	wlr_scene_rect_set_color(window->background, has_border ? empty : black);
	window->inside = *inside;
	place_content(window);
	if (window->toplevel->scheduled.fullscreen == has_border)
		wlr_xdg_toplevel_set_fullscreen(window->toplevel, !has_border);
	set_size(window, inside->width, inside->height);
}

static void update_focus(struct poop_windows *windows) {
	struct window *focused =
		find_window(windows, poop_desk_focused(windows->desk));
	struct window *before = windows->focused;
	if (focused == before)
		return;
	windows->focused = focused;
	if (before != NULL)
		wlr_xdg_toplevel_set_activated(before->toplevel, false);
	if (focused != NULL) {
		wlr_xdg_toplevel_set_activated(focused->toplevel, true);
		focused->wants_attention = false;
		focused->focused_at = ++windows->focus_count;
	}
	poop_input_focus(windows->input,
		focused != NULL ? focused->toplevel->base->surface : NULL);
}

// Puts the windows that float above the others, and in the right order. What is
// below them can be seen in their round corners, but not if they are
// fullscreen.
static void stack(const struct poop_windows *windows) {
	const struct window *window = NULL;
	wl_list_for_each(window, &windows->windows, link) {
		bool floats = poop_desk_floats(windows->desk, window->id);
		wlr_scene_node_reparent(
			&window->tree->node, floats ? windows->floating : windows->tiles);
		wlr_scene_node_set_enabled(
			&window->background->node, !floats || is_fullscreen(window));
	}
	struct wlr_scene_node *below = NULL;
	poop_window id = 0;
	while ((id = poop_desk_next_floating(windows->desk, id)) != 0) {
		struct wlr_scene_node *node = &find_window(windows, id)->tree->node;
		if (below != NULL)
			wlr_scene_node_place_above(node, below);
		below = node;
	}
}

static void let_go(struct poop_windows *windows) {
	struct wlr_xdg_toplevel *toplevel = windows->held->toplevel;
	windows->held = NULL;
	poop_desk_let_go(windows->desk);
	if (toplevel->scheduled.resizing)
		wlr_xdg_toplevel_set_resizing(toplevel, false);
}

// Shows where the tile that the mouse holds will go, or nothing.
static void show_area(const struct poop_windows *windows) {
	const struct area *area = &windows->area;
	struct poop_rect place = {0, 0, 0, 0};
	bool is_visible = poop_desk_preview(windows->desk, &place);
	wlr_scene_node_set_enabled(&area->tree->node, is_visible);
	if (!is_visible)
		return;
	struct poop_frame frame = poop_frame_divide(place, AREA_BORDER);
	for (int i = 0; i < SIDES; i++)
		place_rect(area->sides[i], &frame.sides[i]);
	place_rect(area->inside, &frame.inside);
}

// Brings the screen in line with the desk.
static void update(struct poop_windows *windows) {
	if (windows->held != NULL && poop_desk_held(windows->desk) == 0) {
		let_go(windows);
		poop_input_end_grab(windows->input);
	}
	update_focus(windows);
	struct window *window = NULL;
	wl_list_for_each(window, &windows->windows, link) {
		struct poop_rect place = {0, 0, 0, 0};
		// Without any space, wlroots would not cut it, but show all of it.
		bool has_space = poop_desk_find(windows->desk, window->id, &place) &&
			place.width > 0 && place.height > 0;
		bool is_visible =
			has_space && poop_desk_is_visible(windows->desk, window->id);
		wlr_scene_node_set_enabled(&window->tree->node, is_visible);
		wlr_scene_node_set_enabled(&window->popups->node, is_visible);
		// A covered one learns its size at once, so it is ready afterwards.
		if (has_space)
			draw(window, place);
	}
	stack(windows);
	show_area(windows);
}

// The window that this one belongs to, or 0.
static poop_window owner_id(const struct window *window) {
	const struct window *owner = NULL;
	wl_list_for_each(owner, &window->windows->windows,
		link) if (owner->toplevel == window->toplevel->parent) return owner->id;
	return 0;
}

static bool is_fixed(int least, int most) { return least > 0 && least == most; }

// Whether a window is made for a size of its own: a dialog, or one that can't
// be resized in some direction.
static bool wants_to_float(const struct window *window) {
	const struct wlr_xdg_toplevel_state *state = &window->toplevel->current;
	return window->toplevel->parent != NULL ||
		is_fixed(state->min_width, state->max_width) ||
		is_fixed(state->min_height, state->max_height);
}

// False without memory.
// Where it opens: a dialog where its owner is, and all others where their app
// was started or else where the user is.
static struct poop_workspace start_of(const struct window *window) {
	if (window->has_start)
		return window->start;
	return poop_desk_workspace(window->windows->desk);
}

static bool open_window(const struct window *window) {
	struct poop_desk *desk = window->windows->desk;
	if (!wants_to_float(window))
		return poop_desk_open_on(desk, window->id, start_of(window));
	const struct wlr_box *geometry = &window->toplevel->base->geometry;
	int width = poop_frame_length(geometry->width, BORDER);
	int height = poop_frame_length(geometry->height, BORDER);
	poop_window owner = owner_id(window);
	if (owner != 0)
		return poop_desk_open_floating(desk, window->id, owner, width, height);
	return poop_desk_open_floating_on(
		desk, window->id, start_of(window), width, height);
}

// Whether it has opened on another workspace than the one where the user is,
// and is not a dialog of a window there.
static bool waits_elsewhere(const struct window *window) {
	const struct poop_desk *desk = window->windows->desk;
	const struct poop_workspace here = poop_desk_workspace(desk);
	struct poop_workspace there = {0, 0};
	return owner_id(window) == 0 &&
		poop_desk_find_workspace(desk, window->id, &there) &&
		(there.monitor != here.monitor || there.number != here.number);
}

// Whether an app can cover its monitor now. Otherwise, one in the background
// could take the keys while the user types.
static bool may_cover(const struct window *window) {
	const struct poop_windows *windows = window->windows;
	const struct monitor *named = named_monitor(window);
	bool takes_focus = named != NULL
		? poop_desk_takes_focus_on(windows->desk, window->id, named->id)
		: poop_desk_takes_focus(windows->desk, window->id);
	return !takes_focus ||
		poop_press_was_in(poop_input_press(windows->input),
			wl_resource_get_client(window->toplevel->resource));
}

static void handle_map(struct wl_listener *listener, void *data) {
	(void)data;
	struct window *window = wl_container_of(listener, window, map);
	struct poop_windows *windows = window->windows;
	if (!open_window(window)) {
		wl_resource_post_no_memory(window->toplevel->resource);
		return;
	}
	window->pulled = 0;
	window->has_start = false; // for the first time only
	bool is_elsewhere = waits_elsewhere(window);
	if (is_elsewhere)
		window->wants_attention = true;
	if (window->toplevel->requested.fullscreen &&
		(!is_elsewhere || may_cover(window)))
		cover_monitor(window);
	update(windows);
}

static void handle_unmap(struct wl_listener *listener, void *data) {
	(void)data;
	struct window *window = wl_container_of(listener, window, unmap);
	struct poop_windows *windows = window->windows;
	(void)poop_desk_close(windows->desk, window->id);
	update(windows);
}

// Tells an app how much space its window will get, so that its first picture
// fits, and at which scale. One that floats chooses its size, and learns how
// large it can be.
static void announce_size(const struct window *window) {
	const struct poop_windows *windows = window->windows;
	bool floats = wants_to_float(window);
	bool covers = window->toplevel->requested.fullscreen;
	struct poop_rect place =
		poop_desk_next_place_on(windows->desk, start_of(window));
	if (floats)
		(void)poop_desk_find(windows->desk, owner_id(window), &place);
	struct wlr_xdg_toplevel *toplevel = window->toplevel;
	const struct monitor *named = covers ? named_monitor(window) : NULL;
	struct wlr_output *monitor = named != NULL
		? named->output
		: wlr_output_layout_output_at(windows->layout, place.x, place.y);
	if (monitor != NULL)
		poop_surfaces_tell_scale(toplevel->base->surface, monitor->scale);
	if ((floats || covers) && monitor != NULL) {
		struct wlr_box box = {0, 0, 0, 0};
		wlr_output_layout_get_box(windows->layout, monitor, &box);
		place = (struct poop_rect){box.x, box.y, box.width, box.height};
	}
	struct poop_frame frame = poop_frame_divide(place, covers ? 0 : BORDER);
	const struct poop_rect *inside = &frame.inside;
	bool has_choice = floats && !covers;
	if (has_choice)
		wlr_xdg_toplevel_set_bounds(toplevel, inside->width, inside->height);
	wlr_xdg_toplevel_set_size(toplevel, has_choice ? 0 : inside->width,
		has_choice ? 0 : inside->height);
	wlr_xdg_toplevel_set_fullscreen(toplevel, covers);
}

// The app waits for this before it draws.
static void welcome(struct window *window) {
	struct wlr_xdg_toplevel *toplevel = window->toplevel;
	struct poop_starts *starts = window->windows->starts;
	struct wl_client *client = wl_resource_get_client(toplevel->resource);
	if (poop_starts_is_first(starts, client) && !window->has_start)
		window->has_start = poop_starts_trace(starts, client, &window->start);
	announce_size(window);
	// No shadows and no round corners, please.
	static const uint32_t all = (uint32_t)WLR_EDGE_LEFT |
		(uint32_t)WLR_EDGE_RIGHT | (uint32_t)WLR_EDGE_TOP |
		(uint32_t)WLR_EDGE_BOTTOM;
	wlr_xdg_toplevel_set_tiled(toplevel, all);
	// So that it shows no buttons that do nothing.
	wlr_xdg_toplevel_set_wm_capabilities(
		toplevel, WLR_XDG_TOPLEVEL_WM_CAPABILITIES_FULLSCREEN);
}

// A window that floats has the size in which the app draws it, but the app has
// to know what we want before. Otherwise its last picture in the old size would
// undo what the user does.
static void follow_size(struct window *window) {
	const struct wlr_xdg_surface *base = window->toplevel->base;
	const struct wlr_box *geometry = &base->geometry;
	if (base->current.configure_serial != base->scheduled_serial)
		return;
	unsigned sides = window->pulled;
	if (window != window->windows->held)
		window->pulled = 0;
	if (geometry->width == window->inside.width &&
		geometry->height == window->inside.height)
		return;
	if (poop_desk_resize(window->windows->desk, window->id, sides,
			poop_frame_length(geometry->width, BORDER),
			poop_frame_length(geometry->height, BORDER)))
		update(window->windows);
}

static void handle_commit(struct wl_listener *listener, void *data) {
	(void)data;
	struct window *window = wl_container_of(listener, window, commit);
	const struct wlr_xdg_surface *base = window->toplevel->base;
	if (base->initial_commit) {
		welcome(window);
	} else if (base->surface->mapped) {
		follow_size(window);
		place_content(window);
	}
}

// The protocol wants one, even if nothing changes.
static void answer(const struct window *window) {
	if (window->toplevel->base->initialized)
		wlr_xdg_surface_schedule_configure(window->toplevel->base);
}

static void handle_request_maximize(struct wl_listener *listener, void *data) {
	(void)data;
	struct window *window = wl_container_of(listener, window, request_maximize);
	answer(window);
}

static void handle_request_fullscreen(
	struct wl_listener *listener, void *data) {
	(void)data;
	struct window *window =
		wl_container_of(listener, window, request_fullscreen);
	const struct wlr_xdg_toplevel *toplevel = window->toplevel;
	if (toplevel->base->surface->mapped) {
		bool wants_it = toplevel->requested.fullscreen;
		if (!wants_it)
			(void)poop_desk_set_fullscreen(
				window->windows->desk, window->id, false);
		else if (may_cover(window))
			cover_monitor(window);
		else
			window->wants_attention = true;
		update(window->windows);
	} else if (toplevel->base->initialized) {
		announce_size(window);
	}
	answer(window);
}

// The dialog that has to be answered before this window can be used, or NULL.
// If there are several, it is the newest one.
static const struct window *blocker_of(const struct window *window) {
	const struct window *dialog = NULL;
	wl_list_for_each(dialog, &window->windows->windows, link) {
		struct wlr_xdg_toplevel *toplevel = dialog->toplevel;
		if (toplevel->parent != window->toplevel ||
			!toplevel->base->surface->mapped)
			continue;
		const struct wlr_xdg_dialog_v1 *hint =
			wlr_xdg_dialog_v1_try_from_wlr_xdg_toplevel(toplevel);
		if (hint != NULL && hint->modal)
			return dialog;
	}
	return NULL;
}

// The one that has to be answered first, because dialogs can have dialogs. The
// window itself if nothing blocks it. wlroots makes sure that no window belongs
// to itself in the end.
static const struct window *last_blocker_of(const struct window *window) {
	const struct window *dialog = blocker_of(window);
	while (dialog != NULL) {
		window = dialog;
		dialog = blocker_of(window);
	}
	return window;
}

// The mouse is there now.
static void handle_drag(void *data, double x, double y) {
	struct poop_windows *windows = data;
	const struct monitor *monitor = find_monitor(
		windows, wlr_output_layout_output_at(windows->layout, x, y));
	if (monitor == NULL)
		return;
	poop_desk_drag(windows->desk, monitor->id, (int)floor(x), (int)floor(y));
	update(windows);
}

static void handle_drag_end(void *data) {
	struct poop_windows *windows = data;
	poop_desk_drop(windows->desk);
	let_go(windows);
	update(windows);
}

// Such a length with the border. 0 stays 0, which means that there is none.
static int limit_with_border(int length) {
	return length > 0 ? poop_frame_length(length, BORDER) : 0;
}

// Lets the mouse hold a window until the button is released, or only these
// sides of it. The window gets the focus, or what blocks it. False if this is
// not possible.
static bool take(struct window *window, unsigned sides) {
	struct poop_windows *windows = window->windows;
	struct poop_desk *desk = windows->desk;
	const struct wlr_xdg_toplevel_state *state = &window->toplevel->current;
	const struct poop_limits limits = {
		.min_width = limit_with_border(state->min_width),
		.min_height = limit_with_border(state->min_height),
		.max_width = limit_with_border(state->max_width),
		.max_height = limit_with_border(state->max_height),
	};
	const struct wlr_cursor *cursor = poop_input_cursor(windows->input);
	int x = (int)floor(cursor->x);
	int y = (int)floor(cursor->y);
	if (sides == 0
			? !poop_desk_hold(desk, window->id, x, y)
			: !poop_desk_hold_sides(desk, window->id, sides, &limits, x, y))
		return false;
	windows->held = window;
	(void)poop_desk_focus(desk, last_blocker_of(window)->id);
	if (sides != 0) {
		window->pulled = sides;
		wlr_xdg_toplevel_set_resizing(window->toplevel, true);
	}
	update(windows);
	const struct poop_grab grab = {
		.move = handle_drag, .end = handle_drag_end, .data = windows};
	poop_input_grab(windows->input, &grab,
		sides != 0 ? wlr_xcursor_get_resize_name(sides) : "grabbing");
	return true;
}

// The same because the app asks for it, such as after a press on its title bar.
static void take_for_app(
	struct window *window, uint32_t serial, unsigned sides) {
	const struct wlr_xdg_toplevel *toplevel = window->toplevel;
	if (poop_input_is_held(window->windows->input,
			wl_resource_get_client(toplevel->resource), serial))
		(void)take(window, sides);
}

static void handle_request_move(struct wl_listener *listener, void *data) {
	struct window *window = wl_container_of(listener, window, request_move);
	const struct wlr_xdg_toplevel_move_event *event = data;
	take_for_app(window, event->serial, 0);
}

static void handle_request_resize(struct wl_listener *listener, void *data) {
	struct window *window = wl_container_of(listener, window, request_resize);
	const struct wlr_xdg_toplevel_resize_event *event = data;
	if (event->edges != WLR_EDGE_NONE)
		take_for_app(window, event->serial, event->edges);
}

static void handle_new_popup(struct wl_listener *listener, void *data) {
	struct window *window = wl_container_of(listener, window, new_popup);
	poop_popup_show(data, window->popups, window->windows->layout);
}

// By now, it is unmapped.
static void handle_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct window *window = wl_container_of(listener, window, destroy);
	wl_list_remove(&window->map.link);
	wl_list_remove(&window->unmap.link);
	wl_list_remove(&window->commit.link);
	wl_list_remove(&window->request_maximize.link);
	wl_list_remove(&window->request_fullscreen.link);
	wl_list_remove(&window->request_move.link);
	wl_list_remove(&window->request_resize.link);
	wl_list_remove(&window->new_popup.link);
	wl_list_remove(&window->destroy.link);
	wl_list_remove(&window->link);
	wlr_scene_node_destroy(&window->popups->node);
	wlr_scene_node_destroy(&window->tree->node);
	free(window);
}

// Creates what a window consists of on the screen. update() gives it a place.
// False without memory. The caller releases what exists so far.
static bool create_scene(struct window *window) {
	struct poop_windows *windows = window->windows;
	window->tree = wlr_scene_tree_create(windows->tiles);
	window->popups = wlr_scene_tree_create(windows->popups);
	if (window->tree == NULL || window->popups == NULL)
		return false;
	// For poop_windows_click().
	window->tree->node.data = window;
	window->popups->node.data = window;
	for (int i = 0; i < SIDES; i++) {
		window->sides[i] = wlr_scene_rect_create(window->tree, 0, 0, dim);
		if (window->sides[i] == NULL)
			return false;
	}
	window->background = wlr_scene_rect_create(window->tree, 0, 0, empty);
	if (window->background == NULL)
		return false;
	window->content =
		wlr_scene_xdg_surface_create(window->tree, window->toplevel->base);
	return window->content != NULL;
}

static void handle_new_toplevel(struct wl_listener *listener, void *data) {
	struct poop_windows *windows =
		wl_container_of(listener, windows, new_toplevel);
	struct wlr_xdg_toplevel *toplevel = data;
	struct window *window = calloc(1, sizeof(*window));
	if (window == NULL) {
		wl_resource_post_no_memory(toplevel->resource);
		return;
	}
	window->windows = windows;
	window->toplevel = toplevel;
	if (!create_scene(window)) {
		if (window->popups != NULL)
			wlr_scene_node_destroy(&window->popups->node);
		if (window->tree != NULL)
			wlr_scene_node_destroy(&window->tree->node);
		free(window);
		wl_resource_post_no_memory(toplevel->resource);
		return;
	}
	window->id = ++windows->last_id;
	struct wlr_xdg_surface *base = toplevel->base;
	window->map.notify = handle_map;
	wl_signal_add(&base->surface->events.map, &window->map);
	window->unmap.notify = handle_unmap;
	wl_signal_add(&base->surface->events.unmap, &window->unmap);
	window->commit.notify = handle_commit;
	wl_signal_add(&base->surface->events.commit, &window->commit);
	window->request_maximize.notify = handle_request_maximize;
	wl_signal_add(
		&toplevel->events.request_maximize, &window->request_maximize);
	window->request_fullscreen.notify = handle_request_fullscreen;
	wl_signal_add(
		&toplevel->events.request_fullscreen, &window->request_fullscreen);
	window->request_move.notify = handle_request_move;
	wl_signal_add(&toplevel->events.request_move, &window->request_move);
	window->request_resize.notify = handle_request_resize;
	wl_signal_add(&toplevel->events.request_resize, &window->request_resize);
	window->new_popup.notify = handle_new_popup;
	wl_signal_add(&base->events.new_popup, &window->new_popup);
	window->destroy.notify = handle_destroy;
	wl_signal_add(&toplevel->events.destroy, &window->destroy);
	wl_list_insert(&windows->windows, &window->link);
}

static bool find_home(void *data, pid_t pid, struct poop_workspace *place) {
	const struct poop_windows *windows = data;
	const struct window *last = NULL;
	const struct window *window = NULL;
	wl_list_for_each(window, &windows->windows, link) {
		if (last != NULL && window->focused_at <= last->focused_at)
			continue;
		pid_t owner = 0;
		wl_client_get_credentials(
			wl_resource_get_client(window->toplevel->resource), &owner, NULL,
			NULL);
		struct poop_workspace ignored = {0, 0};
		if (owner == pid &&
			poop_desk_find_workspace(windows->desk, window->id, &ignored))
			last = window;
	}
	return last != NULL &&
		poop_desk_find_workspace(windows->desk, last->id, place);
}

// An app asks for the focus. It gets that if it is what the user wants.
// Otherwise it could take the keys while they type.
static void handle_activation(void *data, struct wlr_surface *surface,
	struct poop_ticket *ticket, bool is_wanted) {
	struct poop_windows *windows = data;
	struct window *window = NULL;
	wl_list_for_each(window, &windows->windows, link) {
		if (window->toplevel->base->surface != surface)
			continue;
		if (!surface->mapped && ticket != NULL && !ticket->is_used) {
			window->has_start = true;
			window->start = ticket->place;
		}
		// A shell can pass on the one of its terminal, so it counts once.
		if (ticket != NULL)
			ticket->is_used = true;
		if (is_wanted)
			(void)poop_desk_focus(windows->desk, window->id);
		else
			window->wants_attention = window != windows->focused;
		update(windows);
		return;
	}
}

static void forget_monitor(struct monitor *monitor) {
	wl_list_remove(&monitor->link);
	free(monitor);
}

// False without memory.
static bool place_monitor(
	struct poop_windows *windows, struct wlr_output *output) {
	struct monitor *monitor = find_monitor(windows, output);
	if (monitor == NULL) {
		monitor = calloc(1, sizeof(*monitor));
		if (monitor == NULL) {
			wlr_log(WLR_ERROR, "Output %s: no memory for windows on it",
				output->name);
			return false;
		}
		monitor->id = ++windows->last_id;
		monitor->output = output;
		wl_list_insert(&windows->monitors, &monitor->link);
	}
	struct wlr_box box = {0, 0, 0, 0};
	wlr_output_layout_get_box(windows->layout, output, &box);
	const struct poop_rect place = {box.x, box.y, box.width, box.height};
	if (!poop_desk_set_monitor(windows->desk, monitor->id, place)) {
		wlr_log(
			WLR_ERROR, "Output %s: no memory for windows on it", output->name);
		return false;
	}
	return true;
}

// False if there was no memory for one of them. The others work.
static bool update_monitors(struct poop_windows *windows) {
	bool has_all = true;
	struct wlr_output_layout_output *place = NULL;
	wl_list_for_each(place, &windows->layout->outputs, link) has_all =
		place_monitor(windows, place->output) && has_all;
	struct monitor *monitor = NULL;
	struct monitor *next = NULL;
	wl_list_for_each_safe(monitor, next, &windows->monitors, link) {
		if (wlr_output_layout_get(windows->layout, monitor->output) != NULL)
			continue;
		poop_desk_remove_monitor(windows->desk, monitor->id);
		forget_monitor(monitor);
	}
	update(windows);
	return has_all;
}

static void handle_layout_change(struct wl_listener *listener, void *data) {
	(void)data;
	struct poop_windows *windows =
		wl_container_of(listener, windows, layout_change);
	(void)update_monitors(windows); // it has logged what is missing
}

// Lets an app share a window, so that another one can open dialogs over it. The
// handle that it passes on works with both versions. False without memory. What
// exists by then goes with the display.
static bool share_windows(struct wl_display *display) {
	struct wlr_xdg_foreign_registry *registry =
		wlr_xdg_foreign_registry_create(display);
	return registry != NULL &&
		wlr_xdg_foreign_v1_create(display, registry) != NULL &&
		wlr_xdg_foreign_v2_create(display, registry) != NULL;
}

// Creates what show_area() shows. False without memory. The caller releases
// what exists so far.
static bool create_area(struct area *area, struct wlr_scene_tree *parent) {
	area->tree = wlr_scene_tree_create(parent);
	if (area->tree == NULL)
		return false;
	wlr_scene_node_set_enabled(&area->tree->node, false);
	for (int i = 0; i < SIDES; i++) {
		area->sides[i] = wlr_scene_rect_create(area->tree, 0, 0, bright);
		if (area->sides[i] == NULL)
			return false;
	}
	area->inside = wlr_scene_rect_create(area->tree, 0, 0, area_color);
	return area->inside != NULL;
}

enum poop_error poop_windows_create(struct poop_windows **out,
	struct wl_display *display, struct wlr_scene *scene,
	struct wlr_output_layout *layout, struct poop_input *input) {
	*out = NULL;
	struct poop_windows *windows = calloc(1, sizeof(*windows));
	if (windows == NULL)
		return POOP_ERR_MEMORY;
	windows->layout = layout;
	windows->input = input;
	windows->scene = scene;
	wl_list_init(&windows->windows);
	wl_list_init(&windows->monitors);
	windows->desk = poop_desk_create();
	windows->tiles = wlr_scene_tree_create(&scene->tree);
	windows->floating = wlr_scene_tree_create(&scene->tree);
	bool has_area = create_area(&windows->area, &scene->tree);
	windows->popups = wlr_scene_tree_create(&scene->tree);
	if (windows->desk != NULL && windows->tiles != NULL &&
		windows->floating != NULL && has_area && windows->popups != NULL &&
		share_windows(display) &&
		wlr_xdg_wm_dialog_v1_create(display, DIALOG_VERSION) != NULL)
		windows->tearing =
			wlr_tearing_control_manager_v1_create(display, TEARING_VERSION);
	if (windows->tearing != NULL)
		windows->shell = wlr_xdg_shell_create(display, SHELL_VERSION);
	if (windows->shell == NULL) {
		poop_windows_destroy(windows);
		return POOP_ERR_MEMORY;
	}
	windows->layout_change.notify = handle_layout_change;
	wl_signal_add(&layout->events.change, &windows->layout_change);
	windows->new_toplevel.notify = handle_new_toplevel;
	wl_signal_add(&windows->shell->events.new_toplevel, &windows->new_toplevel);
	enum poop_error error =
		poop_starts_create(&windows->starts, find_home, windows);
	if (error == POOP_OK)
		error = poop_activation_create(&windows->activation, display,
			poop_input_press(input), windows->starts, handle_activation,
			windows);
	if (error != POOP_OK || !update_monitors(windows)) {
		poop_windows_destroy(windows);
		return POOP_ERR_MEMORY;
	}
	*out = windows;
	return POOP_OK;
}

const char *poop_windows_note_start(
	struct poop_windows *windows, const char *program) {
	return poop_starts_note(windows->starts, program,
		poop_press_count(poop_input_press(windows->input)),
		poop_desk_workspace(windows->desk));
}

static void close_focused(const struct poop_windows *windows) {
	if (windows->focused != NULL)
		wlr_xdg_toplevel_send_close(windows->focused->toplevel);
}

static void toggle_fullscreen(struct poop_desk *desk) {
	poop_window window = poop_desk_focused(desk);
	(void)poop_desk_set_fullscreen(
		desk, window, !poop_desk_is_fullscreen(desk, window));
}

bool poop_windows_handle(
	struct poop_windows *windows, enum poop_shortcut shortcut) {
	struct poop_desk *desk = windows->desk;
	switch (shortcut) {
	case POOP_SHORTCUT_CLOSE:
		close_focused(windows);
		return true;
	case POOP_SHORTCUT_FOCUS_LEFT:
		(void)poop_desk_focus_direction(desk, POOP_DIRECTION_LEFT);
		break;
	case POOP_SHORTCUT_FOCUS_DOWN:
		(void)poop_desk_focus_direction(desk, POOP_DIRECTION_DOWN);
		break;
	case POOP_SHORTCUT_FOCUS_UP:
		(void)poop_desk_focus_direction(desk, POOP_DIRECTION_UP);
		break;
	case POOP_SHORTCUT_FOCUS_RIGHT:
		(void)poop_desk_focus_direction(desk, POOP_DIRECTION_RIGHT);
		break;
	case POOP_SHORTCUT_MOVE_LEFT:
		(void)poop_desk_move(desk, POOP_DIRECTION_LEFT, STEP);
		break;
	case POOP_SHORTCUT_MOVE_DOWN:
		(void)poop_desk_move(desk, POOP_DIRECTION_DOWN, STEP);
		break;
	case POOP_SHORTCUT_MOVE_UP:
		(void)poop_desk_move(desk, POOP_DIRECTION_UP, STEP);
		break;
	case POOP_SHORTCUT_MOVE_RIGHT:
		(void)poop_desk_move(desk, POOP_DIRECTION_RIGHT, STEP);
		break;
	case POOP_SHORTCUT_PUSH_LEFT:
		(void)poop_desk_push(desk, POOP_DIRECTION_LEFT, STEP);
		break;
	case POOP_SHORTCUT_PUSH_DOWN:
		(void)poop_desk_push(desk, POOP_DIRECTION_DOWN, STEP);
		break;
	case POOP_SHORTCUT_PUSH_UP:
		(void)poop_desk_push(desk, POOP_DIRECTION_UP, STEP);
		break;
	case POOP_SHORTCUT_PUSH_RIGHT:
		(void)poop_desk_push(desk, POOP_DIRECTION_RIGHT, STEP);
		break;
	case POOP_SHORTCUT_SPLIT_BESIDE:
		(void)poop_desk_split(desk, POOP_SPLIT_HORIZONTAL);
		return true;
	case POOP_SHORTCUT_SPLIT_BELOW:
		(void)poop_desk_split(desk, POOP_SPLIT_VERTICAL);
		return true;
	case POOP_SHORTCUT_TOGGLE_FLOATING:
		(void)poop_desk_toggle_floating(desk);
		break;
	case POOP_SHORTCUT_SWITCH_FOCUS:
		(void)poop_desk_switch_focus(desk);
		break;
	case POOP_SHORTCUT_TOGGLE_FULLSCREEN:
		toggle_fullscreen(desk);
		break;
	case POOP_SHORTCUT_WORKSPACE_1:
	case POOP_SHORTCUT_WORKSPACE_2:
	case POOP_SHORTCUT_WORKSPACE_3:
	case POOP_SHORTCUT_WORKSPACE_4:
	case POOP_SHORTCUT_WORKSPACE_5:
	case POOP_SHORTCUT_WORKSPACE_6:
	case POOP_SHORTCUT_WORKSPACE_7:
	case POOP_SHORTCUT_WORKSPACE_8:
	case POOP_SHORTCUT_WORKSPACE_9:
		(void)poop_desk_show_workspace(
			desk, (int)(shortcut - POOP_SHORTCUT_WORKSPACE_1) + 1);
		break;
	case POOP_SHORTCUT_SEND_1:
	case POOP_SHORTCUT_SEND_2:
	case POOP_SHORTCUT_SEND_3:
	case POOP_SHORTCUT_SEND_4:
	case POOP_SHORTCUT_SEND_5:
	case POOP_SHORTCUT_SEND_6:
	case POOP_SHORTCUT_SEND_7:
	case POOP_SHORTCUT_SEND_8:
	case POOP_SHORTCUT_SEND_9:
		(void)poop_desk_send_to_workspace(
			desk, (int)(shortcut - POOP_SHORTCUT_SEND_1) + 1);
		break;
	case POOP_SHORTCUT_NONE:
	case POOP_SHORTCUT_TERMINAL:
	case POOP_SHORTCUT_QUIT:
	case POOP_SHORTCUT_TTY_1:
	case POOP_SHORTCUT_TTY_2:
	case POOP_SHORTCUT_TTY_3:
	case POOP_SHORTCUT_TTY_4:
	case POOP_SHORTCUT_TTY_5:
	case POOP_SHORTCUT_TTY_6:
	case POOP_SHORTCUT_TTY_7:
	case POOP_SHORTCUT_TTY_8:
	case POOP_SHORTCUT_TTY_9:
	case POOP_SHORTCUT_TTY_10:
	case POOP_SHORTCUT_TTY_11:
	case POOP_SHORTCUT_TTY_12:
		return false;
	}
	update(windows);
	return true;
}

// The window that this part of the scene belongs to, or NULL.
static struct window *owner_of(const struct wlr_scene_node *node) {
	while (node != NULL && node->data == NULL)
		node = node->parent != NULL ? &node->parent->node : NULL;
	return node != NULL ? node->data : NULL;
}

// The window at this point, also if it is one of its menus. NULL if there is
// none.
static struct window *window_at(
	const struct poop_windows *windows, double x, double y) {
	double inner_x = 0;
	double inner_y = 0;
	return owner_of(wlr_scene_node_at(
		&windows->scene->tree.node, x, y, &inner_x, &inner_y));
}

void poop_windows_click(struct poop_windows *windows, double x, double y) {
	const struct window *window = window_at(windows, x, y);
	if (window != NULL) {
		(void)poop_desk_focus(windows->desk, last_blocker_of(window)->id);
	} else {
		const struct monitor *monitor = find_monitor(
			windows, wlr_output_layout_output_at(windows->layout, x, y));
		if (monitor != NULL)
			(void)poop_desk_focus_monitor(windows->desk, monitor->id);
	}
	update(windows);
}

bool poop_windows_grip(
	struct poop_windows *windows, enum poop_grip grip, double x, double y) {
	struct window *window = window_at(windows, x, y);
	if (window == NULL)
		return false;
	if (grip != POOP_GRIP_RESIZE)
		return take(window, 0);
	unsigned sides = poop_desk_sides_at(
		windows->desk, window->id, (int)floor(x), (int)floor(y));
	return sides != 0 && take(window, sides);
}

void poop_windows_destroy(struct poop_windows *windows) {
	if (windows == NULL)
		return;
	if (windows->shell != NULL) {
		wl_list_remove(&windows->layout_change.link);
		wl_list_remove(&windows->new_toplevel.link);
	}
	struct monitor *monitor = NULL;
	struct monitor *next = NULL;
	wl_list_for_each_safe(monitor, next, &windows->monitors, link)
		forget_monitor(monitor);
	if (windows->popups != NULL)
		wlr_scene_node_destroy(&windows->popups->node);
	if (windows->floating != NULL)
		wlr_scene_node_destroy(&windows->floating->node);
	if (windows->area.tree != NULL)
		wlr_scene_node_destroy(&windows->area.tree->node);
	if (windows->tiles != NULL)
		wlr_scene_node_destroy(&windows->tiles->node);
	poop_activation_destroy(windows->activation);
	poop_starts_destroy(windows->starts);
	poop_desk_destroy(windows->desk);
	free(windows);
}

bool poop_windows_cover(
	const struct poop_windows *windows, const struct wlr_output *output) {
	const struct monitor *monitor = find_monitor(windows, output);
	return monitor != NULL &&
		poop_desk_covering(windows->desk, monitor->id) != 0;
}

bool poop_windows_tear(
	const struct poop_windows *windows, const struct wlr_output *output) {
	const struct monitor *monitor = find_monitor(windows, output);
	if (monitor == NULL)
		return false;
	const struct window *window =
		find_window(windows, poop_desk_covering(windows->desk, monitor->id));
	return window != NULL &&
		wlr_tearing_control_manager_v1_surface_hint_from_surface(
			windows->tearing, window->toplevel->base->surface) ==
		WP_TEARING_CONTROL_V1_PRESENTATION_HINT_ASYNC;
}

#include "poopwm/platform/xdg_windows.h"

#include "poopwm/core/layout.h"
#include "poopwm/platform/popup.h"
#include "poopwm/platform/view.h"

#include <wayland-server-core.h>
#include <wayland-util.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_xdg_dialog_v1.h>
#include <wlr/types/wlr_xdg_foreign_registry.h>
#include <wlr/types/wlr_xdg_foreign_v1.h>
#include <wlr/types/wlr_xdg_foreign_v2.h>
#include <wlr/types/wlr_xdg_shell.h>
#include <wlr/util/box.h>
#include <wlr/util/edges.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

enum {
	SHELL_VERSION = 6,
	DIALOG_VERSION = 1,
};

struct poop_xdg_windows {
	struct poop_windows *windows;
	struct wlr_output_layout *layout;
	struct wl_listener new_toplevel;
};

struct xdg_window {
	struct poop_view view;
	struct wlr_output_layout *layout;
	struct wlr_xdg_toplevel *toplevel;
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

static struct wlr_xdg_toplevel *toplevel_of(const struct poop_view *view) {
	const struct xdg_window *window = wl_container_of(view, window, view);
	return window->toplevel;
}

static struct poop_view_wishes ask(const struct poop_view *view) {
	struct wlr_xdg_toplevel *toplevel = toplevel_of(view);
	const struct wlr_xdg_surface *base = toplevel->base;
	const struct wlr_xdg_toplevel_state *state = &toplevel->current;
	const struct wlr_box *geometry = &base->geometry;
	const struct wlr_xdg_dialog_v1 *dialog =
		wlr_xdg_dialog_v1_try_from_wlr_xdg_toplevel(toplevel);
	const struct wlr_xdg_toplevel *owner = toplevel->parent;
	return (struct poop_view_wishes){
		.picture = {geometry->x, geometry->y, geometry->width,
			geometry->height},
		.limits = {.min_width = state->min_width,
			.min_height = state->min_height,
			.max_width = state->max_width,
			.max_height = state->max_height},
		.owner = owner != NULL ? owner->base->data : NULL,
		.blocks_owner = dialog != NULL && dialog->modal,
		.wants_fullscreen = toplevel->requested.fullscreen,
		.fullscreen_output = toplevel->requested.fullscreen_output,
		.is_settled = base->current.configure_serial == base->scheduled_serial,
	};
}

static void place(
	struct poop_view *view, const struct poop_rect *place, bool is_fullscreen) {
	struct wlr_xdg_toplevel *toplevel = toplevel_of(view);
	const struct wlr_xdg_toplevel_configure *scheduled = &toplevel->scheduled;
	if (scheduled->fullscreen != is_fullscreen)
		wlr_xdg_toplevel_set_fullscreen(toplevel, is_fullscreen);
	if (scheduled->width != place->width || scheduled->height != place->height)
		wlr_xdg_toplevel_set_size(toplevel, place->width, place->height);
}

static void set_focus(struct poop_view *view, bool has_focus) {
	wlr_xdg_toplevel_set_activated(toplevel_of(view), has_focus);
}

static void set_resizing(struct poop_view *view, bool is_resizing) {
	struct wlr_xdg_toplevel *toplevel = toplevel_of(view);
	if (toplevel->scheduled.resizing != is_resizing)
		wlr_xdg_toplevel_set_resizing(toplevel, is_resizing);
}

static void send_close(struct poop_view *view) {
	wlr_xdg_toplevel_send_close(toplevel_of(view));
}

static void give_up(struct poop_view *view) {
	wl_resource_post_no_memory(toplevel_of(view)->resource);
}

static const struct poop_view_calls calls = {
	.ask = ask,
	.place = place,
	.set_focus = set_focus,
	.set_resizing = set_resizing,
	.close = send_close,
	.give_up = give_up,
};

static void handle_map(struct wl_listener *listener, void *data) {
	(void)data;
	struct xdg_window *window = wl_container_of(listener, window, map);
	poop_view_open(&window->view);
}

static void handle_unmap(struct wl_listener *listener, void *data) {
	(void)data;
	struct xdg_window *window = wl_container_of(listener, window, unmap);
	poop_view_close(&window->view);
}

// Tells an app how much space its window will get, so that its first picture
// fits. One that floats chooses its size, and learns how large it can be.
static void announce_size(const struct xdg_window *window) {
	struct wlr_xdg_toplevel *toplevel = window->toplevel;
	const struct poop_view_plan plan = poop_view_make_plan(&window->view);
	int width = plan.place.width;
	int height = plan.place.height;
	if (plan.has_choice)
		wlr_xdg_toplevel_set_bounds(toplevel, width, height);
	wlr_xdg_toplevel_set_size(
		toplevel, plan.has_choice ? 0 : width, plan.has_choice ? 0 : height);
	wlr_xdg_toplevel_set_fullscreen(toplevel, plan.is_fullscreen);
}

// The app waits for this before it draws.
static void welcome(struct xdg_window *window) {
	struct wlr_xdg_toplevel *toplevel = window->toplevel;
	poop_view_expect(&window->view);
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

static void handle_commit(struct wl_listener *listener, void *data) {
	(void)data;
	struct xdg_window *window = wl_container_of(listener, window, commit);
	const struct wlr_xdg_surface *base = window->toplevel->base;
	if (base->initial_commit)
		welcome(window);
	else if (base->surface->mapped)
		poop_view_drawn(&window->view);
}

// The protocol wants one, even if nothing changes.
static void answer(const struct xdg_window *window) {
	if (window->toplevel->base->initialized)
		wlr_xdg_surface_schedule_configure(window->toplevel->base);
}

static void handle_request_maximize(struct wl_listener *listener, void *data) {
	(void)data;
	struct xdg_window *window =
		wl_container_of(listener, window, request_maximize);
	answer(window);
}

static void handle_request_fullscreen(
	struct wl_listener *listener, void *data) {
	(void)data;
	struct xdg_window *window =
		wl_container_of(listener, window, request_fullscreen);
	const struct wlr_xdg_surface *base = window->toplevel->base;
	if (base->surface->mapped)
		poop_view_change_fullscreen(&window->view);
	else if (base->initialized)
		announce_size(window);
	answer(window);
}

static void handle_request_move(struct wl_listener *listener, void *data) {
	struct xdg_window *window = wl_container_of(listener, window, request_move);
	const struct wlr_xdg_toplevel_move_event *event = data;
	poop_view_take(&window->view, event->serial, 0);
}

static void handle_request_resize(struct wl_listener *listener, void *data) {
	struct xdg_window *window =
		wl_container_of(listener, window, request_resize);
	const struct wlr_xdg_toplevel_resize_event *event = data;
	if (event->edges != WLR_EDGE_NONE)
		poop_view_take(&window->view, event->serial, event->edges);
}

static void handle_new_popup(struct wl_listener *listener, void *data) {
	struct xdg_window *window = wl_container_of(listener, window, new_popup);
	poop_popup_show(data, window->view.popups, window->layout);
}

// By now, it is unmapped.
static void handle_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct xdg_window *window = wl_container_of(listener, window, destroy);
	wl_list_remove(&window->map.link);
	wl_list_remove(&window->unmap.link);
	wl_list_remove(&window->commit.link);
	wl_list_remove(&window->request_maximize.link);
	wl_list_remove(&window->request_fullscreen.link);
	wl_list_remove(&window->request_move.link);
	wl_list_remove(&window->request_resize.link);
	wl_list_remove(&window->new_popup.link);
	wl_list_remove(&window->destroy.link);
	window->toplevel->base->data = NULL;
	poop_windows_remove(&window->view);
	free(window);
}

static void listen(struct xdg_window *window) {
	struct wlr_xdg_toplevel *toplevel = window->toplevel;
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
}

// False without memory.
static bool add(struct poop_xdg_windows *xdg, struct xdg_window *window) {
	struct poop_view *view = &window->view;
	if (!poop_windows_add(xdg->windows, view))
		return false;
	view->content =
		wlr_scene_xdg_surface_create(view->tree, window->toplevel->base);
	if (view->content != NULL)
		return true;
	poop_windows_remove(view);
	return false;
}

static void handle_new_toplevel(struct wl_listener *listener, void *data) {
	struct poop_xdg_windows *xdg = wl_container_of(listener, xdg, new_toplevel);
	struct wlr_xdg_toplevel *toplevel = data;
	struct xdg_window *window = calloc(1, sizeof(*window));
	if (window == NULL) {
		wl_resource_post_no_memory(toplevel->resource);
		return;
	}
	window->layout = xdg->layout;
	window->toplevel = toplevel;
	struct poop_view *view = &window->view;
	view->calls = &calls;
	view->client = wl_resource_get_client(toplevel->resource);
	view->surface = toplevel->base->surface;
	wl_client_get_credentials(view->client, &view->pid, NULL, NULL);
	if (!add(xdg, window)) {
		free(window);
		wl_resource_post_no_memory(toplevel->resource);
		return;
	}
	toplevel->base->data = view;
	listen(window);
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

struct poop_xdg_windows *poop_xdg_windows_create(struct wl_display *display,
	struct poop_windows *windows, struct wlr_output_layout *layout) {
	struct poop_xdg_windows *xdg = calloc(1, sizeof(*xdg));
	if (xdg == NULL)
		return NULL;
	xdg->windows = windows;
	xdg->layout = layout;
	struct wlr_xdg_shell *shell = NULL;
	if (share_windows(display) &&
		wlr_xdg_wm_dialog_v1_create(display, DIALOG_VERSION) != NULL)
		shell = wlr_xdg_shell_create(display, SHELL_VERSION);
	if (shell == NULL) {
		free(xdg);
		return NULL;
	}
	xdg->new_toplevel.notify = handle_new_toplevel;
	wl_signal_add(&shell->events.new_toplevel, &xdg->new_toplevel);
	return xdg;
}

void poop_xdg_windows_destroy(struct poop_xdg_windows *xdg) {
	if (xdg == NULL)
		return;
	wl_list_remove(&xdg->new_toplevel.link);
	free(xdg);
}

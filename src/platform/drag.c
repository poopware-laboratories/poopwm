#include "poopwm/platform/drag.h"

#include "poopwm/core/error.h"

#include <wayland-server-core.h>
#include <wayland-server-protocol.h>
#include <wayland-util.h>
#include <wlr/types/wlr_data_device.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/util/log.h>

#include <stddef.h>
#include <stdlib.h>

struct poop_drags {
	struct wlr_seat *seat;
	struct wlr_scene *scene;
	void (*ended)(void *data);
	void *data;
	poop_drop_finder *find; // or NULL
	void *find_data;
	double x; // of the cursor
	double y;
	struct wlr_drag *drag; // or NULL
	struct wlr_scene_tree *picture; // or NULL. Goes with the icon of the drag
	struct wl_listener request_start;
	// Only while there is a drag:
	struct wl_listener destroy;
	struct wl_listener app_destroy;
	struct wl_listener grab_begin;
	struct wl_listener focus;
};

static void show_picture(struct poop_drags *drags) {
	drags->picture =
		wlr_scene_drag_icon_create(&drags->scene->tree, drags->drag->icon);
	if (drags->picture == NULL)
		wlr_log(WLR_ERROR, "No memory for the picture of what is dragged");
	poop_drags_move(drags, drags->x, drags->y);
}

static void handle_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct poop_drags *drags = wl_container_of(listener, drags, destroy);
	drags->drag = NULL;
	drags->picture = NULL;
	wl_list_remove(&drags->destroy.link);
	wl_list_remove(&drags->app_destroy.link);
	wl_list_remove(&drags->grab_begin.link);
	wl_list_remove(&drags->focus.link);
	drags->ended(drags->data);
}

// wlroots has no function for this.
static void end_drag(struct wlr_drag *drag) {
	drag->pointer_grab.interface->cancel(&drag->pointer_grab);
}

// Otherwise, what an app dragged only for itself would go on without it, and
// others would hear of it.
static void handle_app_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	const struct poop_drags *drags =
		wl_container_of(listener, drags, app_destroy);
	end_drag(drags->drag);
}

// A menu takes the pointer, so the drag would never learn that the button is
// up. This also closes the menu.
static void handle_grab_begin(struct wl_listener *listener, void *data) {
	const struct poop_drags *drags =
		wl_container_of(listener, drags, grab_begin);
	if (data != &drags->drag->pointer_grab)
		end_drag(drags->drag);
}

// Whoever is below the cursor now has not answered yet. wlroots takes that into
// account, but doesn't tell the app that drags.
static void handle_focus(struct wl_listener *listener, void *data) {
	(void)data;
	const struct poop_drags *drags = wl_container_of(listener, drags, focus);
	const struct wlr_drag *drag = drags->drag;
	if (drag->source == NULL || drag->cancelling) // or dropped
		return;
	wlr_data_source_accept(drag->source, 0, NULL);
	if (drag->focus == NULL)
		wlr_data_source_dnd_action(
			drag->source, WL_DATA_DEVICE_MANAGER_DND_ACTION_NONE);
}

static void handle_request_start(struct wl_listener *listener, void *data) {
	struct poop_drags *drags = wl_container_of(listener, drags, request_start);
	const struct wlr_seat_request_start_drag_event *event = data;
	struct wlr_drag *drag = event->drag;
	// Otherwise, an app could take the mouse away at any time.
	if (!wlr_seat_validate_pointer_grab_serial(
			drags->seat, event->origin, event->serial)) {
		if (drag->source != NULL)
			wlr_data_source_destroy(drag->source); // and with it the drag
		else
			end_drag(drag);
		return;
	}
	drags->drag = drag;
	drags->destroy.notify = handle_destroy;
	wl_signal_add(&drag->events.destroy, &drags->destroy);
	drags->app_destroy.notify = handle_app_destroy;
	wl_signal_add(&drag->seat_client->events.destroy, &drags->app_destroy);
	drags->grab_begin.notify = handle_grab_begin;
	wl_signal_add(&drags->seat->events.pointer_grab_begin, &drags->grab_begin);
	drags->focus.notify = handle_focus;
	wl_signal_add(&drag->events.focus, &drags->focus);
	if (drag->icon != NULL)
		show_picture(drags);
	wlr_seat_start_pointer_drag(drags->seat, drag, event->serial);
}

enum poop_error poop_drags_create(struct poop_drags **out,
	struct wlr_seat *seat, struct wlr_scene *scene, void (*ended)(void *data),
	void *data) {
	*out = NULL;
	struct poop_drags *drags = calloc(1, sizeof(*drags));
	if (drags == NULL)
		return POOP_ERR_MEMORY;
	drags->seat = seat;
	drags->scene = scene;
	drags->ended = ended;
	drags->data = data;
	drags->request_start.notify = handle_request_start;
	wl_signal_add(&seat->events.request_start_drag, &drags->request_start);
	*out = drags;
	return POOP_OK;
}

void poop_drags_set_finder(
	struct poop_drags *drags, poop_drop_finder *find, void *data) {
	drags->find = find;
	drags->find_data = data;
}

struct wlr_surface *poop_drags_find(
	const struct poop_drags *drags, struct wlr_surface *surface) {
	if (drags->drag == NULL || drags->find == NULL || surface == NULL)
		return surface;
	return drags->find(drags->find_data, surface);
}

void poop_drags_move(struct poop_drags *drags, double x, double y) {
	drags->x = x;
	drags->y = y;
	if (drags->picture != NULL && drags->drag->icon != NULL)
		wlr_scene_node_set_position(&drags->picture->node, (int)x, (int)y);
}

void poop_drags_settle(struct poop_drags *drags) {
	if (drags->drag != NULL && drags->drag->dropped)
		end_drag(drags->drag);
}

void poop_drags_destroy(struct poop_drags *drags) {
	if (drags == NULL)
		return;
	wl_list_remove(&drags->request_start.link);
	free(drags);
}

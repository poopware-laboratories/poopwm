#include "poopwm/platform/drag.h"

#include "poopwm/core/error.h"
#include "poopwm/platform/clock.h"

#include <wayland-server-core.h>
#include <wayland-server-protocol.h>
#include <wayland-util.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_data_device.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/util/log.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

struct poop_drags {
	struct wlr_seat *seat;
	struct wlr_scene *scene;
	struct poop_drags_handler handler;
	const struct poop_drag_agent *agent; // or NULL
	double x; // of the cursor
	double y;
	struct wlr_drag *drag; // or NULL
	bool has_agent; // that has started it
	bool has_let_go; // the user, if there is an agent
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
	drags->handler.ended(drags->handler.data, drags->has_agent);
}

// wlroots has no function for this.
static void end_drag(const struct poop_drags *drags) {
	struct wlr_drag *drag = drags->drag;
	if (drags->has_agent && !drag->dropped)
		wlr_data_source_destroy(drag->source); // the agent has to know
	else
		drag->pointer_grab.interface->cancel(&drag->pointer_grab);
}

// Otherwise, what an app dragged only for itself would go on without it, and
// others would hear of it.
static void handle_app_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	const struct poop_drags *drags =
		wl_container_of(listener, drags, app_destroy);
	end_drag(drags);
}

// A menu takes the pointer, so the drag would never learn that the button is
// up. This also closes the menu.
static void handle_grab_begin(struct wl_listener *listener, void *data) {
	const struct poop_drags *drags =
		wl_container_of(listener, drags, grab_begin);
	if (data != &drags->drag->pointer_grab)
		end_drag(drags);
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

// Without the pointer and the keys, because the app itself has to see how it
// goes on. So nobody tells wlroots where the cursor is, but watch() does.
static void start_for_agent(
	const struct poop_drags *drags, struct wlr_drag *drag, uint32_t serial) {
	struct wlr_seat *seat = drags->seat;
	drag->grab_type = WLR_DRAG_GRAB_KEYBOARD;
	drag->pointer_grab.seat = seat;
	wlr_seat_start_drag(seat, drag, serial);
	// To end the grab as usual would end the drag.
	seat->keyboard_state.grab = seat->keyboard_state.default_grab;
	drags->handler.began(drags->handler.data);
}

static bool is_from_agent(
	const struct poop_drags *drags, const struct wlr_drag *drag) {
	const struct poop_drag_agent *agent = drags->agent;
	return drag->source != NULL && agent != NULL &&
		agent->may_start(agent->data, drag->seat_client->client);
}

static void handle_request_start(struct wl_listener *listener, void *data) {
	struct poop_drags *drags = wl_container_of(listener, drags, request_start);
	const struct wlr_seat_request_start_drag_event *event = data;
	struct wlr_drag *drag = event->drag;
	bool has_agent = is_from_agent(drags, drag);
	// Otherwise, an app could take the mouse away at any time.
	if (!has_agent &&
		!wlr_seat_validate_pointer_grab_serial(
			drags->seat, event->origin, event->serial)) {
		if (drag->source != NULL)
			wlr_data_source_destroy(drag->source); // and with it the drag
		else
			drag->pointer_grab.interface->cancel(&drag->pointer_grab);
		return;
	}
	drags->drag = drag;
	drags->has_agent = has_agent;
	drags->has_let_go = false;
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
	if (has_agent)
		start_for_agent(drags, drag, event->serial);
	else
		wlr_seat_start_pointer_drag(drags->seat, drag, event->serial);
}

enum poop_error poop_drags_create(struct poop_drags **out,
	struct wlr_seat *seat, struct wlr_scene *scene,
	const struct poop_drags_handler *handler) {
	*out = NULL;
	struct poop_drags *drags = calloc(1, sizeof(*drags));
	if (drags == NULL)
		return POOP_ERR_MEMORY;
	drags->seat = seat;
	drags->scene = scene;
	drags->handler = *handler;
	drags->request_start.notify = handle_request_start;
	wl_signal_add(&seat->events.request_start_drag, &drags->request_start);
	*out = drags;
	return POOP_OK;
}

void poop_drags_set_agent(
	struct poop_drags *drags, const struct poop_drag_agent *agent) {
	drags->agent = agent;
}

struct wlr_surface *poop_drags_find(
	const struct poop_drags *drags, struct wlr_surface *surface) {
	const struct poop_drag_agent *agent = drags->agent;
	if (drags->drag == NULL || agent == NULL || surface == NULL)
		return surface;
	return agent->find(agent->data, surface);
}

void poop_drags_move(struct poop_drags *drags, double x, double y) {
	drags->x = x;
	drags->y = y;
	if (drags->picture != NULL && drags->drag->icon != NULL)
		wlr_scene_node_set_position(&drags->picture->node, (int)x, (int)y);
}

// What the agent drags is not for itself.
static void aim(const struct poop_drags *drags, struct wlr_surface *over,
	double x, double y, uint32_t time) {
	const struct wlr_drag *drag = drags->drag;
	struct wlr_seat_pointer_grab *grab = &drags->drag->pointer_grab;
	struct wlr_surface *surface = poop_drags_find(drags, over);
	if (surface == NULL ||
		wl_resource_get_client(surface->resource) ==
			drag->seat_client->client) {
		grab->interface->clear_focus(grab);
		return;
	}
	grab->interface->enter(grab, surface, x, y);
	grab->interface->motion(grab, time, x, y);
}

void poop_drags_watch(struct poop_drags *drags,
	const struct wlr_surface *holder, struct wlr_surface *over, double x,
	double y, uint32_t time) {
	const struct poop_drag_agent *agent = drags->agent;
	if (agent != NULL)
		agent->held(agent->data, holder, over);
	if (drags->drag == NULL || !drags->has_agent || drags->has_let_go)
		return;
	aim(drags, over, x, y, time);
	drags->has_let_go = holder == NULL;
}

bool poop_drags_waits(const struct poop_drags *drags) {
	return drags->drag != NULL && drags->has_agent && drags->has_let_go;
}

void poop_drags_give_up(struct poop_drags *drags) {
	if (poop_drags_waits(drags))
		end_drag(drags);
}

void poop_drags_settle(struct poop_drags *drags) {
	if (drags->drag != NULL && drags->drag->dropped)
		end_drag(drags);
}

void poop_drags_drop(struct poop_drags *drags, const struct wl_client *client) {
	if (drags->drag == NULL || !drags->has_agent ||
		drags->drag->seat_client->client != client)
		return;
	struct wlr_seat_pointer_grab *grab = &drags->drag->pointer_grab;
	grab->interface->button(grab, (uint32_t)poop_now_ms(),
		drags->seat->pointer_state.grab_button,
		WL_POINTER_BUTTON_STATE_RELEASED);
	poop_drags_settle(drags); // another button may be held
}

void poop_drags_destroy(struct poop_drags *drags) {
	if (drags == NULL)
		return;
	wl_list_remove(&drags->request_start.link);
	free(drags);
}

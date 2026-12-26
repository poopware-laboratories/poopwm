#include "poopwm/platform/pointer.h"

#include "poopwm/core/error.h"
#include "poopwm/core/number.h"
#include "poopwm/core/shortcut.h"
#include "poopwm/platform/clock.h"
#include "poopwm/platform/drag.h"
#include "poopwm/platform/input.h"
#include "poopwm/platform/press.h"
#include "poopwm/platform/seat.h"

#include <wayland-server-core.h>
#include <wayland-server-protocol.h>
#include <wayland-util.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_cursor_shape_v1.h>
#include <wlr/types/wlr_input_device.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_pointer.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_xcursor_manager.h>
#include <wlr/util/log.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

enum {
	SHAPES_VERSION = 2,
	USUAL_SIZE = 24, // as most themes and programs have it
	LARGEST_SIZE = 512,
};

struct poop_pointers {
	struct wlr_seat *seat;
	struct wlr_scene *scene;
	struct poop_drags *drags;
	struct poop_press *press;
	struct poop_input_handler handler;
	struct poop_grab grab; // has the mouse, unless move is NULL
	uint32_t grab_button; // ends it
	uint32_t last_button; // that was pressed
	double origin_x; // of the surface that has the pointer
	double origin_y;
	struct wlr_xcursor_manager *theme;
	struct wlr_cursor *cursor;
	struct wl_listener motion;
	struct wl_listener motion_absolute;
	struct wl_listener button;
	struct wl_listener axis;
	struct wl_listener frame;
	struct wl_listener set_cursor;
	struct wl_listener set_shape;
	struct wl_list members; // member.link
};

// One device that is plugged in.
struct member {
	struct wl_list link;
	struct poop_pointers *pointers;
	struct wlr_pointer *pointer;
	struct wl_listener destroy;
	struct wl_listener monitor_destroy; // of the only one that it can reach
};

static void show_usual_cursor(struct poop_pointers *pointers) {
	wlr_cursor_set_xcursor(pointers->cursor, pointers->theme, "default");
}

// Whether an app is being dragged in, so that it keeps the pointer even if the
// cursor leaves it. Otherwise, one could not select text up to the edge.
static bool is_held(const struct wlr_seat *seat) {
	const struct wlr_surface *surface = seat->pointer_state.focused_surface;
	return seat->pointer_state.button_count > 0 && surface != NULL &&
		surface->mapped;
}

// The part of an app below the cursor, or NULL.
static struct wlr_surface *find_surface(
	const struct poop_pointers *pointers, double *x, double *y) {
	const struct wlr_cursor *cursor = pointers->cursor;
	struct wlr_scene_node *node = wlr_scene_node_at(
		&pointers->scene->tree.node, cursor->x, cursor->y, x, y);
	if (node == NULL || node->type != WLR_SCENE_NODE_BUFFER)
		return NULL;
	const struct wlr_scene_surface *surface =
		wlr_scene_surface_try_from_buffer(wlr_scene_buffer_from_node(node));
	return surface != NULL ? surface->surface : NULL;
}

// Tells drags what is below the cursor, even if an app keeps the pointer.
static struct wlr_surface *watch(
	const struct poop_pointers *pointers, double *x, double *y, uint32_t time) {
	const struct wlr_seat *seat = pointers->seat;
	struct wlr_surface *surface = find_surface(pointers, x, y);
	poop_drags_watch(pointers->drags,
		is_held(seat) ? seat->pointer_state.focused_surface : NULL, surface, *x,
		*y, time);
	return surface;
}

// Tells the app below the cursor where that is.
static void point(struct poop_pointers *pointers, uint32_t time) {
	struct wlr_seat *seat = pointers->seat;
	const struct wlr_cursor *cursor = pointers->cursor;
	if (wl_list_empty(&pointers->members) || pointers->grab.move != NULL)
		return;
	poop_drags_move(pointers->drags, cursor->x, cursor->y);
	double x = 0;
	double y = 0;
	struct wlr_surface *surface = watch(pointers, &x, &y, time);
	if (poop_drags_waits(pointers->drags))
		return;
	if (!is_held(seat)) {
		surface = poop_drags_find(pointers->drags, surface);
		if (surface == NULL) {
			show_usual_cursor(pointers);
			wlr_seat_pointer_notify_clear_focus(seat);
			return;
		}
		pointers->origin_x = cursor->x - x;
		pointers->origin_y = cursor->y - y;
		wlr_seat_pointer_notify_enter(seat, surface, x, y);
	}
	wlr_seat_pointer_notify_motion(seat, time, cursor->x - pointers->origin_x,
		cursor->y - pointers->origin_y);
}

void poop_pointers_look_again(struct poop_pointers *pointers) {
	const struct wlr_seat_pointer_state *state = &pointers->seat->pointer_state;
	const struct wlr_surface *surface = state->focused_surface;
	double x = state->sx;
	double y = state->sy;
	point(pointers, (uint32_t)poop_now_ms());
	// Apps wait for the end of a frame, but not for one without anything in it.
	if (surface != NULL && surface == state->focused_surface &&
		(state->sx < x || state->sx > x || state->sy < y || state->sy > y))
		wlr_seat_pointer_notify_frame(pointers->seat);
}

// The cursor has moved.
static void follow(struct poop_pointers *pointers, uint32_t time) {
	const struct poop_grab *grab = &pointers->grab;
	const struct wlr_cursor *cursor = pointers->cursor;
	if (grab->move != NULL)
		grab->move(grab->data, cursor->x, cursor->y);
	else
		point(pointers, time);
}

static void handle_motion(struct wl_listener *listener, void *data) {
	struct poop_pointers *pointers =
		wl_container_of(listener, pointers, motion);
	const struct wlr_pointer_motion_event *event = data;
	wlr_cursor_move(pointers->cursor, &event->pointer->base, event->delta_x,
		event->delta_y);
	follow(pointers, event->time_msec);
}

// From devices that know where they are, such as that of a virtual machine.
static void handle_motion_absolute(struct wl_listener *listener, void *data) {
	struct poop_pointers *pointers =
		wl_container_of(listener, pointers, motion_absolute);
	const struct wlr_pointer_motion_absolute_event *event = data;
	wlr_cursor_warp_absolute(
		pointers->cursor, &event->pointer->base, event->x, event->y);
	follow(pointers, event->time_msec);
}

void poop_pointers_grab(struct poop_pointers *pointers,
	const struct poop_grab *grab, const char *shape) {
	struct wlr_seat *seat = pointers->seat;
	const struct wlr_seat_pointer_state *state = &seat->pointer_state;
	pointers->grab = *grab;
	// An app may have got others since the one that it asks for.
	pointers->grab_button =
		state->button_count > 0 ? state->grab_button : pointers->last_button;
	wlr_seat_pointer_end_grab(seat);
	wlr_seat_keyboard_end_grab(seat);
	wlr_seat_pointer_notify_clear_focus(seat);
	wlr_cursor_set_xcursor(pointers->cursor, pointers->theme, shape);
}

void poop_pointers_end_grab(struct poop_pointers *pointers) {
	pointers->grab = (struct poop_grab){0};
}

const struct wlr_cursor *poop_pointers_cursor(
	const struct poop_pointers *pointers) {
	return pointers->cursor;
}

// Whether this press lets a window follow the mouse, so that it is not for an
// app.
static bool begin_grip(const struct poop_pointers *pointers, uint32_t button) {
	struct wlr_seat *seat = pointers->seat;
	const struct wlr_cursor *cursor = pointers->cursor;
	const struct poop_input_handler *handler = &pointers->handler;
	if (seat->pointer_state.button_count > 0 || seat->drag != NULL)
		return false;
	enum poop_grip grip =
		poop_shortcut_find_grip(button, poop_seat_modifiers(seat));
	return grip != POOP_GRIP_NONE &&
		handler->grip(handler->data, grip, cursor->x, cursor->y);
}

// While something else has the mouse, apps only have to let go of the buttons
// that they know. The seat ignores the others.
static void handle_grabbed_button(struct poop_pointers *pointers,
	const struct wlr_pointer_button_event *event) {
	if (event->state == WL_POINTER_BUTTON_STATE_PRESSED)
		return;
	wlr_seat_pointer_notify_button(
		pointers->seat, event->time_msec, event->button, event->state);
	if (event->button != pointers->grab_button)
		return;
	const struct poop_grab grab = pointers->grab;
	poop_pointers_end_grab(pointers);
	grab.end(grab.data);
	point(pointers, event->time_msec);
}

static void handle_button(struct wl_listener *listener, void *data) {
	struct poop_pointers *pointers =
		wl_container_of(listener, pointers, button);
	struct wlr_seat *seat = pointers->seat;
	const struct wlr_pointer_button_event *event = data;
	const struct wlr_cursor *cursor = pointers->cursor;
	bool is_press = event->state == WL_POINTER_BUTTON_STATE_PRESSED;
	if (is_press)
		poop_press_begin(pointers->press);
	if (pointers->grab.move != NULL) {
		handle_grabbed_button(pointers, event);
		return;
	}
	if (is_press) {
		poop_drags_give_up(pointers->drags);
		pointers->last_button = event->button;
		if (begin_grip(pointers, event->button))
			return;
	}
	if (is_press && !is_held(seat) && seat->drag == NULL) {
		pointers->handler.click(pointers->handler.data, cursor->x, cursor->y);
		// A menu may have closed, and so given the pointer back.
		point(pointers, event->time_msec);
	}
	wlr_seat_pointer_notify_button(
		seat, event->time_msec, event->button, event->state);
	double x = 0;
	double y = 0;
	(void)watch(pointers, &x, &y, event->time_msec);
	if (is_press) {
		poop_press_give(pointers->press, seat->pointer_state.focused_client);
		return;
	}
	poop_drags_settle(pointers->drags);
	point(pointers, event->time_msec); // it may have been dragged out
}

static void handle_axis(struct wl_listener *listener, void *data) {
	struct poop_pointers *pointers = wl_container_of(listener, pointers, axis);
	const struct wlr_pointer_axis_event *event = data;
	wlr_seat_pointer_notify_axis(pointers->seat, event->time_msec,
		event->orientation, event->delta, event->delta_discrete, event->source,
		event->relative_direction);
}

// The events before it belong together.
static void handle_frame(struct wl_listener *listener, void *data) {
	(void)data;
	struct poop_pointers *pointers = wl_container_of(listener, pointers, frame);
	wlr_seat_pointer_notify_frame(pointers->seat);
}

static void handle_set_cursor(struct wl_listener *listener, void *data) {
	struct poop_pointers *pointers =
		wl_container_of(listener, pointers, set_cursor);
	const struct wlr_seat_pointer_request_set_cursor_event *event = data;
	// Any app can ask, but only one has the cursor.
	if (event->seat_client != pointers->seat->pointer_state.focused_client)
		return;
	wlr_cursor_set_surface(
		pointers->cursor, event->surface, event->hotspot_x, event->hotspot_y);
}

// The same with a cursor from our theme, so that all apps have the same ones.
static void handle_set_shape(struct wl_listener *listener, void *data) {
	struct poop_pointers *pointers =
		wl_container_of(listener, pointers, set_shape);
	const struct wlr_cursor_shape_manager_v1_request_set_shape_event *event =
		data;
	if (event->seat_client != pointers->seat->pointer_state.focused_client)
		return;
	wlr_cursor_set_xcursor(pointers->cursor, pointers->theme,
		wlr_cursor_shape_v1_name(event->shape));
}

// The cursor would go on using it.
static void handle_monitor_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct member *member = wl_container_of(listener, member, monitor_destroy);
	wl_list_remove(&member->monitor_destroy.link);
	wl_list_init(&member->monitor_destroy.link);
	wlr_cursor_map_input_to_output(
		member->pointers->cursor, &member->pointer->base, NULL);
}

static void forget(struct member *member) {
	wl_list_remove(&member->monitor_destroy.link);
	wl_list_remove(&member->destroy.link);
	wl_list_remove(&member->link);
	free(member);
}

static void handle_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct member *member = wl_container_of(listener, member, destroy);
	struct poop_pointers *pointers = member->pointers;
	forget(member);
	// wlroots has released its buttons, but that needs an end, too.
	wlr_seat_pointer_notify_frame(pointers->seat);
	if (!wl_list_empty(&pointers->members))
		return;
	wlr_seat_pointer_notify_clear_focus(pointers->seat);
	wlr_cursor_unset_image(pointers->cursor);
	poop_seat_offer(pointers->seat, WL_SEAT_CAPABILITY_POINTER, false);
}

void poop_pointers_add(struct poop_pointers *pointers,
	struct wlr_pointer *pointer, struct wlr_output *monitor) {
	struct member *member = calloc(1, sizeof(*member));
	if (member == NULL) {
		wlr_log(WLR_ERROR, "Pointer %s: out of memory", pointer->base.name);
		return;
	}
	member->pointers = pointers;
	member->pointer = pointer;
	wlr_cursor_attach_input_device(pointers->cursor, &pointer->base);
	wl_list_init(&member->monitor_destroy.link);
	if (monitor != NULL) {
		wlr_cursor_map_input_to_output(
			pointers->cursor, &pointer->base, monitor);
		member->monitor_destroy.notify = handle_monitor_destroy;
		wl_signal_add(&monitor->events.destroy, &member->monitor_destroy);
	}
	member->destroy.notify = handle_destroy;
	wl_signal_add(&pointer->base.events.destroy, &member->destroy);
	bool is_first = wl_list_empty(&pointers->members);
	wl_list_insert(&pointers->members, &member->link);
	poop_seat_offer(pointers->seat, WL_SEAT_CAPABILITY_POINTER, true);
	if (is_first) {
		show_usual_cursor(pointers);
		poop_pointers_look_again(pointers);
	}
}

static struct wlr_xcursor_manager *load_theme(void) {
	const char *text = getenv("XCURSOR_SIZE");
	int size = USUAL_SIZE;
	if (text != NULL && !poop_number_parse(text, 1, LARGEST_SIZE, &size))
		wlr_log(WLR_ERROR, "The cursor size in $XCURSOR_SIZE is not usable");
	// If there is no such theme, wlroots has a cursor of its own.
	return wlr_xcursor_manager_create(getenv("XCURSOR_THEME"), (uint32_t)size);
}

enum poop_error poop_pointers_create(struct poop_pointers **out,
	struct wlr_seat *seat, struct wlr_output_layout *layout,
	struct wlr_scene *scene, struct poop_drags *drags, struct poop_press *press,
	const struct poop_input_handler *handler) {
	*out = NULL;
	struct poop_pointers *pointers = calloc(1, sizeof(*pointers));
	if (pointers == NULL)
		return POOP_ERR_MEMORY;
	pointers->seat = seat;
	pointers->scene = scene;
	pointers->drags = drags;
	pointers->press = press;
	pointers->handler = *handler;
	wl_list_init(&pointers->members);
	pointers->theme = load_theme();
	// The display owns this.
	struct wlr_cursor_shape_manager_v1 *shapes =
		wlr_cursor_shape_manager_v1_create(seat->display, SHAPES_VERSION);
	if (pointers->theme != NULL && shapes != NULL)
		pointers->cursor = wlr_cursor_create();
	if (shapes == NULL || pointers->cursor == NULL) {
		poop_pointers_destroy(pointers);
		return POOP_ERR_MEMORY;
	}
	struct wlr_cursor *cursor = pointers->cursor;
	wlr_cursor_attach_output_layout(cursor, layout);
	pointers->motion.notify = handle_motion;
	wl_signal_add(&cursor->events.motion, &pointers->motion);
	pointers->motion_absolute.notify = handle_motion_absolute;
	wl_signal_add(&cursor->events.motion_absolute, &pointers->motion_absolute);
	pointers->button.notify = handle_button;
	wl_signal_add(&cursor->events.button, &pointers->button);
	pointers->axis.notify = handle_axis;
	wl_signal_add(&cursor->events.axis, &pointers->axis);
	pointers->frame.notify = handle_frame;
	wl_signal_add(&cursor->events.frame, &pointers->frame);
	pointers->set_cursor.notify = handle_set_cursor;
	wl_signal_add(&seat->events.request_set_cursor, &pointers->set_cursor);
	pointers->set_shape.notify = handle_set_shape;
	wl_signal_add(&shapes->events.request_set_shape, &pointers->set_shape);
	*out = pointers;
	return POOP_OK;
}

void poop_pointers_destroy(struct poop_pointers *pointers) {
	if (pointers == NULL)
		return;
	struct member *member = NULL;
	struct member *next = NULL;
	wl_list_for_each_safe(member, next, &pointers->members, link)
		forget(member);
	if (pointers->cursor != NULL) {
		wl_list_remove(&pointers->motion.link);
		wl_list_remove(&pointers->motion_absolute.link);
		wl_list_remove(&pointers->button.link);
		wl_list_remove(&pointers->axis.link);
		wl_list_remove(&pointers->frame.link);
		wl_list_remove(&pointers->set_cursor.link);
		wl_list_remove(&pointers->set_shape.link);
		wlr_cursor_destroy(pointers->cursor);
	}
	if (pointers->theme != NULL)
		wlr_xcursor_manager_destroy(pointers->theme);
	free(pointers);
}

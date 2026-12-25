#include "poopwm/platform/pointer.h"

#include "poopwm/core/error.h"
#include "poopwm/core/number.h"
#include "poopwm/platform/seat.h"

#include <wayland-server-core.h>
#include <wayland-server-protocol.h>
#include <wayland-util.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_input_device.h>
#include <wlr/types/wlr_pointer.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_xcursor_manager.h>
#include <wlr/util/log.h>

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

enum {
	USUAL_SIZE = 24, // as most themes and programs have it
	LARGEST_SIZE = 512,
};

struct poop_pointers {
	struct wlr_seat *seat;
	struct wlr_xcursor_manager *theme;
	struct wlr_cursor *cursor;
	struct wl_listener motion;
	struct wl_listener motion_absolute;
	struct wl_listener button;
	struct wl_listener axis;
	struct wl_listener frame;
	struct wl_list members; // member.link
};

// One device that is plugged in.
struct member {
	struct wl_list link;
	struct poop_pointers *pointers;
	struct wl_listener destroy;
};

static void handle_motion(struct wl_listener *listener, void *data) {
	struct poop_pointers *pointers =
		wl_container_of(listener, pointers, motion);
	const struct wlr_pointer_motion_event *event = data;
	wlr_cursor_move(pointers->cursor, &event->pointer->base, event->delta_x,
		event->delta_y);
}

// From devices that know where they are, such as that of a virtual machine.
static void handle_motion_absolute(struct wl_listener *listener, void *data) {
	struct poop_pointers *pointers =
		wl_container_of(listener, pointers, motion_absolute);
	const struct wlr_pointer_motion_absolute_event *event = data;
	wlr_cursor_warp_absolute(
		pointers->cursor, &event->pointer->base, event->x, event->y);
}

static void handle_button(struct wl_listener *listener, void *data) {
	struct poop_pointers *pointers =
		wl_container_of(listener, pointers, button);
	const struct wlr_pointer_button_event *event = data;
	wlr_seat_pointer_notify_button(
		pointers->seat, event->time_msec, event->button, event->state);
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

static void forget(struct member *member) {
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
	wlr_cursor_unset_image(pointers->cursor);
	poop_seat_offer(pointers->seat, WL_SEAT_CAPABILITY_POINTER, false);
}

void poop_pointers_add(
	struct poop_pointers *pointers, struct wlr_pointer *pointer) {
	struct member *member = calloc(1, sizeof(*member));
	if (member == NULL) {
		wlr_log(WLR_ERROR, "Pointer %s: out of memory", pointer->base.name);
		return;
	}
	member->pointers = pointers;
	wlr_cursor_attach_input_device(pointers->cursor, &pointer->base);
	member->destroy.notify = handle_destroy;
	wl_signal_add(&pointer->base.events.destroy, &member->destroy);
	wl_list_insert(&pointers->members, &member->link);
	wlr_cursor_set_xcursor(pointers->cursor, pointers->theme, "default");
	poop_seat_offer(pointers->seat, WL_SEAT_CAPABILITY_POINTER, true);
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
	struct wlr_seat *seat, struct wlr_output_layout *layout) {
	*out = NULL;
	struct poop_pointers *pointers = calloc(1, sizeof(*pointers));
	if (pointers == NULL)
		return POOP_ERR_MEMORY;
	pointers->seat = seat;
	wl_list_init(&pointers->members);
	pointers->theme = load_theme();
	if (pointers->theme != NULL)
		pointers->cursor = wlr_cursor_create();
	if (pointers->cursor == NULL) {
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
		wlr_cursor_destroy(pointers->cursor);
	}
	if (pointers->theme != NULL)
		wlr_xcursor_manager_destroy(pointers->theme);
	free(pointers);
}

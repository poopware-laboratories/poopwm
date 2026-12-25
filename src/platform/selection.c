#include "poopwm/platform/selection.h"

#include "poopwm/core/error.h"

#include <wayland-server-core.h>
#include <wayland-util.h>
#include <wlr/types/wlr_data_control_v1.h>
#include <wlr/types/wlr_data_device.h>
#include <wlr/types/wlr_ext_data_control_v1.h>
#include <wlr/types/wlr_primary_selection.h>
#include <wlr/types/wlr_primary_selection_v1.h>
#include <wlr/types/wlr_seat.h>

#include <stddef.h>
#include <stdlib.h>

struct poop_selections {
	struct wlr_seat *seat;
	struct wl_listener copy;
	struct wl_listener select;
};

// wlroots has checked that the app got the event that it names, such as a
// click, and that nobody has copied anything since.
static void handle_copy(struct wl_listener *listener, void *data) {
	struct poop_selections *selections =
		wl_container_of(listener, selections, copy);
	const struct wlr_seat_request_set_selection_event *event = data;
	wlr_seat_set_selection(selections->seat, event->source, event->serial);
}

static void handle_select(struct wl_listener *listener, void *data) {
	struct poop_selections *selections =
		wl_container_of(listener, selections, select);
	const struct wlr_seat_request_set_primary_selection_event *event = data;
	wlr_seat_set_primary_selection(
		selections->seat, event->source, event->serial);
}

enum poop_error poop_selections_create(struct poop_selections **out,
	struct wl_display *display, struct wlr_seat *seat) {
	*out = NULL;
	// The display owns all of these. The last two are the same protocol under
	// its new and its old name, and clipboard managers use either.
	if (wlr_data_device_manager_create(display) == NULL ||
		wlr_primary_selection_v1_device_manager_create(display) == NULL ||
		wlr_ext_data_control_manager_v1_create(display, 1) == NULL ||
		wlr_data_control_manager_v1_create(display) == NULL)
		return POOP_ERR_MEMORY;
	struct poop_selections *selections = calloc(1, sizeof(*selections));
	if (selections == NULL)
		return POOP_ERR_MEMORY;
	selections->seat = seat;
	selections->copy.notify = handle_copy;
	wl_signal_add(&seat->events.request_set_selection, &selections->copy);
	selections->select.notify = handle_select;
	wl_signal_add(
		&seat->events.request_set_primary_selection, &selections->select);
	*out = selections;
	return POOP_OK;
}

void poop_selections_destroy(struct poop_selections *selections) {
	if (selections == NULL)
		return;
	wl_list_remove(&selections->copy.link);
	wl_list_remove(&selections->select.link);
	free(selections);
}

#include "poopwm/platform/input.h"

#include "poopwm/core/error.h"
#include "poopwm/platform/drag.h"
#include "poopwm/platform/idle.h"
#include "poopwm/platform/keyboard.h"
#include "poopwm/platform/pointer.h"
#include "poopwm/platform/press.h"
#include "poopwm/platform/selection.h"
#include "poopwm/platform/virtual_input.h"

#include <wayland-server-core.h>
#include <wayland-util.h>
#include <wlr/backend.h>
#include <wlr/types/wlr_input_device.h>
#include <wlr/types/wlr_keyboard.h>
#include <wlr/types/wlr_pointer.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/util/log.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

struct poop_input {
	struct wlr_seat *seat;
	struct poop_press *press;
	struct poop_idle *idle;
	struct poop_keyboards *keyboards;
	struct poop_selections *selections;
	struct poop_drags *drags;
	struct poop_pointers *pointers;
	struct poop_virtual_input *programs;
	struct wlr_surface *focus; // gets the keys unless a drag is going on
	bool watches_backend;
	struct wl_listener new_input;
	struct wl_listener backend_destroy;
};

static void handle_new_input(struct wl_listener *listener, void *data) {
	struct poop_input *input = wl_container_of(listener, input, new_input);
	struct wlr_input_device *device = data;
	poop_idle_watch(input->idle, device);
	switch (device->type) {
	case WLR_INPUT_DEVICE_KEYBOARD:
		poop_keyboards_add(
			input->keyboards, wlr_keyboard_from_input_device(device));
		return;
	case WLR_INPUT_DEVICE_POINTER:
		poop_pointers_add(
			input->pointers, wlr_pointer_from_input_device(device), NULL);
		return;
	case WLR_INPUT_DEVICE_TOUCH:
	case WLR_INPUT_DEVICE_TABLET:
	case WLR_INPUT_DEVICE_TABLET_PAD:
	case WLR_INPUT_DEVICE_SWITCH:
		break;
	}
	wlr_log(WLR_INFO, "Input device %s: not supported yet", device->name);
}

static void forget_backend(struct poop_input *input) {
	if (!input->watches_backend)
		return;
	input->watches_backend = false;
	wl_list_remove(&input->new_input.link);
	wl_list_remove(&input->backend_destroy.link);
}

static void handle_backend_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct poop_input *input =
		wl_container_of(listener, input, backend_destroy);
	forget_backend(input);
}

static void handle_drag_begin(void *data) {
	const struct poop_input *input = data;
	poop_pointers_look_again(input->pointers);
}

// Usually, no app got any keys or the pointer meanwhile, and the focus may have
// moved. The app also has to learn which keys are held now.
static void handle_drag_end(void *data, bool has_kept_keys) {
	struct poop_input *input = data;
	if (!has_kept_keys)
		poop_keyboards_focus(input->keyboards, NULL);
	poop_keyboards_focus(input->keyboards, input->focus);
	poop_pointers_look_again(input->pointers);
}

enum poop_error poop_input_create(struct poop_input **out,
	struct wl_display *display, struct wlr_backend *backend,
	struct wlr_output_layout *layout, struct wlr_scene *scene,
	const struct poop_input_handler *handler) {
	*out = NULL;
	struct poop_input *input = calloc(1, sizeof(*input));
	if (input == NULL)
		return POOP_ERR_MEMORY;
	enum poop_error error = POOP_ERR_MEMORY;
	input->seat = wlr_seat_create(display, "seat0");
	input->press = poop_press_create(display);
	if (input->seat != NULL)
		input->idle = poop_idle_create(display, input->seat, layout, scene);
	if (input->press != NULL && input->idle != NULL)
		error = poop_keyboards_create(
			&input->keyboards, input->seat, input->press, handler);
	if (error == POOP_OK)
		error =
			poop_selections_create(&input->selections, display, input->seat);
	const struct poop_drags_handler drags = {
		.began = handle_drag_begin, .ended = handle_drag_end, .data = input};
	if (error == POOP_OK)
		error = poop_drags_create(&input->drags, input->seat, scene, &drags);
	if (error == POOP_OK)
		error = poop_pointers_create(&input->pointers, input->seat, layout,
			scene, input->drags, input->press, handler);
	if (error == POOP_OK) {
		input->programs = poop_virtual_input_create(
			display, input->idle, input->keyboards, input->pointers);
		if (input->programs == NULL)
			error = POOP_ERR_MEMORY;
	}
	if (error != POOP_OK) {
		poop_input_destroy(input);
		return error;
	}
	input->new_input.notify = handle_new_input;
	wl_signal_add(&backend->events.new_input, &input->new_input);
	input->backend_destroy.notify = handle_backend_destroy;
	wl_signal_add(&backend->events.destroy, &input->backend_destroy);
	input->watches_backend = true;
	*out = input;
	return POOP_OK;
}

struct wlr_seat *poop_input_seat(const struct poop_input *input) {
	return input->seat;
}

const struct poop_press *poop_input_press(const struct poop_input *input) {
	return input->press;
}

void poop_input_focus(struct poop_input *input, struct wlr_surface *surface) {
	input->focus = surface;
	if (input->seat->drag != NULL ||
		surface == input->seat->keyboard_state.focused_surface)
		return;
	// While a menu is open, its app would keep the keys. Some menus have only
	// those, because they opened during a drag.
	wlr_seat_pointer_end_grab(input->seat);
	wlr_seat_keyboard_end_grab(input->seat);
	poop_keyboards_focus(input->keyboards, surface);
}

bool poop_input_is_held(const struct poop_input *input,
	const struct wl_client *client, uint32_t serial) {
	struct wlr_seat *seat = input->seat;
	const struct wlr_seat_client *holder = seat->pointer_state.focused_client;
	return seat->drag == NULL && holder != NULL && holder->client == client &&
		wlr_seat_validate_pointer_grab_serial(seat, NULL, serial);
}

bool poop_input_is_pressed(
	const struct poop_input *input, const struct wlr_surface *surface) {
	const struct wlr_seat *seat = input->seat;
	return seat->drag == NULL && seat->pointer_state.button_count > 0 &&
		seat->pointer_state.focused_surface == surface;
}

void poop_input_set_drag_agent(
	struct poop_input *input, const struct poop_drag_agent *agent) {
	poop_drags_set_agent(input->drags, agent);
}

void poop_input_drop(struct poop_input *input, const struct wl_client *client) {
	poop_drags_drop(input->drags, client);
}

void poop_input_grab(
	struct poop_input *input, const struct poop_grab *grab, const char *shape) {
	poop_pointers_grab(input->pointers, grab, shape);
}

void poop_input_end_grab(struct poop_input *input) {
	poop_pointers_end_grab(input->pointers);
}

const struct wlr_cursor *poop_input_cursor(const struct poop_input *input) {
	return poop_pointers_cursor(input->pointers);
}

void poop_input_look_again(struct poop_input *input) {
	poop_pointers_look_again(input->pointers);
	poop_idle_look_again(input->idle);
}

void poop_input_destroy(struct poop_input *input) {
	if (input == NULL)
		return;
	forget_backend(input);
	poop_virtual_input_destroy(input->programs);
	poop_pointers_destroy(input->pointers);
	poop_drags_destroy(input->drags);
	poop_selections_destroy(input->selections);
	poop_keyboards_destroy(input->keyboards);
	poop_idle_destroy(input->idle);
	poop_press_destroy(input->press);
	wlr_seat_destroy(input->seat);
	free(input);
}

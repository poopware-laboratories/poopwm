#include "poopwm/platform/virtual_input.h"

#include "poopwm/platform/idle.h"
#include "poopwm/platform/keyboard.h"

#include <wayland-server-core.h>
#include <wayland-util.h>
#include <wlr/types/wlr_keyboard.h>
#include <wlr/types/wlr_virtual_keyboard_v1.h>
#include <wlr/types/wlr_virtual_pointer_v1.h>

#include <stddef.h>
#include <stdlib.h>

struct poop_virtual_input {
	struct poop_idle *idle;
	struct poop_keyboards *keyboards;
	struct poop_pointers *pointers;
	struct wl_listener new_keyboard;
};

static void handle_new_keyboard(struct wl_listener *listener, void *data) {
	struct poop_virtual_input *input =
		wl_container_of(listener, input, new_keyboard);
	struct wlr_virtual_keyboard_v1 *created = data;
	poop_idle_watch(input->idle, &created->keyboard.base);
	poop_keyboards_add_program(input->keyboards, &created->keyboard);
}

struct poop_virtual_input *poop_virtual_input_create(struct wl_display *display,
	struct poop_idle *idle, struct poop_keyboards *keyboards,
	struct poop_pointers *pointers) {
	// The display owns these two.
	struct wlr_virtual_keyboard_manager_v1 *keyboard_manager =
		wlr_virtual_keyboard_manager_v1_create(display);
	const struct wlr_virtual_pointer_manager_v1 *pointer_manager =
		wlr_virtual_pointer_manager_v1_create(display);
	if (keyboard_manager == NULL || pointer_manager == NULL)
		return NULL;
	struct poop_virtual_input *input = calloc(1, sizeof(*input));
	if (input == NULL)
		return NULL;
	input->idle = idle;
	input->keyboards = keyboards;
	input->pointers = pointers;
	input->new_keyboard.notify = handle_new_keyboard;
	wl_signal_add(
		&keyboard_manager->events.new_virtual_keyboard, &input->new_keyboard);
	return input;
}

void poop_virtual_input_destroy(struct poop_virtual_input *input) {
	if (input == NULL)
		return;
	wl_list_remove(&input->new_keyboard.link);
	free(input);
}

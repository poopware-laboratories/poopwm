#include "poopwm/platform/virtual_input.h"

#include <wlr/types/wlr_virtual_keyboard_v1.h>

#include <stddef.h>
#include <stdlib.h>

struct poop_virtual_input {
	struct poop_idle *idle;
	struct poop_keyboards *keyboards;
};

struct poop_virtual_input *poop_virtual_input_create(struct wl_display *display,
	struct poop_idle *idle, struct poop_keyboards *keyboards) {
	if (wlr_virtual_keyboard_manager_v1_create(display) == NULL)
		return NULL;
	struct poop_virtual_input *input = calloc(1, sizeof(*input));
	if (input == NULL)
		return NULL;
	input->idle = idle;
	input->keyboards = keyboards;
	return input;
}

void poop_virtual_input_destroy(struct poop_virtual_input *input) {
	free(input);
}

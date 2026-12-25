#include "poopwm/platform/input.h"

#include "poopwm/core/error.h"

#include <stddef.h>
#include <stdlib.h>

struct poop_input {
	struct wlr_seat *seat;
};

enum poop_error poop_input_create(struct poop_input **out,
	struct wl_display *display, struct wlr_backend *backend,
	poop_on_shortcut on_shortcut, void *data) {
	(void)display;
	(void)backend;
	(void)on_shortcut;
	(void)data;
	*out = calloc(1, sizeof(**out));
	return *out != NULL ? POOP_OK : POOP_ERR_MEMORY;
}

struct wlr_seat *poop_input_seat(const struct poop_input *input) {
	return input->seat;
}

void poop_input_destroy(struct poop_input *input) { free(input); }

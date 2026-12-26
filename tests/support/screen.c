#include "screen.h"

#include "poop_test.h"

#include <wayland-util.h>
#include <wlr/interfaces/wlr_output.h>
#include <wlr/types/wlr_output.h>

#include <limits.h>
#include <stdbool.h>
#include <stdint.h>

static bool test_state(
	struct wlr_output *output, const struct wlr_output_state *state) {
	struct poop_screen *screen = wl_container_of(output, screen, output);
	if ((state->committed & (uint32_t)WLR_OUTPUT_STATE_MODE) == 0)
		return true;
	assert_int_equal(state->mode_type, WLR_OUTPUT_STATE_MODE_FIXED);
	if (state->mode->refresh <= screen->limit)
		return true;
	screen->refusals++;
	return false;
}

static const struct wlr_output_impl implementation = {
	.destroy = wlr_output_finish,
	.commit = test_state,
};

void poop_screen_init(struct poop_screen *screen, struct wlr_backend *backend,
	struct wl_event_loop *loop) {
	*screen = (struct poop_screen){.limit = INT_MAX};
	wlr_output_init(&screen->output, backend, &implementation, loop, NULL);
	wlr_output_set_name(&screen->output, "SCREEN-1");
}

struct wlr_output_mode *poop_screen_add_mode(
	struct poop_screen *screen, int width, int height, int refresh) {
	assert_int_in_range(screen->mode_count, 0, 7);
	struct wlr_output_mode *mode = &screen->modes[screen->mode_count++];
	*mode = (struct wlr_output_mode){
		.width = width, .height = height, .refresh = refresh};
	wl_list_insert(screen->output.modes.prev, &mode->link);
	return mode;
}

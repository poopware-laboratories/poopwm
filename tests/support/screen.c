#include "screen.h"

#include "poop_test.h"

#include <wayland-util.h>
#include <wlr/interfaces/wlr_output.h>
#include <wlr/types/wlr_output.h>

#include <drm_fourcc.h>
#include <limits.h>
#include <stdbool.h>
#include <stdint.h>

static bool has(const struct wlr_output_state *state, uint32_t field) {
	return (state->committed & field) != 0;
}

// wlroots asks several times about the same mode, to find a buffer that fits.
static bool test_state(
	struct wlr_output *output, const struct wlr_output_state *state) {
	struct poop_screen *screen = wl_container_of(output, screen, output);
	if (has(state, WLR_OUTPUT_STATE_MODE)) {
		assert_int_equal(state->mode_type, WLR_OUTPUT_STATE_MODE_FIXED);
		if (state->mode->refresh > screen->limit) {
			if (screen->refused != state->mode)
				screen->refusals++;
			screen->refused = state->mode;
			return false;
		}
	}
	// NOLINTNEXTLINE(bugprone-signed-bitwise): a macro of libdrm
	const uint32_t ten_bits = DRM_FORMAT_XRGB2101010;
	if (has(state, WLR_OUTPUT_STATE_RENDER_FORMAT) &&
		state->render_format == ten_bits) {
		screen->was_asked_for_ten_bits = true;
		if (screen->refuses_ten_bits)
			return false;
	}
	if (state->tearing_page_flip) {
		screen->was_asked_to_tear = true;
		if (screen->refuses_to_tear)
			return false;
	}
	bool varies = has(state, WLR_OUTPUT_STATE_ADAPTIVE_SYNC_ENABLED) &&
		state->adaptive_sync_enabled;
	return !varies ||
		(output->adaptive_sync_supported && !screen->refuses_to_vary);
}

static bool commit_state(
	struct wlr_output *output, const struct wlr_output_state *state) {
	struct poop_screen *screen = wl_container_of(output, screen, output);
	if (has(state, WLR_OUTPUT_STATE_ADAPTIVE_SYNC_ENABLED))
		output->adaptive_sync_status = state->adaptive_sync_enabled
			? WLR_OUTPUT_ADAPTIVE_SYNC_ENABLED
			: WLR_OUTPUT_ADAPTIVE_SYNC_DISABLED;
	if (has(state, WLR_OUTPUT_STATE_BUFFER))
		screen->pictures++;
	if (state->tearing_page_flip)
		screen->torn++;
	return true;
}

static const struct wlr_output_impl implementation = {
	.destroy = wlr_output_finish,
	.test = test_state,
	.commit = commit_state,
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

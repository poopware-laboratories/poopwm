#include "poopwm/platform/monitor.h"

#include "poopwm/core/mode.h"

#include <wayland-util.h>
#include <wlr/backend.h>
#include <wlr/config.h>
#include <wlr/render/pixman.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/util/log.h>
#if WLR_HAS_DRM_BACKEND
#include <wlr/backend/drm.h>
#endif

#include <drm.h>
#include <drm_fourcc.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <xf86drm.h>

// NOLINTBEGIN(bugprone-signed-bitwise): macros of libdrm
static const uint32_t eight_bits = DRM_FORMAT_XRGB8888;
static const uint32_t ten_bits = DRM_FORMAT_XRGB2101010;
// NOLINTEND(bugprone-signed-bitwise): macros of libdrm

// Without a mode, the monitor keeps its size.
static bool try_format(
	struct wlr_output *output, struct wlr_output_mode *mode, uint32_t format) {
	struct wlr_output_state state;
	wlr_output_state_init(&state);
	wlr_output_state_set_enabled(&state, true);
	wlr_output_state_set_render_format(&state, format);
	if (mode != NULL)
		wlr_output_state_set_mode(&state, mode);
	bool has_worked = wlr_output_commit_state(output, &state);
	wlr_output_state_finish(&state);
	return has_worked;
}

// Drawing in software takes many times as long with ten bits.
static bool try_mode(struct wlr_output *output, struct wlr_output_mode *mode) {
	if (!wlr_renderer_is_pixman(output->renderer) &&
		try_format(output, mode, ten_bits))
		return true;
	return try_format(output, mode, eight_bits);
}

static bool try_mode_at(struct wlr_output *output, int index) {
	struct wlr_output_mode *mode = NULL;
	wl_list_for_each(mode, &output->modes, link) {
		if (index-- > 0)
			continue;
		bool has_worked = try_mode(output, mode);
		const char *depth =
			output->render_format == ten_bits ? ", 10 bits" : ", 8 bits";
		wlr_log(WLR_INFO, "Output %s: %dx%d at %.3f Hz%s", output->name,
			mode->width, mode->height, mode->refresh / 1000.0,
			has_worked ? depth : " does not work");
		return has_worked;
	}
	return false;
}

bool poop_monitor_switch_on(struct wlr_output *output) {
	int count = wl_list_length(&output->modes);
	if (count == 0)
		return try_format(output, NULL, eight_bits);
	struct poop_mode *modes = calloc((size_t)count, sizeof(*modes));
	if (modes == NULL)
		return false;
	struct poop_mode *next = modes;
	const struct wlr_output_mode *mode = NULL;
	wl_list_for_each(mode, &output->modes, link) {
		*next++ = (struct poop_mode){
			.width = mode->width,
			.height = mode->height,
			.refresh = mode->refresh,
			.is_preferred = mode->preferred,
		};
	}
	int index = poop_mode_next(modes, count, -1);
	while (index >= 0 && !try_mode_at(output, index))
		index = poop_mode_next(modes, count, index);
	free(modes);
	return index >= 0;
}

// Whether to ask at all. wlroots logs an error for each picture that a driver
// can't tear.
static bool can_tear(const struct wlr_output *output) {
#if WLR_HAS_DRM_BACKEND
	if (wlr_output_is_drm(output)) {
		uint64_t has_it = 0;
		int gpu = wlr_backend_get_drm_fd(output->backend);
		return drmGetCap(gpu, DRM_CAP_ATOMIC_ASYNC_PAGE_FLIP, &has_it) == 0 &&
			has_it == 1;
	}
#endif
	(void)output;
	return true;
}

static bool try_to_vary(
	struct wlr_output *output, struct wlr_output_state *state, bool varies) {
	wlr_output_state_set_adaptive_sync_enabled(state, varies);
	if (wlr_output_test_state(output, state))
		return true;
	state->committed &= ~(uint32_t)WLR_OUTPUT_STATE_ADAPTIVE_SYNC_ENABLED;
	return false;
}

static void try_to_tear(
	struct wlr_output *output, struct wlr_output_state *state) {
	if ((state->committed & (uint32_t)WLR_OUTPUT_STATE_BUFFER) == 0)
		return;
	state->tearing_page_flip = true;
	state->tearing_page_flip = wlr_output_test_state(output, state);
}

bool poop_monitor_draw(
	struct wlr_scene_output *scene_output, enum poop_pace pace) {
	// Each picture asks for the next, so one without news would never end.
	if (!wlr_scene_output_needs_frame(scene_output))
		return true;
	struct wlr_output *output = scene_output->output;
	bool may_vary = pace != POOP_PACE_STEADY;
	bool varies =
		output->adaptive_sync_status == WLR_OUTPUT_ADAPTIVE_SYNC_ENABLED;
	bool changes = varies != may_vary && output->adaptive_sync_supported;
	bool may_tear = pace == POOP_PACE_TEARING && can_tear(output);
	if (!changes && !may_tear)
		return wlr_scene_output_commit(scene_output, NULL);
	struct wlr_output_state state;
	wlr_output_state_init(&state);
	bool has_worked = wlr_scene_output_build_state(scene_output, &state, NULL);
	if (has_worked) {
		changes = changes && try_to_vary(output, &state, may_vary);
		// Drivers refuse to tear while something else changes.
		if (may_tear && !changes)
			try_to_tear(output, &state);
		has_worked = wlr_output_commit_state(output, &state);
	}
	wlr_output_state_finish(&state);
	return has_worked;
}

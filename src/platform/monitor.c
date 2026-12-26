#include "poopwm/platform/monitor.h"

#include "poopwm/core/mode.h"

#include <wayland-util.h>
#include <wlr/types/wlr_output.h>
#include <wlr/util/log.h>

#include <stddef.h>
#include <stdlib.h>

// Without a mode, the monitor keeps its size.
static bool try_mode(struct wlr_output *output, struct wlr_output_mode *mode) {
	struct wlr_output_state state;
	wlr_output_state_init(&state);
	wlr_output_state_set_enabled(&state, true);
	if (mode != NULL)
		wlr_output_state_set_mode(&state, mode);
	bool has_worked = wlr_output_commit_state(output, &state);
	wlr_output_state_finish(&state);
	return has_worked;
}

static bool try_mode_at(struct wlr_output *output, int index) {
	struct wlr_output_mode *mode = NULL;
	wl_list_for_each(mode, &output->modes, link) {
		if (index-- > 0)
			continue;
		bool has_worked = try_mode(output, mode);
		wlr_log(WLR_INFO, "Output %s: %dx%d at %.3f Hz%s", output->name,
			mode->width, mode->height, mode->refresh / 1000.0,
			has_worked ? "" : " does not work");
		return has_worked;
	}
	return false;
}

bool poop_monitor_switch_on(struct wlr_output *output) {
	int count = wl_list_length(&output->modes);
	if (count == 0)
		return try_mode(output, NULL);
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

bool poop_monitor_draw(struct wlr_scene_output *scene_output, bool may_vary) {
	(void)scene_output;
	(void)may_vary;
	return false;
}

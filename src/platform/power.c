#include "poopwm/platform/power.h"

#include <wayland-server-core.h>
#include <wayland-util.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_output_power_management_v1.h>
#include <wlr/util/log.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>
#include <wlr-output-power-management-unstable-v1-protocol.h>

struct poop_power {
	struct wlr_output_layout *layout;
	struct wl_listener set_mode;
	void (*changed)(void *data);
	void *data;
};

// It keeps its place, so windows stay on it.
static void switch_monitor(
	const struct poop_power *power, struct wlr_output *output, bool on) {
	if (output->enabled == on)
		return;
	struct wlr_output_state state;
	wlr_output_state_init(&state);
	wlr_output_state_set_enabled(&state, on);
	bool has_worked = wlr_output_commit_state(output, &state);
	wlr_output_state_finish(&state);
	if (has_worked)
		power->changed(power->data);
	else
		wlr_log(WLR_ERROR, "Output %s: cannot be switched %s", output->name,
			on ? "on" : "off");
}

static void handle_set_mode(struct wl_listener *listener, void *data) {
	const struct poop_power *power = wl_container_of(listener, power, set_mode);
	const struct wlr_output_power_v1_set_mode_event *event = data;
	switch_monitor(
		power, event->output, event->mode == ZWLR_OUTPUT_POWER_V1_MODE_ON);
}

struct poop_power *poop_power_create(struct wl_display *display,
	struct wlr_output_layout *layout, void (*changed)(void *data), void *data) {
	// The display owns it.
	struct wlr_output_power_manager_v1 *manager =
		wlr_output_power_manager_v1_create(display);
	if (manager == NULL)
		return NULL;
	struct poop_power *power = calloc(1, sizeof(*power));
	if (power == NULL)
		return NULL;
	power->layout = layout;
	power->changed = changed;
	power->data = data;
	power->set_mode.notify = handle_set_mode;
	wl_signal_add(&manager->events.set_mode, &power->set_mode);
	return power;
}

void poop_power_wake(struct poop_power *power) {
	const struct wlr_output_layout_output *place = NULL;
	wl_list_for_each(place, &power->layout->outputs, link) {
		if (place->output->enabled)
			return;
	}
	wl_list_for_each(place, &power->layout->outputs, link)
		switch_monitor(power, place->output, true);
}

void poop_power_destroy(struct poop_power *power) {
	if (power == NULL)
		return;
	wl_list_remove(&power->set_mode.link);
	free(power);
}

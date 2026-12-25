#include "poopwm/platform/idle.h"

#include "poopwm/platform/power.h"

#include <wayland-server-core.h>
#include <wayland-server-protocol.h>
#include <wayland-util.h>
#include <wlr/types/wlr_idle_inhibit_v1.h>
#include <wlr/types/wlr_idle_notify_v1.h>
#include <wlr/types/wlr_input_device.h>
#include <wlr/types/wlr_keyboard.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_pointer.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/util/log.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>

enum { MOST_SIGNALS = 4 };

struct poop_idle {
	struct wlr_seat *seat;
	struct wlr_scene *scene;
	struct wlr_idle_notifier_v1 *notifier;
	struct poop_power *power;
	struct wl_list devices; // device.link
	struct wl_list requests; // request.link
	struct wl_listener new_request;
	struct wl_listener layout_change;
};

// Something that a device can do.
struct activity {
	struct poop_idle *idle;
	struct wl_listener happened;
};

struct device {
	struct wl_list link;
	struct activity activities[MOST_SIGNALS];
	size_t count; // of these
	struct wl_listener destroy;
};

// An app wants the screen to stay on while this surface can be seen.
struct request {
	struct wl_list link;
	struct poop_idle *idle;
	const struct wlr_surface *surface;
	struct wl_listener destroy;
};

static struct poop_idle *notice(struct wl_listener *listener) {
	const struct activity *activity =
		wl_container_of(listener, activity, happened);
	struct poop_idle *idle = activity->idle;
	wlr_idle_notifier_v1_notify_activity(idle->notifier, idle->seat);
	return idle;
}

static void handle_activity(struct wl_listener *listener, void *data) {
	(void)data;
	(void)notice(listener);
}

// Letting go doesn't switch monitors on. It would undo a shortcut that has just
// switched them off.
static void handle_key(struct wl_listener *listener, void *data) {
	const struct poop_idle *idle = notice(listener);
	const struct wlr_keyboard_key_event *event = data;
	if (event->state == WL_KEYBOARD_KEY_STATE_PRESSED)
		poop_power_wake(idle->power);
}

static void handle_button(struct wl_listener *listener, void *data) {
	const struct poop_idle *idle = notice(listener);
	const struct wlr_pointer_button_event *event = data;
	if (event->state == WL_POINTER_BUTTON_STATE_PRESSED)
		poop_power_wake(idle->power);
}

static void forget_device(struct device *device) {
	for (size_t i = 0; i < device->count; i++)
		wl_list_remove(&device->activities[i].happened.link);
	wl_list_remove(&device->destroy.link);
	wl_list_remove(&device->link);
	free(device);
}

static void handle_device_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct device *device = wl_container_of(listener, device, destroy);
	forget_device(device);
}

struct source {
	struct wl_signal *signal;
	wl_notify_func_t handle;
};

// Returns how many there are.
static size_t find_sources(
	struct wlr_input_device *base, struct source sources[MOST_SIGNALS]) {
	if (base->type == WLR_INPUT_DEVICE_KEYBOARD) {
		struct wlr_keyboard *keyboard = wlr_keyboard_from_input_device(base);
		sources[0] = (struct source){&keyboard->events.key, handle_key};
		return 1;
	}
	if (base->type != WLR_INPUT_DEVICE_POINTER)
		return 0;
	struct wlr_pointer *pointer = wlr_pointer_from_input_device(base);
	sources[0] = (struct source){&pointer->events.motion, handle_activity};
	sources[1] =
		(struct source){&pointer->events.motion_absolute, handle_activity};
	sources[2] = (struct source){&pointer->events.button, handle_button};
	sources[3] = (struct source){&pointer->events.axis, handle_activity};
	return 4;
}

void poop_idle_watch(struct poop_idle *idle, struct wlr_input_device *base) {
	struct source sources[MOST_SIGNALS];
	size_t count = find_sources(base, sources);
	if (count == 0)
		return;
	struct device *device = calloc(1, sizeof(*device));
	if (device == NULL) {
		wlr_log(WLR_ERROR,
			"Input device %s: out of memory, so the screen may go off while "
			"it is used",
			base->name);
		return;
	}
	device->count = count;
	for (size_t i = 0; i < count; i++) {
		struct activity *activity = &device->activities[i];
		activity->idle = idle;
		activity->happened.notify = sources[i].handle;
		wl_signal_add(sources[i].signal, &activity->happened);
	}
	device->destroy.notify = handle_device_destroy;
	wl_signal_add(&base->events.destroy, &device->destroy);
	wl_list_insert(&idle->devices, &device->link);
}

static bool has_request(
	const struct poop_idle *idle, const struct wlr_surface *surface) {
	const struct request *request = NULL;
	wl_list_for_each(request, &idle->requests, link) {
		if (request->surface == surface)
			return true;
	}
	return false;
}

struct look {
	const struct poop_idle *idle;
	bool has_found_one;
};

// The scene leaves hidden windows out. If something covers a picture, that is
// on no monitor.
static void look_at(struct wlr_scene_buffer *buffer, int x, int y, void *data) {
	(void)x;
	(void)y;
	struct look *look = data;
	const struct wlr_scene_surface *surface =
		wlr_scene_surface_try_from_buffer(buffer);
	if (surface != NULL && buffer->primary_output != NULL &&
		has_request(look->idle, surface->surface))
		look->has_found_one = true;
}

void poop_idle_look_again(struct poop_idle *idle) {
	struct look look = {.idle = idle};
	if (!wl_list_empty(&idle->requests))
		wlr_scene_node_for_each_buffer(&idle->scene->tree.node, look_at, &look);
	wlr_idle_notifier_v1_set_inhibited(idle->notifier, look.has_found_one);
}

static void forget_request(struct request *request) {
	wl_list_remove(&request->destroy.link);
	wl_list_remove(&request->link);
	free(request);
}

// This also happens when the surface goes.
static void handle_request_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct request *request = wl_container_of(listener, request, destroy);
	struct poop_idle *idle = request->idle;
	forget_request(request);
	poop_idle_look_again(idle);
}

static void handle_new_request(struct wl_listener *listener, void *data) {
	struct poop_idle *idle = wl_container_of(listener, idle, new_request);
	struct wlr_idle_inhibitor_v1 *inhibitor = data;
	struct request *request = calloc(1, sizeof(*request));
	if (request == NULL) {
		wlr_log(WLR_ERROR,
			"Out of memory, so the screen may go off during a video");
		return;
	}
	request->idle = idle;
	request->surface = inhibitor->surface;
	request->destroy.notify = handle_request_destroy;
	wl_signal_add(&inhibitor->events.destroy, &request->destroy);
	wl_list_insert(&idle->requests, &request->link);
	poop_idle_look_again(idle);
}

// Without any monitor, nothing is drawn that would lead to another look.
static void handle_layout_change(struct wl_listener *listener, void *data) {
	(void)data;
	struct poop_idle *idle = wl_container_of(listener, idle, layout_change);
	poop_idle_look_again(idle);
}

// A video on a monitor that is off can't be seen, and nothing is drawn there.
static void handle_power_change(void *data) { poop_idle_look_again(data); }

struct poop_idle *poop_idle_create(struct wl_display *display,
	struct wlr_seat *seat, struct wlr_output_layout *layout,
	struct wlr_scene *scene) {
	// The display owns these two.
	struct wlr_idle_notifier_v1 *notifier =
		wlr_idle_notifier_v1_create(display);
	struct wlr_idle_inhibit_manager_v1 *manager =
		wlr_idle_inhibit_v1_create(display);
	if (notifier == NULL || manager == NULL)
		return NULL;
	struct poop_idle *idle = calloc(1, sizeof(*idle));
	if (idle == NULL)
		return NULL;
	idle->power = poop_power_create(display, layout, handle_power_change, idle);
	if (idle->power == NULL) {
		free(idle);
		return NULL;
	}
	idle->seat = seat;
	idle->scene = scene;
	idle->notifier = notifier;
	wl_list_init(&idle->devices);
	wl_list_init(&idle->requests);
	idle->new_request.notify = handle_new_request;
	wl_signal_add(&manager->events.new_inhibitor, &idle->new_request);
	idle->layout_change.notify = handle_layout_change;
	wl_signal_add(&layout->events.change, &idle->layout_change);
	return idle;
}

void poop_idle_destroy(struct poop_idle *idle) {
	if (idle == NULL)
		return;
	struct device *device = NULL;
	struct device *next_device = NULL;
	wl_list_for_each_safe(device, next_device, &idle->devices, link)
		forget_device(device);
	struct request *request = NULL;
	struct request *next_request = NULL;
	wl_list_for_each_safe(request, next_request, &idle->requests, link)
		forget_request(request);
	wl_list_remove(&idle->new_request.link);
	wl_list_remove(&idle->layout_change.link);
	poop_power_destroy(idle->power);
	free(idle);
}

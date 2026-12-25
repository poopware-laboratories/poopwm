#include "poopwm/platform/decorations.h"

#include <wayland-server-core.h>
#include <wayland-util.h>
#include <wlr/types/wlr_server_decoration.h>
#include <wlr/types/wlr_xdg_decoration_v1.h>
#include <wlr/types/wlr_xdg_shell.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>

enum { DECORATION_VERSION = 2 };

struct decorations {
	struct wl_listener new_decoration;
	struct wl_listener destroy;
};

// What an app and we have agreed on for one of its windows.
struct decoration {
	struct wlr_xdg_toplevel_decoration_v1 *decoration;
	struct wl_listener request_mode;
	struct wl_listener destroy;
};

// The answer is the same whatever the app asks for.
static void answer(struct wlr_xdg_toplevel_decoration_v1 *decoration) {
	static const enum wlr_xdg_toplevel_decoration_v1_mode mode =
		WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE;
	if (decoration->toplevel->base->initialized)
		wlr_xdg_toplevel_decoration_v1_set_mode(decoration, mode);
	else // The window's first configure event says it.
		decoration->scheduled_mode = mode;
}

static void handle_request_mode(struct wl_listener *listener, void *data) {
	(void)data;
	struct decoration *decoration =
		wl_container_of(listener, decoration, request_mode);
	answer(decoration->decoration);
}

static void handle_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct decoration *decoration =
		wl_container_of(listener, decoration, destroy);
	wl_list_remove(&decoration->request_mode.link);
	wl_list_remove(&decoration->destroy.link);
	free(decoration);
}

static void handle_new_decoration(struct wl_listener *listener, void *data) {
	(void)listener;
	struct wlr_xdg_toplevel_decoration_v1 *wlr_decoration = data;
	struct decoration *decoration = calloc(1, sizeof(*decoration));
	if (decoration == NULL) {
		wl_resource_post_no_memory(wlr_decoration->resource);
		return;
	}
	decoration->decoration = wlr_decoration;
	decoration->request_mode.notify = handle_request_mode;
	wl_signal_add(
		&wlr_decoration->events.request_mode, &decoration->request_mode);
	decoration->destroy.notify = handle_destroy;
	wl_signal_add(&wlr_decoration->events.destroy, &decoration->destroy);
	answer(wlr_decoration);
}

static void handle_manager_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct decorations *decorations =
		wl_container_of(listener, decorations, destroy);
	wl_list_remove(&decorations->new_decoration.link);
	wl_list_remove(&decorations->destroy.link);
	free(decorations);
}

bool poop_decorations_offer(struct wl_display *display) {
	// Some apps, such as those with GTK 3, only know the protocol of KDE.
	struct wlr_server_decoration_manager *older =
		wlr_server_decoration_manager_create(display);
	if (older == NULL)
		return false;
	wlr_server_decoration_manager_set_default_mode(
		older, WLR_SERVER_DECORATION_MANAGER_MODE_SERVER);

	struct decorations *decorations = calloc(1, sizeof(*decorations));
	if (decorations == NULL)
		return false;
	struct wlr_xdg_decoration_manager_v1 *manager =
		wlr_xdg_decoration_manager_v1_create(display, DECORATION_VERSION);
	if (manager == NULL) {
		free(decorations);
		return false;
	}
	decorations->new_decoration.notify = handle_new_decoration;
	wl_signal_add(
		&manager->events.new_toplevel_decoration, &decorations->new_decoration);
	decorations->destroy.notify = handle_manager_destroy;
	wl_signal_add(&manager->events.destroy, &decorations->destroy);
	return true;
}

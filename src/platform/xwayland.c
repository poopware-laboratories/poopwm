#include "poopwm/platform/xwayland.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct poop_xwayland *poop_xwayland_create(
	struct wl_display *display, poop_xwayland_handler *handler, void *data) {
	(void)display;
	(void)handler;
	(void)data;
	return NULL;
}

bool poop_xwayland_welcome(struct wl_client *server) {
	(void)server;
	return false;
}

bool poop_xwayland_is_server(const struct wl_client *client) {
	(void)client;
	return false;
}

struct wlr_surface *poop_xwayland_find(const struct poop_xwayland *xwayland,
	const struct wl_client *server, uint64_t serial) {
	(void)xwayland;
	(void)server;
	(void)serial;
	return NULL;
}

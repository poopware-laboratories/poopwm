#include "poopwm/platform/xwayland.h"

#include <wayland-server-core.h>
#include <wayland-util.h>
#include <wlr/types/wlr_compositor.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <xwayland-shell-v1-protocol.h>

enum { VERSION = 1 };

struct poop_xwayland {
	struct wl_list pictures; // picture.link
	poop_xwayland_handler *handler;
	void *data;
	struct wl_listener display_destroy;
};

struct picture {
	struct wl_list link;
	struct poop_xwayland *xwayland;
	struct wl_client *server;
	struct wlr_surface *surface; // or NULL if that is gone already
	uint64_t serial; // 0 before it has one
};

static void handle_destroy(
	struct wl_client *client, struct wl_resource *resource) {
	(void)client;
	wl_resource_destroy(resource);
}

static void handle_commit(struct wlr_surface *surface) {
	const struct picture *picture =
		wl_resource_get_user_data(surface->role_resource);
	if (picture->serial == 0 || !wlr_surface_has_buffer(surface) ||
		surface->mapped)
		return;
	wlr_surface_map(surface);
	const struct poop_xwayland *xwayland = picture->xwayland;
	xwayland->handler(
		xwayland->data, picture->server, picture->serial, surface);
}

static void forget_surface(struct wlr_surface *surface) {
	struct picture *picture = wl_resource_get_user_data(surface->role_resource);
	picture->surface = NULL;
}

static const struct wlr_surface_role role = {
	.name = "xwayland_surface_v1",
	.commit = handle_commit,
	.destroy = forget_surface,
};

static void handle_set_serial(struct wl_client *client,
	struct wl_resource *resource, uint32_t low, uint32_t high) {
	(void)client;
	struct picture *picture = wl_resource_get_user_data(resource);
	if (picture->serial != 0) {
		wl_resource_post_error(resource,
			XWAYLAND_SURFACE_V1_ERROR_ALREADY_ASSOCIATED,
			"This surface has a serial already");
		return;
	}
	picture->serial = (uint64_t)high << 32U | low;
}

static const struct xwayland_surface_v1_interface picture_calls = {
	.set_serial = handle_set_serial,
	.destroy = handle_destroy,
};

static void handle_picture_destroy(struct wl_resource *resource) {
	struct picture *picture = wl_resource_get_user_data(resource);
	wl_list_remove(&picture->link);
	free(picture);
}

static void handle_get_surface(struct wl_client *client,
	struct wl_resource *resource, uint32_t id,
	struct wl_resource *surface_resource) {
	struct poop_xwayland *xwayland = wl_resource_get_user_data(resource);
	struct wlr_surface *surface = wlr_surface_from_resource(surface_resource);
	if (!wlr_surface_set_role(
			surface, &role, resource, XWAYLAND_SHELL_V1_ERROR_ROLE))
		return;
	struct picture *picture = calloc(1, sizeof(*picture));
	struct wl_resource *created = NULL;
	if (picture != NULL)
		created = wl_resource_create(client, &xwayland_surface_v1_interface,
			wl_resource_get_version(resource), id);
	if (created == NULL) {
		free(picture);
		wl_client_post_no_memory(client);
		return;
	}
	picture->xwayland = xwayland;
	picture->server = client;
	picture->surface = surface;
	wl_list_insert(&xwayland->pictures, &picture->link);
	wl_resource_set_implementation(
		created, &picture_calls, picture, handle_picture_destroy);
	wlr_surface_set_role_object(surface, created);
}

static const struct xwayland_shell_v1_interface calls = {
	.destroy = handle_destroy,
	.get_xwayland_surface = handle_get_surface,
};

static void handle_bind(
	struct wl_client *client, void *data, uint32_t version, uint32_t id) {
	struct wl_resource *resource = wl_resource_create(
		client, &xwayland_shell_v1_interface, (int)version, id);
	if (resource == NULL) {
		wl_client_post_no_memory(client);
		return;
	}
	wl_resource_set_implementation(resource, &calls, data, NULL);
}

static void handle_display_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct poop_xwayland *xwayland =
		wl_container_of(listener, xwayland, display_destroy);
	free(xwayland);
}

struct poop_xwayland *poop_xwayland_create(
	struct wl_display *display, poop_xwayland_handler *handler, void *data) {
	struct poop_xwayland *xwayland = calloc(1, sizeof(*xwayland));
	if (xwayland == NULL)
		return NULL;
	if (wl_global_create(display, &xwayland_shell_v1_interface, VERSION,
			xwayland, handle_bind) == NULL) {
		free(xwayland);
		return NULL;
	}
	wl_list_init(&xwayland->pictures);
	xwayland->handler = handler;
	xwayland->data = data;
	xwayland->display_destroy.notify = handle_display_destroy;
	wl_display_add_destroy_listener(display, &xwayland->display_destroy);
	return xwayland;
}

// It only marks an app as an X server.
static void handle_server_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	wl_list_remove(&listener->link);
	free(listener);
}

bool poop_xwayland_welcome(struct wl_client *server) {
	struct wl_listener *mark = calloc(1, sizeof(*mark));
	if (mark == NULL)
		return false;
	mark->notify = handle_server_destroy;
	wl_client_add_destroy_late_listener(server, mark);
	return true;
}

bool poop_xwayland_is_server(const struct wl_client *client) {
	// This only reads, but its declaration doesn't say so.
	struct wl_client *asked = (struct wl_client *)client;
	return wl_client_get_destroy_late_listener(asked, handle_server_destroy) !=
		NULL;
}

struct wlr_surface *poop_xwayland_find(const struct poop_xwayland *xwayland,
	const struct wl_client *server, uint64_t serial) {
	const struct picture *picture = NULL;
	wl_list_for_each(picture, &xwayland->pictures, link) {
		if (picture->server == server && picture->serial == serial &&
			picture->surface != NULL && picture->surface->mapped)
			return picture->surface;
	}
	return NULL;
}

#include "poopwm/platform/server.h"

#include <signal.h>
#include <stddef.h>
#include <stdlib.h>

#include <wayland-server-core.h>
#include <wlr/backend.h>
#include <wlr/render/allocator.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/types/wlr_scene.h>

#include "poopwm/core/error.h"

struct poop_server {
	struct wl_display *display;
	struct wl_event_source *sigint;
	struct wl_event_source *sigterm;
	struct wlr_backend *backend;
	struct wlr_renderer *renderer;
	struct wlr_allocator *allocator;
	struct wlr_scene *scene;
	const char *socket;  /* owned by the display */
	int received_signal; /* 0 until one arrives */
};

static int handle_signal(int number, void *data)
{
	struct poop_server *server = data;
	server->received_signal = number;
	wl_display_terminate(server->display);
	return 0;
}

/* Fills in an empty server. On error, the caller releases what exists so far. */
static enum poop_error init(struct poop_server *server)
{
	server->display = wl_display_create();
	if (server->display == NULL) {
		return POOP_ERR_DISPLAY;
	}

	/* Before the slow steps, so that a signal during startup is kept for later. */
	struct wl_event_loop *loop = wl_display_get_event_loop(server->display);
	server->sigint = wl_event_loop_add_signal(loop, SIGINT, handle_signal, server);
	if (server->sigint == NULL) {
		return POOP_ERR_SIGNAL;
	}
	server->sigterm = wl_event_loop_add_signal(loop, SIGTERM, handle_signal, server);
	if (server->sigterm == NULL) {
		return POOP_ERR_SIGNAL;
	}

	server->backend = wlr_backend_autocreate(loop, NULL);
	if (server->backend == NULL) {
		return POOP_ERR_BACKEND;
	}
	server->renderer = wlr_renderer_autocreate(server->backend);
	if (server->renderer == NULL) {
		return POOP_ERR_RENDERER;
	}
	server->allocator = wlr_allocator_autocreate(server->backend, server->renderer);
	if (server->allocator == NULL) {
		return POOP_ERR_ALLOCATOR;
	}
	server->scene = wlr_scene_create();
	if (server->scene == NULL) {
		return POOP_ERR_SCENE;
	}
	return POOP_OK;
}

enum poop_error poop_server_create(struct poop_server **out)
{
	*out = NULL;
	struct poop_server *server = calloc(1, sizeof(*server));
	if (server == NULL) {
		return POOP_ERR_MEMORY;
	}
	enum poop_error error = init(server);
	if (error != POOP_OK) {
		poop_server_destroy(server);
		return error;
	}
	*out = server;
	return POOP_OK;
}

enum poop_error poop_server_start(struct poop_server *server)
{
	const char *socket = wl_display_add_socket_auto(server->display);
	if (socket == NULL) {
		return POOP_ERR_SOCKET;
	}
	if (!wlr_backend_start(server->backend)) {
		return POOP_ERR_START;
	}
	server->socket = socket;
	return POOP_OK;
}

const char *poop_server_socket(const struct poop_server *server)
{
	return server->socket;
}

int poop_server_run(struct poop_server *server)
{
	wl_display_run(server->display);
	return server->received_signal;
}

void poop_server_destroy(struct poop_server *server)
{
	if (server == NULL) {
		return;
	}
	/* Reverse order of creation. Any of these may be missing after a failed create. */
	if (server->display != NULL) {
		wl_display_destroy_clients(server->display);
	}
	if (server->scene != NULL) {
		wlr_scene_node_destroy(&server->scene->tree.node);
	}
	if (server->allocator != NULL) {
		wlr_allocator_destroy(server->allocator);
	}
	if (server->renderer != NULL) {
		wlr_renderer_destroy(server->renderer);
	}
	if (server->backend != NULL) {
		wlr_backend_destroy(server->backend);
	}
	if (server->sigterm != NULL) {
		wl_event_source_remove(server->sigterm);
	}
	if (server->sigint != NULL) {
		wl_event_source_remove(server->sigint);
	}
	if (server->display != NULL) {
		wl_display_destroy(server->display);
	}
	free(server);
}

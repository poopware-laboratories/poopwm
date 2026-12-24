#include "poopwm/platform/server.h"

#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <wayland-server-core.h>
#include <wlr/backend.h>
#include <wlr/backend/session.h>
#include <wlr/render/allocator.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/types/wlr_scene.h>

#include "poopwm/core/error.h"

#include "poop_test.h"

/* The step that fails next, or POOP_OK. The linker routes the calls here. */
static enum poop_error fault = POOP_OK;

/* NOLINTBEGIN(bugprone-reserved-identifier): ld --wrap dictates these names */
#define FAULT(error, type, function, parameters, arguments, failed) \
	type __real_##function parameters; \
	type __wrap_##function parameters; \
	type __wrap_##function parameters \
	{ \
		return fault == (error) ? (failed) : __real_##function arguments; \
	}

FAULT(POOP_ERR_MEMORY, void *, calloc, (size_t count, size_t size), (count, size), NULL)
FAULT(POOP_ERR_DISPLAY, struct wl_display *, wl_display_create, (void), (), NULL)
FAULT(POOP_ERR_SIGNAL, struct wl_event_source *, wl_event_loop_add_signal,
	(struct wl_event_loop * loop, int number, wl_event_loop_signal_func_t handler, void *data),
	(loop, number, handler, data), NULL)
FAULT(POOP_ERR_BACKEND, struct wlr_backend *, wlr_backend_autocreate,
	(struct wl_event_loop * loop, struct wlr_session **session), (loop, session), NULL)
FAULT(POOP_ERR_RENDERER, struct wlr_renderer *, wlr_renderer_autocreate,
	(struct wlr_backend * backend), (backend), NULL)
FAULT(POOP_ERR_ALLOCATOR, struct wlr_allocator *, wlr_allocator_autocreate,
	(struct wlr_backend * backend, struct wlr_renderer *renderer), (backend, renderer), NULL)
FAULT(POOP_ERR_SCENE, struct wlr_scene *, wlr_scene_create, (void), (), NULL)
FAULT(POOP_ERR_START, bool, wlr_backend_start, (struct wlr_backend * backend), (backend), false)
/* NOLINTEND(bugprone-reserved-identifier): ld --wrap dictates these names */

static struct poop_server *create_server(void)
{
	struct poop_server *server = NULL;
	assert_int_equal(poop_server_create(&server), POOP_OK);
	assert_non_null(server);
	return server;
}

static struct poop_server *start_server(void)
{
	struct poop_server *server = create_server();
	assert_int_equal(poop_server_start(server), POOP_OK);
	assert_non_null(poop_server_socket(server));
	return server;
}

/* Connects like a client would and returns the socket. */
static int connect_to(const struct poop_server *server)
{
	struct sockaddr_un address = {.sun_family = AF_UNIX};
	int length = snprintf(address.sun_path, sizeof(address.sun_path), "%s/%s",
		getenv("XDG_RUNTIME_DIR"), poop_server_socket(server));
	assert_int_in_range(length, 1, sizeof(address.sun_path) - 1);
	int client = socket(AF_UNIX, SOCK_STREAM, 0);
	if (client < 0) {
		fail_msg("could not create a client socket");
	}
	assert_int_equal(connect(client, (const struct sockaddr *)&address, sizeof(address)), 0);
	return client;
}

POOP_TEST(server_create, normal, returns_a_server)
{
	poop_server_destroy(create_server());
}

POOP_TEST(server_create, edge, can_be_repeated)
{
	poop_server_destroy(NULL);
	for (int i = 0; i < 2; i++) {
		poop_server_destroy(create_server());
	}
}

POOP_TEST(server_create, failure, each_step_reports_its_own_error)
{
	static const enum poop_error steps[] = {
		POOP_ERR_MEMORY,
		POOP_ERR_DISPLAY,
		POOP_ERR_SIGNAL,
		POOP_ERR_BACKEND,
		POOP_ERR_RENDERER,
		POOP_ERR_ALLOCATOR,
		POOP_ERR_SCENE,
	};
	for (size_t i = 0; i < sizeof(steps) / sizeof(steps[0]); i++) {
		/* Any non-NULL value, to see that it gets cleared. */
		struct poop_server *server = (struct poop_server *)&server;
		fault = steps[i];
		enum poop_error error = poop_server_create(&server);
		fault = POOP_OK;
		assert_int_equal(error, steps[i]);
		assert_null(server);
	}
}

POOP_TEST(server_start, normal, accepts_clients)
{
	struct poop_server *server = create_server();
	assert_null(poop_server_socket(server));
	assert_int_equal(poop_server_start(server), POOP_OK);
	close(connect_to(server));
	poop_server_destroy(server);
}

POOP_TEST(server_start, edge, second_instance_gets_its_own_socket)
{
	struct poop_server *first = start_server();
	struct poop_server *second = start_server();
	assert_string_not_equal(poop_server_socket(first), poop_server_socket(second));
	poop_server_destroy(second);
	poop_server_destroy(first);
}

POOP_TEST(server_start, failure, reports_socket_and_backend_errors)
{
	struct poop_server *server = create_server();
	const char *inherited = getenv("XDG_RUNTIME_DIR");
	if (inherited == NULL) {
		fail_msg("run the tests with tools/dev test");
	}
	char *runtime_dir = strdup(inherited);
	assert_non_null(runtime_dir);
	unsetenv("XDG_RUNTIME_DIR");
	enum poop_error error = poop_server_start(server);
	setenv("XDG_RUNTIME_DIR", runtime_dir, 1);
	free(runtime_dir);
	assert_int_equal(error, POOP_ERR_SOCKET);
	assert_null(poop_server_socket(server));
	poop_server_destroy(server);

	server = create_server();
	fault = POOP_ERR_START;
	error = poop_server_start(server);
	fault = POOP_OK;
	assert_int_equal(error, POOP_ERR_START);
	assert_null(poop_server_socket(server));
	poop_server_destroy(server);
}

POOP_TEST(server_run, normal, stops_on_sigterm)
{
	struct poop_server *server = start_server();
	assert_int_equal(raise(SIGTERM), 0);
	assert_int_equal(poop_server_run(server), SIGTERM);
	poop_server_destroy(server);
}

POOP_TEST(server_run, edge, signal_during_startup_is_not_lost)
{
	struct poop_server *server = create_server();
	assert_int_equal(raise(SIGINT), 0);
	assert_int_equal(poop_server_start(server), POOP_OK);
	assert_int_equal(poop_server_run(server), SIGINT);
	poop_server_destroy(server);
}

POOP_TEST(server_run, failure, connected_clients_do_not_block_shutdown)
{
	struct poop_server *server = start_server();
	int client = connect_to(server);
	assert_int_equal(raise(SIGTERM), 0);
	assert_int_equal(poop_server_run(server), SIGTERM);
	poop_server_destroy(server);
	char byte = 0;
	assert_int_equal(read(client, &byte, 1), 0);
	close(client);
}

int main(void)
{
	const struct CMUnitTest cases[] = {
		POOP_CASE(server_create, normal, returns_a_server),
		POOP_CASE(server_create, edge, can_be_repeated),
		POOP_CASE(server_create, failure, each_step_reports_its_own_error),
		POOP_CASE(server_start, normal, accepts_clients),
		POOP_CASE(server_start, edge, second_instance_gets_its_own_socket),
		POOP_CASE(server_start, failure, reports_socket_and_backend_errors),
		POOP_CASE(server_run, normal, stops_on_sigterm),
		POOP_CASE(server_run, edge, signal_during_startup_is_not_lost),
		POOP_CASE(server_run, failure, connected_clients_do_not_block_shutdown),
	};
	return POOP_RUN(cases);
}

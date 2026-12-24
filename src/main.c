#include "poopwm/core/error.h"
#include "poopwm/core/host.h"
#include "poopwm/platform/server.h"

#include <wlr/util/log.h>

#include <stdio.h>
#include <stdlib.h>

// Everything after the environment check. The caller destroys *server.
static enum poop_error serve(struct poop_server **server) {
	enum poop_error error = poop_server_create(server);
	if (error != POOP_OK)
		return error;
	error = poop_server_start(*server);
	if (error != POOP_OK)
		return error;

	// Tells scripts and tests that clients can connect, and where.
	printf("WAYLAND_DISPLAY=%s\n", poop_server_socket(*server));
	(void)fflush(stdout);

	return poop_server_run(*server) != 0 ? POOP_OK : POOP_ERR_BACKEND_LOST;
}

int main(void) {
	const struct poop_host_env env = {
		.wayland_display = getenv("WAYLAND_DISPLAY"),
		.wayland_socket = getenv("WAYLAND_SOCKET"),
		.x11_display = getenv("DISPLAY"),
		.wlr_backends = getenv("WLR_BACKENDS"),
	};
	wlr_log_init(WLR_INFO, NULL);

	struct poop_server *server = NULL;
	enum poop_error error =
		poop_host_allows_start(&env) ? serve(&server) : POOP_ERR_NO_HOST;
	poop_server_destroy(server);
	if (error != POOP_OK) {
		(void)fprintf(stderr, "poopwm: %s\n", poop_error_string(error));
		return EXIT_FAILURE;
	}
	return EXIT_SUCCESS;
}

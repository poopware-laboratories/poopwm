#include "version.h"

#include "poopwm/core/error.h"
#include "poopwm/core/exit_status.h"
#include "poopwm/core/host.h"
#include "poopwm/core/options.h"
#include "poopwm/platform/core_dump.h"
#include "poopwm/platform/ready.h"
#include "poopwm/platform/realtime.h"
#include "poopwm/platform/server.h"

#include <wlr/util/log.h>

#include <fcntl.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>

// Everything after the environment check. The caller destroys *server.
static enum poop_error serve(
	struct poop_server **server, const struct poop_options *options) {
	enum poop_error error = poop_server_create(server);
	if (error != POOP_OK)
		return error;
	if (options->parent_fd >= 0)
		error = poop_server_watch_parent(*server, options->parent_fd);
	if (error != POOP_OK)
		return error;
	poop_server_set_launch_fd(*server, options->launch_fd);
	error = poop_server_start(*server, options->socket_fd);
	if (error != POOP_OK)
		return error;

	// The slow work of starting is done, so it can't run into the time limit.
	bool realtime = !options->safe && poop_realtime_enter();
	if (!options->safe)
		wlr_log(WLR_INFO, "Realtime priority: %s",
			realtime ? "on" : "not available");
	bool wants_priority = !realtime && !options->safe;

	// Tells scripts and tests that clients can connect, and where.
	printf("WAYLAND_DISPLAY=%s\n", poop_server_socket(*server));
	(void)fflush(stdout);
	if (options->ready_fd >= 0 &&
		!poop_ready_announce(options->ready_fd, poop_server_socket(*server),
			POOP_VERSION_FULL, wants_priority))
		(void)fprintf(stderr, "poopwm: nobody waited for --ready-fd\n");

	return poop_server_run(*server) != 0 ? POOP_OK : POOP_ERR_BACKEND_LOST;
}

// Whether the caller really passed fd to us. If not, the number would soon
// belong to a file that wlroots opens. Also keeps fd from programs that we
// start.
static bool claim(int fd) {
	if (fd < 0 || fcntl(fd, F_SETFD, FD_CLOEXEC) == 0)
		return true;
	(void)fprintf(stderr, "poopwm: file descriptor %d is not open\n", fd);
	return false;
}

int main(int argc, char *argv[]) {
	struct poop_options options;
	const char *bad = NULL;
	if (!poop_options_parse(argc, argv, &options, &bad)) {
		(void)fprintf(stderr, "poopwm: cannot make sense of '%s'\n", bad);
		return POOP_EXIT_BAD_ARGUMENTS;
	}
	if (options.version) {
		printf("poopwm %s\n", POOP_VERSION_FULL);
		return EXIT_SUCCESS;
	}
	poop_core_dump_protect(POOP_CORE_DUMP_FILTER);
	if (!claim(options.socket_fd) || !claim(options.ready_fd) ||
		!claim(options.parent_fd) || !claim(options.launch_fd))
		return POOP_EXIT_BAD_ARGUMENTS;

	const struct poop_host_env env = {
		.wayland_display = getenv("WAYLAND_DISPLAY"),
		.wayland_socket = getenv("WAYLAND_SOCKET"),
		.x11_display = getenv("DISPLAY"),
		.wlr_backends = getenv("WLR_BACKENDS"),
		.session_id = getenv("XDG_SESSION_ID"),
		.seat = getenv("XDG_SEAT"),
	};
	wlr_log_init(WLR_INFO, NULL);
	// Losing whoever reads our output must not end the session.
	(void)signal(SIGPIPE, SIG_IGN);

	struct poop_server *server = NULL;
	enum poop_error error = POOP_ERR_NO_HOST;
	// wlroots has no other way to ask for software rendering.
	if (options.safe && setenv("WLR_RENDERER", "pixman", 1) != 0)
		error = POOP_ERR_MEMORY;
	else if (poop_host_allows_start(&env))
		error = serve(&server, &options);
	poop_server_destroy(server);
	if (error != POOP_OK) {
		(void)fprintf(stderr, "poopwm: %s\n", poop_error_string(error));
		return error == POOP_ERR_NO_HOST ? POOP_EXIT_NO_HOST : EXIT_FAILURE;
	}
	return EXIT_SUCCESS;
}

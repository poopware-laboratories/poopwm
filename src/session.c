#include "poopwm/platform/session.h"

#include "version.h"

#include "poopwm/core/error.h"
#include "poopwm/core/exit_status.h"
#include "poopwm/core/options.h"
#include "poopwm/platform/system_check.h"

#include <fcntl.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

// Some login managers close the standard streams. Files that we open would then
// get their numbers, and messages would end up in the wrong place.
static bool fill_standard_streams(void) {
	int fd = 0;
	do {
		fd = open("/dev/null", O_RDWR);
	} while (fd >= 0 && fd <= STDERR_FILENO);
	if (fd < 0)
		return false;
	close(fd);
	return true;
}

int main(int argc, char *argv[]) {
	if (!fill_standard_streams())
		return EXIT_FAILURE;
	struct poop_session_options options;
	const char *bad = NULL;
	if (!poop_session_options_parse(argc, argv, &options, &bad)) {
		(void)fprintf(
			stderr, "poopwm-session: cannot make sense of '%s'\n", bad);
		return POOP_EXIT_BAD_ARGUMENTS;
	}
	if (options.version) {
		printf("poopwm-session %s\n", POOP_VERSION_FULL);
		return EXIT_SUCCESS;
	}
	const char *compositor =
		options.compositor != NULL ? options.compositor : POOP_COMPOSITOR;
	if (options.check)
		return poop_system_check(compositor) ? EXIT_SUCCESS : EXIT_FAILURE;
	const struct poop_session_config config = {
		.compositor = compositor,
		.version = POOP_VERSION_FULL,
		.ready_timeout_ms = options.ready_timeout_s * 1000,
	};
	enum poop_error error = poop_session_run(&config);
	// That one has been explained already.
	if (error != POOP_OK && error != POOP_ERR_SESSION)
		(void)fprintf(stderr, "poopwm-session: %s\n", poop_error_string(error));
	return error == POOP_OK ? EXIT_SUCCESS : EXIT_FAILURE;
}

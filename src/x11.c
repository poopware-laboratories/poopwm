#include "version.h"

#include "poopwm/core/error.h"
#include "poopwm/core/exit_status.h"
#include "poopwm/core/options.h"
#include "poopwm/x11/helper.h"

#include <fcntl.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char *argv[]) {
	struct poop_x11_options options;
	const char *bad = NULL;
	if (!poop_x11_options_parse(argc, argv, &options, &bad)) {
		(void)fprintf(stderr, "poopwm-x11: cannot make sense of '%s'\n", bad);
		return POOP_EXIT_BAD_ARGUMENTS;
	}
	if (options.version) {
		printf("poopwm-x11 %s\n", POOP_VERSION_FULL);
		return EXIT_SUCCESS;
	}
	if (options.display == NULL ||
		fcntl(options.listen_fd, F_SETFD, FD_CLOEXEC) != 0) {
		(void)fprintf(
			stderr, "poopwm-x11: only poopwm-session can start this program\n");
		return POOP_EXIT_BAD_ARGUMENTS;
	}
	enum poop_error error = poop_helper_run(options.listen_fd, options.display);
	if (error == POOP_OK)
		return EXIT_SUCCESS;
	(void)fprintf(stderr, "poopwm-x11: %s\n", poop_error_string(error));
	return EXIT_FAILURE;
}

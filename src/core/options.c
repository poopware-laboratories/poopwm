#include "poopwm/core/options.h"

#include <errno.h>
#include <limits.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

enum { FIRST_FD = 3 }; // after the standard streams

static bool parse_fd(const char *text, int *fd) {
	// strtol would accept leading spaces and signs.
	if (text[0] < '0' || text[0] > '9')
		return false;
	char *end = NULL;
	errno = 0;
	long value = strtol(text, &end, 10);
	if (errno != 0 || *end != '\0' || value < FIRST_FD || value > INT_MAX)
		return false;
	*fd = (int)value;
	return true;
}

bool poop_options_parse(
	int argc, char *const argv[], struct poop_options *out, const char **bad) {
	*out = (struct poop_options){.socket_fd = -1, .ready_fd = -1};
	const char *last_fd = NULL;
	for (int i = 1; i < argc; i++) {
		*bad = argv[i];
		int *fd = NULL;
		if (strcmp(argv[i], "--version") == 0)
			out->version = true;
		else if (strcmp(argv[i], "--safe") == 0)
			out->safe = true;
		else if (strcmp(argv[i], "--socket-fd") == 0)
			fd = &out->socket_fd;
		else if (strcmp(argv[i], "--ready-fd") == 0)
			fd = &out->ready_fd;
		else
			return false;
		if (fd == NULL)
			continue;
		if (++i == argc)
			return false;
		*bad = argv[i];
		if (!parse_fd(argv[i], fd))
			return false;
		last_fd = argv[i];
	}
	// One descriptor cannot do both jobs: whichever ends first would close it.
	bool same = out->socket_fd >= 0 && out->socket_fd == out->ready_fd;
	*bad = same ? last_fd : NULL;
	return !same;
}

bool poop_session_options_parse(int argc, char *const argv[],
	struct poop_session_options *out, const char **bad) {
	(void)argc;
	(void)argv;
	*out = (struct poop_session_options){0};
	*bad = NULL;
	return false;
}

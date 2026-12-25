#include "poopwm/core/options.h"

#include <errno.h>
#include <limits.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

enum {
	FIRST_FD = 3, // after the standard streams
	READY_TIMEOUT_S = 30,
	MAX_READY_TIMEOUT_S = 3600,
};

static bool parse_number(const char *text, long min, long max, int *number) {
	// strtol would accept leading spaces and signs.
	if (text[0] < '0' || text[0] > '9')
		return false;
	char *end = NULL;
	errno = 0;
	long value = strtol(text, &end, 10);
	if (errno != 0 || *end != '\0' || value < min || value > max)
		return false;
	*number = (int)value;
	return true;
}

static bool is_same(int fd, int other_fd) { return fd >= 0 && fd == other_fd; }

bool poop_options_parse(
	int argc, char *const argv[], struct poop_options *out, const char **bad) {
	*out = (struct poop_options){
		.socket_fd = -1,
		.ready_fd = -1,
		.parent_fd = -1,
		.launch_fd = -1,
	};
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
		else if (strcmp(argv[i], "--parent-fd") == 0)
			fd = &out->parent_fd;
		else
			return false;
		if (fd == NULL)
			continue;
		if (++i == argc)
			return false;
		*bad = argv[i];
		if (!parse_number(argv[i], FIRST_FD, INT_MAX, fd))
			return false;
		last_fd = argv[i];
	}
	// One descriptor cannot do two jobs: whichever ends first would close it.
	bool same = is_same(out->socket_fd, out->ready_fd) ||
		is_same(out->socket_fd, out->parent_fd) ||
		is_same(out->ready_fd, out->parent_fd);
	*bad = same ? last_fd : NULL;
	return !same;
}

bool poop_session_options_parse(int argc, char *const argv[],
	struct poop_session_options *out, const char **bad) {
	*out = (struct poop_session_options){.ready_timeout_s = READY_TIMEOUT_S};
	for (int i = 1; i < argc; i++) {
		*bad = argv[i];
		if (strcmp(argv[i], "--version") == 0) {
			out->version = true;
			continue;
		}
		bool is_path = strcmp(argv[i], "--compositor") == 0;
		if (!is_path && strcmp(argv[i], "--ready-timeout") != 0)
			return false;
		if (++i == argc)
			return false;
		*bad = argv[i];
		if (is_path && strchr(argv[i], '/') == NULL)
			return false;
		int *timeout = &out->ready_timeout_s;
		if (is_path)
			out->compositor = argv[i];
		else if (!parse_number(argv[i], 1, MAX_READY_TIMEOUT_S, timeout))
			return false;
	}
	*bad = NULL;
	return true;
}

#include "poopwm/core/options.h"

#include "poopwm/core/number.h"

#include <limits.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

enum {
	FIRST_FD = 3, // after the standard streams
	READY_TIMEOUT_S = 30,
	MAX_READY_TIMEOUT_S = 3600,
};

// One descriptor cannot do two jobs: whichever ends first would close it.
static bool has_shared_fd(const struct poop_options *options) {
	const int fds[] = {options->socket_fd, options->ready_fd,
		options->parent_fd, options->launch_fd};
	enum { COUNT = sizeof(fds) / sizeof(fds[0]) };
	for (size_t i = 0; i < COUNT; i++)
		for (size_t j = i + 1; j < COUNT; j++)
			if (fds[i] >= 0 && fds[i] == fds[j])
				return true;
	return false;
}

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
		else if (strcmp(argv[i], "--launch-fd") == 0)
			fd = &out->launch_fd;
		else
			return false;
		if (fd == NULL)
			continue;
		if (++i == argc)
			return false;
		*bad = argv[i];
		if (!poop_number_parse(argv[i], FIRST_FD, INT_MAX, fd))
			return false;
		last_fd = argv[i];
	}
	bool is_shared = has_shared_fd(out);
	*bad = is_shared ? last_fd : NULL;
	return !is_shared;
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
		if (i == 1 && strcmp(argv[i], "check") == 0) {
			out->check = true;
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
		else if (!poop_number_parse(argv[i], 1, MAX_READY_TIMEOUT_S, timeout))
			return false;
	}
	*bad = NULL;
	return true;
}

// Such as ":0".
static bool is_display(const char *name) {
	int number = 0;
	return name[0] == ':' && poop_number_parse(name + 1, 0, INT_MAX, &number);
}

bool poop_x11_options_parse(int argc, char *const argv[],
	struct poop_x11_options *out, const char **bad) {
	*out = (struct poop_x11_options){.listen_fd = -1};
	for (int i = 1; i < argc; i++) {
		*bad = argv[i];
		if (strcmp(argv[i], "--version") == 0) {
			out->version = true;
			continue;
		}
		bool is_name = strcmp(argv[i], "--display") == 0;
		if (!is_name && strcmp(argv[i], "--listen-fd") != 0)
			return false;
		if (++i == argc)
			return false;
		*bad = argv[i];
		int *fd = &out->listen_fd;
		if (is_name)
			out->display = argv[i];
		if (is_name && !is_display(argv[i]))
			return false;
		if (!is_name && !poop_number_parse(argv[i], FIRST_FD, INT_MAX, fd))
			return false;
	}
	*bad = NULL;
	return true;
}

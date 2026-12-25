#include "poopwm/platform/spawn.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <stddef.h>
#include <stdio.h>
#include <sys/types.h>
#include <unistd.h>

enum { NUMBER_SIZE = 12 };

// An ignored signal would stay ignored in the child, and a blocked one blocked.
static int reset_signals(posix_spawnattr_t *attributes) {
	static const int numbers[] = {
		SIGCHLD, SIGHUP, SIGINT, SIGPIPE, SIGTERM, SIGXCPU};
	sigset_t defaults;
	sigset_t none;
	sigemptyset(&defaults);
	sigemptyset(&none);
	for (size_t i = 0; i < sizeof(numbers) / sizeof(numbers[0]); i++)
		sigaddset(&defaults, numbers[i]);
	int error = posix_spawnattr_setsigdefault(attributes, &defaults);
	if (error == 0)
		error = posix_spawnattr_setsigmask(attributes, &none);
	if (error == 0)
		error = posix_spawnattr_setflags(
			attributes, POSIX_SPAWN_SETSIGDEF | POSIX_SPAWN_SETSIGMASK);
	return error;
}

// Copying a descriptor onto itself keeps it open in the child, although it is
// marked close-on-exec here.
static int keep_open(
	posix_spawn_file_actions_t *actions, const int *fds, size_t count) {
	int error = 0;
	for (size_t i = 0; i < count && error == 0; i++)
		error = posix_spawn_file_actions_adddup2(actions, fds[i], fds[i]);
	return error;
}

int poop_spawn_program(const char *program, char *const argv[], const int *keep,
	size_t count, pid_t *pid) {
	extern char **environ;
	posix_spawn_file_actions_t actions;
	int error = posix_spawn_file_actions_init(&actions);
	if (error != 0)
		return error;
	posix_spawnattr_t attributes;
	error = posix_spawnattr_init(&attributes);
	if (error == 0) {
		error = keep_open(&actions, keep, count);
		if (error == 0)
			error = reset_signals(&attributes);
		if (error == 0)
			error = posix_spawnp(
				pid, program, &actions, &attributes, argv, environ);
		posix_spawnattr_destroy(&attributes);
	}
	posix_spawn_file_actions_destroy(&actions);
	return error;
}

static int start(const struct poop_spawn *spawn, int ready_fd, pid_t *pid) {
	const int fds[] = {spawn->socket_fd, ready_fd, spawn->parent_fd};
	enum { COUNT = sizeof(fds) / sizeof(fds[0]) };
	char numbers[COUNT][NUMBER_SIZE];
	for (size_t i = 0; i < COUNT; i++)
		(void)snprintf(numbers[i], sizeof(numbers[i]), "%d", fds[i]);
	// Tools such as fastfetch show the first one as the window manager.
	char *argv[] = {(char *)"poopwm", (char *)"--socket-fd", numbers[0],
		(char *)"--ready-fd", numbers[1], (char *)"--parent-fd", numbers[2],
		spawn->safe ? (char *)"--safe" : NULL, NULL};
	return poop_spawn_program(spawn->path, argv, fds, COUNT, pid);
}

int poop_spawn_compositor(
	const struct poop_spawn *spawn, struct poop_spawned *out) {
	int ends[2];
	if (pipe(ends) != 0)
		return errno;
	int error = 0;
	if (fcntl(ends[0], F_SETFD, FD_CLOEXEC) != 0 ||
		fcntl(ends[1], F_SETFD, FD_CLOEXEC) != 0 ||
		fcntl(ends[0], F_SETFL, O_NONBLOCK) != 0)
		error = errno;
	if (error == 0)
		error = start(spawn, ends[1], &out->pid);
	close(ends[1]);
	if (error != 0)
		close(ends[0]);
	else
		out->ready_fd = ends[0];
	return error;
}

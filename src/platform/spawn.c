#include "poopwm/platform/spawn.h"

#include "poopwm/core/environment.h"
#include "poopwm/core/error.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <unistd.h>

enum {
	NUMBER_SIZE = 12,
	INHERITED_MAX = 1024, // the usual limit for open files
};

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

static int spawn_with(const posix_spawn_file_actions_t *actions,
	const char *program, char *const argv[], char *const environment[],
	bool own_group, pid_t *pid) {
	posix_spawnattr_t attributes;
	int error = posix_spawnattr_init(&attributes);
	if (error != 0)
		return error;
	error = reset_signals(&attributes);
	short flags = POSIX_SPAWN_SETSIGDEF | POSIX_SPAWN_SETSIGMASK;
	if (own_group)
		flags = POSIX_SPAWN_SETSIGDEF | POSIX_SPAWN_SETSIGMASK |
			POSIX_SPAWN_SETPGROUP;
	if (error == 0)
		error = posix_spawnattr_setflags(&attributes, flags);
	if (error == 0)
		error =
			posix_spawnp(pid, program, actions, &attributes, argv, environment);
	posix_spawnattr_destroy(&attributes);
	return error;
}

int poop_spawn_program(const char *program, char *const argv[], const int *keep,
	size_t count, int messages_fd, pid_t *pid) {
	extern char **environ;
	posix_spawn_file_actions_t actions;
	int error = posix_spawn_file_actions_init(&actions);
	if (error != 0)
		return error;
	error = keep_open(&actions, keep, count);
	if (error == 0 && messages_fd >= 0)
		error = posix_spawn_file_actions_adddup2(
			&actions, messages_fd, STDERR_FILENO);
	if (error == 0)
		error = spawn_with(&actions, program, argv, environ, false, pid);
	posix_spawn_file_actions_destroy(&actions);
	return error;
}

static int spawn_app_with(char *const argv[], const char *directory,
	char *const environment[], pid_t *pid) {
	posix_spawn_file_actions_t actions;
	int error = posix_spawn_file_actions_init(&actions);
	if (error != 0)
		return error;
	error = posix_spawn_file_actions_addopen(
		&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
	// POSIX 2008 can't change the folder of the child, so we go there and back.
	int ours = -1;
	if (directory != NULL)
		ours = open(".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	if (ours >= 0)
		(void)!chdir(directory);
	// With a process group of its own: "kill 0" is common at the end of
	// scripts.
	if (error == 0)
		error = spawn_with(&actions, argv[0], argv, environment, true, pid);
	if (ours >= 0) {
		(void)!fchdir(ours);
		close(ours);
	}
	posix_spawn_file_actions_destroy(&actions);
	return error;
}

int poop_spawn_app(char *const argv[], const char *directory,
	const struct poop_announcement *changes, pid_t *pid) {
	extern char **environ;
	char **environment = NULL;
	if (poop_environment_create(environ, changes, &environment) != POOP_OK)
		return ENOMEM;
	int error = spawn_app_with(argv, directory, environment, pid);
	free((void *)environment);
	return error;
}

int poop_spawn_service(const char *program, char *const argv[],
	const struct poop_announcement *changes, int fd, pid_t *pid) {
	extern char **environ;
	char **environment = NULL;
	if (poop_environment_create(environ, changes, &environment) != POOP_OK)
		return ENOMEM;
	posix_spawn_file_actions_t actions;
	int error = posix_spawn_file_actions_init(&actions);
	if (error == 0) {
		error = keep_open(&actions, &fd, 1);
		if (error == 0)
			error =
				spawn_with(&actions, program, argv, environment, false, pid);
		posix_spawn_file_actions_destroy(&actions);
	}
	free((void *)environment);
	return error;
}

bool poop_spawn_may_work_later(int error) {
	return error == EAGAIN || error == ENOMEM || error == EMFILE ||
		error == ENFILE;
}

bool poop_spawn_is_clean_end(int status) {
	if (WIFEXITED(status))
		return WEXITSTATUS(status) == EXIT_SUCCESS;
	int number = WTERMSIG(status);
	return number == SIGHUP || number == SIGINT || number == SIGTERM ||
		number == SIGPIPE;
}

bool poop_spawn_has_dumped(int status) {
	// WCOREDUMP() is not in POSIX 2008, but has the same meaning everywhere.
	const unsigned dumped = 0x80;
	return WIFSIGNALED(status) && ((unsigned)status & dumped) != 0;
}

void poop_spawn_describe_end(int status, char *text, size_t size) {
	if (WIFEXITED(status))
		(void)snprintf(
			text, size, "failed with status %d", WEXITSTATUS(status));
	else
		(void)snprintf(text, size, "was ended by signal %d (%s)",
			WTERMSIG(status), strsignal(WTERMSIG(status)));
}

void poop_spawn_hide_inherited(void) {
	for (int fd = STDERR_FILENO + 1; fd < INHERITED_MAX; fd++)
		(void)fcntl(fd, F_SETFD, FD_CLOEXEC); // most of them are not open
}

static int start(
	const struct poop_spawn *spawn, int ready_fd, int log_fd, pid_t *pid) {
	const int fds[] = {
		spawn->socket_fd, ready_fd, spawn->parent_fd, spawn->launch_fd};
	enum { COUNT = sizeof(fds) / sizeof(fds[0]) };
	char numbers[COUNT][NUMBER_SIZE];
	for (size_t i = 0; i < COUNT; i++)
		(void)snprintf(numbers[i], sizeof(numbers[i]), "%d", fds[i]);
	// Tools such as fastfetch show the first one as the window manager.
	char *argv[] = {(char *)"poopwm", (char *)"--socket-fd", numbers[0],
		(char *)"--ready-fd", numbers[1], (char *)"--parent-fd", numbers[2],
		(char *)"--launch-fd", numbers[3],
		spawn->safe ? (char *)"--safe" : NULL, NULL};
	return poop_spawn_program(spawn->path, argv, fds, COUNT, log_fd, pid);
}

// We read without waiting, and no other program inherits it.
static int open_pipe(int ends[2]) {
	if (pipe(ends) != 0)
		return errno;
	if (fcntl(ends[0], F_SETFD, FD_CLOEXEC) == 0 &&
		fcntl(ends[1], F_SETFD, FD_CLOEXEC) == 0 &&
		fcntl(ends[0], F_SETFL, O_NONBLOCK) == 0)
		return 0;
	int error = errno;
	close(ends[0]);
	close(ends[1]);
	return error;
}

int poop_spawn_compositor(
	const struct poop_spawn *spawn, struct poop_spawned *out) {
	int ready[2];
	int log[2];
	int error = open_pipe(ready);
	if (error != 0)
		return error;
	error = open_pipe(log);
	if (error != 0) {
		close(ready[0]);
		close(ready[1]);
		return error;
	}
	error = start(spawn, ready[1], log[1], &out->pid);
	close(ready[1]);
	close(log[1]);
	if (error != 0) {
		close(ready[0]);
		close(log[0]);
		return error;
	}
	out->ready_fd = ready[0];
	out->log_fd = log[0];
	return 0;
}

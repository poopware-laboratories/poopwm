#ifndef POOPWM_PLATFORM_SPAWN_H
#define POOPWM_PLATFORM_SPAWN_H

#include <stdbool.h>
#include <stddef.h>
#include <sys/types.h>

// Starts a program as our child, with default signal handling. Of our files, it
// gets the standard streams and the count descriptors in keep. A name without a
// slash is searched in PATH. Returns 0 or an errno value.
int poop_spawn_program(const char *program, char *const argv[], const int *keep,
	size_t count, pid_t *pid);

struct poop_spawn {
	const char *path; // to the compositor
	int socket_fd;
	int parent_fd; // read end of a pipe that ends with us
	bool safe;
};

struct poop_spawned {
	pid_t pid;
	int ready_fd; // non-blocking, gets the message from --ready-fd
};

// Starts the compositor as a direct child, with these descriptors and default
// signal handling. Returns 0 or an errno value.
int poop_spawn_compositor(
	const struct poop_spawn *spawn, struct poop_spawned *out);

#endif

#ifndef POOPWM_PLATFORM_SPAWN_H
#define POOPWM_PLATFORM_SPAWN_H

#include <stdbool.h>
#include <sys/types.h>

struct poop_spawned {
	pid_t pid;
	int ready_fd; // non-blocking, gets the message from --ready-fd
};

// Starts the compositor at path as a direct child, with the socket and default
// signal handling. Returns 0 or an errno value.
int poop_spawn_compositor(
	const char *path, int socket_fd, bool safe, struct poop_spawned *out);

#endif

#ifndef POOPWM_PLATFORM_LISTEN_SOCKET_H
#define POOPWM_PLATFORM_LISTEN_SOCKET_H

#include "poopwm/core/error.h"

#include <sys/un.h>

// A Wayland socket that outlives the compositor, with the lock that tells other
// compositors to keep off its name.
struct poop_listen_socket {
	int fd;
	int lock_fd;
	const char *name; // for WAYLAND_DISPLAY, points into address
	struct sockaddr_un address;
};

// Takes the first free name from wayland-0 to wayland-32 in runtime_dir, like
// libwayland, and listens. The struct must not move afterwards. On error,
// nothing is left behind.
enum poop_error poop_listen_socket_open(
	const char *runtime_dir, struct poop_listen_socket *out);

// Stops listening and removes the socket and its lock.
void poop_listen_socket_close(struct poop_listen_socket *listener);

#endif

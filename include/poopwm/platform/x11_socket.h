#ifndef POOPWM_PLATFORM_X11_SOCKET_H
#define POOPWM_PLATFORM_X11_SOCKET_H

#include "poopwm/core/error.h"

#include <sys/un.h>

enum {
	POOP_X11_NAME_SIZE = 8,
	POOP_X11_LOCK_SIZE = 128,
};

// Where X11 apps connect. It outlives the X server, so that its name stays the
// same for the whole session, and nobody has to run before an app needs it.
struct poop_x11_socket {
	int fd; // -1 if there is none
	int reserved_fd; // or -1, see x11_socket.c
	char name[POOP_X11_NAME_SIZE]; // for DISPLAY, such as ":0"
	struct sockaddr_un address;
	char lock[POOP_X11_LOCK_SIZE]; // the path of the file
};

// Where the sockets of all X servers are: /tmp/.X11-unix, except in tests.
const char *poop_x11_socket_folder(void);

// Takes the first free display from :0 to :32 and listens. The locks are next
// to the folder. On error, nothing is left behind.
enum poop_error poop_x11_socket_open(
	const char *folder, struct poop_x11_socket *out);

// Stops listening and removes the files. The name stays readable.
void poop_x11_socket_close(struct poop_x11_socket *listener);

#endif

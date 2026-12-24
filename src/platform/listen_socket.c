#include "poopwm/platform/listen_socket.h"

#include "poopwm/core/error.h"

enum poop_error poop_listen_socket_open(
	const char *runtime_dir, struct poop_listen_socket *out) {
	(void)runtime_dir;
	*out = (struct poop_listen_socket){.fd = -1, .lock_fd = -1};
	return POOP_ERR_MEMORY;
}

void poop_listen_socket_close(struct poop_listen_socket *listener) {
	listener->fd = -1;
}

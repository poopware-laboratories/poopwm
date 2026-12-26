#include "poopwm/platform/x11_socket.h"

#include "poopwm/core/error.h"

enum poop_error poop_x11_socket_open(
	const char *folder, struct poop_x11_socket *out) {
	(void)folder;
	*out = (struct poop_x11_socket){.fd = -1, .reserved_fd = -1};
	return POOP_ERR_SIGNAL;
}

void poop_x11_socket_close(struct poop_x11_socket *listener) { (void)listener; }

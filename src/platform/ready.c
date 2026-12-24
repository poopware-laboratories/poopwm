#include "poopwm/platform/ready.h"

#include <stdio.h>
#include <unistd.h>

bool poop_ready_announce(int fd, const char *socket) {
	// dprintf writes in one go, and reports a reader that is gone.
	bool written = dprintf(fd, "WAYLAND_DISPLAY=%s\n\n", socket) > 0;
	close(fd);
	return written;
}

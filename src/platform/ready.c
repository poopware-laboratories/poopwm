#include "poopwm/platform/ready.h"

#include <stdio.h>
#include <unistd.h>

bool poop_ready_announce(
	int fd, const char *socket, const char *version, bool wants_priority) {
	// dprintf writes in one go, and reports a reader that is gone.
	const char *priority = wants_priority ? "PRIORITY=normal\n" : "";
	int written = dprintf(
		fd, "WAYLAND_DISPLAY=%s\nVERSION=%s\n%s\n", socket, version, priority);
	close(fd);
	return written > 0;
}

#include "poopwm/platform/ready.h"

#include <stdio.h>
#include <unistd.h>

bool poop_ready_announce(
	int fd, const char *socket, const char *version, bool wants_priority) {
	(void)version;
	// dprintf writes in one go, and reports a reader that is gone.
	const char *priority = wants_priority ? "PRIORITY=normal\n" : "";
	bool written =
		dprintf(fd, "WAYLAND_DISPLAY=%s\n%s\n", socket, priority) > 0;
	close(fd);
	return written;
}

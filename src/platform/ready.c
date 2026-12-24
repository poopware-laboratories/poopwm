#include "poopwm/platform/ready.h"

bool poop_ready_announce(int fd, const char *socket) {
	(void)fd;
	(void)socket;
	return false;
}

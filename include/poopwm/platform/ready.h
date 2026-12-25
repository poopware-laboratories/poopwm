#ifndef POOPWM_PLATFORM_READY_H
#define POOPWM_PLATFORM_READY_H

#include <stdbool.h>

// Tells the process at the other end of fd that clients can connect, our
// version, and whether we want it to get us a higher priority. See
// poopwm/core/ready_message.h. Closes fd. Returns false if nobody was
// listening. The caller must ignore SIGPIPE.
bool poop_ready_announce(
	int fd, const char *socket, const char *version, bool wants_priority);

#endif

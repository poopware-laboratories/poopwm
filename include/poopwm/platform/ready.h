#ifndef POOPWM_PLATFORM_READY_H
#define POOPWM_PLATFORM_READY_H

#include <stdbool.h>

// Tells the process at the other end of fd that clients can connect: one
// KEY=VALUE per line, then an empty line. Closes fd. Returns false if nobody
// was listening. The caller must ignore SIGPIPE.
bool poop_ready_announce(int fd, const char *socket);

#endif

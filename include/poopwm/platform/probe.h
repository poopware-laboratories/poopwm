#ifndef POOPWM_PLATFORM_PROBE_H
#define POOPWM_PLATFORM_PROBE_H

#include <stdbool.h>

// Whether someone listens on the socket at path. The file alone says nothing:
// it stays behind after a crash.
bool poop_socket_answers(const char *path);

#endif

#ifndef POOPWM_PLATFORM_PROBE_H
#define POOPWM_PLATFORM_PROBE_H

#include <stdbool.h>

// Whether someone listens on the socket at path. The file alone says nothing:
// it stays behind after a crash.
bool poop_socket_answers(const char *path);

// Whether another compositor listens in runtime_dir. own_name is the name of
// our socket there.
bool poop_other_display_answers(const char *runtime_dir, const char *own_name);

#endif

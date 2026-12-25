#ifndef POOPWM_PLATFORM_PROBE_H
#define POOPWM_PLATFORM_PROBE_H

#include <stdbool.h>
#include <sys/types.h>

// Whether someone listens on the socket at path. The file alone says nothing:
// it stays behind after a crash.
bool poop_socket_answers(const char *path);

// Whether another compositor listens in runtime_dir. own_name is the name of
// our socket there.
bool poop_other_display_answers(const char *runtime_dir, const char *own_name);

// Whether an X server that belongs to user listens in folder, which is
// /tmp/.X11-unix except in tests. The user of a session doesn't always own its
// server: some login managers run it as root.
bool poop_x11_server_answers(const char *folder, uid_t user);

#endif

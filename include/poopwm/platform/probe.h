#ifndef POOPWM_PLATFORM_PROBE_H
#define POOPWM_PLATFORM_PROBE_H

#include "poopwm/core/error.h"

#include <stdbool.h>
#include <sys/types.h>

// Whether someone listens on the socket at path. The file alone says nothing:
// it stays behind after a crash.
bool poop_socket_answers(const char *path);

// Whether another compositor listens in runtime_dir. own_name is the name of
// our socket there, or NULL.
bool poop_other_display_answers(const char *runtime_dir, const char *own_name);

// Whether an X server that belongs to user listens in folder, which is
// /tmp/.X11-unix except in tests. The user of a session doesn't always own its
// server: some login managers run it as root. own_display is the one that we
// offer, such as ":0", or NULL.
bool poop_x11_server_answers(
	const char *folder, uid_t user, const char *own_display);

// Whether any display of ours answers, for Wayland or X11, except these two.
// Both can be NULL.
bool poop_neighbor_answers(const char *own_name, const char *own_display);

// What is wrong with XDG_RUNTIME_DIR, or POOP_OK.
enum poop_error poop_runtime_dir_probe(void);

#endif

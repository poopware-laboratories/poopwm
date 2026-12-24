#ifndef POOPWM_PLATFORM_SERVER_H
#define POOPWM_PLATFORM_SERVER_H

#include "poopwm/core/error.h"

// The compositor: a Wayland display and the wlroots objects behind it.
struct poop_server;

// Creates a server that listens to nothing yet. SIGINT and SIGTERM are blocked
// from here on and handled by poop_server_run. On error, *out is NULL and
// everything already created has been released.
enum poop_error poop_server_create(struct poop_server **out);

// Opens a Wayland socket and starts the backend. On error, destroy the server.
enum poop_error poop_server_start(struct poop_server *server);

// The name for WAYLAND_DISPLAY, or NULL before a successful start.
const char *poop_server_socket(const struct poop_server *server);

// Runs until SIGINT or SIGTERM arrives and returns that signal, even if it
// arrived before the call. Returns 0 if the backend went away instead, for
// example because the parent session ended.
int poop_server_run(struct poop_server *server);

// Disconnects all clients and frees the server. NULL is allowed.
void poop_server_destroy(struct poop_server *server);

#endif

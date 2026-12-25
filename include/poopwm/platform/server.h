#ifndef POOPWM_PLATFORM_SERVER_H
#define POOPWM_PLATFORM_SERVER_H

#include "poopwm/core/error.h"

// The compositor: a Wayland display and the wlroots objects behind it.
struct poop_server;

// Creates a server that listens to nothing yet. SIGINT and SIGTERM are blocked
// from here on and handled by poop_server_run. On error, *out is NULL and
// everything already created has been released.
enum poop_error poop_server_create(struct poop_server **out);

// Starts the backend and serves clients on socket_fd, or on a new socket if it
// is -1. socket_fd must be bound to a path in XDG_RUNTIME_DIR, where clients
// look for it. The path stays when the server is destroyed. The server owns the
// descriptor from here on, even on error. On error, destroy the server.
enum poop_error poop_server_start(struct poop_server *server, int socket_fd);

// Logs out when the other end of a pipe is closed, which also happens if the
// process that holds it dies. parent_fd must stay open until the server is
// destroyed.
enum poop_error poop_server_watch_parent(
	struct poop_server *server, int parent_fd);

// Where to ask the session for apps, see launcher.h. Without this, shortcuts
// start none. launch_fd must stay open until the server is destroyed.
void poop_server_set_launch_fd(struct poop_server *server, int launch_fd);

// The name for WAYLAND_DISPLAY, or NULL before a successful start.
const char *poop_server_socket(const struct poop_server *server);

// Runs until SIGINT or SIGTERM arrives and returns that signal, even if it
// arrived before the call. Returns SIGTERM, too, if the user logs out with a
// shortcut, and SIGHUP if the parent is gone. Returns 0 if the backend went
// away instead, for example because the parent session ended.
int poop_server_run(struct poop_server *server);

// Disconnects all clients and frees the server. NULL is allowed.
void poop_server_destroy(struct poop_server *server);

#endif

#ifndef POOPWM_CORE_HOST_H
#define POOPWM_CORE_HOST_H

#include <stdbool.h>

/* Values of the environment variables that decide which backend wlroots picks. */
struct poop_host_env {
	const char *wayland_display; /* WAYLAND_DISPLAY */
	const char *wayland_socket;  /* WAYLAND_SOCKET */
	const char *x11_display;     /* DISPLAY */
	const char *wlr_backends;    /* WLR_BACKENDS */
};

/*
 * Whether it is safe to start. Input is not handled yet, so on a bare TTY the
 * user could not get out again. A parent session or an explicit WLR_BACKENDS
 * is required. NULL and empty values both count as unset.
 */
bool poop_host_allows_start(const struct poop_host_env *env);

#endif

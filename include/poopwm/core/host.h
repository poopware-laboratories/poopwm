#ifndef POOPWM_CORE_HOST_H
#define POOPWM_CORE_HOST_H

#include <stdbool.h>

// Values of the environment variables that decide which backend wlroots picks.
struct poop_host_env {
	const char *wayland_display; // WAYLAND_DISPLAY
	const char *wayland_socket; // WAYLAND_SOCKET
	const char *x11_display; // DISPLAY
	const char *wlr_backends; // WLR_BACKENDS
	const char *session_id; // XDG_SESSION_ID, from logind
	const char *seat; // XDG_SEAT, the screen and keyboard of that login
};

// Whether there is a screen to start on: that of the computer, or a window in a
// parent session. An explicit WLR_BACKENDS always counts. A login that has no
// seat, for example over SSH, has no screen. Without logind, nobody knows, and
// wlroots has to try. NULL and empty values both count as unset.
bool poop_host_allows_start(const struct poop_host_env *env);

#endif

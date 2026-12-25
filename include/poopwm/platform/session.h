#ifndef POOPWM_PLATFORM_SESSION_H
#define POOPWM_PLATFORM_SESSION_H

#include "poopwm/core/error.h"

struct poop_session_config {
	const char *compositor; // path to poopwm
	const char *version; // ours
	int ready_timeout_ms;
};

// Runs a session: owns the Wayland socket, starts the compositor on it, and
// starts it again if it fails. Returns after a logout, a signal that asks for
// one, or too many failures, with an error if it did not end well. Explains
// failures of the compositor on stderr.
enum poop_error poop_session_run(const struct poop_session_config *config);

#endif

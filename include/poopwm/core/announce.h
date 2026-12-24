#ifndef POOPWM_CORE_ANNOUNCE_H
#define POOPWM_CORE_ANNOUNCE_H

#include "poopwm/core/session_env.h"

#include <stddef.h>

enum { POOP_ANNOUNCE_MAX = 5 };

// Variables for the programs that the message bus and systemd start. They don't
// inherit ours.
struct poop_announcement {
	struct poop_assignment set[POOP_ANNOUNCE_MAX];
	size_t set_count;
	const char *unset[POOP_ANNOUNCE_MAX];
	size_t unset_count;
};

// env is ours after poop_session_env_plan. socket is the name of our Wayland
// socket. The result points to the same strings.
struct poop_announcement poop_announce_plan(
	const struct poop_session_env *env, const char *socket);

#endif

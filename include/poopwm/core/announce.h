#ifndef POOPWM_CORE_ANNOUNCE_H
#define POOPWM_CORE_ANNOUNCE_H

#include "poopwm/core/session_env.h"

#include <stdbool.h>
#include <stddef.h>

// One more than the plan needs, for what only one app gets.
enum { POOP_ANNOUNCE_MAX = 6 };

// Variables for the programs that the message bus and systemd start. They don't
// inherit ours.
struct poop_announcement {
	struct poop_assignment set[POOP_ANNOUNCE_MAX];
	size_t set_count;
	const char *unset[POOP_ANNOUNCE_MAX];
	size_t unset_count;
};

// env is ours after poop_session_env_plan, but with the X11 display that we
// offer ourselves, if any. socket is the name of our Wayland socket. The result
// points to the same strings.
struct poop_announcement poop_announce_plan(
	const struct poop_session_env *env, const char *socket);

// The part of it to remove at logout, each only if it still has our value. If
// others are logged in by then, what fits their session too stays.
struct poop_announcement poop_announce_take_back(
	const struct poop_announcement *announced, bool others);

#endif

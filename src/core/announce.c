#include "poopwm/core/announce.h"

#include "poopwm/core/session_env.h"

#include <stddef.h>

// Stub.
struct poop_announcement poop_announce_plan(
	const struct poop_session_env *env, const char *socket) {
	(void)env;
	(void)socket;
	return (struct poop_announcement){.set_count = 0, .unset_count = 0};
}

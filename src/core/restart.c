#include "poopwm/core/restart.h"

#include <stdint.h>

struct poop_restart_decision poop_restart_next(
	struct poop_restart *state, int64_t now_ms) {
	(void)state;
	(void)now_ms;
	return (struct poop_restart_decision){POOP_RESTART_GIVE_UP, -1};
}

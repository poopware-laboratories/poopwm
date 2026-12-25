#include "poopwm/core/service_restart.h"

#include <stdint.h>

int poop_service_restart_next(
	struct poop_service_restart *state, int64_t now_ms) {
	(void)state;
	(void)now_ms;
	return 0;
}

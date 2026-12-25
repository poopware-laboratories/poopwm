#include "poopwm/core/service_restart.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { WINDOW_MS = 60000, MAX_RECENT = 4 };

static void forget_old(struct poop_service_restart *state, int64_t now_ms) {
	size_t kept = 0;
	for (size_t i = 0; i < state->count; i++)
		if (now_ms - state->recent[i] <= WINDOW_MS)
			state->recent[kept++] = state->recent[i];
	state->count = kept;
}

int poop_service_restart_next(
	struct poop_service_restart *state, int64_t now_ms) {
	static const int delays_ms[MAX_RECENT] = {1000, 2000, 4000, 8000};
	forget_old(state, now_ms);
	if (state->gave_up || state->count == MAX_RECENT) {
		state->gave_up = true;
		return -1;
	}
	int delay_ms = delays_ms[state->count];
	state->recent[state->count++] = now_ms;
	return delay_ms;
}

#include "poopwm/core/restart.h"

#include <stddef.h>
#include <stdint.h>

enum { WINDOW_MS = 60000, MAX_RECENT = 2 };

static void forget_old(struct poop_restart *state, int64_t now_ms) {
	size_t kept = 0;
	for (size_t i = 0; i < state->count; i++)
		if (now_ms - state->recent[i] <= WINDOW_MS)
			state->recent[kept++] = state->recent[i];
	state->count = kept;
}

struct poop_restart_decision poop_restart_next(
	struct poop_restart *state, int64_t now_ms, int64_t starting_ms) {
	static const int delays_ms[] = {0, 1000, 2000};
	// Bringing the earlier failures closer has the same effect as stopping the
	// clock for that long.
	for (size_t i = 0; i < state->count; i++)
		state->recent[i] += starting_ms;
	forget_old(state, now_ms);
	size_t earlier = state->count;
	if (earlier == MAX_RECENT) {
		// Too many. Safe mode gets as many attempts of its own.
		state->gave_up = state->gave_up || state->safe;
		state->safe = true;
		state->count = 0;
	} else {
		state->recent[state->count++] = now_ms;
	}
	if (state->gave_up)
		return (struct poop_restart_decision){.action = POOP_RESTART_GIVE_UP};
	return (struct poop_restart_decision){
		.action = state->safe ? POOP_RESTART_SAFE : POOP_RESTART_NORMAL,
		.delay_ms = delays_ms[earlier],
	};
}

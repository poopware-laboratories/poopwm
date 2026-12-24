#ifndef POOPWM_CORE_RESTART_H
#define POOPWM_CORE_RESTART_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// What poopwm-session does after the compositor failed.
enum poop_restart_action {
	POOP_RESTART_NORMAL,
	POOP_RESTART_SAFE, // with --safe, from here on
	POOP_RESTART_GIVE_UP,
};

struct poop_restart_decision {
	enum poop_restart_action action;
	int delay_ms; // before the next start
};

// The failures so far. Starts as {0}.
struct poop_restart {
	int64_t recent[2]; // times of the last failures that still count
	size_t count; // used entries of recent
	bool safe;
	bool gave_up;
};

// Records a failure at now_ms, on a clock that never goes back, and decides.
// The third failure within a minute leads to safe mode, and the third one there
// ends the session. The minute doesn't include starting_ms, the time that the
// compositor spent on starting: one that hangs each time must get there too.
struct poop_restart_decision poop_restart_next(
	struct poop_restart *state, int64_t now_ms, int64_t starting_ms);

#endif

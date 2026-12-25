#ifndef POOPWM_PLATFORM_SUPERVISOR_H
#define POOPWM_PLATFORM_SUPERVISOR_H

#include "poopwm/core/announce.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

struct poop_autostart_app;
struct poop_supervised;

enum { POOP_SUPERVISOR_ASKED_MAX = 256 };

// Runs the autostart apps as our children. Starts as {0}.
struct poop_supervisor {
	struct poop_autostart_app *apps;
	struct poop_supervised *states; // one for each app
	size_t count;
	bool has_read; // which ones there are
	bool is_active; // so those that crash start again
	struct poop_announcement changes; // to our environment, for the apps
	pid_t asked[POOP_SUPERVISOR_ASKED_MAX]; // to end, and still there
	size_t asked_count;
};

// Starts all that don't run. The strings in changes have to stay valid.
void poop_supervisor_start(struct poop_supervisor *supervisor,
	const struct poop_announcement *changes);

// Without a display, they would only fail. Nothing starts until the next call
// of poop_supervisor_start().
void poop_supervisor_pause(struct poop_supervisor *supervisor);

// When to call the second one, to start what has crashed.
int64_t poop_supervisor_deadline_ms(const struct poop_supervisor *supervisor);
void poop_supervisor_process(struct poop_supervisor *supervisor);

// Call for every child that has ended, with its status from waitpid().
void poop_supervisor_note_end(
	struct poop_supervisor *supervisor, pid_t child, int status);

// Asks all our children to end, except those in keep, each of them once. By
// force, it kills them. Returns whether any is left. Call it again after each
// end, because then the children of that one can be ours.
bool poop_supervisor_end_children(struct poop_supervisor *supervisor,
	const pid_t *keep, size_t count, bool by_force);

void poop_supervisor_destroy(struct poop_supervisor *supervisor);

#endif

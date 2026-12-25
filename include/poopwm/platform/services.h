#ifndef POOPWM_PLATFORM_SERVICES_H
#define POOPWM_PLATFORM_SERVICES_H

#include "poopwm/core/unit_name.h"
#include "poopwm/platform/supervisor.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

struct poop_announcement;
struct poop_bus;

// The programs that belong to a session, such as autostart apps and portals.
// systemd runs them, if it knows about the session. Otherwise, we run the
// autostart apps, and the message bus starts portals when they are needed.
struct poop_services {
	bool has_asked_systemd; // so we never run them, or some would run twice
	bool may_run; // under systemd
	int stops; // that systemd is not done with
	bool has_explained; // that nothing starts them
	bool has_launched; // apps as our children
	unsigned launches; // through systemd
	char slice[POOP_UNIT_NAME_SIZE]; // of these, or empty if there are none
	struct poop_supervisor supervisor;
};

struct poop_services_host {
	struct poop_bus *systemd; // or NULL if it can't be used
	// Another session has its own already, and shares the message bus with us.
	bool others_have_them;
	// Another session began after ours. systemd starts programs on its display.
	// poop_services_launch doesn't need this.
	bool others_by_now;
	const struct poop_announcement *changes; // to our environment, for them
};

// Starts those that don't run, so call it again after a crash of the
// compositor, which takes them with it. The strings in changes have to stay
// valid.
void poop_services_start(
	struct poop_services *services, const struct poop_services_host *host);

// Starts an app that the user asked for. argv ends with NULL. A failure costs
// one line.
void poop_services_launch(struct poop_services *services,
	const struct poop_services_host *host, char *const argv[]);

// The display is gone, so nothing starts until the next call of the above.
void poop_services_pause(struct poop_services *services);

// When to call the second one, to start what has crashed.
int64_t poop_services_deadline_ms(const struct poop_services *services);
void poop_services_process(struct poop_services *services);

// Call for every child that has ended, with its status from waitpid().
void poop_services_note_end(
	struct poop_services *services, pid_t child, int status);

// Begins to stop what systemd runs. This has no time limit. With others, it
// leaves alone what they share with us.
void poop_services_stop(
	struct poop_services *services, struct poop_bus *systemd, bool others);
bool poop_services_are_stopping(const struct poop_services *services);

// Ends all our children except those in keep, unless systemd runs everything.
// See poop_supervisor_end_children(). Returns whether any is left.
bool poop_services_end_children(struct poop_services *services,
	const pid_t *keep, size_t count, bool by_force);

void poop_services_destroy(struct poop_services *services);

#endif

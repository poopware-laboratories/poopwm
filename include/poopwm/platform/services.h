#ifndef POOPWM_PLATFORM_SERVICES_H
#define POOPWM_PLATFORM_SERVICES_H

#include <stdbool.h>

struct poop_bus;

// The programs that belong to a session, such as autostart apps and portals.
// systemd runs them, if it knows about the session. Otherwise, nothing starts
// them yet, and we say so.
struct poop_services {
	bool may_run; // under systemd
	bool is_stopping;
	bool has_explained; // that nothing starts them
};

// Starts those that don't run, so call it again after a crash of the
// compositor, which takes them with it. systemd is NULL if it can't be used.
// others is whether another session runs by now: systemd starts programs on its
// display.
void poop_services_start(
	struct poop_services *services, struct poop_bus *systemd, bool others);

// Begins to stop them. This has no time limit. With others, it leaves alone
// what they share with us.
void poop_services_stop(
	struct poop_services *services, struct poop_bus *systemd, bool others);
bool poop_services_are_stopping(const struct poop_services *services);

#endif

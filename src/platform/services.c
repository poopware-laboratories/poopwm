#include "poopwm/platform/services.h"

#include "poopwm/platform/bus.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

// Both are in data/systemd. The second one conflicts with the first, so its
// start is over once everything in the first has stopped.
static const char session_unit[] = "poopwm-session.target";
static const char shutdown_unit[] = "poopwm-session-shutdown.target";

static void go_on_without(struct poop_services *services) {
	if (!services->has_explained)
		(void)fputs(
			"poopwm-session: autostart apps will not start in this "
			"session\n",
			stderr);
	services->has_explained = true;
}

static void note_start(
	void *data, enum poop_unit_answer answer, const char *problem) {
	struct poop_services *services = data;
	if (answer == POOP_UNIT_STARTS)
		return;
	(void)fprintf(stderr,
		"poopwm-session: systemd did not start the services: %s%s\n", problem,
		answer == POOP_UNIT_MISSING ? " 'make install' adds it." : "");
	// Otherwise, those from an earlier start may still run.
	if (answer == POOP_UNIT_MISSING)
		services->may_run = false;
	if (answer != POOP_UNIT_NO_ANSWER)
		go_on_without(services);
}

void poop_services_start(
	struct poop_services *services, struct poop_bus *systemd, bool others) {
	if (systemd == NULL) {
		go_on_without(services);
		return;
	}
	if (others) {
		(void)fputs(
			"poopwm-session: there is another session by now, so "
			"autostart apps will not start in this one again\n",
			stderr);
		return;
	}
	services->may_run = true;
	poop_bus_start_unit(systemd, session_unit, note_start, services);
}

static void note_stop(void *data, const char *problem) {
	struct poop_services *services = data;
	services->is_stopping = false;
	if (problem != NULL)
		(void)fprintf(stderr,
			"poopwm-session: systemd did not stop the services: %s\n", problem);
}

void poop_services_stop(
	struct poop_services *services, struct poop_bus *systemd, bool others) {
	if (!services->may_run || systemd == NULL)
		return;
	services->may_run = false;
	services->is_stopping = true;
	// graphical-session.target ends with ours, unless the others need it.
	if (others)
		poop_bus_stop_unit(systemd, session_unit, note_stop, services);
	else
		poop_bus_run_unit(systemd, shutdown_unit, note_stop, services);
}

bool poop_services_are_stopping(const struct poop_services *services) {
	return services->is_stopping;
}

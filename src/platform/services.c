#include "poopwm/platform/services.h"

#include "poopwm/core/unit_name.h"
#include "poopwm/platform/bus.h"
#include "poopwm/platform/program_path.h"
#include "poopwm/platform/spawn.h"
#include "poopwm/platform/supervisor.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>
#include <unistd.h>

enum { PATH_SIZE = 4096 };

// Both are in data/systemd. The second one conflicts with the first, so its
// start is over once everything in the first has stopped.
static const char session_unit[] = "poopwm-session.target";
static const char shutdown_unit[] = "poopwm-session-shutdown.target";

static void go_on_without(struct poop_services *services, const char *reason) {
	if (!services->has_explained)
		(void)fprintf(stderr,
			"poopwm-session: %sautostart apps will not start in this "
			"session\n",
			reason);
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
		go_on_without(services, "");
}

static void start_with_systemd(
	struct poop_services *services, const struct poop_services_host *host) {
	if (host->others_by_now) {
		(void)fputs(
			"poopwm-session: there is another session by now, so "
			"autostart apps will not start in this one again\n",
			stderr);
		return;
	}
	services->has_asked_systemd = true;
	services->may_run = true;
	poop_bus_start_unit(host->systemd, session_unit, note_start, services);
}

void poop_services_start(
	struct poop_services *services, const struct poop_services_host *host) {
	if (host->systemd != NULL)
		start_with_systemd(services, host);
	else if (services->has_asked_systemd)
		(void)fputs(
			"poopwm-session: we can't reach systemd any more, so autostart "
			"apps will not start again\n",
			stderr);
	else if (host->others_have_them)
		go_on_without(services, "another session runs already, so ");
	else
		poop_supervisor_start(&services->supervisor, host->changes);
}

static void complain(const char *program, const char *problem) {
	(void)fprintf(
		stderr, "poopwm-session: could not start %s: %s\n", program, problem);
}

void poop_services_launch(struct poop_services *services,
	const struct poop_services_host *host, char *const argv[]) {
	if (host->systemd == NULL) {
		services->has_launched = true;
		pid_t ignored = 0; // we wait for all our children
		int error = poop_spawn_app(argv, NULL, host->changes, &ignored);
		if (error != 0)
			complain(argv[0], strerror(error));
		return;
	}
	char path[PATH_SIZE];
	if (!poop_program_find(argv[0], path, sizeof(path))) {
		complain(argv[0], "there is no such program");
		return;
	}
	char unit[POOP_UNIT_NAME_SIZE];
	poop_unit_name(argv[0], (long)getpid(), ++services->launches, unit);
	const struct poop_bus_app app = {
		.unit = unit,
		.path = path,
		.argv = argv,
		.changes = host->changes,
	};
	poop_bus_start_app(host->systemd, &app, complain);
}

void poop_services_pause(struct poop_services *services) {
	poop_supervisor_pause(&services->supervisor);
}

int64_t poop_services_deadline_ms(const struct poop_services *services) {
	return poop_supervisor_deadline_ms(&services->supervisor);
}

void poop_services_process(struct poop_services *services) {
	poop_supervisor_process(&services->supervisor);
}

void poop_services_note_end(
	struct poop_services *services, pid_t child, int status) {
	poop_supervisor_note_end(&services->supervisor, child, status);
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

bool poop_services_end_children(struct poop_services *services,
	const pid_t *keep, size_t count, bool by_force) {
	return (!services->has_asked_systemd || services->has_launched) &&
		poop_supervisor_end_children(
			&services->supervisor, keep, count, by_force);
}

void poop_services_destroy(struct poop_services *services) {
	poop_supervisor_destroy(&services->supervisor);
}

#include "poopwm/platform/services.h"

#include "poopwm/core/announce.h"
#include "poopwm/core/environment.h"
#include "poopwm/core/error.h"
#include "poopwm/core/unit_name.h"
#include "poopwm/platform/bus.h"
#include "poopwm/platform/program_path.h"
#include "poopwm/platform/spawn.h"
#include "poopwm/platform/supervisor.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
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

// They have a slice of their own, because logout has to end them in every case:
// without our units, in safe mode, and next to another session that keeps
// graphical-session.target.
static void launch_with_systemd(struct poop_services *services,
	const struct poop_services_host *host, char *const argv[]) {
	char path[PATH_SIZE];
	if (!poop_program_find(argv[0], path, sizeof(path))) {
		complain(argv[0], "there is no such program");
		return;
	}
	extern char **environ;
	char **environment = NULL;
	enum poop_error error =
		poop_environment_create(environ, host->changes, &environment);
	if (error != POOP_OK) {
		complain(argv[0], poop_error_string(error));
		return;
	}
	poop_environment_reduce_for_unit(environment);
	char unit[POOP_UNIT_NAME_SIZE];
	poop_unit_name(argv[0], (long)getpid(), ++services->launches, unit);
	poop_unit_slice_name((long)getpid(), services->slice);
	const struct poop_bus_app app = {
		.unit = unit,
		.slice = services->slice,
		.path = path,
		.argv = argv,
		.environment = environment,
		.unset = host->changes->unset,
		.unset_count = host->changes->unset_count,
	};
	poop_bus_start_app(host->systemd, &app, complain);
	free((void *)environment);
}

void poop_services_launch(struct poop_services *services,
	const struct poop_services_host *host, char *const argv[]) {
	if (host->systemd != NULL) {
		launch_with_systemd(services, host, argv);
		return;
	}
	services->has_launched = true;
	pid_t ignored = 0; // we wait for all our children
	int error = poop_spawn_app(argv, NULL, host->changes, &ignored);
	if (error != 0)
		complain(argv[0], strerror(error));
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
	services->stops--;
	if (problem != NULL)
		(void)fprintf(stderr,
			"poopwm-session: systemd did not stop the services: %s\n", problem);
}

void poop_services_stop(
	struct poop_services *services, struct poop_bus *systemd, bool others) {
	if (systemd == NULL)
		return;
	if (services->slice[0] != '\0') {
		services->stops++;
		poop_bus_stop_unit(systemd, services->slice, note_stop, services);
	}
	if (!services->may_run)
		return;
	services->may_run = false;
	services->stops++;
	// graphical-session.target ends with ours, unless the others need it.
	if (others)
		poop_bus_stop_unit(systemd, session_unit, note_stop, services);
	else
		poop_bus_run_unit(systemd, shutdown_unit, note_stop, services);
}

bool poop_services_are_stopping(const struct poop_services *services) {
	return services->stops > 0;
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

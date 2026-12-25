#include "poopwm/platform/supervisor.h"

#include "poopwm/core/announce.h"
#include "poopwm/core/environment.h"
#include "poopwm/core/error.h"
#include "poopwm/core/service_restart.h"
#include "poopwm/platform/autostart_files.h"
#include "poopwm/platform/clock.h"
#include "poopwm/platform/reaper.h"
#include "poopwm/platform/spawn.h"

#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>

struct poop_supervised {
	const struct poop_autostart_app *app;
	pid_t pid; // or 0
	int64_t due_ms; // when to start it, or POOP_NEVER
	struct poop_service_restart failures;
};

static void read_apps(struct poop_supervisor *supervisor) {
	struct poop_autostart_app *apps = NULL;
	size_t count = 0;
	enum poop_error error = poop_autostart_files_read(&apps, &count);
	if (error == POOP_OK && count == 0) {
		poop_autostart_files_destroy(apps, count);
		return;
	}
	struct poop_supervised *states = NULL;
	if (error == POOP_OK)
		states = calloc(count, sizeof(*states));
	if (states == NULL) {
		(void)fprintf(stderr, "poopwm-session: no autostart apps: %s\n",
			poop_error_string(POOP_ERR_MEMORY));
		poop_autostart_files_destroy(apps, count);
		return;
	}
	for (size_t i = 0; i < count; i++) {
		states[i].app = &apps[i];
		states[i].due_ms = POOP_NEVER;
	}
	supervisor->apps = apps;
	supervisor->states = states;
	supervisor->count = count;
}

static void handle_failure(struct poop_supervised *service, const char *what) {
	int64_t now = poop_now_ms();
	int delay_ms = poop_service_restart_next(&service->failures, now);
	const char *file = service->app->file;
	if (delay_ms < 0) {
		(void)fprintf(stderr,
			"poopwm-session: %s %s; giving up, because it keeps failing\n",
			file, what);
		return;
	}
	service->due_ms = now + delay_ms;
	(void)fprintf(stderr, "poopwm-session: %s %s; starting it again in %d s\n",
		file, what, delay_ms / 1000);
}

static void start(
	struct poop_supervised *service, const struct poop_announcement *changes) {
	extern char **environ;
	const struct poop_autostart_app *app = service->app;
	char **environment = NULL;
	service->due_ms = POOP_NEVER;
	if (poop_environment_create(environ, changes, &environment) != POOP_OK) {
		handle_failure(service, "could not be started");
		return;
	}
	int error =
		poop_spawn_app(app->argv, app->directory, environment, &service->pid);
	free((void *)environment);
	if (error == 0)
		return;
	service->pid = 0;
	if (poop_spawn_may_work_later(error))
		handle_failure(service, "could not be started");
	else
		(void)fprintf(stderr, "poopwm-session: %s: %s: %s\n", app->file,
			app->argv[0], strerror(error));
}

void poop_supervisor_start(struct poop_supervisor *supervisor,
	const struct poop_announcement *changes) {
	if (!supervisor->has_read)
		read_apps(supervisor);
	supervisor->has_read = true;
	supervisor->is_active = true;
	supervisor->changes = *changes;
	for (size_t i = 0; i < supervisor->count; i++) {
		struct poop_supervised *service = &supervisor->states[i];
		service->failures = (struct poop_service_restart){.count = 0};
		if (service->pid == 0)
			start(service, changes);
	}
}

void poop_supervisor_pause(struct poop_supervisor *supervisor) {
	supervisor->is_active = false;
	for (size_t i = 0; i < supervisor->count; i++)
		supervisor->states[i].due_ms = POOP_NEVER;
}

int64_t poop_supervisor_deadline_ms(const struct poop_supervisor *supervisor) {
	int64_t first = POOP_NEVER;
	for (size_t i = 0; i < supervisor->count; i++)
		if (supervisor->states[i].due_ms < first)
			first = supervisor->states[i].due_ms;
	return first;
}

void poop_supervisor_process(struct poop_supervisor *supervisor) {
	int64_t now = poop_now_ms();
	for (size_t i = 0; i < supervisor->count; i++)
		if (supervisor->states[i].due_ms <= now)
			start(&supervisor->states[i], &supervisor->changes);
}

static void forget_asked(struct poop_supervisor *supervisor, pid_t child) {
	for (size_t i = 0; i < supervisor->asked_count; i++)
		if (supervisor->asked[i] == child) {
			supervisor->asked[i] = supervisor->asked[--supervisor->asked_count];
			return;
		}
}

void poop_supervisor_note_end(
	struct poop_supervisor *supervisor, pid_t child, int status) {
	forget_asked(supervisor, child);
	for (size_t i = 0; i < supervisor->count; i++) {
		struct poop_supervised *service = &supervisor->states[i];
		if (service->pid != child)
			continue;
		service->pid = 0;
		if (!supervisor->is_active || poop_spawn_is_clean_end(status))
			return;
		char what[64];
		poop_spawn_describe_end(status, what, sizeof(what));
		handle_failure(service, what);
		return;
	}
}

static bool is_in(const pid_t *list, size_t count, pid_t child) {
	for (size_t i = 0; i < count; i++)
		if (list[i] == child)
			return true;
	return false;
}

// Some programs take a second SIGTERM as a wish to end without saving.
static void ask_once(struct poop_supervisor *supervisor, pid_t child) {
	if (is_in(supervisor->asked, supervisor->asked_count, child) ||
		supervisor->asked_count == POOP_SUPERVISOR_ASKED_MAX)
		return;
	(void)kill(child, SIGTERM);
	(void)kill(child, SIGCONT); // a stopped one would not notice
	supervisor->asked[supervisor->asked_count++] = child;
}

// Where the system can't list our children, we still know the apps.
static size_t find_children(const struct poop_supervisor *supervisor,
	pid_t children[POOP_SUPERVISOR_ASKED_MAX]) {
	size_t count = poop_reaper_children(children, POOP_SUPERVISOR_ASKED_MAX);
	for (size_t i = 0; i < supervisor->count; i++) {
		pid_t child = supervisor->states[i].pid;
		if (child != 0 && count < POOP_SUPERVISOR_ASKED_MAX &&
			!is_in(children, count, child))
			children[count++] = child;
	}
	return count;
}

bool poop_supervisor_end_children(struct poop_supervisor *supervisor,
	const pid_t *keep, size_t count, bool by_force) {
	pid_t children[POOP_SUPERVISOR_ASKED_MAX];
	size_t found = find_children(supervisor, children);
	bool is_any_left = false;
	for (size_t i = 0; i < found; i++) {
		if (is_in(keep, count, children[i]))
			continue;
		is_any_left = true;
		if (by_force)
			(void)kill(children[i], SIGKILL);
		else
			ask_once(supervisor, children[i]);
	}
	return is_any_left;
}

void poop_supervisor_destroy(struct poop_supervisor *supervisor) {
	poop_autostart_files_destroy(supervisor->apps, supervisor->count);
	free(supervisor->states);
	*supervisor = (struct poop_supervisor){.count = 0};
}

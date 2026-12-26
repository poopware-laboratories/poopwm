#include "poopwm/platform/x11_service.h"

#include "poopwm/core/announce.h"
#include "poopwm/core/error.h"
#include "poopwm/core/service_restart.h"
#include "poopwm/platform/clock.h"
#include "poopwm/platform/program_path.h"
#include "poopwm/platform/spawn.h"
#include "poopwm/platform/x11_socket.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>

static const char program[] = "poopwm-x11";

bool poop_x11_helper_find(const char *compositor, char *path, size_t size) {
	char expected[POOP_X11_HELPER_SIZE];
	if (!poop_program_find(compositor, expected, sizeof(expected)))
		return false;
	char *name = strrchr(expected, '/') + 1; // the path starts at the root
	if (sizeof(program) > sizeof(expected) - (size_t)(name - expected))
		return false;
	memcpy(name, program, sizeof(program));
	return poop_program_find(expected, path, size);
}

static const char *open_display(
	struct poop_x11_service *service, const char *compositor) {
	char xwayland[POOP_X11_HELPER_SIZE];
	if (!poop_x11_helper_find(
			compositor, service->helper, sizeof(service->helper)))
		return "poopwm-x11 is missing; 'make install' adds it";
	if (!poop_program_find("Xwayland", xwayland, sizeof(xwayland)))
		return "Xwayland is not installed";
	enum poop_error error =
		poop_x11_socket_open(poop_x11_socket_folder(), &service->socket);
	return error != POOP_OK ? poop_error_string(error) : NULL;
}

void poop_x11_service_open(
	struct poop_x11_service *service, const char *compositor) {
	*service = (struct poop_x11_service){
		.socket = {.fd = -1, .reserved_fd = -1}, .due_ms = POOP_NEVER};
	const char *problem = open_display(service, compositor);
	if (problem != NULL)
		(void)fprintf(
			stderr, "poopwm-session: X11 apps will not start: %s\n", problem);
}

const char *poop_x11_service_display(const struct poop_x11_service *service) {
	return service->socket.fd >= 0 ? service->socket.name : NULL;
}

static void handle_failure(struct poop_x11_service *service, const char *what) {
	int64_t now = poop_now_ms();
	int delay_ms = poop_service_restart_next(&service->failures, now);
	if (delay_ms < 0) {
		(void)fprintf(stderr,
			"poopwm-session: %s %s; giving up, so X11 apps will not start any "
			"more\n",
			program, what);
		// Apps would wait for an answer forever.
		poop_x11_service_close(service);
		return;
	}
	service->due_ms = now + delay_ms;
	(void)fprintf(stderr, "poopwm-session: %s %s; starting it again in %d s\n",
		program, what, delay_ms / 1000);
}

static void spawn(struct poop_x11_service *service) {
	char fd[12];
	(void)snprintf(fd, sizeof(fd), "%d", service->socket.fd);
	char *argv[] = {(char *)program, (char *)"--display", service->socket.name,
		(char *)"--listen-fd", fd, NULL};
	service->due_ms = POOP_NEVER;
	service->is_outdated = false;
	int error = poop_spawn_service(service->helper, argv, &service->changes,
		service->socket.fd, &service->pid);
	if (error == 0)
		return;
	service->pid = 0;
	handle_failure(service, "could not be started");
}

void poop_x11_service_start(
	struct poop_x11_service *service, const struct poop_announcement *changes) {
	if (service->socket.fd < 0)
		return;
	service->changes = *changes;
	service->failures = (struct poop_service_restart){.count = 0};
	service->is_active = true;
	// The old one can still be about to end.
	if (service->pid == 0)
		spawn(service);
}

void poop_x11_service_pause(struct poop_x11_service *service) {
	service->is_active = false;
	service->is_outdated = service->pid != 0;
	service->due_ms = POOP_NEVER;
}

int64_t poop_x11_service_deadline_ms(const struct poop_x11_service *service) {
	return service->due_ms;
}

void poop_x11_service_process(struct poop_x11_service *service) {
	if (service->due_ms <= poop_now_ms())
		spawn(service);
}

void poop_x11_service_note_end(
	struct poop_x11_service *service, pid_t child, int status) {
	if (child != service->pid)
		return;
	service->pid = 0;
	if (!service->is_active)
		return;
	if (service->is_outdated) {
		spawn(service);
		return;
	}
	char what[64] = "ended";
	if (!poop_spawn_is_clean_end(status))
		poop_spawn_describe_end(status, what, sizeof(what));
	handle_failure(service, what);
}

void poop_x11_service_close(struct poop_x11_service *service) {
	poop_x11_socket_close(&service->socket);
}

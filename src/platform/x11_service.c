#include "poopwm/platform/x11_service.h"

#include "poopwm/core/announce.h"
#include "poopwm/platform/clock.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

bool poop_x11_helper_find(const char *compositor, char *path, size_t size) {
	(void)compositor;
	if (size > 0)
		path[0] = '\0';
	return false;
}

void poop_x11_service_open(
	struct poop_x11_service *service, const char *compositor) {
	(void)compositor;
	*service = (struct poop_x11_service){.due_ms = POOP_NEVER};
}

const char *poop_x11_service_display(const struct poop_x11_service *service) {
	(void)service;
	return NULL;
}

void poop_x11_service_start(
	struct poop_x11_service *service, const struct poop_announcement *changes) {
	service->changes = *changes;
}

void poop_x11_service_pause(struct poop_x11_service *service) {
	service->is_active = false;
}

int64_t poop_x11_service_deadline_ms(const struct poop_x11_service *service) {
	return service->due_ms;
}

void poop_x11_service_process(struct poop_x11_service *service) {
	(void)service;
}

void poop_x11_service_note_end(
	struct poop_x11_service *service, pid_t child, int status) {
	(void)service;
	(void)child;
	(void)status;
}

void poop_x11_service_close(struct poop_x11_service *service) {
	service->due_ms = POOP_NEVER;
}

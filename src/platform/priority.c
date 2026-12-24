#include "poopwm/platform/priority.h"

#include "poopwm/core/error.h"
#include "poopwm/platform/bus.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <sys/types.h>

static void note_answer(void *data, const char *problem) {
	struct poop_priority *priority = data;
	priority->is_over = true;
	if (problem != NULL)
		(void)fprintf(stderr,
			"poopwm-session: no higher priority for poopwm: %s\n", problem);
}

void poop_priority_ask(struct poop_priority *priority, pid_t pid) {
	poop_priority_end(priority);
	enum poop_error error =
		poop_bus_connect(POOP_BUS_SYSTEM, &priority->system);
	if (error == POOP_OK)
		poop_bus_request_priority(priority->system, pid, note_answer, priority);
	else
		note_answer(priority, poop_error_string(error));
}

void poop_priority_process(struct poop_priority *priority) {
	if (priority->system == NULL)
		return;
	(void)poop_bus_process(priority->system);
	if (priority->is_over)
		poop_priority_end(priority);
}

void poop_priority_end(struct poop_priority *priority) {
	poop_bus_destroy(priority->system);
	*priority = (struct poop_priority){.system = NULL};
}

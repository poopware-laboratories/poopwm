#include "poopwm/platform/x11_search.h"

#include "poopwm/core/error.h"
#include "poopwm/platform/bus.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>
#include <unistd.h>

static void note_answer(void *data, bool present) {
	struct poop_x11_search *search = data;
	search->is_over = true;
	search->has_found_one = present;
}

static void hang_up(struct poop_x11_search *search) {
	poop_bus_destroy(search->system);
	search->system = NULL;
}

void poop_x11_search_begin(struct poop_x11_search *search) {
	poop_x11_search_end(search);
	if (poop_bus_connect(POOP_BUS_SYSTEM, &search->system) == POOP_OK)
		poop_bus_find_x11_session(search->system, getuid(),
			getenv("XDG_SESSION_ID"), note_answer, search);
	else
		note_answer(search, false);
}

void poop_x11_search_process(struct poop_x11_search *search) {
	if (search->system == NULL)
		return;
	(void)poop_bus_process(search->system);
	if (search->is_over)
		hang_up(search);
}

void poop_x11_search_end(struct poop_x11_search *search) {
	hang_up(search);
	*search = (struct poop_x11_search){.system = NULL};
}

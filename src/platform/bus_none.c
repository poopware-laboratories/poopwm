// Stands in for bus_sd.c in builds without D-Bus.
#include "poopwm/core/error.h"
#include "poopwm/platform/bus.h"
#include "poopwm/platform/clock.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum poop_error poop_bus_connect(
	enum poop_bus_kind kind, struct poop_bus **out) {
	(void)kind;
	*out = NULL;
	return POOP_ERR_NO_DBUS;
}

void poop_bus_destroy(struct poop_bus *bus) { (void)bus; }

int poop_bus_fd(const struct poop_bus *bus) {
	(void)bus;
	return -1;
}

short poop_bus_events(const struct poop_bus *bus) {
	(void)bus;
	return 0;
}

int64_t poop_bus_deadline_ms(const struct poop_bus *bus) {
	(void)bus;
	return POOP_NEVER;
}

bool poop_bus_process(struct poop_bus *bus) {
	(void)bus;
	return false;
}

bool poop_bus_is_ready(const struct poop_bus *bus) {
	(void)bus;
	return false;
}

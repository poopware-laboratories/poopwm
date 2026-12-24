#include "poopwm/core/announce.h"
#include "poopwm/core/error.h"
#include "poopwm/platform/bus.h"
#include "poopwm/platform/clock.h"
#include "poopwm/platform/sd_bus.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

enum {
	ANSWER_TIMEOUT_MS = 2000,
	// How much to do in one go, so that a busy bus can't keep us from the rest.
	STEPS_AT_ONCE = 64,
};

struct poop_bus {
	sd_bus *connection; // NULL once it is lost
	int64_t login_deadline_ms; // sd-bus itself would wait for much longer
};

enum poop_error poop_bus_connect(
	enum poop_bus_kind kind, struct poop_bus **out) {
	*out = NULL;
	struct poop_bus *bus = calloc(1, sizeof(*bus));
	if (bus == NULL)
		return POOP_ERR_MEMORY;
	int result = 0;
	if (kind == POOP_BUS_SYSTEM)
		result = sd_bus_open_system(&bus->connection);
	else
		result = sd_bus_open_user(&bus->connection);
	if (result < 0) {
		free(bus);
		return POOP_ERR_BUS;
	}
	bus->login_deadline_ms = poop_now_ms() + ANSWER_TIMEOUT_MS;
	*out = bus;
	return POOP_OK;
}

static void hang_up(struct poop_bus *bus) {
	sd_bus_close(bus->connection);
	bus->connection = sd_bus_unref(bus->connection);
}

void poop_bus_destroy(struct poop_bus *bus) {
	if (bus == NULL)
		return;
	hang_up(bus);
	free(bus);
}

int poop_bus_fd(const struct poop_bus *bus) {
	int fd = bus->connection != NULL ? sd_bus_get_fd(bus->connection) : -1;
	return fd < 0 ? -1 : fd;
}

short poop_bus_events(const struct poop_bus *bus) {
	int events =
		bus->connection != NULL ? sd_bus_get_events(bus->connection) : 0;
	return events < 0 ? 0 : (short)events;
}

bool poop_bus_is_ready(const struct poop_bus *bus) {
	return bus->connection != NULL && sd_bus_is_ready(bus->connection) > 0;
}

int64_t poop_bus_deadline_ms(const struct poop_bus *bus) {
	if (bus->connection == NULL)
		return POOP_NEVER;
	uint64_t deadline_us = UINT64_MAX;
	(void)sd_bus_get_timeout(bus->connection, &deadline_us);
	// Rounded up, or the loop would spin until the last millisecond is over.
	int64_t deadline = deadline_us >= INT64_MAX - 999
		? POOP_NEVER
		: (int64_t)((deadline_us + 999) / 1000);
	if (!poop_bus_is_ready(bus) && bus->login_deadline_ms < deadline)
		return bus->login_deadline_ms;
	return deadline;
}

bool poop_bus_process(struct poop_bus *bus) {
	if (bus->connection == NULL)
		return false;
	int result = 1;
	for (int i = 0; i < STEPS_AT_ONCE && result > 0; i++)
		result = sd_bus_process(bus->connection, NULL);
	bool is_late =
		!poop_bus_is_ready(bus) && poop_now_ms() >= bus->login_deadline_ms;
	if (result >= 0 && sd_bus_is_open(bus->connection) > 0 && !is_late)
		return true;
	hang_up(bus);
	return false;
}

// Stubs.
void poop_bus_find_systemd(
	struct poop_bus *bus, poop_bus_found_systemd found, void *data) {
	(void)bus;
	found(data, false, false);
}

void poop_bus_announce(struct poop_bus *bus,
	const struct poop_announcement *what, poop_bus_done done, void *data) {
	(void)bus;
	(void)what;
	done(data, "not yet");
}

void poop_bus_withdraw(struct poop_bus *bus,
	const struct poop_announcement *what, poop_bus_done done, void *data) {
	(void)bus;
	(void)what;
	done(data, "not yet");
}

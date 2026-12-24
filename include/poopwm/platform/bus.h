#ifndef POOPWM_PLATFORM_BUS_H
#define POOPWM_PLATFORM_BUS_H

#include "poopwm/core/error.h"

#include <stdbool.h>
#include <stdint.h>

// A connection to a message bus, for use in a poll() loop. Nothing here waits:
// a bus that doesn't answer within two seconds counts as lost.
struct poop_bus;

enum poop_bus_kind {
	POOP_BUS_SESSION, // DBUS_SESSION_BUS_ADDRESS
	POOP_BUS_SYSTEM, // DBUS_SYSTEM_BUS_ADDRESS
};

// Begins to connect. Fails if nothing listens there, or if D-Bus support was
// left out of the build.
enum poop_error poop_bus_connect(
	enum poop_bus_kind kind, struct poop_bus **out);
void poop_bus_destroy(struct poop_bus *bus);

// What to wait for. After a loss: -1, 0 and POOP_NEVER.
int poop_bus_fd(const struct poop_bus *bus);
short poop_bus_events(const struct poop_bus *bus);
int64_t poop_bus_deadline_ms(const struct poop_bus *bus);

// Sends and receives what is possible now. Returns false once the bus is lost.
bool poop_bus_process(struct poop_bus *bus);

// Whether the bus has let us in. Calls made before that are sent later.
bool poop_bus_is_ready(const struct poop_bus *bus);

#endif

#ifndef POOPWM_CORE_BUS_CHOICE_H
#define POOPWM_CORE_BUS_CHOICE_H

#include <stdbool.h>
#include <stddef.h>

// Where the session finds its message bus.
enum poop_bus_choice {
	POOP_BUS_USE_ADDRESS, // the one in DBUS_SESSION_BUS_ADDRESS
	POOP_BUS_USE_SOCKET, // the one on $XDG_RUNTIME_DIR/bus
	POOP_BUS_START_OWN,
};

// The address is the inherited one. NULL and empty both mean unset. We don't
// replace one that doesn't work: the login manager chose it.
enum poop_bus_choice poop_bus_choose(const char *address, bool socket_answers);

// Writes the D-Bus address of the socket at path. Returns false if it doesn't
// fit.
bool poop_bus_format_address(const char *path, char *out, size_t size);

#endif

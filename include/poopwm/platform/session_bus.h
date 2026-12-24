#ifndef POOPWM_PLATFORM_SESSION_BUS_H
#define POOPWM_PLATFORM_SESSION_BUS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

struct poop_bus;

// The message bus of a session, for its poll() loop. If anything goes wrong, it
// prints one line, and the session goes on without a bus.
struct poop_session_bus {
	struct poop_bus *connection; // or NULL
	pid_t daemon; // the dbus-daemon that we started, or 0
	int address_fd; // where it tells its address, or -1
	int64_t deadline_ms; // for that
	char address[512];
	size_t length;
};

// Finds a bus or starts one. Sets DBUS_SESSION_BUS_ADDRESS once it is known.
void poop_session_bus_begin(struct poop_session_bus *bus);

// Whether DBUS_SESSION_BUS_ADDRESS is final, so that programs may be started.
bool poop_session_bus_is_settled(const struct poop_session_bus *bus);

// What to wait for: a descriptor or -1, its events, and a deadline.
int poop_session_bus_fd(const struct poop_session_bus *bus);
short poop_session_bus_events(const struct poop_session_bus *bus);
int64_t poop_session_bus_deadline_ms(const struct poop_session_bus *bus);
void poop_session_bus_process(struct poop_session_bus *bus);

// Hangs up, and asks our dbus-daemon to end.
void poop_session_bus_end(struct poop_session_bus *bus);
void poop_session_bus_kill(const struct poop_session_bus *bus);

// Call after SIGCHLD. Returns whether no dbus-daemon of ours is left.
bool poop_session_bus_reap(struct poop_session_bus *bus);

#endif

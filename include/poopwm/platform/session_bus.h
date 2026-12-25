#ifndef POOPWM_PLATFORM_SESSION_BUS_H
#define POOPWM_PLATFORM_SESSION_BUS_H

#include "poopwm/core/announce.h"
#include "poopwm/core/bus_choice.h"
#include "poopwm/core/shared.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

struct poop_bus;

// How far we are with telling others about the session.
enum poop_told {
	POOP_TOLD_NOBODY,
	POOP_TOLD_ASKING, // systemd, whether another session runs
	POOP_TOLD_TELLING,
	POOP_TOLD_ALL,
	POOP_TOLD_TAKING_BACK,
	POOP_TOLD_OVER, // there is nothing left to tell
};

// The message bus of a session, for its poll() loop. If anything goes wrong, it
// prints one line, and the session goes on without a bus.
struct poop_session_bus {
	struct poop_bus *connection; // or NULL
	pid_t daemon; // the dbus-daemon that we started, or 0
	int address_fd; // where it tells its address, or -1
	int64_t deadline_ms; // for that
	char address[512];
	size_t length;
	enum poop_told told;
	bool systemd_knows; // what we announced
	bool is_shared; // with another session, which began before us
	struct poop_shared_facts facts;
	struct poop_announcement announcement;
};

// Where a session finds its bus. Writes the address of the usual one, or an
// empty text if there is no place for it.
enum poop_bus_choice poop_session_bus_choose(char *address, size_t size);

// Whether it could start one of its own.
bool poop_session_bus_can_start(void);

// Finds a bus or starts one. Sets DBUS_SESSION_BUS_ADDRESS once it is known.
void poop_session_bus_begin(struct poop_session_bus *bus);

// Whether DBUS_SESSION_BUS_ADDRESS is final, so that programs may be started.
bool poop_session_bus_is_settled(const struct poop_session_bus *bus);

// What to wait for: a descriptor or -1, its events, and a deadline.
int poop_session_bus_fd(const struct poop_session_bus *bus);
short poop_session_bus_events(const struct poop_session_bus *bus);
int64_t poop_session_bus_deadline_ms(const struct poop_session_bus *bus);
void poop_session_bus_process(struct poop_session_bus *bus);

// Once the compositor is ready: tells the bus and systemd about the session,
// unless another one uses them. Nobody else uses a bus that we have started.
// Later calls do nothing. facts need not know
// about systemd. The strings in what have to stay valid.
void poop_session_bus_announce(struct poop_session_bus *bus,
	const struct poop_shared_facts *facts,
	const struct poop_announcement *what);

// Whether nothing is left to find out or to announce, so that services may be
// started. The other one returns the connection to a systemd that starts them
// on our display, or NULL.
bool poop_session_bus_has_announced(const struct poop_session_bus *bus);
struct poop_bus *poop_session_bus_systemd(const struct poop_session_bus *bus);

// Begins to take that back. others is whether another session runs by now. Go
// on until it is over.
void poop_session_bus_take_back(struct poop_session_bus *bus, bool others);
bool poop_session_bus_is_taking_back(const struct poop_session_bus *bus);

// Hangs up, and asks our dbus-daemon to end.
void poop_session_bus_end(struct poop_session_bus *bus);
void poop_session_bus_kill(const struct poop_session_bus *bus);

// Call for every child that has ended.
void poop_session_bus_note_end(struct poop_session_bus *bus, pid_t child);

#endif

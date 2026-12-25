#ifndef POOPWM_PLATFORM_BUS_H
#define POOPWM_PLATFORM_BUS_H

#include "poopwm/core/announce.h"
#include "poopwm/core/error.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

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

// What to wait for. After a loss, or without a bus: -1, 0 and POOP_NEVER.
int poop_bus_fd(const struct poop_bus *bus);
short poop_bus_events(const struct poop_bus *bus);
int64_t poop_bus_deadline_ms(const struct poop_bus *bus);

// Sends and receives what is possible now. Returns false once the bus is lost.
bool poop_bus_process(struct poop_bus *bus);

// Whether the bus has let us in. Calls made before that are sent later.
bool poop_bus_is_ready(const struct poop_bus *bus);

// The calls below return at once. Their callback comes exactly once: from
// poop_bus_process, or from the call itself if nothing can be sent. It never
// comes after poop_bus_destroy. No answer within two seconds counts as a
// failure.

// Looks for a systemd that runs the services of this user. If there is none, or
// it doesn't answer, both are false. A graphical session that only a PoopWM
// started doesn't count: while that lives, its display answers, and if it was
// killed, its target stays active.
typedef void (*poop_bus_found_systemd)(
	void *data, bool present, bool graphical_session_active);
void poop_bus_find_systemd(
	struct poop_bus *bus, poop_bus_found_systemd found, void *data);

// problem is NULL if it worked. It is only valid during the call.
typedef void (*poop_bus_done)(void *data, const char *problem);

// Passes the variables on to programs that the bus starts, and to those of
// systemd if poop_bus_find_systemd has found it.
void poop_bus_announce(struct poop_bus *bus,
	const struct poop_announcement *what, poop_bus_done done, void *data);

// Removes what is set there again, each only if it still has that value. This
// is only for systemd: a bus has no way to do so.
void poop_bus_withdraw(struct poop_bus *bus,
	const struct poop_announcement *what, poop_bus_done done, void *data);

// Whether poop_bus_find_systemd has found one, even if it was too slow to say
// more than that.
bool poop_bus_has_systemd(const struct poop_bus *bus);

enum poop_unit_answer {
	POOP_UNIT_STARTS,
	POOP_UNIT_MISSING,
	POOP_UNIT_REFUSED,
	POOP_UNIT_NO_ANSWER, // so it may start all the same
};

// Asks systemd to start a unit. problem is NULL if it does.
typedef void (*poop_bus_unit_answered)(
	void *data, enum poop_unit_answer answer, const char *problem);
void poop_bus_start_unit(struct poop_bus *bus, const char *unit,
	poop_bus_unit_answered answered, void *data);

// Starts a unit that ends others, or stops one, and is done once that is over.
// That may take as long as they like: these two calls have no time limit. A
// unit that systemd doesn't know has stopped.
void poop_bus_run_unit(
	struct poop_bus *bus, const char *unit, poop_bus_done done, void *data);
void poop_bus_stop_unit(
	struct poop_bus *bus, const char *unit, poop_bus_done done, void *data);

struct poop_bus_app {
	const char *unit; // the name for its new unit
	const char *slice; // which holds that unit, and is made if needed
	const char *path; // to the program, from the root
	char *const *argv;
	char *const *environment; // see poop_environment_reduce_for_unit()
	const char *const *unset; // what it must not get from systemd either
	size_t unset_count;
};

// Asks systemd to run an app in a unit of its own, until its last process ends.
// Calls refused with the name of the program and the problem if it doesn't.
typedef void (*poop_bus_app_refused)(const char *program, const char *problem);
void poop_bus_start_app(struct poop_bus *bus, const struct poop_bus_app *app,
	poop_bus_app_refused refused);

typedef void (*poop_bus_found)(void *data, bool present);

// Whether systemd knows a unit called this, no matter whether it runs.
void poop_bus_find_unit(
	struct poop_bus *bus, const char *unit, poop_bus_found found, void *data);

// Whether a service has this name, or would be started for whoever calls it.
void poop_bus_find_service(
	struct poop_bus *bus, const char *name, poop_bus_found found, void *data);

// Asks logind, on the system bus, whether user has an X11 session besides the
// one called own_id, which may be NULL and has to stay valid until then. If
// nobody answers, there is none. Those that are about to end don't count.
void poop_bus_find_x11_session(struct poop_bus *system, uid_t user,
	const char *own_id, poop_bus_found found, void *data);

// Asks rtkit, on the system bus, for a higher priority for the main thread of
// the process pid. It must belong to our user.
void poop_bus_request_priority(
	struct poop_bus *system, pid_t pid, poop_bus_done done, void *data);

#endif

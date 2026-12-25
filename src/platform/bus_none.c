// Stands in for bus_sd.c in builds without D-Bus.
#include "poopwm/core/announce.h"
#include "poopwm/core/error.h"
#include "poopwm/platform/bus.h"
#include "poopwm/platform/clock.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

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

void poop_bus_find_systemd(
	struct poop_bus *bus, poop_bus_found_systemd found, void *data) {
	(void)bus;
	found(data, false, false);
}

void poop_bus_announce(struct poop_bus *bus,
	const struct poop_announcement *what, poop_bus_done done, void *data) {
	(void)bus;
	(void)what;
	done(data, poop_error_string(POOP_ERR_NO_DBUS));
}

void poop_bus_withdraw(struct poop_bus *bus,
	const struct poop_announcement *what, poop_bus_done done, void *data) {
	(void)bus;
	(void)what;
	done(data, poop_error_string(POOP_ERR_NO_DBUS));
}

bool poop_bus_has_systemd(const struct poop_bus *bus) {
	(void)bus;
	return false;
}

void poop_bus_start_unit(struct poop_bus *bus, const char *unit,
	poop_bus_unit_answered answered, void *data) {
	(void)bus;
	(void)unit;
	answered(data, POOP_UNIT_REFUSED, poop_error_string(POOP_ERR_NO_DBUS));
}

void poop_bus_run_unit(
	struct poop_bus *bus, const char *unit, poop_bus_done done, void *data) {
	(void)bus;
	(void)unit;
	done(data, poop_error_string(POOP_ERR_NO_DBUS));
}

void poop_bus_stop_unit(
	struct poop_bus *bus, const char *unit, poop_bus_done done, void *data) {
	poop_bus_run_unit(bus, unit, done, data);
}

void poop_bus_start_app(struct poop_bus *bus, const struct poop_bus_app *app,
	poop_bus_app_refused refused) {
	(void)bus;
	refused(app->argv[0], poop_error_string(POOP_ERR_NO_DBUS));
}

void poop_bus_request_priority(
	struct poop_bus *system, pid_t pid, poop_bus_done done, void *data) {
	(void)system;
	(void)pid;
	done(data, poop_error_string(POOP_ERR_NO_DBUS));
}

void poop_bus_find_x11_session(struct poop_bus *system, uid_t user,
	const char *own_id, poop_bus_found found, void *data) {
	(void)system;
	(void)user;
	(void)own_id;
	found(data, false);
}

void poop_bus_find_unit(
	struct poop_bus *bus, const char *unit, poop_bus_found found, void *data) {
	(void)bus;
	(void)unit;
	found(data, false);
}

void poop_bus_find_service(
	struct poop_bus *bus, const char *name, poop_bus_found found, void *data) {
	poop_bus_find_unit(bus, name, found, data);
}

#include "poopwm/platform/session_bus.h"

#include "poopwm/core/announce.h"
#include "poopwm/core/bus_choice.h"
#include "poopwm/core/error.h"
#include "poopwm/core/shared.h"
#include "poopwm/platform/bus.h"
#include "poopwm/platform/clock.h"
#include "poopwm/platform/probe.h"
#include "poopwm/platform/program_path.h"
#include "poopwm/platform/spawn.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/un.h>
#include <unistd.h>

enum { ANSWER_TIMEOUT_MS = 2000 };

#define VARIABLE "DBUS_SESSION_BUS_ADDRESS"
#define DAEMON "dbus-daemon"

enum { PATH_SIZE = 4096 };

static void go_on_without(const char *reason) {
	(void)fprintf(stderr, "poopwm-session: %s; going on without it\n", reason);
}

static void connect_to_address(struct poop_session_bus *bus) {
	enum poop_error error =
		poop_bus_connect(POOP_BUS_SESSION, &bus->connection);
	if (error != POOP_OK)
		go_on_without(poop_error_string(error));
}

static void use_address(struct poop_session_bus *bus, const char *address) {
	if (setenv(VARIABLE, address, 1) != 0)
		go_on_without(poop_error_string(POOP_ERR_MEMORY));
	else
		connect_to_address(bus);
}

static int start_daemon(struct poop_session_bus *bus, const char *address) {
	int ends[2];
	if (pipe(ends) != 0)
		return errno;
	int error = 0;
	if (fcntl(ends[0], F_SETFD, FD_CLOEXEC) != 0 ||
		fcntl(ends[1], F_SETFD, FD_CLOEXEC) != 0 ||
		fcntl(ends[0], F_SETFL, O_NONBLOCK) != 0)
		error = errno;
	char listen[640];
	char print[32];
	(void)snprintf(listen, sizeof(listen), "--address=%s", address);
	(void)snprintf(print, sizeof(print), "--print-address=%d", ends[1]);
	char *argv[] = {(char *)DAEMON, (char *)"--session", (char *)"--nofork",
		(char *)"--nopidfile", (char *)"--nosyslog", print, listen, NULL};
	if (error == 0)
		error = poop_spawn_program(DAEMON, argv, &ends[1], 1, -1, &bus->daemon);
	close(ends[1]);
	if (error != 0) {
		close(ends[0]);
		return error;
	}
	bus->address_fd = ends[0];
	bus->deadline_ms = poop_now_ms() + ANSWER_TIMEOUT_MS;
	return 0;
}

enum poop_bus_choice poop_session_bus_choose(char *address, size_t size) {
	struct sockaddr_un usual;
	const char *folder = getenv("XDG_RUNTIME_DIR");
	int length = snprintf(usual.sun_path, sizeof(usual.sun_path), "%s/bus",
		folder != NULL ? folder : "");
	bool fits = length > 0 && (size_t)length < sizeof(usual.sun_path);
	if (!fits || !poop_bus_format_address(usual.sun_path, address, size))
		address[0] = '\0';
	return poop_bus_choose(
		getenv(VARIABLE), fits && poop_socket_answers(usual.sun_path));
}

bool poop_session_bus_can_start(void) {
	char path[PATH_SIZE];
	return poop_program_find(DAEMON, path, sizeof(path));
}

void poop_session_bus_begin(struct poop_session_bus *bus) {
	*bus = (struct poop_session_bus){.address_fd = -1};
	bus->deadline_ms = POOP_NEVER;
	char address[sizeof(bus->address)];
	enum poop_bus_choice choice =
		poop_session_bus_choose(address, sizeof(address));
	if (choice == POOP_BUS_USE_ADDRESS) {
		connect_to_address(bus);
		return;
	}
	if (address[0] == '\0') {
		go_on_without("there is no place for a message bus");
		return;
	}
	if (choice == POOP_BUS_USE_SOCKET) {
		use_address(bus, address);
		return;
	}
	int error = start_daemon(bus, address);
	if (error != 0) {
		char reason[128];
		(void)snprintf(reason, sizeof(reason), DAEMON ": %s", strerror(error));
		go_on_without(reason);
	}
}

bool poop_session_bus_is_settled(const struct poop_session_bus *bus) {
	return bus->address_fd < 0;
}

int poop_session_bus_fd(const struct poop_session_bus *bus) {
	if (bus->address_fd >= 0)
		return bus->address_fd;
	return bus->connection != NULL ? poop_bus_fd(bus->connection) : -1;
}

short poop_session_bus_events(const struct poop_session_bus *bus) {
	if (bus->address_fd >= 0)
		return POLLIN;
	if (bus->connection == NULL)
		return 0;
	return poop_bus_events(bus->connection);
}

int64_t poop_session_bus_deadline_ms(const struct poop_session_bus *bus) {
	if (bus->address_fd >= 0)
		return bus->deadline_ms;
	if (bus->connection == NULL)
		return POOP_NEVER;
	return poop_bus_deadline_ms(bus->connection);
}

static void stop_waiting_for_address(struct poop_session_bus *bus) {
	close(bus->address_fd);
	bus->address_fd = -1;
}

// The daemon writes one line once it listens.
static void read_address(struct poop_session_bus *bus) {
	size_t left = sizeof(bus->address) - 1 - bus->length;
	ssize_t length = read(bus->address_fd, bus->address + bus->length, left);
	if (length > 0) {
		bus->length += (size_t)length;
		bus->address[bus->length] = '\0';
		char *end = strchr(bus->address, '\n');
		if (end != NULL) {
			*end = '\0';
			stop_waiting_for_address(bus);
			use_address(bus, bus->address);
			return;
		}
	}
	bool is_waiting = length > 0 || (length < 0 && errno == EAGAIN) ||
		(length < 0 && errno == EINTR);
	if (is_waiting && poop_now_ms() < bus->deadline_ms)
		return;
	stop_waiting_for_address(bus);
	go_on_without(
		is_waiting ? DAEMON " did not answer" : DAEMON " did not start");
	poop_session_bus_kill(bus);
}

void poop_session_bus_process(struct poop_session_bus *bus) {
	if (bus->address_fd >= 0)
		read_address(bus);
	if (bus->connection == NULL || poop_bus_process(bus->connection))
		return;
	go_on_without("lost the message bus");
	poop_bus_destroy(bus->connection);
	bus->connection = NULL;
}

static void note_announced(void *data, const char *problem) {
	struct poop_session_bus *bus = data;
	if (bus->told == POOP_TOLD_TELLING)
		bus->told = POOP_TOLD_ALL;
	bus->systemd_knows =
		problem == NULL && poop_bus_has_systemd(bus->connection);
	if (problem != NULL)
		(void)fprintf(stderr,
			"poopwm-session: could not announce the session: %s\n", problem);
}

static void tell_all(struct poop_session_bus *bus) {
	bus->told = POOP_TOLD_TELLING;
	poop_bus_announce(bus->connection, &bus->announcement, note_announced, bus);
}

static void announce_if_alone(struct poop_session_bus *bus) {
	if (poop_shared_is_ours(&bus->facts)) {
		tell_all(bus);
		return;
	}
	bus->told = POOP_TOLD_OVER;
	bus->is_shared = true;
	(void)fputs(
		"poopwm-session: you have another session, so programs that "
		"D-Bus or systemd start will open there\n",
		stderr);
}

static void note_systemd(
	void *data, bool present, bool graphical_session_active) {
	(void)present;
	struct poop_session_bus *bus = data;
	// It may be too late: the user logs out, or the bus is gone.
	if (bus->told != POOP_TOLD_ASKING || poop_bus_fd(bus->connection) < 0)
		return;
	bus->facts.graphical_session_active = graphical_session_active;
	announce_if_alone(bus);
}

void poop_session_bus_announce(struct poop_session_bus *bus,
	const struct poop_shared_facts *facts,
	const struct poop_announcement *what) {
	if (bus->connection == NULL || bus->told != POOP_TOLD_NOBODY)
		return;
	bus->facts = *facts;
	bus->announcement = *what;
	if (bus->daemon != 0) {
		tell_all(bus);
		return;
	}
	if (!poop_shared_is_ours(facts)) {
		announce_if_alone(bus);
		return;
	}
	bus->told = POOP_TOLD_ASKING;
	poop_bus_find_systemd(bus->connection, note_systemd, bus);
}

bool poop_session_bus_has_announced(const struct poop_session_bus *bus) {
	return bus->connection == NULL ||
		(bus->told != POOP_TOLD_ASKING && bus->told != POOP_TOLD_TELLING);
}

struct poop_bus *poop_session_bus_systemd(const struct poop_session_bus *bus) {
	return bus->systemd_knows ? bus->connection : NULL;
}

static void note_taken_back(void *data, const char *problem) {
	struct poop_session_bus *bus = data;
	bus->told = POOP_TOLD_OVER;
	if (problem != NULL)
		(void)fprintf(stderr,
			"poopwm-session: could not take back what systemd knows about the "
			"session: %s\n",
			problem);
}

void poop_session_bus_take_back(struct poop_session_bus *bus, bool others) {
	bool was_told =
		bus->told == POOP_TOLD_TELLING || bus->told == POOP_TOLD_ALL;
	if (!was_told || bus->connection == NULL) {
		bus->told = POOP_TOLD_OVER;
		return;
	}
	bus->told = POOP_TOLD_TAKING_BACK;
	bus->announcement = poop_announce_take_back(&bus->announcement, others);
	poop_bus_withdraw(
		bus->connection, &bus->announcement, note_taken_back, bus);
}

bool poop_session_bus_is_taking_back(const struct poop_session_bus *bus) {
	return bus->told == POOP_TOLD_TAKING_BACK;
}

void poop_session_bus_end(struct poop_session_bus *bus) {
	if (bus->address_fd >= 0)
		stop_waiting_for_address(bus);
	poop_bus_destroy(bus->connection);
	bus->connection = NULL;
	if (bus->daemon != 0)
		(void)kill(bus->daemon, SIGTERM);
}

void poop_session_bus_kill(const struct poop_session_bus *bus) {
	if (bus->daemon != 0)
		(void)kill(bus->daemon, SIGKILL);
}

void poop_session_bus_note_end(struct poop_session_bus *bus, pid_t child) {
	if (bus->daemon == child)
		bus->daemon = 0;
}

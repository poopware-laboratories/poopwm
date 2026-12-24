#include "poopwm/platform/session_bus.h"

#include "poopwm/core/bus_choice.h"
#include "poopwm/core/error.h"
#include "poopwm/platform/bus.h"
#include "poopwm/platform/clock.h"
#include "poopwm/platform/probe.h"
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
#include <sys/wait.h>
#include <unistd.h>

enum { ANSWER_TIMEOUT_MS = 2000 };

#define VARIABLE "DBUS_SESSION_BUS_ADDRESS"
#define DAEMON "dbus-daemon"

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
		error = poop_spawn_program(DAEMON, argv, &ends[1], 1, &bus->daemon);
	close(ends[1]);
	if (error != 0) {
		close(ends[0]);
		return error;
	}
	bus->address_fd = ends[0];
	bus->deadline_ms = poop_now_ms() + ANSWER_TIMEOUT_MS;
	return 0;
}

void poop_session_bus_begin(struct poop_session_bus *bus) {
	*bus = (struct poop_session_bus){.address_fd = -1};
	bus->deadline_ms = POOP_NEVER;
	struct sockaddr_un usual;
	const char *folder = getenv("XDG_RUNTIME_DIR");
	int length = snprintf(usual.sun_path, sizeof(usual.sun_path), "%s/bus",
		folder != NULL ? folder : "");
	bool fits = length > 0 && (size_t)length < sizeof(usual.sun_path);
	enum poop_bus_choice choice = poop_bus_choose(
		getenv(VARIABLE), fits && poop_socket_answers(usual.sun_path));
	if (choice == POOP_BUS_USE_ADDRESS) {
		connect_to_address(bus);
		return;
	}
	char address[sizeof(bus->address)];
	if (!fits ||
		!poop_bus_format_address(usual.sun_path, address, sizeof(address))) {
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

bool poop_session_bus_reap(struct poop_session_bus *bus) {
	if (bus->daemon != 0 && waitpid(bus->daemon, NULL, WNOHANG) == bus->daemon)
		bus->daemon = 0;
	return bus->daemon == 0;
}

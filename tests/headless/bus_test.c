#include "poopwm/platform/bus.h"

#include "bus.h"
#include "poop_test.h"
#include "process.h"
#include "services.h"

#include "poopwm/core/error.h"
#include "poopwm/platform/clock.h"

#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

// One pass of a loop, at most 100 ms long. Returns false once the bus is lost.
static bool step(struct poop_bus *bus) {
	int64_t left = poop_bus_deadline_ms(bus) - poop_now_ms();
	int timeout = left < 0 ? 0 : 100;
	if (left < timeout)
		timeout = (int)left;
	struct pollfd source = {
		.fd = poop_bus_fd(bus), .events = poop_bus_events(bus)};
	(void)poll(&source, 1, timeout < 0 ? 0 : timeout);
	return poop_bus_process(bus);
}

static struct poop_bus *connect_to(const char *address) {
	setenv("DBUS_SESSION_BUS_ADDRESS", address, 1);
	struct poop_bus *bus = NULL;
	assert_int_equal(poop_bus_connect(POOP_BUS_SESSION, &bus), POOP_OK);
	assert_non_null(bus);
	return bus;
}

static void wait_until_ready(struct poop_bus *bus) {
	int64_t start = poop_now_ms();
	while (!poop_bus_is_ready(bus)) {
		assert_true(step(bus));
		assert_true(poop_now_ms() - start < POOP_TIMEOUT_MS);
	}
}

POOP_TEST(bus_connection, normal, is_let_in) {
	struct poop_test_bus daemon = poop_test_bus_start("bus");
	struct poop_bus *bus = connect_to(daemon.address);
	assert_false(poop_bus_is_ready(bus)); // it does not wait
	wait_until_ready(bus);
	assert_true(poop_bus_fd(bus) >= 0);
	assert_int_equal(poop_bus_events(bus), POLLIN);
	poop_bus_destroy(bus);
	poop_test_bus_stop(&daemon);
}

POOP_TEST(bus_connection, normal, reaches_the_system_bus) {
	struct poop_test_bus daemon = poop_test_bus_start("system");
	const char *nowhere = poop_require_env("DBUS_SYSTEM_BUS_ADDRESS");
	char before[128];
	(void)snprintf(before, sizeof(before), "%s", nowhere);
	setenv("DBUS_SYSTEM_BUS_ADDRESS", daemon.address, 1);
	struct poop_bus *bus = NULL;
	enum poop_error error = poop_bus_connect(POOP_BUS_SYSTEM, &bus);
	setenv("DBUS_SYSTEM_BUS_ADDRESS", before, 1);
	assert_int_equal(error, POOP_OK);
	wait_until_ready(bus);
	poop_bus_destroy(bus);
	poop_test_bus_stop(&daemon);
}

// Someone accepts the connection and then hangs.
POOP_TEST(bus_connection, edge, silence_counts_as_a_loss) {
	struct sockaddr_un address = poop_socket_address("silent");
	int listener = socket(AF_UNIX, SOCK_STREAM, 0);
	if (listener < 0)
		fail_msg("no socket");
	assert_int_equal(
		bind(listener, (struct sockaddr *)&address, sizeof(address)), 0);
	assert_int_equal(listen(listener, 1), 0);
	char text[sizeof(address.sun_path) + 16];
	(void)snprintf(text, sizeof(text), "unix:path=%s", address.sun_path);

	int64_t start = poop_now_ms();
	struct poop_bus *bus = connect_to(text);
	assert_true(poop_now_ms() - start < 500);
	while (step(bus))
		assert_true(poop_now_ms() - start < POOP_TIMEOUT_MS);
	int64_t elapsed = poop_now_ms() - start;
	assert_true(elapsed >= 1900 && elapsed < 4000);
	assert_int_equal(poop_bus_fd(bus), -1);
	poop_bus_destroy(bus);
	close(listener);
	(void)unlink(address.sun_path);
}

POOP_TEST(bus_connection, failure, nobody_listens) {
	struct poop_test_bus daemon = poop_test_bus_start("bus");
	poop_bus_destroy(connect_to(daemon.address));
	poop_test_bus_stop(&daemon);

	struct poop_bus *bus = NULL;
	assert_int_equal(poop_bus_connect(POOP_BUS_SESSION, &bus), POOP_ERR_BUS);
	assert_null(bus);
	poop_bus_destroy(bus); // like free()
}

POOP_TEST(bus_connection, failure, the_bus_dies) {
	struct poop_test_bus daemon = poop_test_bus_start("bus");
	struct poop_bus *bus = connect_to(daemon.address);
	wait_until_ready(bus);
	assert_int_equal(kill(daemon.process.pid, SIGKILL), 0);
	assert_int_equal(poop_process_finish(&daemon.process), -1);
	int64_t start = poop_now_ms();
	while (step(bus))
		assert_true(poop_now_ms() - start < 1000);
	// A loop can go on without looking at it again.
	assert_int_equal(poop_bus_fd(bus), -1);
	assert_int_equal(poop_bus_events(bus), 0);
	assert_true(poop_bus_deadline_ms(bus) == POOP_NEVER);
	assert_false(poop_bus_is_ready(bus));
	assert_false(poop_bus_process(bus));
	poop_bus_destroy(bus);
}

struct answer {
	int count;
	bool present;
	bool active;
};

static void note_systemd(void *data, bool present, bool active) {
	struct answer *answer = data;
	*answer = (struct answer){answer->count + 1, present, active};
}

static struct answer ask_for_systemd(struct poop_bus *bus) {
	struct answer answer = {0};
	poop_bus_find_systemd(bus, note_systemd, &answer);
	assert_int_equal(answer.count, 0); // it does not wait
	int64_t start = poop_now_ms();
	while (answer.count == 0 && step(bus))
		assert_true(poop_now_ms() - start < POOP_TIMEOUT_MS);
	assert_int_equal(answer.count, 1);
	return answer;
}

POOP_TEST(bus_calls, normal, find_systemd) {
	struct poop_test_bus daemon = poop_test_bus_start("bus");
	struct poop_bus *bus = connect_to(daemon.address);
	setenv("SERVICES_TARGET", "active", 1);
	struct poop_process systemd = poop_services_start(POOP_SYSTEMD);
	unsetenv("SERVICES_TARGET");
	struct answer answer = ask_for_systemd(bus);
	assert_true(answer.present);
	assert_true(answer.active);
	poop_services_stop(&systemd);

	answer = ask_for_systemd(bus);
	assert_false(answer.present);
	assert_false(answer.active);
	poop_bus_destroy(bus);
	poop_test_bus_stop(&daemon);
}

POOP_TEST(bus_calls, edge, nothing_comes_after_destroy) {
	struct poop_test_bus daemon = poop_test_bus_start("bus");
	struct poop_bus *bus = connect_to(daemon.address);
	setenv("SERVICES_SILENT", "all", 1);
	struct poop_process systemd = poop_services_start(POOP_SYSTEMD);
	unsetenv("SERVICES_SILENT");
	struct answer answer = {0};
	poop_bus_find_systemd(bus, note_systemd, &answer);
	wait_until_ready(bus);
	poop_bus_destroy(bus);
	assert_int_equal(answer.count, 0);
	poop_services_stop(&systemd);
	poop_test_bus_stop(&daemon);
}

POOP_TEST(bus_calls, failure, a_loss_ends_open_ones) {
	struct poop_test_bus daemon = poop_test_bus_start("bus");
	struct poop_bus *bus = connect_to(daemon.address);
	setenv("SERVICES_SILENT", "all", 1);
	struct poop_process systemd = poop_services_start(POOP_SYSTEMD);
	unsetenv("SERVICES_SILENT");
	struct answer answers[2] = {{0}, {0}};
	poop_bus_find_systemd(bus, note_systemd, &answers[0]);
	poop_bus_find_systemd(bus, note_systemd, &answers[1]);
	assert_int_equal(answers[0].count + answers[1].count, 0);
	int64_t start = poop_now_ms();
	while (poop_services_count("ListUnitsByNames") < 2) {
		assert_true(step(bus));
		assert_true(poop_now_ms() - start < 1500);
	}

	start = poop_now_ms();
	poop_test_bus_stop(&daemon);
	while (step(bus))
		assert_true(poop_now_ms() - start < 1000);
	for (int i = 0; i < 2; i++) {
		assert_int_equal(answers[i].count, 1);
		assert_false(answers[i].present);
	}
	// From now on there is an answer at once.
	poop_bus_find_systemd(bus, note_systemd, &answers[0]);
	assert_int_equal(answers[0].count, 2);
	poop_bus_destroy(bus);
	assert_int_equal(answers[1].count, 1);
	(void)poop_process_finish(&systemd);
}

int main(void) {
	char runtime_dir[128];
	if (!poop_enter_own_runtime_dir(runtime_dir, sizeof(runtime_dir))) {
		(void)fprintf(stderr, "run the tests with tools/dev test\n");
		return EXIT_FAILURE;
	}
	const struct CMUnitTest cases[] = {
		POOP_CASE(bus_connection, normal, is_let_in),
		POOP_CASE(bus_connection, normal, reaches_the_system_bus),
		POOP_CASE(bus_connection, edge, silence_counts_as_a_loss),
		POOP_CASE(bus_connection, failure, nobody_listens),
		POOP_CASE(bus_connection, failure, the_bus_dies),
		POOP_CASE(bus_calls, normal, find_systemd),
		POOP_CASE(bus_calls, edge, nothing_comes_after_destroy),
		POOP_CASE(bus_calls, failure, a_loss_ends_open_ones),
	};
	int failed = POOP_RUN(cases);
	poop_process_stop_all();
	return failed;
}

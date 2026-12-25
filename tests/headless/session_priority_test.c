// How poopwm-session gets a higher priority for poopwm from rtkit.
#include "bus.h"
#include "poop_test.h"
#include "process.h"
#include "services.h"
#include "session.h"

#include <poll.h>
#include <signal.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#define RAISED "MakeThreadHighPriorityWithPID "

static const char *const without[] = {"WAYLAND_DISPLAY", "DISPLAY", NULL};

static char nowhere[128]; // an address where nobody listens

// A system bus. Services started now appear there, not on the session bus.
static struct poop_test_bus start_system_bus(void) {
	poop_process_stop_all(); // what a failed test left
	struct poop_test_bus bus = poop_test_bus_start("system");
	setenv("DBUS_SYSTEM_BUS_ADDRESS", bus.address, 1);
	return bus;
}

static struct poop_process start_rtkit(const struct poop_test_bus *bus) {
	setenv("DBUS_SESSION_BUS_ADDRESS", bus->address, 1);
	struct poop_process rtkit = poop_services_start(POOP_RTKIT);
	setenv("DBUS_SESSION_BUS_ADDRESS", nowhere, 1);
	return rtkit;
}

static void stop_system_bus(const struct poop_test_bus *bus) {
	setenv("DBUS_SYSTEM_BUS_ADDRESS", nowhere, 1);
	poop_test_bus_stop(bus);
}

static struct poop_process start_with(const char *action) {
	poop_prepare_fake(action);
	return poop_start_session(poop_require_env("FAKE_COMPOSITOR"), without);
}

static void log_out(const struct poop_process *session, const char *text) {
	assert_int_equal(kill(session->pid, SIGTERM), 0);
	poop_expect_end(session, 0, text);
}

// Expects exactly one call, for the compositor that runs now.
static void expect_raised(void) {
	assert_true(poop_services_wait_for(RAISED, 1));
	char ready[64];
	poop_services_read("ready ", ready, sizeof(ready));
	long pid = strtol(ready + 6, NULL, 10);
	assert_true(pid > 1);
	char expected[128];
	(void)snprintf(
		expected, sizeof(expected), RAISED "%ld %ld -10\n", pid, pid);
	assert_int_equal(poop_services_count(expected), 1);
	assert_int_equal(poop_services_count(RAISED), 1);
}

POOP_TEST(priority, normal, is_raised_if_poopwm_asks) {
	struct poop_test_bus bus = start_system_bus();
	struct poop_process rtkit = start_rtkit(&bus);
	struct poop_process session = start_with("ask for priority");
	expect_raised();
	log_out(&session, "");
	poop_services_stop(&rtkit);

	// Another one, which doesn't ask.
	rtkit = start_rtkit(&bus);
	session = start_with("run");
	assert_true(poop_services_wait_for("ready ", 1));
	poll(NULL, 0, 200);
	log_out(&session, "");
	assert_int_equal(poop_services_count(RAISED), 0);
	poop_services_stop(&rtkit);
	stop_system_bus(&bus);
}

// Usually it only runs when somebody needs it.
POOP_TEST(priority, edge, starts_rtkit) {
	struct sockaddr_un folder = poop_socket_address("system.d");
	struct sockaddr_un service = poop_socket_address("system.d/rtkit.service");
	struct sockaddr_un log = poop_socket_address("services.log");
	assert_int_equal(mkdir(folder.sun_path, 0700), 0);
	FILE *file = fopen(service.sun_path, "w");
	assert_non_null(file);
	(void)fprintf(file, "[D-BUS Service]\nName=" POOP_RTKIT "\nExec=%s %s\n",
		poop_require_env("FAKE_SERVICES"), POOP_RTKIT);
	assert_int_equal(fclose(file), 0);
	(void)unlink(log.sun_path);
	setenv("SERVICES_LOG", log.sun_path, 1);

	struct poop_test_bus bus = start_system_bus();
	struct poop_process session = start_with("ask for priority");
	bool raised = poop_services_wait_for(RAISED, 1);
	log_out(&session, "");
	(void)unlink(service.sun_path);
	(void)rmdir(folder.sun_path);
	assert_true(raised);
	expect_raised();
	(void)unlink(log.sun_path);
	unsetenv("SERVICES_LOG");
	stop_system_bus(&bus);
}

POOP_TEST(priority, failure, a_refusal_does_not_end_the_session) {
	struct poop_test_bus bus = start_system_bus();
	setenv("SERVICES_REFUSE", "MakeThreadHighPriorityWithPID", 1);
	struct poop_process rtkit = start_rtkit(&bus);
	unsetenv("SERVICES_REFUSE");
	struct poop_process session = start_with("ask for priority");
	assert_true(poop_services_wait_for(RAISED, 1));
	poll(NULL, 0, 200);
	log_out(&session, "no higher priority for poopwm: refused by the test");
	assert_int_equal(poop_read_starts().all, 1);
	poop_services_stop(&rtkit);
	stop_system_bus(&bus);
}

POOP_TEST(priority, failure, goes_on_without_a_system_bus) {
	poop_process_stop_all();
	struct poop_process session = start_with("ask for priority");
	poop_wait_for_starts(&session, 1);
	poll(NULL, 0, 200);
	log_out(&session, "no higher priority for poopwm: ");
	assert_int_equal(poop_read_starts().all, 1);
}

int main(void) {
	if (!poop_session_tests_begin())
		return EXIT_FAILURE;
	(void)snprintf(nowhere, sizeof(nowhere), "%s",
		poop_require_env("DBUS_SYSTEM_BUS_ADDRESS"));
	const struct CMUnitTest cases[] = {
		POOP_CASE(priority, normal, is_raised_if_poopwm_asks),
		POOP_CASE(priority, edge, starts_rtkit),
		POOP_CASE(priority, failure, a_refusal_does_not_end_the_session),
		POOP_CASE(priority, failure, goes_on_without_a_system_bus),
	};
	int failed = POOP_RUN(cases);
	poop_session_tests_end();
	return failed;
}

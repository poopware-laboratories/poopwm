// What poopwm-session tells the message bus and systemd about the session.
#include "bus.h"
#include "poop_test.h"
#include "process.h"
#include "services.h"
#include "session.h"

#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#define ASKED "ListUnitsByNames graphical-session.target"
#define ANNOUNCED "UnsetAndSetEnvironment "
#define TAKEN_BACK "UnsetEnvironment "
#define OUR_VALUES \
	"WAYLAND_DISPLAY=wayland-0 XDG_CURRENT_DESKTOP=poopwm:wlroots " \
	"XDG_SESSION_DESKTOP=poopwm"

// A bus with systemd on it.
struct desktop {
	struct poop_test_bus bus;
	struct poop_process systemd;
};

static struct desktop start_desktop(void) {
	// To the next test, what a failed one left would be another session.
	poop_process_stop_all();
	struct desktop desktop = {.bus = poop_test_bus_start("bus")};
	setenv("DBUS_SESSION_BUS_ADDRESS", desktop.bus.address, 1);
	desktop.systemd = poop_services_start(POOP_SYSTEMD);
	return desktop;
}

static void stop_desktop(const struct desktop *desktop) {
	poop_services_stop(&desktop->systemd);
	poop_test_bus_stop(&desktop->bus);
}

// Starts a session that doesn't run inside another one.
static struct poop_process start_alone(const char *action) {
	static const char *const without[] = {"WAYLAND_DISPLAY", "DISPLAY",
		"XDG_CURRENT_DESKTOP", "XDG_SESSION_DESKTOP", "XDG_SESSION_TYPE", NULL};
	poop_prepare_fake(action);
	return poop_start_session(poop_require_env("FAKE_COMPOSITOR"), without);
}

static void log_out(const struct poop_process *session, const char *text) {
	assert_int_equal(kill(session->pid, SIGTERM), 0);
	poop_expect_end(session, 0, text);
}

// Waits until the session has printed this.
static void expect_message(
	const struct poop_process *session, const char *expected) {
	char text[1024] = "";
	size_t length = 0;
	struct pollfd source = {.fd = session->err, .events = POLLIN};
	while (strstr(text, expected) == NULL && length < sizeof(text) - 1 &&
		poll(&source, 1, 4000) == 1 &&
		read(session->err, text + length, 1) == 1)
		text[++length] = '\0';
	if (strstr(text, expected) == NULL)
		fail_msg("\"%s\" is missing in: %s", expected, text);
}

POOP_TEST(announcing, normal, tells_systemd_and_takes_it_back) {
	struct desktop desktop = start_desktop();
	struct poop_process session = start_alone("run");
	assert_true(poop_services_wait_for(
		ANNOUNCED "DISPLAY " OUR_VALUES " XDG_SESSION_TYPE=wayland\n", 1));
	assert_int_equal(poop_services_count(TAKEN_BACK), 0);
	log_out(&session, "");
	assert_int_equal(poop_services_count(TAKEN_BACK), 1);
	stop_desktop(&desktop);
}

// A compositor that runs next to the session. Close the result to end it.
static int start_neighbor(const struct sockaddr_un *address) {
	int listener = socket(AF_UNIX, SOCK_STREAM, 0);
	if (listener < 0)
		fail_msg("no socket");
	assert_int_equal(
		bind(listener, (const struct sockaddr *)address, sizeof(*address)), 0);
	assert_int_equal(listen(listener, 1), 0);
	return listener;
}

// systemd removes a name with a value only if it still has that value. By now
// it may have the one of another session.
POOP_TEST(announcing, normal, takes_back_only_its_own_values) {
	struct desktop desktop = start_desktop();
	struct poop_process session = start_alone("run");
	assert_true(poop_services_wait_for(ANNOUNCED, 1));
	log_out(&session, "");
	const char *all = TAKEN_BACK OUR_VALUES " XDG_SESSION_TYPE=wayland\n";
	assert_int_equal(poop_services_count(all), 1);
	stop_desktop(&desktop);
}

POOP_TEST(announcing, edge, leaves_a_later_neighbor_what_it_needs) {
	struct desktop desktop = start_desktop();
	struct poop_process session = start_alone("run");
	assert_true(poop_services_wait_for(ANNOUNCED, 1));
	struct sockaddr_un neighbor = poop_socket_address("wayland-7");
	int listener = start_neighbor(&neighbor);
	log_out(&session, "");
	close(listener);
	(void)unlink(neighbor.sun_path);
	assert_int_equal(poop_services_count(TAKEN_BACK OUR_VALUES "\n"), 1);
	stop_desktop(&desktop);
}

// Services can only find the display once the compositor is there.
POOP_TEST(announcing, edge, waits_for_the_compositor) {
	struct desktop desktop = start_desktop();
	struct poop_process session = start_alone("slow");
	poop_wait_for_starts(&session, 1);
	while (poop_services_count("ready") == 0) {
		assert_int_equal(poop_services_count(ANNOUNCED), 0);
		poll(NULL, 0, 5);
	}
	assert_true(poop_services_wait_for(ANNOUNCED, 1));
	log_out(&session, "");
	stop_desktop(&desktop);
}

// It notes the environment in which the bus starts it. Then it fails, because
// otherwise the bus waits for its name to appear.
static void write_probe(const char *service, const char *script) {
	FILE *file = fopen(script, "w");
	assert_non_null(file);
	(void)fputs(
		"env > \"$0.part\" && mv \"$0.part\" \"$0.env\"\nexit 1\n", file);
	assert_int_equal(fclose(file), 0);
	file = fopen(service, "w");
	assert_non_null(file);
	(void)fprintf(file,
		"[D-BUS Service]\nName=org.poopware.Probe\nExec=/bin/sh %s\n", script);
	assert_int_equal(fclose(file), 0);
}

static bool probe_sees(const char *noted, const char *expected) {
	const char *const arguments[] = {"--activate", "org.poopware.Probe", NULL};
	const char *const none[] = {NULL};
	struct poop_process activation =
		poop_process_start("FAKE_SERVICES", arguments, none);
	assert_int_equal(poop_process_finish(&activation), 0);
	FILE *file = fopen(noted, "r");
	assert_non_null(file);
	char line[4096];
	bool found = false;
	while (!found && fgets(line, sizeof(line), file) != NULL)
		found = strcmp(line, expected) == 0;
	(void)fclose(file);
	return found;
}

POOP_TEST(announcing, edge, tells_the_bus_without_systemd) {
	struct sockaddr_un folder = poop_socket_address("bus.d");
	struct sockaddr_un service = poop_socket_address("bus.d/probe.service");
	struct sockaddr_un script = poop_socket_address("bus.d/probe");
	struct sockaddr_un noted = poop_socket_address("bus.d/probe.env");
	assert_int_equal(mkdir(folder.sun_path, 0700), 0);
	write_probe(service.sun_path, script.sun_path);
	struct poop_test_bus bus = poop_test_bus_start("bus");
	setenv("DBUS_SESSION_BUS_ADDRESS", bus.address, 1);

	const char *expected = "WAYLAND_DISPLAY=wayland-0\n";
	struct poop_process session = start_alone("run");
	bool seen = false;
	for (int64_t start = poop_test_now_ms();
		!seen && poop_test_now_ms() - start < 4000;)
		seen = probe_sees(noted.sun_path, expected);
	log_out(&session, "");
	(void)unlink(noted.sun_path);
	(void)unlink(script.sun_path);
	(void)unlink(service.sun_path);
	(void)rmdir(folder.sun_path);
	assert_true(seen);
	poop_test_bus_stop(&bus);
}

#define NOT_ALONE "another session"

static void expect_nothing_announced(const struct poop_process *session) {
	expect_message(session, NOT_ALONE);
	log_out(session, "");
	assert_int_equal(poop_services_count(ANNOUNCED), 0);
	assert_int_equal(poop_services_count(TAKEN_BACK), 0);
}

POOP_TEST(announcing, edge, leaves_the_outer_session_alone) {
	struct desktop desktop = start_desktop();
	static const char *const without[] = {"DISPLAY", NULL};
	setenv("WAYLAND_DISPLAY", "outer", 1);
	poop_prepare_fake("run");
	struct poop_process session =
		poop_start_session(poop_require_env("FAKE_COMPOSITOR"), without);
	expect_nothing_announced(&session);
	stop_desktop(&desktop);
}

POOP_TEST(announcing, edge, leaves_a_neighbor_alone) {
	struct desktop desktop = start_desktop();
	struct sockaddr_un neighbor = poop_socket_address("wayland-7");
	int listener = start_neighbor(&neighbor);
	struct poop_process session = start_alone("run");
	expect_nothing_announced(&session);

	// Now it is gone, but its file is still there.
	close(listener);
	struct poop_process next = start_alone("run");
	assert_true(poop_services_wait_for(ANNOUNCED, 1));
	log_out(&next, "");
	(void)unlink(neighbor.sun_path);
	stop_desktop(&desktop);
}

POOP_TEST(announcing, edge, leaves_an_active_desktop_alone) {
	setenv("SERVICES_TARGET", "active", 1);
	struct desktop desktop = start_desktop();
	unsetenv("SERVICES_TARGET");
	struct poop_process session = start_alone("run");
	expect_nothing_announced(&session);
	stop_desktop(&desktop);
}

POOP_TEST(announcing, failure, does_not_wait_for_a_silent_systemd) {
	setenv("SERVICES_SILENT", "all", 1);
	struct desktop desktop = start_desktop();
	unsetenv("SERVICES_SILENT");
	int64_t start = poop_test_now_ms();
	struct poop_process session = start_alone("late crash");
	poop_wait_for_starts(&session, 2);
	assert_true(poop_test_now_ms() - start < 1500);
	assert_int_equal(poop_services_count(ASKED), 1);
	log_out(&session, "");
	assert_true(poop_test_now_ms() - start < 1900);
	stop_desktop(&desktop);
}

// After a cold start it may need longer than we wait. It is there all the same.
POOP_TEST(announcing, failure, tells_a_slow_systemd_too) {
	setenv("SERVICES_SILENT", "ListUnitsByNames", 1);
	struct desktop desktop = start_desktop();
	unsetenv("SERVICES_SILENT");
	struct poop_process session = start_alone("run");
	assert_true(poop_services_wait_for(ANNOUNCED, 1));
	log_out(&session, "");
	assert_int_equal(poop_services_count(TAKEN_BACK), 1);
	stop_desktop(&desktop);
}

POOP_TEST(announcing, failure, a_refusal_does_not_end_the_session) {
	setenv("SERVICES_REFUSE", "UnsetAndSetEnvironment", 1);
	struct desktop desktop = start_desktop();
	unsetenv("SERVICES_REFUSE");
	struct poop_process session = start_alone("run");
	expect_message(&session, "refused by the test");
	log_out(&session, "");
	stop_desktop(&desktop);
}

POOP_TEST(announcing, failure, logout_does_not_wait_forever) {
	setenv("SERVICES_SILENT", "UnsetEnvironment", 1);
	struct desktop desktop = start_desktop();
	unsetenv("SERVICES_SILENT");
	struct poop_process session = start_alone("run");
	assert_true(poop_services_wait_for(ANNOUNCED, 1));
	int64_t start = poop_test_now_ms();
	log_out(&session, "could not take back");
	int64_t elapsed = poop_test_now_ms() - start;
	assert_true(elapsed >= 1900 && elapsed < 4000);
	stop_desktop(&desktop);
}

int main(void) {
	if (!poop_session_tests_begin())
		return EXIT_FAILURE;
	const struct CMUnitTest cases[] = {
		POOP_CASE(announcing, normal, tells_systemd_and_takes_it_back),
		POOP_CASE(announcing, normal, takes_back_only_its_own_values),
		POOP_CASE(announcing, edge, leaves_a_later_neighbor_what_it_needs),
		POOP_CASE(announcing, edge, waits_for_the_compositor),
		POOP_CASE(announcing, edge, tells_the_bus_without_systemd),
		POOP_CASE(announcing, edge, leaves_the_outer_session_alone),
		POOP_CASE(announcing, edge, leaves_a_neighbor_alone),
		POOP_CASE(announcing, edge, leaves_an_active_desktop_alone),
		POOP_CASE(announcing, failure, does_not_wait_for_a_silent_systemd),
		POOP_CASE(announcing, failure, tells_a_slow_systemd_too),
		POOP_CASE(announcing, failure, a_refusal_does_not_end_the_session),
		POOP_CASE(announcing, failure, logout_does_not_wait_forever),
	};
	int failed = POOP_RUN(cases);
	poop_session_tests_end();
	return failed;
}

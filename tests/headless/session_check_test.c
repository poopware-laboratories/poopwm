// What poopwm-session check says about a system.
#include "bus.h"
#include "desktop.h"
#include "poop_test.h"
#include "process.h"
#include "services.h"
#include "session.h"
#include "x11_home.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

static char nowhere[128]; // an address where nobody listens
static char programs[4096]; // PATH

// A desktop with rtkit and poopterm, where everything works.
struct computer {
	struct poop_desktop desktop;
	struct poop_test_bus system;
	struct poop_process rtkit;
	struct sockaddr_un folder; // the only one in PATH
	struct sockaddr_un terminal;
};

// variable is set for its systemd, see fake_services.c, unless it is NULL.
static struct computer start_computer(const char *variable, const char *value) {
	struct computer computer = {.folder = poop_socket_address("bin"),
		.terminal = poop_socket_address("bin/poopterm")};
	// What a failed test left.
	(void)unlink(computer.terminal.sun_path);
	(void)rmdir(computer.folder.sun_path);
	setenv("PATH", programs, 1);
	poop_prepare_fake("run");
	if (variable != NULL)
		setenv(variable, value, 1);
	computer.desktop = poop_desktop_start();
	computer.system = poop_test_bus_start("system");
	setenv("DBUS_SESSION_BUS_ADDRESS", computer.system.address, 1);
	computer.rtkit = poop_services_start(POOP_RTKIT);
	if (variable != NULL)
		unsetenv(variable);
	setenv("DBUS_SESSION_BUS_ADDRESS", computer.desktop.bus.address, 1);
	setenv("DBUS_SYSTEM_BUS_ADDRESS", computer.system.address, 1);
	setenv("WLR_BACKENDS", "headless", 1);
	assert_int_equal(mkdir(computer.folder.sun_path, 0700), 0);
	assert_int_equal(symlink("/bin/sh", computer.terminal.sun_path), 0);
	setenv("PATH", computer.folder.sun_path, 1);
	return computer;
}

static void stop_computer(const struct computer *computer) {
	setenv("PATH", programs, 1);
	setenv("DBUS_SYSTEM_BUS_ADDRESS", nowhere, 1);
	(void)unlink(computer->terminal.sun_path);
	(void)rmdir(computer->folder.sun_path);
	poop_services_stop(&computer->rtkit);
	poop_test_bus_stop(&computer->system);
	poop_desktop_stop(&computer->desktop);
}

// Runs the check, as after a login, and returns what it prints.
static const char *check_without(int status, const char *const *without) {
	static char text[4096];
	const char *const arguments[] = {
		"check", "--compositor", poop_require_env("FAKE_COMPOSITOR"), NULL};
	struct poop_process session =
		poop_process_start("POOPWM_SESSION_BINARY", arguments, without);
	poop_read_text(session.out, text, sizeof(text), false);
	assert_int_equal(poop_process_finish(&session), status);
	return text;
}

static const char *const inherited[] = {"DBUS_SESSION_BUS_ADDRESS",
	"WAYLAND_DISPLAY", "WAYLAND_SOCKET", "DISPLAY", NULL};

static const char *check(int status) {
	return check_without(status, inherited + 1);
}

// Expects a line that starts with level and is about subject.
static void expect(const char *text, const char *level, const char *subject) {
	const char *found = strstr(text, subject);
	if (found == NULL)
		fail_msg("\"%s\" is missing in: %s", subject, text);
	const char *line = found;
	while (line != NULL && line > text && line[-1] != '\n')
		line--;
	if (line == NULL || strncmp(line, level, strlen(level)) != 0)
		fail_msg("\"%s\" is not \"%s\" in: %s", subject, level, text);
}

POOP_TEST(check_command, normal, everything_is_found) {
	struct computer computer = start_computer(NULL, NULL);
	const char *text = check(0);
	expect(text, "ok", "Runtime directory");
	expect(text, "ok", "Compositor");
	expect(text, "ok", "Screen");
	expect(text, "ok", "Other sessions");
	expect(text, "ok", "Message bus");
	expect(text, "ok", "Autostart");
	expect(text, "ok", "Priority");
	expect(text, "ok", "Terminal");
	expect(text, "A session can start", "A session can start");
	stop_computer(&computer);
}

// It must be safe to run at any time, also inside of a running session.
POOP_TEST(check_command, edge, changes_nothing) {
	struct computer computer = start_computer(NULL, NULL);
	(void)check(0);
	assert_int_equal(poop_services_count("GetUnitFileState "), 1);
	assert_int_equal(poop_services_count("StartUnit "), 0);
	assert_int_equal(poop_services_count("StopUnit "), 0);
	assert_int_equal(poop_services_count("UnsetAndSetEnvironment "), 0);
	assert_int_equal(poop_services_count("MakeThreadHighPriorityWithPID "), 0);
	assert_int_equal(poop_read_starts().all, 0);
	struct sockaddr_un display = poop_socket_address("wayland-0");
	assert_int_equal(access(display.sun_path, F_OK), -1);
	stop_computer(&computer);
}

POOP_TEST(check_command, edge, gaps_do_not_prevent_a_session) {
	struct computer computer = start_computer("SERVICES_NO_UNIT", "1");
	(void)unlink(computer.terminal.sun_path);
	struct sockaddr_un neighbor = poop_socket_address(POOP_NEIGHBOR);
	const char *text = check(0);
	expect(text, "note", "Autostart");
	expect(text, "note", "Terminal");
	expect(text, "ok", "Other sessions");
	int listener = poop_neighbor_start(&neighbor);
	text = check(0);
	expect(text, "note", "Other sessions");
	close(listener);
	(void)unlink(neighbor.sun_path);
	stop_computer(&computer);
}

// Then the session starts a bus, if it can.
POOP_TEST(check_command, edge, works_without_a_bus) {
	struct computer computer = start_computer(NULL, NULL);
	struct sockaddr_un daemon = poop_socket_address("bin/dbus-daemon");
	// So that it doesn't find the one in our runtime directory.
	struct sockaddr_un usual = poop_socket_address("bus");
	assert_int_equal(unlink(usual.sun_path), 0);
	expect(check_without(0, inherited), "note", "Message bus");
	assert_int_equal(symlink("/bin/sh", daemon.sun_path), 0);
	const char *text = check_without(0, inherited);
	(void)unlink(daemon.sun_path);
	expect(text, "ok", "Message bus");
	expect(text, "ok", "Autostart");
	stop_computer(&computer);
}

POOP_TEST(check_command, failure, says_why_no_session_can_start) {
	struct computer computer = start_computer(NULL, NULL);
	unsetenv("WLR_BACKENDS");
	setenv("XDG_SESSION_ID", "7", 1);
	setenv("XDG_SEAT", "", 1);
	const char *text = check(1);
	unsetenv("XDG_SEAT");
	unsetenv("XDG_SESSION_ID");
	setenv("WLR_BACKENDS", "headless", 1);
	expect(text, "error", "Screen");
	expect(text, "No session can start", "No session can start");
	expect(text, "ok", "Compositor");
	stop_computer(&computer);
}

POOP_TEST(check_command, failure, silent_services_do_not_stop_it) {
	struct computer computer = start_computer("SERVICES_SILENT", "all");
	int64_t start = poop_test_now_ms();
	const char *text = check(0);
	assert_true(poop_test_now_ms() - start < 5000);
	expect(text, "note", "Autostart");
	expect(text, "ok", "Message bus");
	expect(text, "ok", "Terminal");
	setenv("DBUS_SESSION_BUS_ADDRESS", nowhere, 1);
	text = check(0);
	expect(text, "note", "Message bus");
	expect(text, "ok", "Autostart");
	stop_computer(&computer);
}

// What it says when compositor is the one to start.
static void expect_x11(
	const char *compositor, const char *level, const char *part) {
	char fake[256];
	(void)snprintf(
		fake, sizeof(fake), "%s", poop_require_env("FAKE_COMPOSITOR"));
	setenv("FAKE_COMPOSITOR", compositor, 1);
	const char *text = check_without(0, inherited);
	setenv("FAKE_COMPOSITOR", fake, 1);
	expect(text, level, "X11 apps");
	expect(text, level, part);
}

POOP_TEST(x11_check_command, normal, finds_both_programs) {
	struct poop_x11_home home;
	poop_x11_home_create(&home, poop_require_env("FAKE_COMPOSITOR"));
	expect_x11(home.compositor, "ok", "Xwayland starts when");
	poop_x11_home_destroy(&home);
}

// One from another version could be somewhere else in PATH.
POOP_TEST(x11_check_command, edge, only_the_helper_next_to_poopwm_counts) {
	struct poop_x11_home home;
	poop_x11_home_create(&home, poop_require_env("FAKE_COMPOSITOR"));
	expect_x11(
		poop_require_env("FAKE_COMPOSITOR"), "note", "poopwm-x11 is missing");
	poop_x11_home_destroy(&home);
}

POOP_TEST(x11_check_command, failure, names_xwayland) {
	struct poop_x11_home home;
	poop_x11_home_create(&home, poop_require_env("FAKE_COMPOSITOR"));
	poop_x11_home_forget(&home, "Xwayland");
	expect_x11(home.compositor, "note", "Xwayland is not installed");
	poop_x11_home_destroy(&home);
}

int main(void) {
	(void)snprintf(
		nowhere, sizeof(nowhere), "%s", getenv("DBUS_SYSTEM_BUS_ADDRESS"));
	(void)snprintf(programs, sizeof(programs), "%s", getenv("PATH"));
	if (!poop_session_tests_begin())
		return EXIT_FAILURE;
	const struct CMUnitTest cases[] = {
		POOP_CASE(check_command, normal, everything_is_found),
		POOP_CASE(check_command, edge, changes_nothing),
		POOP_CASE(check_command, edge, gaps_do_not_prevent_a_session),
		POOP_CASE(check_command, edge, works_without_a_bus),
		POOP_CASE(check_command, failure, says_why_no_session_can_start),
		POOP_CASE(check_command, failure, silent_services_do_not_stop_it),
		POOP_CASE(x11_check_command, normal, finds_both_programs),
		POOP_CASE(
			x11_check_command, edge, only_the_helper_next_to_poopwm_counts),
		POOP_CASE(x11_check_command, failure, names_xwayland),
	};
	int failed = POOP_RUN(cases);
	poop_session_tests_end();
	return failed;
}

// What poopwm-session tells the message bus and systemd about the session.
#include "bus.h"
#include "desktop.h"
#include "poop_test.h"
#include "process.h"
#include "services.h"
#include "session.h"
#include "x11_home.h"

#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/un.h>
#include <unistd.h>

#define ASKED "ListUnitsByNames graphical-session.target"
#define ANNOUNCED "UnsetAndSetEnvironment "
#define TAKEN_BACK "UnsetEnvironment "
#define OUR_VALUES \
	"WAYLAND_DISPLAY=wayland-0 XDG_CURRENT_DESKTOP=poopwm:wlroots " \
	"XDG_SESSION_DESKTOP=poopwm"

POOP_TEST(announcing, normal, tells_systemd_and_takes_it_back) {
	struct poop_desktop desktop = poop_desktop_start();
	struct poop_process session = poop_start_alone("run");
	assert_true(poop_services_wait_for(
		ANNOUNCED "DISPLAY " OUR_VALUES " XDG_SESSION_TYPE=wayland\n", 1));
	assert_int_equal(poop_services_count(TAKEN_BACK), 0);
	poop_log_out(&session, "");
	assert_int_equal(poop_services_count(TAKEN_BACK), 1);
	poop_desktop_stop(&desktop);
}

// systemd removes a name with a value only if it still has that value. By now
// it may have the one of another session.
POOP_TEST(announcing, normal, takes_back_only_its_own_values) {
	struct poop_desktop desktop = poop_desktop_start();
	struct poop_process session = poop_start_alone("run");
	assert_true(poop_services_wait_for(ANNOUNCED, 1));
	poop_log_out(&session, "");
	const char *all = TAKEN_BACK OUR_VALUES " XDG_SESSION_TYPE=wayland\n";
	assert_int_equal(poop_services_count(all), 1);
	poop_desktop_stop(&desktop);
}

POOP_TEST(announcing, edge, leaves_a_later_neighbor_what_it_needs) {
	struct poop_desktop desktop = poop_desktop_start();
	struct poop_process session = poop_start_alone("run");
	assert_true(poop_services_wait_for(ANNOUNCED, 1));
	struct sockaddr_un neighbor = poop_socket_address(POOP_NEIGHBOR);
	int listener = poop_neighbor_start(&neighbor);
	poop_log_out(&session, "");
	close(listener);
	(void)unlink(neighbor.sun_path);
	assert_int_equal(poop_services_count(TAKEN_BACK OUR_VALUES "\n"), 1);
	poop_desktop_stop(&desktop);
}

// Services can only find the display once the compositor is there.
POOP_TEST(announcing, edge, waits_for_the_compositor) {
	struct poop_desktop desktop = poop_desktop_start();
	struct poop_process session = poop_start_alone("slow");
	poop_wait_for_starts(&session, 1);
	while (poop_services_count("ready") == 0) {
		assert_int_equal(poop_services_count(ANNOUNCED), 0);
		poll(NULL, 0, 5);
	}
	assert_true(poop_services_wait_for(ANNOUNCED, 1));
	poop_log_out(&session, "");
	poop_desktop_stop(&desktop);
}

// A service that notes the environment in which the bus starts it.
struct probe {
	struct sockaddr_un service;
	struct sockaddr_un script;
	struct sockaddr_un noted;
};

static struct sockaddr_un path_in(const char *folder, const char *name) {
	char path[64];
	(void)snprintf(path, sizeof(path), "%s/%s", folder, name);
	return poop_socket_address(path);
}

// It fails when it is done, because otherwise the bus waits for its name.
static struct probe add_probe(const char *folder) {
	const struct probe probe = {
		.service = path_in(folder, "org.poopware.Probe.service"),
		.script = path_in(folder, "probe"),
		.noted = path_in(folder, "probe.env"),
	};
	FILE *file = fopen(probe.script.sun_path, "w");
	assert_non_null(file);
	(void)fputs(
		"env > \"$0.part\" && mv \"$0.part\" \"$0.env\"\nexit 1\n", file);
	assert_int_equal(fclose(file), 0);
	file = fopen(probe.service.sun_path, "w");
	assert_non_null(file);
	(void)fprintf(file,
		"[D-BUS Service]\nName=org.poopware.Probe\nExec=/bin/sh %s\n",
		probe.script.sun_path);
	assert_int_equal(fclose(file), 0);
	return probe;
}

static void remove_probe(const struct probe *probe) {
	(void)unlink(probe->noted.sun_path);
	(void)unlink(probe->script.sun_path);
	(void)unlink(probe->service.sun_path);
}

static bool probe_sees(const char *noted, const char *expected) {
	const char *const arguments[] = {"--activate", "org.poopware.Probe", NULL};
	const char *const none[] = {NULL};
	struct poop_process activation =
		poop_process_start("FAKE_SERVICES", arguments, none);
	assert_int_equal(poop_process_finish(&activation), 0);
	FILE *file = fopen(noted, "r");
	if (file == NULL)
		return false;
	char line[4096];
	bool found = false;
	while (!found && fgets(line, sizeof(line), file) != NULL)
		found = strcmp(line, expected) == 0;
	(void)fclose(file);
	return found;
}

// The session tells the bus some time after its start. The pause keeps what the
// daemon prints about each attempt from filling the pipe that nobody reads yet.
static bool probe_sees_in_time(const struct probe *probe) {
	const char *expected = "WAYLAND_DISPLAY=wayland-0\n";
	for (int attempt = 0; attempt < 40; attempt++) {
		if (probe_sees(probe->noted.sun_path, expected))
			return true;
		poll(NULL, 0, 50);
	}
	return false;
}

POOP_TEST(announcing, edge, tells_the_bus_without_systemd) {
	struct sockaddr_un folder = poop_socket_address("bus.d");
	assert_int_equal(mkdir(folder.sun_path, 0700), 0);
	const struct probe probe = add_probe("bus.d");
	struct poop_test_bus bus = poop_test_bus_start("bus");
	setenv("DBUS_SESSION_BUS_ADDRESS", bus.address, 1);

	struct poop_process session = poop_start_alone("run");
	bool seen = probe_sees_in_time(&probe);
	poop_log_out(&session, "");
	remove_probe(&probe);
	(void)rmdir(folder.sun_path);
	assert_true(seen);
	poop_test_bus_stop(&bus);
}

// Nobody else knows the bus that the session has started for itself.
POOP_TEST(announcing, edge, tells_its_own_bus_despite_a_neighbor) {
	poop_process_stop_all();
	struct sockaddr_un outer = poop_socket_address("dbus-1");
	struct sockaddr_un folder = poop_socket_address("dbus-1/services");
	assert_int_equal(mkdir(outer.sun_path, 0700), 0);
	assert_int_equal(mkdir(folder.sun_path, 0700), 0);
	const struct probe probe = add_probe("dbus-1/services");
	struct sockaddr_un neighbor = poop_socket_address(POOP_NEIGHBOR);
	int listener = poop_neighbor_start(&neighbor);

	struct poop_process session = poop_start_without_bus("run");
	poop_wait_for_starts(&session, 1);
	struct sockaddr_un socket = poop_socket_address("bus");
	char address[sizeof(socket.sun_path) + 16];
	(void)snprintf(address, sizeof(address), "unix:path=%s", socket.sun_path);
	setenv("DBUS_SESSION_BUS_ADDRESS", address, 1);
	bool seen = probe_sees_in_time(&probe);
	poop_log_out(&session, "");

	close(listener);
	(void)unlink(neighbor.sun_path);
	remove_probe(&probe);
	(void)rmdir(folder.sun_path);
	(void)rmdir(outer.sun_path);
	assert_true(seen);
}

#define NOT_ALONE "another session"

static void expect_nothing_announced(const struct poop_process *session) {
	poop_expect_message(session, NOT_ALONE);
	poop_log_out(session, "");
	assert_int_equal(poop_services_count(ANNOUNCED), 0);
	assert_int_equal(poop_services_count(TAKEN_BACK), 0);
}

POOP_TEST(announcing, edge, leaves_the_outer_session_alone) {
	struct poop_desktop desktop = poop_desktop_start();
	static const char *const without[] = {"DISPLAY", NULL};
	setenv("WAYLAND_DISPLAY", "outer", 1);
	poop_prepare_fake("run");
	struct poop_process session =
		poop_start_session(poop_require_env("FAKE_COMPOSITOR"), without);
	expect_nothing_announced(&session);
	poop_desktop_stop(&desktop);
}

POOP_TEST(announcing, edge, leaves_a_neighbor_alone) {
	struct poop_desktop desktop = poop_desktop_start();
	struct sockaddr_un neighbor = poop_socket_address(POOP_NEIGHBOR);
	int listener = poop_neighbor_start(&neighbor);
	struct poop_process session = poop_start_alone("run");
	expect_nothing_announced(&session);

	// Now it is gone, but its file is still there.
	close(listener);
	struct poop_process next = poop_start_alone("run");
	assert_true(poop_services_wait_for(ANNOUNCED, 1));
	poop_log_out(&next, "");
	(void)unlink(neighbor.sun_path);
	poop_desktop_stop(&desktop);
}

// Such as i3, which tells neither systemd nor Wayland that it is there.
POOP_TEST(announcing, edge, leaves_an_x11_session_alone) {
	struct poop_desktop desktop = poop_desktop_start();
	struct sockaddr_un folder = poop_socket_address("x11");
	assert_int_equal(mkdir(folder.sun_path, 0700), 0);
	struct sockaddr_un server = poop_socket_address("x11/X0");
	int listener = poop_neighbor_start(&server);
	// Without the variable, the next tests would find the real servers.
	char nowhere[128];
	(void)snprintf(
		nowhere, sizeof(nowhere), "%s", poop_require_env("POOPWM_X11_SOCKETS"));
	setenv("POOPWM_X11_SOCKETS", folder.sun_path, 1);
	struct poop_process session = poop_start_alone("run");
	setenv("POOPWM_X11_SOCKETS", nowhere, 1);
	bool is_told = poop_says(&session, NOT_ALONE);
	close(listener);
	(void)unlink(server.sun_path);
	(void)rmdir(folder.sun_path);
	assert_true(is_told);
	poop_log_out(&session, "");
	assert_int_equal(poop_services_count(ANNOUNCED), 0);
	poop_desktop_stop(&desktop);
}

static struct poop_process start_with_x11(struct poop_x11_home *home) {
	char fake[256];
	(void)snprintf(
		fake, sizeof(fake), "%s", poop_require_env("FAKE_COMPOSITOR"));
	poop_x11_home_create(home, fake);
	setenv("FAKE_COMPOSITOR", home->compositor, 1);
	struct poop_process session = poop_start_alone("run");
	setenv("FAKE_COMPOSITOR", fake, 1);
	return session;
}

// It must not take its own display for that of another session.
POOP_TEST(announcing_x11, normal, tells_systemd_about_our_display) {
	struct poop_desktop desktop = poop_desktop_start();
	struct poop_x11_home home;
	struct poop_process session = start_with_x11(&home);
	const char *all = ANNOUNCED
		"WAYLAND_DISPLAY=wayland-0 DISPLAY=:0 "
		"XDG_CURRENT_DESKTOP=poopwm:wlroots XDG_SESSION_DESKTOP=poopwm "
		"XDG_SESSION_TYPE=wayland\n";
	assert_true(poop_services_wait_for(ANNOUNCED, 1));
	assert_int_equal(poop_services_count(all), 1);
	poop_log_out(&session, "");
	const char *back = TAKEN_BACK "WAYLAND_DISPLAY=wayland-0 DISPLAY=:0 ";
	assert_int_equal(poop_services_count(back), 1);
	poop_x11_home_destroy(&home);
	poop_desktop_stop(&desktop);
}

// systemd stops the apps, but doesn't know the helper.
POOP_TEST(announcing_x11, edge, waits_for_the_helper) {
	struct poop_desktop desktop = poop_desktop_start();
	struct poop_x11_home home;
	struct poop_process session = start_with_x11(&home);
	assert_true(poop_services_wait_for("helper start ", 1));
	assert_true(poop_services_wait_for(ANNOUNCED, 1));
	poop_log_out(&session, "");
	assert_int_equal(poop_services_count("helper end\n"), 1);
	poop_x11_home_destroy(&home);
	poop_desktop_stop(&desktop);
}

POOP_TEST(announcing_x11, failure, does_not_wait_forever) {
	struct poop_desktop desktop = poop_desktop_start();
	struct poop_x11_home home;
	setenv("FAKE_HELPER", "stubborn", 1);
	struct poop_process session = start_with_x11(&home);
	unsetenv("FAKE_HELPER");
	assert_true(poop_services_wait_for("helper start ", 1));
	assert_true(poop_services_wait_for(ANNOUNCED, 1));
	pid_t helper = poop_services_read_pid("helper start ");
	poop_log_out(&session, "");
	assert_int_equal(kill(helper, 0), -1);
	poop_x11_home_destroy(&home);
	poop_desktop_stop(&desktop);
}

POOP_TEST(announcing, edge, leaves_an_active_desktop_alone) {
	setenv("SERVICES_TARGET", "active", 1);
	struct poop_desktop desktop = poop_desktop_start();
	unsetenv("SERVICES_TARGET");
	struct poop_process session = poop_start_alone("run");
	expect_nothing_announced(&session);
	poop_desktop_stop(&desktop);
}

POOP_TEST(announcing, failure, does_not_wait_for_a_silent_systemd) {
	setenv("SERVICES_SILENT", "all", 1);
	struct poop_desktop desktop = poop_desktop_start();
	unsetenv("SERVICES_SILENT");
	int64_t start = poop_test_now_ms();
	struct poop_process session = poop_start_alone("late crash");
	poop_wait_for_starts(&session, 2);
	assert_true(poop_test_now_ms() - start < 1500);
	assert_int_equal(poop_services_count(ASKED), 1);
	poop_log_out(&session, "");
	assert_true(poop_test_now_ms() - start < 1900);
	poop_desktop_stop(&desktop);
}

// After a cold start it may need longer than we wait. It is there all the same.
POOP_TEST(announcing, failure, tells_a_slow_systemd_too) {
	setenv("SERVICES_SILENT", "ListUnitsByNames", 1);
	struct poop_desktop desktop = poop_desktop_start();
	unsetenv("SERVICES_SILENT");
	struct poop_process session = poop_start_alone("run");
	assert_true(poop_services_wait_for(ANNOUNCED, 1));
	poop_log_out(&session, "");
	assert_int_equal(poop_services_count(TAKEN_BACK), 1);
	poop_desktop_stop(&desktop);
}

POOP_TEST(announcing, failure, a_refusal_does_not_end_the_session) {
	setenv("SERVICES_REFUSE", "UnsetAndSetEnvironment", 1);
	struct poop_desktop desktop = poop_desktop_start();
	unsetenv("SERVICES_REFUSE");
	struct poop_process session = poop_start_alone("run");
	poop_expect_message(&session, "refused by the test");
	poop_log_out(&session, "");
	poop_desktop_stop(&desktop);
}

POOP_TEST(announcing, failure, logout_does_not_wait_forever) {
	setenv("SERVICES_SILENT", "UnsetEnvironment", 1);
	struct poop_desktop desktop = poop_desktop_start();
	unsetenv("SERVICES_SILENT");
	struct poop_process session = poop_start_alone("run");
	assert_true(poop_services_wait_for(ANNOUNCED, 1));
	int64_t start = poop_test_now_ms();
	poop_log_out(&session, "could not take back");
	int64_t elapsed = poop_test_now_ms() - start;
	assert_true(elapsed >= 1900 && elapsed < 4000);
	poop_desktop_stop(&desktop);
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
		POOP_CASE(announcing, edge, tells_its_own_bus_despite_a_neighbor),
		POOP_CASE(announcing, edge, leaves_the_outer_session_alone),
		POOP_CASE(announcing, edge, leaves_a_neighbor_alone),
		POOP_CASE(announcing, edge, leaves_an_x11_session_alone),
		POOP_CASE(announcing, edge, leaves_an_active_desktop_alone),
		POOP_CASE(announcing_x11, normal, tells_systemd_about_our_display),
		POOP_CASE(announcing_x11, edge, waits_for_the_helper),
		POOP_CASE(announcing_x11, failure, does_not_wait_forever),
		POOP_CASE(announcing, failure, does_not_wait_for_a_silent_systemd),
		POOP_CASE(announcing, failure, tells_a_slow_systemd_too),
		POOP_CASE(announcing, failure, a_refusal_does_not_end_the_session),
		POOP_CASE(announcing, failure, logout_does_not_wait_forever),
	};
	int failed = POOP_RUN(cases);
	poop_session_tests_end();
	return failed;
}

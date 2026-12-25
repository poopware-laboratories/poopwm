// Whether poopwm-session asks logind for an X11 session next to it. Some login
// managers run its X server as root, and then the server doesn't tell whose
// session it is.
#include "bus.h"
#include "desktop.h"
#include "poop_test.h"
#include "process.h"
#include "services.h"
#include "session.h"

#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/types.h>

#define ANNOUNCED "UnsetAndSetEnvironment "
#define ASKED "ListSessions"
#define STARTED "StartUnit poopwm-session.target "
#define ONLY_OURS_STOPPED "StopUnit poopwm-session.target "
#define ALL_STOPPED "StartUnit poopwm-session-shutdown.target "
#define TAKEN_BACK "UnsetEnvironment "
#define OUR_VALUES \
	"WAYLAND_DISPLAY=wayland-0 XDG_CURRENT_DESKTOP=poopwm:wlroots " \
	"XDG_SESSION_DESKTOP=poopwm"

static char nowhere[128]; // an address where nobody listens

struct computer {
	struct poop_desktop desktop;
	struct poop_test_bus system;
	struct poop_process logind;
};

// Starts a logind that knows these sessions, see fake_services.c.
static void start_logind(struct computer *computer, const char *logins) {
	setenv("DBUS_SESSION_BUS_ADDRESS", computer->system.address, 1);
	setenv("SERVICES_LOGINS", logins, 1);
	computer->logind = poop_services_start(POOP_LOGIND);
	unsetenv("SERVICES_LOGINS");
	setenv("DBUS_SESSION_BUS_ADDRESS", computer->desktop.bus.address, 1);
}

static struct computer start_computer(const char *logins) {
	struct computer computer = {.desktop = poop_desktop_start()};
	computer.system = poop_test_bus_start("system");
	setenv("DBUS_SYSTEM_BUS_ADDRESS", computer.system.address, 1);
	start_logind(&computer, logins);
	return computer;
}

// From now on, logind knows other ones. This forgets what was noted.
static void change_logins(struct computer *computer, const char *logins) {
	poop_services_stop(&computer->logind);
	start_logind(computer, logins);
}

static void stop_computer(const struct computer *computer) {
	setenv("DBUS_SYSTEM_BUS_ADDRESS", nowhere, 1);
	poop_services_stop(&computer->logind);
	poop_test_bus_stop(&computer->system);
	poop_desktop_stop(&computer->desktop);
}

POOP_TEST(login_manager, normal, knows_an_x11_session) {
	struct computer computer =
		start_computer("1 ours wayland active,2 ours x11 online");
	struct poop_process session = poop_start_alone("run");
	poop_expect_message(&session, "you have another session");
	poop_log_out(&session, "");
	assert_int_equal(poop_services_count(ANNOUNCED), 0);
	stop_computer(&computer);
}

// One of somebody else, one that is over but has left a program behind, one on
// a TTY, and what a login manager may take our own one for.
POOP_TEST(login_manager, edge, other_sessions_do_not_count) {
	struct computer computer = start_computer(
		"1 theirs x11 active,2 ours x11 closing,3 ours tty active,"
		"4 ours x11 active");
	setenv("XDG_SESSION_ID", "4", 1);
	struct poop_process session = poop_start_alone("run");
	unsetenv("XDG_SESSION_ID");
	assert_true(poop_services_wait_for(ANNOUNCED, 1));
	assert_int_equal(poop_services_count(ASKED), 1);
	poop_log_out(&session, "");
	stop_computer(&computer);
}

// Another session may have begun since the last start of the compositor.
POOP_TEST(login_manager, edge, is_asked_again_after_a_crash) {
	struct computer computer = start_computer("1 ours tty active");
	struct poop_process session = poop_start_alone("run");
	assert_true(poop_services_wait_for(STARTED, 1));
	pid_t compositor = poop_services_read_pid("ready ");
	assert_true(compositor > 1);
	change_logins(&computer, "1 ours tty active,2 ours x11 active");
	assert_int_equal(kill(compositor, SIGKILL), 0);
	poop_expect_message(&session, "there is another session by now");
	poop_log_out(&session, "");
	assert_int_equal(poop_services_count(STARTED), 0);
	stop_computer(&computer);
}

// One that began after ours still needs what it shares with it.
static void expect_only_ours_ended(void) {
	assert_int_equal(poop_services_count(ONLY_OURS_STOPPED), 1);
	assert_int_equal(poop_services_count(ALL_STOPPED), 0);
	assert_int_equal(poop_services_count(TAKEN_BACK OUR_VALUES "\n"), 1);
}

POOP_TEST(login_manager_at_logout, normal, knows_a_later_x11_session) {
	struct computer computer = start_computer("1 ours tty active");
	struct poop_process session = poop_start_alone("run");
	assert_true(poop_services_wait_for(STARTED, 1));
	change_logins(&computer, "1 ours tty active,2 ours x11 active");
	poop_log_out(&session, "");
	expect_only_ours_ended();
	stop_computer(&computer);
}

POOP_TEST(login_manager_at_logout, edge, is_asked_if_the_compositor_leaves) {
	struct computer computer = start_computer("1 ours tty active");
	struct poop_process session = poop_start_alone("run");
	assert_true(poop_services_wait_for(STARTED, 1));
	pid_t compositor = poop_services_read_pid("ready ");
	assert_true(compositor > 1);
	change_logins(&computer, "2 ours x11 active");
	assert_int_equal(kill(compositor, SIGTERM), 0);
	poop_expect_end(&session, 0, "");
	expect_only_ours_ended();
	stop_computer(&computer);
}

POOP_TEST(login_manager_at_logout, failure, a_silent_one_does_not_stop_us) {
	struct computer computer = start_computer("1 ours tty active");
	struct poop_process session = poop_start_alone("run");
	assert_true(poop_services_wait_for(STARTED, 1));
	setenv("SERVICES_SILENT", ASKED, 1);
	change_logins(&computer, "2 ours x11 active");
	unsetenv("SERVICES_SILENT");
	int64_t start = poop_test_now_ms();
	poop_log_out(&session, "");
	assert_true(poop_test_now_ms() - start < 4000);
	assert_int_equal(poop_services_count(ASKED), 1);
	assert_int_equal(poop_services_count(ALL_STOPPED), 1);
	stop_computer(&computer);
}

// It may have ended since logind has listed it.
POOP_TEST(login_manager, failure, a_vanished_session_does_not_count) {
	setenv("SERVICES_REFUSE", "GetAll", 1);
	struct computer computer = start_computer("1 ours x11 active");
	unsetenv("SERVICES_REFUSE");
	struct poop_process session = poop_start_alone("run");
	assert_true(poop_services_wait_for(ANNOUNCED, 1));
	assert_int_equal(poop_services_count("GetAll "), 1);
	poop_log_out(&session, "");
	stop_computer(&computer);
}

POOP_TEST(login_manager, failure, a_silent_one_does_not_stop_us) {
	setenv("SERVICES_SILENT", ASKED, 1);
	struct computer computer = start_computer("1 ours x11 active");
	unsetenv("SERVICES_SILENT");
	int64_t start = poop_test_now_ms();
	struct poop_process session = poop_start_alone("run");
	assert_true(poop_services_wait_for(ANNOUNCED, 1));
	assert_true(poop_test_now_ms() - start < 4000);
	assert_int_equal(poop_services_count(ASKED), 1);
	poop_log_out(&session, "");
	stop_computer(&computer);
}

int main(void) {
	(void)snprintf(
		nowhere, sizeof(nowhere), "%s", getenv("DBUS_SYSTEM_BUS_ADDRESS"));
	if (!poop_session_tests_begin())
		return EXIT_FAILURE;
	const struct CMUnitTest cases[] = {
		POOP_CASE(login_manager, normal, knows_an_x11_session),
		POOP_CASE(login_manager, edge, other_sessions_do_not_count),
		POOP_CASE(login_manager, edge, is_asked_again_after_a_crash),
		POOP_CASE(login_manager, failure, a_vanished_session_does_not_count),
		POOP_CASE(login_manager, failure, a_silent_one_does_not_stop_us),
		POOP_CASE(login_manager_at_logout, normal, knows_a_later_x11_session),
		POOP_CASE(
			login_manager_at_logout, edge, is_asked_if_the_compositor_leaves),
		POOP_CASE(
			login_manager_at_logout, failure, a_silent_one_does_not_stop_us),
	};
	int failed = POOP_RUN(cases);
	poop_session_tests_end();
	return failed;
}

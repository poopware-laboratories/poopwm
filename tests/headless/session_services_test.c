// How poopwm-session starts and stops autostart apps and portals.
#include "autostart.h"
#include "bus.h"
#include "desktop.h"
#include "poop_test.h"
#include "process.h"
#include "services.h"
#include "session.h"

#include <poll.h>
#include <signal.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/un.h>
#include <unistd.h>

#define ANNOUNCED "UnsetAndSetEnvironment "
#define TAKEN_BACK "UnsetEnvironment "
#define STARTED "StartUnit poopwm-session.target replace\n"
#define STOPPED \
	"StartUnit poopwm-session-shutdown.target replace-irreversibly\n"
#define ONLY_OURS_STOPPED "StopUnit poopwm-session.target replace\n"
#define ALL_STOPPED "JobRemoved poopwm-session-shutdown.target\n"
#define APP_STARTED "StartTransientUnit "
#define NONE_START "autostart apps will not start in this session"

// Starts a stand-in for systemd with this in its environment.
static struct poop_desktop start_desktop_with(
	const char *variable, const char *value) {
	setenv(variable, value, 1);
	struct poop_desktop desktop = poop_desktop_start();
	unsetenv(variable);
	return desktop;
}

// Otherwise, they would open on another display or none.
POOP_TEST(services, normal, start_after_the_announcement) {
	struct poop_desktop desktop = poop_desktop_start();
	struct poop_process session = poop_start_alone("run");
	assert_true(poop_services_wait_for(STARTED, 1));
	assert_int_in_range(
		poop_services_line(ANNOUNCED), 1, poop_services_line(STARTED) - 1);
	assert_int_equal(poop_services_count(STOPPED), 0);
	poop_log_out(&session, "");
	assert_int_equal(poop_services_count(STARTED), 1);
	poop_desktop_stop(&desktop);
}

// So that they can save their work while they still have a display.
POOP_TEST(services, normal, stop_before_the_compositor) {
	struct poop_desktop desktop = poop_desktop_start();
	struct poop_process session = poop_start_alone("run");
	assert_true(poop_services_wait_for(STARTED, 1));
	int64_t start = poop_test_now_ms();
	poop_log_out(&session, "");
	// Not only because the time was over.
	assert_true(poop_test_now_ms() - start < 3000);
	assert_int_equal(poop_services_count(STOPPED), 1);
	int stopped = poop_services_line(ALL_STOPPED);
	int ended = poop_services_line("ended\n");
	assert_int_in_range(stopped, poop_services_line(STOPPED) + 1, ended - 1);
	assert_true(ended < poop_services_line(TAKEN_BACK));
	poop_desktop_stop(&desktop);
}

static pid_t running_compositor(void) {
	return poop_services_read_pid("ready ");
}

// They lost their display with it.
POOP_TEST(services, edge, start_again_after_a_crash) {
	struct poop_desktop desktop = poop_desktop_start();
	struct poop_process session = poop_start_alone("run");
	assert_true(poop_services_wait_for(STARTED, 1));
	assert_int_equal(kill(running_compositor(), SIGKILL), 0);
	assert_true(poop_services_wait_for(STARTED, 2));
	poop_log_out(&session, "");
	assert_int_equal(poop_services_count(STOPPED), 1);
	poop_desktop_stop(&desktop);
}

// systemd ignores a start of what still runs, and they need a moment to notice
// that their display is gone.
POOP_TEST(services, edge, have_time_to_end_after_a_crash) {
	struct poop_desktop desktop = poop_desktop_start();
	struct poop_process session = poop_start_alone("run");
	assert_true(poop_services_wait_for(STARTED, 1));
	assert_int_equal(kill(running_compositor(), SIGKILL), 0);
	assert_true(poop_services_wait_for("ready ", 2));
	int64_t ready = poop_test_now_ms();
	assert_true(poop_services_wait_for(STARTED, 2));
	assert_true(poop_test_now_ms() - ready >= 1900);
	poop_log_out(&session, "");
	poop_desktop_stop(&desktop);
}

// One of them may be what crashes the compositor.
POOP_TEST(services, edge, stay_away_from_safe_mode) {
	struct poop_desktop desktop = poop_desktop_start();
	struct poop_process session = poop_start_alone("run");
	assert_true(poop_services_wait_for(STARTED, 1));
	for (int crashes = 1; crashes <= 3; crashes++) {
		assert_int_equal(kill(running_compositor(), SIGKILL), 0);
		assert_true(poop_services_wait_for("ready ", crashes + 1));
	}
	assert_int_equal(poop_read_starts().safe, 1);
	poll(NULL, 0, 2500);
	assert_int_equal(poop_services_count(STARTED), 1);
	poop_log_out(&session, "");
	assert_int_equal(poop_services_count(STOPPED), 1);
	poop_desktop_stop(&desktop);
}

// By now, systemd starts programs on the display of the other one. And stopping
// graphical-session.target would end its services, too.
POOP_TEST(services, edge, leave_a_later_session_alone) {
	struct poop_desktop desktop = poop_desktop_start();
	struct poop_process session = poop_start_alone("run");
	assert_true(poop_services_wait_for(STARTED, 1));
	struct sockaddr_un neighbor = poop_socket_address(POOP_NEIGHBOR);
	int listener = poop_neighbor_start(&neighbor);
	assert_int_equal(kill(running_compositor(), SIGKILL), 0);
	poop_expect_message(&session, "there is another session by now");
	poop_log_out(&session, "");
	close(listener);
	(void)unlink(neighbor.sun_path);
	assert_int_equal(poop_services_count(STARTED), 1);
	assert_int_equal(poop_services_count(STOPPED), 0);
	assert_int_equal(poop_services_count(ONLY_OURS_STOPPED), 1);
	poop_desktop_stop(&desktop);
}

POOP_TEST(services, edge, stop_if_the_compositor_leaves) {
	struct poop_desktop desktop = poop_desktop_start();
	struct poop_process session = poop_start_alone("leave");
	poop_expect_end(&session, 0, "");
	assert_int_equal(poop_services_count(STARTED), 1);
	assert_int_equal(poop_services_count(ALL_STOPPED), 1);
	poop_desktop_stop(&desktop);
}

POOP_TEST(services, edge, another_session_keeps_its_own) {
	struct poop_desktop desktop =
		start_desktop_with("SERVICES_TARGET", "active");
	struct poop_process session = poop_start_alone("run");
	poop_expect_message(&session, NONE_START);
	poop_log_out(&session, "");
	assert_int_equal(poop_services_count("StartUnit "), 0);
	poop_desktop_stop(&desktop);
}

// Its target stays active, but no compositor answers any more.
POOP_TEST(services, edge, take_over_from_a_killed_session) {
	setenv("SERVICES_LEFT", "1", 1);
	struct poop_desktop desktop =
		start_desktop_with("SERVICES_TARGET", "active");
	unsetenv("SERVICES_LEFT");
	struct poop_process session = poop_start_alone("run");
	assert_true(poop_services_wait_for(STARTED, 1));
	assert_int_equal(poop_services_count(ANNOUNCED), 1);
	poop_log_out(&session, "");
	assert_int_equal(poop_services_count(STOPPED), 1);
	poop_desktop_stop(&desktop);
}

POOP_TEST(services, failure, missing_units_name_the_way_out) {
	struct poop_desktop desktop = start_desktop_with("SERVICES_NO_UNIT", "1");
	struct poop_process session = poop_start_alone("run");
	poop_expect_message(&session, "make install");
	poop_expect_message(&session, NONE_START);
	int64_t start = poop_test_now_ms();
	poop_log_out(&session, "");
	assert_true(poop_test_now_ms() - start < 1000);
	poop_desktop_stop(&desktop);
}

// It may start them all the same, so it has to stop them.
POOP_TEST(services, failure, a_silent_systemd_is_still_told_to_stop) {
	struct poop_desktop desktop =
		start_desktop_with("SERVICES_SILENT", "StartUnit");
	struct poop_process session = poop_start_alone("run");
	poop_expect_message(&session, "systemd did not start the services: ");
	int64_t start = poop_test_now_ms();
	poop_log_out(&session, "");
	assert_true(poop_test_now_ms() - start < 4000);
	assert_int_equal(poop_services_count(STOPPED), 1);
	poop_desktop_stop(&desktop);
}

// Those from the first start may still run.
POOP_TEST(services, failure, a_refused_restart_does_not_keep_them) {
	struct poop_desktop desktop = poop_desktop_start();
	struct poop_process session = poop_start_alone("run");
	assert_true(poop_services_wait_for(STARTED, 1));
	pid_t compositor = running_compositor();
	poop_services_stop(&desktop.systemd);
	setenv("SERVICES_REFUSE", "StartUnit", 1);
	desktop.systemd = poop_services_start(POOP_SYSTEMD);
	unsetenv("SERVICES_REFUSE");
	assert_int_equal(kill(compositor, SIGKILL), 0);
	poop_expect_message(&session, "refused by the test");
	poop_log_out(&session, "");
	assert_int_equal(poop_services_count(STOPPED), 1);
	poop_desktop_stop(&desktop);
}

// They still run under systemd, which we can't ask any more.
POOP_TEST(services, failure, a_lost_bus_starts_nothing_twice) {
	poop_autostart_begin();
	poop_autostart_add_service("one", "run", "");
	struct poop_desktop desktop = poop_desktop_start();
	struct poop_process session = poop_start_alone("run");
	assert_true(poop_services_wait_for(STARTED, 1));
	pid_t compositor = running_compositor();
	poop_test_bus_stop(&desktop.bus);
	assert_int_equal(kill(compositor, SIGKILL), 0);
	poop_expect_message(&session, "autostart apps will not start again");
	poop_log_out(&session, "");
	assert_int_equal(poop_services_count("one start "), 0);
	poop_autostart_end();
}

// Asks for an app as soon as the compositor is ready.
static struct poop_process start_with_request(
	const char *action, const char *request) {
	setenv("FAKE_LAUNCH", request, 1);
	struct poop_process session = poop_start_alone(action);
	unsetenv("FAKE_LAUNCH");
	return session;
}

static struct poop_process start_with_app(const char *program) {
	char request[512];
	(void)snprintf(request, sizeof(request), "%s|app|run", program);
	return start_with_request("launch", request);
}

// What systemd was asked for. This has all of the environment in it, so a test
// that fails shows only the start.
static const char *read_app(void) {
	static char line[65536];
	assert_true(poop_services_wait_for(APP_STARTED, 1));
	// It is too long for a single write, so its end can come a bit later.
	for (int waited = 0; waited < 4000; waited += 5) {
		poop_services_read(APP_STARTED, line, sizeof(line));
		if (strchr(line, '\n') != NULL)
			return line;
		poll(NULL, 0, 5);
	}
	fail_msg("the line is not complete: %.600s", line);
	return line;
}

static void expect_parts(
	const char *line, const char *const *parts, size_t count) {
	for (size_t i = 0; i < count; i++)
		if (strstr(line, parts[i]) == NULL)
			fail_msg("\"%s\" is missing in: %.600s", parts[i], line);
}

// So that each has a log, a cgroup and limits of its own.
POOP_TEST(services, normal, systemd_starts_apps_for_the_compositor) {
	struct poop_desktop desktop = poop_desktop_start();
	const char *program = poop_require_env("FAKE_SERVICE");
	struct poop_process session = start_with_app(program);
	const char *line = read_app();
	assert_true(
		poop_services_line(ANNOUNCED) < poop_services_line(APP_STARTED));
	char name[128];
	char command[512];
	(void)snprintf(name, sizeof(name),
		APP_STARTED "app-poopwm-fake\\x2dservice@%ldx1.service fail ",
		(long)session.pid);
	(void)snprintf(
		command, sizeof(command), " %s %s app run", program, program);
	const char *const parts[] = {name, command,
		" PartOf graphical-session.target", " After graphical-session.target",
		" WAYLAND_DISPLAY=wayland-0", " CollectMode inactive-or-failed"};
	expect_parts(line, parts, sizeof(parts) / sizeof(parts[0]));
	poop_log_out(&session, "");
	assert_int_equal(poop_services_count("app start "), 0);
	poop_desktop_stop(&desktop);
}

// The first process of an app may leave once others run, a "$" is just that,
// and one process without memory doesn't end the others.
POOP_TEST(services, normal, apps_run_as_they_would_without_systemd) {
	struct poop_desktop desktop = poop_desktop_start();
	struct poop_process session =
		start_with_request("launch", "/bin/sh|-c|echo $HOME ${i} $$");
	const char *const parts[] = {
		" ExecStartEx /bin/sh /bin/sh -c echo $HOME ${i} $$ no-env-expand",
		" ExitType cgroup", " OOMPolicy continue", " IgnoreSIGPIPE no"};
	expect_parts(read_app(), parts, sizeof(parts) / sizeof(parts[0]));
	poop_log_out(&session, "");
	poop_desktop_stop(&desktop);
}

// Such as PATH and EDITOR from ~/.profile.
POOP_TEST(services, normal, apps_get_the_environment_of_the_session) {
	struct poop_desktop desktop = poop_desktop_start();
	setenv("POOP_TEST_EDITOR", "vi -e", 1);
	setenv("POOP_TEST_BROKEN", "\xff", 1);
	setenv("INVOCATION_ID", "ours", 1);
	struct poop_process session = start_with_app("/bin/sh");
	unsetenv("POOP_TEST_EDITOR");
	unsetenv("POOP_TEST_BROKEN");
	unsetenv("INVOCATION_ID");
	const char *line = read_app();
	const char *const parts[] = {
		" POOP_TEST_EDITOR=vi -e", " UnsetEnvironment DISPLAY"};
	expect_parts(line, parts, sizeof(parts) / sizeof(parts[0]));
	assert_null(strstr(line, "POOP_TEST_BROKEN"));
	assert_null(strstr(line, "INVOCATION_ID"));
	poop_log_out(&session, "");
	poop_desktop_stop(&desktop);
}

// Tells us later where the app was started.
POOP_TEST(services, normal, an_app_gets_its_token) {
	struct poop_desktop desktop = poop_desktop_start();
	setenv("FAKE_TOKEN", "abc", 1);
	struct poop_process session = start_with_app("/bin/sh");
	unsetenv("FAKE_TOKEN");
	const char *const parts[] = {" XDG_ACTIVATION_TOKEN=abc"};
	expect_parts(read_app(), parts, 1);
	poop_log_out(&session, "");
	poop_desktop_stop(&desktop);
}

// systemd wants to know where it is from the root.
POOP_TEST(services, edge, a_relative_path_still_finds_the_app) {
	const char *program = poop_require_env("FAKE_SERVICE");
	char folder[256];
	assert_non_null(getcwd(folder, sizeof(folder)));
	size_t length = strlen(folder);
	assert_int_equal(strncmp(program, folder, length), 0);
	struct poop_desktop desktop = poop_desktop_start();
	const char *relative = program + length + 1;
	struct poop_process session = start_with_app(relative);
	char command[1024];
	(void)snprintf(
		command, sizeof(command), " %s %s app run", program, relative);
	const char *const parts[] = {command};
	expect_parts(read_app(), parts, 1);
	poop_log_out(&session, "");
	poop_desktop_stop(&desktop);
}

// Logs out and expects that this ends the apps while they have a display.
static void expect_apps_to_end(
	const struct poop_process *session, const char *line) {
	char slice[64];
	char stopped[128];
	char over[128];
	(void)snprintf(slice, sizeof(slice), " Slice app-poopwm-%ld.slice ",
		(long)session->pid);
	(void)snprintf(stopped, sizeof(stopped),
		"StopUnit app-poopwm-%ld.slice replace\n", (long)session->pid);
	(void)snprintf(over, sizeof(over), "JobRemoved app-poopwm-%ld.slice\n",
		(long)session->pid);
	const char *const parts[] = {slice};
	expect_parts(line, parts, 1);
	poop_log_out(session, "");
	assert_int_equal(poop_services_count(stopped), 1);
	assert_int_in_range(
		poop_services_line(over), 1, poop_services_line("ended\n") - 1);
}

// There, we start no services that we would have to stop.
POOP_TEST(services, edge, logout_ends_apps_in_safe_mode) {
	struct poop_desktop desktop = poop_desktop_start();
	struct poop_process session =
		start_with_request("launch in safe mode", "/bin/sh");
	const char *line = read_app();
	expect_apps_to_end(&session, line);
	assert_int_equal(poop_services_count(STARTED), 0);
	poop_desktop_stop(&desktop);
}

// A stop cancels a start of the same unit that is still waiting. systemd tells
// about the end of that job, too, and even before it answers.
POOP_TEST(services, edge, a_canceled_job_is_not_the_end_of_ours) {
	struct poop_desktop desktop = start_desktop_with("SERVICES_OLD_JOB", "1");
	struct poop_process session =
		start_with_request("launch in safe mode", "/bin/sh");
	const char *line = read_app();
	expect_apps_to_end(&session, line);
	poop_desktop_stop(&desktop);
}

// It keeps graphical-session.target, so that would not end them.
POOP_TEST(services, edge, logout_ends_apps_next_to_a_later_session) {
	struct poop_desktop desktop = poop_desktop_start();
	struct poop_process session = start_with_app("/bin/sh");
	const char *line = read_app();
	assert_true(poop_services_wait_for(STARTED, 1));
	struct sockaddr_un neighbor = poop_socket_address(POOP_NEIGHBOR);
	int listener = poop_neighbor_start(&neighbor);
	expect_apps_to_end(&session, line);
	assert_int_equal(poop_services_count(ONLY_OURS_STOPPED), 1);
	close(listener);
	(void)unlink(neighbor.sun_path);
	poop_desktop_stop(&desktop);
}

// systemd forgets the slice once all apps have ended.
POOP_TEST(services, failure, apps_that_are_gone_are_no_problem) {
	struct poop_desktop desktop = start_desktop_with("SERVICES_NO_UNIT", "1");
	struct poop_process session = start_with_app("/bin/sh");
	(void)read_app();
	poop_expect_message(&session, NONE_START);
	assert_int_equal(kill(session.pid, SIGTERM), 0);
	char output[1024];
	poop_read_text(session.err, output, sizeof(output), false);
	assert_int_equal(poop_process_finish(&session), 0);
	assert_null(strstr(output, "did not stop"));
	assert_int_equal(poop_services_count("StopUnit app-poopwm-"), 1);
	poop_desktop_stop(&desktop);
}

POOP_TEST(services, failure, a_silent_systemd_is_named_for_an_app) {
	struct poop_desktop desktop =
		start_desktop_with("SERVICES_SILENT", "StartTransientUnit");
	struct poop_process session = start_with_app("/bin/sh");
	poop_expect_message(
		&session, "could not start /bin/sh: systemd did not answer");
	poop_log_out(&session, "");
	poop_desktop_stop(&desktop);
}

POOP_TEST(services, edge, a_lost_bus_still_starts_apps) {
	struct poop_desktop desktop = poop_desktop_start();
	struct poop_process session =
		start_with_app(poop_require_env("FAKE_SERVICE"));
	assert_true(poop_services_wait_for(APP_STARTED, 1));
	pid_t compositor = running_compositor();
	poop_test_bus_stop(&desktop.bus);
	poop_expect_message(&session, "lost the message bus");
	assert_int_equal(kill(compositor, SIGKILL), 0);
	assert_true(poop_services_wait_for("app start ", 1));
	poop_log_out(&session, "");
	assert_int_equal(poop_services_count("app end\n"), 1);
}

POOP_TEST(services, failure, a_refused_app_is_named) {
	struct poop_desktop desktop =
		start_desktop_with("SERVICES_REFUSE", "StartTransientUnit");
	struct poop_process session = start_with_app("/bin/sh");
	poop_expect_message(
		&session, "could not start /bin/sh: refused by the test");
	poop_log_out(&session, "");
	poop_desktop_stop(&desktop);
}

// systemd would only say so in its log.
POOP_TEST(services, failure, a_missing_app_is_named) {
	struct poop_desktop desktop = poop_desktop_start();
	struct poop_process session = start_with_app("no-such-program");
	poop_expect_message(&session, "could not start no-such-program: ");
	poop_log_out(&session, "");
	assert_int_equal(poop_services_count(APP_STARTED), 0);
	poop_desktop_stop(&desktop);
}

POOP_TEST(services, failure, logout_does_not_wait_forever) {
	struct poop_desktop desktop =
		start_desktop_with("SERVICES_SILENT", "JobRemoved");
	struct poop_process session = poop_start_alone("run");
	assert_true(poop_services_wait_for(STARTED, 1));
	int64_t start = poop_test_now_ms();
	poop_log_out(&session, "the services did not stop in time");
	int64_t elapsed = poop_test_now_ms() - start;
	assert_true(elapsed >= 4900 && elapsed < 7000);
	assert_int_equal(poop_services_count("ended\n"), 1);
	poop_desktop_stop(&desktop);
}

int main(void) {
	if (!poop_session_tests_begin())
		return EXIT_FAILURE;
	const struct CMUnitTest cases[] = {
		POOP_CASE(services, normal, start_after_the_announcement),
		POOP_CASE(services, normal, stop_before_the_compositor),
		POOP_CASE(services, edge, start_again_after_a_crash),
		POOP_CASE(services, edge, have_time_to_end_after_a_crash),
		POOP_CASE(services, edge, stay_away_from_safe_mode),
		POOP_CASE(services, edge, leave_a_later_session_alone),
		POOP_CASE(services, edge, stop_if_the_compositor_leaves),
		POOP_CASE(services, edge, another_session_keeps_its_own),
		POOP_CASE(services, edge, take_over_from_a_killed_session),
		POOP_CASE(services, failure, missing_units_name_the_way_out),
		POOP_CASE(services, failure, a_silent_systemd_is_still_told_to_stop),
		POOP_CASE(services, failure, a_refused_restart_does_not_keep_them),
		POOP_CASE(services, failure, a_lost_bus_starts_nothing_twice),
		POOP_CASE(services, normal, systemd_starts_apps_for_the_compositor),
		POOP_CASE(services, normal, apps_run_as_they_would_without_systemd),
		POOP_CASE(services, normal, apps_get_the_environment_of_the_session),
		POOP_CASE(services, normal, an_app_gets_its_token),
		POOP_CASE(services, edge, a_relative_path_still_finds_the_app),
		POOP_CASE(services, edge, logout_ends_apps_in_safe_mode),
		POOP_CASE(services, edge, a_canceled_job_is_not_the_end_of_ours),
		POOP_CASE(services, edge, logout_ends_apps_next_to_a_later_session),
		POOP_CASE(services, failure, apps_that_are_gone_are_no_problem),
		POOP_CASE(services, failure, a_silent_systemd_is_named_for_an_app),
		POOP_CASE(services, edge, a_lost_bus_still_starts_apps),
		POOP_CASE(services, failure, a_refused_app_is_named),
		POOP_CASE(services, failure, a_missing_app_is_named),
		POOP_CASE(services, failure, logout_does_not_wait_forever),
	};
	int failed = POOP_RUN(cases);
	poop_session_tests_end();
	return failed;
}

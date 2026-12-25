// How poopwm-session starts, watches and stops programs without systemd.
#include "autostart.h"
#include "poop_test.h"
#include "process.h"
#include "services.h"
#include "session.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <unistd.h>

// The process that wrote the last line which starts with this.
static pid_t read_pid(const char *start) {
	char line[512];
	poop_services_read_last(start, line, sizeof(line));
	long pid = strtol(line + strlen(start), NULL, 10);
	assert_true(pid > 1);
	return (pid_t)pid;
}

static void expect_gone(pid_t pid) {
	assert_int_equal(kill(pid, 0), -1);
	assert_int_equal(errno, ESRCH);
}

POOP_TEST(supervisor, normal, starts_programs_as_after_a_login) {
	poop_autostart_begin();
	poop_autostart_add_service("one", "run", "Path=/");
	int leak = open("/dev/null", O_RDONLY); // as from a careless login manager
	assert_true(leak > STDERR_FILENO);
	struct poop_process session = poop_start_alone("slow");
	close(leak);
	assert_true(poop_services_wait_for("one start ", 1));
	assert_true(
		poop_services_line("ready ") < poop_services_line("one start "));
	char line[512];
	char expected[512];
	poop_services_read("one start ", line, sizeof(line));
	(void)snprintf(expected, sizeof(expected),
		"one start %ld display=wayland-0 x11=(unset) files=3 signals=normal "
		"input=empty in=/\n",
		(long)read_pid("one start "));
	assert_string_equal(line, expected);
	poop_log_out(&session, "");
	assert_int_in_range(
		poop_services_line("one end\n"), 1, poop_services_line("ended\n") - 1);
	poop_autostart_end();
}

POOP_TEST(supervisor, normal, starts_again_only_after_a_crash) {
	poop_autostart_begin();
	poop_autostart_add_service("crashing", "crash-once", "");
	poop_autostart_add_service("leaving", "leave", "");
	poop_autostart_add_service("unwanted", "run", "");
	struct poop_process session = poop_start_alone("run");
	assert_true(poop_services_wait_for("leaving start ", 1));
	assert_true(poop_services_wait_for("unwanted start ", 1));
	assert_int_equal(kill(read_pid("unwanted start "), SIGHUP), 0);
	assert_true(poop_services_wait_for("crashing start ", 2));
	poll(NULL, 0, 1200);
	assert_int_equal(poop_services_count("crashing start "), 2);
	assert_int_equal(poop_services_count("leaving start "), 1);
	assert_int_equal(poop_services_count("unwanted start "), 1);
	poop_log_out(&session, "crashing.desktop");
	poop_autostart_end();
}

POOP_TEST(supervisor, edge, prefers_the_files_of_the_user) {
	poop_autostart_begin();
	poop_autostart_add_service("changed", "run", "");
	poop_autostart_add_service("hidden", "run", "");
	poop_autostart_add_service("other", "run", "");
	char text[1024];
	(void)snprintf(text, sizeof(text),
		"[Desktop Entry]\nType=Application\nExec=\"%s\" own run\n",
		poop_require_env("FAKE_SERVICE"));
	poop_autostart_add(POOP_OF_THE_USER, "changed.desktop", text);
	poop_autostart_add(
		POOP_OF_THE_USER, "hidden.desktop", "[Desktop Entry]\nHidden=true\n");
	poop_autostart_add(POOP_OF_THE_USER, "no-entry.txt", text);
	struct poop_process session = poop_start_alone("run");
	assert_true(poop_services_wait_for("own start ", 1));
	assert_true(poop_services_wait_for("other start ", 1));
	poop_log_out(&session, "");
	assert_int_equal(poop_services_count("own start "), 1);
	assert_int_equal(poop_services_count("changed start "), 0);
	assert_int_equal(poop_services_count("hidden start "), 0);
	poop_autostart_end();
}

// Without a display, they would only fail again.
POOP_TEST(supervisor, edge, waits_for_the_compositor) {
	poop_autostart_begin();
	poop_autostart_add_service("ending", "run", "");
	poop_autostart_add_service("staying", "run", "");
	struct poop_process session = poop_start_alone("run");
	assert_true(poop_services_wait_for("ending start ", 1));
	assert_true(poop_services_wait_for("staying start ", 1));
	pid_t program = read_pid("ending start ");
	assert_int_equal(kill(read_pid("ready "), SIGKILL), 0);
	assert_int_equal(kill(program, SIGKILL), 0);
	poll(NULL, 0, 1500);
	assert_int_equal(poop_services_count("ending start "), 1);
	assert_true(poop_services_wait_for("ending start ", 2));
	poop_log_out(&session, "");
	assert_int_equal(poop_services_count("staying start "), 1);
	poop_autostart_end();
}

POOP_TEST(supervisor, edge, starts_nothing_in_safe_mode) {
	poop_autostart_begin();
	poop_autostart_add_service("one", "leave", "");
	struct poop_process session = poop_start_alone("run");
	assert_true(poop_services_wait_for("one start ", 1));
	for (int crashes = 1; crashes <= 3; crashes++) {
		assert_int_equal(kill(read_pid("ready "), SIGKILL), 0);
		assert_true(poop_services_wait_for("ready ", crashes + 1));
	}
	assert_int_equal(poop_read_starts().safe, 1);
	poll(NULL, 0, 2500);
	assert_int_equal(poop_services_count("one start "), 1);
	poop_log_out(&session, "");
	poop_autostart_end();
}

// They run in the session around it already.
POOP_TEST(supervisor, edge, starts_nothing_inside_another_session) {
	poop_autostart_begin();
	poop_autostart_add_service("one", "run", "");
	static const char *const without[] = {"DISPLAY", NULL};
	setenv("WAYLAND_DISPLAY", "outer", 1);
	poop_prepare_fake("run");
	struct poop_process session =
		poop_start_session(poop_require_env("FAKE_COMPOSITOR"), without);
	unsetenv("WAYLAND_DISPLAY");
	poop_expect_message(&session, "another session runs already");
	poop_log_out(&session, "");
	assert_int_equal(poop_services_count("one start "), 0);
	poop_autostart_end();
}

POOP_TEST(supervisor, failure, names_a_broken_entry_and_goes_on) {
	poop_autostart_begin();
	poop_autostart_add(POOP_OF_THE_SYSTEM, "a-broken.desktop", "Exec=x\n");
	poop_autostart_add(POOP_OF_THE_SYSTEM, "b-quote.desktop",
		"[Desktop Entry]\nType=Application\nExec=\"x\n");
	poop_autostart_add_service("c-terminal", "run", "Terminal=true");
	poop_autostart_add_service("d-good", "run", "");
	struct poop_process session = poop_start_alone("run");
	poop_expect_message(&session, "a-broken.desktop: ");
	poop_expect_message(&session, "b-quote.desktop: ");
	poop_expect_message(&session, "c-terminal.desktop: ");
	assert_true(poop_services_wait_for("d-good start ", 1));
	assert_int_equal(poop_services_count("c-terminal start "), 0);
	poop_log_out(&session, "");
	poop_autostart_end();
}

POOP_TEST(supervisor, failure, leaves_nothing_behind) {
	poop_autostart_begin();
	poop_autostart_add_service("stubborn", "stubborn", "");
	poop_autostart_add_service("detaching", "detach", "");
	// With a dbus-daemon of its own, which has to end after all of them.
	struct poop_process session = poop_start_without_bus("run");
	assert_true(poop_services_wait_for("stubborn helper ", 1));
	assert_true(poop_services_wait_for("detaching detached ", 1));
	pid_t stubborn = read_pid("stubborn start ");
	pid_t helper = read_pid("stubborn helper ");
	pid_t detached = read_pid("detaching detached ");
	poop_log_out(&session, "the services did not stop in time");
	expect_gone(stubborn);
	expect_gone(helper);
	expect_gone(detached);
	poop_autostart_end();
}

// A script that ignores SIGTERM passes that on to all it starts.
POOP_TEST(supervisor, failure, leaves_no_family_behind) {
	poop_autostart_begin();
	poop_autostart_add_service("wild", "family", "");
	struct poop_process session = poop_start_alone("run");
	assert_true(poop_services_wait_for("wild grandchild ", 1));
	pid_t first = read_pid("wild start ");
	pid_t child = read_pid("wild child ");
	pid_t grandchild = read_pid("wild grandchild ");
	poop_log_out(&session, "the services did not stop in time");
	expect_gone(first);
	expect_gone(child);
	expect_gone(grandchild);
	poop_autostart_end();
}

// It would not see SIGTERM before SIGKILL comes, and could not save.
POOP_TEST(supervisor, edge, wakes_a_stopped_app_to_end_it) {
	poop_autostart_begin();
	poop_autostart_add_service("one", "run", "");
	struct poop_process session = poop_start_alone("run");
	assert_true(poop_services_wait_for("one start ", 1));
	poll(NULL, 0, 50); // until it listens to SIGTERM
	assert_int_equal(kill(read_pid("one start "), SIGSTOP), 0);
	poop_log_out(&session, "");
	assert_int_equal(poop_services_count("one end\n"), 1);
	poop_autostart_end();
}

// Scripts often end with "kill 0", which means their whole group. That must
// not be the session.
POOP_TEST(supervisor, edge, gives_each_app_a_group_of_its_own) {
	poop_autostart_begin();
	poop_autostart_add_service("one", "run", "");
	poop_autostart_add_service("two", "run", "");
	struct poop_process session = poop_start_alone("run");
	assert_true(poop_services_wait_for("one start ", 1));
	assert_true(poop_services_wait_for("two start ", 1));
	pid_t one = read_pid("one start ");
	pid_t two = read_pid("two start ");
	assert_int_equal(getpgid(one), one);
	assert_int_equal(getpgid(two), two);
	poop_log_out(&session, "");
	poop_autostart_end();
}

POOP_TEST(supervisor, failure, names_an_incomplete_entry) {
	poop_autostart_begin();
	poop_autostart_add(
		POOP_OF_THE_SYSTEM, "a-type.desktop", "[Desktop Entry]\nExec=x\n");
	poop_autostart_add(POOP_OF_THE_SYSTEM, "b-exec.desktop",
		"[Desktop Entry]\nType=Application\nExce=x\n");
	struct poop_process session = poop_start_alone("run");
	poop_expect_message(&session, "a-type.desktop: it has no Type");
	poop_expect_message(&session, "b-exec.desktop: it has no Exec");
	poop_log_out(&session, "");
	poop_autostart_end();
}

POOP_TEST(supervisor, failure, tries_a_missing_program_once) {
	poop_autostart_begin();
	poop_autostart_add(POOP_OF_THE_SYSTEM, "gone.desktop",
		"[Desktop Entry]\nType=Application\nExec=/nonexistent/program\n");
	poop_autostart_add(POOP_OF_THE_SYSTEM, "quiet.desktop",
		"[Desktop Entry]\nType=Application\nExec=/nonexistent/other\n"
		"TryExec=/nonexistent/other\n");
	struct poop_process session = poop_start_alone("run");
	poop_expect_message(&session, "gone.desktop: ");
	poll(NULL, 0, 1300);
	assert_int_equal(kill(session.pid, SIGTERM), 0);
	char output[2048];
	poop_read_text(session.err, output, sizeof(output), false);
	assert_int_equal(poop_process_finish(&session), 0);
	assert_null(strstr(output, "gone.desktop"));
	assert_null(strstr(output, "quiet.desktop"));
	poop_autostart_end();
}

int main(void) {
	if (!poop_session_tests_begin())
		return EXIT_FAILURE;
	const struct CMUnitTest cases[] = {
		POOP_CASE(supervisor, normal, starts_programs_as_after_a_login),
		POOP_CASE(supervisor, normal, starts_again_only_after_a_crash),
		POOP_CASE(supervisor, edge, prefers_the_files_of_the_user),
		POOP_CASE(supervisor, edge, waits_for_the_compositor),
		POOP_CASE(supervisor, edge, starts_nothing_in_safe_mode),
		POOP_CASE(supervisor, edge, starts_nothing_inside_another_session),
		POOP_CASE(supervisor, edge, wakes_a_stopped_app_to_end_it),
		POOP_CASE(supervisor, edge, gives_each_app_a_group_of_its_own),
		POOP_CASE(supervisor, failure, names_a_broken_entry_and_goes_on),
		POOP_CASE(supervisor, failure, names_an_incomplete_entry),
		POOP_CASE(supervisor, failure, leaves_no_family_behind),
		POOP_CASE(supervisor, failure, leaves_nothing_behind),
		POOP_CASE(supervisor, failure, tries_a_missing_program_once),
	};
	int failed = POOP_RUN(cases);
	poop_session_tests_end();
	return failed;
}

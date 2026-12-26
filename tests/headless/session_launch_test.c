// How poopwm-session starts apps that the compositor asks for, without systemd.
#include "poop_test.h"
#include "process.h"
#include "services.h"
#include "session.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/types.h>
#include <unistd.h>

// Starts a session whose compositor asks for this app as soon as it is ready,
// see fake_compositor.c.
static struct poop_process start_with_request(const char *request) {
	poop_process_stop_all();
	poop_services_prepare_log();
	setenv("FAKE_LAUNCH", request, 1);
	struct poop_process session = poop_start_alone("launch");
	unsetenv("FAKE_LAUNCH");
	return session;
}

static struct poop_process start_with_app(const char *action) {
	char request[512];
	(void)snprintf(request, sizeof(request), "%s|app|%s",
		poop_require_env("FAKE_SERVICE"), action);
	return start_with_request(request);
}

POOP_TEST(session_launch, normal, apps_belong_to_the_session) {
	struct poop_process session = start_with_app("run");
	assert_true(poop_services_wait_for("app start ", 1));
	char folder[256];
	char line[512];
	char expected[512];
	assert_non_null(getcwd(folder, sizeof(folder)));
	poop_services_read("app start ", line, sizeof(line));
	(void)snprintf(expected, sizeof(expected),
		"app start %ld display=wayland-0 x11=(unset) files=3 signals=normal "
		"input=empty in=%s parent=%ld\n",
		(long)poop_services_read_pid("app start "), folder, (long)session.pid);
	assert_string_equal(line, expected);
	poop_log_out(&session, "");
	assert_int_in_range(
		poop_services_line("app end\n"), 1, poop_services_line("ended\n") - 1);
	poop_services_forget_log();
}

// Those that can connect again, such as Qt apps, keep their windows.
POOP_TEST(session_launch, edge, apps_outlive_a_crash) {
	struct poop_process session = start_with_app("run");
	assert_true(poop_services_wait_for("app start ", 1));
	pid_t app = poop_services_read_pid("app start ");
	assert_int_equal(kill(poop_services_read_pid("ready "), SIGKILL), 0);
	assert_true(poop_services_wait_for("ready ", 2));
	assert_true(poop_services_wait_for("app start ", 2)); // asked for again
	assert_int_equal(kill(app, 0), 0);
	assert_int_equal(poop_services_count("app end\n"), 0);
	poop_log_out(&session, "");
	assert_int_equal(poop_services_count("app end\n"), 2);
	poop_services_forget_log();
}

POOP_TEST(session_launch, failure, a_missing_program_is_named) {
	struct poop_process session = start_with_request("/nonexistent/app|x");
	poop_expect_message(&session, "could not start /nonexistent/app: ");
	poop_log_out(&session, "");
	poop_services_forget_log();
}

POOP_TEST(session_launch, failure, nonsense_does_no_harm) {
	struct poop_process session = start_with_request("||x");
	poop_expect_message(&session, "a request that makes no sense");
	poop_log_out(&session, "");
	poop_services_forget_log();
}

// The session has an old one itself, as in a terminal that passes it on.
static struct poop_process start_with_token(const char *token) {
	setenv("FAKE_TOKEN", token, 1);
	setenv("XDG_ACTIVATION_TOKEN", "old", 1);
	struct poop_process session = start_with_request(
		"/bin/sh|-c|echo \"token=$XDG_ACTIVATION_TOKEN.\" >>\"$SERVICES_LOG\"");
	unsetenv("FAKE_TOKEN");
	unsetenv("XDG_ACTIVATION_TOKEN");
	return session;
}

POOP_TEST(session_token, normal, the_app_finds_it) {
	struct poop_process session = start_with_token("abc");
	assert_true(poop_services_wait_for("token=abc.\n", 1));
	poop_log_out(&session, "");
	poop_services_forget_log();
}

// Otherwise it could have the place of the first one.
POOP_TEST(session_token, edge, the_next_app_does_not) {
	struct poop_process session = start_with_token("abc");
	assert_true(poop_services_wait_for("token=.\n", 1));
	assert_true(poop_services_wait_for("token=abc.\n", 1));
	poop_log_out(&session, "");
	assert_int_equal(poop_services_count("token="), 2);
	poop_services_forget_log();
}

POOP_TEST(session_token, failure, an_empty_one_starts_the_app_without_it) {
	struct poop_process session = start_with_token("empty");
	assert_true(poop_services_wait_for("token=.\n", 2));
	poop_log_out(&session, "");
	poop_services_forget_log();
	session = start_with_token("abc");
	assert_true(poop_services_wait_for("token=abc.\n", 1));
	poop_log_out(&session, "");
	poop_services_forget_log();
}

int main(void) {
	if (!poop_session_tests_begin())
		return EXIT_FAILURE;
	const struct CMUnitTest cases[] = {
		POOP_CASE(session_launch, normal, apps_belong_to_the_session),
		POOP_CASE(session_launch, edge, apps_outlive_a_crash),
		POOP_CASE(session_launch, failure, a_missing_program_is_named),
		POOP_CASE(session_launch, failure, nonsense_does_no_harm),
		POOP_CASE(session_token, normal, the_app_finds_it),
		POOP_CASE(session_token, edge, the_next_app_does_not),
		POOP_CASE(
			session_token, failure, an_empty_one_starts_the_app_without_it),
	};
	int failed = POOP_RUN(cases);
	poop_session_tests_end();
	return failed;
}

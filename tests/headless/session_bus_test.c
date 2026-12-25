// How poopwm-session finds its message bus, and starts one if there is none.
#include "bus.h"
#include "client.h"
#include "peer.h"
#include "poop_test.h"
#include "process.h"
#include "session.h"

#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/un.h>
#include <unistd.h>

static const char *const no_address[] = {"DBUS_SESSION_BUS_ADDRESS", NULL};

// Runs a session that inherits no address, with a compositor that stays.
static struct poop_process start_without_address(void) {
	poop_prepare_fake("run");
	return poop_start_session(poop_require_env("FAKE_COMPOSITOR"), no_address);
}

static void expect_usual_address(const struct sockaddr_un *socket) {
	char expected[sizeof(socket->sun_path) + 64];
	(void)snprintf(expected, sizeof(expected),
		"DBUS_SESSION_BUS_ADDRESS=unix:path=%s", socket->sun_path);
	poop_expect_logged(expected);
}

static bool answers(const struct sockaddr_un *socket) {
	int client = poop_client_connect(socket->sun_path);
	if (client >= 0)
		close(client);
	return client >= 0;
}

static void log_out(const struct poop_process *session, const char *text) {
	assert_int_equal(kill(session->pid, SIGTERM), 0);
	poop_expect_end(session, 0, text);
}

POOP_TEST(session_bus, normal, starts_one_and_ends_it) {
	struct sockaddr_un socket = poop_socket_address("bus");
	assert_false(answers(&socket));
	struct poop_process session = start_without_address();
	poop_wait_for_starts(&session, 1);
	expect_usual_address(&socket);
	assert_true(answers(&socket));
	log_out(&session, "");
	assert_false(answers(&socket));
}

// A second one on the same socket would take it over without a word.
POOP_TEST(session_bus, edge, uses_the_one_that_runs) {
	struct poop_test_bus bus = poop_test_bus_start("bus");
	struct sockaddr_un socket = poop_socket_address("bus");
	struct poop_process session = start_without_address();
	poop_wait_for_starts(&session, 1);
	expect_usual_address(&socket);
	assert_int_equal(poop_peer_pid(socket.sun_path), bus.process.pid);
	log_out(&session, "");
	assert_int_equal(poop_peer_pid(socket.sun_path), bus.process.pid);
	poop_test_bus_stop(&bus);
}

POOP_TEST(session_bus, failure, goes_on_if_it_dies) {
	struct sockaddr_un socket = poop_socket_address("bus");
	struct poop_process session = start_without_address();
	poop_wait_for_starts(&session, 1);
	pid_t bus = poop_peer_pid(socket.sun_path);
	assert_true(bus > 1);
	assert_int_equal(kill(bus, SIGKILL), 0);
	poll(NULL, 0, 100);
	log_out(&session, "lost the message bus");
	assert_int_equal(poop_read_starts().all, 1);

	// Its socket is still there, but nobody answers.
	assert_int_equal(access(socket.sun_path, F_OK), 0);
	struct poop_process next = start_without_address();
	poop_wait_for_starts(&next, 1);
	expect_usual_address(&socket);
	assert_true(answers(&socket));
	log_out(&next, "");
}

POOP_TEST(session_bus, failure, goes_on_without_dbus_daemon) {
	char path[4096];
	(void)snprintf(path, sizeof(path), "%s", poop_require_env("PATH"));
	setenv("PATH", "/nonexistent", 1);
	struct poop_process session = start_without_address();
	setenv("PATH", path, 1);
	poop_wait_for_starts(&session, 1);
	poop_expect_logged("DBUS_SESSION_BUS_ADDRESS=(unset) ");
	log_out(&session, "dbus-daemon: No such file or directory");
}

// It never says that it is ready.
POOP_TEST(session_bus, failure, does_not_wait_for_a_silent_dbus_daemon) {
	struct sockaddr_un folder = poop_socket_address("bin");
	assert_int_equal(mkdir(folder.sun_path, 0700), 0);
	struct sockaddr_un program = poop_socket_address("bin/dbus-daemon");
	struct sockaddr_un note = poop_socket_address("bin/pid");
	FILE *script = fopen(program.sun_path, "w");
	assert_non_null(script);
	(void)fprintf(
		script, "#!/bin/sh\necho $$ > '%s'\nexec sleep 60\n", note.sun_path);
	assert_int_equal(fclose(script), 0);
	assert_int_equal(chmod(program.sun_path, 0700), 0);

	char before[4096];
	(void)snprintf(before, sizeof(before), "%s", poop_require_env("PATH"));
	char path[8192];
	(void)snprintf(path, sizeof(path), "%s:%s", folder.sun_path, before);
	setenv("PATH", path, 1);
	int64_t start = poop_test_now_ms();
	struct poop_process session = start_without_address();
	setenv("PATH", before, 1);
	poop_wait_for_starts(&session, 1);
	int64_t elapsed = poop_test_now_ms() - start;
	log_out(&session, "dbus-daemon did not answer");
	assert_true(elapsed >= 1900 && elapsed < 4000);
	poop_expect_logged("DBUS_SESSION_BUS_ADDRESS=(unset) ");

	FILE *noted = fopen(note.sun_path, "r");
	assert_non_null(noted);
	char text[16] = "";
	assert_non_null(fgets(text, sizeof(text), noted));
	(void)fclose(noted);
	long pid = strtol(text, NULL, 10);
	assert_true(pid > 1);
	assert_int_equal(kill((pid_t)pid, 0), -1);
	(void)unlink(note.sun_path);
	(void)unlink(program.sun_path);
	(void)rmdir(folder.sun_path);
}

// The login manager chose it, so it is not ours to replace.
POOP_TEST(session_bus, failure, keeps_an_address_that_does_not_answer) {
	struct poop_process session = poop_start_with_fake("run");
	poop_wait_for_starts(&session, 1);
	poop_expect_logged(
		"DBUS_SESSION_BUS_ADDRESS=unix:path=/nonexistent/poopwm-tests ");
	struct sockaddr_un socket = poop_socket_address("bus");
	assert_false(answers(&socket));
	log_out(&session, "the message bus does not answer");
}

int main(void) {
	if (!poop_session_tests_begin())
		return EXIT_FAILURE;
	const struct CMUnitTest cases[] = {
		POOP_CASE(session_bus, normal, starts_one_and_ends_it),
		POOP_CASE(session_bus, edge, uses_the_one_that_runs),
		POOP_CASE(session_bus, failure, goes_on_if_it_dies),
		POOP_CASE(session_bus, failure, goes_on_without_dbus_daemon),
		POOP_CASE(session_bus, failure, does_not_wait_for_a_silent_dbus_daemon),
		POOP_CASE(session_bus, failure, keeps_an_address_that_does_not_answer),
	};
	int failed = POOP_RUN(cases);
	poop_session_tests_end();
	return failed;
}

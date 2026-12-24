#include "session.h"

#include "client.h"
#include "peer.h"
#include "poop_test.h"
#include "process.h"

#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/un.h>
#include <unistd.h>

static const char *const none[] = {NULL};

static void expect_no_files(const struct sockaddr_un *address) {
	char lock[sizeof(address->sun_path) + 8];
	(void)snprintf(lock, sizeof(lock), "%s.lock", address->sun_path);
	assert_int_equal(access(address->sun_path, F_OK), -1);
	assert_int_equal(errno, ENOENT);
	assert_int_equal(access(lock, F_OK), -1);
	assert_int_equal(errno, ENOENT);
}

static void expect_answer(const struct sockaddr_un *address) {
	int client = poop_client_connect(address->sun_path);
	assert_true(client >= 0);
	assert_true(poop_client_ask(client));
	assert_true(poop_client_is_answered(client, POOP_TIMEOUT_MS));
	close(client);
}

POOP_TEST(session, normal, apps_can_connect_until_logout) {
	struct poop_process session =
		poop_start_session(poop_require_env("POOPWM_BINARY"), none);
	char name[64];
	poop_wait_until_ready(&session, name, sizeof(name));
	struct sockaddr_un address = poop_socket_address(name);
	expect_answer(&address);
	pid_t compositor = poop_peer_pid(address.sun_path);
	assert_int_not_equal(compositor, session.pid);

	// It is not taken for silent once --ready-timeout is over.
	poll(NULL, 0, 1300);
	expect_answer(&address);
	assert_int_equal(poop_peer_pid(address.sun_path), compositor);

	assert_int_equal(kill(session.pid, SIGTERM), 0);
	assert_int_equal(poop_process_finish(&session), 0);
	assert_int_equal(kill(compositor, 0), -1);
	expect_no_files(&address);
}

// Clients that can reconnect, such as Qt, depend on this.
POOP_TEST(session, edge, socket_survives_a_crash) {
	struct poop_process session =
		poop_start_session(poop_require_env("POOPWM_BINARY"), none);
	char first_name[64];
	poop_wait_until_ready(&session, first_name, sizeof(first_name));
	struct sockaddr_un address = poop_socket_address(first_name);
	pid_t first = poop_peer_pid(address.sun_path);
	assert_true(first > 1 && first != session.pid);

	assert_int_equal(kill(first, SIGKILL), 0);
	expect_answer(&address); // connects while nobody answers yet
	char second_name[64];
	poop_wait_until_ready(&session, second_name, sizeof(second_name));
	assert_string_equal(second_name, first_name);
	pid_t second = poop_peer_pid(address.sun_path);
	assert_int_not_equal(second, first);
	assert_int_not_equal(second, session.pid);

	assert_int_equal(kill(session.pid, SIGHUP), 0); // the terminal closed
	assert_int_equal(poop_process_finish(&session), 0);
}

POOP_TEST(session, edge, logout_ends_the_session) {
	// As if started inside Sway, which the compositor needs to find.
	setenv("WAYLAND_DISPLAY", "wayland-7", 1);
	setenv("XDG_CURRENT_DESKTOP", "sway:wlroots", 1);
	struct poop_process session = poop_start_with_fake("logout");
	unsetenv("WAYLAND_DISPLAY");
	unsetenv("XDG_CURRENT_DESKTOP");
	assert_int_equal(poop_process_finish(&session), 0);
	struct poop_starts starts = poop_read_starts();
	assert_int_equal(starts.all, 1);
	assert_true(starts.named_poopwm);
	poop_expect_logged("WAYLAND_DISPLAY=wayland-7 ");
	poop_expect_logged("XDG_CURRENT_DESKTOP=poopwm:wlroots\n");
}

// For example in tmux on a TTY, where the variable is left from an old session.
// poopwm would connect to its own socket and wait for itself.
POOP_TEST(session, edge, our_own_socket_is_no_parent_session) {
	setenv("WAYLAND_DISPLAY", "wayland-0", 1); // free, so we take it
	struct poop_process by_name = poop_start_with_fake("logout");
	assert_int_equal(poop_process_finish(&by_name), 0);
	poop_expect_logged("WAYLAND_DISPLAY=(unset) ");

	struct sockaddr_un address = poop_socket_address("wayland-0");
	setenv("WAYLAND_DISPLAY", address.sun_path, 1);
	struct poop_process by_path = poop_start_with_fake("logout");
	unsetenv("WAYLAND_DISPLAY");
	assert_int_equal(poop_process_finish(&by_path), 0);
	poop_expect_logged("WAYLAND_DISPLAY=(unset) ");
}

POOP_TEST(session, edge, signal_ends_the_wait_for_a_restart) {
	struct poop_process session = poop_start_with_fake("crash");
	poop_wait_for_starts(&session, 2); // the third start is a second away
	poll(NULL, 0, 100);
	int64_t start = poop_test_now_ms();
	assert_int_equal(kill(session.pid, SIGINT), 0);
	assert_int_equal(poop_process_finish(&session), 0);
	assert_true(poop_test_now_ms() - start < 500);
	assert_int_equal(poop_read_starts().all, 2);
}

// Some login managers start sessions without them, or with signals blocked.
// Files opened later would take their numbers.
POOP_TEST(session, edge, works_without_standard_streams) {
	poop_prepare_fake("run");
	setenv("SHELL_BINARY", "/bin/sh", 1);
	const char *const arguments[] = {"-c",
		"exec \"$0\" --compositor \"$1\" <&- >&- 2>&-",
		poop_require_env("POOPWM_SESSION_BINARY"),
		poop_require_env("FAKE_COMPOSITOR"), NULL};
	sigset_t blocked;
	sigset_t before;
	sigemptyset(&blocked);
	sigaddset(&blocked, SIGCHLD);
	sigaddset(&blocked, SIGTERM);
	assert_int_equal(sigprocmask(SIG_BLOCK, &blocked, &before), 0);
	struct poop_process session =
		poop_process_start("SHELL_BINARY", arguments, none);
	assert_int_equal(sigprocmask(SIG_SETMASK, &before, NULL), 0);
	poop_wait_for_starts(&session, 1);
	assert_int_equal(kill(session.pid, SIGTERM), 0);
	assert_int_equal(poop_process_finish(&session), 0);
	assert_int_equal(poop_read_starts().all, 1);
}

POOP_TEST(session, failure, kills_a_compositor_that_ignores_logout) {
	struct poop_process session = poop_start_with_fake("stubborn");
	poop_wait_for_starts(&session, 1);
	poll(NULL, 0, 200); // until it ignores the signal
	int64_t start = poop_test_now_ms();
	assert_int_equal(kill(session.pid, SIGTERM), 0);
	poop_expect_end(&session, 0, "did not stop");
	int64_t elapsed = poop_test_now_ms() - start;
	assert_true(elapsed >= 4900 && elapsed < 8000);
}

POOP_TEST(session, failure, falls_back_to_safe_mode_then_gives_up) {
	struct poop_process session = poop_start_with_fake("crash");
	poop_expect_end(&session, 1, "safe mode");
	struct poop_starts starts = poop_read_starts();
	assert_int_equal(starts.all, 6);
	assert_int_equal(starts.safe, 3);
	assert_true(starts.safe_is_last);
}

POOP_TEST(session, failure, does_not_repeat_what_cannot_work) {
	struct poop_process refused = poop_start_with_fake("refuse");
	poop_expect_end(&refused, 1, "cannot run here");
	assert_int_equal(poop_read_starts().all, 1);

	struct poop_process missing =
		poop_start_session("/nonexistent/poopwm", none);
	poop_expect_end(&missing, 1, "/nonexistent/poopwm: No such file");
}

POOP_TEST(session, failure, silence_counts_as_a_crash) {
	struct poop_process session = poop_start_with_fake("silent");
	poop_wait_for_starts(&session, 2);
	assert_int_equal(kill(session.pid, SIGTERM), 0);
	poop_expect_end(&session, 0, "did not answer");
}

// Otherwise it would go on without anybody to restart it, and the next session
// would take over its socket.
POOP_TEST(session, failure, compositor_ends_if_the_session_dies) {
	struct poop_process session =
		poop_start_session(poop_require_env("POOPWM_BINARY"), none);
	char name[64];
	poop_wait_until_ready(&session, name, sizeof(name));
	struct sockaddr_un address = poop_socket_address(name);
	pid_t compositor = poop_peer_pid(address.sun_path);
	assert_true(compositor > 1);
	assert_int_equal(kill(session.pid, SIGKILL), 0);
	assert_int_equal(poop_process_finish(&session), -1);

	// Nobody listens any more once it is gone.
	int client = 0;
	for (int waited = 0; client >= 0 && waited < 3000; waited += 10) {
		client = poop_client_connect(address.sun_path);
		if (client >= 0)
			close(client);
		poll(NULL, 0, 10);
	}
	if (client >= 0)
		(void)kill(compositor, SIGKILL);
	assert_int_equal(client, -1);
	char lock[sizeof(address.sun_path) + 8];
	(void)snprintf(lock, sizeof(lock), "%s.lock", address.sun_path);
	assert_int_equal(unlink(lock), 0);
	assert_int_equal(unlink(address.sun_path), 0);
}

POOP_TEST(session, failure, bad_runtime_dir_is_explained) {
	static const char *const no_runtime_dir[] = {"XDG_RUNTIME_DIR", NULL};
	struct poop_process session =
		poop_process_start("POOPWM_SESSION_BINARY", none, no_runtime_dir);
	poop_expect_end(&session, 1, "XDG_RUNTIME_DIR is not set");
}

static void expect_first_line(
	const char *argument, const char *expected, int status, bool from_stderr) {
	const char *const arguments[] = {argument, NULL};
	struct poop_process session =
		poop_process_start("POOPWM_SESSION_BINARY", arguments, none);
	char text[256];
	poop_read_text(
		from_stderr ? session.err : session.out, text, sizeof(text), true);
	assert_int_equal(poop_process_finish(&session), status);
	assert_non_null(strstr(text, expected));
}

POOP_TEST(session, normal, prints_its_version) {
	expect_first_line("--version", "poopwm-session ", 0, false);
}

POOP_TEST(session, normal, version_is_semantic) {
	poop_expect_semantic_version("POOPWM_SESSION_BINARY");
}

POOP_TEST(session, failure, rejects_unknown_options) {
	expect_first_line("--nope", "--nope", 2, true);
}

int main(void) {
	if (!poop_session_tests_begin())
		return EXIT_FAILURE;
	const struct CMUnitTest cases[] = {
		POOP_CASE(session, normal, apps_can_connect_until_logout),
		POOP_CASE(session, normal, prints_its_version),
		POOP_CASE(session, normal, version_is_semantic),
		POOP_CASE(session, edge, socket_survives_a_crash),
		POOP_CASE(session, edge, logout_ends_the_session),
		POOP_CASE(session, edge, our_own_socket_is_no_parent_session),
		POOP_CASE(session, edge, signal_ends_the_wait_for_a_restart),
		POOP_CASE(session, edge, works_without_standard_streams),
		POOP_CASE(session, failure, kills_a_compositor_that_ignores_logout),
		POOP_CASE(session, failure, falls_back_to_safe_mode_then_gives_up),
		POOP_CASE(session, failure, does_not_repeat_what_cannot_work),
		POOP_CASE(session, failure, silence_counts_as_a_crash),
		POOP_CASE(session, failure, compositor_ends_if_the_session_dies),
		POOP_CASE(session, failure, bad_runtime_dir_is_explained),
		POOP_CASE(session, failure, rejects_unknown_options),
	};
	int failed = POOP_RUN(cases);
	poop_session_tests_end();
	return failed;
}

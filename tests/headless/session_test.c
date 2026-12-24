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
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static const char *const none[] = {NULL};
static char fake_log[256];

static struct poop_process start_session(const char *compositor) {
	const char *const arguments[] = {
		"--compositor", compositor, "--ready-timeout", "1", NULL};
	return poop_process_start("POOPWM_SESSION_BINARY", arguments, none);
}

// Starts a session whose compositor does as told, see fake_compositor.c.
static struct poop_process start_with_fake(const char *action) {
	(void)unlink(fake_log);
	setenv("FAKE_LOG", fake_log, 1);
	setenv("FAKE_DO", action, 1);
	return start_session(poop_require_env("FAKE_COMPOSITOR"));
}

struct starts {
	int all;
	int safe;
	bool safe_is_last; // no normal start after a safe one
	bool named_poopwm; // argv[0], which tools show as the window manager
};

static struct starts read_starts(void) {
	struct starts starts = {.safe_is_last = true, .named_poopwm = true};
	FILE *log = fopen(fake_log, "r");
	if (log == NULL)
		return starts;
	char line[512];
	while (fgets(line, sizeof(line), log) != NULL) {
		bool safe = strstr(line, " --safe ") != NULL;
		starts.all++;
		starts.safe += safe;
		starts.safe_is_last = starts.safe_is_last && (safe || starts.safe == 0);
		starts.named_poopwm =
			starts.named_poopwm && strncmp(line, "poopwm ", 7) == 0;
	}
	(void)fclose(log);
	return starts;
}

static bool has_ended(const struct poop_process *process) {
	siginfo_t info = {0};
	int options = WEXITED | WNOHANG | WNOWAIT; // only look
	int result = waitid(P_PID, (id_t)process->pid, &info, options);
	return result == 0 && info.si_pid == process->pid;
}

static void expect_logged(const char *text) {
	FILE *log = fopen(fake_log, "r");
	if (log == NULL)
		fail_msg("the compositor was not started");
	char line[512] = "";
	bool found = false;
	while (!found && fgets(line, sizeof(line), log) != NULL)
		found = strstr(line, text) != NULL;
	(void)fclose(log);
	if (!found)
		fail_msg("\"%s\" is missing in: %s", text, line);
}

static void wait_for_starts(const struct poop_process *session, int count) {
	for (int waited = 0; read_starts().all < count; waited += 5) {
		if (waited >= POOP_TIMEOUT_MS || has_ended(session))
			fail_msg("the compositor was not started %d times", count);
		poll(NULL, 0, 5);
	}
}

static int64_t now_ms(void) {
	struct timespec now;
	assert_int_equal(clock_gettime(CLOCK_MONOTONIC, &now), 0);
	return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

// Waits for the session to end with status. Its output has to mention text.
static void expect_end(
	const struct poop_process *session, int status, const char *text) {
	char output[8192];
	poop_read_text(session->err, output, sizeof(output), false);
	assert_int_equal(poop_process_finish(session), status);
	if (strstr(output, text) == NULL)
		fail_msg("\"%s\" is missing in: %s", text, output);
}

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
		start_session(poop_require_env("POOPWM_BINARY"));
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
		start_session(poop_require_env("POOPWM_BINARY"));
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
	struct poop_process session = start_with_fake("logout");
	unsetenv("WAYLAND_DISPLAY");
	unsetenv("XDG_CURRENT_DESKTOP");
	assert_int_equal(poop_process_finish(&session), 0);
	struct starts starts = read_starts();
	assert_int_equal(starts.all, 1);
	assert_true(starts.named_poopwm);
	expect_logged("WAYLAND_DISPLAY=wayland-7 ");
	expect_logged("XDG_CURRENT_DESKTOP=poopwm:wlroots\n");
}

// For example in tmux on a TTY, where the variable is left from an old session.
// poopwm would connect to its own socket and wait for itself.
POOP_TEST(session, edge, our_own_socket_is_no_parent_session) {
	setenv("WAYLAND_DISPLAY", "wayland-0", 1); // free, so we take it
	struct poop_process by_name = start_with_fake("logout");
	assert_int_equal(poop_process_finish(&by_name), 0);
	expect_logged("WAYLAND_DISPLAY=(unset) ");

	struct sockaddr_un address = poop_socket_address("wayland-0");
	setenv("WAYLAND_DISPLAY", address.sun_path, 1);
	struct poop_process by_path = start_with_fake("logout");
	unsetenv("WAYLAND_DISPLAY");
	assert_int_equal(poop_process_finish(&by_path), 0);
	expect_logged("WAYLAND_DISPLAY=(unset) ");
}

POOP_TEST(session, edge, signal_ends_the_wait_for_a_restart) {
	struct poop_process session = start_with_fake("crash");
	wait_for_starts(&session, 2); // the third start is a second away
	poll(NULL, 0, 100);
	int64_t start = now_ms();
	assert_int_equal(kill(session.pid, SIGINT), 0);
	assert_int_equal(poop_process_finish(&session), 0);
	assert_true(now_ms() - start < 500);
	assert_int_equal(read_starts().all, 2);
}

// Some login managers start sessions without them, or with signals blocked.
// Files opened later would take their numbers.
POOP_TEST(session, edge, works_without_standard_streams) {
	(void)unlink(fake_log);
	setenv("FAKE_LOG", fake_log, 1);
	setenv("FAKE_DO", "run", 1);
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
	wait_for_starts(&session, 1);
	assert_int_equal(kill(session.pid, SIGTERM), 0);
	assert_int_equal(poop_process_finish(&session), 0);
	assert_int_equal(read_starts().all, 1);
}

POOP_TEST(session, failure, kills_a_compositor_that_ignores_logout) {
	struct poop_process session = start_with_fake("stubborn");
	wait_for_starts(&session, 1);
	poll(NULL, 0, 200); // until it ignores the signal
	int64_t start = now_ms();
	assert_int_equal(kill(session.pid, SIGTERM), 0);
	expect_end(&session, 0, "did not stop");
	int64_t elapsed = now_ms() - start;
	assert_true(elapsed >= 4900 && elapsed < 8000);
}

POOP_TEST(session, failure, falls_back_to_safe_mode_then_gives_up) {
	struct poop_process session = start_with_fake("crash");
	expect_end(&session, 1, "safe mode");
	struct starts starts = read_starts();
	assert_int_equal(starts.all, 6);
	assert_int_equal(starts.safe, 3);
	assert_true(starts.safe_is_last);
}

POOP_TEST(session, failure, does_not_repeat_what_cannot_work) {
	struct poop_process refused = start_with_fake("refuse");
	expect_end(&refused, 1, "cannot run here");
	assert_int_equal(read_starts().all, 1);

	struct poop_process missing = start_session("/nonexistent/poopwm");
	expect_end(&missing, 1, "/nonexistent/poopwm: No such file");
}

POOP_TEST(session, failure, silence_counts_as_a_crash) {
	struct poop_process session = start_with_fake("silent");
	wait_for_starts(&session, 2);
	assert_int_equal(kill(session.pid, SIGTERM), 0);
	expect_end(&session, 0, "did not answer");
}

// Otherwise it would go on without anybody to restart it, and the next session
// would take over its socket.
POOP_TEST(session, failure, compositor_ends_if_the_session_dies) {
	struct poop_process session =
		start_session(poop_require_env("POOPWM_BINARY"));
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
	expect_end(&session, 1, "XDG_RUNTIME_DIR is not set");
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
	char runtime_dir[128];
	if (!poop_enter_own_runtime_dir(runtime_dir, sizeof(runtime_dir))) {
		(void)fprintf(stderr, "run the tests with tools/dev test\n");
		return EXIT_FAILURE;
	}
	(void)snprintf(fake_log, sizeof(fake_log), "%s/fake.log", runtime_dir);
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
	poop_process_stop_all();
	(void)unlink(fake_log);
	(void)rmdir(runtime_dir);
	return failed;
}

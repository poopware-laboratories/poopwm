#include "client.h"
#include "peer.h"
#include "policy.h"
#include "poop_test.h"

#include "poopwm/core/error.h"

#include <errno.h>
#include <poll.h>
#include <sched.h>
#include <signal.h>
#include <spawn.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

enum { TIMEOUT_MS = 10000, MAX_ENV = 256, MAX_ARGS = 8 };

#define READY "WAYLAND_DISPLAY="

struct program {
	pid_t pid;
	int out; // read end of its stdout
	int err; // read end of its stderr
};

// Programs not yet waited for.
static pid_t running[8];

static void replace_running(pid_t old, pid_t new) {
	for (size_t i = 0; i < sizeof(running) / sizeof(running[0]); i++) {
		if (running[i] == old) {
			running[i] = new;
			return;
		}
	}
	fail_msg("too many programs at once");
}

// Like getenv, but a missing variable fails the test.
static const char *require_env(const char *name) {
	const char *value = getenv(name);
	if (value == NULL)
		fail_msg("%s is not set; run the tests with tools/dev test", name);
	return value;
}

static bool names_variable(const char *entry, const char *name) {
	size_t length = strlen(name);
	return strncmp(entry, name, length) == 0 && entry[length] == '=';
}

// Starts poopwm with arguments, and our environment minus the variables in
// without.
static struct program spawn_with(
	const char *const *arguments, const char *const *without) {
	extern char **environ;
	char *env[MAX_ENV] = {NULL};
	size_t count = 0;
	for (char **entry = environ; *entry != NULL; entry++) {
		bool keep = true;
		for (const char *const *name = without; *name != NULL; name++)
			keep = keep && !names_variable(*entry, *name);
		if (keep) {
			assert_true(count < MAX_ENV - 1);
			env[count++] = *entry;
		}
	}

	int out[2];
	int err[2];
	assert_int_equal(pipe(out), 0);
	assert_int_equal(pipe(err), 0);
	posix_spawn_file_actions_t actions;
	assert_int_equal(posix_spawn_file_actions_init(&actions), 0);
	posix_spawn_file_actions_adddup2(&actions, out[1], STDOUT_FILENO);
	posix_spawn_file_actions_adddup2(&actions, err[1], STDERR_FILENO);
	for (int i = 0; i < 2; i++) {
		posix_spawn_file_actions_addclose(&actions, out[i]);
		posix_spawn_file_actions_addclose(&actions, err[i]);
	}

	struct program program = {.out = out[0], .err = err[0]};
	const char *path = require_env("POOPWM_BINARY");
	char *argv[MAX_ARGS + 2] = {(char *)path};
	for (size_t i = 0; arguments[i] != NULL; i++) {
		assert_true(i < MAX_ARGS);
		argv[i + 1] = (char *)arguments[i];
	}
	assert_int_equal(
		posix_spawn(&program.pid, path, &actions, NULL, argv, env), 0);
	replace_running(0, program.pid);
	posix_spawn_file_actions_destroy(&actions);
	close(out[1]);
	close(err[1]);
	return program;
}

static const char *const none[] = {NULL};

static struct program spawn_program(const char *const *without) {
	return spawn_with(none, without);
}

// Reads until end of file, or up to a newline if line is set.
static void read_text(int fd, char *text, size_t size, bool line) {
	size_t length = 0;
	while (length < size - 1) {
		struct pollfd ready = {.fd = fd, .events = POLLIN};
		if (poll(&ready, 1, TIMEOUT_MS) != 1)
			fail_msg("poopwm printed nothing for %d ms", TIMEOUT_MS);
		if (read(fd, text + length, 1) != 1)
			break;
		if (line && text[length] == '\n')
			break;
		length++;
	}
	text[length] = '\0';
}

// Waits for the ready line and returns the socket name in name.
static void wait_until_ready(
	const struct program *program, char *name, size_t size) {
	char text[128];
	read_text(program->out, text, sizeof(text), true);
	assert_int_equal(strncmp(text, READY, strlen(READY)), 0);
	(void)snprintf(name, size, "%s", text + strlen(READY));
	assert_true(name[0] != '\0');
}

// Waits for the program to end and returns its exit status, or -1 if killed.
static int finish(const struct program *program) {
	int status = 0;
	for (int waited = 0; waitpid(program->pid, &status, WNOHANG) == 0;
		waited += 10) {
		if (waited >= TIMEOUT_MS) {
			kill(program->pid, SIGKILL);
			waitpid(program->pid, &status, 0);
			break;
		}
		poll(NULL, 0, 10);
	}
	replace_running(program->pid, 0);
	close(program->out);
	close(program->err);
	return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

static struct sockaddr_un socket_address(const char *name) {
	struct sockaddr_un address = {.sun_family = AF_UNIX};
	int length = snprintf(address.sun_path, sizeof(address.sun_path), "%s/%s",
		require_env("XDG_RUNTIME_DIR"), name);
	assert_int_in_range(length, 1, sizeof(address.sun_path) - 1);
	return address;
}

// Runs poopwm without some variables and expects it to refuse with error.
static void expect_refusal(
	const char *const *without, enum poop_error error, int status) {
	struct program program = spawn_program(without);
	char text[1024];
	read_text(program.err, text, sizeof(text), false);
	assert_int_equal(finish(&program), status);

	char expected[256];
	(void)snprintf(
		expected, sizeof(expected), "poopwm: %s\n", poop_error_string(error));
	assert_non_null(strstr(text, expected));
}

// Without these, poopwm has nowhere to run.
static const char *const no_host[] = {
	"WAYLAND_DISPLAY", "WAYLAND_SOCKET", "DISPLAY", "WLR_BACKENDS", NULL};

// A failed assertion skips the rest of its test, so stop what it left running.
static void stop_leftovers(void) {
	for (size_t i = 0; i < sizeof(running) / sizeof(running[0]); i++) {
		if (running[i] != 0) {
			kill(running[i], SIGKILL);
			waitpid(running[i], NULL, 0);
			running[i] = 0;
		}
	}
}

POOP_TEST(program, normal, serves_clients_until_sigterm) {
	struct program program = spawn_program(none);
	char name[64];
	wait_until_ready(&program, name, sizeof(name));

	struct sockaddr_un address = socket_address(name);
	int client = socket(AF_UNIX, SOCK_STREAM, 0);
	if (client < 0)
		fail_msg("could not create a client socket");
	assert_int_equal(
		connect(client, (const struct sockaddr *)&address, sizeof(address)), 0);

	assert_int_equal(kill(program.pid, SIGTERM), 0);
	assert_int_equal(finish(&program), 0);
	assert_int_equal(access(address.sun_path, F_OK), -1);
	assert_int_equal(errno, ENOENT);
	close(client);
}

POOP_TEST(program, edge, two_instances_run_side_by_side) {
	struct program first = spawn_program(none);
	struct program second = spawn_program(none);
	char first_name[64];
	char second_name[64];
	wait_until_ready(&first, first_name, sizeof(first_name));
	wait_until_ready(&second, second_name, sizeof(second_name));
	assert_string_not_equal(first_name, second_name);
	assert_int_equal(kill(first.pid, SIGINT), 0);
	assert_int_equal(kill(second.pid, SIGINT), 0);
	assert_int_equal(finish(&first), 0);
	assert_int_equal(finish(&second), 0);
}

POOP_TEST(program, failure, refuses_and_says_why) {
	static const char *const no_runtime_dir[] = {"XDG_RUNTIME_DIR", NULL};
	expect_refusal(no_runtime_dir, POOP_ERR_SOCKET, 1);
}

// A session must not start poopwm again if that cannot help.
POOP_TEST(program, failure, refusing_a_bare_tty_has_its_own_status) {
	expect_refusal(no_host, POOP_ERR_NO_HOST, 3);
}

static int policy_with(const char *const *arguments) {
	struct program program = spawn_with(arguments, none);
	char name[64];
	wait_until_ready(&program, name, sizeof(name));
	int policy = poop_kernel_policy(program.pid);
	assert_int_equal(kill(program.pid, SIGTERM), 0);
	assert_int_equal(finish(&program), 0);
	return policy;
}

POOP_TEST(program, normal, is_realtime_if_allowed_but_not_in_safe_mode) {
	static const char *const safe[] = {"--safe", NULL};
	assert_int_equal(policy_with(safe), SCHED_OTHER);
	assert_int_equal(
		policy_with(none), poop_realtime_allowed() ? SCHED_RR : SCHED_OTHER);
}

static void expect_version(const char *const *without) {
	static const char *const arguments[] = {"--version", NULL};
	struct program program = spawn_with(arguments, without);
	char text[128];
	read_text(program.out, text, sizeof(text), true);
	static const char expected[] = "poopwm 0.1.0 (";
	assert_int_equal(strncmp(text, expected, strlen(expected)), 0);
	assert_int_equal(finish(&program), 0);
}

POOP_TEST(program_options, normal, prints_its_version) { expect_version(none); }

POOP_TEST(program_options, edge, version_needs_no_session) {
	static const char *const nothing[] = {"WAYLAND_DISPLAY", "WAYLAND_SOCKET",
		"DISPLAY", "WLR_BACKENDS", "XDG_RUNTIME_DIR", NULL};
	expect_version(nothing);
}

POOP_TEST(program_options, edge, safe_mode_survives_a_broken_gpu_setup) {
	char *renderer = strdup(require_env("WLR_RENDERER"));
	assert_non_null(renderer);
	setenv("WLR_RENDERER", "gles2", 1);
	setenv("WLR_RENDER_DRM_DEVICE", "/nonexistent", 1);
	static const char *const safe_arguments[] = {"--safe", NULL};
	struct program normal = spawn_program(none);
	struct program safe = spawn_with(safe_arguments, none);
	setenv("WLR_RENDERER", renderer, 1);
	unsetenv("WLR_RENDER_DRM_DEVICE");
	free(renderer);

	assert_int_equal(finish(&normal), 1);
	char name[64];
	wait_until_ready(&safe, name, sizeof(name));
	assert_int_equal(kill(safe.pid, SIGTERM), 0);
	assert_int_equal(finish(&safe), 0);
}

POOP_TEST(program_options, failure, rejects_unknown_options) {
	static const char *const arguments[] = {"--nope", NULL};
	struct program program = spawn_with(arguments, no_host);
	char text[1024];
	read_text(program.err, text, sizeof(text), false);
	assert_int_equal(finish(&program), 2);
	assert_non_null(strstr(text, "--nope"));
}

// What poopwm-session does: it owns the socket and waits for a sign of life.
struct handover {
	struct sockaddr_un address;
	struct program program;
	int ready; // read end, or -1
};

static struct handover hand_over(const char *name, bool someone_listens) {
	struct handover handover = {.address = socket_address(name)};
	int listener = socket(AF_UNIX, SOCK_STREAM, 0);
	if (listener < 0)
		fail_msg("could not create a socket");
	int bound = bind(listener, (const struct sockaddr *)&handover.address,
		sizeof(handover.address));
	assert_int_equal(bound, 0);
	assert_int_equal(listen(listener, 1), 0);
	int ready[2];
	assert_int_equal(pipe(ready), 0);
	handover.ready = ready[0];
	if (!someone_listens) {
		close(ready[0]);
		handover.ready = -1;
	}

	char socket_fd[16];
	char ready_fd[16];
	(void)snprintf(socket_fd, sizeof(socket_fd), "%d", listener);
	(void)snprintf(ready_fd, sizeof(ready_fd), "%d", ready[1]);
	const char *const arguments[] = {
		"--socket-fd", socket_fd, "--ready-fd", ready_fd, NULL};
	handover.program = spawn_with(arguments, none);
	close(listener);
	close(ready[1]);

	char printed[64];
	wait_until_ready(&handover.program, printed, sizeof(printed));
	assert_string_equal(printed, name);
	return handover;
}

static void end_handover(const struct handover *handover) {
	assert_int_equal(kill(handover->program.pid, SIGTERM), 0);
	assert_int_equal(finish(&handover->program), 0);
	if (handover->ready >= 0)
		close(handover->ready);
	assert_int_equal(unlink(handover->address.sun_path), 0);
}

static void expect_answer(const struct sockaddr_un *address) {
	int client = poop_client_connect(address->sun_path);
	assert_true(client >= 0);
	assert_true(poop_client_ask(client));
	assert_true(poop_client_is_answered(client, TIMEOUT_MS));
	close(client);
}

POOP_TEST(program_handover, normal, clients_see_poopwm_as_the_owner) {
	struct handover handover = hand_over("handover-1", true);
	expect_answer(&handover.address);
	assert_int_equal(
		poop_peer_pid(handover.address.sun_path), handover.program.pid);
	end_handover(&handover);
}

POOP_TEST(program_handover, edge, announcement_ends_with_an_empty_line) {
	struct handover handover = hand_over("handover-2", true);
	char text[128];
	read_text(handover.ready, text, sizeof(text), false);
	assert_string_equal(text, "WAYLAND_DISPLAY=handover-2\n\n");
	end_handover(&handover);
}

POOP_TEST(program_handover, failure, survives_if_nobody_waits) {
	struct handover handover = hand_over("handover-3", false);
	expect_answer(&handover.address);
	end_handover(&handover);
}

// Such a number would soon belong to a file that wlroots opens itself.
static void expect_closed_is_refused(const char *option) {
	const char *const arguments[] = {option, "99", NULL};
	struct program program = spawn_with(arguments, no_host);
	char text[1024];
	read_text(program.err, text, sizeof(text), false);
	assert_int_equal(finish(&program), 2);
	assert_non_null(strstr(text, "99"));
}

POOP_TEST(program_handover, failure, refuses_descriptors_that_are_not_open) {
	expect_closed_is_refused("--socket-fd");
	expect_closed_is_refused("--ready-fd");
}

// Other tests run at the same time and could take a socket name we just freed,
// so use a runtime directory of our own. Returns whether that worked.
static bool enter_own_runtime_dir(char *path, size_t size) {
	const char *parent = getenv("XDG_RUNTIME_DIR");
	if (parent == NULL)
		return false;
	int length = snprintf(path, size, "%s/program-XXXXXX", parent);
	return length > 0 && (size_t)length < size && mkdtemp(path) != NULL &&
		setenv("XDG_RUNTIME_DIR", path, 1) == 0;
}

int main(void) {
	char runtime_dir[128];
	if (!enter_own_runtime_dir(runtime_dir, sizeof(runtime_dir))) {
		(void)fprintf(stderr, "run the tests with tools/dev test\n");
		return EXIT_FAILURE;
	}
	const struct CMUnitTest cases[] = {
		POOP_CASE(program, normal, serves_clients_until_sigterm),
		POOP_CASE(program, edge, two_instances_run_side_by_side),
		POOP_CASE(program, failure, refuses_and_says_why),
		POOP_CASE(program, failure, refusing_a_bare_tty_has_its_own_status),
		POOP_CASE(program, normal, is_realtime_if_allowed_but_not_in_safe_mode),
		POOP_CASE(program_options, normal, prints_its_version),
		POOP_CASE(program_options, edge, version_needs_no_session),
		POOP_CASE(program_options, edge, safe_mode_survives_a_broken_gpu_setup),
		POOP_CASE(program_options, failure, rejects_unknown_options),
		POOP_CASE(program_handover, normal, clients_see_poopwm_as_the_owner),
		POOP_CASE(program_handover, edge, announcement_ends_with_an_empty_line),
		POOP_CASE(program_handover, failure, survives_if_nobody_waits),
		POOP_CASE(
			program_handover, failure, refuses_descriptors_that_are_not_open),
	};
	int failed = POOP_RUN(cases);
	stop_leftovers();
	(void)rmdir(runtime_dir);
	return failed;
}

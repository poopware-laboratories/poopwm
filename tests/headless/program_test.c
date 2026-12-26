#include "client.h"
#include "peer.h"
#include "policy.h"
#include "poop_test.h"
#include "process.h"

#include "poopwm/core/error.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <sched.h>
#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

static const char *const none[] = {NULL};

static struct poop_process spawn_with(
	const char *const *arguments, const char *const *without) {
	return poop_process_start("POOPWM_BINARY", arguments, without);
}

static struct poop_process spawn_program(const char *const *without) {
	return spawn_with(none, without);
}

// Runs poopwm without some variables and expects it to refuse with error.
static void expect_refusal(
	const char *const *without, enum poop_error error, int status) {
	struct poop_process program = spawn_program(without);
	char text[1024];
	poop_read_text(program.err, text, sizeof(text), false);
	assert_int_equal(poop_process_finish(&program), status);

	char expected[256];
	(void)snprintf(
		expected, sizeof(expected), "poopwm: %s\n", poop_error_string(error));
	assert_non_null(strstr(text, expected));
}

// Without these, poopwm has nowhere to run.
static const char *const no_host[] = {
	"WAYLAND_DISPLAY", "WAYLAND_SOCKET", "DISPLAY", "WLR_BACKENDS", NULL};

POOP_TEST(program, normal, serves_clients_until_sigterm) {
	struct poop_process program = spawn_program(none);
	char name[64];
	poop_wait_until_ready(&program, name, sizeof(name));

	struct sockaddr_un address = poop_socket_address(name);
	int client = socket(AF_UNIX, SOCK_STREAM, 0);
	if (client < 0)
		fail_msg("could not create a client socket");
	assert_int_equal(
		connect(client, (const struct sockaddr *)&address, sizeof(address)), 0);

	assert_int_equal(kill(program.pid, SIGTERM), 0);
	assert_int_equal(poop_process_finish(&program), 0);
	assert_int_equal(access(address.sun_path, F_OK), -1);
	assert_int_equal(errno, ENOENT);
	close(client);
}

POOP_TEST(program, edge, two_instances_run_side_by_side) {
	struct poop_process first = spawn_program(none);
	struct poop_process second = spawn_program(none);
	char first_name[64];
	char second_name[64];
	poop_wait_until_ready(&first, first_name, sizeof(first_name));
	poop_wait_until_ready(&second, second_name, sizeof(second_name));
	assert_string_not_equal(first_name, second_name);
	assert_int_equal(kill(first.pid, SIGINT), 0);
	assert_int_equal(kill(second.pid, SIGINT), 0);
	assert_int_equal(poop_process_finish(&first), 0);
	assert_int_equal(poop_process_finish(&second), 0);
}

POOP_TEST(program, failure, refuses_and_says_why) {
	static const char *const no_runtime_dir[] = {"XDG_RUNTIME_DIR", NULL};
	expect_refusal(no_runtime_dir, POOP_ERR_SOCKET, 1);
}

// A session must not start poopwm again if that cannot help. It can if somebody
// else has the screen, as in this test: its libseat finds none.
POOP_TEST(program, failure, only_a_missing_screen_has_its_own_status) {
	setenv("XDG_SESSION_ID", "7", 1);
	setenv("XDG_SEAT", "", 1);
	expect_refusal(no_host, POOP_ERR_NO_HOST, 3);
	setenv("XDG_SEAT", "seat0", 1);
	assert_string_equal(poop_require_env("LIBSEAT_BACKEND"), "none");
	expect_refusal(no_host, POOP_ERR_BACKEND, 1);
	unsetenv("XDG_SEAT");
	unsetenv("XDG_SESSION_ID");
}

static int policy_with(const char *const *arguments) {
	struct poop_process program = spawn_with(arguments, none);
	char name[64];
	poop_wait_until_ready(&program, name, sizeof(name));
	int policy = poop_kernel_policy(program.pid);
	assert_int_equal(kill(program.pid, SIGTERM), 0);
	assert_int_equal(poop_process_finish(&program), 0);
	return policy;
}

POOP_TEST(program, normal, is_realtime_if_allowed_but_not_in_safe_mode) {
	static const char *const safe[] = {"--safe", NULL};
	assert_int_equal(policy_with(safe), SCHED_OTHER);
	assert_int_equal(
		policy_with(none), poop_realtime_allowed() ? SCHED_RR : SCHED_OTHER);
}

// What poopwm tells its session, with this argument or NULL.
static void read_ready_message(const char *argument, char *text, size_t size) {
	int ready[2];
	assert_int_equal(pipe(ready), 0);
	char number[16];
	(void)snprintf(number, sizeof(number), "%d", ready[1]);
	const char *const arguments[] = {"--ready-fd", number, argument, NULL};
	struct poop_process program = spawn_with(arguments, none);
	close(ready[1]);
	poop_read_text(ready[0], text, size, false);
	close(ready[0]);
	assert_int_equal(kill(program.pid, SIGTERM), 0);
	assert_int_equal(poop_process_finish(&program), 0);
	assert_int_equal(strncmp(text, "WAYLAND_DISPLAY=", 16), 0);
}

static bool asks_for_priority(const char *argument) {
	char text[256];
	read_ready_message(argument, text, sizeof(text));
	return strstr(text, "\nPRIORITY=normal\n") != NULL;
}

// The session can be older, if poopwm was updated while it ran.
POOP_TEST(program, normal, tells_the_session_its_version) {
	static const char *const arguments[] = {"--version", NULL};
	struct poop_process program = spawn_with(arguments, none);
	char answer[128];
	poop_read_text(program.out, answer, sizeof(answer), false);
	assert_int_equal(poop_process_finish(&program), 0);
	assert_int_equal(strncmp(answer, "poopwm ", 7), 0);
	char expected[256];
	(void)snprintf(expected, sizeof(expected), "\nVERSION=%s", answer + 7);
	char text[256];
	read_ready_message(NULL, text, sizeof(text));
	assert_non_null(strstr(text, expected));
}

// Clients share the contents of their windows with it.
POOP_TEST(core_dump, normal, holds_no_shared_memory_of_poopwm) {
	struct poop_process program = spawn_program(none);
	char text[64];
	poop_wait_until_ready(&program, text, sizeof(text));
	char path[64];
	(void)snprintf(
		path, sizeof(path), "/proc/%ld/coredump_filter", (long)program.pid);
	int filter = open(path, O_RDONLY);
	assert_true(filter >= 0);
	poop_read_text(filter, text, sizeof(text), true);
	close(filter);
	assert_int_equal(kill(program.pid, SIGTERM), 0);
	assert_int_equal(poop_process_finish(&program), 0);
	assert_int_equal(strtoul(text, NULL, 16) & 0x14aU, 0);
}

POOP_TEST(program, edge, asks_for_priority_if_realtime_is_forbidden) {
	poop_realtime_forbid(true);
	bool allowed = poop_realtime_allowed(); // as root
	bool asks = asks_for_priority(NULL);
	bool asks_in_safe_mode = asks_for_priority("--safe");
	poop_realtime_forbid(false);
	assert_int_equal(asks, !allowed);
	assert_false(asks_in_safe_mode);
}

static void expect_version(const char *const *without) {
	static const char *const arguments[] = {"--version", NULL};
	struct poop_process program = spawn_with(arguments, without);
	char text[128];
	poop_read_text(program.out, text, sizeof(text), true);
	static const char expected[] = "poopwm ";
	assert_int_equal(strncmp(text, expected, strlen(expected)), 0);
	assert_int_equal(poop_process_finish(&program), 0);
}

POOP_TEST(program_options, normal, prints_its_version) { expect_version(none); }

POOP_TEST(program_options, normal, version_is_semantic) {
	poop_expect_semantic_version("POOPWM_BINARY");
}

POOP_TEST(program_options, edge, version_needs_no_session) {
	static const char *const nothing[] = {"WAYLAND_DISPLAY", "WAYLAND_SOCKET",
		"DISPLAY", "WLR_BACKENDS", "XDG_RUNTIME_DIR", NULL};
	expect_version(nothing);
}

POOP_TEST(program_options, edge, safe_mode_survives_a_broken_gpu_setup) {
	char *renderer = strdup(poop_require_env("WLR_RENDERER"));
	assert_non_null(renderer);
	setenv("WLR_RENDERER", "gles2", 1);
	setenv("WLR_RENDER_DRM_DEVICE", "/nonexistent", 1);
	static const char *const safe_arguments[] = {"--safe", NULL};
	struct poop_process normal = spawn_program(none);
	struct poop_process safe = spawn_with(safe_arguments, none);
	setenv("WLR_RENDERER", renderer, 1);
	unsetenv("WLR_RENDER_DRM_DEVICE");
	free(renderer);

	assert_int_equal(poop_process_finish(&normal), 1);
	char name[64];
	poop_wait_until_ready(&safe, name, sizeof(name));
	assert_int_equal(kill(safe.pid, SIGTERM), 0);
	assert_int_equal(poop_process_finish(&safe), 0);
}

POOP_TEST(program_options, failure, rejects_unknown_options) {
	static const char *const arguments[] = {"--nope", NULL};
	struct poop_process program = spawn_with(arguments, no_host);
	char text[1024];
	poop_read_text(program.err, text, sizeof(text), false);
	assert_int_equal(poop_process_finish(&program), 2);
	assert_non_null(strstr(text, "--nope"));
}

// What poopwm-session does: it owns the socket and waits for a sign of life.
struct handover {
	struct sockaddr_un address;
	struct poop_process program;
	int ready; // read end, or -1
};

static struct handover hand_over(const char *name, bool someone_listens) {
	struct handover handover = {.address = poop_socket_address(name)};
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
	poop_wait_until_ready(&handover.program, printed, sizeof(printed));
	assert_string_equal(printed, name);
	return handover;
}

static void end_handover(const struct handover *handover) {
	assert_int_equal(kill(handover->program.pid, SIGTERM), 0);
	assert_int_equal(poop_process_finish(&handover->program), 0);
	if (handover->ready >= 0)
		close(handover->ready);
	assert_int_equal(unlink(handover->address.sun_path), 0);
}

static void expect_answer(const struct sockaddr_un *address) {
	int client = poop_client_connect(address->sun_path);
	assert_true(client >= 0);
	assert_true(poop_client_ask(client));
	assert_true(poop_client_is_answered(client, POOP_TIMEOUT_MS));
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
	poop_read_text(handover.ready, text, sizeof(text), false);
	const char *start = "WAYLAND_DISPLAY=handover-2\n";
	assert_int_equal(strncmp(text, start, strlen(start)), 0);
	const char *end = strstr(text, "\n\n");
	assert_non_null(end);
	assert_int_equal(end[2], '\0');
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
	struct poop_process program = spawn_with(arguments, no_host);
	char text[1024];
	poop_read_text(program.err, text, sizeof(text), false);
	assert_int_equal(poop_process_finish(&program), 2);
	assert_non_null(strstr(text, "99"));
}

// Starts poopwm with a pipe that only the test keeps open. Returns our end.
static int start_with_parent(struct poop_process *program) {
	int ends[2];
	assert_int_equal(pipe(ends), 0);
	assert_int_equal(fcntl(ends[1], F_SETFD, FD_CLOEXEC), 0);
	char parent_fd[16];
	(void)snprintf(parent_fd, sizeof(parent_fd), "%d", ends[0]);
	const char *const arguments[] = {"--parent-fd", parent_fd, NULL};
	*program = spawn_with(arguments, none);
	close(ends[0]);
	return ends[1];
}

POOP_TEST(program_handover, normal, logs_out_when_the_parent_is_gone) {
	struct poop_process program;
	int parent = start_with_parent(&program);
	char name[64];
	poop_wait_until_ready(&program, name, sizeof(name));
	struct sockaddr_un address = poop_socket_address(name);
	expect_answer(&address);
	close(parent);
	assert_int_equal(poop_process_finish(&program), 0);
	assert_int_equal(access(address.sun_path, F_OK), -1);
}

POOP_TEST(program_handover, edge, notices_a_parent_that_left_early) {
	struct poop_process program;
	close(start_with_parent(&program));
	assert_int_equal(poop_process_finish(&program), 0);
}

POOP_TEST(program_handover, failure, refuses_a_closed_launch_fd) {
	expect_closed_is_refused("--launch-fd");
}

POOP_TEST(program_handover, failure, refuses_a_closed_parent_fd) {
	expect_closed_is_refused("--parent-fd");
}

POOP_TEST(program_handover, failure, refuses_descriptors_that_are_not_open) {
	expect_closed_is_refused("--socket-fd");
	expect_closed_is_refused("--ready-fd");
}

int main(void) {
	char runtime_dir[128];
	if (!poop_enter_own_runtime_dir(runtime_dir, sizeof(runtime_dir))) {
		(void)fprintf(stderr, "run the tests with tools/dev test\n");
		return EXIT_FAILURE;
	}
	const struct CMUnitTest cases[] = {
		POOP_CASE(program, normal, serves_clients_until_sigterm),
		POOP_CASE(program, edge, two_instances_run_side_by_side),
		POOP_CASE(program, failure, refuses_and_says_why),
		POOP_CASE(program, failure, only_a_missing_screen_has_its_own_status),
		POOP_CASE(program, normal, is_realtime_if_allowed_but_not_in_safe_mode),
		POOP_CASE(program, normal, tells_the_session_its_version),
		POOP_CASE(core_dump, normal, holds_no_shared_memory_of_poopwm),
		POOP_CASE(program, edge, asks_for_priority_if_realtime_is_forbidden),
		POOP_CASE(program_options, normal, prints_its_version),
		POOP_CASE(program_options, normal, version_is_semantic),
		POOP_CASE(program_options, edge, version_needs_no_session),
		POOP_CASE(program_options, edge, safe_mode_survives_a_broken_gpu_setup),
		POOP_CASE(program_options, failure, rejects_unknown_options),
		POOP_CASE(program_handover, normal, clients_see_poopwm_as_the_owner),
		POOP_CASE(program_handover, edge, announcement_ends_with_an_empty_line),
		POOP_CASE(program_handover, failure, survives_if_nobody_waits),
		POOP_CASE(program_handover, normal, logs_out_when_the_parent_is_gone),
		POOP_CASE(program_handover, edge, notices_a_parent_that_left_early),
		POOP_CASE(program_handover, failure, refuses_a_closed_launch_fd),
		POOP_CASE(program_handover, failure, refuses_a_closed_parent_fd),
		POOP_CASE(
			program_handover, failure, refuses_descriptors_that_are_not_open),
	};
	int failed = POOP_RUN(cases);
	poop_process_stop_all();
	(void)rmdir(runtime_dir);
	return failed;
}

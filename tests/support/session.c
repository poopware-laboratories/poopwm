#include "session.h"

#include "poop_test.h"
#include "process.h"

#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static char runtime_dir[128];
static char fake_log[256];
static char state[256]; // where records of crashes go

bool poop_session_tests_begin(void) {
	if (!poop_enter_own_runtime_dir(runtime_dir, sizeof(runtime_dir))) {
		(void)fprintf(stderr, "run the tests with tools/dev test\n");
		return false;
	}
	(void)snprintf(fake_log, sizeof(fake_log), "%s/fake.log", runtime_dir);
	(void)snprintf(state, sizeof(state), "%s/state", runtime_dir);
	// Never the real ones, or the sessions would start the user's own programs.
	return setenv("FAKE_LOG", fake_log, 1) == 0 &&
		setenv("XDG_STATE_HOME", state, 1) == 0 &&
		setenv("XDG_CONFIG_HOME", "/nonexistent/user", 1) == 0 &&
		setenv("XDG_CONFIG_DIRS", "/nonexistent/system", 1) == 0;
}

void poop_session_tests_end(void) {
	poop_process_stop_all();
	(void)unlink(fake_log);
	(void)rmdir(runtime_dir);
}

struct poop_process poop_start_session(
	const char *compositor, const char *const *without) {
	const char *const arguments[] = {
		"--compositor", compositor, "--ready-timeout", "1", NULL};
	return poop_process_start("POOPWM_SESSION_BINARY", arguments, without);
}

void poop_prepare_fake(const char *action) {
	(void)unlink(fake_log);
	setenv("FAKE_DO", action, 1);
}

struct poop_process poop_start_with_fake(const char *action) {
	const char *const none[] = {NULL};
	poop_prepare_fake(action);
	return poop_start_session(poop_require_env("FAKE_COMPOSITOR"), none);
}

// What a session inherits from the one around it, after the address of the bus.
static const char *const inherited[] = {"DBUS_SESSION_BUS_ADDRESS",
	"WAYLAND_DISPLAY", "DISPLAY", "XDG_CURRENT_DESKTOP", "XDG_SESSION_DESKTOP",
	"XDG_SESSION_TYPE", NULL};

struct poop_process poop_start_without_bus(const char *action) {
	poop_prepare_fake(action);
	return poop_start_session(poop_require_env("FAKE_COMPOSITOR"), inherited);
}

struct poop_process poop_start_alone(const char *action) {
	poop_prepare_fake(action);
	return poop_start_session(
		poop_require_env("FAKE_COMPOSITOR"), inherited + 1);
}

struct poop_starts poop_read_starts(void) {
	struct poop_starts starts = {.safe_is_last = true, .named_poopwm = true};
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

void poop_expect_logged(const char *text) {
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

void poop_wait_for_starts(const struct poop_process *session, int count) {
	for (int waited = 0; poop_read_starts().all < count; waited += 5) {
		if (waited >= POOP_TIMEOUT_MS || has_ended(session))
			fail_msg("the compositor was not started %d times", count);
		poll(NULL, 0, 5);
	}
}

int64_t poop_test_now_ms(void) {
	struct timespec now;
	assert_int_equal(clock_gettime(CLOCK_MONOTONIC, &now), 0);
	return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

void poop_expect_end(
	const struct poop_process *session, int status, const char *text) {
	char output[8192];
	poop_read_text(session->err, output, sizeof(output), false);
	assert_int_equal(poop_process_finish(session), status);
	if (strstr(output, text) == NULL)
		fail_msg("\"%s\" is missing in: %s", text, output);
}

void poop_log_out(const struct poop_process *session, const char *text) {
	assert_int_equal(kill(session->pid, SIGTERM), 0);
	poop_expect_end(session, 0, text);
}

// Leaves in text what it has read.
static bool wait_for_message(const struct poop_process *session,
	const char *expected, char *text, size_t size) {
	size_t length = 0;
	struct pollfd source = {.fd = session->err, .events = POLLIN};
	text[0] = '\0';
	while (strstr(text, expected) == NULL && length < size - 1 &&
		poll(&source, 1, 4000) == 1 &&
		read(session->err, text + length, 1) == 1)
		text[++length] = '\0';
	return strstr(text, expected) != NULL;
}

bool poop_says(const struct poop_process *session, const char *expected) {
	char text[1024];
	return wait_for_message(session, expected, text, sizeof(text));
}

void poop_expect_message(
	const struct poop_process *session, const char *expected) {
	char text[1024];
	if (!wait_for_message(session, expected, text, sizeof(text)))
		fail_msg("\"%s\" is missing in: %s", expected, text);
}

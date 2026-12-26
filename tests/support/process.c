#include "process.h"

#include "poop_test.h"

#include <poll.h>
#include <regex.h>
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

enum { MAX_ENV = 256, MAX_ARGS = 8 };

#define READY "WAYLAND_DISPLAY="

// Programs not yet waited for. Failed tests leave some behind.
static pid_t running[64];

static void replace_running(pid_t old, pid_t new) {
	for (size_t i = 0; i < sizeof(running) / sizeof(running[0]); i++) {
		if (running[i] == old) {
			running[i] = new;
			return;
		}
	}
	fail_msg("too many programs at once");
}

const char *poop_require_env(const char *name) {
	const char *value = getenv(name);
	if (value == NULL)
		fail_msg("%s is not set; run the tests with tools/dev test", name);
	return value;
}

static bool names_variable(const char *entry, const char *name) {
	size_t length = strlen(name);
	return strncmp(entry, name, length) == 0 && entry[length] == '=';
}

// The programs would otherwise find the bus, the services and the autostart
// entries of whoever runs the tests. Real buses are in /run.
static void require_isolation(void) {
	static const char *const names[] = {"DBUS_SESSION_BUS_ADDRESS",
		"DBUS_SYSTEM_BUS_ADDRESS", "XDG_CONFIG_DIRS", "XDG_CONFIG_HOME"};
	for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
		const char *value = poop_require_env(names[i]);
		if (strstr(value, "/run/") != NULL || strstr(value, "/etc") != NULL)
			fail_msg("%s=%s belongs to the real system", names[i], value);
	}
	// Any other value could take over the screen in front of whoever runs them.
	assert_string_equal(poop_require_env("LIBSEAT_BACKEND"), "none");
}

struct poop_process poop_process_start(const char *binary,
	const char *const *arguments, const char *const *without) {
	require_isolation();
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

	struct poop_process program = {.out = out[0], .err = err[0]};
	const char *path = poop_require_env(binary);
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

void poop_read_text(int fd, char *text, size_t size, bool line) {
	size_t length = 0;
	while (length < size - 1) {
		struct pollfd ready = {.fd = fd, .events = POLLIN};
		if (poll(&ready, 1, POOP_TIMEOUT_MS) != 1)
			fail_msg("nothing was printed for %d ms", POOP_TIMEOUT_MS);
		if (read(fd, text + length, 1) != 1)
			break;
		if (line && text[length] == '\n')
			break;
		length++;
	}
	text[length] = '\0';
}

// SemVer's own pattern, in POSIX syntax. Numbers have no leading zeros, except
// in the build metadata after the plus.
#define NUMBER "(0|[1-9][0-9]*)"
#define LABEL "(" NUMBER "|[0-9]*[a-zA-Z-][0-9a-zA-Z-]*)"
#define DOTTED(part) part "(\\." part ")*"
#define RELEASE NUMBER "\\." NUMBER "\\." NUMBER
#define PRERELEASE "(-" DOTTED(LABEL) ")?"
#define METADATA "(\\+" DOTTED("[0-9a-zA-Z-]+") ")?"

void poop_expect_semantic_version(const char *binary) {
	const char *const arguments[] = {"--version", NULL};
	const char *const none[] = {NULL};
	struct poop_process process = poop_process_start(binary, arguments, none);
	char text[128];
	poop_read_text(process.out, text, sizeof(text), true);
	assert_int_equal(poop_process_finish(&process), 0);
	const char *version = "^[a-z0-9-]+ " RELEASE PRERELEASE METADATA "\n?$";
	regex_t pattern;
	int error = regcomp(&pattern, version, REG_EXTENDED | REG_NOSUB);
	assert_int_equal(error, 0);
	int result = regexec(&pattern, text, 0, NULL, 0);
	regfree(&pattern);
	if (result != 0)
		fail_msg("not a semantic version: %s", text);
}

void poop_wait_until_ready(
	const struct poop_process *process, char *name, size_t size) {
	char text[128];
	poop_read_text(process->out, text, sizeof(text), true);
	assert_int_equal(strncmp(text, READY, strlen(READY)), 0);
	(void)snprintf(name, size, "%s", text + strlen(READY));
	assert_true(name[0] != '\0');
}

int poop_process_finish(const struct poop_process *process) {
	int status = 0;
	for (int waited = 0; waitpid(process->pid, &status, WNOHANG) == 0;
		waited += 10) {
		if (waited >= POOP_TIMEOUT_MS) {
			kill(process->pid, SIGKILL);
			waitpid(process->pid, &status, 0);
			break;
		}
		poll(NULL, 0, 10);
	}
	replace_running(process->pid, 0);
	close(process->out);
	close(process->err);
	return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

struct sockaddr_un poop_socket_address(const char *name) {
	struct sockaddr_un address = {.sun_family = AF_UNIX};
	int length = snprintf(address.sun_path, sizeof(address.sun_path), "%s/%s",
		poop_require_env("XDG_RUNTIME_DIR"), name);
	assert_int_in_range(length, 1, sizeof(address.sun_path) - 1);
	return address;
}

void poop_process_stop_all(void) {
	for (size_t i = 0; i < sizeof(running) / sizeof(running[0]); i++) {
		if (running[i] != 0) {
			kill(running[i], SIGKILL);
			waitpid(running[i], NULL, 0);
			running[i] = 0;
		}
	}
}

bool poop_enter_own_runtime_dir(char *path, size_t size) {
	const char *parent = getenv("XDG_RUNTIME_DIR");
	if (parent == NULL)
		return false;
	int length = snprintf(path, size, "%s/program-XXXXXX", parent);
	return length > 0 && (size_t)length < size && mkdtemp(path) != NULL &&
		setenv("XDG_RUNTIME_DIR", path, 1) == 0;
}

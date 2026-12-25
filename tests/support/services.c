#include "services.h"

#include "poop_test.h"
#include "process.h"

#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/un.h>
#include <unistd.h>

// Shorter than for other things, because waiting in vain is normal here.
enum { TIMEOUT_MS = 4000 };

void poop_services_prepare_log(void) {
	struct sockaddr_un log = poop_socket_address("services.log");
	(void)unlink(log.sun_path);
	setenv("SERVICES_LOG", log.sun_path, 1);
}

void poop_services_forget_log(void) {
	struct sockaddr_un log = poop_socket_address("services.log");
	(void)unlink(log.sun_path);
	unsetenv("SERVICES_LOG");
}

struct poop_process poop_services_start(const char *name) {
	poop_services_prepare_log();
	const char *const arguments[] = {name, NULL};
	const char *const none[] = {NULL};
	struct poop_process services =
		poop_process_start("FAKE_SERVICES", arguments, none);
	char text[16];
	poop_read_text(services.out, text, sizeof(text), true);
	assert_int_equal(strncmp(text, "ready", 5), 0);
	return services;
}

void poop_services_stop(const struct poop_process *services) {
	assert_int_equal(kill(services->pid, SIGTERM), 0);
	(void)poop_process_finish(services);
	poop_services_forget_log();
}

int poop_services_count(const char *start) {
	FILE *log = fopen(poop_require_env("SERVICES_LOG"), "r");
	if (log == NULL)
		return 0;
	char line[512];
	int count = 0;
	while (fgets(line, sizeof(line), log) != NULL)
		count += strncmp(line, start, strlen(start)) == 0;
	(void)fclose(log);
	return count;
}

pid_t poop_services_read_pid(const char *start) {
	char line[512];
	poop_services_read_last(start, line, sizeof(line));
	long pid = strtol(line + strlen(start), NULL, 10);
	assert_true(pid > 1);
	return (pid_t)pid;
}

int poop_services_line(const char *start) {
	FILE *log = fopen(poop_require_env("SERVICES_LOG"), "r");
	assert_non_null(log);
	char line[512];
	int number = 0;
	bool found = false;
	while (!found && fgets(line, sizeof(line), log) != NULL) {
		number++;
		found = strncmp(line, start, strlen(start)) == 0;
	}
	(void)fclose(log);
	return found ? number : 0;
}

void poop_services_read(const char *start, char *line, size_t size) {
	FILE *log = fopen(poop_require_env("SERVICES_LOG"), "r");
	assert_non_null(log);
	bool found = false;
	while (!found && fgets(line, (int)size, log) != NULL)
		found = strncmp(line, start, strlen(start)) == 0;
	(void)fclose(log);
	if (!found)
		fail_msg("nobody noted \"%s\"", start);
}

void poop_services_read_last(const char *start, char *line, size_t size) {
	FILE *log = fopen(poop_require_env("SERVICES_LOG"), "r");
	assert_non_null(log);
	char next[512];
	bool found = false;
	while (fgets(next, sizeof(next), log) != NULL) {
		if (strncmp(next, start, strlen(start)) != 0)
			continue;
		found = true;
		(void)snprintf(line, size, "%s", next);
	}
	(void)fclose(log);
	if (!found)
		fail_msg("nobody noted \"%s\"", start);
}

bool poop_services_wait_for(const char *start, int count) {
	for (int waited = 0; waited < TIMEOUT_MS; waited += 5) {
		if (poop_services_count(start) >= count)
			return true;
		poll(NULL, 0, 5);
	}
	return false;
}

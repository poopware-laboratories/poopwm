#include "policy.h"

#include "poop_test.h"

#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

// In /proc/PID/stat, see proc_pid_stat(5). The name before it can hold spaces.
enum { FIELD_AFTER_NAME = 3, FIELD_POLICY = 41 };

int poop_kernel_policy(pid_t pid) {
	char text[1024];
	(void)snprintf(text, sizeof(text), "/proc/%ld/stat", (long)pid);
	FILE *file = fopen(text, "r");
	if (file == NULL)
		return -1;
	size_t length = fread(text, 1, sizeof(text) - 1, file);
	(void)fclose(file);
	text[length] = '\0';

	const char *at = strrchr(text, ')');
	for (int field = FIELD_AFTER_NAME; at != NULL && field <= FIELD_POLICY;
		field++)
		at = strchr(at + 1, ' ');
	return at != NULL ? (int)strtol(at, NULL, 10) : -1;
}

bool poop_realtime_allowed(void) {
	pid_t child = fork();
	if (child == 0) {
		const struct sched_param lowest = {
			.sched_priority = sched_get_priority_min(SCHED_RR)};
		_exit(pthread_setschedparam(pthread_self(), SCHED_RR, &lowest) == 0);
	}
	int status = 0;
	return child > 0 && waitpid(child, &status, 0) == child &&
		WIFEXITED(status) && WEXITSTATUS(status) == 1;
}

void poop_realtime_forbid(bool forbid) {
	struct rlimit limit;
	assert_int_equal(getrlimit(RLIMIT_RTPRIO, &limit), 0);
	limit.rlim_cur = forbid ? 0 : limit.rlim_max;
	assert_int_equal(setrlimit(RLIMIT_RTPRIO, &limit), 0);
}

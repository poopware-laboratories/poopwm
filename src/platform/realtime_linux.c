#include "poopwm/platform/realtime.h"

#include <linux/sched.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stddef.h>
#include <sys/resource.h>
#include <unistd.h>

// How long to compute without a pause, in microseconds. At the soft limit we
// drop the priority, and at the hard limit Linux kills us. rtkit accepts no
// more than this hard limit.
enum { SOFT_LIMIT_US = 100000, HARD_LIMIT_US = 200000 };

// Always asks Linux not to let children inherit the policy. That must also hold
// when going back to normal: without privileges, clearing it is refused, and
// then the hard limit would kill us. Not sched_setscheduler: it always fails on
// musl.
static bool set_policy(int policy, int priority) {
	const struct sched_param param = {.sched_priority = priority};
	int flagged = (int)((unsigned)policy | SCHED_RESET_ON_FORK);
	return pthread_setschedparam(pthread_self(), flagged, &param) == 0;
}

// POSIX doesn't promise that pthread_setschedparam works in a handler. It is
// safe here: this only interrupts long computation, never set_policy itself.
static void handle_limit(int number) {
	(void)number;
	static const char message[] =
		"poopwm: busy for too long, continuing without realtime priority\n";
	(void)set_policy(SCHED_OTHER, 0);
	(void)!write(STDERR_FILENO, message, sizeof(message) - 1);
}

static bool limit_runaway(void) {
	struct rlimit limit;
	if (getrlimit(RLIMIT_RTTIME, &limit) != 0)
		return false;
	if (limit.rlim_max > HARD_LIMIT_US)
		limit.rlim_max = HARD_LIMIT_US;
	if (limit.rlim_cur > SOFT_LIMIT_US)
		limit.rlim_cur = SOFT_LIMIT_US;
	struct sigaction action = {.sa_handler = handle_limit};
	action.sa_flags = SA_RESTART;
	return sigaction(SIGXCPU, &action, NULL) == 0 &&
		setrlimit(RLIMIT_RTTIME, &limit) == 0;
}

bool poop_realtime_enter(void) {
	return limit_runaway() &&
		set_policy(SCHED_RR, sched_get_priority_min(SCHED_RR));
}

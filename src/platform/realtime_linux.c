#include "poopwm/platform/realtime.h"

#include <errno.h>
#include <linux/sched.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stddef.h>
#include <sys/resource.h>
#include <unistd.h>

// How long to compute without a pause, in microseconds, until we drop the
// priority. We set no hard limit: Linux kills whoever exceeds that, even inside
// a single slow system call, such as one that sets a display mode.
enum { SOFT_LIMIT_US = 100000 };

// Always asks Linux not to let children inherit the policy. That must also hold
// when going back to normal: without privileges, clearing it is refused, and
// the priority would stay. Not sched_setscheduler: it always fails on musl.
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
	int interrupted = errno;
	(void)set_policy(SCHED_OTHER, 0);
	(void)!write(STDERR_FILENO, message, sizeof(message) - 1);
	errno = interrupted;
}

static bool limit_runaway(void) {
	struct rlimit limit;
	if (getrlimit(RLIMIT_RTTIME, &limit) != 0)
		return false;
	if (limit.rlim_cur > SOFT_LIMIT_US)
		limit.rlim_cur = SOFT_LIMIT_US;
	// If someone did set a hard limit, leave time to react before it.
	if (limit.rlim_cur >= limit.rlim_max)
		limit.rlim_cur = limit.rlim_max / 2;
	struct sigaction action = {.sa_handler = handle_limit};
	action.sa_flags = SA_RESTART;
	return sigaction(SIGXCPU, &action, NULL) == 0 &&
		setrlimit(RLIMIT_RTTIME, &limit) == 0;
}

bool poop_realtime_enter(void) {
	return limit_runaway() &&
		set_policy(SCHED_RR, sched_get_priority_min(SCHED_RR));
}

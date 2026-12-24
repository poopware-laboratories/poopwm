#include "poopwm/platform/realtime.h"

#include "policy.h"
#include "poop_test.h"

#include <errno.h>
#include <sched.h>
#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <sys/resource.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

enum { SOFT_LIMIT_US = 100000 };

// What was in place at the moment the priority was requested.
static struct {
	bool pretend; // answer with result instead of asking the system
	int result;
	int calls;
	int policy;
	int priority;
	struct rlimit limit;
	bool handled; // SIGXCPU has a handler
} request;

// NOLINTBEGIN(bugprone-reserved-identifier): ld --wrap dictates these names
int __real_pthread_setschedparam(
	pthread_t thread, int policy, const struct sched_param *param);
int __wrap_pthread_setschedparam(
	pthread_t thread, int policy, const struct sched_param *param);
int __wrap_pthread_setschedparam(
	pthread_t thread, int policy, const struct sched_param *param) {
	if (!request.pretend)
		return __real_pthread_setschedparam(thread, policy, param);
	struct sigaction action;
	request.calls++;
	request.policy = policy;
	request.priority = param->sched_priority;
	request.handled = sigaction(SIGXCPU, NULL, &action) == 0 &&
		action.sa_handler != SIG_DFL && action.sa_handler != SIG_IGN;
	(void)getrlimit(RLIMIT_RTTIME, &request.limit);
	return request.result;
}
// NOLINTEND(bugprone-reserved-identifier): ld --wrap dictates these names

// Runs body in a process of its own, because priorities and limits stick.
// Returns what body returned, or -1 if it was killed.
static int in_child(int (*body)(void)) {
	pid_t child = fork();
	assert_true(child >= 0);
	if (child == 0)
		_exit(body());
	int status = 0;
	assert_int_equal(waitpid(child, &status, 0), child);
	return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

// Added up, to return several answers at once.
enum { ENTERED = 1, WAS_REALTIME = 2, END_IS_NORMAL = 4 };

static int enter(void) {
	int result = poop_realtime_enter() ? ENTERED : 0;
	if (poop_kernel_policy(getpid()) == SCHED_RR)
		result += WAS_REALTIME;
	return result;
}

// What enter must return for this user.
static int expected_entry(void) {
	return poop_realtime_allowed() ? ENTERED + WAS_REALTIME : 0;
}

POOP_TEST(realtime, normal, result_matches_the_kernel) {
	assert_int_equal(in_child(enter), expected_entry());
}

static int child_is_normal(void) {
	return poop_kernel_policy(getpid()) == SCHED_OTHER ? END_IS_NORMAL : 0;
}

static int enter_and_fork(void) {
	int result = enter();
	return result + in_child(child_is_normal);
}

POOP_TEST(realtime, edge, children_are_never_realtime) {
	assert_int_equal(
		in_child(enter_and_fork), expected_entry() + END_IS_NORMAL);
}

static int request_is_safe(void) {
	struct rlimit before;
	request.pretend = true;
	return getrlimit(RLIMIT_RTTIME, &before) == 0 && poop_realtime_enter() &&
		request.calls == 1 && request.handled &&
		request.limit.rlim_cur == SOFT_LIMIT_US &&
		request.limit.rlim_max == before.rlim_max &&
		request.priority == sched_get_priority_min(SCHED_RR);
}

// Linux kills whoever exceeds the hard limit, even inside a single slow system
// call, such as one that sets a display mode. So that one has to stay as it is.
POOP_TEST(realtime, edge, only_the_soft_limit_is_set_and_comes_first) {
	assert_int_equal(in_child(request_is_safe), 1);
}

static int equal_limits_leave_room(void) {
	const struct rlimit equal = {
		.rlim_cur = SOFT_LIMIT_US, .rlim_max = SOFT_LIMIT_US};
	request.pretend = true;
	return setrlimit(RLIMIT_RTTIME, &equal) == 0 && poop_realtime_enter() &&
		request.limit.rlim_cur == SOFT_LIMIT_US / 2 &&
		request.limit.rlim_max == SOFT_LIMIT_US;
}

// Otherwise Linux kills us before we can drop the priority.
POOP_TEST(realtime, edge, soft_limit_stays_below_the_hard_one) {
	assert_int_equal(in_child(equal_limits_leave_room), 1);
}

static int stricter_limit_stays(void) {
	const struct rlimit strict = {
		.rlim_cur = SOFT_LIMIT_US / 2, .rlim_max = SOFT_LIMIT_US};
	request.pretend = true;
	return setrlimit(RLIMIT_RTTIME, &strict) == 0 && poop_realtime_enter() &&
		request.limit.rlim_cur == strict.rlim_cur &&
		request.limit.rlim_max == strict.rlim_max;
}

POOP_TEST(realtime, edge, keeps_a_stricter_limit) {
	assert_int_equal(in_child(stricter_limit_stays), 1);
}

static int run_away(void) {
	int result = enter();
	time_t start = time(NULL);
	while (poop_kernel_policy(getpid()) == SCHED_RR && time(NULL) - start < 3) {
	}
	return result + child_is_normal();
}

// Linux kills the process instead if the priority is dropped the wrong way.
POOP_TEST(realtime, failure, endless_loop_only_loses_its_priority) {
	assert_int_equal(in_child(run_away), expected_entry() + END_IS_NORMAL);
}

static int refused(void) {
	request.pretend = true;
	request.result = 1; // any error
	return poop_realtime_enter() ? ENTERED : child_is_normal();
}

POOP_TEST(realtime, failure, refusal_is_harmless) {
	assert_int_equal(in_child(refused), END_IS_NORMAL);
}

static int handler_keeps_errno(void) {
	request.pretend = true;
	if (!poop_realtime_enter())
		return 0;
	close(STDERR_FILENO); // so that writing the message fails
	errno = ERANGE;
	return raise(SIGXCPU) == 0 && errno == ERANGE;
}

// It can interrupt code that is about to look at errno.
POOP_TEST(realtime, failure, losing_priority_does_not_change_errno) {
	assert_int_equal(in_child(handler_keeps_errno), 1);
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(realtime, normal, result_matches_the_kernel),
		POOP_CASE(realtime, edge, children_are_never_realtime),
		POOP_CASE(realtime, edge, only_the_soft_limit_is_set_and_comes_first),
		POOP_CASE(realtime, edge, soft_limit_stays_below_the_hard_one),
		POOP_CASE(realtime, edge, keeps_a_stricter_limit),
		POOP_CASE(realtime, failure, endless_loop_only_loses_its_priority),
		POOP_CASE(realtime, failure, refusal_is_harmless),
		POOP_CASE(realtime, failure, losing_priority_does_not_change_errno),
	};
	return POOP_RUN(cases);
}

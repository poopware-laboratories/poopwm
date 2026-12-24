#include "poopwm/platform/realtime.h"

#include "policy.h"
#include "poop_test.h"

#include <sched.h>
#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <sys/resource.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

enum { SOFT_LIMIT_US = 100000, HARD_LIMIT_US = 200000 };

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
	request.pretend = true;
	return poop_realtime_enter() && request.calls == 1 && request.handled &&
		request.limit.rlim_cur == SOFT_LIMIT_US &&
		request.limit.rlim_max == HARD_LIMIT_US &&
		request.priority == sched_get_priority_min(SCHED_RR);
}

POOP_TEST(realtime, edge, safety_limits_come_before_the_priority) {
	assert_int_equal(in_child(request_is_safe), 1);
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

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(realtime, normal, result_matches_the_kernel),
		POOP_CASE(realtime, edge, children_are_never_realtime),
		POOP_CASE(realtime, edge, safety_limits_come_before_the_priority),
		POOP_CASE(realtime, edge, keeps_a_stricter_limit),
		POOP_CASE(realtime, failure, endless_loop_only_loses_its_priority),
		POOP_CASE(realtime, failure, refusal_is_harmless),
	};
	return POOP_RUN(cases);
}

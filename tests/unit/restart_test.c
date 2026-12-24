#include "poopwm/core/restart.h"

#include "poop_test.h"

#include <stddef.h>
#include <stdint.h>

struct step {
	int64_t now_ms;
	enum poop_restart_action action;
	int delay_ms;
	int64_t starting_ms;
};

static void expect_steps(const struct step *steps, size_t count) {
	struct poop_restart state = {0};
	for (size_t i = 0; i < count; i++) {
		struct poop_restart_decision decision =
			poop_restart_next(&state, steps[i].now_ms, steps[i].starting_ms);
		assert_int_equal(decision.action, steps[i].action);
		if (decision.action != POOP_RESTART_GIVE_UP)
			assert_int_equal(decision.delay_ms, steps[i].delay_ms);
	}
}

#define EXPECT_STEPS(steps) \
	expect_steps(steps, sizeof(steps) / sizeof((steps)[0]))

POOP_TEST(restart_next, normal, waits_longer_each_time) {
	static const struct step steps[] = {
		{0, POOP_RESTART_NORMAL, 0, 0},
		{100, POOP_RESTART_NORMAL, 1000, 0},
		{1200, POOP_RESTART_SAFE, 2000, 0},
	};
	EXPECT_STEPS(steps);
}

POOP_TEST(restart_next, edge, old_failures_are_forgotten) {
	static const struct step late[] = {
		{0, POOP_RESTART_NORMAL, 0, 0},
		{100, POOP_RESTART_NORMAL, 1000, 0},
		{60101, POOP_RESTART_NORMAL, 0, 0},
	};
	EXPECT_STEPS(late);
	static const struct step one_forgotten[] = {
		{0, POOP_RESTART_NORMAL, 0, 0},
		{100, POOP_RESTART_NORMAL, 1000, 0},
		{60001, POOP_RESTART_NORMAL, 1000, 0},
		{60002, POOP_RESTART_SAFE, 2000, 0},
	};
	EXPECT_STEPS(one_forgotten);
	static const struct step just_in_time[] = {
		{0, POOP_RESTART_NORMAL, 0, 0},
		{100, POOP_RESTART_NORMAL, 1000, 0},
		{60000, POOP_RESTART_SAFE, 2000, 0},
	};
	EXPECT_STEPS(just_in_time);
}

POOP_TEST(restart_next, failure, gives_up_in_safe_mode) {
	static const struct step steps[] = {
		{0, POOP_RESTART_NORMAL, 0, 0},
		{1, POOP_RESTART_NORMAL, 1000, 0},
		{2, POOP_RESTART_SAFE, 2000, 0},
		{3, POOP_RESTART_SAFE, 0, 0},
		{4, POOP_RESTART_SAFE, 1000, 0},
		{5, POOP_RESTART_GIVE_UP, 0, 0},
		{900000, POOP_RESTART_GIVE_UP, 0, 0},
	};
	EXPECT_STEPS(steps);
}

POOP_TEST(restart_next, edge, slow_starts_do_not_use_up_the_minute) {
	// It hangs until the default timeout of 30 seconds, every time.
	static const struct step hangs[] = {
		{30000, POOP_RESTART_NORMAL, 0, 30000},
		{60000, POOP_RESTART_NORMAL, 1000, 30000},
		{91000, POOP_RESTART_SAFE, 2000, 30000},
		{123000, POOP_RESTART_SAFE, 0, 30000},
		{153000, POOP_RESTART_SAFE, 1000, 30000},
		{184000, POOP_RESTART_GIVE_UP, 0, 30000},
	};
	EXPECT_STEPS(hangs);
	// Time after the start does count.
	static const struct step works_for_a_while[] = {
		{30000, POOP_RESTART_NORMAL, 0, 30000},
		{60000, POOP_RESTART_NORMAL, 1000, 30000},
		{150001, POOP_RESTART_NORMAL, 0, 30000},
	};
	EXPECT_STEPS(works_for_a_while);
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(restart_next, normal, waits_longer_each_time),
		POOP_CASE(restart_next, edge, old_failures_are_forgotten),
		POOP_CASE(restart_next, edge, slow_starts_do_not_use_up_the_minute),
		POOP_CASE(restart_next, failure, gives_up_in_safe_mode),
	};
	return POOP_RUN(cases);
}

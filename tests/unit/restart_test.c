#include "poopwm/core/restart.h"

#include "poop_test.h"

#include <stddef.h>
#include <stdint.h>

struct step {
	int64_t now_ms;
	enum poop_restart_action action;
	int delay_ms;
};

static void expect_steps(const struct step *steps, size_t count) {
	struct poop_restart state = {0};
	for (size_t i = 0; i < count; i++) {
		struct poop_restart_decision decision =
			poop_restart_next(&state, steps[i].now_ms);
		assert_int_equal(decision.action, steps[i].action);
		if (decision.action != POOP_RESTART_GIVE_UP)
			assert_int_equal(decision.delay_ms, steps[i].delay_ms);
	}
}

#define EXPECT_STEPS(steps) \
	expect_steps(steps, sizeof(steps) / sizeof((steps)[0]))

POOP_TEST(restart_next, normal, waits_longer_each_time) {
	static const struct step steps[] = {
		{0, POOP_RESTART_NORMAL, 0},
		{100, POOP_RESTART_NORMAL, 1000},
		{1200, POOP_RESTART_SAFE, 2000},
	};
	EXPECT_STEPS(steps);
}

POOP_TEST(restart_next, edge, old_failures_are_forgotten) {
	static const struct step late[] = {
		{0, POOP_RESTART_NORMAL, 0},
		{100, POOP_RESTART_NORMAL, 1000},
		{60101, POOP_RESTART_NORMAL, 0},
	};
	EXPECT_STEPS(late);
	static const struct step one_forgotten[] = {
		{0, POOP_RESTART_NORMAL, 0},
		{100, POOP_RESTART_NORMAL, 1000},
		{60001, POOP_RESTART_NORMAL, 1000},
		{60002, POOP_RESTART_SAFE, 2000},
	};
	EXPECT_STEPS(one_forgotten);
	static const struct step just_in_time[] = {
		{0, POOP_RESTART_NORMAL, 0},
		{100, POOP_RESTART_NORMAL, 1000},
		{60000, POOP_RESTART_SAFE, 2000},
	};
	EXPECT_STEPS(just_in_time);
}

POOP_TEST(restart_next, failure, gives_up_in_safe_mode) {
	static const struct step steps[] = {
		{0, POOP_RESTART_NORMAL, 0},
		{1, POOP_RESTART_NORMAL, 1000},
		{2, POOP_RESTART_SAFE, 2000},
		{3, POOP_RESTART_SAFE, 0},
		{4, POOP_RESTART_SAFE, 1000},
		{5, POOP_RESTART_GIVE_UP, 0},
		{900000, POOP_RESTART_GIVE_UP, 0},
	};
	EXPECT_STEPS(steps);
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(restart_next, normal, waits_longer_each_time),
		POOP_CASE(restart_next, edge, old_failures_are_forgotten),
		POOP_CASE(restart_next, failure, gives_up_in_safe_mode),
	};
	return POOP_RUN(cases);
}

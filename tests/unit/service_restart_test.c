#include "poopwm/core/service_restart.h"

#include "poop_test.h"

#include <stdint.h>

enum { MINUTE = 60000 };

POOP_TEST(service_restart, normal, waits_longer_each_time) {
	struct poop_service_restart state = {0};
	assert_int_equal(poop_service_restart_next(&state, 5000), 1000);
	assert_int_equal(poop_service_restart_next(&state, 6000), 2000);
	assert_int_equal(poop_service_restart_next(&state, 8000), 4000);
	assert_int_equal(poop_service_restart_next(&state, 12000), 8000);
}

POOP_TEST(service_restart, edge, forgets_after_a_minute) {
	struct poop_service_restart state = {0};
	for (int64_t now = 0; now < 20LL * MINUTE; now += MINUTE + 1)
		assert_int_equal(poop_service_restart_next(&state, now), 1000);
	// The last one was not a minute ago.
	assert_int_equal(poop_service_restart_next(&state, 20LL * MINUTE), 2000);
}

POOP_TEST(service_restart, edge, never_gives_up_on_rare_failures) {
	struct poop_service_restart state = {0};
	for (int64_t now = 0; now < 20LL * MINUTE; now += MINUTE / 3)
		assert_int_in_range(poop_service_restart_next(&state, now), 1000, 8000);
}

POOP_TEST(service_restart, failure, gives_up_for_good) {
	struct poop_service_restart state = {0};
	for (int64_t now = 0; now < 4; now++)
		assert_int_in_range(poop_service_restart_next(&state, now), 1000, 8000);
	assert_int_equal(poop_service_restart_next(&state, MINUTE), -1);
	assert_int_equal(poop_service_restart_next(&state, 20LL * MINUTE), -1);
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(service_restart, normal, waits_longer_each_time),
		POOP_CASE(service_restart, edge, forgets_after_a_minute),
		POOP_CASE(service_restart, edge, never_gives_up_on_rare_failures),
		POOP_CASE(service_restart, failure, gives_up_for_good),
	};
	return POOP_RUN(cases);
}

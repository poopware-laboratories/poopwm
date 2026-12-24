#include "poopwm/core/sync.h"

#include "poop_test.h"

#include <stdbool.h>

static bool supported(bool renderer, bool backend, int drm_fd) {
	const struct poop_sync_caps caps = {
		.renderer = renderer, .backend = backend, .drm_fd = drm_fd};
	return poop_sync_supported(&caps);
}

POOP_TEST(sync_supported, normal, with_everything_in_place) {
	assert_true(supported(true, true, 5));
}

POOP_TEST(sync_supported, edge, descriptor_zero_is_valid) {
	assert_true(supported(true, true, 0));
}

POOP_TEST(sync_supported, failure, any_missing_part_turns_it_off) {
	assert_false(supported(false, true, 5));
	assert_false(supported(true, false, 5));
	assert_false(supported(true, true, -1));
	assert_false(supported(false, false, -1));
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(sync_supported, normal, with_everything_in_place),
		POOP_CASE(sync_supported, edge, descriptor_zero_is_valid),
		POOP_CASE(sync_supported, failure, any_missing_part_turns_it_off),
	};
	return POOP_RUN(cases);
}

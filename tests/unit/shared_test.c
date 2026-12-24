#include "poopwm/core/shared.h"

#include "poop_test.h"

#include <stdbool.h>
#include <stddef.h>

POOP_TEST(shared, normal, is_ours_if_we_are_alone) {
	const struct poop_shared_facts alone = {.inside_another = false};
	assert_true(poop_shared_is_ours(&alone));
}

POOP_TEST(shared, edge, every_sign_counts) {
	const struct poop_shared_facts signs[] = {
		{.inside_another = true},
		{.display_answers = true},
		{.graphical_session_active = true},
	};
	for (size_t i = 0; i < sizeof(signs) / sizeof(signs[0]); i++)
		assert_false(poop_shared_is_ours(&signs[i]));
}

POOP_TEST(shared, failure, all_signs_at_once) {
	const struct poop_shared_facts all = {
		.inside_another = true,
		.display_answers = true,
		.graphical_session_active = true,
	};
	assert_false(poop_shared_is_ours(&all));
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(shared, normal, is_ours_if_we_are_alone),
		POOP_CASE(shared, edge, every_sign_counts),
		POOP_CASE(shared, failure, all_signs_at_once),
	};
	return POOP_RUN(cases);
}

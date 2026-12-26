#include "poopwm/core/proc_stat.h"

#include "poop_test.h"

#include <stdbool.h>
#include <stddef.h>

static void expect(const char *text, const char *program, long parent) {
	struct poop_proc_stat stat = {"", -1};
	assert_true(poop_proc_stat_parse(text, &stat));
	assert_string_equal(stat.program, program);
	assert_int_equal(stat.parent, parent);
}

POOP_TEST(proc_stat, normal, tells_the_name_and_the_parent) {
	expect("4242 (poopterm) S 1717 4242 4242 0 -1 4194304 5", "poopterm", 1717);
	expect("1 (systemd) S 0 1 1 0 -1", "systemd", 0);
}

// Every program can choose its name.
POOP_TEST(proc_stat, edge, a_name_can_look_like_the_rest) {
	expect("7 (a) S 1 (b) R 12 7 7 0", "a) S 1 (b", 12);
	expect("7 (a b\n) S 12 7", "a b\n", 12);
	expect("7 () S 12 7", "", 12);
	expect("7 (fifteen letters) S 12 7", "fifteen letters", 12);
}

POOP_TEST(proc_stat, failure, refuses_anything_else) {
	expect("7 (a) S 12 7", "a", 12);
	static const char *const wrong[] = {
		"",
		"7",
		"7 (a",
		"7 a) S 12 7",
		"7 )a( S 12 7",
		"7 (a)",
		"7 (a) S",
		"7 (a) S ",
		"7 (a) S 12", // may go on
		"7 (a) S x 7",
		"7 (a) S -1 7",
		"7 (a) S 99999999999999999999 7",
		"7 (sixteen letters!) S 12 7",
		"7 (a)S 12 7",
	};
	for (size_t i = 0; i < sizeof(wrong) / sizeof(wrong[0]); i++) {
		struct poop_proc_stat stat = {"", 0};
		assert_false(poop_proc_stat_parse(wrong[i], &stat));
	}
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(proc_stat, normal, tells_the_name_and_the_parent),
		POOP_CASE(proc_stat, edge, a_name_can_look_like_the_rest),
		POOP_CASE(proc_stat, failure, refuses_anything_else),
	};
	return POOP_RUN(cases);
}

#include "poopwm/core/unit_name.h"

#include "poop_test.h"

#include <stddef.h>
#include <string.h>

static void expect_name(const char *program, const char *expected) {
	char name[POOP_UNIT_NAME_SIZE];
	poop_unit_name(program, 4711, 3, name);
	assert_string_equal(name, expected);
}

POOP_TEST(unit_name, normal, names_the_program) {
	expect_name("foot", "app-poopwm-foot@4711x3.service");
	expect_name(
		"/usr/bin/org.kde.kate", "app-poopwm-org.kde.kate@4711x3.service");
}

// A "-" would divide the name, and systemd refuses most other characters.
POOP_TEST(unit_name, edge, escapes_what_has_a_meaning) {
	expect_name("a-b+c d", "app-poopwm-a\\x2db\\x2bc\\x20d@4711x3.service");
	expect_name("k\xc3\xa4se", "app-poopwm-k\\xc3\\xa4se@4711x3.service");
	expect_name("x@y\\z", "app-poopwm-x\\x40y\\x5cz@4711x3.service");
}

POOP_TEST(unit_name, normal, names_the_slice_of_a_session) {
	char name[POOP_UNIT_NAME_SIZE];
	poop_unit_slice_name(4711, name);
	assert_string_equal(name, "app-poopwm-4711.slice");
}

// The program is what gets shorter, never the part that makes it unique.
POOP_TEST(unit_name, failure, a_long_name_still_fits) {
	char program[300];
	memset(program, 'a', sizeof(program));
	program[sizeof(program) - 1] = '\0';
	static const char end[] = "@4711x3.service";
	for (size_t dash = 200; dash < 240; dash++) {
		program[dash] = '-';
		char name[POOP_UNIT_NAME_SIZE];
		poop_unit_name(program, 4711, 3, name);
		size_t length = strlen(name);
		assert_int_in_range(length, 200, POOP_UNIT_NAME_SIZE - 1);
		assert_string_equal(name + length - strlen(end), end);
		// No half of an escape.
		const char *escape = strchr(name, '\\');
		if (escape != NULL)
			assert_memory_equal(escape, "\\x2d", 4);
		program[dash] = 'a';
	}
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(unit_name, normal, names_the_program),
		POOP_CASE(unit_name, normal, names_the_slice_of_a_session),
		POOP_CASE(unit_name, edge, escapes_what_has_a_meaning),
		POOP_CASE(unit_name, failure, a_long_name_still_fits),
	};
	return POOP_RUN(cases);
}

#include "poopwm/core/bus_choice.h"

#include "poop_test.h"

#include <stdbool.h>
#include <string.h>

POOP_TEST(bus_choose, normal, keeps_the_inherited_address) {
	const char *address = "unix:path=/run/user/1000/bus";
	assert_int_equal(poop_bus_choose(address, true), POOP_BUS_USE_ADDRESS);
}

POOP_TEST(bus_choose, edge, finds_the_usual_socket) {
	assert_int_equal(poop_bus_choose(NULL, true), POOP_BUS_USE_SOCKET);
	assert_int_equal(poop_bus_choose("", true), POOP_BUS_USE_SOCKET);
}

POOP_TEST(bus_choose, failure, starts_one_if_there_is_none) {
	assert_int_equal(poop_bus_choose(NULL, false), POOP_BUS_START_OWN);
	assert_int_equal(poop_bus_choose("", false), POOP_BUS_START_OWN);
	// Not ours to replace, even if it is broken.
	assert_int_equal(poop_bus_choose("x", false), POOP_BUS_USE_ADDRESS);
}

POOP_TEST(bus_address, normal, names_a_socket) {
	char text[64];
	assert_true(
		poop_bus_format_address("/run/user/1000/bus", text, sizeof(text)));
	assert_string_equal(text, "unix:path=/run/user/1000/bus");
}

// Commas, semicolons and more have a meaning in addresses.
POOP_TEST(bus_address, edge, escapes_what_has_a_meaning) {
	char text[64];
	assert_true(poop_bus_format_address(
		"/a,b;c=d%\xc3\xa9/-_.*Z9", text, sizeof(text)));
	assert_string_equal(text, "unix:path=/a%2cb%3bc%3dd%25%c3%a9/-_.%2aZ9");
}

POOP_TEST(bus_address, failure, does_not_cut_it_off) {
	const char *whole = "unix:path=/a%20b";
	char text[17];
	assert_int_equal(strlen(whole), sizeof(text) - 1);
	assert_true(poop_bus_format_address("/a b", text, sizeof(text)));
	assert_string_equal(text, whole);
	for (size_t size = 0; size < sizeof(text); size++) {
		memset(text, 'x', sizeof(text));
		assert_false(poop_bus_format_address("/a b", text, size));
		assert_int_equal(text[size], 'x');
	}
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(bus_choose, normal, keeps_the_inherited_address),
		POOP_CASE(bus_choose, edge, finds_the_usual_socket),
		POOP_CASE(bus_choose, failure, starts_one_if_there_is_none),
		POOP_CASE(bus_address, normal, names_a_socket),
		POOP_CASE(bus_address, edge, escapes_what_has_a_meaning),
		POOP_CASE(bus_address, failure, does_not_cut_it_off),
	};
	return POOP_RUN(cases);
}

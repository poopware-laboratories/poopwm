#include "poopwm/core/environment.h"

#include "poop_test.h"

#include "poopwm/core/announce.h"
#include "poopwm/core/error.h"

#include <stddef.h>
#include <stdlib.h>

static const struct poop_announcement usual = {
	.set = {{"WAYLAND_DISPLAY", "wayland-0"}, {"XDG_SESSION_TYPE", "wayland"}},
	.set_count = 2,
	.unset = {"DISPLAY"},
	.unset_count = 1,
};

// expected ends with NULL.
static void expect_environment(char *const *base,
	const struct poop_announcement *changes, const char *const *expected) {
	char **result = NULL;
	assert_int_equal(poop_environment_create(base, changes, &result), POOP_OK);
	assert_non_null(result);
	size_t i = 0;
	for (; expected[i] != NULL && result[i] != NULL; i++)
		assert_string_equal(result[i], expected[i]);
	assert_null(expected[i]);
	assert_null(result[i]);
	free((void *)result);
}

POOP_TEST(environment, normal, names_our_display) {
	char home[] = "HOME=/home/a";
	char outer[] = "WAYLAND_DISPLAY=wayland-1";
	char x11[] = "DISPLAY=:0";
	char path[] = "PATH=/bin";
	char *base[] = {home, outer, x11, path, NULL};
	static const char *const expected[] = {"HOME=/home/a", "PATH=/bin",
		"WAYLAND_DISPLAY=wayland-0", "XDG_SESSION_TYPE=wayland", NULL};
	expect_environment(base, &usual, expected);
}

POOP_TEST(environment, edge, compares_whole_names) {
	char longer[] = "DISPLAY_SCALE=2";
	char shorter[] = "DISP=1";
	char empty[] = "DISPLAY=";
	char value[] = "X=DISPLAY=:0";
	char *base[] = {longer, shorter, empty, value, NULL};
	static const char *const expected[] = {"DISPLAY_SCALE=2", "DISP=1",
		"X=DISPLAY=:0", "WAYLAND_DISPLAY=wayland-0", "XDG_SESSION_TYPE=wayland",
		NULL};
	expect_environment(base, &usual, expected);
}

POOP_TEST(environment, failure, copes_with_nothing_and_nonsense) {
	const struct poop_announcement none = {.set_count = 0};
	char nonsense[] = "DISPLAY";
	char *odd[] = {nonsense, NULL};
	static const char *const kept[] = {"DISPLAY", NULL};
	expect_environment(odd, &none, kept);
	char *empty[] = {NULL};
	static const char *const nothing[] = {NULL};
	expect_environment(empty, &none, nothing);
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(environment, normal, names_our_display),
		POOP_CASE(environment, edge, compares_whole_names),
		POOP_CASE(environment, failure, copes_with_nothing_and_nonsense),
	};
	return POOP_RUN(cases);
}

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

// Both lists end with NULL.
static void expect_reduced(char **environment, const char *const *expected) {
	poop_environment_reduce_for_unit(environment);
	size_t i = 0;
	for (; expected[i] != NULL && environment[i] != NULL; i++)
		assert_string_equal(environment[i], expected[i]);
	assert_null(expected[i]);
	assert_null(environment[i]);
}

POOP_TEST(environment, normal, a_unit_gets_nothing_about_our_process) {
	char editor[] = "EDITOR=vi";
	char invocation[] = "INVOCATION_ID=1";
	char journal[] = "JOURNAL_STREAM=8:1";
	char sockets[] = "LISTEN_FDS=1";
	char folder[] = "PWD=/tmp";
	char path[] = "PATH=/home/a/bin:/bin";
	char *list[] = {invocation, editor, journal, sockets, folder, path, NULL};
	static const char *const expected[] = {
		"EDITOR=vi", "PATH=/home/a/bin:/bin", NULL};
	expect_reduced(list, expected);
}

POOP_TEST(environment, edge, a_unit_gets_text_in_any_language) {
	char two[] = "A=\xc3\xa4";
	char three[] = "B=\xe2\x82\xac";
	char four[] = "C=\xf0\x9f\x98\x80\n\t";
	char empty[] = "_9=";
	char again[] = "A=2"; // getenv() finds the first one, too
	char longer[] = "AA=PWD=";
	char *list[] = {two, three, four, empty, again, longer, NULL};
	static const char *const expected[] = {"A=\xc3\xa4", "B=\xe2\x82\xac",
		"C=\xf0\x9f\x98\x80\n\t", "_9=", "AA=PWD=", NULL};
	expect_reduced(list, expected);
}

// Shells export functions under such names, for example.
POOP_TEST(environment, failure, a_unit_gets_nothing_that_systemd_refuses) {
	char names[][16] = {"BASH_FUNC_x%%=1", "9A=1", "=1", "NOTHING", "A-B=1"};
	for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
		char good[] = "GOOD=1";
		char *list[] = {names[i], good, NULL};
		static const char *const expected[] = {"GOOD=1", NULL};
		expect_reduced(list, expected);
	}
	// Alone, cut off, too long, a surrogate, too large, and no character.
	char values[][8] = {"A=\xff", "A=\x80", "A=\xe2\x82", "A=\xc0\xaf",
		"A=\xe0\x80\xaf", "A=\xed\xa0\x80", "A=\xf4\x90\x80\x80",
		"A=\xef\xbf\xbf", "A=\xef\xb7\x90"};
	for (size_t i = 0; i < sizeof(values) / sizeof(values[0]); i++) {
		char *list[] = {values[i], NULL};
		static const char *const expected[] = {NULL};
		expect_reduced(list, expected);
	}
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(environment, normal, names_our_display),
		POOP_CASE(environment, edge, compares_whole_names),
		POOP_CASE(environment, failure, copes_with_nothing_and_nonsense),
		POOP_CASE(environment, normal, a_unit_gets_nothing_about_our_process),
		POOP_CASE(environment, edge, a_unit_gets_text_in_any_language),
		POOP_CASE(
			environment, failure, a_unit_gets_nothing_that_systemd_refuses),
	};
	return POOP_RUN(cases);
}

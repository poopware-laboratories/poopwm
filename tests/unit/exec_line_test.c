#include "poopwm/core/exec_line.h"

#include "poop_test.h"

#include "poopwm/core/desktop_entry.h"
#include "poopwm/core/error.h"

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static enum poop_error split(const char *line, char ***argv) {
	char name[] = "The App";
	char icon[] = "app-icon";
	char exec[256];
	assert_true(strlen(line) < sizeof(exec));
	(void)snprintf(exec, sizeof(exec), "%s", line);
	const struct poop_desktop_entry entry = {
		.name = name, .icon = icon, .exec = exec};
	return poop_exec_line_split(&entry, "/etc/a b.desktop", argv);
}

// expected ends with NULL.
static void expect_split(const char *line, const char *const *expected) {
	char **argv = NULL;
	assert_int_equal(split(line, &argv), POOP_OK);
	assert_non_null(argv);
	size_t i = 0;
	for (; expected[i] != NULL && argv[i] != NULL; i++)
		assert_string_equal(argv[i], expected[i]);
	assert_null(expected[i]);
	assert_null(argv[i]);
	free((void *)argv);
}

#define EXPECT_SPLIT(line, ...) \
	expect_split(line, (const char *const[]){__VA_ARGS__, NULL})

static void expect_refused(const char *line) {
	char **argv = NULL;
	assert_int_equal(split(line, &argv), POOP_ERR_DESKTOP_ENTRY);
	assert_null(argv);
}

POOP_TEST(exec_line, normal, splits_at_spaces_outside_quotes) {
	EXPECT_SPLIT("foo", "foo");
	EXPECT_SPLIT("foo \"a b\" c", "foo", "a b", "c");
	EXPECT_SPLIT("  foo \t  bar  ", "foo", "bar");
}

POOP_TEST(exec_line, normal, fills_in_field_codes) {
	EXPECT_SPLIT("foo %i --name %c --file=%k 100%%", "foo", "--icon",
		"app-icon", "--name", "The App", "--file=/etc/a b.desktop", "100%");
}

POOP_TEST(exec_line, edge, resolves_escapes_in_quotes) {
	EXPECT_SPLIT(
		"foo \"\\$x \\\"y\\\" \\\\ \\` \\n\"", "foo", "$x \"y\" \\ ` \\n");
}

POOP_TEST(exec_line, edge, reads_what_shells_would) {
	EXPECT_SPLIT("sh -c 'echo \"$1\" \\n'", "sh", "-c", "echo \"$1\" \\n");
	EXPECT_SPLIT("foo --a=\"b c\"d e\\ f", "foo", "--a=b cd", "e f");
	EXPECT_SPLIT("foo \"\" '' end", "foo", "", "", "end");
}

POOP_TEST(exec_line, edge, runs_no_shell) {
	EXPECT_SPLIT("foo ; rm $(x) `y` | z && $HOME *", "foo", ";", "rm", "$(x)",
		"`y`", "|", "z", "&&", "$HOME", "*");
}

POOP_TEST(exec_line, edge, opens_no_files) {
	EXPECT_SPLIT("foo %f %F %u %U %d %D %n %N %v %m end", "foo", "end");
	EXPECT_SPLIT("foo --open=%U \"%f\"", "foo", "--open=", "");
}

POOP_TEST(exec_line, edge, leaves_out_what_the_entry_lacks) {
	char exec[] = "foo %i %c %k";
	const struct poop_desktop_entry entry = {.exec = exec};
	char **argv = NULL;
	assert_int_equal(poop_exec_line_split(&entry, "f", &argv), POOP_OK);
	assert_string_equal(argv[0], "foo");
	assert_string_equal(argv[1], "f");
	assert_null(argv[2]);
	free((void *)argv);
}

POOP_TEST(exec_line, failure, refuses_what_makes_no_sense) {
	static const char *const lines[] = {"", "   ", "\"\" a", "foo \"a",
		"foo 'a", "foo \"a\\\"", "foo a\\", "foo %", "foo %z", "foo a%ib",
		"%f"};
	for (size_t i = 0; i < sizeof(lines) / sizeof(lines[0]); i++)
		expect_refused(lines[i]);
	const struct poop_desktop_entry entry = {.exec = NULL};
	char **argv = NULL;
	assert_int_equal(
		poop_exec_line_split(&entry, "f", &argv), POOP_ERR_DESKTOP_ENTRY);
}

// Every code can repeat the longest name, so a small file could ask for a lot.
POOP_TEST(exec_line, failure, refuses_to_grow_without_limit) {
	enum { LENGTH = 32 * 1024 };
	char *name = malloc(LENGTH);
	char *exec = malloc(LENGTH);
	assert_non_null(name);
	assert_non_null(exec);
	memset(name, 'n', LENGTH);
	name[LENGTH - 1] = '\0';
	for (size_t i = 0; i < LENGTH; i++)
		exec[i] = i % 2 == 0 ? '%' : 'c';
	exec[LENGTH - 2] = '\0';
	const struct poop_desktop_entry entry = {.name = name, .exec = exec};
	char **argv = NULL;
	assert_int_equal(
		poop_exec_line_split(&entry, "f", &argv), POOP_ERR_DESKTOP_ENTRY);
	assert_null(argv);
	free(name);
	free(exec);
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(exec_line, normal, splits_at_spaces_outside_quotes),
		POOP_CASE(exec_line, normal, fills_in_field_codes),
		POOP_CASE(exec_line, edge, resolves_escapes_in_quotes),
		POOP_CASE(exec_line, edge, reads_what_shells_would),
		POOP_CASE(exec_line, edge, runs_no_shell),
		POOP_CASE(exec_line, edge, opens_no_files),
		POOP_CASE(exec_line, edge, leaves_out_what_the_entry_lacks),
		POOP_CASE(exec_line, failure, refuses_what_makes_no_sense),
		POOP_CASE(exec_line, failure, refuses_to_grow_without_limit),
	};
	return POOP_RUN(cases);
}

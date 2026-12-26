#include "poopwm/core/options.h"

#include "poop_test.h"

#include <stdbool.h>
#include <stddef.h>

enum { MAX_ARGS = 8 };

struct command_line {
	int argc;
	char *argv[MAX_ARGS + 2];
};

// Puts a program name before a NULL-terminated list of arguments.
static struct command_line command_line(const char *const *arguments) {
	struct command_line line = {.argc = 1, .argv = {(char *)"program"}};
	for (; arguments[line.argc - 1] != NULL; line.argc++) {
		assert_true(line.argc <= MAX_ARGS);
		line.argv[line.argc] = (char *)arguments[line.argc - 1];
	}
	return line;
}

static bool parse(const char *const *arguments, struct poop_options *options,
	const char **bad) {
	struct command_line line = command_line(arguments);
	return poop_options_parse(line.argc, line.argv, options, bad);
}

static bool parse_session(const char *const *arguments,
	struct poop_session_options *options, const char **bad) {
	struct command_line line = command_line(arguments);
	return poop_session_options_parse(line.argc, line.argv, options, bad);
}

static bool parse_x11(const char *const *arguments,
	struct poop_x11_options *options, const char **bad) {
	struct command_line line = command_line(arguments);
	return poop_x11_options_parse(line.argc, line.argv, options, bad);
}

POOP_TEST(options_parse, normal, reads_every_option) {
	struct poop_options options;
	const char *bad = NULL;
	static const char *const none[] = {NULL};
	assert_true(parse(none, &options, &bad));
	assert_false(options.version);
	assert_false(options.safe);
	assert_int_equal(options.socket_fd, -1);
	assert_int_equal(options.ready_fd, -1);

	static const char *const all[] = {
		"--version", "--safe", "--socket-fd", "5", "--ready-fd", "6", NULL};
	assert_true(parse(all, &options, &bad));
	assert_true(options.version);
	assert_true(options.safe);
	assert_int_equal(options.socket_fd, 5);
	assert_int_equal(options.ready_fd, 6);
}

POOP_TEST(options_parse, edge, last_value_wins) {
	struct poop_options options;
	const char *bad = NULL;
	static const char *const twice[] = {
		"--socket-fd", "5", "--socket-fd", "3", NULL};
	assert_true(parse(twice, &options, &bad));
	assert_int_equal(options.socket_fd, 3);
	assert_int_equal(options.ready_fd, -1);
}

POOP_TEST(options_parse, failure, names_the_bad_argument) {
	// The last argument is the bad one.
	static const char *const cases[][3] = {
		{"--nope", NULL},
		{"wayland-1", NULL},
		{"", NULL},
		{"--socket-fd", NULL},
		{"--safe", "--ready-fd", NULL},
		{"--socket-fd", "2", NULL},
		{"--socket-fd", "-1", NULL},
		{"--socket-fd", "5x", NULL},
		{"--socket-fd", " 5", NULL},
		{"--socket-fd", "", NULL},
		{"--ready-fd", "99999999999", NULL},
		{"--ready-fd", "99999999999999999999999", NULL},
	};
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		const char *last = cases[i][1] != NULL ? cases[i][1] : cases[i][0];
		struct poop_options options;
		const char *bad = NULL;
		assert_false(parse(cases[i], &options, &bad));
		assert_ptr_equal(bad, last);
	}
}

// Whichever is closed first would take the other one with it.
POOP_TEST(options_parse, normal, reads_the_parent_descriptor) {
	struct poop_options options;
	const char *bad = NULL;
	static const char *const none[] = {NULL};
	assert_true(parse(none, &options, &bad));
	assert_int_equal(options.parent_fd, -1);
	static const char *const given[] = {"--parent-fd", "7", NULL};
	assert_true(parse(given, &options, &bad));
	assert_int_equal(options.parent_fd, 7);
}

POOP_TEST(options_parse, failure, parent_descriptor_is_checked_too) {
	struct poop_options options;
	const char *bad = NULL;
	static const char *const stdio[] = {"--parent-fd", "2", NULL};
	assert_false(parse(stdio, &options, &bad));
	assert_ptr_equal(bad, stdio[1]);
	static const char *const like_ready[] = {
		"--ready-fd", "5", "--parent-fd", "5", NULL};
	assert_false(parse(like_ready, &options, &bad));
	assert_ptr_equal(bad, like_ready[3]);
	static const char *const like_socket[] = {
		"--parent-fd", "5", "--socket-fd", "5", NULL};
	assert_false(parse(like_socket, &options, &bad));
	assert_ptr_equal(bad, like_socket[3]);
}

POOP_TEST(options_parse, normal, reads_the_launch_descriptor) {
	struct poop_options options;
	const char *bad = NULL;
	static const char *const none[] = {NULL};
	assert_true(parse(none, &options, &bad));
	assert_int_equal(options.launch_fd, -1);
	static const char *const given[] = {"--launch-fd", "8", NULL};
	assert_true(parse(given, &options, &bad));
	assert_int_equal(options.launch_fd, 8);
}

POOP_TEST(options_parse, failure, launch_descriptor_is_checked_too) {
	struct poop_options options;
	const char *bad = NULL;
	static const char *const others[] = {
		"--socket-fd", "--ready-fd", "--parent-fd"};
	for (size_t i = 0; i < sizeof(others) / sizeof(others[0]); i++) {
		const char *const given[] = {"--launch-fd", "5", others[i], "5", NULL};
		assert_false(parse(given, &options, &bad));
		assert_ptr_equal(bad, given[3]);
	}
	static const char *const stdio[] = {"--launch-fd", "1", NULL};
	assert_false(parse(stdio, &options, &bad));
	assert_ptr_equal(bad, stdio[1]);
}

POOP_TEST(options_parse, failure, one_descriptor_cannot_do_both) {
	struct poop_options options;
	const char *bad = NULL;
	static const char *const same[] = {
		"--ready-fd", "5", "--socket-fd", "5", "--safe", NULL};
	assert_false(parse(same, &options, &bad));
	assert_ptr_equal(bad, same[3]);
	static const char *const corrected[] = {
		"--ready-fd", "5", "--socket-fd", "5", "--socket-fd", "6", NULL};
	assert_true(parse(corrected, &options, &bad));
	assert_int_equal(options.socket_fd, 6);
}

POOP_TEST(session_options, normal, reads_every_option) {
	struct poop_session_options options;
	const char *bad = NULL;
	static const char *const none[] = {NULL};
	assert_true(parse_session(none, &options, &bad));
	assert_false(options.version);
	assert_null(options.compositor);
	assert_int_equal(options.ready_timeout_s, 30);

	static const char *const all[] = {"--version", "--compositor",
		"build/debug/src/poopwm", "--ready-timeout", "5", NULL};
	assert_true(parse_session(all, &options, &bad));
	assert_true(options.version);
	assert_string_equal(options.compositor, "build/debug/src/poopwm");
	assert_int_equal(options.ready_timeout_s, 5);
}

POOP_TEST(session_options, edge, timeout_is_between_a_second_and_an_hour) {
	struct poop_session_options options;
	const char *bad = NULL;
	static const char *const shortest[] = {"--ready-timeout", "1", NULL};
	assert_true(parse_session(shortest, &options, &bad));
	assert_int_equal(options.ready_timeout_s, 1);
	static const char *const longest[] = {"--ready-timeout", "3600", NULL};
	assert_true(parse_session(longest, &options, &bad));
	assert_int_equal(options.ready_timeout_s, 3600);
	static const char *const too_long[] = {"--ready-timeout", "3601", NULL};
	assert_false(parse_session(too_long, &options, &bad));
	assert_string_equal(bad, "3601");
}

POOP_TEST(session_options, failure, names_the_bad_argument) {
	// The last argument is the bad one.
	static const char *const cases[][3] = {
		{"--safe", NULL},
		{"--compositor", NULL},
		{"--compositor", "poopwm", NULL},
		{"--compositor", "", NULL},
		{"--ready-timeout", NULL},
		{"--ready-timeout", "0", NULL},
		{"--ready-timeout", "-1", NULL},
		{"--ready-timeout", "5s", NULL},
	};
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		const char *last = cases[i][1] != NULL ? cases[i][1] : cases[i][0];
		struct poop_session_options options;
		const char *bad = NULL;
		assert_false(parse_session(cases[i], &options, &bad));
		assert_ptr_equal(bad, last);
	}
}

POOP_TEST(session_check_command, normal, comes_first) {
	struct poop_session_options options;
	const char *bad = NULL;
	static const char *const none[] = {NULL};
	assert_true(parse_session(none, &options, &bad));
	assert_false(options.check);
	static const char *const alone[] = {"check", NULL};
	assert_true(parse_session(alone, &options, &bad));
	assert_true(options.check);
}

// So that somebody can check a build that is not installed.
POOP_TEST(session_check_command, edge, takes_options) {
	struct poop_session_options options;
	const char *bad = NULL;
	static const char *const other[] = {
		"check", "--compositor", "build/debug/src/poopwm", NULL};
	assert_true(parse_session(other, &options, &bad));
	assert_true(options.check);
	assert_string_equal(options.compositor, "build/debug/src/poopwm");
}

// A slip must not start a session, or check something else than was meant.
POOP_TEST(session_check_command, failure, is_not_guessed) {
	static const char *const cases[][3] = {
		{"check", "check", NULL},
		{"--version", "check", NULL},
		{"check", "--check", NULL},
		{"check", "", NULL},
	};
	struct poop_session_options options;
	const char *bad = NULL;
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		assert_false(parse_session(cases[i], &options, &bad));
		assert_ptr_equal(bad, cases[i][1]);
	}
}

POOP_TEST(x11_options, normal, reads_every_option) {
	struct poop_x11_options options;
	const char *bad = NULL;
	static const char *const none[] = {NULL};
	assert_true(parse_x11(none, &options, &bad));
	assert_false(options.version);
	assert_int_equal(options.listen_fd, -1);
	assert_null(options.display);

	static const char *const all[] = {
		"--version", "--listen-fd", "5", "--display", ":1", NULL};
	assert_true(parse_x11(all, &options, &bad));
	assert_true(options.version);
	assert_int_equal(options.listen_fd, 5);
	assert_string_equal(options.display, ":1");
}

POOP_TEST(x11_options, edge, a_display_is_a_number) {
	struct poop_x11_options options;
	const char *bad = NULL;
	static const char *const first[] = {"--display", ":0", NULL};
	assert_true(parse_x11(first, &options, &bad));
	assert_string_equal(options.display, ":0");
	static const char *const screen[] = {"--display", ":0.0", NULL};
	assert_false(parse_x11(screen, &options, &bad));
	assert_string_equal(bad, ":0.0");
	static const char *const host[] = {"--display", "host:0", NULL};
	assert_false(parse_x11(host, &options, &bad));
	assert_string_equal(bad, "host:0");
}

POOP_TEST(x11_options, failure, names_the_bad_argument) {
	// The last argument is the bad one.
	static const char *const cases[][3] = {
		{"--safe", NULL},
		{"--listen-fd", NULL},
		{"--listen-fd", "2", NULL},
		{"--listen-fd", ":0", NULL},
		{"--display", NULL},
		{"--display", "", NULL},
		{"--display", ":", NULL},
		{"--display", "0", NULL},
	};
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		const char *last = cases[i][1] != NULL ? cases[i][1] : cases[i][0];
		struct poop_x11_options options;
		const char *bad = NULL;
		assert_false(parse_x11(cases[i], &options, &bad));
		assert_ptr_equal(bad, last);
	}
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(options_parse, normal, reads_every_option),
		POOP_CASE(options_parse, edge, last_value_wins),
		POOP_CASE(options_parse, failure, names_the_bad_argument),
		POOP_CASE(options_parse, normal, reads_the_launch_descriptor),
		POOP_CASE(options_parse, failure, launch_descriptor_is_checked_too),
		POOP_CASE(options_parse, failure, one_descriptor_cannot_do_both),
		POOP_CASE(options_parse, normal, reads_the_parent_descriptor),
		POOP_CASE(options_parse, failure, parent_descriptor_is_checked_too),
		POOP_CASE(session_options, normal, reads_every_option),
		POOP_CASE(
			session_options, edge, timeout_is_between_a_second_and_an_hour),
		POOP_CASE(session_options, failure, names_the_bad_argument),
		POOP_CASE(x11_options, normal, reads_every_option),
		POOP_CASE(x11_options, edge, a_display_is_a_number),
		POOP_CASE(x11_options, failure, names_the_bad_argument),
		POOP_CASE(session_check_command, normal, comes_first),
		POOP_CASE(session_check_command, edge, takes_options),
		POOP_CASE(session_check_command, failure, is_not_guessed),
	};
	return POOP_RUN(cases);
}

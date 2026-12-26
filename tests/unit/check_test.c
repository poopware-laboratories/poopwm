#include "poopwm/core/check.h"

#include "poop_test.h"

#include "poopwm/core/error.h"

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

// A system on which everything works.
static const struct poop_check_facts complete = {
	.runtime_dir = POOP_OK,
	.has_compositor = true,
	.has_screen = true,
	.bus = POOP_CHECK_HAS_BUS,
	.systemd = POOP_CHECK_HAS_UNITS,
	.priority = POOP_CHECK_OWN_LIMIT,
	.has_terminal = true,
	.x11 = POOP_CHECK_HAS_X11,
};

static struct poop_check_line find(
	const struct poop_check_facts *facts, const char *subject) {
	struct poop_check_line lines[POOP_CHECK_LINES];
	(void)poop_check_describe(facts, lines);
	for (size_t i = 0; i < POOP_CHECK_LINES; i++)
		if (strcmp(lines[i].subject, subject) == 0)
			return lines[i];
	fail_msg("there is no line about: %s", subject);
	return lines[0];
}

static void expect(const struct poop_check_facts *facts, const char *subject,
	enum poop_check_level level, const char *part) {
	struct poop_check_line line = find(facts, subject);
	assert_int_equal(line.level, level);
	if (strstr(line.text, part) == NULL)
		fail_msg("\"%s\" is missing in: %s", part, line.text);
}

POOP_TEST(session_check, normal, a_complete_system_has_no_gaps) {
	struct poop_check_line lines[POOP_CHECK_LINES];
	assert_true(poop_check_describe(&complete, lines));
	for (size_t i = 0; i < POOP_CHECK_LINES; i++) {
		assert_int_equal(lines[i].level, POOP_CHECK_GOOD);
		assert_true(lines[i].subject[0] != '\0');
		assert_true(lines[i].text[0] != '\0');
	}
}

POOP_TEST(session_check, normal, a_gap_says_what_it_means) {
	struct poop_check_facts facts = complete;
	facts.bus = POOP_CHECK_NO_BUS;
	facts.systemd = POOP_CHECK_NO_UNITS;
	facts.priority = POOP_CHECK_NO_PRIORITY;
	facts.has_terminal = false;
	expect(&facts, "Message bus", POOP_CHECK_GAP, "dbus-daemon");
	expect(&facts, "Autostart", POOP_CHECK_GAP, "poopwm-session.target");
	expect(&facts, "Priority", POOP_CHECK_GAP, "delay");
	expect(&facts, "Terminal", POOP_CHECK_GAP, "Super+Return");
	struct poop_check_line lines[POOP_CHECK_LINES];
	assert_true(poop_check_describe(&facts, lines));
}

// Naming a wrong cause would send people looking in the wrong place.
POOP_TEST(session_check, failure, tells_silent_from_missing) {
	struct poop_check_facts facts = complete;
	facts.bus = POOP_CHECK_DEAD_BUS;
	facts.systemd = POOP_CHECK_SILENT_SYSTEMD;
	expect(&facts, "Message bus", POOP_CHECK_GAP, "DBUS_SESSION_BUS_ADDRESS");
	expect(&facts, "Autostart", POOP_CHECK_GAP, "does not answer");
	assert_null(strstr(find(&facts, "Message bus").text, "installed"));
	assert_null(strstr(find(&facts, "Autostart").text, "install"));
}

// These are other ways that work, so nobody has to do anything.
POOP_TEST(session_check, edge, a_substitute_is_no_gap) {
	struct poop_check_facts facts = complete;
	facts.bus = POOP_CHECK_CAN_START_BUS;
	facts.systemd = POOP_CHECK_NO_SYSTEMD;
	facts.priority = POOP_CHECK_RTKIT;
	expect(&facts, "Message bus", POOP_CHECK_GOOD, "starts one");
	expect(&facts, "Autostart", POOP_CHECK_GOOD, "itself");
	expect(&facts, "Priority", POOP_CHECK_GOOD, "rtkit");
}

// Autostart apps don't run a second time, no matter who would start them.
POOP_TEST(session_check, edge, another_session_keeps_its_programs) {
	struct poop_check_facts facts = complete;
	facts.has_neighbor = true;
	expect(&facts, "Other sessions", POOP_CHECK_GAP, "open there");
	expect(&facts, "Autostart", POOP_CHECK_GAP, "other session");
	facts.systemd = POOP_CHECK_NO_SYSTEMD;
	expect(&facts, "Autostart", POOP_CHECK_GAP, "other session");
}

// That is meant for trying things out, and works.
POOP_TEST(session_check, edge, a_window_is_a_screen_too) {
	struct poop_check_facts facts = complete;
	facts.inside_another = true;
	expect(&facts, "Screen", POOP_CHECK_GOOD, "window");
	expect(&facts, "Autostart", POOP_CHECK_GAP, "other session");
	facts.inside_another = false;
	assert_null(strstr(find(&facts, "Screen").text, "window"));
}

POOP_TEST(x11_check, normal, says_when_xwayland_runs) {
	struct poop_check_line line = find(&complete, "X11 apps");
	assert_int_equal(line.level, POOP_CHECK_GOOD);
	assert_non_null(strstr(line.text, "when one needs it"));
}

POOP_TEST(x11_check, edge, is_never_fatal) {
	struct poop_check_facts facts = complete;
	facts.x11 = POOP_CHECK_NO_XWAYLAND;
	struct poop_check_line lines[POOP_CHECK_LINES];
	assert_true(poop_check_describe(&facts, lines));
	expect(&facts, "X11 apps", POOP_CHECK_GAP, "don't start");
}

// Each is installed in another way.
POOP_TEST(x11_check, failure, names_the_missing_program) {
	struct poop_check_facts facts = complete;
	facts.x11 = POOP_CHECK_NO_XWAYLAND;
	expect(&facts, "X11 apps", POOP_CHECK_GAP, "Xwayland is not installed");
	facts.x11 = POOP_CHECK_NO_X11_HELPER;
	expect(&facts, "X11 apps", POOP_CHECK_GAP, "'make install'");
	assert_null(strstr(find(&facts, "X11 apps").text, "Xwayland"));
}

POOP_TEST(session_check, failure, names_all_that_prevents_a_session) {
	struct poop_check_facts facts = complete;
	facts.runtime_dir = POOP_ERR_RUNTIME_DIR_MODE;
	facts.has_compositor = false;
	facts.has_screen = false;
	expect(&facts, "Runtime directory", POOP_CHECK_FATAL, "0700");
	expect(&facts, "Compositor", POOP_CHECK_FATAL, "poopwm");
	expect(&facts, "Screen", POOP_CHECK_FATAL, "TTY");
}

POOP_TEST(session_check, failure, each_of_them_is_enough) {
	struct poop_check_line lines[POOP_CHECK_LINES];
	struct poop_check_facts facts = complete;
	assert_true(poop_check_describe(&facts, lines));
	facts.runtime_dir = POOP_ERR_RUNTIME_DIR_UNSET;
	assert_false(poop_check_describe(&facts, lines));
	facts = complete;
	facts.has_compositor = false;
	assert_false(poop_check_describe(&facts, lines));
	facts = complete;
	facts.has_screen = false;
	assert_false(poop_check_describe(&facts, lines));
}

POOP_TEST(session_check, edge, each_level_has_a_word_of_its_own) {
	const char *good = poop_check_level_name(POOP_CHECK_GOOD);
	const char *gap = poop_check_level_name(POOP_CHECK_GAP);
	const char *fatal = poop_check_level_name(POOP_CHECK_FATAL);
	assert_string_not_equal(good, gap);
	assert_string_not_equal(gap, fatal);
	assert_string_not_equal(good, fatal);
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(session_check, normal, a_complete_system_has_no_gaps),
		POOP_CASE(session_check, normal, a_gap_says_what_it_means),
		POOP_CASE(session_check, edge, a_substitute_is_no_gap),
		POOP_CASE(session_check, edge, another_session_keeps_its_programs),
		POOP_CASE(session_check, edge, a_window_is_a_screen_too),
		POOP_CASE(session_check, failure, names_all_that_prevents_a_session),
		POOP_CASE(session_check, failure, each_of_them_is_enough),
		POOP_CASE(session_check, failure, tells_silent_from_missing),
		POOP_CASE(session_check, edge, each_level_has_a_word_of_its_own),
		POOP_CASE(x11_check, normal, says_when_xwayland_runs),
		POOP_CASE(x11_check, edge, is_never_fatal),
		POOP_CASE(x11_check, failure, names_the_missing_program),
	};
	return POOP_RUN(cases);
}

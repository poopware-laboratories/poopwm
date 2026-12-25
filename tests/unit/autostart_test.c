#include "poopwm/core/autostart.h"

#include "poop_test.h"

#include "poopwm/core/desktop_entry.h"
#include "poopwm/core/error.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#define DESKTOP "poopwm:wlroots"

static enum poop_autostart decide_text(
	const char *text, const char *desktop, bool try_exec_found) {
	struct poop_desktop_entry *entry = NULL;
	assert_int_equal(
		poop_desktop_entry_parse(text, strlen(text), &entry), POOP_OK);
	enum poop_autostart decision =
		poop_autostart_decide(entry, desktop, try_exec_found);
	poop_desktop_entry_destroy(entry);
	return decision;
}

static enum poop_autostart decide(
	const char *keys, const char *desktop, bool try_exec_found) {
	char text[256];
	int length = snprintf(text, sizeof(text),
		"[Desktop Entry]\nType=Application\nExec=app\n%s\n", keys);
	assert_int_in_range(length, 1, sizeof(text) - 1);
	return decide_text(text, desktop, try_exec_found);
}

static void expect(enum poop_autostart expected, const char *keys) {
	assert_int_equal(decide(keys, DESKTOP, true), expected);
}

POOP_TEST(autostart, normal, runs_what_wants_to_run_here) {
	expect(POOP_AUTOSTART_RUN, "");
	expect(POOP_AUTOSTART_RUN, "OnlyShowIn=wlroots;");
	expect(POOP_AUTOSTART_RUN, "OnlyShowIn=GNOME;poopwm;");
	expect(POOP_AUTOSTART_RUN, "NotShowIn=GNOME;KDE;");
	expect(POOP_AUTOSTART_RUN, "TryExec=app\nHidden=false\nTerminal=false");
}

POOP_TEST(autostart, normal, skips_what_belongs_elsewhere) {
	expect(POOP_AUTOSTART_SKIP, "OnlyShowIn=GNOME;");
	expect(POOP_AUTOSTART_SKIP, "NotShowIn=poopwm;");
	expect(POOP_AUTOSTART_SKIP, "NotShowIn=KDE;wlroots");
	expect(POOP_AUTOSTART_SKIP, "Hidden=true");
}

POOP_TEST(autostart, edge, compares_whole_names) {
	expect(POOP_AUTOSTART_SKIP, "OnlyShowIn=poop;");
	expect(POOP_AUTOSTART_SKIP, "OnlyShowIn=poopwm2;");
	expect(POOP_AUTOSTART_SKIP, "OnlyShowIn=poopwm:wlroots;");
	expect(POOP_AUTOSTART_SKIP, "OnlyShowIn=;;");
	expect(POOP_AUTOSTART_RUN, "NotShowIn=wlroot;oopwm;");
	expect(POOP_AUTOSTART_RUN, "OnlyShowIn=wlroots");
}

// The first name of the desktop that an entry mentions decides.
POOP_TEST(autostart, edge, prefers_the_more_specific_name) {
	expect(POOP_AUTOSTART_RUN, "OnlyShowIn=poopwm;\nNotShowIn=wlroots;");
	expect(POOP_AUTOSTART_SKIP, "OnlyShowIn=wlroots;\nNotShowIn=poopwm;");
}

POOP_TEST(autostart, edge, knows_no_desktop) {
	assert_int_equal(decide("", NULL, true), POOP_AUTOSTART_RUN);
	assert_int_equal(decide("NotShowIn=a;", "", true), POOP_AUTOSTART_RUN);
	assert_int_equal(
		decide("OnlyShowIn=poopwm;", NULL, true), POOP_AUTOSTART_SKIP);
	assert_int_equal(decide("OnlyShowIn=;", ":", true), POOP_AUTOSTART_SKIP);
}

POOP_TEST(autostart, failure, needs_a_program) {
	assert_int_equal(
		decide("TryExec=gone", DESKTOP, false), POOP_AUTOSTART_SKIP);
	expect(POOP_AUTOSTART_SKIP, "Type=Link");
	// Without TryExec, there was nothing to look for.
	assert_int_equal(decide("", DESKTOP, false), POOP_AUTOSTART_RUN);
}

POOP_TEST(autostart, failure, has_no_terminal) {
	expect(POOP_AUTOSTART_NEEDS_TERMINAL, "Terminal=true");
	expect(POOP_AUTOSTART_SKIP, "Terminal=true\nHidden=true");
}

POOP_TEST(autostart, edge, an_empty_try_exec_asks_for_nothing) {
	assert_int_equal(decide("TryExec=", DESKTOP, false), POOP_AUTOSTART_RUN);
}

static void expect_bare(enum poop_autostart expected, const char *keys) {
	char text[256];
	int length = snprintf(text, sizeof(text), "[Desktop Entry]\n%s\n", keys);
	assert_int_in_range(length, 1, sizeof(text) - 1);
	assert_int_equal(decide_text(text, DESKTOP, true), expected);
}

// Most of them are mistakes that the author wants to know about.
POOP_TEST(autostart, failure, says_what_is_missing) {
	expect_bare(POOP_AUTOSTART_LACKS_TYPE, "Exec=app");
	expect_bare(POOP_AUTOSTART_LACKS_TYPE, "Typ=Application\nExec=app");
	expect_bare(POOP_AUTOSTART_LACKS_EXEC, "Type=Application\nExce=app");
	expect_bare(POOP_AUTOSTART_LACKS_EXEC, "Type=Application\nExec=");
	// But not if the entry isn't for us.
	expect_bare(POOP_AUTOSTART_SKIP, "Hidden=true");
	expect_bare(POOP_AUTOSTART_SKIP, "OnlyShowIn=GNOME;");
	expect_bare(POOP_AUTOSTART_SKIP, "Type=Link");
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(autostart, normal, runs_what_wants_to_run_here),
		POOP_CASE(autostart, normal, skips_what_belongs_elsewhere),
		POOP_CASE(autostart, edge, compares_whole_names),
		POOP_CASE(autostart, edge, prefers_the_more_specific_name),
		POOP_CASE(autostart, edge, knows_no_desktop),
		POOP_CASE(autostart, failure, needs_a_program),
		POOP_CASE(autostart, failure, has_no_terminal),
		POOP_CASE(autostart, edge, an_empty_try_exec_asks_for_nothing),
		POOP_CASE(autostart, failure, says_what_is_missing),
	};
	return POOP_RUN(cases);
}

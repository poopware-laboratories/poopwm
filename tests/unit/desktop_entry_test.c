#include "poopwm/core/desktop_entry.h"

#include "poop_test.h"

#include "poopwm/core/error.h"

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#define GROUP "[Desktop Entry]\n"

static struct poop_desktop_entry *parse(const char *text) {
	struct poop_desktop_entry *entry = NULL;
	assert_int_equal(
		poop_desktop_entry_parse(text, strlen(text), &entry), POOP_OK);
	assert_non_null(entry);
	return entry;
}

static void expect_refused(const char *text, size_t length) {
	struct poop_desktop_entry *entry = NULL;
	assert_int_equal(
		poop_desktop_entry_parse(text, length, &entry), POOP_ERR_DESKTOP_ENTRY);
	assert_null(entry);
}

POOP_TEST(desktop_entry, normal, reads_what_starts_a_program) {
	struct poop_desktop_entry *entry = parse(GROUP
		"Type=Application\nName=Network\nIcon=nm-applet\n"
		"Exec=nm-applet --indicator\nTryExec=nm-applet\nPath=/tmp\n"
		"OnlyShowIn=wlroots;sway;\nNotShowIn=KDE;\nTerminal=true\n"
		"Hidden=true\n");
	assert_true(entry->is_application);
	assert_string_equal(entry->name, "Network");
	assert_string_equal(entry->icon, "nm-applet");
	assert_string_equal(entry->exec, "nm-applet --indicator");
	assert_string_equal(entry->try_exec, "nm-applet");
	assert_string_equal(entry->path, "/tmp");
	assert_string_equal(entry->only_show_in, "wlroots;sway;");
	assert_string_equal(entry->not_show_in, "KDE;");
	assert_true(entry->terminal);
	assert_true(entry->hidden);
	poop_desktop_entry_destroy(entry);
}

POOP_TEST(desktop_entry, normal, leaves_out_what_is_not_there) {
	struct poop_desktop_entry *entry =
		parse(GROUP "Type=Link\nHidden=false\nTerminal=no\n");
	assert_false(entry->is_application);
	assert_false(entry->hidden);
	assert_false(entry->terminal);
	assert_null(entry->name);
	assert_null(entry->exec);
	assert_null(entry->only_show_in);
	poop_desktop_entry_destroy(entry);
}

POOP_TEST(desktop_entry, edge, reads_only_its_own_group) {
	const char *text =
		"# a comment\n\n[Other]\nExec=other\nnot a key\n" GROUP
		"Exec=main\n[Desktop Action new]\nExec=action\nName=New\n";
	struct poop_desktop_entry *entry = parse(text);
	assert_string_equal(entry->exec, "main");
	assert_null(entry->name);
	poop_desktop_entry_destroy(entry);
}

POOP_TEST(desktop_entry, edge, accepts_untidy_files) {
	const char *text = // without an end of the last line
		"[Desktop Entry]\r\n\r\n#Exec=no\r\nName[de]=Netz\r\n"
		"Name  =\t Network \r\nName[fr]=Reseau\r\nX-Exec=no\r\n"
		"Exec=a b=c";
	struct poop_desktop_entry *entry = parse(text);
	assert_string_equal(entry->name, "Network");
	assert_string_equal(entry->exec, "a b=c");
	poop_desktop_entry_destroy(entry);
}

POOP_TEST(desktop_entry, edge, resolves_escapes) {
	struct poop_desktop_entry *entry = parse(
		GROUP "Name=\\sa\\nb\\tc\\rd\\\\e\nExec=a \\\\$ \\\"b\\\nPath=\n");
	assert_string_equal(entry->name, " a\nb\tc\rd\\e");
	// What is no escape stays for whoever reads the quotes.
	assert_string_equal(entry->exec, "a \\$ \\\"b\\");
	assert_string_equal(entry->path, "");
	poop_desktop_entry_destroy(entry);
}

POOP_TEST(desktop_entry, edge, uses_the_last_of_equal_keys) {
	struct poop_desktop_entry *entry =
		parse(GROUP "Exec=first\nHidden=true\nExec=last\nHidden=false\n");
	assert_string_equal(entry->exec, "last");
	assert_false(entry->hidden);
	poop_desktop_entry_destroy(entry);
}

POOP_TEST(desktop_entry, failure, refuses_what_is_no_entry) {
	static const char *const texts[] = {
		"",
		"# nothing\n",
		"[Other]\nExec=a\n",
		"Exec=a\n" GROUP,
		GROUP "Exec\n",
		GROUP "=a\n",
		"[Desktop Entry\nExec=a\n",
	};
	for (size_t i = 0; i < sizeof(texts) / sizeof(texts[0]); i++)
		expect_refused(texts[i], strlen(texts[i]));
}

POOP_TEST(desktop_entry, failure, refuses_zeros_and_huge_files) {
	static const char zero[] = GROUP "Exec=a\0b\n";
	expect_refused(zero, sizeof(zero) - 1);

	enum { LIMIT = 64 * 1024 };
	char *huge = malloc(LIMIT + 1);
	assert_non_null(huge);
	memset(huge, '#', LIMIT + 1);
	memcpy(huge, GROUP, sizeof(GROUP) - 1);
	expect_refused(huge, LIMIT + 1);
	struct poop_desktop_entry *entry = NULL;
	assert_int_equal(poop_desktop_entry_parse(huge, LIMIT, &entry), POOP_OK);
	poop_desktop_entry_destroy(entry);
	poop_desktop_entry_destroy(NULL);
	free(huge);
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(desktop_entry, normal, reads_what_starts_a_program),
		POOP_CASE(desktop_entry, normal, leaves_out_what_is_not_there),
		POOP_CASE(desktop_entry, edge, reads_only_its_own_group),
		POOP_CASE(desktop_entry, edge, accepts_untidy_files),
		POOP_CASE(desktop_entry, edge, resolves_escapes),
		POOP_CASE(desktop_entry, edge, uses_the_last_of_equal_keys),
		POOP_CASE(desktop_entry, failure, refuses_what_is_no_entry),
		POOP_CASE(desktop_entry, failure, refuses_zeros_and_huge_files),
	};
	return POOP_RUN(cases);
}

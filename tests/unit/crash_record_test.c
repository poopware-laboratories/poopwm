#include "poopwm/core/crash_record.h"

#include "poop_test.h"

#include <stdbool.h>
#include <string.h>
#include <time.h>

static const struct poop_crash example = {
	.reason = "was ended by signal 11",
	.version = "0.1.0+abc",
	.session_version = "0.1.0+old",
	.time = "2026-12-25 02:39:01 -0300",
	.ran_ms = 61500,
	.pid = 1234,
	.safe = false,
	.has_dumped = true,
	.has_coredumpctl = true,
	.messages = "first\nlast\n",
};

static char text[1024];

static void expect(const struct poop_crash *crash, const char *expected) {
	assert_true(poop_crash_record_format(crash, text, sizeof(text)));
	if (strstr(text, expected) == NULL)
		fail_msg("\"%s\" is missing in: %s", expected, text);
}

POOP_TEST(crash_record, normal, says_what_happened) {
	expect(&example, "poopwm was ended by signal 11\n");
	expect(&example, "0.1.0+abc\n");
	expect(&example, "2026-12-25 02:39:01 -0300\n");
	expect(&example, "61 s\n");
	expect(&example, "coredumpctl debug 1234");
	expect(&example, "\nfirst\nlast\n");
	assert_null(strstr(text, "0.1.0+old"));
	assert_null(strstr(text, "safe mode"));
}

POOP_TEST(crash_record, edge, says_what_is_unknown) {
	struct poop_crash crash = example;
	crash.version = "";
	crash.messages = "";
	crash.safe = true;
	expect(&crash, "unknown");
	expect(&crash, "0.1.0+old");
	expect(&crash, "(none)");
	expect(&crash, "safe mode");
}

// A system can say that it has dumped, and still keep nothing.
POOP_TEST(crash_record, edge, promises_no_core_dump) {
	struct poop_crash crash = example;
	expect(&crash, "if the system kept");
	crash.has_coredumpctl = false;
	expect(&crash, "/proc/sys/kernel/core_pattern");
	assert_null(strstr(text, "coredumpctl"));
	crash.has_dumped = false;
	expect(&crash, "none");
	assert_null(strstr(text, "core_pattern"));
}

POOP_TEST(crash_record, failure, is_not_cut_silently) {
	assert_true(poop_crash_record_format(&example, text, sizeof(text)));
	size_t length = strlen(text);
	assert_true(length > 64);
	assert_true(poop_crash_record_format(&example, text, length + 1));
	assert_false(poop_crash_record_format(&example, text, length));
	assert_false(poop_crash_record_format(&example, text, 0));
}

static void name(char *out, size_t size, int minute, long pid) {
	const struct tm utc = {.tm_year = 126,
		.tm_mon = 11,
		.tm_mday = 5,
		.tm_hour = 3,
		.tm_min = minute,
		.tm_sec = 9};
	assert_true(poop_crash_record_name(&utc, pid, out, size));
}

POOP_TEST(crash_record_name, normal, has_time_and_process) {
	char file[POOP_CRASH_RECORD_NAME_SIZE];
	name(file, sizeof(file), 7, 1234);
	assert_string_equal(file, "20261205T030709Z-1234.txt");
	assert_true(poop_crash_record_is_name(file));
}

POOP_TEST(crash_record_name, edge, sorts_by_time) {
	char earlier[POOP_CRASH_RECORD_NAME_SIZE];
	char later[POOP_CRASH_RECORD_NAME_SIZE];
	name(earlier, sizeof(earlier), 9, 4194304);
	name(later, sizeof(later), 10, 2);
	assert_true(strcmp(earlier, later) < 0);
	assert_true(poop_crash_record_is_name(earlier));
	assert_true(poop_crash_record_is_name(later));
}

// We delete old records, so nothing else may be taken for one.
POOP_TEST(crash_record_name, failure, spares_other_files) {
	assert_false(poop_crash_record_is_name(""));
	assert_false(poop_crash_record_is_name("notes.txt"));
	assert_false(poop_crash_record_is_name("20261205T030709Z-1234.txt~"));
	assert_false(poop_crash_record_is_name("20261205T030709Z-1234"));
	assert_false(poop_crash_record_is_name("20261205T030709Z-.txt"));
	assert_false(poop_crash_record_is_name("20261205T030709Z-12a.txt"));
	assert_false(poop_crash_record_is_name("20261205 030709Z-1234.txt"));
	assert_false(poop_crash_record_is_name("2026120T030709Z-1234.txt"));
	const struct tm utc = {.tm_year = 126, .tm_mday = 1};
	char file[24];
	assert_false(poop_crash_record_name(&utc, 1234, file, sizeof(file)));
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(crash_record, normal, says_what_happened),
		POOP_CASE(crash_record, edge, says_what_is_unknown),
		POOP_CASE(crash_record, edge, promises_no_core_dump),
		POOP_CASE(crash_record, failure, is_not_cut_silently),
		POOP_CASE(crash_record_name, normal, has_time_and_process),
		POOP_CASE(crash_record_name, edge, sorts_by_time),
		POOP_CASE(crash_record_name, failure, spares_other_files),
	};
	return POOP_RUN(cases);
}

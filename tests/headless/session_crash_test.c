// What a session keeps of a crash of its compositor.
#include "poop_test.h"
#include "process.h"
#include "session.h"

#include <dirent.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <unistd.h>

enum { RECORDS = 10, RECORD_SIZE = 40 * 1024 };

#define TROUBLE "fake: here comes trouble"

struct records {
	size_t count;
	char text[RECORDS][RECORD_SIZE];
};

static struct records records;

static void expect_no_records_yet(void) {
	static int homes;
	char home[512];
	(void)snprintf(home, sizeof(home), "%s/state-%d",
		poop_require_env("XDG_RUNTIME_DIR"), homes++);
	setenv("XDG_STATE_HOME", home, 1);
	setenv("FAKE_SAYS", TROUBLE, 1);
}

static void read_record(const char *folder, const char *name) {
	if (records.count == RECORDS)
		return;
	char path[1024];
	(void)snprintf(path, sizeof(path), "%s/%s", folder, name);
	int file = open(path, O_RDONLY);
	assert_true(file >= 0);
	poop_read_text(file, records.text[records.count++], RECORD_SIZE, false);
	close(file);
}

static void read_records(void) {
	char folder[512];
	(void)snprintf(folder, sizeof(folder), "%s/poopwm/crashes",
		poop_require_env("XDG_STATE_HOME"));
	records.count = 0;
	DIR *files = opendir(folder);
	if (files == NULL)
		return;
	const struct dirent *entry = NULL;
	while ((entry = readdir(files)) != NULL)
		if (entry->d_name[0] != '.')
			read_record(folder, entry->d_name);
	(void)closedir(files);
}

static void expect_in_record(const char *expected) {
	if (records.count == 0)
		fail_msg("there is no record");
	if (strstr(records.text[0], expected) == NULL)
		fail_msg("\"%s\" is missing in: %s", expected, records.text[0]);
}

POOP_TEST(crash_report, normal, keeps_the_reason_and_the_messages) {
	expect_no_records_yet();
	struct poop_process session = poop_start_with_fake("late crash");
	poop_expect_message(&session, TROUBLE); // still shown, too
	poop_expect_message(&session, "starting it again");
	poop_expect_message(&session, "/poopwm/crashes/");
	poop_log_out(&session, "");
	read_records();
	expect_in_record("was ended by signal 9");
	expect_in_record("1.2.3-fake\n");
	expect_in_record("\n" TROUBLE "\n");
}

POOP_TEST(crash_report, edge, each_has_its_own_messages) {
	expect_no_records_yet();
	struct poop_process session = poop_start_with_fake("late crash");
	poop_expect_message(&session, "/poopwm/crashes/");
	poop_expect_message(&session, "/poopwm/crashes/");
	poop_log_out(&session, "");
	read_records();
	assert_true(records.count >= 2);
	for (size_t i = 0; i < records.count; i++) {
		const char *first = strstr(records.text[i], TROUBLE);
		assert_non_null(first);
		assert_null(strstr(first + 1, TROUBLE));
	}
}

// Otherwise nobody would ever hear of those.
POOP_TEST(crash_report, edge, tells_a_logout_from_a_crash_at_logout) {
	expect_no_records_yet();
	struct poop_process session = poop_start_with_fake("leave");
	poop_expect_end(&session, 0, TROUBLE);
	read_records();
	assert_int_equal(records.count, 0);
	session = poop_start_with_fake("crash at logout");
	poop_expect_message(&session, "ready to crash");
	poop_log_out(&session, "/poopwm/crashes/");
	read_records();
	assert_int_equal(records.count, 1);
	expect_in_record("was ended by signal 9");
}

POOP_TEST(crash_report, failure, says_if_it_did_not_answer) {
	expect_no_records_yet();
	struct poop_process session = poop_start_with_fake("silent");
	poop_expect_message(&session, "/poopwm/crashes/");
	poop_log_out(&session, "");
	read_records();
	expect_in_record("did not answer in time");
	expect_in_record("unknown"); // the version
	expect_in_record(TROUBLE);
}

// Reads all messages up to this one, and returns how much that was.
static size_t skip_to(const struct poop_process *session, const char *text) {
	char window[8192];
	size_t kept = 0;
	size_t all = 0;
	struct pollfd source = {.fd = session->err, .events = POLLIN};
	while (poll(&source, 1, POOP_TIMEOUT_MS) == 1) {
		ssize_t length =
			read(session->err, window + kept, sizeof(window) - 1 - kept);
		if (length <= 0)
			break;
		all += (size_t)length;
		kept += (size_t)length;
		window[kept] = '\0';
		if (strstr(window, text) != NULL)
			return all;
		// The text may be cut in the middle.
		size_t rest = kept < 200 ? kept : 200;
		memmove(window, window + kept - rest, rest);
		kept = rest;
	}
	return 0;
}

POOP_TEST(crash_report, failure, survives_a_flood_of_messages) {
	expect_no_records_yet();
	struct poop_process session = poop_start_with_fake("flood");
	assert_true(skip_to(&session, "after the flood") >= 1000000);
	assert_true(skip_to(&session, "/poopwm/crashes/") > 0);
	assert_int_equal(kill(session.pid, SIGKILL), 0);
	assert_int_equal(poop_process_finish(&session), -1);
	read_records();
	expect_in_record("\nfake: after the flood\n");
	assert_true(strlen(records.text[0]) < RECORD_SIZE - 1);
}

POOP_TEST(crash_report, failure, goes_on_without_a_place) {
	expect_no_records_yet();
	setenv("XDG_STATE_HOME", "/dev/null/state", 1);
	struct poop_process session = poop_start_with_fake("late crash");
	poop_expect_message(&session, "Not a directory");
	poop_wait_for_starts(&session, 2);
	poop_log_out(&session, "");
}

int main(void) {
	if (!poop_session_tests_begin())
		return EXIT_FAILURE;
	const struct CMUnitTest cases[] = {
		POOP_CASE(crash_report, normal, keeps_the_reason_and_the_messages),
		POOP_CASE(crash_report, edge, each_has_its_own_messages),
		POOP_CASE(crash_report, edge, tells_a_logout_from_a_crash_at_logout),
		POOP_CASE(crash_report, failure, says_if_it_did_not_answer),
		POOP_CASE(crash_report, failure, survives_a_flood_of_messages),
		POOP_CASE(crash_report, failure, goes_on_without_a_place),
	};
	int failed = POOP_RUN(cases);
	poop_session_tests_end();
	return failed;
}

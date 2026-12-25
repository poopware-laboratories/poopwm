// Where records of crashes end up, and who can read them.
#include "poopwm/platform/crash_files.h"

#include "poop_test.h"
#include "process.h"

#include <dirent.h>
#include <errno.h> // IWYU pragma: keep
#include <fcntl.h>
#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

enum { PATH_SIZE = 512 };

#define FIRST "20261205T030700Z-1.txt"

static char own[128]; // our runtime directory
static char home[256]; // a new one for each test
static char path[PATH_SIZE]; // of the last record

static void enter_new_home(void) {
	(void)snprintf(home, sizeof(home), "%s/home-XXXXXX", own);
	assert_non_null(mkdtemp(home));
	setenv("HOME", home, 1);
	setenv("XDG_STATE_HOME", home, 1);
}

static const char *in_home(const char *file) {
	static char full[PATH_SIZE];
	(void)snprintf(full, sizeof(full), "%s/%s", home, file);
	return full;
}

static int add(const char *name, const char *text) {
	return poop_crash_files_add(name, text, path, sizeof(path));
}

static unsigned mode_of(const char *file) {
	struct stat status;
	if (lstat(file, &status) != 0)
		return 0;
	return status.st_mode & 07777U;
}

static size_t count_files(const char *folder) {
	DIR *files = opendir(folder);
	if (files == NULL)
		return 0;
	size_t count = 0;
	const struct dirent *entry = NULL;
	while ((entry = readdir(files)) != NULL)
		count += entry->d_name[0] != '.';
	(void)closedir(files);
	return count;
}

POOP_TEST(crash_files, normal, only_the_user_can_read_them) {
	enter_new_home();
	(void)umask(0);
	assert_int_equal(add(FIRST, "what happened\n"), 0);
	assert_string_equal(path, in_home("poopwm/crashes/" FIRST));
	char text[64] = "";
	int file = open(path, O_RDONLY);
	assert_true(file >= 0);
	assert_int_equal(read(file, text, sizeof(text) - 1), 14);
	close(file);
	assert_string_equal(text, "what happened\n");
	assert_int_equal(mode_of(path), 0600);
	assert_int_equal(mode_of(in_home("poopwm/crashes")), 0700);
	assert_int_equal(mode_of(in_home("poopwm")), 0700);
}

POOP_TEST(crash_files, edge, keeps_the_newest_ten) {
	enter_new_home();
	assert_int_equal(add(FIRST, "x"), 0);
	int other =
		open(in_home("poopwm/crashes/notes.txt"), O_WRONLY | O_CREAT, 0600);
	assert_true(other >= 0);
	close(other);
	for (int i = 1; i <= 11; i++) {
		char name[64];
		(void)snprintf(name, sizeof(name), "20261205T0307%02dZ-1.txt", i);
		assert_int_equal(add(name, "x"), 0);
	}
	assert_int_equal(count_files(in_home("poopwm/crashes")), 11);
	assert_int_equal(mode_of(in_home("poopwm/crashes/" FIRST)), 0);
	assert_int_equal(
		mode_of(in_home("poopwm/crashes/20261205T030701Z-1.txt")), 0);
	assert_int_equal(
		mode_of(in_home("poopwm/crashes/20261205T030702Z-1.txt")), 0600);
	assert_int_equal(mode_of(in_home("poopwm/crashes/notes.txt")), 0600);
}

// Then the clock was set back, for example by an empty battery.
POOP_TEST(crash_files, edge, keeps_a_new_one_that_looks_old) {
	enter_new_home();
	for (int i = 0; i < 10; i++) {
		char name[64];
		(void)snprintf(name, sizeof(name), "20261205T0307%02dZ-1.txt", i);
		assert_int_equal(add(name, "x"), 0);
	}
	assert_int_equal(add("19700101T000005Z-1.txt", "x"), 0);
	assert_int_equal(mode_of(path), 0600);
	assert_int_equal(count_files(in_home("poopwm/crashes")), 10);
}

// Relative paths don't count, says the specification of these variables.
POOP_TEST(crash_files, edge, has_a_default_place) {
	enter_new_home();
	setenv("XDG_STATE_HOME", "relative", 1);
	assert_int_equal(add(FIRST, "x"), 0);
	assert_string_equal(path, in_home(".local/state/poopwm/crashes/" FIRST));
	enter_new_home();
	unsetenv("XDG_STATE_HOME");
	assert_int_equal(add(FIRST, "x"), 0);
	assert_string_equal(path, in_home(".local/state/poopwm/crashes/" FIRST));
	assert_int_equal(mode_of(path), 0600);
}

POOP_TEST(crash_files, edge, closes_an_open_folder) {
	enter_new_home();
	assert_int_equal(mkdir(in_home("poopwm"), 0755), 0);
	assert_int_equal(mkdir(in_home("poopwm/crashes"), 0755), 0);
	assert_int_equal(chmod(in_home("poopwm/crashes"), 0755), 0);
	assert_int_equal(add(FIRST, "x"), 0);
	assert_int_equal(mode_of(in_home("poopwm/crashes")), 0700);
}

POOP_TEST(crash_files, failure, follows_no_links) {
	enter_new_home();
	assert_int_equal(mkdir(in_home("elsewhere"), 0700), 0);
	assert_int_equal(mkdir(in_home("poopwm"), 0700), 0);
	assert_int_equal(symlink("../elsewhere", in_home("poopwm/crashes")), 0);
	assert_int_not_equal(add(FIRST, "x"), 0);
	assert_int_equal(count_files(in_home("elsewhere")), 0);
	assert_int_equal(unlink(in_home("poopwm/crashes")), 0);
	assert_int_equal(mkdir(in_home("poopwm/crashes"), 0700), 0);
	assert_int_equal(
		symlink("../../elsewhere/x", in_home("poopwm/crashes/" FIRST)), 0);
	assert_int_equal(add(FIRST, "x"), EEXIST);
	assert_int_equal(count_files(in_home("elsewhere")), 0);
}

POOP_TEST(crash_files, failure, says_why_there_is_no_place) {
	enter_new_home();
	setenv("XDG_STATE_HOME", "/dev/null/state", 1);
	assert_int_equal(add(FIRST, "x"), ENOTDIR);
	unsetenv("XDG_STATE_HOME");
	unsetenv("HOME");
	assert_int_equal(add(FIRST, "x"), ENOENT);
}

// As on a full disk.
POOP_TEST(crash_files, failure, leaves_no_half_record) {
	enter_new_home();
	struct rlimit normal;
	assert_int_equal(getrlimit(RLIMIT_FSIZE, &normal), 0);
	const struct rlimit small = {.rlim_cur = 100, .rlim_max = normal.rlim_max};
	(void)signal(SIGXFSZ, SIG_IGN);
	static char text[1000];
	memset(text, 'x', sizeof(text) - 1);
	assert_int_equal(setrlimit(RLIMIT_FSIZE, &small), 0);
	int error = add(FIRST, text);
	assert_int_equal(setrlimit(RLIMIT_FSIZE, &normal), 0);
	assert_int_equal(error, EFBIG);
	assert_int_equal(count_files(in_home("poopwm/crashes")), 0);
}

int main(void) {
	if (!poop_enter_own_runtime_dir(own, sizeof(own)))
		return EXIT_FAILURE;
	const struct CMUnitTest cases[] = {
		POOP_CASE(crash_files, normal, only_the_user_can_read_them),
		POOP_CASE(crash_files, edge, keeps_the_newest_ten),
		POOP_CASE(crash_files, edge, keeps_a_new_one_that_looks_old),
		POOP_CASE(crash_files, edge, has_a_default_place),
		POOP_CASE(crash_files, edge, closes_an_open_folder),
		POOP_CASE(crash_files, failure, follows_no_links),
		POOP_CASE(crash_files, failure, says_why_there_is_no_place),
		POOP_CASE(crash_files, failure, leaves_no_half_record),
	};
	return POOP_RUN(cases);
}

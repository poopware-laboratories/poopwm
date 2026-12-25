// What a core dump may hold. The bits are explained in man 5 core.
#include "poopwm/platform/core_dump.h"

#include "poop_test.h"
#include "process.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <unistd.h>

static char own[128]; // our runtime directory
static char filter[256]; // stands in for the one of Linux

static void write_filter(const char *file, const char *value) {
	int fd = open(file, O_WRONLY | O_CREAT | O_TRUNC, 0600);
	assert_true(fd >= 0);
	assert_int_equal(write(fd, value, strlen(value)), strlen(value));
	close(fd);
}

static unsigned long read_filter(const char *file) {
	char value[32] = "";
	int fd = open(file, O_RDONLY);
	assert_true(fd >= 0);
	assert_true(read(fd, value, sizeof(value) - 1) > 0);
	close(fd);
	return strtoul(value, NULL, 16);
}

static rlim_t limit(void) {
	struct rlimit now;
	assert_int_equal(getrlimit(RLIMIT_CORE, &now), 0);
	return now.rlim_cur;
}

// As high as we may go, so that a change shows.
static rlim_t allow_dumps(void) {
	struct rlimit now;
	assert_int_equal(getrlimit(RLIMIT_CORE, &now), 0);
	now.rlim_cur = now.rlim_max;
	assert_int_equal(setrlimit(RLIMIT_CORE, &now), 0);
	return now.rlim_cur;
}

POOP_TEST(core_dump, normal, leaves_out_shared_memory) {
	rlim_t allowed = allow_dumps();
	write_filter(POOP_CORE_DUMP_FILTER, "0x33"); // what Linux starts with
	poop_core_dump_protect(POOP_CORE_DUMP_FILTER);
	assert_int_equal(read_filter(POOP_CORE_DUMP_FILTER), 0x31);
	assert_true(limit() == allowed);
}

POOP_TEST(core_dump, edge, respects_other_choices) {
	write_filter(filter, "000001ff\n");
	poop_core_dump_protect(filter);
	assert_int_equal(read_filter(filter), 0xb5);
	write_filter(filter, "00000002\n");
	poop_core_dump_protect(filter);
	assert_int_equal(read_filter(filter), 0);
}

// Better no dump than one with the contents of windows.
POOP_TEST(core_dump, failure, prevents_dumps_that_it_can_not_protect) {
	rlim_t allowed = allow_dumps();
	poop_core_dump_protect("/nonexistent/filter");
	assert_true(limit() == 0);
	assert_true(allow_dumps() == allowed);
	write_filter(filter, "nonsense");
	poop_core_dump_protect(filter);
	assert_true(limit() == 0);
	(void)allow_dumps();
}

int main(void) {
	if (!poop_enter_own_runtime_dir(own, sizeof(own)))
		return EXIT_FAILURE;
	(void)snprintf(filter, sizeof(filter), "%s/filter", own);
	const struct CMUnitTest cases[] = {
		POOP_CASE(core_dump, normal, leaves_out_shared_memory),
		POOP_CASE(core_dump, edge, respects_other_choices),
		POOP_CASE(core_dump, failure, prevents_dumps_that_it_can_not_protect),
	};
	return POOP_RUN(cases);
}

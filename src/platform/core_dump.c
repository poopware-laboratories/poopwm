#include "poopwm/platform/core_dump.h"

#include <fcntl.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/resource.h>
#include <unistd.h>

// Memory without a file, with one, in huge pages, and in persistent memory.
enum { SHARED = 1U << 1U | 1U << 3U | 1U << 6U | 1U << 8U };

static bool leave_out_shared(int filter) {
	char text[32];
	ssize_t length = read(filter, text, sizeof(text) - 1);
	if (length <= 0)
		return false;
	text[length] = '\0';
	char *end = NULL;
	unsigned long parts = strtoul(text, &end, 16);
	if (end == text || (*end != '\n' && *end != '\0'))
		return false;
	int size = snprintf(
		text, sizeof(text), "0x%08lx\n", parts & ~(unsigned long)SHARED);
	return size > 0 && pwrite(filter, text, (size_t)size, 0) == size;
}

void poop_core_dump_protect(const char *filter) {
	int file = open(filter, O_RDWR | O_CLOEXEC);
	bool is_safe = file >= 0 && leave_out_shared(file);
	if (file >= 0)
		close(file);
	struct rlimit limit;
	if (is_safe || getrlimit(RLIMIT_CORE, &limit) != 0)
		return;
	limit.rlim_cur = 0;
	(void)setrlimit(RLIMIT_CORE, &limit); // lowering it is always allowed
}

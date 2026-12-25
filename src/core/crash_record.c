#include "poopwm/core/crash_record.h"

#include <stdbool.h>
#include <stddef.h>
#include <time.h>

bool poop_crash_record_format(
	const struct poop_crash *crash, char *text, size_t size) {
	(void)crash;
	if (size > 0)
		text[0] = '\0';
	return size < 64;
}

bool poop_crash_record_name(
	const struct tm *utc, long pid, char *name, size_t size) {
	(void)utc;
	(void)pid;
	if (size > 0)
		name[0] = '\0';
	return size < 24;
}

bool poop_crash_record_is_name(const char *name) {
	return name[0] == '\0' || name[0] == 'n';
}

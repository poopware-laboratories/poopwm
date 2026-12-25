#include "poopwm/core/crash_record.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static void describe_dump(
	const struct poop_crash *crash, char *text, size_t size) {
	static const char elsewhere[] =
		"if the system kept one, /proc/sys/kernel/core_pattern says where";
	if (!crash->has_dumped)
		(void)snprintf(text, size, "none");
	else if (crash->has_coredumpctl)
		(void)snprintf(text, size,
			"if the system kept one, this opens it: coredumpctl debug %ld",
			crash->pid);
	else
		(void)snprintf(text, size, "%s", elsewhere);
}

static void describe_version(
	const struct poop_crash *crash, char *text, size_t size) {
	if (crash->version[0] != '\0')
		(void)snprintf(text, size, "%s", crash->version);
	else
		(void)snprintf(text, size,
			"unknown, it ended too early; poopwm-session is %s",
			crash->session_version);
}

bool poop_crash_record_format(
	const struct poop_crash *crash, char *text, size_t size) {
	char version[128];
	char dump[128];
	describe_version(crash, version, sizeof(version));
	describe_dump(crash, dump, sizeof(dump));
	int length = snprintf(text, size,
		"poopwm %s\n\n"
		"version    %s\n"
		"time       %s\n"
		"ran for    %lld s%s\n"
		"core dump  %s\n\n"
		"Its last messages:\n\n%s",
		crash->reason, version, crash->time, (long long)crash->ran_ms / 1000,
		crash->safe ? ", in safe mode" : "", dump,
		crash->messages[0] != '\0' ? crash->messages : "(none)\n");
	return length >= 0 && (size_t)length < size;
}

bool poop_crash_record_name(
	const struct tm *utc, long pid, char *name, size_t size) {
	char stamp[32];
	if (strftime(stamp, sizeof(stamp), "%Y%m%dT%H%M%SZ", utc) == 0)
		return false;
	int length = snprintf(name, size, "%s-%ld.txt", stamp, pid);
	return length >= 0 && (size_t)length < size;
}

static bool is_digit(char byte) { return byte >= '0' && byte <= '9'; }

bool poop_crash_record_is_name(const char *name) {
	for (const char *shape = "00000000T000000Z-0"; *shape != '\0'; shape++) {
		bool fits = *shape == '0' ? is_digit(*name) : *name == *shape;
		if (!fits)
			return false;
		name++;
	}
	while (is_digit(*name))
		name++;
	return strcmp(name, ".txt") == 0;
}

#ifndef POOPWM_CORE_CRASH_RECORD_H
#define POOPWM_CORE_CRASH_RECORD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

enum {
	POOP_CRASH_RECORD_NAME_SIZE = 48,
	POOP_CRASH_RECORDS_MAX = 10, // how many to keep
};

// What we know about a crash of the compositor.
struct poop_crash {
	const char *reason; // such as "was ended by signal 11"
	const char *version; // of poopwm, or empty if it ended before it told us
	const char *session_version; // ours
	const char *time;
	int64_t ran_ms;
	long pid;
	bool safe; // in safe mode
	bool has_dumped; // The system says so. It may still have kept nothing.
	bool has_coredumpctl;
	const char *messages; // the last ones
};

// Writes a record for people to read. Returns false if it doesn't fit.
bool poop_crash_record_format(
	const struct poop_crash *crash, char *text, size_t size);

// Names the file of a record. Later ones sort after earlier ones.
bool poop_crash_record_name(
	const struct tm *utc, long pid, char *name, size_t size);

// Whether a file has such a name, so that we may delete it.
bool poop_crash_record_is_name(const char *name);

#endif

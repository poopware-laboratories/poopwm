#include "poopwm/platform/crash_report.h"

#include "poopwm/core/crash_record.h"
#include "poopwm/core/log_tail.h"
#include "poopwm/platform/crash_files.h"
#include "poopwm/platform/program_path.h"

#include <errno.h> // IWYU pragma: keep
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

enum { PATH_SIZE = 4096 };

static bool describe_time(
	time_t now, long pid, char *text, size_t size, char *name, size_t room) {
	struct tm local;
	struct tm utc;
	tzset(); // localtime_r() may leave that to us
	return localtime_r(&now, &local) != NULL && gmtime_r(&now, &utc) != NULL &&
		strftime(text, size, "%Y-%m-%d %H:%M:%S %z", &local) > 0 &&
		poop_crash_record_name(&utc, pid, name, room);
}

static int keep(struct poop_crash *crash, const struct poop_log_tail *messages,
	char *path, size_t size) {
	// Only one crash at a time, and too large for the stack of some systems.
	static char last[POOP_LOG_TAIL_SIZE + 1];
	static char record[sizeof(last) + 1024];
	char when[64];
	char name[POOP_CRASH_RECORD_NAME_SIZE];
	if (!describe_time(
			time(NULL), crash->pid, when, sizeof(when), name, sizeof(name)))
		return EOVERFLOW;
	poop_log_tail_copy(messages, last);
	crash->time = when;
	crash->messages = last;
	crash->has_coredumpctl = poop_program_find("coredumpctl", path, size);
	bool fits = poop_crash_record_format(crash, record, sizeof(record));
	crash->time = NULL;
	crash->messages = NULL;
	return fits ? poop_crash_files_add(name, record, path, size) : EOVERFLOW;
}

void poop_crash_report(
	struct poop_crash *crash, const struct poop_log_tail *messages) {
	char path[PATH_SIZE];
	int error = keep(crash, messages, path, sizeof(path));
	if (error == 0)
		(void)fprintf(stderr,
			"poopwm-session: the reason and the last messages are in %s\n",
			path);
	else
		(void)fprintf(stderr,
			"poopwm-session: could not keep a record of this crash: %s\n",
			strerror(error));
}

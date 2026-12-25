#ifndef POOPWM_PLATFORM_CRASH_FILES_H
#define POOPWM_PLATFORM_CRASH_FILES_H

#include <stddef.h>

// Keeps a record in $XDG_STATE_HOME/poopwm/crashes, where only the user can
// read it, and deletes all but the newest ones. The name has to come from
// poop_crash_record_name(). Writes to path where the record is. Returns 0 or an
// errno value.
int poop_crash_files_add(
	const char *name, const char *text, char *path, size_t size);

#endif

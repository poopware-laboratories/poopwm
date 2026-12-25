#include "poopwm/platform/crash_files.h"

#include <stddef.h>

int poop_crash_files_add(
	const char *name, const char *text, char *path, size_t size) {
	(void)name;
	(void)text;
	if (size > 0)
		path[0] = '\0';
	return 0;
}

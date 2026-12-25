#include "poopwm/platform/program_path.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static bool is_program(const char *path) {
	struct stat status;
	return stat(path, &status) == 0 && S_ISREG(status.st_mode) &&
		access(path, X_OK) == 0;
}

const char *poop_path_list_end(const char *list) {
	const char *end = list;
	while (*end != '\0' && *end != ':')
		end++;
	return end;
}

bool poop_program_find(const char *name, char *path, size_t size) {
	if (strchr(name, '/') != NULL) {
		int written = snprintf(path, size, "%s", name);
		return written > 0 && (size_t)written < size && is_program(path);
	}
	const char *at = getenv("PATH");
	if (at == NULL || at[0] == '\0')
		at = "/usr/local/bin:/usr/bin:/bin";
	while (*at != '\0') {
		const char *end = poop_path_list_end(at);
		int written =
			snprintf(path, size, "%.*s/%s", (int)(end - at), at, name);
		if (end != at && written > 0 && (size_t)written < size &&
			is_program(path))
			return true;
		at = *end == ':' ? end + 1 : end;
	}
	return false;
}

#include "poopwm/platform/program_path.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

enum { PATH_SIZE = 4096 };

static bool is_program(const char *path) {
	struct stat status;
	return stat(path, &status) == 0 && S_ISREG(status.st_mode) &&
		access(path, X_OK) == 0;
}

static bool start_at_root(char *path, size_t size) {
	if (path[0] == '/')
		return true;
	char folder[PATH_SIZE];
	char name[PATH_SIZE];
	if (getcwd(folder, sizeof(folder)) == NULL)
		return false;
	int copied = snprintf(name, sizeof(name), "%s", path);
	int written = snprintf(path, size, "%s/%s", folder, name);
	return copied > 0 && (size_t)copied < sizeof(name) && written > 0 &&
		(size_t)written < size;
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
		return written > 0 && (size_t)written < size && is_program(path) &&
			start_at_root(path, size);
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
			return start_at_root(path, size);
		at = *end == ':' ? end + 1 : end;
	}
	return false;
}

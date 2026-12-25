#include "poopwm/platform/reaper.h"

#include <dirent.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/types.h>
#include <unistd.h>

bool poop_reaper_enter(void) {
	return prctl(PR_SET_CHILD_SUBREAPER, 1, 0, 0, 0) == 0;
}

// The parent of a process, or 0 if it is gone by now.
static pid_t read_parent(int folder, const char *process) {
	char path[32];
	int length = snprintf(path, sizeof(path), "%s/stat", process);
	if (length < 0 || (size_t)length >= sizeof(path))
		return 0;
	int fd = openat(folder, path, O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		return 0;
	char text[256];
	ssize_t size = read(fd, text, sizeof(text) - 1);
	close(fd);
	if (size <= 0)
		return 0;
	text[size] = '\0';
	// "12 (name) S 1 ...", and the name can hold anything, also ")".
	const char *end = strrchr(text, ')');
	if (end == NULL || strlen(end) < 5)
		return 0;
	return (pid_t)strtol(end + 4, NULL, 10);
}

size_t poop_reaper_children(pid_t *children, size_t max) {
	DIR *folder = opendir("/proc");
	if (folder == NULL)
		return 0;
	int fd = dirfd(folder);
	pid_t self = getpid();
	size_t count = 0;
	const struct dirent *entry = NULL;
	while (fd >= 0 && count < max && (entry = readdir(folder)) != NULL) {
		if (entry->d_name[0] < '1' || entry->d_name[0] > '9')
			continue;
		if (read_parent(fd, entry->d_name) == self)
			children[count++] = (pid_t)strtol(entry->d_name, NULL, 10);
	}
	closedir(folder);
	return count;
}

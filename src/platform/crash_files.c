#include "poopwm/platform/crash_files.h"

#include "poopwm/core/crash_record.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

enum { FOLDER_SIZE = 4096 };

// Relative paths don't count, says the specification.
static int find_folder(char *path, size_t size) {
	const char *base = getenv("XDG_STATE_HOME");
	const char *below = "";
	if (base == NULL || base[0] != '/') {
		base = getenv("HOME");
		below = "/.local/state";
	}
	if (base == NULL || base[0] != '/')
		return ENOENT;
	int length = snprintf(path, size, "%s%s/poopwm/crashes", base, below);
	return length > 0 && (size_t)length < size ? 0 : ENAMETOOLONG;
}

static int make_folder(const char *path) {
	return mkdir(path, 0700) == 0 || errno == EEXIST ? 0 : errno;
}

// With everything above it that is missing.
static int make_folders(char *path) {
	for (char *slash = strchr(path + 1, '/'); slash != NULL;
		slash = strchr(slash + 1, '/')) {
		*slash = '\0';
		int error = make_folder(path);
		*slash = '/';
		if (error != 0)
			return error;
	}
	return make_folder(path);
}

// Returns 0 if the folder is ours, and nobody else can look into it.
static int make_private(int folder) {
	struct stat status;
	if (fstat(folder, &status) != 0)
		return errno;
	if (status.st_uid != geteuid())
		return EPERM;
	if ((status.st_mode & 0777U) != 0700 && fchmod(folder, 0700) != 0)
		return errno;
	return 0;
}

static int write_all(int file, const char *text) {
	size_t left = strlen(text);
	while (left > 0) {
		ssize_t written = write(file, text, left);
		if (written < 0 && errno == EINTR)
			continue;
		if (written < 0)
			return errno;
		text += written;
		left -= (size_t)written;
	}
	return 0;
}

static int write_file(int folder, const char *name, const char *text) {
	int file = openat(folder, name,
		O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
	if (file < 0)
		return errno;
	int error = write_all(file, text);
	if (close(file) != 0 && error == 0)
		error = errno;
	if (error != 0)
		(void)unlinkat(folder, name, 0);
	return error;
}

// Deletes the oldest ones, one by one. Never the newest, which can look old if
// the clock was set back.
static void prune(DIR *files, const char *newest) {
	size_t count = 0;
	char oldest[256];
	do {
		count = 1;
		rewinddir(files);
		const struct dirent *entry = NULL;
		while ((entry = readdir(files)) != NULL) {
			const char *name = entry->d_name;
			if (!poop_crash_record_is_name(name) || strcmp(name, newest) == 0)
				continue;
			if (count == 1 || strcmp(name, oldest) < 0)
				(void)snprintf(oldest, sizeof(oldest), "%s", name);
			count++;
		}
	} while (count > POOP_CRASH_RECORDS_MAX &&
		unlinkat(dirfd(files), oldest, 0) == 0);
}

int poop_crash_files_add(
	const char *name, const char *text, char *path, size_t size) {
	char folder[FOLDER_SIZE];
	int error = find_folder(folder, sizeof(folder));
	if (error != 0)
		return error;
	int length = snprintf(path, size, "%s/%s", folder, name);
	if (length < 0 || (size_t)length >= size)
		return ENAMETOOLONG;
	error = make_folders(folder);
	if (error != 0)
		return error;
	int fd = open(folder, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
	if (fd < 0)
		return errno;
	error = make_private(fd);
	if (error == 0)
		error = write_file(fd, name, text);
	DIR *files = error == 0 ? fdopendir(fd) : NULL;
	if (files == NULL) {
		close(fd);
		return error;
	}
	prune(files, name);
	(void)closedir(files); // and fd
	return 0;
}

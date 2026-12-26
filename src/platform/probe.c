#include "poopwm/platform/probe.h"

#include "poopwm/core/error.h"
#include "poopwm/core/session_env.h"
#include "poopwm/platform/x11_socket.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/un.h>
#include <unistd.h>

bool poop_socket_answers(const char *path) {
	struct sockaddr_un address = {.sun_family = AF_UNIX};
	size_t length = strlen(path);
	if (length >= sizeof(address.sun_path))
		return false;
	memcpy(address.sun_path, path, length + 1);
	int fd = socket(AF_UNIX, SOCK_STREAM, 0);
	if (fd < 0)
		return false;
	// If its queue is full, connecting would wait. Then someone is there.
	bool answers = fcntl(fd, F_SETFL, O_NONBLOCK) == 0 &&
		(connect(fd, (const struct sockaddr *)&address, sizeof(address)) == 0 ||
			errno == EAGAIN);
	close(fd);
	return answers;
}

static bool names_a_display(const char *name) {
	static const char start[] = "wayland-";
	static const char lock[] = ".lock";
	size_t length = strlen(name);
	return strncmp(name, start, sizeof(start) - 1) == 0 &&
		(length < sizeof(lock) - 1 ||
			strcmp(name + length - (sizeof(lock) - 1), lock) != 0);
}

// Which sockets count.
struct wanted {
	bool (*names_a_display)(const char *name);
	const char *except; // this name, or NULL
	const uid_t *owner; // or NULL for anybody
};

static bool belongs_to(const char *path, uid_t user) {
	struct stat file;
	return lstat(path, &file) == 0 && file.st_uid == user;
}

static bool any_answers(const char *folder, const struct wanted *wanted) {
	DIR *opened = opendir(folder);
	if (opened == NULL)
		return false;
	bool answers = false;
	const struct dirent *entry = NULL;
	while (!answers && (entry = readdir(opened)) != NULL) {
		const char *name = entry->d_name;
		if (!wanted->names_a_display(name) ||
			(wanted->except != NULL && strcmp(name, wanted->except) == 0))
			continue;
		struct sockaddr_un socket;
		int length = snprintf(
			socket.sun_path, sizeof(socket.sun_path), "%s/%s", folder, name);
		answers = length > 0 && (size_t)length < sizeof(socket.sun_path) &&
			(wanted->owner == NULL ||
				belongs_to(socket.sun_path, *wanted->owner)) &&
			poop_socket_answers(socket.sun_path);
	}
	closedir(opened);
	return answers;
}

bool poop_other_display_answers(const char *runtime_dir, const char *own_name) {
	const struct wanted wanted = {
		.names_a_display = names_a_display, .except = own_name};
	return any_answers(runtime_dir, &wanted);
}

// X0 is the display :0, and so on.
static bool names_an_x11_display(const char *name) {
	return name[0] == 'X' && name[1] != '\0' &&
		name[1 + strspn(name + 1, "0123456789")] == '\0';
}

bool poop_x11_server_answers(
	const char *folder, uid_t user, const char *own_display) {
	char own_name[POOP_X11_NAME_SIZE] = "";
	if (own_display != NULL)
		(void)snprintf(own_name, sizeof(own_name), "X%s", own_display + 1);
	const struct wanted wanted = {.names_a_display = names_an_x11_display,
		.except = own_name,
		.owner = &user};
	return any_answers(folder, &wanted);
}

bool poop_neighbor_answers(const char *own_name, const char *own_display) {
	// X11 comes last, because a question can start an X server.
	const char *runtime_dir = getenv("XDG_RUNTIME_DIR");
	if (runtime_dir != NULL &&
		poop_other_display_answers(runtime_dir, own_name))
		return true;
	return poop_x11_server_answers(
		poop_x11_socket_folder(), getuid(), own_display);
}

enum poop_error poop_runtime_dir_probe(void) {
	const char *path = getenv("XDG_RUNTIME_DIR");
	struct stat status;
	struct poop_dir_info info = {0};
	if (path != NULL && stat(path, &status) == 0) {
		info.is_directory = S_ISDIR(status.st_mode);
		info.is_ours = status.st_uid == getuid();
		info.mode = status.st_mode & 0777U;
	}
	return poop_runtime_dir_check(path, &info);
}

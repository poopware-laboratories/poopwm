#include "poopwm/platform/probe.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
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

bool poop_other_display_answers(const char *runtime_dir, const char *own_name) {
	DIR *folder = opendir(runtime_dir);
	if (folder == NULL)
		return false;
	bool answers = false;
	const struct dirent *entry = NULL;
	while (!answers && (entry = readdir(folder)) != NULL) {
		struct sockaddr_un socket;
		int length = snprintf(socket.sun_path, sizeof(socket.sun_path), "%s/%s",
			runtime_dir, entry->d_name);
		answers = names_a_display(entry->d_name) &&
			strcmp(entry->d_name, own_name) != 0 && length > 0 &&
			(size_t)length < sizeof(socket.sun_path) &&
			poop_socket_answers(socket.sun_path);
	}
	closedir(folder);
	return answers;
}

bool poop_x11_server_answers(const char *folder, uid_t user) {
	(void)folder;
	(void)user;
	return false;
}

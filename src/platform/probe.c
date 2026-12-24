#include "poopwm/platform/probe.h"

#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include <sys/socket.h>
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

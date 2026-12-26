#include "poopwm/platform/launcher.h"

#include "poopwm/core/launch.h"

#include <fcntl.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>

bool poop_launcher_open(int ends[2]) {
	// It keeps one request apart from the next.
	if (socketpair(AF_UNIX, SOCK_SEQPACKET, 0, ends) != 0)
		return false;
	for (int i = 0; i < 2; i++)
		if (fcntl(ends[i], F_SETFD, FD_CLOEXEC) != 0 ||
			fcntl(ends[i], F_SETFL, O_NONBLOCK) != 0)
			return false;
	return true;
}

bool poop_launcher_send(int fd, const char *const argv[]) {
	char data[POOP_LAUNCH_SIZE];
	size_t length = poop_launch_encode(argv, data, sizeof(data));
	return length > 0 &&
		send(fd, data, length, MSG_NOSIGNAL) == (ssize_t)length;
}

bool poop_launcher_send_token(int fd, const char *token) {
	char data[POOP_LAUNCH_TOKEN_SIZE + 1];
	size_t length = poop_launch_encode_token(token, data, sizeof(data));
	return length > 0 &&
		send(fd, data, length, MSG_NOSIGNAL) == (ssize_t)length;
}

enum poop_launcher_answer poop_launcher_receive(
	int fd, struct poop_launcher_request *request) {
	if (request->is_over)
		request->token[0] = '\0';
	request->is_over = false;
	ssize_t length = recv(fd, request->data, sizeof(request->data), 0);
	const char *token = NULL;
	while (length > 0 &&
		(token = poop_launch_decode_token(request->data, (size_t)length)) !=
			NULL) {
		memcpy(request->token, token, strlen(token) + 1);
		length = recv(fd, request->data, sizeof(request->data), 0);
	}
	if (length < 0)
		return POOP_LAUNCHER_NOTHING;
	request->is_over = true;
	bool is_whole = length <= POOP_LAUNCH_SIZE;
	bool makes_sense = is_whole &&
		poop_launch_decode(request->data, (size_t)length, request->argv);
	return makes_sense ? POOP_LAUNCHER_REQUEST : POOP_LAUNCHER_NONSENSE;
}

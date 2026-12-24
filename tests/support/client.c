#include "client.h"

#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

// Object ids: wl_display always is 1, and the first free one is 2.
enum { DISPLAY_ID = 1, CALLBACK_ID = 2 };

int poop_client_connect(const char *path) {
	struct sockaddr_un address = {.sun_family = AF_UNIX};
	int length =
		snprintf(address.sun_path, sizeof(address.sun_path), "%s", path);
	if (length < 0 || (size_t)length >= sizeof(address.sun_path))
		return -1;
	int client = socket(AF_UNIX, SOCK_STREAM, 0);
	if (client < 0)
		return -1;
	if (connect(client, (const struct sockaddr *)&address, sizeof(address)) !=
		0) {
		close(client);
		return -1;
	}
	return client;
}

bool poop_client_ask(int client) {
	// wl_display.sync: object, size and opcode 0, id of the new wl_callback.
	const uint32_t message[] = {
		DISPLAY_ID, (uint32_t)sizeof(uint32_t[3]) << 16U, CALLBACK_ID};
	return write(client, message, sizeof(message)) == (ssize_t)sizeof(message);
}

bool poop_client_is_answered(int client, int timeout_ms) {
	struct pollfd ready = {.fd = client, .events = POLLIN};
	uint32_t object = 0;
	return poll(&ready, 1, timeout_ms) == 1 &&
		read(client, &object, sizeof(object)) == (ssize_t)sizeof(object) &&
		object == CALLBACK_ID;
}

#include "poopwm/core/launch.h"

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

size_t poop_launch_encode(const char *const argv[], char *out, size_t size) {
	if (argv[0] == NULL || argv[0][0] == '\0')
		return 0;
	size_t length = 0;
	for (size_t i = 0; argv[i] != NULL; i++) {
		size_t part = strlen(argv[i]) + 1;
		if (i == POOP_LAUNCH_ARGUMENTS || part > size - length)
			return 0;
		memcpy(out + length, argv[i], part);
		length += part;
	}
	return length;
}

bool poop_launch_decode(
	char *data, size_t length, char *argv[static POOP_LAUNCH_ARGUMENTS + 1]) {
	argv[0] = NULL;
	if (length == 0 || data[0] == '\0' || data[length - 1] != '\0')
		return false;
	size_t count = 0;
	for (size_t at = 0; at < length; at += strlen(data + at) + 1) {
		if (count == POOP_LAUNCH_ARGUMENTS)
			return false;
		argv[count++] = data + at;
	}
	argv[count] = NULL;
	return true;
}

size_t poop_launch_encode_token(const char *token, char *out, size_t size) {
	(void)token;
	(void)out;
	(void)size;
	return 0;
}

const char *poop_launch_decode_token(const char *data, size_t length) {
	(void)data;
	(void)length;
	return NULL;
}

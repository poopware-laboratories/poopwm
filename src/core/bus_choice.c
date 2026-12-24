#include "poopwm/core/bus_choice.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

enum poop_bus_choice poop_bus_choose(const char *address, bool socket_answers) {
	if (address != NULL && address[0] != '\0')
		return POOP_BUS_USE_ADDRESS;
	return socket_answers ? POOP_BUS_USE_SOCKET : POOP_BUS_START_OWN;
}

// Not isalnum(): it depends on the locale.
static bool is_plain(unsigned char byte) {
	return (byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z') ||
		(byte >= '0' && byte <= '9') || byte == '-' || byte == '_' ||
		byte == '/' || byte == '.';
}

bool poop_bus_format_address(const char *path, char *out, size_t size) {
	int length = snprintf(out, size, "unix:path=");
	size_t used = length < 0 ? size : (size_t)length;
	for (; *path != '\0' && used < size; path++) {
		unsigned char byte = (unsigned char)*path;
		length = snprintf(
			out + used, size - used, is_plain(byte) ? "%c" : "%%%02x", byte);
		used = length < 0 ? size : used + (size_t)length;
	}
	return used < size;
}

#include "poopwm/core/unit_name.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

enum { END_SIZE = 64 };

// systemd allows a few more, but this is all that means nothing in a name.
static bool is_plain(char character) {
	return (character >= 'a' && character <= 'z') ||
		(character >= 'A' && character <= 'Z') ||
		(character >= '0' && character <= '9') || character == '_' ||
		character == '.';
}

void poop_unit_name(const char *program, long session, unsigned number,
	char out[static POOP_UNIT_NAME_SIZE]) {
	static const char start[] = "app-poopwm-";
	static const char digits[] = "0123456789abcdef";
	char end[END_SIZE];
	int end_length =
		snprintf(end, sizeof(end), "@%ldx%u.service", session, number);
	const char *slash = strrchr(program, '/');
	const char *name = slash != NULL ? slash + 1 : program;
	size_t length = sizeof(start) - 1;
	size_t limit = POOP_UNIT_NAME_SIZE - 1 - (size_t)end_length;
	memcpy(out, start, length);
	for (; *name != '\0'; name++) {
		unsigned char byte = (unsigned char)*name;
		size_t part = is_plain(*name) ? 1 : 4;
		if (length + part > limit)
			break;
		if (part == 1) {
			out[length++] = *name;
			continue;
		}
		out[length++] = '\\';
		out[length++] = 'x';
		out[length++] = digits[byte / 16];
		out[length++] = digits[byte % 16];
	}
	memcpy(out + length, end, (size_t)end_length + 1);
}

void poop_unit_slice_name(long session, char out[static POOP_UNIT_NAME_SIZE]) {
	(void)snprintf(out, POOP_UNIT_NAME_SIZE, "app-poopwm-%ld.slice", session);
}

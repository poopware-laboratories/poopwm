#include "poopwm/core/log_tail.h"

#include <stdbool.h>
#include <stddef.h>

void poop_log_tail_add(
	struct poop_log_tail *tail, const char *text, size_t length) {
	for (size_t i = 0; i < length; i++) {
		tail->bytes[tail->next] = text[i];
		tail->next = (tail->next + 1) % POOP_LOG_TAIL_SIZE;
		if (tail->count < POOP_LOG_TAIL_SIZE)
			tail->count++;
	}
}

// The byte at index, counted from the oldest one.
static char byte_at(const struct poop_log_tail *tail, size_t index) {
	size_t oldest = tail->next + POOP_LOG_TAIL_SIZE - tail->count;
	return tail->bytes[(oldest + index) % POOP_LOG_TAIL_SIZE];
}

// Where the last lines start.
static size_t find_start(const struct poop_log_tail *tail) {
	size_t start = tail->count;
	size_t lines = 0;
	for (size_t i = tail->count; i > 0; i--) {
		bool ends_line = byte_at(tail, i - 1) == '\n';
		if (!ends_line || i == tail->count)
			continue;
		start = i;
		if (++lines == POOP_LOG_TAIL_LINES)
			return start;
	}
	// What is left has lost its start if there was no room for it.
	return tail->count < POOP_LOG_TAIL_SIZE || lines == 0 ? 0 : start;
}

void poop_log_tail_copy(
	const struct poop_log_tail *tail, char text[POOP_LOG_TAIL_SIZE + 1]) {
	size_t length = 0;
	for (size_t i = find_start(tail); i < tail->count; i++) {
		char byte = byte_at(tail, i);
		bool is_control =
			((unsigned char)byte < ' ' && byte != '\n' && byte != '\t') ||
			byte == '\x7f';
		text[length++] = is_control ? '?' : byte;
	}
	text[length] = '\0';
}

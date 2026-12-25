#include "poopwm/core/ready_message.h"

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

static bool starts_with(
	const struct poop_ready_message *message, const char *key) {
	return message->length >= strlen(key) &&
		memcmp(message->line, key, strlen(key)) == 0;
}

// Takes what fits, but nothing that isn't plain text.
static void take_version(
	struct poop_ready_message *message, const char *text, size_t length) {
	if (length > sizeof(message->version) - 1)
		length = sizeof(message->version) - 1;
	for (size_t i = 0; i < length; i++)
		if (text[i] <= ' ' || text[i] > '~')
			return;
	memcpy(message->version, text, length);
	message->version[length] = '\0';
}

static void end_line(struct poop_ready_message *message) {
	static const char wanted[] = "PRIORITY=normal";
	static const char version[] = "VERSION=";
	const size_t before = sizeof(version) - 1;
	if (message->length == 0)
		message->complete = true;
	else if (message->length == sizeof(wanted) - 1 &&
		memcmp(message->line, wanted, sizeof(wanted) - 1) == 0)
		message->wants_priority = true;
	else if (starts_with(message, version))
		take_version(message, message->line + before, message->length - before);
	message->length = 0;
}

void poop_ready_message_feed(
	struct poop_ready_message *message, const char *text, size_t length) {
	for (size_t i = 0; i < length && !message->complete; i++) {
		if (text[i] == '\n') {
			end_line(message);
			continue;
		}
		if (message->length < sizeof(message->line))
			message->line[message->length] = text[i];
		message->length++;
	}
}

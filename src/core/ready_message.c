#include "poopwm/core/ready_message.h"

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

static void end_line(struct poop_ready_message *message) {
	static const char wanted[] = "PRIORITY=normal";
	if (message->length == 0)
		message->complete = true;
	else if (message->length == sizeof(wanted) - 1 &&
		memcmp(message->line, wanted, sizeof(wanted) - 1) == 0)
		message->wants_priority = true;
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

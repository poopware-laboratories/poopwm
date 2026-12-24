#include "poopwm/core/ready_message.h"

#include <stdbool.h>
#include <stddef.h>

// Stub: takes anything for a complete message.
void poop_ready_message_feed(
	struct poop_ready_message *message, const char *text, size_t length) {
	(void)text;
	message->complete = length > 0;
	message->wants_priority = false;
}

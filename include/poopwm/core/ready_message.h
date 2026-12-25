#ifndef POOPWM_CORE_READY_MESSAGE_H
#define POOPWM_CORE_READY_MESSAGE_H

#include <stdbool.h>
#include <stddef.h>

// What poopwm writes to --ready-fd: one KEY=VALUE per line, then an empty line.
// Start with an empty struct.
struct poop_ready_message {
	bool complete; // the empty line was there
	bool wants_priority; // PRIORITY=normal: realtime is not allowed
	char version[64]; // VERSION=, or empty
	char line[72]; // the current one, cut off if it is longer
	size_t length; // of the whole line
};

// Reads the next part, however it was cut. Ignores keys that it doesn't know,
// and whatever follows the empty line.
void poop_ready_message_feed(
	struct poop_ready_message *message, const char *text, size_t length);

#endif

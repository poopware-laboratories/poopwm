#ifndef POOPWM_CORE_LOG_TAIL_H
#define POOPWM_CORE_LOG_TAIL_H

#include <stddef.h>

enum { POOP_LOG_TAIL_SIZE = 32 * 1024, POOP_LOG_TAIL_LINES = 200 };

// The last messages of a program, in a fixed amount of memory. Starts as {0}.
struct poop_log_tail {
	char bytes[POOP_LOG_TAIL_SIZE]; // a ring
	size_t next; // where the next one goes
	size_t count; // used ones
};

// Adds what the program has written, however it was cut.
void poop_log_tail_add(
	struct poop_log_tail *tail, const char *text, size_t length);

// Writes the last lines as a string, oldest first. A line that has lost its
// start is left out, unless there is no other. Control characters become '?',
// because they could do something to the terminal of whoever reads it.
void poop_log_tail_copy(
	const struct poop_log_tail *tail, char text[POOP_LOG_TAIL_SIZE + 1]);

#endif

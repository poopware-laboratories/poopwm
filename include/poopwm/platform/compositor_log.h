#ifndef POOPWM_PLATFORM_COMPOSITOR_LOG_H
#define POOPWM_PLATFORM_COMPOSITOR_LOG_H

#include "poopwm/core/log_tail.h"

// Passes the messages of the compositor on to our stderr, and keeps the last
// ones for a crash record. Starts with the fd -1.
struct poop_compositor_log {
	int fd; // non-blocking read end of its stderr, or -1
	struct poop_log_tail tail;
};

// Starts over, with a new compositor.
void poop_compositor_log_begin(struct poop_compositor_log *log, int fd);

// Call it when fd is readable. Leaves the rest for the next call if there is a
// lot, so that a flood of messages can't keep us from everything else.
void poop_compositor_log_read(struct poop_compositor_log *log);

// Reads what is left once the compositor has ended. Doesn't wait for programs
// that it has started, although they can have the same stderr.
void poop_compositor_log_end(struct poop_compositor_log *log);

#endif

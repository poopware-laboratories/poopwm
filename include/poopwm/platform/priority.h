#ifndef POOPWM_PLATFORM_PRIORITY_H
#define POOPWM_PLATFORM_PRIORITY_H

#include <stdbool.h>
#include <sys/types.h>

struct poop_bus;

// Gets a higher priority for a process from rtkit. Start with an empty struct.
struct poop_priority {
	struct poop_bus *system; // to wait for, or NULL if nothing is going on
	bool is_over;
};

// Asks for the process pid instead of an earlier one. Prints one line if that
// fails, and otherwise nothing.
void poop_priority_ask(struct poop_priority *priority, pid_t pid);
void poop_priority_process(struct poop_priority *priority);

// Forgets about it. What rtkit has done stays.
void poop_priority_end(struct poop_priority *priority);

#endif

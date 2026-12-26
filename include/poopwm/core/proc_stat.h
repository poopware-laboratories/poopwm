#ifndef POOPWM_CORE_PROC_STAT_H
#define POOPWM_CORE_PROC_STAT_H

#include "poopwm/core/ticket.h"

#include <stdbool.h>

// What /proc/<pid>/stat says about a process.
struct poop_proc_stat {
	char program[POOP_PROGRAM_SIZE];
	long parent; // its process ID, or 0 if it has none
};

// False if the text is no such file, or cut off before the parent.
bool poop_proc_stat_parse(const char *text, struct poop_proc_stat *stat);

#endif

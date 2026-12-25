#ifndef POOPWM_PLATFORM_CORE_DUMP_H
#define POOPWM_PLATFORM_CORE_DUMP_H

// Where Linux lets a process choose what a core dump of it holds.
#define POOP_CORE_DUMP_FILTER "/proc/self/coredump_filter"

// Keeps the memory that we share with others out of core dumps, because it
// holds the contents of windows. If that is impossible, there are no dumps.
void poop_core_dump_protect(const char *filter);

#endif
